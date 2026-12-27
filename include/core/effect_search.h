#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace recolor_test::fx_search {
using Index = std::map<std::string, std::string>;  // @particle or palette label -> move names
inline std::string fold(const std::string& s) {
  std::string out;
  for (unsigned char c : s)
    if (c >= 128 || std::isalnum(c)) out += static_cast<char>(c >= 128 ? c : std::tolower(c));
  return out;
}
inline bool match(const std::string& text, const std::string& needle) {
  return !needle.empty() && fold(text).find(needle) != std::string::npos;
}
inline bool colorLike(const std::string& param) {
  const auto n = fold(param);
  return n.find("color") != std::string::npos || n.find("colour") != std::string::npos ||
         n.find("tint") != std::string::npos || n == "ambientcololr";
}
inline const std::string& moves(const Index& index, const std::string& name) {
  static const std::string none;
  auto pos = index.find("@" + name);
  return pos == index.end() ? none : pos->second;
}
// The overlay already reads RGB at half resolution before drawing its UI.
// Reduce each 4x4 tile to one confidence score per effect. Only the two
// most recent source images are needed while constructing the map.
struct SpotMap {
  static constexpr int tile = 4;
  int width = 0, height = 0;
  std::vector<std::string> names;
  std::vector<std::vector<uint8_t>> layers;
  int cols() const { return (width + tile - 1) / tile; }
  void add(const std::string& name, const std::vector<uint8_t>& before, const std::vector<uint8_t>& hidden,
           const std::vector<uint8_t>& after) {
    names.push_back(name);
    auto& scores = layers.emplace_back(static_cast<size_t>(cols()) * ((height + tile - 1) / tile), 0);
    for (int y = 0; y < height; y += tile) for (int x = 0; x < width; x += tile) {
      const int h = (std::min)(tile, height - y), w = (std::min)(tile, width - x);
      int ab = 0, bc = 0, drift = 0;
      for (int row = 0; row < h; ++row) {
        size_t p = (static_cast<size_t>(y + row) * width + x) * 3;
        for (int k = 0; k < w * 3; ++k, ++p) {
          ab += std::abs(before[p] - hidden[p]);
          bc += std::abs(hidden[p] - after[p]);
          drift += std::abs(before[p] - after[p]);
        }
      }
      const int signal = (std::min)(ab, bc), n = w * h * 3;
      if (drift <= 20 * n && signal >= (std::max)(8 * n, drift * 3))
        scores[static_cast<size_t>(y / tile) * cols() + x / tile] = static_cast<uint8_t>(signal / n);
    }
  }
  std::vector<std::string> at(float u, float v) const {
    if (width <= 0 || height <= 0 || !(u >= 0 && u < 1 && v >= 0 && v < 1)) return {};
    const size_t p = static_cast<size_t>(static_cast<int>(v * height) / tile) * cols() + static_cast<int>(u * width) / tile;
    std::vector<std::pair<int, std::string>> hits;
    for (size_t i = 0; i < layers.size(); ++i) if (layers[i][p]) hits.emplace_back(layers[i][p], names[i]);
    std::sort(hits.rbegin(), hits.rend());
    std::vector<std::string> out;
    for (const auto& hit : hits) if (std::find(out.begin(), out.end(), hit.second) == out.end()) out.push_back(hit.second);
    return out;
  }
};
// Captures use their saved path + module/parameter, palettes their label and
// optional effect override. Shared rows then select and save as a single color.
using Swatch = std::pair<std::string, std::string>;
using Swatches = std::set<Swatch>;
inline bool sameColor(const float* a, const float* b) {
  auto channel = [](float c) { return static_cast<int>(std::clamp(c, 0.f, 1.f) * 255.f + .5f); };
  for (int i = 0; i < 3; ++i) if (channel(a[i]) != channel(b[i])) return false;
  return true;
}
using RGB = std::array<float, 3>;
using Colors = std::map<Swatch, RGB>;
inline RGB readRGB(const float* c) { return {c[0], c[1], c[2]}; }
inline RGB hsv(RGB col) {
  const float hi = (std::max)({col[0], col[1], col[2]}), lo = (std::min)({col[0], col[1], col[2]});
  float h = 0, d = hi - lo;
  if (d > 1e-6f) {
    if (hi == col[0]) h = (col[1] - col[2]) / d;
    else if (hi == col[1]) h = 2 + (col[2] - col[0]) / d;
    else h = 4 + (col[0] - col[1]) / d;
  }
  return {std::fmod(h * 60 + 360, 360.f), hi > 0 ? d / hi : 0.f, hi};
}
inline RGB rgb(float h, float s, float v) {
  auto channel = [&](float k) {
    k = std::fmod(k + h / 60 + 12, 6.f);
    return v * (1 - s * std::clamp((std::min)(k, 4 - k), 0.f, 1.f));
  };
  return {channel(5), channel(3), channel(1)};
}
struct Adjust {
  float hue = 0, saturation = 0, brightness = 0, range = 25;
  bool whites = true, blacks = true, replace = false;
  RGB from{1,0,0}, to{.48f,.15f,1};
  RGB transform(RGB original, bool texture) const {
    auto [h, s, v] = hsv(original);
    if ((whites && v >= .9f && s < .12f) || (blacks && v <= .10f)) return original;
    if (replace) {
      const auto source = hsv(from);
      const float distance = std::abs(source[0] - h);
      if (source[1] < .1f ? (s >= .1f || std::abs(v - source[2]) > range / 180.f)
                          : (s < .1f || (std::min)(distance, 360 - distance) > range)) return original;
      const auto dest = hsv(to);
      h = dest[0];
      s = dest[1];
      if (texture) v = dest[2];
      else if (v < .001f) v = 1;
    }
    if (texture) v = std::clamp(v * (1 + brightness / 100.f), 0.f, 1.f);
    return rgb(h + hue, std::clamp(s + saturation / 100.f, 0.f, 1.f), v);
  }
};
template<class View> Colors currentColors(const Swatches& keys, const View& v) {
  Colors values;
  auto take = [&](const Swatch& key, const float* c) { if (keys.count(key)) values[key] = readRGB(c); };
  for (const auto& c : v.captured) take({"", c.key}, c.rgb);
  for (const auto& m : v.captured_mats) take({"", m.key}, m.rgb);
  for (const auto& ec : v.effect_colors) {
    take({ec.label, ""}, ec.rgb);
    for (const auto& p : ec.per) take({ec.label, p.effect}, p.rgb);
  }
  return values;
}
inline bool textureKey(const Swatch& key) {
  return key.first.empty() && key.second.find("\t@tex:") != std::string::npos;
}
inline Colors adjusted(const Colors& input, const Adjust& options) {
  Colors changes;
  for (const auto& [key, old] : input) {
    const auto value = options.transform(old, textureKey(key));
    if (!sameColor(old.data(), value.data())) changes[key] = value;
  }
  return changes;
}
struct Selection {
  bool active = false;
  Swatches keys;
  Swatch first;
  std::string slot;
  uint32_t generation = 0;
  void clear() { keys.clear(); first = {}; }
  void add(const Swatch& key) {
    if (keys.empty()) first = key;
    keys.insert(key);
  }
  void toggle(const Swatch& key) {
    if (!keys.erase(key)) add(key);
    else if (key == first) first = keys.empty() ? Swatch{} : *keys.begin();
  }
  template<class View> const float* source(const View& v) const {
    if (keys.empty()) return nullptr;
    if (first.first.empty()) {
      for (const auto& c : v.captured) if (c.key == first.second) return c.rgb;
      for (const auto& m : v.captured_mats) if (m.key == first.second) return m.rgb;
    } else for (const auto& ec : v.effect_colors) if (ec.label == first.first) {
      if (first.second.empty()) return ec.rgb;
      for (const auto& p : ec.per) if (p.effect == first.second) return p.rgb;
    }
    return nullptr;
  }
};
struct Filter {
  std::string slot;
  char query[96] = {};
  std::vector<std::string> pinned;
  std::set<std::string> found;
  bool advanced = false, backTop = false, edited_only = false;
  std::string needle;
  void clear() { query[0] = 0; pinned.clear(); needle.clear(); found.clear(); backTop = true; }
  bool searching() const { return !needle.empty(); }
  bool limited(bool follow) const { return searching() || follow || !pinned.empty(); }
  bool shown(const std::string& name, bool follow, const std::vector<std::string>& recent) const {
    if (searching()) return found.count(name) != 0;
    const auto& names = pinned.empty() ? recent : pinned;
    return !limited(follow) || std::find(names.begin(), names.end(), name) != names.end();
  }
  template<class View> void refresh(const View& v) {
    if (slot != v.effect_slot) { clear(); edited_only = false; slot = v.effect_slot; }
    needle = fold(query);
    found.clear();
    if (!searching()) return;
    if (v.effect_index) for (const auto& [key, uses] : *v.effect_index)
      if (!key.empty() && key[0] == '@' && (match(key, needle) || match(uses, needle))) found.insert(key.substr(1));
    for (const auto& row : v.captured)
      if (match(row.effect, needle)) found.insert(row.effect);
    for (const auto& row : v.captured_mats)
      if (match(row.effect, needle) || match(row.label, needle)) found.insert(row.effect);
    for (const auto& [name, label] : v.captured_named)
      if (match(name, needle) || match(label, needle)) found.insert(name);
    for (const auto& ec : v.effect_colors)
      for (const auto& p : ec.per) if (match(p.effect, needle) || match(p.says, needle)) found.insert(p.effect);
  }
};
// Automatic selection is limited to ordinary color controls. A scale, a
// shared material or a palette entry can still be selected explicitly.
template<class View> void selectColors(Selection& sel, const View& v, const Filter& filter,
                                       const std::string& group, const float* matchRgb) {
  auto include = [&](const auto& c) {
    if (filter.edited_only && !c.edited) return;
    if (c.advanced || c.shared > 1 || c.label.find("color scale") != std::string::npos) return;
    if (!group.empty() && group != c.effect) return;
    if (!filter.shown(c.effect, v.fx_follow, v.on_screen)) return;
    if (matchRgb && !sameColor(c.rgb, matchRgb)) return;
    sel.add({"", c.key});
  };
  for (const auto& c : v.captured) include(c);
  for (const auto& m : v.captured_mats) include(m);
}
}  // namespace recolor_test::fx_search
