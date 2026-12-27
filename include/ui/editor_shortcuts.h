#pragma once
#include "keybinds.h"
#include <atomic>
#include <chrono>

// The editor owns its draft on the render thread. Send a single button
// activation there, never a reference to ImGui or to its mutable session.
// A disabled or hidden command expires in that frame. Opening the editor
// can take an extra battle tick while the fighter view becomes available.
namespace editor_keys {
  using stamp = unsigned long long;
  inline std::atomic<stamp> pending{0}, opening{0};
  inline thread_local int current = -1;
  inline thread_local bool enabled = false;
  // Preserve the built-in Ctrl shortcuts unless the active layout or a
  // preset switch explicitly owns that chord. No cross-thread table reads.
  inline std::atomic<stamp> assignedCtrl{0};
  constexpr stamp ctrlBit(int vk, bool shift) {
    return vk >= 'A' && vk <= 'Z' ? stamp{1} << (vk - 'A' + (shift ? 26 : 0)) : 0;
  }
  inline bool localCtrl(int vk, bool shift) {
    return enabled && !(assignedCtrl.load() & ctrlBit(vk, shift));
  }
  inline stamp now() {
    return 1 + static_cast<stamp>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
  }
  inline void send(int action) {
    if(action==binds::ANIM_OPEN)opening.store(now());
    else pending.store((now()<<8)|static_cast<unsigned>(action));
  }
  inline void frame(bool allow) {
    enabled=allow;
    const stamp event=pending.exchange(0);
    current=allow && event && now()-(event>>8)<250 ? static_cast<int>(event&255) : -1;
    if(!allow)opening.store(0);
  }
  inline bool wantsOpen() {
    const stamp sent=opening.load();
    return sent && now()-sent<800;
  }
  inline void dismissOpen() {opening.store(0);}
  inline bool pressed(int action) {return current==action;}
  inline void clear() {pending.store(0);opening.store(0);}
}
