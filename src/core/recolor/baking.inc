  // ---- baking: the slot's saved recolor written into a pak and mounted (no scan, no runtime swap) ----------
  // The default job writes the selected color's files only. A separate, confirmed
  // action enables cross-color material, effect and weapon outputs for one job.
  // A synchronous project export collects files without publishing a managed bake.
  struct BakeTex { std::string path; bake::Texture tex; bool base = true; };  // ("/Game/.../SOL_base")
  struct BakePart {
    std::string kind;
    ExportPart gather;
    std::vector<BakeTex> texs;  // its BaseMap, then its SssMap
    bool equip = false;
  };
  struct BakeMic { std::string path; bake::Bytes uasset, uexp; bool equip = false; std::string shared, in_all; };
  struct BakeVec { std::string mic, param, label; float rgba[4]; std::string tex = {}; };
  struct BakePic { size_t vec = 0; std::string src, param, hash; bake::Texture t; Image img; };
  struct BakeFxPic { size_t vec = 0; std::string src, param; float rgb[3] = {}; bake::Texture t; };
  struct BakeFx { std::string label; float rgb[3]; };
  struct BakeDecal { std::string label, kind, tex, dir, shared, holder; bool equip = false; bake::Texture t; Image img; float smax = 0; float rgb[3] = {}; };
  struct BakeMod { std::string ps, label; int emitter = 0, module = 0; float rgb[3] = {}; };
  struct BakeFxOwn { std::string ps, label, effect; float rgb[3] = {}; };
  struct BakeShared {
    std::filesystem::path pak;
    int order = 0;
    bake::ShareLast last;
    std::filesystem::path prev;
    std::vector<std::string> prev_manifest;
    std::vector<bake::PakFile> back;
    std::vector<std::string> labels, done, manifest;
    std::vector<std::pair<std::string, std::string>> moved;
    bool wrote = false;
  };
  // Project exports read only the selected project's saved files. No editor or recovery state.
  struct ProjectPart {
    std::string stamp, minors, blobs;
    std::map<int,Edit> regions;
    PaintBytes paint;
  };
  using ProjectParts = std::map<std::string,ProjectPart>;
  struct BakeJob {
    bool allow_shared = false, skipped_shared = false;
    const ProjectParts* project = nullptr;  // scoped to a synchronous collectColors call
    std::string chr, color, slot_dir;  // slot_dir "/Game/Chara/SOL/Costume01/Material/Color02"
    std::string only;
    std::vector<BakePart> parts;
    std::vector<BakeMic> mics;
    std::vector<BakeVec> vecs;
    std::vector<BakeFx> fx;  // the slot's saved effect colors
    std::vector<BakeDecal> decals;
    std::vector<BakeMod> mods;
    std::vector<BakeFxOwn> fx_own;
    std::vector<BakePic> pics;
    std::vector<BakeFxPic> fxpics;
    std::vector<std::string> pic_log;
    BakeMic ptc01;
    std::set<std::string> palette;
    std::map<std::string, BakeShared> shared;
    BakeMic ptc;             // its palette, as the game ships it
    std::vector<std::pair<std::string, std::string>> ptc_moves;
    std::vector<std::string> notes;  // what isn't baked, and why (for the status and the manifest)
    std::set<std::pair<std::string,std::string>> baked_sources; // slot folder, archive with a generated texture reference
    std::set<std::string> recovered;  // packages actually recovered for this job
    std::string original_error;
    bool follow = true;
    std::filesystem::path pak;
    std::wstring sig;
    // results
    std::vector<std::string> done;  // what went in
    std::vector<std::string> changed;
    std::vector<std::pair<std::string, std::string>> moved;  // (game texture, our copy), for the manifest
    std::string error;
    std::string equip_chr, equip_dir, equip_label;
    std::filesystem::path pak2;
    std::vector<std::string> done2;
    std::vector<std::pair<std::string, std::string>> moved2;
    bool wrote1 = false, wrote2 = false;
    std::future<bool> job;
  };
  std::unique_ptr<BakeJob> g_bake;
  std::mutex g_bake_result_m;
  recolor_test::BakeResult g_bake_result;
  bool g_bake_result_up = false;
  void showBakeResult(bool ok, const std::string& title, const std::vector<std::string>& baked, const std::vector<std::string>& not_baked,
                      const std::string& notice = {}) {
    std::lock_guard<std::mutex> lk(g_bake_result_m);
    g_bake_result = {ok, title, baked, not_baked, notice};
    g_bake_result_up = true;
  }

  std::string packageOf(UObject* o) {  // "Texture2D /Game/Chara/SOL/.../SOL_base.SOL_base" -> "/Game/Chara/SOL/.../SOL_base"
    if (!o) return {};
    std::string n = narrow(o->GetFullName());
    const size_t sp = n.find(' '), dot = n.rfind('.');
    if (sp == std::string::npos || dot == std::string::npos || dot < sp) return {};
    return n.substr(sp + 1, dot - sp - 1);
  }
  std::wstring gameFile(const std::string& pkg, const char* ext) {  // "/Game/X" -> L"../../../RED/Content/X.uasset"
    const std::string rel = "../../../RED/Content/" + pkg.substr(6) + ext;
    return std::wstring(rel.begin(), rel.end());
  }
  std::string pakName(const std::string& pkg, const char* ext) { return "RED/Content/" + pkg.substr(6) + ext; }
  std::filesystem::path bakedDir() { return g_dir / "baked"; }
  const std::string kAllColors = "ColorAll";
#include "bake_paths.inc"
  std::mutex g_bake_stale_m;
  std::set<std::string> g_bake_stale;  // ("CHR_ColorNN") bakes made on another build of the game: not mounted
  std::string gameBuild() {  // the game's build as its pak shows it (size and time): changes with every game update
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::filesystem::path pak = std::filesystem::path(exe).parent_path().parent_path().parent_path() / "Content" / "Paks" / "pakchunk0-WindowsNoEditor.pak";
    std::error_code ec;
    const auto size = std::filesystem::file_size(pak, ec);
    if (ec) return {};
    const auto t = std::filesystem::last_write_time(pak, ec);
    if (ec) return {};
    return std::to_string(size) + "_" + std::to_string(t.time_since_epoch().count());
  }
  // Our copy of a game texture: <slot folder>/SL_baked/<source character>_<source slot>/<name> (unique per source;
  // the object name stays, as the package's own path must end in it)
  std::string copyPath(const std::string& slot_dir, const std::string& src) {
    const size_t c = src.find("/Chara/"), slash = src.rfind('/');
    std::string chr = c == std::string::npos ? "X" : src.substr(c + 7, src.find('/', c + 7) - c - 7);
    const size_t f = src.rfind('/', slash - 1);
    const std::string folder = f == std::string::npos ? "X" : src.substr(f + 1, slash - f - 1);
    return slot_dir + "/SL_baked/" + chr + "_" + folder + src.substr(slash);
  }
  // The latest manifest's copies for a slot: our copy -> the game texture it was made from
  std::map<std::string, std::string> bakedCopies(const std::string& chr, const std::string& color) {
    std::map<std::string, std::string> out;
    std::map<int, std::filesystem::path> files;  // every manifest of the slot, oldest first (a later one wins)
    std::error_code ec;
    if (!bakeRootOK()) return out;
    for (const auto& e : std::filesystem::directory_iterator(bakedDir(), ec)) {
      std::string id;
      int revision=0;
      if (e.path().extension()==".txt" && managedBake(std::filesystem::path(e.path()).replace_extension(".pak"),id,revision) &&
          id==chr+"_"+color) files[revision]=e.path();
    }
    for (const auto& [n, file] : files)
      for (const std::string& l : readLines(file)) {
        if (l.rfind("moved\t", 0) != 0) continue;
        const size_t t2 = l.find('\t', 6);
        if (t2 != std::string::npos) out[l.substr(t2 + 1)] = l.substr(6, t2 - 6);
      }
    return out;
  }
  std::set<std::string> g_baked_slots;  // "CHR/ColorNN" with a bake mounted (this session or at the start)
#include "bake_originals.inc"

  std::string shareScope(const std::string& pkg) {
    if (pkg.rfind("/Game/Chara/", 0) == 0) {
      const size_t e = pkg.find('/', 12);
      if (e != std::string::npos && e > 12) return pkg.substr(12, e - 12);
    }
    return "Shared";
  }
  bool inFolder(const std::string& pkg, const std::string& dir) {
    return !dir.empty() && pkg.size() > dir.size() + 1 && pkg.rfind(dir + "/", 0) == 0 && pkg.find('/', dir.size() + 1) == std::string::npos;
  }
  BakeMic* bakeMicOf(BakeJob& j, const std::string& pkg) {
    for (BakeMic& m : j.mics) if (_stricmp(m.path.c_str(), pkg.c_str()) == 0) return &m;
    return nullptr;
  }
  std::filesystem::path latestPak(const std::string& stem);
  bool unbaked(const std::filesystem::path& manifest);
  std::string otherSlotHolds(const std::string& pkg, const std::string& chr, const std::string& color) {
    std::string oc, ocol;
    if (!slotOfPath(pkg, oc, ocol) || (oc == chr && ocol == color) || !inFolder(pkg, narrow(materialDir(oc, ocol)))) return {};
    {
      std::lock_guard<std::mutex> lk(g_bake_stale_m);
      if (g_bake_stale.count(oc + "_" + ocol)) return {};
    }
    const std::filesystem::path pak = latestPak(oc + "_" + ocol);
    if (pak.empty() || unbaked(std::filesystem::path(pak).replace_extension(".txt"))) return {};
    std::vector<std::string> names;
    if (!bake::pakNames(pak.wstring(), names)) return {};
    const std::string na = pakName(pkg, ".uasset"), ne = pakName(pkg, ".uexp");
    auto has = [&](const std::string& n) { return std::find(names.begin(), names.end(), n) != names.end() || std::find(names.begin(), names.end(), "../../../" + n) != names.end(); };
    if (!has(na) && !has(ne)) return {};
    return slotLabel(ocol);
  }
  bool bakeShare(BakeJob& j, const std::string& pkg, std::string& why) {
    if (!j.allow_shared && !j.project) {
      j.skipped_shared = true;
      why = "shared across colors, kept in Training";
      return false;
    }
    if (bakeMicOf(j, pkg)) return true;
    if (pkg.rfind("/Game/", 0) != 0 || pkg.find("/SL_baked/") != std::string::npos) { why = "not one of the game's files"; return false; }
    if (const std::string holder = otherSlotHolds(pkg, j.chr, j.color); !holder.empty()) {
      why = pkg.substr(pkg.rfind('/') + 1) + " is " + holder + "'s own file and " + holder + "'s bake has it, so it isn't baked again from here (change it from " + holder +
            ", or unbake " + holder + " first)";
      return false;
    }
    const std::string scope = shareScope(pkg);
    BakeMic m;
    m.path = pkg;
    m.shared = scope;
    if (!gameOriginalPair(j, pkg, m.uasset, m.uexp)) {
      why = "the game's own " + pkg.substr(pkg.rfind('/') + 1) + " isn't known";
      return false;
    }
    j.shared[scope];
    j.mics.push_back(std::move(m));
    return true;
  }
  bool bakeFileOf(BakeJob& j, const std::string& pkg, bake::Package& p) {
    bake::Bytes a, e;
    std::string why;
    if (BakeMic* m = bakeMicOf(j, pkg)) return p.parse(m->uasset, m->uexp, why);
    if (pkg.rfind("/Game/", 0) != 0) return false;
    return gameOriginalPair(j, pkg, a, e) && p.parse(a, e, why);
  }
  bool bakeFileVector(BakeJob& j, const std::string& pkg, const std::string& param, float out[4]) {
    std::string cur = pkg;
    for (int depth = 0; depth < 5 && !cur.empty(); depth++) {
      bake::Package p;
      std::string why;
      if (!bakeFileOf(j, cur, p)) return false;
      if (bake::vectorValue(p, param, out)) return true;
      if (!bake::parentPackage(p, cur, why)) return false;
    }
    return false;
  }
  std::string bakeDecalHolder(BakeJob& j, const std::string& mic, const std::string& tex) {
    std::string cur = mic;
    for (int depth = 0; depth < 6 && !cur.empty(); depth++) {
      bake::Package p;
      std::string why;
      if (!bakeFileOf(j, cur, p)) return {};
      if (bake::importsPackage(p, tex)) return cur;
      if (!bake::parentPackage(p, cur, why)) return {};
    }
    return {};
  }
  std::string gameTexture(const std::string& path) {
    if (path.find("/SL_baked/") == std::string::npos) return path;
    if (!bakeRootOK()) return {};
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(bakedDir(), ec)) {
      if (!managedManifest(e.path())) continue;
      for (const std::string& l : readLines(e.path())) {
        if (l.rfind("moved\t", 0) != 0) continue;
        const size_t t2 = l.find('\t', 6);
        if (t2 != std::string::npos && l.compare(t2 + 1, std::string::npos, path) == 0) return l.substr(6, t2 - 6);
      }
    }
    return original_files::recoverTexture(path);
  }
  bool resolveBakedTexture(BakeJob& j, std::string& path, const original_files::Copies& known) {
    if (path.find("/SL_baked/")==std::string::npos) return true;
    const auto it=known.find(path);
    const auto from=it==known.end()?original_files::recoverTexture(path):it->second;
    std::filesystem::path check;
    if (from.empty() || from.find("/SL_baked/")!=std::string::npos || !originalCacheFile(from,".uasset",check)) {
      j.original_error="Could not match "+path.substr(path.rfind('/')+1)+" to an original texture. Check Files for conflicting bakes and restart Strive.";
      COMBO_LOG("bake: could not resolve original texture for "+path);
      return false;
    }
    if (it==known.end()) COMBO_LOG("bake: recovered texture source "+from+" for "+path);
    path=from;
    return true;
  }
  void bakeAddVec(BakeJob& j, const std::string& label, const std::string& path, const std::string& param, const float rgba[4]) {
    const bool own = inFolder(path, j.slot_dir) || inFolder(path, j.equip_dir);
    if (own && !bakeMicOf(j, path)) { j.notes.push_back(label + ": its material file " + path + " isn't among the slot's"); return; }
    if (!own) {
      std::string why;
      if (!bakeShare(j, path, why)) { j.notes.push_back(label + ": " + why); return; }
      j.shared[shareScope(path)].labels.push_back(label);
    }
    BakeVec v{path, param, label, {}};
    std::memcpy(v.rgba, rgba, sizeof v.rgba);
    const auto prev = std::find_if(j.vecs.begin(), j.vecs.end(), [&](const BakeVec& x) { return x.mic == v.mic && x.param == v.param; });
    if (prev == j.vecs.end()) j.vecs.push_back(v);
    else if (j.project && std::memcmp(prev->rgba, v.rgba, sizeof v.rgba))
      j.notes.push_back(label + " conflicts with " + prev->label + " on " + path + " " + param);
  }
  void bakeAddPicture(BakeJob& j, const std::string& label, const std::string& mic, const std::string& param, const float v[4]) {
    const std::string what = label + " (" + param + " on " + mic.substr(mic.rfind('/') + 1) + ")";
    const matpics::Row* r = picRowOf(mic, param);
    if (!r) { j.notes.push_back(what + ": not in the table of pictures (atlas/matpictures.txt)"); return; }
    if (!j.project) picMasters(nullptr, *r, true);
    const int slot = matpics::colorNum(matpics::folderOfPackage(mic));
    const matpics::Pick p = matpics::resolve(*r, g_pic_masters, slot, v);
    if (p.kind == matpics::Pick::Own) {
      if (j.project) j.notes.push_back(what + " already uses its original picture.");
      return;
    }
    if (p.kind == matpics::Pick::Unknown || p.kind == matpics::Pick::Unresolved) { j.notes.push_back(what + ": " + p.why); return; }
    std::string src;
    std::filesystem::path file;
    if (p.kind == matpics::Pick::Png) {
      src = matpics::ownPath(*r, g_pic_masters, slot);
      if (src.empty()) { j.notes.push_back(what + ": the picture it replaces comes from a master material that wasn't read"); return; }
      src = src.substr(0, src.rfind('.'));
      file = pngFile(mic, p.hash);
      std::error_code ec;
      if (file.empty() || !std::filesystem::exists(file, ec)) {
        j.notes.push_back(what + ": its PNG " + p.hash + ".png isn't in " + narrow(file.parent_path().wstring()) + " (an edit brought from another PC needs that file too)");
        return;
      }
    }
    bakeAddVec(j, label, mic, "$" + param, v);
    auto bv = std::find_if(j.vecs.begin(), j.vecs.end(), [&](const BakeVec& x) { return x.mic == mic && x.param == "$" + param; });
    if (bv == j.vecs.end()) return;
    bv->tex = p.kind == matpics::Pick::Texture ? p.path : std::string();
    if (p.kind != matpics::Pick::Png) return;
    BakePic b;
    b.vec = static_cast<size_t>(bv - j.vecs.begin());
    b.src = src;
    b.param = param;
    b.hash = p.hash;
    if (!decodePng(file, b.img) || !b.img.w) { j.notes.push_back(what + ": its PNG " + p.hash + ".png couldn't be read"); return; }
    if (!pak_mount::readFile(gameFile(src, ".uasset"), b.t.uasset) || !pak_mount::readFile(gameFile(src, ".uexp"), b.t.uexp)) {
      j.notes.push_back(what + ": the picture it replaces (" + src + ") couldn't be read");
      return;
    }
    pak_mount::readFile(gameFile(src, ".ubulk"), b.t.ubulk);
    j.pics.push_back(std::move(b));
  }
  void bakeAddDecal(BakeJob& j, const std::string& kind, const std::string& label, const std::string& tex_in, const std::string& mic, const float rgb[3]);
  std::filesystem::path bakeMapFile(const std::string& chr);
  bool bakeMapDecals(BakeJob& j, const std::string& kind, const std::string& base, const std::string& label, const float rgb[3]) {
    bool any = false;
    const std::string head = "decal\t" + kind + "\t";
    auto resolve = [&](const std::string& n) { return n.empty() || n[0] == '/' ? n : n[0] == '^' ? j.slot_dir + "/" + n.substr(1) : base + "/" + n; };
    for (const std::string& l : readLines(bakeMapFile(j.chr))) {
      if (l.rfind(head, 0) != 0) continue;
      const size_t t = l.find('\t', head.size());
      if (t == std::string::npos) continue;
      bakeAddDecal(j, kind, label, resolve(l.substr(head.size(), t - head.size())), resolve(l.substr(t + 1)), rgb);
      any = true;
    }
    return any;
  }
  void bakeAddDecal(BakeJob& j, const std::string& kind, const std::string& label, const std::string& tex_in, const std::string& mic, const float rgb[3]) {
    const std::string tex = gameTexture(tex_in);
    const std::string what = label + " (" + tex_in.substr(tex_in.rfind('/') + 1) + ")";
    if (tex.empty()) { j.notes.push_back(what + ": wears a bake whose record is gone"); return; }
    const std::string holder = bakeDecalHolder(j, mic, tex);
    if (holder.empty()) { j.notes.push_back(what + ": no material file from " + mic.substr(mic.rfind('/') + 1) + " up sets it"); return; }
    if (auto same = std::find_if(j.decals.begin(), j.decals.end(), [&](const BakeDecal& x) { return x.tex == tex && x.holder == holder; }); same != j.decals.end()) {
      if (std::memcmp(same->rgb, rgb, sizeof same->rgb) != 0)
        j.notes.push_back(what + ": " + holder.substr(holder.rfind('/') + 1) + " sets it for " + same->label + " too, so both show " + same->label + "'s color");
      return;
    }
    if (holder != mic)
      j.notes.push_back(what + ": set in " + holder.substr(holder.rfind('/') + 1) + ", a parent of " + mic.substr(mic.rfind('/') + 1) + ", so every material under it shows this color");
    BakeDecal d;
    d.label = label;
    d.kind = kind;
    d.tex = tex;
    d.holder = holder;
    std::memcpy(d.rgb, rgb, sizeof d.rgb);
    if (inFolder(holder, j.slot_dir) && bakeMicOf(j, holder)) d.dir = j.slot_dir;
    else if (!j.equip_dir.empty() && inFolder(holder, j.equip_dir) && bakeMicOf(j, holder)) { d.equip = true; d.dir = j.equip_dir; }
    else {
      std::string why;
      if (!bakeShare(j, holder, why)) { j.notes.push_back(what + ": " + why); return; }
      d.shared = shareScope(holder);
      d.dir = holder.substr(0, holder.rfind('/'));
    }
    const std::string name = tex.substr(tex.rfind('/') + 1);
    const std::filesystem::path pic = decalSource(j.chr, j.color, name, true, bake::perColorPath(tex));
    if (pic.empty() || !decodePng(pic, d.img) || !d.img.w) {
      j.notes.push_back(what + ": open it once in the editor in this color (its lines aren't read yet)");
      return;
    }
    for (size_t q = 0; q < static_cast<size_t>(d.img.w) * d.img.h; q++) {
      const uint8_t* c = &d.img.px[q * 4];
      d.smax = (std::max)(d.smax, 1.0f - static_cast<float>(c[0] + c[1] + c[2]) / 765.0f);
    }
    if (d.smax <= 0.05f) { j.notes.push_back(what + ": it has no lines to color"); return; }
    if (!pak_mount::readFile(gameFile(tex, ".uasset"), d.t.uasset) || !pak_mount::readFile(gameFile(tex, ".uexp"), d.t.uexp)) {
      j.notes.push_back(what + ": its texture couldn't be read");
      return;
    }
    pak_mount::readFile(gameFile(tex, ".ubulk"), d.t.ubulk);
    if (!d.shared.empty()) j.shared[d.shared].labels.push_back(label);
    j.decals.push_back(std::move(d));
  }

  std::string bakeLabel(const std::string& chr, const std::string& kind) {
    return poweredKind(kind) ? partLabel(chr, kind.substr(0, kind.size() - kPoweredTail.size())) + ", " + lookName(chr) : partLabel(chr, kind);
  }
  const std::string kEquipDest = "\x01";
#include "bake_output.inc"
  bool buildBake(BakeJob* j, std::vector<bake::PakFile>* collected) {
    std::map<std::string, std::vector<bake::PakFile>> out;
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> moves;
    std::vector<bake::PakFile>& files = out[""];
    std::vector<bake::PakFile>& files2 = out[kEquipDest];
    std::vector<std::pair<std::string, std::string>>& moved = moves[""];  // (game texture, our copy)
    std::vector<std::pair<std::string, std::string>>& moved2 = moves[kEquipDest];
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> decal_moves;
    auto lowered = [](std::string x) { for (char& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return x; };
    auto destOf = [](bool equip, const std::string& shared) { return equip ? kEquipDest : shared; };
    auto doneOf = [&](const std::string& d) -> std::vector<std::string>& { return d.empty() ? j->done : d == kEquipDest ? j->done2 : j->shared[d].done; };
    for (BakePart& bp : j->parts) {
      ExportPart& p = bp.gather;
      if (!p.worn) p.worn = prepareWorn(p.map, p.base, p.sss);
      if (!p.worn) { j->notes.push_back(bakeLabel(j->chr, bp.kind) + ": its colors couldn't be read"); continue; }
      Image ob, os;
      buildW(*p.worn, j->follow, p.ed, {}, ob, os);
      if (collected && p.paint) {
        paint::Canvas check;
        if (ob.w != os.w || ob.h != os.h || !check.load(*p.paint, ob.w, ob.h)) {
          j->error = bp.kind + " paint is damaged or a different size."; return false;
        }
      }
      paintOver(p.paint, ob, os);
      if (collected && std::none_of(bp.texs.begin(),bp.texs.end(),[](const BakeTex& t){return !t.base;}) &&
          os.px != p.worn->sss.px) {
        j->error = bp.kind + " has shadow edits but no shadow texture."; return false;
      }
      for (BakeTex& bt : bp.texs) {
        const Image& im = bt.base ? ob : os;
        const Image& was = bt.base ? p.worn->base : p.worn->sss;
        std::string why;
        if (!bt.tex.parse(why)) { j->notes.push_back(bakeLabel(j->chr, bp.kind) + ": " + bt.path + ": " + why); continue; }
        if (im.w != bt.tex.mips[0].w || im.h != bt.tex.mips[0].h) { j->notes.push_back(bakeLabel(j->chr, bp.kind) + ": the editor's picture isn't the texture's size"); continue; }
        const size_t enc = bake::writeImage(bt.tex, im.px, was.px, why);
        if (!why.empty()) { j->notes.push_back(bakeLabel(j->chr, bp.kind) + ": " + why); continue; }
        if (enc == 0) continue;  // (unchanged: the game's own stays)
        const std::string copy = copyPath(bp.equip ? j->equip_dir : j->slot_dir, bt.path);
        bake::Package pk;
        bake::Bytes a, e;
        if (!pk.parse(bt.tex.uasset, bt.tex.uexp, why) || !bake::renameTexture(pk, copy, a, e, why) || !bake::verifyPackage(a, e, why)) {
          j->notes.push_back(bakeLabel(j->chr, bp.kind) + ": " + why);
          continue;
        }
        auto& fl = bp.equip ? files2 : files;
        fl.push_back({pakName(copy, ".uasset"), std::move(a)});
        fl.push_back({pakName(copy, ".uexp"), std::move(e)});
        fl.push_back({pakName(copy, ".ubulk"), bt.tex.ubulk});
        (bp.equip ? moved2 : moved).push_back({bt.path, copy});
        (bp.equip ? j->moved2 : j->moved).push_back({bt.path, copy});
        (bp.equip ? j->done2 : j->done).push_back(bt.path.substr(bt.path.rfind('/') + 1) + " (" + std::to_string(enc) + " blocks)");
      }
      p.worn.reset();
    }
    for (BakeDecal& d : j->decals) {
      const std::string what = d.label + " (" + d.tex.substr(d.tex.rfind('/') + 1) + ")";
      std::string why;
      if (!d.t.parse(why)) { j->notes.push_back(what + ": " + why); continue; }
      if (d.img.w != d.t.mips[0].w || d.img.h != d.t.mips[0].h) { j->notes.push_back(what + ": the editor's picture of it isn't the texture's size"); continue; }
      const float T[3] = {std::clamp(d.rgb[0], 0.0f, 1.0f), std::clamp(d.rgb[1], 0.0f, 1.0f), std::clamp(d.rgb[2], 0.0f, 1.0f)};
      const Image tinted = decalTinted(d.img, d.smax, T);
      const size_t enc = bake::writeImage(d.t, tinted.px, d.img.px, why);
      if (!why.empty()) { j->notes.push_back(what + ": " + why); continue; }
      if (enc == 0) continue;
      std::string copy = copyPath(d.dir, d.tex);
      copy.insert(copy.rfind('/'), "_" + d.kind);
      bake::Package pk;
      bake::Bytes a, e;
      if (!pk.parse(d.t.uasset, d.t.uexp, why) || !bake::renameTexture(pk, copy, a, e, why) || !bake::verifyPackage(a, e, why)) {
        j->notes.push_back(what + ": " + why);
        continue;
      }
      const std::string dest = destOf(d.equip, d.shared);
      auto& fl = out[dest];
      fl.push_back({pakName(copy, ".uasset"), std::move(a)});
      fl.push_back({pakName(copy, ".uexp"), std::move(e)});
      fl.push_back({pakName(copy, ".ubulk"), d.t.ubulk});
      decal_moves[lowered(d.holder)].push_back({d.tex, copy});
      (dest.empty() ? j->moved : dest == kEquipDest ? j->moved2 : j->shared[dest].moved).push_back({d.tex, copy});
      doneOf(dest).push_back(what + " (" + std::to_string(enc) + " blocks)");
      d.img = Image{};
    }
    std::set<std::string> pic_copies;
    for (BakePic& bp : j->pics) {
      if (bp.vec >= j->vecs.size()) continue;
      BakeVec& v = j->vecs[bp.vec];
      const std::string what = v.label + " (" + bp.param + " on " + v.mic.substr(v.mic.rfind('/') + 1) + ")";
      std::string why;
      const std::string copy = matpics::pngCopyPath(v.mic, bp.src, bp.param, bp.hash);
      if (copy.empty()) { j->notes.push_back(what + ": no place for its picture"); continue; }
      if (!pic_copies.insert(copy).second) { v.tex = copy + "." + copy.substr(copy.rfind('/') + 1); continue; }
      if (!bp.t.parse(why)) { j->notes.push_back(what + ": " + why); continue; }
      const Image img = resized(bp.img, bp.t.mips[0].w, bp.t.mips[0].h);
      Image was = img;
      for (uint8_t& c : was.px) c = static_cast<uint8_t>(~c);
      const size_t enc = bake::writeImage(bp.t, img.px, was.px, why);
      if (!why.empty() || enc == 0) { j->notes.push_back(what + ": " + (why.empty() ? std::string("nothing was written") : why)); continue; }
      bake::Package pk;
      bake::Bytes a, e;
      if (!pk.parse(bp.t.uasset, bp.t.uexp, why) || !bake::renameTexture(pk, copy, a, e, why) || !bake::verifyPackage(a, e, why)) { j->notes.push_back(what + ": " + why); continue; }
      const BakeMic* bm = bakeMicOf(*j, v.mic);
      const std::string dest = bm ? destOf(bm->equip, bm->shared) : std::string();
      auto& fl = out[dest];
      fl.push_back({pakName(copy, ".uasset"), std::move(a)});
      fl.push_back({pakName(copy, ".uexp"), std::move(e)});
      fl.push_back({pakName(copy, ".ubulk"), bp.t.ubulk});
      (dest.empty() ? j->moved : dest == kEquipDest ? j->moved2 : j->shared[dest].moved).push_back({bp.src, copy});
      doneOf(dest).push_back(what + ": picture from the PNG " + bp.hash + ".png, " + std::to_string(img.w) + "x" + std::to_string(img.h) + " (" + std::to_string(enc) + " blocks)");
      v.tex = copy + "." + copy.substr(copy.rfind('/') + 1);
      bp.img = Image{};
    }
    std::map<std::string, bool> fx_copies;
    for (BakeFxPic& bp : j->fxpics) {
      if (bp.vec >= j->vecs.size()) continue;
      BakeVec& v = j->vecs[bp.vec];
      const std::string tname = bp.src.substr(bp.src.rfind('/') + 1);
      const std::string what = v.label + " on " + v.mic.substr(v.mic.rfind('/') + 1) + " (" + tname + ")";
      std::string why;
      char hex[8];
      snprintf(hex, sizeof hex, "%02x%02x%02x", static_cast<int>(std::lround(std::clamp(bp.rgb[0], 0.0f, 1.0f) * 255.0f)), static_cast<int>(std::lround(std::clamp(bp.rgb[1], 0.0f, 1.0f) * 255.0f)),
               static_cast<int>(std::lround(std::clamp(bp.rgb[2], 0.0f, 1.0f) * 255.0f)));
      std::string from;
      {
        const size_t s1 = bp.src.rfind('/'), s2 = s1 == std::string::npos || s1 == 0 ? std::string::npos : bp.src.rfind('/', s1 - 1),
                     s3 = s2 == std::string::npos || s2 == 0 ? std::string::npos : bp.src.rfind('/', s2 - 1);
        from = s3 == std::string::npos ? std::string("x") : bp.src.substr(s3 + 1, s1 - s3 - 1);
        for (char& c : from)
          if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) c = '_';
      }
      const std::string copy = v.mic.substr(0, v.mic.rfind('/')) + "/SL_baked/fx_" + hex + "_" + from + "/" + tname;
      if (auto made = fx_copies.find(copy); made != fx_copies.end()) {
        if (made->second) v.tex = copy + "." + tname;
        else j->notes.push_back(what + ": its recolored picture couldn't be made (see the note above for the same picture)");
        continue;
      }
      fx_copies[copy] = false;
      Image was;
      if (!texImage(bp.t, was, why)) { j->notes.push_back(what + ": " + why); continue; }
      const Image img = fxPicTinted(was, bp.rgb);
      const size_t enc = bake::writeImage(bp.t, img.px, was.px, why);
      if (!why.empty()) { j->notes.push_back(what + ": " + why); continue; }
      if (enc == 0) { j->notes.push_back(what + ": the picture has no color to change, so it stays the game's"); continue; }
      bake::Package pk;
      bake::Bytes a, e;
      if (!pk.parse(bp.t.uasset, bp.t.uexp, why) || !bake::renameTexture(pk, copy, a, e, why) || !bake::verifyPackage(a, e, why)) { j->notes.push_back(what + ": " + why); continue; }
      fx_copies[copy] = true;
      const BakeMic* bm = bakeMicOf(*j, v.mic);
      const std::string dest = bm ? destOf(bm->equip, bm->shared) : std::string();
      auto& fl = out[dest];
      fl.push_back({pakName(copy, ".uasset"), std::move(a)});
      fl.push_back({pakName(copy, ".uexp"), std::move(e)});
      if (!bp.t.ubulk.empty()) fl.push_back({pakName(copy, ".ubulk"), bp.t.ubulk});
      (dest.empty() ? j->moved : dest == kEquipDest ? j->moved2 : j->shared[dest].moved).push_back({bp.src, copy});
      doneOf(dest).push_back(what + ": recolored picture, " + std::to_string(img.w) + "x" + std::to_string(img.h) + " (" + std::to_string(enc) + " blocks)");
      v.tex = copy + "." + copy.substr(copy.rfind('/') + 1);
    }
    std::map<std::string, std::vector<float>> pal_slot, pal_01;
    auto paletteValues = [](const BakeMic& src, std::map<std::string, std::vector<float>>& to) {
      bake::Package pp;
      std::string w;
      std::vector<std::pair<std::string, std::vector<float>>> vals;
      if (!src.uasset.empty() && pp.parse(src.uasset, src.uexp, w) && bake::effectColorValues(pp, vals, w))
        for (auto& [l, v] : vals) to[l] = std::move(v);
    };
    if (!j->fx_own.empty()) { paletteValues(j->ptc, pal_slot); paletteValues(j->ptc01, pal_01); }
    // Every material of the slot folder that uses a moved texture points at the copy; the colors go in
    std::set<std::string> used, matched;
    bake::Prop model, tex_model;
    bool model_tried = false, has_model = false, tex_model_tried = false, has_tex_model = false;
    for (BakeMic& m : j->mics) {
      bake::Bytes a = m.uasset, e = m.uexp;
      bool changed = false;
      std::string why;
      bool ok = true;
      const std::string dest = destOf(m.equip, m.shared);
      const size_t done_before = doneOf(dest).size();
      for (const auto* mv : {&moves[dest], &decal_moves[lowered(m.path)]}) {
        const std::string key = mv == &moves[dest] ? dest : "\x02" + lowered(m.path);
        for (const auto& [from, to] : *mv) {
          if (!ok) break;
          bake::Package pk;
          if (!pk.parse(a, e, why)) { ok = false; break; }
          bool imports = false, already = false;
          for (const auto& imp : pk.imports) { imports |= pk.name(imp[5]) == from; already |= pk.name(imp[5]) == to; }
          if (already) used.insert(key + "\t" + from);
          if (!imports) continue;
          bake::Bytes a2, e2;
          if (!bake::repoint(pk, from, to, a2, e2, why)) { ok = false; break; }
          a.swap(a2); e.swap(e2);
          changed = true;
          used.insert(key + "\t" + from);
        }
      }
      for (const BakeVec& v : j->vecs) {
        if (!ok || _stricmp(v.mic.c_str(), m.path.c_str()) != 0) continue;
        matched.insert(v.mic + "\t" + v.param);
        if (isPicture(v.param)) {
          if (v.tex.empty()) continue;
          bake::Package pk;
          if (!pk.parse(a, e, why)) { ok = false; break; }
          if (!tex_model_tried) {
            tex_model_tried = true;
            for (const BakeMic& o : j->mics) {
              bake::Package mp;
              std::string w2;
              if (mp.parse(o.uasset, o.uexp, w2) && bake::textureListOf(mp, tex_model, w2)) { has_tex_model = true; break; }
            }
          }
          std::string how;
          bake::Bytes a2, e2;
          if (!bake::setTextureParam(pk, v.param.substr(1), v.tex, a2, e2, how, why, has_tex_model ? &tex_model : nullptr)) {
            j->notes.push_back(v.label + " (" + v.param.substr(1) + "): " + why);
            continue;
          }
          a.swap(a2); e.swap(e2);
          changed = true;
          const std::string mname = m.path.substr(m.path.rfind('/') + 1);
          doneOf(dest).push_back(v.label + " picture on " + mname + ": " + v.tex.substr(v.tex.rfind('/') + 1));
          j->pic_log.push_back("picture " + mname + " " + v.param.substr(1) + " -> " + v.tex + " (" + how + ")");
          continue;
        }
        bake::Package pk;
        if (!pk.parse(a, e, why)) { ok = false; break; }
        bake::Bytes a2, e2;
        bool added = false;
        const uint8_t zero[16] = {};
        if (!model_tried) {
          model_tried = true;
          for (const BakeMic& o : j->mics) {
            bake::Package mp;
            std::string w2;
            if (mp.parse(o.uasset, o.uexp, w2) && bake::numberListOf(mp, model, w2)) { has_model = true; break; }
          }
        }
        const bake::Prop* mdl = has_model ? &model : nullptr;
        const bool set_ok = isNumber(v.param) ? bake::setScalar(pk, v.param.substr(1), v.rgba[0], a2, e2, added, why, mdl)
                                              : bake::setVector(pk, v.param, v.rgba, zero, a2, e2, added, why, mdl);
        if (!set_ok) { j->notes.push_back(v.label + " (" + (isNumber(v.param) ? v.param.substr(1) : v.param) + "): " + why); continue; }
        a.swap(a2); e.swap(e2);
        changed = true;
        doneOf(dest).push_back(v.label + " on " + m.path.substr(m.path.rfind('/') + 1) + (added ? " (added)" : ""));
      }
      const std::string ename = m.path.substr(m.path.rfind('/') + 1);
      std::vector<bake::ColorModule> cms;
      bool cms_read = false;
      auto modules = [&]() -> bool {
        if (cms_read) return true;
        bake::Package pk;
        if (!pk.parse(a, e, why) || !bake::colorModules(pk, cms, why)) return false;
        cms_read = true;
        return true;
      };
      auto setValues = [&](const bake::ColorModule& c, const std::vector<float>& vals) {
        bake::Package pk;
        bake::Bytes a2, e2;
        if (!pk.parse(a, e, why) || !bake::setModuleValues(pk, c, vals, a2, e2, why)) return false;
        a.swap(a2); e.swap(e2);
        changed = true;
        return true;
      };
      for (const BakeMod& md : j->mods) {
        if (!ok || md.ps != m.path) continue;
        const std::string what = "captured color " + ename + " " + md.label;
        if (!modules()) { j->notes.push_back(what + ": " + why); break; }
        auto c = std::find_if(cms.begin(), cms.end(), [&](const bake::ColorModule& x) { return x.emitter == md.emitter && x.module == md.module; });
        if (c == cms.end()) { j->notes.push_back(what + ": the effect's file has no color module there"); continue; }
        if (c->fed && j->palette.count(c->byName)) {
          j->notes.push_back(what + ": the game fills it from the palette's " + c->byName + " when the effect loads, so a baked effect file can't hold it (set " + c->byName + " in Effect colors)");
          continue;
        }
        if (c->values.empty()) { j->notes.push_back(what + ": its color isn't a table in the effect's file"); continue; }
        if (!setValues(*c, bake::ratioed(c->values, md.rgb))) { j->notes.push_back(what + ": " + why); continue; }
        cms_read = false;
        doneOf(dest).push_back(what);
      }
      for (const BakeFxOwn& fo : j->fx_own) {
        if (!ok || fo.ps != m.path) continue;
        const std::string what = "effect color " + fo.label + "@" + fo.effect;
        auto ps = pal_slot.find(fo.label);
        if (ps == pal_slot.end() || ps->second.empty()) { j->notes.push_back(what + ": the slot's palette has no such color"); continue; }
        auto p1 = pal_01.find(fo.label);
        if (!modules()) { j->notes.push_back(what + ": " + why); continue; }
        int hits = 0;
        for (const bake::ColorModule& c : std::vector<bake::ColorModule>(cms)) {
          if (c.fed || c.values.size() != ps->second.size() || c.values.size() < 9) continue;
          const auto holds = [&](const std::vector<float>& pal) { return pal.size() == c.values.size() && std::equal(pal.begin(), pal.end() - 6, c.values.begin()); };
          if (!holds(ps->second) && (p1 == pal_01.end() || !holds(p1->second))) continue;
          if (!setValues(c, bake::ratioed(holds(ps->second) ? c.values : ps->second, fo.rgb))) { j->notes.push_back(what + ": " + why); continue; }
          hits++;
        }
        cms_read = false;
        if (!hits) { j->notes.push_back(what + ": none of " + fo.effect + "'s own modules holds this color in the game's file"); continue; }
        doneOf(dest).push_back(what + " (" + std::to_string(hits) + (hits == 1 ? " module)" : " modules)"));
      }
      if (!ok || (changed && !bake::verifyPackage(a, e, why))) {  // A material we can't write right: nothing is baked
        if (m.shared.empty()) { j->error = m.path + ": " + why; return false; }
        j->notes.push_back(ename + " (shared by every color): " + why + ", so it isn't baked");
        doneOf(dest).resize(done_before);
        continue;
      }
      if (!changed) continue;
      if (!m.in_all.empty() && m.shared.empty())
        doneOf(dest).push_back(ename + " (also in " + m.in_all + ": this slot's version is the one the game uses, so the All colors change to it no longer shows)");
      j->changed.push_back(m.path);
      out[dest].push_back({pakName(m.path, ".uasset"), std::move(a)});
      out[dest].push_back({pakName(m.path, ".uexp"), std::move(e)});
    }
    if (!j->fx.empty() || !j->ptc_moves.empty()) {  // The effect colors, into the slot's palette
      bake::Bytes a = j->ptc.uasset, e = j->ptc.uexp;
      std::string why;
      bool any = false;
      for (const auto& [from, to] : j->ptc_moves) {
        if (std::find(j->changed.begin(), j->changed.end(), to) == j->changed.end()) continue;
        bake::Package pk;
        bake::Bytes a2, e2;
        if (!pk.parse(a, e, why)) { j->error = "the effect palette: " + why; return false; }
        if (!bake::importsPackage(pk, from)) { j->notes.push_back(from.substr(from.rfind('/') + 1) + ": the slot's effect table doesn't use it"); continue; }
        if (!bake::repoint(pk, from, to, a2, e2, why)) { j->notes.push_back(from.substr(from.rfind('/') + 1) + ": " + why); continue; }
        a.swap(a2); e.swap(e2);
        any = true;
        j->done.push_back(from.substr(from.rfind('/') + 1) + " (this color's own copy)");
      }
      for (const BakeFx& f : j->fx) {
        bake::Package pk;
        bake::Bytes a2, e2;
        if (!pk.parse(a, e, why)) { j->error = "the effect palette: " + why; return false; }
        if (!bake::setEffectColor(pk, f.label, f.rgb, a2, e2, why)) { j->notes.push_back("effect color " + f.label + ": " + why); continue; }
        a.swap(a2); e.swap(e2);
        any = true;
        j->done.push_back("effect color " + f.label);
      }
      if (any) {
        if (!bake::verifyPackage(a, e, why)) { j->error = "the effect palette: " + why; return false; }
        files.push_back({pakName(j->ptc.path, ".uasset"), std::move(a)});
        files.push_back({pakName(j->ptc.path, ".uexp"), std::move(e)});
      }
    }
    for (const auto& [dest, mv] : moves)
      for (const auto& [from, to] : mv)
        if (!used.count(dest + "\t" + from)) j->notes.push_back(from.substr(from.rfind('/') + 1) + ": no material in the slot's folder uses it, so it doesn't show");
    for (const auto& [holder, mv] : decal_moves)
      for (const auto& [from, to] : mv)
        if (!used.count("\x02" + holder + "\t" + from)) j->notes.push_back(from.substr(from.rfind('/') + 1) + ": its decal material " + holder.substr(holder.rfind('/') + 1) + " wasn't pointed at the copy, so it doesn't show");
    for (const BakeVec& v : j->vecs)
      if (!matched.count(v.mic + "\t" + v.param)) j->notes.push_back(v.label + ": its material file " + v.mic + " isn't among the slot's");
    if (collected) {
      // No installed shared package, carry-over, backup, manifest or disk write.
      if (!j->notes.empty()) { j->error = j->notes.front(); return false; }
      const size_t old = collected->size();
      for (auto& group : out)
        for (auto& file : group.second) collected->push_back(std::move(file));
      if (old == collected->size()) { j->error = "No changed color files were generated."; return false; }
      return true;
    }
    return publishBake(j, out);
  }

  bool bakeWorker(BakeJob* j) {
    struct Count { ~Count() { g_encoding--; } } count;
    return buildBake(j, nullptr);
  }

  std::vector<std::string> bakeHeld(const BakeJob& j) {
    std::vector<std::string> out;
    auto add = [&](UObject* mic) {
      if (!mic) return;
      const std::string p = packageOf(mic);
      if (std::none_of(j.changed.begin(), j.changed.end(), [&](const std::string& c) { return _stricmp(c.c_str(), p.c_str()) == 0; })) return;
      const std::string n = p.substr(p.rfind('/') + 1);
      if (std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
    };
    for (const auto& [mic, mid] : g_mat_mid) if (mid) add(mic);
    for (UObject* m : g_mat_retired) add(parentOf(m));
    return out;
  }
  int bakeOrder() {  // Orders are assigned within the managed bake directory.
    if (!bakeRootOK()) return 0;
    int n = 1000;
    if (bakeFileOK(bakedDir()/"order.txt")) for (const auto& line : readLines(bakedDir()/"order.txt")) {
      if (!line.empty() && line.size()<=9 && line.find_first_not_of("0123456789")==std::string::npos)
        n=(std::max)(n,std::atoi(line.c_str()));
    }
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(bakedDir(),ec)) {
      std::string id;
      int order=0;
      auto p=e.path();
      if (p.extension()==".sig" || p.extension()==".txt" || p.extension()==".pending" || p.extension()==".unbake") p.replace_extension(".pak");
      // Reserve even an incomplete name to prevent reuse of an orphan marker.
      if (managedBakeName(p,id,order)) n=(std::max)(n,order);
    }
    return ec || n>=999999000 ? 0 : n+1;
  }

  bool isMaterialFile(const std::string& pkg) {
    bake::Bytes a;
    if (!pak_mount::readFile(gameFile(pkg, ".uasset"), a) || a.empty()) return false;
    bake::Package p;
    std::string why;
    const bake::Bytes tag{0xC1, 0x83, 0x2A, 0x9E};
    if (!p.parse(a, tag, why) || p.exports.size() != 1) return false;
    int32_t ci = 0;
    std::memcpy(&ci, p.exports[0].data(), 4);
    if (ci >= 0 || static_cast<size_t>(-ci - 1) >= p.imports.size()) return false;
    return p.name(p.imports[static_cast<size_t>(-ci - 1)][5]) == "MaterialInstanceConstant";
  }
  // The slot folder's material files, as the game ships them (game thread)
  bool bakeReadFolder(BakeJob& j, std::string& err) {
    const std::wstring dir = materialDir(j.chr, j.color);
    std::vector<std::wstring> files;
    if (!pak_mount::listDir(L"../../../RED/Content/" + dir.substr(6), files) || files.empty()) { err = "the slot's folder couldn't be listed"; return false; }
    const auto packages=findBakeSources(j, j.slot_dir, files);
    if (packages.empty()) { err="No readable slot files. Check the baked folder and combo_log.txt."; return false; }
    for (const auto& pkg:packages) {
      BakeMic m;
      m.path = pkg;
      const bool named = pkg.compare(pkg.rfind('/')+1,3,"MI_")==0;
      if (!named && !isMaterialFile(m.path)) continue;
      if (!gameOriginalPair(j, m.path, m.uasset, m.uexp, &err)) {
        if (!named && j.baked_sources.empty()) { j.notes.push_back(err); err.clear(); continue; }
        return false;
      }
      if (!named) COMBO_LOG("bake: " + m.path.substr(m.path.rfind('/') + 1) + " is a material of the slot's folder too (not named MI_)");
      j.mics.push_back(std::move(m));
    }
    std::map<std::string, std::map<std::string, std::string>> owners;
    for (BakeMic& m : j.mics) {
      const std::string scope = shareScope(m.path);
      auto l = owners.find(scope);
      if (l == owners.end()) {
        std::map<std::string, std::string> names;
        bool stale = false;
        {
          std::lock_guard<std::mutex> lk(g_bake_stale_m);
          stale = g_bake_stale.count(scope + "_" + kAllColors) > 0;
        }
        const std::filesystem::path pak = stale ? std::filesystem::path() : latestPak(scope + "_" + kAllColors);
        const std::filesystem::path manifest = pak.empty() ? std::filesystem::path() : std::filesystem::path(pak).replace_extension(".txt");
        if (!pak.empty() && !unbaked(manifest))
          for (const std::string& line : readLines(manifest)) {
            const size_t t2 = line.size() > 6 ? line.find('\t', 6) : std::string::npos;
            if (line.rfind("owner\t", 0) == 0 && t2 != std::string::npos) names[line.substr(6, t2 - 6)] = line.substr(t2 + 1);
          }
        l = owners.emplace(scope, std::move(names)).first;
      }
      const auto o = l->second.find(pakName(m.path, ".uasset"));
      if (o == l->second.end()) continue;
      const size_t slash = o->second.find('/');
      std::string who = slash == std::string::npos ? o->second : slotLabel(o->second.substr(slash + 1, 7));
      m.in_all = scope + " " + slotLabel(kAllColors) + " (baked from " + who + ")";
    }
    return true;
  }
  std::filesystem::path bakeMapFile(const std::string& chr);
  bool bakeReadEquip(BakeJob& j, std::string& err) {
    const std::wstring dir = materialDir(j.equip_chr, "Color01");
    std::vector<std::wstring> files;
    if (!pak_mount::listDir(L"../../../RED/Content/" + dir.substr(6), files) || files.empty()) { err = "its folder couldn't be listed"; return false; }
    std::vector<BakeMic> got;
    const auto packages=findBakeSources(j, j.equip_dir, files);
    if (packages.empty()) { err="No readable equipment files. Check the baked folder and combo_log.txt."; return false; }
    for (const auto& pkg:packages) {
      BakeMic m;
      m.equip = true;
      m.path = pkg;
      const bool named = pkg.compare(pkg.rfind('/')+1,3,"MI_")==0;
      if (!named && !isMaterialFile(m.path)) continue;
      if (!gameOriginalPair(j, m.path, m.uasset, m.uexp, &err)) {
        if (!named && j.baked_sources.empty()) { j.notes.push_back(err); err.clear(); continue; }
        return false;
      }
      got.push_back(std::move(m));
    }
    for (BakeMic& m : got) j.mics.push_back(std::move(m));
    return true;
  }
  bool matDefaultOf(const std::string& chr, const std::string& color, const std::string& name, const std::string& param, float out[4]) {
    const std::string head = "matc\t" + color + "\t" + name + "\t" + param + "\t";
    for (const std::string& l : readLines(bakeMapFile(chr))) {
      if (l.rfind(head, 0) != 0) continue;
      std::istringstream v(l.substr(head.size()));
      if (v >> out[0] >> out[1] >> out[2] >> out[3]) return true;
    }
    return false;
  }
  void writeBakeMap(const std::string& chr, const std::vector<std::string>& keep) {
    std::error_code ec;
    const std::filesystem::path file = bakeMapFile(chr), tmp = withSuffix(file, ".new");
    std::filesystem::create_directories(file.parent_path(), ec);
    bool ok;
    {
      std::ofstream f(tmp, std::ios::trunc);
      f << "# StriveLabs: what each part of " << chr << " is drawn from, for baking (written when the editor has it open)\n";
      for (const std::string& l : keep) if (!l.empty() && l[0] != '#') f << l << "\n";
      f.flush();
      ok = f.good();
    }
    if (ok) std::filesystem::rename(tmp, file, ec);
    else std::filesystem::remove(tmp, ec);
  }
  void recordMatDefault(const std::string& chr, const std::string& color, const std::string& name, const std::string& param, const float v[4]) {
    const std::string head = "matc\t" + color + "\t" + name + "\t" + param + "\t";
    char b[96];
    snprintf(b, sizeof b, "%.9g %.9g %.9g %.9g", v[0], v[1], v[2], v[3]);
    std::vector<std::string> keep;
    for (const std::string& l : readLines(bakeMapFile(chr))) {
      if (l.rfind(head, 0) != 0) { keep.push_back(l); continue; }
      if (l == head + b) return;
    }
    keep.push_back(head + b);
    writeBakeMap(chr, keep);
  }
  void bakePaletteLabels(BakeJob& j) {
    if (!j.palette.empty()) return;
    BakeMic p;
    const std::string path = j.slot_dir + "/PTCColorAndMaterial";
    bake::Package pk;
    std::string why;
    std::vector<std::pair<std::string, std::vector<float>>> vals;
    if (gameOriginalPair(j, path, p.uasset, p.uexp) && pk.parse(p.uasset, p.uexp, why) && bake::effectColorValues(pk, vals, why))
      for (const auto& [l, v] : vals) j.palette.insert(l);
  }
  void bakeAddMatColors(BakeJob& j, const std::string& slot) {
    for (const std::string& l : readLines(capFile(slot))) {
      const size_t t1 = l.find('\t'), t2 = t1 == std::string::npos ? t1 : l.find('\t', t1 + 1);
      if (t2 == std::string::npos) continue;
      float rgb[3] = {};
      std::istringstream in(l.substr(t2 + 1));
      if (!(in >> rgb[0] >> rgb[1] >> rgb[2])) continue;
      const std::string path = l.substr(0, t1);
      const size_t slash = path.rfind('/'), dot = path.rfind('.');
      if (slash == std::string::npos || dot == std::string::npos || dot < slash) { j.notes.push_back("captured effect color " + path + ": not a path to an object"); continue; }
      const std::string pkg = path.substr(0, dot), name = pkg.substr(slash + 1);
      if (!j.allow_shared && !j.project && (l[t1 + 1] != '@' || !inFolder(pkg, j.slot_dir))) {
        j.skipped_shared = true;
        j.notes.push_back(name + " " + l.substr(t1 + 1, t2 - t1 - 1) + " (shared across colors, kept in Training)");
        continue;
      }
      std::string why;
      if (l[t1 + 1] != '@') {
        const int index = std::atoi(l.c_str() + t1 + 1);
        BakeMod md;
        md.ps = pkg;
        md.emitter = index / 100;
        md.module = index % 100;
        md.label = "emitter " + std::to_string(md.emitter + 1) + ", module " + std::to_string(md.module + 1);
        std::memcpy(md.rgb, rgb, sizeof md.rgb);
        if (!bakeShare(j, pkg, why)) { j.notes.push_back("captured effect color " + name + " " + md.label + ": " + why); continue; }
        j.shared[shareScope(pkg)].labels.push_back("Captured colors of " + name);
        j.mods.push_back(md);
        bakePaletteLabels(j);
        continue;
      }
      const std::string param = l.substr(t1 + 2, t2 - t1 - 2);
      const bool own = pkg == j.slot_dir + "/" + name;
      if (isFxPicParam(param)) {
        const std::string raw = param.substr(kFxPicParam.size()), what = "Effect picture " + raw + " on " + name;
        const FxPic* fp = fxPicOfPackage(pkg, raw);
        if (!fp) { j.notes.push_back(what + ": not in the table of effect pictures (atlas/fxpictures.txt)"); continue; }
        if (!own) {
          if (!bakeShare(j, pkg, why)) { j.notes.push_back(what + ": " + why); continue; }
          j.shared[shareScope(pkg)].labels.push_back(what);
        }
        BakeFxPic b;
        b.src = fp->tex;
        b.param = raw;
        std::memcpy(b.rgb, rgb, sizeof b.rgb);
        if (!pak_mount::readFile(gameFile(b.src, ".uasset"), b.t.uasset) || !pak_mount::readFile(gameFile(b.src, ".uexp"), b.t.uexp)) {
          j.notes.push_back(what + ": its picture (" + b.src + ") couldn't be read");
          continue;
        }
        pak_mount::readFile(gameFile(b.src, ".ubulk"), b.t.ubulk);
        BakeVec bv{pkg, "$" + raw, "Effect picture " + raw, {}};
        auto at = std::find_if(j.vecs.begin(), j.vecs.end(), [&](const BakeVec& x) { return x.mic == bv.mic && x.param == bv.param; });
        if (at != j.vecs.end()) {
          if (j.project) j.notes.push_back(what + " is set by multiple edits.");
          continue;
        }
        j.vecs.push_back(bv);
        b.vec = j.vecs.size() - 1;
        j.fxpics.push_back(std::move(b));
        continue;
      }
      float orig[4] = {};
      if (bakeFileVector(j, pkg, param, orig)) {
      } else if (own) {
        UObject* mic = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, wide(path).c_str());
        const bool baked = g_baked_slots.count(slot) != 0;
        if (baked && matDefaultOf(j.chr, j.color, name, param, orig)) {
        } else if (isMatInstance(mic) && effDefault(mic, param, orig)) {
          if (!j.project && !baked) recordMatDefault(j.chr, j.color, name, param, orig);
        } else if (!matDefaultOf(j.chr, j.color, name, param, orig)) {
          j.notes.push_back(name + " " + param + ": the game's own value isn't known yet (bake this color once with the character on stage)");
          continue;
        }
      } else if (UObject* live = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, wide(path).c_str()); live && isMatInstance(live) && effDefault(live, param, orig)) {
      } else {
        j.notes.push_back(name + " " + param + ": the game's own value isn't in its file or its parents' (only its base material has it)");
        continue;
      }
      if (!own) {
        if (!bakeShare(j, pkg, why)) { j.notes.push_back(name + " " + param + ": " + why); continue; }
        j.shared[shareScope(pkg)].labels.push_back("Effect color " + param + " on " + name);
      }
      const std::vector<float> v = ratioed(std::vector<float>{orig[0], orig[1], orig[2]}, rgb);
      BakeVec bv{pkg, param, "Effect color " + param, {v[0], v[1], v[2], orig[3]}};
      if (std::none_of(j.vecs.begin(), j.vecs.end(), [&](const BakeVec& x) { return x.mic == bv.mic && x.param == bv.param; })) j.vecs.push_back(bv);
      else if (j.project) j.notes.push_back(name + " " + param + " is set by multiple edits.");
    }
  }
  std::string effectPackage(const std::string& chr, const std::string& effect);
  bool gatherPart(const Target& o, ExportPart& p);
  bool gatherBakePart(BakeJob& j, const Target& o, ExportPart& p) {
    if (!j.project) return gatherPart(o, p);
    const auto& saved = j.project->at(kindOf(o));
    p.kind = o.kind;
    if (!saved.paint && saved.regions.empty()) return true; // material parameters only
    const auto cache = g_dir / "cache" / o.chr;
    const auto key = mapKey(o);
    const auto prefix = prefixOf(srcOf(o), o.kind);
    p.base = cache / (prefix + "_BaseMap.png");
    p.sss = cache / (prefix + "_SssMap.png");
    if (auto m = g_maps.find(key); m != g_maps.end()) p.map = m->second;
    else {
      // Do not migrate saves, populate editor caches or read a pending recovery.
      const auto own = ownOfKey(key);
      const auto mf = own.empty() ? cache / ("map_" + o.kind + ".bin") : cache / "own" / ("map_" + own + ".bin");
      if (!own.empty() && (!std::filesystem::exists(mf) || std::filesystem::last_write_time(mf) < std::filesystem::last_write_time(p.base) ||
                           std::filesystem::last_write_time(mf) < std::filesystem::last_write_time(p.sss))) return false;
      p.map = readMapFile(mf);
      if (!p.map || p.map->prefixes != cachedPrefixes(o.chr, o.kind)) return false;
      withFixes(cache, o.kind, own, *p.map, false);
    }
    if (!p.map || p.map->regions <= 0 || !std::filesystem::exists(p.base) || !std::filesystem::exists(p.sss)) return false;
    const auto& m = *p.map;
    p.ed.resize(m.regions);
    p.paint = saved.paint;
    for (const auto& [r,e] : saved.regions) {
      if (r < 0 || r >= m.regions || saved.stamp != stampOf(m) ||
          (r >= m.major && saved.minors != minorsLine(m)) || (r >= m.pieces && saved.blobs != blobsLine(m))) {
        j.notes.push_back(o.kind + " uses a different region map. Open the slot and save its colors again.");
        return false;
      }
      p.ed[r] = e;
    }
    return true;
  }

  void bakeAddPowered(BakeJob& j, Target x, const std::string paths[2], std::map<std::string, std::string>& texs_taken, const std::map<std::string, std::string>& copies) {
    const std::string label = partLabel(x.chr, x.kind) + ", " + lookName(x.chr);
    x.kind += kPoweredTail;
    x.look_p = false;
    std::error_code ec;
    BakePart bp;
    bp.kind = x.kind;
    if (!gatherBakePart(j, x, bp.gather)) {
      if (std::filesystem::exists(editsFile(x), ec) || std::filesystem::exists(paintFile(x), ec)) j.notes.push_back(label + ": not ready (open its Powered up look once in the editor)");
      return;
    }
    const bool edited = std::any_of(bp.gather.ed.begin(), bp.gather.ed.end(), [](const Edit& e) { return e.has_lit || e.has_shadow; }) ||
                        (bp.gather.paint && !bp.gather.paint->empty());
    if (!edited) return;
    for (int m = 0; m < 2; m++) {
      BakeTex bt;
      bt.base = m == 0;
      bt.path = paths[m];
      if (bt.path.empty()) {
        if (bt.base) { j.notes.push_back(label + ": its textures weren't found on its material"); return; }
        continue;
      }
      if (!resolveBakedTexture(j,bt.path,copies)) return;
      if (auto taken = texs_taken.find(bt.path); taken != texs_taken.end()) {
        j.notes.push_back(label + ": " + bt.path.substr(bt.path.rfind('/') + 1) + " is " + taken->second + "'s texture too, baked from " + taken->second + "'s colors");
        continue;
      }
      if (bt.path.rfind("/Game/", 0) != 0 || !pak_mount::readFile(gameFile(bt.path, ".uasset"), bt.tex.uasset) ||
          !pak_mount::readFile(gameFile(bt.path, ".uexp"), bt.tex.uexp)) { j.notes.push_back(label + ": its textures couldn't be read"); return; }
      texs_taken[bt.path] = label;
      pak_mount::readFile(gameFile(bt.path, ".ubulk"), bt.tex.ubulk);
      bp.texs.push_back(std::move(bt));
    }
    if (!bp.texs.empty()) j.parts.push_back(std::move(bp));
  }
  // The saved effect colors ("label<TAB>r g b"); "label@effect" is an effect's own, in an effect every slot uses
  void bakeAddFx(BakeJob& j, const std::string& slot) {
    for (const std::string& l : readLines(fxFile(j.chr, j.color))) {
      const size_t tab = l.find('\t');
      if (tab == std::string::npos) continue;
      const std::string label = l.substr(0, tab);
      BakeFx f{label, {}};
      std::istringstream v(l.substr(tab + 1));
      if (!(v >> f.rgb[0] >> f.rgb[1] >> f.rgb[2])) continue;
      if (const size_t at = label.find('@'); at != std::string::npos) {
        BakeFxOwn fo;
        fo.label = label.substr(0, at);
        fo.effect = label.substr(at + 1);
        std::memcpy(fo.rgb, f.rgb, sizeof fo.rgb);
        fo.ps = effectPackage(j.chr, fo.effect);
        std::string why;
        if (fo.ps.empty()) { j.notes.push_back("effect color " + label + ": which file " + fo.effect + " is isn't known yet (open this color's Effect colors once while it has played)"); continue; }
        if (!bakeShare(j, fo.ps, why)) { j.notes.push_back("effect color " + label + ": " + why); continue; }
        j.shared[shareScope(fo.ps)].labels.push_back("Effect color " + label);
        j.fx_own.push_back(fo);
        continue;
      }
      j.fx.push_back(f);
      // (Effects whose modules hold this color's values take it from the slot's palette when they load, e.g. Tyrant Rave,
      // Volcanic Viper's ash and Heavy Mob Cemetery)
    }
    bakeAddMatColors(j, slot);
    if (!j.fx.empty() || !j.fx_own.empty()) {
      j.ptc.path = j.slot_dir + "/PTCColorAndMaterial";
      if (!gameOriginalPair(j, j.ptc.path, j.ptc.uasset, j.ptc.uexp)) {
        j.notes.push_back("effect colors: the game's own palette isn't known");
        j.fx.clear();
        j.fx_own.clear();
      }
    }
    if (!j.fx_own.empty()) {
      j.ptc01.path = narrow(materialDir(j.chr, "Color01")) + "/PTCColorAndMaterial";
      if (j.color == "Color01") j.ptc01 = j.ptc;
      else if (!gameOriginalPair(j, j.ptc01.path, j.ptc01.uasset, j.ptc01.uexp)) j.ptc01 = BakeMic{};
    }
  }
  bool bakeOutsideMic(BakeJob& j, const std::string& mic, const std::string& label) {
    if (mic.empty() || mic.rfind(j.slot_dir + "/", 0) == 0 || mic.find("/Material/Color") != std::string::npos) return true;
    for (const auto& [from, to] : j.ptc_moves) if (from == mic) return true;
    if (j.ptc.uasset.empty()) {
      j.ptc.path = j.slot_dir + "/PTCColorAndMaterial";
      if (!gameOriginalPair(j, j.ptc.path, j.ptc.uasset, j.ptc.uexp)) {
        j.ptc = BakeMic{};
        j.notes.push_back(label + ": the game's own effect table isn't known");
        return false;
      }
    }
    BakeMic m;
    bake::Package pk;
    std::string why;
    m.path = copyPath(j.slot_dir, mic);
    bake::Bytes a, e;
    if (!pak_mount::readFile(gameFile(mic, ".uasset"), a) || !pak_mount::readFile(gameFile(mic, ".uexp"), e) || !pk.parse(a, e, why) ||
        !bake::renameTexture(pk, m.path, m.uasset, m.uexp, why) || !bake::verifyPackage(m.uasset, m.uexp, why)) {
      j.notes.push_back(label + ": its material " + mic.substr(mic.rfind('/') + 1) + " couldn't be copied for this color" + (why.empty() ? std::string() : " (" + why + ")"));
      return false;
    }
    j.mics.push_back(std::move(m));
    j.ptc_moves.push_back({mic, copyPath(j.slot_dir, mic)});
    return true;
  }
  bool unbaked(const std::filesystem::path& manifest);
  std::filesystem::path latestPak(const std::string& stem) {
    std::filesystem::path found;
    int latest = 0;
    std::error_code ec;
    if (!bakeRootOK()) return {};
    for (const auto& e : std::filesystem::directory_iterator(bakedDir(), ec)) {
      std::string key;
      int order = 0;
      if (managedBake(e.path(),key,order) && key==stem && order>latest) {
        found = e.path();
        latest = order;
      }
    }
    return ec ? std::filesystem::path{} : found;
  }
  template <class Gone> void bakeEraseVecs(BakeJob& j, Gone gone) {
    const size_t none = static_cast<size_t>(-1);
    std::vector<size_t> to(j.vecs.size(), none);
    size_t n = 0;
    for (size_t i = 0; i < j.vecs.size(); i++) if (!gone(j.vecs[i])) to[i] = n++;
    j.pics.erase(std::remove_if(j.pics.begin(), j.pics.end(), [&](const BakePic& p) { return p.vec >= to.size() || to[p.vec] == none; }), j.pics.end());
    for (BakePic& p : j.pics) p.vec = to[p.vec];
    j.fxpics.erase(std::remove_if(j.fxpics.begin(), j.fxpics.end(), [&](const BakeFxPic& p) { return p.vec >= to.size() || to[p.vec] == none; }), j.fxpics.end());
    for (BakeFxPic& p : j.fxpics) p.vec = to[p.vec];
    j.vecs.erase(std::remove_if(j.vecs.begin(), j.vecs.end(), gone), j.vecs.end());
  }
  void bakeDropScope(BakeJob& j, const std::string& scope, const std::string& why) {
    std::set<std::string> gone;
    for (const BakeMic& m : j.mics) if (m.shared == scope) gone.insert(m.path);
    j.mics.erase(std::remove_if(j.mics.begin(), j.mics.end(), [&](const BakeMic& m) { return m.shared == scope; }), j.mics.end());
    bakeEraseVecs(j, [&](const BakeVec& v) { return gone.count(v.mic) > 0; });
    j.mods.erase(std::remove_if(j.mods.begin(), j.mods.end(), [&](const BakeMod& v) { return gone.count(v.ps) > 0; }), j.mods.end());
    j.fx_own.erase(std::remove_if(j.fx_own.begin(), j.fx_own.end(), [&](const BakeFxOwn& v) { return gone.count(v.ps) > 0; }), j.fx_own.end());
    j.decals.erase(std::remove_if(j.decals.begin(), j.decals.end(), [&](const BakeDecal& d) { return d.shared == scope; }), j.decals.end());
    j.notes.push_back(scope + " " + slotLabel(kAllColors) + ": " + why + ", so its shared files aren't baked this time");
    j.shared.erase(scope);
  }
  void bakeShareCarry(BakeJob& j) {
    const std::string me = bake::shareOwner(j.chr, j.color, j.only);
    std::error_code ec;
    std::set<std::string> scopes;
    for (const auto& e : std::filesystem::directory_iterator(bakedDir(), ec)) {
      std::string key;
      int order=0;
      if (managedBake(e.path(),key,order) && key.ends_with("_"+kAllColors)) scopes.insert(key.substr(0,key.rfind('_')));
    }
    for (const std::string& scope : scopes) {
      if (j.shared.count(scope)) continue;
      const std::filesystem::path pak = latestPak(scope + "_" + kAllColors);
      if (!pak.empty() && !bake::shareMine(readLines(std::filesystem::path(pak).replace_extension(".txt")), me).empty()) j.shared[scope];
    }
    std::vector<std::pair<std::string, std::string>> broken;
    for (auto& [scope, s] : j.shared) {
      const std::filesystem::path pak = latestPak(scope + "_" + kAllColors);
      if (pak.empty()) continue;
      const std::filesystem::path manifest = std::filesystem::path(pak).replace_extension(".txt");
      if (unbaked(manifest)) continue;
      const std::vector<std::string> lines = readLines(manifest);
      bool stale = false;
      {
        std::lock_guard<std::mutex> lk(g_bake_stale_m);
        stale = g_bake_stale.count(scope + "_" + kAllColors) > 0;
      }
      if (stale) {
        std::string who;
        for (const std::string& o : bake::shareOthers(lines, me)) who += (who.empty() ? "" : ", ") + o;
        if (!who.empty())
          j.notes.push_back(scope + " " + slotLabel(kAllColors) + ": its last bake is from before a game update, so what " + who +
                            " baked into it is gone with it (bake those again)");
        continue;
      }
      s.prev = pak;
      s.prev_manifest = lines;
      for (const std::string& name : bake::shareMine(lines, me)) {
        if (name.rfind("RED/Content/", 0) != 0) continue;
        const size_t dot = name.rfind('.');
        if (dot == std::string::npos || dot < 12) continue;
        const std::string pkg = "/Game/" + name.substr(12, dot - 12), ext = name.substr(dot);
        bake::PakFile b{name, {}};
        if (!bakeOriginalFile(j, pkg, ext, b.data)) { broken.push_back({scope, "the game's own " + pkg.substr(pkg.rfind('/') + 1) + " isn't known"}); break; }
        s.back.push_back(std::move(b));
      }
    }
    for (const auto& [scope, why] : broken) bakeDropScope(j, scope, why);
  }
  std::deque<std::pair<std::string, std::string>> g_bake_queue;
  std::vector<std::string> g_bake_all_ok, g_bake_all_not;
  std::vector<std::string> g_bake_all_notice;
  bool g_bake_all = false;
  int g_bake_project = 0;
  bool pendingUnbake(const std::filesystem::path& pak);
  // The job onto a worker (it becomes g_bake); false if there's no thread
  bool bakeLaunch(std::unique_ptr<BakeJob> j) {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    j->sig = (std::filesystem::path(exe).parent_path().parent_path().parent_path() / "Content" / "Paks" / "pakchunk0-WindowsNoEditor.sig").wstring();
    const auto current = latestPak(j->chr + "_" + j->color);
    if (pendingUnbake(current)) {
      g_status = "Removal is pending for this color. Undo unbake or restart first.";
      if (g_bake_all) g_bake_all_not.push_back(j->chr + " " + j->color + " is marked for removal.");
      return true;
    }
    const int order = bakeOrder();
    if (!order) {
      g_status="Could not reserve a safe filename in the baked folder. Nothing was written.";
      if (g_bake_all) g_bake_all_not.push_back(j->chr+" "+j->color+" could not be saved.");
      return true;
    }
    j->pak = bakedDir() / (j->chr + "_" + j->color + "_" + std::to_string(order) + ".pak");
    if (j->allow_shared) {
      if (!j->equip_chr.empty()) j->pak2 = bakedDir() / (j->equip_chr + "_Color01_" + std::to_string(order + 1) + ".pak");
      try { bakeShareCarry(*j); } catch (...) { for (auto it = j->shared.begin(); it != j->shared.end();) { const std::string sc = it->first; ++it; bakeDropScope(*j, sc, "its last bake couldn't be read"); } }
      for (const auto& [scope, unused] : j->shared) {
        if (pendingUnbake(latestPak(scope + "_" + kAllColors))) {
          g_status = "A shared bake is marked for removal. Undo unbake or restart first.";
          return true;
        }
      }
      if (!j->equip_chr.empty() && pendingUnbake(latestPak(j->equip_chr + "_Color01"))) {
        g_status = "The weapon bake is marked for removal. Undo unbake or restart first.";
        return true;
      }
      int k = order + 2;
      for (auto& [scope, s] : j->shared) { s.order = k; s.pak = bakedDir() / (scope + "_" + kAllColors + "_" + std::to_string(k) + ".pak"); k++; }
    }
    g_encoding++;
    try { j->job = std::async(std::launch::async, bakeWorker, j.get()); }
    catch (...) { g_encoding--; return false; }
    COMBO_LOG("bake: " + j->chr + " " + j->color + ": " + std::to_string(j->parts.size()) + " parts, " + std::to_string(j->vecs.size()) + " material colors, " +
              std::to_string(j->fx.size()) + " effect colors, " + std::to_string(j->mics.size()) + " material files in its folder");
    g_status = "Baking " + j->chr + " " + j->color + "...";
    g_bake = std::move(j);
    g_view_dirty = true;
    return true;
  }

  std::set<std::string> savedKinds(const std::string& chr, const std::string& color, bool powered);
  void bakeStart(const Target& t, bool allow_shared) {  // Game thread
    if (g_bake || g_export || g_encoding != 0) { g_status = "Busy with an export, bake or picture. Try again in a moment."; return; }
    if (!pak_mount::found()) { g_status = "Can't bake: the game's pak mount wasn't found (see combo_log.txt)."; return; }
    if (!g_unsaved.empty() || !g_unsaved_slots.empty() || g_vec_unsaved || g_cap_unsaved || !g_cap_restore.empty()) { g_status = "Save first: the bake takes the saved recolor."; return; }
    const ULONGLONG t0 = GetTickCount64();
    const std::string slot = t.chr + "/" + t.color;
    auto j = std::make_unique<BakeJob>();
    j->allow_shared = allow_shared;
    j->chr = t.chr;
    j->color = t.color;
    j->follow = g_follow;
    j->slot_dir = narrow(materialDir(t.chr, t.color));
    {
      std::string err;
      if (!bakeReadFolder(*j, err)) {
        g_status = "Can't bake: " + err;
        COMBO_LOG("bake: " + slot + " stopped before writing. " + err);
        showBakeResult(false, "Not baked: " + slotLabel(t.color), {}, {err}, "Your saves and existing paks are unchanged.");
        return;
      }
    }
    // each part with a saved edit or paint: its two textures, read from the game
    std::set<std::string> kinds;
    std::map<std::string, std::string> texs_taken;  // game texture -> the part it's baked from
    const std::map<std::string, std::string> copies = bakedCopies(t.chr, t.color);
    std::map<std::string, std::string> equip_copies;
    for (const Target& o : g_targets) {
      if (o.chr != t.chr || o.color != t.color || !kinds.insert(o.kind).second) continue;
      BakePart bp;
      bp.kind = o.kind;
      bp.equip = !equipOf(o.kind).empty();
      if (bp.equip && !allow_shared) {
        if (savedKinds(t.chr, t.color, false).count(o.kind)) {
          j->skipped_shared = true;
          j->notes.push_back(partLabel(o.chr, o.kind) + " (shared weapon skin, kept in Training)");
        }
        continue;
      }
      const std::string echr = bp.equip ? codeOf(o.chr) + "_E" + equipOf(o.kind) : std::string();
      if (bp.equip && !j->equip_chr.empty() && j->equip_chr != echr) {
        j->notes.push_back(partLabel(o.chr, o.kind) + ": another weapon skin is baked with this slot (bake again with only this one equipped)");
        continue;
      }
      const auto setupEquip = [&]() {
        if (!j->equip_chr.empty()) return true;
        j->equip_chr = echr;
        j->equip_dir = narrow(materialDir(j->equip_chr, "Color01"));
        j->equip_label = partLabel(o.chr, o.kind);
        equip_copies = bakedCopies(j->equip_chr, "Color01");
        std::string err;
        if (bakeReadEquip(*j, err)) return true;
        j->notes.push_back(j->equip_label + ": " + err);
        j->equip_chr.clear();
        j->equip_dir.clear();
        return false;
      };
      const std::vector<VecGroup> rows = g_vecs_for == partKey(o) ? g_vecs : vecsOf(o);
      const auto addVecs = [&]() {
        for (const VecGroup& g : rows) {
          if (!g.edited) continue;
          for (size_t i = 0; i < g.mids.size(); i++) {
            UObject* m = g.mids[i];
            UObject* src = isDynamic(m) ? parentOf(m) : m;
            if (g.label == kDecalLabel) {
              auto d = g_decal_of.find(m);
              if (d == g_decal_of.end() || !d->second.first) { j->notes.push_back(partLabel(o.chr, o.kind) + ": " + kDecalLabel + ": its decal texture wasn't found"); continue; }
              bakeAddDecal(*j, o.kind, partLabel(o.chr, o.kind) + " " + kDecalLabel, packageOf(d->second.first), packageOf(src), g.cur);
              continue;
            }
            if (isPicture(g.paramOf(i))) {
              auto s = g_pic_live.find({m, g.paramOf(i).substr(1)});
              bakeAddPicture(*j, g.label, s == g_pic_live.end() ? packageOf(src) : s->second.mic_pkg, g.paramOf(i).substr(1), g.cur);
              continue;
            }
            bakeAddVec(*j, g.label, packageOf(src), g.paramOf(i), g.cur);
          }
        }
        if (std::none_of(rows.begin(), rows.end(), [](const VecGroup& g) { return g.label == kDecalLabel; })) {
          std::map<std::string, std::array<float, 4>> saved;
          for (const std::string& l : readLines(editsFile(o))) readVecLine(l, saved);
          if (auto d = saved.find(kDecalLabel); d != saved.end() &&
              !bakeMapDecals(*j, o.kind, bp.equip ? j->equip_dir : j->slot_dir, partLabel(o.chr, o.kind) + " " + kDecalLabel, d->second.data()))
            j->notes.push_back(partLabel(o.chr, o.kind) + " " + kDecalLabel + ": show " + partLabel(o.chr, o.kind) + " once in the editor (its decal isn't known yet)");
        }
      };
      const bool ready = gatherPart(o, bp.gather);
      const bool edited = ready && (std::any_of(bp.gather.ed.begin(), bp.gather.ed.end(), [](const Edit& e) { return e.has_lit || e.has_shadow; }) ||
                                    (bp.gather.paint && !bp.gather.paint->empty()));
      if (!edited) {
        if (!ready && !o.no_part) j->notes.push_back(partLabel(o.chr, o.kind) + ": not ready (open it once)");
        const bool any_row = std::any_of(rows.begin(), rows.end(), [](const VecGroup& g) { return g.edited; }) || [&]() {
          std::map<std::string, std::array<float, 4>> saved;
          for (const std::string& l : readLines(editsFile(o))) readVecLine(l, saved);
          return saved.count(kDecalLabel) > 0;
        }();
        if (bp.equip && any_row && !setupEquip()) continue;
        addVecs();
        continue;
      }
      if (bp.equip && !setupEquip()) continue;
      std::string n, k;
      UObject* mic = partMic(o);
      if (!mic) { j->notes.push_back(partLabel(o.chr, o.kind) + ": its color material wasn't found"); continue; }
      bool ok = true, said = false;
      for (const char* param : {"BaseMap", "SssMap"}) {
        BakeTex bt;
        bt.base = std::strcmp(param, "BaseMap") == 0;
        bt.path = packageOf(micTexture(mic, param));
        if (bt.path.empty() && !bt.base) continue;  // (a part with no shadow texture of its own)
        if (!resolveBakedTexture(*j,bt.path,bp.equip ? equip_copies : copies)) { said=true; ok=false; break; }
        if (auto taken = texs_taken.find(bt.path); taken != texs_taken.end()) {  // Another part (or its other map) is the same texture: baked once, from the first
          j->notes.push_back(partLabel(o.chr, o.kind) + ": " + bt.path.substr(bt.path.rfind('/') + 1) + " is " + taken->second + "'s texture too, baked from " + taken->second + "'s colors");
          continue;
        }
        texs_taken[bt.path] = partLabel(o.chr, o.kind);
        if (bt.path.rfind("/Game/", 0) != 0 || !pak_mount::readFile(gameFile(bt.path, ".uasset"), bt.tex.uasset) ||
            !pak_mount::readFile(gameFile(bt.path, ".uexp"), bt.tex.uexp)) { ok = false; break; }
        pak_mount::readFile(gameFile(bt.path, ".ubulk"), bt.tex.ubulk);  // (none for a small texture)
        bp.texs.push_back(std::move(bt));
      }
      if (!ok) { if (!said) j->notes.push_back(partLabel(o.chr, o.kind) + ": its textures couldn't be read"); continue; }
      if (o.fx_only && !bakeOutsideMic(*j, fxSource(o.chr, o.kind), partLabel(o.chr, o.kind))) continue;
      addVecs();
      j->parts.push_back(std::move(bp));
    }
    std::set<std::string> powered_kinds;
    for (const Target& o : g_targets) {
      if (o.chr != t.chr || o.color != t.color || !o.powered || o.mids.empty() || !powered_kinds.insert(o.kind).second) continue;
      std::string pn, pk;
      UObject* pmic = colorSource(o.mids.front(), pn, pk);
      if (!pmic) continue;
      const std::string paths[2] = {packageOf(micTexture(pmic, kSkinParams[0])), packageOf(micTexture(pmic, kSkinParams[1]))};
      bakeAddPowered(*j, o, paths, texs_taken, copies);
    }
    if (!j->original_error.empty()) {
      g_status="Can't bake: "+j->original_error;
      showBakeResult(false, "Not baked: "+slotLabel(t.color), {}, {j->original_error}, "Your saves and existing paks are unchanged.");
      return;
    }
    bakeAddFx(*j, slot);
    if (j->parts.empty() && j->vecs.empty() && j->fx.empty() && j->decals.empty() && j->mods.empty() && j->fx_own.empty()) {
      if (j->skipped_shared) {
        g_status = "No files baked for this color. Shared edits stay in Training.";
        showBakeResult(false, "No new bake for " + slotLabel(t.color), {}, j->notes,
                       "No slot files were ready. Shared edits stay in Training. Existing bakes are unchanged.");
        return;
      }
      std::string why;
      for (const std::string& n : j->notes) why += (why.empty() ? "" : "; ") + n;
      g_status = why.empty() ? std::string("Nothing to bake: this slot has no saved recolor.") : "Nothing was baked. " + why + ".";
      COMBO_LOG("bake: " + t.chr + " " + t.color + ": nothing to bake" + (why.empty() ? std::string() : ": " + why));
      return;
    }
    COMBO_LOG("bake: " + t.chr + " " + t.color + ": read in " + std::to_string(GetTickCount64() - t0) + " ms");
    if (!bakeLaunch(std::move(j))) g_status = "Can't bake: no worker thread.";
  }

  // ---- baking without the fighter on stage (Bake all), and unbaking ---------------------------------------------
  // What a part's colors are drawn from can only be seen on a live fighter: each part's color material, and each
  // material color row's material file and parameter. The editor records them per character whenever it has that
  // character open (cache/<CHR>/bake_map.txt), so every slot of a character opened once can be baked from files.
  //   part<TAB>KIND<TAB>material (its name, if in the slot's folder, else its full path)<TAB>source folder ("" own)
  //   vec<TAB>KIND<TAB>label<TAB>material name<TAB>parameter
  std::filesystem::path bakeMapFile(const std::string& chr) { return g_dir / "cache" / chr / "bake_map.txt"; }
  std::map<std::string, size_t> g_bake_mapped;  // "CHR/KIND" recorded this session
  void recordBakeMap(const Target& o) {
    if (o.mids.empty()) return;
    size_t decals = 0;
    for (const auto& [dk, d] : g_decals) if (dk.second == partKey(o) && d.tex) decals++;
    if (auto was = g_bake_mapped.find(o.chr + "/" + o.kind); was != g_bake_mapped.end() && was->second >= decals) return;
    UObject* mic = partMic(o);
    if (!mic) return;
    const bool equip = !equipOf(o.kind).empty();
    const std::string dir = narrow(materialDir(o.chr, o.color)) + "/";
    const std::string own = equip ? narrow(materialDir(codeOf(o.chr) + "_E" + equipOf(o.kind), "Color01")) + "/" : dir;
    auto in = [](const std::string& path, const std::string& d) { return path.rfind(d, 0) == 0 && path.find('/', d.size()) == std::string::npos; };
    auto rel = [&](const std::string& path) { return in(path, own) ? path.substr(own.size()) : equip && in(path, dir) ? "^" + path.substr(dir.size()) : path; };
    std::vector<std::string> lines;
    const std::string fsrc = o.fx_only ? fxSource(o.chr, o.kind) : std::string();
    lines.push_back("part\t" + o.kind + "\t" + (fsrc.empty() ? rel(packageOf(mic)) : fsrc) + "\t" + o.src);
    const std::vector<VecGroup> rows = g_vecs_for == partKey(o) ? g_vecs : vecsOf(o);
    for (const VecGroup& g : rows) {
      if (g.label == kDecalLabel) continue;
      for (size_t i = 0; i < g.mids.size(); i++) {
        UObject* src = isDynamic(g.mids[i]) ? parentOf(g.mids[i]) : g.mids[i];
        std::string r = rel(packageOf(src));
        if (isPicture(g.paramOf(i)))
          if (auto s = g_pic_live.find({g.mids[i], g.paramOf(i).substr(1)}); s != g_pic_live.end()) r = rel(s->second.mic_pkg);
        if (r.empty()) continue;
        const std::string line = "vec\t" + o.kind + "\t" + g.label + "\t" + r + "\t" + g.paramOf(i);
        if (!isPicture(g.paramOf(i)) || std::find(lines.begin(), lines.end(), line) == lines.end()) lines.push_back(line);
      }
    }
    for (const auto& [dk, d] : g_decals) {
      if (dk.second != partKey(o) || !d.tex) continue;
      const std::string tex = gameTexture(packageOf(d.tex));
      if (tex.empty()) continue;
      for (UObject* m : d.mids) {
        UObject* src = isDynamic(m) ? parentOf(m) : m;
        const std::string line = "decal\t" + o.kind + "\t" + rel(tex) + "\t" + rel(packageOf(src));
        if (src && std::find(lines.begin(), lines.end(), line) == lines.end()) lines.push_back(line);
      }
    }
    // merged into the file: this part's lines replace its old ones
    std::vector<std::string> keep;
    for (const std::string& l : readLines(bakeMapFile(o.chr))) {
      const size_t a = l.find('\t'), b = a == std::string::npos ? a : l.find('\t', a + 1);
      if (b == std::string::npos || l.substr(a + 1, b - a - 1) != o.kind) keep.push_back(l);
    }
    keep.insert(keep.end(), lines.begin(), lines.end());
    writeBakeMap(o.chr, keep);
    g_bake_mapped[o.chr + "/" + o.kind] = decals;
  }
  std::string effectPackage(const std::string& chr, const std::string& effect) {
    for (const auto& [slot, s] : g_fx_slots) {
      if (chrOf(slot) != chr) continue;
      for (const FxColor& f : s.list)
        for (const FxCopy& c : f.copies)
          if (c.effect == effect && c.k.alive())
            if (UObject* ps = systemOf(c.module)) return packageOf(ps);
    }
    const std::string head = "fxe\t" + effect + "\t";
    for (const std::string& l : readLines(bakeMapFile(chr)))
      if (l.rfind(head, 0) == 0 && l.size() > head.size()) return l.substr(head.size());
    return {};
  }
  void recordEffectFiles() {
    static std::set<std::string> said;
    std::map<std::string, std::map<std::string, std::string>> found;
    for (const auto& [slot, s] : g_fx_slots)
      for (const FxColor& f : s.list)
        for (const FxCopy& c : f.copies) {
          if (c.named || c.effect.empty() || said.count(chrOf(slot) + "\t" + c.effect) || !c.k.alive()) continue;
          if (UObject* ps = systemOf(c.module)) found[chrOf(slot)][c.effect] = packageOf(ps);
        }
    for (const auto& [chr, effects] : found) {
      std::vector<std::string> keep;
      for (const std::string& l : readLines(bakeMapFile(chr))) {
        const size_t a = l.find('\t'), b = a == std::string::npos ? a : l.find('\t', a + 1);
        if (l.rfind("fxe\t", 0) == 0 && b != std::string::npos && effects.count(l.substr(a + 1, b - a - 1))) continue;
        keep.push_back(l);
      }
      for (const auto& [e, p] : effects) { keep.push_back("fxe\t" + e + "\t" + p); said.insert(chr + "\t" + e); }
      std::error_code ec;
      writeBakeMap(chr, keep);
    }
  }

  // A material file's texture parameters: name -> the texture's package ("/Game/.../SOL_base")
  std::map<std::string, std::string> micTexturesOf(const BakeMic& m) {
    std::map<std::string, std::string> out;
    bake::Package p;
    std::string why;
    std::vector<bake::Prop> props;
    bake::Bytes tail;
    size_t st = 0, sz = 0;
    if (!p.parse(m.uasset, m.uexp, why) || !bake::parseExport(p, props, tail, st, sz, why)) return out;
    for (const bake::Prop& q : props) {
      if (q.name != "TextureParameterValues" || q.value.kind != bake::Value::StructArray) continue;
      for (const bake::Value& e : q.value.elems) {
        std::string param;
        int32_t obj = 0;
        for (const bake::Prop& x : e.props) {
          if (x.name == "ParameterInfo")
            for (const bake::Prop& y : x.value.props) if (y.name == "Name" && y.value.kind == bake::Value::Name) param = y.value.name.first;
          if (x.name == "ParameterValue" && x.value.raw.size() == 4) std::memcpy(&obj, x.value.raw.data(), 4);
        }
        if (param.empty() || obj >= 0 || static_cast<size_t>(-obj - 1) >= p.imports.size()) continue;
        const auto& imp = p.imports[static_cast<size_t>(-obj - 1)];
        const int32_t outer = imp[4];
        if (outer >= 0 || static_cast<size_t>(-outer - 1) >= p.imports.size()) continue;
        out[param] = p.name(p.imports[static_cast<size_t>(-outer - 1)][5]);
      }
    }
    return out;
  }

  // The parts with something saved in a slot's folder of saves ("Color01_MAIN.txt", "Color01_DI_paint.slpn")
  std::set<std::string> savedKinds(const std::string& chr, const std::string& color, bool powered = false) {
    std::set<std::string> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(mod_projects::colors(g_dir) / chr, ec)) {
      std::string n = narrow(e.path().filename().wstring());
      if (n.rfind(color + "_", 0) != 0) continue;
      n = n.substr(color.size() + 1);
      std::string kind;
      if (n.size() > 11 && n.compare(n.size() - 11, 11, "_paint.slpn") == 0) kind = n.substr(0, n.size() - 11);
      else if (n.size() > 4 && n.compare(n.size() - 4, 4, ".txt") == 0) kind = n.substr(0, n.size() - 4);
      if (kind.empty() || kind == "effects" || kind == "captured" || poweredKind(kind) != powered) continue;
      out.insert(powered ? kind.substr(0, kind.size() - kPoweredTail.size()) : kind);
    }
    return out;
  }

  bool bakeLaunch(std::unique_ptr<BakeJob> j);
  bool bakeReadFolder(BakeJob& j, std::string& err);
  void bakeAddFx(BakeJob& j, const std::string& slot);

  // A slot baked from its files and the character's recorded map. nullptr (and why) if it can't be.
  std::unique_ptr<BakeJob> bakeFromFiles(const std::string& chr, const std::string& color, std::string& err, const std::string& only = {},
                                         std::vector<std::string>* later = nullptr, const ProjectParts* project = nullptr) {

    auto j = std::make_unique<BakeJob>();
    j->chr = chr;
    j->color = color;
    j->only = only;
    j->project = project;
    j->follow = g_follow;
    j->slot_dir = narrow(materialDir(chr, color));
    const std::string slot = chr + "/" + color;
    if (!bakeReadFolder(*j, err)) return nullptr;
    // the character's map
    std::map<std::string, std::pair<std::string, std::string>> parts;           // kind -> (material, source folder)
    std::map<std::string, std::vector<std::array<std::string, 3>>> vec_map;     // kind -> (label, material, parameter)
    std::map<std::string, std::vector<std::array<std::string, 2>>> decal_map;
    for (const std::string& l : readLines(bakeMapFile(chr))) {
      std::vector<std::string> f;
      for (size_t a = 0;;) { const size_t b = l.find('\t', a); f.push_back(l.substr(a, b == std::string::npos ? std::string::npos : b - a)); if (b == std::string::npos) break; a = b + 1; }
      if (f.size() >= 3 && f[0] == "part") parts[f[1]] = {f[2], f.size() > 3 ? f[3] : std::string()};
      if (f.size() >= 5 && f[0] == "vec") vec_map[f[1]].push_back({f[2], f[3], f[4]});
      if (f.size() >= 4 && f[0] == "decal") decal_map[f[1]].push_back({f[2], f[3]});
    }
    const std::map<std::string, std::string> copies = bakedCopies(chr, color);
    std::map<std::string, std::string> equip_copies;
    std::map<std::string, std::string> texs_taken;
    auto kinds = [&](bool powered) {
      if (!project) return savedKinds(chr, color, powered);
      std::set<std::string> result;
      for (const auto& [kind, data] : *project)
        if (poweredKind(kind) == powered) result.insert(powered ? kind.substr(0,kind.size()-kPoweredTail.size()) : kind);
      return result;
    };
    for (const std::string& kind : kinds(false)) {
      if (!only.empty() && kind != only) continue;
      const bool equip = !equipOf(kind).empty();
      if (equip && !j->project && !j->allow_shared) {
        j->skipped_shared = true;
        j->notes.push_back(partLabel(chr, kind) + " (shared weapon skin, kept in Training)");
        continue;
      }
      bool slot_rows_only = false;
      std::string base = j->slot_dir;
      if (equip) {
        const std::string echr = codeOf(chr) + "_E" + equipOf(kind);
        if (!j->equip_chr.empty() && j->equip_chr != echr) {
          if (!later) { j->notes.push_back(partLabel(chr, kind) + ": another weapon skin is baked with this slot"); continue; }
          later->push_back(kind);
          slot_rows_only = true;
          base = narrow(materialDir(echr, "Color01"));
        } else if (j->equip_chr.empty()) {
          j->equip_chr = echr;
          j->equip_dir = narrow(materialDir(echr, "Color01"));
          j->equip_label = partLabel(chr, kind);
          equip_copies = bakedCopies(echr, "Color01");
          std::string e2;
          if (!bakeReadEquip(*j, e2)) {
            j->notes.push_back(j->equip_label + ": " + e2);
            j->equip_chr.clear();
            j->equip_dir.clear();
            continue;
          }
        }
        if (!slot_rows_only) base = j->equip_dir;
      }
      auto resolve = [&](const std::string& name) {
        return name.empty() || name[0] == '/' ? name : name[0] == '^' ? j->slot_dir + "/" + name.substr(1) : base + "/" + name;
      };
      auto wanted = [&](const std::string& name) {
        const bool slot_file = !name.empty() && name[0] == '^';
        return slot_rows_only ? slot_file : !(equip && !only.empty() && slot_file);
      };
      auto pm = parts.find(kind);
      if (pm == parts.end()) { j->notes.push_back(partLabel(chr, kind) + ": open " + chr + " in the editor once (what it's drawn from isn't known yet)"); continue; }
      Target o = fromKey(slot + "/" + kind);
      o.src = pm->second.second;
      {  // its saved material colors, through the map (these need nothing read from the editor's cache)
        std::map<std::string, std::array<float, 4>> saved;
        std::map<std::string, VecMeta> metas;
        for (const std::string& l : readLines(editsFile(o))) { readVecLine(l, saved); readVecMeta(l, metas); }
        for (const auto& [label, rgba] : saved) {
          if (label == kDecalLabel) {
            const auto& ds = decal_map[kind];
            if (ds.empty() && !slot_rows_only) j->notes.push_back(partLabel(chr, kind) + " " + kDecalLabel + ": open " + partLabel(chr, kind) + " once in the editor (its decal isn't known yet)");
            for (const auto& d : ds)
              if (wanted(d[1])) bakeAddDecal(*j, kind, partLabel(chr, kind) + " " + kDecalLabel, resolve(d[0]), resolve(d[1]), rgba.data());
            continue;
          }
          bool mapped = false;
          for (const auto& v : vec_map[kind]) {
            if (v[0] != label) continue;
            mapped = true;
            if (!wanted(v[1])) continue;
            if (isPicture(v[2])) bakeAddPicture(*j, label, resolve(v[1]), v[2].substr(1), rgba.data());
            else bakeAddVec(*j, label, resolve(v[1]), v[2], rgba.data());
          }
          if (const auto mt = metas.find(label); !mapped && mt != metas.end()) {
            auto leaf = [](const std::string& p) { const size_t s = p.find_last_of("/^"); return s == std::string::npos ? p : p.substr(s + 1); };
            std::set<std::string> rows;
            for (const auto& v : vec_map[kind])
              if (!saved.count(v[0]) && mt->second.params.count(v[2]) && mt->second.mats.count(leaf(v[1]))) rows.insert(v[0]);
            if (rows.size() == 1) {
              mapped = true;
              for (const auto& v : vec_map[kind]) {
                if (v[0] != *rows.begin() || !wanted(v[1])) continue;
                if (isPicture(v[2])) bakeAddPicture(*j, label, resolve(v[1]), v[2].substr(1), rgba.data());
                else bakeAddVec(*j, label, resolve(v[1]), v[2], rgba.data());
              }
            }
          }
          if (!mapped && !slot_rows_only) j->notes.push_back(label + ": not in the map of what " + partLabel(chr, kind) + " is drawn from (open it once in the editor)");
        }
      }
      if (slot_rows_only) continue;
      BakePart bp;
      bp.kind = kind;
      bp.equip = equip;
      if (!gatherBakePart(*j, o, bp.gather)) { j->notes.push_back(partLabel(chr, kind) + ": its textures aren't ready (open it once in the editor)"); continue; }
      const bool edited = std::any_of(bp.gather.ed.begin(), bp.gather.ed.end(), [](const Edit& e) { return e.has_lit || e.has_shadow; }) ||
                          (bp.gather.paint && !bp.gather.paint->empty());
      // its color material: one of the slot's files, or (another folder's) read as it is
      BakeMic src;
      const std::string& mname = pm->second.first;
      if (mname.empty()) { j->notes.push_back(partLabel(chr, kind) + ": its material isn't known yet (open it once in the editor)"); continue; }
      if (mname[0] != '/') {
        auto it = std::find_if(j->mics.begin(), j->mics.end(), [&](const BakeMic& m) { return m.path == resolve(mname); });
        if (it == j->mics.end()) { j->notes.push_back(partLabel(chr, kind) + ": its material " + mname + " isn't in the slot's folder"); continue; }
        src = *it;
      } else if (!pak_mount::readFile(gameFile(mname, ".uasset"), src.uasset) || !pak_mount::readFile(gameFile(mname, ".uexp"), src.uexp)) {
        j->notes.push_back(partLabel(chr, kind) + ": its material couldn't be read");
        continue;
      }
      if (edited) {
        const auto texs = micTexturesOf(src);
        bool ok = true;
        for (const char* param : {"BaseMap", "SssMap"}) {
          BakeTex bt;
          bt.base = std::strcmp(param, "BaseMap") == 0;
          auto tp = texs.find(param);
          if (tp == texs.end()) { if (bt.base) ok = false; break; }
          bt.path = tp->second;
          if (!resolveBakedTexture(*j,bt.path,equip ? equip_copies : copies)) { err=j->original_error; return nullptr; }
          if (auto taken = texs_taken.find(bt.path); taken != texs_taken.end()) {
            j->notes.push_back(partLabel(chr, kind) + ": " + bt.path.substr(bt.path.rfind('/') + 1) + " is " + taken->second + "'s texture too, baked from " + taken->second + "'s colors");
            continue;
          }
          texs_taken[bt.path] = partLabel(chr, kind);
          if (bt.path.rfind("/Game/", 0) != 0 || !pak_mount::readFile(gameFile(bt.path, ".uasset"), bt.tex.uasset) ||
              !pak_mount::readFile(gameFile(bt.path, ".uexp"), bt.tex.uexp)) { ok = false; break; }
          pak_mount::readFile(gameFile(bt.path, ".ubulk"), bt.tex.ubulk);
          bp.texs.push_back(std::move(bt));
        }
        if (!ok) { j->notes.push_back(partLabel(chr, kind) + ": its textures couldn't be read"); continue; }
        if (mname[0] == '/' && !bakeOutsideMic(*j, mname, partLabel(chr, kind))) continue;
      }
      if (edited) j->parts.push_back(std::move(bp));
    }
    if (!only.empty()) {
      auto slotOwn = [&](const std::string& mic) { const BakeMic* m = bakeMicOf(*j, mic); return m && !m->equip && m->shared.empty(); };
      for (const BakeDecal& d : j->decals)
        if (!d.equip && d.shared.empty()) j->notes.push_back(d.label + ": its texture is set in the slot's own folder (bake the slot with this weapon skin equipped)");
      j->decals.erase(std::remove_if(j->decals.begin(), j->decals.end(), [&](const BakeDecal& d) { return !d.equip && d.shared.empty(); }), j->decals.end());
      bakeEraseVecs(*j, [&](const BakeVec& v) { return slotOwn(v.mic); });
      if (j->parts.empty() && j->vecs.empty() && j->decals.empty()) { err = j->notes.empty() ? "nothing saved to bake" : j->notes.front(); return nullptr; }
      return j;
    }
    for (const std::string& kind : kinds(true)) {
      const std::string label = partLabel(chr, kind) + ", " + lookName(chr);
      auto pm = parts.find(kind);
      if (pm == parts.end() || pm->second.first.empty()) { j->notes.push_back(label + ": open " + chr + " in the editor once (what it's drawn from isn't known yet)"); continue; }
      BakeMic src;
      const std::string& mname = pm->second.first;
      if (mname[0] != '/') {
        auto it = std::find_if(j->mics.begin(), j->mics.end(), [&](const BakeMic& m) { return m.path == j->slot_dir + "/" + mname; });
        if (it == j->mics.end()) { j->notes.push_back(label + ": its material " + mname + " isn't in the slot's folder"); continue; }
        src = *it;
      } else if (!pak_mount::readFile(gameFile(mname, ".uasset"), src.uasset) || !pak_mount::readFile(gameFile(mname, ".uexp"), src.uexp)) {
        j->notes.push_back(label + ": its material couldn't be read");
        continue;
      }
      const auto texs = micTexturesOf(src);
      std::string paths[2];
      for (int m = 0; m < 2; m++)
        if (auto tp = texs.find(kSkinParams[m]); tp != texs.end()) paths[m] = tp->second;
      Target o = fromKey(slot + "/" + kind);
      o.src = pm->second.second;
      bakeAddPowered(*j, o, paths, texs_taken, copies);
    }
    if (!j->original_error.empty()) { err=j->original_error; return nullptr; }
    bakeAddFx(*j, slot);
    if (j->parts.empty() && j->vecs.empty() && j->fx.empty() && j->decals.empty() && j->mods.empty() && j->fx_own.empty()) {
      err = j->notes.empty() ? "nothing saved to bake" : j->notes.front();
      return nullptr;
    }
    return j;
  }

  // ---- Bake all: every slot with a save, one after another ----
  void bakeAllStart(const std::set<std::string>& only) {  // (the slots ticked in the list, "SOL/Color01")
    if (g_bake || g_export || !g_bake_queue.empty()) { g_status = "Busy with an export or bake. Try again in a moment."; return; }
    if (!pak_mount::found()) { g_status = "Can't bake: the game's pak mount wasn't found (see combo_log.txt)."; return; }
    if (!g_unsaved.empty() || !g_unsaved_slots.empty() || g_vec_unsaved || g_cap_unsaved || !g_cap_restore.empty()) { g_status = "Save first: the bake takes the saved recolors."; return; }
    std::error_code ec;
    for (const auto& c : std::filesystem::directory_iterator(mod_projects::colors(g_dir), ec)) {
      if (!c.is_directory(ec)) continue;
      const std::string chr = narrow(c.path().filename().wstring());
      std::set<std::string> colors;
      for (const auto& f : std::filesystem::directory_iterator(c.path(), ec)) {
        const std::string n = narrow(f.path().filename().wstring());
        if (n.size() >= 8 && n.rfind("Color", 0) == 0 && std::isdigit(static_cast<unsigned char>(n[5])) && std::isdigit(static_cast<unsigned char>(n[6])) && n[7] == '_')
          colors.insert(n.substr(0, 7));
      }
      for (const std::string& col : colors)
        if (only.count(chr + "/" + col) && (!savedKinds(chr, col).empty() || !savedKinds(chr, col, true).empty() || std::filesystem::exists(fxFile(chr, col), ec) ||
                                            std::filesystem::exists(capFile(chr + "/" + col), ec)))
          g_bake_queue.push_back({chr, col});
    }
    g_bake_all_ok.clear();
    g_bake_all_not.clear();
    g_bake_all_notice.clear();
    g_bake_project = mod_projects::current.load();
    g_bake_all = !g_bake_queue.empty();
    g_status = g_bake_all ? "Baking " + std::to_string(g_bake_queue.size()) + (g_bake_queue.size() == 1 ? " slot..." : " slots...") : "Nothing ticked to bake.";
    COMBO_LOG("bake all: " + std::to_string(g_bake_queue.size()) + " slots");
  }
  void bakeAllTick() {  // (from bakeTick: the next slot once the last one's done)
    if (g_bake || g_bake_queue.empty() || g_encoding != 0) return;
    if (g_bake_project != mod_projects::current.load()) {
      g_bake_all_not.push_back("Project changed. Remaining bakes cancelled.");
      g_bake_queue.clear();
      return;
    }
    if (!g_unsaved.empty() || !g_unsaved_slots.empty() || g_vec_unsaved || g_cap_unsaved || !g_cap_restore.empty()) {  // (edited meanwhile: the rest would mix in unsaved changes)
      for (const auto& [c, col] : g_bake_queue) g_bake_all_not.push_back(c + " " + col.substr(0, col.find('\t')) + ": not baked, there were unsaved changes (save, then bake it)");
      g_bake_queue.clear();
      g_status = "Stopped: save your changes first.";
      return;
    }
    const auto [chr, entry] = g_bake_queue.front();
    g_bake_queue.pop_front();
    const size_t tab = entry.find('\t');
    const std::string color = entry.substr(0, tab), only = tab == std::string::npos ? std::string() : entry.substr(tab + 1);
    std::string err;
    std::unique_ptr<BakeJob> j;
    std::vector<std::string> later;
    try { j = bakeFromFiles(chr, color, err, only, only.empty() ? &later : nullptr); } catch (const std::bad_alloc&) { err = "out of memory"; } catch (...) { if (err.empty()) err = "its files couldn't be read"; }
    for (auto k = later.rbegin(); k != later.rend(); ++k) g_bake_queue.push_front({chr, color + "\t" + *k});
    const std::string who = chr + " " + color + (only.empty() ? std::string() : " (" + partLabel(chr, only) + ")");
    if (!j) {
      g_bake_all_not.push_back(who + ": " + err);
      COMBO_LOG("bake all: " + who + ": " + err);
    } else if (!bakeLaunch(std::move(j))) g_bake_all_not.push_back(who + ": no worker thread");
    g_status = "Baking saved slots, " + std::to_string(g_bake_queue.size()) + " left...";
    g_view_dirty = true;
  }

#include "bake_remove.inc"

  void bakeSeen() {  // (log, once per part and fight: a part whose color material now wears a baked copy)
    static std::set<std::string> said;
    static int every = 0;
    if (!g_open || ++every % 120) return;
    try { recordEffectFiles(); } catch (...) {}
    for (const Target& o : g_targets) {
      if (o.mids.empty()) continue;
      try { recordBakeMap(o); } catch (...) {}
      UObject* mic = partMic(o);
      if (!mic) continue;
      for (const char* param : {"BaseMap", "SssMap"}) {
        const std::string path = packageOf(micTexture(mic, param));
        if (path.find("/SL_baked/") != std::string::npos && said.insert(keyOf(o) + param + path).second)
          COMBO_LOG("bake: " + keyOf(o) + " wears the baked " + path.substr(path.rfind('/') + 1) + " (" + param + ")");
      }
    }
  }

  void bakeTick() {  // Game thread, every update
    struct Left { ~Left() { g_bake_left = static_cast<int>(g_bake_queue.size()) + (g_bake ? 1 : 0); } } left;  // (the UI's copy, on every way out)
    bakeSeen();
    bakeAllTick();
    if (g_bake_all && !g_bake && g_bake_queue.empty()) {  // Bake all is done: one result for every slot
      g_bake_all = false;
      showBakeResult(g_bake_all_not.empty(), "Baked " + std::to_string(g_bake_all_ok.size()) + (g_bake_all_ok.size() == 1 ? " slot" : " slots") +
                     (g_bake_all_not.empty() ? "." : ", " + std::to_string(g_bake_all_not.size()) + " not.") + " Reload instance to see it.",
                     g_bake_all_ok, g_bake_all_not, [] { std::string n; for (const std::string& s : g_bake_all_notice) n += (n.empty() ? "" : " ") + s; return n; }());
      g_status = "Baked the saved slots (see the result).";
    }
    if (!g_bake || !g_bake->job.valid() || g_bake->job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    BakeJob& j = *g_bake;
    bool ok = false;
    try { ok = j.job.get(); } catch (...) { j.error = "out of memory"; }
    std::string notes;
    for (const std::string& n : j.notes) notes += "; " + n;
    if (!ok) {
      // Only the writer knows which files it created. A requested name may
      // already belong to an earlier bake or to another running instance.
      g_status = "Not baked (see the result).";
      COMBO_LOG("bake: " + j.chr + " " + j.color + ": failed: " + j.error + notes);
      std::vector<std::string> why = j.notes;
      why.insert(why.begin(), j.error);
      if (g_bake_all) g_bake_all_not.push_back(j.chr + " " + j.color + ": " + j.error);
      else showBakeResult(false, "Not baked: " + j.chr + " " + j.color, {}, why);
    } else {
      const int order = std::atoi(j.pak.stem().string().substr(j.pak.stem().string().rfind('_') + 1).c_str());
      std::wstring w = j.pak.wstring();
      for (wchar_t& c : w) if (c == L'\\') c = L'/';
      bool mounted = !j.wrote1 || pak_mount::mount(w, order);
      if (mounted && j.wrote1) g_baked_slots.insert(j.chr + "/" + j.color);
      if (j.wrote2) {
        std::wstring w2 = j.pak2.wstring();
        for (wchar_t& c : w2) if (c == L'\\') c = L'/';
        const bool mounted2 = pak_mount::mount(w2, order + 1);
        if (mounted2) g_baked_slots.insert(j.equip_chr + "/Color01");
        mounted = mounted && mounted2;
        { std::lock_guard<std::mutex> lk(g_bake_stale_m); g_bake_stale.erase(j.equip_chr + "_Color01"); }
        COMBO_LOG("bake: " + j.equip_chr + " Color01: " + narrow(j.pak2.filename().wstring()) + (mounted2 ? " mounted" : " NOT mounted") + " at " + std::to_string(order + 1));
      }
      int top = j.wrote2 ? order + 1 : order;
      std::vector<std::string> share_done, share_notice;
      for (const auto& [scope, s] : j.shared) {
        if (!s.wrote) continue;
        std::wstring ws = s.pak.wstring();
        for (wchar_t& c : ws) if (c == L'\\') c = L'/';
        const bool ms = pak_mount::mount(ws, s.order);
        if (ms) g_baked_slots.insert(scope + "/" + kAllColors);
        mounted = mounted && ms;
        top = (std::max)(top, s.order);
        { std::lock_guard<std::mutex> lk(g_bake_stale_m); g_bake_stale.erase(scope + "_" + kAllColors); }
        COMBO_LOG("bake: " + scope + " " + kAllColors + ": " + narrow(s.pak.filename().wstring()) + (ms ? " mounted" : " NOT mounted") + " at " + std::to_string(s.order) +
                  " (" + std::to_string(s.done.size()) + " from " + j.chr + " " + j.color + ")");
        for (const std::string& d : s.done) share_done.push_back(scope + " " + slotLabel(kAllColors) + ": " + d);
        if (s.done.empty()) continue;
        share_notice.push_back((scope == "Shared" ? "Shared files affect multiple fighters." :
                                scope + " All colors affects every color of " + scope + ".") +
                               std::string(" Manage this separately under Bake. Reset effects changes Training edits only."));
      }
      if (j.wrote1) { std::lock_guard<std::mutex> lk(g_bake_stale_m); g_bake_stale.erase(j.chr + "_" + j.color); }
      {
        std::ofstream o(bakedDir() / "order.txt", std::ios::trunc);
        o << top << "\n";
      }
      std::string list;
      for (size_t i = 0; i < j.done.size(); i++) list += (i ? ", " : "") + j.done[i];
      COMBO_LOG("bake: " + j.chr + " " + j.color + ": " + (j.wrote1 ? narrow(j.pak.filename().wstring()) + (mounted ? " mounted" : " NOT mounted") + " at " +
                std::to_string(order) : std::string("nothing of the slot's own") + (j.wrote2 ? ", " + j.equip_chr : std::string())) + ": " + list + notes);
      for (const std::string& p : j.pic_log) COMBO_LOG("bake: " + j.chr + " " + j.color + ": " + p);
      std::string notice = !j.wrote2 ? std::string()
          : j.equip_label + " has one material for every color of " + codeOf(j.chr) + ". This recolor shows on all of them, and baking " + j.equip_label +
            " again from another color replaces it. It's in the baked list as " + j.equip_chr + " Color01.";
      for (const std::string& n : share_notice) notice += (notice.empty() ? "" : " ") + n;
      if (j.skipped_shared) {
        notice = "Shared edits stayed in Training. Existing shared bakes are unchanged.";
        if (g_bake_all && g_bake_all_notice.empty()) g_bake_all_notice.push_back(notice);
      }
      if (!j.recovered.empty()) {
        const std::string recovered = "Recovered the original files beneath an earlier bake. The earlier pak is unchanged.";
        notice += (notice.empty() ? "" : " ") + recovered;
        if (g_bake_all && std::find(g_bake_all_notice.begin(), g_bake_all_notice.end(), recovered) == g_bake_all_notice.end())
          g_bake_all_notice.push_back(recovered);
      }
      const std::vector<std::string> held = mounted ? bakeHeld(j) : std::vector<std::string>();
      std::string held_list;
      for (const std::string& h : held) held_list += (held_list.empty() ? "" : ", ") + h;
      if (!held.empty()) COMBO_LOG("bake: " + j.chr + " " + j.color + ": shows after a game restart: " + held_list + " (held for saved effect colors)");
      if (g_bake_all) {
        g_bake_all_ok.push_back(j.chr + " " + j.color + (j.wrote1 || j.equip_label.empty() ? std::string() : " (" + j.equip_label + ")") +
                                (j.notes.empty() ? "" : " (" + std::to_string(j.notes.size()) + " left out: see its .txt in baked/)") +
                                (held.empty() ? "" : " (restart the game to see all of it)"));
        if (j.wrote2) {
          const std::string n = j.equip_label + " (" + j.equip_chr + " Color01) has one material for every color of " + codeOf(j.chr) +
                                ": the last color baked with it is the one that shows.";
          if (std::find(g_bake_all_notice.begin(), g_bake_all_notice.end(), n) == g_bake_all_notice.end()) g_bake_all_notice.push_back(n);
        }
        for (const std::string& n : share_notice)
          if (std::find(g_bake_all_notice.begin(), g_bake_all_notice.end(), n) == g_bake_all_notice.end()) g_bake_all_notice.push_back(n);
        g_bake.reset();
        g_view_dirty = true;
        return;
      }
      g_status = bakeSummary(j);
      std::vector<std::string> shown_done = j.done;
      for (const std::string& d : j.done2) shown_done.push_back(j.equip_label + ": " + d);
      shown_done.insert(shown_done.end(), share_done.begin(), share_done.end());
      if (!held.empty())
        shown_done.insert(shown_done.begin(), "Shows after a game restart: " + held_list + " (the editor keeps " + (held.size() == 1 ? "it" : "them") +
                                              " loaded for your saved effect colors). The rest shows after Reload instance.");
      showBakeResult(true, g_status + (!mounted ? " Could not load everything now. Restart Strive to load the bake."
                           : held.empty() ? " Reload instance to see the changes."
                                          : " Restart Strive to see all the changes."),
                     shown_done, j.notes, notice);
    }
    g_bake.reset();
    g_view_dirty = true;
  }

  // The bakes on disk go on once the pak mount is found: the latest per slot, older ones deleted first (nothing
  // has them open yet at this point, since only we mount them)

  void bakeMountAll() {
    static bool done = false;
    if (done || !pak_mount::found()) return;
    done = true;
    std::error_code ec;
    std::filesystem::create_directories(bakedDir(), ec);
    if (ec || !bakeRootOK()) return;
    std::map<std::string, std::pair<int, std::filesystem::path>> latest;  // "CHR_ColorNN" -> (order, pak)
    std::vector<std::filesystem::path> all;
    for (const auto& e : std::filesystem::directory_iterator(bakedDir(), ec)) {
      const auto p = e.path();
      std::string key;
      int order = 0;
      if (!managedBake(p,key,order)) continue;
      all.push_back(p);
      auto& l = latest[key];
      if (order > l.first) l = {order, p};
    }
    if (ec) return;
    std::set<std::string> still_open;
    for (const auto& p : all) {
      std::string key;
      int order = 0;
      if (!managedBake(p,key,order) || latest.at(key).second==p) continue;
      if (!removeManagedRevision(p)) still_open.insert(key);
    }
    for (auto it = latest.begin(); it != latest.end();) {
      const auto pak = it->second.second;
      if (!pendingUnbake(pak) && !unbaked(std::filesystem::path(pak).replace_extension(".txt"))) { ++it; continue; }
      // Do not expose an older revision if another running instance still holds it.
      const bool removed = !still_open.count(it->first) && removeManagedRevision(pak);
      COMBO_LOG("bake: " + it->first + (removed ? " removed" : " removal pending, not mounted"));
      it = latest.erase(it);
    }
    // A game update: bakes made on another build of the game aren't put on (they wait to be baked again), and the
    // kept originals go, so the next bake reads the new game files (none of the old bakes are mounted to hide them)
    std::set<std::string> stale;  // "CHR_ColorNN"
    const std::string build = gameBuild();
    std::string was;
    for (const std::string& l : readLines(bakedDir() / "game.txt")) { was = l; break; }
    if (!build.empty()) {
      if (was != build) {
        if (!was.empty()) {
          std::filesystem::remove_all(bakedDir() / "orig", ec);
          COMBO_LOG("bake: the game was updated (" + was + " -> " + build + "): bakes made before it wait to be baked again");
        }
        std::filesystem::create_directories(bakedDir(), ec);
        std::ofstream(bakedDir() / "game.txt", std::ios::trunc) << build << "\n";
      }
      for (const auto& [slot, l] : latest) {
        std::string made = was;  // (a bake from before builds were recorded: the build seen last)
        for (const std::string& t : readLines(std::filesystem::path(l.second).replace_extension(".txt")))
          if (t.rfind("game\t", 0) == 0) made = t.substr(5);
        if (!made.empty() && made != build) stale.insert(slot);
      }
    }
    { std::lock_guard<std::mutex> lk(g_bake_stale_m); g_bake_stale = stale; }
    for (const auto& [slot, l] : latest) {
      if (stale.count(slot)) { COMBO_LOG("bake: " + slot + " (" + narrow(l.second.filename().wstring()) + ") not mounted: bake it again"); continue; }
      std::wstring w = l.second.wstring();
      for (wchar_t& c : w) if (c == L'\\') c = L'/';
      const bool ok = std::filesystem::exists(std::filesystem::path(l.second).replace_extension(".sig"), ec) && pak_mount::mount(w, l.first);
      COMBO_LOG("bake: " + slot + " (" + narrow(l.second.filename().wstring()) + ") " + (ok ? "mounted" : "NOT mounted"));
      if (ok) { const size_t us = slot.rfind("_Color"); if (us != std::string::npos) g_baked_slots.insert(slot.substr(0, us) + "/" + slot.substr(us + 1)); }
    }
  }
