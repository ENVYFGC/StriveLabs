#include "recordings.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cwctype>
#include <locale>
#include <random>
#include <string_view>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>
#include "offsets.h"

namespace recordings {
namespace {

// ---- notation --------------------------------------------------------------

// Slots store screen direction, so forward depends on the side.
uint16_t dirBits(char digit, int32_t side) {
  const bool faces_right = (side == kDirRight);
  const uint16_t fwd  = faces_right ? IF_Right : IF_Left;
  const uint16_t back = faces_right ? IF_Left  : IF_Right;
  switch (digit) {
    case '1': return IF_Down | back;
    case '2': return IF_Down;
    case '3': return IF_Down | fwd;
    case '4': return back;
    case '5': return 0;
    case '6': return fwd;
    case '7': return IF_Up | back;
    case '8': return IF_Up;
    case '9': return IF_Up | fwd;
    default:  return 0;
  }
}

// Screen bits -> numpad digit.
char dirDigit(uint16_t bits, int32_t side) {
  const bool faces_right = (side == kDirRight);
  const bool fwd  = (bits & (faces_right ? IF_Right : IF_Left))  != 0;
  const bool back = (bits & (faces_right ? IF_Left  : IF_Right)) != 0;
  const bool up   = (bits & IF_Up)   != 0;
  const bool down = (bits & IF_Down) != 0;
  if (up   && back) return '7';
  if (up   && fwd)  return '9';
  if (down && back) return '1';
  if (down && fwd)  return '3';
  if (up)           return '8';
  if (down)         return '2';
  if (back)         return '4';
  if (fwd)          return '6';
  return '5';
}

struct Btn { uint16_t bit; const char* name; };
constexpr Btn kButtons[] = {
  {IF_P, "P"}, {IF_K, "K"}, {IF_S, "S"}, {IF_H, "H"}, {IF_Dust, "D"},
  {IF_Dash, "Dash"}, {IF_RC, "RC"}, {IF_FD, "FD"}, {IF_Respect, "Respect"},
};

bool symbolBits(const std::string& sym, int32_t side, uint16_t& out, bool& is_dir) {
  if (sym.size() == 1 && sym[0] >= '1' && sym[0] <= '9') {
    out = dirBits(sym[0], side);
    is_dir = true;
    return true;
  }
  is_dir = false;
  std::string up;
  for (char c : sym) up += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  if (up == "P") { out = IF_P;    return true; }
  if (up == "K") { out = IF_K;    return true; }
  if (up == "S") { out = IF_S;    return true; }
  if (up == "H") { out = IF_H;    return true; }
  if (up == "HS") { out = IF_H;   return true; }
  if (up == "D") { out = IF_Dust; return true; }
  if (up == "DASH")    { out = IF_Dash;    return true; }
  if (up == "RC")      { out = IF_RC;      return true; }
  if (up == "FD")      { out = IF_FD;      return true; }
  if (up == "RESPECT" || up == "T") { out = IF_Respect; return true; }
  return false;
}

std::string stripComment(const std::string& line) {
  const auto hash = line.find('#');
  std::string s = (hash == std::string::npos) ? line : line.substr(0, hash);
  const auto b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return {};
  const auto e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// Run of identical frames -> notation, as a delta from the previous frame.
// A transition token costs one frame, hence the (run_len - 1) wait.
std::string emitRun(uint16_t prev, uint16_t cur, size_t run_len, int32_t side, bool use_t=false) {
  std::vector<std::string> parts;

  const char pd = dirDigit(prev, side);
  const char cd = dirDigit(cur, side);
  if (pd != cd) {
    // A new held direction replaces the old, so only neutral needs a release.
    if (cd == '5') parts.push_back(std::string("]") + pd + "[");
    else           parts.push_back(std::string("[") + cd + "]");
  }
  for (const auto& b : kButtons) {
    const bool was = (prev & b.bit) != 0;
    const bool now = (cur  & b.bit) != 0;
    const auto name=use_t && b.bit==IF_Respect ? "T" : b.name;
    if (now && !was) parts.push_back(std::string("[") + name + "]");
    if (was && !now) parts.push_back(std::string("]") + name + "[");
  }

  std::string out;
  if (parts.empty()) {
    out = "W" + std::to_string(run_len);
  } else {
    for (size_t i = 0; i < parts.size(); i++) {
      if (i) out += "+";
      out += parts[i];
    }
    if (run_len > 1) out += " W" + std::to_string(run_len - 1);
  }
  return out;
}

std::string framesToNotation(const uint16_t* flags, int32_t n, int32_t side, bool use_t=false) {
  if (n <= 0) return {};
  std::string out;
  uint16_t prev = 0;
  int32_t i = 0, tokens_on_line = 0;
  while (i < n) {
    const uint16_t v = flags[i] & IF_Any;
    int32_t j = i + 1;
    while (j < n && (flags[j] & IF_Any) == v) j++;
    out += emitRun(prev, v, static_cast<size_t>(j - i), side, use_t);
    if (++tokens_on_line >= 6) { out += "\n"; tokens_on_line = 0; } else out += " ";
    prev = v; i = j;
  }
  if (!out.empty() && out.back() == ' ') out.pop_back();
  out += "\n";
  return out;
}

std::string slotToNotation(const MemorySlot& slot) {
  const int32_t n = slot.max_time;
  if (n <= 4 || n > static_cast<int32_t>(kFlagBuffer)) return {};

  std::string out;
  uint16_t prev = 0;
  int32_t i = 0;
  int tokens_on_line = 0;
  while (i < n) {
    // Mask off the training menu keys (Play/Memory/Select) that get recorded
    // alongside real inputs; they are not part of the sequence.
    const uint16_t v = slot.flags[i] & IF_Any;
    int32_t j = i + 1;
    while (j < n && (slot.flags[j] & IF_Any) == v) j++;

    out += emitRun(prev, v, static_cast<size_t>(j - i), slot.direction);
    if (++tokens_on_line >= 6) { out += "\n"; tokens_on_line = 0; }
    else                        out += " ";

    prev = v;
    i = j;
  }
  if (!out.empty() && out.back() == ' ') out.pop_back();
  out += "\n";
  return out;
}

}  // namespace

// ---- parsing ---------------------------------------------------------------

#include "notation.inc"
#include "profiles.inc"
#include "mix_files.inc"

// ---- writing ---------------------------------------------------------------

bool writeSlot(int slot_index, const std::vector<uint16_t>& frames,
               int32_t direction, uint8_t chara_id, std::wstring& error) {
  if (slot_index < 0 || slot_index >= kSlotCount) {
    error = L"slot index out of range";
    return false;
  }
  if (frames.size() <= 4 || frames.size() > kMaxFrames) {
    error = L"frame count out of range";
    return false;
  }
  auto* slots = findSlots();
  if (!slots) {
    error = L"could not locate the training slot array";
    return false;
  }

  MemorySlot& slot = slots[slot_index];
  // Real recordings stamp the character that made them. The field's exact
  // role is unclear, so preserve it rather than overwrite it.
  if (chara_id != kKeepCharaId) slot.chara_id = chara_id;
  slot._pad[0] = slot._pad[1] = slot._pad[2] = 0;
  slot.direction  = direction;
  slot.start_time = 0;                       // start right away
  std::memset(slot.flags, 0, sizeof(slot.flags));
  std::memcpy(slot.flags, frames.data(), frames.size() * sizeof(uint16_t));
  // Written last: the game may read this slot from another thread, and a
  // length set before the data would expose frames that are not there yet.
  slot.max_time = static_cast<int32_t>(frames.size());
  return true;
}

// ---- export ----------------------------------------------------------------

bool exportSlot(int slot_index, const std::filesystem::path& path,
                std::wstring& error) {
  if (slot_index < 0 || slot_index >= kSlotCount) {
    error = L"slot index out of range";
    return false;
  }
  auto* slots = findSlots();
  if (!slots) { error = L"could not locate the training slot array"; return false; }

  const MemorySlot& slot = slots[slot_index];
  if (slot.max_time <= 4) { error = L"slot is empty"; return false; }

  const std::string body = slotToNotation(slot);
  if (body.empty()) { error = L"nothing to export"; return false; }

  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) { error = L"could not write file"; return false; }

  out << "# exported from StriveLabs -- training slot " << (slot_index + 1) << "\n";
  out << "# " << slot.max_time << " frames, side "
      << (slot.direction == kDirLeft ? "2P" : "1P") << "\n";
  out << body;
  return out.good();
}

bool writeFramesToFile(const std::vector<uint16_t>& frames,
                       const std::filesystem::path& path,
                       int32_t direction, std::wstring& error) {
  if (frames.empty()) { error = L"nothing to write"; return false; }
  const std::string body = framesToNotation(frames.data(),
                                            static_cast<int32_t>(frames.size()), direction);
  if (body.empty()) { error = L"nothing to write"; return false; }
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) { error = L"could not write file"; return false; }
  out << "# captured from replay\n";
  out << "# " << frames.size() << " frames, side "
      << (direction == kDirLeft ? "2P" : "1P") << "\n";
  out << body;
  return out.good();
}

std::string suggestName(int slot_index) {
  if (slot_index < 0 || slot_index >= kSlotCount) return {};
  auto* slots = findSlots();
  if (!slots) return {};
  const MemorySlot& slot = slots[slot_index];
  if (slot.max_time <= 4 || slot.max_time > static_cast<int32_t>(kFlagBuffer)) return {};

  // Frame count, then the first few distinct inputs. Filename-safe only.
  constexpr int kMaxTokens = 4;
  std::string name = std::to_string(slot.max_time) + "f";
  std::string prev_tok;
  int taken = 0;
  const int32_t n = slot.max_time;
  for (int32_t i = 0; i < n && taken < kMaxTokens; ) {
    const uint16_t v = slot.flags[i] & IF_Any;
    int32_t j = i + 1;
    while (j < n && (slot.flags[j] & IF_Any) == v) j++;
    i = j;
    if (v == 0) continue;

    std::string tok;
    const char d = dirDigit(v, slot.direction);
    if (d != '5') tok += d;
    for (const auto& b : kButtons)
      if (v & b.bit) tok += b.name;
    if (tok.empty() || tok == prev_tok) continue;

    name += "_" + tok;
    prev_tok = tok;
    taken++;
  }
  return name;
}

std::wstring describeSlot(int slot_index) {
  if (slot_index < 0 || slot_index >= kSlotCount) return L"";
  auto* slots = findSlots();
  if (!slots) return L"slots not found";
  const MemorySlot& slot = slots[slot_index];
  if (slot.max_time <= 4) return L"empty";
  return std::to_wstring(slot.max_time) + L" frames \u00B7 " +
         (slot.direction == kDirLeft ? L"P2" : L"P1");
}

// ---- live stream -----------------------------------------------------------

namespace {
  std::vector<uint16_t> g_stream;
  size_t                g_stream_pos = 0;
  bool                  g_stream_on  = false;
  bool                  g_stream_armed = false;
  std::shared_ptr<const MixProgram> g_stream_mix;
  bool                  g_stream_played = false;
  enum class MixState { Off, Ready, Playing, Finished };
  std::atomic<MixState> g_mix_state{MixState::Off};
}

void streamArm(std::vector<uint16_t> frames, std::shared_ptr<const MixProgram> mix) {
  g_stream = std::move(frames);
  g_stream_pos = 0;
  g_stream_on = false;
  g_stream_armed = !g_stream.empty();
  g_stream_mix = std::move(mix);
  g_stream_played = false;
  g_mix_state.store(streamMix()?MixState::Ready:MixState::Off,std::memory_order_relaxed);
}

bool streamMix() { return g_stream_armed && bool(g_stream_mix); }

std::string mixProgressText() {
  switch(g_mix_state.load(std::memory_order_relaxed)){
    case MixState::Ready: return "Mix ready";
    case MixState::Playing: return "Mix playing";
    case MixState::Finished: return "Mix finished";
    default: return {};
  }
}

bool streamPlayMix() {
  if (!streamMix()) return false;
  streamOnRoundStart();
  return true;
}

void streamOnRoundStart() {
  if (!g_stream_armed) return;
  // The first route is already sampled by parseFile. Its buffer has room
  // for the longest route, including alternatives on later rounds.
  if (g_stream_mix && g_stream_played)
    notation::sample(*g_stream_mix, g_stream, notation::generator());
  g_stream_played = true;
  g_stream_pos = 0;
  g_stream_on = true;      // stays armed so it re-syncs on every round reset
  if(g_stream_mix)g_mix_state.store(MixState::Playing,std::memory_order_relaxed);
}

bool streamArmed() { return g_stream_armed; }

void streamStart(std::vector<uint16_t> frames) {
  streamArm(std::move(frames));
  g_stream_armed = false;
  g_stream_on = !g_stream.empty();
}

void streamStop() {
  g_stream_on = g_stream_armed = g_stream_played = false;
  g_stream_pos = 0;
  g_stream.clear();
  g_stream_mix.reset();
  g_mix_state.store(MixState::Off,std::memory_order_relaxed);
}
bool streamActive() { return g_stream_on; }
size_t streamPos() { return g_stream_pos; }
size_t streamLen() { return g_stream.size(); }

uint16_t streamNext() {
  if (!g_stream_on || g_stream_pos >= g_stream.size()) { g_stream_on = false; return 0; }
  const auto word=g_stream[g_stream_pos++];
  if(g_stream_mix && g_stream_pos==g_stream.size())
    g_mix_state.store(MixState::Finished,std::memory_order_relaxed);
  return word;
}

// ---- files -----------------------------------------------------------------

std::vector<std::filesystem::path> scanDir(const std::filesystem::path& dir) {
  std::vector<std::filesystem::path> out;
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) return out;
  for (std::filesystem::directory_iterator it(dir,ec), end; !ec && it!=end; it.increment(ec)) {
    std::error_code type_error;
    if (!it->is_regular_file(type_error)) continue;
    const auto ext = it->path().extension().wstring();
    if (_wcsicmp(ext.c_str(),L".txt")==0) out.push_back(it->path());
  }
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace recordings
