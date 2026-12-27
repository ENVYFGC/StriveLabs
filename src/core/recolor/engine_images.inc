  using Clock = std::chrono::steady_clock;
  std::filesystem::path g_dir;
  // Recovered unsaved changes waiting to be read (see recovery, below).
  std::map<std::string, std::filesystem::path> g_edit_restore;  // target key -> its recovered edits file
  std::map<std::string, std::filesystem::path> g_fx_restore;    // slot -> its recovered effect colors
  std::map<std::string, std::filesystem::path> g_cap_restore;   // slot ("SOL/Color08") -> its recovered captured effect colors

  std::string narrow(const StringType& s) {
    std::string o;
    for (auto c : s) o += c < 0x80 ? static_cast<char>(c) : '?';
    return o;
  }

  // ---- engine calls ---------------------------------------------------------------
  UFunction* fn(const TCHAR* path) { return UObjectGlobals::StaticFindObject<UFunction*>(nullptr, nullptr, path); }
  UObject* cdo(const TCHAR* path) { return UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, path); }

  int numMaterials(UObject* comp) {
    static UFunction* f = fn(STR("/Script/Engine.PrimitiveComponent:GetNumMaterials"));
    if (!f) return 0;
    alignas(8) uint8_t p[16] = {};
    comp->ProcessEvent(f, p);
    return *reinterpret_cast<int*>(p);
  }
  UObject* material(UObject* comp, int i) {
    static UFunction* f = fn(STR("/Script/Engine.PrimitiveComponent:GetMaterial"));
    if (!f) return nullptr;
    struct { int32_t index; int32_t pad; UObject* ret; } p{i, 0, nullptr};
    comp->ProcessEvent(f, &p);
    return p.ret;
  }
  UObject* getTexture(UObject* mid, const TCHAR* param) {
    static UFunction* f = fn(STR("/Script/Engine.MaterialInstanceDynamic:K2_GetTextureParameterValue"));
    if (!f || !mid || !mid->GetClassPrivate() || narrow(mid->GetClassPrivate()->GetName()).find("MaterialInstanceDynamic") == std::string::npos)
      return nullptr;  // a dynamic material's function, not to be called on anything else
    struct { FName name; UObject* ret; } p{FName(param, FNAME_Add), nullptr};
    mid->ProcessEvent(f, &p);
    return p.ret;
  }
  void setTexture(UObject* mid, const TCHAR* param, UObject* tex) {
    static UFunction* f = fn(STR("/Script/Engine.MaterialInstanceDynamic:SetTextureParameterValue"));
    if (!f || !tex) return;
    struct { FName name; UObject* value; } p{FName(param, FNAME_Add), tex};
    mid->ProcessEvent(f, &p);
  }
  UObject* parentOf(UObject* m) {
    auto* p = m->GetValuePtrByPropertyNameInChain<UObject*>(STR("Parent"));
    return p ? *p : nullptr;
  }
  // The color material this one was made from, if any: ".../ColorNN/MI_<kind>_BASE", kind "MAIN"
  // (the body), "WEP" (the weapon) or another part's (Dizzy's MAIN1, Venom's BALL, ...).
  // Color materials not named MI_<KIND>_BASE whose texture no such part uses, taken as parts of their own
  // (discover() decides): full name -> kind; and per character/kind the material's own name, to read the colors.
  // Kept on disk (cache/<CHR>/extra_parts.txt) so the menus know them before any fight, in every color slot.
  std::map<std::string, std::string> g_extra_mi;      // "CHR/MI_NAME" (upper case) -> kind
  std::map<std::string, std::wstring> g_extra_read;   // "CHR/KIND" -> the material's own name
  std::map<std::string, std::wstring> g_extra_pkg;
  bool slotOfPath(const std::string& name, std::string& chr, std::string& color);
  std::string extraKey(const std::string& full) {  // "CHR/MI_NAME" for a color material's full name, or "" if it isn't one
    std::string chr, color;
    const size_t dot = full.rfind('.');
    if (dot == std::string::npos || !slotOfPath(full, chr, color)) return {};
    std::string k = chr + "/" + full.substr(dot + 1);
    for (auto& ch : k) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return k;
  }
  // Gets the kind from any color material's name.
  // "MI_DI_FLARE_UNIQUEC" -> "DI_FLARE_UNIQUEC", "MI_WEP_BASE2" -> "WEP2".
  std::string equipTail(const std::string& path) {
    const size_t at = path.find("/Common/Equip/Equip");
    if (at == std::string::npos || path.size() < at + 22 || path[at + 21] != '/') return {};
    const char a = path[at + 19], b = path[at + 20];
    if (!std::isdigit(static_cast<unsigned char>(a)) || !std::isdigit(static_cast<unsigned char>(b))) return {};
    return std::string("_E") + a + b;
  }
  std::string equipOf(const std::string& kind) {
    const size_t n = kind.size();
    return n > 4 && kind[n - 4] == '_' && kind[n - 3] == 'E' && std::isdigit(static_cast<unsigned char>(kind[n - 2])) &&
           std::isdigit(static_cast<unsigned char>(kind[n - 1])) ? kind.substr(n - 2) : std::string();
  }
  std::string unequipped(const std::string& kind) { return equipOf(kind).empty() ? kind : kind.substr(0, kind.size() - 4); }
  bool kindOfName(const std::string& full, std::string& kind) {
    const size_t dot = full.rfind(".MI_");
    if (dot == std::string::npos) return false;
    kind = full.substr(dot + 4);
    for (auto& ch : kind) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    for (size_t at; (at = kind.find("_BASE")) != std::string::npos;) kind.erase(at, 5);
    return !kind.empty() && kind.size() <= 24 && std::all_of(kind.begin(), kind.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
  }
  UObject* extraSource(UObject* m, std::string& name, std::string& kind) {  // A candidate is any color material up the chain.
    for (int depth = 0; m && depth < 6; depth++, m = parentOf(m)) {
      name = narrow(m->GetFullName());
      if (name.find("/Material/Color") != std::string::npos && kindOfName(name, kind)) return m;
    }
    name.clear();
    return nullptr;
  }
  UObject* colorSource(UObject* m, std::string& name, std::string& kind) {
    for (int depth = 0; m && depth < 6; depth++, m = parentOf(m)) {
      name = narrow(m->GetFullName());
      if (name.find("/Material/Color") == std::string::npos) continue;
      if (!g_extra_mi.empty())
        if (auto x = g_extra_mi.find(extraKey(name)); x != g_extra_mi.end()) { kind = x->second; return m; }  // One of those, and approved.
      const size_t dot = name.rfind(".MI_");
      if (dot == std::string::npos || name.size() < dot + 10 || _stricmp(name.c_str() + name.size() - 5, "_BASE") != 0) continue;
      kind = name.substr(dot + 4, name.size() - 5 - (dot + 4));
      for (auto& ch : kind) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));  // So the files always use one spelling.
      kind += equipTail(name);
      if (!kind.empty() && kind.size() <= 24 &&
          std::all_of(kind.begin(), kind.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }))
        return m;  // The kind is what the cache files are named after.
    }
    name.clear();
    return nullptr;
  }
  using object_scan::allOf;
  std::vector<UObject*> fighters() {
    // Found once per fight (a scan of every loaded object), then kept while every one of them is still alive: a
    // position reset keeps the same fighters, a new fight's are found again
    struct Held {  // (as Kept below: still in its slot of the object list, not being destroyed)
      UObject* obj; const uint8_t* item;
      bool alive() const { return item && *reinterpret_cast<UObject* const*>(item) == obj && !(*reinterpret_cast<const int32_t*>(item + 8) & ((1 << 28) | (1 << 29))); }
    };
    static std::vector<Held> kept;
    static void* kept_for = nullptr;
    void* const fight = asw_engine::get();
    // (a slot reused by another object while updates paused is caught by its class; fewer than 2 fighters
    // isn't trusted, as the second may spawn later)
    auto isPawn = [](UObject* o) {
      for (UStruct* k = o->GetClassPrivate(); k; k = k->GetSuperStruct()) if (k->GetName() == STR("REDPawnPlayer")) return true;
      return false;
    };
    if (fight && fight == kept_for && kept.size() >= 2 && std::all_of(kept.begin(), kept.end(), [&](const Held& k) { return k.alive() && isPawn(k.obj); })) {
      std::vector<UObject*> out;
      for (const Held& k : kept) out.push_back(k.obj);
      return out;
    }
    std::vector<UObject*> pawns;
    allOf(STR("REDPawnPlayer"), pawns);
    pawns.erase(std::remove_if(pawns.begin(), pawns.end(), [](UObject* p) {
      return p->GetFullName().find(STR("PersistentLevel")) == StringType::npos;
    }), pawns.end());
    std::sort(pawns.begin(), pawns.end());
    kept.clear();
    for (UObject* p : pawns) kept.push_back({p, reinterpret_cast<const uint8_t*>(p->GetObjectItem())});
    kept_for = pawns.empty() ? nullptr : fight;
    return pawns;
  }
  std::vector<UObject*> fighterParts() {  // Each fighter's own meshes (asked of it, not a scan of every loaded object)
    static UClass* skel = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.SkeletalMeshComponent"));
    std::vector<UObject*> out;
    if (!skel) return out;
    for (UObject* pawn : fighters()) {
      try {  // (UE4SS throws if the engine lacks the function: no meshes, never a throw out of the battle hook)
        auto comps = static_cast<AActor*>(pawn)->K2_GetComponentsByClass(skel);
        for (UObject* c : comps)
          if (c && c->GetOuterPrivate() == pawn) out.push_back(c);  // (as the scan found them: the fighter's own)
      } catch (...) {}
    }
    return out;
  }
  UObject* renderLib() { static UObject* l = cdo(STR("/Script/Engine.Default__KismetRenderingLibrary")); return l; }
  int sizeOf(UObject* tex, const TCHAR* f) {
    UFunction* fnc = tex->GetFunctionByNameInChain(f);
    if (!fnc) return 0;
    alignas(8) uint8_t p[16] = {};
    tex->ProcessEvent(fnc, p);
    return *reinterpret_cast<int*>(p);
  }
  // A texture drawn 1:1 into a render target and saved by the engine as a PNG.
  bool drawToFile(UObject* world, UObject* tex, int w, int h, const std::filesystem::path& out) {
    static UFunction* create = fn(STR("/Script/Engine.KismetRenderingLibrary:CreateRenderTarget2D"));
    static UFunction* begin = fn(STR("/Script/Engine.KismetRenderingLibrary:BeginDrawCanvasToRenderTarget"));
    static UFunction* end = fn(STR("/Script/Engine.KismetRenderingLibrary:EndDrawCanvasToRenderTarget"));
    static UFunction* save = fn(STR("/Script/Engine.KismetRenderingLibrary:ExportRenderTarget"));
    static UFunction* release = fn(STR("/Script/Engine.KismetRenderingLibrary:ReleaseRenderTarget2D"));
    static UFunction* draw = fn(STR("/Script/Engine.Canvas:K2_DrawTexture"));
    if (!renderLib() || !create || !begin || !end || !save || !draw) return false;
    alignas(16) uint8_t c[0x40] = {};
    *reinterpret_cast<UObject**>(c) = world;
    *reinterpret_cast<int*>(c + 0x08) = w;
    *reinterpret_cast<int*>(c + 0x0C) = h;
    c[0x10] = 2;  // RTF_RGBA8, clear color 0, no mips
    renderLib()->ProcessEvent(create, c);
    UObject* rt = *reinterpret_cast<UObject**>(c + 0x28);
    if (!rt) return false;
    alignas(16) uint8_t b[0x80] = {};
    *reinterpret_cast<UObject**>(b) = world;
    *reinterpret_cast<UObject**>(b + 0x08) = rt;
    renderLib()->ProcessEvent(begin, b);
    UObject* canvas = *reinterpret_cast<UObject**>(b + 0x10);
    if (canvas) {
      alignas(16) uint8_t dp[0x60] = {};
      *reinterpret_cast<UObject**>(dp) = tex;
      *reinterpret_cast<float*>(dp + 0x10) = static_cast<float>(w);
      *reinterpret_cast<float*>(dp + 0x14) = static_cast<float>(h);
      *reinterpret_cast<float*>(dp + 0x20) = 1.0f;
      *reinterpret_cast<float*>(dp + 0x24) = 1.0f;
      const float white[4] = {1, 1, 1, 1};
      std::memcpy(dp + 0x28, white, sizeof(white));
      dp[0x38] = 0;  // BLEND_Opaque
      *reinterpret_cast<float*>(dp + 0x40) = 0.5f;
      *reinterpret_cast<float*>(dp + 0x44) = 0.5f;
      canvas->ProcessEvent(draw, dp);
    }
    alignas(16) uint8_t e[0x60] = {};
    *reinterpret_cast<UObject**>(e) = world;
    std::memcpy(e + 0x08, b + 0x20, 0x40);
    renderLib()->ProcessEvent(end, e);
    if (canvas) {
      struct { UObject* world; UObject* rt; FString dir; FString name; } x{world, rt, FString(out.parent_path().wstring().c_str()),
                                                                            FString(out.filename().wstring().c_str())};
      renderLib()->ProcessEvent(save, &x);
    }
    if (release) { struct { UObject* rt; } r{rt}; renderLib()->ProcessEvent(release, &r); }
    std::error_code ec;
    return canvas && std::filesystem::exists(out, ec);
  }
  UObject* loadAsset(const std::wstring& path) {
    static UFunction* f = fn(STR("/Script/Engine.KismetSystemLibrary:LoadAsset_Blocking"));
    static UObject* sys = cdo(STR("/Script/Engine.Default__KismetSystemLibrary"));
    if (!f || !sys) return nullptr;
    struct {
      int32_t weak_index = -1, weak_serial = 0;  // TSoftObjectPtr is a weak pointer, a tag, then the soft path
      int32_t tag = 0, pad = 0;
      FName asset;
      FString sub;
      UObject* ret = nullptr;
    } p;
    static_assert(offsetof(decltype(p), ret) == 0x28, "LoadAsset_Blocking layout");
    p.asset = FName(path.c_str(), FNAME_Add);
    sys->ProcessEvent(f, &p);
    return p.ret;
  }
  // The color material's own texture for a parameter. Each list entry is 0x28 bytes, with the name first and the
  // texture at +0x10.
  UObject* micTexture(UObject* mic, const char* param) {
    struct Arr { uint8_t* data; int32_t num, max; };
    auto* arr = reinterpret_cast<Arr*>(reinterpret_cast<uint8_t*>(mic) + 0x100);
    for (int k = 0; arr->data && k < arr->num && k < 32; k++) {
      uint8_t* el = arr->data + k * 0x28;
      if (narrow(reinterpret_cast<FName*>(el)->ToString()) == param) return *reinterpret_cast<UObject**>(el + 0x10);
    }
    return nullptr;
  }
  UObject* importPng(UObject* world, std::vector<uint8_t>& png) {
    static UFunction* f = fn(STR("/Script/Engine.KismetRenderingLibrary:ImportBufferAsTexture2D"));
    if (!f || !renderLib()) return nullptr;
    struct { UObject* world; uint8_t* data; int32_t num, max; UObject* ret; } p{world, png.data(), static_cast<int32_t>(png.size()),
                                                                                static_cast<int32_t>(png.size()), nullptr};
    renderLib()->ProcessEvent(f, &p);
    return p.ret;
  }
  // Bones. The parameter blocks follow the engine's offsets, since FName may be 8-aligned in our headers.
  struct Vec { float x = 0, y = 0, z = 0; };
  int numBones(UObject* comp) {
    static UFunction* f = fn(STR("/Script/Engine.SkinnedMeshComponent:GetNumBones"));
    if (!f) return 0;
    alignas(8) uint8_t p[16] = {};
    comp->ProcessEvent(f, p);
    return *reinterpret_cast<int*>(p);
  }
  FName boneName(UObject* comp, int i) {
    static UFunction* f = fn(STR("/Script/Engine.SkinnedMeshComponent:GetBoneName"));
    alignas(8) uint8_t p[16] = {};  // BoneIndex at 0, ReturnValue at 4
    FName name;
    if (!f) return name;
    *reinterpret_cast<int32_t*>(p) = i;
    comp->ProcessEvent(f, p);
    std::memcpy(&name, p + 4, sizeof(FName));
    return name;
  }
  Vec socketAt(UObject* comp, const FName& name) {
    static UFunction* f = fn(STR("/Script/Engine.SceneComponent:GetSocketLocation"));
    alignas(8) uint8_t p[32] = {};  // InSocketName at 0, ReturnValue at 8
    Vec v;
    if (!f) return v;
    std::memcpy(p, &name, sizeof(FName));
    comp->ProcessEvent(f, p);
    std::memcpy(&v, p + 8, sizeof(v));
    return v;
  }

  // ---- images -----------------------------------------------------------------------
  struct Image { int w = 0, h = 0; std::vector<uint8_t> px; };  // RGBA8
  constexpr UINT kImageMax = 8192;
  bool decodePng(const std::filesystem::path& file, Image& out) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* wic = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    UINT w = 0, h = 0;
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
              SUCCEEDED(wic->CreateDecoderFromFilename(file.wstring().c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
              SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(wic->CreateFormatConverter(&conv)) &&
              SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) &&
              SUCCEEDED(conv->GetSize(&w, &h)) && w > 0 && h > 0 && w <= kImageMax && h <= kImageMax;
    if (ok) {
      out.w = static_cast<int>(w); out.h = static_cast<int>(h);
      out.px.resize(static_cast<size_t>(w) * h * 4);
      ok = SUCCEEDED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(out.px.size()), out.px.data()));
    }
    for (IUnknown* u : {static_cast<IUnknown*>(conv), static_cast<IUnknown*>(frame), static_cast<IUnknown*>(dec), static_cast<IUnknown*>(wic)})
      if (u) u->Release();
    return ok;
  }
  bool imageSize(const std::filesystem::path& file, UINT& w, UINT& h) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* wic = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    const bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
                    SUCCEEDED(wic->CreateDecoderFromFilename(file.wstring().c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
                    SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&w, &h));
    for (IUnknown* u : {static_cast<IUnknown*>(frame), static_cast<IUnknown*>(dec), static_cast<IUnknown*>(wic)})
      if (u) u->Release();
    return ok;
  }
  // PNG with stored (uncompressed) deflate blocks. It takes no time to compress and the engine reads it fine.
  uint32_t crc32(const uint8_t* d, size_t n, uint32_t c = 0xFFFFFFFFu) {
    static const std::array<uint32_t, 256> table = [] {  // Made once and thread safe, since workers encode too.
      std::array<uint32_t, 256> t{};
      for (uint32_t i = 0; i < 256; i++) {
        uint32_t v = i;
        for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
        t[i] = v;
      }
      return t;
    }();
    for (size_t i = 0; i < n; i++) c = table[(c ^ d[i]) & 0xFF] ^ (c >> 8);
    return c;
  }
  // The game's color textures are linear (SRGB off); a texture imported by the engine is sRGB,
  // so the GPU would decode ours and everything would come out darker. Encoding the colors
  // with the sRGB curve first makes that decode land back on the values we mean.
  uint8_t toSrgb(uint8_t v) {
    static const std::array<uint8_t, 256> lut = [] {  // Made once and thread safe.
      std::array<uint8_t, 256> t{};
      for (int i = 0; i < 256; i++) {
        const double x = i / 255.0;
        const double s = x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
        t[static_cast<size_t>(i)] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(s * 255.0)), 0, 255));
      }
      return t;
    }();
    return lut[v];
  }
  std::vector<uint8_t> encodePng(const Image& im, bool for_import = true, bool pack = false) {
    std::vector<uint8_t> raw;  // Filter byte 0, then the row. For import the colors are sRGB encoded and alpha is left as is.
    const size_t row = static_cast<size_t>(im.w) * 4;
    raw.reserve((row + 1) * im.h);
    for (int y = 0; y < im.h; y++) {
      raw.push_back(0);
      const size_t start = raw.size();
      raw.insert(raw.end(), im.px.begin() + y * row, im.px.begin() + (y + 1) * row);
      for (size_t i = start; for_import && i < raw.size(); i += 4) {
        raw[i] = toSrgb(raw[i]); raw[i + 1] = toSrgb(raw[i + 1]); raw[i + 2] = toSrgb(raw[i + 2]);
      }
    }
    std::vector<uint8_t> z;
    if (pack) z = bake::zlibPack(raw);
    const bool stored = z.empty();
    if (stored) {
      z = {0x78, 0x01};
      for (size_t at = 0; at < raw.size();) {
        const size_t n = (std::min)(raw.size() - at, static_cast<size_t>(65535));
        const bool last = at + n == raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back(n & 0xFF); z.push_back(n >> 8);
        z.push_back(~n & 0xFF); z.push_back((~n >> 8) & 0xFF);
        z.insert(z.end(), raw.begin() + at, raw.begin() + at + n);
        at += n;
      }
      uint32_t a = 1, b = 0;
      for (size_t i = 0; i < raw.size();) {  // adler32, in chunks so the sums can't overflow
        const size_t end = (std::min)(raw.size(), i + 5552);
        for (; i < end; i++) { a += raw[i]; b += a; }
        a %= 65521; b %= 65521;
      }
      const uint32_t adler = (b << 16) | a;
      for (int s = 24; s >= 0; s -= 8) z.push_back((adler >> s) & 0xFF);
    }
    std::vector<uint8_t> out{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
      const uint32_t n = static_cast<uint32_t>(data.size());
      for (int s = 24; s >= 0; s -= 8) out.push_back((n >> s) & 0xFF);
      const size_t start = out.size();
      out.insert(out.end(), type, type + 4);
      out.insert(out.end(), data.begin(), data.end());
      const uint32_t c = crc32(out.data() + start, out.size() - start) ^ 0xFFFFFFFFu;
      for (int s = 24; s >= 0; s -= 8) out.push_back((c >> s) & 0xFF);
    };
    std::vector<uint8_t> ihdr(13);
    for (int s = 0; s < 4; s++) { ihdr[s] = (im.w >> (24 - 8 * s)) & 0xFF; ihdr[4 + s] = (im.h >> (24 - 8 * s)) & 0xFF; }
    ihdr[8] = 8; ihdr[9] = 6;  // 8 bits, RGBA
    chunk("IHDR", ihdr);
    chunk("IDAT", z);
    chunk("IEND", {});
    return out;
  }
  uint32_t rgbAt(const Image& im, size_t p) { return (uint32_t(im.px[p * 4]) << 16) | (uint32_t(im.px[p * 4 + 1]) << 8) | im.px[p * 4 + 2]; }
  int dist2(uint32_t a, uint32_t b) {
    const int dr = int(a >> 16 & 0xFF) - int(b >> 16 & 0xFF), dg = int(a >> 8 & 0xFF) - int(b >> 8 & 0xFF), db = int(a & 0xFF) - int(b & 0xFF);
    return dr * dr + dg * dg + db * db;
  }
