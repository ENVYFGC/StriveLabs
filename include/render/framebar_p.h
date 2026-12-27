#pragma once
#include "framebar.h"

#include "arcsys.h"
#include "draw_utils.h"
#include "menu.h"

#include <utility>
#include <cstdint>

constexpr int FRAME_SEGMENTS = 120;

enum PlayerStateType {
  PST_Idle = 0,
  PST_BlockStunned,
  PST_HitStunned,
  PST_Busy,
  PST_Attacking,
  PST_ProjectileAttacking,
  PST_Recovering,
  PST_Dash,
  PST_Knockdown,
  PST_Otg,
  PST_Lying,
  PST_None,
  PST_End
};

inline bool isHitLike(PlayerStateType t) { return t == PST_HitStunned || t == PST_Knockdown || t == PST_Otg || t == PST_Lying; }

enum ModifierType {
  MT_None = 0x0,
  MT_Cancellable = 0x1,
  MT_Projectile = 0x2,
  MT_SegmentEnd = 0x4,
  MT_CrossUp = 0x8,
  MT_CleanHit = 0x10,
  MT_Perfect = 0x20,  // a move that started on the first frame it could
  MT_Connect = 0x40,  // the active frame on which the move connected (hit or block)
  MT_Guard = 0x80
};
inline ModifierType operator|(ModifierType a, ModifierType b) { return (ModifierType)((int)a | (int)b);}
inline ModifierType operator&(ModifierType a, ModifierType b) { return (ModifierType)((int)a & (int)b);}
inline ModifierType& operator|=(ModifierType& a, ModifierType b) { return (a = a | b);}
inline ModifierType& operator&=(ModifierType& a, ModifierType b) { return (a = a & b);}

struct ProjectileTracker {
  struct ProjectileInfo {
    asw_entity *direct_parent;
    asw_entity *root_parent;
    bool alive;
    int old;           // 0: brand new (protected), 1: not new, 2: marked old
    int hit_delay = 2; // this entity has hit something already and should not be considered for further damage

    ProjectileInfo(asw_entity *source) {
      direct_parent = source->parent_obj;
      root_parent = direct_parent;
      alive = true;
      old = 0;
    }
    ProjectileInfo(asw_entity *source, const std::pair<asw_entity *, ProjectileInfo> &parent_info) {
      direct_parent = parent_info.first;
      root_parent = parent_info.second.root_parent;
      alive = true;
      old = parent_info.second.old;
    }
  };

  std::unordered_map<asw_entity *, ProjectileInfo> ownership;

  void markOld(asw_player &player);
  void processFrame();
  void debugDump();
  void reset() { ownership.clear(); }
};

struct PlayerState {
  bool any_prjt = false;

public:
  int time = -1;
  PlayerStateType type = PST_Idle;
  int state_time = 0;
  int trunc_time = 0;
  bool active_stall = true;
  bool can_cancel = false;
  bool guard = false;
  bool show_crossup = false;
  bool cut_short = false;  // a burst or a Roman Cancel: cuts stun or recovery short
  int left = -1;           // countdown: frames of stun or recovery left, -1 if unknown
  int rec_left = -1;       // in recovery: frames of it still to come after this one, -1 if unknown
  int stun = 0;            // the player's own stun timer; jumps up when a new hit lands

  // -2 means our x < other x
  // -1 means our x = other x but we just came from -2
  // 1 means our x = other x but we just came from 2
  // 2 means our x > other x
  int side_state = 0;

  PlayerState() = default;
  PlayerState(asw_player &curr_player, asw_player &opp_player, const PlayerState &last, bool combo_active, bool show_crossup);

  bool isStunned() const { return isHitLike(type) || type == PST_BlockStunned; }
  bool anyProjectiles() const { return (type == PST_ProjectileAttacking) || any_prjt; }
};

struct FrameInfo {
  PlayerStateType state = PST_None;
  ModifierType mods = MT_None;
  double decay = 1.0;
  int trunc = 0;
  // Input bar: numpad direction relative to facing (0 = no data), the buttons
  // held at the end of the cell, and every button newly pressed in it.
  uint8_t input_dir = 0;
  uint16_t input_held = 0;
  uint16_t input_pressed = 0;
  // One block: how many last frames of this cell's stretch stay as cells, as set
  // when the stretch (or its fold) began.
  uint8_t keep = 0;
  // Gaps: on the last neutral frame between two stuns, how many frames the side in
  // stun could act before the next one began.
  int gap = 0;
  uint16_t frames = 0;  // frames this cell holds: 1, more when folded (drawn wider, with its count)
  int64_t column = 0;  // position in the fixed-width display grid, before wrapping
};

struct MoveStats {
  int startup = 0;
  int guard_frames = 0;
  int gap_base = 0;
  bool gap_guard = false;
  std::vector<std::pair<int, int>> actives{{0, 0}};
  int hit_on = 0;  // which active frame connected first (0 = none)
  bool hit_timed = false;  // that hit left stun of a set length (not an OTG or launch)
  void update(const PlayerState &current);
};

struct PlayerData {
  FrameInfo segments[FRAME_SEGMENTS];
  MoveStats working_stats;
  MoveStats displayed_stats;
  PlayerState previous_state;
  PlayerState current_state;
  PlayerStateType pre_idle = PST_None;  // what came before the current neutral stretch

  void resetFrames();
  void initSegment(int curr_idx);
  void truncSegment(int prev_idx);
  void fadeSegment(int fade_idx);
  void updateSegment(int prev_idx, int curr_idx);
  void updateMove();
  void shift(const PlayerState &data);
};

struct FrameBar::Data {
  DrawContext tool;
  int last_game_frame = -1;
  // Input bar: presses not yet stored in a cell (hitstop and super freeze
  // frames are skipped by the bar, so their presses go to the next cell).
  uint16_t pending_press[2] = {0, 0};
  // Last frames of a folded stretch: cells right after the folded one, written as
  // they happen; the bar moves past them when the fold ends.
  static constexpr int MAX_UNFOLD = 8;
  int fold_tail_n = 0;
  bool folding = false;
  int fold_keep = 0;  // read once per fold, so changing the setting mid-fold can't mix the two
  bool combo_active = false;
  int current_segment_idx = 0;
  int64_t next_column = 0;
  bool tracking_advantage = false;
  int advantage = 0;
  std::pair<PlayerData, PlayerData> data;

  /*template <class RetT, std::enable_if<!std::is_void_v<RetT>>, class... ArgT>
  std::pair<RetT, RetT> doBoth(RetT (PlayerData::*func)(ArgT...), ArgT... args)
  {
    return {data.first.*func(args...), data.second.*func(args...)};
  }*/
  template <class... ArgT>
  void doBoth(void (PlayerData::*func)(ArgT...), ArgT... args) {
    (data.first.*func)(args...);
    (data.second.*func)(args...);
  }

  /*template <class FuncT, class... ArgT>
  void doBoth(const std::function<FuncT> &func, ArgT... args)
  {
    func(&data.first, args...);
    func(&data.second, args...);
  }*/

  void drawFrame(const CurrentOptions& scheme,  const FrameInfo &info, int top, int left);
  void resetFrames();
  int foldFromStart(int prev_idx, int keep);
  void layoutFold(int folded_idx);

  Data();
  void addFrame();
  void reset();
  void draw();
};
