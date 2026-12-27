// ---- recolor sharing ----
namespace {
  const auto& kShareCodes = gameinfo::chara_codes;  // The game's character numbers. Jam's and Robo-Ky's models are under USG and ABS
  std::string codeOfChara(int c) { return c >= 0 && c < static_cast<int>(std::size(kShareCodes)) ? kShareCodes[c] : std::string(); }
  bool plainName(const std::string& v, size_t lo, size_t hi) {
    if (v.size() < lo || v.size() > hi) return false;
    for (char c : v) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') return false;
    return true;
  }
  bool slotName(const std::string& v) { return v.size() == 7 && v.compare(0, 5, "Color") == 0 && std::isdigit(static_cast<unsigned char>(v[5])) && std::isdigit(static_cast<unsigned char>(v[6])); }
  float screenX(UObject* pawn) {  // A fighter's x position on screen, or -1 if it can't be told
    static UObject* gs = cdo(STR("/Script/Engine.Default__GameplayStatics"));
    static UFunction* get_pc = fn(STR("/Script/Engine.GameplayStatics:GetPlayerController"));
    static UFunction* project = fn(STR("/Script/Engine.GameplayStatics:ProjectWorldToScreen"));
    if (!gs || !get_pc || !project || !pawn) return -1;
    alignas(8) uint8_t a[24] = {};
    *reinterpret_cast<UObject**>(a) = pawn;
    gs->ProcessEvent(get_pc, a);
    UObject* pc = *reinterpret_cast<UObject**>(a + 16);
    if (!pc) return -1;
    const Vec at = actorVec(pawn, STR("/Script/Engine.Actor:K2_GetActorLocation"));
    alignas(8) uint8_t b[32] = {};
    *reinterpret_cast<UObject**>(b) = pc;
    std::memcpy(b + 8, &at, sizeof(at));
    gs->ProcessEvent(project, b);
    return b[0x1D] ? *reinterpret_cast<float*>(b + 0x14) : -1;
  }
  void put32(std::vector<uint8_t>& o, uint32_t v) { for (int i = 0; i < 4; i++) o.push_back(static_cast<uint8_t>(v >> (8 * i))); }
  void putStr(std::vector<uint8_t>& o, const std::string& v) { put32(o, static_cast<uint32_t>(v.size())); o.insert(o.end(), v.begin(), v.end()); }
  struct Reader {  // Bounds checked, since these are the opponent's bytes
    const std::vector<uint8_t>& d; size_t at = 0; bool ok = true;
    uint32_t u32() { if (at + 4 > d.size()) { ok = false; return 0; } uint32_t v = 0; for (int i = 0; i < 4; i++) v |= uint32_t(d[at + i]) << (8 * i); at += 4; return v; }
    std::string str(size_t max) { const uint32_t n = u32(); if (!ok || n > max || at + n > d.size()) { ok = false; return {}; } std::string v(d.begin() + at, d.begin() + at + n); at += n; return v; }
    const uint8_t* bytes(size_t n) { if (at + n > d.size()) { ok = false; return nullptr; } const uint8_t* p = d.data() + at; at += n; return p; }
  };
  void shareSaveNow() {
    std::string slot;
    { std::lock_guard<std::mutex> lk(g_share_m); slot.swap(g_share_save_slot); }
    if (slot.empty()) return;
    auto say = [](const std::string& m) { std::lock_guard<std::mutex> lk(g_share_m); g_share_status = m; COMBO_LOG("share: " + m); };
    if (g_rx.chr.empty() || g_rx.stpl.empty()) { say("Nothing received to save."); return; }
    if (!slotName(slot)) { say("Pick a slot."); return; }
    const std::string file = "received_" + g_rx.chr + "_" + g_rx.color + "_" + nowStamp() + ".stpl";  // Kept as a palette too
    std::error_code ec;
    std::filesystem::create_directories(paletteDir(g_rx.chr), ec);
    {
      std::ofstream f(paletteDir(g_rx.chr) / file, std::ios::binary | std::ios::trunc);
      f.write(g_rx.stpl.data(), static_cast<std::streamsize>(g_rx.stpl.size()));
      if (!f.good()) { say("Couldn't save."); return; }
    }
    Target to;
    to.chr = g_rx.chr; to.color = slot; to.kind = "MAIN";
    if (g_rx.live) g_hold.insert(to.chr + "/" + slot);  // A fight is running, so it keeps its look. The slot's new recolor applies from the next fight
    // importRecolorPath verifies and keeps the previous slot before replacement.
    const std::string r = importRecolorPath(to, paletteDir(to.chr) / file);
    COMBO_LOG("share: " + r + " (palette " + file + ")");
    say(r.rfind("Imported", 0) == 0 ? "Saved to " + slotLabel(slot) + "." : r);
  }
}

void shareNoteSides(int local_side) {
  g_my_chr.clear(); g_my_color.clear();
  // The fighters on show, meaning pawns with a visible mesh wearing a character's color (the Park keeps hidden
  // ones around).
  std::vector<UObject*> pawns = fighters(), comps;
  allOf(STR("SkeletalMeshComponent"), comps);
  std::map<UObject*, std::map<std::string, int>> slots;  // pawn -> "chr/color" -> materials. The color with the most is its own
  for (UObject* c : comps) {
    if (!c || !whole(c) || !isVisible(c)) continue;
    UObject* owner = c->GetOuterPrivate();
    if (std::find(pawns.begin(), pawns.end(), owner) == pawns.end()) continue;
    for (int i = 0, n = numMaterials(c); i < n && i < 32; i++) {
      std::string name, kind, chr, color;
      UObject* m = material(c, i);
      if (isDynamic(m) && colorSource(m, name, kind) && slotOfPath(name, chr, color)) slots[owner][chr + "/" + color]++;
    }
  }
  auto slotOf = [&](UObject* p) {
    std::string best;
    int most = 0;
    for (const auto& [k, n] : slots[p]) if (n > most) { most = n; best = k; }
    return best;
  };
  std::vector<UObject*> shown;
  for (const auto& [p, m] : slots) if (!m.empty()) shown.push_back(p);
  const std::string me = codeOfChara(combo_trials::playerChara()), them = codeOfChara(combo_trials::opponentChara());
  UObject* mine = nullptr;
  if (!me.empty() && !them.empty() && me != them) {  // Different characters, so ours is the one playing our character
    for (UObject* p : shown) if (slotOf(p).substr(0, 3) == me) mine = mine ? reinterpret_cast<UObject*>(-1) : p;
    if (mine == reinterpret_cast<UObject*>(-1)) mine = nullptr;  // Two matched, so we can't tell
  }
  if (!mine && shown.size() == 2) {  // A mirror match. P1 starts on the left of the screen
    const float x0 = screenX(shown[0]), x1 = screenX(shown[1]);
    if (x0 >= 0 && x1 >= 0 && x0 != x1) {
      UObject* p1 = x0 < x1 ? shown[0] : shown[1];
      mine = local_side == 0 ? p1 : (p1 == shown[0] ? shown[1] : shown[0]);
    }
  }
  if (!mine) { COMBO_LOG("share: " + std::to_string(shown.size()) + " fighters on show (" + me + " vs " + them + "), ours not told"); return; }
  const std::string k = slotOf(mine);
  g_my_chr = k.substr(0, k.find('/'));
  g_my_color = k.substr(k.find('/') + 1);
  COMBO_LOG("share: we're P" + std::to_string(local_side + 1) + " in " + g_my_chr + " " + g_my_color + " (" + std::to_string(shown.size()) + " fighters on show)");
}

int sharePayload(std::vector<uint8_t>& out, std::string& why) {
  out.clear();
  if (g_my_chr.empty()) { why = "our fighter's slot isn't known"; return 2; }
  const std::string pre = g_my_chr + "/" + g_my_color + "/";
  std::vector<std::pair<std::string, const TexKept*>> parts;
  for (const auto& [key, k] : g_menu_tex) {
    if (key.rfind(pre, 0) != 0 || !k.shown.base) continue;
    auto on = g_menu.find(key);
    if (on != g_menu.end() && on->second.shown.base == k.shown.base) parts.push_back({key.substr(pre.size()), &k});  // The one on our fighter
  }
  if (parts.empty()) {
    std::error_code ec;
    if (slotFiles(g_my_chr, g_my_color).empty()) { why = "no recolor saved for " + g_my_chr + " " + g_my_color; return 2; }
    why = "the recolor's textures aren't made yet";
    return 1;
  }
  for (const auto& [kind, k] : parts)
    if (!k->packed.valid() || k->packed.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { why = "still packing"; return 1; }
  Target t;
  t.chr = g_my_chr; t.color = g_my_color; t.kind = "MAIN";
  std::string stpl;
  if (writeRecolor(t, g_dir / "share_out.stpl", "").empty()) {
    const auto b = readBytes(g_dir / "share_out.stpl");
    stpl.assign(b.begin(), b.end());
  }
  out.insert(out.end(), {'S', 'R', 'C', '1'});
  putStr(out, g_my_chr);
  putStr(out, g_my_color);
  putStr(out, stpl);
  put32(out, static_cast<uint32_t>(parts.size()));
  for (const auto& [kind, k] : parts) {
    const Packed& p = k->packed.get();
    if (!p.ok) { out.clear(); why = underWine() ? "recolors aren't sent from Linux / Proton" : "a texture couldn't be packed"; return 2; }
    putStr(out, kind);
    std::string vecs;
    if (const auto* v = menuVecs(pre + kind))
      for (const auto& [label, c] : *v) {
        char b[96];
        snprintf(b, sizeof(b), "\t%g %g %g %g\n", c[0], c[1], c[2], c[3]);
        vecs += oneLine(label) + b;
      }
    putStr(out, vecs);
    for (int i = 0; i < 2; i++) {
      put32(out, static_cast<uint32_t>(p.w[i]));
      put32(out, static_cast<uint32_t>(p.h[i]));
      put32(out, static_cast<uint32_t>(p.z[i].size()));
      out.insert(out.end(), p.z[i].begin(), p.z[i].end());
    }
  }
  why = std::to_string(parts.size()) + " parts, " + std::to_string(out.size() / 1024) + " KB";
  return 0;
}

bool shareTake(const std::vector<uint8_t>& d, std::string& why) {
  Reader r{d};
  const uint8_t* magic = r.bytes(4);
  if (!magic || std::memcmp(magic, "SRC1", 4) != 0) { why = "not a recolor"; return false; }
  Rx rx;
  rx.chr = r.str(16);
  rx.color = r.str(16);
  rx.stpl = r.str(24 * 1024 * 1024);
  const uint32_t n = r.u32();
  if (!r.ok || !plainName(rx.chr, 3, 8) || !slotName(rx.color) || n > 8) { why = "bad header"; return false; }
  const std::string theirs = codeOfChara(combo_trials::opponentChara());
  if (rx.chr.substr(0, 3) != theirs) { why = "it's for " + rx.chr + ", the opponent plays " + (theirs.empty() ? "?" : theirs); return false; }
  if (rx.chr == g_my_chr && rx.color == g_my_color) { why = "it's our own slot"; return false; }
  if (g_my_chr.empty() && rx.chr.substr(0, 3) == codeOfChara(combo_trials::playerChara())) { why = "a mirror with our side not known"; return false; }
  if (rx.stpl.rfind("STPL ", 0) != 0) rx.stpl.clear();  // No recolor file, so it's shown but not saved
  struct Pic { int w, h; std::vector<uint8_t> z; };
  std::vector<std::shared_ptr<std::array<Pic, 2>>> pics_of;
  for (uint32_t i = 0; i < n; i++) {
    RxPart part;
    part.kind = r.str(16);
    const std::string vecs = r.str(64 * 1024);
    if (!r.ok || !plainName(part.kind, 2, 24)) { why = "bad part"; return false; }
    std::istringstream vs(vecs);
    std::string line;
    while (std::getline(vs, line)) {
      const size_t tab = line.find('\t');
      std::array<float, 4> c{};
      std::istringstream nums(tab == std::string::npos ? std::string() : line.substr(tab + 1));
      if (tab != std::string::npos && (nums >> c[0] >> c[1] >> c[2] >> c[3]) && part.vecs.size() < 64) {
        for (float& f : c) f = std::isfinite(f) ? std::clamp(f, -100.0f, 100.0f) : 0.0f;
        part.vecs[line.substr(0, tab)] = c;
      }
    }
    auto pics = std::make_shared<std::array<Pic, 2>>();
    for (int k = 0; k < 2; k++) {
      Pic& p = (*pics)[k];
      p.w = static_cast<int>(r.u32());
      p.h = static_cast<int>(r.u32());
      const uint32_t zn = r.u32();
      const uint8_t* z = r.bytes(zn);
      if (!r.ok || !z || p.w <= 0 || p.h <= 0 || p.w > 4096 || p.h > 4096) { why = "bad picture"; return false; }
      p.z.assign(z, z + zn);
    }
    rx.parts.push_back(std::move(part));
    pics_of.push_back(pics);
  }
  {  // All read and checked. The parts now run one by one on a single worker, each handed over when done
    auto proms = std::make_shared<std::vector<std::promise<Pngs>>>(rx.parts.size());
    for (size_t i = 0; i < rx.parts.size(); i++) rx.parts[i].job = (*proms)[i].get_future();
    g_png_orphans.push_back(std::async(std::launch::async, [pics_of, proms]() {  // (worker) Unpacks, checks, and makes them into our own PNGs
      for (size_t i = 0; i < pics_of.size(); i++) {
        Pngs out;
        try {
          for (int k = 0; k < 2; k++) {
            Image im;
            im.w = (*pics_of[i])[k].w; im.h = (*pics_of[i])[k].h;
            im.px = lzmsUnpack((*pics_of[i])[k].z.data(), (*pics_of[i])[k].z.size(), static_cast<size_t>(im.w) * im.h * 4);
            if (im.px.empty()) { out = Pngs{}; break; }
            (k ? out.sss : out.base) = encodePng(im, false);  // Already in the form the texture takes
          }
        } catch (...) {
          out = Pngs{};  // Out of memory or similar, so it isn't shown
        }
        try { (*proms)[i].set_value(std::move(out)); } catch (...) {}
      }
      return Pngs{};
    }));
  }
  for (RxPart& p : g_rx.parts) {  // An earlier one's textures are let go. Its unfinished work is dropped when done, never waited on
    unroot(p.shown);
    if (p.job.valid()) g_png_orphans.push_back(std::move(p.job));
  }
  g_rx = std::move(rx);
  g_rx.live = true;
  { std::lock_guard<std::mutex> lk(g_share_m); g_share_info = g_rx.chr + " " + g_rx.color; g_share_status.clear(); }
  why = g_rx.chr + " " + g_rx.color + ", " + std::to_string(n) + " parts" + (g_rx.stpl.empty() ? " (no recolor file: can't be saved)" : "");
  return true;
}

std::string shareInfo() { std::lock_guard<std::mutex> lk(g_share_m); return g_share_info; }
std::string shareSaveStatus() { std::lock_guard<std::mutex> lk(g_share_m); return g_share_status; }
bool slotHasRecolor(const std::string& chr, const std::string& color) { return !chr.empty() && !slotFiles(chr, color).empty(); }
void shareSave(const std::string& slot) { std::lock_guard<std::mutex> lk(g_share_m); g_share_save_slot = slot; g_share_status = "Saving..."; }

void setShadowFollows(bool on) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kFollow, -1, on ? 1u : 0u}); }
void setBlackout(bool on) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kBlackout, -1, on ? 1u : 0u}); }
void setFreeCamera(bool on) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kCamera, -1, on ? 1u : 0u}); }
void cameraPan(float dx, float dy) { addTo(g_pan_dx, dx); addTo(g_pan_dy, dy); }
void setFollow(bool on) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kFollowSel, -1, on ? 1u : 0u}); }
bool tagAt(float& x, float& y) {
  x = g_tag_x;
  y = g_tag_y;
  return x >= 0.0f && y >= 0.0f;
}
bool scanWanted(int& id, int& frame, int& frames, int& groups) {
  std::lock_guard<std::mutex> lk(g_scan_m);
  if (g_scan_frame < 0 || g_scan_grabbed || g_scan_done || nowMs() - g_scan_ms < 50.0) return false;
  id = g_scan_id;
  frame = g_scan_frame;
  frames = g_scan_frames;
  groups = g_scan_groups;
  return true;
}
bool scanWhole() { std::lock_guard<std::mutex> lk(g_scan_m); return g_scan_whole; }
void scanGrabbed(int id, int frame) {
  std::lock_guard<std::mutex> lk(g_scan_m);
  if (id == g_scan_id && frame == g_scan_frame) g_scan_grabbed = true;
}
bool scanPoint(float& x, float& y) {
  std::lock_guard<std::mutex> lk(g_scan_m);
  if (!g_scan_point_on) return false;
  x = g_scan_point[0];
  y = g_scan_point[1];
  return true;
}
void scanFailed(int id, const std::string& why) {
  std::lock_guard<std::mutex> lk(g_scan_m);
  if (id != g_scan_id || g_scan_frame < 0) return;  // From an old scan
  g_scan_out.clear();
  g_scan_w = g_scan_h = 0;
  g_scan_why = why;
  g_scan_done = true;
}
void scanResult(int id, int screen_w, int screen_h, std::vector<ScanSample>& samples) {
  std::lock_guard<std::mutex> lk(g_scan_m);
  if (id != g_scan_id || g_scan_frame < 0) return;  // From an old scan
  g_scan_out.swap(samples);
  g_scan_w = screen_w;
  g_scan_h = screen_h;
  g_scan_done = true;
}
bool freeCameraKeys() { return g_cam_keys; }
bool freeCameraOn() { return g_cam.on; }
float freeCameraFovNow() { return g_cam_fov; }
void setFreeCameraFov(float deg) { g_fov_want = deg; }
void overlayFrame(bool typing, int screen_w, int screen_h) {
  g_typing = typing;
  if (screen_w > 0 && screen_h > 0) g_aspect = static_cast<float>(screen_w) / static_cast<float>(screen_h);
}
void cameraInput(float dx, float dy, float wheel) {
  addTo(g_cam_dx, dx); addTo(g_cam_dy, dy); addTo(g_cam_wheel, wheel);
}
// The free camera's view goes in where the engine hands the view to the renderer, ULocalPlayer::GetViewPoint.
// It's found by its opening bytes and was checked in the game's code, where it copies the camera manager's
// view (player controller at +0x30, camera manager at +0x2C0). After the game's own view, ours replaces
// location, rotation and field of view, with no black bars and none of the game camera's post process. The
// game's camera keeps running underneath, untouched, so turning ours off just means not replacing. Without
// the hook (a game update moved it), the level's spare CameraActor becomes the view target instead (below).
using GetViewPointFn = void(__fastcall*)(void* self, uint8_t* view, int pass);
GetViewPointFn g_get_view_point = nullptr;
bool g_view_hooked = false;
std::atomic<bool> g_view_on{false};  // When set, ours replaces the game's
std::atomic<double> g_view_ms{0};    // When it was last set. It ends once the battle update stops setting it
float g_view_pose[7] = {};           // location, pitch yaw roll, field of view (FMinimalViewInfo's first fields)
void __fastcall viewPointHook(void* self, uint8_t* view, int pass) {
  g_get_view_point(self, view, pass);
  if (!g_preview.late.empty()) previewBeforeDraw();
  if (!view || !g_view_on || nowMs() - g_view_ms > 250.0) return;
  std::memcpy(view, g_view_pose, sizeof(g_view_pose));
  view[0x30] &= ~1;                               // Clear bConstrainAspectRatio for no black bars
  *reinterpret_cast<float*>(view + 0x38) = 0.0f;  // PostProcessBlendWeight 0, so none of the game camera's post process
}
// The view comes from the player's camera manager. Found live, its view target's POV is at +0xEA0+0x10 and
// its camera cache at +0x1B00, rebuilt every frame from the view target. So the free camera makes the battle
// level's spare CameraActor the view target and moves that actor, and the camera manager reads it in its own
// update, later in the frame. Turning it off brings the game's own view target back.
UObject* g_cam_pc = nullptr;      // the battle's player controller
UObject* g_cam_actor = nullptr;   // the level's spare CameraActor, our camera
UObject* g_cam_orig = nullptr;    // the view target the game had
void setViewTarget(UObject* pc, UObject* target) {
  static UFunction* f = fn(STR("/Script/Engine.PlayerController:SetViewTargetWithBlend"));
  if (!f || !pc || !target) return;
  alignas(8) uint8_t prm[0x20] = {};
  *reinterpret_cast<UObject**>(prm) = target;  // Blend time 0, so it switches at once
  pc->ProcessEvent(f, prm);
}
UObject* cameraManager() { return g_cam_pc ? *reinterpret_cast<UObject**>(reinterpret_cast<uint8_t*>(g_cam_pc) + 0x2C0) : nullptr; }
UObject* viewTarget() { UObject* m = cameraManager(); return m ? *reinterpret_cast<UObject**>(reinterpret_cast<uint8_t*>(m) + 0xEA0) : nullptr; }
float angleTo(float from, float to) { return std::remainder(to - from, 360.0f); }  // the short way round, in degrees
// Screen <-> world through the engine's own projection, the player controller's. That goes through
// GetViewPoint, so it's the view as drawn (ours included), with the engine's own rules for the field of view
// and the frame's shape. Screen positions are in the viewport's pixels. g_vw x g_vh is the viewport, read
// once per camera update (0 when not available, and then the camera's own math is used instead).
float g_vw = 0.0f, g_vh = 0.0f;
void readViewport() {
  static UFunction* f = fn(STR("/Script/Engine.PlayerController:GetViewportSize"));
  g_vw = g_vh = 0.0f;
  if (!f || !g_cam_pc) return;
  alignas(8) uint8_t p[16] = {};  // SizeX at 0, SizeY at 4
  g_cam_pc->ProcessEvent(f, p);
  const int x = *reinterpret_cast<int*>(p), y = *reinterpret_cast<int*>(p + 4);
  if (x > 0 && y > 0) { g_vw = static_cast<float>(x); g_vh = static_cast<float>(y); }
}
bool toScreen(const Vec& q, float s[2]) {
  static UFunction* f = fn(STR("/Script/Engine.PlayerController:ProjectWorldLocationToScreen"));
  if (!f || !g_cam_pc) return false;
  alignas(8) uint8_t p[0x20] = {};  // WorldLocation at 0, ScreenLocation at 0xC, bPlayerViewportRelative 0x14, ReturnValue 0x15
  std::memcpy(p, &q, sizeof(q));
  g_cam_pc->ProcessEvent(f, p);
  if (!p[0x15]) return false;
  std::memcpy(s, p + 0xC, sizeof(float) * 2);
  return true;
}
bool toRay(float sx, float sy, std::array<float, 6>& ray) {
  static UFunction* f = fn(STR("/Script/Engine.PlayerController:DeprojectScreenPositionToWorld"));
  if (!f || !g_cam_pc) return false;
  alignas(8) uint8_t p[0x30] = {};  // ScreenX 0, ScreenY 4, WorldLocation 8, WorldDirection 0x14, ReturnValue 0x20
  const float at[2] = {sx, sy};
  std::memcpy(p, at, sizeof(at));
  g_cam_pc->ProcessEvent(f, p);
  if (!p[0x20]) return false;
  std::memcpy(ray.data(), p + 8, sizeof(float) * 6);
  return true;
}
// The tangent of the view's vertical half-angle. Measured through the engine once our view is up, otherwise
// worked out from the horizontal field of view and the frame's shape.
float halfTanV() {
  std::array<float, 6> mid{}, top{};
  if (g_vw > 0.0f && g_view_on && toRay(g_vw * 0.5f, g_vh * 0.5f, mid) && toRay(g_vw * 0.5f, 0.0f, top)) {
    const float c = mid[3] * top[3] + mid[4] * top[4] + mid[5] * top[5];
    if (c > 0.1f && c < 0.9999f) return std::sqrt(1.0f - c * c) / c;
  }
  return std::tan(g_cam_fov * 0.5f / 57.2958f) / g_aspect;
}
// Sets the goal to the whole fighter from where the camera looks now, with their height and some room in
// view for the frame's shape (the field of view is horizontal).
void portraitGoal() {
  const float half_h = halfTanV();
  g_cam.gpivot[0] = 0.0f; g_cam.gpivot[1] = 0.0f; g_cam.gpivot[2] = g_fighter_h * 0.5f;
  g_cam.gdist = std::clamp(g_fighter_h * 0.625f / (std::max)(half_h, 0.05f), 150.0f, 1500.0f);
  g_cam.gpitch = 5.0f;
  g_cam.gyaw = g_cam.yaw;
}
// Projects a world point to the screen with the camera as last set, giving 0..1 across and down, and its
// depth.
bool project(const Vec& q, float aspect, float& sx, float& sy, float& depth) {
  const float* L = g_cam_pose; const float* F = g_cam_pose + 3; const float* Rv = g_cam_pose + 6; const float* U = g_cam_pose + 9;
  const float v[3] = {q.x - L[0], q.y - L[1], q.z - L[2]};
  depth = v[0] * F[0] + v[1] * F[1] + v[2] * F[2];
  if (depth < 1.0f) return false;
  if (g_vw > 0.0f) {  // The engine's projection, which is the view as drawn
    float px[2];
    if (!toScreen(q, px)) return false;
    sx = px[0] / g_vw;
    sy = px[1] / g_vh;
    return true;
  }
  const float th = std::tan(g_cam_fov * 0.5f / 57.2958f), tv = th / aspect;
  sx = ((v[0] * Rv[0] + v[1] * Rv[1] + v[2] * Rv[2]) / (depth * th) + 1.0f) * 0.5f;
  sy = (1.0f - (v[0] * U[0] + v[1] * U[1] + v[2] * U[2]) / (depth * tv)) * 0.5f;
  return true;
}
// The line of sight through a screen point (pixels of a w x h frame), as origin and direction.
std::array<float, 6> rayAt(float px, float py, int w, int h) {
  std::array<float, 6> ray{};
  if (g_vw > 0.0f && w > 0 && h > 0 && toRay(px * g_vw / w, py * g_vh / h, ray)) return ray;  // the engine's
  const float* L = g_cam_pose; const float* F = g_cam_pose + 3; const float* Rv = g_cam_pose + 6; const float* U = g_cam_pose + 9;
  const float th = std::tan(g_cam_fov * 0.5f / 57.2958f), tv = th * h / w;
  const float nx = px / w * 2.0f - 1.0f, ny = 1.0f - py / h * 2.0f;
  float d[3];
  for (int i = 0; i < 3; i++) d[i] = F[i] + Rv[i] * nx * th + U[i] * ny * tv;
  const float n = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
  return {L[0], L[1], L[2], d[0] / n, d[1] / n, d[2] / n};
}
// Where a line of sight passes closest to the fighter's upright axis (from the feet); false if it
// doesn't pass by the fighter.
bool onFighter(const std::array<float, 6>& ray, const Vec& feet, float out[3]) {
  const float ox = ray[0] - feet.x, oy = ray[1] - feet.y, dxy = ray[3] * ray[3] + ray[4] * ray[4];
  if (dxy < 1e-4f) return false;  // looking straight down
  const float s = -(ox * ray[3] + oy * ray[4]) / dxy;
  if (s <= 0.0f) return false;  // the fighter is behind the camera
  out[0] = ox + ray[3] * s; out[1] = oy + ray[4] * s; out[2] = ray[2] + ray[5] * s - feet.z;
  return std::hypot(out[0], out[1]) <= 150.0f && out[2] >= -50.0f && out[2] <= 350.0f;
}
// The point closest to all these lines of sight (least squares), from the feet; false if they
// don't pin one down near the fighter (seen from one side only, or along the same line).
bool nearestToRays(const std::vector<std::array<float, 6>>& rays, const Vec& feet, float out[3]) {
  double A[3][3] = {}, b[3] = {};
  for (const auto& ry : rays)
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++) {
        const double m = (i == j ? 1.0 : 0.0) - static_cast<double>(ry[3 + i]) * ry[3 + j];
        A[i][j] += m;
        b[i] += m * ry[j];
      }
  auto det = [](const double M[3][3]) {
    return M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) +
           M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
  };
  const double d = det(A);
  if (std::fabs(d) < 0.05) return false;
  for (int k = 0; k < 3; k++) {
    double M[3][3];
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++) M[i][j] = j == k ? b[i] : A[i][j];
    out[k] = static_cast<float>(det(M) / d);
  }
  out[0] -= feet.x; out[1] -= feet.y; out[2] -= feet.z;
  return std::hypot(out[0], out[1]) <= 150.0f && out[2] >= -50.0f && out[2] <= 350.0f;
}
// The view's pixels, made on a worker from what's copied here. One job at a time, and a change during one
// waits.
std::shared_ptr<const DsCache> g_ds;
std::future<void> g_prev_job;
std::string g_prev_key;   // the part shown in the view (game thread)
std::string g_prev_want;  // The same for the workers (under g_prev_m), so a job for another part doesn't publish
void previewPublish(std::vector<uint8_t> px, int w, int h, const float box[4], const std::string& key = std::string(),
                    std::shared_ptr<const DsCache> regions = nullptr) {
  std::lock_guard<std::mutex> lk(g_prev_m);
  if (!key.empty() && key != g_prev_want) return;  // Made for a part that's no longer shown
  g_prev_ds = std::move(regions);  // None for the decal or for nothing, since there are no regions to pick there
  g_prev_px.swap(px);
  g_prev_w = w;
  g_prev_h = h;
  std::memcpy(g_prev_box, box, sizeof(g_prev_box));
  g_prev_serial++;
}
void previewClear() {  // Nothing to show (another part, not ready yet), so the old picture goes
  if (g_prev_job.valid() && g_prev_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
  if (g_prev_job.valid()) g_prev_job.get();
  bool had;
  { std::lock_guard<std::mutex> lk(g_prev_m); had = !g_prev_px.empty(); }
  if (had) { const float none[4] = {}; previewPublish({}, 0, 0, none); }
  g_prev_sig = 0;
}
// The part's region colors at full size, for the view and the fill's reference, made again when its edits
// change. The paint is composed over them, either whole or just what changed since.
uint64_t regionSig(const Target& t) {
  uint64_t sig = 1469598103934665603ull;
  auto mix = [&](uint64_t v) { sig = (sig ^ v) * 1099511628211ull; };
  mix(static_cast<uint64_t>(g_worn_serial));
  mix(g_follow ? 1 : 2);
  const auto& ed = g_edits[keyOf(t)];
  for (size_t r = 0; r < ed.size(); r++)
    if (ed[r].has_lit || ed[r].has_shadow) {
      mix(r);
      mix(static_cast<uint64_t>(ed[r].lit) | (static_cast<uint64_t>(ed[r].has_lit) << 32) | (static_cast<uint64_t>(ed[r].derive) << 33));
      mix(static_cast<uint64_t>(ed[r].shadow) | (static_cast<uint64_t>(ed[r].has_shadow) << 32));
    }
  return sig;
}
bool paintRefresh(PaintPart& p, const Target& t, bool now = false) {  // now gives the fill's reference as it is. False means it was put off (the colors are still moving)
  const uint64_t sig = regionSig(t);
  const paint::Map maps[2] = {paint::Map::Lit, paint::Map::Shadow};
  static uint64_t seen = 0;
  static Clock::time_point since;
  if (sig != seen) { seen = sig; since = Clock::now(); }
  const bool settled = now || Clock::now() - since > std::chrono::milliseconds(250);  // While region colors are being dragged, the last picture stays
  if ((sig != p.base_sig && settled) || p.comp[0].w == 0 || p.comp[1].w == 0) {
    Image ob, os;
    buildW(*g_worn, g_follow, g_edits[keyOf(t)], {}, ob, os);
    p.base[0] = paint::Image{ob.w, ob.h, std::move(ob.px)};
    p.base[1] = paint::Image{os.w, os.h, std::move(os.px)};
    for (int m = 0; m < 2; m++) { p.canvas.compose(maps[m], p.base[m], p.comp[m]); p.canvas.take_dirty(maps[m]); }
    p.base_sig = sig;
    return true;
  }
  for (int m = 0; m < 2; m++) {
    const paint::Rect r = p.canvas.take_dirty(maps[m]);
    if (!r.empty()) p.canvas.compose_rect(maps[m], p.base[m], p.comp[m], r.x0, r.y0, r.x1, r.y1);
  }
  return sig == p.base_sig;
}
void paintChanged(PaintPart& p, const Target& t) {  // The view picks it up. The fighter's textures update at most every 300 ms while stroking
  p.gen++;
  p.snap_stale = true;
  static Clock::time_point live;
  if (!p.stroking || Clock::now() - live > std::chrono::milliseconds(300)) {
    g_dirty = true;
    g_last_change = Clock::now() - std::chrono::milliseconds(100);
    live = Clock::now();
  }
  (void)t;
}
void paintStep(const Target& t, int steps) {  // One undo step made of the canvas's own last `steps`
  if (steps <= 0) return;
  auto& u = g_undo[slotOf(t)];
  u.push_back(Snap{keyOf(t), {}, {}, {}, steps});
  u.back().seq = ++g_undo_seq;
  for (auto& [hk, h] : g_fix_hist) if (hk.rfind(t.chr + "/", 0) == 0) h.second.clear();
  if (u.size() > 100) u.erase(u.begin());
  g_redo[slotOf(t)].clear();
  g_snap_kind = -1;
  markUnsaved(t);
}
void finishStroke(PaintPart& p, const Target& t) {
  if (!p.stroking) return;
  p.canvas.end_stroke();
  int steps = p.canvas.last_changed() ? 1 : 0;  // A stroke that changed nothing makes no step
  if (p.both && p.map == paint::Map::Lit &&
      p.canvas.begin_stroke(paint::Map::Shadow, p.blend, p.rgb, p.size, p.hardness, p.opacity, p.flow, p.eraser)) {  // The same stroke on the shadow
    for (const auto& [px, py] : p.pts) p.canvas.stroke_to(px, py);
    p.canvas.end_stroke();
    steps += p.canvas.last_changed() ? 1 : 0;
  }
  p.canvas.set_mask(nullptr);
  p.stroking = false;
  p.pts.clear();
  paintStep(t, steps);
  paintChanged(p, t);
}
void finishStrokes() {  // Finishes every part's open stroke, on a switch, a close or an undo
  for (auto& [k, p] : g_paint) if (p.stroking) finishStroke(p, fromKey(k));
}
void paintRequest(Target& t, const Req& q) {
  const Worn& w = *g_worn;
  PaintPart* pp = paintFor(t, w.base.w, w.base.h);
  if (!pp) { g_status = "Couldn't paint on this part."; return; }
  PaintPart& p = *pp;
  const float x = (q.nums.size() > 1 ? q.nums[0] : 0) * w.base.w, y = (q.nums.size() > 1 ? q.nums[1] : 0) * w.base.h;
  auto readBrush = [&]() {
    if (q.nums.size() < 13) return false;
    const int map = static_cast<int>(q.nums[2]);
    p.map = map == 1 ? paint::Map::Shadow : paint::Map::Lit;
    p.both = map == 2;
    p.blend = static_cast<paint::Blend>(std::clamp(static_cast<int>(q.nums[3]), 0, 3));
    p.rgb = {static_cast<uint8_t>(std::lround(std::clamp(q.nums[4], 0.0f, 1.0f) * 255)), static_cast<uint8_t>(std::lround(std::clamp(q.nums[5], 0.0f, 1.0f) * 255)),
             static_cast<uint8_t>(std::lround(std::clamp(q.nums[6], 0.0f, 1.0f) * 255)), 255};
    p.size = std::clamp(q.nums[7], 0.5f, 256.0f);
    p.hardness = std::clamp(q.nums[8], 0.0f, 1.0f);
    p.opacity = std::clamp(q.nums[9], 0.0f, 1.0f);
    p.flow = std::clamp(q.nums[10], 0.01f, 1.0f);
    p.eraser = q.nums[11] != 0;
    const bool keep = q.nums[12] != 0;  // only inside the region under the first point
    const int ix = std::clamp(static_cast<int>(x), 0, w.base.w - 1), iy = std::clamp(static_cast<int>(y), 0, w.base.h - 1);
    const uint16_t r = w.owner[static_cast<size_t>(iy) * w.base.w + ix];
    if (keep && r != 0xFFFF) {
      auto mp = g_maps.find(mapKey(t));
      const std::vector<int> lead = leadersOf(t, mp != g_maps.end() ? mp->second->regions : 0);
      const int lr = r < lead.size() ? lead[r] : r;
      p.mask.assign(w.owner.size(), 0);
      for (size_t i = 0; i < w.owner.size(); i++) {
        const uint16_t o = w.owner[i];
        p.mask[i] = o == r || (o < lead.size() && lead[o] == lr);
      }
      p.canvas.set_mask(&p.mask);
    } else {
      p.canvas.set_mask(nullptr);
    }
    return true;
  };
  switch (q.kind) {
    case kPaintBegin:
      finishStrokes();  // A stroke left open gets its own step first
      if (!readBrush()) return;
      if (p.canvas.begin_stroke(p.map, p.blend, p.rgb, p.size, p.hardness, p.opacity, p.flow, p.eraser)) {
        p.canvas.stroke_to(x, y);
        p.pts.assign(1, {x, y});
        p.stroking = true;
        paintChanged(p, t);
      }
      break;
    case kPaintTo:
      if (!p.stroking) return;
      p.canvas.stroke_to(x, y);
      p.pts.push_back({x, y});
      paintChanged(p, t);
      break;
    case kPaintEnd:
      finishStroke(p, t);
      break;
    case kPaintFill: {
      finishStrokes();
      if (!readBrush() || q.nums.size() < 15) return;
      paintRefresh(p, t, true);  // The reference is the picture as it is now
      const int tol = std::clamp(static_cast<int>(q.nums[13]), 0, 255);
      const bool contiguous = q.nums[14] != 0;
      const int ix = std::clamp(static_cast<int>(x), 0, w.base.w - 1), iy = std::clamp(static_cast<int>(y), 0, w.base.h - 1);
      const paint::Image& ref = p.comp[p.map == paint::Map::Shadow ? 1 : 0];
      int steps = p.canvas.fill(p.map, p.blend, p.rgb, p.opacity, ix, iy, ref, tol, contiguous) && p.canvas.last_changed() ? 1 : 0;
      if (p.both && p.map == paint::Map::Lit && p.canvas.fill(paint::Map::Shadow, p.blend, p.rgb, p.opacity, ix, iy, ref, tol, contiguous) && p.canvas.last_changed()) steps++;
      p.canvas.set_mask(nullptr);
      paintStep(t, steps);
      paintChanged(p, t);
      break;
    }
    case kPaintShape: {  // The mask's region is the one under the press point
      finishStrokes();
      if (!readBrush() || q.nums.size() < 17) return;
      const int kind = std::clamp(static_cast<int>(q.nums[13]), 0, 2);
      const float x1 = std::clamp(q.nums[15], -4.0f, 5.0f) * w.base.w, y1 = std::clamp(q.nums[16], -4.0f, 5.0f) * w.base.h;
      if (q.nums[14] != 0 && kind != 0) {  // Filled shapes take the texels of the box from the press texel to the release texel
        const int W = w.base.w, H = w.base.h;
        const int bx0 = static_cast<int>(std::floor((std::min)(x, x1))), bx1 = static_cast<int>(std::floor((std::max)(x, x1))) + 1;
        const int by0 = static_cast<int>(std::floor((std::min)(y, y1))), by1 = static_cast<int>(std::floor((std::max)(y, y1))) + 1;
        const float cx = (bx0 + bx1) * 0.5f, cy = (by0 + by1) * 0.5f, rx = (bx1 - bx0) * 0.5f, ry = (by1 - by0) * 0.5f;
        std::vector<uint8_t> cov(static_cast<size_t>(W) * H, 0);
        for (int yy = (std::max)(by0, 0); yy < (std::min)(by1, H); yy++)
          for (int xx = (std::max)(bx0, 0); xx < (std::min)(bx1, W); xx++) {
            const float dx = (xx + 0.5f - cx) / rx, dy = (yy + 0.5f - cy) / ry;  // Texel centres inside the ellipse
            cov[static_cast<size_t>(yy) * W + xx] = kind == 1 || dx * dx + dy * dy <= 1.0f;
          }
        int steps = p.canvas.fill_shape(p.map, p.blend, p.rgb, p.opacity, cov) && p.canvas.last_changed() ? 1 : 0;
        if (p.both && p.map == paint::Map::Lit && p.canvas.fill_shape(paint::Map::Shadow, p.blend, p.rgb, p.opacity, cov) && p.canvas.last_changed()) steps++;
        p.canvas.set_mask(nullptr);
        paintStep(t, steps);
        paintChanged(p, t);
        break;
      }
      std::vector<std::pair<float, float>> pts;  // An outline is one closed stroke along the edge
      if (kind == 0) {
        pts = {{x, y}, {x1, y1}};
      } else if (kind == 1) {
        pts = {{x, y}, {x1, y}, {x1, y1}, {x, y1}, {x, y}};
      } else {
        const float cx = (x + x1) * 0.5f, cy = (y + y1) * 0.5f, rx = std::fabs(x1 - x) * 0.5f, ry = std::fabs(y1 - y) * 0.5f;
        const int n = std::clamp(static_cast<int>(std::ceil(6.2832f * std::sqrt((rx * rx + ry * ry) * 0.5f) / 2.0f)), 24, 4096);  // A segment about every 2 texels
        for (int i = 0; i <= n; i++) {
          const float a = 6.2831853f * static_cast<float>(i % n) / static_cast<float>(n);
          pts.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)});
        }
      }
      p.eraser = false;
      if (p.canvas.begin_stroke(p.map, p.blend, p.rgb, p.size, p.hardness, p.opacity, p.flow, false)) {
        for (const auto& [px, py] : pts) p.canvas.stroke_to(px, py);
        p.pts = std::move(pts);
        p.stroking = true;
        finishStroke(p, t);  // One step. The shadow takes the same points for "both"
      } else {
        p.canvas.set_mask(nullptr);
      }
      break;
    }
    case kPaintClear: {
      finishStrokes();
      const int map = q.nums.empty() ? 2 : static_cast<int>(q.nums[0]);
      int steps = 0;
      if (map != 1 && p.canvas.clear(paint::Map::Lit) && p.canvas.last_changed()) steps++;
      if (map != 0 && p.canvas.clear(paint::Map::Shadow) && p.canvas.last_changed()) steps++;
      paintStep(t, steps);
      paintChanged(p, t);
      break;
    }
    default:
      break;
  }
}
// A texture edited elsewhere (Photoshop...), or any image of the part's size, ticked in Import textures.
// Whatever differs from its baseline becomes Normal paint at full strength (one undo step), so region colors
// still work everywhere else. Its name says the map. "_Shadow", "sss" or "shadow" in it means the shadow
// color, else lit. The baseline for an exported file is the export's own copy (.exported/), so colors changed
// in the editor since aren't put back. For anything else it's the picture as shown now. A new export's
// "<Part>_Lit" / "<Part>_Shadow" name says its part too, and another part's file is turned away (show that
// part first).
// The part a new export's file name says ("Body_Lit.png"), of this fighter, and which color (0 lit, 1 shadow). Null
// for a name that says none; *many is set when it fits more than one.
const Target* texPartOf(const Target& t, const std::filesystem::path& file, int& m, bool& many) {
  const std::wstring stem = file.stem().wstring();
  const Target* named = nullptr;
  many = false;
  m = 0;
  for (const auto& [tail, mm] : {std::pair<const wchar_t*, int>{L"_Lit", 0}, {L"_Shadow", 1}, {L"_material_colors", 2}}) {
    const size_t n = wcslen(tail);
    if (named || stem.size() <= n || _wcsicmp(stem.c_str() + stem.size() - n, tail) != 0) continue;
    const std::wstring part = stem.substr(0, stem.size() - n);
    std::set<std::string> kinds;
    for (const Target& o : g_targets)
      if (o.pawn == t.pawn && o.chr == t.chr && o.color == t.color && _wcsicmp(wide(exportStem(o)).c_str(), part.c_str()) == 0 && kinds.insert(o.kind).second)
        named = o.kind == t.kind ? &t : &o;
    if (kinds.size() > 1) many = true;
    m = mm;
  }
  return named;
}
// An export's effects.txt onto the shown slot's effect colors (by label). True if any changed.
bool importFxNow(const Target& t, const std::filesystem::path& file) {
  const std::string fname = narrow(file.filename().wstring());
  const std::string slot = t.chr + "/" + t.color;
  if (g_fx_for != slot) return false;
  std::map<std::string, std::array<float, 3>> rows;
  for (const std::string& l : readLines(file)) {
    const size_t tab = l.find('\t');
    if (l.empty() || l[0] == '#' || tab == std::string::npos) continue;
    std::array<float, 3> c{};
    if (sscanf_s(l.c_str() + tab + 1, "%f %f %f", &c[0], &c[1], &c[2]) != 3) continue;
    if (std::all_of(c.begin(), c.end(), [](float f) { return std::isfinite(f) && f >= 0.0f && f <= 1000.0f; }) && c[0] + c[1] + c[2] > 0.0f)
      rows[l.substr(0, tab)] = c;  // (not a black one: it would black out every color of that table)
  }
  int set = 0;
  for (FxColor& f : fxList()) {
    auto it = rows.find(f.label);
    if (it == rows.end() || std::equal(it->second.begin(), it->second.end(), f.rgb, [](float a, float b) { return std::fabs(a - b) <= 1e-4f * (std::max)(1.0f, std::fabs(b)); })) continue;  // (the file has 6 digits)
    if (!set) { pushUndo(t, kFx, -1); g_snap_kind = -1; }
    std::memcpy(f.rgb, it->second.data(), sizeof(f.rgb));
    f.edited = true;
    g_fx_saved[slot][f.label] = it->second;
    set++;
  }
  if (set) {
    takeAllByName("");  // (every loaded effect taking any of them, once)
    for (FxColor& f : fxList()) if (rows.count(f.label)) fxApply(f);
    markUnsaved(t);
    g_unsaved_slots.insert(slot);
  }
  g_status = set ? "Imported " + fname + " (" + std::to_string(set) + " effect colors)." : fname + " has no changes to import (the effect colors).";
  COMBO_LOG("color editor: " + g_status);
  return set > 0;
}
// An export's <Part>_material_colors.txt onto the shown part: each row's color on the material color with its label
// (the part's material colors have to be found already). True if any changed.
bool importMatColorsNow(const Target& t, const std::filesystem::path& file) {
  const std::string fname = narrow(file.filename().wstring());
  std::map<std::string, std::array<float, 4>> rows;  // label -> color
  for (const std::string& l : readLines(file)) {
    if (l.empty() || l[0] == '#') continue;
    std::vector<std::string> col;
    for (size_t a = 0, b; a <= l.size(); a = b + 1) { b = l.find('\t', a); if (b == std::string::npos) b = l.size(); col.push_back(l.substr(a, b - a)); }
    if (col.size() < 4) continue;
    if (isPicture(col[2])) {
      float v[4] = {};
      if (matpics::importLine(col[3], col.size() > 4 ? col[4] : std::string(), v)) rows[col[1]] = {v[0], v[1], v[2], v[3]};
      continue;
    }
    std::array<float, 4> c{};
    if (sscanf_s(col[3].c_str(), "%f %f %f %f", &c[0], &c[1], &c[2], &c[3]) != 4) continue;
    if (isNumber(col[2])) { if (std::isfinite(c[0])) rows[col[1]] = {c[0], 0.0f, 0.0f, 1.0f}; continue; }
    if (std::all_of(c.begin(), c.end(), [](float f) { return std::isfinite(f) && f >= 0.0f && f <= 1000.0f; })) rows[col[1]] = c;
  }
  if (rows.empty()) { g_status = fname + " has no material colors in it."; COMBO_LOG("color editor: " + g_status); return false; }
  int set = 0;
  bool undo = false;
  std::string missing;
  for (VecGroup& g : g_vecs) {
    auto it = rows.find(g.label);
    if (it == rows.end() || g.label == kDecalLabel) continue;
    if (isPicture(g.param) ? std::equal(it->second.begin(), it->second.end(), g.cur)
                           : std::equal(it->second.begin(), it->second.end(), g.cur, [](float a, float b) { return std::fabs(a - b) <= 1e-4f * (std::max)(1.0f, std::fabs(b)); })) continue;  // (the file has 6 digits)
    if (!undo) { pushUndo(t, kVec, -1); g_snap_kind = -1; undo = true; }  // (its own step, never merged with the next)
    std::memcpy(g.cur, it->second.data(), sizeof(g.cur));
    g.edited = true;
    g_vec_saved[partKey(t)][g.label] = it->second;
    for (size_t k = 0; k < g.mids.size(); k++) vecSet(g.mids[k], g.paramOf(k), g.cur);
    set++;
    if (isPicture(g.param) && std::lround(g.cur[0]) == 0) {
      const std::filesystem::path png = pngFile(g.pic_mic, matpics::hashOf(g.cur));
      std::error_code ec;
      if (png.empty() || !std::filesystem::exists(png, ec)) missing += (missing.empty() ? "" : ", ") + g.label + " (" + matpics::hashOf(g.cur) + ".png)";
    }
  }
  if (set) markUnsavedVecs(t);
  g_status = set ? "Imported " + fname + " (" + std::to_string(set) + " material colors)." : fname + " has no changes to import (the material colors).";
  if (!missing.empty()) g_status += " Its PNG pictures aren't in this PC's saves folder: " + missing + ".";
  COMBO_LOG("color editor: " + g_status);
  return set > 0;
}
bool importTexturesNow(const Target& t, const std::filesystem::path& file) {  // (game thread) True if it changed the part
  if (file.empty()) return false;
  const std::string fname = narrow(file.filename().wstring());
  const std::wstring stem = file.stem().wstring();
  int named_m = 0;
  bool many = false;
  const Target* named = texPartOf(t, file, named_m, many);  // The part a new export's name says
  if (many) { g_status = fname + ": which part? Its name fits more than one."; COMBO_LOG("color editor: " + g_status); return false; }
  if (named && named != &t) { g_status = fname + " is " + partLabel(named->chr, named->kind) + "'s texture: show that part first."; COMBO_LOG("color editor: " + g_status); return false; }
  finishStrokes();
  const Worn& w = *g_worn;
  PaintPart* pp = paintFor(t, w.base.w, w.base.h);
  if (!pp) { g_status = "Couldn't import on this part."; return false; }
  PaintPart& p = *pp;
  paintRefresh(p, t, true);  // The picture as it is now
  std::wstring lower = file.filename().wstring();
  for (auto& c : lower) c = static_cast<wchar_t>(towlower(c));
  const bool says_base = lower.find(L"basemap") != std::wstring::npos, says_sss = lower.find(L"sssmap") != std::wstring::npos;  // An exported name decides
  const int m = named ? named_m : says_sss ? 1 : says_base ? 0 : lower.find(L"sss") != std::wstring::npos || lower.find(L"shadow") != std::wstring::npos ? 1 : 0;
  const char* names[2] = {"BaseMap", "SssMap"};
  const char* says[2] = {"the lit color", "the shadow color"};
  Image im;
  if (!decodePng(file, im)) { g_status = "Couldn't read " + fname + " (PNG, BMP or TIFF)."; return false; }
  const paint::Image& now = p.comp[m];
  if (im.w != now.w || im.h != now.h) {
    g_status = fname + " is the wrong size (needs " + std::to_string(now.w) + "x" + std::to_string(now.h) + ").";
    return false;
  }
  const std::filesystem::path dir = g_dir / "export" / t.chr / t.color;
  const std::string prefix = t.kind == "MAIN" ? std::string() : t.kind + "_";
  std::error_code ec;
  Image exported;
  bool from_export = false;
  std::filesystem::path root = file.parent_path();  // A new export's file sits in its dated folder or that folder's alpha/
  if (_wcsicmp(root.filename().wstring().c_str(), L"alpha") == 0) root = root.parent_path();
  if (named && std::filesystem::equivalent(root.parent_path(), dir, ec)) {  // This slot's export, so use that folder's copy of it
    from_export = decodePng(root / ".exported" / (stem + L".png"), exported) && exported.w == now.w && exported.h == now.h;
  } else if (std::filesystem::equivalent(file.parent_path(), dir, ec)) {  // An old export's file is compared with what was exported
    const std::string own_case = prefix + names[m];
    std::string own = own_case;
    for (auto& c : own) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool own_name = lower.rfind(std::wstring(own.begin(), own.end()), 0) == 0;
    if (!own_name && (says_base || says_sss)) {  // An exported name, but another part's, like WEP_BaseMap with the body shown
      g_status = fname + " is another part's texture: show that part first.";
      return false;
    }
    const std::wstring stem = file.stem().wstring();
    const bool plain = _wcsicmp(stem.c_str(), std::wstring(own_case.begin(), own_case.end()).c_str()) == 0 || _wcsicmp(stem.c_str(), (std::wstring(own_case.begin(), own_case.end()) + L"_view").c_str()) == 0;
    const std::filesystem::path copy = plain ? exportedCopy(dir, prefix + names[m] + ".png") : dir / ".exported" / file.filename();  // (a kept edit: its own)
    from_export = own_name && decodePng(copy, exported) && exported.w == now.w && exported.h == now.h;  // (a name of your own: the picture as shown)
  }
  const paint::Image exported_px = from_export ? paint::Image{exported.w, exported.h, std::move(exported.px)} : paint::Image{};
  const paint::Image& base = from_export ? exported_px : now;
  // See-through texels. An editor that drops their colors leaves them all one color, and then they don't count
  // as edits.
  bool any_clear = false, one_color = true;
  uint8_t first[3] = {};
  for (size_t i = 0; i + 3 < im.px.size(); i += 4) {
    if (im.px[i + 3] != 0) continue;
    if (!any_clear) { std::memcpy(first, &im.px[i], 3); any_clear = true; }
    else if (std::memcmp(first, &im.px[i], 3) != 0) { one_color = false; break; }
  }
  if (any_clear && one_color)
    for (size_t i = 0; i + 3 < im.px.size(); i += 4)
      if (im.px[i + 3] == 0) std::memcpy(&im.px[i], &base.px[i], 3);
  const paint::Image want{im.w, im.h, std::move(im.px)};
  const paint::Map map = m ? paint::Map::Shadow : paint::Map::Lit;
  // The regions take the picture's colors (this map's: lit or shadow), so the list shows the imported look
  bool regions = false;
  paint::Image shown;  // the picture with the new region colors and the paint as it is
  std::vector<Edit> ed_before, ed = g_edits[keyOf(t)];  // (the new colors go in only once the paint has taken the file)
  if (!from_export) {  // (an edited copy of this slot's own export keeps its compare: only what was changed in it comes in)
    const int R = static_cast<int>(w.lit.size());
    if (static_cast<int>(ed.size()) < R) ed.resize(static_cast<size_t>(R));
    if (w.owner.size() == static_cast<size_t>(want.w) * want.h && w.base.w == want.w && w.base.h == want.h) {
      std::vector<std::unordered_map<uint32_t, uint32_t>> counts(static_cast<size_t>(R));
      std::vector<std::array<uint64_t, 3>> sums(static_cast<size_t>(R), {0, 0, 0});
      std::vector<uint32_t> n(static_cast<size_t>(R), 0);
      const Image& own = m ? w.sss : w.base;
      for (size_t i = 0; i < w.owner.size(); i += 2) {  // (every other texel is plenty) its own-color texels only
        const uint16_t r = w.owner[i];
        if (r >= R || rgbAt(own, i) != (m ? w.shadow[r] : w.lit[r])) continue;
        const uint32_t c = uint32_t(want.px[i * 4]) << 16 | uint32_t(want.px[i * 4 + 1]) << 8 | want.px[i * 4 + 2];
        counts[r][c]++;
        sums[r][0] += want.px[i * 4]; sums[r][1] += want.px[i * 4 + 1]; sums[r][2] += want.px[i * 4 + 2];
        n[r]++;
      }
      std::vector<std::pair<int, uint32_t>> set;
      for (int r = 0; r < R; r++) {
        if (!n[r]) continue;
        const uint32_t c = regionColor(counts[r], sums[r].data(), n[r]);
        const std::pair<uint32_t, uint32_t> now_pair = pairOf(r, ed);
        if (c != (m ? now_pair.second : now_pair.first)) set.push_back({r, c});
      }
      if (!set.empty()) {
        ed_before = ed;
        for (const auto& [r, c] : set) {
          Edit& e = ed[static_cast<size_t>(r)];
          if (m) { e.has_shadow = true; e.shadow = c; }
          else { e.has_lit = true; e.lit = c; e.derive = false; }
        }
        regions = true;
        Image ob, os;
        buildW(w, g_follow, ed, {}, ob, os);
        Image& im2 = m ? os : ob;
        const paint::Image fresh{im2.w, im2.h, std::move(im2.px)};
        if (!p.canvas.compose(map, fresh, shown)) shown = fresh;
      }
    }
  }
  if (!p.canvas.set_texels(map, regions ? shown : base, want)) { g_status = "Couldn't take in " + fname + "."; return false; }
  const bool changed = p.canvas.last_changed();
  if (regions) {  // The colors and the paint are one undo step
    g_edits[keyOf(t)] = ed;
    auto& u = g_undo[slotOf(t)];
    if (changed) u.push_back(Snap{keyOf(t), ed_before, {}, {}, 1, true});
    else { Snap sn = snapOf(t); sn.ed = ed_before; u.push_back(std::move(sn)); }
    u.back().seq = ++g_undo_seq;
    for (auto& [hk, h] : g_fix_hist) if (hk.rfind(t.chr + "/", 0) == 0) h.second.clear();
    if (u.size() > 100) u.erase(u.begin());
    g_redo[slotOf(t)].clear();
    g_snap_kind = -1;
    markUnsaved(t);
    g_dirty = true;
    g_last_change = Clock::now() - std::chrono::seconds(1);
  } else {
    paintStep(t, changed ? 1 : 0);
  }
  if (changed) paintChanged(p, t);
  g_status = changed || regions ? "Imported " + fname + "." : fname + " has no changes to import (" + says[m] + ").";
  COMBO_LOG("color editor: " + g_status + (regions ? " The regions took its colors." : ""));
  return changed || regions;
}
bool dsTick(const Target& t) {
  const Worn& w = *g_worn;
  auto mp = g_maps.find(mapKey(t));
  const int major = mp == g_maps.end() ? 0x7FFF : mp->second->major;
  if (g_ds_for != g_worn_serial || !g_ds) {  // the texture at about 1024, once per worn color
    auto ds = std::make_shared<DsCache>();
    const int f = (std::max)(1, (std::max)(w.base.w, w.base.h) / 1024), W = w.base.w / f, H = w.base.h / f;
    ds->owner.assign(static_cast<size_t>(W) * H, 0xFFFF);
    ds->base.assign(static_cast<size_t>(W) * H, 0);
    ds->sss.assign(static_cast<size_t>(W) * H, 0);
    for (int y = 0; y < H; y++)
      for (int x = 0; x < W; x++) {
        const size_t mid = static_cast<size_t>(y * f + f / 2) * w.base.w + (x * f + f / 2);
        uint16_t best = w.owner[mid];
        for (int by = 0; by < f && f > 1; by++)
          for (int bx = 0; bx < f; bx++) {
            const uint16_t r = w.owner[static_cast<size_t>(y * f + by) * w.base.w + (x * f + bx)];
            if (r != 0xFFFF && r >= major && (best == 0xFFFF || best < major || r > best)) best = r;
          }
        ds->owner[static_cast<size_t>(y) * W + x] = best;
        ds->base[static_cast<size_t>(y) * W + x] = rgbAt(w.base, mid);
        ds->sss[static_cast<size_t>(y) * W + x] = rgbAt(w.sss, mid);
      }
    ds->w = W;
    ds->h = H;
    g_ds = ds;
    g_ds_for = g_worn_serial;
    return true;
  }
  return false;
}
std::vector<std::array<int, 3>> regionOffsets(const Worn& w, const std::vector<Edit>& ed, bool shadow) {
  const int R = static_cast<int>(w.lit.size());
  std::vector<std::array<int, 3>> off(static_cast<size_t>(R), {0, 0, 0});
  for (int r = 0; r < R; r++) {
    const auto pr = pairOfW(w, g_follow, r, ed);
    const uint32_t want = shadow ? pr.second : pr.first, own = shadow ? w.shadow[r] : w.lit[r];
    for (int c = 0; c < 3; c++) off[r][c] = int(want >> (16 - 8 * c) & 0xFF) - int(own >> (16 - 8 * c) & 0xFF);
  }
  return off;
}
std::shared_ptr<const paint::Image> atViewSize(const paint::Image& full) {
  if (full.w <= 0 || !g_ds || g_ds->w <= 0 || full.w / g_ds->w <= 0) return nullptr;
  const int cf = full.w / g_ds->w;
  auto view_img = std::make_shared<paint::Image>();
  view_img->w = g_ds->w;
  view_img->h = g_ds->h;
  view_img->px.resize(static_cast<size_t>(view_img->w) * view_img->h * 4);
  for (int yy = 0; yy < view_img->h; yy++)
    for (int xx = 0; xx < view_img->w; xx++)
      std::memcpy(&view_img->px[(static_cast<size_t>(yy) * view_img->w + xx) * 4],
                  &full.px[(static_cast<size_t>(yy * cf + cf / 2) * full.w + (xx * cf + cf / 2)) * 4], 4);
  return view_img;
}
void previewTick(const Target& t) {
  if (g_prev_job.valid()) {
    if (g_prev_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    g_prev_job.get();
  }
  if (g_prev_key != keyOf(t)) {
    g_prev_key = keyOf(t);
    { std::lock_guard<std::mutex> lk(g_prev_m); g_prev_want = g_prev_key; }
    previewClear();
  }
  const Worn& w = *g_worn;
  if (dsTick(t)) g_prev_sig = 0;
  const int map = g_texview_map;
  const DecalTint* tint = nullptr;
  for (const auto& [key, d] : g_decals) if (key.second == partKey(t)) { tint = &d; break; }
  const DecalPix* dpx = tint ? &g_decal_pix[tint->tex] : nullptr;
  const bool decal = map == 2 && dpx && dpx->img.w > 0;
  const auto& ed = g_edits[keyOf(t)];
  uint64_t sig = 1469598103934665603ull;
  auto mix = [&](uint64_t v) { sig = (sig ^ v) * 1099511628211ull; };
  mix(static_cast<uint64_t>(g_worn_serial));
  mix(0x500000000ull + static_cast<uint64_t>(decal ? 2 : map == 1 ? 1 : 0));
  if (decal) {
    mix(reinterpret_cast<uintptr_t>(tint->tex));
    mix(tint->edited ? 1 : 0);
    for (float c : tint->want) mix(static_cast<uint64_t>(std::lround(c * 1000.0f)));
  }
  mix(g_follow ? 1 : 2);
  for (int r : g_selected) mix(0x100000000ull + static_cast<uint64_t>(r));
  for (size_t r = 0; r < ed.size(); r++)
    if (ed[r].has_lit || ed[r].has_shadow) {
      mix(r);
      mix(static_cast<uint64_t>(ed[r].lit) | (static_cast<uint64_t>(ed[r].has_lit) << 32) | (static_cast<uint64_t>(ed[r].derive) << 33));
      mix(static_cast<uint64_t>(ed[r].shadow) | (static_cast<uint64_t>(ed[r].has_shadow) << 32));
    }
  const bool plain = g_texview_plain;
  mix(plain ? 11 : 12);
  PaintPart* pp = hasPaint(t) || g_paint.count(keyOf(t)) ? paintFor(t, w.base.w, w.base.h) : nullptr;
  const bool painted = pp && !pp->canvas.empty();
  if (painted) mix(0x700000000ull + pp->gen);
  if (sig == g_prev_sig || Clock::now() - g_prev_at < std::chrono::milliseconds(painted && pp->stroking ? 40 : 100)) return;
  g_prev_sig = sig;
  g_prev_at = Clock::now();
  if (decal) {  // the decal at about 1024, tinted as it's worn
    const bool edited = tint->edited;
    const float smax = dpx->smax, T[3] = {std::clamp(tint->want[0], 0.0f, 1.0f), std::clamp(tint->want[1], 0.0f, 1.0f), std::clamp(tint->want[2], 0.0f, 1.0f)};
    g_prev_job = std::async(std::launch::async, [im = dpx->img, edited, smax, T, key = keyOf(t)]() {
      const int f = (std::max)(1, (std::max)(im.w, im.h) / 1024), W = im.w / f, H = im.h / f;
      std::vector<uint8_t> px(static_cast<size_t>(W) * H * 4, 255);
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
          const uint32_t c = rgbAt(im, static_cast<size_t>(y * f + f / 2) * im.w + (x * f + f / 2));
          uint8_t* o = &px[(static_cast<size_t>(y) * W + x) * 4];
          for (int k = 0; k < 3; k++) o[k] = static_cast<uint8_t>(c >> (16 - 8 * k) & 0xFF);
          if (edited && smax > 0) {
            const float st = 1.0f - static_cast<float>(o[0] + o[1] + o[2]) / 765.0f, kk = std::clamp(st / smax, 0.0f, 1.0f);
            for (int k = 0; k < 3; k++) o[k] = static_cast<uint8_t>(std::lround(255.0f - kk * (255.0f - 255.0f * T[k])));
          }
        }
      const float none[4] = {};
      previewPublish(std::move(px), W, H, none, key);
    });
    return;
  }
  const bool shadow = map == 1;
  const int R = static_cast<int>(w.lit.size());
  std::vector<std::array<int, 3>> off = regionOffsets(w, ed, shadow);
  std::vector<uint8_t> sel(static_cast<size_t>(R), 0);
  for (int r : g_selected) if (r >= 0 && r < R) sel[r] = 1;
  const bool any = !g_selected.empty() && !plain;
  std::shared_ptr<const paint::Image> comp;  // the part with its paint, sampled at the view's size (for the worker)
  if (painted) {
    if (!paintRefresh(*pp, t)) g_prev_sig = 0;  // Put off while the region colors move, and asked again next time
    comp = atViewSize(pp->comp[shadow ? 1 : 0]);
  }
  g_prev_job = std::async(std::launch::async, [ds = g_ds, off = std::move(off), sel = std::move(sel), any, shadow, R, key = keyOf(t), comp]() {
    const int cf = comp && comp->w == ds->w ? 1 : 0;  // The composed picture, at the view's size
    std::vector<uint8_t> px(static_cast<size_t>(ds->w) * ds->h * 4, 255);
    int x0 = ds->w, y0 = ds->h, x1 = -1, y1 = -1;
    for (int y = 0; y < ds->h; y++)
      for (int x = 0; x < ds->w; x++) {
        const size_t q = static_cast<size_t>(y) * ds->w + x;
        const uint16_t r = ds->owner[q];
        const uint32_t c = shadow ? ds->sss[q] : ds->base[q];
        const bool in = r != 0xFFFF && r < R;
        const bool lit = in && sel[r];
        const uint8_t* cp = cf > 0 ? &comp->px[q * 4] : nullptr;  // Painted texels use the composed picture
        for (int k = 0; k < 3; k++) {
          int v = cp ? cp[k] : std::clamp(int(c >> (16 - 8 * k) & 0xFF) + (in ? off[r][k] : 0), 0, 255);
          if (any && !lit) v = v * 3 / 10;  // The rest is dimmed
          px[q * 4 + k] = static_cast<uint8_t>(v);
        }
        if (lit) { x0 = (std::min)(x0, x); y0 = (std::min)(y0, y); x1 = (std::max)(x1, x); y1 = (std::max)(y1, y); }
      }
    float box[4] = {};
    if (x1 >= 0) {
      box[0] = static_cast<float>(x0) / ds->w; box[1] = static_cast<float>(y0) / ds->h;
      box[2] = static_cast<float>(x1 + 1) / ds->w; box[3] = static_cast<float>(y1 + 1) / ds->h;
    }
    previewPublish(std::move(px), ds->w, ds->h, box, key, ds);
  });
}
void stopFocus(Target* t) {
  if (g_pick_scanning) scanOff(t, true);  // A pick is cut off, and its frames are kept a while
  if (g_pick_wanted || g_pick_scanning) { g_status = "Pick cancelled."; g_view_dirty = true; }
  g_pick_wanted = g_pick_scanning = false;
  if (g_focus == Focus::Probe) scanOff(t, false);
  g_focus = Focus::Idle;
  g_look = 0;
  g_probe_looks = false;
}
void stopMapping(Target* t) {
  if (!g_mapping) return;
  scanOff(t, false);
  g_mapping.reset();
  g_cam_info = kCamHelp;
  g_view_dirty = true;
}
// A mapping cut off by a new fight or new materials (its frames sat on the old ones) is let go, and maps
// again when the editor is next on this fighter.
void dropMapping() {
  if (!g_mapping) return;
  g_map_tried.erase(g_mapping->key);
  g_mapping.reset();
  g_cam_info = g_cam.on ? std::string(kCamHelp) : std::string();
}
void cameraOff() {
  g_view_on = false;
  if (!g_view_hooked && g_cam_pc && g_cam_orig && asw_engine::get() == g_fight && viewTarget() == g_cam_actor) setViewTarget(g_cam_pc, g_cam_orig);
  g_cam_pc = g_cam_actor = g_cam_orig = nullptr;
  g_cam.ready = false;
  g_keep_dist = 0.0f;
  stopFocus(target());
  stopMapping(target());
}
void cameraForget() {
  if (!g_view_hooked && g_cam_pc && g_cam_orig && asw_engine::get() && asw_engine::get() == g_fight && viewTarget() == g_cam_actor) setViewTarget(g_cam_pc, g_cam_orig);
  g_view_on = false;
  g_cam_pc = g_cam_actor = g_cam_orig = nullptr;
  g_cam.ready = false;
}
// The selection's middle and box from a probe's samples, using the middle 90% so strays are left out.
FocusHit hitOf(const std::vector<ScanSample>& s, int w, int h) {
  FocusHit hit;
  hit.ready = true;
  std::vector<int> xs, ys;
  for (const ScanSample& p : s) if (p.id == 1) { xs.push_back(p.x); ys.push_back(p.y); }
  if (xs.size() < 4 || w <= 0 || h <= 0) return hit;
  std::sort(xs.begin(), xs.end());
  std::sort(ys.begin(), ys.end());
  const size_t n = xs.size(), a = n * 5 / 100, b = n - 1 - n * 5 / 100;
  hit = {true, true, xs[n / 2] + 1.0f, ys[n / 2] + 1.0f, static_cast<float>(xs[a]), static_cast<float>(ys[a]), xs[b] + 2.0f, ys[b] + 2.0f, w, h};
  return hit;
}
// Sets the goal on a point of the fighter (from the feet), keeping the user's distance. It backs off a
// little only when the part, frac of the view at distance at, wouldn't fit.
void goTo(const float p[3], float frac, float at) {
  std::memcpy(g_cam.gpivot, p, sizeof(float) * 3);
  if (g_keep_dist <= 0.0f) g_keep_dist = g_cam.gdist;  // Set once, so a flight's own backing off doesn't add up
  const float keep = g_keep_dist;
  const float want = frac * at / keep;  // of the view, at that distance
  g_cam.gdist = want > 0.8f ? (std::min)(keep * want / 0.7f, keep * 1.3f) : keep;
}
// Aims at what the probe found. The ray through its middle meets the fighter where it passes closest to
// their upright axis. Returns false when nothing is usable, and then nothing moves.
bool aimAt(const FocusHit& hit, const Vec& feet) {
  if (!hit.ready || !hit.found || hit.w <= 0 || hit.h <= 0) return false;
  const float bw = (hit.x1 - hit.x0) / hit.w, bh = (hit.y1 - hit.y0) / hit.h;
  if (bw > 0.9f || bh > 0.95f) return false;  // Most of the screen, so not a part
  float p[3];
  if (!onFighter(rayAt(hit.cx, hit.cy, hit.w, hit.h), feet, p)) return false;
  goTo(p, (std::max)(bw, bh), g_cam.dist);
  g_look = 1;  // Once there, find its own pixels for the label
  COMBO_LOG("color editor: found at " + std::to_string(p[0]) + " " + std::to_string(p[1]) + " " + std::to_string(p[2]) + " from the feet");
  return true;
}
// The selection's pixel nearest the middle of the screen whose line of sight passes the fighter (a real
// pixel of it, even when it's in pieces), as that point from the feet. False if none does, meaning it's not
// the fighter.
bool spotOf(const std::vector<ScanSample>& s, int w, int h, const Vec& feet, float out[3]) {
  if (w <= 0 || h <= 0) return false;
  std::vector<std::pair<long long, const ScanSample*>> by;  // by distance from the middle
  for (const ScanSample& q : s) {
    if (q.id != 1) continue;
    const long long dx = 2LL * q.x + 2 - w, dy = 2LL * q.y + 2 - h;
    by.push_back({dx * dx + dy * dy, &q});
  }
  if (by.size() < 4) return false;
  std::sort(by.begin(), by.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  for (const auto& [d, q] : by)  // A weapon's tip can be off the fighter, so try the next one in
    if (onFighter(rayAt(q->x + 1.0f, q->y + 1.0f, w, h), feet, out)) return true;
  return false;
}
// Turns the camera where it stands to face a point (from the feet). It lands in the middle of the screen at
// the size it is now, and the camera orbits it from then on.
void face(const float p[3], const Vec& feet) {
  const float d[3] = {g_cam_pose[0] - (feet.x + p[0]), g_cam_pose[1] - (feet.y + p[1]), g_cam_pose[2] - (feet.z + p[2])};  // to the camera
  const float n = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
  if (n < 1.0f) return;
  std::memcpy(g_cam.gpivot, p, sizeof(float) * 3);
  g_cam.gdist = n;
  g_cam.gpitch = std::clamp(std::asin(std::clamp(d[2] / n, -1.0f, 1.0f)) * 57.2958f, -85.0f, 85.0f);
  g_cam.gyaw = g_cam.yaw + angleTo(g_cam.yaw, std::atan2(d[1], d[0]) * 57.2958f);
}
