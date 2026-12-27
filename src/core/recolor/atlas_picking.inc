namespace {
  // ---- The bone atlas (StriveLabs_colors/atlas/<CHR>.bin, made offline from the game's own mesh files).
  // For each mesh and material slot, a grid over the texture whose cells hold where the surface drawn there is: the
  // bone it moves with, the point in that bone's space and the way it faces. A mirrored part (both legs on one
  // texture) has a point per side. Joined with a part's regions, every region the model draws has places. --------
  struct AtlasPoint { uint16_t cx = 0, cy = 0, bone = 0; int16_t p[3] = {}; int8_t n[3] = {}; };
  struct AtlasMesh {
    int grid = 0;
    std::vector<std::string> bones, slot_names;
    std::vector<int16_t> parent;               // (v2) each bone's parent, -1 for none
    std::vector<std::array<float, 7>> rest;    // (v2) each bone's rest location x y z and rotation x y z w, in the mesh's space
    std::vector<std::vector<AtlasPoint>> slots;
  };
  std::map<std::string, std::map<std::string, AtlasMesh>> g_atlas;  // by character ("SOL", "ANJ_C02"), then mesh name in lower case
  std::string lowered(std::string s) { for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch))); return s; }
  const std::map<std::string, AtlasMesh>& atlasOf(const std::string& chr) {  // Read once a session (empty if there's none or it's bad)
    auto it = g_atlas.find(chr);
    if (it != g_atlas.end()) return it->second;
    std::map<std::string, AtlasMesh>& out = g_atlas[chr];
    const std::vector<uint8_t> b = readBytes(meshFile(chr, kMeshAtlas));
    if (b.empty()) return out;
    size_t o = 0;
    auto take = [&](void* d, size_t n) { if (n > b.size() - o) return false; std::memcpy(d, b.data() + o, n); o += n; return true; };
    auto str = [&](std::string& v) {
      uint16_t n = 0;
      if (!take(&n, 2) || n > b.size() - o) return false;
      v.assign(reinterpret_cast<const char*>(b.data() + o), n);
      o += n;
      return true;
    };
    uint32_t magic = 0, ver = 0, grid = 0, meshes = 0;
    bool ok = take(&magic, 4) && magic == 0x54414C53 /* "SLAT" */ && take(&ver, 4) && (ver == 1 || ver == 2) && take(&grid, 4) && grid >= 8 && grid <= 1024 &&
              take(&meshes, 4) && meshes <= 4096;
    size_t points = 0;
    for (uint32_t m = 0; ok && m < meshes; m++) {
      std::string name;
      uint16_t nb = 0;
      uint32_t ns = 0;
      AtlasMesh am;
      am.grid = static_cast<int>(grid);
      ok = str(name) && take(&nb, 2);
      am.bones.resize(ok ? nb : 0);
      if (ver == 2) { am.parent.assign(am.bones.size(), -1); am.rest.assign(am.bones.size(), {}); }
      for (size_t k = 0; ok && k < am.bones.size(); k++) {
        ok = str(am.bones[k]);
        if (ver == 2) ok = ok && take(&am.parent[k], 2) && am.parent[k] < static_cast<int>(nb) && take(am.rest[k].data(), 28) &&
                           std::all_of(am.rest[k].begin(), am.rest[k].end(), [](float f) { return std::isfinite(f); });
      }
      ok = ok && take(&ns, 4) && ns <= 256;
      for (uint32_t k = 0; ok && k < ns; k++) {
        std::string slot;
        uint32_t n = 0;
        ok = str(slot) && take(&n, 4) && n <= (b.size() - o) / 15;
        std::vector<AtlasPoint> pts(ok ? n : 0);
        for (AtlasPoint& q : pts)
          ok = ok && take(&q.cx, 2) && take(&q.cy, 2) && take(&q.bone, 2) && take(q.p, 6) && take(q.n, 3) && q.bone < nb && q.cx < grid && q.cy < grid;
        points += pts.size();
        am.slots.push_back(std::move(pts));
        am.slot_names.push_back(slot);
      }
      if (ok) out.emplace(lowered(name), std::move(am));  // (the first of a name)
    }
    if (!ok) out.clear();  // A bad file is never trusted: the part is scanned as before
    COMBO_LOG("color editor: bone atlas for " + chr + ": " + (ok ? std::to_string(out.size()) + " meshes, " + std::to_string(points) + " points" : std::string("couldn't be read")));
    return out;
  }
  const AtlasMesh* atlasMesh(const std::string& chr, const std::string& mesh) {  // (a second costume borrows the first's meshes)
    for (const std::string& c : {chr, codeOf(chr)}) {
      const auto& a = atlasOf(c);
      auto it = a.find(mesh);
      if (it != a.end()) return &it->second;
    }
    return nullptr;
  }
  UObject* shownComp(UObject* c) { return standIn(c) ? standIn(c) : c; }  // A hidden model being previewed is on screen in another component
  std::string meshNameOf(UObject* c) { UObject* m = c ? meshOf(shownComp(c)) : nullptr; return m ? lowered(narrow(m->GetName())) : std::string(); }
  // The part's mesh components that are still there (a mesh the game let go mid-round is never asked anything)
  std::vector<UObject*> liveComps(const Target& t) {
    std::vector<UObject*> out;
    if (t.items.size() != t.mids.size() + t.comps.size()) return out;
    for (size_t j = 0; j < t.comps.size(); j++)
      if (t.comps[j] && Kept{t.comps[j], t.items[t.mids.size() + j]}.alive()) out.push_back(t.comps[j]);
    return out;
  }
  // The meshes and material slots wearing the part now, as drawnTick finds them
  struct Wear { UObject* comp = nullptr; std::string mesh; int slot = 0; };
  int slotIndex(UObject* comp, const std::string& slot);
  std::vector<Wear> wearing(const Target& t) {
    std::vector<Wear> out;
    for (UObject* c : liveComps(t)) {
      const std::string mesh = meshNameOf(c);
      if (mesh.empty()) continue;
      const int n = numMaterials(c);
      for (int i = 0; i < n && i < 64; i++)
        if (std::string n0, k0; std::find(t.mids.begin(), t.mids.end(), material(c, i)) != t.mids.end() &&
                                !(outlineOnly(material(c, i)) && !colorSource(material(c, i), n0, k0)))
          out.push_back({c, mesh, i});
    }
    auto tb = g_slot_tables.find(t.chr);
    if (tb == g_slot_tables.end()) {
      tb = g_slot_tables.emplace(t.chr, std::set<std::string>()).first;
      std::ifstream f(meshFile(t.chr, kMeshSlots));
      std::string line;
      while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) tb->second.insert(line);
      }
    }
    if (!tb->second.empty() && !out.empty())
      for (UObject* c : fighterParts()) {
        if (!c || c->GetOuterPrivate() != t.pawn) continue;
        const std::string mesh = meshNameOf(c);
        const AtlasMesh* am = mesh.empty() ? nullptr : atlasMesh(t.chr, mesh);
        if (!am) continue;
        for (size_t s = 0; s < am->slot_names.size() && s < am->slots.size(); s++) {
          if (!tb->second.count(t.kind + "\t" + mesh + "\t" + am->slot_names[s])) continue;
          if (std::any_of(out.begin(), out.end(), [&](const Wear& w) { return w.mesh == mesh && w.slot == static_cast<int>(s); })) continue;
          const int at = slotIndex(shownComp(c), am->slot_names[s]);
          if (at != static_cast<int>(s)) continue;
          out.push_back({shownComp(c), mesh, static_cast<int>(s)});
        }
      }
    return out;
  }
  int slotIndex(UObject* comp, const std::string& slot) {  // The mesh's material index for a slot name, -1 if it hasn't one
    static UFunction* f = fn(STR("/Script/Engine.PrimitiveComponent:GetMaterialIndex"));
    if (!f || !comp) return -2;  // (can't tell)
    const std::wstring w(slot.begin(), slot.end());
    const FName name(w.c_str(), FNAME_Add);
    alignas(8) uint8_t p[16] = {};  // MaterialSlotName at 0, ReturnValue at 8
    std::memcpy(p, &name, sizeof(FName));
    comp->ProcessEvent(f, p);
    return *reinterpret_cast<int32_t*>(p + 8);
  }
  // A part mapped by hand with Remap goes by that mapping from then on, not the atlas (a mod's own model can keep the
  // stock names): a marker beside its parts file says so
  std::map<std::string, bool> g_by_hand;  // by map key, looked at once a session
  std::filesystem::path byHandFile(const std::string& key, const std::string& chr, const std::string& kind) {
    std::filesystem::path f = partsFile(key, chr, kind);
    f.replace_extension(".remapped");
    return f;
  }
  bool wearsModdedMesh(const Target& t);
  bool byHand(const Target& t) {
    const std::string key = mapKey(t);
    if (wearsModdedMesh(t)) {
      static std::set<std::string> told;
      std::error_code ec;
      if (told.insert(key).second && std::filesystem::exists(byHandFile(key, t.chr, kindOf(t)), ec))
        COMBO_LOG("color editor: " + key + " wears a modded mesh, so the atlas made from it is used, not its Remap mapping (kept)");
      return false;
    }
    auto it = g_by_hand.find(key);
    if (it == g_by_hand.end()) {
      std::error_code ec;
      it = g_by_hand.emplace(key, std::filesystem::exists(byHandFile(key, t.chr, kindOf(t)), ec)).first;
    }
    return it->second;
  }
  // Whether the atlas has every mesh and slot wearing the part, at that slot. Why not, for the log
  bool coveredBy(const Target& t, const std::vector<Wear>& wear, std::string* why) {
    if (byHand(t)) { if (why) *why = "it was mapped with Remap"; return false; }
    if (wear.empty()) { if (why) *why = "nothing wears it now"; return false; }
    for (const Wear& w : wear) {
      const AtlasMesh* am = atlasMesh(t.chr, w.mesh);
      if (!am) { if (why) *why = w.mesh + " isn't in it"; return false; }
      if (w.slot >= static_cast<int>(am->slots.size())) { if (why) *why = w.mesh + " has no slot " + std::to_string(w.slot) + " in it"; return false; }
      const int at = slotIndex(w.comp, am->slot_names[static_cast<size_t>(w.slot)]);
      if (at != -2 && at != w.slot) {
        if (why) *why = w.mesh + "'s slot " + std::to_string(w.slot) + " isn't " + am->slot_names[static_cast<size_t>(w.slot)] + " in the game";
        return false;
      }
    }
    return true;
  }
  struct PlacesFor {
    std::weak_ptr<CharMap> map;  // (watched, not held: a map made again is never taken for this one, and an old one is freed)
    std::string wear;
    Clock::time_point checked;
    int grid = 0;
    std::vector<std::vector<std::pair<uint16_t, int>>> cells;  // per atlas cell, the regions in it and their texels
    std::vector<uint16_t> centre;                              // per cell, the region at its middle texel (where the atlas has its point)
    std::vector<std::vector<Place>> by_region;
  };
  std::map<std::string, PlacesFor> g_places;  // by map key
  struct FixChange { uint32_t at; uint16_t before, after; };
  struct FixStep { int id = 0; std::vector<FixChange> ch; };
  struct Fixes {
    std::weak_ptr<CharMap> map;
    bool aside = false;
    std::unordered_map<uint32_t, std::pair<uint16_t, uint16_t>> now;
    std::vector<FixStep> steps;
  };
  std::map<std::string, Fixes> g_fixes;
  int g_fix_id = 0;
  std::filesystem::path fixesFileOfKey(const std::string& mk) {
    const size_t a = mk.find('/'), b = mk.rfind('/');
    return fixesFile(mk.substr(0, a), b > a ? mk.substr(a + 1, b - a - 1) : std::string(), ownOfKey(mk));
  }
  Fixes& fixesOf(const std::string& mk, const std::shared_ptr<CharMap>& m) {
    Fixes& fx = g_fixes[mk];
    if (fx.map.lock() == m) return fx;
    fx = Fixes{};
    fx.map = m;
    std::vector<RegionFix> list;
    std::error_code ec;
    const auto file = fixesFileOfKey(mk);
    const bool main_ok = readFixes(file, *m, list);
    if (!main_ok) {
      fx.aside = std::filesystem::exists(file, ec);
      if (!readFixes(carriedFile(file), *m, list)) list.clear();
    }
    for (const RegionFix& x : list) {
      if (x.at >= m->owner.size()) continue;
      const uint16_t shown = x.now == kHeldOut ? static_cast<uint16_t>(0xFFFF) : x.now;
      if (m->owner[x.at] == shown && x.orig != x.now) fx.now[x.at] = {x.orig, x.now};
    }
    return fx;
  }
  size_t applyFixChanges(const std::string& mk, const std::vector<FixChange>& ch, bool forward) {
    auto mp = g_maps.find(mk);
    if (mp == g_maps.end() || !mp->second) return 0;
    const std::shared_ptr<CharMap> old = mp->second;
    Fixes& fx = fixesOf(mk, old);
    auto nm = std::make_shared<CharMap>(*old);
    const size_t N = nm->owner.size();
    size_t done = 0;
    for (const FixChange& c : ch) {
      const uint16_t from = forward ? c.before : c.after, to = forward ? c.after : c.before;
      if (c.at >= N || from == to || (to != kHeldOut && to != 0xFFFF && to >= nm->regions)) continue;
      auto it = fx.now.find(c.at);
      const uint16_t cur = it != fx.now.end() ? it->second.second : nm->owner[c.at];
      if (cur != from) continue;
      const uint16_t orig = it != fx.now.end() ? it->second.first : cur;
      if (to == orig) { if (it != fx.now.end()) fx.now.erase(it); }
      else if (it != fx.now.end()) it->second.second = to;
      else fx.now.emplace(c.at, std::make_pair(orig, to));
      nm->owner[c.at] = to == kHeldOut ? static_cast<uint16_t>(0xFFFF) : to;
      done++;
    }
    if (!done) return 0;
    nm->held.clear();
    std::vector<RegionFix> list;
    list.reserve(fx.now.size());
    for (const auto& [at, v] : fx.now) {
      list.push_back({at, v.first, v.second});
      if (v.second == kHeldOut) nm->held.push_back(at);
    }
    std::sort(nm->held.begin(), nm->held.end());
    std::sort(list.begin(), list.end(), [](const RegionFix& x, const RegionFix& y) { return x.at < y.at; });
    const auto file = fixesFileOfKey(mk);
    if (fx.aside) {
      std::error_code ec;
      std::filesystem::path aside = withSuffix(file, ".old");
      for (int n = 2; std::filesystem::exists(aside, ec) && n < 100; n++) aside = withSuffix(file, (".old" + std::to_string(n)).c_str());
      std::filesystem::rename(file, aside, ec);
      fx.aside = false;
      COMBO_LOG("color editor: " + mk + "'s region changes were made on another region map, kept as " + aside.filename().string());
    }
    const bool saved = writeFixes(file, *nm, list);
    for (auto& [k, e] : g_equip_refs) if (e.map == old.get()) e.map = nm.get();
    for (auto& [k, d] : g_drawn) if (d.map == old.get()) d.map = nm.get();
    if (g_drawn_job_map == old.get()) g_drawn_job_map = nm.get();
    if (auto pf = g_places.find(mk); pf != g_places.end() && pf->second.map.lock() == old) pf->second.map = nm;
    fx.map = nm;
    mp->second = nm;
    {
      const std::string pre = mk.substr(0, mk.find('/') + 1);
      for (auto& [k, kept] : g_menu_tex)
        if (k.rfind(pre, 0) == 0) kept.edits = (std::filesystem::file_time_type::max)();
    }
    {
      std::lock_guard<std::mutex> lk(g_fix_m);
      if (fx.now.empty()) g_fix_changed.erase(mk); else g_fix_changed.insert(mk);
    }
    g_reown = mk;
    g_view_dirty = true;
    COMBO_LOG("color editor: " + mk + ": " + std::to_string(done) + " texels changed region, " + std::to_string(fx.now.size()) + " differ from the map" +
              (saved ? "" : " (the file couldn't be written)"));
    if (!saved) g_status = "Couldn't save the region changes (a file in use?).";
    return done;
  }
  void regionRequest(const Target& t, const Req& q) {
    const std::string mk = mapKey(t);
    auto mp = g_maps.find(mk);
    if (mp == g_maps.end() || !mp->second || !g_worn) return;
    const std::shared_ptr<CharMap> m = mp->second;
    const Worn& w = *g_worn;
    const int W = m->w, H = m->h;
    if (W <= 0 || H <= 0 || w.owner.size() != m->owner.size() || m->owner.size() != static_cast<size_t>(W) * H) return;
    Fixes& fx = fixesOf(mk, m);
    std::vector<FixChange> ch;
    if (q.kind == kRegionReset) {
      ch.reserve(fx.now.size());
      for (const auto& [at, v] : fx.now) ch.push_back({at, v.second, v.first});
    } else {
      if (q.nums.size() < 4 || q.region >= m->regions) return;
      const uint16_t target = q.region < 0 ? kHeldOut : static_cast<uint16_t>(q.region);
      const float rad = std::clamp(q.nums[0], 1.0f, 256.0f) * 0.5f;
      const bool only_loose = q.nums[1] != 0;
      std::vector<std::pair<float, float>> pts;
      for (size_t i = 2; i + 1 < q.nums.size() && pts.size() < 20000; i += 2)
        if (std::isfinite(q.nums[i]) && std::isfinite(q.nums[i + 1]))
          pts.push_back({std::clamp(q.nums[i], -1.0f, 2.0f) * W, std::clamp(q.nums[i + 1], -1.0f, 2.0f) * H});
      if (pts.empty()) return;
      float lo_x = pts[0].first, hi_x = lo_x, lo_y = pts[0].second, hi_y = lo_y;
      for (const auto& [px, py] : pts) { lo_x = (std::min)(lo_x, px); hi_x = (std::max)(hi_x, px); lo_y = (std::min)(lo_y, py); hi_y = (std::max)(hi_y, py); }
      const int bx0 = std::clamp(static_cast<int>(std::floor(lo_x - rad)), 0, W - 1), bx1 = std::clamp(static_cast<int>(std::floor(hi_x + rad)), 0, W - 1);
      const int by0 = std::clamp(static_cast<int>(std::floor(lo_y - rad)), 0, H - 1), by1 = std::clamp(static_cast<int>(std::floor(hi_y + rad)), 0, H - 1);
      const int bw = bx1 - bx0 + 1, bh = by1 - by0 + 1;
      std::vector<uint8_t> cov(static_cast<size_t>(bw) * bh, 0);
      auto mark = [&](float ax, float ay, float cx, float cy) {
        const int sx0 = std::clamp(static_cast<int>(std::floor((std::min)(ax, cx) - rad)), bx0, bx1), sx1 = std::clamp(static_cast<int>(std::floor((std::max)(ax, cx) + rad)), bx0, bx1);
        const int sy0 = std::clamp(static_cast<int>(std::floor((std::min)(ay, cy) - rad)), by0, by1), sy1 = std::clamp(static_cast<int>(std::floor((std::max)(ay, cy) + rad)), by0, by1);
        const float dx = cx - ax, dy = cy - ay, len2 = dx * dx + dy * dy;
        for (int y = sy0; y <= sy1; y++)
          for (int x = sx0; x <= sx1; x++) {
            const float px = x + 0.5f - ax, py = y + 0.5f - ay;
            const float k = len2 > 0 ? std::clamp((px * dx + py * dy) / len2, 0.0f, 1.0f) : 0.0f;
            const float ex = px - k * dx, ey = py - k * dy;
            if (ex * ex + ey * ey <= rad * rad) cov[static_cast<size_t>(y - by0) * bw + (x - bx0)] = 1;
          }
        for (const auto& [ex, ey] : {std::pair<float, float>{ax, ay}, std::pair<float, float>{cx, cy}}) {
          const int ix = static_cast<int>(std::floor(ex)), iy = static_cast<int>(std::floor(ey));
          if (ix >= bx0 && ix <= bx1 && iy >= by0 && iy <= by1) cov[static_cast<size_t>(iy - by0) * bw + (ix - bx0)] = 1;
        }
      };
      if (pts.size() == 1) mark(pts[0].first, pts[0].second, pts[0].first, pts[0].second);
      for (size_t i = 0; i + 1 < pts.size(); i++) mark(pts[i].first, pts[i].second, pts[i + 1].first, pts[i + 1].second);
      for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
          if (!cov[static_cast<size_t>(y) * bw + x]) continue;
          const uint32_t p = static_cast<uint32_t>(static_cast<size_t>(y + by0) * W + (x + bx0));
          auto it = fx.now.find(p);
          const uint16_t cur = it != fx.now.end() ? it->second.second : m->owner[p];
          if (cur == target) continue;
          const uint16_t seen = cur == kHeldOut ? static_cast<uint16_t>(0xFFFF) : cur != 0xFFFF ? cur : w.owner[p];
          if (target == kHeldOut) {
            if (seen == 0xFFFF) continue;
          } else {
            if (only_loose && seen != 0xFFFF) continue;
            if (cur == 0xFFFF && seen == target) continue;
          }
          ch.push_back({p, cur, target});
        }
    }
    if (ch.empty()) { g_status = q.kind == kRegionReset ? "No region changes on this part." : "Nothing to move there."; return; }
    if (q.kind != kRegionReset && fx.now.size() + ch.size() > kFixMax) { g_status = "Too many texels moved on this part: undo some, or use Reset regions."; return; }
    if (!applyFixChanges(mk, ch, true)) return;
    Fixes& fy = g_fixes[mk];
    fy.steps.push_back({++g_fix_id, std::move(ch)});
    if (fy.steps.size() > 100) fy.steps.erase(fy.steps.begin());
    auto& fh = g_fix_hist[mk];
    fh.first.push_back({g_fix_id, ++g_undo_seq});
    if (fh.first.size() > 100) fh.first.erase(fh.first.begin());
    fh.second.clear();
    g_redo[slotOf(t)].clear();
    g_snap_kind = -1;
  }
  bool regionStep(int id, bool forward) {
    for (auto& [mk, fx] : g_fixes)
      for (const FixStep& st : fx.steps)
        if (st.id == id) {
          const std::string key = mk;
          const std::vector<FixChange> ch = st.ch;
          applyFixChanges(key, ch, forward);
          return true;
        }
    return false;
  }
// Each region's places, worked out when the part's regions or what wears it change. Null when the part isn't all
// in an atlas, and then it's mapped by scanning as before.
const std::vector<std::vector<Place>>* placesFor(const Target& t) {
  auto mp = g_maps.find(mapKey(t));
  if (mp == g_maps.end() || !mp->second || mp->second->regions <= 0) return nullptr;
  PlacesFor& pf = g_places[mapKey(t)];
  const bool same_map = pf.map.lock() == mp->second;
  if (same_map && Clock::now() - pf.checked < std::chrono::milliseconds(250))
    return pf.by_region.empty() ? nullptr : &pf.by_region;
  pf.checked = Clock::now();
  const auto wear = wearing(t);
  std::string sig;
  for (const Wear& w : wear) sig += w.mesh + "#" + std::to_string(w.slot) + ";";
  if (same_map && pf.wear == sig) return pf.by_region.empty() ? nullptr : &pf.by_region;
  const auto t0 = Clock::now();
  if (!same_map) { pf.cells.clear(); pf.centre.clear(); pf.grid = 0; }
  pf.map = mp->second;
  pf.wear = sig;
  pf.by_region.clear();
  std::string why;
  if (!coveredBy(t, wear, &why)) {
    COMBO_LOG("color editor: " + mapKey(t) + " isn't placed from a bone atlas (" + why + "), so it's mapped by scanning");
    return nullptr;
  }
  const CharMap& m = *mp->second;
  const int G = atlasMesh(t.chr, wear.front().mesh)->grid;
  if (pf.grid != G) {  // The regions in each cell, once per map
    pf.grid = G;
    pf.cells.assign(static_cast<size_t>(G) * G, {});
    pf.centre.assign(static_cast<size_t>(G) * G, 0xFFFF);
    for (int cy = 0; cy < G; cy++)
      for (int cx = 0; cx < G; cx++) {
        const int x0 = cx * m.w / G, x1 = (cx + 1) * m.w / G, y0 = cy * m.h / G, y1 = (cy + 1) * m.h / G;
        auto& in = pf.cells[static_cast<size_t>(cy) * G + cx];
        for (int y = y0; y < y1; y++)
          for (int x = x0; x < x1; x++) {
            const uint16_t r = m.owner[static_cast<size_t>(y) * m.w + x];
            if (r >= m.regions) continue;
            auto c = std::find_if(in.begin(), in.end(), [&](const auto& e) { return e.first == r; });
            if (c == in.end()) in.push_back({r, 1});
            else c->second++;
          }
        const int mx = (std::min)(m.w - 1, (x0 + x1) / 2), my = (std::min)(m.h - 1, (y0 + y1) / 2);
        pf.centre[static_cast<size_t>(cy) * G + cx] = m.owner[static_cast<size_t>(my) * m.w + mx];
      }
  }
  // Each region keeps up to 128 places, spread over all it has: counted first, then every k-th kept
  std::vector<int> total(static_cast<size_t>(m.regions), 0), seen(static_cast<size_t>(m.regions), 0);
  for (int pass = 0; pass < 2; pass++)
    for (const Wear& w : wear) {
      const AtlasMesh* am = atlasMesh(t.chr, w.mesh);
      if (am->grid != G) continue;
      for (const AtlasPoint& q : am->slots[static_cast<size_t>(w.slot)]) {
        const size_t cell = static_cast<size_t>(q.cy) * G + q.cx;
        for (const auto& [r, n] : pf.cells[cell]) {
          if (pass == 0) { total[r]++; continue; }
          const int every = (total[r] + 127) / 128;
          if (seen[r]++ % every) continue;
          if (pf.by_region.empty()) pf.by_region.resize(static_cast<size_t>(m.regions));
          Place pl;
          pl.mesh = w.mesh;
          pl.bone = am->bones[q.bone];
          pl.am = am;
          pl.bi = q.bone;
          for (int k = 0; k < 3; k++) { pl.p[k] = q.p[k] * 0.1f; pl.n[k] = q.n[k] / 127.0f; }
          pl.own = pf.centre[cell] == r;
          pf.by_region[r].push_back(std::move(pl));
        }
      }
    }
  int placed = 0;
  for (const auto& l : pf.by_region) placed += l.empty() ? 0 : 1;
  COMBO_LOG("color editor: " + mapKey(t) + " placed from the bone atlas: " + std::to_string(placed) + " of " + std::to_string(m.regions) + " regions (" +
            std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count()) + " ms)");
  if (!placed) pf.by_region.clear();
  return pf.by_region.empty() ? nullptr : &pf.by_region;
}
bool atlasCovers(const Target& t) { return coveredBy(t, wearing(t), nullptr); }
  // A bone's place in the world now (its rotation x y z w, location and scale), or false if the mesh hasn't that bone
  bool boneWorld(UObject* comp, const std::string& bone, float q[4], float loc[3], float scale[3]) {
    static UFunction* gi = fn(STR("/Script/Engine.SkinnedMeshComponent:GetBoneIndex"));
    static UFunction* gst = fn(STR("/Script/Engine.SceneComponent:GetSocketTransform"));
    if (!comp || !gi || !gst) return false;
    const std::wstring w(bone.begin(), bone.end());
    const FName name(w.c_str(), FNAME_Add);
    alignas(8) uint8_t pi[16] = {};  // BoneName at 0, ReturnValue at 8
    std::memcpy(pi, &name, sizeof(FName));
    comp->ProcessEvent(gi, pi);
    if (*reinterpret_cast<int32_t*>(pi + 8) < 0) return false;
    alignas(16) uint8_t p[96] = {};  // InSocketName at 0, TransformSpace at 8 (RTS_World), ReturnValue (FTransform) at 16
    std::memcpy(p, &name, sizeof(FName));
    comp->ProcessEvent(gst, p);
    const float* x = reinterpret_cast<const float*>(p + 16);  // rotation x y z w, location x y z _, scale x y z _
    for (int k = 0; k < 4; k++) q[k] = x[k];
    for (int k = 0; k < 3; k++) { loc[k] = x[4 + k]; scale[k] = x[8 + k]; }
    return std::isfinite(loc[0]) && std::isfinite(loc[1]) && std::isfinite(loc[2]);
  }
  void rotateBy(const float q[4], const float v[3], float out[3]) {  // v + 2 u x (u x v + w v)
    const float u[3] = {q[0], q[1], q[2]}, w = q[3];
    const float c1[3] = {u[1] * v[2] - u[2] * v[1] + w * v[0], u[2] * v[0] - u[0] * v[2] + w * v[1], u[0] * v[1] - u[1] * v[0] + w * v[2]};
    out[0] = v[0] + 2.0f * (u[1] * c1[2] - u[2] * c1[1]);
    out[1] = v[1] + 2.0f * (u[2] * c1[0] - u[0] * c1[2]);
    out[2] = v[2] + 2.0f * (u[0] * c1[1] - u[1] * c1[0]);
  }
  using part_preview::PickVert;
  using part_preview::PickInf;
  using part_preview::PickSlot;
  using part_preview::PickBone;
  using part_preview::PickMesh;
  using part_preview::readPick;
  struct PickXf { bool ok = false; float q[4] = {}, loc[3] = {}, sc[3] = {}; };
  struct GeoHit { bool hit = false; float t = 0, u = 0, v = 0; std::string mesh, slot, kind; size_t tris = 0; UObject* comp = nullptr; };
  void pickMesh(const PickMesh& pm, const std::string& mesh, const std::vector<PickXf>& xf, const float ro[3], const float rd[3], GeoHit& best) {
    std::vector<float> wp;
    for (const PickSlot& s : pm.slots) {
      wp.assign(s.verts.size() * 3, std::numeric_limits<float>::quiet_NaN());
      for (size_t i = 0; i < s.verts.size(); i++) {
        const PickVert& v = s.verts[i];
        const float P[3] = {s.plo[0] + (v.p[0] + 32768) / 65535.0f * s.pspan[0], s.plo[1] + (v.p[1] + 32768) / 65535.0f * s.pspan[1],
                            s.plo[2] + (v.p[2] + 32768) / 65535.0f * s.pspan[2]};
        float acc[3] = {0, 0, 0}, wsum = 0;
        for (uint32_t k = s.first[i]; k < s.first[i + 1]; k++) {
          const PickInf& f = s.inf[k];
          const float w = f.w / 65535.0f;
          if (w <= 0 || f.b >= xf.size() || f.b >= pm.bones.size() || !xf[f.b].ok) continue;
          const PickBone& bn = pm.bones[f.b];
          const PickXf& x = xf[f.b];
          const float d[3] = {P[0] - bn.pos[0], P[1] - bn.pos[1], P[2] - bn.pos[2]};
          float l[3], wv[3];
          rotateBy(bn.inv, d, l);
          const float ls[3] = {l[0] * x.sc[0], l[1] * x.sc[1], l[2] * x.sc[2]};
          rotateBy(x.q, ls, wv);
          for (int c = 0; c < 3; c++) acc[c] += w * (wv[c] + x.loc[c]);
          wsum += w;
        }
        if (wsum > 0) for (int c = 0; c < 3; c++) wp[i * 3 + c] = acc[c] / wsum;
      }
      for (size_t k = 0; k + 2 < s.tris.size(); k += 3) {
        const uint32_t i0 = s.tris[k], i1 = s.tris[k + 1], i2 = s.tris[k + 2];
        const float* a = &wp[i0 * 3];
        const float* b = &wp[i1 * 3];
        const float* c = &wp[i2 * 3];
        if (!std::isfinite(a[0]) || !std::isfinite(b[0]) || !std::isfinite(c[0])) continue;
        best.tris++;
        const float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        const float p[3] = {rd[1] * e2[2] - rd[2] * e2[1], rd[2] * e2[0] - rd[0] * e2[2], rd[0] * e2[1] - rd[1] * e2[0]};
        const float det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
        if (std::fabs(det) < 1e-12f) continue;
        const float inv = 1.0f / det;
        const float tv[3] = {ro[0] - a[0], ro[1] - a[1], ro[2] - a[2]};
        const float u = (tv[0] * p[0] + tv[1] * p[1] + tv[2] * p[2]) * inv;
        if (u < 0 || u > 1) continue;
        const float q[3] = {tv[1] * e1[2] - tv[2] * e1[1], tv[2] * e1[0] - tv[0] * e1[2], tv[0] * e1[1] - tv[1] * e1[0]};
        const float v = (rd[0] * q[0] + rd[1] * q[1] + rd[2] * q[2]) * inv;
        if (v < 0 || u + v > 1) continue;
        const float tt = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * inv;
        if (tt <= 0.5f || (best.hit && tt >= best.t)) continue;
        const float w0 = 1.0f - u - v;
        const PickVert& v0 = s.verts[i0];
        const PickVert& v1 = s.verts[i1];
        const PickVert& v2 = s.verts[i2];
        best.hit = true;
        best.t = tt;
        best.u = s.lo[0] + (w0 * v0.uv[0] + u * v1.uv[0] + v * v2.uv[0]) / 65535.0f * s.span[0];
        best.v = s.lo[1] + (w0 * v0.uv[1] + u * v1.uv[1] + v * v2.uv[1]) / 65535.0f * s.span[1];
        best.mesh = mesh;
        best.slot = s.name;
        best.kind = s.kind;
      }
    }
  }
  std::map<std::string, std::map<std::string, PickMesh>> g_pick_data;
  struct GeoWait { bool on = false; UObject* pawn = nullptr; std::string kind; float u = 0, v = 0; Clock::time_point until; };
  GeoWait g_geo_wait;
  bool geoPick(const Target& t, float fx, float fy, GeoHit& best) {
    auto it = g_pick_data.find(t.chr);
    if (it == g_pick_data.end()) {
      it = g_pick_data.emplace(t.chr, std::map<std::string, PickMesh>()).first;
      const std::vector<uint8_t> b = readBytes(meshFile(t.chr, kMeshPick));
      if (!b.empty() && !readPick(b, it->second)) it->second.clear();
      COMBO_LOG("color editor: pick data for " + t.chr + ": " + (b.empty() ? std::string("no file") : std::to_string(it->second.size()) + " meshes"));
    }
    if (it->second.empty()) return false;
    if (g_vw <= 0.0f || g_vh <= 0.0f) readViewport();
    std::array<float, 6> ray{};
    if (g_vw <= 0.0f || g_vh <= 0.0f || !toRay(fx * g_vw, fy * g_vh, ray)) {
      COMBO_LOG("color editor: pick by the model: no view ray, so the scan is used");
      return false;
    }
    std::set<UObject*> done;
    int meshes = 0;
    std::string names;
    UObject* hit_comp = nullptr;
    for (UObject* c : fighterParts()) {
      if (!c || c->GetOuterPrivate() != t.pawn) continue;
      UObject* sc = shownComp(c);
      if (!sc || !done.insert(sc).second || !isVisible(sc)) continue;
      UObject* m = meshOf(sc);
      if (!m) continue;
      const std::string name = lowered(narrow(m->GetName()));
      auto pm = it->second.find(name);
      if (pm == it->second.end()) continue;
      std::vector<PickXf> xf(pm->second.bones.size());
      for (size_t i = 0; i < xf.size(); i++) {
        if (!pm->second.bones[i].used) continue;
        PickXf& x = xf[i];
        x.ok = boneWorld(sc, pm->second.bones[i].name, x.q, x.loc, x.sc) && std::fabs(x.sc[0]) >= 0.01f && std::fabs(x.sc[1]) >= 0.01f && std::fabs(x.sc[2]) >= 0.01f;
      }
      const float before = best.hit ? best.t : -1.0f;
      pickMesh(pm->second, name, xf, ray.data(), ray.data() + 3, best);
      if (best.hit && best.t != before) hit_comp = sc;
      meshes++;
      names += " " + name;
    }
    best.comp = hit_comp;
    COMBO_LOG("color editor: pick by the model at " + std::to_string(static_cast<int>(fx * g_vw)) + "," + std::to_string(static_cast<int>(fy * g_vh)) + " of " +
              std::to_string(static_cast<int>(g_vw)) + "x" + std::to_string(static_cast<int>(g_vh)) + ": " + std::to_string(meshes) + " meshes," + names + ", " +
              std::to_string(best.tris) + " triangles: " +
              (best.hit ? best.mesh + " " + best.slot + " (" + best.kind + ") at " + std::to_string(best.u) + " " + std::to_string(best.v) + ", " + std::to_string(static_cast<int>(best.t)) + " away"
                        : std::string("nothing under it")));
    if (best.hit && hit_comp)
      for (int i = 0, n = numMaterials(hit_comp); i < n && i < 16; i++) {
        UObject* m = material(hit_comp, i);
        if (!m) { COMBO_LOG("color editor: pick: " + best.mesh + " slot " + std::to_string(i) + ": no material"); continue; }
        std::string part = "of no part";
        for (const Target& o : g_targets)
          if (o.pawn == t.pawn && std::find(o.mids.begin(), o.mids.end(), m) != o.mids.end()) { part = "takes the recolor of " + o.kind; break; }
        UObject* b = getTexture(m, STR("BaseMap"));
        UObject* s = getTexture(m, STR("SssMap"));
        COMBO_LOG("color editor: pick: " + best.mesh + " slot " + std::to_string(i) + ": " + narrow(m->GetName()) + " (parent " + (parentOf(m) ? narrow(parentOf(m)->GetName()) : std::string("none")) +
                  (isDynamic(m) ? ", dynamic" : ", not dynamic") + ") BaseMap " + (b ? narrow(b->GetName()) : std::string("-")) + " SssMap " + (s ? narrow(s->GetName()) : std::string("-")) +
                  (outlineOnly(m) ? ", outline only" : "") + ": " + part);
      }
    return best.hit;
  }
  void geoSelect(const Target& t, float u, float v) {
    const Worn& w = *g_worn;
    const int W = w.base.w, H = w.base.h;
    if (W <= 0 || H <= 0 || w.owner.size() != static_cast<size_t>(W) * H) return;
    const int tx = std::clamp(static_cast<int>(std::floor((u - std::floor(u)) * W)), 0, W - 1), ty = std::clamp(static_cast<int>(std::floor((v - std::floor(v)) * H)), 0, H - 1);
    int found = -1, dist = 1 << 30;
    for (int dy = -3; dy <= 3; dy++)
      for (int dx = -3; dx <= 3; dx++) {
        const int x = tx + dx, y = ty + dy;
        if (x < 0 || y < 0 || x >= W || y >= H) continue;
        const uint16_t r = w.owner[static_cast<size_t>(y) * W + x];
        if (r == 0xFFFF || dx * dx + dy * dy >= dist) continue;
        dist = dx * dx + dy * dy;
        found = r;
      }
    if (found < 0) {
      g_status = "No color region at that spot.";
      COMBO_LOG("color editor: pick by the model: texel " + std::to_string(tx) + "," + std::to_string(ty) + " of " + keyOf(t) + " is in no region");
      return;
    }
    auto mp = g_maps.find(mapKey(t));
    const std::vector<int> lead = leadersOf(t, mp != g_maps.end() ? mp->second->regions : 0);
    const int row = found < static_cast<int>(lead.size()) ? lead[static_cast<size_t>(found)] : found;
    g_pick_choices.assign(1, row);
    g_picked = row;
    g_pick_serial++;
    g_pick_quiet = true;
    std::string on;
    if (mp != g_maps.end() && static_cast<size_t>(found) < mp->second->piece.size() && mp->second->piece[static_cast<size_t>(found)] < mp->second->piece_names.size())
      on = mp->second->piece_names[mp->second->piece[static_cast<size_t>(found)]];
    g_status = "Picked region " + std::to_string(row + 1) + (on.empty() ? std::string(".") : " (" + on + ").");
    COMBO_LOG("color editor: pick by the model: texel " + std::to_string(tx) + "," + std::to_string(ty) + " of " + keyOf(t) + " is region " + std::to_string(found + 1) +
              ", row " + std::to_string(row + 1) + (on.empty() ? std::string() : ", piece " + on));
  }
  void geoTake(const Target& t, const GeoHit& h) {
    if (!h.kind.empty() && h.kind[0] == '!') {
      const size_t bar = h.kind.find('|');
      const std::string mat = bar == std::string::npos ? std::string() : h.kind.substr(bar + 1);
      const std::string what = h.mesh + (mat.empty() ? std::string() : " (" + mat + ")");
      int owner = -1;
      g_geo_wait.on = false;
      std::vector<UObject*> hit_mats;
      if (h.comp)
        for (int k = 0, n = numMaterials(h.comp); k < n && k < 64; k++) {
          UObject* m = material(h.comp, k);
          if (!m) continue;
          const std::string name = lowered(isDynamic(m) && parentOf(m) ? narrow(parentOf(m)->GetName()) : narrow(m->GetName()));
          if (mat.empty() || name == lowered(mat)) hit_mats.push_back(m);
        }
      for (size_t i = 0; i < g_targets.size() && owner < 0 && !hit_mats.empty(); i++) {
        const Target& o = g_targets[i];
        if (o.pawn != t.pawn || o.look_p || o.no_part) continue;
        for (const VecGroup& g : vecsOf(o)) {
          const bool worn = std::any_of(hit_mats.begin(), hit_mats.end(), [&](UObject* m) { return std::find(g.mids.begin(), g.mids.end(), m) != g.mids.end(); });
          if (worn) { owner = static_cast<int>(i); break; }
        }
      }
      if (owner < 0) {
        g_status = "That is " + what + ": it has no color regions and no part lists colors for it.";
      } else {
        g_status = "That is " + what + ": no color regions. Its colors are under Material colors on " + partLabel(t.chr, g_targets[static_cast<size_t>(owner)].kind) + ".";
        if (owner != g_target) {
          std::lock_guard<std::mutex> lock(g_m);
          g_reqs.push_back({kPart, owner, 2});
        }
      }
      COMBO_LOG("color editor: pick by the model: " + what + " has no part texture; " +
                (owner < 0 ? std::string("no part lists its material colors") : "its material colors are listed on " + g_targets[static_cast<size_t>(owner)].kind));
      return;
    }
    int idx = -1;
    for (size_t i = 0; i < g_targets.size(); i++)
      if (g_targets[i].pawn == t.pawn && !g_targets[i].look_p && !g_targets[i].no_part && g_targets[i].kind == h.kind) { idx = static_cast<int>(i); break; }
    if (idx < 0) {
      g_status = "That is on " + partLabel(t.chr, h.kind) + ", which isn't in this fighter's parts now.";
      return;
    }
    if (idx == g_target) { geoSelect(t, h.u, h.v); return; }
    g_geo_wait = GeoWait{true, t.pawn, h.kind, h.u, h.v, Clock::now() + std::chrono::seconds(15)};
    {
      std::lock_guard<std::mutex> lock(g_m);
      g_reqs.push_back({kPart, idx, 2});
    }
    g_status = "That is on " + partLabel(t.chr, h.kind) + ": switching to it...";
  }
  bool spotComponent(const Kept& k, const SpotGroup& group) {
    if (!k.alive() || !group.tpl.alive() || g_hid.count(k.obj)) return false;
    auto** tpl = k.obj->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
    return tpl && *tpl == group.tpl.obj;
  }
  void restoreSpot() {
    if (g_spot.current < 0) return;
    const auto& group = g_spot.groups[static_cast<size_t>(g_spot.current)];
    for (const Kept& k : g_spot.hidden)
      if (spotComponent(k, group)) setVisible(k.obj, true);
    g_spot.hidden.clear();
    g_spot.current = -1;
  }
  void probeRestore() {
    for (ProbeSlot& s : g_probe.slots) {
      if (s.comp.alive() && s.orig.alive() && material(s.comp.obj, s.slot) != s.orig.obj) setMaterial(s.comp.obj, s.slot, s.orig.obj);
      probeLetGo(s);
    }
  }
  void probeEnd(const std::string& status) {
    if (spotActive()) { restoreSpot(); g_spot = {}; }
    else probeRestore();
    {
      std::lock_guard<std::mutex> lk(g_probe_m);
      g_probe.on = g_probe.screen = g_probe.grabbed = false;
      g_probe.frame = -1;
      std::vector<uint8_t>().swap(g_probe.rgb);
    }
    g_status = status;
    g_view_dirty = true;
  }
  // Particle components are pooled. Only touch visible instances of the same
  // template, and test all instances of a template together (one set of controls).
  void startSpot(const Target& t) {
    g_view_dirty = true;
    if (g_probe.on || g_probe_wanted || g_mapping || g_scan_on || g_pick_scanning || g_pick_wanted || setupRunning()) {
      g_status = "Wait for the current scan to finish.";
      return;
    }
    if (g_cap_slot != slotOf(t) || !g_fight || asw_engine::get() != g_fight) {
      g_status = "Play the move and pause on the effect first.";
      return;
    }
    SpotScan scan;
    scan.slot = g_cap_slot;
    const std::string own = "/Chara/" + codeOf(t.chr) + "/";
    for (const Kept& k : g_smear_pool) {
      if (!k.alive() || g_hid.count(k.obj) || !isActive(k.obj) || !isVisible(k.obj)) continue;
      auto** tp = k.obj->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
      if (!tp || !*tp) continue;
      auto it = std::find_if(scan.groups.begin(), scan.groups.end(), [&](const SpotGroup& g) { return g.tpl.obj == *tp; });
      if (it == scan.groups.end()) {
        const std::string path = narrow((*tp)->GetPathName());
        if (path.find(own) == std::string::npos && (path.find("/Chara/CMN/") == std::string::npos || path.find("/BG_PTC/") != std::string::npos)) continue;
        if (scan.groups.size() >= 40) { g_status = "Too many active effects. Pause on a quieter frame."; return; }
        capAdd(*tp);
        scan.groups.push_back({narrow((*tp)->GetName()), keep(*tp), {}});
        it = std::prev(scan.groups.end());
      }
      it->components.push_back(k);
    }
    if (scan.groups.empty()) { g_status = "No visible particles. Replay the move and pause while the effect is up."; return; }
    scan.map = std::make_shared<fx_search::SpotMap>();
    g_spot = std::move(scan);
    {
      std::lock_guard<std::mutex> lock(g_probe_m);
      g_probe.slots.clear();
      g_probe.shots.assign(g_spot.groups.size() * 2 + 1, {});
      ++g_probe.id;
      g_probe.screen = true;
      g_probe.xy[0] = g_probe.xy[1] = 0.5f;
      g_probe.frame = 0;
      g_probe.grabbed = g_probe.failed = false;
      g_probe.why.clear();
      g_probe.ms = nowMs();
      g_probe.pawn = t.pawn;
      g_probe.since = Clock::now();
      g_probe.on = true;
    }
    g_blinks_left = 0;
    g_status = "Scanning " + std::to_string(g_spot.groups.size()) + " active effects...";
  }
  void tickSpot() {
    const Target* t = target();
    if (!g_open || !t || t->pawn != g_probe.pawn || slotOf(*t) != g_spot.slot || g_cap_slot != g_spot.slot ||
        asw_engine::get() != g_fight || g_mapping || g_scan_on || g_pick_scanning || Clock::now() - g_probe.since > std::chrono::seconds(24)) {
      probeEnd("Effect scan interrupted. Pause and try again.");
      return;
    }
    if (g_spot.ready) return;
    std::vector<uint8_t> rgb;
    int frame, w, h;
    bool failed;
    {
      std::lock_guard<std::mutex> lock(g_probe_m);
      failed = g_probe.failed;
      if (!failed && !g_probe.grabbed) return;
      frame = g_probe.frame;
      w = g_probe.width;
      h = g_probe.height;
      rgb.swap(g_probe.rgb);
      g_probe.frame = -1;  // ignore stale readbacks while visibility is changing
    }
    auto& map = *g_spot.map;
    if (failed || w <= 0 || h <= 0 || rgb.size() != static_cast<size_t>(w) * h * 3 ||
        (frame && (map.width != w || map.height != h))) {
      probeEnd("Couldn't read a consistent picture. Try again.");
      return;
    }
    if (!frame) { map.width = w; map.height = h; }
    if (frame % 2) {
      if (!g_spot.hidden.empty()) g_spot.masked = std::move(rgb);
      restoreSpot();
    } else {
      if (frame && !g_spot.masked.empty()) {
        map.add(g_spot.groups[static_cast<size_t>(frame / 2 - 1)].name, g_spot.before, g_spot.masked, rgb);
        std::vector<uint8_t>().swap(g_spot.masked);
      }
      g_spot.before = std::move(rgb);
    }
    if (frame == static_cast<int>(g_spot.groups.size()) * 2) {
      std::vector<uint8_t>().swap(g_spot.before);
      if (std::none_of(map.layers.begin(), map.layers.end(), [](const auto& layer) {
            return std::any_of(layer.begin(), layer.end(), [](uint8_t n) { return n != 0; });
          })) {
        probeEnd("No clear particle changes. Try another frame.");
        return;
      }
      g_spot.ready = true;
      g_probe.since = Clock::now();
      g_status = "Hover an effect. Click to pin, Esc to exit.";
      g_view_dirty = true;
      return;
    }
    // Even frames are normal. Odd frames hide one group, then the next normal
    // frame checks that the same image came back before crediting the group.
    if (frame % 2 == 0) {
      g_spot.current = frame / 2;
      const auto& group = g_spot.groups[static_cast<size_t>(g_spot.current)];
      for (const auto& k : group.components) {
        if (!spotComponent(k, group) || !isVisible(k.obj) || !isActive(k.obj)) continue;
        g_spot.hidden.push_back(k);
        setVisible(k.obj, false);
      }
    }
    std::lock_guard<std::mutex> lock(g_probe_m);
    g_probe.frame = frame + 1;
    g_probe.grabbed = false;
    g_probe.ms = nowMs();
  }
  void probeTick(const Target* t, bool ready) {
    if (spotActive()) return;
    static UObject* marker = nullptr;
    if (g_probe_wanted && t && ready && !g_probe.on && !g_pick_scanning && !g_scan_on) {
      g_probe_wanted = false;
      if (!marker) marker = loadAsset(L"/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial");
      if (!marker) {
        g_status = "Couldn't look: the engine's default material isn't loaded.";
        COMBO_LOG("color editor: what draws this: the engine's default material couldn't be loaded");
        g_view_dirty = true;
        return;
      }
      std::vector<ProbeSlot> slots;
      std::set<UObject*> done;
      for (UObject* c : fighterParts()) {
        if (!c || c->GetOuterPrivate() != t->pawn) continue;
        UObject* sc = shownComp(c);
        if (!sc || !done.insert(sc).second || !isVisible(sc)) continue;
        const std::string mesh = meshNameOf(c);
        for (int i = 0, n = numMaterials(sc); i < n && i < 16 && slots.size() < 48; i++) {
          UObject* m = material(sc, i);
          if (!m || m == marker) continue;
          ProbeSlot s;
          s.comp = keep(sc);
          s.orig = keep(m);
          s.slot = i;
          s.mesh = mesh;
          s.mat = isDynamic(m) && parentOf(m) ? narrow(parentOf(m)->GetName()) : narrow(m->GetName());
          for (const Target& o : g_targets)
            if (o.pawn == t->pawn && std::find(o.mids.begin(), o.mids.end(), m) != o.mids.end()) { s.by = partLabel(o.chr, o.kind); break; }
          if (s.by.empty())
            if (auto known = g_decal_of.find(m); known != g_decal_of.end()) s.by = known->second.second + "'s \"" + kDecalLabel + "\" row (material " + narrow(m->GetName()) + ")";
          if (s.by.empty())
            if (auto ow = g_vec_owner.find(m); ow != g_vec_owner.end() && !isDecal(m)) {
              const size_t cut = ow->second.rfind('/');
              s.by = "the Material colors of " + partLabel(t->chr, cut == std::string::npos ? ow->second : ow->second.substr(cut + 1));
            }
          slots.push_back(std::move(s));
        }
      }
      if (slots.empty()) { g_status = "Nothing of the fighter is on screen."; g_view_dirty = true; return; }
      {
        std::lock_guard<std::mutex> lk(g_probe_m);
        g_probe.shots.assign(slots.size() + 2, {});
        g_probe.slots = std::move(slots);
        g_probe.id++;
        g_probe.frame = 0;
        g_probe.grabbed = g_probe.failed = false;
        g_probe.why.clear();
        g_probe.ms = nowMs();
        g_probe.pawn = t->pawn;
        g_probe.since = Clock::now();
        g_probe.on = true;
      }
      g_blinks_left = 0;
      COMBO_LOG("color editor: what draws this: looking at " + std::to_string(static_cast<int>(g_probe.xy[0] * 1000)) + "," + std::to_string(static_cast<int>(g_probe.xy[1] * 1000)) +
                " (thousandths of the screen), " + std::to_string(g_probe.slots.size()) + " material slots on the fighter's visible meshes");
      g_status = "Looking at what draws that...";
      g_view_dirty = true;
      return;
    }
    if (!g_probe.on) return;
    bool grabbed = false, failed = false;
    int frame = 0;
    std::string why;
    { std::lock_guard<std::mutex> lk(g_probe_m); grabbed = g_probe.grabbed; failed = g_probe.failed; frame = g_probe.frame; why = g_probe.why; }
    if (failed) { COMBO_LOG("color editor: what draws this: the screen couldn't be read: " + why); probeEnd("Couldn't read the screen: " + why); return; }
    if (!t || t->pawn != g_probe.pawn || !ready || Clock::now() - g_probe.since > std::chrono::seconds(25)) {
      COMBO_LOG("color editor: what draws this: stopped at frame " + std::to_string(frame) + " (the fighter changed or it took too long)");
      probeEnd("Couldn't look there.");
      return;
    }
    if (!grabbed) return;
    const int n = static_cast<int>(g_probe.slots.size());
    if (frame >= 1 && frame <= n) {
      ProbeSlot& s = g_probe.slots[static_cast<size_t>(frame - 1)];
      if (s.comp.alive() && s.orig.alive()) setMaterial(s.comp.obj, s.slot, s.orig.obj);
      probeLetGo(s);
    }
    if (frame <= n) {
      const int next = frame + 1;
      if (next >= 1 && next <= n) {
        ProbeSlot& s = g_probe.slots[static_cast<size_t>(next - 1)];
        if (s.comp.alive() && s.orig.alive()) {
          probeHold(s);
          setMaterial(s.comp.obj, s.slot, marker);
        }
      }
      std::lock_guard<std::mutex> lk(g_probe_m);
      g_probe.frame = next;
      g_probe.grabbed = false;
      g_probe.ms = nowMs();
      return;
    }
    std::vector<std::array<uint8_t, 75>> shots;
    { std::lock_guard<std::mutex> lk(g_probe_m); shots = g_probe.shots; }
    auto differ = [&](size_t a, size_t b) {
      int sum = 0;
      for (int k = 0; k < 75; k++) sum += std::abs(static_cast<int>(shots[a][static_cast<size_t>(k)]) - static_cast<int>(shots[b][static_cast<size_t>(k)]));
      return sum / 75.0f;
    };
    const float moved = differ(0, static_cast<size_t>(n) + 1);
    const float least = (std::max)(10.0f, moved * 3.0f);
    std::vector<std::pair<float, int>> order;
    for (int i = 0; i < n; i++) order.push_back({differ(0, static_cast<size_t>(i) + 1), i});
    std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    char head[160];
    snprintf(head, sizeof(head), "color editor: what draws this: the spot's own color #%02X%02X%02X; change between the first and last untouched frames %.1f (a slot counts from %.1f)",
             shots[0][36], shots[0][37], shots[0][38], moved, least);
    COMBO_LOG(head);
    for (const auto& [d, i] : order) {
      const ProbeSlot& s = g_probe.slots[static_cast<size_t>(i)];
      char b[64];
      snprintf(b, sizeof(b), "%.1f", d);
      COMBO_LOG("color editor: what draws this:   " + s.mesh + " slot " + std::to_string(s.slot) + " " + s.mat + ": changed the spot by " + b +
                (d >= least ? " (draws it)" : "") + ", " + (s.by.empty() ? std::string("recolored by no part") : "recolored by " + s.by));
    }
    std::string status;
    if (moved > 20.0f) status = "The picture was moving. Freeze the fight and try again.";
    else if (order.empty() || order.front().first < least) status = "Nothing of the fighter draws that spot.";
    else {
      const ProbeSlot& s = g_probe.slots[static_cast<size_t>(order.front().second)];
      status = "Drawn by " + s.mesh + " slot " + std::to_string(s.slot) + ", " + s.mat + (s.by.empty() ? " (no part recolors it)" : " (" + s.by + ")");
      int more = 0;
      for (const auto& [d, i] : order) more += d >= least ? 1 : 0;
      if (more > 1) status += ", and " + std::to_string(more - 1) + " more over it (see the log)";
    }
    probeEnd(status);
  }
  // The places' components: those drawn now, by mesh name (a hidden mesh keeps its bones wherever they were left),
  // or all of them if none is
  struct Comps { std::map<std::string, UObject*> by_mesh; std::vector<UObject*> drawn; };
  Comps compsByMesh(const Target& t) {
    Comps all, drawn;
    for (UObject* c : liveComps(t))
      if (const std::string mesh = meshNameOf(c); !mesh.empty()) {
        if (all.by_mesh.emplace(mesh, shownComp(c)).second) all.drawn.push_back(shownComp(c));
        if (drawnLately(shownComp(c)) && drawn.by_mesh.emplace(mesh, shownComp(c)).second) drawn.drawn.push_back(shownComp(c));
      }
    return drawn.drawn.empty() ? all : drawn;
  }
  std::set<std::string> drawnMeshes(const Target& t) {  // (really drawn: none if none is)
    std::set<std::string> out;
    for (UObject* c : liveComps(t))
      if (const std::string mesh = meshNameOf(c); !mesh.empty() && drawnLately(shownComp(c))) out.insert(mesh);
    return out;
  }
  // A place in the world now, with the way it faces. A place on a mesh not drawn now (the close-up head) goes by a
  // drawn one with the same bone (the head on screen)
  bool placeAt(const Place& pl, const Comps& comps, float pos[3], float nrm[3]) {
    float q[4], loc[3], sc[3];
    auto real = [&](UObject* comp) {  // the bone there, at a real size (a bone scaled to nothing isn't shown)
      return boneWorld(comp, pl.bone, q, loc, sc) && std::fabs(sc[0]) >= 0.01f && std::fabs(sc[1]) >= 0.01f && std::fabs(sc[2]) >= 0.01f;
    };
    auto c = comps.by_mesh.find(pl.mesh);
    bool have = c != comps.by_mesh.end() && real(c->second);
    for (size_t i = 0; !have && c == comps.by_mesh.end() && i < comps.drawn.size(); i++) have = real(comps.drawn[i]);
    float lp[3] = {pl.p[0], pl.p[1], pl.p[2]}, ln[3] = {pl.n[0], pl.n[1], pl.n[2]};
    if (!have && c == comps.by_mesh.end() && pl.am && pl.bi >= 0 && pl.bi < static_cast<int>(pl.am->rest.size())) {
      // A bone only a hidden mesh has (the close-up head's): the nearest bone above it that a drawn mesh has, with the
      // point moved into that bone's space by their rest places
      const auto& r = pl.am->rest[static_cast<size_t>(pl.bi)];
      float mp[3], mn[3];
      rotateBy(&r[3], pl.p, mp);
      for (int k = 0; k < 3; k++) mp[k] += r[k];
      rotateBy(&r[3], pl.n, mn);
      // (not the root: a point placed by it alone doesn't move with the head)
      for (int a = pl.am->parent[static_cast<size_t>(pl.bi)], hops = 0; !have && a >= 0 && pl.am->parent[static_cast<size_t>(a)] >= 0 && hops < 64;
           a = pl.am->parent[static_cast<size_t>(a)], hops++) {
        const std::string& up = pl.am->bones[static_cast<size_t>(a)];
        auto real_up = [&](UObject* comp) {
          return boneWorld(comp, up, q, loc, sc) && std::fabs(sc[0]) >= 0.01f && std::fabs(sc[1]) >= 0.01f && std::fabs(sc[2]) >= 0.01f;
        };
        for (size_t i = 0; !have && i < comps.drawn.size(); i++) have = real_up(comps.drawn[i]);
        if (!have) continue;
        const auto& ra = pl.am->rest[static_cast<size_t>(a)];
        const float inv[4] = {-ra[3], -ra[4], -ra[5], ra[6]};
        const float d[3] = {mp[0] - ra[0], mp[1] - ra[1], mp[2] - ra[2]};
        rotateBy(inv, d, lp);
        rotateBy(inv, mn, ln);
      }
    }
    if (!have) return false;
    const float sp[3] = {lp[0] * sc[0], lp[1] * sc[1], lp[2] * sc[2]};
    const float sn[3] = {sc[0] < 0 ? -ln[0] : ln[0], sc[1] < 0 ? -ln[1] : ln[1], sc[2] < 0 ? -ln[2] : ln[2]};  // (a mirrored fighter)
    rotateBy(q, sp, pos);
    for (int k = 0; k < 3; k++) pos[k] += loc[k];
    rotateBy(q, sn, nrm);
    return true;
  }
  // The selection's places to look at: its own ones first, at most cap, spread over all of them
  // (only those on the meshes in drawn, when given)
  std::vector<const Place*> placesOfSel(const std::vector<std::vector<Place>>& pl, const std::vector<int>& sel, size_t cap, const Comps* drawn = nullptr) {
    std::vector<const Place*> own, rest, out;
    for (int r : sel)
      if (r >= 0 && r < static_cast<int>(pl.size()))
        for (const Place& p : pl[static_cast<size_t>(r)])
          if (!drawn || drawn->by_mesh.count(p.mesh)) (p.own ? own : rest).push_back(&p);
    const auto& from = own.empty() ? rest : own;
    const size_t step = (std::max<size_t>)(1, (from.size() + cap - 1) / cap);
    for (size_t i = 0; i < from.size() && out.size() < cap; i += step) out.push_back(from[i]);
    return out;
  }
}  // namespace
// Where the selection is on the fighter now, from the atlas (from the feet): the middle of its places on the bone
// most of them move with, and how much of the view it takes. False if it has no places.
void probeStopForFight() {
  g_probe_wanted = false;
  if (!g_probe.on) return;
  COMBO_LOG("color editor: what draws this: the fight went away during it, every slot put back");
  probeEnd(std::string());
}
bool anchorFromAtlas(const Target& t, const std::vector<std::vector<Place>>& pl, const std::vector<int>& sel, const Vec& feet, float out[3], float& frac, float& dist) {
  const auto comps = compsByMesh(t);
  std::map<std::pair<std::string, std::string>, std::vector<const Place*>> groups;  // by (mesh, bone), on meshes drawn now if any
  for (const Place* p : placesOfSel(pl, sel, 4096, &comps)) groups[{p->mesh, p->bone}].push_back(p);
  if (groups.empty())
    for (const Place* p : placesOfSel(pl, sel, 4096)) groups[{p->mesh, p->bone}].push_back(p);
  std::string drawn_names;
  for (const auto& [m, c] : comps.by_mesh) drawn_names += " " + m;
  if (groups.empty()) {
    COMBO_LOG("color editor: atlas: the selection has no places (meshes drawn now:" + drawn_names + ")");
    return false;
  }
  const auto most = std::max_element(groups.begin(), groups.end(), [](const auto& a, const auto& b) { return a.second.size() < b.second.size(); });
  Place mid = *most->second.front();
  float sum[3] = {};
  for (const Place* p : most->second) for (int k = 0; k < 3; k++) sum[k] += p->p[k];
  for (int k = 0; k < 3; k++) mid.p[k] = sum[k] / static_cast<float>(most->second.size());
  float reach = 5.0f;  // its size around the middle, in cm (not less than 5)
  for (const Place* p : most->second) {
    const float dx = p->p[0] - mid.p[0], dy = p->p[1] - mid.p[1], dz = p->p[2] - mid.p[2];
    reach = (std::max)(reach, std::sqrt(dx * dx + dy * dy + dz * dz));
  }
  float pos[3], nrm[3];
  if (!placeAt(mid, comps, pos, nrm)) {
    std::string have;
    for (UObject* c : comps.drawn) {
      float q[4], loc[3], sc[3];
      const std::string mesh = c && meshOf(c) ? lowered(narrow(meshOf(c)->GetName())) : std::string("?");
      have += " " + mesh + (boneWorld(c, mid.bone, q, loc, sc) ? ": scale " + std::to_string(sc[0]) + " " + std::to_string(sc[1]) + " " + std::to_string(sc[2])
                                                                : std::string(": no such bone"));
    }
    COMBO_LOG("color editor: atlas: " + std::to_string(groups.size()) + " groups, the biggest on " + mid.mesh + " bone " + mid.bone + " (" +
              std::to_string(most->second.size()) + " places) couldn't be placed. Meshes drawn now:" + drawn_names + ";" + have);
    return false;
  }
  out[0] = pos[0] - feet.x;
  out[1] = pos[1] - feet.y;
  out[2] = pos[2] - feet.z;
  dist = (std::max)(g_cam.dist, 40.0f);
  frac = std::clamp(2.0f * reach / (2.0f * dist * std::tan(g_cam_fov * 0.5f / 57.2958f)), 0.02f, 1.0f);
  return true;
}
// The selection's place for its label (from the feet): the one facing the camera most, on screen. 1 found, 0 none
// of them faces it (it's round the other side), -1 none of them could be found in the game now.
int spotFromAtlas(const Target& t, const std::vector<int>& sel, const Vec& feet, float out[3]) {
  const auto* pl = placesFor(t);
  if (!pl) return -1;
  const auto comps = compsByMesh(t);
  float best = 0.2f;  // (facing it at least a little)
  int found = -1;
  std::vector<const Place*> look = placesOfSel(*pl, sel, 96, &comps);  // (on meshes drawn now if it has any there)
  if (look.empty()) look = placesOfSel(*pl, sel, 96);
  for (const Place* p : look) {
    float pos[3], nrm[3];
    if (!placeAt(*p, comps, pos, nrm)) continue;
    if (found < 0) found = 0;
    const float to[3] = {g_cam_pose[0] - pos[0], g_cam_pose[1] - pos[1], g_cam_pose[2] - pos[2]};
    const float tl = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]), nl = std::sqrt(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
    if (tl < 1.0f || nl < 0.5f) continue;
    const float facing_cam = (to[0] * nrm[0] + to[1] * nrm[1] + to[2] * nrm[2]) / (tl * nl);
    float sx, sy, d;
    if (facing_cam <= best || !project(Vec{pos[0], pos[1], pos[2]}, g_aspect, sx, sy, d) || sx < 0.02f || sx > 0.98f || sy < 0.02f || sy > 0.98f) continue;
    best = facing_cam;
    out[0] = pos[0] - feet.x;
    out[1] = pos[1] - feet.y;
    out[2] = pos[2] - feet.z;
    found = 1;
  }
  return found;
}
// Where the selection is on the fighter now, from the mapping (from the feet). False if any of it isn't
// mapped.
bool anchorOf(const Target& t, const std::vector<int>& sel, const Vec& feet, float out[3], float& frac, float& dist) {
  if (const auto* pl = placesFor(t); pl && anchorFromAtlas(t, *pl, sel, feet, out, frac, dist)) return true;
  std::vector<Part>* parts = partsFor(t);
  if (!parts || sel.empty()) return false;
  const auto& bones = bonesOf(t);
  float sum[3] = {};
  frac = 0;
  dist = 0;
  for (int r : sel) {
    if (r < 0 || r >= static_cast<int>(parts->size()) || (*parts)[static_cast<size_t>(r)].bone.empty()) return false;
    const Part& p = (*parts)[static_cast<size_t>(r)];
    const auto b = std::find_if(bones.begin(), bones.end(), [&](const Bone& x) { return x.text == p.bone; });
    if (b == bones.end()) return false;
    const Vec q = boneAt(*b);
    sum[0] += q.x + p.off[0] - feet.x;
    sum[1] += q.y + p.off[1] - feet.y;
    sum[2] += q.z + p.off[2] - feet.z;
    frac = (std::max)(frac, p.frac);
    dist = p.dist;
  }
  for (int i = 0; i < 3; i++) out[i] = sum[i] / static_cast<float>(sel.size());
  return true;
}
// One side of the mapping. Each region's pixels give a line of sight (through their middle) and a size,
// and each pixel votes for the bone under it (the front-most one close by).
void mapView(Mapping& m, const Target& t, const std::vector<ScanSample>& s, int w, int h, const Vec& feet) {
  if (w <= 0 || h <= 0) return;
  const auto& bones = bonesOf(t);
  const float aspect = static_cast<float>(w) / static_cast<float>(h);
  std::vector<std::array<float, 3>> at;  // bones on screen: x, y (pixels), depth
  std::vector<const std::string*> name;
  for (size_t i = 0; i < bones.size(); i++) {
    const Bone& b = bones[i];
    if (b.root) continue;
    float sx, sy, d;
    if (!project(boneAt(b), aspect, sx, sy, d)) continue;
    at.push_back({sx * w, sy * h, d});
    name.push_back(&b.text);
  }
  const int R = static_cast<int>(m.rays.size());
  std::vector<std::vector<std::pair<int, int>>> pts(static_cast<size_t>(R));
  for (const ScanSample& p : s)
    if (p.id >= 1 && p.id <= R) pts[p.id - 1].push_back({p.x, p.y});
  const float near2 = (0.04f * h) * (0.04f * h), far2 = 4.0f * near2;
  int seen = 0;
  for (int r = 0; r < R; r++) {
    const auto& q = pts[static_cast<size_t>(r)];
    if (q.size() < 4) continue;
    seen++;
    std::vector<int> xs, ys;
    for (const auto& [x, y] : q) { xs.push_back(x); ys.push_back(y); }
    std::sort(xs.begin(), xs.end());
    std::sort(ys.begin(), ys.end());
    const size_t n = xs.size(), a = n * 5 / 100, b = n - 1 - n * 5 / 100;
    m.frac[r] = (std::max)(m.frac[r], (std::max)(static_cast<float>(xs[b] - xs[a]) / w, static_cast<float>(ys[b] - ys[a]) / h));
    auto ray = rayAt(xs[n / 2] + 1.0f, ys[n / 2] + 1.0f, w, h);
    ray[0] -= feet.x; ray[1] -= feet.y; ray[2] -= feet.z;  // Relative to the feet, since the fighter may move between sides
    m.rays[r].push_back(ray);
    for (const auto& [x, y] : q) {
      int pick = -1, nearest = -1;
      float front = 1e30f, best2 = 1e30f;
      for (size_t i = 0; i < at.size(); i++) {
        const float dx = at[i][0] - x, dy = at[i][1] - y, d2 = dx * dx + dy * dy;
        if (d2 < near2 && at[i][2] < front) { front = at[i][2]; pick = static_cast<int>(i); }
        if (d2 < best2) { best2 = d2; nearest = static_cast<int>(i); }
      }
      if (pick < 0 && best2 < far2) pick = nearest;
      if (pick < 0) continue;
      m.bone_votes[r][*name[static_cast<size_t>(pick)]]++;
    }
  }
  COMBO_LOG("color editor: mapping " + m.key + " side " + std::to_string(m.view + 1) + ": " + std::to_string(seen) + " regions seen, " +
            std::to_string(at.size()) + " bones on screen");
}
// The mapping's results. Each region's place is the bone most of its pixels sit on, so it follows the
// fighter. With no pixel near a bone, it's the point nearest its lines of sight, as a bone and an offset.
void finishMapping(Target& t, const Vec& feet) {
  Mapping& m = *g_mapping;
  const int R = static_cast<int>(m.rays.size());
  std::vector<Part> parts(static_cast<size_t>(R));
  const auto& bones = bonesOf(t);
  std::vector<Vec> where(bones.size());
  for (size_t i = 0; i < bones.size(); i++)
    if (!bones[i].root) where[i] = boneAt(bones[i]);
  int placed = 0;
  for (int r = 0; r < R; r++) {
    Part& p = parts[static_cast<size_t>(r)];
    if (!m.bone_votes[r].empty()) {  // The bone most of its pixels sit on. That's on the part itself, even when it's in pieces
      int most = 0;
      for (const auto& [b, v] : m.bone_votes[r])
        if (v > most) { most = v; p.bone = b; }
      p.frac = m.frac[r];
      p.dist = m.dist;
      placed++;
      continue;
    }
    float at[3];  // No pixel near a bone, so use the point nearest its lines of sight
    const Vec from{};  // the rays were kept from the feet
    bool have = m.rays[r].size() >= 2 && nearestToRays(m.rays[r], from, at);
    for (size_t k = 0; !have && k < m.rays[r].size(); k++) have = onFighter(m.rays[r][k], from, at);
    if (!have) continue;
    const Vec q{feet.x + at[0], feet.y + at[1], feet.z + at[2]};
    int closest = -1;
    float best2 = 1e30f;
    for (size_t i = 0; i < bones.size(); i++) {
      if (bones[i].root) continue;
      const float dx = where[i].x - q.x, dy = where[i].y - q.y, dz = where[i].z - q.z, d2 = dx * dx + dy * dy + dz * dz;
      if (d2 < best2) { best2 = d2; closest = static_cast<int>(i); }
    }
    if (closest < 0) continue;
    p.bone = bones[static_cast<size_t>(closest)].text;  // No offset, as world axes would be wrong once the fighter turns. The look on arrival finds the pixel
    p.frac = m.frac[r];
    p.dist = m.dist;
    placed++;
  }
  if (placed > 0) {  // Otherwise nothing was seen (every side timed out). What was there stays, and it maps again next time
    g_parts[m.key] = std::move(parts);
    saveParts(m.key, t.chr, kindOf(t));
    if (m.remap) {  // Mapped by hand: this part goes by it from now on, not the atlas
      std::ofstream(byHandFile(m.key, t.chr, kindOf(t)), std::ios::trunc) << "mapped with Remap\n";
      g_by_hand[m.key] = true;
      g_places.erase(m.key);
    }
  }
  COMBO_LOG("color editor: mapped " + m.key + ": " + std::to_string(placed) + " of " + std::to_string(R) + " regions placed" +
            (placed ? "" : " (not kept)"));
  const float yaw0 = m.yaw0;
  scanOff(&t, false);
  g_mapping.reset();
  portraitGoal();  // back to the front
  g_cam.gyaw = yaw0;
  g_cam_info = kCamHelp;
  if (!findable(t, selRows())) g_blinks_left = 0;  // selected while mapping, and it turned out unseen
  else if (g_selected.size() < g_worn->lit.size()) {  // Not for everything
    if (g_follow_sel) g_focus = Focus::Aim;
    else { g_look = 3; g_focus = Focus::Move; }  // Just find its pixel for the label
  }
  g_view_dirty = true;
}
void startMapping(Target& t) {
  const int R = (std::min)(g_maps[mapKey(t)]->regions, static_cast<int>(g_worn->lit.size()));
  g_map_tried.insert(mapKey(t));
  const bool remap = g_map_force == mapKey(t);
  g_map_force.clear();
  if (R <= 0) return;
  stopFocus(&t);
  std::vector<int> group(static_cast<size_t>(R));
  for (int r = 0; r < R; r++) group[static_cast<size_t>(r)] = r + 1;
  if (!scanBuild(t, group, R, 2048)) { COMBO_LOG("color editor: couldn't make the mapping's frames"); return; }  // Full size, so thin lines get seen
  g_mapping = std::make_unique<Mapping>();
  Mapping& m = *g_mapping;
  m.remap = remap;
  if (!remap && !g_setup_off && g_setup_home.empty()) g_setup_home = keyOf(t);  // The first-time setup starts here (no gap before the next part)
  m.key = mapKey(t);
  m.yaw0 = g_cam.gyaw;
  m.rays.resize(static_cast<size_t>(R));
  m.bone_votes.resize(static_cast<size_t>(R));
  m.frac.assign(static_cast<size_t>(R), 0.0f);
  portraitGoal();
  m.since = Clock::now();
  g_cam_info = "Mapping, camera back shortly.";
  g_view_dirty = true;
  COMBO_LOG("color editor: mapping " + m.key + ", " + std::to_string(R) + " regions in " + std::to_string(g_scan_tex.size()) + " frames");
}
namespace {
  Kept g_gc_pc;
  const void* g_gc_fight = nullptr;
  ULONGLONG g_gc_tried = 0;
  UObject* gameCameraPc() {
    const void* now = asw_engine::get();
    if (!now) return nullptr;
    if (now != g_gc_fight || (g_gc_pc.obj && !g_gc_pc.alive())) {
      g_gc_fight = now;
      g_gc_pc = Kept{};
      g_gc_tried = 0;
    }
    if (!g_gc_pc.obj) {
      if (g_gc_tried && GetTickCount64() - g_gc_tried < 2000) return nullptr;
      g_gc_tried = GetTickCount64();
      UObject* pc = levelActor(STR("REDPlayerController_Battle"), STR("REDPlayerController_Battle_"));
      if (!pc) return nullptr;
      g_gc_pc = keep(pc);
    }
    return g_gc_pc.obj;
  }
}
bool gameCameraPov(float out[7], const void** manager) {
  UObject* pc = gameCameraPc();
  if (!pc) return false;
  auto ok = [](const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi{};
    return p && VirtualQuery(p, &mi, sizeof(mi)) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
           reinterpret_cast<const uint8_t*>(p) + n <= reinterpret_cast<const uint8_t*>(mi.BaseAddress) + mi.RegionSize;
  };
  const uint8_t* mgr = *reinterpret_cast<const uint8_t* const*>(reinterpret_cast<const uint8_t*>(pc) + 0x2C0);
  if (!ok(mgr + 0x1B00, 28)) return false;
  std::memcpy(out, mgr + 0x1B00, 28);
  if (manager) *manager = mgr;
  return true;
}
void gameCameraPutBack() {
  UObject* pc = gameCameraPc();
  if (!pc) return;
  auto ok = [](const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi{};
    return p && VirtualQuery(p, &mi, sizeof(mi)) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
           reinterpret_cast<const uint8_t*>(p) + n <= reinterpret_cast<const uint8_t*>(mi.BaseAddress) + mi.RegionSize;
  };
  const uint8_t* mgr = *reinterpret_cast<const uint8_t* const*>(reinterpret_cast<const uint8_t*>(pc) + 0x2C0);
  if (!ok(mgr + 0xEA0, 8) || !ok(mgr + 0x1B00, 28)) return;
  UObject* pawn = *reinterpret_cast<UObject**>(reinterpret_cast<uint8_t*>(pc) + 0x258);
  if (!pawn || *reinterpret_cast<UObject* const*>(mgr + 0xEA0) != pawn) return;
  static Kept kept;
  if (pawn != kept.obj) {
    kept = Kept{};
    if (!pawn->GetClassPrivate() || narrow(pawn->GetClassPrivate()->GetName()).find("PawnCamera") == std::string::npos) return;
    kept = keep(pawn);
  }
  if (!kept.alive()) return;
  static UFunction* rot_fn = fn(STR("/Script/Engine.Actor:K2_GetActorRotation"));
  if (!rot_fn) return;
  Vec loc, rot;
  std::memcpy(&loc, mgr + 0x1B00, 12);
  if (loc.x == 0.0f && loc.y == 0.0f && loc.z == 0.0f) return;
  pawn->ProcessEvent(rot_fn, &rot);
  setActor(pawn, loc, rot);
}
bool soloCamera() { return g_cam_solo_pub; }
void soloCameraOff() {
  g_cam_keys = false;
  if (!g_cam_solo) return;
  g_cam_solo = false;
  g_cam_solo_pub = false;
  pose_guide::publishView({});
  if (!g_open || g_outside) { g_cam.on = false; g_cam_info.clear(); COMBO_LOG("free camera: off"); }
  if (g_outside) { g_view_on = false; g_cam_pc = g_cam_actor = g_cam_orig = nullptr; g_cam.ready = false; g_keep_dist = 0.0f; }
}
void toggleCamera() {
  if (g_open && !g_outside) {  // the editor's own camera, as its toggle does
    g_cam.on = !g_cam.on;
    g_cam.ready = false;
    g_cam_info = g_cam.on ? std::string(kCamHelp) : std::string();
    g_view_dirty = true;
    COMBO_LOG(std::string("free camera: ") + (g_cam.on ? "on" : "off"));
    return;
  }
  if (!g_view_hooked) { COMBO_LOG("free camera: the view hook isn't in, so it can't be used without the color editor"); return; }
  if (g_cam_solo) { soloCameraOff(); return; }
  g_cam_solo = true;
  g_cam_solo_pub = true;
  g_cam.on = true;
  g_cam.ready = false;
  g_solo_fight = asw_engine::get();
  g_fighter_h = 200.0f;  // (no bones to measure without the editor: a fighter's usual height)
  g_fighter_h_for.clear();
  g_cam_info = kCamHelp;
  COMBO_LOG("free camera: on, without the color editor");
}
// The camera, put where its pose says (around the pivot, relative to the fighter's feet)
void placeCamera(const Vec& feet) {
  {
    const float want = g_fov_want.load();
    const float fov = want > 0.0f ? want : g_cam_game_fov;
    if (fov != g_cam_fov && !g_scan_on && g_mapping == nullptr && !setupRunning()) {
      g_cam_fov = fov;
      if (!g_view_hooked && g_cam_actor)
        if (auto* comp = *reinterpret_cast<uint8_t**>(reinterpret_cast<uint8_t*>(g_cam_actor) + 0x230)) *reinterpret_cast<float*>(comp + 0x208) = g_cam_fov;
    }
  }
  const Vec pivot{feet.x + g_cam.pivot[0], feet.y + g_cam.pivot[1], feet.z + g_cam.pivot[2]};
  const float y = g_cam.yaw / 57.2958f, pt = g_cam.pitch / 57.2958f;
  const Vec loc{pivot.x + g_cam.dist * std::cos(pt) * std::cos(y), pivot.y + g_cam.dist * std::cos(pt) * std::sin(y), pivot.z + g_cam.dist * std::sin(pt)};
  const Vec rot{-g_cam.pitch, g_cam.yaw + 180.0f, 0.0f};  // Pitch, yaw, roll, looking at the pivot
  if (g_view_hooked) {  // the view hook puts it on screen, this frame
    const float view[7] = {loc.x, loc.y, loc.z, rot.x, rot.y, rot.z, g_cam_fov};
    std::memcpy(g_view_pose, view, sizeof(view));
    g_view_ms = nowMs();
    g_view_on = true;
  } else {
    setActor(g_cam_actor, loc, rot);
  }
  {  // the pose, for turning screen points into lines of sight and back
    const float fwd[3] = {-std::cos(pt) * std::cos(y), -std::cos(pt) * std::sin(y), -std::sin(pt)};
    const float rgt[3] = {-fwd[1], fwd[0], 0.0f};
    const float rl = std::sqrt(rgt[0] * rgt[0] + rgt[1] * rgt[1]);
    const float r3[3] = {rl > 1e-4f ? rgt[0] / rl : 1.0f, rl > 1e-4f ? rgt[1] / rl : 0.0f, 0.0f};
    const float up[3] = {fwd[1] * r3[2] - fwd[2] * r3[1], fwd[2] * r3[0] - fwd[0] * r3[2], fwd[0] * r3[1] - fwd[1] * r3[0]};
    const float pose[12] = {loc.x, loc.y, loc.z, fwd[0], fwd[1], fwd[2], r3[0], r3[1], r3[2], up[0], up[1], up[2]};
    std::memcpy(g_cam_pose, pose, sizeof(pose));
    if(g_cam_solo && pose_guide::active()>=0){
      const float focal=.5f/std::tan(g_cam_fov*.00872664626f);
      pose_guide::Camera view{{loc.x,loc.y,loc.z},{fwd[0],fwd[1],fwd[2]},
        {r3[0],r3[1],r3[2]},{up[0],up[1],up[2]},focal,g_aspect.load()};
      pose_guide::publishView(view.usable()?view:pose_guide::Camera{});
    }
  }
  if (!g_view_hooked && viewTarget() != g_cam_actor) setViewTarget(g_cam_pc, g_cam_actor);
}
static void afterBattleUpdateBody(bool camera_only);
void afterBattleUpdate() {
  try { afterBattleUpdateBody(false); }
  catch (...) { static int said = 0; if (said++ < 3) COMBO_LOG("color editor: an error after the battle update was caught"); }
}
void replayCamera() {
  if (!g_cam_solo) return;
  try { afterBattleUpdateBody(true); }
  catch (...) { static int said = 0; if (said++ < 3) COMBO_LOG("free camera: an error in a replay was caught"); soloCameraOff(); }
}
static void afterBattleUpdateBody(bool camera_only) {
  Timed timed{g_time.after};
  const bool open = g_open && !g_outside;
  if (!camera_only) {
    noteMoves();
    if (g_probe.on && (!g_open || asw_engine::get() != g_fight || Clock::now() - g_probe.since > std::chrono::seconds(30))) {
      COMBO_LOG("color editor: what draws this: stopped from outside the editor's own update, every slot put back");
      probeEnd(g_open ? std::string("Couldn't look there.") : std::string());
    }
    if (g_preview.pawn && asw_engine::get() == g_fight && !g_probe.on) keepPreview();
    if (!g_targets.empty() && asw_engine::get() == g_fight) { dressSmears(); if (!g_scan_on) { effCopiesSync(); fxPartsSync(); } }
  }
  if (g_cam_solo && open) { g_cam_solo = false; g_cam_solo_pub = false; pose_guide::publishView({}); }
  if (g_cam_solo && !open && asw_engine::get() != g_solo_fight) soloCameraOff();
  const bool solo = g_cam_solo && !open;
  if (camera_only && !solo) return;
  g_cam_keys = g_cam.on && (!solo || Timeline::instance().isPaused());  // (without the editor the keys play the fight unless it's frozen)
  if (!g_cam.on) {
    g_view_on = false;
    if (g_cam_pc) cameraOff();
    else { stopFocus(target()); stopMapping(target()); }  // nothing of ours outlives the camera
    if (!g_pick_frames.empty() && !g_scan_on) {  // A pick's kept frames are let go with the camera
      for (Shown& s : g_scan_tex) unroot(s);
      g_scan_tex.clear();
      g_pick_frames.clear();
    }
    g_tag_x = -1.0f;
    return;
  }
  Target* t = solo ? nullptr : target();
  if (!solo && (!t || !t->pawn || t->mids.empty() || asw_engine::get() != g_fight)) {
    g_view_on = false;
    if (g_cam_pc && asw_engine::get() == g_fight) cameraOff();  // the view handed back while it's ours to hand
    g_cam_pc = g_cam_actor = g_cam_orig = nullptr;
    g_cam.ready = false;
    stopFocus(t);
    stopMapping(t);
    g_tag_x = -1.0f;
    return;
  }
  if (!g_cam_pc) {
    g_cam_pc = levelActor(STR("REDPlayerController_Battle"), STR("REDPlayerController_Battle_"));
    g_cam_actor = g_view_hooked ? nullptr : levelActor(STR("CameraActor"), STR(".CameraActor_"));
    if (!g_cam_pc || (!g_view_hooked && !g_cam_actor) || !cameraManager()) {
      g_cam_info = "Couldn't find the battle's camera.";
      g_cam.on = false;
      g_cam_pc = g_cam_actor = nullptr;
      if (solo) { soloCameraOff(); COMBO_LOG("free camera: the battle's camera wasn't found"); return; }
      stopFocus(t);
      stopMapping(t);
      g_map_tried.insert(mapKey(*t));  // No mapping without it, so don't turn the camera back on for one
      g_map_force.clear();
      g_view_dirty = true;
      return;
    }
    g_cam_orig = g_view_hooked ? nullptr : viewTarget();
    g_cam.ready = false;
  }
  UObject* mgr = cameraManager();
  if (!mgr) return;
  if (g_view_on) g_view_ms = nowMs();  // Refreshed after a long pause, so projections below see our view, not the game's
  readViewport();
  Vec feet;
  if (solo) {  // your fighter's feet, from the fight's own position, as the hitbox drawing turns it into the world
    asw_engine* eng = asw_engine::get();
    asw_scene* scene = asw_scene::get();
    const int side = combo_trials::localSide();
    asw_entity* me = eng && side >= 0 && side < 2 ? eng->players[side].entity : nullptr;
    if (!me || !scene) { g_view_on = false; g_cam.ready = false; return; }
    SimpleFVector v{me->get_pos_x() * asw_engine::COORD_SCALE / 1000.0f, 0.0f, me->get_pos_y() * asw_engine::COORD_SCALE / 1000.0f};
    scene->camera_transform(&v, nullptr);
    feet = Vec{v.x, v.y, v.z};
  } else {
    feet = actorVec(t->pawn, STR("/Script/Engine.Actor:K2_GetActorLocation"));
  }
  if (!solo) {  // How tall they are. The body's highest bone plus a bit for the hair, whichever part is shown
    const Target* body = t;
    for (const Target& o : g_targets) if (o.pawn == t->pawn && o.kind == "MAIN") body = &o;
    if (g_fighter_h_for != keyOf(*body)) {
      float top = 0.0f;
      for (const Bone& b : bonesOf(*body)) if (!b.root) top = (std::max)(top, boneAt(b).z - feet.z);
      g_fighter_h = top > 50.0f ? std::clamp(top * 1.1f, 120.0f, 450.0f) : 200.0f;
      g_fighter_h_for = keyOf(*body);
      COMBO_LOG("color editor: " + keyOf(*body) + " is " + std::to_string(static_cast<int>(g_fighter_h)) + " tall");
    }
  }
  if (!g_cam.ready) {  // start exactly where the game's camera is and looks, then ease to the whole fighter
    const float* pov = reinterpret_cast<const float*>(reinterpret_cast<uint8_t*>(mgr) + 0x1B00);  // location, pitch yaw roll, fov
    const float pr = pov[3] / 57.2958f, yr = pov[4] / 57.2958f;
    const float fwd[3] = {std::cos(pr) * std::cos(yr), std::cos(pr) * std::sin(yr), std::sin(pr)};
    const float depth = (std::max)((feet.x - pov[0]) * fwd[0] + (feet.y - pov[1]) * fwd[1] + (feet.z + 100.0f - pov[2]) * fwd[2], 100.0f);
    g_cam.pitch = std::clamp(-std::remainder(pov[3], 360.0f), -85.0f, 85.0f);
    g_cam.yaw = pov[4] + 180.0f;
    g_cam.dist = depth;
    g_cam.pivot[0] = pov[0] + fwd[0] * depth - feet.x;
    g_cam.pivot[1] = pov[1] + fwd[1] * depth - feet.y;
    g_cam.pivot[2] = pov[2] + fwd[2] * depth - feet.z;
    g_cam_fov = pov[6] > 5.0f && pov[6] < 140.0f ? pov[6] : 65.0f;
    g_cam_game_fov = g_cam_fov;
    if (const float want = g_fov_want.load(); want > 0.0f) g_cam_fov = want;
    if (!g_view_hooked)
      if (auto* comp = *reinterpret_cast<uint8_t**>(reinterpret_cast<uint8_t*>(g_cam_actor) + 0x230)) {
        *reinterpret_cast<float*>(comp + 0x208) = g_cam_fov;
        comp[0x21C] &= ~1;  // no black bars
      }
    portraitGoal();
    g_keep_dist = 0.0f;
    g_cam.ready = true;
    COMBO_LOG("free camera: from " + std::to_string(pov[0]) + " " + std::to_string(pov[1]) + " " + std::to_string(pov[2]) + ", fov " +
              std::to_string(g_cam_fov) + ", fighter at " + std::to_string(feet.x) + " " + std::to_string(feet.y) + " " + std::to_string(feet.z) +
              ", whole fighter at distance " + std::to_string(g_cam.gdist));
  }
  // ---- The user's input moves the pose and its goal together, so it always wins ----
  const float mdx = g_cam_dx.exchange(0.0f), mdy = g_cam_dy.exchange(0.0f), wheel = g_cam_wheel.exchange(0.0f);
  const float pdx = g_pan_dx.exchange(0.0f), pdy = g_pan_dy.exchange(0.0f);
  const bool still = g_scan_on || (solo && pose_guide::active()>=0 && pose_guide::editingPose.load());                    // held still while a scan's frames are grabbed
  const bool locked = still || g_mapping != nullptr || setupRunning();  // the mapping steers the camera itself (and the setup's between parts)
  if (!locked) {
    const bool keys = g_cam_keys;  // (the camera of its own: the keys play the fight unless it's frozen)
    auto keyDown = [&](int vk) { return keys && recolor_test::keyDown(vk); };
    const float fast = keyDown(VK_SHIFT) ? 3.0f : 1.0f, step = 3.0f * fast, turn = 1.2f * fast;
    float dyaw = mdx * 0.3f, dpitch = mdy * 0.3f;
    if (keyDown(VK_LEFT)) dyaw -= turn;
    if (keyDown(VK_RIGHT)) dyaw += turn;
    if (keyDown(VK_UP)) dpitch += turn;
    if (keyDown(VK_DOWN)) dpitch -= turn;
    g_cam.yaw += dyaw;
    g_cam.gyaw += dyaw;
    g_cam.pitch = std::clamp(g_cam.pitch + dpitch, -85.0f, 85.0f);
    g_cam.gpitch = std::clamp(g_cam.gpitch + dpitch, -85.0f, 85.0f);
    if (wheel != 0.0f) {
      const float z = std::pow(0.88f, wheel);
      g_cam.dist = std::clamp(g_cam.dist * z, 40.0f, 3000.0f);
      g_cam.gdist = std::clamp(g_cam.gdist * z, 40.0f, 3000.0f);
      if (g_keep_dist > 0.0f) g_keep_dist = std::clamp(g_keep_dist * z, 40.0f, 3000.0f);  // Zoomed while finding a part, so that's the distance now
    }
    const float yr = g_cam.yaw / 57.2958f;
    const float fx = -std::cos(yr), fy = -std::sin(yr), rx = -fy, ry = fx;  // forward on the ground, and right of it
    float mv[3] = {0.0f, 0.0f, 0.0f};
    if (keyDown('W')) { mv[0] += fx * step; mv[1] += fy * step; }
    if (keyDown('S')) { mv[0] -= fx * step; mv[1] -= fy * step; }
    if (keyDown('D')) { mv[0] += rx * step; mv[1] += ry * step; }
    if (keyDown('A')) { mv[0] -= rx * step; mv[1] -= ry * step; }
    if (keyDown('Q')) mv[2] += step;
    if (keyDown('E')) mv[2] -= step;
    const float k = g_cam.dist * 0.0015f;  // right drag slides the pivot across the view, faster when far
    mv[0] -= rx * pdx * k; mv[1] -= ry * pdx * k; mv[2] += pdy * k;
    for (int i = 0; i < 3; i++) { g_cam.pivot[i] += mv[i]; g_cam.gpivot[i] += mv[i]; }
    if (keyDown('R')) { if (t) stopFocus(t); portraitGoal(); g_keep_dist = 0.0f; }  // flights take their distance from here again
  }
  if (!still) {
    const float e = 0.14f;  // easing toward the goal
    g_cam.yaw += angleTo(g_cam.yaw, g_cam.gyaw) * e;
    g_cam.pitch += (g_cam.gpitch - g_cam.pitch) * e;
    g_cam.dist += (g_cam.gdist - g_cam.dist) * e;
    for (int i = 0; i < 3; i++) g_cam.pivot[i] += (g_cam.gpivot[i] - g_cam.pivot[i]) * e;
  }
  // Whether the camera has reached its goal. Ask it after any goal set below, since a goal set this frame
  // isn't reached yet.
  const auto settled = [] {
    return std::fabs(angleTo(g_cam.yaw, g_cam.gyaw)) < 0.3f && std::fabs(g_cam.gpitch - g_cam.pitch) < 0.3f &&
           std::fabs(g_cam.gdist - g_cam.dist) < 0.01f * g_cam.gdist + 0.5f &&
           std::fabs(g_cam.gpivot[0] - g_cam.pivot[0]) + std::fabs(g_cam.gpivot[1] - g_cam.pivot[1]) + std::fabs(g_cam.gpivot[2] - g_cam.pivot[2]) < 1.5f;
  };
  if (solo) { placeCamera(feet); g_tag_x = -1.0f; return; }  // (without the editor: no mapping, picks or labels, only the camera)
  const bool ready = g_worn && g_worn_key == keyOf(*t);
  // ---- The parts of the model, mapped once (three sides, a scan each) ----
  if (!g_mapping && !g_pick_wanted && !g_pick_scanning && g_open && ready &&
      (g_map_force == mapKey(*t) || (!g_map_tried.count(mapKey(*t)) && !partsFor(*t) && !placesFor(*t))))
    startMapping(*t);
  if (g_mapping) {
    Mapping& m = *g_mapping;
    if (!m.scanning) {
      g_cam.gyaw = m.yaw0 + 90.0f * m.view;
      if (settled() || Clock::now() - m.since > std::chrono::milliseconds(1500)) {
        m.dist = g_cam.dist;
        scanRun(*t, true);
        m.scanning = true;
        m.since = Clock::now();
      }
    } else {
      std::vector<ScanSample> s;
      int w = 0, h = 0;
      const ScanStep st = scanPoll(*t, s, w, h);
      if (st == ScanStep::Done && (w <= 0 || h <= 0)) {  // The screen couldn't be read, so stop rather than guess
        const std::string why = scanWhy(), key = m.key;
        COMBO_LOG("color editor: mapping stopped: " + why);
        stopMapping(t);
        g_map_tried.insert(key);  // Not retried by itself. Remap tries again
        g_status = "Mapping stopped: " + why + " Then press Remap.";
      } else if (st != ScanStep::Waiting || Clock::now() - m.since > std::chrono::seconds(6)) {
        if (st == ScanStep::Done) mapView(m, *t, s, w, h, feet);
        else COMBO_LOG("color editor: mapping side " + std::to_string(m.view + 1) + " timed out");
        scanOff(t, true);  // the fighter's own look while the camera turns
        m.scanning = false;
        m.since = Clock::now();
        if (++m.view >= kViews) finishMapping(*t, feet);
        else g_cam.gyaw = m.yaw0 + 90.0f * m.view;  // on to the next side
      }
    }
    g_view_dirty = true;
  }
  probeTick(t, ready);
  if (g_pick_wanted && ready && !g_mapping && !g_pick_scanning && !g_scan_on && !g_probe.on) {
    GeoHit gh;
    if (geoPick(*t, g_pick_xy[0], g_pick_xy[1], gh)) {
      g_pick_wanted = false;
      geoTake(*t, gh);
      g_view_dirty = true;
    }
  }
  if (g_geo_wait.on && t) {
    if (Clock::now() > g_geo_wait.until || t->pawn != g_geo_wait.pawn) {
      g_geo_wait.on = false;
    } else if (ready && !t->look_p && t->kind == g_geo_wait.kind) {
      g_geo_wait.on = false;
      geoSelect(*t, g_geo_wait.u, g_geo_wait.v);
      g_view_dirty = true;
    }
  }
  // ---- A pick lights every region in code for a few frames and reads them at the point clicked ----
  if (g_pick_wanted && ready && !g_mapping && !g_pick_scanning && !g_scan_on) {
    g_pick_wanted = false;
    stopFocus(t);
    g_cam.gyaw = g_cam.yaw;  // Held where the user clicked from
    g_cam.gpitch = g_cam.pitch;
    g_cam.gdist = g_cam.dist;
    std::memcpy(g_cam.gpivot, g_cam.pivot, sizeof(g_cam.pivot));
    const int R = static_cast<int>(g_worn->lit.size());
    const std::string frames_for = keyOf(*t) + "/" + std::to_string(R) + "/" + std::to_string(g_worn_serial);
    bool have = g_pick_frames == frames_for && !g_scan_tex.empty();
    if (!have && R > 0) {
      std::vector<int> group(static_cast<size_t>(R));
      for (int r = 0; r < R; r++) group[static_cast<size_t>(r)] = r + 1;
      have = scanBuild(*t, group, R, 2048);  // Full size, so thin lines stay thin and in place
    }
    if (have) {
      g_pick_frames = frames_for;
      g_pick_frames_until = Clock::now() + std::chrono::seconds(60);
      scanRun(*t);
      {
        std::lock_guard<std::mutex> lk(g_scan_m);
        g_scan_point_on = true;
        g_scan_point[0] = g_pick_xy[0];
        g_scan_point[1] = g_pick_xy[1];
      }
      g_pick_scanning = true;
      g_pick_since = Clock::now();
    } else {
      g_status = "Couldn't look there.";
    }
    g_view_dirty = true;
  }
  if (g_pick_scanning) {
    std::vector<ScanSample> s;
    int w = 0, h = 0;
    const ScanStep st = scanPoll(*t, s, w, h);
    if (st != ScanStep::Waiting || Clock::now() - g_pick_since > std::chrono::seconds(6)) {
      g_pick_scanning = false;
      scanOff(t, true);  // The frames are kept a minute for the next pick
      // every region with a pixel right around the click (the dense pixels sent back there), nearest first
      std::map<int, std::pair<float, int>> around;  // region -> (nearest distance, pixels)
      const float cx = g_pick_xy[0] * w, cy = g_pick_xy[1] * h, reach = 18.0f;  // In back buffer pixels
      if (st == ScanStep::Done && w > 0 && h > 0)
        for (const ScanSample& p : s) {
          const float dx = p.x - cx, dy = p.y - cy, d = std::sqrt(dx * dx + dy * dy);
          if (p.id < 1 || d > reach) continue;
          auto [it, fresh] = around.emplace(p.id - 1, std::make_pair(d, 0));
          it->second.first = (std::min)(it->second.first, d);
          it->second.second++;
        }
      std::vector<std::pair<float, int>> order;
      for (const auto& [r, dn] : around) order.push_back({dn.first, r});
      std::sort(order.begin(), order.end());
      if (order.size() > 8) order.resize(8);
      {  // What was read there, in full
        std::string l = "color editor: pick at " + std::to_string(static_cast<int>(cx)) + "," + std::to_string(static_cast<int>(cy)) + " of " +
                        std::to_string(w) + "x" + std::to_string(h) + (st == ScanStep::Done ? "" : " (timed out)") + ", " + std::to_string(s.size()) +
                        " pixels read; around it:";
        for (const auto& [d, r] : order) l += " " + std::to_string(r) + "(" + std::to_string(static_cast<int>(d)) + "px x" + std::to_string(around[r].second) + ")";
        if (order.empty()) l += " nothing";
        COMBO_LOG(l);
      }
      g_pick_choices.clear();
      for (const auto& [d, r] : order) g_pick_choices.push_back(r);
      const int best = g_pick_choices.empty() ? -1 : g_pick_choices.front();
      if (best >= 0) {
        g_picked = best;
        g_pick_serial++;
        g_pick_quiet = true;
        g_status = g_pick_choices.size() > 1 ? "Several parts there: choose one." : "Picked region " + std::to_string(best) + ".";
      } else if (st == ScanStep::Done && (w <= 0 || h <= 0) && !scanWhy().empty()) {
        g_status = "Pick couldn't read the screen: " + scanWhy();
      } else {
        g_status = "Not on this part. Switch parts first.";
      }
      g_view_dirty = true;
    }
  }
  if (!g_pick_frames.empty() && !g_pick_scanning && !g_scan_on && Clock::now() > g_pick_frames_until) {  // Not picked again, so let go
    for (Shown& s : g_scan_tex) unroot(s);
    g_scan_tex.clear();
    g_pick_frames.clear();
  }
  // ---- Flying to the selection. Aim if mapped, else settle, probe and move ----
  const bool sel_ready = ready && !g_selected.empty();
  if (g_focus == Focus::Aim && !g_mapping) {
    float p[3], frac = 0, at = 0;
    if (!sel_ready) {
      g_focus = Focus::Idle;
    } else if (anchorOf(*t, selRows(), feet, p, frac, at)) {
      goTo(p, frac, at);
      g_focus = Focus::Move;
      g_look = 1;  // Once there, find its pixels and put the label and the camera on them
      g_cam_info = kCamHelp;
      g_view_dirty = true;
    } else {  // Not mapped (or its places can't be found in the game now), so find it on screen
      if (placesFor(*t)) COMBO_LOG("color editor: the selection's atlas places couldn't be found in the game now, so it's looked for on screen");
      g_focus = Focus::Settle;
      g_focus_retry = false;
      g_focus_since = Clock::now();
    }
  }
  auto startProbe = [&](bool looks) {  // a scan of the selection alone
    if (g_pick_scanning) { g_focus = Focus::Idle; g_look = 0; return; }  // A pick has the scan
    std::vector<int> group(g_worn->lit.size(), 0);
    for (int r : selRows()) if (r >= 0 && r < static_cast<int>(group.size())) group[static_cast<size_t>(r)] = 1;
    g_probe_looks = looks;
    if (scanBuild(*t, group, 1)) {
      scanRun(*t);
      g_focus = Focus::Probe;
      g_focus_since = Clock::now();
    } else {
      g_focus = Focus::Idle;
      g_look = 0;
    }
  };
  if (g_focus == Focus::Settle && !g_mapping) {
    if (!sel_ready) {
      g_focus = Focus::Idle;
    } else if (settled() || Clock::now() - g_focus_since > std::chrono::milliseconds(1200)) {
      startProbe(false);
    }
  }
  if (g_focus == Focus::Probe) {
    std::vector<ScanSample> s;
    int w = 0, h = 0;
    const ScanStep st = scanPoll(*t, s, w, h);
    if (st == ScanStep::Done && (w <= 0 || h <= 0) && !scanWhy().empty()) {  // The screen couldn't be read. Say so, don't retry
      g_cam_info = "Couldn't read the screen: " + scanWhy();
      scanOff(t, false);
      g_probe_looks = false;
      g_look = 0;
      g_focus = Focus::Idle;
    } else if (st != ScanStep::Waiting || Clock::now() - g_focus_since > std::chrono::milliseconds(2000)) {
      scanOff(t, false);
      float spot[3];
      if (g_probe_looks) {  // Arrived. Put the label and the camera on its pixels, else look from the other side
        g_probe_looks = false;
        if (st == ScanStep::Done && spotOf(s, w, h, feet, spot)) {
          std::memcpy(g_tag_point, spot, sizeof(spot));
          g_tag_found = true;
          g_tag_yaw = facing(*t);
          if (g_look != 3) face(spot, feet);  // At 3 the camera stays where the user has it
          g_look = 0;
          g_focus = Focus::Move;
        } else if (g_look == 3) {
          g_look = 0;
          g_focus = Focus::Idle;
        } else if (g_look == 1 && sel_ready) {
          g_cam.gyaw += 180.0f;
          g_look = 2;
          g_focus = Focus::Move;
        } else {
          g_look = 0;
          g_focus = Focus::Idle;
          g_cam_info = "Not visible. Turn the camera.";
        }
      } else if (aimAt(st == ScanStep::Done ? hitOf(s, w, h) : FocusHit{}, feet)) {
        g_focus = Focus::Move;
        g_cam_info = kCamHelp;
      } else if (!g_focus_retry && sel_ready) {  // maybe it was out of view: look again at the whole fighter
        g_focus_retry = true;
        portraitGoal();
        g_focus = Focus::Settle;
        g_focus_since = Clock::now();
      } else {
        g_focus = Focus::Idle;
        g_cam_info = "Not found here. Turn the camera and retry.";
      }
      g_view_dirty = true;
    }
  }
  if (g_focus == Focus::Move && !g_mapping && settled()) {
    float spot[3];
    const int atlas_spot = g_look && sel_ready && placesFor(*t) ? spotFromAtlas(*t, selRows(), feet, spot) : -1;
    if (atlas_spot >= 0) {  // Arrived. The label on its place facing the camera, else look from the other side
      if (atlas_spot == 1) {
        std::memcpy(g_tag_point, spot, sizeof(spot));
        g_tag_found = true;
        g_tag_yaw = facing(*t);
        const bool stay = g_look == 3;  // At 3 the camera stays where the user has it
        if (!stay) face(spot, feet);
        g_look = 0;
        g_focus = stay ? Focus::Idle : Focus::Move;
      } else if (g_look == 1) {
        g_cam.gyaw += 180.0f;
        g_look = 2;
        g_focus = Focus::Move;
      } else {
        if (g_look == 2) g_cam_info = "Not visible. Turn the camera.";
        g_look = 0;
        g_focus = Focus::Idle;
      }
      g_view_dirty = true;
    } else if (g_look && sel_ready) {
      if (placesFor(*t)) COMBO_LOG("color editor: the selection's atlas places couldn't be found in the game now, so its label is looked for on screen");
      startProbe(true);  // Arrived, so look for its pixels
    } else {
      g_focus = Focus::Idle;
      g_look = 0;
    }
  }
  placeCamera(feet);
  // ---- The selection's tag, where its part is on screen (a few parts at most) ----
  float tx = -1.0f, ty = -1.0f;
  if (g_tag_found && std::fabs(angleTo(g_tag_yaw, facing(*t))) > 30.0f)
    g_tag_found = false;  // The fighter turned round (a side switch), so the point is on the wrong side now
  if (sel_ready && selRows().size() <= 8 && !g_mapping && !g_scan_on) {
    float d = 0;
    const float* p = g_tag_point;  // on its pixel, as seen (never a guess)
    if (g_tag_found && project(Vec{feet.x + p[0], feet.y + p[1], feet.z + p[2]}, g_aspect, tx, ty, d) && (tx < 0.0f || tx > 1.0f || ty < 0.0f || ty > 1.0f))
      tx = ty = -1.0f;  // off screen
  }
  g_tag_x = tx;
  g_tag_y = ty;
}
