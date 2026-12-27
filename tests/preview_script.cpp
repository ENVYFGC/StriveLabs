// Exercise the real ownership lookup using two in-memory fighter slots.
#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace {
using std::ptrdiff_t;
constexpr char kNexusSuffix[] = "_STYLISH";
struct asw_entity {
  const uint8_t** bbs_file;
  std::string fighter;
};
const uint8_t* fileOf(asw_entity* e) { return e && e->bbs_file ? *e->bbs_file : nullptr; }
std::string sideChr(asw_entity* e) { return e ? e->fighter : std::string{}; }
namespace combo_trials {
unsigned load = 0;
unsigned loadNumber() { return load; }
}
namespace RC::Unreal {
struct UObject {
  const uint8_t* fields[20]{};
  std::string name;
  const std::string& GetName() const { return name; }
};
namespace UObjectGlobals {
int scans = 0;
std::vector<UObject*> assets;
void FindAllOf(const char* cls, std::vector<UObject*>& out) {
  assert(std::string(cls) == "REDBBSData");
  ++scans;
  out = assets;
}
}
}
std::string narrowName(const std::string& name) { return name; }
const uint8_t* unavailable = nullptr;
bool readable(const uint8_t* p, size_t n) { assert(n == 0x78); return p != unavailable; }

#define STR(s) s
#include "../src/core/preview_script.inc"
#undef STR
}

int main() {
  using namespace RC::Unreal;
  using namespace RC::Unreal::UObjectGlobals;
  static_assert(sizeof(void*) == 8);
  uint8_t data[4]{};
  const uint8_t* file0 = data;
  const uint8_t* file1 = data+1;
  const uint8_t* moved = data;
  asw_entity a{&file0, "SLY"}, b{&file1, "SLY"};
  UObject ordinary{}, alternate{}, versioned{}, other{};
  ordinary.name = "BBS_SLY"; ordinary.fields[5] = data;
  alternate.name = "BBS_SLY_STYLISH"; alternate.fields[19] = data+1;
  versioned.name = "BBS_SLY_505"; versioned.fields[15] = data+2;
  other.name = "BBS_SOL_STYLISH"; other.fields[15] = data;
  assets = {nullptr,&ordinary,&versioned,&alternate,&other};

  // Use the list already present at panel open, including a same-character matchup.
  assert(!previewNexus(0, &a, &assets) && previewNexus(1, &b, &assets));
  for (int i = 0; i < 12000; ++i) {
    assert(!previewNexus(0,&a));
    assert(previewNexus(1,&b));
  }
  assert(scans==0);
  assert(!onNexus(&a) && onNexus(&b) && scans==2);
  file0=data+1;
  assert(previewNexus(0,&a) && scans==3);
  file0=data+2;
  assert(!previewNexus(0,&a) && !previewNexus(0,&a) && scans==4);
  file0=data;
  assert(!previewNexus(0,&a) && scans==5);
  a.bbs_file=&moved;
  assert(!previewNexus(0,&a) && scans==6);
  a.fighter="SOL";
  assert(previewNexus(0,&a) && scans==7);
  asw_entity replacement=a;
  assert(previewNexus(0,&replacement) && scans==8);

  // Fresh ownership checks always take precedence and loads invalidate matching addresses.
  other.fields[15]=nullptr;
  assert(!onNexus(&replacement) && scans==9);
  ++combo_trials::load;
  assert(!previewNexus(0,&replacement) && scans==10);
  other.fields[15]=data;
  assert(previewNexus(0,&replacement) && scans==11);
  assert(!previewNexus(0,nullptr) && scans==11);
  assert(previewNexus(0,&replacement) && scans==12);

  // Unknown, unreadable and ambiguous owners must never become a cached false.
  moved=data+3;
  assert(!previewNexus(0,&a) && !previewNexus(0,&a) && scans==14);
  other.fields[15]=data+3;
  unavailable=reinterpret_cast<const uint8_t*>(&other)+0x28;
  assert(!previewNexus(0,&a) && scans==15);
  unavailable=nullptr;
  assert(previewNexus(0,&a) && scans==16);
  alternate.fields[19]=data;
  a.fighter="SLY";
  moved=data;
  assert(previewNexus(0,&a,&assets) && onNexus(&a));
  std::reverse(assets.begin(),assets.end());
  assert(previewNexus(0,&a,&assets) && onNexus(&a));
  assert(previewNexus(-1,&a) && previewNexus(2,&a));
  std::puts("Two fighters, 24,000 cached reads and zero repeat enumerations. Load, holder, character, object and script invalidation passed.");
}
