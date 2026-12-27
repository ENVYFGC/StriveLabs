#pragma once
#include <algorithm>
#include <charconv>
#include <random>
#include <string_view>

// Training only. Poldraunic's fixed per-defender minimum (StriveLabs PR #22)
// with a separately sampled Random mode. No game state or gameplay RNG is held.
struct MinimumWallDamageSetting {
  static constexpr int off = -1;
  static constexpr int random = -2;
  static constexpr int wall_stick = 3000;
  static constexpr int wall_break = 10000;
  const char* id;
  int value = off;  // Serialized. A nonnegative legacy value selects Fixed.
  int last_fixed = 0;
  int rolled = off; // Runtime only.

  int mode() const { return value == random ? 2 : value >= 0 ? 1 : 0; }
  int floor() const { return value == random ? rolled : value; }

  void reset() { value = rolled = off; last_fixed = 0; }
  void set(int amount) {
    value = std::clamp(amount, off, wall_break);
    if (value >= 0) last_fixed = value;
    rolled = off;
  }
  void select(int choice) {
    if (choice < 0 || choice > 2 || mode() == choice) return;
    value = choice == 2 ? random : choice == 1 ? last_fixed : off;
    rolled = off;
  }
  void load(std::string_view text) {
    if (text.empty()) { reset(); return; }
    int amount = off;
    const char* end = text.data() + text.size();
    const auto p = std::from_chars(text.data(), end, amount);
    if (p.ec != std::errc{} || p.ptr != end || amount < random) { reset(); return; }
    if (amount == random) select(2);
    else set(amount);
  }
  template<class Generator>
  void update(bool battle_start, Generator& gen) {
    if (value == random && (battle_start || rolled == off))
      rolled = std::uniform_int_distribution<int>(0,wall_stick - 1)(gen);
  }
};
