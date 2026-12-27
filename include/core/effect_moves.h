#pragma once
#include "effect_search.h"

namespace recolor_test::fx_search {
// Names from the fighter script (state names, not inputs). A common
// movement or a reaction ends the action but keeps the last move in view.
inline std::string moveLabel(const std::string& state) {
  static const Index names{
    {"NmlAtk5A","5P"}, {"NmlAtk5B","5K"}, {"NmlAtk5CNear","c.S"}, {"NmlAtk5CFar","f.S"},
    {"NmlAtk5D","5H"}, {"NmlAtk5E","5D"}, {"NmlAtk2A","2P"}, {"NmlAtk2B","2K"},
    {"NmlAtk2C","2S"}, {"NmlAtk2D","2H"}, {"NmlAtk2E","2D"}, {"NmlAtk6A","6P"},
    {"NmlAtk6B","6K"}, {"NmlAtk6C","6S"}, {"NmlAtk6D","6H"},
    {"NmlAtkAir5A","j.P"}, {"NmlAtkAir5B","j.K"}, {"NmlAtkAir5C","j.S"},
    {"NmlAtkAir5D","j.H"}, {"NmlAtkAir5E","j.D"},
    {"KAO_SP01_HF","Hell's Fang"}, {"KAO_SP02_HF_Add","Hell's Fang follow-up"},
    {"KAO_SP03_GH_Land","Gauntlet Hades"}, {"KAO_SP03_GH_Air","Gauntlet Hades (mid-air)"},
    {"KAO_SP04_GH_Add","Rising Kick"}, {"KAO_SP05_ID_S_Land","S Inferno Divider"},
    {"KAO_SP05_ID_S_Air","S Inferno Divider (mid-air)"}, {"KAO_SP05_ID_HS_Land","H Inferno Divider"},
    {"KAO_SP05_ID_HS_Air","H Inferno Divider (mid-air)"}, {"KAO_SP06_ID_Add1","Uppercut"},
    {"KAO_SP07_ID_Add2","Axe Kick"}, {"KAO_SP08_DS","Dead Spike"},
    {"KAO_SP09_BS_Land","Blood Scythe"}, {"KAO_SP09_BS_Air","Blood Scythe (mid-air)"},
    {"KAO_SP10_NE","Nightmare Edge"}, {"KAO_SP11_NE_Add","Nightmare Edge follow-up"},
    {"KAO_SP12_NOY","Not Over Yet"}, {"KAO_SP12_NOY_exe","Not Over Yet"},
    {"KAO_ULT01_CS","Carnage Scissors"}, {"KAO_ULT02_BK","Blood Kain IDEA"},
    {"KAO_ULT03_DbD","Devoured by Darkness"}, {"KAO_ULT03_DbD_exe","Devoured by Darkness"},
    {"KAO_ULT04_BO_exe","Black Onslaught"}, {"GunFlame","Gun Flame"}, {"CounterBlitz","Counter Blitz"}
  };
  const auto it = names.find(state);
  return it == names.end() ? std::string{} : it->second;
}
inline bool usedBy(const std::string& uses, const std::string& label) {
  if (label.empty()) return false;
  for (size_t i = 0; i < uses.size();) {
    const auto end = uses.find(", ", i);
    if (uses.compare(i, end == std::string::npos ? uses.size() - i : end - i, label) == 0) return true;
    if (end == std::string::npos) break;
    i = end + 2;
  }
  return false;
}
struct PlayedMove {
  std::string state, label, sampled;
  bool active = false;
  int frame = -1;
  uint64_t serial = 0;
  void sample(const std::string& next, int time, bool skill) {
    const bool same = next == sampled;
    const bool restart = same && active && time < frame;
    frame = time;
    if (same && !restart && (active || !skill)) return;
    sampled = next;
    active = false;
    if (next.empty()) return;
    for (const char* prefix : {"CmnAct","Event","Tutorial","WSB_","WorldSideBreak","3on3_","vs","Debug","DUMMY"})
      if (next.rfind(prefix, 0) == 0) return;
    const auto name = moveLabel(next);
    if (name.empty() && !skill && next.rfind("NmlAtk", 0) != 0) return;
    state = next;
    label = name;
    active = true;
    ++serial;
  }
};
inline int followSide(const std::string& code, const std::string& local, const std::string& other,
                      int side, bool editingOtherMirror) {
  if (side < 0 || side > 1 || code.empty()) return -1;
  if (local == code && (other != code || !editingOtherMirror)) return side;
  return other == code ? side ^ 1 : -1;
}
// Only one continuous linkParticle sequence in kao_409_deadspike_start_sub.
// The flash (kao_409_start), launch, hit and disappearance are separate.
inline const std::vector<std::string>& startup(const std::string& code, const std::string& state) {
  static const std::vector<std::string> empty, spike{"kao_409_n01","kao_409_n02","kao_409_n03","kao_409_n04"};
  return code == "KAO" && state == "KAO_SP08_DS" ? spike : empty;
}
// Pins belong to the list, independently of the fighter's next action.
inline const std::vector<std::string>& listStartup(const std::string& slot, const std::vector<std::string>& live,
                                                  const std::vector<std::string>& pins) {
  if (pins.empty()) return live;
  static const std::vector<std::string> none;
  const auto& phases = startup(slot.substr(0, 3), "KAO_SP08_DS");
  for (const auto& n : phases)
    if (std::find(pins.begin(), pins.end(), n) == pins.end()) return none;
  return phases;
}
inline void includePhases(std::vector<std::string>& pins, const std::vector<std::string>& phases) {
  for (const auto& n : phases)
    if (std::find(pins.begin(), pins.end(), n) == pins.end()) pins.push_back(n);
}
// An exact normalized match in this fighter's effect list is enough to
// follow the move from frame one. Reject colliding names and partial matches.
inline std::string indexedTitle(const Index& index, const std::string& state) {
  const auto key = fold(state);
  if (key.empty()) return {};
  std::string title;
  for (const auto& [name, uses] : index) {
    if (name.empty() || name.front() != '@') continue;
    for (size_t i = 0; i < uses.size();) {
      const auto end = uses.find(", ", i);
      const auto item = uses.substr(i, end == std::string::npos ? end : end-i);
      if (fold(item) == key) {
        if (!title.empty() && item != title) return {};
        title = item;
      }
      if (end == std::string::npos) break;
      i = end + 2;
    }
  }
  return title;
}
struct RecentMove {
  std::string state, title;
  std::vector<std::string> names;
};
struct MoveGroup {
  std::vector<RecentMove> recent;
  void remember(const std::string& next) {
    if (next == state) return;
    recent.erase(std::remove_if(recent.begin(), recent.end(), [&](const auto& r) {
      return r.state == next || r.state == state;
    }), recent.end());
    if (state.empty() || effects.empty()) return;
    RecentMove r{state, title, {effects.begin(),effects.end()}};
    includePhases(r.names, phases);
    recent.insert(recent.begin(), std::move(r));
    if (recent.size() > 6) recent.pop_back();
  }
  std::string slot, state, title, label;
  int side = -1;
  uint64_t serial = 0;
  bool active = false;
  size_t listed = 0;
  std::set<std::string> effects, previous;
  std::vector<std::string> phases;
  bool update(const std::string& key, const std::string& code, int player, const PlayedMove& move,
              const Index* index, const std::set<std::string>& now, const std::set<std::string>& loaded) {
    const bool reset = slot != key || side != player;
    if (reset) { *this = {}; slot = key; side = player; }
    const bool start = reset || serial != move.serial;
    bool changed = start || active != move.active;
    if (start) {
      remember(move.state);
      serial = move.serial;
      state = move.state;
      label = move.label;
      if (label.empty() && index) label = indexedTitle(*index, state);
      title = label.empty() ? state : label;
      phases = startup(code, state);
      effects.clear();
    }
    active = move.active;
    if (index && !label.empty() && (changed || loaded.size() != listed)) {
      for (const auto& n : loaded) if (usedBy(moves(*index, n), label)) effects.insert(n);
    }
    listed = loaded.size();
    for (const auto& n : phases) if (loaded.count(n)) effects.insert(n);
    for (const auto& n : now) {
      const std::string uses = index ? moves(*index, n) : std::string{};
      if (usedBy(uses, label) || (active && !previous.count(n) && (uses.empty() || label.empty())))
        effects.insert(n);
    }
    previous = now;
    return changed;
  }
};
template<class View> Swatches startupKeys(const View& view, const std::vector<std::string>& phases) {
  Swatches keys;
  for (const auto& phase : phases) {
    const auto row = std::find_if(view.captured.begin(), view.captured.end(), [&](const auto& c) {
      return c.effect == phase && c.key.size() >= 2 && c.key.compare(c.key.size()-2, 2, "\t2") == 0;
    });
    if (row == view.captured.end()) return {};
    keys.emplace("", row->key);
  }
  return keys.size() == phases.size() ? keys : Swatches{};
}
} // namespace recolor_test::fx_search
