  // ---- Menus (character select ...) show saved recolors on the preview models too. They're made from the cached
  // colors on disk (read in training before), so the region map and the worn color need no fight. --------
  bool isVisible(UObject* comp);
  struct MenuGroup {
    Target t;
    std::future<std::shared_ptr<Worn>> job;
    std::shared_ptr<Worn> worn;
    Shown shown;
    std::vector<Edit> ed;
    std::map<std::string, std::array<float, 4>> vecs;  // its saved material colors, as read for the menus
    std::future<Pngs> tex;
    bool tried = false, failed = false;
    bool vecs_only = false;  // Only material colors saved, so no textures are made
  };
  std::map<std::string, MenuGroup> g_menu;  // by target key
  std::map<std::string, std::pair<std::vector<UObject*>, std::vector<Kept>>> g_menu_copies;  // A match's part: its materials then, and their live copies found
  // A part's saved material colors for the menus and sharing. That's the editor's while it has the part, else
  // what was read from disk.
  const std::map<std::string, std::array<float, 4>>* menuVecs(const std::string& key) {
    if (g_edits_loaded.count(key)) { auto v = g_vec_saved.find(key); return v == g_vec_saved.end() ? nullptr : &v->second; }
    auto g = g_menu.find(key);
    return g == g_menu.end() ? nullptr : &g->second.vecs;
  }
  // ---- recolor sharing: pictures are sent as raw RGBA, LZMS packed (Windows' Compression API). Raw, not PNG,
  // so the opponent's bytes never reach a picture decoder here. We make the PNG ourselves (encodePng).
  // Under Wine and Proton (Linux, Steam Deck) the Compression API is a stub that crashes the game when called, so
  // there it's never called: pictures are kept unpacked (a packed size equal to the picture's means unpacked, and
  // Windows reads those too), and LZMS made on Windows can't be unpacked there (a failure, not a crash).
  bool underWine() {
    static const bool wine = GetModuleHandleW(L"ntdll.dll") && GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version");
    return wine;
  }
  std::vector<uint8_t> lzmsPack(const std::vector<uint8_t>& in) {
    if (underWine()) return in;
    COMPRESSOR_HANDLE h = nullptr;
    if (in.empty() || !CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &h)) return {};
    struct Close { COMPRESSOR_HANDLE h; ~Close() { CloseCompressor(h); } } close{h};  // (closed whatever happens below)
    SIZE_T need = 0;
    Compress(h, in.data(), in.size(), nullptr, 0, &need);  // Ask for the size it needs
    std::vector<uint8_t> out(need);
    if (!need || !Compress(h, in.data(), in.size(), out.data(), out.size(), &need)) out.clear();
    else out.resize(need);
    if (!out.empty() && out.size() >= in.size()) return in;  // (no smaller: kept unpacked, so a packed size is never the picture's)
    return out;
  }
  std::vector<uint8_t> lzmsUnpack(const uint8_t* in, size_t n, size_t raw) {  // Worker. Gives exactly raw bytes, or none
    if (n && n == raw) return std::vector<uint8_t>(in, in + n);  // Kept unpacked (made under Wine)
    if (underWine()) return {};
    DECOMPRESSOR_HANDLE h = nullptr;
    if (!n || !raw || !CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &h)) return {};
    struct Close { DECOMPRESSOR_HANDLE h; ~Close() { CloseDecompressor(h); } } close{h};
    std::vector<uint8_t> out(raw);
    SIZE_T got = 0;
    if (!Decompress(h, in, n, out.data(), out.size(), &got) || got != raw) out.clear();
    return out;
  }
  // Turns our own PNG (encodePng's layout, one IDAT of stored deflate blocks with filter 0) back into its pixels.
  bool storedPngPixels(const std::vector<uint8_t>& png, Image& im) {
    auto be = [&](size_t at) { return (uint32_t(png[at]) << 24) | (uint32_t(png[at + 1]) << 16) | (uint32_t(png[at + 2]) << 8) | png[at + 3]; };
    if (png.size() < 33 + 12 || std::memcmp(png.data() + 12, "IHDR", 4) != 0 || std::memcmp(png.data() + 37, "IDAT", 4) != 0) return false;
    im.w = static_cast<int>(be(16));
    im.h = static_cast<int>(be(20));
    const size_t len = be(33);
    if (im.w <= 0 || im.h <= 0 || im.w > 8192 || im.h > 8192 || 41 + len > png.size() || len < 2) return false;
    const size_t row = static_cast<size_t>(im.w) * 4;
    im.px.clear();
    im.px.reserve(row * im.h);
    size_t at = 41 + 2, end = 41 + len, col = 0;  // Skip the zlib header. col is the place in the row (0 = the filter byte)
    bool last = false;
    while (!last && at + 5 <= end) {
      last = png[at] & 1;
      if ((png[at] >> 1) & 3) return false;  // Not stored, so not ours
      const size_t n = png[at + 1] | (png[at + 2] << 8);
      at += 5;
      if (at + n > end) return false;
      for (size_t i = 0; i < n; i++) {
        if (col == 0) { if (png[at + i] != 0) return false; }
        else im.px.push_back(png[at + i]);
        col = col == row ? 0 : col + 1;
      }
      at += n;
    }
    return last && im.px.size() == row * im.h;
  }
  struct Packed { bool ok = false; int w[2] = {}, h[2] = {}; std::vector<uint8_t> z[2]; };  // base, shadow
  Packed packPngs(std::shared_ptr<const Pngs> p) try {  // Worker. A failure is a not-ok result, never a throw
    Packed k;
    if (underWine()) return k;  // Unpacked, the pictures are too big to send (and the other side drops them), so no sharing from there
    Image im[2];
    if (!storedPngPixels(p->base, im[0]) || !storedPngPixels(p->sss, im[1])) return k;
    for (int i = 0; i < 2; i++) { k.w[i] = im[i].w; k.h[i] = im[i].h; k.z[i] = lzmsPack(im[i].px); if (k.z[i].empty()) return k; }
    k.ok = true;
    return k;
  } catch (...) {
    return Packed{};
  }

  // Recolored textures made for a slot, kept (rooted) while its saves stay the same. Character select makes them
  // and the fight that follows takes them as they are (building a texture stalls the game thread, not for mid-round).
  struct TexKept {  // packed is for sharing, vecs is the part's saved material colors as read with the textures
    std::filesystem::file_time_type edits, paint;
    bool follow = false;
    Shown shown;
    std::shared_future<Packed> packed;
    std::map<std::string, std::array<float, 4>> vecs;
  };
  std::map<std::string, TexKept> g_menu_tex;
  bool menuTexKept(const Shown& s) {
    return s.base && std::any_of(g_menu_tex.begin(), g_menu_tex.end(), [&](const auto& kv) { return kv.second.shown.base == s.base; });
  }
  std::vector<std::future<std::shared_ptr<Worn>>> g_menu_orphans;  // Jobs of groups that are gone, dropped once done (a future waits when destroyed)
  std::vector<std::future<std::shared_ptr<CharMap>>> g_map_orphans;  // Region maps no menu waits for now, dropped once done
  void dropPngOrphans();
  void menuDropOrphans() {
    dropPngOrphans();
    g_map_orphans.erase(std::remove_if(g_map_orphans.begin(), g_map_orphans.end(),
                                       [](auto& f) { return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }),
                        g_map_orphans.end());
    g_menu_orphans.erase(std::remove_if(g_menu_orphans.begin(), g_menu_orphans.end(),
                                        [](auto& f) { return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }),
                         g_menu_orphans.end());
  }
  void menuForget(MenuGroup& g) {
    if (!menuTexKept(g.shown)) unroot(g.shown);  // (kept ones stay for the next model of the slot)
    if (g.job.valid() && g.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) g_menu_orphans.push_back(std::move(g.job));
    if (g.tex.valid()) g_png_orphans.push_back(std::move(g.tex));
  }
  std::map<std::string, std::future<std::shared_ptr<CharMap>>> g_menu_maps;
  int g_menu_tick = 0;
  void menuRelease_() {
    for (auto& [k, g] : g_menu) menuForget(g);  // The materials aren't touched, they go with the menu
    g_menu.clear();
    g_menu_copies.clear();
    for (auto& [k, f] : g_menu_maps) if (f.valid()) g_map_orphans.push_back(std::move(f));  // (made again when a menu needs one)
    g_menu_maps.clear();
    menuDropOrphans();
  }
  // An object that's whole: not being loaded, not being destroyed, not a template, and in a level. The
  // FUObjectItem flags in 4.25 are AsyncLoading 1 << 27, Unreachable 1 << 28 and PendingKill 1 << 29.
  bool whole(UObject* o) {
    if (!o || !o->GetObjectItem()) return false;
    const int32_t fl = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(o->GetObjectItem()) + 8);
    if (fl & ((1 << 27) | (1 << 28) | (1 << 29))) return false;
    const auto name = o->GetFullName();
    return name.find(STR("Default__")) == StringType::npos && name.find(STR("PersistentLevel")) != StringType::npos;
  }
  // The opponent's recolor (game thread). Kept after the fight so it can be saved, but its textures are let go then.
  struct RxPart { std::string kind; std::map<std::string, std::array<float, 4>> vecs; std::future<Pngs> job; Shown shown; bool failed = false; };
  struct Rx { std::string chr, color, stpl; std::vector<RxPart> parts; bool live = false; } g_rx;  // live means it's this fight's
  std::string g_my_chr, g_my_color;  // our fighter this fight (from shareNoteSides)
  std::mutex g_share_m;              // what the panel reads and asks (any thread)
  std::string g_share_info, g_share_status, g_share_save_slot;
  // The fight's live copies of a part's materials that are on no mesh: of its color materials, and of its other
  // materials taking the recolor (a glow, an outline) if they're this slot's own. A smear's "sol_wep" and
  // Ramlethal's sword glow are drawn from them. taken(m) says m is a part's already.
  template <class Taken> std::vector<UObject*> poolCopies(const Target& t, const std::vector<UObject*>& pool, const std::set<UObject*>& on_meshes, Taken taken) {
    std::vector<UObject*> out;
    if (!t.src.empty() || t.mids.empty()) return out;  // Another color's material. Its copies may be another fighter's
    std::set<UObject*> mics;
    for (UObject* mid : t.mids) {
      std::string n, k;
      if (UObject* mic = colorSource(mid, n, k); mic && mic != mid) mics.insert(mic);
      else if (UObject* p = parentOf(mid); p && isMatInstance(p)) {
        std::string c2, s2;
        if (slotOfPath(narrow(p->GetFullName()), c2, s2) && c2 == t.chr && s2 == t.color) mics.insert(p);
      }
    }
    UObject* ref = t.mids.front();
    if (t.fx_only && std::none_of(g_targets.begin(), g_targets.end(), [&](const Target& o) { return o.fx_only && o.pawn != t.pawn && o.fx_mic == t.fx_mic; }))
      for (const Target& o : g_targets)
        if (o.pawn == t.pawn && o.chr == t.chr && o.color == t.color && o.kind == "MAIN" && !o.fx_only && !o.mids.empty()) { ref = o.mids.front(); break; }
    for (UObject* m : pool) {
      if (!mics.count(parentOf(m)) || m->GetOuterPrivate() != ref->GetOuterPrivate()) continue;  // (this fight's pool only)
      if (on_meshes.count(m) || taken(m)) continue;
      out.push_back(m);
    }
    return out;
  }
  // The materials a part's material color rows are made from, as the editor lists them: every material with a
  // color parameter on its meshes, less decals and what other(m) says is another part's.
  template <class Other> std::vector<UObject*> vecMats(const Target& t, Other other, const std::vector<const Target*>& all, bool mirror) {
    std::vector<UObject*> seen, mats;
    g_vec_outside.clear();
    for (UObject* comp : t.comps)
      for (int i = 0, n = numMaterials(comp); i < n; i++) {
        UObject* m = material(comp, i);
        if (!isDynamic(m) || std::find(seen.begin(), seen.end(), m) != seen.end()) continue;
        seen.push_back(m);
        if (g_extra_read.count(t.chr + "/" + t.kind) && std::find(t.mids.begin(), t.mids.end(), m) == t.mids.end()) continue;  // (a part sharing another's meshes: its own only)
        if (!hasVector(m, "OutlineColor") && (isDecal(m) || getTexture(m, STR("Decal")))) continue;
        if (other(m)) continue;
        if (!anyColor(m)) continue;
        mats.push_back(m);
      }
    for (UObject* c : fighterParts()) {
      if (!c || c->GetOuterPrivate() != t.pawn) continue;
      const Target* owner = outsideOwner(c, t.pawn, all);
      if (!owner || owner->kind != t.kind) continue;
      for (int i = 0, n = (std::min)(numMaterials(c), 64); i < n; i++) {
        UObject* m = material(c, i);
        if (!m || !isDynamic(m) || std::find(seen.begin(), seen.end(), m) != seen.end()) continue;
        seen.push_back(m);
        const bool own = std::find(t.mids.begin(), t.mids.end(), m) != t.mids.end();
        if (!own && std::any_of(all.begin(), all.end(), [&](const Target* o) { return std::find(o->mids.begin(), o->mids.end(), m) != o->mids.end(); })) continue;
        if (!hasVector(m, "OutlineColor") && (isDecal(m) || getTexture(m, STR("Decal")))) continue;
        if (!anyColor(m)) continue;
        if (g_extra_read.count(t.chr + "/" + t.kind) && !own) continue;
        if (other(m)) continue;
        if (!own && onPartMesh(m, all)) continue;
        g_vec_outside.insert(m);
        mats.push_back(m);
      }
    }
    for (const Twin& tw : poolTwins(t, mats, mirror))
      if (!other(tw.obj)) { twinKeep(tw); mats.push_back(tw.obj); }
    return mats;
  }
  // A part outside the editor (menus, matches, the opponent's): its rows, kept per key while its materials stay.
  // parts is every part found there, so another part's own color material isn't listed with this one.
  const std::vector<VecGroup>& menuRows(const std::string& key, const Target& t, const std::map<std::string, Target>& parts) {
    std::vector<UObject*> sig = t.mids;  // Its materials, then the fighter's other parts' (which it mustn't list)
    for (const auto& kv : parts)
      if (kv.second.pawn == t.pawn && kv.second.kind != t.kind) sig.insert(sig.end(), kv.second.mids.begin(), kv.second.mids.end());
    auto& ro = g_menu_rows[key];
    if (ro.first != sig)
    {
      std::vector<const Target*> all;
      for (const auto& kv : parts) if (kv.second.pawn == t.pawn) all.push_back(&kv.second);
      ro = {sig, partRows(vecMats(t, [&](UObject* m) {
              return std::any_of(parts.begin(), parts.end(), [&](const auto& kv) {
                return kv.second.pawn == t.pawn && kv.second.kind != t.kind && std::find(kv.second.mids.begin(), kv.second.mids.end(), m) != kv.second.mids.end();
              });
            }, all, true))};
    }
    return ro.second;
  }
  void rxPutOn(const Target& t, const std::string& key, const std::map<std::string, Target>& parts) {  // Puts its texture and material colors on the opponent's fighter
    auto part = std::find_if(g_rx.parts.begin(), g_rx.parts.end(), [&](const RxPart& p) { return p.kind == t.kind; });
    if (part == g_rx.parts.end() || part->failed || t.mids.empty()) return;  // A part they haven't recolored keeps the game's
    if (!part->shown.base) {
      if (!part->job.valid() || part->job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
      Pngs png = part->job.get();
      if (png.base.empty() || !importPngs(ctxOf(t), png, part->shown)) { part->failed = true; COMBO_LOG("share: the opponent's " + key + " couldn't be made"); return; }
      COMBO_LOG("share: the opponent's recolor on their " + key);
    }
    for (UObject* mid : t.mids) {
      if (outlineOnly(mid)) {  // An outline takes the shadow texture only
        if (getTexture(mid, STR("SssMap")) != part->shown.sss) setTexture(mid, STR("SssMap"), part->shown.sss);
        continue;
      }
      if (getTexture(mid, STR("BaseMap")) != part->shown.base) setTexture(mid, STR("BaseMap"), part->shown.base);
      std::string n, k;
      UObject* mic = colorSource(mid, n, k);
      UObject* mic0 = colorSource(t.mids.front(), n, k);
      if ((mic ? micTexture(mic, "SssMap") : nullptr) == (mic0 ? micTexture(mic0, "SssMap") : nullptr) && getTexture(mid, STR("SssMap")) != part->shown.sss)
        setTexture(mid, STR("SssMap"), part->shown.sss);
    }
    if (!part->vecs.empty()) {
      for (const VecGroup& row : menuRows("rx/" + key, t, parts)) {
        auto c = part->vecs.find(row.label);
        if (c == part->vecs.end()) continue;
        for (size_t i = 0; i < row.mids.size(); i++) setVector(row.mids[i], wide(row.paramOf(i)).c_str(), c->second.data());
      }
    }
  }
  void shareSaveNow();
  // A match's mesh scans, timed: each walks every object, so it's what a fight
  // outside training pays. Logged every 10 s of a fight: how many, their average and slowest, and the material pool's.
  struct MatchScans { int n = 0, pool_n = 0; double ms = 0, slowest = 0, pool_ms = 0; Clock::time_point since = Clock::now(); } g_match_scans;
  struct ScanTimer {
    Clock::time_point t0 = Clock::now();
    ~ScanTimer() {
      MatchScans& m = g_match_scans;
      const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
      m.n++;
      m.ms += ms;
      m.slowest = (std::max)(m.slowest, ms);
      if (Clock::now() - m.since < std::chrono::seconds(10)) return;
      char b[200];
      snprintf(b, sizeof(b), "perf (match): %d mesh scans, %.2f ms each, slowest %.2f ms; %d material pool scans, %.2f ms each", m.n, m.ms / m.n, m.slowest, m.pool_n,
               m.pool_n ? m.pool_ms / m.pool_n : 0.0);
      COMBO_LOG(b);
      m = MatchScans{};
    }
  };
  void menuUpdateNow(bool in_fight) {
    shareSaveNow();  // A save asked for from the panel
    menuDropOrphans();
    if (asw_engine::get() && !in_fight) { menuRelease_(); return; }  // Training's fight belongs to the editor
    if (g_menu_tick++ % (in_fight ? 60 : 30)) return;  // Every half second or so, or every second in a fight since it looks through every mesh
    std::optional<ScanTimer> timer;
    if (in_fight) timer.emplace();
    std::set<UObject*> fight;  // Any fight's own materials are never touched from here
    for (const Target& t : g_targets) fight.insert(t.mids.begin(), t.mids.end());
    std::map<std::string, Target> found;
    std::vector<UObject*> comps;
    allOf(STR("SkeletalMeshComponent"), comps);
    std::vector<Seen> seen;
    for (UObject* comp : comps) {
      if (!whole(comp) || !isVisible(comp)) continue;  // Hidden ones, like the Dragon Install outfit, aren't worth the work
      for (int i = 0, n = numMaterials(comp); i < n && i < 32; i++) {
        UObject* m = material(comp, i);
        std::string name, kind, chr, color;
        UObject* mic = isDynamic(m) && !fight.count(m) ? colorSource(m, name, kind) : nullptr;
        if (!mic || !slotOfPath(name, chr, color)) continue;
        seen.push_back({comp, m, mic, comp->GetOuterPrivate(), chr, color, kind});
      }
    }
    for (Target& t : groupParts(seen)) {  // One model per character there, so two of the same color share a group
      auto [f, added] = found.emplace(keyOf(t), t);
      if (!added) {
        for (UObject* m : t.mids) if (std::find(f->second.mids.begin(), f->second.mids.end(), m) == f->second.mids.end()) f->second.mids.push_back(m);
        for (UObject* c : t.comps) if (std::find(f->second.comps.begin(), f->second.comps.end(), c) == f->second.comps.end()) f->second.comps.push_back(c);
      }
    }
    {  // As the training editor finds them: the other materials on a part's meshes drawn from its texture, and in a
       // fight the pool's live copies (looked for again only when the part's materials change)
      std::set<UObject*> on_meshes;
      for (const Seen& x : seen) on_meshes.insert(x.m);
      auto taken = [&](UObject* m) {
        return fight.count(m) > 0 || std::any_of(found.begin(), found.end(), [&](const auto& kv) { return std::find(kv.second.mids.begin(), kv.second.mids.end(), m) != kv.second.mids.end(); });
      };
      for (auto& [key, t] : found) {
        std::set<UObject*> bases;
        for (UObject* mid : t.mids) {
          bases.insert(getTexture(mid, STR("BaseMap")));
          std::string n, k;
          if (UObject* mic = colorSource(mid, n, k)) bases.insert(micTexture(mic, "BaseMap"));
        }
        if (auto g = g_menu.find(key); g != g_menu.end()) bases.insert(g->second.shown.base);  // (ours may be on them now)
        if (auto k = g_menu_tex.find(key); k != g_menu_tex.end()) bases.insert(k->second.shown.base);
        bases.erase(nullptr);
        std::vector<UObject*> add;
        for (UObject* comp : t.comps)
          for (int i = 0, n = numMaterials(comp); i < n && i < 32; i++) {
            UObject* m = material(comp, i);
            if (m && isDynamic(m) && !taken(m) && std::find(add.begin(), add.end(), m) == add.end() && bases.count(getTexture(m, STR("BaseMap")))) add.push_back(m);
          }
        t.mids.insert(t.mids.end(), add.begin(), add.end());
      }
      for (auto it = g_menu_copies.begin(); it != g_menu_copies.end();) it = found.count(it->first) ? std::next(it) : g_menu_copies.erase(it);
      if (in_fight) {
        std::vector<UObject*> pool;
        for (auto& [key, t] : found) {
          auto& c = g_menu_copies[key];
          if (c.first != t.mids) {
            if (pool.empty()) {
              const Clock::time_point p0 = Clock::now();
              allOf(STR("REDMaterialInstanceDynamic"), pool);
              g_match_scans.pool_n++;
              g_match_scans.pool_ms += std::chrono::duration<double, std::milli>(Clock::now() - p0).count();
            }
            c.first = t.mids;
            c.second.clear();
            for (UObject* m : poolCopies(t, pool, on_meshes, taken)) c.second.push_back(keep(m));
            if (!c.second.empty()) COMBO_LOG("color editor: the match's " + key + ": " + std::to_string(c.second.size()) + " live copies");
          }
          for (const Kept& k : c.second)
            if (k.alive() && !taken(k.obj)) t.mids.push_back(k.obj);
        }
      }
    }
    for (auto& [key, t] : found)  // Their outlines, once every part's own materials are known
      addOutlines(t, [&] {
        std::vector<UObject*> all;  // (the fighter's meshes: every part's)
        for (const auto& kv : found)
          if (kv.second.pawn == t.pawn) all.insert(all.end(), kv.second.comps.begin(), kv.second.comps.end());
        return all;
      }(), [&](UObject* m) {
        return fight.count(m) > 0 || std::any_of(found.begin(), found.end(), [&](const auto& kv) { return std::find(kv.second.mids.begin(), kv.second.mids.end(), m) != kv.second.mids.end(); });
      });
    for (auto it = g_menu.begin(); it != g_menu.end();)  // Models that are gone are let go
      if (!found.count(it->first)) { menuForget(it->second); it = g_menu.erase(it); } else ++it;
    menuDropOrphans();
    std::error_code ec;
    for (auto& [key, t] : found) {
      if (in_fight && g_rx.live && t.chr == g_rx.chr && t.color == g_rx.color && !(t.chr == g_my_chr && t.color == g_my_color)) {
        auto ours = g_menu.find(key);
        if (ours != g_menu.end() && std::none_of(g_rx.parts.begin(), g_rx.parts.end(), [&](const RxPart& p) { return p.kind == t.kind; })) {
          for (UObject* mid : t.mids) {  // Ours for their slot went on before theirs came, so a part they didn't recolor gets the game's own
            std::string n, k;
            if (outlineOnly(mid)) {  // (the shadow texture only, from its instances)
              setTexture(mid, STR("SssMap"), gameSss(mid));
            } else if (UObject* mic = colorSource(mid, n, k)) {
              if (UObject* b = micTexture(mic, "BaseMap")) setTexture(mid, STR("BaseMap"), b);
              if (UObject* sm = micTexture(mic, "SssMap")) setTexture(mid, STR("SssMap"), sm);
            }
          }
          menuForget(ours->second);
          g_menu.erase(ours);
        }
        rxPutOn(t, key, found);  // (the opponent's own recolor on their fighter, not ours for that slot)
        continue;
      }
      if (!std::filesystem::exists(editsFile(t), ec) && !std::filesystem::exists(paintFile(t), ec)) continue;  // (nothing saved for it)
      if (in_fight && g_hold.count(t.chr + "/" + t.color) && !g_menu.count(key)) continue;  // Saved mid-fight and not worn before, so it goes on from the next fight
      MenuGroup& g = g_menu[key];
      g.t.chr = t.chr; g.t.color = t.color; g.t.kind = t.kind; g.t.src = t.src;
      g.t.mids = t.mids;
      g.t.comps = t.comps;  // (its material colors are on every material of its meshes)
      g.t.pawn = t.pawn;
      if (!g.failed && !g.shown.base && texState(t) == 1) {  // Made on other textures, so not put on until it's read again in training
        g.failed = true;
        COMBO_LOG("color editor: " + key + "'s textures changed since they were read (a skin mod added or removed): its recolor waits for training");
        continue;
      }
      if (in_fight && !g_fx_slots.count(t.chr + "/" + t.color)) fxBuild(g.t);  // The slot's saved effect colors, put back with battleGone
      if (g.failed) continue;
      std::error_code tec;
      const auto e_time = std::filesystem::last_write_time(editsFile(t), tec);
      const auto p_time = std::filesystem::last_write_time(paintFile(t), tec);
      if (!g.shown.base) {
        auto kept = g_menu_tex.find(key);
        const bool held = in_fight && g_hold.count(t.chr + "/" + t.color);  // Saved mid-fight, so it keeps the look it had
        if (kept != g_menu_tex.end() && (held || (kept->second.edits == e_time && kept->second.paint == p_time && kept->second.follow == g_follow))) {
          g.shown = kept->second.shown;
          g.vecs = kept->second.vecs;  // Its material colors come with it, read when the textures were made
        }
        if (held && !g.shown.base) continue;  // Nothing kept to show, so the slot's new recolor waits for the next fight
      }
      std::shared_future<Packed> packed_now;
      if (!g.shown.base && !g.vecs_only) {  // Made from the map, the slot's colors and the edits, then the textures on a worker
        const std::string mk = mapKey(t);
        if (!g_maps.count(mk)) {  // the region map, from the cached colors
          auto job = g_menu_maps.find(mk);
          if (job == g_menu_maps.end()) {
            const auto prefixes = cachedPrefixes(t.chr, t.kind);
            if (prefixes.empty()) { g.failed = true; continue; }  // Never read in training, so there's nothing to make it from
            g_menu_maps[mk] = std::async(std::launch::async, mapAndMove, g_dir / "cache" / t.chr, t.kind, prefixes, ownOfKey(mk));
          } else if (job->second.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            auto m = job->second.get();
            g_menu_maps.erase(job);
            if (m && m->regions > 0) { g_maps[mk] = m; g_old_fits.clear(); } else g.failed = true;
            if (ownOfKey(mk).empty()) forgetOwn(t.chr, t.kind);  // The slots with their own map are read again
          }
          continue;
        }
        if (!g.tried) {  // What's saved, read once (before the slot's colors, which a part with only material colors doesn't need)
          g.tried = true;
          g.vecs.clear();  // Only what was read for the menus. The editor's unsaved ones stay
          loadEdits(g.t, g.ed, g_maps[mk]->regions, false, {}, false, &g.vecs);
          g.vecs_only = !anyEdit(g.ed) && !hasPaint(g.t);
          if ((g.vecs_only && g.vecs.empty()) || g.t.mids.empty()) { g.failed = true; continue; }
          continue;
        }
        if (!g.worn) {  // the slot's own colors
          if (!g.job.valid()) {
            const auto dir = g_dir / "cache" / t.chr;
            const std::string prefix = prefixOf(srcOf(t), t.kind);
            g.job = std::async(std::launch::async, prepareWorn, g_maps[mk], dir / (prefix + "_BaseMap.png"), dir / (prefix + "_SssMap.png"));
          } else if (g.job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            g.worn = g.job.get();
            if (!g.worn) g.failed = true;
          }
          continue;
        }
        if (!g.tex.valid() && !g.shown.base && !g.failed) {  // One encode at a time. This group's turn comes when none is running
          if (g_encoding == 0) g.tex = startEncode(g.worn, g.ed, g_follow, paintBytes(g.t));
          continue;
        }
        if (g.tex.valid()) {
          if (g.tex.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
          Pngs png = g.tex.get();
          if (g.t.mids.empty() || !importPngs(ctxOf(g.t), png, g.shown)) g.failed = true;
          else packed_now = std::async(std::launch::async, packPngs, std::make_shared<const Pngs>(std::move(png))).share();  // For sharing, on a worker
          g.worn.reset();  // Made. The slot's colors were only needed for that
          COMBO_LOG("color editor: saved recolor on the menu's " + key + (g.failed ? " failed" : ""));
        }
        if (g.shown.base) {  // Kept for the next model of this slot, and an older one let go
          auto& k = g_menu_tex[key];
          if (k.shown.base && k.shown.base != g.shown.base) unroot(k.shown);
          k = {e_time, p_time, g_follow, g.shown, packed_now, g.vecs};
          if (g_menu_tex.size() > 8)  // A few slots' worth (about 2 big textures each). Ones no model shows now are let go
            for (auto it = g_menu_tex.begin(); it != g_menu_tex.end();)
              if (!g_menu.count(it->first)) { unroot(it->second.shown); it = g_menu_tex.erase(it); } else ++it;
        }
      }
      if (!g.shown.base && !g.vecs_only) continue;
      auto ownSss = [](UObject* mid) {  // The color material's, never ours
        std::string n, k;
        UObject* mic = colorSource(mid, n, k);
        return mic ? micTexture(mic, "SssMap") : nullptr;
      };
      UObject* sss0 = ownSss(g.t.mids.front());
      for (UObject* mid : g.shown.base ? g.t.mids : std::vector<UObject*>()) {  // Put on (again, if the game put its own back)
        if (outlineOnly(mid)) {  // An outline takes the shadow texture only
          if (getTexture(mid, STR("SssMap")) != g.shown.sss) setTexture(mid, STR("SssMap"), g.shown.sss);
          continue;
        }
        if (getTexture(mid, STR("BaseMap")) != g.shown.base) setTexture(mid, STR("BaseMap"), g.shown.base);
        if (ownSss(mid) == sss0 && getTexture(mid, STR("SssMap")) != g.shown.sss) setTexture(mid, STR("SssMap"), g.shown.sss);
      }
      const auto* saved_vecs = menuVecs(key);
      if (saved_vecs && !saved_vecs->empty()) {  // its material colors, the rows as the editor makes them (made again when its materials change)
        for (const VecGroup& row : menuRows(key, g.t, found)) {
          auto c = saved_vecs->find(row.label);
          if (c == saved_vecs->end()) continue;
          for (size_t i = 0; i < row.mids.size(); i++) setVector(row.mids[i], wide(row.paramOf(i)).c_str(), c->second.data());
        }
      }
    }
  }
