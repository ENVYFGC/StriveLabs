  // ---- Rows. Regions that look exactly the same in the shown color (and carry the same edit) are one row, and
  // an edit to it goes to all of them (they differ only in other colors). Drawn ones lead. ------------------
  bool g_group_same = true;
  std::vector<int> leadersOf(const Target& t, int R) {
    std::vector<int> lead(static_cast<size_t>((std::max)(0, R)));
    for (int r = 0; r < R; r++) lead[static_cast<size_t>(r)] = r;
    if (!g_group_same || !g_worn || g_worn_key != keyOf(t)) return lead;
    const auto& ed = g_edits[keyOf(t)];
    const std::vector<uint32_t>* drawn = drawnOf(t);
    if (drawn && drawn->size() < static_cast<size_t>(R)) drawn = nullptr;  // Not used if counted for a map with fewer regions than this view's
    auto mp = g_maps.find(mapKey(t));
    const uint32_t least = mp != g_maps.end() ? drawnMin(*mp->second) : 32;
    auto pieceOf = [&](int r) { return mp != g_maps.end() && r >= 0 && static_cast<size_t>(r) < mp->second->piece.size() ? static_cast<int>(mp->second->piece[static_cast<size_t>(r)]) : 0; };
    std::map<std::tuple<uint32_t, uint32_t, int, uint32_t, uint32_t, int>, int> first;  // look and edit -> leading region
    const int n = (std::min)(R, static_cast<int>((std::min)(g_worn->lit.size(), g_worn->shadow.size())));
    const std::vector<RefLook>* refs = nullptr;
    if (auto er = g_equip_refs.find(keyOf(t)); er != g_equip_refs.end() && mp != g_maps.end() && er->second.map == mp->second.get() && !er->second.looks.empty() &&
        std::all_of(er->second.looks.begin(), er->second.looks.end(), [&](const RefLook& l) { return l.lit.size() >= static_cast<size_t>(n) && l.shadow.size() >= static_cast<size_t>(n); }))
      refs = &er->second.looks;
    auto refAlike = [&](int a, int b, int lim) {
      if (!refs) return true;
      for (const RefLook& l : *refs)
        for (int sh : {16, 8, 0})
          if (std::abs(static_cast<int>(l.lit[static_cast<size_t>(a)] >> sh & 0xFF) - static_cast<int>(l.lit[static_cast<size_t>(b)] >> sh & 0xFF)) > lim ||
              std::abs(static_cast<int>(l.shadow[static_cast<size_t>(a)] >> sh & 0xFF) - static_cast<int>(l.shadow[static_cast<size_t>(b)] >> sh & 0xFF)) > lim) return false;
      return true;
    };
    for (int pass = 0; pass < 2 && !refs; pass++)
      for (int r = 0; r < n; r++) {
        const bool on_model = !drawn || (*drawn)[static_cast<size_t>(r)] >= least;
        if (on_model != (pass == 0)) continue;
        const Edit e = r < static_cast<int>(ed.size()) ? ed[static_cast<size_t>(r)] : Edit{};
        const auto k = std::make_tuple(g_worn->lit[static_cast<size_t>(r)], g_worn->shadow[static_cast<size_t>(r)],
                                       (e.has_lit ? 1 : 0) | (e.has_shadow ? 2 : 0) | (e.derive ? 4 : 0), e.has_lit ? e.lit : 0u, e.has_shadow ? e.shadow : 0u, pieceOf(r));
        lead[static_cast<size_t>(r)] = first.emplace(k, r).first->second;
      }
    // A gradient painted in small steps (Sol's iris) is one row too. Small regions that touch, each within 48 of
    // the next in this color (lit and shadow), join up. Only small regions in small rows count, so a big region
    // never joins.
    auto dr = g_drawn.find(mapKey(t));
    if (drawn && mp != g_maps.end() && dr != g_drawn.end() && dr->second.map == mp->second.get()) {  // Only once the drawn texels are known, otherwise it would chain past the model
      const int maj = mp->second->major;
      std::vector<int> up(static_cast<size_t>(R));
      for (int r = 0; r < R; r++) up[static_cast<size_t>(r)] = r;
      auto root = [&](int r) {
        while (up[static_cast<size_t>(r)] != r) { up[static_cast<size_t>(r)] = up[static_cast<size_t>(up[static_cast<size_t>(r)])]; r = up[static_cast<size_t>(r)]; }
        return r;
      };
      auto close_to = [](uint32_t a, uint32_t b) {  // Not "near", which is a Windows macro
        for (int sh : {16, 8, 0}) if (std::abs(static_cast<int>(a >> sh & 0xFF) - static_cast<int>(b >> sh & 0xFF)) > 48) return false;
        return true;
      };
      for (int r = 0; r < R; r++) up[static_cast<size_t>(r)] = lead[static_cast<size_t>(r)];  // The exact twins first
      bool any = false;
      // When a part's slots are nearly all one picture, its regions are that picture's own shades, big ones too.
      const bool one_picture = dr->second.variety <= 2 && equipOf(t.kind).empty();
      for (const auto& [a, b] : dr->second.touch) {
        if (a >= n || b >= n || pieceOf(a) != pieceOf(b)) continue;
        if (!one_picture && (a < maj || b < maj)) continue;
        if (!one_picture && (lead[static_cast<size_t>(a)] < maj || lead[static_cast<size_t>(b)] < maj)) continue;  // Skipped when either is in a big region's row
        if ((*drawn)[static_cast<size_t>(a)] < least || (*drawn)[static_cast<size_t>(b)] < least) continue;
        const Edit ea = a < static_cast<int>(ed.size()) ? ed[static_cast<size_t>(a)] : Edit{}, eb = b < static_cast<int>(ed.size()) ? ed[static_cast<size_t>(b)] : Edit{};
        if (ea.has_lit != eb.has_lit || ea.has_shadow != eb.has_shadow || ea.derive != eb.derive) continue;  // A region recolored on its own stays apart
        if (!close_to(g_worn->lit[static_cast<size_t>(a)], g_worn->lit[static_cast<size_t>(b)]) || !close_to(g_worn->shadow[static_cast<size_t>(a)], g_worn->shadow[static_cast<size_t>(b)])) continue;
        if (!refAlike(a, b, 48)) continue;
        const int ra = root(a), rb = root(b);
        if (ra != rb) { up[static_cast<size_t>((std::max)(ra, rb))] = (std::min)(ra, rb); any = true; }
      }
      if (any) for (int r = 0; r < R; r++) lead[static_cast<size_t>(r)] = root(r);  // The lowest number leads, which is the biggest step
    }
    // Rows only a few shades apart in this color look the same (texture compression, soft edges), so they become
    // one row. Each joins the biggest row within 10 of it, lit and shadow, measured against that row itself (no
    // chains), with the same kind of edit. An edit then moves them alike (shifted).
    {
      std::vector<double> size(static_cast<size_t>(R), 0.0);  // A row's size is its drawn texels, or else its share
      for (int r = 0; r < n; r++)
        size[static_cast<size_t>(lead[static_cast<size_t>(r)])] += drawn ? static_cast<double>((*drawn)[static_cast<size_t>(r)])
                                                                         : mp != g_maps.end() && r < static_cast<int>(mp->second->share.size()) ? mp->second->share[static_cast<size_t>(r)] : 0.0;
      std::vector<int> rows;
      for (int r = 0; r < n; r++) if (lead[static_cast<size_t>(r)] == r) rows.push_back(r);
      std::stable_sort(rows.begin(), rows.end(), [&](int a, int b) { return size[static_cast<size_t>(a)] > size[static_cast<size_t>(b)]; });
      auto within = [](uint32_t a, uint32_t b, int lim) {
        for (int sh : {16, 8, 0}) if (std::abs(static_cast<int>(a >> sh & 0xFF) - static_cast<int>(b >> sh & 0xFF)) > lim) return false;
        return true;
      };
      std::set<uint64_t> side;  // Rows touching on the texture (any of their regions) join within 16, otherwise within 10
      if (dr != g_drawn.end() && mp != g_maps.end() && dr->second.map == mp->second.get())
        for (const auto& [a, b] : dr->second.touch) {
          if (a >= n || b >= n) continue;
          const int x = lead[static_cast<size_t>(a)], y = lead[static_cast<size_t>(b)];
          if (x != y) side.insert(static_cast<uint64_t>((std::min)(x, y)) << 32 | static_cast<uint32_t>((std::max)(x, y)));
        }
      std::vector<int> roots, to(static_cast<size_t>(R), -1);
      const int big_n = mp != g_maps.end() ? mp->second->major : R;
      for (int r : rows) {
        const Edit er = r < static_cast<int>(ed.size()) ? ed[static_cast<size_t>(r)] : Edit{};
        int best = -1;

        for (int q : roots) {  // Biggest first, so the first that fits wins
          const Edit eq = q < static_cast<int>(ed.size()) ? ed[static_cast<size_t>(q)] : Edit{};
          if (er.has_lit != eq.has_lit || er.has_shadow != eq.has_shadow || er.derive != eq.derive || pieceOf(r) != pieceOf(q)) continue;
          const int lim = side.count(static_cast<uint64_t>((std::min)(r, q)) << 32 | static_cast<uint32_t>((std::max)(r, q))) ? 16 : 10;
          if ((er.has_lit && !within(er.lit, eq.lit, lim)) || (er.has_shadow && !within(er.shadow, eq.shadow, lim))) continue;  // Recolored apart, so they stay apart
          if (r < big_n && q >= big_n) continue;  // A big region never goes under a small one's row
          if (within(g_worn->lit[static_cast<size_t>(r)], g_worn->lit[static_cast<size_t>(q)], lim) && within(g_worn->shadow[static_cast<size_t>(r)], g_worn->shadow[static_cast<size_t>(q)], lim) &&
              refAlike(r, q, lim)) { best = q; break; }
        }
        if (best < 0) roots.push_back(r); else to[static_cast<size_t>(r)] = best;
      }
      for (int r = 0; r < R; r++) {
        const int l = lead[static_cast<size_t>(r)];
        if (to[static_cast<size_t>(l)] >= 0) lead[static_cast<size_t>(r)] = to[static_cast<size_t>(l)];
      }
    }
    return lead;
  }
  // Moves a color the way a row's own color moved (from -> to), for a twin that started at another color.
  // Per channel, clamped.
  uint32_t shifted(uint32_t orig, uint32_t from, uint32_t to) {
    uint32_t out = 0;
    for (int sh : {16, 8, 0}) {
      const int c = static_cast<int>(orig >> sh & 0xFF) + static_cast<int>(to >> sh & 0xFF) - static_cast<int>(from >> sh & 0xFF);
      out |= static_cast<uint32_t>(std::clamp(c, 0, 255)) << sh;
    }
    return out;
  }
  uint32_t wornLit(int r) { return g_worn && r >= 0 && r < static_cast<int>(g_worn->lit.size()) ? g_worn->lit[static_cast<size_t>(r)] : 0; }
  uint32_t wornShadow(int r) { return g_worn && r >= 0 && r < static_cast<int>(g_worn->shadow.size()) ? g_worn->shadow[static_cast<size_t>(r)] : 0; }
  std::vector<int> withTwins(const std::vector<int>& lead, const std::vector<int>& rs) {  // rs and the regions sharing their rows
    std::vector<int> out;
    std::vector<char> in(lead.size(), 0);
    const int R = static_cast<int>(lead.size());
    for (int r : rs) {
      if (r < 0 || r >= R) continue;
      const int l = lead[static_cast<size_t>(r)];
      if (!in[static_cast<size_t>(r)]) { in[static_cast<size_t>(r)] = 1; out.push_back(r); }
      for (int s = 0; s < R; s++)
        if (lead[static_cast<size_t>(s)] == l && !in[static_cast<size_t>(s)]) { in[static_cast<size_t>(s)] = 1; out.push_back(s); }
    }
    return out;
  }
  std::vector<int> partsOf(const Target& t) {
    std::vector<int> out;
    for (int i = 0; i < static_cast<int>(g_targets.size()); i++)
      if (g_targets[static_cast<size_t>(i)].pawn == t.pawn && !g_targets[static_cast<size_t>(i)].no_part) out.push_back(i);
    return out;
  }

  std::map<std::string, std::string> g_pak_of;
  int g_pak_of_count = -1;
  std::string pakOf(const std::string& pkg) {
    const int n = pak_mount::pakCount();
    if (n != g_pak_of_count) { g_pak_of.clear(); g_pak_of_count = n; }
    if (auto it = g_pak_of.find(pkg); it != g_pak_of.end()) return it->second;
    std::string out;
    std::string path;
    bool mod = false;
    if (pkg.rfind("/Game/", 0) != 0) out = "not one of the game's files";
    else if (!pak_mount::winningPak(gameFile(pkg, ".uasset"), path, mod)) out = "which pak holds it isn't known";
    else out=bakeSourceLabel(path,mod);
    g_pak_of[pkg] = out;
    COMBO_LOG("color editor: " + pkg + " is read from " + out);
    return out;
  }
  std::string fileLine(const std::string& pkg, const std::string& what) {
    return pkg + (what.empty() ? std::string() : "  (" + what + ")") + "\n    read from: " + pakOf(pkg);
  }
  std::string scopeNote(const std::string& pkg, const std::string& slot_dir, const std::string& equip_dir = std::string()) {
    if (inFolder(pkg, slot_dir) || inFolder(pkg, equip_dir)) return {};
    const std::string scope = shareScope(pkg);
    return scope == "Shared" ? "    shared by every character: a bake changes it for all of them" : "    shared by every color of " + scope + ": a bake changes it for all of them";
  }
  std::map<std::string, std::string> g_effect_file;
  std::string effectFileCached(const std::string& chr, const std::string& effect) {
    const std::string key = chr + "|" + effect;
    if (auto it = g_effect_file.find(key); it != g_effect_file.end()) return it->second;
    static std::map<std::string, Clock::time_point> missed;
    if (auto ms = missed.find(key); ms != missed.end() && Clock::now() - ms->second < std::chrono::seconds(5)) return {};
    std::string pkg = effectPackage(chr, effect);
    if (pkg.empty()) missed[key] = Clock::now();
    else g_effect_file[key] = pkg;
    return pkg;
  }
  std::map<std::string, std::string> g_part_files;
  std::string partFiles(const Target& t) {
    if (t.mids.empty()) return {};
    std::string n, k;
    UObject* mic = colorSource(t.mids.front(), n, k);
    if (!mic) return "Changes: its color material wasn't found";
    std::string tex[2];
    for (int m = 0; m < 2; m++) tex[m] = packageOf(micTexture(mic, lookParam(t, m)));
    const std::string key = keyOf(t) + "|" + packageOf(mic) + "|" + tex[0] + "|" + tex[1] + "|" + std::to_string(pak_mount::pakCount()) + "|" + std::to_string(g_targets.size());
    if (auto it = g_part_files.find(key); it != g_part_files.end()) return it->second;
    const bool equip = !equipOf(t.kind).empty() && !t.look_p;
    const std::string echr = equip ? codeOf(t.chr) + "_E" + equipOf(t.kind) : t.chr;
    const std::string dir = narrow(materialDir(echr, equip ? "Color01" : t.color));
    std::map<std::string, std::string> copies;
    bool copies_read = false;
    std::string out = "Changes the pixels of:";
    for (int m = 0; m < 2; m++) {
      std::string p = tex[m];
      if (p.empty()) continue;
      if (p.find("/SL_baked/") != std::string::npos) {
        if (!copies_read) { copies = bakedCopies(echr, equip ? "Color01" : t.color); copies_read = true; }
        auto c = copies.find(p);
        const auto original = c == copies.end() ? original_files::recoverTexture(p) : c->second;
        if (original.empty()) { out += "\n" + p + "\n    original texture could not be identified"; continue; }
        p = original;
      }
      out += "\n" + fileLine(p, m ? "shadow texture" : "lit texture");
      bool before = true;
      for (const Target& o : g_targets) {
        if (o.chr != t.chr || o.color != t.color || o.look_p) continue;
        if (o.kind == t.kind) { before = false; continue; }
        if (o.mids.empty()) continue;
        std::string on, ok;
        UObject* omic = colorSource(o.mids.front(), on, ok);
        if (!omic) continue;
        if (packageOf(micTexture(omic, "BaseMap")) == tex[m] || packageOf(micTexture(omic, "SssMap")) == tex[m]) {
          const std::string other = partLabel(o.chr, o.kind);
          out += "\n    also " + other + "'s texture: with both edited, a bake takes " + (before ? other + "'s colors and drops this part's" : "this part's colors and drops " + other + "'s");
          break;
        }
      }
      out += "\n    a bake writes a copy at " + copyPath(dir, p) + "; the game's file stays as it is";
    }
    out += "\nColor material: " + packageOf(mic);
    g_part_files[key] = out;
    return out;
  }
  std::string vecFiles(const VecGroup& g, const std::string& slot_dir, const std::string& equip_dir) {
    std::set<std::string> seen;
    std::string out;
    for (size_t i = 0; i < g.mids.size(); i++) {
      UObject* m = g.mids[i];
      UObject* src = isDynamic(m) ? parentOf(m) : m;
      std::string pkg = packageOf(src), what = g.paramOf(i);
      if (g.label == kDecalLabel) {
        auto d = g_decal_of.find(m);
        const std::string worn = d == g_decal_of.end() || !d->second.first ? std::string() : packageOf(d->second.first);
        static std::map<std::string, std::string> game_tex;
        std::string tex = worn;
        if (!worn.empty()) {
          if (auto gt = game_tex.find(worn); gt != game_tex.end()) tex = gt->second;
          else if (!(tex = gameTexture(worn)).empty()) game_tex[worn] = tex;
        }
        if (!worn.empty() && tex.empty()) {
          out += (out.empty() ? "" : "\n") + worn + "\n    a baked copy StriveLabs has no record of";
          continue;
        }
        if (!seen.insert(tex + "|" + pkg).second) continue;
        out += (out.empty() ? "" : "\n");
        if (tex.empty()) out += "decal of " + pkg + "\n    its decal texture isn't known yet (show the part once)";
        else out += fileLine(tex, "decal texture, a bake writes a tinted copy") + "\n    tint set in " + pkg + " or the parent material that sets it";
        continue;
      }
      if (isPicture(what)) {
        auto s = g_pic_live.find({m, what.substr(1)});
        if (s != g_pic_live.end() && !s->second.mic_pkg.empty()) pkg = s->second.mic_pkg;
        what = "picture " + what.substr(1);
      }
      if (pkg.empty()) continue;
      if (!seen.insert(pkg + "|" + what).second) continue;
      out += (out.empty() ? "" : "\n") + fileLine(pkg, what);
      if (what.rfind("picture ", 0) == 0) out += "\n    a picture from a PNG is baked as a texture copy under " + slot_dir + "/SL_baked/";
      if (const std::string note = scopeNote(pkg, slot_dir, equip_dir); !note.empty()) out += "\n" + note;
    }
    return out.empty() ? std::string() : "Changes:\n" + out;
  }
  std::string objectFile(const std::string& object_path, const std::string& what, const std::string& slot_dir) {
    const size_t dot = object_path.rfind('.'), slash = object_path.rfind('/');
    const std::string pkg = dot != std::string::npos && slash != std::string::npos && dot > slash ? object_path.substr(0, dot) : object_path;
    if (pkg.empty()) return "Changes: which file it is isn't known until the effect has played once";
    std::string out = "Changes:\n" + fileLine(pkg, what);
    if (const std::string note = scopeNote(pkg, slot_dir); !note.empty()) out += "\n" + note;
    return out;
  }

  std::map<std::string, std::shared_ptr<const ColorLinks>> link_cache;
  std::filesystem::path linkPath(const Target& t) { return g_dir / "links" / t.chr / (t.color + ".txt"); }
  std::shared_ptr<const ColorLinks> linksFor(const Target& t) {
    auto& cached = link_cache[slotOf(t)];
    if (!cached) {
      ColorLinks loaded;
      std::ifstream in(linkPath(t));
      if (in && !readLinks(in, loaded)) { g_status = "Could not read color links."; return {}; }
      cached = std::make_shared<const ColorLinks>(std::move(loaded));
    }
    return cached;
  }
  void publish() {
    editor_view::Store<View>::Draft nextView;
    auto& v = nextView.get();
    v.open = g_open;
    v.project_id = mod_projects::current.load();
    v.dirty_slots = dirtyColorSlots();
    v.unsaved = !v.dirty_slots.empty();
    v.shadow_follows = g_follow;
    v.blackout = g_blackout;
    v.free_cam = g_cam.on;
    v.follow = g_follow_sel;
    v.cam_info = g_cam_info;
    v.selected = g_selected;
    v.status = g_status;
    v.hidden_effects.assign(g_hidden.begin(), g_hidden.end());
    if (g_fx_follow && g_move_group.slot == g_cap_slot) {
      v.on_screen = g_on_screen;
      v.move_title = g_move_group.title;
      v.move_state = g_move_group.state;
      v.move_phases = g_move_group.phases;
      v.recent_moves = g_move_group.recent;
      v.move_side = g_move_group.side;
      v.move_active = g_move_group.active;
    }
    v.fx_follow = g_fx_follow;
    v.spot_busy = spotActive();
    if (g_spot.ready) v.spot_map = g_spot.map;
    v.exporting = g_export && g_export->mode != 3;  // Not when the other parts are being made again. That's quiet, and a new change drops it
    v.mapping = g_mapping ? std::clamp((g_mapping->view + (g_mapping->scanning ? 0.5f : 0.0f)) / kViews, 0.0f, 1.0f) : -1.0f;
    v.setup = g_setup_busy;
    v.setup_part = target() ? partLabel(target()->chr, target()->kind) : std::string();
    if (const Target* p = shownPart()) {
      v.powered = p->powered;
      v.look = g_powered_look && p->powered ? 1 : 0;
    }
    if (Target* t = target()) {
      v.title = t->chr + "  " + slotLabel(t->color);
      v.pick_file = meshFile(t->chr, kMeshPick);
      v.part_files = partFiles(*t);
      const std::string slot_dir = narrow(materialDir(t->chr, t->color));
      const std::string equip_dir = equipOf(t->kind).empty() ? std::string() : narrow(materialDir(codeOf(t->chr) + "_E" + equipOf(t->kind), "Color01"));
      for (int i : partsOf(*t)) {
        if (i == g_target) v.part = static_cast<int>(v.parts.size());
        v.parts.push_back(g_targets[static_cast<size_t>(i)].kind);
        v.part_ids.push_back(i);
        v.part_hidden.push_back(hiddenPart(g_targets[static_cast<size_t>(i)]) ? 1 : 0);
      }
      if (t->kept_hidden)  // Another part's texture colors some of this model. Ky's DI glow and eye come from the Body's
        for (const Target& o : g_targets)
          if (o.pawn == t->pawn && o.kind != t->kind && !o.kept_hidden && !hiddenPrefixes(o, nullptr).empty() &&
              std::any_of(o.comps.begin(), o.comps.end(), [&](UObject* c) { return std::find(t->comps.begin(), t->comps.end(), c) != t->comps.end(); })) {
            v.drawn_from = partLabel(o.chr, o.kind);
            break;
          }
      for (const Target& o : g_targets)
        if (o.pawn != t->pawn) v.can_switch = true;
      if (g_reading) v.progress = std::clamp(g_reading->next / 99.0f, 0.0f, 1.0f);
      auto mp = g_maps.find(mapKey(*t));
      {
        std::lock_guard<std::mutex> lk(g_fix_m);
        v.region_changes = g_fix_changed.count(mapKey(*t)) > 0;
        if (!g_fix_note.empty()) { g_status = g_fix_note; g_fix_note.clear(); }
      }
      if (g_worn && g_worn_key == keyOf(*t) && mp != g_maps.end()) {
        const auto& ed = g_edits[keyOf(*t)];
        const std::vector<Part>* parts = partsFor(*t);
        const auto* places = placesFor(*t);
        std::string hidden_part;  // a hidden model sharing this part's meshes ("DI"), and its mesh name prefixes ("dky_")
        const std::vector<std::string> hidden_pre = places && !t->kept_hidden ? hiddenPrefixes(*t, &hidden_part) : std::vector<std::string>{};
        auto hiddens = [&](const std::string& mesh) { return std::any_of(hidden_pre.begin(), hidden_pre.end(), [&](const std::string& pre) { return mesh.rfind(pre, 0) == 0; }); };
        // The meshes seen drawn this session, by character and part. Not the hidden model's (its preview and its move put
        // its mesh on these components), and not during a preview.
        static std::map<std::string, std::set<std::string>> seen_drawn;
        std::set<std::string>& drawn_now = seen_drawn[t->chr + "/" + t->kind];
        if (places && !g_preview.pawn)
          for (const std::string& m : drawnMeshes(*t))
            if (!hiddens(m)) drawn_now.insert(m);
        const std::vector<uint32_t>* drawn = drawnOf(*t);
        const std::vector<int>* parents = parentsOf(*t);
        const uint32_t least = drawnMin(*mp->second);
        const std::vector<int> lead = leadersOf(*t, mp->second->regions);
        for (int r = 0; r < mp->second->regions && r < static_cast<int>(g_worn->lit.size()); r++) {
          RegionView rv;
          const auto pr = pairOf(r, ed);
          rv.lit = pr.first; rv.shadow = pr.second;
          rv.orig_lit = g_worn->lit[r]; rv.orig_shadow = g_worn->shadow[r];
          rv.share = static_cast<size_t>(r) < g_worn->texels.size() && !g_worn->owner.empty()
                         ? static_cast<float>(static_cast<double>(g_worn->texels[static_cast<size_t>(r)]) / static_cast<double>(g_worn->owner.size()))
                         : mp->second->share[r];
          rv.edited = r < static_cast<int>(ed.size()) && (ed[r].has_lit || ed[r].has_shadow);
          rv.own_shadow = r < static_cast<int>(ed.size()) && ed[r].has_shadow;
          {  // Neither the atlas nor the scan has a place for it
            const bool placed = places && r < static_cast<int>(places->size()) && !(*places)[static_cast<size_t>(r)].empty();
            rv.unseen = !placed && (parts ? (*parts)[static_cast<size_t>(r)].bone.empty() : places != nullptr);
          }
          rv.detail = r >= mp->second->major && !(static_cast<size_t>(r) < mp->second->share.size() && mp->second->share[static_cast<size_t>(r)] >= 0.0005f);
          if (static_cast<size_t>(r) < mp->second->piece.size() && mp->second->piece[static_cast<size_t>(r)] < mp->second->piece_names.size())
            rv.piece = mp->second->piece_names[mp->second->piece[static_cast<size_t>(r)]];
          rv.name = namesOf(*t, mp->second->regions)[static_cast<size_t>(r)];
          if (rv.name.empty()) {  // The template's name, when the user hasn't named it
            const auto& tn = templateNames(*t);
            if (r < static_cast<int>(tn.size())) rv.name = tn[static_cast<size_t>(r)];
          }
          rv.lead = lead[static_cast<size_t>(r)];
          rv.undrawn = drawn && (*drawn)[static_cast<size_t>(r)] < least;
          if (drawn && !rv.undrawn)
            if (auto df = g_drawn.find(mapKey(*t)); df != g_drawn.end() && !df->second.only.empty() && df->second.shown.size() == drawn->size() &&
                                                    df->second.shown[static_cast<size_t>(r)] < least)
              rv.only_on = df->second.only;  // Only the hidden model draws it, like Ky's Dragon Install glow
          if (rv.only_on.empty() && places && !t->kept_hidden && !drawn_now.empty() && r < static_cast<int>(places->size()) && !(*places)[static_cast<size_t>(r)].empty()) {
            const auto& pr = (*places)[static_cast<size_t>(r)];
            if (std::none_of(pr.begin(), pr.end(), [&](const Place& pl) { return drawn_now.count(pl.mesh) > 0; })) {  // Only meshes not seen drawn have it
              const bool hidden_model = !hidden_pre.empty() && std::all_of(pr.begin(), pr.end(), [&](const Place& pl) { return hiddens(pl.mesh); });
              rv.only_on = hidden_model ? hidden_part : "Close-up";  // The hidden model's (its move), else the close-up head of the super moves
            }
          }
          if (parents && r >= mp->second->major) {
            const int pr = (*parents)[static_cast<size_t>(r)];
            rv.parent = pr >= 0 && pr < static_cast<int>(lead.size()) ? lead[static_cast<size_t>(pr)] : -1;  // Its row
          }
          v.regions.push_back(rv);
        }
        const int RV = static_cast<int>(v.regions.size());
        for (int r = 0; r < RV; r++) {  // A row stands for its twins. It takes their shares, and their name if it has none
          RegionView& rv = v.regions[static_cast<size_t>(r)];
          if (rv.lead < 0 || rv.lead >= RV) rv.lead = r;
          if (rv.lead == r) continue;
          RegionView& l = v.regions[static_cast<size_t>(rv.lead)];
          l.share += rv.share;
          if (!rv.undrawn && rv.only_on.empty()) l.only_on.clear();  // If the shown model draws a twin, the row isn't the hidden model's alone
          l.twins++;
          if (l.name.empty()) l.name = rv.name;
        }
        std::vector<uint64_t> row_drawn(static_cast<size_t>(RV), 0);  // Per row, the texels the model draws, its twins' included
        if (drawn)
          for (int r = 0; r < RV && r < static_cast<int>(drawn->size()); r++) row_drawn[static_cast<size_t>(v.regions[static_cast<size_t>(r)].lead)] += (*drawn)[static_cast<size_t>(r)];
        const uint64_t tiny = (std::max)(static_cast<uint64_t>(least), static_cast<uint64_t>(mp->second->w) * mp->second->h / 20000);  // About 200 texels at 2048
        const uint64_t small_row = static_cast<uint64_t>(mp->second->w) * mp->second->h / 2000;  // 0.05% of the texture, about 2100 texels at 2048
        for (RegionView& rv : v.regions) {
          const int r = static_cast<int>(&rv - v.regions.data());
          const uint64_t rd = r < static_cast<int>(row_drawn.size()) ? row_drawn[static_cast<size_t>(r)] : 0;
          const bool on_model = rd >= tiny;
          if (drawn && rv.lead == r && !rv.detail && rd < small_row) rv.detail = true;  // A big region that's barely drawn goes with the small details
          rv.listed = rv.lead == r && (drawn ? on_model : !(rv.detail && rv.unseen));
          rv.off_model = rv.lead == r && !rv.listed;
        }
        v.group_same = g_group_same;
        v.groups.clear();  // Only regions listed in this view. A map bigger than the worn color's leaves some out
        for (const GroupView& g : mp->second->groups) {
          GroupView in = g;
          in.regions.erase(std::remove_if(in.regions.begin(), in.regions.end(), [&](int r) { return r < 0 || r >= static_cast<int>(v.regions.size()); }), in.regions.end());
          if (!in.regions.empty()) v.groups.push_back(std::move(in));
        }
        v.capturing = g_cap_until != Clock::time_point{};
        v.slot = t->color;
        v.confirm_close = g_confirm_close;
        v.offer_recovery = g_offer_recovery;
        v.picked = g_picked >= 0 && g_picked < RV ? v.regions[static_cast<size_t>(g_picked)].lead : g_picked;  // Its row
        for (int c : g_pick_choices) {
          const int l = c >= 0 && c < RV ? v.regions[static_cast<size_t>(c)].lead : c;
          if (std::find(v.pick_choices.begin(), v.pick_choices.end(), l) == v.pick_choices.end()) v.pick_choices.push_back(l);
        }
        v.pick_serial = g_pick_serial;
        v.picking = g_pick_wanted || g_pick_scanning;
        v.decal_lines = g_vecs_for == partKey(*t) && std::any_of(g_vecs.begin(), g_vecs.end(), [](const VecGroup& g) { return g.label == kDecalLabel; });
        v.tex_w = g_worn ? g_worn->base.w : 0;
        v.tex_h = g_worn ? g_worn->base.h : 0;
        v.painted = hasPaint(*t);
        auto fix_seen = [&](const std::string& hk) { return hk.rfind(t->chr + "/", 0) == 0 && (hk == mapKey(*t) || (hk.size() >= 2 && hk.compare(hk.size() - 2, 2, "/P") == 0)); };
        v.can_undo = !g_undo[slotOf(*t)].empty() || std::any_of(g_fix_hist.begin(), g_fix_hist.end(), [&](const auto& kv) { return fix_seen(kv.first) && !kv.second.first.empty(); });
        v.can_redo = !g_redo[slotOf(*t)].empty() || std::any_of(g_fix_hist.begin(), g_fix_hist.end(), [&](const auto& kv) { return fix_seen(kv.first) && !kv.second.second.empty(); });
        v.slots = g_slots_cache;
        v.recolor_files = g_recolor_files_cache;
        v.palettes = g_palettes_cache;
        v.palette_author = g_palette_author;
        v.effect_slot = slotOf(*t);
        spikeView(v,*t);
        if (g_last_color_slot==v.effect_slot && g_last_color_project==v.project_id) v.previous_color=g_last_color_file;
        if (g_fx_for == v.effect_slot && g_cap_slot == v.effect_slot && g_fx_saved.count(v.effect_slot)) {
          v.effect_reset_info = effect_reset::describe(v.effect_slot, mod_projects::current.load(), g_fx_saved.at(v.effect_slot),
                                                      g_cap_saved, g_cap_unsaved || g_unsaved_slots.count(v.effect_slot));
          for (const auto& f : gameinfo::roster)
            if (codeOf(t->chr) == f.code) { v.effect_reset_info.fighter = f.name; break; }
        }
        v.color_key = keyOf(*t);
        v.color_stamp = mapStamp(*t) + "|" + minorsLine(*mp->second) + "|" + blobsLine(*mp->second);
        if (g_open) v.links = linksFor(*t);
        v.effect_index = fxIndex(t->chr);
        for (const CapColor& c : g_cap) {
          CapturedColor cc;
          cc.effect = c.effect;
          cc.label = c.label;
          cc.key = c.path + "\t" + std::to_string(c.index);
          std::memcpy(cc.rgb, c.rgb, sizeof(cc.rgb));
          cc.edited = c.edited;
          cc.files = objectFile(c.path, "emitter " + std::to_string(c.index / 100 + 1) + ", module " + std::to_string(c.index % 100 + 1), std::string());
          v.captured.push_back(cc);
        }
        std::map<std::pair<UObject*, std::string>, int> shared;
        for (const MatColor& m : g_matc) ++shared[{m.mic.obj, m.param}];
        for (const MatColor& m : g_matc) {
          CapturedColor cc;
          cc.shared = shared[{m.mic.obj, m.param}];
          cc.advanced = !isFxPicParam(m.param) && !fx_search::colorLike(m.param);
          cc.effect = m.effect;
          cc.label = m.label;
          cc.key = m.path + "\t@" + m.param;
          std::memcpy(cc.rgb, m.rgb, sizeof(cc.rgb));
          cc.edited = m.edited;
          cc.files = objectFile(m.path, "parameter " + m.param, slot_dir);
          v.captured_mats.push_back(cc);
        }
        v.captured_named = g_cap_named;
        if (g_fx_for == t->chr + "/" + t->color)
          for (const FxColor& f : fxList()) {
            EffectColor e;
            e.label = f.label;
            e.uses = f.uses;
            std::memcpy(e.rgb, f.rgb, sizeof(e.rgb));
            e.edited = f.edited;
            e.files = "Changes:\n" + fileLine(slot_dir + "/PTCColorAndMaterial", "palette color " + f.label);
            {  // The effects that take it by name, while they're loaded
              std::set<std::string> by;
              for (const FxCopy& c : f.copies) if (!c.effect.empty() && c.k.alive()) by.insert(c.effect);
              for (const std::string& n : by) e.used_by += (e.used_by.empty() ? "" : ", ") + n;
              by.clear();  // Own color only for an effect holding the color itself. By name, it spawns from the fighter's palette
              for (const FxCopy& c : f.copies) if (!c.effect.empty() && c.k.alive() && !c.named) by.insert(c.effect);
              for (const auto& [n, c] : f.per)  // One saved for an effect that takes it by name can't do anything, so it isn't listed
                if (std::none_of(f.copies.begin(), f.copies.end(), [&](const FxCopy& x) { return x.named && x.effect == n; })) by.insert(n);
              for (const std::string& n : by) {
                EffectUse u;
                u.effect = n;
                u.says = fxEffectSays(t->chr, n);
                if (u.says.empty()) u.says = fxMoves(t->chr, "@" + n);  // (the moves that play it, from the move scripts)
                const float* rgb = fxRgbFor(f, n);
                std::memcpy(u.rgb, rgb ? rgb : f.rgb, sizeof(u.rgb));
                u.edited = f.per.count(n) > 0;
                u.files = objectFile(effectFileCached(t->chr, n), "its own copy of " + f.label, std::string());
                e.per.push_back(u);
              }
              std::stable_sort(e.per.begin(), e.per.end(), [](const EffectUse& a, const EffectUse& b) { return !a.says.empty() && b.says.empty(); });
            }
            v.effect_colors.push_back(e);
          }
        if (g_vecs_for == partKey(*t))
          for (const VecGroup& g : g_vecs) {
            MaterialColor mc;
            mc.label = g.label;
            std::memcpy(mc.rgba, g.cur, sizeof(mc.rgba));
            {
              const float om = vecScale(g);
              for (int c = 0; c < 3; c++) mc.rgba[c] /= om;
            }
            mc.edited = g.edited;
            mc.files = vecFiles(g, slot_dir, equip_dir);
            mc.number = isNumber(g.param);
            if (const float* og = g.mids.empty() ? nullptr : vecOrig(g.mids.front(), g.param)) mc.base = og[0];
            if (isPicture(g.param)) {
              mc.picture = true;
              mc.pic_now = std::isfinite(g.cur[0]) ? static_cast<int>(std::lround(g.cur[0])) : -1;
              mc.pic_own = g.pic_slot;
              mc.tip = g.pic_tip;
              if (g.pic_row)
                for (const matpics::Option& o : matpics::options(*g.pic_row, g_pic_masters)) {
                  const bool own = std::find(o.members.begin(), o.members.end(), g.pic_slot) != o.members.end();
                  std::string list;
                  for (int c : o.members) list += (list.empty() ? "" : ", ") + std::to_string(c);
                  mc.pic_colors.push_back(o.color);
                  mc.pic_members.push_back(o.members);
                  mc.pic_labels.push_back("Color " + std::to_string(o.color) + "'s" + (own ? " (the game's own)" : ""));
                  mc.pic_tips.push_back((o.members.size() == 1 ? "Used by color " : "Used by colors ") + list + "\n" +
                                        (o.known ? o.path : "Drawn by " + matpics::masterOf(o.path) + ", not read yet"));
                }
              if (mc.pic_now == 0) {
                const std::string hash = matpics::hashOf(g.cur);
                const std::filesystem::path file = pngFile(g.pic_mic, hash);
                std::error_code ec;
                if (hash.empty()) mc.pic_note = "The stored PNG id is broken. Pick the picture again.";
                else if (file.empty() || !std::filesystem::exists(file, ec)) mc.pic_note = "The PNG " + hash + ".png isn't in " + narrow(file.parent_path().wstring()) + ". Copy it there or pick the picture again.";
                mc.pic_file = hash.empty() ? std::string() : hash + ".png";
              }
            }
            v.material_colors.push_back(mc);
          }
      }
    }
    v.cap_gen = g_cap_gen;  // The lists this view shows. A row's edit names them, and an older list's edit is dropped
    v.fx_slot = g_fx_for;
    g_view.publish(std::move(nextView));
  }
}
