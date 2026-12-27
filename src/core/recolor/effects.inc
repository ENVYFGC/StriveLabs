  // ---- Effect colors. The color slot's PTCColorAndMaterial names its particle colors (Sol's fire_color01 ...)
  // as ParticleModuleColorOverLife modules. Each module's ColorOverLife lookup table (read whenever a particle
  // spawns) is rewritten so every RGB keeps its total (the game's brightness) in the picked ratio.
  // Layouts from UE 4.25: FRawDistributionVector = FDistributionLookupTable (TimeScale, TimeBias,
  // TArray<float> Values at +8, ...; 32 bytes), MinValue, MaxValue, MinValueVec +40, MaxValueVec +52.
  // The game's own values go back when the fight stops. --------------------------
  bool capHolds(UObject* module);  // True if a captured effect color has this module
  bool spikeCopyOf(UObject* m);
  void spikeDress(UObject* psc,UObject* tpl);
  void stopSpike();
  int takeByName(UObject* ps);     // Takes an effect's by-name copies of the slot's colors
  void takeAllByName(const std::string& pattern);
  struct Kept {
    UObject* obj = nullptr;
    const uint8_t* item = nullptr;
    bool alive() const {
      return item && *reinterpret_cast<UObject* const*>(item) == obj &&
             !(*reinterpret_cast<const int32_t*>(item + 8) & ((1 << 28) | (1 << 29)));
    }
  };
  Kept keep(UObject* o) { return {o, o ? reinterpret_cast<const uint8_t*>(o->GetObjectItem()) : nullptr}; }  // o must be known alive now
  struct ProbeSlot { Kept comp, orig; int slot = 0; std::string mesh, mat, by; bool held = false; };
  void probeHold(ProbeSlot& s) {
    UObject* o = s.orig.obj;
    if (s.held || !s.orig.alive() || !o->GetObjectItem()) return;
    if (*reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(o->GetObjectItem()) + 8) & (1 << 30)) return;
    o->GetObjectItem()->SetRootSet();
    s.held = true;
  }
  void probeLetGo(ProbeSlot& s) {
    if (!s.held) return;
    s.held = false;
    if (s.orig.alive() && s.orig.obj->GetObjectItem()) s.orig.obj->GetObjectItem()->UnsetRootSet();
  }
  struct Probe {
    bool on = false, grabbed = false, failed = false;
    int id = 0, frame = -1;
    float xy[2] = {};
    double ms = 0;
    UObject* pawn = nullptr;
    Clock::time_point since;
    std::vector<ProbeSlot> slots;
    std::vector<std::array<uint8_t, 75>> shots;
    bool screen = false;
    int width = 0, height = 0;
    std::vector<uint8_t> rgb;
    std::string why;
  };
  Probe g_probe;
  std::mutex g_probe_m;
  bool g_probe_wanted = false;
  struct SpotGroup { std::string name; Kept tpl; std::vector<Kept> components; };
  struct SpotScan {
    std::vector<SpotGroup> groups;
    std::vector<Kept> hidden;
    int current = -1;
    std::string slot;
    std::shared_ptr<fx_search::SpotMap> map;
    std::vector<uint8_t> before, masked;
    bool ready = false;
  } g_spot;
  bool spotActive() { return !g_spot.groups.empty(); }

  struct FxCopy { UObject* module; const TCHAR* prop; std::vector<float> orig; Kept k; std::string effect;
                  bool named = false; };  // named is a by-name copy or the fighter's palette (the slot's color, never one effect's own)  // An effect's own module holding the same values. k tells if it's still loaded.
  std::string effectOf(UObject* m) {  // the effect (ParticleSystem) a module is part of
    for (int depth = 0; m && depth < 6; depth++, m = m->GetOuterPrivate())
      if (m->GetClassPrivate() && narrow(m->GetClassPrivate()->GetName()) == "ParticleSystem") return narrow(m->GetName());
    return {};
  }
  std::set<UObject*> g_fx_checked;   // effects looked at for by-name copies of the slot's effect colors (each once)
  struct FxColor {
    std::string label, uses;
    UObject* module = nullptr;
    std::vector<FxCopy> copies;  // Modules of loaded effects that copy the slot's values into themselves at load
    std::vector<float> orig;  // the table's values, then MinValueVec, MaxValueVec
    float rgb[3] = {1, 1, 1};
    bool edited = false;
    std::map<std::string, std::array<float, 3>> per;  // An effect's own color in place of this one, by the effect's name
  };
  // The color an effect's copy gets. Its own, else the slot's when changed, or null for the game's.
  const float* fxRgbFor(const FxColor& f, const std::string& effect) {
    auto it = f.per.find(effect);
    return it != f.per.end() ? it->second.data() : f.edited ? f.rgb : nullptr;
  }
  bool fxChanged(const FxColor& f) { return f.edited || !f.per.empty(); }
  // What an effect is in the game, for its own row ("" just its name).
  const char* fxEffectSays(const std::string& chr, const std::string& effect) {
    static const std::map<std::string, const char*> kyk = {
        {"dky_floor_aura", "Ground aura"}, {"dky_aura_floor_loop", "Ground aura, standing"}, {"dky_aura_floor_walk", "Ground aura, walking"},
        {"dky_aura_floor_backwalk", "Ground aura, walking back"}, {"dky_cs_wingaura", "Aura burst (Dragon Install starting)"},
        {"dky_aura_arm_loop", "Arm aura"}, {"dky_aura_stand_loop", "Wing aura, standing"}, {"dky_aura_stand_loop_oku", "Wing aura, standing (behind)"},
        {"dky_aura_crouch_loop", "Wing aura, crouching"}, {"dky_aura_crouch_loop_oku", "Wing aura, crouching (behind)"}, {"dky_aura_yoin", "Aura afterglow"},
        {"dky_aura_naname_yoin", "Aura afterglow (diagonal)"}};
    if (codeOf(chr) != "KYK") return "";
    auto it = kyk.find(effect);
    return it == kyk.end() ? "" : it->second;
  }
  struct FxSlot {
    std::wstring path;         // the slot's PTCColorAndMaterial
    UObject* held = nullptr;   // that asset, kept loaded by us while we may write to it
    std::vector<FxColor> list;
  };
  std::map<std::string, FxSlot> g_fx_slots;  // Every slot seen this fight (both fighters), by "SOL/Color08"
  std::string g_fx_for;                      // the one shown
  std::vector<FxColor> g_fx_none;
  std::vector<FxColor>& fxList() { auto it = g_fx_slots.find(g_fx_for); return it == g_fx_slots.end() ? g_fx_none : it->second.list; }
  bool g_fx_unsaved = false;
  Clock::time_point g_fx_changed;
  std::map<std::string, std::map<std::string, std::array<float, 3>>> g_fx_saved;  // by "SOL/Color08", by label
  struct FArr { float* data; int32_t num, max; };
  const char* fxUses(const std::string& chr, const std::string& label) {  // from the community's index of Sol's particles
    static const std::map<std::string, const char*> sol = {
        {"fire_color01", "Vortex ground, Tyrant Rave background, 5S, Bandit Bringer, 5D"},
        {"fire_color02", "5S and 5D sparks, Bandit Bringer hit, Tyrant Rave uppercut background"},
        {"fire_color03", "Volcanic Viper ash, Heavy Mob Cemetery impact"},
        {"fire_color04", "Volcanic Viper, Gun Flame, Heavy Mob Cemetery background"},
        {"fire_light", "the light Gun Flame and Bandit Bringer cast"},
        {"fire_light_short", "the light Volcanic Viper, Fafnir and Vortex cast"},
        {"fire_cs", "Gun Flame smoke, Heavy Mob Cemetery hand"},
        {"fire_dsl01", "Tyrant Rave hand, Heavy Mob Cemetery wind on hit"},
        {"fire_dsl02", "Bandit Bringer and Tyrant Rave uppercut fist"}};
    static const std::map<std::string, const char*> kyk = {  // From the effects that take them by name
        {"dky_aura", "Dragon Install wing aura (on his back and arm), and the flare running in DI"},
        {"dky_aura_bloom", "Dragon Install aura around his feet, and the glow around the wing aura"}};
    const auto* uses = chr == "SOL" ? &sol : chr == "KYK" ? &kyk : nullptr;
    if (!uses) return "";
    auto it = uses->find(label);
    return it == uses->end() ? "" : it->second;
  }
  // The moves that play each effect color (and each effect), every character. Worked out offline from the game's
  // own files (the palettes, the effects that take each color by name, and the move scripts that play them) and
  // shipped as effect_uses.txt beside the editor's data: "CHR<TAB>color<TAB>moves" and "CHR<TAB>@effect<TAB>moves".
  std::shared_ptr<const fx_search::Index> fxIndex(const std::string& chr) {
    static std::map<std::string, std::shared_ptr<fx_search::Index>> table;
    static bool read = false;
    if (!read) {
      read = true;
      std::ifstream f(g_dir / "effect_uses.txt");
      std::string line;
      while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();  // (CRLF line ends)
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b == std::string::npos || a == 0 || b <= a + 1) continue;
        auto& index = table[line.substr(0, a)];
        if (!index) index = std::make_shared<fx_search::Index>();
        (*index)[line.substr(a + 1, b - a - 1)] = line.substr(b + 1);
      }
    }
    auto it = table.find(codeOf(chr));
    return it == table.end() ? nullptr : it->second;
  }
  const std::string& fxMoves(const std::string& chr, const std::string& key) {
    static const std::string none;
    const auto index = fxIndex(chr);
    if (!index) return none;
    auto it = index->find(key);
    return it == index->end() ? none : it->second;
  }
  const std::pair<std::string, std::string>& partUse(const std::string& chr, const std::string& kind) {
    static std::map<std::string, std::pair<std::string, std::string>> table;
    static bool read = false;
    if (!read) {
      read = true;
      std::ifstream f(g_dir / "part_uses.txt");
      std::string line;
      while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1), c = b == std::string::npos ? b : line.find('\t', b + 1);
        if (c != std::string::npos) table[line.substr(0, b)] = {line.substr(b + 1, c - b - 1), line.substr(c + 1)};
      }
    }
    static const std::pair<std::string, std::string> none;
    auto it = table.find(codeOf(chr) + "\t" + kind);
    return it == table.end() ? none : it->second;
  }
  uint8_t* fxDist(UObject* module, const TCHAR* prop = STR("ColorOverLife")) { return module ? module->GetValuePtrByPropertyNameInChain<uint8_t>(prop) : nullptr; }
  // The color modules of the loaded effects, and the property each keeps its RGB in.
  // ASW's own REDParticleModuleColorByName copies a palette color by name (ColorPatternName) into its ColorOverLife
  // when the effect loads. Sol's Dragon Install HMC burst takes fire_dsl01 that way.
  const std::pair<const TCHAR*, const TCHAR*> kFxClasses[4] = {{STR("ParticleModuleColorOverLife"), STR("ColorOverLife")},
                                                               {STR("ParticleModuleColor"), STR("StartColor")},
                                                               {STR("ParticleModuleColorScaleOverLife"), STR("ColorScaleOverLife")},
                                                               {STR("REDParticleModuleColorByName"), STR("ColorOverLife")}};
  // A ColorByName module's palette name, or "" for any other module.
  std::string fxPattern(UObject* m) {
    if (!m || !m->GetClassPrivate() || narrow(m->GetClassPrivate()->GetName()) != "REDParticleModuleColorByName") return {};
    auto* n = m->GetValuePtrByPropertyNameInChain<FName>(STR("ColorPatternName"));
    return n ? narrow(n->ToString()) : std::string();
  }
  std::map<UObject*, Kept> g_fx_consts;
  void fxConstsFind() {
    std::vector<UObject*> all;
    allOf(STR("DistributionVectorConstant"), all);
    for (UObject* o : all)
      if (o) g_fx_consts[o] = keep(o);
  }
  float* distConst(uint8_t* d) {
    UObject* o = *reinterpret_cast<UObject**>(d + 64);
    if (!o) return nullptr;
    auto it = g_fx_consts.find(o);
    if (it == g_fx_consts.end() || !it->second.alive()) return nullptr;
    return o->GetValuePtrByPropertyNameInChain<float>(STR("Constant"));
  }
  int distCount(uint8_t* d) {
    const FArr* v = reinterpret_cast<FArr*>(d + 8);
    return v->num > 0 ? v->num : distConst(d) ? 3 : 0;
  }
  float* distVals(uint8_t* d) {
    FArr* v = reinterpret_cast<FArr*>(d + 8);
    return v->num > 0 ? v->data : distConst(d);
  }
  void distWrite(uint8_t* d, const std::vector<float>& orig, const float* values) {  // values is laid out like orig (table, MinValueVec, MaxValueVec)
    if (!d) return;
    const int n = distCount(d);
    float* to = distVals(d);
    if (!to || n + 6 != static_cast<int>(orig.size())) return;
    std::memcpy(to, values, sizeof(float) * n);
    std::memcpy(d + 40, values + n, sizeof(float) * 3);
    std::memcpy(d + 52, values + n + 3, sizeof(float) * 3);
  }
  std::vector<float> distRead(uint8_t* d) {
    const int n = distCount(d);
    const float* from = distVals(d);
    std::vector<float> o;
    if (from && n > 0) o.assign(from, from + n);
    o.insert(o.end(), reinterpret_cast<float*>(d + 40), reinterpret_cast<float*>(d + 40) + 3);
    o.insert(o.end(), reinterpret_cast<float*>(d + 52), reinterpret_cast<float*>(d + 52) + 3);
    return o;
  }
  std::vector<float> ratioed(const std::vector<float>& orig, const float rgb[3]) {  // Puts every RGB in the ratio, keeping its total
    std::vector<float> out = orig;
    const float sum = rgb[0] + rgb[1] + rgb[2];
    for (size_t i = 0; i + 2 < out.size(); i += 3) {
      const float total = orig[i] + orig[i + 1] + orig[i + 2];
      for (int c = 0; c < 3; c++) out[i + c] = sum > 0.0f ? total * rgb[c] / sum : 0.0f;
    }
    return out;
  }
  bool fxBlack(const std::vector<float>& orig) {
    return std::all_of(orig.begin(), orig.end(), [](float x) { return x == 0.0f; });
  }
  std::vector<float> fxRatioed(const std::vector<float>& orig, const float rgb[3]) {
    if (!fxBlack(orig)) return ratioed(orig, rgb);
    std::vector<float> out = orig;
    for (size_t i = 0; i + 8 < out.size(); i += 3)
      for (int c = 0; c < 3; c++) out[i + c] = rgb[c];
    return out;
  }
  // The asset's color table, or null if it's not loaded (or the module's no longer in it).
  bool fxModuleListed(UObject* asset, UObject* module) {
    struct E { uint8_t name[8]; UObject* mod; };
    struct A { E* data; int32_t num, max; };
    auto* t = asset ? asset->GetValuePtrByPropertyNameInChain<A>(STR("ColorTable")) : nullptr;
    if (!t) return false;
    for (int i = 0; i < t->num && i < 64; i++) if (t->data[i].mod == module) return true;
    return false;
  }
  void fxWrite(FxColor& f, const float* values) {  // values holds the table's, then MinValueVec and MaxValueVec (as in orig)
    distWrite(fxDist(f.module), f.orig, values);
  }
  void fxApply(FxColor& f) {  // the slot's module and every copy of it
    const std::vector<float> out = fxRatioed(f.orig, f.rgb);
    fxWrite(f, f.edited ? out.data() : f.orig.data());
    for (const FxCopy& c : f.copies) {
      if (!c.k.alive()) continue;  // Its effect has unloaded since
      const float* rgb = c.named ? (f.edited ? f.rgb : nullptr) : fxRgbFor(f, c.effect);
      const std::vector<float> co = rgb ? fxRatioed(c.orig, rgb) : c.orig;
      distWrite(fxDist(c.module, c.prop), c.orig, co.data());
    }
  }
  void fxRestore() {  // Puts the game's values back on every slot (the asset was kept loaded, but it's still checked), then lets go
    // A copy only where its module is still loaded: in its slot of the object list, not being destroyed, and still an
    // effect module (one check each, not a list of every loaded module: that took ~50 ms on leaving a fight)
    auto loaded = [](const FxCopy& c) {
      if (!c.k.alive()) return false;
      for (UStruct* k = c.module->GetClassPrivate(); k; k = k->GetSuperStruct()) {  // (the class or a parent: as the scan matched them)
        const auto name = k->GetName();
        for (const auto& [cls, prop] : kFxClasses) if (name == cls) return true;
      }
      return false;
    };
    for (auto& [key, slot] : g_fx_slots) {
      UObject* asset = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, slot.path.c_str());
      for (FxColor& f : slot.list) {
        if (f.edited && fxModuleListed(asset, f.module)) fxWrite(f, f.orig.data());
        if (fxChanged(f))
          for (const FxCopy& c : f.copies)
            if (loaded(c)) distWrite(fxDist(c.module, c.prop), c.orig, c.orig.data());
      }
      if (slot.held && asset == slot.held && slot.held->GetObjectItem()) slot.held->GetObjectItem()->UnsetRootSet();
    }
    g_fx_slots.clear();
    g_fx_checked.clear();
    g_fx_consts.clear();
    g_fx_for.clear();
  }
  std::filesystem::path fxFile(const std::string& chr, const std::string& color) { return mod_projects::colors(g_dir) / chr / (color + "_effects.txt"); }
  // Compare undo/redo with the last successful disk state, never an unsaved recovery.
  decltype(g_fx_saved) g_fx_checkpoint;
  std::set<std::string> g_fx_unread, g_cap_unread;
  void loadEffectPalette(const std::string& slot) {
    const auto st=g_fx_restore.find(slot);
    const bool recovered=st!=g_fx_restore.end();
    const auto sep=slot.find('/');
    const auto file=recovered?st->second:fxFile(slot.substr(0,sep),slot.substr(sep+1));
    auto& rows=g_fx_saved[slot];
    g_fx_checkpoint.erase(slot);
    if (!effect_reset::loadRows(file,false,!recovered,rows)) {
      g_fx_unread.insert(slot);
      g_status="Could not read this effect palette. Its file was kept.";
      return;
    }
    g_fx_unread.erase(slot);
    if (recovered) g_fx_restore.erase(st);
    else g_fx_checkpoint[slot]=rows;
  }
  void fxBuild(const Target& t) {
    g_fx_for = t.chr + "/" + t.color;
    if (g_fx_slots.count(g_fx_for)) return;  // Another part of the same slot, or back from the other fighter
    FxSlot& slot = g_fx_slots[g_fx_for];
    fxConstsFind();
    slot.path = materialDir(t.chr, t.color) + L"/PTCColorAndMaterial.PTCColorAndMaterial";
    UObject* asset = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, slot.path.c_str());
    if (asset && asset->GetObjectItem() &&  // Kept loaded while we may change it, unless the game already keeps it (RootSet, flags +8 bit 30)
        !(*reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(asset->GetObjectItem()) + 8) & (1 << 30))) {
      asset->GetObjectItem()->SetRootSet();
      slot.held = asset;
    }
    std::vector<FxColor>& g_fx = slot.list;
    struct E { FName name; UObject* mod; };
    struct A { E* data; int32_t num, max; };
    auto* table = asset ? asset->GetValuePtrByPropertyNameInChain<A>(STR("ColorTable")) : nullptr;
    if (!g_fx_saved.count(g_fx_for)) loadEffectPalette(g_fx_for);
    for (int i = 0; table && i < table->num && i < 64; i++) {
      UObject* mod = table->data[i].mod;
      uint8_t* d = fxDist(mod);
      if (!d) continue;
      const int n = distCount(d);
      if (n <= 0 || n > 4096 || n % 3) continue;
      FxColor f;
      f.label = narrow(table->data[i].name.ToString());
      f.uses = fxUses(t.chr, f.label);
      if (const std::string& mv = fxMoves(t.chr, f.label); !mv.empty()) f.uses += (f.uses.empty() ? "Moves: " : "\nMoves: ") + mv;
      f.module = mod;
      f.orig = distRead(d);
      const float m = (std::max)({f.orig[0], f.orig[1], f.orig[2], 1e-6f});  // Shows the first color's hue
      for (int c = 0; c < 3; c++) f.rgb[c] = f.orig[static_cast<size_t>(c)] / m;
      auto s = g_fx_saved[g_fx_for].find(f.label);
      if (s != g_fx_saved[g_fx_for].end()) { std::memcpy(f.rgb, s->second.data(), sizeof(f.rgb)); f.edited = true; }
      for (const auto& [k, c] : g_fx_saved[g_fx_for])  // "<label>@<effect>" is an effect's own
        if (k.size() > f.label.size() + 1 && k.compare(0, f.label.size() + 1, f.label + "@") == 0) f.per[k.substr(f.label.size() + 1)] = c;
      g_fx.push_back(f);
      if (g_fx.back().edited) fxApply(g_fx.back());
    }
    {  // Each fighter's own copy of the palette (REDPawnPlayer...PTCColorAndMaterial, made when it loads). Effects taking a
       // color by name read it as they spawn (Ky's DI aura). Its colors are the slot's, as the game copied them.
      std::vector<UObject*> pals;
      allOf(STR("REDPTCColorAndMaterialAsset"), pals);
      auto slotOfPawn = [](UObject* pawn) {  // The slot its body's color material is from, or another part's if it has no body
        std::string any;
        for (UObject* c : fighterParts()) {
          if (c->GetOuterPrivate() != pawn) continue;
          for (int i = 0, n = numMaterials(c); i < n && i < 32; i++) {
            std::string name, kind, chr, color;
            UObject* m = material(c, i);
            if (!m || !colorSource(m, name, kind) || !slotOfPath(name, chr, color)) continue;
            if (kind == "MAIN") return chr + "/" + color;
            if (any.empty()) any = chr + "/" + color;
          }
        }
        return any;
      };
      for (UObject* p : pals) {
        UObject* outer = p ? p->GetOuterPrivate() : nullptr;
        if (p == asset || !outer || !outer->GetClassPrivate() || narrow(outer->GetClassPrivate()->GetName()).find("Pawn") == std::string::npos) continue;
        static std::set<std::string> said;  // (why one wasn't taken, said once per fighter and slot)
        const std::string pawn_slot = slotOfPawn(outer);
        if (pawn_slot != g_fx_for) {  // Another slot's fighter, like a mirror's other color, even with the same effect colors
          if (said.insert(narrow(outer->GetName()) + "|" + g_fx_for).second)
            COMBO_LOG("color editor: " + narrow(outer->GetName()) + "'s own palette is " + (pawn_slot.empty() ? std::string("of no slot found") : pawn_slot) + ", not " + g_fx_for);
          continue;
        }
        std::string differs;  // (the first color not the slot's)
        auto* tb = p->GetValuePtrByPropertyNameInChain<A>(STR("ColorTable"));
        std::vector<std::pair<size_t, UObject*>> match;
        bool same = tb != nullptr;
        for (int i = 0; same && i < tb->num && i < 64; i++) {
          const std::string name = narrow(tb->data[i].name.ToString());
          auto f = std::find_if(g_fx.begin(), g_fx.end(), [&](const FxColor& x) { return x.label == name; });
          if (f == g_fx.end()) continue;
          uint8_t* d = fxDist(tb->data[i].mod);
          uint8_t* ad = fxDist(f->module);
          if (d && distCount(d) == 0) continue;
          const std::vector<float> now = d ? distRead(d) : std::vector<float>();
          same = !now.empty() && (now == f->orig || (ad && now == distRead(ad)));  // The slot's colors, either as the game has them or as we changed them
          if (same) match.push_back({static_cast<size_t>(f - g_fx.begin()), tb->data[i].mod});
          else {
            char b[160];
            snprintf(b, sizeof(b), "%s: %zu values, first %.4g %.4g %.4g; the slot's %zu values, first %.4g %.4g %.4g", name.c_str(), now.size(),
                     now.size() > 2 ? now[0] : 0.f, now.size() > 2 ? now[1] : 0.f, now.size() > 2 ? now[2] : 0.f, f->orig.size(),
                     f->orig.size() > 2 ? f->orig[0] : 0.f, f->orig.size() > 2 ? f->orig[1] : 0.f, f->orig.size() > 2 ? f->orig[2] : 0.f);
            differs = b;
          }
        }
        if (!same || match.empty()) {  // Another slot's palette
          if (said.insert(narrow(outer->GetName()) + "|" + g_fx_for + "|v").second)
            COMBO_LOG("color editor: " + narrow(outer->GetName()) + "'s own palette is " + g_fx_for + "'s but not taken: " +
                      (match.empty() && differs.empty() ? std::string("none of its colors is one of the slot's") : differs));
          continue;
        }
        for (const auto& [k, mod] : match) {
          FxColor& f = g_fx[k];
          if (std::any_of(f.copies.begin(), f.copies.end(), [&](const FxCopy& c) { return c.module == mod; })) continue;
          f.copies.push_back({mod, STR("ColorOverLife"), f.orig, keep(mod), std::string()});
          f.copies.back().named = true;
        }
        COMBO_LOG("color editor: " + narrow(outer->GetName()) + "'s own palette takes " + g_fx_for + "'s effect colors (" + std::to_string(match.size()) + ")");
      }
    }
    {  // Loaded effects' own modules holding exactly a color's values are copies, changed along with it
      std::string found;
      for (const auto& [cls, prop] : kFxClasses) {
        std::vector<UObject*> all;
        allOf(cls, all);
        for (UObject* m : all) {
          uint8_t* d = fxDist(m, prop);
          if (!d) continue;
          FArr* v = reinterpret_cast<FArr*>(d + 8);
          if (v->num <= 0 || v->num > 4096) continue;
          if (capHolds(m)) continue;  // A capture has it
          const std::string pattern = fxPattern(m);
          for (FxColor& f : g_fx) {
            if (fxBlack(f.orig)) continue;
            if (m == f.module || static_cast<size_t>(v->num) + 6 != f.orig.size() ||
                std::memcmp(v->data, f.orig.data(), sizeof(float) * v->num) != 0)
              continue;
            if (!pattern.empty() && pattern != f.label) continue;  // A by-name copy only counts for the color it names
            // Only an effect's own module. Another slot's palette can hold the same values (a pak's slots often do), and
            // this slot's edits would go into that slot's palette.
            const std::string eff = effectOf(m);
            if (eff.empty()) break;
            f.copies.push_back({m, prop, distRead(d), keep(m), eff});
            f.copies.back().named = !pattern.empty();
            break;
          }
        }
      }
      takeAllByName("");  // By-name copies are found by where they sit
      for (FxColor& f : g_fx) {
        found += " " + f.label + "=" + std::to_string(f.copies.size());
        if (fxChanged(f)) fxApply(f);  // Saved colors go onto the copies too
      }
      COMBO_LOG("color editor: effect color copies in the loaded effects:" + found);
    }
    COMBO_LOG("color editor: " + std::to_string(g_fx.size()) + " effect colors on " + g_fx_for + (asset ? "" : " (no PTCColorAndMaterial loaded)"));
  }

  // ---- Smears are effects whose emitters ask for a material by name (REDParticleModuleMaterialByName, Sol's
  // sol252_bake asks for "sol_wep"). The slot's PTCColorAndMaterial maps the name to a color material, and the
  // effect component's EmitterMaterials[emitter] is set to our live copy of it (in UE 4.25 a mesh emitter's
  // CurrentMaterials take it every tick, in Tick_MaterialOverrides). The game reuses effect components, so ours
  // comes off when a component plays something else. ----------------------
  struct UArr { UObject** data; int32_t num, max; };
  void matDress(UObject* psc, UObject* tpl, std::ptrdiff_t em_off);  // For effect material colors. Defined below, with the captured effects.
  void fxDiagScan();
  bool fxDiagOn();
  void directDress(UObject* psc, UObject* tpl, std::ptrdiff_t em_off);
  void matUndressAll();
  void matForgetComponent(UObject* psc);  // Destroyed, so forget it without reading it
  void matForgetGone();                   // Forgets what's no longer in the pool
  void matForget();
  std::map<UObject*, std::vector<std::pair<int, std::string>>> g_named;  // template -> (emitter, material name) asked for
  struct Smeared { UObject* tpl = nullptr; std::vector<std::pair<int, Kept>> prev; std::string slot; };  // what each emitter had before ours
  std::map<UObject*, Smeared> g_smeared;      // component -> what we changed
  // A kept object, checked through its slot in the global object array (which outlives the object). It's alive if
  // the slot still holds it and it isn't being destroyed. FUObjectItem has Object at +0 and Flags at +8, and 4.25's
  // EInternalObjectFlags are Unreachable 1 << 28, PendingKill 1 << 29. Never reads the object itself.
  std::vector<Kept> g_smear_pool;             // the game's pooled effect components
  std::vector<Kept> g_pool_last_fight;        // the pool when the last fight ended: the old material copies are let go once none of it is alive
  std::vector<UObject*> g_mat_retired;         // effect material copies let go, still rooted (see matForget)
  std::map<std::string, Kept> g_smear_live;  // Material name -> our live copy (none if not edited). Checked before use: a re-found fighter's materials go
  int g_smear_tick = 0;
  bool g_smear_scanned = false;
  struct Timing { double update = 0, after = 0, smear = 0; int frames = 0; Clock::time_point since = Clock::now(); } g_time;
  struct Timed {  // adds the scope's time to a total
    double& to; Clock::time_point t0 = Clock::now();
    ~Timed() { to += std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); }
  };
  // An update's time by step, logged when the whole of it is slow (so a freeze says where it was)
  struct Laps {
    Clock::time_point t0 = Clock::now(), last = t0;
    std::string steps;
    void mark(const char* step) {
      const auto now = Clock::now();
      const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count();
      if (ms >= (perf::on ? 1 : 20)) steps += std::string(" ") + step + " " + std::to_string(ms) + " ms";
      last = now;
    }
    ~Laps() {
      const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
      if (ms >= (perf::on ? 5 : 300)) { mark("rest"); COMBO_LOG("color editor: slow update, " + std::to_string(ms) + " ms:" + steps); }
    }
  };
  void timingTick() {
    g_time.frames++;
    if (Clock::now() - g_time.since < std::chrono::seconds(10)) return;
    char b[200];
    snprintf(b, sizeof(b), "perf: per frame %.2f ms (update %.2f, after %.2f; smears %.2f) over %d frames", (g_time.update + g_time.after) / g_time.frames,
             g_time.update / g_time.frames, g_time.after / g_time.frames, g_time.smear / g_time.frames, g_time.frames);
    COMBO_LOG(b);
    g_time = Timing{};
  }  // The full scan done this fight. It walks the whole object array, so once, not every few frames.
  // Effect components the game made since the last update. A smear's three pieces are new each time and last two
  // frames each, so an occasional scan misses them. From UE4SS's object-creation hook.
  std::mutex g_smear_new_m;
  std::vector<Kept> g_smear_new;
  std::atomic<UClass*> g_psc_class{nullptr};
  std::mutex g_mid_new_m;
  std::vector<Kept> g_mid_new;
  std::atomic<UClass*> g_mid_class{nullptr};
  std::atomic<bool> g_mid_hooked{false};
  std::atomic<bool> g_mid_stale{true};
  std::mutex g_pool_new_m;
  std::vector<Kept> g_pool_new;
  std::atomic<bool> g_pool_stale{false};
  bool g_smear_stale = true;                  // Targets or edits changed, so look the names up again
  const std::vector<std::pair<int, std::string>>& namedMaterials(UObject* tpl) {
    auto it = g_named.find(tpl);
    if (it != g_named.end()) return it->second;
    std::vector<std::pair<int, std::string>> out;
    auto* emitters = tpl->GetValuePtrByPropertyNameInChain<UArr>(STR("Emitters"));
    for (int e = 0; emitters && e < emitters->num && e < 64; e++) {
      UObject* em = emitters->data[e];
      auto* lods = em ? em->GetValuePtrByPropertyNameInChain<UArr>(STR("LODLevels")) : nullptr;
      if (!lods || lods->num < 1 || !lods->data[0]) continue;
      auto* mods = lods->data[0]->GetValuePtrByPropertyNameInChain<UArr>(STR("Modules"));
      for (int m = 0; mods && m < mods->num && m < 64; m++) {
        UObject* mod = mods->data[m];
        if (!mod || !mod->GetClassPrivate() || narrow(mod->GetClassPrivate()->GetName()) != "REDParticleModuleMaterialByName") continue;
        if (auto* n = mod->GetValuePtrByPropertyNameInChain<FName>(STR("MaterialName"))) out.push_back({e, narrow(n->ToString())});
      }
    }
    if (!out.empty()) {  // Each effect asking for a material by name, once
      std::string names;
      for (const auto& [e, n] : out) names += " emitter " + std::to_string(e) + "=" + n;
      COMBO_LOG("smear: " + narrow(tpl->GetName()) + " asks for" + names);
    }
    return g_named.emplace(tpl, std::move(out)).first->second;
  }
  // ---- Hiding effects (to find which one draws something), by effect name or all ("*")
  std::set<std::string> g_hidden;
  std::vector<std::string> g_on_screen;  // The last move's effects, while the list follows what plays
  fx_search::MoveGroup g_move_group;
  fx_search::PlayedMove g_played[2];
  const void* g_played_engine = nullptr;
  const void* g_played_actor[2] = {};
  uint64_t g_fx_fight_ticks = 0, g_move_sample_tick = ~uint64_t{};
  void forgetMoves() {
    g_move_sample_tick = ~uint64_t{};
    g_played_engine = nullptr;
    for (int i=0; i<2; ++i) { g_played[i] = {}; g_played_actor[i] = nullptr; }
    g_move_group = {};
    g_on_screen.clear();
  }
  // Sample the actual fighter after each training battle step, independently
  // of camera/UI refresh, effect activation and whether the editor is open.
  void noteMoves() {
    auto* engine = asw_engine::get();
    if (engine != g_played_engine) { forgetMoves(); g_played_engine = engine; }
    if (!engine || g_move_sample_tick == g_fx_fight_ticks) return;
    g_move_sample_tick = g_fx_fight_ticks;
    for (int side=0; side<2; ++side) {
      auto* p = engine->players[side].entity;
      auto& move = g_played[side];
      if (p != g_played_actor[side]) {
        move = {};
        g_played_actor[side] = p;
        if (g_move_group.side == side) { g_move_group = {}; g_on_screen.clear(); g_view_dirty = true; }
      }
      if (!p || !p->first_script_cmd) continue;
      const char* state = p->get_BB_state();
      if (!state) continue;
      const size_t length = strnlen(state, 32);
      if (!length || length >= 32) continue;
      const int id = p->action_info_reg.skill_id;
      move.sample(std::string(state, length), p->action_time, id >= 0 && id < 180);
    }
  }
  bool g_fx_follow = true;
  bool isActive(UObject* c) {  // ActorComponent::IsActive
    static UFunction* f = fn(STR("/Script/Engine.ActorComponent:IsActive"));
    if (!f) return false;
    alignas(8) uint8_t p[8] = {};
    c->ProcessEvent(f, p);
    return p[0] != 0;
  }
  std::map<UObject*, UObject*> g_hid;  // component we hid -> the effect it played then
  void hideShowAll(bool forget_names);
  void setVisible(UObject* c, bool on);  // Defined below (SceneComponent::SetVisibility)
  void hideTick(UObject* psc, UObject* tpl) {
    if (g_hidden.empty() && g_hid.empty()) return;
    static std::map<UObject*, std::pair<Kept, std::string>> name_of;
    bool want = false;
    if (tpl && !g_hidden.empty()) {
      auto n = name_of.find(tpl);
      if (n == name_of.end() || !n->second.first.alive()) n = name_of.insert_or_assign(tpl, std::make_pair(keep(tpl), narrow(tpl->GetName()))).first;
      want = g_hidden.count("*") || g_hidden.count(n->second.second);
    }
    auto h = g_hid.find(psc);
    if (want) { setVisible(psc, false); g_hid[psc] = tpl; }  // Every update, since the pool can show it again when it plays
    else if (h != g_hid.end()) { setVisible(psc, true); g_hid.erase(h); }
  }
  void setEmitterMaterial(UObject* psc, int index, UObject* mat) {  // UParticleSystemComponent::SetMaterial: EmitterMaterials[index]
    static UFunction* f = fn(STR("/Script/Engine.PrimitiveComponent:SetMaterial"));
    if (!f) return;
    struct { int32_t index; int32_t pad; UObject* mat; } p{index, 0, mat};
    psc->ProcessEvent(f, &p);
  }
  // An effect's own material drawn from a part's texture (MI_MAIN_BASE_Eff, with its own shader and the body's
  // BaseMap). A dynamic copy of it is made once per part and wears the part's edited textures.
  // The copy takes everything the game sets on the part's own material (its lighting each frame, our edited
  // textures). A bare copy has none of the lighting and draws black.
  std::string paramsOf(UObject* m);
  struct EffCopy { UObject* mid = nullptr; UObject* base = nullptr; UObject* src = nullptr; const uint8_t* src_item = nullptr; UObject* mic = nullptr; UObject* own_sss = nullptr;
                   UObject* pbase = nullptr; UObject* own_pb = nullptr; UObject* own_ps = nullptr; };
  // Puts the effect material's own textures back over the copied ones, except BaseMap and a SssMap that's the
  // part's. Its own colors and numbers aren't put back. Where the part's material sets the same one, that's the
  // game's lighting now and it wins. Where it doesn't, the effect's comes through as the parent's anyway.
  // Layout as in paramsOf: FMaterialParameterInfo (16) then the texture pointer, 40 bytes an entry.
  void effOwnBack(UObject* to, UObject* mic, UObject* part_sss, UObject* part_pb = nullptr, UObject* part_ps = nullptr) {
    struct Arr { uint8_t* data; int32_t num, max; };
    static UFunction* st = fn(STR("/Script/Engine.MaterialInstanceDynamic:SetTextureParameterValue"));
    if (!to || !mic) return;
    if (auto* a = mic->GetValuePtrByPropertyNameInChain<Arr>(STR("TextureParameterValues")); a && st)
      for (int i = 0; i < a->num && i < 32; i++) {
        const FName n = *reinterpret_cast<const FName*>(a->data + i * 40);
        UObject* tex = *reinterpret_cast<UObject* const*>(a->data + i * 40 + 16);
        const std::string nn = narrow(n.ToString());
        if (!tex || nn == "BaseMap" || (nn == "SssMap" && tex == part_sss)) continue;
        if ((part_pb && nn == kSkinParams[0] && tex == part_pb) || (part_ps && nn == kSkinParams[1] && tex == part_ps)) continue;
        struct { FName name; UObject* value; } p{n, tex};
        to->ProcessEvent(st, &p);
      }
  }
  void copyOverrides(UObject* to, UObject* from) {  // UMaterialInstanceDynamic::CopyParameterOverrides(from)
    static UFunction* f = fn(STR("/Script/Engine.MaterialInstanceDynamic:CopyParameterOverrides"));
    if (!f || !to || !from || !isDynamic(to)) return;
    struct { UObject* mi; } prm{from};
    to->ProcessEvent(f, &prm);
  }
  std::map<std::pair<UObject*, std::string>, EffCopy> g_eff_copies;
  std::map<std::pair<UObject*, std::string>, UObject*> g_fx_mids;
  void aliasAll(UObject* m, const std::string& slot);  // by (the effect's material, the part's key)
  UObject* makeDynamic(UObject* world, UObject* parent) {  // KismetMaterialLibrary::CreateDynamicMaterialInstance (4.25: world, parent, name)
    static UObject* lib = cdo(STR("/Script/Engine.Default__KismetMaterialLibrary"));
    static UFunction* f = fn(STR("/Script/Engine.KismetMaterialLibrary:CreateDynamicMaterialInstance"));
    if (!lib || !f || !world || !parent) return nullptr;
    struct { UObject* world; UObject* parent; FName name; UObject* ret; } prm{world, parent, FName(), nullptr};
    lib->ProcessEvent(f, &prm);
    return prm.ret;
  }
  UObject* chainTexture(UObject* m, const char* param) {  // the texture a material instance draws with: its own, else a parent's
    for (int depth = 0; m && depth < 6; depth++, m = parentOf(m)) {
      if (!m->GetClassPrivate() || narrow(m->GetClassPrivate()->GetName()).find("MaterialInstance") == std::string::npos) return nullptr;
      if (UObject* tex = micTexture(m, param)) return tex;
    }
    return nullptr;
  }
  // The shadow texture the game gives a material. It comes from its instances and is never ours, since ours is set
  // on the dynamic one.
  UObject* gameSss(UObject* m) { return m ? chainTexture(isDynamic(m) ? parentOf(m) : m, "SssMap") : nullptr; }
  // A material with no color texture that draws a shadow texture. These are the outlines (every character's
  // MI_*_OUTLINE). Ky's Dragon Install arm lines are one, MI_DI_OUTLINE from DKY_Sss. Each palette's own shadow
  // texture colors them that way.
  bool outlineOnly(UObject* m) {
    std::string n, k;
    return isDynamic(m) && parentOf(m) && !chainTexture(parentOf(m), "BaseMap") && gameSss(m) && (!colorSource(m, n, k) || !getTexture(m, STR("BaseMap")));
  }
  // The outlines that draw a part's shadow texture take its recolored one too: on any of the fighter's meshes (Venom's
  // weapon outlines read his body's). taken tells whether an outline is another part's.
  template <class F> void addOutlines(Target& t, const std::vector<UObject*>& comps, F taken) {
    UObject* sss = t.mids.empty() ? nullptr : gameSss(t.mids.front());  // The part's own, from the first material
    if (!sss) return;
    for (UObject* comp : comps)
      for (int i = 0, n = numMaterials(comp); i < n && i < 64; i++) {
        UObject* m = material(comp, i);
        if (!m || std::find(t.mids.begin(), t.mids.end(), m) != t.mids.end() || taken(m) || !outlineOnly(m) || gameSss(m) != sss) continue;
        t.mids.push_back(m);
        if (std::find(t.comps.begin(), t.comps.end(), comp) == t.comps.end()) {
          static std::set<std::string> said;
          const std::string line = t.chr + "/" + t.color + "/" + t.kind + ": the outline " + narrow(m->GetName()) + " on " + narrow(comp->GetName()) + " slot " + std::to_string(i) +
                                   " (a mesh of no part) draws this part's shadow texture, so it takes the recolor";
          if (said.insert(line).second) COMBO_LOG("color editor: " + line);
        }
      }
  }
  UObject* effCopyFor(UObject* mic, const Target& t) {
    if (!mic->GetClassPrivate() || narrow(mic->GetClassPrivate()->GetName()).find("MaterialInstance") == std::string::npos) return nullptr;  // micTexture reads an instance's layout, so only instances
    UObject* base = chainTexture(mic, "BaseMap");  // Its own or its parent's. Elphelt's MI_WEP_BASE_Eff inherits the weapon's.
    if (!base) return nullptr;
    for (size_t i = 0; i < t.mids.size() && i < t.orig.size(); i++) {
      if (t.orig[i].first != base) continue;
      auto sh = g_shown.find(partKey(t));
      UObject* nb = sh != g_shown.end() ? sh->second.base : nullptr;
      UObject* pb = nullptr;
      if (t.powered)
        if (auto sp = g_shown.find(partKey(t) + kPoweredTail); sp != g_shown.end()) pb = sp->second.base;
      if (!nb && !pb) return nullptr;  // Nothing of ours is on yet
      EffCopy& c = g_eff_copies[{mic, partKey(t)}];
      if (!c.mid) {
        c.mid = makeDynamic(t.mids.front(), mic);
        if (!c.mid) {
          static std::set<UObject*> said;
          if (said.insert(mic).second) COMBO_LOG("smear: couldn't make a copy of " + narrow(mic->GetName()));
          g_eff_copies.erase({mic, partKey(t)});
          return nullptr;
        }
        root(c.mid);
        COMBO_LOG("smear: " + narrow(mic->GetName()) + " (an effect's own copy of " + partKey(t) + "'s material) gets our textures; copy in " +
                  (c.mid->GetOuterPrivate() ? narrow(c.mid->GetOuterPrivate()->GetFullName()) : std::string("nothing")));  // Expected to be the transient package
      }
      c.src = t.mids[i];
      c.src_item = c.src->GetObjectItem() ? reinterpret_cast<const uint8_t*>(c.src->GetObjectItem()) : nullptr;
      c.mic = mic;
      c.own_sss = t.orig[i].second;  // The part's SssMap. The effect's own, if different, is put back.
      c.own_pb = t.powered && i < t.orig_p.size() ? t.orig_p[i].first : nullptr;
      c.own_ps = t.powered && i < t.orig_p.size() ? t.orig_p[i].second : nullptr;
      if (c.base != nb || c.pbase != pb) {
        copyOverrides(c.mid, c.src);
        effOwnBack(c.mid, c.mic, c.own_sss, c.own_pb, c.own_ps);
        aliasAll(c.mid, t.chr + "/" + t.color + "/");
        c.base = nb;
        c.pbase = pb;
        static std::set<UObject*> said;  // What the copy draws with, once
        if (said.insert(mic).second) COMBO_LOG("smear: copy of " + narrow(mic->GetName()) + " now has" + paramsOf(c.mid));
      }
      return c.mid;
    }
    return nullptr;
  }
  void effCopiesSync() {  // Each update copies the part's material as it is now (its lighting, ours), then puts the effect's own values back
    for (auto& [k, c] : g_eff_copies) {
      if (!c.mid || !c.src) continue;
      if (!Kept{c.src, c.src_item}.alive()) { c.src = nullptr; continue; }  // The part's material is gone, so leave it as it was
      copyOverrides(c.mid, c.src);
      effOwnBack(c.mid, c.mic, c.own_sss, c.own_pb, c.own_ps);
      aliasAll(c.mid, k.second.substr(0, k.second.rfind('/') + 1));
    }
  }
  void effCopiesForget() {  // The fight is gone
    for (auto& [k, c] : g_eff_copies) unrootOne(c.mid);
    g_eff_copies.clear();
    for (auto& [k, m] : g_fx_mids) unrootOne(m);
    g_fx_mids.clear();
  }
  bool wearsOurs(const Target& o) {  // Edited, or wearing our textures now (a part with only paint)
    if (anyEdit(g_edits[keyOf(o)])) return true;
    auto sh = g_shown.find(keyOf(o));
    if (sh != g_shown.end() && sh->second.base) return true;
    if (!o.powered) return false;
    const std::string pk = partKey(o) + kPoweredTail;
    auto pe = g_edits.find(pk);
    auto ps = g_shown.find(pk);
    return (pe != g_edits.end() && anyEdit(pe->second)) || (ps != g_shown.end() && ps->second.base);
  }
  // The live copy for a material name of the shown slot. That's the name's color material in the slot's table,
  // worn by a target as one of our edited copies, or an effect's own copy of a part's material, given the part's
  // edited textures.
  std::map<std::string, bool> g_table_has;
  std::map<UObject*, std::pair<std::string, std::string>> g_tpl_slot;
  bool tableHasName(const std::string& chr, const std::string& color, const std::string& name) {
    const std::string key = chr + "/" + color + "/" + name;
    const auto known = g_table_has.find(key);
    if (known != g_table_has.end()) return known->second;
    const std::wstring path = materialDir(chr, color) + L"/PTCColorAndMaterial.PTCColorAndMaterial";
    UObject* asset = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, path.c_str());
    struct E { FName name; UArr mats; };
    struct A { E* data; int32_t num, max; };
    auto* table = asset ? asset->GetValuePtrByPropertyNameInChain<A>(STR("MaterialTable")) : nullptr;
    bool has = false;
    for (int i = 0; table && i < table->num && i < 64 && !has; i++) has = narrow(table->data[i].name.ToString()) == name;
    return g_table_has[key] = has;
  }
  UObject* liveForName(const std::string& name, const std::string& chr, const std::string& color) {
    const Target slot_of{nullptr, chr, color};
    const Target* t = &slot_of;
    const std::wstring path = materialDir(t->chr, t->color) + L"/PTCColorAndMaterial.PTCColorAndMaterial";
    UObject* asset = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, path.c_str());
    struct E { FName name; UArr mats; };
    struct A { E* data; int32_t num, max; };
    auto* table = asset ? asset->GetValuePtrByPropertyNameInChain<A>(STR("MaterialTable")) : nullptr;
    static std::set<std::string> said;
    if (said.insert(chr + "/" + color + "/" + name).second) {
      std::string rows;
      for (int i = 0; table && i < table->num && i < 64; i++)
        rows += " " + narrow(table->data[i].name.ToString()) + "=" + (table->data[i].mats.num > 0 && table->data[i].mats.data[0] ? narrow(table->data[i].mats.data[0]->GetFullName()) : std::string("-"));
      COMBO_LOG("smear: looking up " + name + " in " + narrow(path) + (asset ? "" : " (not loaded)") + ":" + rows);
    }
    for (int i = 0; table && i < table->num && i < 64; i++) {
      if (narrow(table->data[i].name.ToString()) != name || table->data[i].mats.num < 1) continue;
      UObject* mic = table->data[i].mats.data[0];
      for (const Target& o : g_targets)
        if (o.chr == t->chr && o.color == t->color && wearsOurs(o))  // Unedited parts keep the game's own material
          for (UObject* mid : o.mids) {
            std::string n, k;
            if ((colorSource(mid, n, k) == mic || (o.fx_only && parentOf(mid) == mic)) && mid != mic) return mid;
          }
      if (!mic) continue;
      for (const Target& o : g_targets)  // Not a part's own. Is it an effect's copy drawn from a part's texture?
        if (o.chr == t->chr && o.color == t->color && wearsOurs(o))
          if (UObject* c = effCopyFor(mic, o)) return c;
    }
    return nullptr;
  }
  // The effect components made since the last update that the game's effect pool owns (those last the fight).
  // Taken every update, used or not, because older ones may be gone (that crashed once).
  std::vector<Kept> takeNewEffects() {
    if (!g_psc_class) g_psc_class = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.ParticleSystemComponent"));
    std::vector<Kept> fresh;  // Only the pool's, filtered and recorded when they were made
    { std::lock_guard<std::mutex> lk(g_smear_new_m); fresh.swap(g_smear_new); }
    return fresh;
  }
  // Whose effect it is, meaning the fighter its component hangs from, if any. Only effects of the shown part's
  // fighter take ours, or of another fighter of the same character in the same color (the same edits). One that
  // can't be told takes ours unless the same character is on stage in another color (a mirror match).
  const Target* smearSlot(UObject* psc, UObject* tpl, const std::vector<std::pair<int, std::string>>& named) {
    static std::ptrdiff_t att = -1;
    if (att < 0) {
      auto* a = psc->GetValuePtrByPropertyNameInChain<UObject*>(STR("AttachParent"));
      att = a ? reinterpret_cast<uint8_t*>(a) - reinterpret_cast<uint8_t*>(psc) : 0;
    }
    UObject* owner = nullptr;
    UObject* c = psc;
    for (int depth = 0; att > 0 && c && !owner && depth < 16; depth++) {
      UObject* parent = *reinterpret_cast<UObject**>(reinterpret_cast<uint8_t*>(c) + att);
      if (!parent) break;
      if (std::find(g_pawns.begin(), g_pawns.end(), parent->GetOuterPrivate()) != g_pawns.end()) owner = parent->GetOuterPrivate();
      c = parent;
    }
    static std::set<UObject*> said;  // Which fighter each effect belongs to
    if (said.insert(tpl).second) COMBO_LOG("smear: " + narrow(tpl->GetName()) + " hangs from " + (owner ? narrow(owner->GetName()) : std::string("no fighter")));
    if (owner) {
      for (const Target& o : g_targets)
        for (UObject* comp : o.comps)
          if (comp->GetOuterPrivate() == owner) return &o;
      return nullptr;
    }
    auto known = g_tpl_slot.find(tpl);
    if (known == g_tpl_slot.end()) {
      const Target* found = nullptr;
      bool two = false;
      for (const Target& o : g_targets) {
        if (found && found->chr == o.chr && found->color == o.color) continue;
        bool has = false;
        for (const auto& [e, n] : named) has = has || tableHasName(o.chr, o.color, n);
        if (!has) continue;
        if (found) { two = true; break; }
        found = &o;
      }
      known = g_tpl_slot.emplace(tpl, found && !two ? std::make_pair(found->chr, found->color) : std::pair<std::string, std::string>()).first;
    }
    if (known->second.first.empty()) return nullptr;
    for (const Target& o : g_targets)
      if (o.chr == known->second.first && o.color == known->second.second) return &o;
    return nullptr;
  }
  void undress(UObject* psc, const Smeared& d) {  // Puts back what it had. If that's gone since, the template's own, by setting no override.
    for (const auto& [e, prev] : d.prev) setEmitterMaterial(psc, e, prev.alive() ? prev.obj : nullptr);
  }
  void dressSmears() {  // Each update (before and after the game's), effects asking for our materials get the live copies
    Timed timed{g_time.smear};
    if (g_smear_tick++ % 60 == 0) g_smear_stale = true;  // Look the names up again now and then, it's cheap
    if (!g_smear_scanned) {  // the pool, once per fight (new ones come from the creation hook)
      g_smear_scanned = true;
      std::vector<UObject*> all;
      allOf(STR("ParticleSystemComponent"), all);
      if (!g_pool_last_fight.empty()) {
        const size_t alive = static_cast<size_t>(std::count_if(g_pool_last_fight.begin(), g_pool_last_fight.end(), [](const Kept& k) { return k.alive(); }));
        COMBO_LOG("smear: " + std::to_string(alive) + " of the last fight's " + std::to_string(g_pool_last_fight.size()) + " pooled effect components are still alive");
        if (alive == 0 && !g_mat_retired.empty()) {  // Its effects are gone, and with them anything drawing with our old copies
          COMBO_LOG("color editor: " + std::to_string(g_mat_retired.size()) + " old effect material copies let go (their effects are gone)");
          for (UObject* m : g_mat_retired) unrootOne(m);
          g_mat_retired.clear();
        }
        g_pool_last_fight.clear();
      }
      g_smear_pool.clear();
      std::set<std::string> outers;
      for (UObject* psc : all) {
        UObject* outer = psc->GetOuterPrivate();
        const std::string oc = outer && outer->GetClassPrivate() ? narrow(outer->GetClassPrivate()->GetName()) : std::string("none");
        outers.insert(oc);
        if (oc.find("PSCManager") != std::string::npos && narrow(outer->GetName()).rfind("Default__", 0) != 0) g_smear_pool.push_back(keep(psc));
      }
      for (auto it = g_smeared.begin(); it != g_smeared.end();)  // Gone from the pool, so forgotten and not touched
        it = std::any_of(g_smear_pool.begin(), g_smear_pool.end(), [&](const Kept& k) { return k.obj == it->first; }) ? std::next(it) : g_smeared.erase(it);
      matForgetGone();
      static size_t logged = static_cast<size_t>(-1);
      if (logged == static_cast<size_t>(-1)) {
        logged = g_smear_pool.size();
        std::string o;
        for (const auto& x : outers) o += " " + x;
        COMBO_LOG("smear: " + std::to_string(all.size()) + " effect components, " + std::to_string(g_smear_pool.size()) + " pooled; owners:" + o);
      }
    }
    {  // If a fighter's materials or meshes are gone since they were found, nothing is dressed until they're found again
      bool gone = false;
      for (const Target& t : g_targets) {
        if (t.items.size() != t.mids.size() + t.comps.size()) continue;  // Not from a find, so left as it was
        for (size_t i = 0; i < t.items.size() && !gone; i++) {
          UObject* o = i < t.mids.size() ? t.mids[i] : t.comps[i - t.mids.size()];
          gone = o && !Kept{o, t.items[i]}.alive();
        }
        if (gone) break;
      }
      if (gone) {
        g_smear_stale = true;
        if (!g_hidden.empty() || !g_hid.empty())
          for (const Kept& k : g_smear_pool) {
            if (!k.alive()) continue;
            auto** tp = k.obj->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
            hideTick(k.obj, tp ? *tp : nullptr);
          }
        return;
      }
    }
    for (const Kept& k : takeNewEffects())
      if (std::none_of(g_smear_pool.begin(), g_smear_pool.end(), [&](const Kept& p) { return p.obj == k.obj; })) g_smear_pool.push_back(k);
    fxDiagScan();
    if (g_smear_stale) { g_smear_live.clear(); g_table_has.clear(); g_tpl_slot.clear(); g_smear_stale = false; }
    g_smear_pool.erase(std::remove_if(g_smear_pool.begin(), g_smear_pool.end(), [](const Kept& k) {
                         if (k.alive()) return false;
                         g_smeared.erase(k.obj);  // Destroyed, so forgotten without being read
                         matForgetComponent(k.obj);
                         g_hid.erase(k.obj);
                         return true;
                       }),
                       g_smear_pool.end());
    for (const Kept& k : g_smear_pool) {
      UObject* psc = k.obj;
      static std::ptrdiff_t tpl_off = -1, em_off = -1;  // the properties' offsets, found once (same class every time)
      if (tpl_off < 0) {
        auto* t0 = psc->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
        auto* e0 = psc->GetValuePtrByPropertyNameInChain<UArr>(STR("EmitterMaterials"));
        if (!t0 || !e0) continue;
        tpl_off = reinterpret_cast<uint8_t*>(t0) - reinterpret_cast<uint8_t*>(psc);
        em_off = reinterpret_cast<uint8_t*>(e0) - reinterpret_cast<uint8_t*>(psc);
      }
      UObject* tpl = *reinterpret_cast<UObject**>(reinterpret_cast<uint8_t*>(psc) + tpl_off);
      auto was = g_smeared.find(psc);
      if (was != g_smeared.end() && was->second.tpl != tpl) {  // Reused for another effect, so put back what it had
        undress(psc, was->second);
        g_smeared.erase(was);
      }
      hideTick(psc, tpl);
      matDress(psc, tpl, em_off);
      directDress(psc, tpl, em_off);
      spikeDress(psc,tpl);
      if (!tpl) continue;
      const auto& named = namedMaterials(tpl);
      if (named.empty()) continue;
      const Target* slot = smearSlot(psc, tpl, named);
      if (!slot) {
        auto d = g_smeared.find(psc);
        if (d != g_smeared.end()) { undress(psc, d->second); g_smeared.erase(d); }
        continue;
      }
      const std::string slot_key = slot->chr + "/" + slot->color + "/";
      if (auto other = g_smeared.find(psc); other != g_smeared.end() && other->second.slot != slot_key) {
        undress(psc, other->second);
        g_smeared.erase(other);
      }
      UObject* m = nullptr;
      for (const auto& [e, n] : named) {
        const std::string lk = slot_key + n;
        if (!g_smear_live.count(lk)) {
          g_smear_live[lk] = keep(liveForName(n, slot->chr, slot->color));
          static std::set<std::string> said;
          const std::string line = lk + " -> " + (g_smear_live[lk].obj ? narrow(g_smear_live[lk].obj->GetName()) : std::string("nothing (no edited material for it)"));
          if (said.insert(line).second) COMBO_LOG("smear: " + line);
        }
        if (g_smear_live[lk].alive()) m = g_smear_live[lk].obj;
      }
      auto cur = g_smeared.find(psc);
      if (!m) {  // Nothing edited now, so put back what it had
        if (cur != g_smeared.end()) { undress(psc, cur->second); g_smeared.erase(cur); }
        continue;
      }
      auto* em = reinterpret_cast<UArr*>(reinterpret_cast<uint8_t*>(psc) + em_off);
      if (cur == g_smeared.end()) {
        Smeared d;
        d.tpl = tpl;
        d.slot = slot_key;
        for (const auto& [e, n] : named) d.prev.push_back({e, keep(em && e < em->num ? em->data[e] : nullptr)});
        cur = g_smeared.emplace(psc, d).first;
      }
      for (const auto& [e, n] : named) {
        const Kept& lv = g_smear_live[slot_key + n];
        UObject* want = lv.alive() ? lv.obj : nullptr;
        if (want && (!em || em->num <= e || em->data[e] != want)) {
          setEmitterMaterial(psc, e, want);
          auto* after = psc->GetValuePtrByPropertyNameInChain<UArr>(STR("EmitterMaterials"));
          static std::set<UObject*> said;
          if (said.insert(psc).second)
            COMBO_LOG("smear: set " + narrow(want->GetName()) + " on " + narrow(psc->GetName()) + " (" + narrow(tpl->GetName()) + ") emitter " + std::to_string(e) +
                      ": EmitterMaterials now " + (after && e < after->num && after->data[e] == want ? "holds it" : "does NOT hold it"));
        }
      }
    }
  }
  void undressSmears() {  // Puts back what each had on every component still alive (the fight is ending)
    for (const Kept& k : g_smear_pool) {
      auto it = g_smeared.find(k.obj);
      if (it != g_smeared.end() && k.alive()) undress(k.obj, it->second);
    }
    matUndressAll();
    hideShowAll(false);  // Effects hidden by name are hidden again when they're dressed next
    g_smeared.clear();
    g_smear_pool.clear();
    g_smear_live.clear();
  }

  // ---- Captured effects. The effects that play during a capture (from the effect pool) have every color module
  // listed, editable like the slot's effect colors (each RGB keeps its total). Kept on disk per color slot by the
  // effect's path, and put on while that slot is the one shown. The game's values go back when the fight stops or
  // another slot is shown.
  struct CapColor {
    std::string effect, path, label;  // effect name, its object path (to find it again), "#3 color over life"
    int index = 0;                    // the module's place in the effect (emitter * 100 + module)
    Kept module;
    const TCHAR* prop = nullptr;
    std::vector<float> orig;
    float rgb[3] = {1, 1, 1};
    bool edited = false;
  };
  std::vector<CapColor> g_cap;
  // Rows can go from the middle. A request names a row by its place in the list the menu showed, so each carries
  // the list's version and one from an older list is dropped.
  uint32_t g_cap_gen = 0;
  // An effect material's color parameter (noise_color...). Saved in g_cap_saved as "material path<tab>@parameter".
  struct MatColor { std::string effect, label, path, param; Kept mic; float orig[4] = {}; float rgb[3] = {1, 1, 1}; bool edited = false; };
  std::vector<MatColor> g_matc;
  std::map<UObject*, UObject*> g_mat_mid;  // material -> our live copy (only materials with an edit)
  std::set<std::string> g_mat_done;        // saved keys put on a copy
  bool capHolds(UObject* module) { return std::any_of(g_cap.begin(), g_cap.end(), [&](const CapColor& c) { return c.module.obj == module; }); }
  std::set<UObject*> g_cap_tpls;     // effects seen during this capture
  std::set<std::string> g_cap_names; // their names, taken while they're alive (for the log)
  std::set<UObject*> g_cap_checked;  // effects looked at for saved colors (each once)
  std::vector<std::pair<std::string, std::string>> g_cap_named;  // (effect, palette color it takes by name)
  Clock::time_point g_cap_until;
  std::string g_cap_slot;             // the slot ("SOL/Color08") whose saved captures were applied
  std::vector<std::string> g_cap_queue;
  std::string g_cap_queue_slot;
  bool g_cap_unsaved = false;         // g_cap_slot's captured colors changed. Other slots' unsaved ones are staged (g_cap_restore)
  bool g_cap_touched = false;
  std::map<std::string, std::array<float, 3>> g_cap_saved;  // "path\tindex" -> rgb, for g_cap_slot
  std::string chrOf(const std::string& slot) { return slot.substr(0, slot.find('/')); }
  std::string colorOf(const std::string& slot) { return slot.find('/') == std::string::npos ? std::string() : slot.substr(slot.find('/') + 1); }
  std::filesystem::path capFile(const std::string& slot) { return mod_projects::colors(g_dir) / chrOf(slot) / (colorOf(slot) + "_captured.txt"); }
  // Keep one checkpoint for the active slot. Only compare on history steps,
  // never on the per-frame picker path. A recovery is not a saved checkpoint.
  decltype(g_cap_saved) g_cap_checkpoint;
  std::string g_cap_checkpoint_slot;
  void capCheckpoint() {
    g_cap_checkpoint = g_cap_saved;
    g_cap_checkpoint_slot = g_cap_slot;
  }
  // Keep in-memory copies until Save succeeds, including when recovery is locked.
  std::map<std::string,decltype(g_cap_saved)> g_cap_staged, g_cap_staged_base;
  std::map<std::string, std::filesystem::path>& capRestorePaths();
  bool& capUnsavedFlag();
  void capLoad(const std::string& slot) {
    g_cap_slot = slot;
    g_cap_saved.clear();
    {  // The old format had one file for every slot of the character. It's set aside, not put on any slot.
      std::error_code ec;
      const std::filesystem::path old = mod_projects::colors(g_dir) / chrOf(slot) / "effects_shared.txt";
      std::filesystem::path aside = old;
      aside += ".old";
      if (std::filesystem::exists(old, ec) && !std::filesystem::exists(aside, ec)) {
        std::filesystem::rename(old, aside, ec);
        COMBO_LOG("color editor: " + chrOf(slot) + "'s effects_shared.txt (every slot's captured colors) set aside: they're per slot now");
      }
    }
    auto& staged=capRestorePaths();
    auto st=staged.find(slot);
    const bool recovered=st!=staged.end();
    g_cap_checkpoint_slot.clear();
    capUnsavedFlag()=false;
    if (auto mem=g_cap_staged.find(slot); mem!=g_cap_staged.end()) {
      g_cap_saved=std::move(mem->second);
      g_cap_staged.erase(mem);
      if (auto cp=g_cap_staged_base.find(slot); cp!=g_cap_staged_base.end()) {
        g_cap_checkpoint=std::move(cp->second);
        g_cap_checkpoint_slot=slot;
        g_cap_staged_base.erase(cp);
      }
      staged.erase(slot);
      capUnsavedFlag()=true;
      return;
    }
    if (!effect_reset::loadRows(recovered?st->second:capFile(slot),true,!recovered,g_cap_saved)) {
      g_cap_unread.insert(slot);
      g_status="Could not read this color's captured effects. Its file was kept.";
      return;
    }
    g_cap_unread.erase(slot);
    if (!recovered) capCheckpoint();
    else { staged.erase(st); capUnsavedFlag()=true; }
  }
  void capApply(CapColor& c) {
    if (!c.module.alive()) return;
    const std::vector<float> out = ratioed(c.orig, c.rgb);
    distWrite(fxDist(c.module.obj, c.prop), c.orig, c.edited ? out.data() : c.orig.data());
  }
  bool isMatInstance(UObject* m);
  const std::vector<Kept>& madeFrom(UObject* mic);
  // A temporary emitter sample never enters the saved values or the undo stack.
  // Restore before processing any edit, save, capture or target change.
  struct EmitterSample {
    Kept module;
    const TCHAR* prop = nullptr;
    std::vector<float> before, tint;
  } g_emitter_sample;
  struct PreviewRequest { int row = -1; uint32_t gen = 0; Clock::time_point until{}; } g_preview_request;  // under g_m
  void endEmitterSample() {
    auto& s = g_emitter_sample;
    if (!s.module.obj) return;
    if (s.module.alive()) {
      uint8_t* d = fxDist(s.module.obj, s.prop);
      if (d && distCount(d) + 6 == static_cast<int>(s.tint.size()) && distRead(d) == s.tint)
        distWrite(d, s.before, s.before.data());
    }
    s = {};
  }
  void beginEmitterSample() {
    if (!g_open || g_probe.on || g_cap_slot.empty() || !target() || g_cap_slot != target()->chr + "/" + target()->color) return;
    PreviewRequest r;
    { std::lock_guard<std::mutex> lock(g_m); r = g_preview_request; }
    if (r.row < 0 || r.gen != g_cap_gen || Clock::now() >= r.until || static_cast<size_t>(r.row) >= g_cap.size()) return;
    const auto& c = g_cap[static_cast<size_t>(r.row)];
    if (!c.module.alive()) return;
    auto* d = fxDist(c.module.obj, c.prop);
    if (!d || distCount(d) + 6 != static_cast<int>(c.orig.size())) return;
    auto before = distRead(d);
    if (before.size() != c.orig.size()) return;
    const float green[] = {0, 1, 0}, pink[] = {1, 0, 1};
    g_emitter_sample = {c.module, c.prop, std::move(before), ratioed(c.orig, c.rgb[1] > 0.6f ? pink : green)};
    distWrite(d, c.orig, g_emitter_sample.tint.data());
  }
  void capRestore() {  // Puts the game's values back on every live module, then lets go
    stopSpike();
    endEmitterSample();
    for (CapColor& c : g_cap)
      if (c.edited && c.module.alive()) distWrite(fxDist(c.module.obj, c.prop), c.orig, c.orig.data());
    for (const auto& [k, c] : g_cap_saved) {  // An edited material color was on the game's own copies too, so theirs go back. Once, when the slot is let go.
      if (g_cap_slot.empty()) break;
      const size_t at = k.find("\t@");
      if (at == std::string::npos) continue;
      UObject* mic = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, wide(k.substr(0, at)).c_str());
      float orig[4] = {};
      if (!isMatInstance(mic) || !effDefault(mic, k.substr(at + 2), orig)) continue;
      const std::string param = k.substr(at + 2);
      if (param.rfind("tex:", 0) == 0) {
        UObject* game = chainTexture(mic, param.c_str() + 4);
        for (const Kept& m : madeFrom(mic))
          if (game && m.alive()) setTexture(m.obj, wide(param.substr(4)).c_str(), game);
        continue;
      }
      for (const Kept& m : madeFrom(mic))
        if (m.alive()) setVector(m.obj, wide(param).c_str(), orig);
    }
    g_cap.clear();
    g_cap_gen++;
    matForget();
    g_cap_tpls.clear();
    g_cap_names.clear();
    g_cap_checked.clear();
    g_cap_named.clear();
    g_cap_until = Clock::time_point{};
  }
  // A by-name module's own ColorOverLife stays empty. When the effect loads, the game copies the palette color into
  // the emitter's ColorOverLife beside it. That module is the color's copy whatever it holds now (an older edit can
  // be on it), so it's found by where it sits, not by its values. Its game values are the palette's.
  UObject* systemOf(UObject* m) {
    for (int depth = 0; m && depth < 6; depth++, m = m->GetOuterPrivate())
      if (m->GetClassPrivate() && narrow(m->GetClassPrivate()->GetName()) == "ParticleSystem") return m;
    return nullptr;
  }
  int takeByName(UObject* ps) {
    int n = 0;
    auto* emitters = ps ? ps->GetValuePtrByPropertyNameInChain<UArr>(STR("Emitters")) : nullptr;
    for (int e = 0; emitters && e < emitters->num && e < 64; e++) {
      UObject* em = emitters->data[e];
      auto* lods = em ? em->GetValuePtrByPropertyNameInChain<UArr>(STR("LODLevels")) : nullptr;
      if (!lods || lods->num < 1 || !lods->data[0]) continue;
      auto* mods = lods->data[0]->GetValuePtrByPropertyNameInChain<UArr>(STR("Modules"));
      if (!mods) continue;
      std::string pattern;
      for (int mi = 0; mi < mods->num && mi < 64 && pattern.empty(); mi++) pattern = fxPattern(mods->data[mi]);
      if (pattern.empty()) continue;
      auto f = std::find_if(fxList().begin(), fxList().end(), [&](const FxColor& x) { return x.label == pattern; });
      if (f == fxList().end()) continue;
      int at = -1, count = 0;  // The emitter's one ColorOverLife. With two, which one it copies into isn't known.
      for (int mi = 0; mi < mods->num && mi < 64; mi++) {
        UObject* mod = mods->data[mi];
        if (!mod || !mod->GetClassPrivate() || narrow(mod->GetClassPrivate()->GetName()) != "ParticleModuleColorOverLife") continue;
        count++;
        at = mi;
      }
      if (count != 1) continue;
      UObject* mod = mods->data[at];
      uint8_t* d = fxDist(mod);
      if (!d) continue;
      FArr* v = reinterpret_cast<FArr*>(d + 8);
      if (static_cast<size_t>(v->num) + 6 != f->orig.size()) continue;
      if (std::any_of(g_fx_slots.begin(), g_fx_slots.end(), [&](const auto& kv) {  // Already any slot's, since effects are shared, a mirror's other slot too
            return std::any_of(kv.second.list.begin(), kv.second.list.end(), [&](const FxColor& x) {
              return std::any_of(x.copies.begin(), x.copies.end(), [&](const FxCopy& c) { return c.module == mod; });
            });
          }))
        continue;
      {  // Your own color on this emitter (a saved captured row) stays yours. The palette doesn't take it over.
        const std::string ckey = narrow(ps->GetPathName()) + "\t" + std::to_string(e * 100 + at);
        if (g_cap_saved.count(ckey)) continue;
      }
      {  // An unedited captured row on it goes, since the palette color is what sets it
        const size_t before = g_cap.size();
        g_cap.erase(std::remove_if(g_cap.begin(), g_cap.end(), [&](const CapColor& c) { return c.module.obj == mod; }), g_cap.end());
        if (g_cap.size() != before) g_cap_gen++;
        if (g_cap_saved.erase(narrow(ps->GetPathName()) + "\t" + std::to_string(e * 100 + at)) || g_cap.size() != before) { capUnsavedFlag() = true; g_view_dirty = true; }
      }
      f->copies.push_back({mod, STR("ColorOverLife"), f->orig, keep(mod), narrow(ps->GetName())});
      f->copies.back().named = true;
      const FxCopy& c = f->copies.back();
      const float* rgb = f->edited ? f->rgb : nullptr;
      const std::vector<float> co = rgb ? fxRatioed(c.orig, rgb) : c.orig;
      distWrite(d, c.orig, co.data());
      COMBO_LOG("color editor: " + narrow(ps->GetName()) + " emitter " + std::to_string(e + 1) + " takes " + pattern + " by name" + (rgb ? ": your color on it" : ""));
      n++;
    }
    return n;
  }
  void takeAllByName(const std::string& pattern) {  // every loaded effect taking this color (or any, "")
    std::vector<UObject*> named;
    allOf(STR("REDParticleModuleColorByName"), named);
    std::set<UObject*> systems;
    for (UObject* m : named)
      if (keep(m).alive() && (pattern.empty() || fxPattern(m) == pattern))
        if (UObject* ps = systemOf(m); ps && keep(ps).alive()) systems.insert(ps);
    for (UObject* ps : systems) takeByName(ps);
  }
  // ---- Effect material colors. An emitter's material is its mesh material module's (all one), else the required
  // module's. Only material instances count, since an instance's own parameters are what's listed and changed.
  bool isMatInstance(UObject* m) {
    return m && m->GetClassPrivate() && narrow(m->GetClassPrivate()->GetName()).find("MaterialInstance") != std::string::npos && !isDynamic(m);
  }
  std::map<UObject*, std::vector<std::pair<int, UObject*>>> g_tpl_mats;  // template -> (emitter, material)
  const std::vector<std::pair<int, UObject*>>& emitterMats(UObject* tpl) {
    auto it = g_tpl_mats.find(tpl);
    if (it != g_tpl_mats.end()) return it->second;
    std::vector<std::pair<int, UObject*>> out;
    auto* emitters = tpl->GetValuePtrByPropertyNameInChain<UArr>(STR("Emitters"));
    for (int e = 0; emitters && e < emitters->num && e < 64; e++) {
      UObject* em = emitters->data[e];
      auto* lods = em ? em->GetValuePtrByPropertyNameInChain<UArr>(STR("LODLevels")) : nullptr;
      if (!lods || lods->num < 1 || !lods->data[0]) continue;
      UObject* mat = nullptr;
      bool mesh = false, mixed = false;
      auto* mods = lods->data[0]->GetValuePtrByPropertyNameInChain<UArr>(STR("Modules"));
      for (int m = 0; mods && m < mods->num && m < 64; m++) {
        UObject* mod = mods->data[m];
        if (!mod || !mod->GetClassPrivate()) continue;
        const std::string cls = narrow(mod->GetClassPrivate()->GetName());
        if (cls == "REDParticleModuleMaterialByName") { mixed = true; break; }  // A smear's, set there
        if (cls != "ParticleModuleMeshMaterial") continue;
        mesh = true;
        if (auto* mm = mod->GetValuePtrByPropertyNameInChain<UArr>(STR("MeshMaterials")))
          for (int i = 0; i < mm->num && i < 16; i++) {
            if (mat && mm->data[i] != mat) mixed = true;
            mat = mm->data[i];
          }
      }
      if (mixed) continue;
      if (!mesh)
        if (auto** rq = lods->data[0]->GetValuePtrByPropertyNameInChain<UObject*>(STR("RequiredModule")); rq && *rq)
          if (auto** m = (*rq)->GetValuePtrByPropertyNameInChain<UObject*>(STR("Material"))) mat = *m;
      if (isMatInstance(mat)) out.push_back({e, mat});
    }
    return g_tpl_mats[tpl] = out;
  }
  struct FxBaseColor { std::string param; std::array<float, 4> value; };
  std::map<std::string, std::vector<FxBaseColor>> g_fxbase;
  const std::vector<FxBaseColor>* fxBaseColors(UObject* m) {
    static bool read = false;
    if (!read) {
      read = true;
      std::ifstream f(g_dir / "atlas" / "fxmatcolors.txt");
      std::string line;
      while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t t1 = line.find('\t'), t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
        if (t1 == std::string::npos || t2 == std::string::npos || t1 == 0 || t2 == t1 + 1) continue;
        FxBaseColor c;
        c.param = line.substr(t1 + 1, t2 - t1 - 1);
        std::istringstream v(line.substr(t2 + 1));
        if (!(v >> c.value[0] >> c.value[1] >> c.value[2] >> c.value[3])) continue;
        std::string key = line.substr(0, t1);
        for (auto& ch : key) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        g_fxbase[key].push_back(c);
      }
      COMBO_LOG("color editor: " + std::to_string(g_fxbase.size()) + " base materials in the table of effect color values (atlas/fxmatcolors.txt)");
    }
    if (g_fxbase.empty() || !m) return nullptr;
    UObject* b = m;
    for (int depth = 0; depth < 8 && b && (isDynamic(b) || isMatInstance(b)); depth++) b = parentOf(b);
    if (!b) return nullptr;
    std::string key = narrow(b->GetPathName());
    const size_t dot = key.rfind('.');
    if (dot != std::string::npos) key.resize(dot);
    for (auto& ch : key) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const auto it = g_fxbase.find(key);
    return it == g_fxbase.end() ? nullptr : &it->second;
  }
  bool fxBaseDefault(UObject* m, const std::string& name, float out[4]) {
    const std::vector<FxBaseColor>* l = fxBaseColors(m);
    if (!l) return false;
    for (const FxBaseColor& c : *l)
      if (_stricmp(c.param.c_str(), name.c_str()) == 0) { std::memcpy(out, c.value.data(), sizeof(float) * 4); return true; }
    return false;
  }
  struct FxPic { std::string param, tex; std::array<float, 3> color; };
  std::map<std::string, std::vector<FxPic>> g_fxpics;
  const std::string kFxPicParam = "tex:";
  bool isFxPicParam(const std::string& p) { return p.rfind(kFxPicParam, 0) == 0; }
  std::string fxPicLabel(const std::string& p) { return isFxPicParam(p) ? "picture " + p.substr(kFxPicParam.size()) : p; }
  const std::vector<FxPic>* fxPicsOfPackage(std::string pkg) {
    static bool read = false;
    if (!read) {
      read = true;
      std::ifstream f(g_dir / "atlas" / "fxpictures.txt");
      std::string line;
      size_t rows = 0;
      while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t t1 = line.find('\t'), t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1), t3 = t2 == std::string::npos ? t2 : line.find('\t', t2 + 1);
        if (t3 == std::string::npos || t1 == 0 || t2 == t1 + 1 || t3 == t2 + 1) continue;
        FxPic c;
        c.param = line.substr(t1 + 1, t2 - t1 - 1);
        c.tex = line.substr(t2 + 1, t3 - t2 - 1);
        std::istringstream v(line.substr(t3 + 1));
        if (!(v >> c.color[0] >> c.color[1] >> c.color[2])) continue;
        std::string key = line.substr(0, t1);
        for (auto& ch : key) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        g_fxpics[key].push_back(c);
        rows++;
      }
      COMBO_LOG("color editor: " + std::to_string(rows) + " colored pictures on " + std::to_string(g_fxpics.size()) + " effect materials in the table of effect pictures (atlas/fxpictures.txt)");
    }
    for (auto& ch : pkg) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const auto it = g_fxpics.find(pkg);
    return it == g_fxpics.end() ? nullptr : &it->second;
  }
  const FxPic* fxPicOfPackage(const std::string& pkg, const std::string& raw) {
    if (const std::vector<FxPic>* l = fxPicsOfPackage(pkg))
      for (const FxPic& c : *l)
        if (_stricmp(c.param.c_str(), raw.c_str()) == 0) return &c;
    return nullptr;
  }
  std::string fxPicPackage(UObject* m) {
    for (int depth = 0; depth < 8 && m && isDynamic(m); depth++) m = parentOf(m);
    if (!m) return {};
    std::string key = narrow(m->GetPathName());
    const size_t dot = key.rfind('.');
    if (dot != std::string::npos) key.resize(dot);
    return key;
  }
  const std::vector<FxPic>* fxPics(UObject* m) {
    const std::string pkg = fxPicPackage(m);
    return pkg.empty() ? nullptr : fxPicsOfPackage(pkg);
  }
  const FxPic* fxPicOf(UObject* m, const std::string& raw) {
    const std::string pkg = fxPicPackage(m);
    return pkg.empty() ? nullptr : fxPicOfPackage(pkg, raw);
  }
  Image fxPicTinted(const Image& src, const float rgb[3]) {
    Image o = src;
    const float t[3] = {std::clamp(rgb[0], 0.0f, 1.0f), std::clamp(rgb[1], 0.0f, 1.0f), std::clamp(rgb[2], 0.0f, 1.0f)};
    for (size_t q = 0; q + 3 < o.px.size(); q += 4) {
      uint8_t* c = &o.px[q];
      const int mx = (std::max)({c[0], c[1], c[2]}), mn = (std::min)({c[0], c[1], c[2]});
      if (mx == 0 || mx == mn) continue;
      const float s = static_cast<float>(mx - mn) / static_cast<float>(mx);
      for (int i = 0; i < 3; i++) c[i] = static_cast<uint8_t>(std::clamp(std::lround(static_cast<float>(mx) * (1.0f + s * (t[i] - 1.0f))), 0L, 255L));
    }
    return o;
  }
  Image fxPicHalved(const Image& s) {
    Image o;
    o.w = (std::max)(1, s.w / 2);
    o.h = (std::max)(1, s.h / 2);
    o.px.resize(static_cast<size_t>(o.w) * o.h * 4);
    for (int y = 0; y < o.h; y++)
      for (int x = 0; x < o.w; x++)
        for (int k = 0; k < 4; k++) {
          int sum = 0;
          for (int dy = 0; dy < 2; dy++)
            for (int dx = 0; dx < 2; dx++) sum += s.px[(static_cast<size_t>((std::min)(s.h - 1, y * 2 + dy)) * s.w + (std::min)(s.w - 1, x * 2 + dx)) * 4 + k];
          o.px[(static_cast<size_t>(y) * o.w + x) * 4 + k] = static_cast<uint8_t>((sum + 2) / 4);
        }
    return o;
  }
  std::wstring gameFile(const std::string& pkg, const char* ext);
  bool texImage(bake::Texture& t, Image& out, std::string& why) {
    if (t.mips.empty() && !t.parse(why)) return false;
    if (t.mips.empty()) { why = "it has no mips"; return false; }
    const bake::Mip& m = t.mips[0];
    const int bw = (m.w + 3) / 4, bh = (m.h + 3) / 4, bb = bake::blockBytes(t.format);
    const bake::Bytes& from = m.inline_ ? t.uexp : t.ubulk;
    const uint8_t* data = t.mipData(0);
    const size_t need = static_cast<size_t>(bw) * bh * bb;
    if (from.empty() || data < from.data() || static_cast<size_t>(data - from.data()) + need > from.size()) { why = "its biggest mip isn't in its files"; return false; }
    out.w = m.w;
    out.h = m.h;
    out.px.assign(static_cast<size_t>(m.w) * m.h * 4, 0);
    for (int by = 0; by < bh; by++)
      for (int bx = 0; bx < bw; bx++) {
        uint8_t px[64];
        if (!bake::decodeBlock(t.format, data + (static_cast<size_t>(by) * bw + bx) * bb, px)) { why = "it's stored in a block format the editor can't read"; return false; }
        for (int y = 0; y < 4 && by * 4 + y < m.h; y++)
          for (int x = 0; x < 4 && bx * 4 + x < m.w; x++) std::memcpy(&out.px[(static_cast<size_t>(by * 4 + y) * m.w + bx * 4 + x) * 4], px + (y * 4 + x) * 4, 4);
      }
    return true;
  }
  struct FxPicLive { std::string key, want; UObject* tex = nullptr; Clock::time_point want_since; };
  struct FxPicSrc { std::shared_ptr<Image> img; bool failed = false; Clock::time_point failed_at; };
  std::set<std::string> g_fxpic_retry;
  Clock::time_point g_fxpic_built;
  std::map<std::string, FxPicLive> g_fxpic_live;
  std::map<std::string, FxPicSrc> g_fxpic_src;
  void fxPicDrop(const std::string& owner) {
    auto it = g_fxpic_live.find(owner);
    if (it == g_fxpic_live.end()) return;
    if (it->second.tex) unrootOne(it->second.tex);
    g_fxpic_live.erase(it);
  }
  void fxPicDropAll() {
    for (auto& [k, l] : g_fxpic_live)
      if (l.tex) unrootOne(l.tex);
    g_fxpic_live.clear();
    g_fxpic_retry.clear();
  }
  UObject* fxPicTex(UObject* ctx, const FxPic& p, const float rgb[3], bool srgb, const std::string& owner, bool& retry) {
    retry = false;
    FxPicLive& l = g_fxpic_live[owner];
    FxPicSrc& s = g_fxpic_src[p.tex];
    char kb[40];
    snprintf(kb, sizeof kb, "%ld %ld %ld %d", std::lround(std::clamp(rgb[0], 0.0f, 1.0f) * 255.0f), std::lround(std::clamp(rgb[1], 0.0f, 1.0f) * 255.0f),
             std::lround(std::clamp(rgb[2], 0.0f, 1.0f) * 255.0f), srgb ? 1 : 0);
    if (l.tex && l.key == kb) return l.tex;
    const auto now = Clock::now();
    if (s.failed) {
      if (now - s.failed_at < std::chrono::seconds(5)) return nullptr;
      s.failed = false;
    }
    if (l.want != kb) { l.want = kb; l.want_since = now; }
    if ((l.tex && now - l.want_since < std::chrono::milliseconds(120)) || now - g_fxpic_built < std::chrono::milliseconds(30)) { retry = true; return nullptr; }
    const std::string name = p.tex.substr(p.tex.rfind('/') + 1);
    if (!s.img) {
      bake::Texture t;
      std::string why;
      Image full;
      if (!pak_mount::readFile(gameFile(p.tex, ".uasset"), t.uasset) || !pak_mount::readFile(gameFile(p.tex, ".uexp"), t.uexp)) why = "its file couldn't be read";
      else {
        pak_mount::readFile(gameFile(p.tex, ".ubulk"), t.ubulk);
        texImage(t, full, why);
      }
      if (!why.empty() || !full.w) {
        s.failed = true;
        s.failed_at = now;
        static std::set<std::string> said;
        if (said.insert(p.tex).second) COMBO_LOG("color editor: effect picture " + name + " can't be recolored: " + (why.empty() ? std::string("it's empty") : why));
        return nullptr;
      }
      const int w0 = full.w, h0 = full.h;
      while (full.w > 1024 || full.h > 1024) full = fxPicHalved(full);
      COMBO_LOG("color editor: effect picture " + name + " read, " + std::to_string(w0) + "x" + std::to_string(h0) + (full.w != w0 ? ", shown at " + std::to_string(full.w) + "x" + std::to_string(full.h) + " while editing" : std::string()));
      s.img = std::make_shared<Image>(std::move(full));
    }
    const Image img = fxPicTinted(*s.img, rgb);
    std::vector<uint8_t> png = encodePng(img, !srgb);
    UObject* tex = importPng(ctx, png);
    if (!tex) {
      static std::set<std::string> said;
      if (said.insert(p.tex).second) COMBO_LOG("color editor: effect picture " + name + ": the game made no texture from the recolored picture");
      return nullptr;
    }
    root(tex);
    if (l.tex) unrootOne(l.tex);
    l.tex = tex;
    l.key = kb;
    g_fxpic_built = now;
    return tex;
  }
  bool effDefault(UObject* m, const std::string& name, float out[4]) {
    if (isFxPicParam(name)) {
      const FxPic* p = fxPicOf(m, name.substr(kFxPicParam.size()));
      if (!p) return false;
      out[0] = p->color[0]; out[1] = p->color[1]; out[2] = p->color[2]; out[3] = 1.0f;
      return true;
    }
    return vecDefault(m, name, out) || fxBaseDefault(m, name, out);
  }
  // An instance's vector parameters (its own and its parents': every one).
  std::vector<std::string> matColorParams(UObject* m) {
    struct Arr { uint8_t* data; int num, max; };
    std::vector<std::string> out;
    UObject* const first = m;
    for (int depth = 0; m && depth < 5 && !isDynamic(m); depth++, m = parentOf(m))
      if (auto* a = m->GetValuePtrByPropertyNameInChain<Arr>(STR("VectorParameterValues")))
        for (int i = 0; i < a->num && i < 64; i++) {
          const std::string n = narrow(reinterpret_cast<const FName*>(a->data + i * 48)->ToString());
          if (!n.empty() && n != "None" && std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
        }
    if (const std::vector<FxBaseColor>* base = fxBaseColors(first))
      for (const FxBaseColor& c : *base)
        if (std::none_of(out.begin(), out.end(), [&](const std::string& n) { return _stricmp(n.c_str(), c.param.c_str()) == 0; })) out.push_back(c.param);
    if (const std::vector<FxPic>* pics = fxPics(first))
      for (const FxPic& c : *pics) out.push_back(kFxPicParam + c.param);
    return out;
  }
  // Our copy of a material, with every edit of it on (made when the first edit comes; null if it can't be).
  bool g_mat_owed = false;
  UObject* matCopy(UObject* mic) {
    auto it = g_mat_mid.find(mic);
    if (it != g_mat_mid.end()) return it->second;
    const Target* t = target();
    if (!t || t->mids.empty()) return nullptr;  // Needs a world to make it in. Tried again with the next edit.
    if (!t->items.empty() && !Kept{t->mids.front(), t->items.front()}.alive()) return nullptr;  // The fighter is being reloaded, so later
    UObject* mid = makeDynamic(t->mids.front(), mic);
    if (!mid) {
      static std::set<UObject*> said;
      if (said.insert(mic).second) COMBO_LOG("color editor: couldn't make a copy of " + narrow(mic->GetName()));
      return nullptr;
    }
    root(mid);
    UObject* outer = mid->GetOuterPrivate();
    COMBO_LOG("color editor: live copy of effect material " + narrow(mic->GetName()) + " (in " + (outer ? narrow(outer->GetFullName()) : std::string("nothing")) + ")");
    return g_mat_mid[mic] = mid;
  }
  // The live materials the game made from an instance (a fighter's mesh wears a dynamic copy of its slot's materials).
  bool matIsOurs(UObject* m) {
    return spikeCopyOf(m) || std::any_of(g_mat_mid.begin(), g_mat_mid.end(), [&](const auto& kv) { return kv.second == m; }) ||
           std::find(g_mat_retired.begin(), g_mat_retired.end(), m) != g_mat_retired.end();
  }
  bool madeLive(const Kept& k) {
    UClass* const cls = g_mid_class;
    return k.alive() && (!cls || (k.obj->GetClassPrivate() && k.obj->GetClassPrivate()->IsChildOf(cls)));
  }
  UObject* madeParent(UObject* m) {
    static std::ptrdiff_t off = -1;
    if (off >= 0) return *reinterpret_cast<UObject**>(reinterpret_cast<uint8_t*>(m) + off);
    auto* at = m->GetValuePtrByPropertyNameInChain<UObject*>(STR("Parent"));
    if (!at) return nullptr;
    if (g_mid_class.load()) off = reinterpret_cast<uint8_t*>(at) - reinterpret_cast<uint8_t*>(m);
    return *at;
  }
  std::map<UObject*, std::vector<Kept>> madeNow(std::vector<Kept>* no_parent) {
    std::map<UObject*, std::vector<Kept>> out;
    std::vector<UObject*> all;
    allOf(STR("MaterialInstanceDynamic"), all);
    for (UObject* m : all) {
      if (!m || !keep(m).alive() || matIsOurs(m)) continue;
      if (UObject* p = parentOf(m)) out[p].push_back(keep(m));
      else if (no_parent) no_parent->push_back(keep(m));
    }
    return out;
  }
  const std::vector<Kept>& madeFrom(UObject* mic) {
    using Made = std::map<UObject*, std::vector<Kept>>;
    static Clock::time_point when, tidied;
    static Made by_parent;
    static std::vector<Kept> waiting;
    static const void* scanned_for = nullptr;
    const auto now = Clock::now();
    const void* const fight = asw_engine::get();
    const bool hooked = g_mid_hooked;
    auto ms = [](Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); };
    auto count = [](const Made& m) {
      size_t n = 0;
      for (const auto& [p, v] : m) n += static_cast<size_t>(std::count_if(v.begin(), v.end(), [](const Kept& k) { return k.alive(); }));
      return n;
    };
    std::vector<Kept> fresh;
    { std::lock_guard<std::mutex> lk(g_mid_new_m); fresh.swap(g_mid_new); }
    if (now - when > std::chrono::seconds(5) && (!hooked || fight != scanned_for || g_mid_stale)) {
      waiting.clear();
      by_parent = madeNow(&waiting);
      when = tidied = now;
      scanned_for = fight;
      if (hooked) g_mid_stale = false;
      if (perf::on) {
        char b[160];
        snprintf(b, sizeof(b), "perf: looking through every dynamic material took %.2f ms (%zu with a parent, %zu without one)", ms(now), count(by_parent), waiting.size());
        COMBO_LOG(b);
      }
    } else if (hooked) {
      const bool tidy = now - tidied > std::chrono::seconds(4);
      if (tidy || !fresh.empty()) {
        waiting.insert(waiting.end(), fresh.begin(), fresh.end());
        size_t gone = 0, moved = 0, filed = 0;
        if (tidy) {
          tidied = now;
          for (auto it = by_parent.begin(); it != by_parent.end();) {
            std::vector<Kept>& v = it->second;
            v.erase(std::remove_if(v.begin(), v.end(), [&](const Kept& k) {
              if (!madeLive(k)) { gone++; return true; }
              if (madeParent(k.obj) == it->first) return false;
              waiting.push_back(k);
              moved++;
              return true;
            }), v.end());
            it = v.empty() ? by_parent.erase(it) : std::next(it);
          }
        }
        waiting.erase(std::remove_if(waiting.begin(), waiting.end(), [&](const Kept& k) {
          if (!madeLive(k) || k.obj->HasAnyFlags(static_cast<EObjectFlags>(RF_ClassDefaultObject | RF_ArchetypeObject)) || matIsOurs(k.obj)) return true;
          UObject* parent = madeParent(k.obj);
          if (!parent) return false;
          std::vector<Kept>& v = by_parent[parent];
          v.erase(std::remove_if(v.begin(), v.end(), [&](const Kept& o) { return !o.alive() || o.obj == k.obj; }), v.end());
          v.push_back(k);
          filed++;
          return true;
        }), waiting.end());
        if (perf::on && (!fresh.empty() || gone || moved)) {
          char b[220];
          snprintf(b, sizeof(b), "perf: dynamic materials: %zu new from the creation hook, %zu filed, %zu gone, %zu with another parent than before, %zu without a parent, %.3f ms", fresh.size(), filed,
                   gone, moved, waiting.size(), ms(now));
          COMBO_LOG(b);
        }
      }
    }
    static const std::vector<Kept> none;
    auto it = by_parent.find(mic);
    if (it == by_parent.end()) return none;
    std::vector<Kept>& made = it->second;
    made.erase(std::remove_if(made.begin(), made.end(), [&](const Kept& k) {
      if (!madeLive(k)) return true;
      if (madeParent(k.obj) == mic) return false;
      waiting.push_back(k);
      return true;
    }), made.end());
    return made;
  }
  // Keep the preview's texture cache separate. Late retries must use the
  // same temporary color until release, then return to the normal saved one.
  std::map<std::string,std::optional<fx_search::RGB>> g_material_preview;
  std::set<std::string> g_preview_textures;
  void matSet(UObject* mic, const std::string& param, const float orig[4], const float* rgb) {
    bool preview = false;
    if (!g_material_preview.empty()) {
      const auto found = g_material_preview.find(narrow(mic->GetPathName()) + "\t@" + param);
      if (found != g_material_preview.end()) {
        preview = true;
        rgb = found->second ? found->second->data() : nullptr;
      }
    }  // Null rgb means the game's value
    UObject* mid = matCopy(mic);
    if (isFxPicParam(param)) {
      const std::string raw = param.substr(kFxPicParam.size());
      const FxPic* p = fxPicOf(mic, raw);
      if (!p) return;
      UObject* game = chainTexture(mic, p->param.c_str());
      std::string owner = narrow(mic->GetPathName()) + "|" + p->param;
      if (preview) { owner += "|compare"; g_preview_textures.insert(owner); }
      bool retry = false;
      UObject* tex = rgb ? fxPicTex(mid ? mid : mic, *p, rgb, texSrgb(game), owner, retry) : game;
      if (!tex) { if (retry) g_fxpic_retry.insert(narrow(mic->GetPathName()) + "\t@" + param); return; }
      const std::wstring wp = wide(p->param);
      if (mid && getTexture(mid, wp.c_str()) != tex) setTexture(mid, wp.c_str(), tex);
      for (const Kept& k : madeFrom(mic))
        if (k.alive() && getTexture(k.obj, wp.c_str()) != tex) setTexture(k.obj, wp.c_str(), tex);
      if (!rgb) fxPicDrop(owner);
      return;
    }
    float v[4] = {orig[0], orig[1], orig[2], orig[3]};
    if (rgb) {
      const std::vector<float> o{orig[0], orig[1], orig[2]};
      const std::vector<float> r = ratioed(o, rgb);  // Keeps its total, since an effect's colors are bright
      std::copy(r.begin(), r.end(), v);
    }
    if (mid) setVector(mid, wide(param).c_str(), v);
    for (const Kept& k : madeFrom(mic))
      if (k.alive()) setVector(k.obj, wide(param).c_str(), v);
  }
  std::map<UObject*, Smeared> g_matdressed;  // component -> the emitters we gave a copy
  void matDress(UObject* psc, UObject* tpl, std::ptrdiff_t em_off) {
    auto cur = g_matdressed.find(psc);
    if (cur != g_matdressed.end() && cur->second.tpl != tpl) { undress(psc, cur->second); g_matdressed.erase(cur); cur = g_matdressed.end(); }
    std::vector<std::pair<int, UObject*>> want;
    static std::map<UObject*, std::string> path_of;  // A template's path, found once, since this runs for every pooled component each update
    auto pathOf = [&](UObject* o) -> const std::string& {
      auto p = path_of.find(o);
      return p != path_of.end() ? p->second : path_of[o] = narrow(o->GetPathName());
    };
    static std::string chr_of, own;  // "/Chara/SOL/", made again only when the character changes
    if (chr_of != chrOf(g_cap_slot)) { chr_of = chrOf(g_cap_slot); own = "/Chara/" + codeOf(chr_of) + "/"; }
    if (!g_mat_mid.empty() && tpl && !g_cap_slot.empty() && pathOf(tpl).find(own) != std::string::npos)
      for (const auto& [e, mic] : emitterMats(tpl)) {
        auto m = g_mat_mid.find(mic);
        if (m != g_mat_mid.end() && m->second) want.push_back({e, m->second});
      }
    if (want.empty()) {
      if (fxDiagOn() && !g_mat_mid.empty() && tpl) {
        static std::set<UObject*> said;
        bool edited = false;
        for (const auto& [e, mic] : emitterMats(tpl)) edited |= g_mat_mid.count(mic) != 0;
        if (edited && said.insert(tpl).second)
          COMBO_LOG("fxdiag: " + narrow(tpl->GetName()) + " has an edited material but isn't dressed: slot [" + g_cap_slot + "], its path " + pathOf(tpl) + ", looked for " + own);
      }
      if (cur != g_matdressed.end()) { undress(psc, cur->second); g_matdressed.erase(cur); }
      return;
    }
    auto em = [&]() { return reinterpret_cast<UArr*>(reinterpret_cast<uint8_t*>(psc) + em_off); };  // Read again, since setting can move it
    if (cur == g_matdressed.end()) {
      Smeared d;
      d.tpl = tpl;
      for (const auto& [e, m] : want) d.prev.push_back({e, keep(e < em()->num ? em()->data[e] : nullptr)});
      cur = g_matdressed.emplace(psc, d).first;
    }
    for (const auto& [e, m] : want) {
      const bool set = em()->num <= e || em()->data[e] != m;
      UObject* before = e < em()->num ? em()->data[e] : nullptr;
      if (set) setEmitterMaterial(psc, e, m);
      if (fxDiagOn()) {
        static std::set<std::pair<UObject*, int>> said;
        if (said.insert({psc, e}).second) {
          UObject* outer = psc->GetOuterPrivate();
          UObject* after = e < em()->num ? em()->data[e] : nullptr;
          COMBO_LOG("fxdiag: dressed " + narrow(tpl->GetName()) + " emitter " + std::to_string(e) + " on " + narrow(psc->GetName()) + " (in " + (outer ? narrow(outer->GetFullName()) : std::string("nothing")) +
                    "): had " + (before ? narrow(before->GetName()) : std::string("nothing")) + ", has " + (after ? narrow(after->GetName()) : std::string("nothing")) + (after == m ? ", our copy is on" : ", OUR COPY DID NOT STAY") +
                    ", " + std::to_string(em()->num) + " emitter materials");
        }
      }
    }
  }
  bool fxDiagOn() {
    static bool on = false;
    static ULONGLONG looked = 0;
    if (looked && GetTickCount64() - looked < 3000) return on;
    looked = GetTickCount64();
    std::error_code ec;
    on = std::filesystem::exists(g_dir / "fxdiag_on.txt", ec);
    return on;
  }
  void fxDiagScan() {
    static ULONGLONG last = 0;
    if (!fxDiagOn() || g_mat_mid.empty() || GetTickCount64() - last < 500) return;
    last = GetTickCount64();
    std::vector<UObject*> all;
    allOf(STR("ParticleSystemComponent"), all);
    static std::set<UObject*> said_in, said_out;
    for (UObject* psc : all) {
      if (!psc || !keep(psc).alive() || psc->HasAnyFlags(static_cast<EObjectFlags>(RF_ClassDefaultObject | RF_ArchetypeObject))) continue;
      auto** tp = psc->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
      UObject* tpl = tp ? *tp : nullptr;
      if (!tpl) continue;
      std::string mats;
      for (const auto& [e, mic] : emitterMats(tpl))
        if (g_mat_mid.count(mic)) mats += (mats.empty() ? "" : ", ") + std::to_string(e) + "=" + narrow(mic->GetName());
      if (mats.empty()) continue;
      const bool pooled = std::any_of(g_smear_pool.begin(), g_smear_pool.end(), [&](const Kept& k) { return k.obj == psc; });
      if (!(pooled ? said_in : said_out).insert(psc).second) continue;
      UObject* outer = psc->GetOuterPrivate();
      COMBO_LOG("fxdiag: " + narrow(tpl->GetName()) + " is on " + narrow(psc->GetName()) + " (in " + (outer ? narrow(outer->GetFullName()) : std::string("nothing")) + "), edited emitters " + mats +
                (pooled ? ": in the pool" : ": NOT in the pool"));
    }
  }
  struct DirectMat { int emitter; UObject* mic; std::string chr, color; };
  std::map<UObject*, std::vector<DirectMat>> g_tpl_direct;
  std::map<UObject*, Smeared> g_direct;
  const std::vector<DirectMat>& directMats(UObject* tpl) {
    auto it = g_tpl_direct.find(tpl);
    if (it != g_tpl_direct.end()) return it->second;
    std::vector<DirectMat> out;
    for (const auto& [e, mic] : emitterMats(tpl)) {
      const std::string n = narrow(mic->GetFullName());
      DirectMat d{e, mic, {}, {}};
      if (n.find("/SL_baked/") == std::string::npos && slotOfPath(n, d.chr, d.color)) out.push_back(d);
    }
    return g_tpl_direct[tpl] = out;
  }
  void directDress(UObject* psc, UObject* tpl, std::ptrdiff_t em_off) {
    auto cur = g_direct.find(psc);
    if (cur != g_direct.end() && cur->second.tpl != tpl) { undress(psc, cur->second); g_direct.erase(cur); cur = g_direct.end(); }
    std::vector<std::pair<int, UObject*>> want;
    if (tpl) {
      for (const DirectMat& d : directMats(tpl)) {
        if (g_mat_mid.count(d.mic)) continue;
        for (const Target& o : g_targets) {
          if (o.chr != d.chr || o.color != d.color || !o.src.empty() || !wearsOurs(o)) continue;
          UObject* copy = effCopyFor(d.mic, o);
          if (!copy) continue;
          want.push_back({d.emitter, copy});
          static std::set<std::pair<UObject*, int>> said;
          if (said.insert({tpl, d.emitter}).second)
            COMBO_LOG("smear: " + narrow(tpl->GetName()) + " emitter " + std::to_string(d.emitter) + " draws with " + narrow(d.mic->GetName()) + " itself (no name asked): it gets " + partKey(o) + "'s recolor");
          break;
        }
      }
    }
    if (want.empty()) {
      if (cur != g_direct.end()) { undress(psc, cur->second); g_direct.erase(cur); }
      return;
    }
    auto em = [&]() { return reinterpret_cast<UArr*>(reinterpret_cast<uint8_t*>(psc) + em_off); };
    if (cur == g_direct.end()) {
      Smeared d;
      d.tpl = tpl;
      for (const auto& [e, m] : want) d.prev.push_back({e, keep(e < em()->num ? em()->data[e] : nullptr)});
      cur = g_direct.emplace(psc, d).first;
    }
    for (const auto& [e, m] : want)
      if (em()->num <= e || em()->data[e] != m) setEmitterMaterial(psc, e, m);
  }
  void matForgetComponent(UObject* psc) { g_matdressed.erase(psc); g_direct.erase(psc); }
  void hideShowAll(bool forget_names) {
    for (const Kept& k : g_smear_pool)
      if (g_hid.count(k.obj) && k.alive()) setVisible(k.obj, true);
    g_hid.clear();
    if (forget_names) g_hidden.clear();
  }
  void matForgetGone() {
    for (auto it = g_matdressed.begin(); it != g_matdressed.end();)
      it = std::any_of(g_smear_pool.begin(), g_smear_pool.end(), [&](const Kept& k) { return k.obj == it->first; }) ? std::next(it) : g_matdressed.erase(it);
    for (auto it = g_direct.begin(); it != g_direct.end();)
      it = std::any_of(g_smear_pool.begin(), g_smear_pool.end(), [&](const Kept& k) { return k.obj == it->first; }) ? std::next(it) : g_direct.erase(it);
    for (auto it = g_hid.begin(); it != g_hid.end();)
      it = std::any_of(g_smear_pool.begin(), g_smear_pool.end(), [&](const Kept& k) { return k.obj == it->first; }) ? std::next(it) : g_hid.erase(it);
  }
  void matUndressAll() {
    for (const Kept& k : g_smear_pool) {
      auto it = g_matdressed.find(k.obj);
      if (it != g_matdressed.end() && k.alive()) undress(k.obj, it->second);
      auto dt = g_direct.find(k.obj);
      if (dt != g_direct.end() && k.alive()) undress(k.obj, dt->second);
    }
    g_matdressed.clear();
    g_direct.clear();
  }
  std::vector<std::string> g_mat_queue;
  void matPending() {  // Puts saved edits whose material is loaded now on a copy (every 20 updates)
    if (!g_mat_queue.empty()) return;
    for (const auto& [k, c] : g_cap_saved)
      if (k.find("\t@") != std::string::npos) g_mat_queue.push_back(k);
  }
  void matPendingStep() {
    const auto t0 = Clock::now();
    while (!g_mat_queue.empty() && Clock::now() - t0 < std::chrono::milliseconds(4)) {
      const std::string k = std::move(g_mat_queue.back());
      g_mat_queue.pop_back();
      const auto c = g_cap_saved.find(k);
      if (c == g_cap_saved.end()) continue;
      const size_t at = k.find("\t@");
      UObject* mic = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, wide(k.substr(0, at)).c_str());
      if (!isMatInstance(mic)) continue;
      const std::string param = k.substr(at + 2);
      float orig[4] = {};
      if (!effDefault(mic, param, orig)) continue;
      matSet(mic, param, orig, c->second.data());
    }
  }
  // Copies let go. They stay rooted while the effect pool they may be on is alive: an effect can still draw with one
  // after its slot is put back (an emitter keeps the material it was given, unseen by the garbage collector), and a
  // copy freed under it crashed the game (Reset whole color with captured material colors on). The pool outlives a
  // fight, and the copies are in the transient package, so they hold no world.
  void matForget() {  // The edits were read again, or another character. Copies come off as the effects are dressed next.
    g_matc.clear();
    for (const auto& [mic, mid] : g_mat_mid)
      if (mid) g_mat_retired.push_back(mid);  // (still rooted: let go once the effect pool is gone)
    g_mat_mid.clear();
    g_mat_done.clear();
    fxPicDropAll();
  }

  // An effect's color modules into the list (once per module), with what's saved for them applied.
  void capAdd(UObject* tpl) {
    if (!tpl || !g_cap_tpls.insert(tpl).second) return;
    const std::string effect = narrow(tpl->GetName()), path = narrow(tpl->GetPathName());
    g_cap_names.insert(effect);
    for (const auto& [e, mic] : emitterMats(tpl))  // its materials' colors (one row per material and parameter in this effect)
      for (const std::string& param : matColorParams(mic)) {
        if (std::any_of(g_matc.begin(), g_matc.end(), [&](const MatColor& x) { return x.effect == effect && x.mic.obj == mic && x.param == param; })) continue;
        MatColor mc;
        mc.effect = effect;
        mc.label = narrow(mic->GetName()) + "  " + fxPicLabel(param);
        mc.path = narrow(mic->GetPathName());
        mc.param = param;
        mc.mic = keep(mic);
        if (!effDefault(mic, param, mc.orig)) continue;
        const float mx = (std::max)({mc.orig[0], mc.orig[1], mc.orig[2], 1e-6f});
        for (int k = 0; k < 3; k++) mc.rgb[k] = (std::max)(mc.orig[k], 0.0f) / mx;
        auto sv = g_cap_saved.find(mc.path + "\t@" + param);
        if (sv != g_cap_saved.end()) { std::memcpy(mc.rgb, sv->second.data(), sizeof(mc.rgb)); mc.edited = true; }
        g_matc.push_back(mc);
      }
    auto* emitters = tpl->GetValuePtrByPropertyNameInChain<UArr>(STR("Emitters"));
    for (int e = 0; emitters && e < emitters->num && e < 64; e++) {
      UObject* em = emitters->data[e];
      auto* lods = em ? em->GetValuePtrByPropertyNameInChain<UArr>(STR("LODLevels")) : nullptr;
      if (!lods || lods->num < 1 || !lods->data[0]) continue;
      auto* mods = lods->data[0]->GetValuePtrByPropertyNameInChain<UArr>(STR("Modules"));
      for (int m = 0; mods && m < mods->num && m < 64; m++) {
        UObject* mod = mods->data[m];
        if (!mod || !mod->GetClassPrivate()) continue;
        const std::string cls = narrow(mod->GetClassPrivate()->GetName());
        if (cls == "REDParticleModuleColorByName") {  // Its color comes from the slot's palette by name. Listed, but set in Effect colors.
          const std::string pattern = fxPattern(mod);
          const std::pair<std::string, std::string> nb{effect, pattern};
          const auto pal = g_fx_slots.find(g_cap_slot);
          const bool known = pal != g_fx_slots.end();
          const bool has = known && std::any_of(pal->second.list.begin(), pal->second.list.end(), [&](const FxColor& f) { return _stricmp(f.label.c_str(), pattern.c_str()) == 0; });
          const bool own_effect = path.find("/Chara/" + codeOf(chrOf(g_cap_slot)) + "/") != std::string::npos;
          if (!known || has || !own_effect) {
            if (!pattern.empty() && std::find(g_cap_named.begin(), g_cap_named.end(), nb) == g_cap_named.end()) g_cap_named.push_back(nb);
            continue;
          }
          static std::set<std::string> said;
          if (said.insert(g_cap_slot + "|" + effect + "|" + pattern).second)
            COMBO_LOG("color editor: " + effect + " asks for the color \"" + pattern + "\" that " + g_cap_slot + "'s palette doesn't have: it keeps its own color, listed as a row");
        }
        const TCHAR* prop = nullptr;
        const char* kind = nullptr;
        if (cls == "REDParticleModuleColorByName") { prop = STR("ColorOverLife"); kind = "color over life"; }
        else if (cls == "ParticleModuleColorOverLife") { prop = STR("ColorOverLife"); kind = "color over life"; }
        else if (cls == "ParticleModuleColor") { prop = STR("StartColor"); kind = "start color"; }
        else if (cls == "ParticleModuleColorScaleOverLife") { prop = STR("ColorScaleOverLife"); kind = "color scale"; }
        if (!prop || std::any_of(g_cap.begin(), g_cap.end(), [&](const CapColor& c) { return c.module.obj == mod; })) continue;
        uint8_t* d = fxDist(mod, prop);
        if (!d) continue;
        FArr* v = reinterpret_cast<FArr*>(d + 8);
        if (v->num <= 0 || v->num > 4096 || v->num % 3) continue;
        // A copy of the slot's effect colors is edited there, per slot, not here.
        bool slot_copy = false;
        for (const auto& [k, slot] : g_fx_slots)
          for (const FxColor& f : slot.list)
            for (const FxCopy& cp : f.copies) slot_copy |= cp.module == mod;
        if (slot_copy) continue;
        CapColor c;
        c.effect = effect;
        c.path = path;
        c.index = e * 100 + m;
        c.label = "emitter " + std::to_string(e + 1) + ", " + kind;
        c.module = keep(mod);
        c.prop = prop;
        c.orig = distRead(d);
        const float mx = (std::max)({c.orig[0], c.orig[1], c.orig[2], 1e-6f});
        for (int k = 0; k < 3; k++) c.rgb[k] = c.orig[static_cast<size_t>(k)] / mx;
        auto s = g_cap_saved.find(path + "\t" + std::to_string(c.index));
        if (s != g_cap_saved.end()) { std::memcpy(c.rgb, s->second.data(), sizeof(c.rgb)); c.edited = true; }
        size_t at = g_cap.size();
        for (size_t k = g_cap.size(); k-- > 0;)
          if (g_cap[k].effect == effect) { at = k + 1; break; }
        if (at != g_cap.size()) g_cap_gen++;
        g_cap.insert(g_cap.begin() + static_cast<std::ptrdiff_t>(at), c);
        if (g_cap[at].edited) capApply(g_cap[at]);
      }
    }
  }
  void censusDump() {
    static int known = -1;
    static bool on = false;
    static ULONGLONG looked = 0;
    static std::set<std::string> done;
    if (GetTickCount64() - looked < 3000) return;
    looked = GetTickCount64();
    std::error_code ec;
    on = std::filesystem::exists(g_dir / "census_on.txt", ec);
    if (!on) return;
    std::vector<UObject*> all;
    allOf(STR("ParticleSystem"), all);
    if (static_cast<int>(all.size()) == known) return;
    known = static_cast<int>(all.size());
    std::string who;
    for (const Target& o : g_targets) if (who.find(o.chr) == std::string::npos) who += (who.empty() ? "" : "+") + o.chr;
    std::ofstream f(g_dir / "census.tsv", std::ios::app);
    int wrote = 0;
    for (UObject* tpl : all) {
      if (!tpl) continue;
      const std::string path = narrow(tpl->GetPathName());
      if (path.find("/Game/") != 0 || !done.insert(path).second) continue;
      const auto& listed = emitterMats(tpl);
      auto* emitters = tpl->GetValuePtrByPropertyNameInChain<UArr>(STR("Emitters"));
      for (int e = 0; emitters && e < emitters->num && e < 64; e++) {
        UObject* em = emitters->data[e];
        auto* lods = em ? em->GetValuePtrByPropertyNameInChain<UArr>(STR("LODLevels")) : nullptr;
        if (!lods || lods->num < 1 || !lods->data[0]) { f << who << "\t" << path << "\t" << e << "\tno-lod\n"; continue; }
        std::string type, mesh_mats, req, by_name, color_by, color_mods;
        if (auto** td = lods->data[0]->GetValuePtrByPropertyNameInChain<UObject*>(STR("TypeDataModule")); td && *td && (*td)->GetClassPrivate()) type = narrow((*td)->GetClassPrivate()->GetName());
        if (auto** rq = lods->data[0]->GetValuePtrByPropertyNameInChain<UObject*>(STR("RequiredModule")); rq && *rq)
          if (auto** m = (*rq)->GetValuePtrByPropertyNameInChain<UObject*>(STR("Material")); m && *m) req = narrow((*m)->GetFullName());
        auto* mods = lods->data[0]->GetValuePtrByPropertyNameInChain<UArr>(STR("Modules"));
        for (int m = 0; mods && m < mods->num && m < 64; m++) {
          UObject* mod = mods->data[m];
          if (!mod || !mod->GetClassPrivate()) continue;
          const std::string cls = narrow(mod->GetClassPrivate()->GetName());
          if (cls == "ParticleModuleMeshMaterial") {
            if (auto* mm = mod->GetValuePtrByPropertyNameInChain<UArr>(STR("MeshMaterials")))
              for (int i = 0; i < mm->num && i < 16; i++) mesh_mats += (mesh_mats.empty() ? "" : "|") + (mm->data[i] ? narrow(mm->data[i]->GetFullName()) : std::string("null"));
          } else if (cls == "REDParticleModuleMaterialByName") {
            if (auto* n = mod->GetValuePtrByPropertyNameInChain<FName>(STR("MaterialName"))) by_name += (by_name.empty() ? "" : "|") + narrow(n->ToString());
          } else if (cls == "REDParticleModuleColorByName") {
            color_by += (color_by.empty() ? "" : "|") + fxPattern(mod);
          } else if (cls.find("Color") != std::string::npos) {
            color_mods += (color_mods.empty() ? "" : "|") + cls;
          }
        }
        std::string shown;
        int params = 0;
        for (const auto& [le, mic] : listed)
          if (le == e) { shown = narrow(mic->GetName()); params = static_cast<int>(matColorParams(mic).size()); }
        f << who << "\t" << path << "\t" << e << "\t" << type << "\t" << mesh_mats << "\t" << req << "\t" << by_name << "\t" << color_by << "\t" << color_mods << "\t" << shown << "\t" << params << "\n";
      }
      wrote++;
    }
    if (wrote) COMBO_LOG("color editor: census: " + std::to_string(wrote) + " more effects written (" + std::to_string(done.size()) + " in all, " + std::to_string(all.size()) + " loaded) with " + who);
  }
  // Resolve already resident siblings by their asset paths. No package
  // loads or global object scans while a move is being played.
  void findStartup(const std::string& folder, const std::vector<std::string>& phases) {
    for (const auto& name : phases) {
      if (g_cap_names.count(name)) continue;
      const std::string path = folder + name + "." + name;
      const std::wstring w(path.begin(), path.end());
      auto* ps = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, w.c_str());
      if (!ps || !keep(ps).alive() || !ps->GetClassPrivate() ||
          narrow(ps->GetClassPrivate()->GetName()) != "ParticleSystem" || narrow(ps->GetPathName()) != path) continue;
      capAdd(ps);
      g_view_dirty = true;
    }
  }
  int moveSide(const std::string& code); // defined after the fighter slot lookup
  void followTick() {
    auto& group = g_move_group;
    const auto* t = target();
    if (!g_open || !g_fx_follow || !t || g_cap_slot != t->chr + "/" + t->color) {
      if (!group.slot.empty()) { group = {}; g_on_screen.clear(); g_view_dirty = true; }
      return;
    }
    const auto code = codeOf(t->chr);
    const auto index = fxIndex(t->chr);
    const int side = moveSide(code);
    const fx_search::PlayedMove empty;
    const auto& move = side >= 0 ? g_played[side] : empty;
    const auto& phases = fx_search::startup(code, move.state);
    const std::string own = "/Chara/" + code + "/";
    const bool start = group.slot != g_cap_slot || group.side != side || group.serial != move.serial;
    if (start && !phases.empty()) findStartup("/Game" + own + "Common/Effect/Particles/" + code + "_PTC01/PTC/", phases);
    std::set<std::string> now, common;
    for (const Kept& k : g_smear_pool) {
      if (!k.alive() || !isActive(k.obj)) continue;
      auto** tp = k.obj->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
      if (!tp || !*tp) continue;
      const std::string path = narrow((*tp)->GetPathName());
      const bool mine = path.find(own) != std::string::npos;
      if (!mine && (path.find("/Chara/CMN/") == std::string::npos || path.find("/BG_PTC/") != std::string::npos)) continue;
      const size_t caps = g_cap.size(), mats = g_matc.size(), named = g_cap_named.size();
      capAdd(*tp);
      if (caps != g_cap.size() || mats != g_matc.size() || named != g_cap_named.size()) g_view_dirty = true;
      auto name = narrow((*tp)->GetName());
      if (mine && !phases.empty() && !group.previous.count(name) &&
          std::find(phases.begin(), phases.end(), name) != phases.end())
        findStartup(path.substr(0, path.rfind('/') + 1), phases);
      (mine ? now : common).insert(name);
    }
    const bool changed = group.update(g_cap_slot, code, side, move, index.get(), now, g_cap_names);
    // Keep the previous particle-only view when there is no fighter signal.
    // Common sparks never choose a move or displace a completed one.
    if (side < 0 || (move.state.empty() && combo_trials::playerChara() != combo_trials::opponentChara())) {
      now.insert(common.begin(), common.end());
      if (!now.empty()) group.effects = now;
    }
    if (move.active && index) for (const auto& n : common)
      if (fx_search::usedBy(fx_search::moves(*index, n), group.label)) group.effects.insert(n);
    const auto& names = group.effects;
    if (changed || g_on_screen.size() != names.size() || !std::equal(names.begin(), names.end(), g_on_screen.begin())) {
      g_on_screen.assign(names.begin(), names.end());
      g_view_dirty = true;
      if (!group.state.empty()) COMBO_LOG("color editor: P" + std::to_string(side + 1) +
        (group.active ? " playing " : " last move ") + group.state + " (" + group.title + "), " +
        std::to_string(names.size()) + " effects for " + g_cap_slot);
    }
  }
  void capTick() {  // During a capture, the pool's effects as they play
    censusDump();
    // Saved colors on effects that load later (Sol's Dragon Install moves load with the move): put on as they appear.
    static int every = 0;
    if (g_cap_until == Clock::time_point{} && ++every % 20 == 0) {
      for (const Kept& k : g_smear_pool) {  // Effects that load later get the slot's colors on their by-name copies (Sol's DI HMC burst)
        if (!k.alive()) continue;
        auto** tp = k.obj->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
        if (!tp || !*tp || !g_fx_checked.insert(*tp).second) continue;
        takeByName(*tp);
      }
    }
    if (!g_fxpic_retry.empty()) {
      std::set<std::string> keys;
      keys.swap(g_fxpic_retry);
      for (const std::string& k : keys) {
        const auto sv = g_cap_saved.find(k);
        const size_t at = k.find("\t@");
        if ((sv == g_cap_saved.end() && !g_material_preview.count(k)) || at == std::string::npos) continue;
        UObject* mic = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, wide(k.substr(0, at)).c_str());
        float orig[4] = {};
        if (isMatInstance(mic) && effDefault(mic, k.substr(at + 2), orig)) matSet(mic, k.substr(at + 2), orig, sv == g_cap_saved.end() ? nullptr : sv->second.data());
      }
    }
    if (!g_cap_saved.empty() && (every % 300 == 0 || g_mat_owed) && g_mat_queue.empty()) {  // About every 5 s, so materials made later get the saved colors
      g_mat_owed = false;
      matPending();
    }
    if (!g_mat_queue.empty()) matPendingStep();
    if (g_cap_until == Clock::time_point{} && (!g_cap_saved.empty() || !g_cap_tpls.empty()) && !g_cap_slot.empty() && every % 20 == 0) {
      const std::string own = "/Chara/" + codeOf(chrOf(g_cap_slot)) + "/";
      for (const Kept& k : g_smear_pool) {
        if (!k.alive()) continue;
        auto** tp = k.obj->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
        if (!tp || !*tp || g_cap_tpls.count(*tp) || !g_cap_checked.insert(*tp).second) continue;
        const std::string path = narrow((*tp)->GetPathName());
        const std::string pre = path + "\t";  // Saved keys are "path<tab>index"
        const auto at = g_cap_saved.lower_bound(pre);
        const bool saved = at != g_cap_saved.end() && at->first.rfind(pre, 0) == 0;
        if (saved || path.find(own) != std::string::npos) {
          const size_t before = g_cap.size(), mats_before = g_matc.size();
          capAdd(*tp);
          if (g_cap.size() != before || g_matc.size() != mats_before) {
            g_view_dirty = true;
            if (!saved) COMBO_LOG("color editor: " + narrow((*tp)->GetName()) + " played after the capture, so its colors are listed too (" + std::to_string(g_cap.size() - before) + " colors, " +
                                  std::to_string(g_matc.size() - mats_before) + " material rows)");
          }
        }
      }
    }
    if (g_cap_until == Clock::time_point{}) return;
    for (const Kept& k : g_smear_pool) {
      if (!k.alive()) continue;
      auto** tp = k.obj->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
      if (tp && *tp) capAdd(*tp);
    }
    if (Clock::now() >= g_cap_until) {
      g_cap_until = Clock::time_point{};
      COMBO_LOG("color editor: captured " + std::to_string(g_cap_tpls.size()) + " effects, " + std::to_string(g_cap.size()) + " colors");
      {  // Which effects, and how many color modules each gave, to tell what a move's effects are
        std::map<std::string, int> per;
        for (const std::string& n : g_cap_names) per[n] += 0;
        for (const CapColor& c : g_cap) per[c.effect]++;
        std::string names;
        for (const auto& [n, k] : per) names += " " + n + "(" + std::to_string(k) + ")";
        COMBO_LOG("color editor: captured effects:" + names);
      }
      for (const CapColor& c : g_cap) {  // Each color's own values, to tell which effect draws a color, e.g. Sol's blue HMC burst
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        for (size_t k = 0; k + 2 < c.orig.size(); k += 3)
          for (int ch = 0; ch < 3; ch++) { lo[ch] = (std::min)(lo[ch], c.orig[k + ch]); hi[ch] = (std::max)(hi[ch], c.orig[k + ch]); }
        const bool blue = hi[2] > 0 && hi[2] > 2 * (std::max)(hi[0], hi[1]);
        char buf[200];
        snprintf(buf, sizeof(buf), "%s, %s: R %.3g..%.3g G %.3g..%.3g B %.3g..%.3g%s%s", c.effect.c_str(), c.label.c_str(), lo[0], hi[0], lo[1], hi[1], lo[2], hi[2],
                 blue ? "  BLUE" : "", c.edited ? "  (edited)" : "");
        COMBO_LOG(std::string("color editor:   ") + buf);
      }
      g_view_dirty = true;
    }
  }

  // Edits are kept on disk per character, color and part, and come back the next time. The region
  // count guards them: another region map would put them on the wrong parts.
  std::set<std::string> g_edits_loaded;  // targets whose saved edits were read
  std::filesystem::path editsFile(const Target& t) { return mod_projects::colors(g_dir) / t.chr / (t.color + "_" + kindOf(t) + ".txt"); }
  std::string stampOf(const CharMap& m) {  // the big regions' count and sizes, hashed (the same as before the small ones)
    uint64_t h = 1469598103934665603ull;
    for (int r = 0; r < m.major && r < static_cast<int>(m.share.size()); r++) h = (h ^ static_cast<uint64_t>(std::llround(m.share[r] * 1e7))) * 1099511628211ull;
    if (!m.piece.empty()) {
      h = (h ^ 0x50494543ull) * 1099511628211ull;
      for (int r = 0; r < m.major && r < static_cast<int>(m.piece.size()); r++) h = (h ^ static_cast<uint64_t>(m.piece[static_cast<size_t>(r)])) * 1099511628211ull;
    }
    return "edits regions " + std::to_string(m.major) + " map " + std::to_string(h);
  }
  std::string minorsLine(const CharMap& m) {  // "minors <count> <hash>" for the small regions, guarding what's saved on them
    uint64_t h = 1469598103934665603ull;
    for (size_t r = static_cast<size_t>(m.major); r < static_cast<size_t>(m.pieces) && r < m.share.size(); r++)
      h = (h ^ static_cast<uint64_t>(std::llround(m.share[r] * 1e7))) * 1099511628211ull;
    return "minors " + std::to_string(m.pieces - m.major) + " " + std::to_string(h);
  }
  std::string blobsLine(const CharMap& m) {  // "blobs <count> <hash>" for the strokes, after the small ones
    uint64_t h = 1469598103934665603ull;
    for (size_t r = static_cast<size_t>(m.pieces); r < m.share.size(); r++) h = (h ^ static_cast<uint64_t>(std::llround(m.share[r] * 1e7))) * 1099511628211ull;
    return "blobs " + std::to_string(m.regions - m.pieces) + " " + std::to_string(h);
  }
  std::string mapStamp(const Target& t) {
    auto mp = g_maps.find(mapKey(t));
    return mp == g_maps.end() ? std::string("none") : stampOf(*mp->second);
  }
  std::string colorsLine(const CharMap& m) {  // "colors Color01,Color02,...", the colors the map was made from
    std::string l = "colors ";
    for (size_t i = 0; i < m.prefixes.size(); i++) l += (i ? "," : "") + m.prefixes[i];
    return l;
  }
  // A patch that adds a color makes a new region map (a region is where every color agrees). A save made for the
  // old one is moved onto it. The old map is made again from the colors the save names (still in the cache), and
  // each new region takes what its old region had (a new color only splits regions). Saves from before the colors
  // line get it the first time they match. Runs on a worker, on files only, before the fight reads them.
  std::filesystem::path withSuffix(std::filesystem::path p, const char* suffix) { p += suffix; return p; }  // No narrow conversion, so any install folder works
  std::vector<std::filesystem::directory_entry> listDir(const std::filesystem::path& d) {
    std::vector<std::filesystem::directory_entry> out;
    try {
      std::error_code ec;
      for (auto it = std::filesystem::directory_iterator(d, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        const std::wstring n = it->path().filename().wstring();
        if (std::all_of(n.begin(), n.end(), [](wchar_t c) { return c > 31 && c < 127; })) out.push_back(*it);
      }
    } catch (...) {  // Never takes the game down
    }
    return out;
  }
  // Save files are written from the game thread and moved by the map worker. Both hold it briefly.
  std::mutex g_files_m;
  bool colorName(const std::string& c) {  // "Color08" or "Color08_WEP", a cache file's own name and nothing else
    return c.size() >= 7 && c.compare(0, 5, "Color") == 0 && std::isdigit(static_cast<unsigned char>(c[5])) && std::isdigit(static_cast<unsigned char>(c[6])) &&
           std::all_of(c.begin(), c.end(), [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_'; });
  }
  std::vector<std::string> readLines(const std::filesystem::path& f) {
    std::vector<std::string> out;
    std::ifstream in(f);
    std::string l;
    while (std::getline(in, l)) { if (!l.empty() && l.back() == '\r') l.pop_back(); out.push_back(l); }
    return out;
  }
  // Writes the lines in place of what was read, if the file still holds just that (another write meanwhile wins).
  // Whole or not at all, since it's written beside it, checked, then renamed over it.
  bool replaceLines(const std::filesystem::path& f, const std::vector<std::string>& was, const std::vector<std::string>& now) {
    std::lock_guard<std::mutex> lk(g_files_m);
    if (readLines(f) != was) return false;
    const std::filesystem::path tmp = withSuffix(f, ".migrating");
    bool ok;
    {
      std::ofstream o(tmp, std::ios::trunc);
      for (const std::string& l : now) o << l << "\n";
      o.flush();
      ok = o.good();
    }
    std::error_code ec;
    if (ok) std::filesystem::rename(tmp, f, ec);
    if (!ok || ec) { std::filesystem::remove(tmp, ec); return false; }
    return true;
  }
  // Per new region, the old region under most of its texels (-1 if mostly in none), if it has pct% of them.
  // Both maps must be the same size (one pass over the texels).
  std::vector<int> overlapOf(const CharMap& om, const CharMap& now, int pct) {
    std::vector<int> tr(static_cast<size_t>(now.regions), -1);
    if (om.owner.size() != now.owner.size()) return tr;
    std::vector<std::unordered_map<int, int>> votes(static_cast<size_t>(now.regions));
    std::vector<int> size(static_cast<size_t>(now.regions), 0);
    for (size_t q = 0; q < now.owner.size(); q++) {
      const uint16_t r = now.owner[q];
      if (r == 0xFFFF) continue;
      votes[r][om.owner[q] == 0xFFFF ? -1 : om.owner[q]]++;
      size[r]++;
    }
    for (size_t r = 0; r < tr.size(); r++) {
      int best = -1, n = 0;
      for (const auto& [o, c] : votes[r]) if (c > n || (c == n && o < best)) { n = c; best = o; }  // Ties go to the lower number, the same every run
      if (best >= 0 && static_cast<int64_t>(n) * 100 >= static_cast<int64_t>(size[r]) * pct) tr[r] = best;
    }
    return tr;
  }
  // Moves a save's lines (edits, or names with tabs) made on map om onto now. New region r takes old region tr[r]'s
  // (-1 for nothing). Old small regions or strokes of another map (their list differs) are dropped, as when read.
  // Lines of no region (material colors) stay, and the colors and region lists become now's.
  // had gets the old regions with a line, homed those of them some new region took.
  std::vector<std::string> linesOnto(const std::vector<std::string>& lines, bool names, const CharMap& om, const CharMap& now, const std::vector<int>& tr,
                                     size_t& had, int& carried, size_t* homed = nullptr) {
    std::map<int, std::string> by_old;  // old region -> the rest of its line
    std::vector<std::string> out{stampOf(now)}, rest;
    std::string old_minors, old_blobs;
    for (const std::string& l : lines) if (l.rfind("minors ", 0) == 0) old_minors = l;
    for (const std::string& l : lines) if (l.rfind("blobs ", 0) == 0) old_blobs = l;
    const int old_limit = old_minors != minorsLine(om) ? om.major : old_blobs != blobsLine(om) ? om.pieces : om.regions;  // (only regions that were these)
    for (size_t i = 1; i < lines.size(); i++) {
      const std::string& l = lines[i];
      if (l.rfind("colors ", 0) == 0 || l.rfind("minors ", 0) == 0 || l.rfind("blobs ", 0) == 0) continue;
      const size_t sep = l.find(names ? '\t' : ' ');
      const bool numbered = sep != std::string::npos && sep > 0 &&
                            std::all_of(l.begin(), l.begin() + static_cast<std::ptrdiff_t>(sep), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
      const int r = numbered ? std::atoi(l.substr(0, sep).c_str()) : -1;
      if (numbered) { if (r < old_limit) by_old[r] = l.substr(sep); } else rest.push_back(l);
    }
    carried = 0;
    std::set<int> took;
    for (size_t r = 0; r < tr.size(); r++) {
      auto it = tr[r] >= 0 ? by_old.find(tr[r]) : by_old.end();
      if (it != by_old.end()) { out.push_back(std::to_string(r) + it->second); carried++; took.insert(tr[r]); }
    }
    if (homed) *homed = took.size();
    out.insert(out.end(), rest.begin(), rest.end());
    out.push_back(colorsLine(now));
    out.push_back(minorsLine(now));
    out.push_back(blobsLine(now));
    had = by_old.size();
    return out;
  }
  std::vector<int> voteOf(const std::vector<std::string>& lines, bool names, const CharMap& om, const CharMap& now, double& fit) {
    fit = 0;
    std::vector<int> tr(static_cast<size_t>(now.regions), -1);
    if (om.owner.size() != now.owner.size()) return tr;
    std::string old_minors, old_blobs;
    for (const std::string& l : lines) if (l.rfind("minors ", 0) == 0) old_minors = l;
    for (const std::string& l : lines) if (l.rfind("blobs ", 0) == 0) old_blobs = l;
    const int old_limit = old_minors != minorsLine(om) ? om.major : old_blobs != blobsLine(om) ? om.pieces : om.regions;
    std::vector<int> val(static_cast<size_t>(om.regions), -1), rep;
    std::map<std::string, int> ids;
    for (size_t i = 1; i < lines.size(); i++) {
      const std::string& l = lines[i];
      const size_t sep = l.find(names ? '\t' : ' ');
      if (sep == std::string::npos || sep == 0 || !std::all_of(l.begin(), l.begin() + static_cast<std::ptrdiff_t>(sep), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) continue;
      const int r = std::atoi(l.substr(0, sep).c_str());
      if (r < 0 || r >= old_limit || r >= om.regions) continue;
      auto [it, fresh] = ids.emplace(l.substr(sep), static_cast<int>(rep.size()));
      if (fresh) rep.push_back(r);
      val[static_cast<size_t>(r)] = it->second;
    }
    std::vector<std::unordered_map<int, int>> votes(static_cast<size_t>(now.regions));
    for (size_t q = 0; q < now.owner.size(); q++) {
      const uint16_t r = now.owner[q], o = om.owner[q];
      if (r == 0xFFFF || o == 0xFFFF || r >= now.regions || o >= om.regions) continue;
      votes[r][val[o]]++;
    }
    std::vector<int> won(static_cast<size_t>(now.regions), -1);
    for (size_t r = 0; r < votes.size(); r++) {
      int best = -1, n = 0;
      for (const auto& [v, c] : votes[r]) if (c > n || (c == n && v < best)) { n = c; best = v; }
      won[r] = best;
      if (best >= 0) tr[r] = rep[static_cast<size_t>(best)];
    }
    size_t edited = 0, kept = 0;
    for (size_t q = 0; q < now.owner.size(); q++) {
      const uint16_t r = now.owner[q], o = om.owner[q];
      if (r == 0xFFFF || o == 0xFFFF || r >= now.regions || o >= om.regions || val[o] < 0) continue;
      edited++;
      kept += won[r] == val[o];
    }
    fit = edited ? static_cast<double>(kept) / static_cast<double>(edited) : 0.0;
    return tr;
  }
  // Old maps are kept in cache/<CHR>/maps_old as map_<KIND>_<hash>.bin (the stamp's hash) before a map is replaced
  // or read again. A save or palette made on one is moved onto the new map when read.
  std::string mapHash(const CharMap& m) { const std::string s = stampOf(m); return s.substr(s.rfind(' ') + 1); }
  std::filesystem::path oldMapFile(const std::filesystem::path& dir, const std::string& kind, const std::string& hash) {
    return dir / "maps_old" / ("map_" + kind + "_" + hash + ".bin");
  }
  void archiveMap(const std::filesystem::path& dir, const std::string& kind, const CharMap& m) {
    static std::mutex one;  // The menus' map jobs and the fight's may overlap
    std::lock_guard<std::mutex> only(one);
    std::error_code ec;
    const std::filesystem::path to = oldMapFile(dir, kind, mapHash(m));
    if (std::filesystem::exists(to, ec)) { std::filesystem::last_write_time(to, std::filesystem::file_time_type::clock::now(), ec); return; }  // Already kept, so just mark it the newest again
    std::filesystem::create_directories(to.parent_path(), ec);
    if (!writeMapFile(to, m)) return;
    COMBO_LOG("color editor: kept " + dir.filename().string() + "/" + kind + "'s region map " + mapHash(m) + " in maps_old");
    const std::string pre = "map_" + kind + "_";
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> kept;
    for (const auto& e : listDir(to.parent_path())) {
      const std::string n = e.path().filename().string();
      if (n.size() > pre.size() + 4 && n.rfind(pre, 0) == 0 && n.compare(n.size() - 4, 4, ".bin") == 0 &&
          std::all_of(n.begin() + static_cast<std::ptrdiff_t>(pre.size()), n.end() - 4, [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
        kept.push_back({std::filesystem::last_write_time(e.path(), ec), e.path()});
    }
    std::sort(kept.begin(), kept.end());
    for (size_t i = 0; i + 20 < kept.size(); i++) std::filesystem::remove(kept[i].second, ec);  // Keep 20 per part and delete the oldest
  }
  void archiveMapFile(const std::filesystem::path& dir, const std::string& kind) {
    if (auto m = readMapFile(dir / ("map_" + kind + ".bin"))) archiveMap(dir, kind, *m);
  }
  // A kept old map worked out against the current one, once per pair per session. It holds the old map without its
  // texels and, for each new region, the old region it takes (om is null if none was kept or it doesn't fit).
  // Game thread. Dropped whenever a map changes.
  struct OldFit { std::shared_ptr<CharMap> om; std::vector<int> tr; };
  std::map<std::string, OldFit> g_old_fits;  // Keyed by "<chr>/<kind> <old hash> <new stamp>"
  // Moves a save (edits or names) made on another map onto now, if that map was kept. The file is rewritten with
  // now's stamp and the previous version is kept as .premigrate_<old hash>. A new region takes an old region's data
  // only if it has half that region's texels or more. If fewer than half the old edited regions find a place, the
  // maps aren't related and nothing is moved. Returns false if nothing moved (it's set aside when read, as before).
  bool moveOntoMap(const std::filesystem::path& path, const std::string& chr, const std::string& kind, const CharMap& now, bool names,
                   std::vector<std::string>* keep = nullptr) {  // If keep is set, the moved lines are handed back and no file is written
    std::vector<std::string> lines;
    { std::lock_guard<std::mutex> lk(g_files_m); lines = readLines(path); }
    const std::string stamp = stampOf(now), head = "edits regions ";
    if (lines.empty() || lines[0] == stamp || lines[0].rfind(head, 0) != 0) return false;
    const size_t at = lines[0].find(" map ");
    if (at == std::string::npos || at <= head.size()) return false;
    const std::string count = lines[0].substr(head.size(), at - head.size()), hash = lines[0].substr(at + 5);
    auto digits = [](const std::string& v) { return !v.empty() && v.size() <= 20 && std::all_of(v.begin(), v.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }); };
    if (!digits(count) || count.size() > 4 || !digits(hash)) return false;
    const std::string key = chr + "/" + kind + " " + hash + " " + stamp;
    static std::set<std::string> no_fit;
    static std::map<std::string, std::vector<std::string>> voted;
    std::error_code te;
    const auto wrote = std::filesystem::last_write_time(path, te);
    const std::string tried = narrow(path.wstring()) + " " + key + " " + (names ? "n " : "e ") + (te ? std::string("?") : std::to_string(wrote.time_since_epoch().count()));
    if (no_fit.count(tried)) return false;
    if (keep)
      if (auto v = voted.find(tried); v != voted.end()) { *keep = v->second; return true; }
    auto fit = g_old_fits.find(key);
    if (fit == g_old_fits.end()) {
      OldFit f;
      std::error_code ec;
      const std::filesystem::path kept = oldMapFile(g_dir / "cache" / chr, kind, hash);
      auto om = std::filesystem::exists(kept, ec) ? readMapFile(kept, now.w, now.h, std::atoi(count.c_str())) : nullptr;  // For another size, only the header is read
      if (om && stampOf(*om) == lines[0]) {
        f.tr = overlapOf(*om, now, 50);
        om->owner = std::vector<uint16_t>();  // The texels aren't needed again
        om->groups = std::vector<GroupView>();
        f.om = om;
      }
      fit = g_old_fits.emplace(key, std::move(f)).first;
    }
    if (!fit->second.om) return false;
    size_t had = 0, homed = 0;
    int carried = 0;
    bool by_texels = false;
    std::vector<std::string> out = linesOnto(lines, names, *fit->second.om, now, fit->second.tr, had, carried, &homed);
    if (homed * 2 < had) {
      std::error_code fe;
      const std::filesystem::path kept = oldMapFile(g_dir / "cache" / chr, kind, hash);
      auto full = std::filesystem::exists(kept, fe) ? readMapFile(kept, now.w, now.h, std::atoi(count.c_str())) : nullptr;
      double share = 0;
      std::vector<int> vt;
      if (full && stampOf(*full) == lines[0]) vt = voteOf(lines, names, *full, now, share);
      if (share >= 0.9) {
        out = linesOnto(lines, names, *full, now, vt, had, carried);
        homed = had;
        by_texels = true;
        COMBO_LOG("color editor: " + path.filename().string() + " moved by texels onto map " + mapHash(now) + " (" + std::to_string(static_cast<int>(share * 1000) / 10.0).substr(0, 4) +
                  "% of its colored texels keep their color)");
      }
    }
    if (homed * 2 < had) {
      COMBO_LOG("color editor: " + path.filename().string() + " doesn't fit map " + mapHash(now) + " (" + std::to_string(homed) + " of " + std::to_string(had) +
                " edited regions from map " + hash + " found a place): not moved");
      if (!te) no_fit.insert(tried);
      return false;
    }
    if (keep) {
      if (by_texels && !te) voted[tried] = out;
      *keep = out;
      return true;
    }
    std::error_code ec;
    {
      std::lock_guard<std::mutex> lk(g_files_m);
      const std::filesystem::path bak = withSuffix(path, (".premigrate_" + hash).c_str());
      if (!std::filesystem::exists(bak, ec)) std::filesystem::copy_file(path, bak, ec);  // Never overwritten, so the first copy stays
    }
    if (ec || !replaceLines(path, lines, out)) return false;  // Without a copy of the old one, leave it alone
    COMBO_LOG("color editor: moved " + path.filename().string() + " from map " + hash + " onto " + mapHash(now) + " (" + std::to_string(carried) + " edited regions)");
    return true;
  }
  // A patch that adds a color makes a new region map (a region is where every color agrees). A save made for the
  // old map is moved onto it. The old map is made again from the colors the save names (still in the cache), and
  // each new region takes what its old region had. A new color only splits regions, so only a map made from more
  // colors, the save's among them, takes it. Saves from before the colors line get it the first time they match.
  // Runs on the worker and only touches files, before the fight reads them.
  std::string migrateSaves(const std::string& chr, const std::string& kind, const CharMap& now) {
    static std::mutex one;  // A menu's job and the fight's may overlap, so one at a time
    std::lock_guard<std::mutex> only(one);
    const std::string stamp = stampOf(now), list = colorsLine(now);
    std::map<std::string, std::shared_ptr<CharMap>> olds;  // Keyed by colors line
    std::map<std::string, std::vector<int>> to_old;         // Keyed by colors line. For each new region, its old one (-1 for none)
    std::string done;
    std::error_code ec;
    std::vector<std::filesystem::path> files;
    for (const auto& dir : {mod_projects::colors(g_dir) / chr, mod_projects::colors(g_dir) / ".recovery" / chr})
      for (const auto& it : listDir(dir)) {
        const std::string n = it.path().filename().string();
        const bool names = n == "names_" + kind + ".txt";
        const bool edits = n.size() == 7 + 1 + kind.size() + 4 && n.compare(0, 5, "Color") == 0 && std::isdigit(static_cast<unsigned char>(n[5])) &&
                           std::isdigit(static_cast<unsigned char>(n[6])) && n.compare(7, std::string::npos, "_" + kind + ".txt") == 0;
        if (names || edits) files.push_back(it.path());
      }
    for (const auto& path : files) {
      const std::string n = path.filename().string();
      const bool names = n.rfind("names_", 0) == 0;
      std::vector<std::string> lines;
      { std::lock_guard<std::mutex> lk(g_files_m); lines = readLines(path); }
      if (lines.empty()) continue;
      std::string colors;
      for (const std::string& l : lines) if (l.rfind("colors ", 0) == 0) colors = l;
      std::string minors;
      for (const std::string& l : lines) if (l.rfind("minors ", 0) == 0) minors = l;
      const bool same_big = lines[0] == stamp;
      std::string blobs;
      for (const std::string& l : lines) if (l.rfind("blobs ", 0) == 0) blobs = l;
      if (same_big && (colors.empty() || colors == list ||
                       ((minors.empty() || minors == minorsLine(now)) && (blobs.empty() || blobs == blobsLine(now))))) {  // (this map's: the lists from now on)
        if (colors.empty()) { auto with = lines; with.push_back(list); replaceLines(path, lines, with); }
        continue;
      }
      if (colors.empty() || colors == list) continue;  // No list or the same colors, so it's set aside when read, as before
      if (!olds.count(colors)) {
        olds[colors] = nullptr;
        std::vector<std::string> pre;
        std::stringstream ss(colors.substr(7));
        bool ok = true;
        for (std::string c; std::getline(ss, c, ',');) {
          ok = ok && colorName(c) && std::find(now.prefixes.begin(), now.prefixes.end(), c) != now.prefixes.end() &&  // Only onto a map made from more colors
               std::filesystem::exists(g_dir / "cache" / chr / (c + "_BaseMap.png"), ec) && std::filesystem::exists(g_dir / "cache" / chr / (c + "_SssMap.png"), ec);
          pre.push_back(c);
        }
        ok = ok && !pre.empty() && pre.size() < now.prefixes.size();
        std::shared_ptr<CharMap> om = ok ? buildMap(g_dir / "cache" / chr, pre) : nullptr;
        if (om && om->regions > 0 && om->w == now.w && om->h == now.h) {
          olds[colors] = om;
          to_old[colors] = overlapOf(*om, now, 90);  // Not inside one old region, so nothing is carried over
        }
      }
      const auto& om = olds[colors];
      if (!om || lines[0] != stampOf(*om)) continue;  // Not the map it was made for, so it's set aside when read, as before
      // If the big regions are unchanged, theirs stay as they are and only the small regions' are moved.
      std::vector<int> tr = to_old[colors];
      if (same_big) for (int r = 0; r < now.major && r < static_cast<int>(tr.size()); r++) tr[static_cast<size_t>(r)] = r;  // Same big regions, so match them by number
      size_t had = 0;
      int carried = 0;
      const std::vector<std::string> out = linesOnto(lines, names, *om, now, tr, had, carried);
      {
        std::lock_guard<std::mutex> lk(g_files_m);
        std::filesystem::copy_file(path, withSuffix(path, ".before_new_colors"), std::filesystem::copy_options::overwrite_existing, ec);
      }
      if (ec) continue;  // Without a copy of the old one, leave it alone
      if (replaceLines(path, lines, out)) done += " " + n + " (" + std::to_string(had) + " regions -> " + std::to_string(carried) + ")";
    }
    if (!done.empty()) COMBO_LOG("color editor: " + chr + "/" + kind + ": saves moved onto the new region map:" + done);
    return done;
  }
  // The pinned textures (cache/<CHR>/pinned) are every slot as first read, which the shared map is built from.
  // After a read, each slot's textures are compared with its pinned ones. A slot that changed (a skin pak) is listed
  // in own_<KIND>.txt and gets its own map. If most slots changed at once it's a game patch, not a pak, so the new
  // ones are pinned instead (one shared map again, with saves moved onto it by overlap). Worker.
  std::vector<uint8_t> readBytes(const std::filesystem::path& f);
  std::filesystem::path stockFile(const std::filesystem::path& dir, const std::string& kind) { return dir / ("stock_" + kind + ".txt"); }
  std::filesystem::path bakedDir();
  bool bakeRootOK();
  bool managedManifest(const std::filesystem::path& file);
  std::vector<std::string> readLines(const std::filesystem::path& f);
  std::filesystem::file_time_type bakedSince(const std::filesystem::path& dir, const std::string& prefix) {
    const std::string cache = dir.filename().string(), color = prefix.substr(0, 7);
    const size_t us = cache.find("_C");
    const std::string costume = us == std::string::npos ? "01" : cache.substr(us + 2, 2);
    const std::string folder = "/Game/Chara/" + cache.substr(0, us == std::string::npos ? cache.size() : us) + "/Costume" + costume + "/Material/" + color + "/";
    auto first = std::filesystem::file_time_type::max();
    std::error_code ec;
    if (!bakeRootOK()) return first;
    for (const auto& e : std::filesystem::directory_iterator(bakedDir(), ec)) {
      if (!managedManifest(e.path())) continue;
      for (const std::string& l : readLines(e.path()))
        if (l.rfind("moved\t" + folder, 0) == 0) {
          std::error_code te;
          const auto t = std::filesystem::last_write_time(e.path(), te);
          if (!te && t < first) first = t;
          break;
        }
    }
    return first;
  }
  bool sameTexture(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code ec;
    if (std::filesystem::equivalent(a, b, ec)) return true;
    if (std::filesystem::file_size(a, ec) == std::filesystem::file_size(b, ec) && !ec && readBytes(a) == readBytes(b)) return true;
    Image ia, ib;
    if (!decodePng(a, ia) || !decodePng(b, ib) || ia.w != ib.w || ia.h != ib.h) return false;
    const size_t n = static_cast<size_t>(ia.w) * ia.h;
    size_t diff = 0;
    for (size_t p = 0; p < n && diff * 1000 <= n; p++) diff += rgbAt(ia, p) != rgbAt(ib, p);
    return diff * 1000 <= n;  // Only a few texels differ, so it's the same texture drawn again
  }
  void pinAs(const std::filesystem::path& cur, const std::filesystem::path& pin) {  // A hard link if possible so no copy is made, else a copy
    std::error_code ec;
    std::filesystem::remove(pin, ec);
    std::filesystem::create_hard_link(cur, pin, ec);
    if (ec) { ec.clear(); std::filesystem::copy_file(cur, pin, ec); }
  }
  void syncPinned(const std::filesystem::path& dir, const std::string& kind, const std::vector<std::string>& prefixes) {
    std::lock_guard<std::mutex> lk(g_pin_m);
    std::error_code ec;
    const auto own = ownFile(dir, kind), colors = dir / ("colors_" + kind + ".txt");
    if (std::filesystem::exists(own, ec) && std::filesystem::last_write_time(own, ec) >= std::filesystem::last_write_time(colors, ec) && !ec) return;  // Nothing read since
    std::filesystem::create_directories(dir / "pinned", ec);
    std::vector<std::string> differ, repinned;
    std::set<std::string> stock, checked;
    std::vector<std::string> newly;
    auto mark = [&](const std::string& c) { if (!checked.count(c) && std::find(newly.begin(), newly.end(), c) == newly.end()) newly.push_back(c); };
    const auto checked_file = dir / ("repinned_" + kind + ".txt");
    for (const std::string& l : readLines(stockFile(dir, kind))) if (colorName(l)) stock.insert(l);
    for (const std::string& l : readLines(checked_file)) if (colorName(l)) checked.insert(l);
    for (const std::string& c : prefixes) {
      bool same = true;
      for (const char* m : {"_BaseMap.png", "_SssMap.png"}) {
        const auto cur = dir / (c + m), pin = dir / "pinned" / (c + m);
        if (!std::filesystem::exists(cur, ec)) continue;
        if (!std::filesystem::exists(pin, ec)) { pinAs(cur, pin); continue; }  // First seen, so pin it as it is
        same = same && sameTexture(cur, pin);
      }
      bool bake_pin = false;
      if (!checked.count(c)) {
        const auto since = bakedSince(dir, c);
        std::error_code pe;
        const auto pin = dir / "pinned" / (c + "_BaseMap.png");
        if (since != std::filesystem::file_time_type::max() && std::filesystem::exists(pin, pe) && std::filesystem::last_write_time(pin, pe) > since && !pe) {
          mark(c);
          bake_pin = !same && !stock.count(c);
        }
      }
      if (!same && (stock.count(c) || bake_pin)) {
        for (const char* m : {"_BaseMap.png", "_SssMap.png"})
          if (std::filesystem::exists(dir / (c + m), ec)) pinAs(dir / (c + m), dir / "pinned" / (c + m));
        repinned.push_back(c);
        mark(c);
      } else if (!same) differ.push_back(c);
    }
    if (!repinned.empty()) {
      archiveMapFile(dir, kind);
      std::filesystem::remove(dir / ("map_" + kind + ".bin"), ec);
      std::string l;
      for (const std::string& c : repinned) l += " " + c;
      COMBO_LOG("color editor: " + dir.filename().string() + "/" + kind + ": pinned again from the game's own textures (the old pins weren't the game's):" + l);
    }
    if (!differ.empty() && differ.size() * 2 > prefixes.size()) {  // A game patch: pin the new textures and make the shared map again
      for (const std::string& c : prefixes) {
        for (const char* m : {"_BaseMap.png", "_SssMap.png"})
          if (std::filesystem::exists(dir / (c + m), ec)) pinAs(dir / (c + m), dir / "pinned" / (c + m));
        mark(c);
      }
      archiveMapFile(dir, kind);
      std::filesystem::remove(dir / ("map_" + kind + ".bin"), ec);
      COMBO_LOG("color editor: " + dir.filename().string() + "/" + kind + ": " + std::to_string(differ.size()) + " of " + std::to_string(prefixes.size()) +
                " colors changed, the new ones pinned");
      differ.clear();
    }
    if (!newly.empty()) {
      std::ofstream f(checked_file, std::ios::app);
      for (const std::string& c : newly) f << c << "\n";
    }
    {
      std::ofstream f(withSuffix(own, ".new"), std::ios::trunc);
      for (const std::string& c : differ) f << c << "\n";
    }
    std::filesystem::rename(withSuffix(own, ".new"), own, ec);
    if (!differ.empty()) {
      std::string l;
      for (const std::string& c : differ) l += " " + c;
      COMBO_LOG("color editor: " + dir.filename().string() + "/" + kind + ": changed since first read (their own region maps):" + l);
    }
  }
  // own is the slot's own map. No pins are compared and no saves moved, since only the shared map's job does that.
  std::shared_ptr<CharMap> mapAndMove(std::filesystem::path dir, std::string kind, std::vector<std::string> prefixes, std::string own = {}) {  // Worker
    if (own.empty()) {
      try { syncPinned(dir, kind, prefixes); } catch (...) {}
    }
    auto m = mapFor(dir, kind, prefixes, own);
    try {
      if (m && m->regions > 0 && own.empty()) migrateSaves(dir.filename().string(), kind, *m);
    } catch (...) {  // Never takes the game down, and the saves are left as they were
    }
    if (m && m->regions > 0) withFixes(dir, kind, own, *m);
    return m;
  }
  bool saveEditsTo(const Target& t, const std::vector<Edit>& ed, const std::filesystem::path& to) {  // Returns false if it couldn't be written
    std::lock_guard<std::mutex> lk(g_files_m);
    std::error_code ec;
    std::filesystem::create_directories(to.parent_path(), ec);
    std::filesystem::path tmp = to;
    tmp += ".new";
    std::ofstream f(tmp, std::ios::trunc);
    f << mapStamp(t) << "\n";
    for (size_t r = 0; r < ed.size(); r++) {
      const Edit& e = ed[r];
      if (e.has_lit || e.has_shadow) f << r << ' ' << e.has_lit << ' ' << e.lit << ' ' << e.has_shadow << ' ' << e.shadow << ' ' << e.derive << "\n";
    }
    for (const auto& [label, c] : t.look_p ? std::map<std::string, std::array<float, 4>>() : g_vec_saved[partKey(t)])  // Material colors, as "vec <label>\t<r g b a>"
      f << "vec " << label << '\t' << matpics::num(c[0]) << ' ' << matpics::num(c[1]) << ' ' << matpics::num(c[2]) << ' ' << matpics::num(c[3]) << "\n";
    if (!t.look_p) {
      const auto& saved_now = g_vec_saved[partKey(t)];
      std::map<std::string, VecMeta> metas = g_vec_meta[partKey(t)];
      if (const auto rm = g_vec_rowmeta.find(partKey(t)); rm != g_vec_rowmeta.end())
        for (const auto& [label, m] : rm->second)
          if (saved_now.count(label)) metas[label] = m;
      for (const auto& [label, m] : metas) {
        if (!saved_now.count(label) || m.params.empty() || m.mats.empty()) continue;
        std::string ps, ms;
        for (const std::string& p : m.params) ps += (ps.empty() ? "" : ",") + p;
        for (const std::string& x : m.mats) ms += (ms.empty() ? "" : ",") + x;
        f << "vecm " << label << '\t' << ps << '\t' << ms << "\n";
      }
    }
    if (auto mp = g_maps.find(mapKey(t)); mp != g_maps.end())
      f << colorsLine(*mp->second) << "\n" << minorsLine(*mp->second) << "\n" << blobsLine(*mp->second) << "\n";  // The colors it's for
    f.flush();
    bool ok = f.good();
    f.close();
    if (ok) { std::filesystem::rename(tmp, to, ec); ok = !ec; }
    if (!ok) std::filesystem::remove(tmp, ec);
    return ok;
  }
  bool saveEdits(const Target& t, const std::vector<Edit>& ed) { return saveEditsTo(t, ed, editsFile(t)); }
