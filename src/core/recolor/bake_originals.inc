  // Rebuild an original PACKAGE, never a header and export from different
  // layers. Read through the existing UE file reader on the game thread.
  // No external pak is opened, unmounted, renamed or rewritten here.
  namespace original_files {
    using Bytes = bake::Bytes;
    bool hasCopy(const Bytes& b) {
      static constexpr char tag[] = "/SL_baked/";
      static constexpr char wide[] = "/\0S\0L\0_\0b\0a\0k\0e\0d\0/\0";
      return std::search(b.begin(), b.end(), tag, tag+sizeof(tag)-1)!=b.end() ||
             std::search(b.begin(), b.end(), wide, wide+sizeof(wide)-1)!=b.end();
    }
    bool readablePair(const Bytes& a, const Bytes& e) {
      if (a.empty() || e.empty() || hasCopy(a) || hasCopy(e)) return false;
      bake::Package p;
      std::string why;
      if (!p.parse(a,e,why) || p.total()<=0 || size_t(p.total())!=a.size() || p.exports.empty()) return false;
      const auto end = int64_t(a.size()+e.size()-4);
      int64_t expected=p.total();
      for (size_t i=0; i<p.exports.size(); ++i) {
        const auto off=p.exportOffset(i), size=p.exportSize(i);
        if (size<0 || off!=expected || off>end || size>end-off) return false;
        expected+=size;
      }
      return expected==end;
    }
    bool importsCopy(const Bytes& a, const std::string& dir) {
      if (!hasCopy(a)) return false;
      bake::Package p;
      std::string why;
      const Bytes trailer={0xC1,0x83,0x2A,0x9E};
      if (!p.parse(a,trailer,why)) return false;
      const auto prefix=dir+"/SL_baked/";
      for (const auto& entry:p.imports)
        if (p.name(entry[5]).starts_with(prefix)) return true;
      return false;
    }
    // Overlapping mounts can report the same file twice, with different casing.
    // Read it through the game's winner once and never emit duplicate pak entries.
    std::vector<std::string> slotPackages(const std::string& dir, const std::vector<std::wstring>& files) {
      std::vector<std::string> result;
      std::set<std::string> seen;
      for (const auto& file:files) {
        const auto n=narrow(file);
        const auto slash=n.rfind('/');
        if (slash==std::string::npos || n.size()<=slash+8 || !n.ends_with(".uasset") ||
            n.find("/SL_baked/")!=std::string::npos) continue;
        auto pkg=dir+"/"+n.substr(slash+1,n.size()-slash-8);
        std::filesystem::path check;
        if (!originalCacheFile(pkg,".uasset",check)) {
          COMBO_LOG("bake: unsafe or unavailable original cache path for "+pkg);
          return {};
        }
        auto key=pkg;
        for (auto& c:key) c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (seen.insert(key).second) result.push_back(std::move(pkg));
      }
      return result;
    }
    bool sourceOf(const std::string& pkg, std::string& source, bool* partial=nullptr) {
      std::string other;
      bool mod=false;
      const bool a=pak_mount::winningPak(gameFile(pkg,".uasset"),source,mod);
      const bool e=pak_mount::winningPak(gameFile(pkg,".uexp"),other,mod);
      if (partial) *partial=a || e;
      return a && e && !source.empty() && source==other;
    }
    bool managed(const std::string& source) {
      if (g_baked_slots.empty()) return false;
      const auto cut=source.rfind('/');
      if (cut==std::string::npos) return false;
      auto parent=narrow(bakedDir().wstring());
      std::replace(parent.begin(),parent.end(),'\\','/');
      if (_stricmp(source.substr(0,cut).c_str(),parent.c_str())!=0) return false;
      std::string key;
      int revision=0;
      return managedBake(bakedDir()/source.substr(cut+1),key,revision);
    }
    // A generated file can also contain unmarked peers, e.g. PTCColorAndMaterial.
    // A filename alone is never sufficient evidence. Limit this to the slot for
    // which an actual generated path and its owning archive were both seen.
    bool covered(const BakeJob& j, const std::string& pkg, const std::string& source) {
      return j.baked_sources.count({pkg.substr(0,pkg.rfind('/')),source}) || managed(source);
    }
    // Do not replace any pre-existing cache file, including interrupted writes.
    // A partial pair is never trusted on the next call.
    bool remember(const std::string& pkg, const Bytes& a, const Bytes& e) {
      std::filesystem::path f,g;
      if (!originalCacheFile(pkg,".uasset",f) || !originalCacheFile(pkg,".uexp",g)) return false;
      std::error_code ec;
      std::filesystem::create_directories(f.parent_path(),ec);
      if (ec || !originalCacheFile(pkg,".uasset",f) || !originalCacheFile(pkg,".uexp",g)) return false;
      return color_files::writeNew(f,a) && color_files::writeNew(g,e);
    }
  }

  std::vector<std::string> findBakeSources(BakeJob& j, const std::string& dir, const std::vector<std::wstring>& files) {
    using namespace original_files;
    auto packages=slotPackages(dir,files);
    for (const auto& pkg:packages) {
      Bytes a;
      if (!pak_mount::readFile(gameFile(pkg,".uasset"),a) || !importsCopy(a,dir)) continue;
      std::string owner;
      if (sourceOf(pkg,owner)) j.baked_sources.emplace(dir,owner);
    }
    return packages;
  }

  bool gameOriginalPair(BakeJob& j, const std::string& pkg, bake::Bytes& a, bake::Bytes& e,
                        std::string* problem=nullptr, bool inspect=false) {
    using namespace original_files;
    a.clear(); e.clear();
    std::string source;
    auto fail=[&](const std::string& why) {
      const auto leaf=pkg.substr(pkg.rfind('/')+1);
      const auto from=source.empty()?std::string():" in "+source.substr(source.rfind('/')+1);
      if (problem) *problem="Could not recover "+leaf+from+". "+why;
      COMBO_LOG("bake: original unavailable for "+pkg+from+". "+why);
      a.clear(); e.clear();
      return false;
    };
    std::filesystem::path fa,fe;
    if (!originalCacheFile(pkg,".uasset",fa) || !originalCacheFile(pkg,".uexp",fe))
      return fail("Check the StriveLabs_colors/baked folder and its permissions.");
    if (pkg.find("/SL_baked/")!=std::string::npos) return fail("This is a generated copy. Check Files for its original.");
    const bool cachedA=color_files::regular(fa),cachedE=color_files::regular(fe);
    if (cachedA && cachedE && color_files::read(fa,a) && color_files::read(fe,e) && readablePair(a,e)) return true;
    if (!pak_mount::readFile(gameFile(pkg,".uasset"),a) || !pak_mount::readFile(gameFile(pkg,".uexp"),e))
      return fail("Both package files must be available. Check Files and restart Strive.");
    bool partial=false;
    bool verified=false;
    if (sourceOf(pkg,source,&partial)) {
      std::vector<std::string> skip;
      while (hasCopy(a) || hasCopy(e) || covered(j,pkg,source)) {
        if (skip.size()>=32 || std::find(skip.begin(),skip.end(),source)!=skip.end())
          return fail("Several bakes overlap. Check Files for duplicate copies and restart Strive.");
        const auto folder=pkg.substr(0,pkg.rfind('/'));
        if (folder.find("/Material/Color")!=std::string::npos && importsCopy(a,folder))
          j.baked_sources.emplace(folder,source);
        skip.push_back(source);
        std::string next;
        if (!pak_mount::readBelowBake(gameFile(pkg,""),skip,next,a,e))
          return fail("No matching original pair was found. Check Files for an older bake or conflicting mod, then restart Strive.");
        source=next;
      }
      if (!skip.empty()) {
        std::string why;
        if (!readablePair(a,e) || !bake::verifyPackage(a,e,why))
          return fail("The underlying files did not verify. Check that the mod matches this game version.");
        verified=true;
        if (j.recovered.insert(pkg).second && !inspect)
          COMBO_LOG("bake: recovered "+pkg+" from "+source+" underneath "+skip.front());
      }
    } else if (partial || hasCopy(a) || hasCopy(e) || !g_baked_slots.empty() || !j.baked_sources.empty()) {
      return fail("Check Files for a missing or conflicting material, then restart Strive.");
    }
    if (!verified && !readablePair(a,e)) return fail("Check that the material matches this game version.");
    if (!j.project && !inspect && !cachedA && !cachedE && !remember(pkg,a,e))
      COMBO_LOG("bake: verified "+pkg+" in memory. Could not save a new original pair.");
    return true;
  }

  // Restoring a previous shared bake can also ask for a bulk file. Continue to
  // refuse a missing original if the only visible bulk data is baked.
  bool bakeOriginalFile(BakeJob& j, const std::string& pkg, const std::string& ext, bake::Bytes& out) {
    out.clear();
    if (ext==".uasset" || ext==".uexp") {
      bake::Bytes other;
      return ext==".uasset" ? gameOriginalPair(j,pkg,out,other) : gameOriginalPair(j,pkg,other,out);
    }
    std::filesystem::path file;
    if (ext!=".ubulk" || !originalCacheFile(pkg,ext,file)) return false;
    if (color_files::regular(file)) return color_files::read(file,out) && !out.empty() && !original_files::hasCopy(out);
    std::string source;
    bool mod=false;
    if (!pak_mount::winningPak(gameFile(pkg,".ubulk"),source,mod) ||
        original_files::covered(j,pkg,source)) return false;
    return pak_mount::readFile(gameFile(pkg,".ubulk"),out) && !out.empty() && !original_files::hasCopy(out);
  }

  // Exported copies often have no .txt manifest. Match the texture imports in
  // the active material to the verified original of the SAME material. Never
  // guess a source by removing /SL_baked/ from the path.
  namespace original_files {
    std::set<std::string> textureImports(const Bytes& a) {
      bake::Package p;
      std::string why;
      std::set<std::string> result;
      const Bytes trailer={0xC1,0x83,0x2A,0x9E};
      if (!p.parse(a,trailer,why)) return result;
      for (const auto& im:p.imports) {
        const int64_t parent=-int64_t(im[4])-1;
        if (p.name(im[2])!="Texture2D" || parent<0 || size_t(parent)>=p.imports.size()) continue;
        const auto& path=p.name(p.imports[size_t(parent)][5]);
        if (path.starts_with("/Game/") && _stricmp(path.substr(path.rfind('/')+1).c_str(),p.name(im[5]).c_str())==0)
          result.insert(path);
      }
      return result;
    }
    using Copies = std::map<std::string,std::string>;
    void matchImports(const std::string& dir, const Bytes& worn, const Bytes& original, Copies& out) {
      const auto usingNow=textureImports(worn);
      for (const auto& from:textureImports(original)) {
        std::filesystem::path check;
        if (!originalCacheFile(from,".uasset",check) || from.find("/SL_baked/")!=std::string::npos) continue;
        const auto copy=copyPath(dir,from);
        if (!usingNow.count(copy)) continue;
        auto [at,inserted]=out.emplace(copy,from);
        if (!inserted && at->second!=from) at->second.clear(); // ambiguous source
      }
    }
    std::string recoverTexture(const std::string& path) {
      const auto pos=path.find("/SL_baked/");
      std::filesystem::path check;
      if (pos==std::string::npos || !originalCacheFile(path,".uasset",check)) return {};
      const auto dir=path.substr(0,pos);
      if (!dir.starts_with("/Game/Chara/") || dir.find("/Material/Color")==std::string::npos) return {};
      // Mounts only accumulate during one session. Rebuild after every mount.
      static int count=-1;
      static std::map<std::string,Copies> located;
      static std::map<std::string,ULONGLONG> retry;
      const int now=pak_mount::pakCount();
      if (now!=count) { count=now; located.clear(); retry.clear(); }
      auto found=located.find(dir);
      if (found==located.end()) {
        const auto tick=GetTickCount64();
        if (tick<retry[dir]) return {};
        retry[dir]=tick+2000;
        std::vector<std::wstring> files;
        if (!pak_mount::listDir(gameFile(dir,""),files)) return {};
        BakeJob tmp;
        Copies all;
        for (const auto& pkg:slotPackages(dir,files)) {
          Bytes current,a,e;
          if (!pak_mount::readFile(gameFile(pkg,".uasset"),current) || !importsCopy(current,dir)) continue;
          if (!gameOriginalPair(tmp,pkg,a,e,nullptr,true)) continue;
          matchImports(dir,current,a,all);
        }
        if (all.empty()) return {};
        found=located.emplace(dir,std::move(all)).first;
      }
      auto it=found->second.find(path);
      return it==found->second.end()?std::string():it->second;
    }
  }
