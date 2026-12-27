  // ---- free camera -------------------------------------------------------------------
  // The level's spare CameraActor, made the view target and moved after each battle update. It orbits a pivot kept
  // relative to the fighter's feet, so it follows them. It always eases toward a goal pose, and the user's input
  // moves the pose and the goal together, so the user wins.
  struct CamState {
    bool on = false, ready = false;
    float yaw = 0, pitch = 0, dist = 0, pivot[3] = {};      // Current pose (pitch is the camera above the pivot)
    float gyaw = 0, gpitch = 0, gdist = 0, gpivot[3] = {};  // the goal
  } g_cam;
  // The camera with the editor closed (the Free camera bind): it orbits your own fighter, placed from the fight's own
  // position (as the hitbox drawing places boxes), so it needs no target from the editor
  bool g_cam_solo = false;
  const void* g_solo_fight = nullptr;  // the fight it was turned on in (a new one turns it off)
  std::atomic<bool> g_cam_solo_pub{false};
  std::atomic<float> g_cam_dx{0}, g_cam_dy{0}, g_cam_wheel{0}, g_pan_dx{0}, g_pan_dy{0};
  void addTo(std::atomic<float>& a, float v) {  // The UI adds while the game thread takes, so nothing is lost
    float was = a.load();
    while (!a.compare_exchange_weak(was, was + v)) {}
  }
  std::atomic<bool> g_cam_keys{false}, g_typing{false}, g_outside{false};
  std::atomic<float> g_aspect{16.0f / 9.0f};          // the game's frame, width / height
  std::atomic<float> g_tag_x{-1.0f}, g_tag_y{-1.0f};  // the selection on screen (0..1), -1 none
  float g_cam_pose[12] = {};  // location, forward, right, up of the camera as last set
  float g_cam_fov = 65.0f;    // horizontal
  float g_cam_game_fov = 65.0f;
  std::atomic<float> g_fov_want{0.0f};
  // Flying to the selection: aim (its place from the mapping), or else settle and probe (a scan of the selection
  // alone finds it on screen), then move there.
  enum class Focus { Idle, Aim, Settle, Probe, Move } g_focus = Focus::Idle;
  bool g_follow_sel = true;    // selecting flies the camera there
  bool g_focus_retry = false;  // Not found, so look again from the whole fighter
  int g_look = 0;              // Selection pixel search on arrival. 1 from here, 2 from the other side, 3 here without moving
  bool g_probe_looks = false;  // The running probe is that look (otherwise it's finding an unmapped part)
  float g_keep_dist = 0;       // The user's distance for flights, taken once (0 means none yet, the wheel changes it)
  float g_fighter_h = 200;     // the fighter's height, from their bones
  std::string g_fighter_h_for; // the target it's for
  Clock::time_point g_focus_since;
  bool g_tag_found = false;    // The selection's pixel was found on screen at g_tag_point (the only place the label goes)
  float g_tag_point[3] = {};   // from the feet
  float g_tag_yaw = 0;         // The fighter's facing when it was found (once they turn round, it's gone)
  // Which way the fighter faces, as drawn: the mesh's world yaw, plus 180 for each mirrored axis (a
  // side switch may turn the actor, the mesh, or flip the mesh's scale).
  float facing(const Target& t) {
    static UFunction* rot = fn(STR("/Script/Engine.SceneComponent:K2_GetComponentRotation"));
    static UFunction* scl = fn(STR("/Script/Engine.SceneComponent:K2_GetComponentScale"));
    const Target* body = &t;  // (a weapon's mesh turns with the hand)
    for (const Target& o : g_targets) if (o.pawn == t.pawn && o.kind == "MAIN") body = &o;
    if (body->comps.empty() || !rot || !scl) return 0.0f;
    Vec r, k;
    body->comps.front()->ProcessEvent(rot, &r);
    body->comps.front()->ProcessEvent(scl, &k);
    return r.y + (k.x < 0.0f ? 180.0f : 0.0f) + (k.y < 0.0f ? 180.0f : 0.0f);
  }
  struct FocusHit { bool ready = false, found = false; float cx = 0, cy = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0; int w = 0, h = 0; };
  double nowMs() { return std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count(); }
  // Keys only count while the game's window is in front and nothing is being typed.
  bool keyDown(int vk) {
    if (!BindWatcherI::desktopInputEnabled() || g_typing || (GetAsyncKeyState(VK_CONTROL) & 0x8000)) return false;  // Ctrl+S and Ctrl+Z are shortcuts, not camera moves
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId() && (GetAsyncKeyState(vk) & 0x8000);
  }
  Vec actorVec(UObject* a, const TCHAR* f) {
    UFunction* fnc = fn(f);
    Vec v;
    if (fnc && a) a->ProcessEvent(fnc, &v);
    return v;
  }
  void setActor(UObject* a, Vec loc, Vec rot) {
    static UFunction* f = fn(STR("/Script/Engine.Actor:K2_SetActorLocationAndRotation"));
    if (!f || !a) return;
    alignas(16) uint8_t prm[0xC0] = {};
    std::memcpy(prm, &loc, 12);
    std::memcpy(prm + 0x0C, &rot, 12);
    prm[0xA4] = 1;  // teleport
    a->ProcessEvent(f, prm);
  }
  UObject* levelActor(const TCHAR* cls, const TCHAR* name_part) {
    std::vector<UObject*> all;
    allOf(cls, all);
    for (UObject* o : all) {
      const auto n = o->GetFullName();
      if (n.find(STR("PersistentLevel")) != StringType::npos && n.find(name_part) != StringType::npos) return o;
    }
    return nullptr;
  }
  std::string g_cam_info;

  // ---- scans: the regions lit in a binary code, read back by the render thread ----------
  std::mutex g_scan_m;          // shared with the render thread:
  int g_scan_id = 0;
  int g_scan_frames = 0, g_scan_groups = 0;
  bool g_scan_whole = false;  // the part is one region by itself (see scanWhole)
  int g_scan_frame = -1;        // the frame on screen now (-1: no scan)
  bool g_scan_grabbed = false;  // the render thread has it
  bool g_scan_done = false;     // the result is in
  double g_scan_ms = 0;         // when the frame went up
  int g_scan_w = 0, g_scan_h = 0;
  std::vector<ScanSample> g_scan_out;
  std::string g_scan_why;         // Why the last scan couldn't be read ("" if it could)
  bool g_scan_point_on = false;  // For a pick's scan, the point clicked (0..1)
  float g_scan_point[2] = {};
  std::vector<Shown> g_scan_tex;  // game thread: the frames' textures
  const std::vector<Shown>& scanTextures() { return g_scan_tex; }
  bool g_scan_on = false;         // game thread: a scan's frames are on the fighter
  // Makes the frames for these groups now (group[r] is the region's number, 0 for none).
  bool scanBuild(Target& t, const std::vector<int>& group, int groups, int cap = 1024) {
    g_pick_frames.clear();  // Whatever frames were kept are replaced now
    {
      auto mp = g_maps.find(mapKey(t));
      g_scan_major = mp == g_maps.end() ? 0x7FFF : mp->second->major;
    }
    for (Shown& s : g_scan_tex) unroot(s);
    const int bits = bitsFor(groups);
    g_scan_tex.assign(static_cast<size_t>(bits + 3), Shown{});
    for (size_t f = 0; f < g_scan_tex.size(); f++)
      if (!makeScanFrame(ctxOf(t), group, static_cast<int>(f), g_scan_tex[f], cap, bits)) {
        for (Shown& s : g_scan_tex) unroot(s);
        g_scan_tex.clear();
        return false;
      }
    std::lock_guard<std::mutex> lk(g_scan_m);
    g_scan_groups = groups;
    g_scan_whole = groups == 1 && group.size() == 1;  // (not a selection's scan of one region among many: that one is read as usual, moving pixels left out)
    return true;
  }
  std::vector<Kept> g_scan_hidden;  // what a scan hid (the other fighter, effects), shown again when it ends
  void scanHideOthers(const Target& t) {
    if (!g_scan_hidden.empty()) return;  // (hidden already)
    for (UObject* c : fighterParts())
      if (c && c->GetOuterPrivate() != t.pawn && keep(c).alive() && isVisible(c)) { g_scan_hidden.push_back(keep(c)); setVisible(c, false); }
    std::vector<UObject*> fx;
    allOf(STR("ParticleSystemComponent"), fx);
    for (UObject* c : fx)  // (never a template: every effect made from it would start hidden)
      if (c && keep(c).alive() && c->GetFullName().find(STR("Default__")) == StringType::npos && isVisible(c)) {
        g_scan_hidden.push_back(keep(c));
        setVisible(c, false);
      }
  }
  void scanShowOthers() {
    for (const Kept& k : g_scan_hidden) if (k.alive()) setVisible(k.obj, true);
    g_scan_hidden.clear();
  }
  void scanRun(Target& t, bool hide_others = false) {  // Puts frame 0 up, and the render thread takes it from there
    if (hide_others) scanHideOthers(t);  // A mapping sees the whole fighter from each side, so nothing may be in the way. A selection's own
                                       // scan (on every click in the list) and a pick hide nothing
    show(t, g_scan_tex[0], true);
    g_scan_on = true;
    std::lock_guard<std::mutex> lk(g_scan_m);
    g_scan_id++;
    g_scan_frames = static_cast<int>(g_scan_tex.size());
    g_scan_frame = 0;
    g_scan_grabbed = g_scan_done = false;
    g_scan_ms = nowMs();
    g_scan_out.clear();
    g_scan_why.clear();
  }
  std::string scanWhy() { std::lock_guard<std::mutex> lk(g_scan_m); return g_scan_why; }
  // Each frame, the next frame goes up once the render thread has the last one. Done means the samples are out.
  enum class ScanStep { Waiting, Done, Off };
  ScanStep scanPoll(Target& t, std::vector<ScanSample>& out, int& w, int& h) {
    int next = -1;
    {
      std::lock_guard<std::mutex> lk(g_scan_m);
      if (g_scan_frame < 0) return ScanStep::Off;
      if (g_scan_done) {
        out.swap(g_scan_out);
        w = g_scan_w;
        h = g_scan_h;
        g_scan_frame = -1;
        g_scan_done = false;
        return ScanStep::Done;
      }
      if (g_scan_grabbed && g_scan_frame + 1 < g_scan_frames) {
        next = ++g_scan_frame;
        g_scan_grabbed = false;
        g_scan_ms = nowMs();
      }
    }
    if (next >= 0) show(t, g_scan_tex[static_cast<size_t>(next)], true);
    return ScanStep::Waiting;
  }
  // Puts the fighter's own look back (on this fight's materials only). With keep, the frames stay for another run.
  void scanOff(Target* t, bool keep) {
    {
      std::lock_guard<std::mutex> lk(g_scan_m);
      g_scan_frame = -1;
      g_scan_done = false;
      g_scan_out.clear();
      g_scan_point_on = false;
    }
    if (g_scan_on && t && asw_engine::get() == g_fight) show(*t, edited(*t));
    g_scan_on = false;
    scanShowOthers();
    if (!keep) {
      for (Shown& s : g_scan_tex) unroot(s);
      g_scan_tex.clear();
      g_pick_frames.clear();
    }
    g_blink_at = Clock::now();
    g_blink_on = false;
  }

  // ---- mapping the parts: three sides, one scan each ------------------------------------
  constexpr int kViews = 3;  // front, side, back
  struct Mapping {
    std::string key;
    int view = 0;
    bool scanning = false;
    bool remap = false;  // asked for with Remap (not the first-time setup)
    float yaw0 = 0, dist = 0;
    std::vector<std::vector<std::array<float, 6>>> rays;  // per region: where it was seen from, and which way
    std::vector<std::map<std::string, int>> bone_votes;   // per region: the bones under its pixels, by name
    std::vector<float> frac;                              // per region: the most of the view it took
    Clock::time_point since;
  };
  std::unique_ptr<Mapping> g_mapping;
  std::set<std::string> g_map_tried;  // map keys mapped (or tried) this session
  std::set<std::string> g_setup_seen;  // map keys the setup has shown this session (each once, so one that never gets ready isn't gone back to)
  bool g_setup_off = false;            // the user took over (a tab, Remap, a selection or an edit): no setup until the editor is opened again
  std::atomic<bool> g_setup_busy{false};          // the setup's "please wait" is up
  std::atomic<unsigned long long> g_setup_busy_ms{0};  // when that was last worked out (an old answer doesn't count, so it can't stick)
  std::string g_setup_sig;                        // where the setup is, to tell it's moving
  Clock::time_point g_setup_moved;                // when that last changed
  std::string g_map_force;            // map this key again even though it's mapped

  // ---- Previewing a hidden model. Sol's Dragon Install outfit is only drawn during the move (its meshes
  // switched on from outside still aren't drawn), so the normal model's meshes wear it instead: the body as
  // dsl_body, the head as dsl_head, ..., with its materials, still animated ----
  bool isVisible(UObject* comp) {
    static UFunction* f = fn(STR("/Script/Engine.SceneComponent:IsVisible"));
    if (!f) return drawnLately(comp);
    alignas(8) uint8_t p[8] = {};
    comp->ProcessEvent(f, p);
    return p[0] != 0;
  }
  UObject* meshOf(UObject* c) {
    auto** m = c ? c->GetValuePtrByPropertyNameInChain<UObject*>(STR("SkeletalMesh")) : nullptr;
    return m ? *m : nullptr;
  }
  bool sameSkeleton(UObject* a, UObject* b) {
    auto** sa = a ? a->GetValuePtrByPropertyNameInChain<UObject*>(STR("Skeleton")) : nullptr;
    auto** sb = b ? b->GetValuePtrByPropertyNameInChain<UObject*>(STR("Skeleton")) : nullptr;
    return !sa || !sb || !*sa || !*sb || *sa == *sb;
  }
  void setVisible(UObject* c, bool on) {
    static UFunction* f = fn(STR("/Script/Engine.SceneComponent:SetVisibility"));
    if (!f) return;
    alignas(8) uint8_t p[8] = {static_cast<uint8_t>(on), 0};  // bNewVisibility, bPropagateToChildren
    c->ProcessEvent(f, p);
  }
  void setMesh(UObject* c, UObject* mesh) {
    static UFunction* f = fn(STR("/Script/Engine.SkinnedMeshComponent:SetSkeletalMesh"));
    if (!f || !mesh) return;
    alignas(8) uint8_t p[16] = {};
    *reinterpret_cast<UObject**>(p) = mesh;
    p[8] = 0;  // Keep the pose, since it goes on animating
    c->ProcessEvent(f, p);
  }
  void setMaterial(UObject* c, int i, UObject* m) {
    static UFunction* f = fn(STR("/Script/Engine.PrimitiveComponent:SetMaterial"));
    if (!f || !m) return;
    struct { int32_t index; int32_t pad; UObject* mat; } p{i, 0, m};
    c->ProcessEvent(f, &p);
  }
  // Which part of a model a mesh is: "sol_body", "dsl_body" -> "body".
  std::string meshPart(UObject* mesh) {
    if (!mesh) return {};
    std::string n = narrow(mesh->GetName());
    for (auto& ch : n) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const size_t u = n.find('_');
    return u == std::string::npos ? n : n.substr(u + 1);
  }
  bool samePart(const std::string& a, const std::string& b) {  // "head" and "head_low" are the same part
    if (a.empty() || b.empty()) return false;
    if (a == b) return true;
    const std::string& s = a.size() < b.size() ? a : b;
    const std::string& l = a.size() < b.size() ? b : a;
    return l.compare(0, s.size(), s) == 0 && l[s.size()] == '_';
  }
  // A material's parameters, its own and its parents' (what a slot draws with).
  // These are UMaterialInstance's arrays. Each element is an FMaterialParameterInfo (16 bytes: name, association,
  // index) followed by the value, a texture pointer (40 bytes each), a color (48) or a float (36).
  std::string paramsOf(UObject* m) {
    std::string out;
    for (int depth = 0; m && depth < 5; depth++, m = parentOf(m)) {
      out += " [" + narrow(m->GetName()) + "]";
      struct Arr { uint8_t* data; int32_t num, max; };
      if (auto* a = m->GetValuePtrByPropertyNameInChain<Arr>(STR("TextureParameterValues")))
        for (int i = 0; i < a->num && i < 32; i++) {
          const uint8_t* e = a->data + i * 40;
          UObject* tex = *reinterpret_cast<UObject* const*>(e + 16);
          out += " tex " + narrow(reinterpret_cast<const FName*>(e)->ToString()) + "=" + (tex ? narrow(tex->GetName()) : std::string("none"));
        }
      if (auto* a = m->GetValuePtrByPropertyNameInChain<Arr>(STR("VectorParameterValues")))
        for (int i = 0; i < a->num && i < 32; i++) {
          const uint8_t* e = a->data + i * 48;
          const float* c = reinterpret_cast<const float*>(e + 16);
          char buf[96];
          snprintf(buf, sizeof(buf), "=(%.2f %.2f %.2f %.2f)", c[0], c[1], c[2], c[3]);
          out += " col " + narrow(reinterpret_cast<const FName*>(e)->ToString()) + buf;
        }
    }
    return out;
  }
  // Every mesh drawn in the last half second (fighters, effects, smears, but not the stage's static meshes), with
  // its owner, mesh and each material's parameters. That's what draws something on screen. Watched for a few
  // seconds (the move is done meanwhile, since the pause can't run the editor), and each mesh and mesh asset is
  // logged once.
  Clock::time_point g_log_until;
  std::set<std::pair<UObject*, std::string>> g_logged;
  void logDrawnNow() {
    int n = 0;
    for (const TCHAR* cls : {STR("SkeletalMeshComponent"), STR("StaticMeshComponent"), STR("ParticleSystemComponent")}) {
      std::vector<UObject*> all;
      allOf(cls, all);
      for (UObject* c : all) {
        if (!drawnLately(c)) continue;
        UObject* owner = c->GetOuterPrivate();
        const std::string owner_name = owner ? narrow(owner->GetName()) : std::string("?");
        if (owner_name.find("StaticMeshActor") != std::string::npos) continue;  // the stage
        std::string mesh = "-";
        for (const TCHAR* prop : {STR("SkeletalMesh"), STR("StaticMesh"), STR("Template")})
          if (auto** m = c->GetValuePtrByPropertyNameInChain<UObject*>(prop); m && *m) { mesh = narrow((*m)->GetName()); break; }
        if (!g_logged.insert({c, mesh}).second) continue;  // (already logged)
        COMBO_LOG("drawn: " + narrow(c->GetClassPrivate() ? c->GetClassPrivate()->GetName() : StringType()) + " " + narrow(c->GetName()) + " of " +
                  owner_name + ", mesh " + mesh);
        for (int i = 0, k = numMaterials(c); i < k && i < 16; i++) {
          UObject* m = material(c, i);
          if (!m) continue;
          COMBO_LOG("drawn:   slot " + std::to_string(i) + " " + narrow(m->GetName()) + paramsOf(m));
        }
        struct A { UObject** data; int32_t num, max; };
        if (auto* em = c->GetValuePtrByPropertyNameInChain<A>(STR("EmitterMaterials")))
          for (int i = 0; i < em->num && i < 16; i++)
            if (UObject* m = em->data[i])
              COMBO_LOG("drawn:   emitter " + std::to_string(i) + " " + narrow(m->GetClassPrivate() ? m->GetClassPrivate()->GetName() : StringType()) + " " +
                        narrow(m->GetName()) + paramsOf(m));
        if (++n >= 60) return;  // The rest on the next update
      }
    }
  }
  void meshDiag() {
    if (!fxDiagOn()) return;
    static std::map<std::string, int> said;
    static int pass = 0;
    if (++pass % 180 == 1) {
      std::vector<UObject*> pool;
      allOf(STR("REDMaterialInstanceDynamic"), pool);
      for (UObject* m : pool) {
        UObject* p = m ? parentOf(m) : nullptr;
        if (!p) continue;
        const std::string pn = narrow(p->GetName());
        if (pn.find("EDY") == std::string::npos) continue;
        const int seen = ++said["pool/" + narrow(m->GetName())];
        if (seen == 1 || seen == 6) COMBO_LOG("mesh diag: pool " + narrow(m->GetName()) + (seen == 1 ? " first" : " later") + paramsOf(m));
      }
    }
    for (UObject* c : fighterParts()) {
      if (!c || !meshOf(c) || !isVisible(c)) continue;
      const std::string mesh = narrow(meshOf(c)->GetName());
      for (int i = 0, n = (std::min)(numMaterials(c), 16); i < n; i++) {
        UObject* m = material(c, i);
        if (!m) continue;
        const int seen = ++said[mesh + "/" + std::to_string(i) + "/" + narrow(m->GetName())];
        if (seen == 1 || seen == 120)
          COMBO_LOG("mesh diag: " + mesh + " slot " + std::to_string(i) + (seen == 1 ? " first" : " later") + (drawnLately(c) ? " drawn" : " not drawn") + paramsOf(m));
      }
    }
  }
  struct Dressed {
    UObject* comp = nullptr;    // a mesh of the normal model, on screen
    UObject* mesh = nullptr;    // its own mesh
    std::vector<UObject*> mats; // and materials
    UObject* hidden = nullptr;  // the hidden model's mesh it wears now
    bool forced = false;
  };
  struct Preview {
    UObject* pawn = nullptr;
    int forced_calls = 0;
    std::vector<Kept> late;
    std::vector<Dressed> dressed;
    std::vector<UObject*> held;  // The normal model's materials and meshes, off every mesh meanwhile, kept from garbage collection
  } g_preview;
  void hold(UObject* o) {
    // The game's own rooted ones stay the game's. FUObjectItem's flags are at +8 (RootSet 1 << 30), read directly
    // because the installed UE4SS doesn't export IsRootSet.
    if (!o || !o->GetObjectItem() || (*reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(o->GetObjectItem()) + 8) & (1 << 30))) return;
    if (std::find(g_preview.held.begin(), g_preview.held.end(), o) != g_preview.held.end()) return;
    o->GetObjectItem()->SetRootSet();
    g_preview.held.push_back(o);
  }
  bool hiddenPart(const Target& t) { return t.kept_hidden; }
  UObject* standIn(UObject* hidden) {  // the mesh on screen wearing this hidden one, if any
    for (const Dressed& d : g_preview.dressed) if (d.hidden == hidden) return d.comp;
    return nullptr;
  }
  // The normal meshes the game hides while the hidden model is on screen (the move itself), by mesh name. Seen
  // once and kept per character. The preview swaps exactly those, and the rest stays (Ky's legs).
  std::map<std::string, std::set<std::string>> g_move_hides;  // by character
  std::set<std::string> g_move_tried;                         // characters whose file was read
  std::filesystem::path moveFile(const std::string& chr) { return g_dir / "cache" / chr / "move_hides.txt"; }
  const std::set<std::string>* moveHides(const std::string& chr) {
    if (g_move_tried.insert(chr).second) {
      std::ifstream f(moveFile(chr));
      std::string line;
      while (std::getline(f, line)) if (!line.empty()) g_move_hides[chr].insert(line);
    }
    auto it = g_move_hides.find(chr);
    return it != g_move_hides.end() && !it->second.empty() ? &it->second : nullptr;
  }
  struct Watch {  // a fighter's move being watched
    std::set<std::string> before;            // their normal meshes on screen the update before it began
    std::map<std::string, int> hidden;       // During it, how many updates each of those was hidden
    int frames = 0;
  };
  std::map<UObject*, Watch> g_watch;  // by pawn
  // Materials the game puts on a recolored part's meshes during play. Chipp's taunt draws his body dissolving with
  // one, and it showed the game's colors. One that's dynamic and draws the part's own texture is kept here, apart
  // from the part: each update, while it's alive, it wears what the part wears now (ours, or the game's own after a
  // reset), and once it's gone it's dropped. Logged when found.
  struct Swap { Kept mat; std::string key; UObject* base = nullptr; UObject* sss = nullptr; bool part_sss = true; UObject* pbase = nullptr; UObject* psss = nullptr; };  // (its own textures; part_sss: it shares the part's shadow texture, as in show())
  std::vector<Swap> g_swaps;
  std::map<std::pair<std::string, UObject*>, Kept> g_swap_seen;  // (part, material) looked at, while that material lives
  std::set<std::string> g_swap_primed;                           // Parts whose materials at the start were recorded (discover's)
  void swapWatch() {
    for (auto it = g_swap_seen.begin(); it != g_swap_seen.end();) it = it->second.alive() ? std::next(it) : g_swap_seen.erase(it);  // (its address can be reused)
    g_swaps.erase(std::remove_if(g_swaps.begin(), g_swaps.end(), [](const Swap& w) { return !w.mat.alive(); }), g_swaps.end());
    for (Target& t : g_targets) {
      if (t.mids.empty() || t.orig.empty()) continue;
      bool live = t.items.size() == t.mids.size() + t.comps.size();  // (its meshes may be gone before a new fight is noticed)
      for (size_t j = 0; live && j < t.comps.size(); j++) live = Kept{t.comps[j], t.items[t.mids.size() + j]}.alive();
      if (!live) continue;
      const std::string key = keyOf(t);
      const bool prime = g_swap_primed.insert(key).second;
      for (UObject* comp : t.comps)
        for (int i = 0, n = numMaterials(comp); i < n && i < 32; i++) {
          UObject* m = material(comp, i);
          if (!m || g_swap_seen.count({key, m})) continue;
          g_swap_seen[{key, m}] = keep(m);  // (alive: it was just read off the mesh)
          if (prime || !isDynamic(m) || outlineOnly(m)) continue;
          if (std::any_of(g_targets.begin(), g_targets.end(), [&](const Target& o) { return std::find(o.mids.begin(), o.mids.end(), m) != o.mids.end(); })) continue;
          if (std::any_of(g_swaps.begin(), g_swaps.end(), [&](const Swap& w) { return w.mat.obj == m; })) continue;  // (another part's already)
          UObject* b = getTexture(m, STR("BaseMap"));
          const auto own = std::find_if(t.orig.begin(), t.orig.end(), [&](const auto& o) { return b && o.first == b; });
          if (own == t.orig.end()) continue;  // Another texture: not this part's
          g_swaps.push_back({keep(m), key, own->first, own->second, own->second == t.orig.front().second});
          if (t.powered && !t.orig_p.empty()) {
            UObject* pb = getTexture(m, kSkinParamsW[0]);
            UObject* ps = getTexture(m, kSkinParamsW[1]);
            g_swaps.back().pbase = pb && pb == t.orig_p.front().first ? pb : nullptr;
            g_swaps.back().psss = ps && ps == t.orig_p.front().second ? ps : nullptr;
          }
          COMBO_LOG("color editor: " + key + ": the game put " + narrow(m->GetName()) + " (" + (parentOf(m) ? narrow(parentOf(m)->GetName()) : std::string("?")) +
                    ") on " + narrow(comp->GetName()) + " slot " + std::to_string(i) + ", drawing the part's texture: it wears the recolor while it's there");
        }
    }
    for (const Swap& w : g_swaps) {  // What the part wears now (ours, or its own when the part is on the game's)
      auto sh = g_shown.find(w.key);
      UObject* want_b = sh != g_shown.end() && sh->second.base ? sh->second.base : w.base;
      UObject* want_s = sh != g_shown.end() && sh->second.sss ? sh->second.sss : w.sss;
      if (getTexture(w.mat.obj, STR("BaseMap")) != want_b) setTexture(w.mat.obj, STR("BaseMap"), want_b);
      if (w.part_sss && want_s && getTexture(w.mat.obj, STR("SssMap")) != want_s) setTexture(w.mat.obj, STR("SssMap"), want_s);
      if (!w.pbase && !w.psss) continue;
      auto sp = g_shown.find(w.key + kPoweredTail);
      UObject* want_pb = sp != g_shown.end() && sp->second.base ? sp->second.base : w.pbase;
      UObject* want_ps = sp != g_shown.end() && sp->second.sss ? sp->second.sss : w.psss;
      if (w.pbase && getTexture(w.mat.obj, kSkinParamsW[0]) != want_pb) setTexture(w.mat.obj, kSkinParamsW[0], want_pb);
      if (w.psss && getTexture(w.mat.obj, kSkinParamsW[1]) != want_ps) setTexture(w.mat.obj, kSkinParamsW[1], want_ps);
    }
  }
  void learnMove() {  // Each update, learns from the game showing a hidden model itself, never our preview (that's off here)
    if (g_preview.pawn) return;
    for (const Target& h : g_targets) {
      if (!h.kept_hidden || moveHides(h.chr)) continue;
      std::vector<UObject*> normal;  // The pawn's normal meshes, meaning the parts that aren't kept hidden
      for (const Target& o : g_targets)
        if (o.pawn == h.pawn && !o.kept_hidden)
          for (UObject* c : o.comps) if (meshOf(c) && std::find(normal.begin(), normal.end(), c) == normal.end()) normal.push_back(c);
      Watch& w = g_watch[h.pawn];
      const bool on = std::any_of(h.comps.begin(), h.comps.end(), drawnLately);
      if (!on) {
        if (w.frames >= 5) {  // The move is over, so record what stayed hidden for most of it
          std::set<std::string> hides;
          for (const auto& [n, k] : w.hidden) if (k * 2 > w.frames) hides.insert(n);
          if (!hides.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(moveFile(h.chr).parent_path(), ec);
            std::ofstream f(moveFile(h.chr), std::ios::trunc);
            std::string names;
            for (const std::string& n : hides) { f << n << "\n"; names += " " + n; }
            g_move_hides[h.chr] = hides;
            COMBO_LOG("color editor: learned " + h.chr + "'s move: it hides" + names);
          }
        }
        w = Watch{};
        for (UObject* c : normal) if (isVisible(c)) w.before.insert(narrow(meshOf(c)->GetName()));
        continue;
      }
      w.frames++;
      for (UObject* c : normal) {
        const std::string n = narrow(meshOf(c)->GetName());
        if (w.before.count(n) && !isVisible(c)) w.hidden[n]++;
      }
    }
  }
  void setHiddenInGame(UObject* c, bool hidden) {
    static UFunction* f = fn(STR("/Script/Engine.SceneComponent:SetHiddenInGame"));
    if (!f || !c) return;
    alignas(8) uint8_t p[8] = {static_cast<uint8_t>(hidden), 0};
    c->ProcessEvent(f, p);
  }
  int hiddenInGame(UObject* c) {
    if (!c) return -1;
    static FBoolProperty* p = CastField<FBoolProperty>(c->GetPropertyByNameInChain(STR("bHiddenInGame")));
    return p ? (p->GetPropertyValueInContainer(c) ? 1 : 0) : -1;
  }
  void previewBeforeDraw() {
    for (const Kept& k : g_preview.late)
      if (k.alive() && hiddenInGame(k.obj) == 1) setHiddenInGame(k.obj, false);
  }
  void dress(const Dressed& d) {
    if (d.forced) { if (hiddenInGame(d.comp) == 1) setHiddenInGame(d.comp, false); return; }
    if (!d.hidden) { if (isVisible(d.comp)) setVisible(d.comp, false); return; }  // Left out of the preview, so it's hidden
    UObject* hm = meshOf(d.hidden);
    if (hm && meshOf(d.comp) != hm) setMesh(d.comp, hm);
    for (int i = 0, n = numMaterials(d.hidden); i < n; i++)
      if (UObject* m = material(d.hidden, i); m && material(d.comp, i) != m) setMaterial(d.comp, i, m);
  }
  void keepPreview() {  // Called each update, before and after the game's own, because the game may put its own back
    for (const Dressed& d : g_preview.dressed) dress(d);
    if (g_preview.pawn && g_preview.forced_calls >= 0 && ++g_preview.forced_calls == 120) {
      g_preview.forced_calls = -1;
      const Vec at = actorVec(g_preview.pawn, STR("/Script/Engine.Actor:K2_GetActorLocation"));
      for (const Dressed& d : g_preview.dressed) {
        if (!d.forced) continue;
        const Vec loc = actorVec(d.comp, STR("/Script/Engine.SceneComponent:K2_GetComponentLocation"));
        COMBO_LOG("color editor: preview, " + (meshOf(d.comp) ? narrow(meshOf(d.comp)->GetName()) : std::string("?")) + " shown in place: " +
                  (isVisible(d.comp) ? "visible" : "NOT visible") + ", " + (drawnLately(d.comp) ? "drawn" : "NOT drawn") + ", at " +
                  std::to_string(static_cast<int>(loc.x - at.x)) + " " + std::to_string(static_cast<int>(loc.y - at.y)) + " " + std::to_string(static_cast<int>(loc.z - at.z)) + " from the fighter");
      }
    }
  }
  void probeEnd(const std::string& status);
  std::string g_preview_refused;
  void startPreview(const Target& t) {
    g_preview = Preview{};
    g_preview.pawn = t.pawn;
    std::vector<UObject*> shown;  // The normal model's meshes on screen that the move hides, once that's known
    const std::set<std::string>* hides = moveHides(t.chr);
    // A head's close-up and battle versions count as one. The move learned "sol_head_high" from its close-up,
    // but the battle shows "sol_head_low", which is the one Dragon Install's head goes on.
    const auto lod = [](std::string n) {
      for (const char* tail : {"_high", "_low"})
        if (n.size() > std::strlen(tail) && n.compare(n.size() - std::strlen(tail), std::string::npos, tail) == 0) { n.resize(n.size() - std::strlen(tail)); break; }
      return n;
    };
    std::set<std::string> hidden_by_move;
    if (hides) for (const std::string& n : *hides) hidden_by_move.insert(lod(n));
    for (UObject* c : fighterParts())
      if (c->GetOuterPrivate() == t.pawn && isVisible(c) && meshOf(c) && (!hides || hidden_by_move.count(lod(narrow(meshOf(c)->GetName())))))
        shown.push_back(c);
    int unmatched = 0;
    {  // What's on screen and what's hidden, every time
      std::string names;
      for (UObject* c : shown) names += " " + (meshOf(c) ? narrow(meshOf(c)->GetName()) : std::string("?"));
      COMBO_LOG("color editor: preview, on screen:" + names);
    }
    {
      std::vector<UObject*> hiddens;  // The hidden model's meshes, plus its other pieces that the game files under another part
      std::set<std::string> prefixes;  // Such as "dky_", the hidden model's name
      auto lower = [](UObject* mesh) { std::string n = narrow(mesh->GetName()); for (auto& ch : n) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch))); return n; };
      for (const Target& o : g_targets)
        if (o.pawn == t.pawn && o.kept_hidden)
          for (UObject* h : o.comps) {
            hiddens.push_back(h);
            if (UObject* mesh = meshOf(h)) { const std::string n = lower(mesh); if (n.find('_') != std::string::npos) prefixes.insert(n.substr(0, n.find('_') + 1)); }
          }
      for (UObject* c : fighterParts())  // A prefix the normal model uses too, like "kyk_", isn't the hidden model's own name
        if (c->GetOuterPrivate() == t.pawn && meshOf(c) && isVisible(c)) {
          const std::string n = lower(meshOf(c));
          if (n.find('_') != std::string::npos) prefixes.erase(n.substr(0, n.find('_') + 1));
        }
      for (UObject* c : fighterParts())  // A head drawn with the body's own material, like Ky's dky_head (his dragon eye)
        if (c->GetOuterPrivate() == t.pawn && meshOf(c) && !isVisible(c) && std::find(hiddens.begin(), hiddens.end(), c) == hiddens.end()) {
          const std::string n = lower(meshOf(c));
          if (std::any_of(prefixes.begin(), prefixes.end(), [&](const std::string& p) { return n.rfind(p, 0) == 0; })) hiddens.push_back(c);
        }
      for (UObject* h : hiddens) {
        if (std::any_of(g_preview.dressed.begin(), g_preview.dressed.end(), [&](const Dressed& d) { return d.hidden == h; })) continue;  // Already worn
        const std::string part = meshPart(meshOf(h));
        UObject* pick = nullptr;  // Same part by name ("body"), else a variant ("head_low"), but not Ky's "body_cloth" if "body" is there
        const auto free = [&](UObject* c) { return !std::any_of(g_preview.dressed.begin(), g_preview.dressed.end(), [&](const Dressed& d) { return d.comp == c; }); };
        for (UObject* c : shown)
          if (!pick && meshPart(meshOf(c)) == part && free(c) && sameSkeleton(meshOf(c), meshOf(h))) pick = c;
        for (UObject* c : shown)
          if (!pick && samePart(meshPart(meshOf(c)), part) && free(c) && sameSkeleton(meshOf(c), meshOf(h))) pick = c;
        if (part.empty() || !pick) {
          unmatched++;
          std::string names;  // What's on screen to pair it with
          for (UObject* c : shown) names += " " + (meshOf(c) ? narrow(meshOf(c)->GetName()) : std::string("?"));
          COMBO_LOG("color editor: " + (meshOf(h) ? narrow(meshOf(h)->GetName()) : std::string("?")) + " has no match among:" + names);
          continue;
        }
        Dressed d;
        d.comp = pick;
        d.mesh = meshOf(pick);
        for (int i = 0, n = numMaterials(pick); i < n; i++) d.mats.push_back(material(pick, i));
        d.hidden = h;
        g_preview.dressed.push_back(d);
        COMBO_LOG("color editor: " + narrow(d.mesh->GetName()) + " can wear " + narrow(meshOf(h)->GetName()));
        for (int i = 0, n = numMaterials(h); i < n; i++) {  // What each slot of the hidden model is
          UObject* m = material(h, i);
          std::string src, kind;
          UObject* base = m ? colorSource(m, src, kind) : nullptr;
          if (m) COMBO_LOG("color editor:   slot " + std::to_string(i) + " params:" + paramsOf(m));
          COMBO_LOG("color editor:   slot " + std::to_string(i) + ": " + (m ? narrow(m->GetFullName()) : std::string("none")) +
                    (base ? " (color material " + kind + ")" : std::string(" (not a color material)")) +
                    (getTexture(m, STR("BaseMap")) ? " BaseMap " + narrow(getTexture(m, STR("BaseMap"))->GetName()) : std::string()));
        }
      }
    }
    if (!g_preview.dressed.empty() && !t.comps.empty() &&
        std::none_of(g_preview.dressed.begin(), g_preview.dressed.end(), [&](const Dressed& d) { return std::find(t.comps.begin(), t.comps.end(), d.hidden) != t.comps.end(); })) {
      COMBO_LOG("color editor: preview, none of " + keyOf(t) + "'s own meshes fit the model on screen, so nothing is swapped: it shows on its own meshes when the game shows them");
      g_preview = Preview{};
      g_preview_refused = keyOf(t);
      return;
    }
    {
      bool shows = !g_preview.dressed.empty() || (hides && !shown.empty());
      if (!shows && unmatched)
        for (const Target& o : g_targets)
          if (o.pawn == t.pawn && o.kept_hidden)
            for (UObject* h : o.comps) shows |= !isVisible(h) && hiddenInGame(h) == 1;
      if (g_probe.on && shows) { COMBO_LOG("color editor: what draws this: a hidden part was shown in place during it, every slot put back"); probeEnd("What draws this was stopped: a hidden part is shown in place."); }
      if (shows) g_probe_wanted = false;
    }
    for (const Dressed& d : g_preview.dressed) {
      hold(d.mesh);
      for (UObject* m : d.mats) hold(m);
      dress(d);
      COMBO_LOG("color editor: " + narrow(d.mesh->GetName()) + " wears " + narrow(meshOf(d.hidden)->GetName()));
    }
    bool in_place = false;
    if (unmatched && g_preview.dressed.empty()) {
      std::string names;
      for (const Target& o : g_targets)
        if (o.pawn == t.pawn && o.kept_hidden)
          for (UObject* h : o.comps) {
            if (isVisible(h) || std::any_of(g_preview.dressed.begin(), g_preview.dressed.end(), [&](const Dressed& d) { return d.comp == h; })) continue;
            if (hiddenInGame(h) != 1) {
              COMBO_LOG("color editor: preview, " + (meshOf(h) ? narrow(meshOf(h)->GetName()) : std::string("?")) + " isn't hidden by the hidden-in-game switch (" + std::to_string(hiddenInGame(h)) + "), left alone");
              continue;
            }
            Dressed d;
            d.comp = h;
            d.hidden = h;
            d.forced = true;
            g_preview.dressed.push_back(d);
            g_preview.late.push_back(keep(h));
            setHiddenInGame(h, false);
            names += " " + (meshOf(h) ? narrow(meshOf(h)->GetName()) : std::string("?"));
          }
      in_place = !g_preview.dressed.empty();
      if (in_place) COMBO_LOG("color editor: preview, nothing on screen can wear them, so they're shown in place:" + names);
    }
    if (!in_place) g_preview.forced_calls = -1;
    if (unmatched && !in_place) COMBO_LOG("color editor: " + std::to_string(unmatched) + " hidden meshes have no match on screen");
    if (hides && !in_place)
      for (UObject* c : shown)
        if (std::none_of(g_preview.dressed.begin(), g_preview.dressed.end(), [&](const Dressed& d) { return d.comp == c; })) {
          Dressed d;  // Wears nothing. It's hidden while previewing, as the move does
          d.comp = c;
          g_preview.dressed.push_back(d);
          setVisible(c, false);
        }
    g_bones_for.clear();  // The bones belong to the stand-ins now
  }
  // Puts everything back as the game had it. Pass on_stage = false when the meshes may be gone (another fight),
  // and then it only lets go.
  void stopPreview(bool on_stage) {
    if (!g_preview.pawn) return;
    if (on_stage)
      for (const Dressed& d : g_preview.dressed) {
        if (d.forced) { if (hiddenInGame(d.comp) == 0) setHiddenInGame(d.comp, true); continue; }
        if (!d.hidden) { setVisible(d.comp, true); continue; }  // It was on screen when the preview began
        setMesh(d.comp, d.mesh);
        for (size_t i = 0; i < d.mats.size(); i++) setMaterial(d.comp, static_cast<int>(i), d.mats[i]);
      }
    for (UObject* o : g_preview.held)  // Back on their meshes now, or let go with the fight
      if (o->GetObjectItem()) o->GetObjectItem()->UnsetRootSet();
    g_preview = Preview{};
    g_bones_for.clear();
  }

  // A fighter's parts, as target indices.
  // ---- Where the model draws. The meshes' UV triangles (cache/<CHR>/uv.bin, made offline from the game's
  // mesh exports). A region the model never draws is left out of the list. --------------------------------
  struct UvSlot { std::string mesh, name; int index = 0; std::vector<float> tri; };  // u,v x3 per triangle
  std::vector<UvSlot> readUv(const std::filesystem::path& file) {  // (worker) Empty if there's none or it can't be read
    std::vector<UvSlot> out;
    const std::vector<uint8_t> b = readBytes(file);
    size_t o = 0;
    auto take = [&](void* d, size_t n) { if (n > b.size() - o) return false; std::memcpy(d, b.data() + o, n); o += n; return true; };
    auto str = [&](std::string& s) {
      uint16_t n = 0;
      if (!take(&n, 2) || n > b.size() - o) return false;
      s.assign(reinterpret_cast<const char*>(b.data() + o), n);
      o += n;
      return true;
    };
    uint32_t magic = 0, ver = 0, meshes = 0;
    if (!take(&magic, 4) || magic != 0x56554C53 /* "SLUV" */ || !take(&ver, 4) || ver != 1 || !take(&meshes, 4) || meshes > 4096) return {};
    for (uint32_t m = 0; m < meshes; m++) {
      std::string mesh;
      uint32_t slots = 0;
      if (!str(mesh) || !take(&slots, 4) || slots > 256) return {};
      for (uint32_t s = 0; s < slots; s++) {
        UvSlot u;
        u.mesh = mesh;
        int32_t idx = 0;
        uint32_t n = 0;
        if (!str(u.name) || !take(&idx, 4) || !take(&n, 4) || n > (b.size() - o) / 24) return {};
        u.index = idx;
        u.tri.resize(static_cast<size_t>(n) * 6);
        if (!take(u.tri.data(), static_cast<size_t>(n) * 24)) return {};
        out.push_back(std::move(u));
      }
    }
    return out;
  }
  struct Drawn { bool ok = false; std::vector<uint32_t> count, shown; std::set<std::string> slots; std::vector<int> parent; std::vector<std::pair<int, int>> touch; int variety = 99; };
  // How many different textures a part's color slots give, base and shadow together. Compared by pixels, since
  // the engine's PNGs differ in bytes for the same picture.
  int textureVariety(const std::vector<std::filesystem::path>& files) {  // (worker) files go base, shadow, base, shadow...
    std::set<uint64_t> seen;
    for (size_t i = 0; i + 1 < files.size(); i += 2) {
      uint64_t h = 1469598103934665603ull;
      for (size_t k = i; k < i + 2; k++) {
        Image im;
        if (!decodePng(files[k], im)) return 99;
        h = (h ^ (static_cast<uint64_t>(im.w) << 32 | static_cast<uint32_t>(im.h))) * 1099511628211ull;
        for (size_t p = 0; p < static_cast<size_t>(im.w) * im.h; p++) h = (h ^ rgbAt(im, p)) * 1099511628211ull;
      }
      seen.insert(h);
    }
    return seen.empty() ? 99 : static_cast<int>(seen.size());
  }
  // (worker) Counts the texels the part's material slots draw, per region. slots holds the names known to wear
  // the part. seen holds the (mesh, material index) pairs wearing it now, and their names join slots, so props
  // not shown now count too. hidden holds the mesh name prefixes of a model the game keeps hidden ("dky_").
  // What only that model draws is counted separately.
  Drawn countDrawn(std::filesystem::path file, std::set<std::string> slots, std::vector<std::pair<std::string, int>> seen, std::shared_ptr<CharMap> m,
                    std::vector<std::filesystem::path> pngs, std::filesystem::path kept, std::vector<std::string> hidden, std::set<std::string> pairs) {
    Drawn d;
    if (!pngs.empty()) {  // Worked out now and kept for next time
      d.variety = textureVariety(pngs);
      if (d.variety != 99) { std::ofstream f(kept, std::ios::trunc); f << d.variety << '\n'; }
    } else {
      std::ifstream f(kept);
      if (!(f >> d.variety) || d.variety < 1 || d.variety > 99) d.variety = 99;  // Unreadable or half written, so treat it as many
    }
    const std::vector<UvSlot> uv = readUv(file);
    for (const auto& [mesh, i] : seen)
      for (const UvSlot& u : uv)
        if (u.index == i && _stricmp(u.mesh.c_str(), mesh.c_str()) == 0) slots.insert(u.name);
    d.slots = slots;
    if (!m || m->w <= 0 || m->h <= 0 || m->owner.size() != static_cast<size_t>(m->w) * m->h) return d;
    const int W = m->w, H = m->h;
    {  // Each small region's parent is the big region it touches most, searched 1, 2, 4, then 8 texels away
      const int maj = m->major, RR = m->regions;
      d.parent.assign(static_cast<size_t>((std::max)(0, RR)), -1);
      if (maj >= 0 && maj < RR) {
        std::vector<std::unordered_map<int, uint32_t>> touch(static_cast<size_t>(RR - maj));
        for (int rad : {1, 2, 4, 8}) {
          for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
              const int o = m->owner[static_cast<size_t>(y) * W + x];
              if (o < maj || o >= RR || d.parent[static_cast<size_t>(o)] >= 0) continue;
              const int nx[4] = {x - rad, x + rad, x, x}, ny[4] = {y, y, y - rad, y + rad};
              for (int k = 0; k < 4; k++) {
                if (nx[k] < 0 || ny[k] < 0 || nx[k] >= W || ny[k] >= H) continue;
                const int b = m->owner[static_cast<size_t>(ny[k]) * W + nx[k]];
                if (b < maj) touch[static_cast<size_t>(o - maj)][b]++;
              }
            }
          for (int o = maj; o < RR; o++) {
            auto& tc = touch[static_cast<size_t>(o - maj)];
            if (d.parent[static_cast<size_t>(o)] >= 0 || tc.empty()) continue;
            int best = -1;
            uint32_t most = 0;
            for (const auto& [b, n] : tc) if (n > most || (n == most && b < best)) { most = n; best = b; }
            d.parent[static_cast<size_t>(o)] = best;
            tc.clear();
          }
        }
      }
    }
    {  // Regions touching each other within 2 texels, like a gradient's steps or rows side by side
      const int maj = m->major, RR = m->regions;
      std::set<uint32_t> pairs;
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
          const int o = m->owner[static_cast<size_t>(y) * W + x];
          if (o >= RR) continue;
          const int nx[4] = {x + 1, x + 2, x, x}, ny[4] = {y, y, y + 1, y + 2};
          for (int k = 0; k < 4; k++) {
            if (nx[k] >= W || ny[k] >= H) continue;
            const int b = m->owner[static_cast<size_t>(ny[k]) * W + nx[k]];
            if (b < RR && b != o) pairs.insert(static_cast<uint32_t>((std::min)(o, b)) << 16 | static_cast<uint32_t>((std::max)(o, b)));
          }
        }
      for (uint32_t p : pairs) d.touch.push_back({static_cast<int>(p >> 16), static_cast<int>(p & 0xFFFF)});
    }
    if (uv.empty() || (slots.empty() && pairs.empty())) return d;
    std::vector<uint8_t> mask(static_cast<size_t>(W) * H, 0);  // Bit 0 means drawn, bit 1 means drawn by a mesh that isn't the hidden model's
    for (const UvSlot& u : uv) {
      std::string lm = u.mesh;
      for (auto& ch : lm) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      if (!slots.count(u.name) && !pairs.count(lm + "#" + u.name)) continue;
      const uint8_t bit = std::any_of(hidden.begin(), hidden.end(), [&](const std::string& p) { return lm.rfind(p, 0) == 0; }) ? 1 : 3;
      for (size_t k = 0; k + 5 < u.tri.size(); k += 6) {
        float x[3], y[3];
        bool ok = true;
        for (int j = 0; j < 3; j++) {
          x[j] = u.tri[k + 2 * j] * W;
          y[j] = u.tri[k + 2 * j + 1] * H;
          ok = ok && std::isfinite(x[j]) && std::isfinite(y[j]) && std::fabs(x[j]) < 1e6f && std::fabs(y[j]) < 1e6f;
        }
        if (!ok) continue;
        {  // UVs past 0..1 repeat. A triangle fully in another tile moves back, one across an edge stays clipped
          const float sx = std::floor((std::min)({x[0], x[1], x[2]}) / W), sy = std::floor((std::min)({y[0], y[1], y[2]}) / H);
          if (sx == std::floor((std::max)({x[0], x[1], x[2]}) / W)) for (int j = 0; j < 3; j++) x[j] -= sx * W;
          if (sy == std::floor((std::max)({y[0], y[1], y[2]}) / H)) for (int j = 0; j < 3; j++) y[j] -= sy * H;
        }
        for (int j = 0; j < 3; j++) {  // A triangle smaller than a texel still marks the texel it's in
          const int px = static_cast<int>(std::floor(x[j])), py = static_cast<int>(std::floor(y[j]));
          if (px >= 0 && py >= 0 && px < W && py < H) mask[static_cast<size_t>(py) * W + px] |= bit;
        }
        const int x0 = (std::max)(0, static_cast<int>(std::floor((std::min)({x[0], x[1], x[2]})))), x1 = (std::min)(W - 1, static_cast<int>(std::ceil((std::max)({x[0], x[1], x[2]}))));
        const int y0 = (std::max)(0, static_cast<int>(std::floor((std::min)({y[0], y[1], y[2]})))), y1 = (std::min)(H - 1, static_cast<int>(std::ceil((std::max)({y[0], y[1], y[2]}))));
        const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        if (x0 > x1 || y0 > y1 || area == 0) continue;
        const float sg = area < 0 ? -1.0f : 1.0f;
        for (int py = y0; py <= y1; py++)
          for (int px = x0; px <= x1; px++) {  // texel centres inside the triangle
            const float cx = px + 0.5f, cy = py + 0.5f;
            const float e0 = sg * ((x[1] - x[0]) * (cy - y[0]) - (y[1] - y[0]) * (cx - x[0]));
            const float e1 = sg * ((x[2] - x[1]) * (cy - y[1]) - (y[2] - y[1]) * (cx - x[1]));
            const float e2 = sg * ((x[0] - x[2]) * (cy - y[2]) - (y[0] - y[2]) * (cx - x[2]));
            if (e0 >= 0 && e1 >= 0 && e2 >= 0) mask[static_cast<size_t>(py) * W + px] |= bit;
          }
      }
    }
    {  // Two texels wider, because filtering reads a little past a triangle's edge
      std::vector<uint8_t> tmp(mask.size(), 0);
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
          if (const uint8_t v = mask[static_cast<size_t>(y) * W + x])
            for (int dx = (std::max)(0, x - 2); dx <= (std::min)(W - 1, x + 2); dx++) tmp[static_cast<size_t>(y) * W + dx] |= v;
      std::fill(mask.begin(), mask.end(), 0);
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
          if (const uint8_t v = tmp[static_cast<size_t>(y) * W + x])
            for (int dy = (std::max)(0, y - 2); dy <= (std::min)(H - 1, y + 2); dy++) mask[static_cast<size_t>(dy) * W + x] |= v;
    }
    d.count.assign(static_cast<size_t>(m->regions), 0);
    d.shown.assign(static_cast<size_t>(m->regions), 0);
    for (size_t p = 0; p < mask.size(); p++) {
      const uint16_t r = m->owner[p];
      if (r >= m->regions) continue;
      if (mask[p] & 1) d.count[r]++;
      if (mask[p] & 2) d.shown[r]++;
    }
    d.ok = true;
    return d;
  }
  std::future<Drawn> g_drawn_job;
  std::string g_drawn_job_key;
  const CharMap* g_drawn_job_map = nullptr;
  std::filesystem::path g_drawn_job_slots;
  std::filesystem::path g_drawn_job_variety;  // The part's variety_<KIND>.txt
  std::string g_drawn_job_only;               // The hidden model's part name, or "" for none
  int g_drawn_job_serial = 0;
  const std::vector<uint32_t>* drawnOf(const Target& t) {  // Null unless known for the map in use
    auto mp = g_maps.find(mapKey(t));
    auto dr = g_drawn.find(mapKey(t));
    if (mp == g_maps.end() || dr == g_drawn.end() || dr->second.map != mp->second.get() || dr->second.count.size() != static_cast<size_t>(mp->second->regions)) return nullptr;
    return &dr->second.count;
  }
  const std::vector<int>* parentsOf(const Target& t) {  // Null unless worked out for the map in use
    auto mp = g_maps.find(mapKey(t));
    auto dr = g_drawn.find(mapKey(t));
    if (mp == g_maps.end() || dr == g_drawn.end() || dr->second.map != mp->second.get() || dr->second.parent.size() != static_cast<size_t>(mp->second->regions)) return nullptr;
    return &dr->second.parent;
  }
  // The mesh name prefixes of a model the game keeps hidden that shares this part's meshes ("dky_", not the
  // character's own "kyk_"), and that hidden part's name. Returns none for a hidden part itself.
  std::vector<std::string> hiddenPrefixes(const Target& t, std::string* only) {
    std::set<std::string> pre;
    std::string name;
    if (!t.kept_hidden)
      for (const Target& o : g_targets)
        if (o.pawn == t.pawn && o.kept_hidden && o.kind != t.kind)
          for (UObject* h : o.comps)
            if (UObject* mesh = meshOf(h)) {
              std::string n = narrow(mesh->GetName());
              for (auto& ch : n) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
              if (n.find('_') != std::string::npos && pre.insert(n.substr(0, n.find('_') + 1)).second && name.empty()) name = partLabel(o.chr, o.kind);
            }
    std::string own = codeOf(t.chr) + "_";
    for (auto& ch : own) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    pre.erase(own);
    if (only) *only = pre.empty() ? std::string() : name;
    return {pre.begin(), pre.end()};
  }
  uint32_t drawnMin(const CharMap& m) { return (std::max)(8u, static_cast<uint32_t>(static_cast<size_t>(m.w) * m.h / 131072)); }  // 32 texels at 2048
  void drawnTick(const Target& t) {  // (game thread) Works out the part's drawn texels once per map, on a worker
    if (g_drawn_job.valid()) {
      if (g_drawn_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
      Drawn d = g_drawn_job.get();
      if (g_drawn_job_serial != g_mesh_files_serial) { g_drawn_tried.erase(g_drawn_job_key); g_drawn_seen.erase(g_drawn_job_key); return; }
      if (!d.slots.empty()) {  // The learned slot names are kept, so props seen once count from then on
        std::error_code ec;
        std::filesystem::create_directories(g_drawn_job_slots.parent_path(), ec);
        std::ofstream f(g_drawn_job_slots, std::ios::trunc);
        for (const std::string& s : d.slots) f << s << "\n";
      }
      auto now_map = g_maps.find(g_drawn_job_key);
      if (now_map != g_maps.end() && now_map->second.get() == g_drawn_job_map) {  // Not for a map that was dropped meanwhile
        if (!d.ok) { d.count.clear(); d.shown.clear(); }  // Parents only, since there's no UV file or nothing has been seen wearing the part yet
        g_drawn[g_drawn_job_key] = {g_drawn_job_map, std::move(d.count), std::move(d.parent), std::move(d.touch), d.variety, std::move(d.shown), g_drawn_job_only};
        g_view_dirty = true;
      }
      return;
    }
    const std::string key = mapKey(t);
    auto mp = g_maps.find(key);
    if (mp == g_maps.end() || !mp->second || mp->second->regions <= 0) return;
    auto tr = g_drawn_tried.find(key);
    if (tr != g_drawn_tried.end() && Clock::now() - tr->second < std::chrono::seconds(10)) return;
    g_drawn_tried[key] = Clock::now();
    std::vector<std::pair<std::string, int>> seen;  // (mesh, material index) wearing the part now
    for (UObject* c : t.comps) {
      UObject* mesh = meshOf(c);
      if (!mesh) continue;
      const int n = numMaterials(c);
      for (int i = 0; i < n && i < 64; i++)
        if (std::string n0, k0; std::find(t.mids.begin(), t.mids.end(), material(c, i)) != t.mids.end() &&
                                !(outlineOnly(material(c, i)) && !colorSource(material(c, i), n0, k0)))  // A true outline's own triangles are a placeholder
          seen.push_back({narrow(mesh->GetName()), i});
    }
    std::set<std::string> seen_keys;
    for (const auto& [m, i] : seen) seen_keys.insert(m + "#" + std::to_string(i));
    auto& counted = g_drawn_seen[key];
    const bool fresh = std::any_of(seen_keys.begin(), seen_keys.end(), [&](const std::string& s) { return !counted.count(s); });
    std::error_code ec;
    const std::filesystem::path file = meshFile(t.chr, kMeshUv);
    const bool have_file = std::filesystem::exists(file, ec);  // Looked for again after a while (it may be added later)
    auto had = g_drawn.find(key);
    const bool have = had != g_drawn.end() && had->second.map == mp->second.get();  // This map's parents, and maybe its counts
    if (have && !(have_file && (fresh || !drawnOf(t)))) return;  // Done. Only redo it for a new mesh wearing it, or once the UV file shows up
    if (have_file) counted.insert(seen_keys.begin(), seen_keys.end());
    const std::filesystem::path slots_file = g_dir / "cache" / t.chr / ("uvslots_" + t.kind + ".txt");
    std::set<std::string> slots;
    {
      std::ifstream f(slots_file);
      std::string line;
      while (std::getline(f, line)) if (!line.empty()) slots.insert(line);
    }
    g_drawn_job_key = key;
    g_drawn_job_map = mp->second.get();
    g_drawn_job_slots = slots_file;
    std::vector<std::filesystem::path> pngs;  // How many of the part's color slot textures differ. Worked out once, then kept in a file
    {
      const std::filesystem::path colors = g_dir / "cache" / t.chr / ("colors_" + kindOf(t) + ".txt"), kept = g_dir / "cache" / t.chr / ("variety_" + kindOf(t) + ".txt");
      std::error_code e1, e2;
      const auto tc = std::filesystem::last_write_time(colors, e1), tk = std::filesystem::last_write_time(kept, e2);
      if (e2 || e1 || tk < tc) {
        std::ifstream f(colors);
        std::string pre;
        while (std::getline(f, pre))
          if (!pre.empty()) { pngs.push_back(g_dir / "cache" / t.chr / (pre + "_BaseMap.png")); pngs.push_back(g_dir / "cache" / t.chr / (pre + "_SssMap.png")); }
      }
      g_drawn_job_variety = kept;
    }
    g_drawn_job_only.clear();
    std::vector<std::string> hidden = hiddenPrefixes(t, &g_drawn_job_only);
    std::set<std::string> pairs;
    {
      std::ifstream f(meshFile(t.chr, kMeshSlots));
      std::string line;
      while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b == std::string::npos || line.compare(0, a, t.kind) != 0 || a != t.kind.size()) continue;
        pairs.insert(line.substr(a + 1, b - a - 1) + "#" + line.substr(b + 1));
      }
    }
    g_drawn_job_serial = g_mesh_files_serial;
    g_drawn_job = std::async(std::launch::async, countDrawn, file, std::move(slots), std::move(seen), mp->second, std::move(pngs), g_drawn_job_variety, std::move(hidden),
                             std::move(pairs));
  }
