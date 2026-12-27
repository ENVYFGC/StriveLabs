#pragma once
#include "effect_search.h"
#include <iomanip>
#include <sstream>
#include <utility>

namespace recolor_test {
struct ColorMember {
  // Region, material, or effect. Region indices belong to a stamped map.
  char type = 'E';
  std::string part, stamp, label;
  fx_search::Swatch key;
  int region = -1;
  float value = 1;
  bool operator==(const ColorMember& b) const {
    return type == b.type && part == b.part && key == b.key && region == b.region;
  }
};
using ColorLinks = std::map<std::string, std::vector<ColorMember>>;
inline void addMember(std::vector<ColorMember>& group, ColorMember m) {
  auto found = std::find(group.begin(), group.end(), m);
  if (found == group.end()) group.push_back(std::move(m));
  else *found = std::move(m);
}
inline void writeLinks(std::ostream& out, const ColorLinks& links) {
  out << "SL-LINKS-1\n";
  for (const auto& [name, members] : links)
    for (const auto& m : members)
      out << std::quoted(name) << ' ' << m.type << ' ' << std::quoted(m.part) << ' ' << std::quoted(m.stamp)
          << ' ' << std::quoted(m.label) << ' ' << std::quoted(m.key.first) << ' ' << std::quoted(m.key.second)
          << ' ' << m.region << ' ' << m.value << '\n';
}
inline bool readLinks(std::istream& in, ColorLinks& links) {
  std::string line, name;
  if (!std::getline(in, line) || line != "SL-LINKS-1") return false;
  ColorLinks loaded;
  while (std::getline(in, line)) {
    std::istringstream row(line);
    ColorMember m;
    if (!(row >> std::quoted(name) >> m.type >> std::quoted(m.part) >> std::quoted(m.stamp)
          >> std::quoted(m.label) >> std::quoted(m.key.first) >> std::quoted(m.key.second)
          >> m.region >> m.value) || name.empty() || !std::isfinite(m.value) || m.value < 0 || m.value > 1 ||
          (m.type != 'E' && m.type != 'M' && m.type != 'R')) return false;
    loaded[name].push_back(std::move(m));
  }
  links = std::move(loaded);
  return true;
}
}  // namespace recolor_test
