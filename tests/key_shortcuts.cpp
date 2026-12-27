// No OS hooks, file access or controller polling. Exercise the production
// layout filter, key lookup and chord resolver with deterministic inputs.
#include "bind_watcher.h"
#include "editor_shortcuts.h"
#include "keybindings.h"
#include <Windows.h>
#include <Xinput.h>
#include <array>
#include <cassert>
#include <iostream>
#include <set>
#include <utility>

namespace BindWatcherI {
  std::set<int> filter;
  std::vector<int> pending;
  bool desktopInputEnabled() { return false; }
  void addToFilter(unsigned long code) { if (code) filter.insert(code & 255); }
  void replaceFilter(const int* codes, int count) {
    filter.clear();
    for (int i = 0; i < count; ++i) addToFilter(codes[i]);
  }
  void setCaptureAll(bool) {}
  std::vector<int> getInputs(bool) { return std::exchange(pending, {}); }
}
namespace imgui_overlay {
  bool text = false;
  bool typing() { return text; }
}
int main() {
  using namespace binds;
  constexpr int chord = BindWatcherI::KEY_CTRL | BindWatcherI::KEY_ALT;
  constexpr WORD left = XINPUT_GAMEPAD_LEFT_SHOULDER;
  constexpr WORD right = XINPUT_GAMEPAD_RIGHT_SHOULDER;
  constexpr WORD both = left | right;
  Keybinds input;
  auto post = [&](int code) {
    assert(BindWatcherI::filter.contains(code & 255));
    BindWatcherI::pending.push_back(code);
    input.checkBinds();
  };
  auto idle = [&] {
    assert(input.takePresetRequest() == -1);
    for (int a = 0; a < COUNT; ++a) assert(!input.actionState(a));
  };
  const auto original = defaultMapping();
  SwitchMap switches;
  switches.cycle[0] = {chord | VK_NEXT, both};
  switches.direct.back() = {chord | VK_F4, PAD_LT | XINPUT_GAMEPAD_A};
  setSwitches(switches);
  for (const auto& action : extras) {
    assert(!original.keys[action.id] && !original.pads[action.id]);
    auto m = original;
    m.keys[action.id] = chord | 'T';
    m.pads[action.id] = PAD_RT | XINPUT_GAMEPAD_B;
    applyMapping(m);
    post(chord | 'T');
    assert(input.takeAction(action.id));
    post(chord | 'T' | BindWatcherI::REPEAT);
    idle();
    input.pollBindings(PAD_RT, PAD_RT, 15);
    idle();
    input.pollBindings(m.pads[action.id], XINPUT_GAMEPAD_B, 35);
    assert(input.takeAction(action.id));
    input.pollBindings(m.pads[action.id], 0, 100);
    input.pollBindings(0, 0, 110);
    idle();
  }
  auto recording = original;
  recording.keys[STREAM_DUMMY] = BindWatcherI::KEY_CTRL | 'S';
  recording.pads[PAUSE] = left;
  applyMapping(recording);
  editor_keys::frame(true);
  assert(!editor_keys::localCtrl('S', false) && editor_keys::localCtrl('Z', false));
  post(chord | VK_F4);
  assert(input.takePresetRequest() == SWITCH_COUNT + PRESET_LIMIT - 1);
  post(VK_F4 | BindWatcherI::REPEAT);
  idle();
  post(VK_F4);
  assert(input.takeAction(ADVANCE));
  post(VK_F4 | BindWatcherI::REPEAT);
  assert(input.takeAction(ADVANCE));
  imgui_overlay::text = true;
  post(chord | VK_NEXT);
  post(recording.keys[STREAM_DUMMY]);
  input.pollBindings(both, both, 200);
  input.pollBindings(0, 0, 205);
  idle();
  imgui_overlay::text = false;
  for (WORD first : {left, right}) {
    input.pollBindings(first, first, 300);
    idle();
    input.pollBindings(both, both ^ first, 340);
    assert(input.takePresetRequest() == 0);
    input.pollBindings(both, 0, 480);
    input.pollBindings(0, 0, 490);
    idle();
  }
  input.pollBindings(left, left, 500);
  input.pollBindings(0, 0, 540);
  assert(input.takeAction(PAUSE));
  input.pollBindings(left, left, 600);
  applyMapping(original);
  input.pollBindings(0, 0, 700);
  idle();
  assert(editor_keys::localCtrl('S', false));
  assert(!BindWatcherI::filter.contains('S'));
  assert(BindWatcherI::filter.contains(VK_NEXT));
  std::cout << "PASS  " << std::size(extras)
            << " key and pad routes, 64th target, Ctrl priority, repeats, chord order, tap and layout change\n";
}
