
std::shared_ptr<const View> viewSnapshot() { return g_view.read(); }
View view() { return *viewSnapshot(); }
bool isOpen() { return g_view.isOpen() && !g_outside; }
void cameraForget();
namespace { void stopComparison(); }
void outsideTraining() {
  stopSpike();
  stopComparison();
  endEmitterSample();
  if (spotActive()) probeEnd({});
  if (!g_outside.exchange(true)) cameraForget();
  tex_upload::setActive(false);
}
// Game thread. While the editor scans the fighter (mapping, a pick, a selection's own scan) or runs the first-time
// setup, the fight is held (as the pause holds it with the editor open): a scan compares frames, and a fighter
// moving through its idle animation reads as a picture that kept changing (without it, most selection scans were
// refused in game).
bool setupRunning() { return g_setup_busy && GetTickCount64() - g_setup_busy_ms < 500; }
bool setupShown() { return g_setup_busy && GetTickCount64() - g_setup_busy_ms < 1500; }
void fightRan() { g_fx_fight_ticks++; }
bool holdsFight() { return g_open && (g_mapping || g_scan_on || g_pick_scanning || spotActive() || setupRunning()); }
void toggle() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kToggle, -1, 0}); }
void setLit(int region, uint32_t rgb) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kLit, region, rgb}); }
void setShadow(int region, uint32_t rgb) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kShadow, region, rgb}); }
void select(int region) { selectMany(region < 0 ? std::vector<int>{} : std::vector<int>{region}); }
void selectMany(const std::vector<int>& regions) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kSelect, -1, 0, {}, regions}); }
void setPairs(const std::vector<Pick>& picks, int mode) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kPairs, -1, static_cast<uint32_t>(std::clamp(mode, 0, 2)), picks, {}}); }
void reset(int region) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kReset, region, 0}); }
void relinkShadow(int region) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kRelink, region, 0}); }
void clearEffectList() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kCapClear, -1, 0}); }
void resetEffects(const effect_reset::Editor& editor, bool restore) {
  if (!editor.ready) return;
  Req q{kResetEffects, editor.project, restore ? 1u : 0u};
  q.text = editor.slot;
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(std::move(q));
}
void resetMatchingEffects(const effect_reset::Matches& selection) {
  if (selection.slot.empty() || !selection.count()) return;
  Req q{kResetEffects, selection.project, 2u};
  q.text = selection.slot;
  q.reset_matches = std::make_shared<effect_reset::Matches>(selection);
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(std::move(q));
}
bool hasEffectBackup(const effect_reset::Editor& editor) {
  try {
    effect_reset::Snapshot check;
    return effect_reset::readSnapshot(effect_reset::backupPath(g_dir, editor), editor, check);
  } catch (...) { return false; }
}
// Bind destructive actions to the exact frame the player reviewed.
static void queueColorRequest(const View& shown, Req q) {
  q.project = shown.project_id;
  q.shown_slot = shown.effect_slot;
  if (q.kind == kReset) q.shown_part = shown.color_key;
  if (q.kind == kSave || q.kind == kPaletteLoad || q.kind == kCopySlot || q.kind == kResetColor || q.kind == kImportRecolor) q.save_slots = shown.dirty_slots;
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(std::move(q));
}
void resetPart(const View& shown) { queueColorRequest(shown, {kReset, -1, 0}); }
void restorePreviousColor(const View& shown) { queueColorRequest(shown, {kPaletteLoad, -1, 1, {}, {}, shown.previous_color}); }
void resetColor(const View& shown) { queueColorRequest(shown, {kResetColor, -1, 0}); }
void nextTarget() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kNext, -1, 0}); }
void showPart(int id) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kPart, id, 0}); }
void showLook(int look) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kLook, -1, look ? 1u : 0u}); }
void remap() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kRemap, -1, 0}); }
void moveTexels(const std::vector<float>& points, float size, int region, bool only_loose) {
  Req q{kRegionMove, region, 0};
  q.nums = {size, only_loose ? 1.0f : 0.0f};
  q.nums.insert(q.nums.end(), points.begin(), points.end());
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(std::move(q));
}
void resetRegionChanges() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kRegionReset, -1, 0}); }
// A part's name for people, like "MAIN" -> "Body", "DI_FLARE_UNIQUEC" -> "DI wing" (Sol's),
// "BURGERSET_FRIP" -> "Burgerset frip".
std::string lookName(const std::string& chr) { return chr == "GIO" ? "Powered up" : "Second look"; }
std::string lookWhen(const std::string& chr) {
  static const std::pair<const char*, const char*> kWhen[] = {
      {"GIO", "a change that follows her tension, and her match win"},
      {"BKN", "the moment Faust's cinematic super hits her"},
      {"ABA", "scripted scenes only, never during a fight and not Jealous Rage"}};
  for (const auto& [c, w] : kWhen) if (chr == c) return w;
  return {};
}
std::string partLabel(const std::string& chr, const std::string& kind) {
  if (const std::string& n = partUse(chr, kind).first; !n.empty()) return n;
  return chr == "GIO" && kind == "WEP" ? std::string("Rei") : chr == "SOL" && kind == "WEP_E01" ? std::string("Iron Slab") : partName(kind);
}
std::string partWhen(const std::string& chr, const std::string& kind) { return partUse(chr, kind).second; }
std::string partName(const std::string& k) {
  if (const std::string e = equipOf(k); !e.empty()) return partName(unequipped(k)) + " skin " + std::to_string(std::atoi(e.c_str()));
  if (k == "MAIN") return "Body";
  if (k == "WEP") return "Weapon";
  if (k == "DI") return "DI";
  if (k == "DI_WEP") return "DI weapon";
  std::string n = k;
  if (n.find("FLARE") != std::string::npos) return n.rfind("DI_", 0) == 0 ? "DI wing" : "Flare";
  const size_t u = n.find("_UNIQUE");  // A material's own suffix, which tells people nothing
  if (u != std::string::npos) n.resize(u);
  std::string out;
  for (size_t i = 0; i < n.size(); i++) {
    const char c = n[i];
    out += c == '_' ? ' ' : i == 0 ? c : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (out.rfind("Wep", 0) == 0) out = "Weapon" + std::string(out.size() > 3 && std::isdigit(static_cast<unsigned char>(out[3])) ? " " : "") + out.substr(3);  // ("WEP2" -> "Weapon 2")
  if (out.rfind("Main ", 0) == 0) out = out.substr(5);           // ("MAIN_SHIRT" -> "Shirt")
  if (!out.empty()) out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
  return out;
}
void exportTextures() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kExport, -1, 0}); }
void groupSame(bool on) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kGroupSame, -1, on ? 1u : 0u}); }
// Import's own window (the editor's, not Windows' picker): where it opens, and the files ticked in it
std::wstring textureDir() {
  std::lock_guard<std::mutex> lk(g_tex_pick_m);
  return g_tex_pick_dir.empty() ? (g_dir / "export").wstring() : g_tex_pick_dir;
}
std::wstring exportsDir() { return (g_dir / "export").wstring(); }
void importTextureFiles(const std::vector<std::wstring>& files) {
  if (files.empty()) return;
  std::vector<std::filesystem::path> picked(files.begin(), files.end());
  std::sort(picked.begin(), picked.end());
  {
    std::lock_guard<std::mutex> lk(g_tex_pick_m);
    g_tex_pick.insert(g_tex_pick.end(), picked.begin(), picked.end());
    g_tex_added += static_cast<int>(picked.size());
  }
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back({kImportTex, -1, 0});
}
void logDrawn() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kLogDrawn, -1, 0}); }
void renameRegion(int region, const std::string& name) {
  std::string n;
  for (char c : name) if (c != '\t' && c != '\n' && c != '\r') n += c;  // Kept to one line in the file
  while (!n.empty() && n.back() == ' ') n.pop_back();
  if (n.size() > 48) n.resize(48);
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back({kRename, region, 0, {}, {}, n});
}
void setMaterialColor(int i, const float rgba[4]) {
  Req q{kVec, i, 0};
  std::memcpy(q.f, rgba, sizeof(q.f));
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(q);
}
void resetMaterialColor(int i) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kVecReset, i, 0}); }
void setMaterialPicture(int i, const std::wstring& file) {
  Req q{kPicFile, i, 0};
  q.wtext = file;
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(q);
}
void setEffectColor(int i, const float rgb[3], const std::string& slot) {
  Req q{kFx, i, 0};
  std::memcpy(q.f, rgb, sizeof(float) * 3);
  q.text = slot;
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(q);
}
void resetEffectColor(int i, const std::string& slot) { std::lock_guard<std::mutex> lock(g_m); Req q{kFxReset, i, 0}; q.text = slot; g_reqs.push_back(q); }
void setEffectColorFor(int i, const std::string& effect, const float rgb[3], const std::string& slot) {
  Req q{kFxOne, i, 0};
  std::memcpy(q.f, rgb, sizeof(float) * 3);
  q.text = slot + "\t" + effect;
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(q);
}
void resetEffectColorFor(int i, const std::string& effect, const std::string& slot) {
  std::lock_guard<std::mutex> lock(g_m);
  Req q{kFxOneReset, i, 0};
  q.text = slot + "\t" + effect;
  g_reqs.push_back(q);
}
void captureEffects() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kCapture, -1, 0}); }
void listRecolors() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kLists, -1, 0}); }
void saveRecolor(const View& shown) { queueColorRequest(shown, {kSave, -1, 0}); }
void deadSpike(const View& shown,SpikeAction action,const std::wstring& file) {
  Req q{kDeadSpike,static_cast<int>(action),0};
  q.wtext=file;
  queueColorRequest(shown,std::move(q));
}
void bakeRecolor(const View& shown, bool include_shared) { queueColorRequest(shown, {kBake, -1, include_shared ? 1u : 0u}); }
void bakeSlots(const View& shown, const std::vector<std::string>& slots) {
  Req q{kBakeAll, -1, 0};
  for (const auto& slot : slots) q.text += slot + "\n";
  queueColorRequest(shown, std::move(q));
}
std::vector<BakeCandidate> bakeCandidates() {  // (UI thread, when the list opens: the saved folders and the characters' maps)
  std::vector<BakeCandidate> out;
  std::error_code ec;
  try {  // (a folder changing while it's read: the list as far as it got, never a throw out of the menu)
  for (const auto& c : std::filesystem::directory_iterator(mod_projects::colors(g_dir), ec)) {
    if (!c.is_directory(ec)) continue;
    const std::string chr = narrow(c.path().filename().wstring());
    if (chr.empty() || chr[0] == '.') continue;
    std::set<std::string> colors;
    for (const auto& f : std::filesystem::directory_iterator(c.path(), ec)) {
      const std::string n = narrow(f.path().filename().wstring());
      if (n.size() >= 8 && n.rfind("Color", 0) == 0 && std::isdigit(static_cast<unsigned char>(n[5])) && std::isdigit(static_cast<unsigned char>(n[6])) && n[7] == '_')
        colors.insert(n.substr(0, 7));
    }
    std::set<std::string> mapped;  // the parts whose source the character's map knows
    for (const std::string& l : readLines(bakeMapFile(chr)))
      if (l.rfind("part\t", 0) == 0) { const size_t b = l.find('\t', 5); mapped.insert(l.substr(5, b == std::string::npos ? std::string::npos : b - 5)); }
    for (const std::string& col : colors) {
      BakeCandidate b;
      b.chr = chr;
      b.color = col;
      for (const std::string& k : savedKinds(chr, col)) {
        b.parts += (b.parts.empty() ? "" : ", ") + partLabel(chr, k);
        if (!mapped.count(k)) b.missing += (b.missing.empty() ? "" : ", ") + partLabel(chr, k);
      }
      for (const std::string& k : savedKinds(chr, col, true)) {
        b.parts += (b.parts.empty() ? "" : ", ") + partLabel(chr, k) + " (" + lookName(chr) + ")";
        if (!mapped.count(k)) b.missing += (b.missing.empty() ? "" : ", ") + partLabel(chr, k) + " (" + lookName(chr) + ")";
      }
      const uintmax_t fx = std::filesystem::file_size(fxFile(chr, col), ec);
      b.effects = !ec && fx > 0;
      if (!b.effects) {
        const uintmax_t cap = std::filesystem::file_size(capFile(chr + "/" + col), ec);
        b.effects = !ec && cap > 0;
      }
      if (b.parts.empty() && !b.effects) continue;
      out.push_back(std::move(b));
    }
  }
  } catch (...) {}
  return out;
}
void unbake(const BakedSlot& selected, bool cancel) {
  Req q{kUnbake, selected.revision, cancel ? 1u : 0u};
  q.text = selected.chr + "/" + selected.color;
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(std::move(q));
}
std::vector<BakedSlot> bakedSlots() {  // (UI thread: the folder read at most once a second)
  static std::vector<BakedSlot> cached;
  static ULONGLONG at = 0;
  if (GetTickCount64() - at < 1000) return cached;
  at = GetTickCount64();
  std::map<std::string, std::pair<int, std::filesystem::path>> latest;
  std::error_code ec;
  try {  // (a folder changing while it's read: the last list kept, never a throw out of the menu)
  if (!bakeRootOK()) { cached.clear(); return cached; }
  for (const auto& e : std::filesystem::directory_iterator(bakedDir(), ec)) {
    std::string key;
    int n = 0;
    if (!managedBake(e.path(),key,n)) continue;
    auto& l = latest[key];
    if (n > l.first) l = {n, e.path()};
  }
  if (ec) return cached;
  std::vector<BakedSlot> out;
  for (const auto& [slot, l] : latest) {
    const size_t c = slot.rfind("_Color");
    if (c == std::string::npos) continue;
    BakedSlot b;
    b.chr = slot.substr(0, c);
    for (const auto& fighter : gameinfo::roster)
      if (codeOf(b.chr) == fighter.code) { b.fighter = fighter.name; break; }
    b.color = slot.substr(c + 1);
    b.revision = l.first;
    b.pending_removal = pendingUnbake(l.second);
    const auto manifest = std::filesystem::path(l.second).replace_extension(".txt");
    b.unbaked = b.pending_removal || unbaked(manifest);
    if (b.color == kAllColors && bakeFileOK(manifest)) {
      std::set<std::string> sources;
      for (const auto& line : readLines(manifest)) {
        const auto delim = line.find('\t', 6);
        if (line.rfind("owner\t", 0) != 0 || delim == std::string::npos) continue;
        const auto owner = line.substr(delim + 1);
        const auto slash = owner.find('/');
        if (slash == std::string::npos || !bakeCode(owner.substr(0, slash))) continue;
        const auto color = owner.substr(slash + 1, 7);
        if (bakeColor(color)) sources.insert(owner.substr(0, slash) + " " + slotLabel(color));
      }
      b.sources.assign(sources.begin(), sources.end());
    }
    { std::lock_guard<std::mutex> lk(g_bake_stale_m); b.stale = g_bake_stale.count(slot) > 0; }
    b.mb = static_cast<double>(std::filesystem::file_size(l.second, ec)) / (1024.0 * 1024.0);
    const auto ft = std::filesystem::last_write_time(l.second, ec);
    char d[32] = "";
    if (!ec) {  // (a file gone meanwhile: no date, never a bad time to format)
      const auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(ft - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
      const std::time_t tt = std::chrono::system_clock::to_time_t(sys);
      std::tm tm{};
      if (localtime_s(&tm, &tt) == 0) std::strftime(d, sizeof d, "%Y-%m-%d %H:%M", &tm);
    }
    b.when = d;
    out.push_back(b);
  }
  cached = out;
  } catch (...) {}
  return cached;
}
int bakeQueueLeft() { return g_bake_left.load(); }
bool bakeResult(BakeResult& out) {
  std::lock_guard<std::mutex> lk(g_bake_result_m);
  if (g_bake_result_up) out = g_bake_result;
  return g_bake_result_up;
}
void bakeResultSeen() { std::lock_guard<std::mutex> lk(g_bake_result_m); g_bake_result_up = false; }
void discardAndClose() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kDiscardClose, -1, 0}); }
void cancelClose() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kCancelClose, -1, 0}); }
void restoreRecovery(bool restore) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kRecovery, -1, restore ? 1u : 0u}); }
void undo() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kUndo, -1, 0}); }
namespace {
  int regionAtDs(const DsCache& d, float u, float v) {
    if (d.w <= 0 || d.h <= 0 || u < 0 || v < 0 || u >= 1 || v >= 1) return -1;
    const int x = std::clamp(static_cast<int>(u * d.w), 0, d.w - 1), y = std::clamp(static_cast<int>(v * d.h), 0, d.h - 1);
    const uint16_t r = d.owner[static_cast<size_t>(y) * d.w + x];
    return r == 0xFFFF ? -1 : r;
  }
}
int textureRegionAt(float u, float v) {
  std::lock_guard<std::mutex> lk(g_prev_m);
  if (!g_prev_ds || g_prev_px.empty()) return -1;  // Uses the regions as the picture shows them, so a thin line widened there is picked there
  return regionAtDs(*g_prev_ds, u, v);
}
void listAllEffects() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kListEffects, -1, 0}); }
void onScreen(bool on) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kOnScreen, on ? 1 : 0, 0}); }
void hideEffect(const std::string& effect, bool hide) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kHide, hide ? 1 : 0, 0, {}, {}, effect}); }

void textureViewOpen(bool open) {
  g_texview_on = open;
  g_texview_ms = open ? std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count() : 0;
}
void textureViewMap(int map) { g_texview_map = std::clamp(map, 0, 2); }
bool textureView(int& serial, std::vector<uint8_t>& rgba, int& w, int& h, float box[4]) {  // Empty rgba means nothing to show
  std::lock_guard<std::mutex> lk(g_prev_m);
  if (serial == g_prev_serial) return false;
  serial = g_prev_serial;
  rgba = g_prev_px;
  w = g_prev_w;
  h = g_prev_h;
  std::memcpy(box, g_prev_box, sizeof(g_prev_box));
  return true;
}
void textureViewPlain(bool plain) { g_texview_plain = plain; }
namespace {
  void paintReq(int kind, float u, float v, const PaintBrush* b, std::vector<float> extra = {}) {
    std::lock_guard<std::mutex> lock(g_m);
    Req q{kind, -1, 0};
    q.nums = {u, v};
    if (b) {
      q.nums.insert(q.nums.end(), {static_cast<float>(b->map), static_cast<float>(b->blend), b->rgb[0], b->rgb[1], b->rgb[2], b->size, b->hardness,
                                   b->opacity, b->flow, b->eraser ? 1.0f : 0.0f, b->keep_region ? 1.0f : 0.0f});
    }
    q.nums.insert(q.nums.end(), extra.begin(), extra.end());
    g_reqs.push_back(q);
  }
}
void paintBegin(float u, float v, const PaintBrush& b) { paintReq(kPaintBegin, u, v, &b); }
void paintTo(float u, float v) { paintReq(kPaintTo, u, v, nullptr); }
void paintEnd() { paintReq(kPaintEnd, 0, 0, nullptr); }
void paintFill(float u, float v, const PaintBrush& b, int tolerance, bool contiguous) {
  paintReq(kPaintFill, u, v, &b, {static_cast<float>(tolerance), contiguous ? 1.0f : 0.0f});
}
void paintClear(int map) { paintReq(kPaintClear, static_cast<float>(map), 0, nullptr); }
void paintShape(float u0, float v0, float u1, float v1, const PaintBrush& b, int kind, bool filled) {
  paintReq(kPaintShape, u0, v0, &b, {static_cast<float>(kind), filled ? 1.0f : 0.0f, u1, v1});
}
void pickAt(float x, float y) {
  std::lock_guard<std::mutex> lock(g_m);
  Req q{kPickAt, -1, 0};
  q.f[0] = x;
  q.f[1] = y;
  g_reqs.push_back(q);
}
void previewEmitter(int index, uint32_t generation) {
  std::lock_guard<std::mutex> lock(g_m);
  g_preview_request = {index, generation, Clock::now() + std::chrono::milliseconds(120)};
}
void setSwatchColors(const fx_search::Swatches& keys, const float rgb[3], const std::string& slot, uint32_t gen, int gesture) {
  if (keys.empty()) return;
  Req q{kSwatches, gesture, gen};
  q.text = slot;
  std::memcpy(q.f, rgb, 3 * sizeof(float));
  q.swatches = std::make_shared<const fx_search::Swatches>(keys);
  std::lock_guard<std::mutex> lock(g_m);
  if (!g_reqs.empty() && g_reqs.back().kind == kSwatches && g_reqs.back().region == gesture) g_reqs.back() = std::move(q);
  else g_reqs.push_back(std::move(q));
}
void adjustSwatches(fx_search::Colors colors, const std::string& slot, uint32_t gen, int gesture) {
  if (colors.empty()) return;
  Req q{kSwatches, gesture, gen};
  q.text = slot;
  auto keys = std::make_shared<fx_search::Swatches>();
  for (const auto& row : colors) keys->insert(row.first);
  q.swatches = keys;
  q.tones = std::make_shared<const fx_search::Colors>(std::move(colors));
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(std::move(q));
}
void storeLinks(const std::string& slot, ColorLinks links) {
  Req q{kLinks, 0, 0};
  q.text = slot;
  q.links = std::make_shared<const ColorLinks>(std::move(links));
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(std::move(q));
}
void recolorLink(const std::string& slot, const std::string& name, const float* color, bool shade) {
  Req q{kLinks, 1, 0};
  q.text = slot + "\t" + name;
  std::copy_n(color, 3, q.f);
  q.f[3] = shade ? 1.f : 0.f;
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back(std::move(q));
}
void scanEffects() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kProbeAt, 1, 0}); }
void endEffectScan(bool picked) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kProbeAt, 2, picked ? 1u : 0u}); }
void probeAt(float x, float y) {
  std::lock_guard<std::mutex> lock(g_m);
  Req q{kProbeAt, -1, 0};
  q.f[0] = x;
  q.f[1] = y;
  g_reqs.push_back(q);
}
bool probeWanted(int& id, int& frame, float& x, float& y) {
  std::lock_guard<std::mutex> lk(g_probe_m);
  if (!g_probe.on || g_probe.frame < 0 || g_probe.grabbed || g_probe.failed || nowMs() - g_probe.ms < 50.0) return false;
  id = g_probe.id;
  frame = g_probe.frame;
  x = g_probe.xy[0];
  y = g_probe.xy[1];
  return true;
}
void probeGrabbed(int id, int frame, const uint8_t* px, const std::vector<uint8_t>& rgb, int w, int h) {
  std::lock_guard<std::mutex> lk(g_probe_m);
  if (!g_probe.on || id != g_probe.id || frame != g_probe.frame || frame < 0 || static_cast<size_t>(frame) >= g_probe.shots.size()) return;
  if (g_probe.screen) {
    g_probe.rgb = rgb;
    g_probe.width = w;
    g_probe.height = h;
  } else std::memcpy(g_probe.shots[static_cast<size_t>(frame)].data(), px, 75);
  g_probe.grabbed = true;
}
void probeFailed(int id, const std::string& why) {
  std::lock_guard<std::mutex> lk(g_probe_m);
  if (!g_probe.on || id != g_probe.id) return;
  g_probe.why = why;
  g_probe.failed = true;
}
void redo() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kRedo, -1, 0}); }
void exportRecolor() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kExportRecolor, -1, 0}); }
void importRecolor(const View& shown, const std::string& file) { queueColorRequest(shown, {kImportRecolor, -1, 0, {}, {}, file}); }
void savePalette(const std::string& file, const std::string& name, const std::string& author, const std::string& note) {
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back({kPaletteSave, -1, 0, {}, {}, file + '\x1f' + name + '\x1f' + author + '\x1f' + note});
}
void loadPalette(const View& shown, const std::string& file) { queueColorRequest(shown, {kPaletteLoad, -1, 0, {}, {}, file}); }
void editPalette(const std::string& file, const std::string& name, const std::string& author, const std::string& note) {
  std::lock_guard<std::mutex> lock(g_m);
  g_reqs.push_back({kPaletteEdit, -1, 0, {}, {}, file + '\x1f' + name + '\x1f' + author + '\x1f' + note});
}
void deletePalette(const std::string& file) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kPaletteDelete, -1, 0, {}, {}, file}); }
void copyToSlot(const View& shown, const std::string& slot) { queueColorRequest(shown, {kCopySlot, -1, 0, {}, {}, slot}); }
void readColorsAgain() { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kReread, -1, 0}); }
void setCapturedColor(int i, const float rgb[3], uint32_t gen) {
  std::lock_guard<std::mutex> lock(g_m);
  Req q{kCap, i, gen};
  std::memcpy(q.f, rgb, sizeof(float) * 3);
  g_reqs.push_back(q);
}
void setCapturedMatColor(int i, const float rgb[3], uint32_t gen) {
  std::lock_guard<std::mutex> lock(g_m);
  Req q{kMat, i, gen};
  std::memcpy(q.f, rgb, sizeof(float) * 3);
  g_reqs.push_back(q);
}
void resetCapturedMatColor(int i, uint32_t gen) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kMatReset, i, gen}); }
void resetCapturedColor(int i, uint32_t gen) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kCapReset, i, gen}); }
// Outside training the saved recolors show through their bakes only: the runtime pass that put them on the menus'
// and fights' models (a scan of the loaded objects every second) is off. It stays here, behind this switch.
constexpr bool kRuntimeRecolors = false;
void menuUpdate(bool in_fight) {
  try { bakeMountAll(); } catch (...) {}  // (the saved bakes go on at the first menu, whatever screen)
  if (kRuntimeRecolors) menuUpdateNow(in_fight);
  else {
    static bool released = false;  // (anything a runtime pass put on, let go once)
    if (!released) { released = true; menuRelease_(); }
  }
}
void menuRelease() { menuRelease_(); }
void probeStopForFight();
void battleGone() {
  stopSpike();
  stopComparison();
  endEmitterSample();
  tex_upload::setActive(false);
  // The same training fight, only stalled: nothing's over. (The engine's address can be reused by a new fight, so the
  // fighters' meshes must still be the ones found.)
  if (asw_engine::get() && asw_engine::get() == g_fight && !g_targets.empty() && std::all_of(g_targets.begin(), g_targets.end(), [](const Target& t) {
        if (t.items.size() != t.mids.size() + t.comps.size()) return false;
        for (size_t j = 0; j < t.comps.size(); j++)
          if (!Kept{t.comps[j], t.items[t.mids.size() + j]}.alive()) return false;
        return true;
      }))
    return;
  probeStopForFight();
  if (!asw_engine::get()) { soloCameraOff(); cameraForget(); }  // (fight gone: the free camera goes too. A pause keeps it; dllmain turns it off outside training)
  {  // Textures ticked for this fight's fighter don't go on the next one's
    std::lock_guard<std::mutex> lk(g_tex_pick_m);
    g_tex_pick.clear();
    g_tex_added = 0;
  }
  g_tex_front.clear();
  g_tex_home.clear();
  g_tex_all = g_tex_done = 0;
  g_setup_home.clear();
  scanShowOthers();  // Left the fight during a scan: what it hid is shown again while it's still there
  for (RxPart& p : g_rx.parts) {  // The fight's over. Only its file is kept, for saving, and unfinished textures are dropped when done
    unroot(p.shown); p.shown = Shown{}; p.failed = true;
    if (p.job.valid()) g_png_orphans.push_back(std::move(p.job));
  }
  g_rx.live = false;
  g_my_chr.clear(); g_my_color.clear();
  capStage();  // Only live modules are written. Before the slot's, as a capture may hold a slot edit as its original
  fxRestore();
  if (!g_smear_pool.empty()) g_pool_last_fight = g_smear_pool;  // (its material copies wait until it's gone)
  for (const std::string& k : g_hold) reloadSlot(k.substr(0, k.find('/')), k.substr(k.find('/') + 1));  // Saved during the fight, so read them again now
  g_hold.clear();
  g_smeared.clear();  // The effect pool goes with the fight, so these are let go without being touched
  g_matdressed.clear();
  g_direct.clear();
  g_hid.clear();
  g_hidden.clear();
  forgetMoves();
  g_smear_pool.clear();
    g_smear_scanned = false;
  { std::lock_guard<std::mutex> lk(g_smear_new_m); g_smear_new.clear(); }
  g_smear_live.clear();
  g_named.clear();
  g_tpl_mats.clear();
  g_tpl_direct.clear();
}
