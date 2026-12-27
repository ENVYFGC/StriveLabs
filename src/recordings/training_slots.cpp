#include "recordings.h"
#include "sigscan.h"

namespace recordings {

// The slot array is found by resolving the game's own accessor, not by
// scanning memory for the struct shape -- scanning cannot tell the live array
// apart from the ~11 identical spare copies of the save data the game keeps.
// Tail of GGST's slot getter:
//   48 8B 05 ?? ?? ?? ??   mov rax,[rip+disp]   ; save data
//   48 05 D4 84 02 00      add rax,0x284D4      ; training slots
// The "add rax,284D4" half is what makes the pattern unique.

MemorySlot* findSlots() {
  static uintptr_t* s_static = nullptr;
  static bool s_tried = false;

  if (!s_static && !s_tried) {
    s_tried = true;
    uintptr_t hit = 0;
    try {  // the scan throws on a miss, so a pattern lost to a patch means no slots, not a crash
      hit = sigscan::get().scan(PAT_TRAINING_REC_SLOTS);
    } catch (...) {}
    if (hit) {
      const int32_t disp = *reinterpret_cast<const int32_t*>(hit + 3);
      s_static = reinterpret_cast<uintptr_t*>(hit + 7 + disp);
    }
  }
  if (!s_static) return nullptr;

  // Re-read each call; the save data moves between sessions.
  const uintptr_t save_data = *s_static;
  if (!save_data) return nullptr;
  return reinterpret_cast<MemorySlot*>(save_data + kTrainingSlotOffset);
}

}  // namespace recordings
