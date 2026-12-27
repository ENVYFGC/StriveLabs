  // ---- Material colors. A part's materials' OutlineColor, one per kind of material (Sol's Dragon Install glow and
  // its edges are drawn in it, not from the texture). ----------------------------
  bool isDynamic(UObject* m) {
    return m && m->GetClassPrivate() && narrow(m->GetClassPrivate()->GetName()).find("MaterialInstanceDynamic") != std::string::npos;
  }
  bool hasVector(UObject* m, const std::string& name) {  // In its own parameters or its parents', ignoring case as FNames do
    struct Arr { uint8_t* data; int32_t num, max; };
    if (!name.empty() && name[0] == '#') {
      for (int depth = 0; m && depth < 5; depth++, m = parentOf(m))
        if (auto* a = m->GetValuePtrByPropertyNameInChain<Arr>(STR("ScalarParameterValues")))
          for (int i = 0; i < a->num && i < 128; i++)
            if (_stricmp(narrow(reinterpret_cast<const FName*>(a->data + i * 36)->ToString()).c_str(), name.c_str() + 1) == 0) return true;
      return false;
    }
    for (int depth = 0; m && depth < 5; depth++, m = parentOf(m))
      if (auto* a = m->GetValuePtrByPropertyNameInChain<Arr>(STR("VectorParameterValues")))
        for (int i = 0; i < a->num && i < 64; i++)  // FVectorParameterValue is 48 bytes, name first
          if (_stricmp(narrow(reinterpret_cast<const FName*>(a->data + i * 48)->ToString()).c_str(), name.c_str()) == 0) return true;
    return false;
  }
  // The material colors offered besides OutlineColor, and what to call them. They come from the cast audit of
  // values the official palettes change per slot.
  const std::pair<const char*, const char*> kVecParams[] = {
      {"OutlineColor", ""}, {"OutlineColorEx", "Edge glow"}, {"Taste_color", "Tint"}, {"Rim_Col", "Rim light"}, {"ShadowRim_Col", "Shadow rim"},
      {"Rim_Color", "Rim light"}, {"ShadowRim_Color", "Shadow rim"}, {"Color", "Color"}, {"crystal_colorA", "Crystal A"}, {"crystal_colorB", "Crystal B"},
      {"AuraColor", "Aura"}, {"GlowColor", "Glow color"}, {"wire_color", "Wire"}, {"Font_color", "Font"}, {"Star_color", "Star"},
      {"base_color", "Base color"}, {"Color modifier", "Decal tint"}, {"GIO_Skin_Glow", "Powered-up glow"},
      {"matCap_Color", "Sheen tint"}, {"BaseColor", "Base color"}, {"EdgeColor", "Edge color"}, {"Color01", "Color 1"}, {"Color02", "Color 2"}, {"Color03", "Color 3"}};
  std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }
  bool isNumber(const std::string& param) { return !param.empty() && param[0] == '#'; }
  bool isPicture(const std::string& param) { return !param.empty() && param[0] == '$'; }
  void picSet(UObject* m, const std::string& param, const float v[4]);
  void picGet(UObject* m, const std::string& param, float out[4]);
  void getVector(UObject* mid, const TCHAR* name, float out[4]) {
    if (name && name[0] == STR('$')) {
      picGet(mid, narrow(std::wstring(name + 1)), out);
      return;
    }
    if (name && name[0] == STR('#')) {
      static UFunction* sf = fn(STR("/Script/Engine.MaterialInstanceDynamic:K2_GetScalarParameterValue"));
      if (!sf || !isDynamic(mid)) return;
      struct { FName name; float ret; } sp{FName(name + 1, FNAME_Add), 0.0f};
      mid->ProcessEvent(sf, &sp);
      out[0] = sp.ret; out[1] = 0.0f; out[2] = 0.0f; out[3] = 1.0f;
      return;
    }
    static UFunction* f = fn(STR("/Script/Engine.MaterialInstanceDynamic:K2_GetVectorParameterValue"));
    if (!f || !isDynamic(mid)) return;
    struct { FName name; float ret[4]; } p{FName(name, FNAME_Add), {}};
    mid->ProcessEvent(f, &p);
    std::memcpy(out, p.ret, sizeof(p.ret));
  }
  void setVector(UObject* mid, const TCHAR* name, const float v[4]) {
    if (name && name[0] == STR('$')) {
      picSet(mid, narrow(std::wstring(name + 1)), v);
      return;
    }
    if (name && name[0] == STR('#')) {
      static UFunction* sf = fn(STR("/Script/Engine.MaterialInstanceDynamic:SetScalarParameterValue"));
      if (!sf || !isDynamic(mid) || !std::isfinite(v[0])) return;
      struct { FName name; float value; } sp{FName(name + 1, FNAME_Add), v[0]};
      mid->ProcessEvent(sf, &sp);
      return;
    }
    static UFunction* f = fn(STR("/Script/Engine.MaterialInstanceDynamic:SetVectorParameterValue"));
    if (!f || !isDynamic(mid)) return;
    struct { FName name; float value[4]; } p{FName(name, FNAME_Add), {v[0], v[1], v[2], v[3]}};
    mid->ProcessEvent(f, &p);
  }
  // ---- A part's decal lines (line art drawn over the color texture, like Jam's thigh creases) get one color,
  // listed with the material colors and saved, undone and exported with them. A worker makes the decal texture
  // again from the game's own. White stays white, the strongest line becomes the color, and every texel between
  // keeps its strength. -----------------------------------------------------
  const std::string kDecalLabel = "Lines (decal)";
  struct DecalPix {  // A decal texture's own pixels, read once. Shared, since they're the game's.
    Image img;
    float smax = 0;        // the strongest line's strength (1 - lightness)
    uint32_t darkest = 0;  // its color
    bool tried = false;
  };
  struct DecalTint {  // one part's tint of it (two fighters, or two parts, never share one)
    UObject* tex = nullptr;   // the game's texture
    UObject* ours = nullptr;  // our tinted one, on now
    std::future<Pngs> job;
    bool edited = false, pending = false;
    float want[3] = {};
    Clock::time_point asked;
    std::vector<UObject*> mids;  // this part's materials drawing it
  };
  std::map<UObject*, DecalPix> g_decal_pix;                         // by the game's texture
  std::map<std::pair<UObject*, std::string>, DecalTint> g_decals;  // by (the game's texture, the part's key)
  std::map<UObject*, std::pair<UObject*, std::string>> g_decal_of;  // Decal material -> its tint's key (its texture, taken before ours went on)
  void unrootOne(UObject* o) { tex_upload::forget(o); if (o && o->GetObjectItem()) o->GetObjectItem()->UnsetRootSet(); }
  std::string packageOf(UObject* o);
  std::filesystem::path decalCacheFile(const std::string& chr, const std::string& color, const std::string& tex) {
    return g_dir / "cache" / chr / ("decal_" + color + "_" + tex + ".png");
  }
  std::filesystem::path decalSource(const std::string& chr, const std::string& color, const std::string& tex, bool worn, bool per_color) {
    std::vector<std::string> names;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(g_dir / "cache" / chr, ec)) names.push_back(narrow(e.path().filename().wstring()));
    const std::string n = bake::decalCache(names, color, tex, worn, per_color);
    return n.empty() ? std::filesystem::path() : g_dir / "cache" / chr / n;
  }
  std::string gameTexture(const std::string& path);
  bool decalRead(const Target& t, UObject* m) {  // If m draws a Decal texture, read its pixels once (cached on disk)
    auto known = g_decal_of.find(m);
    UObject* tex = known != g_decal_of.end() ? known->second.first : getTexture(m, STR("Decal"));
    if (!tex) return false;
    DecalPix& px = g_decal_pix[tex];
    if (!px.tried) {
      px.tried = true;
      std::error_code ec;
      const std::string tname = narrow(tex->GetName()), tpath = packageOf(tex);
      const auto plain = decalCacheFile(t.chr, t.color, tname);
      std::filesystem::path file = plain;
      if (tpath.find("/SL_baked/") != std::string::npos) {
        const std::string game = gameTexture(tpath);
        const std::filesystem::path pick = decalSource(t.chr, t.color, tname, true, game.empty() || bake::perColorPath(game));
        file = !pick.empty() ? pick : std::filesystem::path(plain).replace_extension(".ours.png");
      }
      std::filesystem::create_directories(file.parent_path(), ec);
      if (!std::filesystem::exists(file, ec) || !decodePng(file, px.img)) {
        px.img = Image{};
        const int w = sizeOf(tex, STR("Blueprint_GetSizeX")), h = sizeOf(tex, STR("Blueprint_GetSizeY"));
        if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || t.mids.empty() || !drawToFile(t.mids.front(), tex, w, h, file) || !decodePng(file, px.img))
          px.img = Image{};
      }
      for (size_t q = 0; q < static_cast<size_t>(px.img.w) * px.img.h; q++) {
        const uint32_t c = rgbAt(px.img, q);
        const float st = 1.0f - static_cast<float>((c >> 16 & 0xFF) + (c >> 8 & 0xFF) + (c & 0xFF)) / 765.0f;
        if (st > px.smax) { px.smax = st; px.darkest = c; }
      }
    }
    if (!px.img.w || px.smax <= 0.05f) return false;  // Unreadable or no lines, so nothing to color
    const auto key = std::make_pair(tex, partKey(t));
    g_decal_of.emplace(m, key);
    DecalTint& d = g_decals[key];
    d.tex = tex;
    if (std::find(d.mids.begin(), d.mids.end(), m) == d.mids.end()) d.mids.push_back(m);
    return true;
  }
  bool isDecal(UObject* m) { return g_decal_of.count(m) > 0; }
  void decalSet(UObject* m, const float c[4]) {
    auto it = g_decal_of.find(m);
    if (it == g_decal_of.end()) return;
    DecalTint& d = g_decals[it->second];
    d.edited = d.pending = true;
    d.asked = Clock::now();
    std::memcpy(d.want, c, sizeof(d.want));
  }
  void decalRestore(UObject* m) {
    auto it = g_decal_of.find(m);
    if (it == g_decal_of.end()) return;
    DecalTint& d = g_decals[it->second];
    d.edited = d.pending = false;
    for (UObject* x : d.mids) setTexture(x, STR("Decal"), d.tex);
    unrootOne(d.ours);  // The game's own is back on, so let ours go
    d.ours = nullptr;
  }
  Image resized(const Image& src, int w, int h) {
    if (src.w == w && src.h == h) return src;
    Image out;
    out.w = w;
    out.h = h;
    out.px.resize(static_cast<size_t>(w) * h * 4);
    if (!src.w || !src.h) return out;
    for (int y = 0; y < h; y++) {
      const float fy = (std::max)(0.0f, (y + 0.5f) * src.h / h - 0.5f);
      const int y0 = (std::min)(static_cast<int>(fy), src.h - 1), y1 = (std::min)(y0 + 1, src.h - 1);
      const float ty = fy - y0;
      for (int x = 0; x < w; x++) {
        const float fx = (std::max)(0.0f, (x + 0.5f) * src.w / w - 0.5f);
        const int x0 = (std::min)(static_cast<int>(fx), src.w - 1), x1 = (std::min)(x0 + 1, src.w - 1);
        const float tx = fx - x0;
        for (int c = 0; c < 4; c++) {
          auto at = [&](int xx, int yy) { return static_cast<float>(src.px[(static_cast<size_t>(yy) * src.w + xx) * 4 + c]); };
          const float v = (at(x0, y0) * (1 - tx) + at(x1, y0) * tx) * (1 - ty) + (at(x0, y1) * (1 - tx) + at(x1, y1) * tx) * ty;
          out.px[(static_cast<size_t>(y) * w + x) * 4 + c] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(v)), 0, 255));
        }
      }
    }
    return out;
  }
  Image decalTinted(const Image& src, float smax, const float T[3]) {
    Image out = src;
    bake::tintDecal(out.px, smax, T);
    return out;
  }
  // Each update puts a finished tint on its part's materials and starts the latest one asked for once the color
  // has stopped moving for a moment (a drag sends one every frame). One at a time per part.
  void decalTick(UObject* world) {
    for (auto& [key, d] : g_decals) {
      if (d.job.valid()) {
        if (d.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
        Pngs png = d.job.get();
        if (d.edited && !png.base.empty() && world)
          if (UObject* nt = importPng(world, png.base)) {
            root(nt);
            unrootOne(d.ours);
            d.ours = nt;
            for (UObject* m : d.mids) setTexture(m, STR("Decal"), nt);
          }
      }
      if (!d.pending || !d.edited || Clock::now() - d.asked < std::chrono::milliseconds(120)) continue;
      const DecalPix& px = g_decal_pix[d.tex];
      if (!px.img.w) { d.pending = false; continue; }
      d.pending = false;
      const float smax = px.smax, T[3] = {std::clamp(d.want[0], 0.0f, 1.0f), std::clamp(d.want[1], 0.0f, 1.0f), std::clamp(d.want[2], 0.0f, 1.0f)};
      d.job = std::async(std::launch::async, [src = px.img, smax, T]() { return Pngs{encodePng(decalTinted(src, smax, T)), {}}; });
    }
  }
  void decalOriginals(const std::set<UObject*>& on_stage) {  // the game's decals back on materials still on stage
    for (auto& [key, d] : g_decals)
      for (UObject* m : d.mids)
        if (on_stage.count(m) && d.ours && getTexture(m, STR("Decal")) == d.ours) setTexture(m, STR("Decal"), d.tex);
  }
  void decalForget() {  // The fight is gone, and its materials with it
    for (auto& [key, d] : g_decals) {
      unrootOne(d.ours);
      if (d.job.valid()) g_png_orphans.push_back(std::move(d.job));
    }
    g_decals.clear();
    g_decal_of.clear();
    g_decal_pix.clear();
  }
  // Puts a material color on, or the material's own back. It's either a vector parameter (OutlineColor,
  // Taste_color...) or a decal's lines.
  void vecSet(UObject* m, const std::string& param, const float c[4]) { if (isDecal(m) && !isPicture(param)) decalSet(m, c); else setVector(m, wide(param).c_str(), c); }
  struct VecGroup {
    std::string label;
    std::vector<UObject*> mids;
    float cur[4] = {};
    bool edited = false;
    std::string param = "OutlineColor";  // The first member's
    std::vector<std::string> params;     // The parameter for each material in mids (one material can carry Rim_Col and Rim_Color)
    const std::string& paramOf(size_t i) const { return i < params.size() ? params[i] : param; }
    const matpics::Row* pic_row = nullptr;
    int pic_slot = 0;
    std::string pic_tip, pic_mic;
  };
  std::vector<VecGroup> g_vecs;
  // Per fight, each material's own colors (per parameter), taken the first time it's seen since later it may wear
  // ours. Also the target it belongs to. A material on two parts' meshes is edited from the first only.
  std::map<std::pair<UObject*, std::string>, std::array<float, 4>> g_vec_orig;
  std::map<UObject*, std::string> g_vec_owner;
  std::map<std::string, std::pair<std::vector<UObject*>, std::vector<VecGroup>>> g_menu_rows;  // The menu's material color rows, per part
  bool g_vec_unsaved = false;
  Clock::time_point g_vec_changed;
  void vecRestore(UObject* m, const std::string& param) {  // Puts its own back. If none is known, it's left as it is.
    if (isDecal(m) && !isPicture(param)) { decalRestore(m); return; }
    auto o = g_vec_orig.find({m, param});
    if (o != g_vec_orig.end()) setVector(m, wide(param).c_str(), o->second.data());
  }
  void restoreVecs(const std::string& key) {  // every material of this target back to its own colors
    {  // Only while its materials are still there. Once the fight that had them is over, they may be gone.
      auto t = std::find_if(g_targets.begin(), g_targets.end(), [&](const Target& o) { return partKey(o) == key; });
      if (t == g_targets.end() || t->items.size() < t->mids.size()) return;
      for (size_t i = 0; i < t->mids.size(); i++) {
        const uint8_t* it = t->items[i];
        if (!it || *reinterpret_cast<UObject* const*>(it) != t->mids[i] || (*reinterpret_cast<const int32_t*>(it + 8) & ((1 << 28) | (1 << 29)))) return;
      }
    }
    for (const auto& [mp, orig] : g_vec_orig) {
      auto ow = g_vec_owner.find(mp.first);
      if (ow != g_vec_owner.end() && ow->second == key) vecRestore(mp.first, mp.second);
    }
    for (const auto& [m, owner] : g_vec_owner)  // Decals get their own texture back
      if (owner == key && isDecal(m)) decalRestore(m);
  }
  const float* vecOrig(UObject* m, const std::string& param) { auto o = g_vec_orig.find({m, param}); return o == g_vec_orig.end() ? nullptr : o->second.data(); }
  std::string g_vecs_for;  // The target they belong to ("" means find them again)
  std::map<std::string, std::map<std::string, std::array<float, 4>>> g_vec_saved;  // The edited ones, by target, then by label
  struct VecMeta { std::set<std::string> params, mats; };
  std::map<std::string, std::map<std::string, VecMeta>> g_vec_meta;
  std::map<std::string, std::map<std::string, VecMeta>> g_vec_rowmeta;
  void readVecMeta(const std::string& l, std::map<std::string, VecMeta>& to) {
    if (l.rfind("vecm ", 0) != 0) return;
    const size_t a = l.find('\t');
    const size_t b = a == std::string::npos ? a : l.find('\t', a + 1);
    if (b == std::string::npos) return;
    VecMeta m;
    auto split = [](const std::string& s, std::set<std::string>& out) {
      for (size_t p = 0; p <= s.size();) {
        const size_t c = s.find(',', p);
        const std::string w = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
        if (!w.empty()) out.insert(w);
        if (c == std::string::npos) break;
        p = c + 1;
      }
    };
    split(l.substr(a + 1, b - a - 1), m.params);
    split(l.substr(b + 1), m.mats);
    if (!m.params.empty() && !m.mats.empty()) to[l.substr(5, a - 5)] = std::move(m);
  }
  std::string vecLabel(UObject* m);
  // A vector parameter's value as the material asset sets it. A dynamic material's own overrides are skipped, since
  // they're ours.
  bool vecDefault(UObject* m, const std::string& name, float out[4]) {
    struct Arr { uint8_t* data; int32_t num, max; };
    if (isDynamic(m)) m = parentOf(m);
    if (isNumber(name)) {
      for (int depth = 0; m && depth < 5; depth++, m = parentOf(m))
        if (auto* a = m->GetValuePtrByPropertyNameInChain<Arr>(STR("ScalarParameterValues")))
          for (int i = 0; i < a->num && i < 128; i++)
            if (_stricmp(narrow(reinterpret_cast<const FName*>(a->data + i * 36)->ToString()).c_str(), name.c_str() + 1) == 0) {
              out[0] = *reinterpret_cast<const float*>(a->data + i * 36 + 16);
              out[1] = 0.0f; out[2] = 0.0f; out[3] = 1.0f;
              return std::isfinite(out[0]);
            }
      return false;
    }
    for (int depth = 0; m && depth < 5; depth++, m = parentOf(m))
      if (auto* a = m->GetValuePtrByPropertyNameInChain<Arr>(STR("VectorParameterValues")))
        for (int i = 0; i < a->num && i < 64; i++)  // FVectorParameterValue is info (16 bytes), FLinearColor at +16, then guid
          if (_stricmp(narrow(reinterpret_cast<const FName*>(a->data + i * 48)->ToString()).c_str(), name.c_str()) == 0) {
            std::memcpy(out, a->data + i * 48 + 16, sizeof(float) * 4);
            return true;
          }
    return false;
  }
  std::map<std::string, std::vector<std::string>> g_matcolors;
  const std::vector<std::string>* tableColors(UObject* m) {
    static bool read = false;
    if (!read) {
      read = true;
      std::ifstream f(g_dir / "atlas" / "matcolors.txt");
      std::string line;
      while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t tab = line.find('\t');
        if (tab == std::string::npos || tab == 0 || tab + 1 >= line.size()) continue;
        std::string key = line.substr(0, tab);
        for (auto& ch : key) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        g_matcolors[key].push_back(line.substr(tab + 1));
      }
      COMBO_LOG("color editor: " + std::to_string(g_matcolors.size()) + " materials in the table of color values (atlas/matcolors.txt)");
    }
    if (g_matcolors.empty()) return nullptr;
    for (int depth = 0; m && depth < 6; depth++, m = parentOf(m)) {
      const std::string full = narrow(m->GetFullName());
      const size_t at = full.find("/Chara/"), mat = full.find("/Material/"), dot = full.rfind('.');
      if (at == std::string::npos || mat == std::string::npos || dot == std::string::npos || mat <= at + 7 || dot < mat) continue;
      std::string key = full.substr(at + 7, mat - at - 7) + "/" + full.substr(dot + 1);
      for (auto& ch : key) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      auto it = g_matcolors.find(key);
      if (it != g_matcolors.end()) return &it->second;
    }
    return nullptr;
  }
  bool tableHas(UObject* m, const std::string& name) {
    const std::vector<std::string>* l = tableColors(m);
    return l && std::any_of(l->begin(), l->end(), [&](const std::string& p) { return _stricmp(p.c_str(), name.c_str()) == 0; });
  }
  bool hasColor(UObject* m, const std::string& name) { return hasVector(m, name) || tableHas(m, name); }
  std::map<std::pair<UObject*, std::string>, std::array<float, 4>> g_vec_base;
  bool colorDefault(UObject* m, const std::string& name, float out[4]) {
    if (vecDefault(m, name, out)) return true;
    if (!isDynamic(m) || !parentOf(m) || !tableHas(m, name)) return false;
    auto it = g_vec_base.find({parentOf(m), name});
    if (it == g_vec_base.end()) {
      std::array<float, 4> v{};
      getVector(m, wide(name).c_str(), v.data());
      it = g_vec_base.emplace(std::make_pair(parentOf(m), name), v).first;
    }
    std::memcpy(out, it->second.data(), sizeof(float) * 4);
    return true;
  }
  float vecScale(const VecGroup& g) {
    if (isNumber(g.param) || isPicture(g.param)) return 1.0f;
    const float* og = g.mids.empty() ? nullptr : vecOrig(g.mids.front(), g.param);
    const float om = og ? (std::max)({og[0], og[1], og[2]}) : 1.0f;
    return om > 1.0f && std::isfinite(om) ? om : 1.0f;
  }
  std::string prettyParam(const std::string& n) {
    std::string out;
    for (size_t i = isNumber(n) ? 1 : 0; i < n.size(); i++) {
      const char c = n[i];
      if (c == '_') { out += ' '; continue; }
      if (!out.empty() && std::isupper(static_cast<unsigned char>(c)) && std::islower(static_cast<unsigned char>(n[i - 1]))) out += ' ';
      out += out.empty() ? c : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
  }
  std::vector<std::pair<std::string, std::string>> colorParams(UObject* m) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& [param, says] : kVecParams) out.push_back({param, says});
    if (const std::vector<std::string>* l = tableColors(m))
      for (const std::string& n : *l)
        if (std::none_of(out.begin(), out.end(), [&](const auto& pr) { return _stricmp(pr.first.c_str(), n.c_str()) == 0; })) out.push_back({n, prettyParam(n)});
    return out;
  }
  std::map<std::string, std::vector<matpics::Row>> g_matpics;
  const std::vector<matpics::Row>* picTable(const std::string& key) {
    static bool read = false;
    if (!read) {
      read = true;
      std::ifstream f(g_dir / "atlas" / "matpictures.txt");
      std::string line;
      size_t rows = 0;
      while (std::getline(f, line)) {
        matpics::Row r;
        if (!matpics::parseLine(line, r)) continue;
        g_matpics[matpics::lower(r.path_key)].push_back(std::move(r));
        rows++;
      }
      COMBO_LOG("color editor: " + std::to_string(rows) + " pictures on " + std::to_string(g_matpics.size()) + " materials in the table of pictures (atlas/matpictures.txt)");
    }
    auto it = g_matpics.find(key);
    return it == g_matpics.end() ? nullptr : &it->second;
  }
  const matpics::Row* picRowOf(const std::string& mic_pkg, const std::string& param) {
    const std::vector<matpics::Row>* l = picTable(matpics::keyOfPackage(mic_pkg));
    if (l)
      for (const matpics::Row& r : *l)
        if (_stricmp(r.param.c_str(), param.c_str()) == 0) return &r;
    return nullptr;
  }
  const std::vector<matpics::Row>* tablePictures(UObject* m, std::string* mic_pkg = nullptr) {
    picTable({});
    if (g_matpics.empty() || !m) return nullptr;
    for (int depth = 0; m && depth < 6; depth++, m = parentOf(m)) {
      const std::string full = narrow(m->GetFullName());
      const size_t sp = full.find(' '), dot = full.rfind('.');
      if (sp == std::string::npos || dot == std::string::npos || dot < sp) continue;
      const std::string pkg = full.substr(sp + 1, dot - sp - 1);
      const std::string key = matpics::keyOfPackage(pkg);
      if (key.empty()) continue;
      if (const std::vector<matpics::Row>* l = picTable(key)) {
        if (mic_pkg) *mic_pkg = pkg;
        return l;
      }
    }
    return nullptr;
  }
  bool anyColor(UObject* m) {
    if (std::any_of(std::begin(kVecParams), std::end(kVecParams), [&](const auto& pr) { return hasColor(m, pr.first); })) return true;
    const std::vector<std::string>* l = tableColors(m);
    if (l && !l->empty()) return true;
    const std::vector<matpics::Row>* p = tablePictures(m);
    return p && !p->empty();
  }
  std::filesystem::path pngFile(const std::string& mic_pkg, const std::string& hash) {
    const std::string chr = matpics::chrOfPackage(mic_pkg);
    if (chr.empty() || hash.empty()) return {};
    return mod_projects::colors(g_dir) / chr / "pictures" / (hash + ".png");
  }
  UObject* makeDynamic(UObject* world, UObject* parent);
  UObject* chainTexture(UObject* m, const char* param);
  std::string texPath(UObject* tex) { return tex ? packageOf(tex) + "." + narrow(tex->GetName()) : std::string(); }
  bool texSrgb(UObject* tex) {
    if (!tex) return false;
    FBoolProperty* p = CastField<FBoolProperty>(tex->GetPropertyByNameInChain(STR("SRGB")));
    return p && p->GetPropertyValueInContainer(tex);
  }
  std::map<std::string, std::string> g_pic_masters;
  struct PicMasterTry { ULONGLONG at = 0; std::string said; };
  std::map<std::string, PicMasterTry> g_pic_master_tried;
  bool picMaster(UObject* ctx, const std::string& master, const std::string& param, bool editor) {
    const std::string k = matpics::masterKey(master, param);
    if (g_pic_masters.count(k)) return true;
    const ULONGLONG now = GetTickCount64();
    if (auto t = g_pic_master_tried.find(k); t != g_pic_master_tried.end() && (!editor || now - t->second.at < 5000)) return false;
    g_pic_master_tried[k].at = now;
    UObject* obj = loadAsset(wide(master));
    UObject* tex = nullptr;
    if (obj) {
      const std::string cls = obj->GetClassPrivate() ? narrow(obj->GetClassPrivate()->GetName()) : std::string();
      if (cls.find("MaterialInstance") != std::string::npos) tex = chainTexture(obj, param.c_str());
      if (!tex)
        if (UObject* mid = makeDynamic(ctx ? ctx : obj, obj)) tex = getTexture(mid, wide(param).c_str());
    }
    const std::string path = texPath(tex);
    if (path.empty()) {
      const std::string why = obj ? "gave no picture" : "couldn't be loaded";
      if (g_pic_master_tried[k].said != why) {
        g_pic_master_tried[k].said = why;
        COMBO_LOG("color editor: picture " + param + ": " + master + " " + why + (editor ? " (read again at most every 5 seconds while the editor lists it)" : ""));
      }
      return false;
    }
    g_pic_masters[k] = path;
    g_pic_master_tried.erase(k);
    COMBO_LOG("color editor: picture " + param + ": " + master + " draws " + path);
    return true;
  }
  void picMasters(UObject* ctx, const matpics::Row& r, bool editor) {
    for (const matpics::Entry& e : r.by_color)
      if (const std::string m = matpics::masterOf(e.value); !m.empty()) picMaster(ctx, m, r.param, editor);
  }
  struct PicLive {
    std::string full, mic_pkg, applied_path, before_path;
    const matpics::Row* row = nullptr;
    int slot = 0;
    bool srgb = false, set = false, changed = false;
    float now[4] = {};
    UObject* applied = nullptr;
  };
  std::map<std::pair<UObject*, std::string>, PicLive> g_pic_live;
  struct PicPng { UObject* tex = nullptr; uint64_t used = 0; };
  std::map<std::string, PicPng> g_pic_png;
  std::set<std::string> g_pic_png_failed;
  uint64_t g_pic_png_tick = 0;
  constexpr size_t kPicPngKept = 4;
  void picPngPrune() {
    std::set<UObject*> shown;
    for (const auto& [k, s] : g_pic_live)
      if (s.applied && s.applied_path.rfind("png:", 0) == 0) shown.insert(s.applied);
    std::vector<std::pair<uint64_t, std::string>> spare;
    for (const auto& [k, p] : g_pic_png)
      if (!shown.count(p.tex)) spare.push_back({p.used, k});
    std::sort(spare.begin(), spare.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t i = kPicPngKept; i < spare.size(); i++) {
      unrootOne(g_pic_png[spare[i].second].tex);
      g_pic_png.erase(spare[i].second);
    }
  }
  UObject* picPngTex(UObject* ctx, const std::string& mic_pkg, const std::string& hash, bool srgb, bool editor) {
    const std::string k = hash + (srgb ? "|s" : "|l");
    if (auto it = g_pic_png.find(k); it != g_pic_png.end()) { it->second.used = ++g_pic_png_tick; return it->second.tex; }
    if (g_pic_png_failed.count(k) && !editor) return nullptr;
    Image img;
    const std::filesystem::path file = pngFile(mic_pkg, hash);
    std::error_code ec;
    UObject* tex = nullptr;
    if (!file.empty() && std::filesystem::exists(file, ec) && decodePng(file, img) && img.w) {
      std::vector<uint8_t> png = encodePng(img, !srgb);
      tex = importPng(ctx, png);
    }
    if (!tex) {
      if (g_pic_png_failed.insert(k).second) COMBO_LOG("color editor: picture " + hash + ".png couldn't be read from " + narrow(file.parent_path().wstring()));
      return nullptr;
    }
    g_pic_png_failed.erase(k);
    root(tex);
    g_pic_png[k] = PicPng{tex, ++g_pic_png_tick};
    return tex;
  }
  PicLive* picLiveOf(UObject* m, const matpics::Row& r, const std::string& mic_pkg) {
    const auto key = std::make_pair(m, r.param);
    const std::string full = narrow(m->GetFullName()) + "|" + mic_pkg;
    if (auto it = g_pic_live.find(key); it != g_pic_live.end()) {
      if (it->second.full == full) return &it->second;
      g_pic_live.erase(it);
    }
    PicLive s;
    s.full = full;
    s.mic_pkg = mic_pkg;
    s.row = &r;
    s.slot = matpics::colorNum(matpics::folderOfPackage(mic_pkg));
    s.srgb = texSrgb(getTexture(m, wide(r.param).c_str()));
    return &g_pic_live.emplace(key, std::move(s)).first->second;
  }
  void picSet(UObject* m, const std::string& param, const float v[4]) {
    auto it = g_pic_live.find({m, param});
    if (it == g_pic_live.end() || !it->second.row) return;
    PicLive& s = it->second;
    const matpics::Pick p = matpics::resolve(*s.row, g_pic_masters, s.slot, v);
    const matpics::Act a = matpics::act(p, s.changed);
    const std::wstring wp = wide(param);
    auto keep = [&]() { std::memcpy(s.now, v, sizeof s.now); s.set = true; };
    if (a == matpics::Act::Nothing) {
      if (p.kind == matpics::Pick::Own) keep();
      return;
    }
    UObject* tex = nullptr;
    if (a == matpics::Act::Restore) {
      if (!s.before_path.empty()) tex = loadAsset(wide(s.before_path));
      if (!tex && !p.path.empty()) tex = loadAsset(wide(p.path));
      if (!tex) return;
      if (getTexture(m, wp.c_str()) != tex) setTexture(m, wp.c_str(), tex);
      s.changed = false;
      s.applied = nullptr;
      s.applied_path.clear();
      keep();
      picPngPrune();
      return;
    }
    std::string key;
    if (p.kind == matpics::Pick::Png) {
      key = "png:" + p.hash;
      tex = picPngTex(m, s.mic_pkg, p.hash, s.srgb, g_open);
    } else {
      key = p.path;
      if (s.applied && s.applied_path == key && getTexture(m, wp.c_str()) == s.applied) { keep(); return; }
      tex = loadAsset(wide(p.path));
    }
    if (!tex) return;
    UObject* cur = getTexture(m, wp.c_str());
    if (!s.changed) {
      s.before_path = texPath(cur);
      s.changed = true;
    }
    if (cur != tex) setTexture(m, wp.c_str(), tex);
    s.applied = tex;
    s.applied_path = key;
    keep();
    picPngPrune();
  }
  void picGet(UObject* m, const std::string& param, float out[4]) {
    auto it = g_pic_live.find({m, param});
    if (it != g_pic_live.end() && it->second.set) { std::memcpy(out, it->second.now, sizeof it->second.now); return; }
    out[0] = it == g_pic_live.end() ? -1.0f : static_cast<float>(it->second.slot);
    out[1] = 0.0f; out[2] = 0.0f; out[3] = 0.0f;
  }
  void picForget() {
    g_pic_live.clear();
    for (auto& [k, p] : g_pic_png) unrootOne(p.tex);
    g_pic_png.clear();
    g_pic_png_failed.clear();
  }
  struct PicDone { bool ok = false; std::string why, name; float v[4] = {}; int w = 0, h = 0; };
  std::mutex g_pic_files_m;
  struct PicFor { std::string part, label; int region = -1; };
  std::future<PicDone> g_pic_job;
  PicFor g_pic_for;
  PicDone pictureFromPng(const std::string& mic, const std::wstring& src) {
    PicDone d;
    d.name = narrow(std::filesystem::path(src).filename().wstring());
    Image img;
    if (!decodePng(src, img) || !img.w) { d.why = d.name + ": couldn't read it as a picture."; return d; }
    d.w = img.w;
    d.h = img.h;
    const std::vector<uint8_t> bytes = encodePng(img, false, true);
    const std::string hash = bake::sha1hex(bytes).substr(0, 18);
    const std::filesystem::path file = pngFile(mic, hash);
    if (file.empty() || !matpics::hashToValue(hash, d.v)) { d.why = "The picture couldn't be kept in the saves folder."; return d; }
    std::error_code ec;
    std::lock_guard<std::mutex> pic_lock(g_pic_files_m);
    if (!std::filesystem::exists(file, ec)) {
      std::filesystem::create_directories(file.parent_path(), ec);
      std::filesystem::path tmp = file;
      tmp += ".new";
      bool wrote = false;
      {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        wrote = f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())).good();
      }
      if (wrote) std::filesystem::rename(tmp, file, ec);
      if (!wrote || ec) { std::filesystem::remove(tmp, ec); d.why = "The picture couldn't be kept in the saves folder."; return d; }
    } else {
      std::filesystem::last_write_time(file, std::filesystem::file_time_type::clock::now(), ec);
    }
    d.ok = true;
    return d;
  }
  std::string picChoice(const VecGroup& g, const float v[4]) {
    if (!g.pic_row) return "?";
    const matpics::Pick p = matpics::resolve(*g.pic_row, g_pic_masters, g.pic_slot, v);
    switch (p.kind) {
      case matpics::Pick::Own: return "the game's own, color " + std::to_string(p.color) + "'s " + p.path;
      case matpics::Pick::Texture: return "color " + std::to_string(p.color) + "'s " + p.path;
      case matpics::Pick::Png: return "the PNG " + narrow(pngFile(g.pic_mic, p.hash).wstring());
      default: return "nothing (" + p.why + ")";
    }
  }
  std::string matShort(UObject* m) {  // "MI_EDY_BASE" -> "edy base"
    std::string n = parentOf(m) ? narrow(parentOf(m)->GetName()) : narrow(m->GetName());
    if (n.rfind("MI_", 0) == 0) n = n.substr(3);
    for (auto& c : n) c = c == '_' ? ' ' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return n;
  }
  std::set<UObject*> g_vec_outside;
  bool onPartMesh(UObject* m, const std::vector<const Target*>& all) {
    for (const Target* o : all)
      for (UObject* pc : o->comps)
        for (int i = 0, n = (std::min)(numMaterials(pc), 64); i < n; i++)
          if (material(pc, i) == m) return true;
    return false;
  }
  std::string matToken(UObject* m) {
    std::string n = parentOf(m) ? narrow(parentOf(m)->GetName()) : narrow(m->GetName());
    if (n.rfind("MI_", 0) != 0) return std::string();
    n = n.substr(3);
    const size_t cut = n.find('_');
    if (cut != std::string::npos) n = n.substr(0, cut);
    for (auto& ch : n) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return n;
  }
  const Target* outsideOwner(UObject* c, UObject* pawn, const std::vector<const Target*>& all, std::string* how = nullptr) {
    for (const Target* o : all)
      if (o->pawn == pawn && std::find(o->comps.begin(), o->comps.end(), c) != o->comps.end()) return nullptr;
    const int n = (std::min)(numMaterials(c), 64);
    for (int i = 0; i < n; i++)
      for (const Target* o : all)
        if (o->pawn == pawn && std::find(o->mids.begin(), o->mids.end(), material(c, i)) != o->mids.end()) { if (how) *how = "it wears that part's material"; return o; }
    for (int i = 0; i < n; i++) {
      UObject* m = material(c, i);
      const std::string tok = m ? matToken(m) : std::string();
      if (tok.empty()) continue;
      for (const Target* o : all)
        if (o->pawn == pawn && o->kind == tok) { if (how) *how = "its material is named for that part"; return o; }
    }
    for (const Target* o : all)
      if (o->pawn == pawn && o->kind == "MAIN") { if (how) *how = "no part claims it, so it goes with the body"; return o; }
    return nullptr;
  }
  std::vector<VecGroup> vecRows(const std::vector<UObject*>& mats) {
    std::vector<VecGroup> rows;
    std::vector<std::string> keys, friendly, plains;
    // Two spellings of one setting. The masters read one, so a row sets both, keyed by the one the palette sets.
    const auto alias = [](const std::string& p) -> const char* {
      return p == "Rim_Col" ? "Rim_Color" : p == "ShadowRim_Col" ? "ShadowRim_Color" : nullptr;
    };
    for (UObject* m : mats)
      for (const auto& [param, says] : colorParams(m)) {
        const std::string pn = param;
        if (pn == "Rim_Color" || pn == "ShadowRim_Color") continue;  // Handled with its other spelling
        const char* also = alias(pn);
        float probe[4];  // What the material asset sets, never our own overrides, so the rows keep their shape after edits
        const bool own_set = vecDefault(m, pn, probe), other_set = also && vecDefault(m, also, probe);
        const bool in_files = own_set || other_set;
        const bool own = in_files ? own_set : colorDefault(m, pn, probe), other = in_files ? other_set : (also && colorDefault(m, also, probe));
        if (!own && !other) continue;
        std::string key, label, plain;
        bool fixed = false;
        if (pn == "OutlineColor") {
          label = vecLabel(m);
          key = "O|" + label;
        } else {
          float v[4] = {};
          colorDefault(m, own ? pn : std::string(also), v);
          char buf[96];
          if (isNumber(pn)) snprintf(buf, sizeof(buf), "#%s|%.7g", says.c_str(), v[0]);
          else snprintf(buf, sizeof(buf), "%s|%.3f %.3f %.3f %.3f", says.c_str(), v[0], v[1], v[2], v[3]);
          key = buf;
          label = says;
          if (g_vec_outside.count(m) || !in_files) {
            label = std::string(says) + " [" + matShort(m) + "]";
            key = "X|" + label + "|" + buf;
            fixed = true;
            if (!g_vec_outside.count(m)) plain = says;
          }
        }
        const std::string first = own ? pn : std::string(also), second = own ? (also ? std::string(also) : std::string()) : pn;  // The one it sets comes first
        size_t at = static_cast<size_t>(std::find(keys.begin(), keys.end(), key) - keys.begin());  // An index, because the push below can move the vector
        if (at == keys.size()) {
          keys.push_back(key);
          friendly.push_back(pn == "OutlineColor" || fixed ? std::string() : (isNumber(pn) ? "#" : "") + label);
          plains.push_back(plain.empty() || !isNumber(pn) ? plain : "#" + plain);
          rows.push_back(VecGroup{label});
          rows.back().param = first;
        }
        VecGroup& g = rows[at];
        g.mids.push_back(m);
        g.params.push_back(first);
        if (!second.empty()) { g.mids.push_back(m); g.params.push_back(second); }  // Set both spellings, whichever the master reads
      }
    for (size_t i = 0; i < rows.size(); i++) {
      if (plains[i].empty()) continue;
      if (std::count(friendly.begin(), friendly.end(), plains[i]) > 0 || std::count(plains.begin(), plains.end(), plains[i]) > 1) continue;
      const std::string bare = isNumber(plains[i]) ? plains[i].substr(1) : plains[i];
      if (std::any_of(rows.begin(), rows.end(), [&](const VecGroup& r) { return r.label == bare && isNumber(r.param) == isNumber(rows[i].param); })) continue;
      rows[i].label = bare;
    }
    for (size_t i = 0; i < rows.size(); i++) {  // A name shared by rows with other values says which material's it is
      if (friendly[i].empty()) continue;
      const bool shared = std::count(friendly.begin(), friendly.end(), friendly[i]) > 1;
      if (!shared) continue;
      std::string least;
      for (UObject* m : rows[i].mids) { const std::string n = matShort(m); if (least.empty() || n < least) least = n; }
      rows[i].label = (isNumber(friendly[i]) ? friendly[i].substr(1) : friendly[i]) + " (" + least + ")";
    }
    for (size_t i = 0; i < rows.size(); i++)  // Still the same, so add the parameter too
      for (size_t j = i + 1; j < rows.size(); j++)
        if (rows[j].label == rows[i].label && !friendly[j].empty() && isNumber(rows[i].param) == isNumber(rows[j].param))
          rows[j].label += " " + (isNumber(rows[j].param) ? rows[j].param.substr(1) : rows[j].param);
    for (size_t j = 0; j < rows.size(); j++) {
      if (!isNumber(rows[j].param)) continue;
      while (std::any_of(rows.begin(), rows.end(), [&](const VecGroup& r) { return &r != &rows[j] && r.label == rows[j].label; })) rows[j].label += " (number)";
    }
    return rows;
  }
  std::vector<VecGroup> picRows(const std::vector<UObject*>& mats) {
    std::vector<VecGroup> rows;
    std::vector<std::string> sigs;
    for (UObject* m : mats) {
      std::string mic_pkg;
      const std::vector<matpics::Row>* t = tablePictures(m, &mic_pkg);
      if (!t || !matpics::colorNum(matpics::folderOfPackage(mic_pkg))) continue;
      for (const matpics::Row& e : *t) {
        PicLive* s = picLiveOf(m, e, mic_pkg);
        picMasters(m, e, g_open);
        std::string sig = matpics::lower(e.param) + "|" + std::to_string(s->slot);
        for (const matpics::Option& o : matpics::options(e, g_pic_masters)) {
          sig += "|" + o.path + "=";
          for (int c : o.members) sig += std::to_string(c) + ",";
        }
        size_t at = static_cast<size_t>(std::find(sigs.begin(), sigs.end(), sig) - sigs.begin());
        if (at == sigs.size()) {
          sigs.push_back(sig);
          rows.push_back(VecGroup{prettyParam(e.param)});
          rows.back().param = "$" + e.param;
          rows.back().pic_row = &e;
          rows.back().pic_slot = s->slot;
          rows.back().pic_mic = mic_pkg;
        }
        rows[at].mids.push_back(m);
        rows[at].params.push_back("$" + e.param);
      }
    }
    for (VecGroup& g : rows) {
      std::set<std::string> names;
      for (UObject* m : g.mids) names.insert(parentOf(m) ? narrow(parentOf(m)->GetName()) : narrow(m->GetName()));
      std::string list;
      for (const std::string& n : names) list += (list.empty() ? "" : ", ") + n;
      g.pic_tip = "Material " + list + ", parameter " + g.param.substr(1);
    }
    for (size_t i = 0; i < rows.size(); i++) {
      if (std::count_if(rows.begin(), rows.end(), [&](const VecGroup& r) { return r.label == rows[i].label; }) < 2) continue;
      const std::string base = rows[i].label;
      for (VecGroup& r : rows) {
        if (r.label != base) continue;
        std::string least;
        for (UObject* m : r.mids) { const std::string n = matShort(m); if (least.empty() || n < least) least = n; }
        r.label = base + " (" + least + ")";
      }
    }
    return rows;
  }
  std::vector<VecGroup> partRows(const std::vector<UObject*>& mats) {
    std::vector<VecGroup> rows = vecRows(mats);
    for (VecGroup& p : picRows(mats)) {
      const std::string base = p.label;
      for (int k = 2; std::any_of(rows.begin(), rows.end(), [&](const VecGroup& r) { return r.label == p.label; }); k++)
        p.label = base + (k == 2 ? " (picture)" : " (picture " + std::to_string(k) + ")");
      rows.push_back(std::move(p));
    }
    return rows;
  }
  std::string vecLabel(UObject* m) {
    std::string n = parentOf(m) ? narrow(parentOf(m)->GetName()) : narrow(m->GetName()), u = n;
    for (auto& c : u) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (g_vec_outside.count(m)) {
      std::string who = n;
      if (who.rfind("MI_", 0) == 0) who = who.substr(3);
      const size_t cut = u.find("_OUTLINE");
      if (cut != std::string::npos && cut >= 3 && cut - 3 <= who.size()) who = who.substr(0, cut - 3);
      return u.find("OUTLINE") != std::string::npos ? "Outline [" + who + "]" : n;
    }
    if (u.find("FLARE") != std::string::npos) return "Flare";
    if (u.find("GLOWOUTLINE") != std::string::npos) return "Glow outline";
    if (u.find("GLOW") != std::string::npos) return "Glow";
    if (u.find("OUTLINE") != std::string::npos) return "Outline";
    return n;
  }
  std::string meshNameOf(UObject* c);
  struct Twin {
    UObject* obj = nullptr;
    const uint8_t* item = nullptr;
    UObject* cls = nullptr;
    UObject* parent = nullptr;
    bool alive() const {
      if (!item || *reinterpret_cast<UObject* const*>(item) != obj || (*reinterpret_cast<const int32_t*>(item + 8) & ((1 << 28) | (1 << 29)))) return false;
      return obj->GetClassPrivate() == cls && parentOf(obj) == parent;
    }
  };
  std::vector<Twin> g_twins;
  std::vector<Twin> g_twin_pool;
  Clock::time_point g_twin_pool_at;
  const std::vector<Twin>* g_twin_only = nullptr;
  void twinKeep(const Twin& tw) {
    if (std::none_of(g_twins.begin(), g_twins.end(), [&](const Twin& x) { return x.obj == tw.obj; })) g_twins.push_back(tw);
  }
  std::vector<Twin> poolTwins(const Target& t, const std::vector<UObject*>& mats, bool mirror) {
    std::vector<Twin> out;
    if (mats.empty() || mirror || !t.src.empty() || !equipOf(t.kind).empty()) return out;
    std::map<UObject*, int> parents;
    std::set<UObject*> skip(mats.begin(), mats.end());
    for (UObject* m : mats) {
      UObject* p = parentOf(m);
      if (!p) continue;
      std::string c2, s2;
      if (!slotOfPath(narrow(p->GetFullName()), c2, s2) || c2 != t.chr || s2 != t.color) continue;
      int& outside = parents.emplace(p, 1).first->second;
      if (!g_vec_outside.count(m)) outside = 0;
    }
    if (parents.empty()) return out;
    for (UObject* c : fighterParts())
      if (c) for (int i = 0, n = (std::min)(numMaterials(c), 64); i < n; i++) skip.insert(material(c, i));
    if (!g_twin_only && (g_twin_pool_at == Clock::time_point{} || Clock::now() - g_twin_pool_at > std::chrono::seconds(1))) {
      std::vector<UObject*> pool;
      allOf(STR("REDMaterialInstanceDynamic"), pool);
      g_twin_pool.clear();
      for (UObject* m : pool)
        if (m && m->GetObjectItem()) g_twin_pool.push_back({m, reinterpret_cast<const uint8_t*>(m->GetObjectItem()), m->GetClassPrivate(), parentOf(m)});
      g_twin_pool_at = Clock::now();
    }
    for (const Twin& tw : g_twin_only ? *g_twin_only : g_twin_pool) {
      auto par = parents.find(tw.parent);
      if (par == parents.end() || skip.count(tw.obj) || !tw.alive()) continue;
      if (tw.obj->GetOuterPrivate() != mats.front()->GetOuterPrivate()) continue;
      skip.insert(tw.obj);
      if (par->second) g_vec_outside.insert(tw.obj);
      out.push_back(tw);
    }
    return out;
  }
  bool mirrorOf(const Target& t) {
    return std::any_of(g_targets.begin(), g_targets.end(), [&](const Target& o) { return o.pawn != t.pawn && o.chr == t.chr && o.color == t.color; });
  }
  void buildVecs(const Target& t) {
    g_vecs.clear();
    g_vecs_for = partKey(t);
    std::vector<UObject*> seen, mats;  // mats holds the ones with color parameters, for the rows
    std::vector<UObject*> comps = t.comps;
    std::set<UObject*> allow, nopart;
    g_vec_outside.clear();
    {
      std::vector<const Target*> all;
      for (const Target& o : g_targets) if (o.pawn == t.pawn) all.push_back(&o);
      for (UObject* c : fighterParts()) {
        if (!c || c->GetOuterPrivate() != t.pawn) continue;
        const int n = (std::min)(numMaterials(c), 64);
        std::string how;
        const Target* owner = outsideOwner(c, t.pawn, all, &how);
        if (!owner || owner->kind != t.kind || owner->pawn != t.pawn) continue;
        comps.push_back(c);
        for (int i = 0; i < n; i++) {
          UObject* m = material(c, i);
          if (!m) continue;
          const std::string name = parentOf(m) ? narrow(parentOf(m)->GetName()) : narrow(m->GetName());
          std::string line;
          if (!isDynamic(m)) {
            if (anyColor(m))
              line = name + " (slot " + std::to_string(i) + ") has colors but is not a live copy, so it can't be edited here";
          } else if (std::find(t.mids.begin(), t.mids.end(), m) != t.mids.end()) {
            allow.insert(m);
            line = name + " (slot " + std::to_string(i) + ") is this part's material: its material colors are listed";
          } else if (std::any_of(g_targets.begin(), g_targets.end(), [&](const Target& o) { return std::find(o.mids.begin(), o.mids.end(), m) != o.mids.end(); })) {
            continue;
          } else {
            const bool outline = hasVector(m, "OutlineColor");
            const bool decal = !outline && (isDecal(m) || getTexture(m, STR("Decal")));
            const bool colors = anyColor(m);
            if (decal)
              if (auto known = g_decal_of.find(m); known != g_decal_of.end() && known->second.second != partKey(t)) {
                line = name + " (slot " + std::to_string(i) + ") is the same decal material as " + known->second.second + ": its color is that part's \"" + kDecalLabel + "\" row";
                static std::set<std::string> said1;
                const std::string l1 = partKey(t) + ": " + narrow(c->GetName()) + ": " + line;
                if (said1.insert(l1).second) COMBO_LOG("color editor: " + l1);
                continue;
              }
            if (!outline && !decal && !colors) continue;
            if (onPartMesh(m, all)) continue;
            allow.insert(m);
            nopart.insert(m);
            line = name + " (slot " + std::to_string(i) + ") belongs to no part: its " + (decal ? "decal lines are" : "material colors are") + " listed here";
          }
          if (line.empty()) continue;
          static std::set<std::string> said;
          const std::string l = partKey(t) + ": mesh " + meshNameOf(c) + " (" + how + "): " + line;
          if (said.insert(l).second) COMBO_LOG("color editor: " + l);
        }
      }
    }
    for (UObject* comp : comps)
      for (int i = 0, n = numMaterials(comp); i < n; i++) {
        UObject* m = material(comp, i);
        if (!isDynamic(m) || std::find(seen.begin(), seen.end(), m) != seen.end()) continue;
        seen.push_back(m);
        const bool outside_mesh = std::find(t.comps.begin(), t.comps.end(), comp) == t.comps.end();
        if (outside_mesh && !allow.count(m)) continue;
        if (g_extra_read.count(t.chr + "/" + t.kind) && std::find(t.mids.begin(), t.mids.end(), m) == t.mids.end())
          continue;  // A part of its own, like Sol's DI wing, shares another part's meshes. Only its own material's colors count.
        if (!hasVector(m, "OutlineColor") && (isDecal(m) || getTexture(m, STR("Decal")))) {  // a decal's lines
          const auto owner = g_vec_owner.emplace(m, partKey(t)).first;
          if (owner->second != partKey(t) || !decalRead(t, m)) {
            if (nopart.count(m)) {
              static std::set<std::string> said;
              const std::string line = partKey(t) + ": the decal on a mesh of no part (" + (parentOf(m) ? narrow(parentOf(m)->GetName()) : narrow(m->GetName())) + ") got no row: " +
                                       (owner->second != partKey(t) ? "it belongs to " + owner->second : std::string("its lines couldn't be read or it has none"));
              if (said.insert(line).second) COMBO_LOG("color editor: " + line);
            }
            if (owner->second == partKey(t) && !isDecal(m)) g_vec_owner.erase(owner);
            continue;
          }
          const DecalTint& d = g_decals[g_decal_of[m]];
          const DecalPix& px = g_decal_pix[d.tex];
          const float dk[4] = {(px.darkest >> 16 & 0xFF) / 255.0f, (px.darkest >> 8 & 0xFF) / 255.0f, (px.darkest & 0xFF) / 255.0f, 1.0f};
          if (!g_vec_orig.count({m, "Decal"})) std::memcpy(g_vec_orig[{m, "Decal"}].data(), dk, sizeof(dk));  // Its own is the strongest line's color
          auto g = std::find_if(g_vecs.begin(), g_vecs.end(), [&](const VecGroup& x) { return x.label == kDecalLabel; });
          if (g == g_vecs.end()) {
            g_vecs.push_back(VecGroup{kDecalLabel});
            g = g_vecs.end() - 1;
            g->param = "Decal";
            std::memcpy(g->cur, d.edited ? d.want : dk, sizeof(float) * 3);
            g->cur[3] = 1.0f;
          }
          g->mids.push_back(m);
          g->params.push_back("Decal");
          continue;
        }
        if (std::any_of(g_targets.begin(), g_targets.end(), [&](const Target& o) {  // Another part's own color material on these meshes is listed with that part
              return o.pawn == t.pawn && o.kind != t.kind && std::find(o.mids.begin(), o.mids.end(), m) != o.mids.end();
            }))
          continue;
        if (!anyColor(m)) continue;
        const auto owner = g_vec_owner.emplace(m, partKey(t)).first;
        if (owner->second != partKey(t)) continue;  // another part's
        if (outside_mesh) g_vec_outside.insert(m);
        mats.push_back(m);
      }
    {
      int twins = 0;
      for (const Twin& tw : poolTwins(t, mats, mirrorOf(t))) {
        const auto owner = g_vec_owner.emplace(tw.obj, partKey(t)).first;
        if (owner->second != partKey(t)) continue;
        twinKeep(tw);
        mats.push_back(tw.obj);
        twins++;
      }
      if (twins) COMBO_LOG("color editor: " + partKey(t) + " material colors also go to " + std::to_string(twins) + " copies of the same materials on no fighter mesh (a summon's own model)");
    }
    for (VecGroup& row : partRows(mats)) {
      for (size_t i = 0; i < row.mids.size(); i++) {
        const std::string& prm = row.params[i];
        if (!g_vec_orig.count({row.mids[i], prm})) getVector(row.mids[i], wide(prm).c_str(), g_vec_orig[{row.mids[i], prm}].data());
      }
      getVector(row.mids.front(), wide(row.params.front()).c_str(), row.cur);  // as it is now (ours, if edited)
      g_vecs.push_back(std::move(row));
    }
    auto& saved = g_vec_saved[partKey(t)];
    {
      auto& rowmeta = g_vec_rowmeta[partKey(t)];
      rowmeta.clear();
      for (const VecGroup& g : g_vecs) {
        VecMeta m;
        for (size_t i = 0; i < g.mids.size(); i++) {
          m.params.insert(g.paramOf(i));
          UObject* src = isDynamic(g.mids[i]) && parentOf(g.mids[i]) ? parentOf(g.mids[i]) : g.mids[i];
          if (src) m.mats.insert(narrow(src->GetName()));
        }
        if (!m.params.empty() && !m.mats.empty()) rowmeta[g.label] = std::move(m);
      }
    }
    {
      auto& metas = g_vec_meta[partKey(t)];
      std::vector<std::string> lost;
      for (const auto& [label, c] : saved)
        if (label != kDecalLabel && std::none_of(g_vecs.begin(), g_vecs.end(), [&](const VecGroup& g) { return g.label == label; })) lost.push_back(label);
      for (const std::string& label : lost) {
        const auto mt = metas.find(label);
        if (mt == metas.end()) continue;
        std::vector<VecGroup*> fits;
        for (VecGroup& g : g_vecs) {
          if (saved.count(g.label)) continue;
          bool param = false, mat = false;
          for (size_t i = 0; i < g.mids.size(); i++) {
            param = param || mt->second.params.count(g.paramOf(i)) > 0;
            UObject* src = isDynamic(g.mids[i]) && parentOf(g.mids[i]) ? parentOf(g.mids[i]) : g.mids[i];
            mat = mat || (src && mt->second.mats.count(narrow(src->GetName())) > 0);
          }
          if (param && mat) fits.push_back(&g);
        }
        if (fits.size() != 1) {
          COMBO_LOG("color editor: " + partKey(t) + ": the saved row \"" + label + "\" matches " + std::to_string(fits.size()) + " rows now, so it isn't put on any");
          continue;
        }
        const std::string to = fits.front()->label;
        saved[to] = saved[label];
        saved.erase(label);
        metas[to] = mt->second;
        metas.erase(label);
        COMBO_LOG("color editor: " + partKey(t) + ": the saved row \"" + label + "\" is called \"" + to + "\" with the materials on this part now, so it goes on that row (same material and setting)");
      }
    }
    for (VecGroup& g : g_vecs) {
      auto it = saved.find(g.label);
      if (it == saved.end()) continue;
      std::memcpy(g.cur, it->second.data(), sizeof(g.cur));
      g.edited = true;
      for (size_t i = 0; i < g.mids.size(); i++) vecSet(g.mids[i], g.paramOf(i), g.cur);
    }
    {
      const size_t numbers = static_cast<size_t>(std::count_if(g_vecs.begin(), g_vecs.end(), [](const VecGroup& g) { return isNumber(g.param); }));
      const size_t pictures = static_cast<size_t>(std::count_if(g_vecs.begin(), g_vecs.end(), [](const VecGroup& g) { return isPicture(g.param); }));
      COMBO_LOG("color editor: " + std::to_string(g_vecs.size() - numbers - pictures) + " material colors, " + std::to_string(numbers) + " material numbers and " +
                std::to_string(pictures) + " material pictures on " + partKey(t));
      for (const VecGroup& g : g_vecs) {
        if (!isPicture(g.param)) continue;
        std::string opts;
        if (g.pic_row)
          for (const matpics::Option& o : matpics::options(*g.pic_row, g_pic_masters)) opts += (opts.empty() ? "" : ", ") + std::string("color ") + std::to_string(o.color) + " " + o.path;
        COMBO_LOG("color editor:   picture \"" + g.label + "\" (" + g.pic_tip + "): " + opts + "; the slot is color " + std::to_string(g.pic_slot) +
                  (g.edited ? ", edited to " + picChoice(g, g.cur) : std::string()));
      }
      for (const VecGroup& g : g_vecs) {
        if (!isNumber(g.param)) continue;
        std::set<std::string> on;
        for (UObject* m : g.mids) on.insert(parentOf(m) ? narrow(parentOf(m)->GetName()) : narrow(m->GetName()));
        std::string names;
        for (const std::string& n : on) names += (names.empty() ? "" : ", ") + n;
        const float* og = g.mids.empty() ? nullptr : vecOrig(g.mids.front(), g.param);
        char buf[96];
        snprintf(buf, sizeof(buf), "%.7g, the game's %.7g", g.cur[0], og ? og[0] : g.cur[0]);
        COMBO_LOG("color editor:   number \"" + g.label + "\" (" + g.param.substr(1) + ") = " + buf + (g.edited ? ", edited" : "") + " on " + names);
      }
    }
  }
