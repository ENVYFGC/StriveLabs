#include "fx_hold.h"
#include "combo_log.h"
#include "object_scan.h"

#include <Unreal/CoreUObject/UObject/Class.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <cstdint>
#include <string>
#include <vector>

using namespace RC;
using namespace RC::Unreal;

namespace fx_hold {
namespace {
  constexpr float kHeld = 0.000001f;

  struct Held {
    UObject* obj = nullptr;
    const uint8_t* item = nullptr;
    UClass* cls = nullptr;
    float before = 1.0f;
    bool alive() const {
      return item && *reinterpret_cast<UObject* const*>(item) == obj &&
             !(*reinterpret_cast<const int32_t*>(item + 8) & ((1 << 28) | (1 << 29))) && obj->GetClassPrivate() == cls;
    }
  };

  std::vector<Held> g_held;
  bool g_on = false;
  bool g_said_missing = false;

  float* dilationOf(UObject* psc) { return psc->GetValuePtrByPropertyNameInChain<float>(STR("CustomTimeDilation")); }
}

void hold() {
  if (g_on) return;
  g_on = true;
  std::vector<UObject*> all;
  object_scan::allOf(STR("ParticleSystemComponent"), all);
  int missing = 0;
  for (UObject* psc : all) {
    if (!psc || !psc->GetObjectItem() || !psc->GetClassPrivate()) continue;
    float* d = dilationOf(psc);
    if (!d) { missing++; continue; }
    if (*d <= kHeld) continue;
    g_held.push_back({psc, reinterpret_cast<const uint8_t*>(psc->GetObjectItem()), psc->GetClassPrivate(), *d});
    *d = kHeld;
  }
  if (missing && !g_said_missing) {
    g_said_missing = true;
    COMBO_LOG("effects hold: " + std::to_string(missing) + " effect components have no time setting, so they keep playing while the fight is held");
  }
  static int said = 0;
  if (!g_held.empty() && said < 10) {
    said++;
    COMBO_LOG("effects hold: " + std::to_string(g_held.size()) + " of " + std::to_string(all.size()) + " effect components held with the fight");
  }
}

void release() {
  if (!g_on) return;
  g_on = false;
  for (const Held& h : g_held) {
    if (!h.alive()) continue;
    float* d = dilationOf(h.obj);
    if (d && *d == kHeld) *d = h.before;
  }
  g_held.clear();
}
}
