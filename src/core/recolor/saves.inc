  // ---- Recolors. What's saved for a slot is files in saved/<CHR>: <ColorNN>_<part>.txt (region and material
  // colors), <ColorNN>_effects.txt (effect colors) and names_<part>.txt (region names, every slot). A recolor file
  // bundles them, copying to a slot copies them, and saved ones go on by themselves. -----
  std::vector<std::string> g_slots_cache, g_recolor_files_cache;
  std::vector<std::string> g_auto_paused;  // what was left when the editor opened: carried on when it closes
  std::filesystem::path savedDir(const std::string& chr) { return mod_projects::colors(g_dir) / chr; }
  std::filesystem::path recolorDir() { return g_dir / "recolors"; }
  std::vector<std::string> slotsOf(const std::string& chr) {  // The colors read for the character (from the cache)
    std::set<std::string> out;
    std::error_code ec;
    for (const auto& e : listDir(g_dir / "cache" / chr)) {
      const std::string n = e.path().filename().string();
      if (n.size() > 7 && n.compare(0, 5, "Color") == 0 && n.find("_BaseMap.png") != std::string::npos) out.insert(n.substr(0, 7));
    }
    return {out.begin(), out.end()};
  }
  // Used by the sharing status display. Replacements use the checked reader below.
  std::map<std::string, std::filesystem::path> slotFiles(const std::string& chr, const std::string& color) {
    std::map<std::string, std::filesystem::path> out;
    for (const auto& e : listDir(savedDir(chr))) {
      const std::string n = narrow(e.path().filename().wstring());
      if (n.size() > color.size() + 5 && n.starts_with(color + "_") && (e.path().extension() == ".txt" || e.path().extension() == ".slpn"))
        out[n.substr(color.size() + 1)] = e.path();
    }
    return out;
  }
  // Reads the slot's saved recolor again and puts it on (after an import onto it).
  std::filesystem::path capRecoveryFile(const std::string& slot);
  void dropUndo(const std::string& slot);  // Defined below, with the undo steps
  std::map<std::string, uint64_t> g_slot_gen;  // "chr/color" -> how many times its recolor changed (reloadSlot)
  std::set<std::string> g_refresh_wait;        // Slots whose other parts are to be made again (when nothing else runs)
  void autoQueue(const std::string& key);  // Defined with the queue
  Target fromKey(const std::string& k);
  std::vector<std::string> dropLooks(Target& o) {
    Target* shown = target();
    const bool here = shown && partKey(*shown) == partKey(o);
    std::vector<std::string> keys;
    if (!(here && !shown->look_p)) keys.push_back(partKey(o));
    if (o.powered && !(here && shown->look_p)) keys.push_back(partKey(o) + kPoweredTail);
    if (keys.empty()) return keys;
    std::vector<Shown> old;
    for (const std::string& k : keys)
      if (auto sh = g_shown.find(k); sh != g_shown.end()) {
        if (k != partKey(o) && sh->second.base) COMBO_LOG("color editor: " + k + "'s powered-up textures taken off (GIO_Skin_Base / GIO_Skin_Sss back to the game's)");
        old.push_back(sh->second);
        g_shown.erase(sh);
      }
    if (here && o.pawn == shown->pawn) show(*shown, edited(*shown));
    else if (here) show(o, edited(o));
    else show(o, Shown{});
    for (Shown& s : old) unroot(s);
    return keys;
  }
  void reloadSlot(const std::string& chr, const std::string& color) {
    const std::string pre = chr + "/" + color + "/";  // Every part of the slot, on stage or not, since what's in memory for one not shown is old too
    for (const Target& o : g_targets)
      if (o.chr == chr && o.color == color) {
        restoreVecs(partKey(o));
        if (g_vecs_for == partKey(o)) g_vecs_for.clear();
        if (g_tex_job.valid() && partOfKey(g_tex_key) == partKey(o)) g_png_orphans.push_back(std::move(g_tex_job));  // Textures from the old edits aren't put on
      }
    auto drop = [&](auto& by_key) { for (auto it = by_key.begin(); it != by_key.end();) it = it->first.rfind(pre, 0) == 0 ? by_key.erase(it) : std::next(it); };
    drop(g_edits);
    drop(g_vec_saved);
    drop(g_paint);  // The paint is read from disk again too, since a copy to this slot or an import put new paint there
    drop(g_paint_restore);
    drop(g_edit_restore);
    for (auto it = g_edits_loaded.begin(); it != g_edits_loaded.end();) it = it->rfind(pre, 0) == 0 ? g_edits_loaded.erase(it) : std::next(it);
    dropUndo(chr + "/" + color);  // Drop the steps of the recolor that was there
    auto slot = g_fx_slots.find(chr + "/" + color);
    if (slot != g_fx_slots.end()) {
      for (FxColor& f : slot->second.list) if (fxChanged(f)) { f.edited = false; f.per.clear(); fxApply(f); }
      if (slot->second.held && slot->second.held->GetObjectItem()) slot->second.held->GetObjectItem()->UnsetRootSet();
      g_fx_slots.erase(slot);
    }
    g_fx_saved.erase(chr + "/" + color);
    g_fx_checkpoint.erase(chr + "/" + color);
    if (g_fx_for == chr + "/" + color) g_fx_for.clear();
    if (g_cap_slot == chr + "/" + color) { capRestore(); g_cap_slot.clear(); g_cap_unsaved = false; g_cap_touched = false; }  // Its captured colors are read again too
    {  // And none staged or recovered for it, since they'd go over what's on disk now
      std::error_code ec;
      g_cap_restore.erase(chr + "/" + color);
      g_cap_staged.erase(chr + "/" + color);
      g_cap_staged_base.erase(chr + "/" + color);
      g_fx_unread.erase(chr + "/" + color);
      g_cap_unread.erase(chr + "/" + color);
      std::filesystem::remove(capRecoveryFile(chr + "/" + color), ec);
    }
    bool refresh = false;
    {  // Its other parts get the game's own textures, not the old recolor. Their saves are made again below
      const Target* shown = target();
      std::error_code ec;
      if (!g_open && shown && shown->chr == chr && shown->color == color) autoQueue(keyOf(*shown));  // (first, so it's made again before the others)
      for (Target& o : g_targets) {
        if (o.chr != chr || o.color != color || (shown && keyOf(o) == keyOf(*shown) && !o.powered)) continue;
        bool alive = o.items.size() >= o.mids.size();  // A fight just ended and its meshes may be gone, so don't touch them
        for (size_t i = 0; alive && i < o.mids.size(); i++) alive = Kept{o.mids[i], o.items[i]}.alive();
        if (!alive) continue;
        const std::vector<std::string> keys = dropLooks(o);
        if (keys.empty()) continue;
        g_smear_stale = true;  // Effect copies of the old textures are looked up again
        for (const std::string& k : keys) {
          const Target x = fromKey(k);
          if (!std::filesystem::exists(editsFile(x), ec) && !std::filesystem::exists(paintFile(x), ec)) continue;
          if (!g_open) { autoQueue(k); continue; }  // Closed (a palette's look finished after it closed): the saved recolors' queue puts it on
          if (std::find(g_auto_paused.begin(), g_auto_paused.end(), k) == g_auto_paused.end()) g_auto_paused.push_back(k);
          refresh = true;  // Queued already or not, make it again now
        }
      }
    }
    g_slot_gen[chr + "/" + color]++;  // Textures made for its old recolor won't be put on
    if (refresh) g_refresh_wait.insert(chr + "/" + color);  // Made now in the background, one part after another
    g_dirty = true;
    g_last_change = Clock::now() - std::chrono::seconds(1);
  }
  std::string nowStamp() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &now);
    char b[32];
    std::strftime(b, sizeof(b), "%Y%m%d-%H%M%S", &tm);
    return b;
  }
  // A recolor file: "STPL 1", "character\tSOL", "from\tColor08", then each saved file as
  // "file\t<name>" ... "end" (names like MAIN.txt, effects.txt, names_MAIN.txt).
  void saveAllNow();
  bool g_save_failed = false;  // The last Save couldn't write everything (what failed stays unsaved)
  std::string base64(const std::vector<uint8_t>& in) {
    static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (size_t i = 0; i < in.size(); i += 3) {
      const uint32_t n = (uint32_t(in[i]) << 16) | (i + 1 < in.size() ? uint32_t(in[i + 1]) << 8 : 0) | (i + 2 < in.size() ? in[i + 2] : 0);
      out += k[n >> 18 & 63];
      out += k[n >> 12 & 63];
      out += i + 1 < in.size() ? k[n >> 6 & 63] : '=';
      out += i + 2 < in.size() ? k[n & 63] : '=';
    }
    return out;
  }
  std::vector<uint8_t> unbase64(const std::string& in) {  // Anything not base64 ends it, so a damaged file reads short and then fails to load
    std::vector<uint8_t> out;
    uint32_t acc = 0;
    int bits = 0;
    for (char c : in) {
      int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
      if (v < 0) break;
      acc = (acc << 6) | static_cast<uint32_t>(v);
      bits += 6;
      if (bits >= 8) { bits -= 8; out.push_back(static_cast<uint8_t>(acc >> bits & 0xFF)); }
    }
    return out;
  }
#include "color_files.inc"
  // Export from a fully saved color. Never complete an archive with a
  // missing input file, and never reuse an existing staging file.
  std::string writeRecolor(const Target& t, const std::filesystem::path& path, const std::string& meta, bool = false) {
    saveAllNow();
    if (g_save_failed) return "Could not save all edits. The recolor was not written.";
    namespace cf=color_files;
    const auto dir=savedDir(t.chr);
    cf::Items data;
    std::lock_guard<std::mutex> lock(g_files_m);
    if (!cf::readSlot(dir,t.color,data)) return "Could not read all of this color's files.";
    if (!cf::hasEdits(data)) return "Nothing saved for " + t.chr + " " + slotLabel(t.color) + " yet.";
    std::error_code ec;
    std::set<std::string> parts;
    for (const auto& [name,bytes]:data)
      if (name.ends_with(".txt") && name!="effects.txt" && name!="captured.txt") parts.insert(name);
    for (const auto& part:parts) {
      Target x=t;
      x.look_p=false;
      x.kind=part.substr(0,part.size()-4);
      const auto own=ownOfKey(mapKey(x));
      auto p=dir/("names_"+x.kind+(own.empty()?std::string():"_"+own)+".txt");
      if (!std::filesystem::exists(p,ec) && !ec) p=dir/("names_"+part);
      if (ec || (std::filesystem::exists(p,ec) && !cf::read(p,data["names_"+part])) || ec) return "Could not read all region names.";
    }
    std::filesystem::create_directories(path.parent_path(),ec);
    const auto tmp=withSuffix(path,".new");
    if (ec || !cf::folder(path.parent_path()) || !cf::writeNew(tmp,cf::serialize(t.chr,t.color,meta,data)))
      return "Could not write the recolor. Check the folder and try again.";
    std::filesystem::rename(tmp,path,ec);
    if (ec) { std::filesystem::remove(tmp,ec); return "Could not finish writing the recolor."; }
    return {};
  }
  void lookSaveStart(const Target& t, const std::filesystem::path& palette);
  std::string exportRecolorFile(const Target& t) {
    const std::string name = t.chr + "_" + t.color + "_" + nowStamp() + ".stpl";
    const std::string err = writeRecolor(t, recolorDir() / name, "");
    if (!err.empty()) return err;
    lookSaveStart(t, recolorDir() / name);  // Its look is kept in it too, like a palette's
    COMBO_LOG("color editor: exported " + name);
    return "Saved and exported " + name + ".";
  }
  // ---- palettes: named recolors per character (recolors/palettes/<CHR>/*.stpl, with name/author/note lines) ----
  std::filesystem::path paletteDir(const std::string& chr) { return recolorDir() / "palettes" / chr; }
  std::filesystem::path trashFile(const std::string& chr, const std::string& name) {  // palettes/<CHR>/.trash/<when>_<name>, a new one each time
    const auto dir = paletteDir(chr) / ".trash";
    std::error_code ec;
    std::filesystem::path p = dir / (nowStamp() + "_" + name);
    for (int n = 2; std::filesystem::exists(p, ec) && n < 1000; n++) p = dir / (nowStamp() + "_" + std::to_string(n) + "_" + name);
    return p;
  }
  std::string oneLine(std::string v) {  // Header values get no tabs or line breaks and are kept short
    for (char& c : v) if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    if (v.size() > 300) v.resize(300);
    return v;
  }
  std::string paletteMeta(const std::string& name, const std::string& author, const std::string& note) {
    return "name\t" + oneLine(name) + "\nauthor\t" + oneLine(author) + "\nnote\t" + oneLine(note) + "\n";
  }
  bool paletteName(const std::string& file) {  // (a plain file name in the folder)
    return !file.empty() && file.find("..") == std::string::npos && file.find_first_of("/\\:") == std::string::npos &&
           file.size() > 5 && file.compare(file.size() - 5, 5, ".stpl") == 0;
  }
#include "color_history.inc"
  std::vector<View::Palette> g_palettes_cache;
  std::string g_palette_author;
  std::filesystem::path authorFile() { return g_dir / "palette_author.txt"; }
  void listPalettes(const std::string& chr) {
    g_palettes_cache.clear();
    for (const auto& e : listDir(paletteDir(chr))) {
      if (e.path().extension() != ".stpl") continue;
      View::Palette pv;
      pv.file = narrow(e.path().filename().wstring());
      std::ifstream in(e.path());
      std::string line;
      for (int n = 0; n < 12 && std::getline(in, line); n++) {  // The header is everything before the first "file" line
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("file\t", 0) == 0) break;
        if (line.rfind("name\t", 0) == 0) pv.name = line.substr(5);
        else if (line.rfind("author\t", 0) == 0) pv.author = line.substr(7);
        else if (line.rfind("note\t", 0) == 0) pv.note = line.substr(5);
        else if (line.rfind("from\t", 0) == 0) pv.from = line.substr(5);
      }
      if (pv.name.empty()) pv.name = pv.file.substr(0, pv.file.size() - 5);
      std::error_code ec;
      const auto tm = std::filesystem::last_write_time(e.path(), ec);
      pv.when = ec ? std::string() : std::to_string(tm.time_since_epoch().count());  // For sorting, newest first
      g_palettes_cache.push_back(pv);
    }
    std::sort(g_palettes_cache.begin(), g_palettes_cache.end(), [](const View::Palette& a, const View::Palette& b) {
      return a.when.size() != b.when.size() ? a.when.size() > b.when.size() : a.when > b.when;
    });
  }
  std::string fileForName(const std::string& chr, const std::string& name) {  // A new palette's file name, made safe from its name
    std::string base;
    for (char c : name) base += std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' ? c : c == ' ' ? '_' : '\0';
    base.erase(std::remove(base.begin(), base.end(), '\0'), base.end());
    if (base.empty()) base = "palette";
    if (base.size() > 60) base.resize(60);
    std::error_code ec;
    std::string file = base + ".stpl";
    for (int n = 2; std::filesystem::exists(paletteDir(chr) / file, ec) && n < 1000; n++) file = base + "_" + std::to_string(n) + ".stpl";
    return file;
  }
  void splitMeta(const std::string& text, std::string& file, std::string& name, std::string& author, std::string& note) {  // Fields are separated by \x1f
    std::vector<std::string> f(4);
    size_t i = 0;
    for (char c : text) { if (c == '\x1f') { if (i < 3) i++; } else f[i] += c; }
    file = f[0]; name = f[1]; author = f[2]; note = f[3];
  }
  std::string importRecolorPath(const Target& t, const std::filesystem::path& path, bool looks = false);
  std::string importRecolorFile(const Target& t, const std::string& file) {
    if (file.find("..") != std::string::npos || file.find_first_of("/\\") != std::string::npos) return "Not a recolor file.";
    return importRecolorPath(t, recolorDir() / file, true);
  }
  std::set<std::string> g_hold;  // Slots ("chr/color") saved in a fight. Files are new, but the fight keeps the old look until it ends
  struct LookIn { std::string kind, ids; std::shared_ptr<const std::vector<uint8_t>> data; std::string stamp; bool plain = false; };  // a palette's kept look of one part (stamp: its edits' map)
  std::vector<std::pair<std::string, LookIn>> g_look_wait;  // ("chr/color", look) pairs waiting for their part to be read again
  void dropLookWait(const std::string& slot) {  // The slot's recolor was replaced, so an older palette's looks don't go on over it
    g_look_wait.erase(std::remove_if(g_look_wait.begin(), g_look_wait.end(), [&](const auto& w) { return w.first == slot; }), g_look_wait.end());
  }
  void lookApplyStart(const Target& t, const std::vector<LookIn>& looks);
  std::vector<LookIn> looksOf(const std::map<std::string, std::vector<std::string>>& blocks);
  // With looks set, the palette's kept looks go on where this slot's textures aren't the ones it was made on.
  std::string importRecolorPath(const Target& t, const std::filesystem::path& path, bool looks) {
    const auto file=narrow(path.filename().wstring());
    color_files::Blocks blocks;
    color_files::Items incoming;
    std::string error;
    if (!color_files::parse(path,t.chr,blocks,incoming,error)) return error;
    const std::vector<LookIn> looks_in = looks ? looksOf(blocks) : std::vector<LookIn>();
    saveAllNow();
    if (g_save_failed) return "Could not save your changes. The color was not replaced.";
    {
      std::lock_guard<std::mutex> lock(g_files_m);
      if (!replaceSavedColor(t,incoming,error)) return error;
    }
    dropLookWait(t.chr + "/" + t.color);
    if (std::any_of(incoming.begin(),incoming.end(),[](const auto& e){return e.first.starts_with("names_");})) g_names.clear();
    std::string unplaced;  // Parts made on another region map that can't be moved onto this one, with no look to remake them from
    for (const auto& [name, lines] : blocks) {
      if (name.size() <= 4 || name.compare(name.size() - 4, 4, ".txt") != 0 || name.rfind("names_", 0) == 0 || name == "effects.txt" || name == "captured.txt" ||
          lines.empty() || std::none_of(lines.begin(), lines.end(), [](const std::string& l) { return !l.empty() && std::isdigit(static_cast<unsigned char>(l[0])); }))
        continue;
      auto xo = std::find_if(g_targets.begin(), g_targets.end(), [&](const Target& o) { return o.chr == t.chr && o.color == t.color && o.kind == name.substr(0, name.size() - 4); });
      if (xo == g_targets.end()) continue;  // (not on stage: said when it's read)
      const Target& x = *xo;
      auto mp = g_maps.find(mapKey(x));
      if (mp == g_maps.end() || lines[0] == stampOf(*mp->second)) continue;  // (a map not read yet says so when it is)
      if (std::any_of(looks_in.begin(), looks_in.end(), [&](const LookIn& l) { return l.kind == x.kind && !l.ids.empty(); })) continue;
      std::vector<std::string> moved;
      if (moveOntoMap(editsFile(x), x.chr, x.kind, *mp->second, false, &moved)) continue;
      unplaced += (unplaced.empty() ? "" : ", ") + partLabel(x.chr, x.kind);
    }
    if (!g_hold.count(t.chr + "/" + t.color)) reloadSlot(t.chr, t.color);  // If held, it's read again once the fight's over
    if (looks && !g_hold.count(t.chr + "/" + t.color)) lookApplyStart(t, looks_in);
    COMBO_LOG("color editor: imported " + file + " onto " + t.chr + " " + t.color + (unplaced.empty() ? std::string() : " (made on another region map: " + unplaced + ")"));
    return "Imported " + file + " onto " + t.color + "." +
           (unplaced.empty() ? std::string() : " " + unplaced + ": made on another region map, so only paint and material colors came in.");
  }
  std::string copyToSlotNow(const Target& t, const std::string& slot) {
    if (slot == t.color || slot.size() != 7 || slot.compare(0, 5, "Color") != 0 || !std::isdigit(static_cast<unsigned char>(slot[5])) ||
        !std::isdigit(static_cast<unsigned char>(slot[6])))
      return "Pick another slot.";
    saveAllNow();  // What's copied is what's saved, so the changes are saved first
    if (g_save_failed) return "Couldn't save the changes first (a file in use?): not copied.";
    Target to=t;
    to.color=slot;
    {
      std::lock_guard<std::mutex> lock(g_files_m);
      color_files::Items files;
      if (!color_files::readSlot(savedDir(t.chr),t.color,files)) return "Could not read all source files. Nothing copied.";
      if (!color_files::hasEdits(files)) return "Nothing saved for " + slotLabel(t.color) + " yet.";
      std::string error;
      if (!replaceSavedColor(to,files,error)) return error;
    }
    dropLookWait(t.chr + "/" + slot);
    reloadSlot(t.chr,slot);
    listPreviousColor(t);
    COMBO_LOG("color editor: " + t.chr + " " + t.color + "'s recolor copied to " + slot);
    return "Copied " + slotLabel(t.color) + " to " + slotLabel(slot) + ". Bakes unchanged.";
  }

  // ---- Recovery. Unsaved changes are copied to saved/.recovery/<CHR> (the same files as the real saves) a
  // moment after each change, so a fight ending or the game closing doesn't lose them. They're offered back on
  // opening. Restored files are staged and read, as unsaved changes, when their part is next read. ----------
  std::set<std::string> g_recovery_offered;                     // characters asked about this session
  std::string g_offer_recovery;                                 // the one being asked about
  bool g_recovery_due = false;
  Clock::time_point g_recovery_change;
  struct Target;
  Target fromKey(const std::string& k);
  Target targetOf(const std::string& k);
  std::filesystem::path recoveryDir(const std::string& chr) { return mod_projects::colors(g_dir) / ".recovery" / chr; }
  std::filesystem::path capRecoveryFile(const std::string& slot) { return recoveryDir(chrOf(slot)) / (colorOf(slot) + "_captured.txt"); }
  std::map<std::string, std::filesystem::path>& capRestorePaths() { return g_cap_restore; }
  bool hasRecovery(const std::string& chr) {
    std::error_code ec;
    return std::filesystem::exists(recoveryDir(chr), ec) && !std::filesystem::is_empty(recoveryDir(chr), ec);
  }

  // ---- Saving is by hand. Changes are marked, Save writes them, and closing with any unsaved asks first ------
  std::set<std::string> g_unsaved;  // target keys ("SOL/Color08/MAIN") with changes not on disk
  std::set<std::string> g_unsaved_slots;  // color slots ("SOL/Color08") whose effect colors changed
  std::vector<std::string> dirtyColorSlots() {
    std::set<std::string> slots(g_unsaved_slots.begin(), g_unsaved_slots.end());
    for (const auto& key : g_unsaved) {
      const auto slash = key.find('/');
      if (slash != std::string::npos) slots.insert(key.substr(0, key.find('/', slash + 1)));
    }
    if (g_vec_unsaved && target()) slots.insert(target()->chr + "/" + target()->color);
    if (g_cap_unsaved && !g_cap_slot.empty()) slots.insert(g_cap_slot);
    for (const auto& [slot, path] : g_cap_restore) slots.insert(slot);
    return {slots.begin(), slots.end()};
  }
  bool& capUnsavedFlag() { return g_cap_unsaved; }
  bool g_confirm_close = false;
  void markUnsaved(const Target& t) { g_unsaved.insert(keyOf(t)); g_recovery_due = true; g_recovery_change = Clock::now(); }
  void markUnsavedVecs(const Target& t) {
    if (!t.look_p) { markUnsaved(t); return; }
    Target n = t;
    n.look_p = false;
    markUnsaved(n);
  }
#include "effect_persistence.inc"
  void writeRecovery() {  // Copies the unsaved changes aside (not the parts still waiting to be read from a recovery)
    for (const std::string& k : g_unsaved) {
      const Target o = targetOf(k);
      if (o.chr.empty()) continue;
      if (!g_paint_restore.count(k) && g_paint.count(k) && g_paint[k].ready)
        savePaintTo(o, recoveryDir(o.chr) / (o.color + "_" + kindOf(o) + "_paint.slpn"));
      if (g_edit_restore.count(k) || !g_maps.count(mapKey(o)) || !g_edits_loaded.count(k)) continue;  // Skip edits that were never read
      saveEditsTo(o, g_edits[k], recoveryDir(o.chr) / (o.color + "_" + kindOf(o) + ".txt"));
    }
    for (const auto& slot : pendingEffectSlots()) recoverEffects(slot);
  }
  // Snapshot the exact recovery files for this operation before discard
  // releases its targets. Leave other slots and interrupted operations intact.
  using RecoveryFiles=std::map<std::string,std::set<std::string>>;
  RecoveryFiles recoveryFiles() {
    RecoveryFiles files;
    for (const auto& k:g_unsaved) {
      const auto t=fromKey(k);
      if (t.chr.empty()) continue;
      const auto stem=t.color+"_"+kindOf(t);
      if (g_edit_restore.count(k) || g_edits_loaded.count(k)) files[t.chr].insert(stem+".txt");
      if (g_paint_restore.count(k) || (g_paint.count(k) && g_paint.at(k).ready)) files[t.chr].insert(stem+"_paint.slpn");
    }
    for (const auto& slot:g_unsaved_slots) files[chrOf(slot)].insert(colorOf(slot)+"_effects.txt");
    for (const auto& [slot,p]:g_cap_restore) files[chrOf(slot)].insert(colorOf(slot)+"_captured.txt");
    if (g_cap_unsaved && !g_cap_slot.empty()) files[chrOf(g_cap_slot)].insert(colorOf(g_cap_slot)+"_captured.txt");
    return files;
  }
  void clearRecovery(const std::set<std::string>& chrs,const RecoveryFiles& files) {
    std::lock_guard<std::mutex> lk(g_files_m);  // (the map worker may be in there)
    std::error_code ec;
    for (const auto& [c,names] : files) {
      const auto dir=recoveryDir(c);
      if (!chrs.count(c) || !color_files::folder(dir)) continue;
      for (const auto& name:names)
        if (color_files::valid(name) && color_files::regular(dir/name)) std::filesystem::remove(dir/name,ec);
      std::filesystem::remove(dir,ec); // succeeds only for an empty directory
    }
    for (auto it = g_edit_restore.begin(); it != g_edit_restore.end();) it = chrs.count(fromKey(it->first).chr) ? g_edit_restore.erase(it) : std::next(it);
    for (auto it = g_fx_restore.begin(); it != g_fx_restore.end();) it = chrs.count(it->first.substr(0, it->first.find('/'))) ? g_fx_restore.erase(it) : std::next(it);
    for (auto& staged : {&g_cap_staged,&g_cap_staged_base})
      for (auto it=staged->begin(); it!=staged->end();) it=chrs.count(chrOf(it->first))?staged->erase(it):std::next(it);
    for (auto it = g_cap_restore.begin(); it != g_cap_restore.end();) it = chrs.count(chrOf(it->first)) ? g_cap_restore.erase(it) : std::next(it);
    for (auto it = g_paint_restore.begin(); it != g_paint_restore.end();) it = chrs.count(fromKey(it->first).chr) ? g_paint_restore.erase(it) : std::next(it);
  }
  std::set<std::string> unsavedCharacters() {  // everyone with something unsaved or staged
    std::set<std::string> out;
    for (const auto& k : g_unsaved) out.insert(fromKey(k).chr);
    for (const auto& sl : g_unsaved_slots) out.insert(sl.substr(0, sl.find('/')));
    for (const auto& [k, p] : g_edit_restore) out.insert(fromKey(k).chr);
    for (const auto& [k, p] : g_paint_restore) out.insert(fromKey(k).chr);
    for (const auto& [sl, p] : g_fx_restore) out.insert(sl.substr(0, sl.find('/')));
    for (const auto& [sl, p] : g_cap_restore) out.insert(chrOf(sl));
    if (g_cap_unsaved && !g_cap_slot.empty()) out.insert(chrOf(g_cap_slot));
    out.erase(std::string());
    return out;
  }
  void capStage() {
    if (g_cap_unsaved && !g_cap_slot.empty()) {
      recoverEffects(g_cap_slot);
      g_cap_staged[g_cap_slot]=g_cap_saved;
      if (g_cap_checkpoint_slot==g_cap_slot) g_cap_staged_base[g_cap_slot]=g_cap_checkpoint;
      else g_cap_staged_base.erase(g_cap_slot);
      g_cap_restore[g_cap_slot]=capRecoveryFile(g_cap_slot);
    }
    g_cap_unsaved=false;
    g_cap_touched=false;
    capRestore();
    g_cap_slot.clear();
  }
  void stageRecovery(const std::string& chr) {  // the kept files, read as unsaved changes when their parts are next read
    std::error_code ec;
    for (const auto& e : listDir(recoveryDir(chr))) {
      const std::string n = e.path().filename().string();
      if (n == "effects_shared.txt") {  // An older version's file for every slot. Not put on any, but set aside beside the saves
        std::filesystem::create_directories(savedDir(chr), ec);
        std::filesystem::rename(e.path(), savedDir(chr) / "effects_shared_recovered.txt.old", ec);
        continue;
      }
      if (n.size() == 20 && n.compare(0, 5, "Color") == 0 && n.compare(7, 13, "_captured.txt") == 0) {
        const std::string slot = chr + "/" + n.substr(0, 7);
        g_cap_restore[slot] = e.path();
        if (g_cap_slot == slot) { capRestore(); g_cap_slot.clear(); }  // (read again, from the recovery)
        continue;
      }
      if (n.size() > 19 && n.compare(0, 5, "Color") == 0 && n.compare(n.size() - 11, 11, "_paint.slpn") == 0) {  // a part's paint
        const std::string k = chr + "/" + n.substr(0, 7) + "/" + n.substr(8, n.size() - 8 - 11);
        g_paint_restore[k] = e.path();
        g_paint.erase(k);  // (read again from the recovery)
        g_unsaved.insert(k);
        continue;
      }
      if (n.size() < 13 || n.compare(0, 5, "Color") != 0 || e.path().extension() != ".txt") continue;
      const std::string color = n.substr(0, 7), rest = n.substr(8, n.size() - 12);
      if (rest == "effects") {
        const std::string slot = chr + "/" + color;
        g_fx_restore[slot] = e.path();
        auto it = g_fx_slots.find(slot);
        if (it != g_fx_slots.end()) {
          for (FxColor& f : it->second.list) if (fxChanged(f)) { f.edited = false; f.per.clear(); fxApply(f); }
          if (it->second.held && it->second.held->GetObjectItem()) it->second.held->GetObjectItem()->UnsetRootSet();
          g_fx_slots.erase(it);
        }
        g_fx_saved.erase(slot);
        if (g_fx_for == slot) g_fx_for.clear();
        g_unsaved_slots.insert(slot);  // (so Save writes the slot's effect colors)
        continue;
      }
      const std::string k = chr + "/" + color + "/" + rest;
      g_edit_restore[k] = e.path();
      g_edits_loaded.erase(k);
      g_edits.erase(k);
      restoreVecs(k);
      g_vec_saved.erase(k);
      if (g_vecs_for == k) g_vecs_for.clear();
      if (g_tex_job.valid() && g_tex_key == k) g_png_orphans.push_back(std::move(g_tex_job));
      g_unsaved.insert(k);
    }
    g_dirty = true;
  }
  Target targetOf(const std::string& k) {  // The live target if it's here, else one from fromKey
    const std::string part = partOfKey(k);
    for (const Target& o : g_targets)
      if (partKey(o) == part) {
        Target x = o;
        x.look_p = part != k;
        return x;
      }
    return fromKey(k);
  }
  Target fromKey(const std::string& k) {  // "SOL/Color08/MAIN" -> a target to save or load by (no materials)
    Target t;
    const size_t a = k.find('/'), b = a == std::string::npos ? a : k.find('/', a + 1);
    if (b != std::string::npos) { t.chr = k.substr(0, a); t.color = k.substr(a + 1, b - a - 1); t.kind = k.substr(b + 1); }
    if (poweredKind(t.kind)) { t.kind.resize(t.kind.size() - kPoweredTail.size()); t.look_p = true; }
    return t;
  }
  void startPictureTidy();
  void saveAllNow() {
    const auto clearing=recoveryFiles();
    struct AfterSave { ~AfterSave() { try { startPictureTidy(); } catch (...) {} } } after_save;
    std::set<std::string> chrs = unsavedCharacters(), kept;  // kept holds characters with a staged copy that couldn't be put in place
    std::error_code ec;
    for (const std::string& k : g_unsaved) {
      const Target o = targetOf(k);
      if (o.chr.empty()) continue;
      auto st = g_edit_restore.find(k);
      if (st != g_edit_restore.end()) {  // Not read yet, so its recovered file is the save
        std::filesystem::create_directories(editsFile(o).parent_path(), ec);
        std::lock_guard<std::mutex> lk(g_files_m);
        std::filesystem::copy_file(st->second, editsFile(o), std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) kept.insert(o.chr);
        continue;
      }
      if (g_maps.count(mapKey(o)) && g_edits_loaded.count(k) && !saveEdits(o, g_edits[k])) kept.insert(o.chr);  // Skip edits that were never read
    }
    for (const std::string& k : g_unsaved) {  // The paint, from the canvas or a recovered copy not read yet
      const Target o = fromKey(k);
      if (o.chr.empty()) continue;
      auto st = g_paint_restore.find(k);
      if (st != g_paint_restore.end()) {
        std::lock_guard<std::mutex> lk(g_files_m);
        std::filesystem::create_directories(paintFile(o).parent_path(), ec);
        std::filesystem::copy_file(st->second, paintFile(o), std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) kept.insert(o.chr);
        continue;
      }
      auto pp = g_paint.find(k);
      if (pp != g_paint.end() && pp->second.ready && !savePaintTo(o, paintFile(o))) kept.insert(o.chr);
    }
    bool cap_ok=true;
    for (const auto& slot : pendingEffectSlots()) {
      if (persistEffects(slot,false)) continue;
      kept.insert(chrOf(slot));
      if (g_cap_unsaved && slot==g_cap_slot) cap_ok=false;
    }
    for (const std::string& c : kept) chrs.erase(c);  // Its recovery stays and is offered again
    clearRecovery(chrs,clearing);
    for (auto it = g_unsaved_slots.begin(); it != g_unsaved_slots.end();) it = kept.count(chrOf(*it)) ? std::next(it) : g_unsaved_slots.erase(it);
    g_recovery_due = false;
    for (auto it = g_unsaved.begin(); it != g_unsaved.end();) it = kept.count(fromKey(*it).chr) ? std::next(it) : g_unsaved.erase(it);  // Not saved, so still unsaved
    g_cap_unsaved = !cap_ok;
    if (cap_ok) g_cap_touched = false;
    g_save_failed = !kept.empty();
  }
  void discardAllNow() {  // back to what's on disk
    const auto clearing=recoveryFiles();
    const std::set<std::string> chrs = unsavedCharacters();  // Taken before anything is let go. Their recovery is cleared below
    std::set<std::pair<std::string, std::string>> slots;
    for (const std::string& k : g_unsaved) {
      const Target o = fromKey(k);
      if (o.chr.empty()) continue;
      slots.insert({o.chr, o.color});
      g_edits.erase(k);  // Parts not in this fight are read from disk again when they're back
      g_edits_loaded.erase(k);
      g_vec_saved.erase(k);
      g_paint.erase(k);  // The paint is read again from disk
      g_paint_restore.erase(k);
    }
    for (const auto& [chr, color] : slots) { g_fx_saved.erase(chr + "/" + color); reloadSlot(chr, color); }
    for (const auto& [staged_slot, staged_path] : capRestorePaths()) dropUndo(staged_slot);
    if (g_cap_unsaved && g_cap_touched) dropUndo(g_cap_slot);
    if (g_cap_unsaved) { capRestore(); g_cap_slot.clear(); }  // Read again from disk on the next update
    for (const std::string& sl : g_unsaved_slots) {  // Slots with only effect colors changed are read again
      const size_t slash = sl.find('/');
      reloadSlot(sl.substr(0, slash), sl.substr(slash + 1));
    }
    g_unsaved.clear();
    g_unsaved_slots.clear();
    g_cap_unsaved = false;
    g_cap_touched = false;
    clearRecovery(chrs,clearing);
    g_recovery_due = false;
  }
  // Undo keeps the shown part's region colors, material colors and its slot's effect colors from before each change.
  struct Snap { std::string key; std::vector<Edit> ed; std::map<std::string, std::array<float, 4>> vec; std::map<std::string, std::array<float, 3>> fx;
                int paint = 0; bool with_ed = false; int fix = 0; uint64_t seq = 0;
                std::map<std::string, std::array<float, 3>> cap; bool has_cap = false; std::vector<Snap> linked = {}; bool has_fx=false; };
  struct FixRef { int id = 0; uint64_t seq = 0; };
  uint64_t g_undo_seq = 0;
  std::map<std::string, std::pair<std::vector<FixRef>, std::vector<FixRef>>> g_fix_hist;  // paint marks a painting step, undone by the part's canvas as this many of its own steps (with_ed: and ed swapped back with it, an import's)
  std::map<std::string, std::vector<Snap>> g_undo, g_redo;  // Keyed by color slot ("SOL/Color08"), covering every part of it and its effect colors
  std::string slotOf(const Target& t) { return t.chr + "/" + t.color; }
  std::future<void> g_pic_clean;
  void pictureHashes(const std::map<std::string, std::array<float, 4>>& m, std::set<std::string>& used) {
    for (const auto& [label, v] : m)
      if (std::isfinite(v[0]) && std::lround(v[0]) == 0) {
        const std::string h = matpics::hashOf(v.data());
        if (!h.empty()) used.insert(h);
      }
  }
  void dropUnusedPictures(std::filesystem::path root, std::set<std::string> used) {
    std::error_code ec;
    const std::filesystem::path saved = root / "saved";
    for (const std::filesystem::path& top : {root}) {
      if (!std::filesystem::exists(top, ec)) { if (ec) return; continue; }
      for (auto it = std::filesystem::recursive_directory_iterator(top, ec); it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) { COMBO_LOG("color editor: picture tidy-up stopped, a folder couldn't be read; nothing was removed"); return; }
        std::error_code e2;
        if (it->is_directory(e2)) {
          const std::string dn = it->path().filename().string();
          if (it.depth() == 0 && (dn == "baked" || dn == "cache" || dn == "atlas" || dn == "layouts")) it.disable_recursion_pending();
          continue;
        }
        if (!it->is_regular_file(e2) || e2) continue;
        const std::string ext = it->path().extension().string();
        if (ext == ".png" || ext == ".pak" || ext == ".sig" || ext == ".bin" || ext == ".slpn" || ext == ".tga" || ext == ".dds") continue;
        const uintmax_t size = it->file_size(e2);
        if (e2 || size > (64u << 20)) { COMBO_LOG("color editor: picture tidy-up stopped at " + it->path().filename().string() + "; nothing was removed"); return; }
        std::string text;
        {
          std::lock_guard<std::mutex> lk(g_files_m);
          std::ifstream f(it->path(), std::ios::binary);
          if (!f) { COMBO_LOG("color editor: picture tidy-up stopped, " + it->path().filename().string() + " couldn't be read; nothing was removed"); return; }
          text.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
          if (f.bad()) { COMBO_LOG("color editor: picture tidy-up stopped, " + it->path().filename().string() + " couldn't be read; nothing was removed"); return; }
        }
        std::istringstream lines(text);
        for (std::string l; std::getline(lines, l);) {
          if (!l.empty() && l.back() == '\r') l.pop_back();
          const size_t at = l.find("vec ");
          if (at == std::string::npos) continue;
          std::map<std::string, std::array<float, 4>> one;
          readVecLine(l.substr(at), one);
          pictureHashes(one, used);
        }
      }
      if (ec) { COMBO_LOG("color editor: picture tidy-up stopped, a folder couldn't be read; nothing was removed"); return; }
    }
    const auto now = std::filesystem::file_time_type::clock::now();
    std::vector<std::filesystem::path> gone;
    for (const auto& d : std::filesystem::directory_iterator(saved, ec)) {
      const std::filesystem::path pics = d.path() / "pictures";
      std::error_code e2;
      if (!std::filesystem::is_directory(pics, e2)) continue;
      for (const auto& f : std::filesystem::directory_iterator(pics, e2)) {
        if (f.path().extension() != ".png") continue;
        const std::string stem = f.path().stem().string();
        if (stem.size() != 18 || used.count(stem)) continue;
        std::error_code e3;
        const auto when = std::filesystem::last_write_time(f.path(), e3);
        if (e3 || now - when < std::chrono::minutes(10)) continue;
        gone.push_back(f.path());
      }
      if (e2) { COMBO_LOG("color editor: picture tidy-up stopped, a pictures folder couldn't be read; nothing was removed"); return; }
    }
    if (ec) { COMBO_LOG("color editor: picture tidy-up stopped, the saves folder couldn't be read; nothing was removed"); return; }
    int dropped = 0;
    for (const auto& p : gone) {
      std::lock_guard<std::mutex> pic_lock(g_pic_files_m);
      std::error_code e3;
      const auto when = std::filesystem::last_write_time(p, e3);
      if (e3 || std::filesystem::file_time_type::clock::now() - when < std::chrono::minutes(10)) continue;
      if (std::filesystem::remove(p, e3)) dropped++;
    }
    if (dropped) COMBO_LOG("color editor: " + std::to_string(dropped) + " picture copies that no save, palette, export or undo step uses were removed from saved/<character>/pictures");
  }
  void startPictureTidy() {
    if(mod_projects::current.load()) return;
    if (g_pic_clean.valid() && g_pic_clean.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    std::set<std::string> used;
    for (const auto& [part, m] : g_vec_saved) pictureHashes(m, used);
    for (auto* h : {&g_undo, &g_redo})
      for (const auto& [slot, list] : *h)
        for (const Snap& s : list) {
          pictureHashes(s.vec, used);
          for (const auto& linked : s.linked) pictureHashes(linked.vec, used);
        }
    try { g_pic_clean = std::async(std::launch::async, dropUnusedPictures, g_dir, std::move(used)); } catch (...) {}
  }
  int g_snap_kind = -1, g_snap_index = -1;
  std::string g_snap_key;
  void dropUndo(const std::string& slot) { g_undo.erase(slot); g_redo.erase(slot); g_snap_kind = -1; }
  Clock::time_point g_snap_at;
  Snap snapOf(const Target& t) {
    Snap s{keyOf(t), g_edits[keyOf(t)], g_vec_saved[partKey(t)], {}};
    if (auto it=g_fx_saved.find(slotOf(t)); it!=g_fx_saved.end()) { s.fx=it->second; s.has_fx=true; }
    if (g_cap_slot == slotOf(t)) { s.cap = g_cap_saved; s.has_cap = true; }
    return s;
  }
  void pushUndo(const Target& t, int kind, int index) {  // (a drag on one color is one step)
    const bool same_drag = kind == g_snap_kind && index == g_snap_index && g_snap_key == keyOf(t) && Clock::now() - g_snap_at < std::chrono::milliseconds(1500) &&
                           (kind == kVec || kind == kFx || kind == kFxOne || kind == kCap || kind == kMat);  // Those send every frame of a drag. A region's color comes once, on release
    g_snap_kind = kind;
    g_snap_key = keyOf(t);
    g_snap_index = index;
    g_snap_at = Clock::now();
    if (same_drag) return;
    auto& u = g_undo[slotOf(t)];
    u.push_back(snapOf(t));
    u.back().seq = ++g_undo_seq;
    for (auto& [hk, h] : g_fix_hist) if (hk.rfind(t.chr + "/", 0) == 0) h.second.clear();
    if (u.size() > 100) u.erase(u.begin());
    g_redo[slotOf(t)].clear();
  }
  void owePowered(const std::string& k) {
    if (!g_open || std::find(g_auto_paused.begin(), g_auto_paused.end(), k) != g_auto_paused.end()) return;
    if (k == partOfKey(k)) {
      Target* s = shownPart();
      if (!s || partKey(*s) != k) return;
    }
    g_auto_paused.push_back(k);
  }
  void capSync(const std::map<std::string, std::array<float, 3>>& saved) {
    if (g_cap_saved == saved) return;
    const std::map<std::string, std::array<float, 3>> before = g_cap_saved;
    g_cap_saved = saved;
    std::set<std::string> rowed;
    for (CapColor& c : g_cap) {
      const std::string key = c.path + "\t" + std::to_string(c.index);
      rowed.insert(key);
      const auto it = saved.find(key);
      const bool ed = it != saved.end();
      if (!ed && !c.edited) continue;
      if (ed && c.edited && std::memcmp(c.rgb, it->second.data(), sizeof(c.rgb)) == 0) continue;
      c.edited = ed;
      if (ed) std::memcpy(c.rgb, it->second.data(), sizeof(c.rgb));
      else if (c.orig.size() >= 3) {
        const float mx = (std::max)({c.orig[0], c.orig[1], c.orig[2], 1e-6f});
        for (int k = 0; k < 3; k++) c.rgb[k] = c.orig[static_cast<size_t>(k)] / mx;
      }
      capApply(c);
    }
    std::set<std::pair<UObject*, std::string>> done;
    for (MatColor& m : g_matc) {
      const std::string key = m.path + "\t@" + m.param;
      rowed.insert(key);
      const auto it = saved.find(key);
      const bool ed = it != saved.end();
      if (!ed && !m.edited) continue;
      if (ed && m.edited && std::memcmp(m.rgb, it->second.data(), sizeof(m.rgb)) == 0) continue;
      m.edited = ed;
      if (ed) std::memcpy(m.rgb, it->second.data(), sizeof(m.rgb));
      else {
        const float mx = (std::max)({m.orig[0], m.orig[1], m.orig[2], 1e-6f});
        for (int k = 0; k < 3; k++) m.rgb[k] = (std::max)(m.orig[k], 0.0f) / mx;
      }
      if (!m.mic.alive() || !done.insert({m.mic.obj, m.param}).second) continue;
      matSet(m.mic.obj, m.param, m.orig, ed ? m.rgb : nullptr);
      if (g_mat_mid.count(m.mic.obj)) g_mat_done.insert(key);
    }
    std::set<std::string> loose;
    for (const auto& [k, c] : before) if (!rowed.count(k) && (!saved.count(k) || saved.at(k) != c)) loose.insert(k);
    for (const auto& [k, c] : saved) if (!rowed.count(k) && (!before.count(k) || before.at(k) != c)) loose.insert(k);
    for (const std::string& k : loose) {
      const auto now = saved.find(k);
      const size_t at = k.find("\t@");
      if (at != std::string::npos) {
        UObject* mic = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, wide(k.substr(0, at)).c_str());
        float orig[4] = {};
        const std::string param = k.substr(at + 2);
        if (!isMatInstance(mic) || !effDefault(mic, param, orig)) continue;
        matSet(mic, param, orig, now != saved.end() ? now->second.data() : nullptr);
        if (g_mat_mid.count(mic)) g_mat_done.insert(k);
        continue;
      }
      if (now == saved.end()) continue;
      const size_t tab = k.rfind('\t');
      if (tab == std::string::npos) continue;
      UObject* tpl = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, wide(k.substr(0, tab)).c_str());
      if (!tpl || !tpl->GetClassPrivate() || narrow(tpl->GetClassPrivate()->GetName()) != "ParticleSystem") continue;
      g_cap_tpls.erase(tpl);
      capAdd(tpl);
    }
    g_cap_unsaved = true;
    g_cap_touched = true;
    g_recovery_due = true;
    g_recovery_change = Clock::now();
    g_view_dirty = true;
  }
  void checkEffectHistory(const std::string& slot) {
    if (!g_cap_unsaved || slot.empty() || g_cap_slot != slot || g_cap_checkpoint_slot != slot ||
        g_cap_restore.count(slot) || g_cap_saved != g_cap_checkpoint) return;
    // Only retire this slot's captured-color recovery. Paint, body, palette
    // and other slots may still contain real edits, even for the same fighter.
    std::error_code ec;
    std::filesystem::remove(capRecoveryFile(slot), ec);
    if (ec) { g_status = "Colors restored. Couldn't clear the recovery copy."; return; }
    g_cap_unsaved = false;
    g_cap_touched = false;
  }
#include "reset_editor.inc"

  void applySnap(const Target& shown, const Snap& s) {  // The step's own part, which may not be the one shown
    const Target t = fromKey(s.key);
    const std::string k = s.key, slot = slotOf(t), part = partOfKey(k);
    // Effects-only history must not dirty or reapply the fighter's outfit.
    // Check all other data first so linked edits still restore their parts.
    const auto& current = g_edits[k];
    const bool same_body = current.size() == s.ed.size() &&
      std::equal(current.begin(), current.end(), s.ed.begin(), [](const Edit& a, const Edit& b) {
        return a.has_lit == b.has_lit && a.has_shadow == b.has_shadow && a.derive == b.derive &&
               a.lit == b.lit && a.shadow == b.shadow;
      }) && g_vec_saved[part] == s.vec;
    if (same_body && s.has_cap && g_cap_slot == slot && g_fx_for == slot) {
      // An effects-only undo never dirties the outfit, even for a palette or
      // per-move change. Other pending edits keep their own save flags.
      if (s.has_fx) syncEffectPalette(slot, s.fx);
      capSync(s.cap);
      g_snap_kind = -1;
      return;
    }
    g_edits[k] = s.ed;
    const bool vec_changed = g_vec_saved[part] != s.vec;
    g_vec_saved[part] = s.vec;
    if (g_vecs_for == part)
      for (VecGroup& g : g_vecs) {
        auto it = s.vec.find(g.label);
        g.edited = it != s.vec.end();
        for (size_t i = 0; i < g.mids.size(); i++) {
          if (g.edited) vecSet(g.mids[i], g.paramOf(i), it->second.data());
          else vecRestore(g.mids[i], g.paramOf(i));
        }
        if (g.edited) std::memcpy(g.cur, it->second.data(), sizeof(g.cur));
        else if (!g.mids.empty() && vecOrig(g.mids.front(), g.param)) std::memcpy(g.cur, vecOrig(g.mids.front(), g.param), sizeof(g.cur));
      }
    if (s.has_fx) syncEffectPalette(slot, s.fx);
    if (s.has_cap && g_cap_slot == slot) capSync(s.cap);
    if (k == keyOf(shown)) { g_dirty = true; g_last_change = Clock::now() - std::chrono::seconds(1); }
    else {
      if (g_worn_key == k) g_worn_key.clear();  // Another part is made again when it's shown
      owePowered(k);
    }
    if (vec_changed) markUnsavedVecs(fromKey(k));
    else markUnsaved(fromKey(k));
    g_snap_kind = -1;
  }

  // Saved recolors go on by themselves, editor open or not. Once per fight, each part with something saved goes
  // through the whole pipeline (colors read, map, worn color, edits), one part after another.
  bool g_auto_done = false;
  std::vector<std::string> g_auto_queue;  // targets by key (indices change when the targets are found again)
  std::string g_auto_was;                 // the part shown before the queue (shown again after it)
  int g_auto_updates = 0;                 // Updates since the front part started. It's given up on after a while (its colors failed)
  int targetIndex(const std::string& key) {
    const std::string part = partOfKey(key);
    for (int i = 0; i < static_cast<int>(g_targets.size()); i++) if (partKey(g_targets[static_cast<size_t>(i)]) == part) return i;
    return -1;
  }
  void autoNext() {  // the next queued part that's still here, or the shown part back
    while (!g_auto_queue.empty() && (targetIndex(g_auto_queue.front()) < 0 ||
                                     (g_auto_queue.front() != partOfKey(g_auto_queue.front()) && !g_targets[static_cast<size_t>(targetIndex(g_auto_queue.front()))].powered)))
      g_auto_queue.erase(g_auto_queue.begin());
    if (g_auto_queue.empty()) {
      const int was = targetIndex(g_auto_was);
      if (was >= 0) g_target = was;
      g_powered_look = false;
      return;
    }
    g_target = targetIndex(g_auto_queue.front());
    g_powered_look = g_auto_queue.front() != partOfKey(g_auto_queue.front());
    g_dirty = true;
    g_last_change = Clock::now() - std::chrono::seconds(1);
    g_auto_updates = 0;
  }
  void autoQueue(const std::string& key) {  // With the editor closed, a part whose saved recolor goes on next (after any queued)
    if (std::find(g_auto_queue.begin(), g_auto_queue.end(), key) != g_auto_queue.end()) return;
    const bool idle = g_auto_queue.empty();
    if (idle) g_auto_was = shownPart() ? partKey(*shownPart()) : std::string();
    g_auto_queue.push_back(key);
    if (idle) autoNext();
  }
  void autoStop() {  // The editor opened, so stop switching parts under it
    if (g_auto_queue.empty()) return;
    g_auto_paused = g_auto_queue;
    g_auto_queue.clear();
    const int was = targetIndex(g_auto_was);
    if (was >= 0) g_target = was;
    g_powered_look = false;
  }
