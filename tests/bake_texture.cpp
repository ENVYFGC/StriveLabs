// Standalone, synthetic UE 4.25 packages. Compile with bake_pkg.cpp and bake_core.cpp.
// There are no installed files, game assets, or external viewers in this test.
#include "bake_pkg.h"

#include <algorithm>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace {
  using namespace bake;
  void check(bool ok, const std::string& why) { if (!ok) throw std::runtime_error(why); }
  template<class T> size_t append(Bytes& b, T v) {
    const size_t at = b.size();
    const auto* bytes = reinterpret_cast<const uint8_t*>(&v);
    b.insert(b.end(), bytes, bytes + sizeof v);
    return at;
  }
  template<class T> void set(Bytes& b, size_t at, T v) {
    check(at <= b.size() && b.size() - at >= sizeof v, "out-of-range test field");
    std::memcpy(b.data() + at, &v, sizeof v);
  }
  void str(Bytes& b, const std::string& s) {
    append<int32_t>(b, static_cast<int32_t>(s.size() + 1));
    b.insert(b.end(), s.begin(), s.end());
    b.push_back(0);
  }
  struct Sample {
    Bytes a, e, bulk;
    std::vector<std::pair<size_t, size_t>> offsets;
    size_t skip = 0, count = 0, mip = 0, formatIndex = 0, virtualFlag = 0;
    std::string path = "/Game/Tests/Color07/Fixture";
    Sample(const std::string& format, bool external, bool guid, bool multi = false) {
      constexpr uint32_t tag = 0x9E2A83C1;
      // Summary, one class import and one export. The name map grows when the asset moves.
      auto word = [&](int32_t v = 0) { return append<int32_t>(a, v); };
      append(a, tag); word(-7); word(); word(); word(); word();
      size_t total = word(); word(); word();
      std::vector<std::string> names{"None", "Texture2D", "Fixture", path, format};
      word(static_cast<int32_t>(names.size()));
      size_t nameStart = word();
      word(); word(); word(1); size_t exportStart = word(); word(1); size_t importStart = word();
      word(); word(); word(); word(); word();
      a.resize(a.size() + 16); word();
      for (int i = 0; i < 2; ++i) a.resize(a.size() + 14);
      word(); word(); word(); word(); word();
      size_t bulkStart = append<int64_t>(a, 0);
      word(); word(); word(); word();
      auto patchSize = [&](size_t pos){ set<int32_t>(a, pos, static_cast<int32_t>(a.size())); };
      patchSize(nameStart);
      for (const auto& n : names) { str(a, n); append(a, hashNonCase(n)); append(a, hashCase(n)); }
      patchSize(importStart);
      word(); word(); word(); word(); word(); word(1); word();
      patchSize(exportStart);
      size_t object = a.size();
      a.resize(a.size() + 104);
      set<int32_t>(a, object, -1); set<int32_t>(a, object + 16, 2);
      set<int64_t>(a, object + 36, a.size());
      patchSize(total);
      const int blockSize = format == "PF_DXT1" ? 8 : 16;
      append<int64_t>(e, 0); // end of tagged properties
      append<int32_t>(e, guid ? 1 : 0);
      if (guid) e.resize(e.size() + 16, 0x7c);
      append<uint16_t>(e, 1); append<uint16_t>(e, 1); append<int32_t>(e, 1);
      for (int block = 0; block < (multi ? 2 : 1); ++block) {
        formatIndex = append<int32_t>(e, 4); append<int32_t>(e, 0);
        skip = append<int64_t>(e, 0);
        append<int32_t>(e, 16); append<int32_t>(e, 16); append<int32_t>(e, 1);
        str(e, format); append<int32_t>(e, 0); count = append<int32_t>(e, 5);
        for (int dim = 16; dim >= 1; dim /= 2) {
          int n = ((dim + 3) / 4) * ((dim + 3) / 4) * blockSize;
          const bool separate = external && dim == 16;
          mip = append<int32_t>(e, 1); append<uint32_t>(e, separate ? 0x10501 : 0x48);
          append<int32_t>(e, n); append<int32_t>(e, n);
          if (separate) {
            append<int64_t>(e, bulk.size()); bulk.resize(bulk.size() + n, 0x84);
          } else {
            size_t location = append<int64_t>(e, 0);
            offsets.emplace_back(location, e.size());
            e.resize(e.size() + n, 0x53);
          }
          append<int32_t>(e, dim); append<int32_t>(e, dim); append<int32_t>(e, 1);
        }
        virtualFlag = append<int32_t>(e, 0);
        offsets.emplace_back(skip, e.size());
      }
      append<int64_t>(e, 0);
      set<int64_t>(a, object + 28, e.size());
      set<int64_t>(a, bulkStart, a.size() + e.size());
      append(e, tag);
      e = expected(a.size());
    }
    Bytes expected(size_t header) const {
      Bytes b = e;
      for (auto [at, relative] : offsets) set<int64_t>(b, at, header + relative);
      return b;
    }
  };
  void run() {
    std::string why;
    int cases = 0, paths = 0, rejected = 0;
    for (const auto& fmt : {"PF_DXT1", "PF_DXT5", "PF_BC7"})
      for (bool external : {false, true}) for (bool guid : {false, true}) for (bool multi : {false, true}) {
        Sample t(fmt, external, guid, multi);
        check(verifyPackage(t.a, t.e, why), why);
        ++cases;
        for (std::string dir : {"", "SL_baked/fx_a10bff_Src_Tex/", "Somewhere/Costume02/Color08/SL_baked/Slot/"}) {
          Package p; Bytes a, e;
          check(p.parse(t.a, t.e, why), why);
          check(renameTexture(p, "/Game/" + dir + "Fixture", a, e, why), why);
          check(e == t.expected(a.size()), "name table changed a pixel or external offset");
          check(verifyPackage(a, e, why), why);
          check(!verifyPackage(a, t.e, why), "old header-relative offsets accepted");
          auto stale = t.e;
          check(refreshTextureOffsets(a, stale, why, &t.bulk) && stale == e, "inherited copy");
          check(refreshTextureOffsets(a, stale, why) && stale == e, "second pass");
          auto wrong = t.e;
          const Bytes badBulk(1);
          check(!refreshTextureOffsets(a, wrong, why, &badBulk) && wrong == t.e, "bulk check must be atomic");
          Package copy; Bytes a2, e2;
          check(copy.parse(a, e, why) && renameTexture(copy, t.path, a2, e2, why), why);
          check(a2 == t.a && e2 == t.e, "round trip");
          ++paths;
        }
        for (auto [at, unused] : t.offsets) {
          Bytes broken = t.e;
          broken[at] ^= 0x10;
          check(!verifyPackage(t.a, broken, why) && why.find("offset") != std::string::npos, "bad pointer accepted");
          ++rejected;
        }
        for (auto at : {t.count, t.mip + 4, t.mip + 8, t.mip + 12, t.formatIndex, t.virtualFlag, t.e.size() - 12}) {
          auto broken = t.e;
          set<int32_t>(broken, at, 0x7fffffff);
          check(!verifyPackage(t.a, broken, why), "bad texture accepted");
          check(!refreshTextureOffsets(t.a, broken, why), "bad texture repaired");
          ++rejected;
        }
      }
    // Exercise the actual pixel encoder before moving a package.
    for (auto fmt : {"PF_DXT1", "PF_DXT5", "PF_BC7"}) {
      Sample t(fmt, true, false);
      Texture image{t.a, t.e, t.bulk};
      check(image.parse(why), why);
      Bytes before(16*16*4, 255), after = before;
      for (size_t k = 0; k < after.size(); k += 4) after[k] = 0;
      why.clear();
      check(writeImage(image, after, before, why) > 0 && why.empty(), why);
      check(image.ubulk != t.bulk && image.uexp != t.e, "encoder omitted mips");
      t.e = image.uexp;
      Package p; Bytes a, e;
      check(p.parse(t.a, t.e, why) && renameTexture(p, "/Game/New/SL_baked/Color01/Fixture", a, e, why), why);
      check(e == t.expected(a.size()) && verifyPackage(a, e, why), "post-encode rename");
    }
    std::cout << "PASS " << cases << " synthetic layouts, " << paths << " path round trips, "
              << rejected << " bad layouts or offsets rejected and 3 pixel encoder checks\n";
  }
}
int main() {
  try { run(); }
  catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
  return 0;
}
