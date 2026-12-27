// Rebindable inputs. Two tables:
//   hotkeys  - the mod's own actions (menu, pause, takeover...), one VK + one pad mask each
//   game     - takeover inputs (directions, P/K/S/HS/D, Dash, RC, FD, Respect), same shape
// The menu starts a capture; the input layer (keyboard hook drain, pad poll) offers
// inputs to it. A targeted capture only accepts the selected device.
#pragma once
#include <array>
#include <ostream>
#include <string>

namespace binds {
  enum Action { FRAMEBAR, HITBOXES, PAUSE, ADVANCE, MENU, SAVE, TAKEOVER_P1, TAKEOVER_P2, LOAD, UP, DOWN, LEFT, RIGHT,
                TRAINING_RECORD, TRAINING_PLAYBACK, TRAINING_RESET, ONLINE_VERSION, BOX_PAUSE, BOX_STEP, FREE_CAMERA, COLOR_EDITOR, BOX_EDITOR, STEP_BACK, TICK_BACK, TICK_FORWARD, RELOAD_SCRIPT, HIDE_HUD, FREE_CAMERA_WIDER, FREE_CAMERA_NARROWER,
#define SL_KEY(id, name, label, group, help) id,
#include "shortcut_actions.inc"
#undef SL_KEY
                COUNT };
  // The first 29 actions are the complete version 1 on-disk schema.
  constexpr int LEGACY_COUNT = FREE_CAMERA_NARROWER + 1;
  enum SwitchRow { PRESET_NEXT = COUNT, PRESET_PREVIOUS, PRESET_LAST, PRESET_DIRECT, ROW_COUNT };
  constexpr int SWITCH_COUNT = PRESET_DIRECT - PRESET_NEXT;
  constexpr int PRESET_LIMIT = 64;
  constexpr bool isSwitch(int row) { return row >= PRESET_NEXT && row < ROW_COUNT; }
  struct Shortcut {
    int key = 0;
    unsigned short pad = 0;
    bool operator==(const Shortcut&) const = default;
  };
  struct SwitchMap {
    std::array<Shortcut, SWITCH_COUNT> cycle{};
    std::array<Shortcut, PRESET_LIMIT> direct{};
    unsigned active = 0;
    Shortcut display(int row) const {
      if (row == PRESET_DIRECT && active < direct.size()) return direct[active];
      if (row >= PRESET_NEXT && row < PRESET_DIRECT) return cycle[row-PRESET_NEXT];
      return {};
    }
    // Return the most specific completed chord. The caller gives this action
    // priority over ordinary hotkeys for the whole input tick.
    int keyboard(int code) const;
    int controller(unsigned short held, unsigned short edge) const;
    bool prefix(unsigned short chord) const;
  };
  const SwitchMap& switches();
  void setSwitches(const SwitchMap& shortcuts);
  Shortcut row(int id);
  enum class Group { Recording, Replay, Display, Shots, Colors, Script, Animation };
  struct Extra { Action id; Group group; const char* tip; };
  inline constexpr Extra extras[] = {
#define SL_KEY(id, name, label, group, help) {id, Group::group, help},
#include "shortcut_actions.inc"
#undef SL_KEY
  };
  static_assert(sizeof(extras)/sizeof(extras[0]) == COUNT - LEGACY_COUNT);
  extern const char* const NAMES[COUNT];      // config ids
  extern const wchar_t* const LABELS[ROW_COUNT];  // menu labels
  extern int key[COUNT];                      // VK code (+ BindWatcherI::KEY_* for Ctrl/Shift/Alt), 0 = none
  extern unsigned short pad[COUNT];           // XINPUT_GAMEPAD_* mask, 0 = none

  // Takeover (game) inputs. Pad masks may include the pseudo bits PAD_LT / PAD_RT.
  enum GameAction { G_UP, G_DOWN, G_LEFT, G_RIGHT, G_P, G_K, G_S, G_HS, G_D, G_DASH, G_RC, G_FD, G_RESPECT, G_COUNT };
  extern const char* const G_NAMES[G_COUNT];
  extern const wchar_t* const G_LABELS[G_COUNT];
  extern int gkey[G_COUNT];
  extern unsigned short gpad[G_COUNT];
  extern int use_mod_binds;                   // 0 = game's own mapping in takeover, 1 = these binds
  constexpr unsigned short PAD_LT = 0x0400, PAD_RT = 0x0800;  // unused XInput bits, used for triggers

  unsigned short heldPadMask();               // all pads OR'd, with stick->dpad and triggers folded in
  unsigned int takeoverRecFlag();             // RECFLG bits from the current keyboard + pad state

  bool loadLine(const std::string& k, const std::string& v);  // returns true if consumed
  struct Mapping {
    std::array<int, COUNT> keys{};
    std::array<unsigned short, COUNT> pads{};
    std::array<int, G_COUNT> game_keys{};
    std::array<unsigned short, G_COUNT> game_pads{};
    int custom = 0;
    bool operator==(const Mapping&) const = default;
  };
  Mapping currentMapping();
  Mapping defaultMapping();
  void applyMapping(const Mapping& values);
  void refreshFilter();
  unsigned mappingEpoch();
  bool menuUnassigned();
  void save(std::ostream& out, const Mapping& values);
  inline void save(std::ostream& out) { save(out, currentMapping()); }
  std::wstring keyName(int vk);
  std::wstring padName(unsigned short mask);

  // capture ids: 0..COUNT-1 = hotkey row, GAME_BASE+i = game row
  constexpr int GAME_BASE = 100;
  static_assert(ROW_COUNT < GAME_BASE);
  extern int capturing;                       // capture id, -1 = idle
  enum class Device { Either, Keyboard, Controller };
  Device captureDevice();
  // Called on the game thread before replacing a binding. The preset manager
  // owns shared shortcuts and checks for conflicts across saved layouts.
  using Assign = bool(*)(int, Device, int);
  void onAssign(Assign fn);
  unsigned short collectingPad();  // complete combination before the first release
  void observePad(unsigned short heldMask, unsigned short edge);
  void beginCapture(int id, Device device = Device::Either);
  void clearBinding(int id, Device device);
  bool isDefault(int id);
  void restoreDefault(int id);
  void cancelCapture();
  void offerKey(int vk);                      // keyboard hook drain, while capturing
  void offerPad(unsigned short heldMask);     // pad poll, on a new button edge, while capturing
  bool consumeDirty();                        // true once after a bind changed (menu saves config)
}
