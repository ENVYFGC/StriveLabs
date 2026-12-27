#include "framebar_p.h"
#include "imgui_overlay.h"
#include <algorithm>
#include <cmath>

#include <Windows.h>

/* Debug Stuff */
#if 0
#define DEBUG_PRINT(...) RC::Output::send<LogLevel::Warning>(__VA_ARGS__)
#else
#define DEBUG_PRINT(...)
#endif
#define ENABLE_PRJT_DEBUG false
#define ENABLE_STATE_DEBUG false

namespace {
  /* Combo Triger Settings */
  constexpr int COMBO_ENDED_TIME = 20; // time idle before combo is considered over
  constexpr int COMBO_NUM_TIME = 9;    // minimum time of unchanging states to display state length
  constexpr double COLOR_DECAY = 0.9f;
  constexpr int kNoSetLength = 1000;  // stun timers this big have no set end (airborne, OTG)

  /* Draw-Space Settings */
  constexpr int FADE_DISTANCE = 5;
  constexpr int SEG_WIDTH = 20;
  constexpr int SEG_HEIGHT = 36;
  constexpr int SEG_SPACING = 4;
  constexpr int BAR_SPACING = 8;
  constexpr int BORDER_THICKNESS = 3;
  constexpr double BAR_TEXT_SIZE = 1.4;

  // Center ratios are now read from ModMenu::getLayoutPositions() at draw time.
  // These defaults are only used for the initial DrawContext constructor.
  constexpr double CENTER_X_RATIO_DEFAULT = 0.5;
  constexpr double CENTER_Y_RATIO_DEFAULT = 0.8;

  /* Draw-Space Calculations */
  constexpr int SEG_TOTAL = SEG_SPACING + SEG_WIDTH;
  constexpr int BAR_WIDTH = (FRAME_SEGMENTS * SEG_TOTAL) + SEG_SPACING;
  constexpr int BAR_HEIGHT = 2 * SEG_SPACING + SEG_HEIGHT;
  constexpr int BAR_RIGHT = BAR_WIDTH / 2;
  constexpr int BAR_LEFT = -1 * BAR_RIGHT;
  constexpr int BAR_TWO_TOP = BAR_SPACING / 2;
  constexpr int BAR_TWO_CENTER = BAR_TWO_TOP + (BAR_HEIGHT / 2);
  constexpr int BAR_TWO_BOTTOM = BAR_TWO_TOP + BAR_HEIGHT;
  constexpr int BAR_ONE_BOTTOM = -1 * BAR_TWO_TOP;
  constexpr int BAR_ONE_CENTER = -1 * BAR_TWO_CENTER;
  constexpr int BAR_ONE_TOP = -1 * BAR_TWO_BOTTOM;
  constexpr int SEGS_TWO_TOP = BAR_TWO_TOP + SEG_SPACING;
  constexpr int SEGS_TWO_BOTTOM = BAR_TWO_BOTTOM - SEG_SPACING;
  constexpr int SEGS_ONE_TOP = BAR_ONE_TOP + SEG_SPACING;
  constexpr int SEGS_ONE_BOTTOM = BAR_ONE_BOTTOM - SEG_SPACING;
  constexpr int INFO_ONE_LOC = BAR_ONE_TOP - BAR_HEIGHT;
  constexpr int INFO_TWO_LOC = BAR_TWO_BOTTOM + 2;

  /* Unreal Constants */
  FLinearColor color_invisible{1.f, 1.f, 1.f, 0.f};
  FLinearColor color_white{1.f, 1.f, 1.f, 1.f};
  FLinearColor color_red{1.f, 0.f, 0.f, 1.f};
  FLinearColor color_black{0.f, 0.f, 0.f, 1.f};
}

// ############################################################
// Helpers

std::wstring convertToWide(const std::string_view &str) {
  if (str.empty())
    return std::wstring();
  int size_needed = MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), NULL, 0);
  std::wstring wstrTo(size_needed, 0);
  MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), &wstrTo[0], size_needed);
  return wstrTo;
}

std::wstring makeStatsText(const MoveStats &stats, int advantage, bool hits) {
  // (kNoSetLength: stun timers at or above this have no set end, see PlayerState)
  std::wstringstream builder;
  builder << L"Startup: " << stats.startup << ", Active: ";
  if (stats.actives.empty()) {
    // Defensive: should never happen (MoveStats default-inits with 1 element)
    // but if it ever does, don't underflow size()-1 and don't call back() on empty.
    builder << L"-, Recovery: -, Advantage: " << advantage;
    return builder.str();
  }
  for (size_t idx = 0; idx + 1 < stats.actives.size(); ++idx) {
    auto &focus = stats.actives[idx];
    builder << focus.first << L"(" << focus.second << ")";
  }
  auto &last = stats.actives.back();
  builder << last.first << ", Recovery: " << last.second << L", Advantage: " << advantage;
  // Stun starts when the move connects, recovery when its active frames end: hitting
  // on a later active frame moves the stun later and the advantage up by the same.
  if (hits && stats.hit_on > 0 && stats.actives.size() == 1 && last.first > 0) {
    builder << L", Hit on active " << stats.hit_on << L"/" << last.first;
    // Only when the stun has a set length; after an OTG or a launch it has none.
    if (stats.hit_on < last.first && stats.hit_timed) {
      const int best = advantage + (last.first - stats.hit_on);
      builder << L" (advantage " << (best > 0 ? L"+" : L"") << best << L" on " << last.first << L")";
    }
  }
  return builder.str();
}

std::string safeRead(const char* target){
  const size_t len = strnlen_s(target,30);
  return std::string(target,len);
}


bool hasCancelOptions(const asw_player& player) {
  const auto& datas = player.move_datas;

  for(size_t idx = 0; idx < datas.move_count; ++idx){
    const auto& move = datas.moves[idx];
    if((move.active_flag & SAF_FLEX_CHAIN && player.can_whiff_cancel()) || (move.active_flag & SAF_CHAIN && player.can_gatling_cancel())){
      auto name = convertToWide(safeRead(datas.moves[idx].get_name()));
//      RC::Output::send<LogLevel::Warning>(STR("    whiff: Idx: {}, Name: {}\n"), idx, name);
      return true;
    }
  }
  return false;
}

// ############################################################
// ProjectileTracker

void ProjectileTracker::markOld(asw_player &player) {
  // assumes a move will never spawn a projectile frame 1
  for (auto &iter : ownership) {
    if (iter.second.root_parent == &player && iter.second.old != 0) {
      iter.second.old = 2;
    }
  }
}

void ProjectileTracker::processFrame() {
  // assumes if an entity at &p was destroyed and a new entity is created at &p, any new entities that point to &p as their parent refer to the new one
  const auto engine = asw_engine::get();
  if (!engine)
    return;

  asw_player *player_one = engine->players[0].entity;
  asw_player *player_two = engine->players[1].entity;
  if (!player_one || !player_two)
    return;

  // mark all old pointers as dead until seen in the current frame
  for (auto &iter : ownership) {
    iter.second.alive = false;
    if (iter.second.old == 0)
      iter.second.old = 1;
  }

  // check for in-frame reassignment
  for (int idx = 0; idx < engine->entity_count; ++idx) {
    auto *focus = engine->entities[idx], *parent = focus->parent_obj;
    if (auto iter = ownership.find(focus); iter != ownership.end()) {
      if (iter->second.direct_parent != parent) {
        RC::Output::send<LogLevel::Warning>(STR("PSFP re-assign: {}, Old Parent: {}, New Parent: {}\n"), (void *)focus, (void *)iter->second.direct_parent, (void *)parent);
        ownership.erase(focus);
      } else {
        iter->second.alive = true;
      }
    }
  }

  // create new infos and link parents
  for (int idx = 0; idx < engine->entity_count; ++idx) {
    auto *focus = engine->entities[idx], *parent = focus->parent_obj;
    if (focus == player_one || focus == player_two)
      continue;
    bool old = false;
    if (ownership.find(focus) == ownership.end()) {
      if (auto parent_iter = ownership.find(parent); parent_iter != ownership.end()) {
        old = parent_iter->second.old;
        ownership.emplace(focus, ProjectileInfo(focus, *parent_iter));
      } else {
        ownership.emplace(focus, ProjectileInfo(focus));
      }
    }
    for (auto &iter : ownership) {
      if (iter.second.root_parent == focus) {
        iter.second.root_parent = parent;
        iter.second.old = old;
      }
    }
  }

  // remove any dead elements
  for (auto first = ownership.begin(), last = ownership.end(); first != last;) {
    if (!first->second.alive)
      first = ownership.erase(first);
    else
      ++first;
  }
}
void ProjectileTracker::debugDump() {
  constexpr const wchar_t *age_vals[] = {L"NEW", L"EXIST", L"OLD"};

  const auto engine = asw_engine::get();
  if (!engine)
    return;

  asw_player *player_one = engine->players[0].entity;
  asw_player *player_two = engine->players[1].entity;

  auto format = STR("Prjt script:{}, sprite:{}, ptr:{}, par:{}, pt:{}, old:{}, dmg:{}, hit:{}, act:{}\n");
  for (auto &iter : ownership) {
    auto *focus = iter.first, *top_parent = iter.second.root_parent;
    auto bb_script = convertToWide(focus->get_BB_state());
    auto sprite = convertToWide(focus->get_sprite_name());
    void *direct_parent = (void *)iter.second.direct_parent;
    const wchar_t *parent_type = (top_parent == player_one) ? L"ONE" : ((top_parent == player_two) ? L"TWO" : L"FREE");
    const wchar_t *age = age_vals[iter.second.old];
    int dmg = focus->atk_param_hit.damage;
    int hitbox_count = focus->hitbox_count;
    const wchar_t *active = focus->is_active() ? L"Y" : L"N";

    RC::Output::send<LogLevel::Warning>(format, bb_script, sprite, (void *)focus, direct_parent, parent_type, age, dmg, hitbox_count, active);
  }
}

ProjectileTracker ptracker;

/* Known Issues:
  Several Asuka spells will mark inactive and set sprite to null on frame-0 hit:
    "Howling Metron" / "AttackMagic_01"
    "Howling Metron MS Processing" / "AttackMagic_03"
    "Bit Shift Metron" / "AttackMagic_10"
    "RMS Boost Metron" / "AttackMagic_11"
*/
bool shouldBeActive(std::pair<asw_entity *const, ProjectileTracker::ProjectileInfo> &info_pair) {
  const auto bbscript = std::string_view(info_pair.first->get_BB_state());

  // see above, these 4 break the assumptions that cover every other projectile, and I'm fucking tired
  if (bbscript.size() == 14 && bbscript.substr(0, 12) == "AttackMagic_") {
    auto AM_num = bbscript.substr(12, 2);
    if (AM_num == "01" || AM_num == "03" || AM_num == "10" || AM_num == "11")
      return true;
  }
  /* null check for two reasons:
      strive leaves active but nulled sprites around FOREVER (metron 808 lasts 50 frames)
      we don't want to apply the frame-0 hack to null sprites that haven't come out yet
  */
  const auto sprite = std::string_view(info_pair.first->get_sprite_name());
  if (sprite == "null")
    return false;
  if (info_pair.first->is_active() && info_pair.first->hitbox_count > 0)
    return true;

  /* another hack... some projectiles spawn deactived and activate later on
    Baikan's Tatami Mat
    either of Ram's Bajoneto
  */
  // tatami mat is spawned WAY before its active, don't apply frame-0 hack to it
  if (bbscript == "TatamiLandObj" || bbscript == "404wepL_summon_short" || bbscript == "404wepR_summon_short")
    return false;

  // to compensate for projectiles that "should" be active but are self deactivating frame-0
  // we artificially extend their lifetime just long enough for our purposes.
  int damage = info_pair.first->atk_param_hit.damage;
  if (damage > 0 && info_pair.second.hit_delay) {
    --info_pair.second.hit_delay;
    return true;
  }
  return false;
}

// ############################################################
// MoveStats

void MoveStats::update(const PlayerState &current) {
  if (current.type == PST_Busy) {
    startup = current.state_time + 1;
  } else if (current.type == PST_Attacking && current.guard) {
    if (actives.back().first == 0) guard_frames = current.state_time;
    else {
      if (current.state_time == 1) gap_base = actives.back().second;
      actives.back().second = gap_base + current.state_time;
      gap_guard = true;
    }
  } else if (current.type == PST_Attacking || current.type == PST_ProjectileAttacking) {
    if (guard_frames > 0 && actives.size() == 1 && actives.back().first == 0) {
      startup = (startup > 0 ? startup : 1) + guard_frames;
      guard_frames = 0;
    }
    gap_guard = false;
    // this is a new attack
    if (actives.back().second > 0)
      actives.push_back({0, 0});
    actives.back().first = current.state_time;
  } else if (current.type == PST_Recovering) {
    if (guard_frames > 0 && actives.size() == 1 && actives.back().first == 0) {
      actives.back().first = guard_frames;
      guard_frames = 0;
    }
    if (current.state_time == 1) gap_base = gap_guard ? actives.back().second : 0;
    actives.back().second = gap_base + current.state_time;
  }
}

void PlayerData::resetFrames() {
  pre_idle = PST_None;
  current_state.state_time = 1;
  previous_state.state_time = 1;
  working_stats = MoveStats();
  displayed_stats = MoveStats();
  for (int idx = 0; idx < FRAME_SEGMENTS; ++idx)
    segments[idx] = FrameInfo();
}

// ############################################################
// PlayerData

void PlayerData::shift(const PlayerState &next) {
  if (next.type == PST_Idle && current_state.type != PST_Idle) pre_idle = current_state.type;
  previous_state = current_state;
  current_state = next;
}
void PlayerData::updateMove() {
  if (current_state.time > 1) {
    working_stats.update(current_state);
    if (working_stats.actives.front().first > 0) {
      displayed_stats = working_stats;
    }
  } else {
    working_stats = MoveStats();
  }
}

namespace {
  // The last frames of a stretch kept as cells, for a stretch in these states: none
  // when they're only wanted on recovery and neither side is recovering.
  int keepFor(PlayerStateType a, PlayerStateType b) {
    if (ModMenu::instance().unfoldOnlyRecovery() && a != PST_Recovering && b != PST_Recovering) return 0;
    return ModMenu::instance().unfoldFrames();
  }
  // Stretches longer than this fold: one cell, plus the last frames kept as cells, so
  // a stretch only folds once it's longer than those kept frames.
  int foldAfter(int keep) { return (std::max)(ModMenu::instance().foldAfter(), keep + 1); }
  // Stretches longer than this get their length written at their end.
  int numberAfter() { return (std::min)(COMBO_NUM_TIME, ModMenu::instance().foldAfter()); }
}

void PlayerData::updateSegment(int prev_idx, int curr_idx) {
  // previous section has ended
  auto &previous = segments[prev_idx];
  auto &active = segments[curr_idx];
  previous.trunc = 0;

  active.state = current_state.type;
  active.frames = 1;
  active.mods = MT_None;
  if(current_state.can_cancel){
    active.mods |= MT_Cancellable;
  }
  if (current_state.guard) active.mods |= MT_Guard;

  if (current_state.state_time == 1) {
    DEBUG_PRINT(STR("New Section for One\n"));

    // don't delim starts of cancel frames
    previous.mods |= MT_SegmentEnd;
    active.decay = 1.0;
    active.keep = static_cast<uint8_t>(keepFor(current_state.type, current_state.type));

    // ... and was long enough that we want trucated
    if (previous_state.state_time > numberAfter() || previous_state.type == PST_Lying) {
      DEBUG_PRINT(STR("Last section requires truncating\n"));
      previous.trunc = previous_state.state_time;
    }

    // Stun again after some neutral frames that followed stun: a gap the side in stun
    // could have acted in.
    if (current_state.isStunned() && previous_state.type == PST_Idle &&
        (pre_idle == PST_BlockStunned || isHitLike(pre_idle))) {
      previous.gap = previous_state.state_time;
    }

    // A move that started right as stun or recovery ended, with no neutral frame
    // between. Bursts and Roman Cancels never count: they cut stun or recovery short,
    // so their timing says nothing. Nor do gatlings and other cancels out of recovery,
    // seen as recovery frames still left when the new move began.
    const auto was = previous_state.type;
    const bool recovery_ran_out = was != PST_Recovering || previous_state.rec_left <= 0;
    if ((current_state.type == PST_Busy || current_state.type == PST_Attacking) && current_state.time <= 1 && !current_state.cut_short &&
        recovery_ran_out && (was == PST_BlockStunned || isHitLike(was) || was == PST_Recovering)) {
      active.mods |= MT_Perfect;
    }
  } else {
    DEBUG_PRINT(STR("Same Section for One\n"));
    if(previous_state.can_cancel != current_state.can_cancel && previous_state.trunc_time > numberAfter()){
      previous.trunc = previous_state.state_time;
    }
    // we are drawing this section, fade its color slightly
    // active_segment.color_one = state_colors[type_one] * COLOR_DECAY;
    active.decay = previous.decay * COLOR_DECAY;
    active.keep = previous.keep;
  }

  if(current_state.anyProjectiles()){
    active.mods |= MT_Projectile;
  }

  if (previous_state.show_crossup && !(previous_state.side_state == 0 || current_state.side_state == 0) && ((previous_state.side_state < 0) != (current_state.side_state < 0))) {
    previous.mods |= MT_CrossUp;
  }
}

void PlayerData::initSegment(int curr_idx) {
  auto &active = segments[curr_idx];
  active.state = current_state.type;
  active.frames = 1;
  active.keep = static_cast<uint8_t>(keepFor(current_state.type, current_state.type));
  active.mods = MT_None;
  if(current_state.anyProjectiles()){
    active.mods |= MT_Projectile;
  }
  if(current_state.can_cancel){
    active.mods |= MT_Cancellable;
  }
  if (current_state.guard) active.mods |= MT_Guard;
}
void PlayerData::truncSegment(int prev_idx) {
  auto &prev_segment = segments[prev_idx];
  prev_segment.trunc = current_state.state_time;
}

void PlayerData::fadeSegment(int fade_idx) {
  auto &fade_segment = segments[fade_idx];
  fade_segment.state = PST_None;
  fade_segment.mods = MT_None;
  fade_segment.input_dir = 0;
  fade_segment.input_held = fade_segment.input_pressed = 0;
  fade_segment.gap = 0;
  fade_segment.frames = 0;
}

// ############################################################
// PlayerState

PlayerState::PlayerState(asw_player &player, asw_player &opp, const PlayerState &last, bool combo_active, bool show_cu) {
  time = player.action_time;
  show_crossup = show_cu;

  if (player.pos_x < opp.pos_x) {
    side_state = -2;
  } else if (player.pos_x > opp.pos_x) {
    side_state = 2;
  } else if (last.side_state == -2) {
    side_state = -1;
  } else if (last.side_state == 2) {
    side_state = 1;
  } else {
    side_state = last.side_state;
  }

  // assumes a sprite won't come out on this frame, this is false
  const bool same_script = time > 1;
  if (!same_script) {
    ptracker.markOld(player);
  }

  const bool normal_canact = player.can_act();
  const bool stance_canact = player.is_stance_idle();
  const bool block_stunned = player.is_in_blockstun() || player.is_stagger() || player.is_guard_crush();
  const bool hit_stunned = player.is_in_hitstun();
  const bool knockdown = player.is_knockdown();
  cut_short = player.cur_cmn_action_id == ID_CmnActBurst || player.cur_cmn_action_id == ID_CmnActRomanCancel;
  const bool player_active = player.is_active() && (player.hitbox_count > 0 || player.throw_range >= 0);
  const bool jump_recovery = player.is_jump_recovery();
  const bool is_dash = player.is_fdash();

  bool projectile_active = false;
  for (auto &iter : ptracker.ownership) {
    if (iter.second.root_parent != &player || !shouldBeActive(iter))
      continue;
    any_prjt |= !player_active || (iter.second.old == 2);
    projectile_active |= !(iter.second.old == 2);
  }

  // TODO: account for 0-lifetime projectiles that spawn and immediately self destruct, such as Asuka's 808

  const bool stance_cancel = !normal_canact && !stance_canact && !player_active && !block_stunned && !hit_stunned && !knockdown && player.is_stance_cancel();
  if (normal_canact || stance_canact || stance_cancel || (jump_recovery && !combo_active))
    type = PST_Idle;
  else if (block_stunned)
    type = PST_BlockStunned;
  else if (ModMenu::instance().markKnockdown() && player.is_down_loop())
    type = player.is_strike_invuln() ? PST_Knockdown : PST_Lying;
  else if (hit_stunned || (knockdown && !ModMenu::instance().markKnockdown()))
    type = PST_HitStunned;
  else if (knockdown)
    type = player.is_strike_invuln() ? PST_Knockdown : PST_HitStunned;
  else if (player_active && last.active_stall)
    type = PST_Attacking;
  else if (player.guard_window()) {
    type = PST_Attacking;
    guard = true;
  }
  else if (projectile_active && last.active_stall)
    type = PST_ProjectileAttacking;
  else if (same_script && last.type != PST_Busy)
    type = PST_Recovering;
  else
    type = PST_Busy;

  stun = (std::max)(player.hitstun, player.blockstun);

  // Frames left after this one: stun counts down in the player itself (a huge value
  // means it has no set length, e.g. airborne or OTG); recovery is what's left of the
  // move's script, which counts this frame too.
  // Also tells a cancel out of recovery (frames still left) from a move that came out
  // once recovery had run out, for the frame perfect mark.
  if (type == PST_Recovering) {
    const int s = player.script_frames_left();
    rec_left = s >= 0 ? s - 1 : -1;
  }
  if (ModMenu::instance().countdown()) {
    if (type == PST_HitStunned && hit_stunned) left = player.hitstun;
    else if (type == PST_BlockStunned && player.is_in_blockstun()) left = player.blockstun;
    else if (type == PST_Recovering) left = rec_left;
    if (left >= kNoSetLength) left = -1;
  }

  // Quick hotfix for gio/leo dashes
  if (type == PST_Idle && is_dash && ModMenu::instance().dashEnabled()) {
    type = PST_Dash;
  }

//  can_cancel = (type == PST_Recovering || type == PST_Busy) && hasCancelOptions(player);

//   active stall prevents the first active frame (before the hit is registered) from appearing active
//   this helps match Dustloop and looks more intuitive
  if (player_active || projectile_active) {
    active_stall = true;
  }

//   state_time is used for determining how long was spent in each PST state for a single BB state script
//   type != PST_Busy to prevent interuptible post move animations (that are idle equivalent) or chained stuns from breaking segments
//   make sure not to trunc sideswap stuff
  if ((same_script || (type != PST_Busy && !guard)) && last.type == type && last.guard == guard && (((side_state < 0) == (last.side_state < 0)) || !show_cu)) {
    state_time = (last.state_time < 1000) ? last.state_time + 1 : last.state_time;
    bool cancel_break = ModMenu::instance().cancelEnabled() && last.can_cancel != can_cancel;
    trunc_time = cancel_break ? 1 : last.trunc_time + 1;
  } else {
    state_time = 1;
    trunc_time = 1;
  }

//  if constexpr (ENABLE_STATE_DEBUG) {
//    auto format = STR("script:{}, time:{}, sprite:{}, can:{}, stance:{} bstun:{}, hstun:{}, plact:{}, pjact:{}, any:{}, st:{}, cin:{}, hbc:{}, trw:{}, f:{}, c:{}, atk: {}\n");
//    std::wstring local_script = convertToWide(player.get_BB_state());
//    std::wstring local_sprite = convertToWide(player.get_sprite_name());
//    auto nca = normal_canact ? L"Y" : L"N";
//    auto sca = stance_canact ? L"Y" : L"N";
//    auto bs = block_stunned ? L"Y" : L"N";
//    auto hs = hit_stunned ? L"Y" : L"N";
//    auto pla = player_active ? L"Y" : L"N";
//    auto pja = projectile_active ? L"Y" : L"N";
//    auto aja = any_prjt ? L"Y" : L"N";
//    auto cin = player.cinematic_counter ? L"Y" : L"N";
//    auto flex = player.can_whiff_cancel() ? L"Y" : L"N";
//    auto cancel = player.can_gatling_cancel()  ? L"Y" : L"N";
//    RC::Output::send<LogLevel::Warning>(format, local_script, time, local_sprite, nca, sca, bs, hs, pla, pja, aja, state_time, cin, player.hitbox_count, player.throw_range, flex, cancel, player.attack_flag);
//  }
}

// ############################################################
// FrameBar::Data

FrameBar::Data::Data()
: tool(CENTER_X_RATIO_DEFAULT, CENTER_Y_RATIO_DEFAULT) {
  resetFrames();
}

void FrameBar::Data::drawFrame(const CurrentOptions& scheme, const FrameInfo &info, int top, int left) {
  if (info.state != PST_None) {
    if (info.mods & MT_Projectile) {
      tool.drawRect(left - BORDER_THICKNESS, top - BORDER_THICKNESS, SEG_WIDTH + 2 * BORDER_THICKNESS, SEG_HEIGHT + 2 * BORDER_THICKNESS, scheme.palette.background_color);
    }
    
    auto color = scheme.palette.state_colors[info.state == PST_Lying ? PST_HitStunned : info.state];
    if(scheme.show_fade) color = color * info.decay;
    tool.drawRect(left, top, SEG_WIDTH, SEG_HEIGHT, color);
    if (info.state == PST_Lying) {
      auto under = scheme.palette.state_colors[PST_Lying];
      if(scheme.show_fade) under = under * info.decay;
      tool.drawRect(left, top + SEG_HEIGHT - SEG_HEIGHT / 5, SEG_WIDTH, SEG_HEIGHT / 5, under);
    }

    if(scheme.show_delim && info.mods & MT_SegmentEnd) {
      tool.drawRect(left + SEG_WIDTH, top - BORDER_THICKNESS, BORDER_THICKNESS, SEG_HEIGHT + 2 * BORDER_THICKNESS, color_white);
    }

    if(scheme.show_cancels && info.mods & MT_Cancellable) {
      constexpr int CANCEL_HEIGHT = SEG_HEIGHT / 3;
      tool.drawRect(left, top + SEG_HEIGHT - CANCEL_HEIGHT, SEG_WIDTH, CANCEL_HEIGHT, color_white);
    }

    if (scheme.show_crossups && info.mods & MT_CrossUp) {
        tool.drawRect(left + SEG_WIDTH - BORDER_THICKNESS, top - BORDER_THICKNESS, 2 * BORDER_THICKNESS, SEG_HEIGHT + 2 * BORDER_THICKNESS, color_red);
    }

    if (info.trunc > 0) {
      auto text = std::to_wstring(info.trunc);
      int text_left = left - (text.size() - 1) * 17 + 2;
      tool.drawOutlinedText(text_left, top, Unreal::FString(text.c_str()), BAR_TEXT_SIZE);
    }
  }
}

void FrameBar::Data::resetFrames() {
  current_segment_idx = 0;
  next_column = 0;
  fold_tail_n = 0;
  folding = false;
  doBoth(&PlayerData::resetFrames);
  advantage = 0;
}

void FrameBar::Data::addFrame() {
  const auto engine = asw_engine::get();
  if (!engine)
    return;

  // Native replay pause can keep calling UpdateBattle without advancing the
  // simulation. Only process each game frame once, including projectile state.
  const int game_frame = engine->GameFrame;
  if (game_frame == last_game_frame)
    return;
  last_game_frame = game_frame;

  auto &p_one = *engine->players[0].entity;
  auto &p_two = *engine->players[1].entity;

  // Input bar: each player's input this frame (inputs[0] is P1, inputs[3] P2),
  // the direction as numpad relative to facing, and new presses.
  constexpr uint16_t SYSTEM_KEYS = 0x1000 | 0x2000 | 0x4000;  // training menu keys
  uint8_t in_dir[2];
  uint16_t in_held[2];
  {
    const asw_entity* ents[2] = {&p_one, &p_two};
    for (int p = 0; p < 2; p++) {
      const asw_inputs& in = engine->inputs[p * 3];
      const uint16_t cur = in.m_CurRecFlg & ~SYSTEM_KEYS;
      const bool left = ents[p]->facing == direction::left;
      int d = 5;
      if (cur & 0x1) d += 3;
      if (cur & 0x2) d -= 3;
      if (cur & (left ? 0x4 : 0x8)) d += 1;
      if (cur & (left ? 0x8 : 0x4)) d -= 1;
      in_dir[p] = static_cast<uint8_t>(d);
      in_held[p] = cur & ~0xF;
      pending_press[p] |= cur & ~in.m_PreRecFlg & ~0xF;
    }
  }
  auto store_inputs = [&](int idx, bool merge) {
    PlayerData* pd[2] = {&data.first, &data.second};
    for (int p = 0; p < 2; p++) {
      auto& seg = pd[p]->segments[idx];
      seg.input_dir = in_dir[p];
      seg.input_held = in_held[p];
      seg.input_pressed = merge ? static_cast<uint16_t>(seg.input_pressed | pending_press[p]) : pending_press[p];
      pending_press[p] = 0;
    }
  };

  // update projectiles, even during hitstun
  ptracker.processFrame();
  if constexpr (ENABLE_PRJT_DEBUG) {
    RC::Output::send<LogLevel::Warning>(STR("PTracker Pre:\n"));
    ptracker.debugDump();
  }

  // crate updated states
  auto scheme = ModMenu::instance().getScheme();
  std::pair<PlayerState, PlayerState> next = {
      PlayerState(p_one, p_two, data.first.current_state, combo_active, scheme.show_crossups),
      PlayerState(p_two, p_one, data.second.current_state, combo_active, scheme.show_crossups)};

  if (p_one.cinematic_counter || p_two.cinematic_counter) {
    if constexpr (ENABLE_STATE_DEBUG) {
      RC::Output::send<LogLevel::Warning>(STR("CINEMATIC SKIP {} {} {} {}\n"), p_one.hitstop, p_one.atk_param_hit.hitstop, p_two.hitstop, p_two.hitstop);
    }
    return;
  }
  // covers COUNTER HIT, this might cover all cases
  else if ((next.first.time == data.first.current_state.time && next.first.time > 1 && (isHitLike(next.second.type) || next.second.type == PST_BlockStunned)) || (next.second.time == data.second.current_state.time && next.second.time > 1 && (isHitLike(next.first.type) || next.first.type == PST_BlockStunned))) {
    if constexpr (ENABLE_STATE_DEBUG) {
      RC::Output::send<LogLevel::Warning>(STR("STUN SKIP {} {} {} {}\n"), p_one.hitstop, p_one.atk_param_hit.hitstop, p_two.hitstop, p_two.hitstop);
    }
    return;
  } else if constexpr (ENABLE_STATE_DEBUG) {
    RC::Output::send<LogLevel::Warning>(STR("KEEP {} {} {} {}\n"), p_one.hitstop, p_one.atk_param_hit.hitstop, p_two.hitstop, p_two.hitstop);
  }

  // shift states
  data.first.shift(next.first);
  data.second.shift(next.second);

  if constexpr (ENABLE_PRJT_DEBUG) {
    RC::Output::send<LogLevel::Warning>(STR("PTracker Post:\n"));
    ptracker.debugDump();
  }

  // end combo if we've been idle for a long time
  if (data.first.current_state.type == PST_Idle && data.second.current_state.type == PST_Idle) {
    if (!combo_active) {
      pending_press[0] = pending_press[1] = 0;  // nothing recorded while idle
      return;
    }
    if (data.first.current_state.state_time > COMBO_ENDED_TIME && data.second.current_state.state_time > COMBO_ENDED_TIME) {
      DEBUG_PRINT(STR("Combo ended\n"));
      combo_active = false;
      pending_press[0] = pending_press[1] = 0;
      return;
    }
  }
  // reset if this is a new combo
  else if (!combo_active) {
    DEBUG_PRINT(STR("Combo reset\n"));
    resetFrames();
  }

  DEBUG_PRINT(STR("Frame {}\n"), current_segment_idx);

  // update move info
  doBoth(&PlayerData::updateMove);

  // update advantage
  if (!tracking_advantage) {
    if (data.first.current_state.isStunned() || data.second.current_state.isStunned()) {
      advantage = 0;
      tracking_advantage = true;
    }
  } else {
    if (data.first.current_state.type == PST_Idle) {
      if (data.second.current_state.type == PST_Idle) {
        tracking_advantage = false;
      } else {
        ++advantage;
      }
    } else {
      if (data.second.current_state.type == PST_Idle) {
        --advantage;
      } else {
        advantage = 0;
      }
    }
  }

  // update frame display
  if (combo_active) { // only trigger truncation logic if mid-combo
    DEBUG_PRINT(STR("Is Active\n"));
    int prev_idx = (current_segment_idx + FRAME_SEGMENTS - 1) % FRAME_SEGMENTS;

    // we are truncating, update truncated. Active frames never fold: where a move
    // connects and how long it stays out is what the bar is read for.
    const int keep_now = (std::min)(keepFor(data.first.current_state.type, data.second.current_state.type), MAX_UNFOLD);
    const int fold_after = foldAfter(keep_now);
    if (data.first.current_state.trunc_time > fold_after && data.second.current_state.trunc_time > fold_after &&
        data.first.current_state.type != PST_Attacking && data.second.current_state.type != PST_Attacking) {
      if (!folding) {
        folding = true;
        fold_keep = keep_now;
        prev_idx = foldFromStart(prev_idx, fold_keep);
        data.first.segments[prev_idx].keep = data.second.segments[prev_idx].keep = static_cast<uint8_t>(fold_keep);
      }
      doBoth(&PlayerData::truncSegment, prev_idx);
      const int keep = fold_keep;
      if (keep <= 0) {
        store_inputs(prev_idx, true);
        data.first.segments[prev_idx].frames++;
        data.second.segments[prev_idx].frames++;
        layoutFold(prev_idx);
        return;
      }
      // The last `keep` frames of the fold keep cells of their own, right after the
      // folded cell, so the end of a long recovery lines up frame by frame with the
      // other side, inputs and all. Older ones go into the folded cell. The count
      // sits on the newest cell.
      PlayerData* pd[2] = {&data.first, &data.second};
      auto tail = [&](int k) { return (current_segment_idx + k) % FRAME_SEGMENTS; };
      while (fold_tail_n >= keep) {
        for (int p = 0; p < 2; p++) {
          auto* s = pd[p]->segments;
          s[prev_idx].input_dir = s[tail(0)].input_dir;
          s[prev_idx].input_held = s[tail(0)].input_held;
          s[prev_idx].input_pressed = static_cast<uint16_t>(s[prev_idx].input_pressed | s[tail(0)].input_pressed);
          s[prev_idx].frames = static_cast<uint16_t>(s[prev_idx].frames + s[tail(0)].frames);
          for (int k = 1; k < fold_tail_n; k++) s[tail(k - 1)] = s[tail(k)];
        }
        fold_tail_n--;
      }
      const int idx = tail(fold_tail_n++);
      for (int p = 0; p < 2; p++) {
        auto* s = pd[p]->segments;
        for (int k = 0; k + 1 < fold_tail_n; k++) s[tail(k)].trunc = 0;
        s[idx].state = s[prev_idx].state;
        s[idx].mods = static_cast<ModifierType>(s[prev_idx].mods & ~(MT_SegmentEnd | MT_Perfect | MT_Projectile | MT_Connect));
        if (pd[p]->current_state.anyProjectiles()) s[idx].mods |= MT_Projectile;
        s[idx].decay = s[prev_idx].decay;
        s[idx].keep = s[prev_idx].keep;
        s[idx].frames = 1;
        s[idx].trunc = s[prev_idx].trunc;
        s[prev_idx].trunc = 0;
      }
      store_inputs(idx, false);
      layoutFold(prev_idx);
      doBoth(&PlayerData::fadeSegment, tail(fold_tail_n - 1 + FADE_DISTANCE));
      return;
    }

    // A fold just ended: move past its last cells.
    folding = false;
    if (fold_tail_n > 0) {
      current_segment_idx = (current_segment_idx + fold_tail_n) % FRAME_SEGMENTS;
      fold_tail_n = 0;
      prev_idx = (current_segment_idx + FRAME_SEGMENTS - 1) % FRAME_SEGMENTS;
    }

    doBoth(&PlayerData::updateSegment, prev_idx, current_segment_idx);

    // The other side's stun just began, or its stun timer jumped up (a hit on someone
    // already in hitstun or knockdown, like a meaty on wakeup): the move connected on
    // the frame before, since the stun only shows once the hit has been dealt with
    // (after hitstop). That frame may have been the last active one, with recovery
    // already started now.
    PlayerData* pd[2] = {&data.first, &data.second};
    for (int p = 0; p < 2; p++) {
      PlayerData& me = *pd[p];
      const PlayerState& opp = pd[1 - p]->current_state;
      const PlayerState& opp_was = pd[1 - p]->previous_state;
      const bool stun_began = opp.state_time == 1 && !(isHitLike(opp.type) && isHitLike(opp_was.type));
      const bool new_stun = opp.isStunned() && (stun_began || opp.stun > opp_was.stun);
      if (me.previous_state.type == PST_Attacking && new_stun) {
        me.segments[prev_idx].mods |= MT_Connect;
        if (me.working_stats.hit_on == 0 && me.working_stats.actives.size() == 1) {
          me.working_stats.hit_on = me.previous_state.state_time;
          me.working_stats.hit_timed = opp.stun > 0 && opp.stun < kNoSetLength;
          me.displayed_stats.hit_on = me.working_stats.hit_on;
          me.displayed_stats.hit_timed = me.working_stats.hit_timed;
        }
      }
    }
  } else {
    DEBUG_PRINT(STR("Was not Active\n"));

    doBoth(&PlayerData::initSegment, current_segment_idx);
  }
  data.first.segments[current_segment_idx].column = data.second.segments[current_segment_idx].column = next_column++;
  store_inputs(current_segment_idx, false);

  // fade effect, clear segments near tail
  int fade_idx = (current_segment_idx + FADE_DISTANCE) % FRAME_SEGMENTS;
  doBoth(&PlayerData::fadeSegment, fade_idx);

  // advance to next segment
  if (++current_segment_idx >= FRAME_SEGMENTS) {
    DEBUG_PRINT(STR("Cycling segment index\n"));
    current_segment_idx = 0;
  }

  combo_active = true;
}
// A fold is starting: the stretch's cells drawn so far go into the folded cell, except
// the ones the kept last frames need, so the stretch folds from its start rather than
// after its first cells. Only cells where both rows are in this same stretch count, so
// the two rows stay lined up. Returns the folded cell; the bar goes on right after it.
int FrameBar::Data::foldFromStart(int prev_idx, int keep) {
  auto at = [](int i) { return ((i % FRAME_SEGMENTS) + FRAME_SEGMENTS) % FRAME_SEGMENTS; };
  PlayerData* pd[2] = {&data.first, &data.second};
  // Cell `a` (older) is in the same stretch as the newest one, on both rows.
  auto same = [&](int a) {
    for (auto* p : pd) {
      const FrameInfo &x = p->segments[a], &y = p->segments[prev_idx];
      if (x.state == PST_None || x.state != y.state || (x.mods & MT_SegmentEnd) || ((x.mods ^ y.mods) & (MT_Cancellable | MT_Guard))) return false;
    }
    return true;
  };
  int n = 1;  // the stretch's cells so far, the newest at prev_idx
  while (n < FRAME_SEGMENTS - FADE_DISTANCE - MAX_UNFOLD && same(at(prev_idx - n))) n++;
  const int tail = keep > 0 ? keep - 1 : 0;  // cells after the folded one; this frame makes the last
  const int merged = n - 1 - tail;           // cells going into the folded one
  if (merged < 1) return prev_idx;
  const int start = at(prev_idx - n + 1);
  for (auto* p : pd) {
    FrameInfo* s = p->segments;
    for (int k = 1; k <= merged; k++) {  // the folded cell ends with the inputs of its last frame
      const FrameInfo& c = s[at(start + k)];
      s[start].input_dir = c.input_dir;
      s[start].input_held = c.input_held;
      s[start].input_pressed = static_cast<uint16_t>(s[start].input_pressed | c.input_pressed);
    }
    for (int k = 1; k <= merged; k++) s[start].frames = static_cast<uint16_t>(s[start].frames + s[at(start + k)].frames);
    for (int k = 1; k <= tail; k++) s[at(start + k)] = s[at(start + merged + k)];
    for (int k = tail + 1; k < n; k++) {
      p->fadeSegment(at(start + k));
      s[at(start + k)].trunc = 0;
    }
  }
  current_segment_idx = at(start + 1);
  fold_tail_n = tail;
  return start;
}

void FrameBar::Data::layoutFold(int folded_idx) {
  int64_t column = data.first.segments[folded_idx].column;
  // A double-width cell starts at the left edge if only one column remains.
  if (column % FRAME_SEGMENTS == FRAME_SEGMENTS - 1) ++column;
  data.first.segments[folded_idx].column = data.second.segments[folded_idx].column = column;
  for (int k = 0; k < fold_tail_n; ++k) {
    const int idx = (current_segment_idx + k) % FRAME_SEGMENTS;
    data.first.segments[idx].column = data.second.segments[idx].column = column + 2 + k;
  }
  next_column = column + 2 + fold_tail_n;
}

void FrameBar::Data::reset() {
  last_game_frame = -1;
  pending_press[0] = pending_press[1] = 0;
  combo_active = false;
  data.first.current_state = PlayerState();
  data.second.current_state = PlayerState();
  ptracker.reset();
  resetFrames();
}

namespace {
  struct BarStatsLine {
    MoveStats previous;
    int advantage = 0;
    bool hits = false;

    void update(std::wstring& text, const MoveStats& stats, int adv, bool mark) {
      // Keep this key in step with makeStatsText, including the contents of
      // every active interval. A hit can be recorded after the move was shown.
      if (!text.empty() && advantage == adv && hits == mark &&
          previous.startup == stats.startup && previous.hit_on == stats.hit_on &&
          previous.hit_timed == stats.hit_timed && previous.actives == stats.actives) return;
      text = makeStatsText(stats, adv, mark);
      previous = stats;
      advantage = adv;
      hits = mark;
    }
  };

  struct BarColor {
    FLinearColor previous{};
    unsigned packed = 0;

    unsigned get(FLinearColor c) {
      // Compare the actual post-fade channels so palette changes, alpha and
      // individual decay values all invalidate the packed sRGB color.
      if (previous.R == c.R && previous.G == c.G && previous.B == c.B && previous.A == c.A) return packed;
      auto ch = [](float v) {
        v = std::clamp(v, 0.0f, 1.0f);
        const float s = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
        return static_cast<unsigned>(std::lround(s * 255.0f));
      };
      const unsigned a = static_cast<unsigned>(std::lround(std::clamp(c.A, 0.0f, 1.0f) * 255.0f));
      previous = c;
      packed = ch(c.R) | (ch(c.G) << 8) | (ch(c.B) << 16) | (a << 24);
      return packed;
    }
  };
}

void FrameBar::Data::draw() {
  // Apply user-configured anchor position before updating screen coordinates.
  // framebar_center_x/y_ratio are screen-space ratios in [0.0, 1.0].
  const auto layout = ModMenu::instance().getLayoutPositions();
  tool.setRatios(layout.framebar_center_x_ratio, layout.framebar_center_y_ratio);
  tool.update();

  auto& menu = ModMenu::instance();
  auto options = menu.getScheme();
  const bool hits = menu.markHits();
  // Only the game thread builds this view. setFrameBar publishes its copy.
  static imgui_overlay::FrameBarView view;
  static BarStatsLine lines[2];
  lines[0].update(view.info[0], data.first.displayed_stats, advantage, hits);
  lines[1].update(view.info[1], data.second.displayed_stats, -advantage, hits);

  // With ImGui running, the frame bar is its own window: hand over the cells.
  if (imgui_overlay::running()) {
    static BarColor background, colors[2][FRAME_SEGMENTS], underlines[2][FRAME_SEGMENTS];
    view.bg = background.get(options.palette.background_color);
    view.delim = options.show_delim;
    view.cancels = options.show_cancels;
    view.crossups = options.show_crossups;
    const int bars = menu.barRows(), in_rows = menu.inputBarRows();
    for (int r = 0; r < 2; r++) {
      view.show[r] = (bars >> r) & 1;
      view.show_inputs[r] = view.show[r] && ((in_rows >> r) & 1);
    }
    view.inputs = view.show_inputs[0] || view.show_inputs[1];
    view.blocks = menu.barBlocks();
    view.compact = menu.compactBar();
    view.perfect = menu.markPerfect();
    view.hits = hits;
    view.gaps = menu.markGaps();
    // Countdown for each side while it's in stun or recovery, next to the newest cell.
    const int newest = (current_segment_idx + fold_tail_n - 1 + FRAME_SEGMENTS) % FRAME_SEGMENTS;
    view.newest = static_cast<int>(data.first.segments[newest].column % FRAME_SEGMENTS);
    view.left[0] = combo_active ? data.first.current_state.left : -1;
    view.left[1] = combo_active ? data.second.current_state.left : -1;
    // Both stuck: who gets out first and by how much. Both count down together, so
    // it holds still until one of them is free.
    view.both = view.left[0] >= 0 && view.left[1] >= 0;
    view.adv[0] = view.both ? view.left[1] - view.left[0] : 0;
    view.adv[1] = -view.adv[0];
    const PlayerData* rows[2] = {&data.first, &data.second};
    const int64_t oldest_column = (std::max)(int64_t{0}, next_column - FRAME_SEGMENTS + FADE_DISTANCE);
    for (int r = 0; r < 2; r++) {
      for (auto& cell : view.rows[r]) cell = {};
      for (int i = 0; i < FRAME_SEGMENTS && i < 120; i++) {
        const FrameInfo& in = rows[r]->segments[i];
        if (in.state == PST_None || in.column < oldest_column || in.column >= next_column) continue;
        auto& out = view.rows[r][in.column % FRAME_SEGMENTS];
        out.on = true;
        out.frames = in.frames;
        out.columns = in.frames > 1 ? 2 : 1;
        auto color = options.palette.state_colors[in.state == PST_Lying ? PST_HitStunned : in.state];
        if (options.show_fade) color = color * static_cast<float>(in.decay);
        out.color = colors[r][i].get(color);
        out.under = 0;
        if (in.state == PST_Lying) {
          auto under = options.palette.state_colors[PST_Lying];
          if (options.show_fade) under = under * static_cast<float>(in.decay);
          out.under = underlines[r][i].get(under);
        }
        out.mods = static_cast<unsigned char>(in.mods);
        out.free = in.state == PST_Idle || in.state == PST_Dash;
        out.stun = in.state == PST_BlockStunned || isHitLike(in.state);
        out.recovering = in.state == PST_Recovering;
        out.trunc = in.trunc;
        out.keep = in.keep;
        out.gap = in.gap;
        out.dir = in.input_dir;
        out.held = in.input_held;
        out.pressed = in.input_pressed;
      }
    }
    imgui_overlay::setFrameBar(view);
    return;
  }

  const int bars = menu.barRows();
  if (bars & 1) {
    tool.drawOutlinedText(BAR_LEFT, INFO_ONE_LOC, Unreal::FString(view.info[0].c_str()), BAR_TEXT_SIZE);
    tool.drawRect(BAR_LEFT, BAR_ONE_TOP, BAR_WIDTH, BAR_HEIGHT, options.palette.background_color);
  }
  if (bars & 2) {
    tool.drawOutlinedText(BAR_LEFT, INFO_TWO_LOC, Unreal::FString(view.info[1].c_str()), BAR_TEXT_SIZE);
    tool.drawRect(BAR_LEFT, BAR_TWO_TOP, BAR_WIDTH, BAR_HEIGHT, options.palette.background_color);
  }

  for (int idx = 0; idx < FRAME_SEGMENTS; ++idx) {
    int left = BAR_LEFT + (SEG_TOTAL * idx) + SEG_SPACING;
    if (bars & 1) drawFrame(options,  data.first.segments[idx], SEGS_ONE_TOP, left);
    if (bars & 2) drawFrame(options, data.second.segments[idx], SEGS_TWO_TOP, left);
  }
}

FrameBar::~FrameBar() = default;
FrameBar::FrameBar()
: data(new Data()) {}
void FrameBar::addFrame() { d().addFrame(); }
void FrameBar::reset() { d().reset(); }
void FrameBar::draw() { d().draw(); }
