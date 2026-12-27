#pragma once

// Load/save Eddienput-style .txt recordings via GGST's training slots.
// Slot layout read from the running game (battle version 5.00).

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include "offsets.h"

namespace recordings {

// Input bits, the same as RECFLG_ENUM in dllmain. 16 bits per frame.
enum InputFlag : uint16_t {
  IF_Up      = 0x0001, IF_Down = 0x0002, IF_Left = 0x0004, IF_Right = 0x0008,
  IF_P       = 0x0010, IF_K    = 0x0020, IF_S    = 0x0040, IF_H     = 0x0080,
  IF_Dust    = 0x0100,
  IF_Respect = 0x0200,
  IF_Dash    = 0x0400,   // dash macro
  IF_RC      = 0x0800,   // roman cancel macro
  IF_FD      = 0x8000,   // faultless defense

  // Training menu keys (play, record, select), not player input.
  IF_System  = 0x1000 | 0x2000 | 0x4000,
  IF_Any     = static_cast<uint16_t>(~IF_System),
};

// One training recording slot, as laid out in memory.
// 2400 playable frames plus 300 frames of lead-in make the 2700-entry buffer.
constexpr uint32_t kMaxFrames   = 2400;
constexpr uint32_t kFlagBuffer  = 2700;
constexpr int      kSlotCount   = 5;      // user-visible slots; 8 exist (5 + 3 buffer)
constexpr int32_t  kDirRight    = 0;      // facing right
constexpr int32_t  kDirLeft     = 1;      // facing left
constexpr int32_t  kEmptyMaxTime = -1;    // what the game writes into an empty slot

#pragma pack(push, 1)
struct MemorySlot {
  uint8_t  chara_id;
  uint8_t  _pad[3];
  int32_t  direction;    // side the recording plays on
  int32_t  max_time;     // length in frames; -1 = empty, <=4 also treated as empty
  int32_t  start_time;   // lead-in before playback; 0 = start right away
  uint16_t flags[kFlagBuffer];
};
#pragma pack(pop)
static_assert(sizeof(MemorySlot) == 5416, "MemorySlot size mismatch");

// Offset of the slots inside the save data. The same offset the slots occupy
// in the decrypted SYSTEM.sav, so the on-disk layout mirrors the struct.
constexpr uint32_t kTrainingSlotOffset = gamepos::save::training_slots;

// Live slot array, resolved through the game's accessor. nullptr if the
// signature failed (e.g. after a patch moves the getter).
MemorySlot* findSlots();

// Eddienput notation: W<n> wait, X tap, [X] hold, ]X[ release, + same frame,
// # comment. A native slot receives one concrete take. A mix stream retains
// the validated program for independent choices at every round or Play.
enum class Destination { Slot, Stream };
struct MixProgram;
struct ParseResult {
  std::vector<uint16_t> frames;
  std::wstring          error;      // empty on success
  std::shared_ptr<const MixProgram> mix;
  size_t shortest = 0, longest = 0;
  bool timing_cues = false;         // menu/sound cues count time only
  bool ok() const { return error.empty(); }
};

// Slots store screen direction, so `side` decides how 4/6 map: P1 faces right.
ParseResult parseText(const std::string& text, int32_t side, Destination into=Destination::Slot);
ParseResult parseFile(const std::filesystem::path& path, int32_t side, Destination into=Destination::Slot);

// kKeepCharaId leaves the slot's existing character ID alone.
constexpr uint8_t kKeepCharaId = 0xFF;

bool writeSlot(int slot_index, const std::vector<uint16_t>& frames,
               int32_t direction, uint8_t chara_id, std::wstring& error);

// Slot -> notation. Deliberately independent of GGST's save system, which only
// flushes slots on game exit; going through it would force a restart between
// recording and sharing. The .txt is the persistence layer instead.
bool exportSlot(int slot_index, const std::filesystem::path& path,
                std::wstring& error);

// Write an arbitrary frame array as notation (used by replay capture, which
// never touches a MemorySlot).
bool writeFramesToFile(const std::vector<uint16_t>& frames,
                       const std::filesystem::path& path,
                       int32_t direction, std::wstring& error);

// Short slot summary for the menu.
std::wstring describeSlot(int slot_index);

// Self-describing filename stem, e.g. "110f_6_6_2S_2H". Empty if slot is empty.
std::string suggestName(int slot_index);

// One portable drill contains all five visible slots, in order. No save
// pointers, character IDs, padding, system keys or unused tail data on disk.
using SlotBank = std::array<MemorySlot,kSlotCount>;
bool snapshotSlots(SlotBank& out, std::wstring& error);
bool saveProfile(const std::filesystem::path& folder, const std::wstring& name,
                 const SlotBank& bank, std::filesystem::path& saved, std::wstring& error);
bool readProfile(const std::filesystem::path& file, SlotBank& bank, std::wstring& error);

// A shareable mix contains one relative-facing option per nonzero slot.
using MixWeights = std::array<uint32_t,kSlotCount>;
// Build a weighted, side-normalized snapshot. No temporary TXT and no slot edits.
ParseResult mixFromSlots(const SlotBank& bank, const MixWeights& weights, int32_t side);
bool saveMix(const std::filesystem::path& folder, const std::wstring& name,
             const SlotBank& bank, const MixWeights& weights, std::filesystem::path& saved,
             bool& extended_symbols, std::wstring& error);
bool readMixSlots(const std::filesystem::path& file, int32_t side, SlotBank& bank,
                  MixWeights& weights, std::wstring& error, ParseResult* playback=nullptr);

// Game thread only. Commit checks the exact slots shown in the preview.
// Undo restores in-memory data only while the loaded drill is still current.
class ProfileEdit {
  SlotBank prior_{}, applied_{};
  MemorySlot* owner_ = nullptr;
public:
  bool commit(const SlotBank& expected, const SlotBank& incoming, bool keep_blanks,
              std::wstring& error, bool* changed=nullptr);
  bool canUndo() const;
  bool undo(std::wstring& error);
  void forget() { owner_=nullptr; }
};

// ---- live stream -----------------------------------------------------------
// Feeds inputs straight into the engine one frame at a time via the
// UpdateBattleInput hook, instead of writing a MemorySlot. That bypasses the
// 2700-frame slot buffer entirely, so a stream can be longer, and it stays
// frame-exact because the engine pulls one word per frame it actually
// processes (unlike a virtual controller, which pushes on a wall clock and
// drifts on any hitch).
// Arm a stream: it holds at frame 0 until the round-call event fires
// (BOM_EVENT_BATTLE_START), so playback lines up with the round starting rather
// than with whenever the menu button was pressed. Replay input buffers include
// intro/menu frames, so the event is the only reliable anchor.
void     streamArm(std::vector<uint16_t> frames, std::shared_ptr<const MixProgram> mix={});
bool     streamMix();
bool     streamPlayMix();           // only consumes Play while a mix stream is armed
// Atomic state for the overlay. Never reveal the option or its duration.
// Stop or leaving Training removes the readout.
std::string mixProgressText();
void     streamOnRoundStart();      // call when BATTLE_START fires
bool     streamArmed();
void     streamStart(std::vector<uint16_t> frames);   // start immediately
void     streamStop();
bool     streamActive();
// Next frame's flags, or 0 when the stream is finished. Advances the cursor.
uint16_t streamNext();
size_t   streamPos();
size_t   streamLen();

// ---- files -----------------------------------------------------------------
std::vector<std::filesystem::path> scanDir(const std::filesystem::path& dir);

}  // namespace recordings
