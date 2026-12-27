#pragma once
#include "effect_reset.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

namespace recolor_test::effect_reset {
// Read all rows or none. A short read, bad channel or duplicate key must not
// silently become a smaller palette the next time this color is saved.
inline bool parseRows(std::istream& in, bool captured, Colors& out) {
  Colors rows;
  std::string line;
  while (std::getline(in,line)) {
    if (!line.empty() && line.back()=='\r') line.pop_back();
    if (line.empty()) continue;
    const auto tab=line.rfind('\t');
    if (tab==std::string::npos || !tab || line.find('\0')!=std::string::npos || line.find('\r')!=std::string::npos) return false;
    const auto key=line.substr(0,tab);
    const auto sep=key.find('\t');
    if (captured ? (!sep || sep==std::string::npos || sep+1>=key.size() || sep!=key.rfind('\t')) : sep!=std::string::npos) return false;
    std::istringstream values(line.substr(tab+1));
    values.imbue(std::locale::classic());
    std::array<float,3> rgb{};
    if (!(values>>rgb[0]>>rgb[1]>>rgb[2]) || !(values>>std::ws).eof() ||
        !std::all_of(rgb.begin(),rgb.end(),[](float v){ return std::isfinite(v); }) ||
        !rows.emplace(key,rgb).second) return false;
  }
  if (!in.eof() || in.bad()) return false;
  out.swap(rows);
  return true;
}
inline bool loadRows(const std::filesystem::path& file, bool captured, bool allowMissing, Colors& out) {
  std::error_code ec;
  if (allowMissing && !std::filesystem::exists(file,ec) && !ec) { out.clear(); return true; }
  std::ifstream f(file,std::ios::binary);
  return f && parseRows(f,captured,out);
}
inline std::string formatRows(const Colors& rows) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out<<std::setprecision(std::numeric_limits<float>::max_digits10);
  for (const auto& [key,c] : rows) out<<key<<'\t'<<c[0]<<' '<<c[1]<<' '<<c[2]<<"\r\n";
  return out.str();
}
// The editor's last reset lives outside project exports, recovery, and the
// saved-color folder. Never import or export an undo copy as a palette.
struct Snapshot {
  Colors fx, cap;
  bool operator==(const Snapshot&) const = default;
  bool empty() const { return fx.empty() && cap.empty(); }
};
inline std::filesystem::path backupPath(const std::filesystem::path& colors, const Editor& e) {
  const auto scope = localScope(e.slot);
  if (scope.empty() || e.project < 0) return {};
  return colors / "effect_undo" / (e.project ? "project-" + std::to_string(e.project) : "local") / (scope + ".txt");
}
inline bool readSnapshot(const std::filesystem::path& file, const Editor& editor, Snapshot& out) {
  if (file.empty() || localScope(editor.slot).empty()) return false;
  std::error_code ec;
  const auto length = std::filesystem::file_size(file, ec);
  if (ec || !length || length > (16u << 20)) return false;
  std::ifstream f(file, std::ios::binary);
  f.imbue(std::locale::classic());
  std::string version, slot;
  int project = -1;
  size_t nf = 0, nc = 0;
  if (!(f >> version >> slot >> project >> nf >> nc) || version != "Effects1" || slot != editor.slot ||
      project != editor.project || nf > 100000 || nc > 100000) return false;
  Snapshot result;
  for (size_t i = 0; i < nf + nc; ++i) {
    std::string key;
    std::array<float, 3> rgb{};
    if (!(f >> std::quoted(key) >> rgb[0] >> rgb[1] >> rgb[2]) || key.empty() || key.size() > 4096 ||
        key.find_first_of("\r\n") != std::string::npos || key.find('\0') != std::string::npos ||
        !std::all_of(rgb.begin(), rgb.end(), [](float value) { return std::isfinite(value); })) return false;
    if ((i < nf) != (key.find('\t') == std::string::npos)) return false;
    if (!(i < nf ? result.fx : result.cap).emplace(key, rgb).second) return false;
  }
  std::string trailer;
  if (!(f >> trailer) || trailer != "End" || !(f >> std::ws).eof() || result.empty()) return false;
  out = std::move(result);
  return true;
}
inline bool writeSnapshot(const std::filesystem::path& colors, const Editor& editor, const Snapshot& state) {
  namespace fs = std::filesystem;
  const auto file = backupPath(colors, editor);
  if (file.empty() || state.empty()) return false;
  std::error_code ec;
  fs::create_directories(file.parent_path(), ec);
  if (ec) return false;
  const auto parent = fs::canonical(file.parent_path(), ec);
  if (ec || parent.parent_path().parent_path() != fs::canonical(colors, ec) || ec) return false;
  // Own only the directory we created. Never remove someone else's work in progress.
  auto pending=file;
  pending+=".pending";
  if (!fs::create_directory(pending,ec)) return false;
  const auto tmp=pending/"effects.new";
  struct Cleanup {
    const fs::path& tmp;
    const fs::path& pending;
    ~Cleanup() { std::error_code ec; fs::remove(tmp,ec); fs::remove(pending,ec); }
  } cleanup{tmp,pending};
  std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
  if (!f) return false;
  f.imbue(std::locale::classic());
  f << "Effects1 " << editor.slot << ' ' << editor.project << ' ' << state.fx.size() << ' ' << state.cap.size() << '\n';
  f << std::setprecision(std::numeric_limits<float>::max_digits10);
  for (const auto* colors : {&state.fx, &state.cap})
    for (const auto& [key, c] : *colors) f << std::quoted(key) << ' ' << c[0] << ' ' << c[1] << ' ' << c[2] << '\n';
  f << "End\n";
  f.close();
  Snapshot proof;
  if (!f || !readSnapshot(tmp, editor, proof) || !(proof == state)) return false;
  fs::rename(tmp, file, ec);
  return !ec;
}
} // namespace recolor_test::effect_reset
