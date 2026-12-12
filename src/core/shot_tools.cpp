#include "shot_tools.h"
#include "arcsys.h"
#include "combo_log.h"
#include "object_scan.h"

#include <Unreal/AActor.hpp>
#include <Unreal/CoreUObject/UObject/Class.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Unreal/FMemory.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

using namespace RC;
using namespace RC::Unreal;

namespace shot_tools {
namespace {
  struct Kept {
    UObject* obj = nullptr;
    const uint8_t* item = nullptr;
    UClass* cls = nullptr;
    bool alive() const {
      return item && *reinterpret_cast<UObject* const*>(item) == obj &&
             !(*reinterpret_cast<const int32_t*>(item + 8) & ((1 << 28) | (1 << 29))) && obj->GetClassPrivate() == cls;
    }
  };
  Kept keep(UObject* o) { return {o, o ? reinterpret_cast<const uint8_t*>(o->GetObjectItem()) : nullptr, o ? o->GetClassPrivate() : nullptr}; }
  struct Arr { UObject** data; int32_t num, max; };
  struct Vec { float x = 0, y = 0, z = 0; };
  constexpr int32_t kBuf = 512;
  constexpr int kStageEvery = 30, kPawnsEvery = 30, kPawnsEveryAfterMiss = 300;
  constexpr float kBackdropScale = 4000.0f;
  constexpr int kUnhittableFrames = 3;

  std::atomic<int> g_want_hide{0}, g_want_boxes{0}, g_want_stage{0};

  void* g_fight = nullptr;
  Kept g_pawn[2];
  bool g_pawns_told = false, g_pawns_said = false;
  int g_pawns_wait = 0;
  int g_hidden_side = 0;
  Kept g_hidden_pawn;
  std::string g_hidden_code;
  bool g_mirror = false;
  std::vector<Kept> g_pool;
  std::vector<Kept> g_fx_hidden;
  std::vector<Kept> g_parts_off;
  std::vector<Kept> g_all_pawns;
  std::vector<Kept> g_extras, g_extras_hid;
  int g_hide_ticks = 0, g_hide_resets = 0;
  std::map<UObject*, bool> g_tpl_theirs;
  bool g_pool_scanned = false;
  std::mutex g_new_m;
  std::vector<Kept> g_new;
  bool g_stage_said = false;
  int g_stage_on = 0, g_stage_wait = 0;
  std::vector<Kept> g_stage_hidden;
  Kept g_backdrop, g_backdrop_mat;
  bool g_backdrop_failed = false;

  std::string narrow(const StringType& s) { return std::string(s.begin(), s.end()); }
  UFunction* fn(const TCHAR* path) { return UObjectGlobals::StaticFindObject<UFunction*>(nullptr, nullptr, path); }
  UObject* obj(const TCHAR* path) { return UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, path); }
  int32_t at(UFunction* f, const TCHAR* name) {
    FProperty* p = f ? f->GetPropertyByName(name) : nullptr;
    if (!p || f->GetPropertiesSize() > kBuf || !p->IsInContainer(kBuf)) return -1;
    return p->GetOffset_Internal();
  }
  UObject* world() { return ::UWorld::GWorld ? reinterpret_cast<UObject*>(*::UWorld::GWorld) : nullptr; }

  bool actorHidden(UObject* a) {
    static FBoolProperty* p = nullptr;
    if (!p && a) p = CastField<FBoolProperty>(a->GetPropertyByNameInChain(STR("bHidden")));
    return p && a && p->GetPropertyValueInContainer(a);
  }
  bool compHidden(UObject* c) {
    static FBoolProperty* p = nullptr;
    if (!p && c) p = CastField<FBoolProperty>(c->GetPropertyByNameInChain(STR("bHiddenInGame")));
    return p && c && p->GetPropertyValueInContainer(c);
  }
  void setActorHidden(UObject* a, bool on) {
    static UFunction* f = fn(STR("/Script/Engine.Actor:SetActorHiddenInGame"));
    if (!f || !a) return;
    alignas(8) uint8_t p[8] = {static_cast<uint8_t>(on)};
    a->ProcessEvent(f, p);
  }
  void setCompHidden(UObject* c, bool on) {
    static UFunction* f = fn(STR("/Script/Engine.SceneComponent:SetHiddenInGame"));
    if (!f || !c) return;
    alignas(8) uint8_t p[8] = {static_cast<uint8_t>(on), 0};
    c->ProcessEvent(f, p);
  }
  Vec actorAt(UObject* a) {
    static UFunction* f = fn(STR("/Script/Engine.Actor:K2_GetActorLocation"));
    Vec v;
    if (!f || !a) return v;
    alignas(8) uint8_t p[16] = {};
    a->ProcessEvent(f, p);
    std::memcpy(&v, p, sizeof(v));
    return v;
  }
  bool playerAt(int side, Vec& out) {
    auto* engine = asw_engine::get();
    auto* scene = asw_scene::get();
    if (!engine || !scene) return false;
    const asw_entity* e = reinterpret_cast<const asw_entity*>(engine->players[side].entity);
    if (!e) return false;
    SimpleFVector p{static_cast<float>(e->get_pos_x()) * asw_engine::COORD_SCALE / 1000.0f, 0.0f, static_cast<float>(e->get_pos_y()) * asw_engine::COORD_SCALE / 1000.0f};
    scene->camera_transform(&p, nullptr);
    out = {p.x, p.y, p.z};
    return true;
  }
  float dist(const Vec& a, const Vec& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }

  std::string codeOfPath(const std::string& path) {
    const size_t c = path.find("/Chara/");
    if (c == std::string::npos || path.size() < c + 11 || path[c + 10] != '/') return {};
    return path.substr(c + 7, 3);
  }
  std::string codeOfPawn(UObject* pawn) {
    static UClass* skel = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.MeshComponent"));
    if (!skel || !pawn) return {};
    try {
      auto comps = static_cast<AActor*>(pawn)->K2_GetComponentsByClass(skel);
      for (UObject* c : comps) {
        auto** m = c ? c->GetValuePtrByPropertyNameInChain<UObject*>(STR("SkeletalMesh")) : nullptr;
        if (!m && c) m = c->GetValuePtrByPropertyNameInChain<UObject*>(STR("StaticMesh"));
        if (!m || !*m) continue;
        const std::string code = codeOfPath(narrow((*m)->GetPathName()));
        if (!code.empty()) return code;
      }
    } catch (...) {}
    return {};
  }

  bool onShow(UObject* pawn) {
    static UClass* skel = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.SkeletalMeshComponent"));
    static UFunction* visible = fn(STR("/Script/Engine.SceneComponent:IsVisible"));
    if (!skel || !visible || !pawn || actorHidden(pawn)) return false;
    try {
      auto comps = static_cast<AActor*>(pawn)->K2_GetComponentsByClass(skel);
      for (UObject* c : comps) {
        if (!c || compHidden(c)) continue;
        alignas(8) uint8_t p[8] = {};
        c->ProcessEvent(visible, p);
        if (p[0]) return true;
      }
    } catch (...) {}
    return false;
  }
  void tellPawns() {
    if (g_pawns_told && g_pawn[0].alive() && g_pawn[1].alive()) return;
    g_pawns_told = false;
    if (g_pawns_wait-- > 0) return;
    g_pawns_wait = kPawnsEvery;
    std::vector<UObject*> pawns;
    object_scan::allOf(STR("REDPawnPlayer"), pawns);
    UObject* w = world();
    pawns.erase(std::remove_if(pawns.begin(), pawns.end(), [&](UObject* p) {
      UObject* level = p->GetOuterPrivate();
      return !level || level->GetOuterPrivate() != w;
    }), pawns.end());
    g_all_pawns.clear();
    for (UObject* pw : pawns) g_all_pawns.push_back(keep(pw));
    Vec w0, w1;
    const bool placed = playerAt(0, w0) && playerAt(1, w1);
    if (placed && dist(w0, w1) < 60.0f) return;
    int best[2] = {-1, -1};
    float near[2] = {1e9f, 1e9f}, next[2] = {1e9f, 1e9f};
    for (size_t i = 0; placed && i < pawns.size(); i++) {
      const Vec at = actorAt(pawns[i]);
      const float d[2] = {dist(at, w0), dist(at, w1)};
      for (int s = 0; s < 2; s++) {
        if (d[s] < near[s]) { next[s] = near[s]; near[s] = d[s]; best[s] = static_cast<int>(i); }
        else if (d[s] < next[s]) next[s] = d[s];
      }
    }
    bool told = placed && best[0] >= 0 && best[1] >= 0 && best[0] != best[1] && near[0] < 30.0f && near[1] < 30.0f && next[0] - near[0] > 30.0f && next[1] - near[1] > 30.0f &&
                onShow(pawns[static_cast<size_t>(best[0])]) && onShow(pawns[static_cast<size_t>(best[1])]);
    if (!told && placed) {
      std::vector<UObject*> shown;
      for (UObject* pw : pawns) if (onShow(pw)) shown.push_back(pw);
      if (shown.size() == 2) {
        const Vec a = actorAt(shown[0]), b = actorAt(shown[1]);
        const float direct = dist(a, w0) + dist(b, w1), swapped = dist(a, w1) + dist(b, w0);
        if (std::fabs(direct - swapped) > 40.0f) {
          pawns = shown;
          best[0] = direct < swapped ? 0 : 1;
          best[1] = 1 - best[0];
          told = true;
          COMBO_LOG("shot tools: sides told from the two models on show (" + std::to_string(static_cast<int>(direct)) + " against " + std::to_string(static_cast<int>(swapped)) + ")");
        }
      } else if (!g_pawns_said) COMBO_LOG("shot tools: " + std::to_string(shown.size()) + " fighter models on show");
    }
    if (!told) {
      if (!g_pawns_said) {
        g_pawns_said = true;
        COMBO_LOG("shot tools: " + std::to_string(pawns.size()) + " fighter models, sides not told yet: nearest to P1 at " + std::to_string(static_cast<int>(near[0])) + " then " +
                  std::to_string(static_cast<int>(next[0])) + ", to P2 at " + std::to_string(static_cast<int>(near[1])) + " then " + std::to_string(static_cast<int>(next[1])));
      }
      g_pawns_wait = kPawnsEveryAfterMiss;
      return;
    }
    g_pawn[0] = keep(pawns[static_cast<size_t>(best[0])]);
    g_pawn[1] = keep(pawns[static_cast<size_t>(best[1])]);
    g_pawns_told = true;
    const std::string c0 = codeOfPawn(g_pawn[0].obj), c1 = codeOfPawn(g_pawn[1].obj);
    g_mirror = c0 == c1;
    COMBO_LOG("shot tools: P1 is " + narrow(g_pawn[0].obj->GetName()) + " (" + c0 + "), P2 is " + narrow(g_pawn[1].obj->GetName()) + " (" + c1 + ")");
  }

  bool listActors(std::vector<UObject*>& out) {
    static UFunction* list = fn(STR("/Script/Engine.GameplayStatics:GetAllActorsOfClass"));
    static UObject* statics = obj(STR("/Script/Engine.Default__GameplayStatics"));
    static UObject* actor_class = obj(STR("/Script/Engine.Actor"));
    static const int32_t l_world = at(list, STR("WorldContextObject")), l_class = at(list, STR("ActorClass")), l_out = at(list, STR("OutActors"));
    UObject* w = world();
    if (!list || !statics || !actor_class || !w || l_world < 0 || l_class < 0 || l_out < 0) return false;
    alignas(16) uint8_t p[kBuf] = {};
    *reinterpret_cast<UObject**>(p + l_world) = w;
    *reinterpret_cast<UObject**>(p + l_class) = actor_class;
    statics->ProcessEvent(list, p);
    Arr a;
    std::memcpy(&a, p + l_out, sizeof(a));
    for (int32_t i = 0; a.data && i < a.num; i++) if (a.data[i]) out.push_back(a.data[i]);
    if (a.data) (*GMalloc)->Free(a.data);
    return true;
  }
  void findExtras() {
    if (g_mirror || g_hidden_code.empty()) return;
    std::vector<UObject*> actors;
    if (!listActors(actors)) return;
    for (UObject* a : actors) {
      if (a == g_pawn[0].obj || a == g_pawn[1].obj || a == g_hidden_pawn.obj || !a->GetClassPrivate()) continue;
      const std::string cls = narrow(a->GetClassPrivate()->GetName());
      if (cls.find("Camera") != std::string::npos) continue;
      if (std::any_of(g_extras.begin(), g_extras.end(), [&](const Kept& k) { return k.obj == a; })) continue;
      if (codeOfPawn(a) != g_hidden_code) continue;
      g_extras.push_back(keep(a));
      COMBO_LOG("shot tools: " + cls + " " + narrow(a->GetName()) + " draws " + g_hidden_code + " models too: hidden with the fighter");
    }
  }
  void scanPool() {
    std::vector<UObject*> all;
    object_scan::allOf(STR("ParticleSystemComponent"), all);
    g_pool.clear();
    for (UObject* psc : all) {
      UObject* outer = psc->GetOuterPrivate();
      if (!outer || !outer->GetClassPrivate()) continue;
      if (narrow(outer->GetClassPrivate()->GetName()).find("PSCManager") == std::string::npos || narrow(outer->GetName()).rfind("Default__", 0) == 0) continue;
      g_pool.push_back(keep(psc));
    }
    COMBO_LOG("shot tools: " + std::to_string(g_pool.size()) + " pooled effect components");
  }
  bool theirs(UObject* psc) {
    static std::ptrdiff_t att = -1, tpl = -1;
    if (att < 0) {
      auto* a = psc->GetValuePtrByPropertyNameInChain<UObject*>(STR("AttachParent"));
      att = a ? reinterpret_cast<uint8_t*>(a) - reinterpret_cast<uint8_t*>(psc) : 0;
      auto* t = psc->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
      tpl = t ? reinterpret_cast<uint8_t*>(t) - reinterpret_cast<uint8_t*>(psc) : 0;
    }
    UObject* c = psc;
    for (int depth = 0; att > 0 && c && depth < 16; depth++) {
      UObject* parent = *reinterpret_cast<UObject**>(reinterpret_cast<uint8_t*>(c) + att);
      if (!parent) break;
      if (parent->GetOuterPrivate() == g_hidden_pawn.obj) return true;
      c = parent;
    }
    if (g_mirror || g_hidden_code.empty() || tpl <= 0) return false;
    UObject* t = *reinterpret_cast<UObject**>(reinterpret_cast<uint8_t*>(psc) + tpl);
    if (!t) return false;
    auto known = g_tpl_theirs.find(t);
    if (known == g_tpl_theirs.end()) known = g_tpl_theirs.emplace(t, codeOfPath(narrow(t->GetPathName())) == g_hidden_code).first;
    return known->second;
  }
  bool inMainPass(UObject* c) {
    static FBoolProperty* p = nullptr;
    if (!p && c) p = CastField<FBoolProperty>(c->GetPropertyByNameInChain(STR("bRenderInMainPass")));
    return !p || !c || p->GetPropertyValueInContainer(c);
  }
  void setMainPass(UObject* c, bool on) {
    static UFunction* f = fn(STR("/Script/Engine.PrimitiveComponent:SetRenderInMainPass"));
    if (f && c) { alignas(8) uint8_t p[8] = {static_cast<uint8_t>(on)}; c->ProcessEvent(f, p); return; }
    setCompHidden(c, !on);
  }
  void partsOff(UObject* pawn) {
    static UClass* prim = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.PrimitiveComponent"));
    static UFunction* f = fn(STR("/Script/Engine.PrimitiveComponent:SetRenderInMainPass"));
    if (!prim || !pawn) return;
    try {
      auto comps = static_cast<AActor*>(pawn)->K2_GetComponentsByClass(prim);
      for (UObject* c : comps) {
        if (!c) continue;
        const bool drawn = f ? inMainPass(c) : !compHidden(c);
        if (!drawn) continue;
        setMainPass(c, false);
        if (std::none_of(g_parts_off.begin(), g_parts_off.end(), [&](const Kept& k) { return k.obj == c; })) g_parts_off.push_back(keep(c));
      }
    } catch (...) {}
  }
  void showFighter() {
    if (g_hidden_pawn.alive() && actorHidden(g_hidden_pawn.obj)) setActorHidden(g_hidden_pawn.obj, false);
    for (const Kept& k : g_parts_off)
      if (k.alive()) setMainPass(k.obj, true);
    g_parts_off.clear();
    for (const Kept& k : g_extras_hid)
      if (k.alive() && actorHidden(k.obj)) setActorHidden(k.obj, false);
    g_extras.clear();
    g_extras_hid.clear();
    for (const Kept& k : g_fx_hidden)
      if (k.alive() && compHidden(k.obj)) setCompHidden(k.obj, false);
    if (g_hidden_side) COMBO_LOG("shot tools: P" + std::to_string(g_hidden_side) + " shown again, " + std::to_string(g_fx_hidden.size()) + " effects with it");
    g_fx_hidden.clear();
    g_tpl_theirs.clear();
    g_hidden_pawn = Kept{};
    g_hidden_side = 0;
  }
  void hideFighter(int side) {
    if (g_hidden_side != side) {
      showFighter();
      tellPawns();
      if (!g_pawns_told) return;
      g_hidden_side = side;
      g_hidden_pawn = g_pawn[side - 1];
      g_hidden_code = codeOfPawn(g_hidden_pawn.obj);
      g_hide_ticks = g_hide_resets = 0;
      COMBO_LOG("shot tools: P" + std::to_string(side) + " hidden (" + g_hidden_code + (g_mirror ? ", mirror match: only effects hanging from the fighter go with it)" : ")"));
    }
    if (!g_hidden_pawn.alive()) { showFighter(); return; }
    if (g_hide_ticks % 30 == 29) {
      Vec at;
      UObject* other = nullptr;
      if (playerAt(side - 1, at))
        for (const Kept& k : g_all_pawns) {
          if (!k.alive() || k.obj == g_hidden_pawn.obj || k.obj == g_pawn[2 - side].obj) continue;
          if (onShow(k.obj) && dist(actorAt(k.obj), at) < 30.0f) { other = k.obj; break; }
        }
      if (other) {
        COMBO_LOG("shot tools: P" + std::to_string(side) + " is drawn by another model, " + narrow(other->GetName()) + ": hiding that one");
        const int ticks = g_hide_ticks;
        showFighter();
        g_pawn[side - 1] = keep(other);
        g_hidden_side = side;
        g_hidden_pawn = g_pawn[side - 1];
        g_hidden_code = codeOfPawn(other);
        g_hide_ticks = ticks;
      }
    }
    if (!actorHidden(g_hidden_pawn.obj)) { setActorHidden(g_hidden_pawn.obj, true); g_hide_resets++; }
    partsOff(g_hidden_pawn.obj);
    if (g_hide_ticks % 30 == 0) findExtras();
    for (const Kept& k : g_extras) {
      if (!k.alive()) continue;
      if (!actorHidden(k.obj)) {
        setActorHidden(k.obj, true);
        if (std::none_of(g_extras_hid.begin(), g_extras_hid.end(), [&](const Kept& h) { return h.obj == k.obj; })) g_extras_hid.push_back(k);
      }
      partsOff(k.obj);
    }
    if (++g_hide_ticks == 120)
      COMBO_LOG("shot tools: after 120 updates the game had shown the hidden fighter again " + std::to_string(g_hide_resets - 1) + " times; " + std::to_string(g_parts_off.size()) +
                " of its parts are kept out of the picture" + (fn(STR("/Script/Engine.PrimitiveComponent:SetRenderInMainPass")) ? "" : " (by the hidden-in-game switch: the main-pass switch isn't in this game)"));
    if (auto* engine = asw_engine::get())
      if (auto* e = reinterpret_cast<asw_entity*>(engine->players[side - 1].entity)) {
        if (e->strike_invuln_time < kUnhittableFrames) e->strike_invuln_time = int(kUnhittableFrames);
        if (e->throw_invuln_time < kUnhittableFrames) e->throw_invuln_time = int(kUnhittableFrames);
      }
    if (!g_pool_scanned) { g_pool_scanned = true; scanPool(); }
    {
      std::vector<Kept> fresh;
      { std::lock_guard<std::mutex> lk(g_new_m); fresh.swap(g_new); }
      for (const Kept& k : fresh)
        if (k.alive() && std::none_of(g_pool.begin(), g_pool.end(), [&](const Kept& p) { return p.obj == k.obj; })) g_pool.push_back(k);
    }
    g_fx_hidden.erase(std::remove_if(g_fx_hidden.begin(), g_fx_hidden.end(), [](const Kept& k) { return !k.alive(); }), g_fx_hidden.end());
    for (const Kept& k : g_pool) {
      if (!k.alive()) continue;
      const bool want = theirs(k.obj), hid = compHidden(k.obj);
      const auto mine = std::find_if(g_fx_hidden.begin(), g_fx_hidden.end(), [&](const Kept& h) { return h.obj == k.obj; });
      if (want && !hid) {
        setCompHidden(k.obj, true);
        if (mine == g_fx_hidden.end()) g_fx_hidden.push_back(k);
      } else if (!want && mine != g_fx_hidden.end()) {
        if (hid) setCompHidden(k.obj, false);
        g_fx_hidden.erase(mine);
      }
    }
  }

  UObject* load(const TCHAR* path) {
    if (UObject* o = obj(path)) return o;
    static UFunction* f = fn(STR("/Script/Engine.KismetSystemLibrary:LoadAsset_Blocking"));
    static UObject* sys = obj(STR("/Script/Engine.Default__KismetSystemLibrary"));
    if (!f || !sys) return nullptr;
    struct {
      int32_t weak_index = -1, weak_serial = 0;
      int32_t tag = 0, pad = 0;
      FName asset;
      FString sub;
      UObject* ret = nullptr;
    } p;
    static_assert(offsetof(decltype(p), ret) == 0x28, "LoadAsset_Blocking layout");
    p.asset = FName(path, FNAME_Add);
    sys->ProcessEvent(f, &p);
    return p.ret;
  }
  void colorOf(int stage, float out[4]) {
    out[0] = stage == 3 ? 1.0f : 0.0f;
    out[1] = stage == 1 ? 1.0f : 0.0f;
    out[2] = stage == 2 ? 1.0f : 0.0f;
    out[3] = 1.0f;
  }
  void paintBackdrop(int stage) {
    static UFunction* f = fn(STR("/Script/Engine.MaterialInstanceDynamic:SetVectorParameterValue"));
    if (!f || !g_backdrop_mat.alive()) return;
    struct { FName name; float value[4]; } p{FName(STR("Color"), FNAME_Add), {}};
    colorOf(stage, p.value);
    g_backdrop_mat.obj->ProcessEvent(f, &p);
  }
  bool makeBackdrop(int stage) {
    UObject* w = world();
    UObject* mesh = load(STR("/Engine/BasicShapes/Cube.Cube"));
    UObject* parent = load(STR("/Engine/EngineDebugMaterials/DebugMeshMaterial.DebugMeshMaterial"));
    UObject* cls = obj(STR("/Script/Engine.StaticMeshActor"));
    UObject* statics = obj(STR("/Script/Engine.Default__GameplayStatics"));
    UObject* matlib = obj(STR("/Script/Engine.Default__KismetMaterialLibrary"));
    UFunction* begin = fn(STR("/Script/Engine.GameplayStatics:BeginDeferredActorSpawnFromClass"));
    UFunction* finish = fn(STR("/Script/Engine.GameplayStatics:FinishSpawningActor"));
    UFunction* make = fn(STR("/Script/Engine.KismetMaterialLibrary:CreateDynamicMaterialInstance"));
    UFunction* mobility = fn(STR("/Script/Engine.SceneComponent:SetMobility"));
    UFunction* set_mesh = fn(STR("/Script/Engine.StaticMeshComponent:SetStaticMesh"));
    UFunction* set_mat = fn(STR("/Script/Engine.PrimitiveComponent:SetMaterial"));
    UFunction* collision = fn(STR("/Script/Engine.PrimitiveComponent:SetCollisionEnabled"));
    UFunction* shadow = fn(STR("/Script/Engine.PrimitiveComponent:SetCastShadow"));
    UFunction* sort = fn(STR("/Script/Engine.PrimitiveComponent:SetTranslucentSortPriority"));
    UFunction* scale = fn(STR("/Script/Engine.Actor:SetActorScale3D"));
    const int32_t b_world = at(begin, STR("WorldContextObject")), b_class = at(begin, STR("ActorClass")), b_tf = at(begin, STR("SpawnTransform")), b_ret = at(begin, STR("ReturnValue"));
    const int32_t f_actor = at(finish, STR("Actor")), f_tf = at(finish, STR("SpawnTransform"));
    if (!w || !mesh || !parent || !cls || !statics || !matlib || !make || !mobility || !set_mesh || !set_mat || !scale || b_world < 0 || b_class < 0 || b_tf < 0 || b_ret < 0 ||
        f_actor < 0 || f_tf < 0) {
      COMBO_LOG(std::string("shot tools: no backdrop: ") + (!mesh ? "the cube mesh" : !parent ? "the flat material" : !cls ? "the actor class" : "a spawn function") + " wasn't found");
      return false;
    }
    Vec center;
    if (!playerAt(0, center)) return false;
    float tf[12] = {0, 0, 0, 1, center.x, center.y, center.z, 0, kBackdropScale, kBackdropScale, kBackdropScale, 0};
    alignas(16) uint8_t p[kBuf] = {};
    *reinterpret_cast<UObject**>(p + b_world) = w;
    *reinterpret_cast<UObject**>(p + b_class) = cls;
    std::memcpy(p + b_tf, tf, sizeof(tf));
    statics->ProcessEvent(begin, p);
    UObject* actor = *reinterpret_cast<UObject**>(p + b_ret);
    if (!actor) { COMBO_LOG("shot tools: no backdrop: the actor wasn't spawned"); return false; }
    g_backdrop = keep(actor);
    alignas(16) uint8_t q[kBuf] = {};
    *reinterpret_cast<UObject**>(q + f_actor) = actor;
    std::memcpy(q + f_tf, tf, sizeof(tf));
    statics->ProcessEvent(finish, q);
    auto** comp = actor->GetValuePtrByPropertyNameInChain<UObject*>(STR("StaticMeshComponent"));
    if (!comp || !*comp) { COMBO_LOG("shot tools: no backdrop: the spawned actor has no mesh component"); return false; }
    { alignas(8) uint8_t m[8] = {2}; (*comp)->ProcessEvent(mobility, m); }
    if (collision) { alignas(8) uint8_t m[8] = {0}; (*comp)->ProcessEvent(collision, m); }
    if (shadow) { alignas(8) uint8_t m[8] = {0}; (*comp)->ProcessEvent(shadow, m); }
    { struct { UObject* mesh; bool ret; } m{mesh, false}; (*comp)->ProcessEvent(set_mesh, &m); }
    struct { UObject* world; UObject* parent; FName name; UObject* ret; } mk{w, parent, FName(), nullptr};
    matlib->ProcessEvent(make, &mk);
    if (!mk.ret) { COMBO_LOG("shot tools: no backdrop: the flat material's live copy wasn't made"); return false; }
    { struct { int32_t index; int32_t pad; UObject* mat; } m{0, 0, mk.ret}; (*comp)->ProcessEvent(set_mat, &m); }
    if (sort) { alignas(8) int32_t m[2] = {-100000, 0}; (*comp)->ProcessEvent(sort, m); }
    { alignas(8) float m[4] = {kBackdropScale, kBackdropScale, kBackdropScale, 0}; actor->ProcessEvent(scale, m); }
    g_backdrop_mat = keep(mk.ret);
    paintBackdrop(stage);
    COMBO_LOG("shot tools: backdrop made at " + std::to_string(static_cast<int>(center.x)) + " " + std::to_string(static_cast<int>(center.y)) + " " + std::to_string(static_cast<int>(center.z)));
    return true;
  }
  bool stageActor(UObject* a, UObject* w) {
    UObject* level = a->GetOuterPrivate();
    UObject* owner = level ? level->GetOuterPrivate() : nullptr;
    if (!owner || !a->GetClassPrivate()) return false;
    const std::string cls = narrow(a->GetClassPrivate()->GetName());
    if (owner == w) {
      for (const char* k : {"StaticMeshActor", "ExponentialHeightFog", "AtmosphericFog", "SkyAtmosphere", "DecalActor"})
        if (cls == k) return true;
      return false;
    }
    const std::string name = narrow(owner->GetName());
    if (name.find("_Audio") != std::string::npos || name.find("BattleAdv") != std::string::npos) return false;
    for (const char* k : {"Pawn", "Camera", "GameState", "GameMode", "Controller", "PlayerState", "HUD", "Info", "WorldSettings", "LevelScript", "Light", "PSCManager"})
      if (cls.find(k) != std::string::npos) return false;
    return true;
  }
  void hideStageActors() {
    UObject* w = world();
    std::vector<UObject*> actors;
    if (!w || !listActors(actors)) return;
    size_t fresh = 0;
    std::map<std::string, int> seen, left;
    for (UObject* actor : actors) {
      if (actor == g_backdrop.obj || actor == g_pawn[0].obj || actor == g_pawn[1].obj) continue;
      if (actorHidden(actor)) continue;
      const bool art = stageActor(actor, w);
      if (!g_stage_said && actor->GetClassPrivate()) {
        UObject* level = actor->GetOuterPrivate();
        UObject* owner = level ? level->GetOuterPrivate() : nullptr;
        (art ? seen : left)[(owner ? narrow(owner->GetName()) : std::string("?")) + " " + narrow(actor->GetClassPrivate()->GetName())]++;
      }
      if (!art) continue;
      setActorHidden(actor, true);
      if (std::none_of(g_stage_hidden.begin(), g_stage_hidden.end(), [&](const Kept& k) { return k.obj == actor; })) { g_stage_hidden.push_back(keep(actor)); fresh++; }
    }
    if (!g_stage_said) {
      g_stage_said = true;
      for (const auto* m : {&seen, &left}) {
        std::string line;
        for (const auto& [k, n] : *m) {
          line += (line.empty() ? "" : ", ") + k + " x" + std::to_string(n);
          if (line.size() > 900) { COMBO_LOG(std::string("shot tools: ") + (m == &seen ? "hidden: " : "left shown: ") + line); line.clear(); }
        }
        if (!line.empty()) COMBO_LOG(std::string("shot tools: ") + (m == &seen ? "hidden: " : "left shown: ") + line);
      }
    }
    if (fresh) COMBO_LOG("shot tools: " + std::to_string(fresh) + " stage actors hidden (" + std::to_string(g_stage_hidden.size()) + " in all)");
  }
  void showStage() {
    static UFunction* destroy = fn(STR("/Script/Engine.Actor:K2_DestroyActor"));
    size_t back = 0;
    for (const Kept& k : g_stage_hidden)
      if (k.alive() && actorHidden(k.obj)) { setActorHidden(k.obj, false); back++; }
    if (g_backdrop.alive() && destroy) g_backdrop.obj->ProcessEvent(destroy, nullptr);
    if (g_stage_on) COMBO_LOG("shot tools: stage shown again, " + std::to_string(back) + " actors");
    g_stage_hidden.clear();
    g_backdrop = Kept{};
    g_backdrop_mat = Kept{};
    g_stage_on = 0;
  }
  void flatStage(int stage) {
    if (g_backdrop_failed) return;
    if (!g_backdrop.alive()) {
      if (g_stage_on) showStage();
      tellPawns();
      if (!makeBackdrop(stage)) { g_backdrop_failed = true; showStage(); return; }
      g_stage_said = false;
      g_stage_on = stage;
      g_stage_wait = 0;
    }
    if (g_stage_on != stage) { paintBackdrop(stage); g_stage_on = stage; }
    if (g_stage_wait-- <= 0) { g_stage_wait = kStageEvery; hideStageActors(); }
    else
      for (const Kept& k : g_stage_hidden)
        if (k.alive() && !actorHidden(k.obj)) setActorHidden(k.obj, true);
  }
}

int hiddenFighter() { return g_want_hide.load(std::memory_order_relaxed); }
void setHiddenFighter(int side) { g_want_hide.store(side < 0 || side > 2 ? 0 : side, std::memory_order_relaxed); }
int boxes() { return g_want_boxes.load(std::memory_order_relaxed); }
void setBoxes(int which) { g_want_boxes.store(which < 0 || which > 2 ? 0 : which, std::memory_order_relaxed); }
int stage() { return g_want_stage.load(std::memory_order_relaxed); }
void setStage(int color) { g_want_stage.store(color < 0 || color > 4 ? 0 : color, std::memory_order_relaxed); }
bool drawsBoxesOf(int player_index) {
  const int which = g_want_boxes.load(std::memory_order_relaxed);
  return which == 0 || which == player_index + 1;
}

void noteEffect(UObject* psc) {
  const Kept k = keep(psc);
  std::lock_guard<std::mutex> lk(g_new_m);
  if (g_new.size() < 4096) g_new.push_back(k);
}

void tick() {
  void* const fight = asw_engine::get();
  if (fight != g_fight) {
    showFighter();
    showStage();
    g_fight = fight;
    g_pawn[0] = g_pawn[1] = Kept{};
    g_pawns_told = g_pawns_said = false;
    g_pawns_wait = 0;
    g_all_pawns.clear();
    g_pool.clear();
    g_pool_scanned = false;
    { std::lock_guard<std::mutex> lk(g_new_m); g_new.clear(); }
    g_backdrop_failed = false;
  }
  if (!fight) return;
  const int hide = g_want_hide.load(std::memory_order_relaxed), stage_now = g_want_stage.load(std::memory_order_relaxed);
  if (hide) hideFighter(hide);
  else if (g_hidden_side) showFighter();
  if (stage_now) flatStage(stage_now);
  else if (g_stage_on || g_backdrop.alive()) showStage();
  else g_backdrop_failed = false;
}

void off() {
  if (!g_want_hide.load(std::memory_order_relaxed) && !g_want_boxes.load(std::memory_order_relaxed) && !g_want_stage.load(std::memory_order_relaxed) && !g_hidden_side && !g_stage_on) return;
  g_want_hide.store(0, std::memory_order_relaxed);
  g_want_boxes.store(0, std::memory_order_relaxed);
  g_want_stage.store(0, std::memory_order_relaxed);
  showFighter();
  showStage();
}
}
