  // ---- editor state (game thread) -----------------------------------------------------
  struct Edit { bool has_lit = false, has_shadow = false, derive = false; uint32_t lit = 0, shadow = 0; };
  struct Target {
    UObject* pawn = nullptr;                          // the fighter wearing it
    std::string chr, color, kind;                     // "SOL", "Color01", "MAIN" (the body) or "WEP" (the weapon). "ANJ_C02" is Anji's 2nd costume
    std::string src;                                  // the color folder its textures come from, if not its own (Anji's koi: Color01's in every color)
    std::vector<UObject*> mids;                       // the game's materials wearing it
    size_t own_mids = 0;                              // how many of them are on its meshes (the rest: the fight pool's live copies)
    std::set<UObject*> copies;
    std::vector<std::pair<UObject*, UObject*>> orig;  // Each material's own BaseMap and SssMap
    std::vector<UObject*> comps;                      // the meshes wearing it (their bones name the parts)
    bool kept_hidden = false;                         // a model the game only shows during a move (Sol's Dragon Install)
    std::vector<const uint8_t*> items;                // Object slot of each mid, then each comp, when found (for alive checks, as in Kept)
    bool powered = false;
    std::vector<std::pair<UObject*, UObject*>> orig_p;
    bool look_p = false;
    bool no_part = false;
    bool fx_only = false;
    UObject* fx_mic = nullptr;
    std::vector<UObject*> alias_mids;
    std::vector<const uint8_t*> alias_items;
  };
  const char* const kSkinParams[2] = {"GIO_Skin_Base", "GIO_Skin_Sss"};
  const TCHAR* const kSkinParamsW[2] = {STR("GIO_Skin_Base"), STR("GIO_Skin_Sss")};
  const std::string kPoweredTail = "_P";
  struct Reading {
    std::string chr, kind;
    bool p = false;
    int next = 1;
    std::vector<std::string> found;
    int stuck = 0;                           // Frames a color has waited for its files
    int only = 0;                            // One color is read again (its textures changed), the others are kept
    std::map<std::string, std::string> ids;  // prefix -> its textures' ids, as read
    std::set<std::string> stock;
    int no_mat = 0;
    std::string why;
  };
  struct Shown { UObject* base = nullptr; UObject* sss = nullptr; };
  // Where a region is on the model, from the mapping (kept on disk per character and kind).
  struct Part {
    std::string bone;          // the bone most of its pixels sit on
    float off[3] = {};         // Offset from it, only when no pixel was near a bone
    float frac = 0, dist = 0;  // the share of the view it took, at that camera distance
  };
  // A region's place on the model, from the bone atlas: a point on a mesh, in the space of the bone it moves with,
  // and the way the surface faces there. own: the region is at the middle of the atlas cell it came from (where the
  // atlas has its point).
  struct AtlasMesh;
  struct Place { std::string mesh, bone; float p[3] = {}, n[3] = {}; bool own = false; const AtlasMesh* am = nullptr; int bi = -1; };  // (am, bi: its mesh and bone in the atlas)
  const std::vector<std::vector<Place>>* placesFor(const Target& t);  // Null when the part has no atlas (defined with anchorOf)
  bool atlasCovers(const Target& t);                                 // The part's meshes are in an atlas, so it needs no mapping
  std::set<std::string> drawnMeshes(const Target& t);                // The part's meshes drawn now (none if none is), lower case

  std::mutex g_m;  // guards g_reqs and other requests from the UI
  editor_view::Store<View> g_view;
  struct Req { int kind; int region; uint32_t rgb; std::vector<Pick> picks = {}; std::vector<int> regions = {}; std::string text = {}; float f[4] = {};
               std::vector<float> nums = {}; std::wstring wtext = {}; std::shared_ptr<const fx_search::Swatches> swatches = {}; std::shared_ptr<const fx_search::Colors> tones = {}; std::shared_ptr<const ColorLinks> links = {};
               std::shared_ptr<const effect_reset::Matches> reset_matches = {};
               int project = -1;
               std::string shown_slot = {}, shown_part = {};
               std::vector<std::string> save_slots = {}; };
  enum { kToggle, kLit, kShadow, kSelect, kReset, kNext, kFollow, kPairs, kBlackout, kCamera, kFollowSel, kPart, kRemap, kExport, kVec, kVecReset, kRename, kLogDrawn, kFx, kFxReset, kCapture, kCap, kCapReset, kLists, kExportRecolor, kImportRecolor, kCopySlot, kReread, kSave, kDiscardClose, kCancelClose, kUndo, kRedo, kRecovery, kPickAt, kProbeAt, kPaintBegin, kPaintTo, kPaintEnd, kPaintFill, kPaintClear, kImportTex, kGroupSame, kPaletteSave, kPaletteLoad, kPaletteEdit, kPaletteDelete, kListEffects, kMat, kMatReset, kHide, kOnScreen, kPaintShape, kResetColor, kFxOne, kFxOneReset, kBake, kBakeAll, kUnbake, kLook, kRelink, kCapClear, kRegionMove, kRegionReset, kPicFile, kSwatches, kLinks, kResetEffects, kDeadSpike };
  std::vector<Req> g_reqs;
  constexpr const char* kReqNames[] = {"Toggle", "Lit", "Shadow", "Select", "Reset", "Next", "Follow", "Pairs", "Blackout", "Camera", "FollowSel", "Part", "Remap", "Export", "Vec", "VecReset", "Rename", "LogDrawn", "Fx", "FxReset", "Capture", "Cap", "CapReset", "Lists", "ExportRecolor", "ImportRecolor", "CopySlot", "Reread", "Save", "DiscardClose", "CancelClose", "Undo", "Redo", "Recovery", "PickAt", "ProbeAt", "PaintBegin", "PaintTo", "PaintEnd", "PaintFill", "PaintClear", "ImportTex", "GroupSame", "PaletteSave", "PaletteLoad", "PaletteEdit", "PaletteDelete", "ListEffects", "Mat", "MatReset", "Hide", "OnScreen", "PaintShape", "ResetColor", "FxOne", "FxOneReset", "Bake", "BakeAll", "Unbake", "Look", "Relink", "CapClear", "RegionMove", "RegionReset", "PicFile", "Swatches", "Links", "ResetEffects", "DeadSpike"};
  static_assert(sizeof(kReqNames) / sizeof(kReqNames[0]) == kDeadSpike + 1);

  bool g_open = false;
  std::vector<Target> g_targets;
  UObject* ctxOf(const Target& t) {
    if (t.fx_only)
      for (const Target& o : g_targets)
        if (o.pawn == t.pawn && !o.fx_only && !o.mids.empty()) return o.mids.front();
    return t.mids.empty() ? nullptr : t.mids.front();
  }
  int g_target = 0;
  std::map<std::string, std::shared_ptr<CharMap>> g_maps;  // By map key (character and kind)
  std::set<std::string> g_map_failed;                      // map keys whose colors couldn't be read
  std::unique_ptr<Reading> g_reading;
  std::future<std::shared_ptr<CharMap>> g_map_job;
  std::string g_map_job_key;
  std::shared_ptr<Worn> g_worn;
  std::string g_reown;
  bool g_worn_job_reown = false;
  int g_worn_serial = 0;  // New each time g_worn is replaced. Frames made from it record which one.
  std::string g_worn_key;  // the target g_worn is for
  std::set<std::string> g_remapped;  // Map keys rebuilt this session for a new color (only once each)
  // A pick is the point clicked (0..1), then one scan of every region from where the camera is.
  bool g_pick_wanted = false, g_pick_scanning = false, g_pick_quiet = false;
  float g_pick_xy[2] = {};
  int g_picked = -1, g_pick_serial = 0;
  std::vector<int> g_pick_choices;
  // The flat texture view (see textureView). Made here and handed over under g_prev_m.
  std::atomic<bool> g_texview_on{false};
  std::atomic<int> g_texview_map{0};  // 0 lit, 1 shadow, 2 the decal's lines
  std::atomic<bool> g_texview_plain{false};  // A paint tool is out, so the picture is undimmed with no box
  std::mutex g_prev_m;
  std::vector<uint8_t> g_prev_px;
  int g_prev_w = 0, g_prev_h = 0, g_prev_serial = 0;
  float g_prev_box[4] = {};
  struct DsCache { std::vector<uint16_t> owner; std::vector<uint32_t> base, sss; int w = 0, h = 0; };  // the view's downsample
  std::shared_ptr<const DsCache> g_prev_ds;  // the regions behind the view's picture, as drawn (under g_prev_m)
  int g_ds_for = -1;  // the worn color the view's downsample (g_ds) is of
  std::atomic<long long> g_texview_ms{0};  // The UI's last frame that drew the view. None for a moment means it was closed.
  uint64_t g_prev_sig = 0;
  Clock::time_point g_prev_at;
  Clock::time_point g_pick_since;
  std::string g_pick_frames;           // The part whose pick the current scan frames are for ("" for none), so they can be used again
  Clock::time_point g_pick_frames_until;
  std::future<std::shared_ptr<Worn>> g_worn_job;
  struct RefLook { std::vector<uint32_t> lit, shadow; };
  struct EquipRefs {
    const CharMap* map = nullptr;
    bool asked = false;
    int next = 1;
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> files;
    std::future<std::vector<RefLook>> job;
    std::vector<RefLook> looks;
  };
  std::map<std::string, EquipRefs> g_equip_refs;
  std::vector<RefLook> refLooks(std::shared_ptr<CharMap> map, std::vector<std::pair<std::filesystem::path, std::filesystem::path>> files) {
    std::vector<RefLook> out;
    for (const auto& [base, sss] : files) {
      Image b, d;
      if (!decodePng(base, b) || !decodePng(sss, d) || b.w != map->w || b.h != map->h || d.w != map->w || d.h != map->h) continue;
      const int R = map->regions;
      std::vector<std::unordered_map<uint32_t, uint32_t>> lc(R), sc(R);
      for (size_t p = 0; p < map->owner.size(); p += 3) {
        const uint16_t r = map->owner[p];
        if (r == 0xFFFF) continue;
        lc[r][rgbAt(b, p)]++;
        sc[r][rgbAt(d, p)]++;
      }
      auto mode = [](const std::unordered_map<uint32_t, uint32_t>& m) {
        uint32_t best = 0, n = 0;
        for (const auto& [k, v] : m) if (v > n) { n = v; best = k; }
        return best;
      };
      RefLook l;
      l.lit.resize(R); l.shadow.resize(R);
      for (int r = 0; r < R; r++) { l.lit[r] = mode(lc[r]); l.shadow[r] = mode(sc[r]); }
      out.push_back(std::move(l));
    }
    return out;
  }
  std::string g_worn_job_key;
  std::set<std::string> g_worn_failed;  // Targets whose worn color couldn't be made (a texture was missing). Not retried until remapped.
  std::map<std::string, std::vector<Edit>> g_edits;  // by target
  std::map<std::string, std::vector<Part>> g_parts;  // By map key. Empty means not mapped.
  bool g_follow = true;
  std::vector<int> g_selected;
  std::vector<int> g_selected_rows;  // Rows the user chose. g_selected adds their twins, which are highlighted but not flown to.
  const std::vector<int>& selRows() { return g_selected_rows.empty() ? g_selected : g_selected_rows; }
  std::map<std::string, Shown> g_shown;  // our textures on each target (rooted while held)
  Shown g_hl, g_hl_off;                  // the selection's highlight, and the other blink phase
  bool g_blackout = true;
  bool g_dirty = false;
  Clock::time_point g_last_change, g_blink_at;
  bool g_blink_on = false;
  int g_blinks_left = 0;  // Flashes left for this selection, then the normal look stays
  std::string g_status;
  bool g_view_dirty = true;
  void* g_fight = nullptr;  // the engine the targets' materials belong to
  bool g_find_due = false;  // the editor was opened: the fighters are searched for again if the last search is old
  std::string g_setup_home;  // the part the first-time setup started on, shown again when the fighter's other parts are mapped
  std::vector<UObject*> g_pawns;  // the fighters on stage when they were found (sorted)

  std::string partKey(const Target& t) { return t.chr + "/" + t.color + "/" + t.kind; }
  std::string kindOf(const Target& t) { return t.look_p ? t.kind + kPoweredTail : t.kind; }
  std::string keyOf(const Target& t) { return t.look_p ? partKey(t) + kPoweredTail : partKey(t); }
  void logRequest(const Req& q, const Target* t) {
    if (q.kind < 0 || q.kind > kResetEffects || q.kind == kCamera || q.kind == kOnScreen || q.kind == kPaintTo) return;
    static std::chrono::steady_clock::time_point last[kResetEffects + 1];
    static int last_region[kResetEffects + 1];
    const auto now = std::chrono::steady_clock::now();
    if (last[q.kind] != std::chrono::steady_clock::time_point{} && last_region[q.kind] == q.region && now - last[q.kind] < std::chrono::milliseconds(1500)) return;
    last[q.kind] = now;
    last_region[q.kind] = q.region;
    std::string line = std::string("color editor: action ") + kReqNames[q.kind];
    if (t) line += " on " + partKey(*t);
    if (q.region >= 0) line += " #" + std::to_string(q.region);
    char b[64];
    if (q.kind == kLit || q.kind == kShadow) { snprintf(b, sizeof(b), " %06X", q.rgb & 0xFFFFFF); line += b; }
    if (q.kind == kVec || q.kind == kFx || q.kind == kFxOne) { snprintf(b, sizeof(b), " %.3f %.3f %.3f %.3f", q.f[0], q.f[1], q.f[2], q.f[3]); line += b; }
    COMBO_LOG(line);
  }
  UObject* partMic(const Target& o) {
    if (o.fx_only) return o.fx_mic;
    std::string n, k;
    return o.mids.empty() ? nullptr : colorSource(o.mids.front(), n, k);
  }
  std::string fxSource(const std::string& chr, const std::string& kind) {
    auto x = g_extra_read.find(chr + "/" + kind);
    if (x == g_extra_read.end() || x->second.empty() || x->second[0] != L'/') return {};
    return narrow(x->second);
  }
  bool isMatInstance(UObject* m);
  bool effDefault(UObject* m, const std::string& name, float out[4]);
  bool isDynamic(UObject* m);
  template <class F> void aliasEach(UObject* m, F f) {
    struct Arr { uint8_t* data; int32_t num, max; };
    UObject* src = isDynamic(m) ? parentOf(m) : nullptr;
    std::set<std::string> seen;
    for (int depth = 0; src && depth < 6 && isMatInstance(src); depth++, src = parentOf(src)) {
      auto* a = src->GetValuePtrByPropertyNameInChain<Arr>(STR("TextureParameterValues"));
      for (int i = 0; a && i < a->num && i < 32; i++) {
        const FName n = *reinterpret_cast<const FName*>(a->data + i * 40);
        UObject* tex = *reinterpret_cast<UObject* const*>(a->data + i * 40 + 16);
        const std::string nn = narrow(n.ToString());
        if (!seen.insert(nn).second || !tex || nn == "BaseMap" || nn == "SssMap" || nn == kSkinParams[0] || nn == kSkinParams[1]) continue;
        f(n, tex);
      }
    }
  }
  bool hasAlias(UObject* m, UObject* base0, UObject* sss0) {
    bool any = false;
    aliasEach(m, [&](const FName&, UObject* tex) { any = any || (base0 && tex == base0) || (sss0 && tex == sss0); });
    return any;
  }
  void aliasSwap(UObject* m, UObject* base0, UObject* sss0, UObject* nb, UObject* ns) {
    static UFunction* st = fn(STR("/Script/Engine.MaterialInstanceDynamic:SetTextureParameterValue"));
    if (!st || !m) return;
    aliasEach(m, [&](const FName& n, UObject* tex) {
      UObject* to = base0 && tex == base0 ? (nb ? nb : base0) : sss0 && tex == sss0 ? (ns ? ns : sss0) : nullptr;
      if (!to) return;
      struct { FName name; UObject* value; } p{n, to};
      m->ProcessEvent(st, &p);
    });
  }
  bool poweredKind(const std::string& k) {
    return k.size() > kPoweredTail.size() && k.compare(k.size() - kPoweredTail.size(), kPoweredTail.size(), kPoweredTail) == 0;
  }
  std::string partOfKey(const std::string& k) {
    const size_t slash = k.rfind('/');
    return slash != std::string::npos && poweredKind(k.substr(slash + 1)) ? k.substr(0, k.size() - kPoweredTail.size()) : k;
  }
  const char* lookParam(const Target& t, int m) { return t.look_p ? kSkinParams[m] : m ? "SssMap" : "BaseMap"; }
  // The cache's files: "Color01_BaseMap.png" for the body, "Color01_WEP_BaseMap.png" for the weapon.
  std::string prefixOf(const std::string& color, const std::string& kind) { return kind == "MAIN" ? color : color + "_" + kind; }
  const std::string& srcOf(const Target& t) { return t.src.empty() ? t.color : t.src; }
  // Which region map a slot uses. Either "P", the shared one, made from the pinned textures (every slot as first
  // read), or for a slot whose textures changed since (a skin pak), its own, by its prefix (cache/<CHR>/own_<KIND>.txt
  // lists them). A pak on one slot changes only that slot's regions.
  std::vector<std::string> readLines(const std::filesystem::path& f);
  bool colorName(const std::string& c);
  std::mutex g_own_m;
  std::map<std::string, std::set<std::string>> g_own;  // "<chr>/<kind>" -> the prefixes with a map of their own
  std::filesystem::path ownFile(const std::filesystem::path& dir, const std::string& kind) { return dir / ("own_" + kind + ".txt"); }
  std::string mapIdOf(const std::string& chr, const std::string& kind, const std::string& prefix) {
    std::lock_guard<std::mutex> lk(g_own_m);
    auto it = g_own.find(chr + "/" + kind);
    if (it == g_own.end()) {  // Read once, and again after a map job, since the list may have changed.
      std::set<std::string> own;
      for (const std::string& l : readLines(ownFile(g_dir / "cache" / chr, kind))) if (colorName(l)) own.insert(l);
      it = g_own.emplace(chr + "/" + kind, std::move(own)).first;
    }
    return it->second.count(prefix) ? prefix : std::string("P");
  }
  void forgetOwn(const std::string& chr, const std::string& kind) { std::lock_guard<std::mutex> lk(g_own_m); g_own.erase(chr + "/" + kind); }
  std::string mapKey(const Target& t) { const std::string k = kindOf(t); return t.chr + "/" + k + "/" + mapIdOf(t.chr, k, prefixOf(srcOf(t), k)); }
  // A texture's id is its LightingGuid, made with the asset (a skin mod's textures have their own). "" if none.
  std::string texId(UObject* tex) {
    auto* id = tex ? tex->GetValuePtrByPropertyNameInChain<uint32_t>(STR("LightingGuid")) : nullptr;
    if (!id || !(id[0] | id[1] | id[2] | id[3])) return {};
    char g[40];
    snprintf(g, sizeof(g), "%08X%08X%08X%08X", id[0], id[1], id[2], id[3]);
    return g;
  }
  // The ids of each slot's textures when they were read. ids_<KIND>.txt lines are prefix, tab, lit id, space,
  // shadow id. Game thread.
  std::map<std::string, std::map<std::string, std::string>> g_tex_ids;  // "<chr>/<kind>" -> prefix -> ids
  std::filesystem::path idsFile(const std::string& chr, const std::string& kind) { return g_dir / "cache" / chr / ("ids_" + kind + ".txt"); }
  std::map<std::string, std::string>& texIds(const std::string& chr, const std::string& kind) {
    auto it = g_tex_ids.find(chr + "/" + kind);
    if (it != g_tex_ids.end()) return it->second;
    std::map<std::string, std::string> ids;
    for (const std::string& l : readLines(idsFile(chr, kind))) {
      const size_t tab = l.find('\t');
      if (tab != std::string::npos && colorName(l.substr(0, tab))) ids[l.substr(0, tab)] = l.substr(tab + 1);
    }
    return g_tex_ids[chr + "/" + kind] = std::move(ids);
  }
  // Compares what a part wears with what was read for its slot. 0 is the same (or can't tell), 1 is changed (a skin
  // mod added or removed since), 2 is unknown (read before ids were kept).
  int texState(const Target& t) {  // Uses the part's own color material, so the game's textures and never ours
    if (t.mids.empty()) return 0;
    std::string n, k;
    UObject* mic = colorSource(t.mids.front(), n, k);
    if (!mic) return 0;
    const std::string a = texId(micTexture(mic, lookParam(t, 0))), b = texId(micTexture(mic, lookParam(t, 1)));
    if (a.empty() || b.empty()) return 0;
    const auto& ids = texIds(t.chr, kindOf(t));
    auto it = ids.find(prefixOf(srcOf(t), kindOf(t)));
    return it == ids.end() ? 2 : it->second == a + " " + b ? 0 : 1;
  }
  std::set<std::string> g_reread_tried;  // "<chr>/<kind>/<prefix>" read again this session. Only once, so never in a loop
  std::string mapIdOfKey(const std::string& mk) { return mk.substr(mk.rfind('/') + 1); }
  std::string ownOfKey(const std::string& mk) { const std::string id = mapIdOfKey(mk); return id == "P" ? std::string() : id; }
  bool kindOfKey(const std::string& mk, const std::string& chr, const std::string& kind) { return mk.rfind(chr + "/" + kind + "/", 0) == 0; }
  // "/Game/Chara/SOL/Costume01/Material/Color08/MI_MAIN_BASE.MI_MAIN_BASE" -> "SOL", "Color08". The editor treats
  // another costume as a character of its own ("ANJ_C02"), with its own textures, regions and saves.
  bool slotOfPath(const std::string& name, std::string& chr, std::string& color) {
    const size_t c = name.find("/Chara/"), k = name.find("/Material/Color");
    if (c == std::string::npos || k == std::string::npos || k < c + 10 || name.size() < k + 17) return false;
    chr = name.substr(c + 7, 3);
    const size_t cos = name.find("/Costume", c);
    if (cos != std::string::npos && cos + 10 <= k) {
      const std::string n = name.substr(cos + 8, 2);
      if (n != "01" && std::isdigit(static_cast<unsigned char>(n[0])) && std::isdigit(static_cast<unsigned char>(n[1]))) chr += "_C" + n;
    }
    color = name.substr(k + 10, 7);
    return true;
  }
  std::string codeOf(const std::string& chr) { return chr.substr(0, 3); }  // "ANJ_C02" -> "ANJ"
  std::wstring equipDir(const std::string& chr, const std::string& equip, const std::string& color);
  std::wstring materialDir(const std::string& chr, const std::string& color) {  // "/Game/Chara/ANJ/Costume02/Material/Color01"
    if (chr.size() == 7 && chr[3] == '_' && chr[4] == 'E') return equipDir(chr, chr.substr(5), color);
    const std::string costume = chr.size() > 5 ? "Costume" + chr.substr(5) : "Costume01", code = codeOf(chr);
    return L"/Game/Chara/" + std::wstring(code.begin(), code.end()) + L"/" + std::wstring(costume.begin(), costume.end()) + L"/Material/" +
           std::wstring(color.begin(), color.end());
  }
  std::wstring equipDir(const std::string& chr, const std::string& equip, const std::string& color) {
    const std::string code = codeOf(chr);
    return L"/Game/Chara/" + std::wstring(code.begin(), code.end()) + L"/Common/Equip/Equip" + std::wstring(equip.begin(), equip.end()) + L"/Material/" +
           std::wstring(color.begin(), color.end());
  }
  // A mesh's color material, as found. groupParts builds the parts from them.
  // - A fighter wears one color. A part whose material comes from another color's folder still counts as the
  // fighter's color (Anji's koi is Color01's in every color), unless the fighter also has that part in its own
  // color. Then it's left as the game has it (Potemkin's Color12 shows a Color10 material).
  // - Parts drawn from the same texture are one part (Jam's skin and glass use her body's texture). The merged part
  // is the body's, else the weapon's, else the first by name.
  struct Seen { UObject* comp; UObject* m; UObject* mic; UObject* owner; std::string chr, color, kind; };
  std::vector<Target> groupParts(const std::vector<Seen>& seen) {
    std::map<std::pair<UObject*, std::string>, std::map<std::string, int>> colors;  // (owner, chr) -> color -> materials
    std::map<std::pair<UObject*, std::string>, std::map<std::string, int>> body;  // The same, for the body only
    for (const Seen& s : seen) {
      colors[{s.owner, s.chr}][s.color]++;
      if (s.kind == "MAIN") body[{s.owner, s.chr}][s.color]++;
    }
    auto wornColor = [&](UObject* owner, const std::string& chr) {  // The body's most common color, else the most common overall
      auto b = body.find({owner, chr});
      const auto& cs = b != body.end() ? b->second : colors[{owner, chr}];
      return std::max_element(cs.begin(), cs.end(), [](const auto& x, const auto& y) { return x.second < y.second; })->first;
    };
    std::vector<Seen> own;  // Those in the fighter's color
    std::vector<std::string> src;
    for (const Seen& s : seen) {
      const std::string worn = wornColor(s.owner, s.chr);
      if (s.color != worn) {
        const bool has_own = std::any_of(seen.begin(), seen.end(), [&](const Seen& o) { return o.owner == s.owner && o.chr == s.chr && o.kind == s.kind && o.color == worn; });
        static std::set<std::string> said;
        const std::string line = s.chr + " " + worn + " wears " + s.color + "'s " + s.kind + (has_own ? ": left as it is" : ": edited as " + worn + "'s");
        if (said.insert(line).second) COMBO_LOG("color editor: " + line);
        if (has_own) continue;
        own.push_back(s);
        own.back().color = worn;
        src.push_back(s.color);
        continue;
      }
      own.push_back(s);
      src.push_back(std::string());
    }
    // The texture of each part, from its color materials' own BaseMap (never ours)
    std::map<std::string, std::set<UObject*>> tex;  // "chr/color/kind"
    for (const Seen& s : own)
      if (UObject* b = micTexture(s.mic, "BaseMap")) tex[s.chr + "/" + s.color + "/" + s.kind].insert(b);
    auto rank = [](const std::string& k) { return k == "MAIN" ? std::string("0") : k == "WEP" ? std::string("1") : "2" + k; };
    std::map<std::string, std::string> into;  // "chr/color/kind" -> the kind it's edited as
    for (const auto& [a, ta] : tex) {
      std::string best = a.substr(a.rfind('/') + 1);
      for (const auto& [b, tb] : tex) {
        if (a == b || a.substr(0, a.rfind('/')) != b.substr(0, b.rfind('/'))) continue;
        if (std::none_of(ta.begin(), ta.end(), [&](UObject* x) { return tb.count(x) > 0; })) continue;
        const std::string kb = b.substr(b.rfind('/') + 1);
        if (rank(kb) < rank(best)) best = kb;
      }
      if (best != a.substr(a.rfind('/') + 1)) {
        into[a] = best;
        static std::set<std::string> said;
        if (said.insert(a).second) COMBO_LOG("color editor: " + a + " is drawn from " + best + "'s texture: edited with it");
      }
    }
    std::vector<Target> found;
    for (size_t i = 0; i < own.size(); i++) {
      const Seen& s = own[i];
      Target t;
      t.chr = s.chr;
      t.color = s.color;
      auto in = into.find(s.chr + "/" + s.color + "/" + s.kind);
      t.kind = in == into.end() ? s.kind : in->second;
      auto it = std::find_if(found.begin(), found.end(), [&](const Target& f) { return keyOf(f) == keyOf(t); });
      if (it == found.end()) { found.push_back(t); it = found.end() - 1; }
      if (in == into.end() && !src[i].empty()) it->src = src[i];
      if (std::find(it->mids.begin(), it->mids.end(), s.m) == it->mids.end()) it->mids.push_back(s.m);
      if (std::find(it->comps.begin(), it->comps.end(), s.comp) == it->comps.end()) it->comps.push_back(s.comp);
      if (!it->pawn) it->pawn = s.owner;
    }
    // The part's own materials go first, since the first one's SssMap decides which take the edited one.
    for (Target& t : found)
      std::stable_partition(t.mids.begin(), t.mids.end(), [&](UObject* m) {
        std::string n, k;
        return colorSource(m, n, k) && k == t.kind;
      });
    return found;
  }
  Shown& edited(const Target& t) { return g_shown[keyOf(t)]; }
  Target* shownPart() { return g_target >= 0 && g_target < static_cast<int>(g_targets.size()) ? &g_targets[g_target] : nullptr; }
  bool g_powered_look = false;
  Target g_look_view;
  uint64_t g_targets_gen = 0, g_look_view_gen = ~0ull;
  int g_look_view_of = -1;
  Target* target() {
    Target* t = shownPart();
    if (!t || !g_powered_look || !t->powered) return t;
    if (g_look_view_gen != g_targets_gen || g_look_view_of != g_target) {
      g_look_view = *t;
      g_look_view.look_p = true;
      g_look_view_gen = g_targets_gen;
      g_look_view_of = g_target;
    }
    return &g_look_view;
  }
  // Kept from garbage collection while we hold them. This goes through the object item because the installed
  // UE4SS exports that, not UObject::SetRootSet's inline helper.
  void root(UObject* o) { if (o && o->GetObjectItem()) o->GetObjectItem()->SetRootSet(); }
  void unroot(Shown& s) {
    for (UObject* t : {s.base, s.sss}) {
      tex_upload::forget(t);
      if (t && t->GetObjectItem()) t->GetObjectItem()->UnsetRootSet();
    }
    s = Shown{};
  }
  // The pair shown for a region now. That's an edit, or the worn color's own (the shadow follows the lit color by
  // the same per-channel ratio as the worn color's pair).
  std::pair<uint32_t, uint32_t> pairOfW(const Worn& w, bool follow, int r, const std::vector<Edit>& ed) {
    const uint32_t ol = w.lit[r], os = w.shadow[r];
    if (r >= static_cast<int>(ed.size())) return {ol, os};
    const Edit& e = ed[r];
    const uint32_t l = e.has_lit ? e.lit : ol;
    if (e.has_shadow) return {l, e.shadow};
    if (!e.has_lit || (!follow && !e.derive)) return {l, os};
    uint32_t s = 0;
    for (int sh = 16; sh >= 0; sh -= 8) {
      const float ratio = (float(os >> sh & 0xFF) + 8.0f) / (float(ol >> sh & 0xFF) + 8.0f);
      const int v = std::clamp(static_cast<int>(std::lround((float(l >> sh & 0xFF) + 8.0f) * ratio - 8.0f)), 0, 255);
      s |= static_cast<uint32_t>(v) << sh;
    }
    return {l, s};
  }
  std::pair<uint32_t, uint32_t> pairOf(int r, const std::vector<Edit>& ed) { return pairOfW(*g_worn, g_follow, r, ed); }
  // A region's color from a picture: the most common one among the texels counted, or their average when no color
  // has a fifth of them (a shaded texture). counts by color; sum r g b of all of them; n how many.
  uint32_t regionColor(const std::unordered_map<uint32_t, uint32_t>& counts, const uint64_t sum[3], uint32_t n) {
    uint32_t best = 0, most = 0;
    for (const auto& [c, k] : counts) if (k > most) { most = k; best = c; }
    if (most * 5 >= n) return best;
    return static_cast<uint32_t>((sum[0] / n) << 16 | (sum[1] / n) << 8 | (sum[2] / n));
  }
  // New textures from the worn color, with edited regions (and the highlighted ones, in magenta) moved.
  // Blackout makes everything black except the highlighted regions, which are white (lit) and light grey (shadow).
  void buildW(const Worn& w, bool follow, const std::vector<Edit>& ed, const std::vector<int>& highlight, Image& ob, Image& os, bool blackout = false);
  void build(const std::vector<Edit>& ed, const std::vector<int>& highlight, Image& ob, Image& os, bool blackout = false) {
    buildW(*g_worn, g_follow, ed, highlight, ob, os, blackout);
  }
  void buildW(const Worn& w, bool follow, const std::vector<Edit>& ed, const std::vector<int>& highlight, Image& ob, Image& os, bool blackout) {
    if (blackout) {
      std::vector<uint8_t> lit_up(w.lit.size(), 0);
      for (int r : highlight) if (r >= 0 && r < static_cast<int>(lit_up.size())) lit_up[r] = 1;
      ob = w.base; os = w.sss;  // alpha kept
      const size_t N = w.owner.size();
      for (size_t p = 0; p < N; p++) {
        const uint16_t r = w.owner[p];
        const bool on = r != 0xFFFF && lit_up[r];
        for (int c = 0; c < 3; c++) { ob.px[p * 4 + c] = on ? 255 : 0; os.px[p * 4 + c] = on ? 200 : 0; }
      }
      return;
    }
    const int R = static_cast<int>(w.lit.size());
    std::vector<std::array<int, 6>> off(R);
    std::vector<uint8_t> on(R, 0);
    for (int r = 0; r < R; r++) {
      std::pair<uint32_t, uint32_t> want = pairOfW(w, follow, r, ed);
      if (std::find(highlight.begin(), highlight.end(), r) != highlight.end()) want = {0xFF00FF, 0x7A007A};
      if (want.first == w.lit[r] && want.second == w.shadow[r]) continue;
      on[r] = 1;
      for (int c = 0; c < 3; c++) {
        const int sh = 16 - 8 * c;
        off[r][c] = int(want.first >> sh & 0xFF) - int(w.lit[r] >> sh & 0xFF);
        off[r][3 + c] = int(want.second >> sh & 0xFF) - int(w.shadow[r] >> sh & 0xFF);
      }
    }
    ob = w.base; os = w.sss;
    const size_t N = w.owner.size();
    for (size_t p = 0; p < N; p++) {
      const uint16_t r = w.owner[p];
      if (r == 0xFFFF || !on[r]) continue;
      for (int c = 0; c < 3; c++) {
        ob.px[p * 4 + c] = static_cast<uint8_t>(std::clamp(int(ob.px[p * 4 + c]) + off[r][c], 0, 255));
        os.px[p * 4 + c] = static_cast<uint8_t>(std::clamp(int(os.px[p * 4 + c]) + off[r][3 + c], 0, 255));
      }
    }
  }
  struct Pngs {
    std::vector<uint8_t> base, sss;
    int w = 0, h = 0;
    std::shared_ptr<const std::vector<uint8_t>> raw_base, raw_sss;
    tex_upload::Sample sample_base, sample_sss;
  };
  tex_upload::Sample sampleOf(const Image& im) {
    tex_upload::Sample s;
    s.w = (std::min)(32, im.w);
    s.h = (std::min)(32, im.h);
    s.x = (im.w - s.w) / 2;
    s.y = (im.h - s.h) / 2;
    s.rgba.resize(static_cast<size_t>(s.w) * s.h * 4);
    for (int y = 0; y < s.h; y++)
      std::memcpy(&s.rgba[static_cast<size_t>(y) * s.w * 4], &im.px[(static_cast<size_t>(s.y + y) * im.w + s.x) * 4], static_cast<size_t>(s.w) * 4);
    for (size_t i = 0; i + 3 < s.rgba.size(); i += 4) {
      s.rgba[i] = toSrgb(s.rgba[i]); s.rgba[i + 1] = toSrgb(s.rgba[i + 1]); s.rgba[i + 2] = toSrgb(s.rgba[i + 2]);
    }
    return s;
  }
  std::shared_ptr<const std::vector<uint8_t>> rawOf(Image& im, int order) {
    for (size_t i = 0; i + 3 < im.px.size(); i += 4) {
      const uint8_t r = toSrgb(im.px[i]), g = toSrgb(im.px[i + 1]), b = toSrgb(im.px[i + 2]);
      im.px[i] = order == 1 ? b : r;
      im.px[i + 1] = g;
      im.px[i + 2] = order == 1 ? r : b;
    }
    return std::make_shared<const std::vector<uint8_t>>(std::move(im.px));
  }
  using PaintBytes = std::shared_ptr<const std::vector<uint8_t>>;
  void paintOver(const PaintBytes& paint, Image& ob, Image& os) {  // Worker. Composes the paint's layers over the region colors.
    if (!paint || paint->empty()) return;
    paint::Canvas c;
    if (!c.load(*paint, ob.w, ob.h) || ob.w != os.w || ob.h != os.h) return;  // A different size is left off.
    for (auto [im, map] : {std::pair<Image*, paint::Map>{&ob, paint::Map::Lit}, std::pair<Image*, paint::Map>{&os, paint::Map::Shadow}}) {
      paint::Image base{im->w, im->h, std::move(im->px)}, out;
      if (c.compose(map, base, out)) im->px = std::move(out.px); else im->px = std::move(base.px);
    }
  }
  Pngs encodeEdited(std::shared_ptr<Worn> w, std::vector<Edit> ed, bool follow, PaintBytes paint, int raw_order = 0) {  // Worker. Reads only what it's given.
    Image ob, os;
    buildW(*w, follow, ed, {}, ob, os);
    paintOver(paint, ob, os);
    Pngs p;
    if (ob.w != os.w || ob.h != os.h || ob.px.size() != static_cast<size_t>(ob.w) * ob.h * 4 || os.px.size() != ob.px.size()) raw_order = 0;
    if (raw_order) {
      p.w = ob.w;
      p.h = ob.h;
      p.raw_base = rawOf(ob, raw_order);
      p.raw_sss = rawOf(os, raw_order);
      return p;
    }
    p.base = encodePng(ob);
    p.sss = encodePng(os);
    if (ob.w == os.w && ob.h == os.h && ob.w > 0 && ob.h > 0 && ob.px.size() == static_cast<size_t>(ob.w) * ob.h * 4 && os.px.size() == ob.px.size()) {
      p.w = ob.w;
      p.h = ob.h;
      p.sample_base = sampleOf(ob);
      p.sample_sss = sampleOf(os);
    }
    return p;
  }
  bool importPngs(UObject* world, Pngs& p, Shown& out, bool watch_it = false) {  // (game thread)
    UObject* tb = importPng(world, p.base);
    UObject* ts = importPng(world, p.sss);
    if (!tb || !ts) return false;
    root(tb); root(ts);
    out = {tb, ts};
    if (watch_it && p.w > 0 && !p.sample_base.rgba.empty() && !p.sample_sss.rgba.empty() && tb->GetClassPrivate() && ts->GetClassPrivate()) {
      tex_upload::watch(tb, p.w, p.h, p.sample_base, tb->GetClassPrivate()->GetPropertiesSize());
      tex_upload::watch(ts, p.w, p.h, p.sample_sss, ts->GetClassPrivate()->GetPropertiesSize());
    }
    return true;
  }
  std::vector<std::future<Pngs>> g_png_orphans;  // Jobs no longer wanted, dropped once done (never waited on)
  std::atomic<int> g_encoding{0};
  std::future<Pngs> g_tex_job;  // the shown part's edited textures being made (update() puts them on when done)
  Image halved(const Image& im) {  // Every other texel (nearest, so region colors stay exact)
    Image o;
    o.w = (std::max)(1, im.w / 2);
    o.h = (std::max)(1, im.h / 2);
    o.px.resize(static_cast<size_t>(o.w) * o.h * 4);
    for (int y = 0; y < o.h; y++)
      for (int x = 0; x < o.w; x++)
        std::memcpy(&o.px[(static_cast<size_t>(y) * o.w + x) * 4], &im.px[(static_cast<size_t>(y * 2) * im.w + x * 2) * 4], 4);
    return o;
  }
  Pngs encodeHighlight(std::shared_ptr<Worn> w, std::vector<Edit> ed, std::vector<int> sel, bool follow, bool blackout) {  // (worker)
    struct Count { ~Count() { g_encoding--; } } done;
    Image ob, os;
    buildW(*w, follow, ed, sel, ob, os, blackout);
    return {encodePng(halved(ob)), encodePng(halved(os))};
  }
  std::future<Pngs> g_hl_job;       // A highlight being made, either the selection's (off false) or the blackout's (off true)
  bool g_hl_job_off = false;
  std::vector<int> g_hl_job_sel;
  std::string g_hl_job_key;
  std::string g_tex_key;                // Jobs running. One at a time, since each holds about half a GB at 4K.
  Pngs encodeOne(std::shared_ptr<Worn> w, std::vector<Edit> ed, bool follow, PaintBytes paint, int raw_order) {
    struct Count { ~Count() { g_encoding--; } } done;
    return encodeEdited(std::move(w), std::move(ed), follow, std::move(paint), raw_order);
  }
  std::future<Pngs> startEncode(std::shared_ptr<Worn> w, std::vector<Edit> ed, bool follow, PaintBytes paint, int raw_order = 0) {  // Only when none is running.
    g_encoding++;
    try { return std::async(std::launch::async, encodeOne, std::move(w), std::move(ed), follow, std::move(paint), raw_order); }
    catch (...) { g_encoding--; return {}; }  // No thread, so no job. Tried again later.
  }
  void dropPngOrphans() {
    g_png_orphans.erase(std::remove_if(g_png_orphans.begin(), g_png_orphans.end(),
                                       [](auto& f) { return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }),
                        g_png_orphans.end());
  }
  bool importPair(UObject* world, const Image& ob, const Image& os, Shown& out) {
    auto pb = encodePng(ob), ps = encodePng(os);
    UObject* tb = importPng(world, pb);
    UObject* ts = importPng(world, ps);
    if (!tb || !ts) return false;
    root(tb); root(ts);
    out = {tb, ts};
    return true;
  }
  bool makeTextures(UObject* world, const std::vector<Edit>& ed, const std::vector<int>& highlight, Shown& out, bool blackout = false) {
    Image ob, os;
    build(ed, highlight, ob, os, blackout);
    return importPair(world, ob, os, out);
  }
  // A scan frame, at about 1024 texels (enough to keep thin regions, quick to make). Frame 0 is all black. In
  // frame k, the regions whose group number has bit k are light grey, lit and shadow alike (so the light doesn't
  // matter), and the rest are black. Where two groups meet, the bigger region gives up a texel of black in every
  // frame. A pixel blended across the edge then only fades one region's number in or out, and never spells a third.
  std::vector<uint16_t> g_blk;  // the scan frames' region per block (made once per worn color)
  int g_blk_serial = -1, g_blk_major = -1, g_blk_f = -1;
  int g_scan_major = 0;  // the shown part's big region count (small regions may widen in the frames)
  // Frames are 0 all dark, 1 every region lit (each pixel's own lit value), 2..bits+1 one bit of the region's
  // number each, and bits+2 dark again (anything that moved since frame 0 is left out).
  bool makeScanFrame(UObject* world, const std::vector<int>& group, int frame, Shown& out, int cap, int bits) {
    const Worn& w = *g_worn;
    const int f = (std::max)(1, (std::max)(w.base.w, w.base.h) / cap), W = w.base.w / f, H = w.base.h / f;
    if (g_blk_serial != g_worn_serial || g_blk_major != g_scan_major || g_blk_f != f || g_blk.size() != static_cast<size_t>(W) * H) {
      // Each block of f x f texels takes its middle texel's region, unless a small region (a thin line) is in it. Then
      // it takes that one, a bit wider but still there. Big regions scan as they always did. Once per worn color.
      g_blk.assign(static_cast<size_t>(W) * H, 0xFFFF);
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
          uint16_t best = w.owner[static_cast<size_t>(y * f + f / 2) * w.base.w + (x * f + f / 2)];
          for (int by = 0; by < f && f > 1; by++)
            for (int bx = 0; bx < f; bx++) {
              const uint16_t r = w.owner[static_cast<size_t>(y * f + by) * w.base.w + (x * f + bx)];
              if (r != 0xFFFF && r >= g_scan_major && (best == 0xFFFF || best < g_scan_major || r > best)) best = r;
            }
          g_blk[static_cast<size_t>(y) * W + x] = best;
        }
      g_blk_serial = g_worn_serial;
      g_blk_major = g_scan_major;
      g_blk_f = f;
    }
    const std::vector<uint16_t>& blk = g_blk;
    auto groupOf = [&](uint16_t r) { return r != 0xFFFF && r < group.size() ? group[r] : 0; };
    Image ob;
    ob.w = W;
    ob.h = H;
    ob.px.assign(static_cast<size_t>(W) * H * 4, 0);
    for (int y = 0; y < H; y++)
      for (int x = 0; x < W; x++) {
        const size_t q = static_cast<size_t>(y) * W + x;
        const uint16_t r = blk[q];
        const int g = groupOf(r);
        bool on = g > 0 && (frame == 1 || (frame >= 2 && frame <= bits + 1 && (g >> (frame - 2) & 1)));
        for (int dy = -1; on && dy <= 1; dy++)
          for (int dx = -1; on && dx <= 1; dx++) {
            if ((!dx && !dy) || x + dx < 0 || y + dy < 0 || x + dx >= W || y + dy >= H) continue;
            const uint16_t r2 = blk[static_cast<size_t>(y + dy) * W + (x + dx)];
            const int g2 = groupOf(r2);
            if (r2 != r && g2 > 0 && g2 != g && r2 > r) on = false;  // a smaller region's edge (regions go biggest first)
          }
        for (int c = 0; c < 3; c++) ob.px[q * 4 + c] = on ? 210 : 0;  // Alpha 0 means no rim light and no shade gradient
      }
    auto png = encodePng(ob);  // Lit and shadow are alike, so one texture serves both
    UObject* tex = importPng(world, png);
    if (!tex) return false;
    root(tex);
    out = {tex, tex};
    return true;
  }
  UObject* meshOf(UObject* c);  // (below, with the preview)
  const std::vector<Shown>& scanTextures();  // (below, with the scan)
  int bitsFor(int groups) { int b = 0; while ((1 << b) <= groups) b++; return b; }
  bool outlineOnly(UObject* m);  // Defined below, with the material instances' textures
  UObject* gameSss(UObject* m);
  void show(Target& t, const Shown& s, bool scan = false) {  // scan means the mapping scan's frames, not a look
    const bool pw = t.powered && !t.orig_p.empty() && t.orig_p.size() == t.mids.size();
    const bool lp = pw && t.look_p;
    const Shown none;
    const Shown* other = &none;
    if (pw)
      if (auto o = g_shown.find(lp ? partKey(t) : partKey(t) + kPoweredTail); o != g_shown.end()) other = &o->second;
    const Shown& sn = lp ? *other : s;
    const Shown& sp = lp ? s : *other;
    const bool pv = lp && g_open;
    for (size_t i = 0; i < t.mids.size(); i++) {
      if (i < t.items.size() && t.items[i] && (*reinterpret_cast<UObject* const*>(t.items[i]) != t.mids[i] ||
                                               (*reinterpret_cast<const int32_t*>(t.items[i] + 8) & ((1 << 28) | (1 << 29)))))
        continue;  // Gone, so never touched (its object slot is read, as in Kept)
      const bool pb = pw && t.orig_p[i].first && t.orig_p[i].first == t.orig_p.front().first;
      const bool ps = pw && t.orig_p[i].second && t.orig_p[i].second == t.orig_p.front().second;
      const bool outline = outlineOnly(t.mids[i]);
      if (pb) setTexture(t.mids[i], kSkinParamsW[0], sp.base ? sp.base : t.orig_p[i].first);
      if (ps && !(scan && outline)) setTexture(t.mids[i], kSkinParamsW[1], sp.sss ? sp.sss : t.orig_p[i].second);
      if (outline) {  // An outline gets the shadow texture only. The scan reads the part's own texels.
        if (!scan) setTexture(t.mids[i], STR("SssMap"), pv && ps ? (sp.sss ? sp.sss : t.orig_p[i].second) : sn.sss ? sn.sss : gameSss(t.mids[i]));
        continue;
      }
      setTexture(t.mids[i], STR("BaseMap"), pv && pb ? (sp.base ? sp.base : t.orig_p[i].first) : sn.base ? sn.base : t.orig[i].first);
      if (t.orig[i].second == t.orig.front().second)  // A material with an SssMap of its own is left alone
        setTexture(t.mids[i], STR("SssMap"), pv && ps ? (sp.sss ? sp.sss : t.orig_p[i].second) : sn.sss ? sn.sss : t.orig[i].second);
    }
    if (!t.orig.empty())
      for (size_t i = 0; i < t.alias_mids.size() && i < t.alias_items.size(); i++)
        if (t.alias_items[i] && *reinterpret_cast<UObject* const*>(t.alias_items[i]) == t.alias_mids[i] && !(*reinterpret_cast<const int32_t*>(t.alias_items[i] + 8) & ((1 << 28) | (1 << 29)))) aliasSwap(t.alias_mids[i], t.orig.front().first, t.orig.front().second, sn.base, sn.sss);
  }
  bool anyEdit(const std::vector<Edit>& ed) {
    return std::any_of(ed.begin(), ed.end(), [](const Edit& e) { return e.has_lit || e.has_shadow; });
  }
