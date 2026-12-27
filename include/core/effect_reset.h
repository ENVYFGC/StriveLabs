#pragma once
#include "effect_search.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

// Shared between the color editor, the game-thread request handler and the tests.
// A saved edit is scoped to one slot. A package can be shared by a whole fighter.
namespace recolor_test::effect_reset {
using Colors = std::map<std::string, std::array<float, 3>>;

struct Editor {
  std::string slot;
  int project = 0;
  int palette = 0, emitters = 0, materials = 0;
  bool ready = false, pending = false, may_share = false;
  std::string fighter;
  int changes() const { return palette + emitters + materials; }
};

// An empty or stale selection must never turn into a whole-color reset.
// Use persistent keys, since scrolling and expanding groups change row numbers.
struct Matches {
  std::string slot, title;
  int project = 0;
  uint32_t generation = 0;
  Colors fx, cap, shared;
  std::set<std::string> groups;
  bool include_shared = false;
  int count() const { return static_cast<int>(fx.size() + cap.size() + (include_shared ? shared.size() : 0)); }
  bool hasRows() const { return !fx.empty() || !cap.empty() || !shared.empty(); }
  bool operator==(const Matches&) const = default;
};

template<class V, class Filter>
Matches matchingRows(const V& v, const Filter& filter) {
  Matches r;
  const auto& e = v.effect_reset_info;
  if (!e.ready || v.effect_slot.empty() || v.effect_slot != e.slot || filter.slot != e.slot ||
      !filter.limited(v.fx_follow)) return r;
  r.slot = e.slot;
  r.project = e.project;
  r.generation = v.cap_gen;
  if (filter.searching()) r.title = std::string("Search for \"") + filter.query + "\"";
  else if (!filter.pinned.empty()) r.title = "Pinned effects";
  else r.title = v.move_title.empty() ? "Recent move" : v.move_title;
  const auto shown = [&](const std::string& effect) {
    return !effect.empty() && filter.shown(effect, v.fx_follow, v.on_screen);
  };
  // A search can show a group just because one material label matches it.
  // In that case leave that group's other rows alone.
  const auto direct = [&](const std::string& name) {
    return !filter.searching() || fx_search::match(name, filter.needle) ||
           (v.effect_index && fx_search::match(fx_search::moves(*v.effect_index, name), filter.needle));
  };
  const auto included = [&](const auto& row, bool material) {
    return shown(row.effect) && (direct(row.effect) || (material && fx_search::match(row.label, filter.needle)));
  };
  // A material key can appear under several groups. List it once and
  // leave it out by default if any of its users are outside the results.
  std::map<std::string,int> materialUses;
  std::set<std::string> outside;
  for (const auto& row : v.captured_mats) {
    if (included(row, true)) ++materialUses[row.key];
    else outside.insert(row.key);
  }
  for (const auto* rows : {&v.captured, &v.captured_mats}) for (const auto& row : *rows) {
    if (!row.edited || row.key.empty() || !included(row, rows == &v.captured_mats)) continue;
    const bool shared = outside.count(row.key) || (row.shared > 1 && row.shared > materialUses[row.key]);
    r.groups.insert(row.effect);
    (shared ? r.shared : r.cap)[row.key] = {row.rgb[0],row.rgb[1],row.rgb[2]};
  }
  for (const auto& palette : v.effect_colors) {
    for (const auto& row : palette.per) {
      if (!row.edited || !shown(row.effect) || palette.label.empty()) continue;
      if (!direct(row.effect) && !fx_search::match(row.says, filter.needle)) continue;
      r.groups.insert(row.effect);
      r.fx[palette.label + "@" + row.effect] = {row.rgb[0],row.rgb[1],row.rgb[2]};
    }
  }
  return r;
}

inline bool removeMatches(const Matches& r, const Editor& e, uint32_t gen, Colors& fx, Colors& cap) {
  if (!e.ready || r.slot != e.slot || r.slot.empty() || r.project != e.project ||
      gen != r.generation || !r.count() || r.groups.empty()) return false;
  auto valid = [](const Colors& chosen, const Colors& saved, bool perMove) {
    for (const auto& [key,color] : chosen) {
      const auto at = key.find(perMove ? '@' : '\t');
      if (at == std::string::npos || at == 0 || at + 1 >= key.size()) return false;
      const auto it = saved.find(key);
      if (it == saved.end() || it->second != color) return false;
    }
    return true;
  };
  if (!valid(r.fx, fx, true) || !valid(r.cap, cap, false) || !valid(r.shared, cap, false)) return false;
  for (const auto& [key,color] : r.shared)
    if (r.cap.count(key) || key.find("\t@") == std::string::npos) return false;
  for (const auto& [key,color] : r.fx) fx.erase(key);
  for (const auto& [key,color] : r.cap) cap.erase(key);
  if (r.include_shared) for (const auto& [key,color] : r.shared) cap.erase(key);
  return true;
}

struct GroupFolds {
  std::string slot;
  int project = -1;
  bool limited = false, defaultOpen[2] = {false,true};
  std::set<std::string> flipped[2];
  void select(const std::string& next, int id, bool filter) {
    if (next != slot || project != id) { *this = GroupFolds{}; slot = next; project = id; }
    limited = filter;
  }
  void setAll(bool open) { defaultOpen[limited] = open; flipped[limited].clear(); }
  bool isOpen(const std::string& name) const { return defaultOpen[limited] != bool(flipped[limited].count(name)); }
  void toggle(const std::string& name) { if (!flipped[limited].erase(name)) flipped[limited].insert(name); }
  bool expanded() const { return defaultOpen[limited]; }
};

inline Editor describe(const std::string& slot, int project, const Colors& fx, const Colors& cap, bool pending) {
  Editor r;
  r.slot = slot;
  r.project = project;
  r.ready = true;
  r.pending = pending;
  r.palette = static_cast<int>(fx.size()); // includes per-move exceptions
  for (const auto& [key, value] : fx)
    if (key.find('@') != std::string::npos) r.may_share = true;
  const auto sep = slot.find('/');
  const auto slotFolder = sep == std::string::npos ? std::string() : "/Material/" + slot.substr(sep+1) + "/";
  for (const auto& [k, rgb] : cap) {
    if (slotFolder.empty() || k.find(slotFolder) == std::string::npos) r.may_share = true;
    if (k.find("\t@") != std::string::npos) ++r.materials;
    else ++r.emitters;
  }
  return r;
}

inline bool matches(const Editor& request, const std::string& shown, int project, const std::string& palette,
                    const std::string& captured) {
  return request.ready && !shown.empty() && request.project == project && request.slot == shown &&
         shown == palette && shown == captured;
}

// A reset or history step also covers unloaded effects. Rebuild only the rows
// that changed. Loaded palette modules keep their original brightness.
template <class Rows, class Apply>
void applyPalette(Rows& rows, const Colors& values, Apply apply) {
  for (auto& row : rows) {
    const auto value = values.find(row.label);
    const std::string prefix = row.label + "@";
    auto p = values.lower_bound(prefix);
    const auto belongs = [&](const auto& it) { return it != values.end() && it->first.size() > prefix.size() &&
                                                      it->first.compare(0, prefix.size(), prefix) == 0; };
    if (!row.edited && row.per.empty() && value == values.end() && !belongs(p)) continue;
    row.edited = value != values.end();
    if (row.edited) std::copy_n(value->second.data(), 3, row.rgb);
    else if (row.orig.size() >= 3) {
      const float m = (std::max)({row.orig[0], row.orig[1], row.orig[2], 1e-6f});
      for (int i = 0; i < 3; ++i) row.rgb[i] = row.orig[static_cast<size_t>(i)] / m;
    }
    row.per.clear();
    for (; belongs(p); ++p) row.per.emplace(p->first.substr(prefix.size()), p->second);
    apply(row);
  }
}

inline bool digits(const std::string& s, size_t at) {
  return at < s.size() && std::all_of(s.begin() + at, s.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
}
inline bool validScope(const std::string& id) {
  if (id.size() < 11) return false;
  for (int k = 0; k < 3; ++k)
    if (!((id[k] >= 'A' && id[k] <= 'Z') || (id[k] >= '0' && id[k] <= '9'))) return false;
  if (id.substr(3) == "_ColorAll") return true;
  const size_t cut = id.size() - 8;
  if (id.substr(cut, 6) != "_Color" || !digits(id, cut + 6)) return false;
  return cut == 3 || (cut == 7 && id.compare(3, 2, "_C") == 0 && digits(id.substr(5, 2), 0));
}
inline std::string sharedScope(const std::string& slot) {
  const std::string s = slot.substr(0, 3) + "_ColorAll";
  return validScope(s) && slot.find('/') != std::string::npos ? s : std::string();
}
inline std::string localScope(std::string slot) {
  const size_t slash = slot.find('/');
  if (slash == std::string::npos) return {};
  slot[slash] = '_';
  return validScope(slot) && !slot.ends_with("_ColorAll") ? slot : std::string();
}
} // namespace recolor_test::effect_reset
