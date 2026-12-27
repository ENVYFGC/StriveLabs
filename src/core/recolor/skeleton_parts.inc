  // ---- the skeleton: where each region is -----------------------------------------------
  struct Bone { UObject* comp = nullptr; FName name; std::string text; bool root = false; };
  std::vector<Bone> g_bones;
  std::string g_bones_for;  // The target they're from ("" for none, read them again)
  bool drawnLately(UObject* comp) {
    static UFunction* f = fn(STR("/Script/Engine.PrimitiveComponent:WasRecentlyRendered"));
    if (!f) return true;
    alignas(8) uint8_t p[16] = {};  // Tolerance at 0, ReturnValue at 4
    *reinterpret_cast<float*>(p) = 0.5f;
    comp->ProcessEvent(f, p);
    return p[4] != 0;
  }
  UObject* standIn(UObject* hidden);
  const std::vector<Bone>& bonesOf(const Target& t) {
    if (g_bones_for == partKey(t)) return g_bones;
    g_bones.clear();
    std::vector<UObject*> comps;  // A hidden model being previewed, and the meshes on screen wearing it
    for (UObject* c : t.comps) comps.push_back(standIn(c) ? standIn(c) : c);
    std::vector<UObject*> drawn;  // Hidden meshes keep bones too, wherever they were left, so not those
    for (UObject* c : comps) if (drawnLately(c)) drawn.push_back(c);
    for (UObject* c : drawn.empty() ? comps : drawn) {
      const int n = std::clamp(numBones(c), 0, 4000);
      for (int i = 0; i < n; i++) {
        Bone b;
        b.comp = c;
        b.name = boneName(c, i);
        b.text = narrow(b.name.ToString());
        std::string low = b.text;
        for (auto& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        b.root = low.find("root") != std::string::npos;
        g_bones.push_back(b);
      }
    }
    g_bones_for = partKey(t);
    COMBO_LOG("color editor: " + std::to_string(g_bones.size()) + " bones on " + partKey(t));
    return g_bones;
  }
  Vec boneAt(const Bone& b) { return socketAt(b.comp, b.name); }

  // ---- the parts, kept on disk ---------------------------------------------------------
  std::filesystem::path partsFile(const std::string& key, const std::string& chr, const std::string& kind) {
    const std::string own = ownOfKey(key);
    return g_dir / "cache" / chr / ("parts_" + kind + (own.empty() ? std::string() : "_" + own) + ".txt");
  }
  void saveParts(const std::string& key, const std::string& chr, const std::string& kind) {
    const auto& parts = g_parts[key];
    std::error_code ec;
    std::filesystem::create_directories(g_dir / "cache" / chr, ec);
    std::ofstream f(partsFile(key, chr, kind), std::ios::trunc);
    f << "v5 regions " << parts.size() << "\n";
    for (size_t r = 0; r < parts.size(); r++) {
      const Part& p = parts[r];
      f << r << '\t' << p.bone << '\t' << p.off[0] << ' ' << p.off[1] << ' ' << p.off[2] << '\t' << p.frac << '\t' << p.dist << "\n";
    }
  }
  bool loadParts(const std::string& key, const std::string& chr, const std::string& kind, int regions, int major) {
    std::ifstream f(partsFile(key, chr, kind));
    std::string line;
    if (!f || !std::getline(f, line) || line != "v5 regions " + std::to_string(regions)) return false;  // Mapped before the small regions, so map it again
    std::vector<Part> parts(static_cast<size_t>(regions));
    while (std::getline(f, line)) {
      std::istringstream ss(line);
      std::string r, bone, off, frac, dist;
      if (!std::getline(ss, r, '\t') || !std::getline(ss, bone, '\t') || !std::getline(ss, off, '\t') || !std::getline(ss, frac, '\t') ||
          !std::getline(ss, dist))
        continue;
      const int i = std::atoi(r.c_str());
      if (i < 0 || i >= regions) continue;
      Part& p = parts[static_cast<size_t>(i)];
      p.bone = bone;
      std::istringstream o(off);
      o >> p.off[0] >> p.off[1] >> p.off[2];
      p.frac = static_cast<float>(std::atof(frac.c_str()));
      p.dist = static_cast<float>(std::atof(dist.c_str()));
    }
    g_parts[key] = std::move(parts);
    return true;
  }
  // The target's parts if mapped (read from disk the first time), else null.
  std::vector<Part>* partsFor(const Target& t) {
    auto mp = g_maps.find(mapKey(t));
    if (mp == g_maps.end()) return nullptr;
    const int R = mp->second->regions;
    auto it = g_parts.find(mapKey(t));
    if (it == g_parts.end()) {
      if (!loadParts(mapKey(t), t.chr, kindOf(t), R, mp->second->major)) { g_parts[mapKey(t)]; return nullptr; }  // Not on disk, tried once
      it = g_parts.find(mapKey(t));
    }
    return static_cast<int>(it->second.size()) == R ? &it->second : nullptr;
  }

  // Some of the selection can be shown: the mapping saw it (or there's no mapping yet to say).
  bool findable(const Target& t, const std::vector<int>& sel) {  // (from the atlas's places or the mapping's)
    const auto* pl = placesFor(t);
    const std::vector<Part>* parts = partsFor(t);
    return std::any_of(sel.begin(), sel.end(), [&](int r) {
      if (pl && r >= 0 && r < static_cast<int>(pl->size()) && !(*pl)[static_cast<size_t>(r)].empty()) return true;
      if (!parts) return !pl;
      return r >= 0 && r < static_cast<int>(parts->size()) && !(*parts)[static_cast<size_t>(r)].bone.empty();
    });
  }

  struct DrawnFor { const CharMap* map = nullptr; std::vector<uint32_t> count; std::vector<int> parent; std::vector<std::pair<int, int>> touch; int variety = 99;
                   std::vector<uint32_t> shown; std::string only; };  // shown is drawn by meshes other than the hidden model's (only is its part's name)
  std::map<std::string, DrawnFor> g_drawn;  // By map key. For each region, the texels the model draws (none if not known)
  std::map<std::string, Clock::time_point> g_drawn_tried;
  std::map<std::string, std::set<std::string>> g_drawn_seen;  // by map key: the (mesh#index) already counted
  bool forgetMap(const Target& t) {
    const std::string kind = kindOf(t);
    for (const std::string& k : g_unsaved) { const Target o = fromKey(k); if (o.chr == t.chr && kindOf(o) == kind) return false; }
    auto drop = [&](auto& by_key) { for (auto it = by_key.begin(); it != by_key.end();) it = kindOfKey(it->first, t.chr, kind) ? by_key.erase(it) : std::next(it); };
    drop(g_maps);
    drop(g_fix_hist);
    g_old_fits.clear();
    for (auto it = g_worn_failed.begin(); it != g_worn_failed.end();) { const Target o = fromKey(*it); it = o.chr == t.chr && kindOf(o) == kind ? g_worn_failed.erase(it) : std::next(it); }
    for (auto it = g_map_failed.begin(); it != g_map_failed.end();) it = kindOfKey(*it, t.chr, kind) ? g_map_failed.erase(it) : std::next(it);
    drop(g_drawn);
    drop(g_drawn_tried);
    drop(g_drawn_seen);
    drop(g_tpl_names);
    drop(g_names);
    forgetOwn(t.chr, kind);
    for (auto it = g_edits_loaded.begin(); it != g_edits_loaded.end();) {
      const Target o = fromKey(*it);
      if (o.chr != t.chr || kindOf(o) != kind) { ++it; continue; }
      g_edits.erase(*it);
      g_vec_saved.erase(*it);
      it = g_edits_loaded.erase(it);
    }
    for (auto* h : {&g_undo, &g_redo})  // (steps made on the old regions)
      for (auto it = h->begin(); it != h->end();) it = it->first.rfind(t.chr + "/", 0) == 0 ? h->erase(it) : std::next(it);
    g_worn_key.clear();
    return true;
  }
  bool isVisible(UObject* comp);
  // Which fighters wear a color material now: one target per character + color + kind.
  void discoverNow();
  void discover() {  // (timed: it walks every mesh and material, so it's logged when it's slow)
    const auto t0 = Clock::now();
    {
      std::lock_guard<std::mutex> lp(g_pool_new_m);
      g_pool_new.clear();
      g_pool_stale = false;
    }
    discoverNow();
    const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
    if (ms >= 30) COMBO_LOG("color editor: finding the fighters took " + std::to_string(ms) + " ms");
  }
  void addFxParts(std::vector<Target>& found) {
    struct E { FName name; UArr mats; };
    struct A { E* data; int32_t num, max; };
    std::set<std::string> done;
    std::vector<Target> add;
    std::vector<UObject*> pool;
    bool pooled = false;
    for (size_t ti = 0; ti < found.size(); ti++) {
      const Target t = found[ti];
      if (!t.src.empty() || t.mids.empty() || !done.insert(t.chr + "/" + t.color).second) continue;
      const std::wstring path = materialDir(t.chr, t.color) + L"/PTCColorAndMaterial.PTCColorAndMaterial";
      UObject* asset = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, path.c_str());
      auto* table = asset ? asset->GetValuePtrByPropertyNameInChain<A>(STR("MaterialTable")) : nullptr;
      if (!table) continue;
      std::set<UObject*> used;
      for (const Target& o : found)
        if (o.chr == t.chr && o.color == t.color)
          for (UObject* mid : o.mids) {
            std::string n, k;
            if (UObject* m = colorSource(mid, n, k)) used.insert(micTexture(m, "BaseMap"));
          }
      for (const Target& old : g_targets)
        if (old.chr == t.chr && old.color == t.color && !old.fx_only)
          for (const auto& [b, s] : old.orig) used.insert(b);
      used.erase(nullptr);
      for (int i = 0; i < table->num && i < 64; i++) {
        if (table->data[i].mats.num < 1) continue;
        UObject* mic = table->data[i].mats.data[0];
        if (!isMatInstance(mic)) continue;
        const std::string n = narrow(mic->GetFullName());
        std::string chr = t.chr, color = t.color, kind;
        std::string c2, s2;
        const bool in_slot = slotOfPath(n, c2, s2) && n.find("/SL_baked/") == std::string::npos;
        if ((in_slot && (c2 != t.chr || s2 != t.color)) || !kindOfName(n, kind)) continue;
        const std::string shared_src = in_slot ? std::string() : n.find("/SL_baked/") != std::string::npos ? fxSource(chr, kind) : packageOf(mic);
        if (!in_slot && (shared_src.empty() || shared_src.find("/Chara/" + codeOf(chr) + "/") == std::string::npos)) continue;
        UObject* base = micTexture(mic, "BaseMap");
        UObject* sss = micTexture(mic, "SssMap");
        if (!base || !sss || used.count(base)) continue;
        auto same = [&](const Target& o) { return o.chr == chr && o.color == color && o.kind == kind; };
        if (std::any_of(found.begin(), found.end(), same) || std::any_of(add.begin(), add.end(), same)) continue;
        std::string key = in_slot ? extraKey(n) : chr + "/" + shared_src;
        for (auto& ch : key) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        const std::string nm = in_slot ? narrow(mic->GetName()) : shared_src;
        if (key.empty()) continue;
        if (!in_slot) g_extra_read[chr + "/" + kind] = std::wstring(nm.begin(), nm.end());
        if (in_slot) {
          const std::string pk = packageOf(mic), leaf = pk.substr(pk.rfind('/') == std::string::npos ? 0 : pk.rfind('/') + 1);
          if (!leaf.empty()) g_extra_pkg[chr + "/" + kind] = std::wstring(leaf.begin(), leaf.end());
        }
        if (g_extra_mi.emplace(key, kind).second) {
          g_extra_read[chr + "/" + kind] = std::wstring(nm.begin(), nm.end());
          std::error_code ec;
          std::filesystem::create_directories(g_dir / "cache" / chr, ec);
          std::ofstream f(g_dir / "cache" / chr / "extra_parts.txt", std::ios::app);
          f << nm << '\t' << kind << '\n';
          COMBO_LOG("color editor: " + chr + " " + kind + " is a part of its own (" + nm + ", drawn by effects only)");
        }
        if (!pooled) { allOf(STR("REDMaterialInstanceDynamic"), pool); pooled = true; }
        Target x;
        x.pawn = t.pawn;
        x.chr = chr;
        x.color = color;
        x.kind = kind;
        x.fx_only = true;
        x.fx_mic = mic;
        if (in_slot)
          for (UObject* m : pool)
            if (parentOf(m) == mic) x.mids.push_back(m);
        UObject*& own = g_fx_mids[{mic, chr + "/" + color}];
        if (!own) {
          own = makeDynamic(t.mids.front(), mic);
          if (own) root(own);
          else COMBO_LOG("color editor: couldn't make a copy of " + nm);
        }
        if (own) x.mids.push_back(own);
        if (x.mids.empty()) continue;
        std::string ols;
        for (int k = 0; k < table->num && k < 64; k++) {
          if (table->data[k].mats.num < 1) continue;
          UObject* ol = table->data[k].mats.data[0];
          std::string c2, s2;
          if (!isMatInstance(ol) || ol == mic || !slotOfPath(narrow(ol->GetFullName()), c2, s2) || c2 != chr || s2 != color) continue;
          if (!in_slot || chainTexture(ol, "BaseMap") || micTexture(ol, "SssMap") != sss) continue;
          ols += " " + narrow(ol->GetName());
          for (UObject* m : pool)
            if (parentOf(m) == ol && std::find(x.mids.begin(), x.mids.end(), m) == x.mids.end()) x.mids.push_back(m);
          UObject*& own_ol = g_fx_mids[{ol, chr + "/" + color}];
          if (!own_ol) {
            own_ol = makeDynamic(t.mids.front(), ol);
            if (own_ol) root(own_ol);
          }
          if (own_ol && std::find(x.mids.begin(), x.mids.end(), own_ol) == x.mids.end()) x.mids.push_back(own_ol);
        }
        static std::set<std::string> said;
        if (said.insert(partKey(x)).second)
          COMBO_LOG("color editor: " + partKey(x) + " from " + nm + " (" + narrow(base->GetName()) + ", " + narrow(sss->GetName()) + "), " + std::to_string(x.mids.size()) +
                    " materials" + (ols.empty() ? std::string() : ", its outline" + ols));
        add.push_back(std::move(x));
      }
    }
    for (Target& x : add) found.push_back(std::move(x));
  }
  void pruneFxMids() {
    bool pruned = false;
    for (Target& t : g_targets) {
      if (!t.fx_only || t.items.size() != t.mids.size() + t.comps.size() || t.orig.size() != t.mids.size()) continue;
      const bool with_p = t.orig_p.size() == t.mids.size();
      for (size_t i = t.mids.size(); i-- > 0;) {
        UObject* m = t.mids[i];
        if (std::any_of(g_fx_mids.begin(), g_fx_mids.end(), [&](const auto& kv) { return kv.second == m; })) continue;
        if (Kept{m, t.items[i]}.alive()) continue;
        t.copies.erase(m);
        t.mids.erase(t.mids.begin() + static_cast<std::ptrdiff_t>(i));
        t.items.erase(t.items.begin() + static_cast<std::ptrdiff_t>(i));
        t.orig.erase(t.orig.begin() + static_cast<std::ptrdiff_t>(i));
        if (with_p) t.orig_p.erase(t.orig_p.begin() + static_cast<std::ptrdiff_t>(i));
        if (i < t.own_mids) t.own_mids--;
        pruned = true;
      }
    }
    if (pruned) {
      g_smear_stale = true;
      g_targets_gen++;
    }
  }
  void fxPartsSync() {
    pruneFxMids();
    for (const Target& t : g_targets) {
      if (!t.fx_only) continue;
      const Target* body = nullptr;
      for (const Target& o : g_targets)
        if (o.pawn == t.pawn && o.chr == t.chr && o.color == t.color && o.kind == "MAIN" && !o.mids.empty() && !o.items.empty()) body = &o;
      if (!body || !Kept{body->mids.front(), body->items.front()}.alive()) continue;
      auto sh = g_shown.find(keyOf(t));
      for (size_t i = 0; i < t.mids.size() && i < t.orig.size(); i++) {
        UObject* m = t.mids[i];
        UObject* mic = parentOf(m);
        auto f = g_fx_mids.find({mic, t.chr + "/" + t.color});
        if (f == g_fx_mids.end() || f->second != m) continue;
        const bool based = mic == t.fx_mic;
        if (based) {
          copyOverrides(m, body->mids.front());
          effOwnBack(m, mic, nullptr);
          setTexture(m, STR("BaseMap"), sh != g_shown.end() && sh->second.base ? sh->second.base : t.orig[i].first);
        }
        UObject* own_sss = t.orig[i].second ? t.orig[i].second : micTexture(mic, "SssMap");
        if (UObject* sss = sh != g_shown.end() && sh->second.sss ? sh->second.sss : own_sss) setTexture(m, STR("SssMap"), sss);
      }
    }
  }
  void aliasAll(UObject* m, const std::string& slot) {
    for (const Target& o : g_targets) {
      if (o.orig.empty() || partKey(o).rfind(slot, 0) != 0) continue;
      auto sh = g_shown.find(keyOf(o));
      aliasSwap(m, o.orig.front().first, o.orig.front().second, sh != g_shown.end() ? sh->second.base : nullptr, sh != g_shown.end() ? sh->second.sss : nullptr);
    }
  }
  void discoverNow() {
    std::vector<Seen> seen;
    std::vector<Seen> extra;  // color materials of other names (their texture checked below)
    std::set<UObject*> one_tex;
    for (UObject* comp : fighterParts()) {
      const int n = numMaterials(comp);
      for (int i = 0; i < n; i++) {
        UObject* m = material(comp, i);
        std::string name, kind, chr, color;
        UObject* mic = m ? colorSource(m, name, kind) : nullptr;
        if (!mic) {
          UObject* b = m ? getTexture(m, STR("BaseMap")) : nullptr;
          const bool pair = b && getTexture(m, STR("SssMap"));
          const bool one = b && !pair && packageOf(b).find("/Material/Color") != std::string::npos;
          UObject* xm = pair || one ? extraSource(m, name, kind) : nullptr;
          if (xm && slotOfPath(name, chr, color)) {
            extra.push_back({comp, m, xm, comp->GetOuterPrivate(), chr, color, kind});
            if (one) one_tex.insert(m);
          }
          continue;
        }
        if (!getTexture(m, STR("BaseMap"))) continue;  // Some have no color texture, so there's nothing to edit
        if (!slotOfPath(name, chr, color)) continue;
        seen.push_back({comp, m, mic, comp->GetOuterPrivate(), chr, color, kind});
      }
    }
    std::vector<Target> found = groupParts(seen);
    for (Target& t : found) {
      std::string n, k;
      UObject* own = t.mids.empty() ? nullptr : colorSource(t.mids.front(), n, k);
      t.no_part = own && !micTexture(own, "BaseMap");
      static std::set<std::string> said;
      if (t.no_part && said.insert(n).second) COMBO_LOG("color editor: " + n + " sets no BaseMap of its own: " + keyOf(t) + " gets no tab");
    }
    std::vector<std::pair<size_t, UObject*>> shared;
    if (!extra.empty()) {  // Ones whose color texture no part uses become parts of their own (Sol's DI wing)
      std::set<UObject*> used;
      for (const Target& t : found)
        for (UObject* mid : t.mids) used.insert(getTexture(mid, STR("BaseMap")));
      for (const Target& old : g_targets)  // Ours may be on them now, so their own textures come from the old record
        for (const auto& [b, s] : old.orig) used.insert(b);
      std::vector<Seen> own;
      for (const Seen& x : extra) {
        UObject* tex = getTexture(x.m, STR("BaseMap"));
        for (const Target& old : g_targets)
          for (size_t k = 0; k < old.mids.size(); k++)
            if (old.mids[k] == x.m) tex = old.orig[k].first;
        if (tex && used.count(tex) && !one_tex.count(x.m))
          for (Target& t : found) {
            if (t.pawn != x.owner || t.chr != x.chr || t.color != x.color) continue;
            if (std::find(t.mids.begin(), t.mids.end(), x.m) != t.mids.end()) break;
            if (std::any_of(shared.begin(), shared.end(), [&](const auto& s) { return s.second == x.m; })) break;
            const bool same = std::any_of(t.mids.begin(), t.mids.end(), [&](UObject* mid) {
              UObject* base = getTexture(mid, STR("BaseMap"));
              for (const Target& old : g_targets)
                for (size_t k = 0; k < old.mids.size(); k++)
                  if (old.mids[k] == mid) base = old.orig[k].first;
              return base == tex;
            });
            if (!same) continue;
            shared.push_back({static_cast<size_t>(&t - found.data()), x.m});
            static std::set<std::string> said;
            if (said.insert(keyOf(t) + narrow(x.mic->GetName())).second)
              COMBO_LOG("color editor: " + keyOf(t) + " also colors " + narrow(x.mic->GetName()) + " (another mesh drawn with the same texture)");
            break;
          }
        if (!tex || used.count(tex)) continue;  // The same texture as a part means an effect copy, edited with it
        own.push_back(x);
      }
      if (!own.empty()) {
        for (const Seen& x : own) {
          const std::string key = extraKey(narrow(x.mic->GetFullName())), nm = narrow(x.mic->GetName());
          if (const std::string pk = packageOf(x.mic), leaf = pk.substr(pk.rfind('/') == std::string::npos ? 0 : pk.rfind('/') + 1); !key.empty() && !leaf.empty())
            g_extra_pkg[x.chr + "/" + x.kind] = std::wstring(leaf.begin(), leaf.end());
          if (key.empty() || !g_extra_mi.emplace(key, x.kind).second) continue;
          g_extra_read[x.chr + "/" + x.kind] = std::wstring(nm.begin(), nm.end());
          std::error_code ec;
          std::filesystem::create_directories(g_dir / "cache" / x.chr, ec);
          std::ofstream f(g_dir / "cache" / x.chr / "extra_parts.txt", std::ios::app);  // Remembered for the menus and later sessions
          f << nm << '\t' << x.kind << '\n';
          COMBO_LOG("color editor: " + x.chr + " " + x.kind + " is a part of its own (" + nm + ")");
        }
        for (Target& t : groupParts(own)) found.push_back(std::move(t));
      }
    }
    addFxParts(found);
    std::set<UObject*> on_meshes;  // (every color material on a fighter's mesh, part or not)
    for (const Seen& x : seen) on_meshes.insert(x.m);
    // Other materials on the same meshes drawn from the same color texture (Sol's Dragon Install skin
    // next to its outfit) take the edits too.
    for (Target& t : found) {
      std::set<UObject*> bases;
      for (UObject* mid : t.mids) {
        bases.insert(getTexture(mid, STR("BaseMap")));
        for (const Target& old : g_targets)
          for (size_t i = 0; i < old.mids.size(); i++)
            if (old.mids[i] == mid) bases.insert(old.orig[i].first);  // (ours may be on it now)
      }
      bases.erase(nullptr);
      for (UObject* comp : t.comps)
        for (int i = 0, n = numMaterials(comp); i < n; i++) {
          UObject* m = material(comp, i);
          if (!m || std::find(t.mids.begin(), t.mids.end(), m) != t.mids.end()) continue;
          if (std::any_of(found.begin(), found.end(), [&](const Target& o) { return std::find(o.mids.begin(), o.mids.end(), m) != o.mids.end(); })) continue;
          bool same = bases.count(getTexture(m, STR("BaseMap"))) > 0;
          for (const Target& old : g_targets)  // Edited before, so its own texture is in the old record
            for (size_t k = 0; !same && k < old.mids.size(); k++)
              if (old.mids[k] == m) same = bases.count(old.orig[k].first) > 0;
          if (same) t.mids.push_back(m);
        }
    }
    for (Target& t : found)
      addOutlines(t, [&] {
        std::vector<UObject*> all;  // (the fighter's meshes: every part's)
        for (const Target& o : found)
          if (o.pawn == t.pawn) all.insert(all.end(), o.comps.begin(), o.comps.end());
        for (UObject* c : fighterParts())
          if (c && c->GetOuterPrivate() == t.pawn && std::find(all.begin(), all.end(), c) == all.end()) all.push_back(c);
        return all;
      }(), [&](UObject* m) { return std::any_of(found.begin(), found.end(), [&](const Target& o) { return std::find(o.mids.begin(), o.mids.end(), m) != o.mids.end(); }); });
    // The fight's other live copies of the same color materials, on no mesh (a smear's "sol_wep" is one of
    // them), take the edits too.
    {
      std::vector<UObject*> pool;
      allOf(STR("REDMaterialInstanceDynamic"), pool);
      int added = 0;
      for (Target& t : found) t.own_mids = t.mids.size();  // (what follows are the pool's copies)
      for (Target& t : found) {
        if (t.fx_only) continue;
        std::map<std::string, int> by;  // (what the copies are of, for the log)
        for (UObject* m : poolCopies(t, pool, on_meshes, [&](UObject* x) {
               return std::any_of(found.begin(), found.end(), [&](const Target& o) { return std::find(o.mids.begin(), o.mids.end(), x) != o.mids.end(); });
             })) {
          t.mids.push_back(m);
          t.copies.insert(m);
          by[narrow(parentOf(m)->GetName())]++;
          added++;
        }
        if (!by.empty()) {
          std::string l;
          for (const auto& [n, c] : by) l += " " + n + " x" + std::to_string(c);
          COMBO_LOG("color editor: " + keyOf(t) + " live copies:" + l);
        }
      }
      if (added) COMBO_LOG("color editor: " + std::to_string(added) + " more live copies of the color materials (effects)");
    }
    for (const auto& [index, m] : shared)
      if (index < found.size() && std::find(found[index].mids.begin(), found[index].mids.end(), m) == found[index].mids.end()) found[index].mids.push_back(m);
    // A model kept hidden is decided when first found (a preview of ours shows it later, and the body or weapon
    // may just be hidden for a moment).
    for (Target& t : found) {
      t.kept_hidden = !t.fx_only && t.kind != "MAIN" && unequipped(t.kind) != "WEP" && std::none_of(t.comps.begin(), t.comps.end(), isVisible);
      for (const Target& old : g_targets)
        if (keyOf(old) == keyOf(t) && old.pawn == t.pawn) t.kept_hidden = old.kept_hidden;
    }
    // The textures the game had for each material (from before any of ours).
    std::set<UObject*> ours_now;  // (our textures: never a material's own)
    for (const auto& [k, sh] : g_shown) { ours_now.insert(sh.base); ours_now.insert(sh.sss); }
    for (const Shown& sh : scanTextures()) { ours_now.insert(sh.base); ours_now.insert(sh.sss); }
    ours_now.insert(g_hl.base); ours_now.insert(g_hl.sss); ours_now.insert(g_hl_off.base); ours_now.insert(g_hl_off.sss);
    ours_now.erase(nullptr);
    std::set<UObject*> powered_own;
    for (const Target& old : g_targets)
      for (const auto& [pb, ps] : old.orig_p) { powered_own.insert(pb); powered_own.insert(ps); }
    powered_own.erase(nullptr);
    for (Target& t : found)
      for (UObject* mid : t.mids) {
        std::pair<UObject*, UObject*> o{getTexture(mid, STR("BaseMap")), getTexture(mid, STR("SssMap"))};
        if (ours_now.count(o.first) || powered_own.count(o.first)) o.first = chainTexture(parentOf(mid), "BaseMap");  // (a copy made while ours was on: the game's from its instances)
        if (ours_now.count(o.second) || powered_own.count(o.second)) o.second = chainTexture(parentOf(mid), "SssMap");
        for (const Target& old : g_targets)
          for (size_t i = 0; i < old.mids.size(); i++)
            if (old.mids[i] == mid) o = old.orig[i];
        if (outlineOnly(mid)) o = {nullptr, gameSss(mid)};  // An outline has no color texture. Its shadow one comes from its instance
        t.orig.push_back(o);
      }
    for (Target& t : found) {
      if (t.orig.empty() || (!t.orig.front().first && !t.orig.front().second)) continue;
      for (UObject* c : fighterParts()) {
        if (!c || c->GetOuterPrivate() != t.pawn) continue;
        for (int i = 0, n = (std::min)(numMaterials(c), 64); i < n; i++) {
          UObject* m = material(c, i);
          if (!m || !isDynamic(m) || std::find(t.alias_mids.begin(), t.alias_mids.end(), m) != t.alias_mids.end()) continue;
          if (std::any_of(found.begin(), found.end(), [&](const Target& o) { return std::find(o.mids.begin(), o.mids.end(), m) != o.mids.end(); })) continue;
          if (!hasAlias(m, t.orig.front().first, t.orig.front().second)) continue;
          t.alias_mids.push_back(m);
          t.alias_items.push_back(reinterpret_cast<const uint8_t*>(m->GetObjectItem()));
          static std::set<std::string> said;
          if (said.insert(keyOf(t) + narrow(m->GetName())).second)
            COMBO_LOG("color editor: " + keyOf(t) + ": " + narrow(m->GetName()) + " on " + narrow(c->GetName()) + " reads its texture under another name, so it follows the edits");
        }
      }
    }
    for (Target& t : found) {
      std::string pn, pk;
      UObject* pmic = t.mids.empty() ? nullptr : colorSource(t.mids.front(), pn, pk);
      UObject* pbase = pmic ? micTexture(pmic, kSkinParams[0]) : nullptr;
      UObject* psss = pmic ? micTexture(pmic, kSkinParams[1]) : nullptr;
      t.powered = pbase && psss;
      if (!t.powered) continue;
      for (UObject* mid : t.mids) {
        std::pair<UObject*, UObject*> o{getTexture(mid, kSkinParamsW[0]), getTexture(mid, kSkinParamsW[1])};
        if (ours_now.count(o.first)) o.first = chainTexture(parentOf(mid), kSkinParams[0]);
        if (ours_now.count(o.second)) o.second = chainTexture(parentOf(mid), kSkinParams[1]);
        for (const Target& old : g_targets)
          for (size_t i = 0; i < old.mids.size() && i < old.orig_p.size(); i++)
            if (old.mids[i] == mid) o = old.orig_p[i];
        if (outlineOnly(mid)) o = {nullptr, chainTexture(parentOf(mid), kSkinParams[1])};
        t.orig_p.push_back(o);
      }
      static std::set<std::string> said;
      if (said.insert(keyOf(t)).second)
        COMBO_LOG("color editor: " + keyOf(t) + " has a powered-up look (GIO_Skin_Base " + narrow(pbase->GetName()) + ", GIO_Skin_Sss " + narrow(psss->GetName()) + ", on " +
                  std::to_string(std::count_if(t.orig_p.begin(), t.orig_p.end(), [&](const auto& o) { return o.first && o.first == t.orig_p.front().first; })) + " of " +
                  std::to_string(t.mids.size()) + " materials, GIO_Skin_Sss on " +
                  std::to_string(std::count_if(t.orig_p.begin(), t.orig_p.end(), [&](const auto& o) { return o.second && o.second == t.orig_p.front().second; })) + ")");
    }
    {  // Coverage check, once per part this session: every slot on its meshes and whether it takes the recolor. MISSED: it
       // reads one of this fighter's color textures (any part's) but won't take the edit.
      static std::set<std::string> said;
      auto texOf = [](UObject* m, const char* param) -> UObject* {
        if (isDynamic(m)) return getTexture(m, param[0] == 'B' ? STR("BaseMap") : STR("SssMap"));
        return isMatInstance(m) ? chainTexture(m, param) : nullptr;
      };
      for (const Target& t : found) {
        if (!said.insert(keyOf(t)).second) continue;
        std::map<UObject*, std::string> owner_tex;  // (the fighter's color textures, by part)
        for (const Target& o : found)
          if (o.pawn == t.pawn)
            for (const auto& [b0, s0] : o.orig) { if (b0) owner_tex[b0] = o.kind; if (s0) owner_tex[s0] = o.kind; }
        int slots = 0, taken = 0, missed = 0;
        for (UObject* comp : t.comps) {
          UObject* mesh = meshOf(comp);
          for (int i = 0, n = numMaterials(comp); i < n && i < 32; i++) {
            UObject* m = material(comp, i);
            if (!m) continue;
            slots++;
            const bool ours = std::find(t.mids.begin(), t.mids.end(), m) != t.mids.end();
            bool other = false;  // (another part's own: listed there)
            for (const Target& o : found) other |= &o != &t && o.pawn == t.pawn && std::find(o.mids.begin(), o.mids.end(), m) != o.mids.end();
            UObject* base = texOf(m, "BaseMap");
            UObject* sss = texOf(m, "SssMap");
            std::string reads;
            if (auto f = owner_tex.find(base); base && f != owner_tex.end()) reads = f->second;
            else if (auto g = owner_tex.find(sss); sss && g != owner_tex.end()) reads = g->second;
            const bool miss = !ours && !other && !reads.empty();
            if (ours) taken++;
            if (miss) missed++;
            UObject* p = parentOf(m);
            COMBO_LOG("color editor: coverage " + keyOf(t) + " " + (mesh ? narrow(mesh->GetName()) : std::string("?")) + " slot " + std::to_string(i) + ": " +
                      (p && isDynamic(m) ? narrow(p->GetName()) + " (dynamic)" : narrow(m->GetName()) + (isDynamic(m) ? " (dynamic)" : " (shared asset)")) +
                      " BaseMap " + (base ? narrow(base->GetName()) : std::string("-")) + " SssMap " + (sss ? narrow(sss->GetName()) : std::string("-")) +
                      (ours ? ": takes the recolor" : other ? ": another part's" : miss ? ": MISSED, reads " + reads + "'s texture but isn't recolored" : ""));
          }
        }
        COMBO_LOG("color editor: coverage " + keyOf(t) + ": " + std::to_string(slots) + " slots, " + std::to_string(taken) + " take the recolor, " +
                  std::to_string(missed) + " MISSED");
      }
    }
    const std::string was = shownPart() ? partKey(*shownPart()) : std::string();
    g_targets = std::move(found);
    g_targets_gen++;
    for (Target& t : g_targets) {  // Where each material and mesh sits in the object array now, checked before the smears use them
      t.items.clear();
      for (UObject* o : t.mids) t.items.push_back(o ? reinterpret_cast<const uint8_t*>(o->GetObjectItem()) : nullptr);
      for (UObject* o : t.comps) t.items.push_back(o ? reinterpret_cast<const uint8_t*>(o->GetObjectItem()) : nullptr);
    }
    g_smear_stale = true;  // The fighters' materials may be new ones, so the smears' live copies are looked up again
    g_target = 0;
    g_setup_home.clear();  // (the first-time setup's part was in the old fight)
    g_fight = asw_engine::get();
    g_pawns = fighters();
    g_bones_for.clear();  // the meshes may be new ones
    g_vecs_for.clear();
    g_vecs.clear();
    // The one edited before, else the player's character's body.
    const auto& kCodes = gameinfo::chara_codes;  // (Jam's and Robo-Ky's models are under USG and ABS)
    const int me = combo_trials::playerChara();
    int mine = -1, same = -1;
    for (int i = 0; i < static_cast<int>(g_targets.size()); i++) {
      if (partKey(g_targets[i]) == was) same = i;
      if (mine < 0 && me >= 0 && me < static_cast<int>(std::size(kCodes)) && codeOf(g_targets[i].chr) == kCodes[me] && g_targets[i].kind == "MAIN") mine = i;
    }
    if (mine < 0)  // No "MAIN", so the player's character's first part
      for (int i = 0; mine < 0 && i < static_cast<int>(g_targets.size()); i++)
        if (me >= 0 && me < static_cast<int>(std::size(kCodes)) && codeOf(g_targets[i].chr) == kCodes[me] && !g_targets[i].no_part) mine = i;
    g_target = same >= 0 ? same : mine >= 0 ? mine : 0;
    if (g_target < static_cast<int>(g_targets.size()) && g_targets[static_cast<size_t>(g_target)].no_part)
      for (int i = 0; i < static_cast<int>(g_targets.size()); i++)
        if (!g_targets[static_cast<size_t>(i)].no_part) { g_target = i; break; }
    if (same < 0) g_powered_look = false;
    COMBO_LOG("color editor: " + std::to_string(g_targets.size()) + " fighter parts/colors" + (target() ? ", editing " + keyOf(*target()) : std::string()));
    g_view_dirty = true;
  }
