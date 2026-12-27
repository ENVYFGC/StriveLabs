namespace {
  int moveSide(const std::string& code) {
    const auto local = combo_trials::charaCode(combo_trials::playerChara());
    const auto other = combo_trials::charaCode(combo_trials::opponentChara());
    const bool otherSlot = !g_my_chr.empty() && codeOf(g_my_chr) == code && g_my_chr + "/" + g_my_color != g_cap_slot;
    return fx_search::followSide(code, local, other, combo_trials::localSide(), otherSlot);
  }
}

void init(const std::filesystem::path& ue4ss_dir) {
  g_dir = ue4ss_dir / "StriveLabs_colors";
  tex_upload::setLog([](const std::string& s) { COMBO_LOG(s); });
  tex_upload::setQuiet(crash_log::quiet);
  {  // The test builds' folder, merged into the release one (saves, palettes and cache keep working). A file the
     // release zip put there already (the effect list, the layouts) is only dropped from the old folder if it's the
     // same; anything else stays there. The old folder goes once it's empty.
    std::error_code ec;
    const auto old = ue4ss_dir / "StriveLabs_recolor_test";
    if (std::filesystem::is_directory(old, ec)) {
      int moved = 0;
      const int left = mergeInto(old, g_dir, moved);
      if (moved || left) COMBO_LOG("color editor: StriveLabs_recolor_test merged into StriveLabs_colors (" + std::to_string(moved) + " moved" +
                                   (left ? ", " + std::to_string(left) + " left in the old folder: different from or in use)" : ")"));
    }
  }
  {  // Parts of their own found before (Sol's DI wing), so the menus know them from the start
    std::error_code ec;
    std::filesystem::directory_iterator it(g_dir / "cache", ec), end;
    for (; !ec && it != end; it.increment(ec)) {  // No throwing. A folder that can't be read is skipped
      const auto& d = *it;
      std::ifstream f(d.path() / "extra_parts.txt");
      const std::string chr = d.path().filename().string();
      std::string line;
      while (std::getline(f, line)) {
        const size_t tab = line.find('\t');
        if (tab == std::string::npos || tab == 0 || tab + 1 >= line.size()) continue;
        const std::string nm = line.substr(0, tab), kind = line.substr(tab + 1);
        std::string key = chr + "/" + nm;
        for (auto& ch : key) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        if (kind.size() > 24 || !std::all_of(kind.begin(), kind.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; })) continue;
        g_extra_mi[key] = kind;
        g_extra_read[chr + "/" + kind] = std::wstring(nm.begin(), nm.end());
      }
    }
  }
  try {  // ULocalPlayer::GetViewPoint (the same opening bytes as in other UE4 4.2x games)
    const uint64_t at = sigscan::get().scan(PAT_GET_VIEW_POINT);
    static PLH::x64Detour* detour = nullptr;
    detour = new PLH::x64Detour(at, reinterpret_cast<uint64_t>(&viewPointHook), reinterpret_cast<uint64_t*>(&g_get_view_point));
    g_view_hooked = detour->hook() && g_get_view_point;
  } catch (...) {}
  COMBO_LOG(g_view_hooked ? "free camera: view hook in" : "free camera: view hook not found, using the level's camera actor");
  g_psc_class = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.ParticleSystemComponent"));  // Found once, here
}
// The effect creation hook, registered once from the game thread in the first fight. Registering installs
// UE4SS's detour, and doing that at UE4SS's start, on its thread, while the game was loading at full speed
// crashed once inside UE4SS (Nov 1, bad_function_call in its dispatch). A fight's pool scan finds the rest.
void hookEffects() {
  static bool done = false;
  if (done) return;
  done = true;
  if (!g_psc_class) g_psc_class = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.ParticleSystemComponent"));
  g_mid_class = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.MaterialInstanceDynamic"));
  try {  // New effect components as they're made. Any thread, so they're only noted here
    Hook::RegisterStaticConstructObjectPostCallback([](const FStaticConstructObjectParameters& params, UObject* obj) -> UObject* {
      // Only ones in the game's effect pool (they last the fight). Checked now, while the outer surely exists.
      UClass* psc_class = g_psc_class;
      if (obj && psc_class && obj->GetClassPrivate() == psc_class && params.Outer && params.Outer->GetClassPrivate() &&
          params.Outer->GetClassPrivate()->GetName().find(STR("PSCManager")) != StringType::npos &&
          params.Outer->GetName().rfind(STR("Default__"), 0) != 0) {  // Not the pool's template, since that would change every later one
        const Kept k = keep(obj);
        shot_tools::noteEffect(obj);
        std::lock_guard<std::mutex> lk(g_smear_new_m);
        if (g_smear_new.size() < 4096) g_smear_new.push_back(k);
      }
      UClass* mid_class = g_mid_class;
      if (obj && mid_class && obj->GetClassPrivate() && obj->GetClassPrivate()->IsChildOf(mid_class)) {
        const Kept k = keep(obj);
        std::lock_guard<std::mutex> lk(g_mid_new_m);
        if (g_mid_new.size() < 8192) g_mid_new.push_back(k);
        else g_mid_stale = true;
        std::lock_guard<std::mutex> lp(g_pool_new_m);
        if (g_pool_new.size() < 8192) g_pool_new.push_back(k);
        else g_pool_stale = true;
      }
      return obj;
    });
    g_mid_hooked = g_mid_class.load() != nullptr;
    if (!g_mid_hooked) COMBO_LOG("color editor: dynamic material class not found, so the game's materials are looked through every 5 s");
    COMBO_LOG("color editor: effect creation hook in");
  } catch (...) {}
}

static bool anySavedRecolor() {
  std::error_code ec;
  for (std::filesystem::directory_iterator chr(mod_projects::colors(g_dir), std::filesystem::directory_options::skip_permission_denied, ec), end; !ec && chr != end; chr.increment(ec)) {
    std::error_code e2;
    const std::wstring folder = chr->path().filename().wstring();
    if (folder.empty() || folder[0] == L'.' || !chr->is_directory(e2)) continue;
    for (std::filesystem::directory_iterator f(chr->path(), std::filesystem::directory_options::skip_permission_denied, e2), fend; !e2 && f != fend; f.increment(e2)) {
      const std::wstring n = f->path().filename().wstring();
      if (n.size() >= 8 && n.compare(0, 5, L"Color") == 0 && iswdigit(n[5]) && iswdigit(n[6]) && n[7] == L'_') return true;
    }
  }
  return false;
}
static void setLook(bool p) {
  Target* part = shownPart();
  if (!g_open || !part || (p && !part->powered) || p == (g_powered_look && part->powered)) return;
  if (p && !g_edits_loaded.count(partKey(*part))) {
    g_status = "Wait until this part is ready, then show its other look.";
    g_view_dirty = true;
    return;
  }
  if (p) {
    std::lock_guard<std::mutex> lk(g_tex_pick_m);
    if (!g_tex_pick.empty()) {
      g_status = "Wait until the textures are imported, then show its other look.";
      g_view_dirty = true;
      return;
    }
  }
  Target* t = target();
  finishStrokes();
  if (auto pp = g_paint.find(keyOf(*t)); pp != g_paint.end()) pp->second.base[0] = pp->second.base[1] = pp->second.comp[0] = pp->second.comp[1] = paint::Image{};
  stopFocus(t);
  g_picked = -1;
  g_pick_quiet = false;
  g_pick_choices.clear();
  if (g_mapping) g_map_tried.erase(g_mapping->key);
  stopMapping(t);
  unroot(g_hl);
  unroot(g_hl_off);
  g_selected.clear(); g_selected_rows.clear();
  g_blinks_left = 0;
  g_tag_found = false;
  g_powered_look = p;
  t = target();
  show(*t, edited(*t));
  g_dirty = true;
  g_last_change = Clock::now() - std::chrono::seconds(1);
  g_view_dirty = true;
  COMBO_LOG("color editor: " + partKey(*t) + (p ? ": editing its powered-up look, its textures put on BaseMap / SssMap while the editor shows it"
                                                 : ": back to its normal look, BaseMap / SssMap wear the normal look again"));
}
#include "color_compare.inc"
static bool g_project_refresh=false;
static void updateBody(bool round_started);
// Validate the entire selection before changing anything. A palette override
// and the palette itself are separate controls, just as in the single picker.
static bool editSwatches(const Target& t, const Req& q) {
  if (!q.swatches || q.swatches->empty()) return false;
  auto stale = [] { g_status = "Effect list changed. Select the colors again."; };
  if (q.text != slotOf(t) || q.rgb != g_cap_gen || q.text != g_cap_slot) { stale(); return false; }
  const auto& keys = *q.swatches;
  std::set<std::string> live;
  if (keys.begin()->first.empty()) {
    for (const auto& c : g_cap) if (c.module.alive()) live.insert(c.path + "\t" + std::to_string(c.index));
    for (const auto& m : g_matc) if (m.mic.alive()) live.insert(m.path + "\t@" + m.param);
  }
  auto tone = [&](const std::string& label, const std::string& key) {
    return q.tones ? q.tones->at({label, key}) : fx_search::readRGB(q.f);
  };
  auto saved = g_cap_saved;
  std::map<std::string, std::vector<std::string>> palette;
  for (const auto& [label, key] : keys) {
    if (label.empty()) {
      if (!live.count(key)) { stale(); return false; }
      saved[key] = tone(label, key);
      continue;
    }
    if (q.text != g_fx_for) { stale(); return false; }
    const auto& list = fxList();
    auto it = std::find_if(list.begin(), list.end(), [&](const FxColor& f) { return f.label == label; });
    if (it == list.end() || (!key.empty() && !it->per.count(key) &&
        std::none_of(it->copies.begin(), it->copies.end(), [&](const FxCopy& c) { return !c.named && c.k.alive() && c.effect == key; }))) {
      stale(); return false;
    }
    palette[label].push_back(key);
  }
  // One undo snapshot per opening of the group picker, including long drags.
  const bool first = g_snap_kind != kSwatches || g_snap_index != q.region || g_snap_key != keyOf(t);
  if (first) pushUndo(t, kSwatches, q.region);
  if (!palette.empty()) {
    if (first) takeAllByName("");
    for (auto& f : fxList()) {
      auto edits = palette.find(f.label);
      if (edits == palette.end()) continue;
      for (const auto& effect : edits->second) {
        const auto rgb = tone(f.label, effect);
        if (effect.empty()) {
          std::memcpy(f.rgb, rgb.data(), sizeof(f.rgb));
          f.edited = true;
          g_fx_saved[g_fx_for][f.label] = rgb;
        } else {
          f.per[effect] = rgb;
          g_fx_saved[g_fx_for][f.label + "@" + effect] = rgb;
        }
      }
      fxApply(f);
    }
    markEffectPalette(g_fx_for);
  }
  capSync(saved);
  g_status = "Changed " + std::to_string(keys.size()) + (keys.size() == 1 ? " swatch." : " swatches together.");
  return true;
}
#include "color_links.inc"
void update(bool round_started) {
  try {
    endEmitterSample();
    checkComparison();
    updateBody(round_started);
    if (spotActive()) tickSpot();
    else if (!g_spike.active()) {
      drawComparison();
      if (!comparison.want.source) beginEmitterSample();
    }
  }
  catch (...) {
    stopSpike();
    stopComparison();
    if (spotActive()) probeEnd("Effect scan interrupted.");
    static int said = 0; if (said++ < 3) COMBO_LOG("color editor: an error in the update was caught"); }
}
static void pruneTwins() {
  int gone = 0;
  for (size_t i = g_twins.size(); i-- > 0;) {
    if (g_twins[i].alive()) continue;
    UObject* m = g_twins[i].obj;
    g_vec_owner.erase(m);
    g_vec_outside.erase(m);
    for (auto it = g_vec_orig.begin(); it != g_vec_orig.end();) it = it->first.first == m ? g_vec_orig.erase(it) : std::next(it);
    for (auto it = g_pic_live.begin(); it != g_pic_live.end();) it = it->first.first == m ? g_pic_live.erase(it) : std::next(it);
    for (VecGroup& g : g_vecs)
      for (size_t k = g.mids.size(); k-- > 0;) {
        if (g.mids[k] != m) continue;
        g.mids.erase(g.mids.begin() + static_cast<std::ptrdiff_t>(k));
        if (k < g.params.size()) g.params.erase(g.params.begin() + static_cast<std::ptrdiff_t>(k));
      }
    g_twins.erase(g_twins.begin() + static_cast<std::ptrdiff_t>(i));
    gone++;
  }
  if (gone) {
    const bool emptied = std::any_of(g_vecs.begin(), g_vecs.end(), [](const VecGroup& g) { return g.mids.empty(); });
    COMBO_LOG("color editor: " + std::to_string(gone) + " material copies of a summon or effect are gone and left the material color rows (" + std::to_string(g_twins.size()) + " left)" +
              (emptied ? ", a row lost every material so the rows are built again" : ""));
    if (emptied) {
      g_vecs.clear();
      g_vecs_for.clear();
    }
    g_menu_rows.clear();
    g_twin_pool_at = Clock::time_point{};
    g_view_dirty = true;
  }
}
static void prunePoolCopies() {
  bool pruned = false;
  for (Target& t : g_targets) {
    if (t.copies.empty() || t.items.size() != t.mids.size() + t.comps.size() || t.orig.size() != t.mids.size() || t.own_mids > t.mids.size()) continue;
    const bool with_p = t.orig_p.size() == t.mids.size();
    for (size_t i = t.mids.size(); i-- > t.own_mids;) {
      if (!t.copies.count(t.mids[i])) continue;
      const uint8_t* it = t.items[i];
      if (!it || (*reinterpret_cast<UObject* const*>(it) == t.mids[i] && !(*reinterpret_cast<const int32_t*>(it + 8) & ((1 << 28) | (1 << 29))))) continue;
      t.copies.erase(t.mids[i]);
      t.mids.erase(t.mids.begin() + static_cast<std::ptrdiff_t>(i));
      t.items.erase(t.items.begin() + static_cast<std::ptrdiff_t>(i));
      t.orig.erase(t.orig.begin() + static_cast<std::ptrdiff_t>(i));
      if (with_p) t.orig_p.erase(t.orig_p.begin() + static_cast<std::ptrdiff_t>(i));
      pruned = true;
    }
  }
  if (pruned) {
    g_smear_stale = true;
    g_targets_gen++;
  }
}
static void updateBody(bool round_started) {
  tex_upload::setActive(true);
  if (g_mid_hooked && !g_targets.empty() && asw_engine::get() == g_fight) prunePoolCopies();
  if (!g_targets.empty()) pruneFxMids();
  if (!g_twins.empty()) pruneTwins();
  if (g_outside.exchange(false) && g_open) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kToggle, -1, 0}); }
  hookEffects();  // Once, in the first fight. Each fight's own pool scan finds what was made before it
  Timed timed{g_time.update};
  Laps laps;
  struct ExportLast { Laps& l; ~ExportLast() { l.mark("before export"); try { exportTick(); } catch (...) { COMBO_LOG("color editor: export step failed"); } l.mark("export"); } } export_last{laps};  // An export carries on, editor open or not. Last, so the editor's own encodes take the free slot first
  timingTick();

  // Another fight (or none). The materials found belong to the old one and may be gone, so they're dropped
  // without being touched. Ours are let go, and edits go on the new ones. A new fight can sit where the old
  // one was, so a gap in the updates (a loading screen, the pause menu) counts as one too.
  static Clock::time_point last_update = Clock::now();
  bool gap = Clock::now() - last_update > std::chrono::seconds(2);
  last_update = Clock::now();
  if (gap && !g_targets.empty()) gap = fighters() != g_pawns;  // A pause holds the updates too. Same fighters means nothing to do
  const bool projectRefresh=g_project_refresh; g_project_refresh=false;
  if (!g_targets.empty() && (projectRefresh || gap || asw_engine::get() != g_fight)) {
    stopSpike();
    // Materials still on stage get the game's own textures back first, so ours can go and the next
    // discover() reads true originals. Only ones found on stage now are touched.
    if (asw_engine::get() == g_fight) {
      std::set<UObject*> on_stage;
      const std::vector<UObject*> comps_now = fighterParts();
      const bool preview_here = g_preview.pawn && std::all_of(g_preview.dressed.begin(), g_preview.dressed.end(), [&](const Dressed& d) {
        return std::find(comps_now.begin(), comps_now.end(), d.comp) != comps_now.end();
      });
      stopPreview(preview_here);
      for (UObject* comp : comps_now)
        for (int i = 0, n = numMaterials(comp); i < n; i++) on_stage.insert(material(comp, i));
      std::set<UObject*> ours;  // only a texture we put there is taken off (a new material at an old address has its own)
      for (const auto& [k, sh] : g_shown) { ours.insert(sh.base); ours.insert(sh.sss); }
      for (const Shown& sh : g_scan_tex) ours.insert(sh.base);
      ours.insert(g_hl.base); ours.insert(g_hl.sss);
      ours.insert(g_hl_off.base); ours.insert(g_hl_off.sss);
      ours.erase(nullptr);
      for (Target& t : g_targets) {
        const bool pw = t.powered && t.orig_p.size() == t.mids.size();
        bool p_off = false;
        for (size_t i = 0; i < t.mids.size(); i++) {
          if (!on_stage.count(t.mids[i])) continue;
          if (pw)
            for (int m = 0; m < 2; m++) {
              UObject* own = m ? t.orig_p[i].second : t.orig_p[i].first;
              if (own && ours.count(getTexture(t.mids[i], kSkinParamsW[m]))) { setTexture(t.mids[i], kSkinParamsW[m], own); p_off = true; }
            }
          if (!t.orig[i].first) {  // An outline has only its shadow texture
            UObject* cur = getTexture(t.mids[i], STR("SssMap"));
            if (ours.count(cur) || (pw && cur && cur == t.orig_p[i].second && cur != t.orig[i].second)) setTexture(t.mids[i], STR("SssMap"), t.orig[i].second);
            continue;
          }
          UObject* cur = getTexture(t.mids[i], STR("BaseMap"));
          if (ours.count(cur) || (pw && cur && cur == t.orig_p[i].first && cur != t.orig[i].first)) {
            setTexture(t.mids[i], STR("BaseMap"), t.orig[i].first);
            setTexture(t.mids[i], STR("SssMap"), t.orig[i].second);
          }
        }
        if (p_off) COMBO_LOG("color editor: " + partKey(t) + "'s powered-up textures taken off (the fight ended, GIO_Skin_Base / GIO_Skin_Sss back to the game's)");
      }
      decalOriginals(on_stage);
    }
    stopPreview(false);  // Already put back above, when its meshes were still on stage
    capStage();
    fxRestore();
    if (asw_engine::get() == g_fight) undressSmears();
    g_smeared.clear();
    g_matdressed.clear();
    g_direct.clear();
    g_worn_failed.clear();
    g_smear_pool.clear();
    g_smear_live.clear();
    g_named.clear();
    g_tpl_mats.clear();
    g_tpl_direct.clear();
    effCopiesForget();
    { std::lock_guard<std::mutex> lk(g_smear_new_m); g_smear_new.clear(); }
    g_smear_scanned = false;
    g_vec_orig.clear();
    g_menu_rows.clear();
    g_vec_owner.clear();
    g_twins.clear();
    g_twin_pool.clear();
    g_twin_pool_at = Clock::time_point{};
    g_vec_outside.clear();
    g_vec_base.clear();
    picForget();
    decalForget();
    for (auto it = g_paint.begin(); it != g_paint.end();) {  // Parts with nothing unsaved are read again when painted or shown
      finishStroke(it->second, fromKey(it->first));
      it = g_unsaved.count(it->first) ? std::next(it) : g_paint.erase(it);
    }
    g_watch.clear();
    g_swaps.clear();
    g_swap_seen.clear();
    g_swap_primed.clear();
    g_auto_done = false;
    g_auto_queue.clear();
    g_auto_paused.clear();
    refreshDrop();
    g_targets.clear();
    g_targets_gen++;
    g_powered_look = false;
    for (auto& [k, s] : g_shown) unroot(s);
    g_shown.clear();
    unroot(g_hl);
    unroot(g_hl_off);
    g_selected.clear(); g_selected_rows.clear();
    g_cam.ready = false;
    g_cam_pc = g_cam_actor = g_cam_orig = nullptr;  // the old fight's
    g_view_on = false;
    scanOff(nullptr, false);  // Let go, not taken off, since the materials may be gone
    dropMapping();
    g_focus = Focus::Idle;
    g_look = 0;
    g_tag_found = false;
    g_keep_dist = 0.0f;
    g_bones_for.clear();
    g_fighter_h_for.clear();
    g_worn_key.clear();  // made again for the new fight's color (it may differ)
    g_worn.reset();      // Its images take a few hundred MB at 4K
    g_dirty = false;
    g_view_dirty = true;
    if (!asw_engine::get()) { if (g_view_dirty) { publish(); g_view_dirty = false; } return; }
    discover();
  }

  std::vector<Req> reqs;
  { std::lock_guard<std::mutex> lock(g_m); reqs.swap(g_reqs); }
  if (!reqs.empty()) g_smear_stale = true;
  laps.mark("start");
  for (const Req& q : reqs) {
    struct SlowReq { int kind; Clock::time_point t0 = Clock::now(); ~SlowReq() {
      const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
      if (ms >= 100) COMBO_LOG("color editor: request " + std::to_string(kind) + " took " + std::to_string(ms) + " ms"); } } slow_req{q.kind};
    Target* t = target();
    Target* const part = shownPart();
    logRequest(q, t);
    if (q.project != -1) {
      const bool target_ok = q.kind == kSave || (t && part && !q.shown_slot.empty() && q.shown_slot == slotOf(*t) &&
                             q.shown_slot == slotOf(*part) && (q.kind != kReset || q.shown_part == keyOf(*t)));
      const bool saves_first = q.kind == kSave || q.kind == kPaletteLoad || q.kind == kCopySlot || q.kind == kResetColor || q.kind == kImportRecolor;
      if (q.project != mod_projects::current.load() || !target_ok || (saves_first && q.save_slots != dirtyColorSlots())) {
        if (q.kind == kSave) g_confirm_close = false;
        g_status = "The selection changed. Review the current color and try again.";
        g_view_dirty = true;
        continue;
      }
    }
    const bool ready = t && g_worn && g_worn_key == keyOf(*t);
    if (q.kind==kDeadSpike) {
      stopComparison();
      spikeRequest(t,q);
      continue;
    }
    if (g_spike.active() && q.kind!=kToggle && q.kind!=kFollow && q.kind!=kFollowSel && q.kind!=kLists &&
        q.kind!=kCamera && q.kind!=kSelect && q.kind!=kGroupSame && q.kind!=kBlackout && q.kind!=kHide &&
        q.kind!=kOnScreen) stopSpike();
    std::vector<Edit>* ed = ready ? &g_edits[keyOf(*t)] : nullptr;
    const int R = ready ? static_cast<int>(g_worn->lit.size()) : 0;
    if (ed && static_cast<int>(ed->size()) < R) ed->resize(R);
    // Leaving this target (another fighter, or the body / weapon). Nothing of ours stays on it.
    auto leave = [&](int to) {
      if (g_export && g_export->mode == 3 && to >= 0 && to < static_cast<int>(g_targets.size()))  // (the editor makes the part it shows: an older background result for it is dropped)
        for (auto& [k, pngs] : g_export->made) if (k == keyOf(g_targets[static_cast<size_t>(to)])) pngs.reset();
      finishStrokes();
      if (t) { auto pp = g_paint.find(keyOf(*t)); if (pp != g_paint.end()) { pp->second.base[0] = pp->second.base[1] = pp->second.comp[0] = pp->second.comp[1] = paint::Image{}; } }
      stopFocus(t);
      g_picked = -1;
      g_pick_quiet = false;
      g_pick_choices.clear();
      if (g_mapping) g_map_tried.erase(g_mapping->key);  // Cut off, so it's mapped again when this target is back
      stopMapping(t);
      unroot(g_hl);
      unroot(g_hl_off);
      g_selected.clear(); g_selected_rows.clear();
      g_blinks_left = 0;
      g_tag_found = false;
      if (t) show(*t, edited(*t));  // stop a blink half way
      if (g_powered_look) {
        g_powered_look = false;
        if (Target* n = target()) {
          show(*n, edited(*n));
          COMBO_LOG("color editor: " + partKey(*n) + ": back to its normal look, BaseMap / SssMap wear the normal look again");
        }
      }
      g_target = to;
    };
    if (g_export && g_export->mode == 3 && (q.kind == kReread || q.kind == kRemap || q.kind == kImportTex || q.kind == kCopySlot ||
                                             q.kind == kPaletteLoad || q.kind == kImportRecolor || q.kind == kExport || q.kind == kResetColor ||
                                             q.kind == kPaletteSave || q.kind == kPaletteEdit || q.kind == kExportRecolor)) {  // If the other parts are being made again, that's dropped and this goes first
      std::set<std::string> slots;
      for (const auto& [key, pngs] : g_export->made) { const Target o = fromKey(key); slots.insert(o.chr + "/" + o.color); }
      for (const std::string& k : g_export->keys) { const Target o = fromKey(k); slots.insert(o.chr + "/" + o.color); }
      if (g_export->job.valid()) g_bool_orphans.push_back(std::move(g_export->job));
      g_export.reset();
      for (const std::string& sl : slots) g_refresh_wait.insert(sl);
    }
    const bool look_on = g_export && g_export->mode == 2;  // A palette's look is being put on, and its result writes the slot's paint
    const bool edit = q.kind == kResetEffects || q.kind == kLinks || q.kind == kSwatches || q.kind == kPairs || q.kind == kLit || q.kind == kShadow || q.kind == kReset || q.kind == kRelink || q.kind == kVec || q.kind == kVecReset || q.kind == kPicFile ||
                      q.kind == kPaintBegin || q.kind == kPaintTo || q.kind == kPaintEnd || q.kind == kPaintFill || q.kind == kPaintClear ||
                      q.kind == kPaintShape || q.kind == kUndo || q.kind == kRedo || q.kind == kSave || q.kind == kDiscardClose ||
                      q.kind == kFx || q.kind == kFxReset || q.kind == kFxOne || q.kind == kFxOneReset || q.kind == kCap || q.kind == kCapReset || q.kind == kMat || q.kind == kMatReset ||
                      q.kind == kRecovery;
    if (g_export && ((look_on && edit) || q.kind == kReread || q.kind == kRemap || q.kind == kImportTex || q.kind == kCopySlot || q.kind == kPaletteLoad ||
                     q.kind == kImportRecolor || q.kind == kExport || q.kind == kResetColor || q.kind == kPaletteSave || q.kind == kPaletteEdit ||
                     q.kind == kExportRecolor || q.kind == kRegionMove || q.kind == kRegionReset)) {  // They change what the export reads, and an exported recolor's look is made by the same workers
      g_status = g_export->mode == 0 ? "Exporting, wait a moment." : "Working on the palette's look, wait a moment.";
      g_view_dirty = true;
      continue;
    }
    if (q.kind == kNext) {  // The other fighter gets its own setup (Switch can't be pressed during one: its window is up)
      g_setup_home.clear();
      g_setup_off = false;
    }
    if ((q.kind == kPart && q.rgb != 1) || q.kind == kRemap || q.kind == kLit || q.kind == kShadow || q.kind == kPairs ||
        q.kind == kPaintBegin || q.kind == kPaintFill || q.kind == kPaintShape || q.kind == kPickAt || (q.kind == kSelect && !q.regions.empty()) ||
        q.kind == kReset || q.kind == kResetEffects || q.kind == kRelink || q.kind == kUndo || q.kind == kRedo || q.kind == kReread || q.kind == kImportTex || q.kind == kCopySlot ||
        q.kind == kPaletteLoad || q.kind == kImportRecolor || q.kind == kResetColor || q.kind == kVec || q.kind == kVecReset || q.kind == kPicFile || q.kind == kFx ||
        q.kind == kFxReset || q.kind == kFxOne || q.kind == kFxOneReset || q.kind == kCap || q.kind == kCapReset || q.kind == kMat ||
        q.kind == kLinks || q.kind == kSwatches || q.kind == kMatReset || q.kind == kCamera || q.kind == kLook || q.kind == kRegionMove || q.kind == kRegionReset) {
      g_setup_off = true;
      g_setup_home.clear();
    }
    if (spotActive() && (edit || q.kind == kNext || q.kind == kToggle || q.kind == kHide || q.kind == kPickAt ||
        q.kind == kPart || q.kind == kCamera || q.kind == kRemap || q.kind == kReread || q.kind == kCapClear ||
        q.kind == kListEffects || q.kind == kCapture || q.kind == kOnScreen))
      probeEnd("Effect scan cancelled.");
    switch (q.kind) {
      case kToggle:
        if (g_open && (!g_unsaved.empty() || !g_unsaved_slots.empty() || g_cap_unsaved || !g_cap_restore.empty())) { g_confirm_close = true; break; }  // Asks Save / Discard / Cancel
        g_open = !g_open;
        if (!g_open) g_probe_wanted = false;
        if (!g_open && g_probe.on) { COMBO_LOG("color editor: what draws this: the editor closed during it, every slot put back"); probeEnd(std::string()); }
        g_confirm_close = false;
        g_setup_off = false;
        if (g_open) g_setup_seen.clear();  // (a part cut off last time gets its visit again)
        if (!g_open && !g_setup_home.empty()) {  // Closed mid-way through the first-time setup: the part it started on is shown again
          const int home = targetIndex(g_setup_home);
          if (home >= 0 && home != g_target && t && g_targets[static_cast<size_t>(home)].pawn == t->pawn) { leave(home); t = target(); }
        }
        if (!g_open) refreshDrop();  // Closed, so the saved recolors' queue makes what's left
        {
        const bool closed_powered = !g_open && g_powered_look;
        Target* const closed_part = shownPart();
        const std::string closed_key = t ? keyOf(*t) : std::string();
        const bool closed_pending = g_tex_job.valid() || g_dirty;
        if (g_open) autoStop();
        else if (!g_auto_paused.empty()) {  // Closed, so the leftover saved recolors go on now
          g_auto_was = shownPart() ? partKey(*shownPart()) : std::string();
          g_auto_queue.swap(g_auto_paused);
          g_auto_paused.clear();
          autoNext();
        }
        if (g_open && g_targets.empty()) discover();
        else if (g_open) g_find_due = true;  // (searched again below if the last search is 5 s old or more)

        if (!g_open) {  // Closed. No selection, no flashing, and the fighter's own look comes back
          g_setup_home.clear();  // (the first-time setup goes on when it's opened again, from the part shown then)
          g_setup_busy = false;
          { std::lock_guard<std::mutex> lk(g_tex_pick_m); g_tex_pick.clear(); g_tex_added = 0; }  // (textures picked and not in yet are dropped)
          g_tex_home.clear();
          g_tex_front.clear();
          g_tex_all = g_tex_done = 0;
          finishStrokes();
          hideShowAll(true);  // Effects hidden to find one are shown again
          g_on_screen.clear();
          for (auto& [k, pp] : g_paint) pp.base[0] = pp.base[1] = pp.comp[0] = pp.comp[1] = paint::Image{};  // The view's full-size pictures
          g_cam.on = false;  // The game's camera comes back in the next camera update
          stopFocus(t);
          if (g_mapping) g_map_tried.erase(g_mapping->key);  // Cut off, so it's mapped again when the editor is next open
          stopMapping(t);
          g_selected.clear(); g_selected_rows.clear();
          g_blinks_left = 0;
          unroot(g_hl);
          unroot(g_hl_off);
          if (t) show(*t, edited(*t));
          g_blink_on = false;
          if (closed_powered) {
            if (g_auto_queue.empty()) g_powered_look = false;
            if (closed_part) {
              show(*closed_part, edited(*closed_part));
              COMBO_LOG("color editor: " + partKey(*closed_part) + ": the editor closed, BaseMap / SssMap wear the normal look again");
            }
            if (closed_pending && !closed_key.empty()) autoQueue(closed_key);
          }
        }
        }
        break;
      case kLook:
        setLook(q.rgb != 0);
        break;
      case kLit:
      case kShadow:
        if (ed && q.region >= 0 && q.region < R) {
          pushUndo(*t, q.kind, q.region);
          for (int r : withTwins(leadersOf(*t, R), {q.region})) {  // The row's twins too, so a gradient's steps move alike
            if (r >= static_cast<int>(ed->size())) continue;
            Edit& e = (*ed)[static_cast<size_t>(r)];
            if (q.kind == kLit) { e.has_lit = true; e.lit = shifted(wornLit(r), wornLit(q.region), q.rgb); e.derive = false; }
            else { e.has_shadow = true; e.shadow = shifted(wornShadow(r), wornShadow(q.region), q.rgb); }
          }
          g_dirty = true;
          g_last_change = Clock::now();
          markUnsaved(*t);
        }
        break;
      case kGroupSame:
        g_group_same = q.rgb != 0;
        break;
      case kSelect:
        g_selected = t ? withTwins(leadersOf(*t, R), q.regions) : std::vector<int>{};  // A row's twins show with it
        g_selected_rows.clear();
        for (int r : q.regions) if (r >= 0 && r < R) g_selected_rows.push_back(r);
        unroot(g_hl);  // The blackout frame stays, since it's the same for every selection
        if (t && !g_scan_on) show(*t, edited(*t));  // A mapping scan keeps its frames up
        g_blink_on = false;
        g_blink_at = Clock::now();
        g_tag_found = false;
        {
          const bool all = R > 0 && static_cast<int>(g_selected.size()) >= R;
          // Regions the mapping never saw can't be shown, so no flashing and no flight. They're still editable.
          const bool seen = t && findable(*t, selRows());
          g_blinks_left = g_selected.empty() || all || !seen ? 0 : 6;  // a few flashes show where it is (not for everything)
          stopFocus(t);
          const std::vector<int> lead = t ? leadersOf(*t, R) : std::vector<int>{};
          const auto row = [&](int r) { return r >= 0 && r < static_cast<int>(lead.size()) ? lead[static_cast<size_t>(r)] : r; };
          const bool quiet = q.regions.size() == 1 && std::any_of(g_pick_choices.begin(), g_pick_choices.end(), [&](int c) { return row(c) == row(q.regions[0]); });
          g_pick_quiet = false;  // Picked on screen or chosen from the pick's list, so the camera stays
          if (!quiet) g_pick_choices.clear();
          if (!g_selected.empty() && !all && seen) {
            if (g_follow_sel && !quiet) {  // fly there, at the distance the user has
              if (!g_cam.on) { g_cam.on = true; g_cam.ready = false; }
              g_focus = Focus::Aim;
            } else if (g_cam.on && g_cam.ready && !g_mapping) {  // No flight. Just find its pixel for the label from here
              g_look = 3;
              g_focus = Focus::Move;
            }
          }
        }
        break;
      case kReset:
        if (ed) {
          pushUndo(*t, kReset, q.region);
          if (q.region < 0 && t->look_p) ed->assign(ed->size(), Edit{});
          else if (q.region < 0) {
            ed->assign(ed->size(), Edit{});
            g_vec_saved[partKey(*t)].clear();
            restoreVecs(partKey(*t));
            if (g_vecs_for == partKey(*t))
              for (VecGroup& g : g_vecs) {
                g.edited = false;
                if (!g.mids.empty() && vecOrig(g.mids.front(), g.param)) std::memcpy(g.cur, vecOrig(g.mids.front(), g.param), sizeof(g.cur));
              }
          }
          else
            for (int r : withTwins(leadersOf(*t, R), {q.region}))
              if (r < static_cast<int>(ed->size())) (*ed)[static_cast<size_t>(r)] = Edit{};
          g_dirty = true;
          g_last_change = Clock::now() - std::chrono::seconds(1);
          if (q.region < 0 && !t->look_p) markUnsavedVecs(*t);
          else markUnsaved(*t);
        }
        break;
      case kRelink:
        if (ed) {
          pushUndo(*t, kRelink, q.region);
          for (int r : withTwins(leadersOf(*t, R), {q.region}))
            if (r >= 0 && r < static_cast<int>(ed->size())) {
              Edit& e = (*ed)[static_cast<size_t>(r)];
              e.has_shadow = false;
              e.derive = e.has_lit;
            }
          g_dirty = true;
          g_last_change = Clock::now() - std::chrono::seconds(1);
          markUnsaved(*t);
        }
        break;
      case kResetEffects: {
        effect_reset::Editor requested;
        requested.ready = ready && g_open && !g_confirm_close && g_offer_recovery.empty();
        requested.slot = q.text;
        requested.project = q.region;
        if (!t || !effect_reset::matches(requested, slotOf(*t), mod_projects::current.load(), g_fx_for, g_cap_slot)) {
          g_status = "The fighter or project changed. Open Reset effects again.";
        } else if (g_fx_unread.count(q.text) || g_cap_unread.count(q.text)) {
          g_status = "Could not read all the effects for this color. No reset made.";
        } else if (g_bake || !g_bake_queue.empty() || (g_export && g_export->mode != 3)) {
          g_status = "A bake or export is running. Try again when it finishes.";
        } else {
          finishStrokes();
          try {
            if (q.rgb == 2 && q.reset_matches) resetSlotEffects(*t, requested, false, q.reset_matches.get());
            else if (q.rgb <= 1 && !q.reset_matches) resetSlotEffects(*t, requested, q.rgb == 1);
            else g_status = "No matching edits selected. Nothing changed.";
          }
          catch (...) { g_status = "The effect change could not finish. Check the current color before saving."; }
        }
        g_view_dirty = true;
        break;
      }
      case kCapClear:
        g_cap.erase(std::remove_if(g_cap.begin(), g_cap.end(), [](const CapColor& c) { return !c.edited; }), g_cap.end());
        g_matc.erase(std::remove_if(g_matc.begin(), g_matc.end(), [](const MatColor& m) { return !m.edited; }), g_matc.end());
        g_cap_named.erase(std::remove_if(g_cap_named.begin(), g_cap_named.end(), [](const std::pair<std::string, std::string>& n) {
                            return std::none_of(g_cap.begin(), g_cap.end(), [&](const CapColor& c) { return c.effect == n.first; });
                          }),
                          g_cap_named.end());
        g_cap_tpls.clear();
        g_cap_names.clear();
        g_on_screen.clear();
        g_move_group = {};
        g_cap_gen++;
        g_status = "List cleared. Edits kept. Use Reset effects to remove edits.";
        break;
      case kNext:  // the other fighter's body
        {  // A texture import going on stops (what's in stays)
          std::lock_guard<std::mutex> lk(g_tex_pick_m);
          if (!g_tex_pick.empty()) { g_tex_pick.clear(); g_tex_added = 0; g_status = "Import stopped (the other fighter was picked)."; }
          g_tex_front.clear();
          g_tex_home.clear();
          g_tex_all = g_tex_done = 0;
        }
        if (t)
          for (size_t k = 1; k < g_targets.size(); k++) {
            const int i = static_cast<int>((g_target + k) % g_targets.size());
            if (g_targets[static_cast<size_t>(i)].pawn != t->pawn && g_targets[static_cast<size_t>(i)].kind == "MAIN") { leave(i); break; }
          }
        if (t && target() == t)  // No "MAIN" on the other fighter, so take their first part
          for (size_t i = 0; i < g_targets.size(); i++)
            if (g_targets[i].pawn != t->pawn && !g_targets[i].no_part) { leave(static_cast<int>(i)); break; }
        break;
      case kPart:  // another of this fighter's color materials (its target index, as published)
        if (q.rgb == 1 && (!g_open || g_setup_off)) break;  // The first-time setup's, queued before the editor closed or the user took over
        if (q.rgb == 0) {  // The user's own: a texture import going on stops (what's in stays)
          std::lock_guard<std::mutex> lk(g_tex_pick_m);
          if (!g_tex_pick.empty()) { g_tex_pick.clear(); g_tex_added = 0; g_status = "Import stopped (another part was picked)."; }
          g_tex_front.clear();
          g_tex_home.clear();
          g_tex_all = g_tex_done = 0;
        }
        if (t && q.region >= 0 && q.region < static_cast<int>(g_targets.size()) && q.region != g_target &&
            g_targets[static_cast<size_t>(q.region)].pawn == t->pawn && !g_targets[static_cast<size_t>(q.region)].no_part)
          leave(q.region);
        break;
      case kRemap:
        if (t) {
          g_map_force = mapKey(*t);
          if (!g_cam.on) { g_cam.on = true; g_cam.ready = false; }
        }
        break;
      case kFollow: g_follow = q.rgb != 0; g_dirty = true; g_last_change = Clock::now(); break;
      case kFollowSel: g_follow_sel = q.rgb != 0; break;
      case kSave:
        saveAllNow();
        g_status = g_save_failed ? "Some changes remain unsaved. A file may be locked, damaged or changed outside the editor." : "Saved for Training. Bakes unchanged.";
        if (g_confirm_close && !g_save_failed) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kToggle, -1, 0}); }
        g_confirm_close = false;  // A failed save keeps the editor open, and it asks again on the next close
        break;
      case kDiscardClose:
        discardAllNow();
        g_confirm_close = false;
        { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kToggle, -1, 0}); }
        break;
      case kCancelClose:
        g_confirm_close = false;
        break;
      case kPaintBegin:
      case kPaintTo:
      case kPaintEnd:
      case kPaintFill:
      case kPaintClear:
      case kPaintShape:
        if (ready && g_worn) paintRequest(*t, q);
        break;
      case kRegionMove:
      case kRegionReset:
        if (ready && g_worn) {
          finishStrokes();
          regionRequest(*t, q);
        }
        break;
      case kPickAt:
        if (!g_open || !t) break;
        if (!g_cam.on) { g_cam.on = true; g_cam.ready = false; }
        g_pick_wanted = true;
        g_pick_xy[0] = std::clamp(q.f[0], 0.0f, 1.0f);
        g_pick_xy[1] = std::clamp(q.f[1], 0.0f, 1.0f);
        g_status = "Picking...";
        break;
      case kProbeAt:
        if (q.region == 2) { if (spotActive()) probeEnd(q.rgb ? "Pinned effects from the selected spot." : "Effect scan closed."); break; }
        if (!g_open || !t) break;
        if (q.region == 1) { startSpot(*t); break; }
        if (g_probe.on) break;
        if (!g_cam.on) { g_status = "What draws this needs the free camera on. Turn it on, then click the spot again."; g_view_dirty = true; break; }
        if (g_preview.pawn && !g_preview.dressed.empty()) { g_status = "What draws this can't run while a hidden part is shown in place. Turn that off first."; g_view_dirty = true; break; }
        g_probe_wanted = true;
        {
          std::lock_guard<std::mutex> lk(g_probe_m);
          g_probe.xy[0] = std::clamp(q.f[0], 0.0f, 1.0f);
          g_probe.xy[1] = std::clamp(q.f[1], 0.0f, 1.0f);
        }
        g_status = "Looking at what draws that...";
        break;
      case kRecovery:
        if (!g_offer_recovery.empty()) {
          if (q.rgb) {
            stageRecovery(g_offer_recovery);
            g_status = "Unsaved changes restored.";
          } else {
            std::error_code ec;
            std::filesystem::remove_all(recoveryDir(g_offer_recovery), ec);
          }
          g_offer_recovery.clear();
        }
        break;
      case kUndo:
      case kRedo:
        finishStrokes();  // A stroke still open gets its own step before stepping back
        if (ready) {
          auto& from = (q.kind == kUndo ? g_undo : g_redo)[slotOf(*t)];
          auto& to_list = (q.kind == kUndo ? g_redo : g_undo)[slotOf(*t)];
          std::pair<std::vector<FixRef>, std::vector<FixRef>>* pick = nullptr;
          for (auto& [hk, h] : g_fix_hist) {
            if (hk.rfind(t->chr + "/", 0) != 0) continue;
            if (hk != mapKey(*t) && (hk.size() < 2 || hk.compare(hk.size() - 2, 2, "/P") != 0)) continue;
            const auto& lst = q.kind == kUndo ? h.first : h.second;
            if (lst.empty()) continue;
            if (!pick) { pick = &h; continue; }
            const auto& best = q.kind == kUndo ? pick->first : pick->second;
            if (lst.back().seq > best.back().seq) pick = &h;
          }
          std::pair<std::vector<FixRef>, std::vector<FixRef>> none;
          auto& fh = pick ? *pick : none;
          auto& rfrom = q.kind == kUndo ? fh.first : fh.second;
          auto& rto = q.kind == kUndo ? fh.second : fh.first;
          if (!rfrom.empty() && (from.empty() || rfrom.back().seq > from.back().seq)) {
            FixRef r = rfrom.back();
            rfrom.pop_back();
            if (regionStep(r.id, q.kind == kRedo)) { r.seq = ++g_undo_seq; rto.push_back(r); }
            else g_status = "That region change can't be stepped through any more.";
            break;
          }
          struct SeqPush {
            std::vector<Snap>& v;
            void push_back(Snap s) { s.seq = ++g_undo_seq; v.push_back(std::move(s)); }
          } to{to_list};
          if (!from.empty()) {
            const Snap s = from.back();
            from.pop_back();
            if (s.fix > 0) {
              if (regionStep(s.fix, q.kind == kRedo)) to.push_back(s);
              else g_status = "That region change can't be stepped through any more.";
              break;
            }
            if (s.paint > 0) {  // the part's canvas steps back (or forward) that many
              auto pp = g_paint.find(s.key);
              if (pp != g_paint.end() && pp->second.ready) {
                for (int i = 0; i < s.paint; i++) { if (q.kind == kUndo) pp->second.canvas.undo(); else pp->second.canvas.redo(); }
                if (s.with_ed) {  // An import's region colors go back (or forward) with its paint, as one step
                  Snap back = s;
                  back.ed = g_edits[s.key];
                  g_edits[s.key] = s.ed;
                  to.push_back(std::move(back));
                } else {
                  to.push_back(s);
                }
                pp->second.snap_stale = true;
                pp->second.gen++;  // The texture view's picture is made again
                g_unsaved.insert(s.key);
                g_recovery_due = true;
                g_recovery_change = Clock::now();
                if (s.key == keyOf(*t)) { g_dirty = true; g_last_change = Clock::now() - std::chrono::seconds(1); }
                else {
                  if (g_worn_key == s.key) g_worn_key.clear();
                  owePowered(s.key);
                }
              } else {
                to.push_back(s);
              }
              break;
            }
            Snap inverse = snapOf(fromKey(s.key));
            for (const auto& linked : s.linked) inverse.linked.push_back(snapOf(fromKey(linked.key)));
            to.push_back(std::move(inverse));
            for (const auto& linked : s.linked) {
              applySnap(*t, linked);
              refreshLinked(*t, linked.key);
            }
            applySnap(*t, s);
            if (!s.linked.empty()) refreshLinked(*t, s.key);
            g_status = q.kind == kUndo ? "Undid color change." : "Redid color change.";
            if (s.has_cap) checkEffectHistory(slotOf(*t));
            g_view_dirty = true;
          }
        }
        break;
      case kLists:
        if (t) {
          g_slots_cache = slotsOf(t->chr);
          listPreviousColor(*t);
          g_recolor_files_cache.clear();
          std::error_code ec;
          for (const auto& e : listDir(recolorDir())) {
            const std::string n = e.path().filename().string();
            if (e.path().extension() == ".stpl" && n.rfind(t->chr + "_Color", 0) == 0) g_recolor_files_cache.push_back(n);
          }
          std::sort(g_recolor_files_cache.rbegin(), g_recolor_files_cache.rend());  // Newest first
          listPalettes(t->chr);
          if (g_palette_author.empty()) { std::ifstream f(authorFile()); std::getline(f, g_palette_author); }
        }
        break;
      case kExportRecolor:
        g_look_note.clear();
        if (t) g_status = exportRecolorFile(*part) + g_look_note;
        g_look_note.clear();
        break;
      case kPaletteSave:
      case kPaletteEdit:
        g_look_note.clear();
        if (t) {
          std::string file, name, author, note;
          splitMeta(q.text, file, name, author, note);
          if (name.empty()) { g_status = "A palette needs a name."; break; }
          if (!author.empty()) {  // Remembered for the next one
            g_palette_author = oneLine(author);
            std::ofstream(authorFile(), std::ios::trunc) << g_palette_author << "\n";
          }
          const bool fresh = file.empty();
          if (!fresh && !paletteName(file)) { g_status = "Not a palette file."; break; }
          if (fresh) file = fileForName(t->chr, name);
          const std::filesystem::path path = paletteDir(t->chr) / file;
          std::string err;
          if (q.kind == kPaletteSave) {
            std::error_code pec;
            if (!fresh && std::filesystem::exists(path, pec)) {  // The palette it replaces is kept
              std::filesystem::create_directories(paletteDir(t->chr) / ".trash", pec);
              if (pec || !std::filesystem::copy_file(path, trashFile(t->chr, file), pec) || pec) {
                g_status = "Could not back up this palette. It was not overwritten.";
                break;
              }
            }
            err = writeRecolor(*part, path, paletteMeta(name, author, note));
            if (err.empty()) lookSaveStart(*part, path);  // The parts' finished look goes into it, on the workers
          } else {  // Only its name, author and note change. The colors stay
            std::ifstream in(path);
            std::vector<std::string> lines;
            std::string line;
            bool head = true, ok = static_cast<bool>(in);
            while (ok && std::getline(in, line)) {
              if (head && line.rfind("file\t", 0) == 0) {
                head = false;
                std::istringstream m(paletteMeta(name, author, note));
                for (std::string ml; std::getline(m, ml);) lines.push_back(ml);
              }
              if (head && (line.rfind("name\t", 0) == 0 || line.rfind("author\t", 0) == 0 || line.rfind("note\t", 0) == 0)) continue;
              lines.push_back(line);
            }
            if (!ok || lines.empty()) err = "Couldn't read " + file + ".";
            else {
              std::error_code ec;
              { std::ofstream out(withSuffix(path, ".new"), std::ios::trunc); for (const auto& l : lines) out << l << "\n"; out.flush(); ok = out.good(); }
              in.close();
              if (ok) std::filesystem::rename(withSuffix(path, ".new"), path, ec);
              if (!ok || ec) {
                std::error_code rec;
                std::filesystem::remove(withSuffix(path, ".new"), rec);
                err = "Couldn't write " + file + ".";
                COMBO_LOG("color editor: palette " + file + " couldn't be written" + (ec ? ": " + ec.message() : std::string()));
              }
            }
          }
          g_status = !err.empty() ? err : q.kind == kPaletteEdit ? "Palette " + oneLine(name) + " updated." : fresh ? "Saved palette " + oneLine(name) + "." : "Palette " + oneLine(name) + " overwritten.";
          if (err.empty()) g_status += g_look_note;
          g_look_note.clear();
          if (err.empty()) COMBO_LOG("color editor: palette " + file + (q.kind == kPaletteEdit ? " edited" : " saved"));
          listPalettes(t->chr);
        }
        break;
      case kPaletteLoad:
        if (t) {
          if (!paletteName(q.text)) { g_status = "Not a palette file."; break; }
          g_look_note.clear();
          if (q.rgb == 1) {
            if (q.text != previousColorFile(*t,mod_projects::current.load())) {
              g_status="The backup changed. Review it again."; listPreviousColor(*t); break;
            }
            g_status=importRecolorPath(*part, paletteDir(t->chr)/".trash"/q.text);
            if (g_status.starts_with("Imported ")) g_status="Restored " + slotLabel(t->color) + ". Bakes unchanged.";
          } else g_status = importRecolorPath(*part, paletteDir(t->chr) / q.text, true) + g_look_note;
          g_look_note.clear();
          COMBO_LOG("color editor: palette " + q.text + " loaded onto " + keyOf(*t) + ": " + g_status);
        }
        break;
      case kPaletteDelete:
        if (t) {
          if (!paletteName(q.text)) { g_status = "Not a palette file."; break; }
          std::error_code ec;
          const std::filesystem::path trash = paletteDir(t->chr) / ".trash";
          std::filesystem::create_directories(trash, ec);
          std::filesystem::rename(paletteDir(t->chr) / q.text, trashFile(t->chr, q.text), ec);  // Kept, not deleted
          g_status = ec ? "Couldn't delete " + q.text + "." : "Palette deleted.";
          listPalettes(t->chr);
        }
        break;
      case kImportRecolor:
        if (t && part) {
          g_look_note.clear();
          g_status = importRecolorFile(*part, q.text) + g_look_note;
          g_look_note.clear();
        }
        break;
      case kCopySlot:
        if (t) g_status = copyToSlotNow(*part, q.text);
        break;
      case kResetColor:
        if (t && part) {
          saveAllNow();
          if (g_save_failed) { g_status="Could not save your changes. No reset made."; break; }
          {
            std::lock_guard<std::mutex> lock(g_files_m);
            if (!replaceSavedColor(*part,{},g_status)) break;
          }
          dropLookWait(slotOf(*t));
          reloadSlot(t->chr,t->color);
          g_undo.erase(slotOf(*t));
          g_redo.erase(slotOf(*t));
          g_status = slotLabel(t->color) + " reset for Training. Restore previous color is in Save & share.";
          COMBO_LOG("color editor: " + t->chr + " " + t->color + " reset (whole color)");
        }
        break;
      case kReread:  // After a game patch changed the textures, read them from the game again next time
        if (t && !g_reading && !g_map_job.valid() && !g_worn_job.valid() && !g_tex_job.valid()) {
          // Every part of the character (body, DI, weapons...), not only the shown one. A part left out would keep
          // its recolor made on the old colors.
          std::set<std::string> kinds;
          for (const Target& o : g_targets)
            if (o.chr == t->chr) {
              kinds.insert(o.kind);
              if (o.powered) kinds.insert(o.kind + kPoweredTail);
            }
          kinds.insert(t->kind);
          if (std::any_of(g_unsaved.begin(), g_unsaved.end(), [&](const std::string& k) { return fromKey(k).chr == t->chr; })) {
            g_status = "Save or discard the changes first.";
            break;
          }
          std::error_code ec;
          for (const std::string& kind : kinds) {
            Target x = *t;
            x.look_p = poweredKind(kind);
            x.kind = x.look_p ? kind.substr(0, kind.size() - kPoweredTail.size()) : kind;
            const auto cdir = g_dir / "cache" / t->chr;  // The maps the saves were made on are kept, and moved onto the new one when read
            if (auto mp = g_maps.find(mapKey(x)); mp != g_maps.end()) archiveMap(cdir, kind, *mp->second);
            archiveMapFile(cdir, kind);
            forgetMap(x);
            std::filesystem::remove(g_dir / "cache" / t->chr / ("colors_" + kind + ".txt"), ec);
            std::filesystem::remove(g_dir / "cache" / t->chr / ("map_" + kind + ".bin"), ec);
          }
          for (const auto& e : listDir(g_dir / "cache" / t->chr))  // The decals' pixels too
            if (e.path().filename().string().rfind("decal_" + t->color + "_", 0) == 0) std::filesystem::remove(e.path(), ec);
          for (Target& o : g_targets) {  // The other parts get the game's own textures now. A saved recolor is rebuilt when the editor closes
            if (o.chr != t->chr || (keyOf(o) == keyOf(*t) && !o.powered)) continue;
            for (const std::string& k : dropLooks(o)) {
              const Target x = fromKey(k);
              if (std::filesystem::exists(editsFile(x), ec) || std::filesystem::exists(paintFile(x), ec))
                if (std::find(g_auto_paused.begin(), g_auto_paused.end(), k) == g_auto_paused.end()) g_auto_paused.push_back(k);
            }
          }
          g_smear_stale = true;  // Effect copies of the old textures are looked up again
          g_dirty = true;  // The shown part is put on again from what's saved, on the new colors
          g_last_change = Clock::now() - std::chrono::seconds(1);
          g_status = "Reading " + t->chr + "'s colors again...";
        }
        break;
      case kListEffects:
        if (t) g_fx_follow = false;
        if (t) {  // every effect of this character the game has loaded (its own folder), as a capture lists them
          std::vector<UObject*> all;
          allOf(STR("ParticleSystem"), all);
          const std::string own = "/Chara/" + codeOf(t->chr) + "/";
          takeAllByName("");
          {  // Every material instance of the character, and the shared ones its effects use, by folder
            std::set<UObject*> mics;
            std::vector<UObject*> found;
            allOf(STR("MaterialInstanceConstant"), found);
            for (UObject* m : found)
              if (m && keep(m).alive() && narrow(m->GetPathName()).find(own) != std::string::npos) mics.insert(m);
            for (UObject* ps : all)
              if (ps && keep(ps).alive() && narrow(ps->GetPathName()).find(own) != std::string::npos)
                for (const auto& [e, mic] : emitterMats(ps)) mics.insert(mic);
            size_t rows = 0;
            for (UObject* mic : mics) {
              std::string path = narrow(mic->GetPathName());
              std::string group = path.substr(0, path.rfind('/'));  // "/Game/Chara/SOL/Costume01/Material/Color01"
              const size_t at = group.find(own);
              group = "Materials: " + (at != std::string::npos ? group.substr(at + own.size()) : group.substr(group.find('/', 1) + 1));
              for (const std::string& param : matColorParams(mic)) {
                if (std::any_of(g_matc.begin(), g_matc.end(), [&](const MatColor& x) { return x.effect == group && x.mic.obj == mic && x.param == param; })) continue;
                MatColor mc;
                mc.effect = group;
                mc.label = narrow(mic->GetName()) + "  " + fxPicLabel(param);
                mc.path = path;
                mc.param = param;
                mc.mic = keep(mic);
                if (!effDefault(mic, param, mc.orig)) continue;
                const float mx = (std::max)({mc.orig[0], mc.orig[1], mc.orig[2], 1e-6f});
                for (int k = 0; k < 3; k++) mc.rgb[k] = (std::max)(mc.orig[k], 0.0f) / mx;
                auto sv = g_cap_saved.find(mc.path + "\t@" + param);
                if (sv != g_cap_saved.end()) { std::memcpy(mc.rgb, sv->second.data(), sizeof(mc.rgb)); mc.edited = true; }
                g_matc.push_back(mc);
                rows++;
              }
            }
            COMBO_LOG("color editor: listed " + std::to_string(rows) + " material colors in " + std::to_string(mics.size()) + " materials");
            g_view_dirty = true;
          }
          const size_t before = g_cap_tpls.size();
          for (UObject* ps : all)
            if (ps && keep(ps).alive() && narrow(ps->GetPathName()).find(own) != std::string::npos) capAdd(ps);  // Not ones being destroyed
          for (UObject* ps : all) {  // Diagnostic. The HMC effects' colors and materials as the game holds them now
            if (!ps || !keep(ps).alive() || narrow(ps->GetPathName()).find(own) == std::string::npos || narrow(ps->GetName()).find("502") == std::string::npos) continue;
            auto* emitters = ps->GetValuePtrByPropertyNameInChain<UArr>(STR("Emitters"));
            for (int e = 0; emitters && e < emitters->num && e < 64; e++) {
              UObject* em = emitters->data[e];
              auto* lods = em ? em->GetValuePtrByPropertyNameInChain<UArr>(STR("LODLevels")) : nullptr;
              if (!lods || lods->num < 1 || !lods->data[0]) continue;
              auto* mods = lods->data[0]->GetValuePtrByPropertyNameInChain<UArr>(STR("Modules"));
              std::string line = narrow(ps->GetName()) + " emitter " + std::to_string(e + 1) + ":";
              if (auto** rq = lods->data[0]->GetValuePtrByPropertyNameInChain<UObject*>(STR("RequiredModule")); rq && *rq)
                if (auto** mat = (*rq)->GetValuePtrByPropertyNameInChain<UObject*>(STR("Material")); mat && *mat) {
                  line += " material " + narrow((*mat)->GetName());
                  float nc[4] = {};
                  if (vecDefault(*mat, "noise_color", nc)) line += " noise_color " + std::to_string(nc[0]) + " " + std::to_string(nc[1]) + " " + std::to_string(nc[2]);
                }
              for (int m = 0; mods && m < mods->num && m < 64; m++) {
                UObject* mod = mods->data[m];
                if (!mod || !mod->GetClassPrivate()) continue;
                const std::string cls = narrow(mod->GetClassPrivate()->GetName());
                if (cls.find("Color") == std::string::npos && cls.find("Material") == std::string::npos) continue;
                line += " | " + cls;
                if (!fxPattern(mod).empty()) line += " by name " + fxPattern(mod);
                for (const TCHAR* prop : {STR("ColorOverLife"), STR("StartColor"), STR("ColorScaleOverLife")}) {
                  uint8_t* d = fxDist(mod, prop);
                  if (!d) continue;
                  FArr* v = reinterpret_cast<FArr*>(d + 8);
                  if (v->num < 3 || v->num > 4096) continue;
                  line += " " + narrow(prop) + " " + std::to_string(v->data[0]) + " " + std::to_string(v->data[1]) + " " + std::to_string(v->data[2]) + " (" + std::to_string(v->num / 3) + " keys)";
                }
              }
              COMBO_LOG("color editor: " + line);
            }
          }
          g_status = "Listed " + std::to_string(g_cap_tpls.size() - before) + " more effects.";
          COMBO_LOG("color editor: " + g_status);
        }
        break;
      case kCapture:
        if (t) {
          g_fx_follow = false;
          g_cap_until = Clock::now() + std::chrono::seconds(5);
          g_status = "Capturing effects for 5 seconds: do the move now.";
        }
        break;
      case kLinks:
        if (ready && g_open) {
          if (q.region == 0) storeLinkBook(*t,q);
          else changeLink(*t,q);
        }
        break;
      case kSwatches:
        if (ready && g_open) editSwatches(*t, q);
        else g_status = "Wait for the fighter to finish loading.";
        break;
      case kCap:
      case kCapReset:
        if (q.rgb == g_cap_gen && q.region >= 0 && q.region < static_cast<int>(g_cap.size())) {  // rgb carries the list's version, as shown
          if (t && ready) pushUndo(*t, q.kind, q.kind == kCap ? static_cast<int>(std::hash<std::string>{}(g_cap[static_cast<size_t>(q.region)].effect) % 1000003) : q.region);
          CapColor& c = g_cap[static_cast<size_t>(q.region)];
          const std::string key = c.path + "\t" + std::to_string(c.index);
          if (q.kind == kCap) { std::memcpy(c.rgb, q.f, sizeof(c.rgb)); c.edited = true; g_cap_saved[key] = {c.rgb[0], c.rgb[1], c.rgb[2]}; }
          else {
            c.edited = false;
            g_cap_saved.erase(key);
            const float mx = (std::max)({c.orig[0], c.orig[1], c.orig[2], 1e-6f});
            for (int k = 0; k < 3; k++) c.rgb[k] = c.orig[static_cast<size_t>(k)] / mx;
          }
          capApply(c);
          g_cap_unsaved = true;  // Saved with Save
          g_cap_touched = true;
          g_recovery_due = true;
          g_recovery_change = Clock::now();
        }
        break;
      case kOnScreen:
        g_fx_follow = q.region != 0;
        g_on_screen.clear();
        g_move_group = {};
        g_status = g_fx_follow ? "Following the selected fighter's moves." : "The whole effect list.";
        break;
      case kHide:
        if (q.region) g_hidden.insert(q.text);
        else g_hidden.erase(q.text);
        if (q.region && q.text == "*") {
          int live = 0, playing = 0;
          for (const Kept& k : g_smear_pool)
            if (k.alive()) { live++; playing += isActive(k.obj) ? 1 : 0; }
          std::vector<UObject*> every;
          allOf(STR("ParticleSystemComponent"), every);
          COMBO_LOG("color editor: hide all effects: " + std::to_string(live) + " pooled components (" + std::to_string(playing) + " playing) of " +
                    std::to_string(every.size()) + " particle components in the game");
        }
        break;
      case kMat:
      case kMatReset:
        if (q.rgb == g_cap_gen && q.region >= 0 && q.region < static_cast<int>(g_matc.size())) {
          const MatColor src = g_matc[static_cast<size_t>(q.region)];
          if (!src.mic.alive()) break;
          if (t && ready) pushUndo(*t, q.kind, q.region);
          const std::string key = src.path + "\t@" + src.param;
          for (MatColor& m : g_matc)  // Every effect's row for this material's parameter
            if (m.mic.obj == src.mic.obj && m.param == src.param) {
              if (q.kind == kMat) { std::memcpy(m.rgb, q.f, sizeof(m.rgb)); m.edited = true; }
              else {
                m.edited = false;
                const float mx = (std::max)({m.orig[0], m.orig[1], m.orig[2], 1e-6f});
                for (int k = 0; k < 3; k++) m.rgb[k] = (std::max)(m.orig[k], 0.0f) / mx;
              }
            }
          if (q.kind == kMat) g_cap_saved[key] = {q.f[0], q.f[1], q.f[2]};
          else g_cap_saved.erase(key);
          matSet(src.mic.obj, src.param, src.orig, q.kind == kMat ? q.f : nullptr);
          if (g_mat_mid.count(src.mic.obj)) g_mat_done.insert(key);  // No copy yet, so matPending tries again
          g_cap_unsaved = true;  // Saved with Save
          g_cap_touched = true;
          g_recovery_due = true;
          g_recovery_change = Clock::now();
        }
        break;
      case kFx:
      case kFxReset:
        if (q.text != g_fx_for) break;  // The list it was sent from isn't the current one
        if (t && ready) pushUndo(*t, q.kind, q.region);
        if (q.region >= 0 && q.region < static_cast<int>(fxList().size())) {
          FxColor& f = fxList()[static_cast<size_t>(q.region)];
          if (q.kind == kFx) { std::memcpy(f.rgb, q.f, sizeof(f.rgb)); f.edited = true; g_fx_saved[g_fx_for][f.label] = {f.rgb[0], f.rgb[1], f.rgb[2]}; }
          else {
            f.edited = false;
            g_fx_saved[g_fx_for].erase(f.label);
            const float mx = (std::max)({f.orig[0], f.orig[1], f.orig[2], 1e-6f});
            for (int k = 0; k < 3; k++) f.rgb[k] = f.orig[static_cast<size_t>(k)] / mx;
          }
          {  // Picks up copies of effects loaded since. A drag sends many edits, so once a second is enough
            static Clock::time_point last;
            if (q.kind == kFxReset || Clock::now() - last > std::chrono::seconds(1)) { takeAllByName(f.label); last = Clock::now(); }
          }
          fxApply(f);
          markEffectPalette(g_fx_for);
        }
        break;
      case kFxOne:  // one effect's own color (text: "<slot>\t<effect>")
      case kFxOneReset: {
        const size_t tab = q.text.find('\t');
        if (tab == std::string::npos || q.text.substr(0, tab) != g_fx_for) break;
        const std::string eff = q.text.substr(tab + 1);
        if (q.region < 0 || q.region >= static_cast<int>(fxList().size()) || eff.empty()) break;
        if (t && ready) pushUndo(*t, q.kind, q.region * 4096 + static_cast<int>(std::hash<std::string>{}(eff) % 4096));
        FxColor& f = fxList()[static_cast<size_t>(q.region)];
        if (q.kind == kFxOne) { f.per[eff] = {q.f[0], q.f[1], q.f[2]}; g_fx_saved[g_fx_for][f.label + "@" + eff] = f.per[eff]; }
        else { f.per.erase(eff); g_fx_saved[g_fx_for].erase(f.label + "@" + eff); }
        {  // Picks up copies of effects loaded since. Once a second is enough for a drag
          static Clock::time_point last;
          if (q.kind == kFxOneReset || Clock::now() - last > std::chrono::seconds(1)) { takeAllByName(f.label); last = Clock::now(); }
        }
        fxApply(f);
        markEffectPalette(g_fx_for);
        break;
      }
      case kLogDrawn:
        g_log_until = Clock::now() + std::chrono::seconds(5);
        g_logged.clear();
        COMBO_LOG("drawn: watching for 5 s");
        g_status = "Logging what's drawn for 5 seconds: do the move now.";
        break;
      case kRename:
        if (ready && q.region >= 0 && q.region < R) {
          auto& names = namesOf(*t, R);
          for (int r : withTwins(leadersOf(*t, R), {q.region}))  // The whole row, twins too, so a cleared name clears
            if (r < static_cast<int>(names.size())) names[static_cast<size_t>(r)] = q.text;
          saveNames(*t, names);
        }
        break;
      case kVec:
      case kVecReset:
        if (ready && g_edits_loaded.count(partKey(*t))) {
          const bool pic = g_vecs_for == partKey(*t) && q.region >= 0 && q.region < static_cast<int>(g_vecs.size()) && isPicture(g_vecs[static_cast<size_t>(q.region)].param);
          pushUndo(*t, pic ? kPicFile : q.kind, q.region);
        }
        if (ready && g_edits_loaded.count(partKey(*t)) && g_vecs_for == partKey(*t))
          for (int i = 0; i < static_cast<int>(g_vecs.size()); i++) {
            if (q.region >= 0 && i != q.region) continue;
            VecGroup& g = g_vecs[static_cast<size_t>(i)];
            if (q.kind == kVec) {
              std::memcpy(g.cur, q.f, sizeof(g.cur));
              {
                const float om = vecScale(g);
                for (int c = 0; c < 3; c++) g.cur[c] *= om;
              }
              g.edited = true;
              g_vec_saved[partKey(*t)][g.label] = {g.cur[0], g.cur[1], g.cur[2], g.cur[3]};
              for (size_t k = 0; k < g.mids.size(); k++) vecSet(g.mids[k], g.paramOf(k), g.cur);
              if (isPicture(g.param)) COMBO_LOG("color editor: picture " + g.pic_tip + " -> " + picChoice(g, g.cur));
            } else {
              const bool was = g.edited;
              g.edited = false;
              g_vec_saved[partKey(*t)].erase(g.label);
              for (size_t k = 0; k < g.mids.size(); k++) vecRestore(g.mids[k], g.paramOf(k));
              if (!g.mids.empty() && vecOrig(g.mids.front(), g.param)) std::memcpy(g.cur, vecOrig(g.mids.front(), g.param), sizeof(g.cur));
              if (isPicture(g.param) && (was || q.region == i)) COMBO_LOG("color editor: picture " + g.pic_tip + " -> " + picChoice(g, g.cur));
            }
          }
        if (ready) markUnsavedVecs(*t);  // Saved with Save
        break;
      case kPicFile:
        if (ready && g_edits_loaded.count(partKey(*t)) && g_vecs_for == partKey(*t) && q.region >= 0 && q.region < static_cast<int>(g_vecs.size()) &&
            isPicture(g_vecs[static_cast<size_t>(q.region)].param)) {
          VecGroup& g = g_vecs[static_cast<size_t>(q.region)];
          Image img;
          UINT iw = 0, ih = 0;
          if (imageSize(q.wtext, iw, ih) && (iw > kImageMax || ih > kImageMax)) {
            g_status = narrow(std::filesystem::path(q.wtext).filename().wstring()) + " is " + std::to_string(iw) + "x" + std::to_string(ih) + ". A picture can be at most " +
                       std::to_string(kImageMax) + "x" + std::to_string(kImageMax) + ".";
            break;
          }
          if (g_pic_job.valid()) { g_status = "Still reading the last picture."; break; }
          g_pic_for = PicFor{partKey(*t), g.label, q.region};
          const std::string mic = g.pic_mic;
          const std::wstring src = q.wtext;
          g_status = "Reading " + narrow(std::filesystem::path(src).filename().wstring()) + "...";
          g_pic_job = std::async(std::launch::async, [mic, src]() { return pictureFromPng(mic, src); });
        }
        break;
      case kImportTex:  // (the picked files go in below, each on its part)
        setLook(false);
        break;
      case kExport:
        if (t) exportStart(*part);  // Every part of the slot. Ones not ready yet are named
        break;
      case kBake:
        try {
          if (t && part) bakeStart(*part, q.rgb == 1);  // The slot's saved recolor into a pak, mounted
          else g_status = "No fighter to bake yet.";
        } catch (...) { g_status = "The bake failed (see combo_log.txt)."; COMBO_LOG("bake: failed with an exception"); }
        break;
      case kBakeAll: {
        std::set<std::string> only;
        for (size_t a = 0; a < q.text.size();) { size_t b = q.text.find('\n', a); if (b == std::string::npos) b = q.text.size(); if (b > a) only.insert(q.text.substr(a, b - a)); a = b + 1; }
        try { bakeAllStart(only); } catch (...) { g_bake_queue.clear(); g_status = "The bake failed (see combo_log.txt)."; COMBO_LOG("bake all: failed with an exception"); }
        break;
      }
      case kUnbake: {
        const size_t sl = q.text.find('/');
        std::string err;
        if (sl == std::string::npos) break;
        if (g_bake || !g_bake_queue.empty()) { g_status = "A bake is running. Try again in a moment."; break; }
        bool unbake_ok = false;
        try { unbake_ok = unbakeSlot(q.text.substr(0, sl), q.text.substr(sl + 1), q.region, q.rgb == 1, err); }
        catch (...) { err = "Could not update this bake."; }
        if (unbake_ok) {
          g_status = q.rgb ? "Removal cancelled." : "Removal scheduled. Undo on Bake before restarting.";
          g_view_dirty = true;
        }
        else showBakeResult(false, "Not unbaked: " + q.text.substr(0, sl) + " " + q.text.substr(sl + 1), {}, {err});
        break;
      }
      case kCamera:
        g_cam.on = q.rgb != 0;
        g_cam.ready = false;
        g_cam_info = g_cam.on ? std::string(kCamHelp) : std::string();
        COMBO_LOG(std::string("free camera: ") + (g_cam.on ? "on" : "off"));
        break;
      case kBlackout:
        g_blackout = q.rgb != 0;
        unroot(g_hl);
        unroot(g_hl_off);
        if (t && !g_scan_on) show(*t, edited(*t));
        g_blink_on = false;
        g_blinks_left = g_selected.empty() || static_cast<int>(g_selected.size()) >= R || !t || !findable(*t, selRows()) ? 0 : 6;  // show the new look
        break;
      case kPairs:
        if (ed) {
          pushUndo(*t, kPairs, -1);  // A gradient or auto colors is one step
          const std::vector<int> lead = leadersOf(*t, R);  // Taken before, so the rows are as the picks were made
          std::set<int> done;
          for (const Pick& k : q.picks) {
            if (k.region < 0 || k.region >= R) continue;
            if (q.rgb && !done.insert(lead[static_cast<size_t>(k.region)]).second) continue;  // By rows, each row once, with its first pick
            for (int r : q.rgb ? withTwins(lead, {k.region}) : std::vector<int>{k.region}) {  // For auto colors, each region gets its own part's
              if (r >= static_cast<int>(ed->size())) continue;
              Edit& e = (*ed)[static_cast<size_t>(r)];
              if (k.shadow_mode == 3) { e = Edit{}; continue; }  // Back to the game's own, with no edit left
              e.has_lit = true;
              const bool same = q.rgb == 2;  // A chroma key sets exactly that color everywhere. Otherwise a gradient's steps move alike
              e.lit = same ? k.lit & 0xFFFFFF : shifted(wornLit(r), wornLit(k.region), k.lit & 0xFFFFFF);
              e.has_shadow = k.shadow_mode == 1;
              e.shadow = same ? k.shadow & 0xFFFFFF : shifted(wornShadow(r), wornShadow(k.region), k.shadow & 0xFFFFFF);
              e.derive = k.shadow_mode == 2;
            }
          }
          g_dirty = true;
          g_last_change = Clock::now() - std::chrono::seconds(1);  // At once, with one update for all of them
          markUnsaved(*t);
        }
        break;
    }
    g_view_dirty = true;
  }

  laps.mark("requests");
  // A position reset keeps the fighters' meshes and materials. They're found again if any of them is gone, else
  // at most every 5 s, which picks up effect copies of the color materials that appeared since.
  static Clock::time_point last_find;
  const bool all_alive = round_started && std::all_of(g_targets.begin(), g_targets.end(), [](const Target& t) {
    if (t.items.size() != t.mids.size() + t.comps.size()) return false;
    for (size_t i = 0; i < t.items.size(); i++) {
      UObject* o = i < t.mids.size() ? t.mids[i] : t.comps[i - t.mids.size()];
      if (o && !Kept{o, t.items[i]}.alive()) return false;
    }
    return true;
  });
  // The every-5-s search is for effect copies of a recolored part; with the editor closed and no fighter wearing a
  // recolor there's nothing for it to find, so a reset costs nothing
  const bool recolor_on = g_open || std::any_of(g_targets.begin(), g_targets.end(), [](const Target& t) {
    auto sh = g_shown.find(keyOf(t));
    if (sh != g_shown.end() && sh->second.base) return true;
    auto sp = t.powered ? g_shown.find(partKey(t) + kPoweredTail) : g_shown.end();
    return sp != g_shown.end() && sp->second.base;
  });
  const bool hook_finds = g_mid_hooked && !g_pool_stale;
  const bool targets_there = all_alive && (hook_finds || Clock::now() - last_find < std::chrono::seconds(5) || !recolor_on);
  const bool find_on_open = g_find_due && Clock::now() - last_find >= std::chrono::seconds(5);  // (the editor just opened)
  g_find_due = false;
  const bool find_again = (round_started && !g_targets.empty() && !(targets_there && asw_engine::get() == g_fight)) || (find_on_open && !g_targets.empty());
  std::optional<object_scan::Batch> find_scan;
  if (find_again) find_scan.emplace(std::initializer_list<const wchar_t*>{STR("REDPawnPlayer"), STR("REDMaterialInstanceDynamic"), STR("ParticleSystemComponent")});
  if (find_again) {
    last_find = Clock::now();
    stopPreview(asw_engine::get() == g_fight);  // Started again below if still wanted
    g_preview_refused.clear();
    if (asw_engine::get() == g_fight) undressSmears();  // Only the live ones. They're dressed again next update
    g_smear_pool.clear();
    g_smeared.clear();
    g_smear_tick = 0;  // Scan next update
    g_smear_scanned = false;
    // A new fight replaces the game's materials, so find them again and put the edits back on.
    // (only the parts' own materials count: the pool's live copies can be made again on a reset)
    auto own = [](const Target& t) { return t.mids.begin() + static_cast<std::ptrdiff_t>((std::min)(t.own_mids, t.mids.size())); };
    std::vector<UObject*> before;
    for (const Target& t : g_targets) before.insert(before.end(), t.mids.begin(), own(t));
    discover();
    std::vector<UObject*> after;
    for (const Target& t : g_targets) after.insert(after.end(), t.mids.begin(), own(t));
    if (before != after) {
      COMBO_LOG("color editor: the fighters' own materials changed on a reset: the selection and view start over");
      for (auto& [k, s] : g_shown) unroot(s);
      g_shown.clear();
      unroot(g_hl);
      unroot(g_hl_off);
      scanOff(nullptr, false);  // On the old materials, so let go
      dropMapping();
      g_focus = Focus::Idle;
      g_selected.clear(); g_selected_rows.clear();
      g_dirty = true;
      g_last_change = Clock::now() - std::chrono::seconds(1);
    }
  }
  if (!find_again && g_mid_hooked && !g_targets.empty() && asw_engine::get() == g_fight) {
    static std::vector<std::pair<Kept, int>> unparented;
    if (recolor_on) {
      std::vector<Kept> fresh;
      { std::lock_guard<std::mutex> lp(g_pool_new_m); fresh.swap(g_pool_new); }
      std::vector<UObject*> pool;
      std::vector<std::pair<Kept, int>> still;
      auto ourCopy = [](UObject* m) { return std::any_of(g_eff_copies.begin(), g_eff_copies.end(), [&](const auto& kv) { return kv.second.mid == m; }); };
      auto look = [&](const Kept& k, int age) {
        if (!k.alive() || !k.obj->GetClassPrivate() || k.obj->GetClassPrivate()->GetName() != STR("REDMaterialInstanceDynamic")) return;
        if (k.obj->HasAnyFlags(static_cast<EObjectFlags>(RF_ClassDefaultObject | RF_ArchetypeObject)) || matIsOurs(k.obj) || ourCopy(k.obj)) return;
        if (std::any_of(g_fx_mids.begin(), g_fx_mids.end(), [&](const auto& kv) { return kv.second == k.obj; })) return;
        if (parentOf(k.obj)) pool.push_back(k.obj);
        else if (age < 60) still.push_back({k, age + 1});
      };
      for (const auto& [k, age] : unparented) look(k, age);
      for (const Kept& k : fresh) look(k, 0);
      unparented.swap(still);
      std::sort(pool.begin(), pool.end());
      pool.erase(std::unique(pool.begin(), pool.end()), pool.end());
      if (!pool.empty()) {
        lateTwins(pool);
        int added = 0;
        for (Target& t : g_targets) {
          if (t.orig.size() != t.mids.size() || t.own_mids == 0 || t.own_mids > t.mids.size()) continue;
          Target own = t;
          own.mids.resize(t.own_mids);
          const std::vector<UObject*> copies = poolCopies(own, pool, std::set<UObject*>{}, [&](UObject* x) {
            return std::any_of(g_targets.begin(), g_targets.end(), [&](const Target& o) { return std::find(o.mids.begin(), o.mids.end(), x) != o.mids.end(); });
          });
          const bool with_p = t.powered && t.orig_p.size() == t.mids.size();
          for (UObject* m : copies) {
            if (t.items.size() == t.mids.size() + t.comps.size())
              t.items.insert(t.items.begin() + static_cast<std::ptrdiff_t>(t.mids.size()), reinterpret_cast<const uint8_t*>(m->GetObjectItem()));
            UObject* parent = parentOf(m);
            const bool outline = outlineOnly(m);
            auto ours = [](UObject* x) {
              if (!x) return true;
              for (const auto& [key, s] : g_shown) if (s.base == x || s.sss == x) return true;
              for (const Shown& sh : scanTextures()) if (sh.base == x || sh.sss == x) return true;
              for (const Target& o : g_targets)
                for (const auto& [pb, ps] : o.orig_p) if (pb == x || ps == x) return true;
              return g_hl.base == x || g_hl.sss == x || g_hl_off.base == x || g_hl_off.sss == x;
            };
            auto texOf = [&](const TCHAR* wide, const char* narrow_name) { UObject* x = getTexture(m, wide); return ours(x) ? chainTexture(parent, narrow_name) : x; };
            t.orig.push_back(outline ? std::pair<UObject*, UObject*>{nullptr, gameSss(m)} : std::pair<UObject*, UObject*>{texOf(STR("BaseMap"), "BaseMap"), texOf(STR("SssMap"), "SssMap")});
            if (with_p) t.orig_p.push_back({outline ? nullptr : texOf(kSkinParamsW[0], kSkinParams[0]), texOf(kSkinParamsW[1], kSkinParams[1])});
            t.mids.push_back(m);
            t.copies.insert(m);
            added++;
          }
        }
        if (added) {
          g_smear_stale = true;
          g_targets_gen++;
          COMBO_LOG("color editor: " + std::to_string(added) + " new live copies of the color materials (effects), from the creation hook");
        }
      }
    }
  }
  laps.mark("find");
  if (!g_targets.empty() && asw_engine::get() == g_fight) {
    learnMove();
    meshDiag();
    laps.mark("learn move");
    swapWatch();
    laps.mark("swap watch");
    tickSpike();
    dressSmears();
    laps.mark("smears");
    capTick();
    followTick();
    laps.mark("captures");
  } else {
    stopSpike();
    takeNewEffects();  // Not kept, since they'd be stale by the time they're used
  }
  find_scan.reset();
  if (g_log_until != Clock::time_point{}) {
    if (Clock::now() < g_log_until) logDrawnNow();
    else {
      g_log_until = Clock::time_point{};
      COMBO_LOG("drawn: done, " + std::to_string(g_logged.size()) + " meshes");
      g_status = "Logged " + std::to_string(g_logged.size()) + " meshes to combo_log.txt.";
      g_view_dirty = true;
    }
  }
  {  // a hidden model is shown in place of the normal one while it's the part being edited
    Target* cur = target();
    const bool want = g_open && cur && asw_engine::get() == g_fight && hiddenPart(*cur);
    if (g_preview.pawn && (!want || g_preview.pawn != cur->pawn)) { stopPreview(true); g_view_dirty = true; }
    if (!want) g_preview_refused.clear();
    if (want && !g_preview.pawn && g_preview_refused != keyOf(*cur)) { startPreview(*cur); g_view_dirty = true; }
    keepPreview();
  }
  laps.mark("preview");
  static const void* skipped_fight = nullptr;
  if (skipped_fight && !g_open && g_auto_done && g_targets.empty() && asw_engine::get() && asw_engine::get() != skipped_fight) {
    skipped_fight = nullptr;
    g_auto_done = false;
  }
  if (!g_targets.empty() || g_open) skipped_fight = nullptr;
  if (!g_open && !g_auto_done && asw_engine::get() && g_targets.empty() && !anySavedRecolor()) {
    g_auto_done = true;
    skipped_fight = asw_engine::get();
    static bool said = false;
    if (!said) { said = true; COMBO_LOG("color editor: no saved recolors, so the fighters aren't looked up until the editor opens"); }
  }
  if (!g_open && !g_auto_done && asw_engine::get()) {
    g_auto_done = true;
    if (g_targets.empty()) discover();
    g_auto_queue.clear();
    g_auto_was = shownPart() ? partKey(*shownPart()) : std::string();
    std::error_code ec;
    for (const Target& o : g_targets) {
      if (o.no_part) continue;
      if (std::filesystem::exists(editsFile(o), ec) || std::filesystem::exists(fxFile(o.chr, o.color), ec) || std::filesystem::exists(paintFile(o), ec))
        g_auto_queue.push_back(keyOf(o));
      if (!o.powered) continue;
      Target x = o;
      x.look_p = true;
      if (std::filesystem::exists(editsFile(x), ec) || std::filesystem::exists(paintFile(x), ec)) g_auto_queue.push_back(keyOf(x));
    }
    if (!g_auto_queue.empty()) {
      COMBO_LOG("color editor: putting on " + std::to_string(g_auto_queue.size()) + " saved recolors");
      autoNext();
    }
  }
  if (g_open && !g_auto_done && asw_engine::get()) {  // A fight loaded with the editor open: the shown part is the editor's, the rest are made in the background
    g_auto_done = true;
    if (g_targets.empty()) discover();
    std::error_code ec;
    std::set<std::string> slots;
    for (const Target& o : g_targets) {
      const bool has = (g_edits_loaded.count(keyOf(o)) ? anyEdit(g_edits[keyOf(o)]) || hasPaint(o) || (g_vec_saved.count(keyOf(o)) && !g_vec_saved[keyOf(o)].empty())
                                                        : std::filesystem::exists(editsFile(o), ec) || std::filesystem::exists(paintFile(o), ec)) ||
                       std::filesystem::exists(fxFile(o.chr, o.color), ec);  // (effect colors: on when the editor closes)
      if (!has) continue;
      if (std::find(g_auto_paused.begin(), g_auto_paused.end(), keyOf(o)) == g_auto_paused.end()) g_auto_paused.push_back(keyOf(o));  // (and when the editor closes, if not made by then)
      slots.insert(o.chr + "/" + o.color);
    }
    for (const Target& o : g_targets) {
      if (!o.powered) continue;
      Target x = o;
      x.look_p = true;
      const std::string k = keyOf(x);
      const bool has = g_edits_loaded.count(k) ? anyEdit(g_edits[k]) || hasPaint(x) : std::filesystem::exists(editsFile(x), ec) || std::filesystem::exists(paintFile(x), ec);
      if (has && std::find(g_auto_paused.begin(), g_auto_paused.end(), k) == g_auto_paused.end()) g_auto_paused.push_back(k);
    }
    for (const std::string& sl : slots) g_refresh_wait.insert(sl);
    {  // Their saved effect colors go on now too (the shown slot's are the editor's), as a match does
      const Target* shown = target();
      for (const Target& o : g_targets)
        if (auto fs = g_fx_saved.find(o.chr + "/" + o.color);
            !(shown && o.chr == shown->chr && o.color == shown->color) && !g_fx_slots.count(o.chr + "/" + o.color) &&
            (std::filesystem::exists(fxFile(o.chr, o.color), ec) || (fs != g_fx_saved.end() && !fs->second.empty())))  // (saved, or edited and not saved yet)
          fxBuild(o);
      g_fx_for.clear();  // (the editor takes the shown slot's again, next update)
    }
    if (!slots.empty()) COMBO_LOG("color editor: the editor is open, so " + std::to_string(slots.size()) + " slots' saved recolors are made in the background");
  }
  if (!g_open && !g_auto_queue.empty()) {  // A part that can't get ready (its colors couldn't be read) is skipped
    const Target* front = targetIndex(g_auto_queue.front()) >= 0 ? &g_targets[static_cast<size_t>(targetIndex(g_auto_queue.front()))] : nullptr;
    Target front_look;
    if (front && g_auto_queue.front() != partOfKey(g_auto_queue.front())) {
      front_look = *front;
      front_look.look_p = true;
      front = &front_look;
    }
    const bool busy = g_reading || g_map_job.valid() || g_worn_job.valid() || g_tex_job.valid();  // A slow map being made isn't given up on
    if (!front || g_map_failed.count(mapKey(*front)) || (!busy && ++g_auto_updates > 60 * 20)) {  // About 20 s of play
      if (front) COMBO_LOG("color editor: couldn't put the saved recolor on " + keyOf(*front));
      g_auto_queue.erase(g_auto_queue.begin());
      autoNext();
      if (g_auto_queue.empty()) g_dirty = false;
    }
  }
  if (g_open && g_offer_recovery.empty() && target() && !g_recovery_offered.count(target()->chr)) {  // Asked once per session per character
    g_recovery_offered.insert(target()->chr);
    if (hasRecovery(target()->chr)) g_offer_recovery = target()->chr;
  }
  if (g_recovery_due && Clock::now() - g_recovery_change > std::chrono::seconds(2)) {
    g_recovery_due = false;
    if (!g_unsaved.empty() || !g_unsaved_slots.empty() || g_cap_unsaved || !g_cap_restore.empty()) writeRecovery();
  }
  if (!g_decals.empty() && asw_engine::get() == g_fight)  // Finished decal tints go on, editor open or not
    if (Target* dt = target(); dt && !dt->mids.empty()) decalTick(ctxOf(*dt));
  laps.mark("saved recolors");
  if (!g_open && !g_dirty && !g_tex_job.valid()) { if (g_view_dirty) { publish(); g_view_dirty = false; } return; }  // A job in progress carries on so it can be put on
  if (g_open && g_targets.empty()) discover();
  Target* t = target();
  if (!t) { g_status = "No fighter wearing a color found."; publish(); return; }
  laps.mark("fight");
  meshModsTick();
  UObject* world = ctxOf(*t);
  laps.mark("mesh mods");
  // 1. Read the character's colors (of the body or the weapon), one per frame, then build the map on a worker.
  std::string mkey = mapKey(*t);
  const auto cached = cachedPrefixesNow(t->chr, kindOf(*t));
  {  // The first-time setup's "please wait": while a part is mapped (not for Remap), between parts, and while the part
     // shown, never mapped, gets ready to be
    bool pending = false;
    if (g_open && !g_setup_off && g_map_force != mkey && !g_map_tried.count(mkey) && !g_map_failed.count(mkey) && !g_worn_failed.count(keyOf(*t))) {
      if (g_worn && g_worn_key == keyOf(*t)) pending = !partsFor(*t) && !placesFor(*t);
      else {  // (it'll be placed from the atlas: looked at 4 times a second)
        static Clock::time_point when;
        static std::string what;
        static bool covers = false;
        if (what != keyOf(*t) || Clock::now() - when > std::chrono::milliseconds(250)) { what = keyOf(*t); when = Clock::now(); covers = atlasCovers(*t); }
        if (!covers) {
          std::error_code ec;
          const auto pa = g_parts.find(mkey);  // (an empty list: not on disk)
          pending = pa != g_parts.end() ? pa->second.empty() : !std::filesystem::exists(partsFile(mkey, t->chr, kindOf(*t)), ec);
        }
      }
    }
    bool busy = g_open && ((g_mapping && !g_mapping->remap) || (!g_setup_off && (!g_setup_home.empty() || pending)));
    const std::string sig = keyOf(*t) + "/" + std::to_string(g_mapping ? g_mapping->view * 2 + (g_mapping->scanning ? 1 : 0) : -1) + "/" +
                            std::to_string(g_map_tried.size()) + "/" + std::to_string(g_reading ? g_reading->next : -1) + "/" + g_worn_key;
    if (!busy || sig != g_setup_sig || g_map_job.valid() || g_worn_job.valid()) { g_setup_sig = sig; g_setup_moved = Clock::now(); }
    else if (Clock::now() - g_setup_moved > std::chrono::seconds(30)) {  // Stuck: the editor is given back
      COMBO_LOG("color editor: first-time setup stopped, nothing moved for 30 s on " + keyOf(*t));
      g_setup_off = true;
      g_setup_home.clear();
      g_map_tried.insert(mkey);  // (not again by itself this session: Remap maps it)
      if (g_mapping) { g_map_tried.insert(g_mapping->key); stopMapping(t); }
      g_status = "The setup stopped here. Press Remap to scan this part.";
      g_setup_moved = Clock::now();
      busy = false;
    }
    if (busy != g_setup_busy) { g_setup_busy = busy; g_view_dirty = true; }
    g_setup_busy_ms = GetTickCount64();
  }
  if (world && !g_export && !g_reading && !g_map_job.valid() && !g_worn_job.valid() && !g_tex_job.valid() &&
      std::find(cached.begin(), cached.end(), prefixOf(srcOf(*t), kindOf(*t))) != cached.end()) {  // 0. If its textures aren't the ones read, read that slot again
    const std::string tried = t->chr + "/" + kindOf(*t) + "/" + prefixOf(srcOf(*t), kindOf(*t));
    const int st = g_reread_tried.count(tried) ? 0 : texState(*t);
    if (st == 0) g_reread_tried.insert(tried);  // Checked once a session, since skin mods don't change while the game runs
    const std::string& c = srcOf(*t);
    const int nn = colorName(c) && c.size() == 7 ? std::atoi(c.c_str() + 5) : 0;
    if (st != 0 && nn > 0 && !forgetMap(*t)) {  // With unsaved changes on the part, wait until after Save
      static std::set<std::string> told;  // Said once, not over every other status each frame
      if (g_open && told.insert(tried).second) {
        g_status = st == 1 ? "This color's textures changed: save to read them again." : "Save to finish setting up this color.";
        g_view_dirty = true;
      }
    } else if (st != 0 && nn > 0) {
      g_reread_tried.insert(tried);
      g_reading = std::make_unique<Reading>();
      g_reading->chr = t->chr;
      g_reading->kind = kindOf(*t);
      g_reading->p = t->look_p;
      g_reading->only = g_reading->next = nn;
      COMBO_LOG("color editor: " + tried + (st == 1 ? "'s textures changed since they were read (a skin mod added or removed): read again"
                                                    : ": read again once (its textures' ids weren't kept yet)"));
      g_status = st == 1 ? "This color's textures changed: reading them again..." : "Reading this color once...";
      g_view_dirty = true;
      mkey = mapKey(*t);
    }
  }
  if (auto have = g_maps.find(mkey); have != g_maps.end() && !g_reading && !g_map_job.valid() && !g_worn_job.valid() && !g_tex_job.valid() &&
      !have->second->prefixes.empty() &&
      std::find(have->second->prefixes.begin(), have->second->prefixes.end(), prefixOf(srcOf(*t), kindOf(*t))) == have->second->prefixes.end() &&
      !g_remapped.count(mkey)) {
    if (forgetMap(*t)) { g_remapped.insert(mkey); COMBO_LOG("color editor: " + t->color + " is new to " + mkey + "'s regions: found again with it"); }
    else g_status = "Save first to map this color.";
  }
  if (!g_maps.count(mkey) && !g_map_failed.count(mkey) && !g_map_job.valid() && !g_reading &&
      std::find(cached.begin(), cached.end(), prefixOf(srcOf(*t), kindOf(*t))) != cached.end()) {
    g_map_job_key = mkey;  // Read in an earlier session, so it comes from disk with no reading from the game
    g_map_job = std::async(std::launch::async, mapAndMove, g_dir / "cache" / t->chr, kindOf(*t), cached, ownOfKey(mkey));
    g_status = "Finding the color regions...";
    g_view_dirty = true;
  }
  if (!g_maps.count(mkey) && !g_map_failed.count(mkey) && !g_map_job.valid() && !g_reading) {
    g_reading = std::make_unique<Reading>();
    g_reading->chr = t->chr;
    g_reading->kind = kindOf(*t);
    g_reading->p = t->look_p;
    g_status = "Reading " + t->chr + (t->kind == "MAIN" ? std::string() : t->kind == "WEP" ? std::string("'s weapon") : !equipOf(t->kind).empty() ? "'s " + partLabel(t->chr, t->kind) : " " + t->kind) + (t->look_p ? " powered-up" : "") + " colors...";
    g_view_dirty = true;
  }
  if (g_reading && world) {
    Reading& rd = *g_reading;
    std::error_code ec;
    const auto dir = g_dir / "cache" / rd.chr;
    std::filesystem::create_directories(dir, ec);
    for (int tries = 0; tries < 30 && rd.next <= 99; tries++) {
      const int nn = rd.next++;
      if (rd.only && nn != rd.only) { rd.next = 100; break; }  // Only that color when one is read again
      wchar_t col[16];
      swprintf_s(col, L"Color%02d", nn);
      const std::string mkind = rd.p ? rd.kind.substr(0, rd.kind.size() - kPoweredTail.size()) : rd.kind;
      const std::string equip = equipOf(mkind), bkind = unequipped(mkind);
      const auto xr = g_extra_read.find(rd.chr + "/" + mkind);  // A part of its own uses its material's own name
      const std::wstring mi = xr != g_extra_read.end() ? xr->second : L"MI_" + std::wstring(bkind.begin(), bkind.end()) + L"_BASE";
      char name[16];
      snprintf(name, sizeof(name), "Color%02d", nn);
      const auto xp = g_extra_pkg.find(rd.chr + "/" + mkind);
      const std::wstring mpath = !mi.empty() && mi[0] == L'/' ? mi + L"." + mi.substr(mi.rfind(L'/') + 1)
                                                              : (equip.empty() ? materialDir(rd.chr, name) : equipDir(rd.chr, equip, name)) + L"/" + (xp != g_extra_pkg.end() ? xp->second : mi) + L"." + mi;
      UObject* mic = loadAsset(mpath);
      if (!mic) mic = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, mpath.c_str());
      if (!mic) { rd.no_mat++; continue; }
      const std::string prefix = prefixOf(name, rd.kind);
      // What was there is pinned first, if nothing is yet, and never written through a pinned link. The pins are
      // held until it's drawn, so a worker comparing them or making a map from them waits.
      std::unique_lock<std::mutex> pk(g_pin_m, std::try_to_lock);
      if (!pk.owns_lock()) { rd.next = nn; break; }  // The pins are in use on a worker, so this color waits for next frame
      bool clear = true;  // Nothing of ours in the way of the draw
      for (const char* param : {"BaseMap", "SssMap"}) {
        const auto cur = dir / (prefix + "_" + param + ".png"), pin = dir / "pinned" / (prefix + "_" + param + ".png");
        if (std::filesystem::exists(cur, ec)) {
          if (!std::filesystem::exists(pin, ec)) { std::filesystem::create_directories(pin.parent_path(), ec); std::filesystem::rename(cur, pin, ec); }
          else if (std::filesystem::equivalent(cur, pin, ec)) std::filesystem::remove(cur, ec);
          ec.clear();
          clear = clear && (!std::filesystem::exists(cur, ec) || (std::filesystem::exists(pin, ec) && !std::filesystem::equivalent(cur, pin, ec)));
        }
        ec.clear();
      }
      if (!clear) {  // A file held open somewhere is retried for a while, then this color's old textures stay as they are
        if (++rd.stuck < 600) { rd.next = nn; break; }
        rd.stuck = 0;
        if (std::filesystem::exists(dir / (prefix + "_BaseMap.png"), ec) && std::filesystem::exists(dir / (prefix + "_SssMap.png"), ec)) rd.found.push_back(prefix);
        COMBO_LOG("color editor: " + prefix + "'s textures are in use, kept as they were");
        break;
      }
      rd.stuck = 0;
      bool ok = true, game_own = true;
      std::string ids;
      for (int m = 0; m < 2; m++) {
        const char* param = m ? "SssMap" : "BaseMap";
        UObject* tex = micTexture(mic, rd.p ? kSkinParams[m] : param);
        if (!tex && m == 1 && !rd.p && xr != g_extra_read.end()) tex = micTexture(mic, "BaseMap");
        if (const std::string tp = tex ? packageOf(tex) : std::string(); tp.find("/SL_baked/") != std::string::npos) {
          const std::string game = gameTexture(tp);
          tex = game.empty() ? nullptr : loadAsset(wide(game + "." + game.substr(game.rfind('/') + 1)));
          COMBO_LOG("color editor: " + prefix + " wears a bake (" + tp + "), so its regions come from " + (tex ? game : std::string("nothing (the game's texture wasn't found)")));
        }
        {
          std::string pak;
          bool mod = true;
          if (!tex || !pak_mount::winningPak(gameFile(packageOf(tex), ".uexp"), pak, mod) || mod) game_own = false;
          else if (std::string low = pak; true) {
            for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (low.substr(low.rfind('/') == std::string::npos ? 0 : low.rfind('/') + 1).find("pakchunk") == std::string::npos) game_own = false;
          }
        }
        const int w = tex ? sizeOf(tex, STR("Blueprint_GetSizeX")) : 0, h = tex ? sizeOf(tex, STR("Blueprint_GetSizeY")) : 0;
        const bool sized = w > 0 && h > 0 && w <= 8192 && h <= 8192;
        const bool drawn = ok && sized && drawToFile(world, tex, w, h, dir / (prefix + "_" + param + ".png"));
        if (ok && !drawn) rd.why += " " + prefix + " " + param + (!tex ? " has no texture" : !sized ? " is " + std::to_string(w) + "x" + std::to_string(h) : " (" + packageOf(tex) + ") wasn't drawn") + ";";
        ok = drawn;
        ids += (ids.empty() ? "" : " ") + texId(tex);
      }
      if (ok) rd.ids[prefix] = ids;
      if (ok && game_own) rd.stock.insert(prefix);
      if (!ok)  // Not drawn, so restore the textures it had from the pins
        for (const char* param : {"BaseMap", "SssMap"}) {
          const auto cur = dir / (prefix + "_" + param + ".png"), pin = dir / "pinned" / (prefix + "_" + param + ".png");
          if (!std::filesystem::exists(cur, ec) && std::filesystem::exists(pin, ec)) {
            std::filesystem::create_hard_link(pin, cur, ec);
            if (ec) { ec.clear(); std::filesystem::copy_file(pin, cur, ec); }
          }
          ec.clear();
        }
      if (ok) rd.found.push_back(prefix);
      break;  // one color per frame
    }
    if (rd.only && rd.next > rd.only) rd.next = 100;  // The one color is done
    g_view_dirty = true;
    if (rd.next > 99) {
      COMBO_LOG("color editor: " + rd.chr + "/" + rd.kind + " colors read: " + std::to_string(rd.found.size()) + (rd.only ? " (one color)" : ""));
      if (rd.found.empty() || !rd.why.empty())
        COMBO_LOG("color editor: " + rd.chr + "/" + rd.kind + " reading: " + std::to_string(rd.no_mat) + " colors had no material" + (rd.why.empty() ? std::string() : "," + rd.why.substr(0, 600)));
      g_map_job_key = rd.chr + "/" + rd.kind + "/P";  // The shared map first, since it finds which slots changed
      std::vector<std::string> list = rd.found;
      if (rd.only) {  // One color read again. The list is written again as it was, so the pins are compared
        list = cachedPrefixes(rd.chr, rd.kind);
        for (const std::string& p : rd.found) if (std::find(list.begin(), list.end(), p) == list.end()) list.push_back(p);
      }
      {  // the colors read, for later sessions (and the menus)
        std::ofstream f(dir / ("colors_" + rd.kind + ".txt"), std::ios::trunc);
        for (const auto& p : list) f << p << "\n";
      }
      {  // Their textures' ids. A full read keeps only these, a single color replaces just its own
        auto& ids = texIds(rd.chr, rd.kind);
        if (!rd.only) ids.clear();
        for (const auto& [p, id] : rd.ids) ids[p] = id;
        std::ofstream f(withSuffix(idsFile(rd.chr, rd.kind), ".new"), std::ios::trunc);
        for (const auto& [p, id] : ids) f << p << '\t' << id << "\n";
        f.flush();
        const bool good = f.good();
        f.close();
        if (good) std::filesystem::rename(withSuffix(idsFile(rd.chr, rd.kind), ".new"), idsFile(rd.chr, rd.kind), ec);
      }
      {
        std::set<std::string> stock;
        if (rd.only) for (const std::string& l : readLines(stockFile(dir, rd.kind))) if (colorName(l)) stock.insert(l);
        for (const std::string& p : rd.found) { if (rd.stock.count(p)) stock.insert(p); else stock.erase(p); }
        std::ofstream f(withSuffix(stockFile(dir, rd.kind), ".new"), std::ios::trunc);
        for (const std::string& p : stock) f << p << "\n";
        f.flush();
        const bool good = f.good();
        f.close();
        if (good) std::filesystem::rename(withSuffix(stockFile(dir, rd.kind), ".new"), stockFile(dir, rd.kind), ec);
      }
      g_map_job = std::async(std::launch::async, mapAndMove, dir, rd.kind, list, std::string());
      if (!rd.only) g_remapped.insert(g_map_job_key);  // Only one color was read again, so a new color can still be read in
      g_reading.reset();
      g_status = "Finding the color regions...";
    }
  }
  if (g_map_job.valid() && g_map_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    auto m = g_map_job.get();
    if (m && m->regions > 0) {
      g_maps[g_map_job_key] = m;
      g_worn_failed.clear();  // A new map, so those that failed get another go
      g_old_fits.clear();  // Worked out for the map it replaces
      g_drawn.erase(g_map_job_key);  // Counted for the map it replaces
      g_drawn_tried.erase(g_map_job_key);
      g_drawn_seen.erase(g_map_job_key);
      COMBO_LOG("color editor: " + g_map_job_key + " has " + std::to_string(m->regions) + " regions");
    } else {
      g_map_failed.insert(g_map_job_key);
      g_status = "Couldn't read these colors.";
    }
    if (ownOfKey(g_map_job_key).empty()) {  // The shared map's job compared the slots. Those with their own map are read again
      const size_t a = g_map_job_key.find('/'), b = g_map_job_key.rfind('/');
      forgetOwn(g_map_job_key.substr(0, a), g_map_job_key.substr(a + 1, b - a - 1));
    }
    g_view_dirty = true;
    mkey = mapKey(*t);  // This slot's map may be its own now, with its job next update
  }
  laps.mark("colors");
  // 2. The worn color, ready to edit (worker).
  auto mp = g_maps.find(mkey);
  auto loadSaved = [](const Target& x, const CharMap& m) {
    auto st = g_edit_restore.find(keyOf(x));
    if (st != g_edit_restore.end()) {  // A recovered copy is read as unsaved changes
      if (loadEdits(x, g_edits[keyOf(x)], m.regions, false, st->second)) {
        g_unsaved.insert(keyOf(x));
      } else {  // Made for another region map, so it goes to the recovery folder and the real save is read instead
        std::error_code ec;
        std::filesystem::rename(st->second, withSuffix(st->second, ".old"), ec);
        if (!g_paint_restore.count(keyOf(x))) g_unsaved.erase(keyOf(x));
        loadEdits(x, g_edits[keyOf(x)], m.regions);
      }
      g_edit_restore.erase(st);
    } else {
      loadEdits(x, g_edits[keyOf(x)], m.regions);
    }
  };
  if (t->look_p)
    if (const Target* n = shownPart(); n && !n->look_p)
      if (auto nm = g_maps.find(mapKey(*n)); nm != g_maps.end() && g_edits_loaded.insert(keyOf(*n)).second) loadSaved(*n, *nm->second);
  if (mp != g_maps.end() && g_edits_loaded.insert(keyOf(*t)).second) {  // The map is in, so its stamp checks the file
    loadSaved(*t, *mp->second);
    if (g_worn && g_worn_key == keyOf(*t)) { g_dirty = true; g_last_change = Clock::now() - std::chrono::seconds(1); }  // Read again on the same worn color, so it's made now
  }
  if (mp != g_maps.end() && g_worn_key != keyOf(*t) && !g_worn_job.valid() && !g_worn_failed.count(keyOf(*t))) {
    const auto dir = g_dir / "cache" / t->chr;
    const std::string prefix = prefixOf(srcOf(*t), kindOf(*t));
    g_worn_job_key = keyOf(*t);
    g_worn_job = std::async(std::launch::async, prepareWorn, mp->second, dir / (prefix + "_BaseMap.png"), dir / (prefix + "_SssMap.png"));
    g_status = "Loading " + slotLabel(t->color) + "...";
    g_view_dirty = true;
  }
  if (g_worn_job.valid() && g_worn_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    auto w = g_worn_job.get();
    if (w) {
      g_worn = w;
      g_worn_serial++;
      g_worn_key = g_worn_job_key;
      if (g_worn_job_reown) {}
      else if (g_export && g_export->mode == 0) g_status = "Exporting...";  // Still going
      else { g_status = g_aside_note; g_aside_note.clear(); }
      { std::lock_guard<std::mutex> lk(g_tex_pick_m); const Target k = fromKey(g_worn_key); g_tex_pick_dir = newestExport(k.chr, k.color); }  // Import opens there
      if (anyEdit(g_edits[g_worn_key]) || hasPaint(targetOf(g_worn_key))) { g_dirty = true; g_last_change = Clock::now() - std::chrono::seconds(1); }  // Paint alone counts too
    } else {
      g_status = "Couldn't get this color ready.";
      g_worn_failed.insert(g_worn_job_key);  // Not tried every frame. It's tried again once its map is found again
    }
    g_worn_job_reown = false;
    g_view_dirty = true;
  }
  if (!g_reown.empty() && g_worn && g_worn_key == keyOf(*t) && !g_worn_job.valid() && mp != g_maps.end()) {
    if (mapKey(*t) == g_reown) {
      g_worn_job_key = g_worn_key;
      g_worn_job_reown = true;
      g_worn_job = std::async(std::launch::async, reownWorn, g_worn, mp->second);
    }
    g_reown.clear();
  }
  laps.mark("worn color");
  const bool ready = g_worn && g_worn_key == keyOf(*t);
  if (ready && world && mp != g_maps.end() && !equipOf(t->kind).empty() && !t->look_p) {
    EquipRefs& e = g_equip_refs[keyOf(*t)];
    const bool ref_busy = e.job.valid() && e.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
    if (e.map != mp->second.get() && !ref_busy) { e = EquipRefs{}; e.map = mp->second.get(); }
    if (!e.asked && !ref_busy) {
      const std::string own = equipOf(t->kind), bkind = unequipped(t->kind);
      const auto dir = g_dir / "cache" / t->chr / "equip_ref";
      std::error_code ec;
      std::filesystem::create_directories(dir, ec);
      const std::wstring mi = L"MI_" + std::wstring(bkind.begin(), bkind.end()) + L"_BASE";
      for (bool drew = false; e.next <= 9 && !drew; e.next++) {
        char num[8];
        snprintf(num, sizeof(num), "%02d", e.next);
        if (own == num) continue;
        const auto fb = dir / (bkind + "_E" + num + "_BaseMap.png"), fs = dir / (bkind + "_E" + num + "_SssMap.png");
        if (!std::filesystem::exists(fb, ec) || !std::filesystem::exists(fs, ec)) {
          UObject* mic = loadAsset(equipDir(t->chr, num, "Color01") + L"/" + mi + L"." + mi);
          if (!mic) continue;
          drew = true;
          bool ok = true;
          for (int m = 0; m < 2 && ok; m++) {
            UObject* tex = micTexture(mic, m ? "SssMap" : "BaseMap");
            const int w = tex ? sizeOf(tex, STR("Blueprint_GetSizeX")) : 0, h = tex ? sizeOf(tex, STR("Blueprint_GetSizeY")) : 0;
            ok = w > 0 && h > 0 && w <= 8192 && h <= 8192 && drawToFile(world, tex, w, h, m ? fs : fb);
          }
          if (!ok) { std::filesystem::remove(fb, ec); std::filesystem::remove(fs, ec); continue; }
        }
        e.files.push_back({fb, fs});
      }
      if (e.next > 9) {
        e.asked = true;
        COMBO_LOG("color editor: " + keyOf(*t) + " rows also follow " + std::to_string(e.files.size()) + " other weapon skin(s)");
        if (!e.files.empty()) e.job = std::async(std::launch::async, refLooks, mp->second, std::move(e.files));
        e.files.clear();
      }
    }
    if (e.job.valid() && e.job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) { e.looks = e.job.get(); g_view_dirty = true; }
  }
  if (ready && g_vecs_for != partKey(*t) && (!t->look_p || g_edits_loaded.count(partKey(*t)))) { buildVecs(*t); g_view_dirty = true; }
  if (g_pic_job.valid() && g_pic_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    const PicDone d = g_pic_job.get();
    const PicFor f = g_pic_for;
    g_pic_for = PicFor{};
    g_view_dirty = true;
    if (!d.ok) {
      g_status = d.why;
    } else if (!ready || partKey(*t) != f.part || g_vecs_for != f.part || f.region < 0 || f.region >= static_cast<int>(g_vecs.size()) ||
               g_vecs[static_cast<size_t>(f.region)].label != f.label || !g_edits_loaded.count(partKey(*t))) {
      g_status = d.name + " was read, but the part changed meanwhile, so it wasn't put on. Pick it again.";
    } else {
      VecGroup& g = g_vecs[static_cast<size_t>(f.region)];
      pushUndo(*t, kPicFile, f.region);
      std::memcpy(g.cur, d.v, sizeof(g.cur));
      g.edited = true;
      g_vec_saved[partKey(*t)][g.label] = {g.cur[0], g.cur[1], g.cur[2], g.cur[3]};
      for (size_t k = 0; k < g.mids.size(); k++) vecSet(g.mids[k], g.paramOf(k), g.cur);
      COMBO_LOG("color editor: picture " + g.pic_tip + " -> " + picChoice(g, g.cur) + " from " + d.name + " (" + std::to_string(d.w) + "x" + std::to_string(d.h) + ")");
      markUnsavedVecs(*t);
      g_status.clear();
    }
  }
  laps.mark("material colors");
  {  // the texture view, while the UI draws it
    const long long now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
    if (t && g_worn && g_worn_key == keyOf(*t)) drawnTick(*t);  // Which regions the model draws, once per map
    static bool was_on = false;
    const bool on = g_texview_on && now_ms - g_texview_ms < 250;
    if (was_on && !on)  // Closed, so the full-size pictures are let go
      for (auto& [k, pp] : g_paint) { finishStroke(pp, fromKey(k)); pp.base[0] = pp.base[1] = pp.comp[0] = pp.comp[1] = paint::Image{}; }
    was_on = on;
    if (on) {
      if (ready) previewTick(*t);
      else {
        if (g_prev_key != keyOf(*t)) { g_prev_key = keyOf(*t); std::lock_guard<std::mutex> lk(g_prev_m); g_prev_want = g_prev_key; }
        previewClear();
      }
    }
  }
  // This character's saved shared-effect colors. They're read first, so an emitter with your own saved color
  // stays yours when the palette takes its copies, and put on their effects after the slot's colors are set up.
  laps.mark("texture view");
  bool cap_loaded = false;
  if (ready && g_cap_slot != t->chr + "/" + t->color) {
    capStage();  // The slot shown before keeps its unsaved captured colors for Save
    capLoad(t->chr + "/" + t->color);
    cap_loaded = true;
    g_mat_owed = true;
  }
  laps.mark("saved effect colors read");
  if (ready && g_fx_for != t->chr + "/" + t->color) {
    object_scan::Batch scan({STR("REDPTCColorAndMaterialAsset"), STR("ParticleModuleColorOverLife"), STR("ParticleModuleColor"), STR("ParticleModuleColorScaleOverLife"),
                             STR("REDParticleModuleColorByName")});
    fxBuild(*t);
    g_view_dirty = true;
  }
  laps.mark("effect colors");
  if (cap_loaded) {
    std::set<std::string> paths;
    for (const auto& [k, c] : g_cap_saved)
      if (k.find("\t@") == std::string::npos) paths.insert(k.substr(0, k.find('\t')));  // A material's, put on by matPending
    g_cap_queue.assign(paths.begin(), paths.end());
    g_cap_queue_slot = g_cap_slot;
    g_view_dirty = true;
  }
  if (!g_cap_queue.empty()) {
    if (g_cap_queue_slot != g_cap_slot) g_cap_queue.clear();
    const auto q0 = Clock::now();
    while (!g_cap_queue.empty() && Clock::now() - q0 < std::chrono::milliseconds(5)) {
      const std::string path = std::move(g_cap_queue.back());
      g_cap_queue.pop_back();
      const std::wstring w(path.begin(), path.end());
      if (UObject* tpl = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, w.c_str())) capAdd(tpl);
      g_view_dirty = true;
    }
  }
  laps.mark("saved effect colors on");
  if (false) {  // Saving is by hand now, with Save
  }
  {  // Picked textures go in one by one, each on the part its name says (shown first, so it's ready to take it)
    std::filesystem::path next;
    size_t queued = 0;
    {
      std::lock_guard<std::mutex> lk(g_tex_pick_m);
      if (!g_open && !g_tex_pick.empty()) { g_tex_pick.clear(); g_tex_added = 0; }  // (picked after the editor closed)
      const bool other_look = t && t->look_p;
      if (g_tex_added && !other_look) {  // New files: a new batch if none was going
        if (g_tex_all == 0) { g_tex_done = 0; g_tex_home = keyOf(*t); }
        g_tex_all += g_tex_added;
        g_tex_added = 0;
      }
      if (!g_tex_pick.empty() && !other_look) next = g_tex_pick.front();
      queued = g_tex_pick.size();
    }
    if (!next.empty() && (g_export || g_mapping || g_scan_on)) g_tex_front_at = Clock::now();  // (its time doesn't run while the editor is busy)
    if (!next.empty() && g_open && !g_export && !g_confirm_close) {
      if (next != g_tex_front) { g_tex_front = next; g_tex_front_at = Clock::now(); g_tex_switched = false; }
      const std::string fname = narrow(next.filename().wstring());
      auto pop = [&](bool ok, const std::string& why) {
        if (!ok && !why.empty()) { g_status = why; COMBO_LOG("color editor: " + why); }
        if (ok) g_tex_done++;
        std::lock_guard<std::mutex> lk(g_tex_pick_m);
        if (!g_tex_pick.empty() && g_tex_pick.front() == next) g_tex_pick.pop_front();
        queued = g_tex_pick.size();
        g_tex_front.clear();
        g_view_dirty = true;
      };
      int m = 0;
      bool many = false;
      const Target* named = texPartOf(*t, next, m, many);
      const std::wstring stem = next.stem().wstring();
      const bool export_name = named || m == 2 || (stem.size() > 4 && (_wcsicmp(stem.c_str() + stem.size() - 4, L"_Lit") == 0 || (stem.size() > 7 && _wcsicmp(stem.c_str() + stem.size() - 7, L"_Shadow") == 0)));
      const bool settled_here = !ready || (!g_dirty && !g_tex_job.valid());  // this part's new textures are made and on (a part not ready has none to make)
      if (Clock::now() - g_tex_front_at > std::chrono::seconds(30)) {
        pop(false, fname + ": couldn't import it (its part didn't get ready).");
      } else if (many) {
        pop(false, fname + ": which part? Its name fits more than one.");
      } else if (!named && export_name && g_tex_all > 1) {
        pop(false, fname + ": no part of this fighter has that name, so it's left out.");
      } else if (named && named != t) {  // Its part first, once this one's textures are on
        if (!g_tex_switched && settled_here && !g_mapping && !g_scan_on) {
          g_tex_switched = true;
          std::lock_guard<std::mutex> lock(g_m);
          g_reqs.push_back({kPart, targetIndex(keyOf(*named)), 2});
        }
      } else if (_wcsicmp(next.filename().wstring().c_str(), L"effects.txt") == 0) {  // The slot's effect colors, once they're read
        if (ready && g_fx_for == t->chr + "/" + t->color) {
          const bool ok = importFxNow(*t, next);
          pop(ok, ok ? std::string() : g_status);
        }
      } else if (m == 2) {  // Material colors, once the part's are found
        if (ready && g_vecs_for == partKey(*t)) {
          const bool ok = importMatColorsNow(*t, next);
          pop(ok, ok ? std::string() : g_status);
        }
      } else if (ready && g_worn && !g_mapping && !g_scan_on) {
        const bool ok = importTexturesNow(*t, next);
        pop(ok, ok ? std::string() : g_status);
      }
    }
    if (g_tex_all > 0 && queued == 0 && g_tex_front.empty() && (!ready || (!g_dirty && !g_tex_job.valid()))) {  // Done, and the last part's textures are on
      if (g_tex_all > 1) {
        g_status = "Imported " + std::to_string(g_tex_done) + " of " + std::to_string(g_tex_all) + " textures (the rest had no changes or didn't fit: see the log).";
        COMBO_LOG("color editor: " + g_status);
        const int home = targetIndex(g_tex_home);
        if (g_open && home >= 0 && home != g_target) { std::lock_guard<std::mutex> lock(g_m); g_reqs.push_back({kPart, home, 2}); }
      }
      g_tex_home.clear();
      g_tex_all = g_tex_done = 0;
      g_view_dirty = true;
    }
  }
  laps.mark("picked textures");
  // The parts of the model aren't mapped yet, so the free camera does it (once per character).
  if (g_open && ready && !g_cam.on && !g_mapping && (g_map_force == mkey || (!g_map_tried.count(mkey) && !partsFor(*t) && !placesFor(*t)))) {
    g_cam.on = true;
    g_cam.ready = false;
    g_view_dirty = true;
  }
  // Once this part is mapped (or can't be), the fighter's next part that isn't mapped yet is shown, so it's mapped
  // too. When none is left, the part it started on comes back. (Looked at once a second: it checks files.)
  if (g_open && !g_setup_off && !g_mapping && !g_pick_wanted && !g_pick_scanning && !g_scan_on && !g_reading && !g_map_job.valid() &&
      !g_worn_job.valid() && !g_confirm_close && !g_export && g_map_force != mkey &&
      (g_map_failed.count(mkey) || g_worn_failed.count(keyOf(*t)) || (ready && (g_map_tried.count(mkey) || partsFor(*t) || placesFor(*t))))) {
    static Clock::time_point checked;
    if (Clock::now() - checked >= std::chrono::seconds(1)) {
      checked = Clock::now();
      int next = -1;
      for (int i = 0; next < 0 && i < static_cast<int>(g_targets.size()); i++) {
        const Target& o = g_targets[static_cast<size_t>(i)];
        if (i == g_target || o.pawn != t->pawn || o.no_part) continue;
        const std::string k = mapKey(o);
        if (g_map_tried.count(k) || g_map_failed.count(k) || g_setup_seen.count(k) || atlasCovers(o)) continue;
        std::error_code ec;
        const auto pa = g_parts.find(k);  // (an empty list: not on disk)
        if (pa != g_parts.end() ? !pa->second.empty() : std::filesystem::exists(partsFile(k, o.chr, o.kind), ec)) continue;
        next = i;
      }
      int to = -1;
      if (next >= 0) {
        if (g_setup_home.empty()) g_setup_home = keyOf(*t);
        to = next;
        g_setup_seen.insert(mapKey(g_targets[static_cast<size_t>(next)]));
        COMBO_LOG("color editor: first-time setup goes on to " + keyOf(g_targets[static_cast<size_t>(next)]));
      } else if (!g_setup_home.empty()) {
        to = targetIndex(g_setup_home);
        if (to == g_target) to = -1;
        g_setup_home.clear();
        COMBO_LOG("color editor: first-time setup done");
      }
      if (to >= 0) {
        std::lock_guard<std::mutex> lock(g_m);
        g_reqs.push_back({kPart, to, 1});  // (1: the setup's, not the user's)
      }
    }
  }

  laps.mark("setup");
  // 3. Edits go into the game's material shortly after the last change (not during a scan). The textures are
  // made on a worker (images and PNGs are the slow part) and put on here when they're done.
  std::future<Pngs>& tex_job = g_tex_job;
  std::string& tex_key = g_tex_key;
  dropPngOrphans();
  auto partDone = [&] {  // While putting saved recolors on, move to the next part
    g_blink_at = Clock::now();
    g_blink_on = false;
    g_blinks_left = 0;  // The new color shows, so no more flashing over it
    g_view_dirty = true;
    if (!g_open && !g_auto_queue.empty() && keyOf(*t) == g_auto_queue.front()) {
      g_auto_queue.erase(g_auto_queue.begin());
      autoNext();
    }
  };
  static std::set<std::string> owed;  // parts whose textures were dropped half made: made again when they're back
  if (tex_job.valid() && (tex_key != keyOf(*t) || !ready || g_worn_key != tex_key)) {  // It's for another part now
    owed.insert(tex_key);
    if (g_open && std::find(g_auto_paused.begin(), g_auto_paused.end(), tex_key) == g_auto_paused.end()) g_auto_paused.push_back(tex_key);  // (and when the editor closes)
    g_png_orphans.push_back(std::move(tex_job));
  }
  if (owed.erase(keyOf(*t))) { g_dirty = true; g_last_change = Clock::now() - std::chrono::seconds(1); }
  if (const Shown& cur = edited(*t); cur.base && !tex_job.valid() && (tex_upload::takeLost(cur.base) | tex_upload::takeLost(cur.sss))) { g_dirty = true; g_last_change = Clock::now() - std::chrono::seconds(1); }
  if (ready && world && g_dirty && !g_scan_on && !tex_job.valid() && g_encoding == 0 && Clock::now() - g_last_change > std::chrono::milliseconds(120)) {
    g_dirty = false;
    auto& ed = g_edits[keyOf(*t)];
    if (!anyEdit(ed) && !hasPaint(*t)) {
      unroot(g_hl);
      if (t->look_p && edited(*t).base) COMBO_LOG("color editor: " + keyOf(*t) + ": no edits, its powered-up textures taken off (GIO_Skin_Base / GIO_Skin_Sss back to the game's)");
      show(*t, Shown{});  // the game's own
      unroot(edited(*t));
      partDone();
    } else {
      const Shown& cur = edited(*t);
      const int raw = cur.base && cur.sss && tex_upload::ready(cur.base) && tex_upload::ready(cur.sss) ? tex_upload::order() : 0;
      tex_job = startEncode(g_worn, ed, g_follow, paintBytes(*t), raw);
      tex_key = keyOf(*t);
      if (!tex_job.valid()) g_dirty = true;  // No thread, so try again next update
    }
  }
  laps.mark("textures started");
  if (tex_job.valid() && tex_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    Pngs png = tex_job.get();
    Shown fresh;
    const Shown cur = edited(*t);
    if (png.raw_base) {
      if (world && !g_scan_on && cur.base && cur.sss && tex_upload::putPair(cur.base, cur.sss, png.w, png.h, png.raw_base, png.raw_sss)) {
        unroot(g_hl);
        show(*t, cur);
        g_smear_stale = true;
      } else {
        g_dirty = true;
        g_last_change = Clock::now() - std::chrono::seconds(1);
      }
    } else if (world && !g_scan_on && importPngs(world, png, fresh, true)) {
      unroot(g_hl);  // the highlight is made again from the new colors
      if (t->look_p && !edited(*t).base)
        COMBO_LOG("color editor: " + keyOf(*t) + "'s powered-up textures put on (GIO_Skin_Base / GIO_Skin_Sss" + (g_open ? ", and BaseMap / SssMap while the editor shows it)" : ")"));
      show(*t, fresh);
      unroot(edited(*t));
      edited(*t) = fresh;
      g_smear_stale = true;  // Effects wearing a copy of this part's material get the new textures now
    } else if (g_scan_on) {
      g_dirty = true;  // a scan's frames are up, so it's made again after the scan
    } else {
      g_status = "Couldn't make the new textures.";
      show(*t, edited(*t));  // takes off whatever was showing, such as a highlight
    }
    if (!g_dirty) partDone();
  }
  laps.mark("textures on");
  // The selection flashes on the fighter a few times (its highlight, then the normal look or black),
  // then the normal look stays. Held while the camera finds the part or maps the model.
  const bool blinking = ready && world && g_open && !g_selected.empty() && g_blinks_left > 0 && !g_scan_on && !g_mapping &&
                        g_focus != Focus::Aim && g_focus != Focus::Settle && g_focus != Focus::Probe;
  if (g_hl_job.valid() && g_hl_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {  // a highlight is done, so turn it on if it's still wanted
    Pngs png = g_hl_job.get();
    const bool wanted = ready && world && g_hl_job_key == keyOf(*t) && (g_hl_job_off ? g_blackout && !g_hl_off.base : !g_hl.base && g_hl_job_sel == g_selected);
    if (wanted) importPngs(world, png, g_hl_job_off ? g_hl_off : g_hl);
  }
  if (blinking && !g_hl_job.valid() && g_encoding == 0) {  // make the flash's textures on a worker thread so the game doesn't wait
    const bool off = g_hl.base && g_blackout && !g_hl_off.base;
    if (!g_hl.base || off) {
      g_hl_job_off = off;
      g_hl_job_sel = off ? std::vector<int>{} : g_selected;
      g_hl_job_key = keyOf(*t);
      g_encoding++;
      try { g_hl_job = std::async(std::launch::async, encodeHighlight, g_worn, g_edits[keyOf(*t)], g_hl_job_sel, g_follow, off || g_blackout); }
      catch (...) { g_encoding--; }  // no thread available, so it's tried again next update
    }
  }
  if (blinking && g_hl.base && (!g_blackout || g_hl_off.base) && Clock::now() - g_blink_at > std::chrono::milliseconds(350)) {
    const bool last = --g_blinks_left == 0;
    g_blink_on = !last && !g_blink_on;
    const Shown& off = g_blackout && g_hl_off.base && !last ? g_hl_off : edited(*t);
    show(*t, g_blink_on && g_hl.base ? g_hl : off);
    g_blink_at = Clock::now();
  }
  laps.mark("highlight");
  if (g_view_dirty) { publish(); g_view_dirty = false; }
  laps.mark("editor view");
}
