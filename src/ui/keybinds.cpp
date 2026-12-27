#include "keybinds.h"
#include "bind_watcher.h"
#include "editor_shortcuts.h"

#include <Windows.h>
#include <Xinput.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace binds {
  const char* const NAMES[COUNT] = {"framebar", "hitboxes", "pause", "advance", "menu", "save",
                                    "takeover_1p", "takeover_2p", "load", "up", "down", "left", "right",
                                    "training_record", "training_playback", "training_reset", "online_version",
                                    "box_pause", "box_step", "free_camera", "color_editor", "box_editor", "step_back", "tick_back", "tick_forward", "reload_script", "hide_hud", "free_camera_wider", "free_camera_narrower",
#define SL_KEY(id, name, label, group, help) name,
#include "shortcut_actions.inc"
#undef SL_KEY
  };
  const wchar_t* const LABELS[ROW_COUNT] = {L"Frame bar", L"Hitboxes", L"Pause", L"Advance Frame",
                                        L"Menu", L"Rewind point & takeover", L"Takeover 1P", L"Takeover 2P",
                                        L"Rewind", L"Menu Up", L"Menu Down", L"Menu Left", L"Menu Right",
                                        L"Record dummy", L"Play dummy", L"Reset position",
                                        L"Online window", L"Hold fight", L"Step forward one frame", L"Free camera",
                                        L"Color editor", L"Script & boxes", L"Step back one frame", L"Previous timeline tick", L"Next timeline tick", L"Reload script file", L"Hide all HUD", L"Free camera wider view", L"Free camera narrower view",
#define SL_KEY(id, name, label, group, help) label,
#include "shortcut_actions.inc"
#undef SL_KEY
    L"Next preset", L"Previous preset", L"Last used preset", L"Switch to this preset"
  };
  int key[COUNT] = {VK_F1, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, 0, 0, 0,
                    BindWatcherI::KEY_CTRL | 'O', 0, 0, 0,
                    BindWatcherI::KEY_CTRL | BindWatcherI::KEY_ALT | 'E', BindWatcherI::KEY_CTRL | BindWatcherI::KEY_ALT | 'B', 0, 0, 0};
  unsigned short pad[COUNT] = {0, 0, 0, 0, XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_START, 0, 0, 0, 0,
                               XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT, 0, 0, 0, 0};

  const char* const G_NAMES[G_COUNT] = {"up", "down", "left", "right", "p", "k", "s", "hs", "d", "dash", "rc", "fd", "respect"};
  const wchar_t* const G_LABELS[G_COUNT] = {L"Up", L"Down", L"Left", L"Right", L"Punch", L"Kick", L"Slash",
                                            L"Heavy Slash", L"Dust", L"Dash", L"Roman Cancel", L"Faultless Defense", L"Respect"};
  // Defaults: game's keyboard layout (WASD + U I O J K L) and a common pad layout.
  int gkey[G_COUNT] = {'W', 'S', 'A', 'D', 'U', 'I', 'O', 'J', 'K', 0, 'L', 0, 0};
  unsigned short gpad[G_COUNT] = {XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT,
                                  XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_Y, XINPUT_GAMEPAD_B,
                                  XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, XINPUT_GAMEPAD_LEFT_SHOULDER, 0, 0};
  int use_mod_binds = 0;

  // Freeze each assignment before reading the user's config. Reset only a requested group.
  static const auto default_keys = std::to_array(key);
  static const auto default_pads = std::to_array(pad);
  static const auto default_game_keys = std::to_array(gkey);
  static const auto default_game_pads = std::to_array(gpad);

  Mapping currentMapping() {
    return {std::to_array(key), std::to_array(pad), std::to_array(gkey), std::to_array(gpad), use_mod_binds};
  }
  Mapping defaultMapping() {
    return {default_keys, default_pads, default_game_keys, default_game_pads, 0};
  }
  bool menuUnassigned() { return key[MENU] == 0 && pad[MENU] == 0; }
  static SwitchMap global;
  static Assign assign = nullptr;
  void onAssign(Assign fn) { assign = fn; }
  const SwitchMap& switches() { return global; }
  void setSwitches(const SwitchMap& shortcuts) {
    global = shortcuts;
    refreshFilter();
  }
  Shortcut row(int id) {
    if (id >= 0 && id < COUNT) return {key[id],pad[id]};
    if (isSwitch(id)) return global.display(id);
    if (id >= GAME_BASE && id < GAME_BASE + G_COUNT) return {gkey[id-GAME_BASE],gpad[id-GAME_BASE]};
    return {};
  }
  int SwitchMap::keyboard(int code) const {
    if (code <= 0) return -1;
    for (int i=0; i<SWITCH_COUNT; ++i) if (cycle[i].key==code) return i;
    for (int i=0; i<PRESET_LIMIT; ++i) if (direct[i].key==code) return i+SWITCH_COUNT;
    return -1;
  }
  int SwitchMap::controller(unsigned short held, unsigned short edge) const {
    int best=-1, bits=0;
    auto match=[&](const Shortcut& s, int id) {
      if ((s.pad&edge) && (s.pad&held)==s.pad && std::popcount(s.pad)>bits) {
        best=id; bits=std::popcount(s.pad);
      }
    };
    for(int i=0;i<SWITCH_COUNT;++i) match(cycle[i],i);
    for(int i=0;i<PRESET_LIMIT;++i) match(direct[i],i+SWITCH_COUNT);
    return best;
  }
  bool SwitchMap::prefix(unsigned short chord) const {
    if (!chord) return false;
    auto sub=[&](const Shortcut& s) {return s.pad!=chord && (s.pad&chord)==chord;};
    return std::any_of(cycle.begin(), cycle.end(), sub) || std::any_of(direct.begin(),direct.end(),sub);
  }
  static unsigned mapping_epoch = 0;
  unsigned mappingEpoch() {return mapping_epoch;}
  void refreshFilter() {
    ++mapping_epoch;
    std::array<int, COUNT+SWITCH_COUNT+PRESET_LIMIT+1> codes{};
    std::copy_n(key,COUNT,codes.begin());
    int n=COUNT;
    for(const auto& s:global.cycle) if(s.key) codes[n++]=s.key;
    for(const auto& s:global.direct) if(s.key) codes[n++]=s.key;
    if (menuUnassigned()) codes[n++]=VK_F5;
    editor_keys::stamp assigned = 0;
    for (int i = 0; i < n; ++i) {
      const int code = codes[i];
      if ((code & BindWatcherI::KEY_CTRL) && !(code & BindWatcherI::KEY_ALT))
        assigned |= editor_keys::ctrlBit(code & 255, (code & BindWatcherI::KEY_SHIFT) != 0);
    }
    editor_keys::assignedCtrl.store(assigned);
    BindWatcherI::replaceFilter(codes.data(),n);
  }

  void applyMapping(const Mapping& v) {
    std::copy(v.keys.begin(), v.keys.end(), key);
    std::copy(v.pads.begin(), v.pads.end(), pad);
    std::copy(v.game_keys.begin(), v.game_keys.end(), gkey);
    std::copy(v.game_pads.begin(), v.game_pads.end(), gpad);
    use_mod_binds = v.custom;
    refreshFilter();
  }

  bool isDefault(int id) {
    if (isSwitch(id)) return row(id)==Shortcut{};
    if (id >= 0 && id < COUNT) return key[id] == default_keys[id] && pad[id] == default_pads[id];
    if (id < GAME_BASE || id >= GAME_BASE + G_COUNT) return true;
    const int i = id - GAME_BASE;
    return gkey[i] == default_game_keys[i] && gpad[i] == default_game_pads[i];
  }

  void restoreDefault(int id) {
    if (id >= 0 && id < COUNT) {
      key[id] = default_keys[id];
      pad[id] = default_pads[id];
      refreshFilter();
    } else if (id >= GAME_BASE && id < GAME_BASE + G_COUNT) {
      const int i = id - GAME_BASE;
      gkey[i] = default_game_keys[i];
      gpad[i] = default_game_pads[i];
    }
  }

  // RECFLG bits (see dllmain RECFLG_ENUM; FD is 0x8000)
  static const unsigned int G_RECFLG[G_COUNT] = {0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x400, 0x800, 0x8000, 0x200};

  int capturing = -1;
  static Device target_device = Device::Either;
  Device captureDevice() { return target_device; }
  static unsigned long long capture_start = 0;
  static unsigned short collecting = 0, padNeutral = 0;
  static bool dirty = false;

  unsigned short heldPadMask() {
    if (!BindWatcherI::desktopInputEnabled()) return 0;
    static ULONGLONG retry_at[4] = {};  // An empty slot is polled again only every 1.5 s, connected pads every tick
    const ULONGLONG now = GetTickCount64();
    unsigned short m = 0;
    for (DWORD i = 0; i < 4; i++) {
      if (now < retry_at[i]) continue;
      XINPUT_STATE st{};
      if (XInputGetState(i, &st) != ERROR_SUCCESS) { retry_at[i] = now + 1500; continue; }
      const auto& g = st.Gamepad;
      m |= g.wButtons & ~(PAD_LT | PAD_RT);
      if (g.bLeftTrigger  > 100) m |= PAD_LT;
      if (g.bRightTrigger > 100) m |= PAD_RT;
      const int dz = 12000;  // left stick folds into the d-pad bits
      if (g.sThumbLY >  dz) m |= XINPUT_GAMEPAD_DPAD_UP;
      if (g.sThumbLY < -dz) m |= XINPUT_GAMEPAD_DPAD_DOWN;
      if (g.sThumbLX < -dz) m |= XINPUT_GAMEPAD_DPAD_LEFT;
      if (g.sThumbLX >  dz) m |= XINPUT_GAMEPAD_DPAD_RIGHT;
    }
    return m;
  }

  unsigned int takeoverRecFlag() {
    if (!BindWatcherI::desktopInputEnabled()) return 0;
    const unsigned short held = heldPadMask();
    unsigned int flag = 0;
    for (int i = 0; i < G_COUNT; i++) {
      const bool kb = gkey[i] && (GetAsyncKeyState(gkey[i]) & 0x8000);
      const bool pd = gpad[i] && (held & gpad[i]) == gpad[i];
      if (kb || pd) flag |= G_RECFLG[i];
    }
    return flag;
  }

  static int indexOf(const std::string& k, const char* prefix, const char* const* names, int count) {
    const size_t n = strlen(prefix);
    if (k.compare(0, n, prefix) != 0) return -1;
    for (int i = 0; i < count; i++) if (k.compare(n, std::string::npos, names[i]) == 0) return i;
    return -1;
  }

  bool loadLine(const std::string& k, const std::string& v) {
    int i;
    try {
      if (k == "takeover_use_mod_binds") { use_mod_binds = std::stoi(v) ? 1 : 0; return true; }
      if ((i = indexOf(k, "bind_", NAMES, COUNT)) >= 0) { key[i] = std::stoi(v) & 0x7FF; BindWatcherI::addToFilter(key[i]); return true; }
      if ((i = indexOf(k, "pad_", NAMES, COUNT)) >= 0)  { pad[i] = static_cast<unsigned short>(std::stoi(v)); return true; }
      if ((i = indexOf(k, "gbind_", G_NAMES, G_COUNT)) >= 0) { gkey[i] = std::stoi(v) & 0xFF; return true; }
      if ((i = indexOf(k, "gpad_", G_NAMES, G_COUNT)) >= 0)  { gpad[i] = static_cast<unsigned short>(std::stoi(v)); return true; }
    } catch (...) { return true; }
    return false;
  }

  void save(std::ostream& out, const Mapping& v) {
    out << "takeover_use_mod_binds=" << v.custom << "\n";
    for (int i = 0; i < COUNT; i++) out << "bind_" << NAMES[i] << "=" << v.keys[i] << "\n";
    for (int i = 0; i < COUNT; i++) out << "pad_" << NAMES[i] << "=" << v.pads[i] << "\n";
    for (int i = 0; i < G_COUNT; i++) out << "gbind_" << G_NAMES[i] << "=" << v.game_keys[i] << "\n";
    for (int i = 0; i < G_COUNT; i++) out << "gpad_" << G_NAMES[i] << "=" << v.game_pads[i] << "\n";
  }

  static std::wstring plainKeyName(int vk);
  std::wstring keyName(int code) {
    if (code == 0) return L"none";
    std::wstring mods;
    if (code & BindWatcherI::KEY_CTRL) mods += L"Ctrl+";
    if (code & BindWatcherI::KEY_SHIFT) mods += L"Shift+";
    if (code & BindWatcherI::KEY_ALT) mods += L"Alt+";
    return mods + plainKeyName(code & 0xFF);
  }
  static std::wstring plainKeyName(int vk) {
    if (vk == 0) return L"none";
    UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    switch (vk) {  // extended keys need the extended bit for a correct name
      case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_INSERT: case VK_DELETE:
      case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT: case VK_DIVIDE: case VK_NUMLOCK:
      case VK_LWIN: case VK_RWIN: case VK_APPS: case VK_RCONTROL: case VK_RMENU:
        sc |= 0x100; break;
      default: break;
    }
    wchar_t buf[64];
    if (GetKeyNameTextW(static_cast<LONG>(sc << 16), buf, 64) > 0) return buf;
    return L"VK " + std::to_wstring(vk);
  }

  std::wstring padName(unsigned short mask) {
    static const struct { unsigned short bit; const wchar_t* name; } T[] = {
      {XINPUT_GAMEPAD_DPAD_UP, L"DUp"}, {XINPUT_GAMEPAD_DPAD_DOWN, L"DDown"}, {XINPUT_GAMEPAD_DPAD_LEFT, L"DLeft"},
      {XINPUT_GAMEPAD_DPAD_RIGHT, L"DRight"}, {XINPUT_GAMEPAD_START, L"Start"}, {XINPUT_GAMEPAD_BACK, L"Back"},
      {XINPUT_GAMEPAD_LEFT_THUMB, L"LS"}, {XINPUT_GAMEPAD_RIGHT_THUMB, L"RS"}, {XINPUT_GAMEPAD_LEFT_SHOULDER, L"LB"},
      {XINPUT_GAMEPAD_RIGHT_SHOULDER, L"RB"}, {PAD_LT, L"LT"}, {PAD_RT, L"RT"}, {XINPUT_GAMEPAD_A, L"A"},
      {XINPUT_GAMEPAD_B, L"B"}, {XINPUT_GAMEPAD_X, L"X"}, {XINPUT_GAMEPAD_Y, L"Y"}};
    if (mask == 0) return L"none";
    std::wstring s;
    for (const auto& t : T) if (mask & t.bit) { if (!s.empty()) s += L"+"; s += t.name; }
    return s.empty() ? std::wstring(L"?") : s;
  }

  static bool validRow(int id) {
    return (id >= 0 && id < ROW_COUNT) || (id >= GAME_BASE && id < GAME_BASE + G_COUNT);
  }
  void clearBinding(int id, Device device) {
    if (!validRow(id) || device == Device::Either) return;
    if (isSwitch(id)) { if (assign) assign(id,device,0); return; }
    const bool game = id >= GAME_BASE;
    if (device == Device::Controller) (game ? gpad[id - GAME_BASE] : pad[id]) = 0;
    else {
      (game ? gkey[id - GAME_BASE] : key[id]) = 0;
    }
    if (!game) refreshFilter();
    dirty = true;
  }
  void beginCapture(int id, Device device) {
    if (!validRow(id)) return;
    collecting = padNeutral = 0;
    capturing = id;
    target_device = device;
    capture_start = GetTickCount64();
    BindWatcherI::setCaptureAll(true);
  }
  void cancelCapture() { collecting = padNeutral = 0; capturing = -1; target_device = Device::Either; BindWatcherI::setCaptureAll(false); }

  // The first 300 ms are ignored so the confirm key's own repeat does not get captured.
  static bool tooEarly() { return GetTickCount64() - capture_start < 300; }

  void offerKey(int code) {
    if (capturing < 0 || tooEarly()) return;
    const int vk = code & 0xFF;
    switch (vk) {  // a modifier alone: wait for the key it goes with
      case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
      case VK_MENU: case VK_LMENU: case VK_RMENU: return;
      default: break;
    }
    if (vk == VK_ESCAPE) { cancelCapture(); return; }
    if (vk == VK_BACK) {
      // The text HUD accepts either input. Backspace clears its keyboard
      // assignment and Ctrl+Backspace clears its controller assignment.
      const auto device = target_device == Device::Either
        ? ((code & BindWatcherI::KEY_CTRL) ? Device::Controller : Device::Keyboard) : target_device;
      clearBinding(capturing, device);
      cancelCapture();
      return;
    }
    if (target_device == Device::Controller) return;
    if ((assign && !assign(capturing,Device::Keyboard,code & 0x7ff)) || isSwitch(capturing)) { cancelCapture(); return; }
    if (capturing >= GAME_BASE) gkey[capturing - GAME_BASE] = vk;  // takeover keys: the key alone
    else { key[capturing] = code & 0x7FF; refreshFilter(); }
    dirty = true;
    cancelCapture();
  }
  void offerPad(unsigned short heldMask) {
    if (capturing < 0 || target_device == Device::Keyboard || tooEarly() || heldMask == 0) return;
    if ((assign && !assign(capturing,Device::Controller,heldMask)) || isSwitch(capturing)) { cancelCapture(); return; }
    if (capturing >= GAME_BASE) gpad[capturing - GAME_BASE] = heldMask;
    else {pad[capturing] = heldMask; ++mapping_epoch;}
    dirty = true;
    cancelCapture();
  }
  unsigned short collectingPad() { return collecting; }
  // Capture a complete controller chord, even when the buttons arrive on
  // different ticks. Ignore the button that opened the row until released.
  void observePad(unsigned short held, unsigned short edge) {
    if (capturing<0 || target_device==Device::Keyboard) return;
    if (tooEarly()) { padNeutral=held; return; }
    padNeutral &= held;
    held &= ~padNeutral;
    if (collecting && (held & collecting)!=collecting) { offerPad(collecting); return; }
    if (edge & held) collecting |= held;
  }
  bool consumeDirty() { const bool d = dirty; dirty = false; return d; }
}
