  // Publish only complete managed bakes. Retain exact ownership of each output
  // during the operation, including when two game instances choose the same order.
  bool bakeCode(const std::string& s) {
    return !s.empty() && s.size() <= 32 && s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == std::string::npos;
  }
  bool bakeColor(const std::string& s) {
    return s.size() == 7 && s.compare(0, 5, "Color") == 0 && s[5] >= '0' && s[5] <= '9' && s[6] >= '0' && s[6] <= '9';
  }
  bool bakeRootOK() {
    const auto parent=GetFileAttributesW(g_dir.c_str());
    if (parent==INVALID_FILE_ATTRIBUTES || !(parent & FILE_ATTRIBUTE_DIRECTORY) || (parent & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    const auto a = GetFileAttributesW(bakedDir().c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
  }
  bool bakeFileOK(const std::filesystem::path& p) {
    if (p.parent_path() != bakedDir()) return false;
    const auto a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
  }
  bool managedBakeName(const std::filesystem::path& file, std::string& key, int& order) {
    if (file.parent_path() != bakedDir() || file.extension() != ".pak") return false;
    const std::string stem = file.stem().string();
    const size_t cut = stem.rfind('_'), slot = stem.rfind("_Color");
    if (cut == std::string::npos || slot == std::string::npos || slot >= cut || !bakeCode(stem.substr(0, slot))) return false;
    const std::string col = stem.substr(slot + 1, cut - slot - 1), n = stem.substr(cut + 1);
    if ((col != kAllColors && !bakeColor(col)) || n.empty() || n.size() > 9 || n[0] == '0' || n.find_first_not_of("0123456789") != std::string::npos) return false;
    order = std::atoi(n.c_str());
    key = stem.substr(0, cut);
    return order > 1000;
  }
  // A matching name by itself is not proof that a file belongs to this editor.
  // Current and earlier tester manifests carry the same fighter and color header.
  bool managedBake(const std::filesystem::path& pak, std::string& key, int& revision) {
    if (!bakeRootOK() || !managedBakeName(pak,key,revision) || !bakeFileOK(pak) ||
        !bakeFileOK(std::filesystem::path(pak).replace_extension(".sig"))) return false;
    const auto manifest=std::filesystem::path(pak).replace_extension(".txt");
    if (!bakeFileOK(manifest)) return false;
    std::ifstream in(manifest,std::ios::binary);
    std::string header;
    if (!std::getline(in,header)) return false;
    if (!header.empty() && header.back()=='\r') header.pop_back();
    const auto us=key.rfind("_Color");
    return header=="# StriveLabs bake: "+key.substr(0,us)+" "+key.substr(us+1);
  }
  bool managedManifest(const std::filesystem::path& file) {
    std::string key;
    int revision=0;
    return file.extension()==".txt" && managedBake(std::filesystem::path(file).replace_extension(".pak"),key,revision);
  }
  // Only categorize the path returned by the mounted-file lookup. Never
  // enumerate or open the external pak. A copied file keeps its own identity.
  std::string bakeSourceLabel(std::string path,bool mod) {
    auto normalized=[](std::string s) {
      for (char& c:s) c=c=='\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      return s;
    };
    std::replace(path.begin(),path.end(),'\\','/');
    const auto low=normalized(path);
    const auto cut=path.rfind('/');
    const auto file=path.substr(cut==std::string::npos ? 0 : cut+1);
    if (low.find("/~mods/")!=std::string::npos || low.starts_with("~mods/")) return "Standalone pak in ~mods  "+file;
    if (cut!=std::string::npos && low.substr(0,cut)==normalized(narrow(bakedDir().wstring())) &&
        file.find_first_of("\\/:")==std::string::npos && file.find('\0')==std::string::npos) {
      std::string key;
      int revision=0;
      if (managedBake(bakedDir()/file,key,revision)) return "StriveLabs bake  "+file;
    }
    if (mod) return path;
    return low.find("pakchunk")==std::string::npos ? "Pak  "+file : "Game pak  "+file;
  }
  // File names inside a pak are game assets. They are never absolute disk paths.
  bool originalCacheFile(const std::string& pkg,const std::string& ext,std::filesystem::path& out) {
    if (!bakeRootOK() || !pkg.starts_with("/Game/") || pkg.size()<7 ||
        (ext!=".uasset" && ext!=".uexp" && ext!=".ubulk") || pkg.back()=='/' ||
        pkg.find_first_of("\\:*?\"<>|")!=std::string::npos || pkg.find('\0')!=std::string::npos ||
        pkg.find("//")!=std::string::npos || pkg.find("/.")!=std::string::npos ||
        pkg.find("./")!=std::string::npos || pkg.find(" /")!=std::string::npos) return false;
    auto dir=bakedDir();
    const std::filesystem::path rel="orig/"+pkg.substr(6)+ext;
    for (const auto& part : rel.parent_path()) {
      dir/=part;
      const auto a=GetFileAttributesW(dir.c_str());
      if (a==INVALID_FILE_ATTRIBUTES) {
        const auto e=GetLastError();
        if (e!=ERROR_PATH_NOT_FOUND && e!=ERROR_FILE_NOT_FOUND) return false;
      } else if (!(a & FILE_ATTRIBUTE_DIRECTORY) || (a & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    }
    out=dir/rel.filename();
    const auto a=GetFileAttributesW(out.c_str());
    return a==INVALID_FILE_ATTRIBUTES || !(a & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY));
  }
