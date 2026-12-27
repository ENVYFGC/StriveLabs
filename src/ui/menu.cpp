#include "menu.h"
#include "theme_names.h"
#include "keybinds.h"
#include "editor_shortcuts.h"
#include "shot_tools.h"
namespace box_editor { void openForAnimation(); }
#include "bind_watcher.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "recordings.h"
#include "replay_manager.h"
#include "timeline.h"
#include "combo_log.h"
#include "imgui_overlay.h"
#include "combo_trials.h"
#include "combo_online.h"
#include "update_check.h"
#include "hud_hide.h"
#include <cctype>
#include <charconv>
#include "minimum_wall_damage.h"
#include <type_traits>
#include <cstring>
#include <mutex>
#include <atomic>

#include <set>
#include <array>
#include <map>
#include <string_view>
#include <vector>
#include <string>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <ctime>
#include <string>
#include "offsets.h"

// Color Stuff
float OneOver255 = 1.0f / 255.0f;

// Standard sRGB-to-linear conversion formula:
// c/12.92 for low values, ((c + 0.055) / 1.055)^2.4 for high values.
// 0.0521327 is precomputed as 0.055 / 1.055.
float sRGBToLinear(int pc) {
  float c = pc * OneOver255;
  return c > 0.04045f ? pow(c * (1.0f / 1.055f) + 0.0521327f, 2.4f) : c * (1.0f / 12.92f);
}

FLinearColor convSRGB(int r, int g, int b, int a) {
  return FLinearColor{sRGBToLinear(r), sRGBToLinear(g), sRGBToLinear(b), a * OneOver255};
}

// Option settings (integer index into a fixed option list)

struct OptionData {
  const wchar_t *title;
  size_t count;
  std::array<const wchar_t *, 8> values;
  const wchar_t* const* extended = nullptr;
  const wchar_t* label(size_t i) const { return extended ? extended[i] : values[i]; }
};

struct SettingsEntry {
  const OptionData display;
  const std::string id_;
  size_t value;
  const size_t default_value = value;
};

// Float settings
// Used for continuous values such as overlay positions. Stored in the same
// config file but written with fixed precision and parsed explicitly as doubles
// to avoid config drift or integer-parse failures.
//
// The id_ string encodes the coordinate system to prevent future misuse:
//   *_ratio  - a screen-space ratio in [0.0, 1.0]
//   *_offset - a draw-space integer offset in local units
//   *_gap    - a draw-space positive distance in local units
struct FloatSetting {
  const std::string id_;
  double value;
  const double default_value;
  const double min_value;
  const double max_value;
  const double step;

  void reset() { value = default_value; }
};

// Write a double to the config file with fixed 6-decimal precision.
// Using a stringstream with fixed+setprecision avoids locale-dependent
// formatting and guarantees round-trip fidelity.
std::string formatConfigFloat(double v) {
  std::ostringstream ss;
  ss << std::fixed << std::setprecision(6) << v;
  return ss.str();
}

namespace Settings {
  SettingsEntry FRAMEBAR = SettingsEntry{
      OptionData{L"Frame Bar:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "framebar", 1};
  SettingsEntry HITBOXES = SettingsEntry{
      OptionData{L"Hitboxes:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "hitboxes", 0};
  SettingsEntry FADE = SettingsEntry{
      OptionData{L"Fade Effect:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "fade", 1};
  SettingsEntry DELIM = SettingsEntry{
      OptionData{L"Delim Segments:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "delim", 0};
  SettingsEntry COLOR_SCHEME = SettingsEntry{
      OptionData{L"Color Scheme:", 4,
                 {L"<    SF6     >", L"<  Classic   >", L"<  Dustloop  >", L"< Colorblind >"}},
      "color_scheme", 1};
  SettingsEntry SHOW_DASH_FRAMES = SettingsEntry{
      OptionData{L"Show Dash:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "show_dash", 0};
  // PAUSE_TYPE: WIP option hidden until feature is ready
  SettingsEntry PAUSE_TYPE = SettingsEntry{
      OptionData{L"Pause Type: ", 1, {L"<   Default   >"}},
      "pause_type", 0};
  SettingsEntry VERSION_SHOWN = SettingsEntry{
      OptionData{L"Show Battle Version:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "battle_version_shown", 1};
  SettingsEntry OLD_HURTBOXES = SettingsEntry{
      OptionData{L"Hurtboxes When Hit Or Blocking:", 2, {L"<   Current   >", L"<  Ver. 4.09  >"}},
      "old_hurtboxes", 0};
  SettingsEntry OLD_RISC_DAMAGE = SettingsEntry{
      OptionData{L"R.I.S.C. Rules:", 3, {L"<   Current   >", L"<  Ver. 4.09  >", L"<  Ver. 4.06  >"}},
      "old_risc_damage", 0};
  SettingsEntry EDITS_KEEP_TODAY = SettingsEntry{
      OptionData{L"Fighters With Edits Keep Today's Script:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "edits_keep_today", 1};
  SettingsEntry HUD_KEEPS_EDITORS = SettingsEntry{
      OptionData{L"Editor Panels While The HUD Is Hidden:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "hide_hud_keeps_editors", 0};
  SettingsEntry DELAY_AMOUNT = SettingsEntry{
      OptionData{L"Delay Frames: ", 4,
                 {L"<     0ms     >", L"<     20ms    >", L"<     30ms    >", L"<     60ms    >"}},
      "delay_amount", 0};
  SettingsEntry INPUT_DELAY = SettingsEntry{
      OptionData{L"Input Delay: ", 8,
                 {L"<  0 frames  >", L"<   1 frame   >", L"<  2 frames  >", L"<  3 frames  >", L"<  4 frames  >", L"<  5 frames  >", L"<  6 frames  >",
                  L"<  7 frames  >"}},
      "input_delay_frames", 0};
  SettingsEntry INPUT_BAR = SettingsEntry{
      OptionData{L"Input Bar:", 4, {L"<  Disabled  >", L"<    Both    >", L"<  P1 only   >", L"<  P2 only   >"}},
      "input_bar", 0};
  SettingsEntry BAR_ROWS = SettingsEntry{
      OptionData{L"Frame Bar Rows:", 3, {L"<    Both    >", L"<  P1 only   >", L"<  P2 only   >"}},
      "framebar_rows", 0};
  SettingsEntry BAR_POSITION = SettingsEntry{
      OptionData{L"Frame Bar Position:", 2, {L"<    Free    >", L"<  Centered  >"}},
      "framebar_position", 0};
  SettingsEntry BAR_FOLD_AFTER = SettingsEntry{
      OptionData{L"Fold Stretches Longer Than:", 6, {L"<  10 frames >", L"<  5 frames  >", L"<  3 frames  >", L"<  2 frames  >", L"<  30 frames >", L"<    Never    >"}},
      "framebar_fold_after", 0};
  // Folded compact mode: everything folds, one number per cell, stretch lengths on
  // brackets beside the bar, and the punish window in green.
  SettingsEntry BAR_COMPACT = SettingsEntry{
      OptionData{L"Folded Compact Mode:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "framebar_compact", 0};
  SettingsEntry BAR_UNFOLD_REC = SettingsEntry{
      OptionData{L"Last Frames Only On Recovery:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "framebar_unfold_recovery", 0};
  SettingsEntry BAR_UNFOLD = SettingsEntry{
      OptionData{L"Last Frames Of Long Stretches:", 4, {L"<    Off     >", L"<     3      >", L"<     5      >", L"<     8      >"}},
      "framebar_unfold", 0};
  SettingsEntry BAR_BLOCKS = SettingsEntry{
      OptionData{L"Long Stretches As:", 2, {L"<   Cells    >", L"< One block  >"}},
      "framebar_blocks", 0};
  SettingsEntry BAR_PERFECT = SettingsEntry{
      OptionData{L"Mark Frame Perfect Moves:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "framebar_perfect", 0};
  SettingsEntry BAR_HITS = SettingsEntry{
      OptionData{L"Show Where Moves Hit:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "framebar_hits", 0};
  SettingsEntry BAR_GAPS = SettingsEntry{
      OptionData{L"Show Gaps Between Stuns:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "framebar_gaps", 0};
  SettingsEntry BAR_COUNTDOWN = SettingsEntry{
      OptionData{L"Count Down Stun And Recovery:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "framebar_countdown", 0};
  SettingsEntry BAR_KNOCKDOWN = SettingsEntry{
      OptionData{L"Knockdown Colors:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "framebar_knockdown", 1};
  // Frame bar's own look while the menu is closed. 0 follows "Hide decorations".
  SettingsEntry BAR_TITLE = SettingsEntry{
      OptionData{L"Frame Bar Title:", 4, {L"<   Default   >", L"<     Shown     >", L"<   Line only   >", L"<    Hidden     >"}},
      "framebar_title", 0};
  SettingsEntry BAR_PANEL = SettingsEntry{
      OptionData{L"Frame Bar Background:", 3, {L"<   Default   >", L"<     Shown     >", L"<    Hidden     >"}},
      "framebar_background", 0};
  // Meters' own look while the menu is closed, like the frame bar's. 0 follows "Hide decorations".
  SettingsEntry METERS_PANEL = SettingsEntry{
      OptionData{L"Meters Background:", 3, {L"<   Default   >", L"<     Shown     >", L"<    Hidden     >"}},
      "meters_background", 0};
  // The same for the meters' title, and the damage panel's and battle version's own look.
  SettingsEntry METERS_TITLE = SettingsEntry{
      OptionData{L"Meters Title:", 4, {L"<   Default   >", L"<     Shown     >", L"<   Line only   >", L"<    Hidden     >"}}, "meters_title", 0};
  SettingsEntry DAMAGE_TITLE = SettingsEntry{
      OptionData{L"Damage Panel Title:", 4, {L"<   Default   >", L"<     Shown     >", L"<   Line only   >", L"<    Hidden     >"}}, "damage_title", 0};
  SettingsEntry DAMAGE_BG = SettingsEntry{
      OptionData{L"Damage Panel Background:", 3, {L"<   Default   >", L"<     Shown     >", L"<    Hidden     >"}}, "damage_background", 0};
  SettingsEntry VERSION_TITLE = SettingsEntry{
      OptionData{L"Battle Version Title:", 4, {L"<   Default   >", L"<     Shown     >", L"<   Line only   >", L"<    Hidden     >"}}, "version_title", 0};
  SettingsEntry VERSION_BG = SettingsEntry{
      OptionData{L"Battle Version Background:", 3, {L"<   Default   >", L"<     Shown     >", L"<    Hidden     >"}}, "version_background", 0};
  SettingsEntry DAMAGE_PANEL = SettingsEntry{
      OptionData{L"Damage Panel:", 4, {L"<  Disabled  >", L"<     P1     >", L"<     P2     >", L"<    Both    >"}},
      "damage_panel", 0};
  SettingsEntry DAMAGE_HIDE_GAME = SettingsEntry{
      OptionData{L"Hide The Game's Damage Panel:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "damage_hide_game", 0};
  SettingsEntry METERS_SPLIT = SettingsEntry{
      OptionData{L"Meters Windows:", 2, {L"<    One     >", L"< P1 and P2  >"}},
      "meters_windows", 0};
  SettingsEntry STATUS_LINE = SettingsEntry{
      OptionData{L"Status Line:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "status_line", 1};
  SettingsEntry CROSSUP_ENABLED = SettingsEntry{
      OptionData{L"Show Crossup: ", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "crossup_enabled", 0};
  SettingsEntry TENSION_ENABLED = SettingsEntry{
      OptionData{L"Meters Overlay:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "tension_enabled", 0};
  SettingsEntry TENSION_GAIN = SettingsEntry{
      OptionData{L"Tension Gain:", 4,
                 {L"<  Disabled  >", L"<     P1     >", L"<     P2     >", L"<    Both    >"}},
      "tension_gain", 3};
  SettingsEntry TENSION_ADVANTAGE = SettingsEntry{
      OptionData{L"Tension Advantage:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "tension_advantage", 0};
  SettingsEntry TENSION_ADV_CHANGE = SettingsEntry{
      OptionData{L"Tension Adv Change:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "tension_adv_change", 0};
  SettingsEntry TENSION_BURST = SettingsEntry{
      OptionData{L"Burst:", 4,
                 {L"<  Disabled  >", L"<     P1     >", L"<     P2     >", L"<    Both    >"}},
      "tension_burst", 0};
  SettingsEntry TENSION_PULSE = SettingsEntry{
      OptionData{L"Tension Pulse:", 4,
                 {L"<  Disabled  >", L"<     P1     >", L"<     P2     >", L"<    Both    >"}},
      "tension_pulse", 0};
  SettingsEntry TENSION_PENALTY = SettingsEntry{
      OptionData{L"Tension Penalty:", 4,
                 {L"<  Disabled  >", L"<     P1     >", L"<     P2     >", L"<    Both    >"}},
      "tension_penalty", 0};
  SettingsEntry WALL_DAMAGE = SettingsEntry{
      OptionData{L"Wall Damage:", 4,
                 {L"<  Disabled  >", L"<     P1     >", L"<     P2     >", L"<    Both    >"}},
      "wall_damage", 0};
  MinimumWallDamageSetting MINIMUM_WALL_DAMAGE[] = {
      // Reuse the initial-value config IDs so saved values carry over.
      {"initial_wall_damage_p1"}, {"initial_wall_damage_p2"},
  };
  SettingsEntry TENSION_SIDE = SettingsEntry{
      OptionData{L"Overlay Side:", 2, {L"<    Left    >", L"<   Right    >"}},
      "tension_side", 0};
  SettingsEntry METERS_DECIMALS = SettingsEntry{
      OptionData{L"Decimal Places:", 4, {L"<     0      >", L"<     1      >", L"<     2      >", L"<     3      >"}},
      "meters_decimals", 2};
  SettingsEntry TENSION_CURRENT = SettingsEntry{
      OptionData{L"Tension Now:", 4,
                 {L"<  Disabled  >", L"<     P1     >", L"<     P2     >", L"<    Both    >"}},
      "tension_current", 0};
  SettingsEntry UI_ACCENT = SettingsEntry{
      OptionData{L"Accent Color:", 7, {L"Red", L"Blue", L"Teal", L"Purple", L"Gold", L"White", L"Custom"}},
      "ui_accent", 0};
  SettingsEntry TIMELINE_ON = SettingsEntry{
      OptionData{L"Timeline Window:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "timeline_on", 0};  // off until you turn it on; remembered across restarts
  SettingsEntry TIMELINE_REPLAY = SettingsEntry{
      OptionData{L"Run On Replay Startup:", 2, {L"<     No     >", L"<    Yes     >"}},
      "timeline_replay_startup", 0};
  // Where the meters sit: anywhere, on top of the frame bar, or right under the damage panel.
  SettingsEntry METERS_SNAP = SettingsEntry{
      OptionData{L"Meters Position:", 3, {L"<    Free    >", L"< On frame bar >", L"< Under damage >"}},
      "meters_snap", 0};
  SettingsEntry DAMAGE_AT_GAME = SettingsEntry{
      OptionData{L"Damage Panel Position:", 2, {L"<    Free    >", L"< Game's spot >"}},
      "damage_position", 0};
  SettingsEntry UI_HIDE_WINDOW_DECORATIONS = SettingsEntry{
      OptionData{L"Hide Decorations When Menu Is Closed:", 2, {L"<  Disabled  >", L"<  Enabled   >"}},
      "ui_hide_window_decorations", 0};
  SettingsEntry TIMELINE_TITLE = {
      OptionData{L"Timeline Title:", 4, {L"Default", L"Shown", L"Line only", L"Hidden"}}, "timeline_title", 0};
  SettingsEntry TIMELINE_PANEL = {
      OptionData{L"Timeline Background:", 3, {L"Default", L"Shown", L"Hidden"}}, "timeline_background", 0};
  SettingsEntry UI_SPACING = {
      OptionData{L"Window spacing", 2, {L"Standard", L"Compact"}}, "ui_window_spacing", 0};
  SettingsEntry UI_THEME = {
      OptionData{L"Theme", std::size(sl_themes::names), {}, sl_themes::names}, "ui_theme", 0};
  // Changing themes never overwrites the original StriveLabs accent.
  SettingsEntry UI_THEME_ACCENT = {
      OptionData{L"Accent color", 8, {L"Theme", L"Red", L"Blue", L"Teal", L"Purple", L"Gold", L"White", L"Custom"}},
      "ui_theme_accent", 0};
  SettingsEntry& activeAccent() { return UI_THEME.value ? UI_THEME_ACCENT : UI_ACCENT; }
  void useCustomAccent() { auto& entry = activeAccent(); entry.value = entry.display.count - 1; }
  std::array settings = {
      &FRAMEBAR, &HITBOXES, &FADE, &DELIM, &COLOR_SCHEME, &BAR_POSITION,
      &SHOW_DASH_FRAMES, &CROSSUP_ENABLED, &PAUSE_TYPE, &DELAY_AMOUNT,
      &TENSION_ENABLED, &TENSION_GAIN, &TENSION_ADVANTAGE,
      &TENSION_ADV_CHANGE, &TENSION_BURST, &TENSION_PULSE, &TENSION_PENALTY, &TENSION_CURRENT, &WALL_DAMAGE, &TENSION_SIDE, &METERS_DECIMALS, &METERS_SNAP, &UI_ACCENT, &TIMELINE_ON, &TIMELINE_REPLAY,
      &UI_HIDE_WINDOW_DECORATIONS, &INPUT_BAR, &STATUS_LINE, &BAR_TITLE, &BAR_PANEL, &BAR_ROWS, &BAR_FOLD_AFTER, &BAR_UNFOLD, &BAR_COMPACT, &BAR_UNFOLD_REC, &VERSION_SHOWN, &METERS_TITLE, &DAMAGE_TITLE, &DAMAGE_BG, &VERSION_TITLE, &VERSION_BG, &BAR_BLOCKS, &BAR_PERFECT, &BAR_HITS, &BAR_GAPS, &BAR_COUNTDOWN, &METERS_PANEL, &METERS_SPLIT, &DAMAGE_PANEL, &DAMAGE_HIDE_GAME, &DAMAGE_AT_GAME, &BAR_KNOCKDOWN, &OLD_HURTBOXES, &OLD_RISC_DAMAGE, &EDITS_KEEP_TODAY, &INPUT_DELAY, &HUD_KEEPS_EDITORS,
      &TIMELINE_TITLE, &TIMELINE_PANEL, &UI_SPACING, &UI_THEME, &UI_THEME_ACCENT
  };

  // Layout float settings
  //
  // id_ names encode coordinate system explicitly:
  //   framebar_center_x_ratio / framebar_center_y_ratio
  //       Screen-space anchor ratios [0.0, 1.0] passed to DrawContext.
  //       0.5 / 0.8 are the original hardcoded defaults.
  //
  //   tension_left_offset
  //       Draw-space horizontal offset from the shared framebar anchor.
  //       Original hardcoded value: -1442.
  //
  //   tension_bottom_gap
  //       Actual draw-space vertical gap between the tension box bottom and
  //       BAR_ONE_TOP. The old visible layout had:
  //           BAR_ONE_TOP = -48
  //           box bottom  = -98
  //       So the original effective gap was 50 draw-space units.
  FloatSetting BAR_CENTER_X_RATIO  = {"framebar_center_x_ratio", 0.5,    0.5,    0.0,    1.0,    0.01};
  FloatSetting BAR_CENTER_Y_RATIO  = {"framebar_center_y_ratio", 0.8,    0.8,    0.0,    1.0,    0.01};
  FloatSetting TENSION_LEFT_OFFSET = {"tension_left_offset",    -1442.0, -1442.0, -2000.0, 2000.0, 10.0};
  FloatSetting TENSION_BOTTOM_GAP  = {"tension_bottom_gap",      50.0,   50.0,    0.0,    500.0,  4.0};
  FloatSetting MENU_CENTER_X_RATIO = {"menu_center_x_ratio",     0.58,   0.58,   0.0,    1.0,    0.01};
  FloatSetting MENU_CENTER_Y_RATIO = {"menu_center_y_ratio",     0.5,    0.5,    0.0,    1.0,    0.01};
  // Detail overlay (combo info panel) position in draw-space units.
  //   detail_margin_t: offset from screenTopEdge()  → 118 ≈ Y 68px at 1080p
  //   detail_margin_r: inset from screenRightEdge() → 200 ≈ 115px from right at 1080p
  FloatSetting DETAIL_MARGIN_T     = {"detail_margin_t",         118.0,  118.0,  0.0,  937.0,   5.0};
  FloatSetting DETAIL_MARGIN_R     = {"detail_margin_r",         200.0,  200.0,  0.0, 1667.0,  10.0};
  FloatSetting DETAIL_PANEL_WIDTH  = {"detail_panel_width",      903.0,  903.0, 300.0, 1600.0, 10.0};
  // Manual widening on top of the auto-computed menu width.
  FloatSetting MENU_WIDTH_EXTRA    = {"menu_width_extra",          0.0,    0.0,   0.0,  900.0,  20.0};
  // Appearance (ImGui menu). "ui_" settings are not touched by resetLayout().
  FloatSetting UI_OPACITY  = {"ui_opacity",  0.94, 0.94, 0.50, 1.00, 0.02};
  FloatSetting UI_SCALE    = {"ui_scale",    1.00, 1.00, 0.75, 1.50, 0.05};
  FloatSetting UI_CUSTOM_R = {"ui_custom_r", 1.00, 1.00, 0.00, 1.00, 0.01};
  FloatSetting UI_CUSTOM_G = {"ui_custom_g", 0.00, 0.00, 0.00, 1.00, 0.01};
  FloatSetting UI_CUSTOM_B = {"ui_custom_b", 0.00, 0.00, 0.00, 1.00, 0.01};
  FloatSetting UI_THEME_R = {"ui_theme_r", 1.00, 1.00, 0.00, 1.00, 0.01};
  FloatSetting UI_THEME_G = {"ui_theme_g", 0.00, 0.00, 0.00, 1.00, 0.01};
  FloatSetting UI_THEME_B = {"ui_theme_b", 0.00, 0.00, 0.00, 1.00, 0.01};
  auto customChannels() {
    return UI_THEME.value ? std::array{&UI_THEME_R,&UI_THEME_G,&UI_THEME_B}
                          : std::array{&UI_CUSTOM_R,&UI_CUSTOM_G,&UI_CUSTOM_B};
  }
  // Per window sizes. UI_SCALE above is the menu's.
  FloatSetting UI_SCALE_METERS   = {"ui_scale_meters",   1.00, 1.00, 0.50, 2.00, 0.05};
  FloatSetting UI_SCALE_BAR      = {"ui_scale_bar",      1.00, 1.00, 0.50, 2.00, 0.05};
  FloatSetting UI_SCALE_TIMELINE = {"ui_scale_timeline", 1.00, 1.00, 0.50, 2.00, 0.05};

  FloatSetting REWIND_DELAY_SECONDS = {"rewind_delay_seconds", 0.0, 0.0, 0.0, 5.0, 0.5};
  FloatSetting REPLAY_ASSIST_SECONDS = {"replay_assist_seconds", 0.0, 0.0, 0.0, 5.0, 0.5};
  FloatSetting FREE_CAMERA_FOV = {"free_camera_fov", 0.0, 0.0, 0.0, 120.0, 5.0};
  FloatSetting STATUS_BG_OPACITY = {"status_bg_opacity", 0.6, 0.6, 0.0, 1.0, 0.05};
  FloatSetting STATUS_TEXT_SIZE = {"status_text_size", 1.0, 1.0, 0.5, 2.0, 0.05};
  // How dark the frame bar's and the meters' background is, so text over a bright stage stays readable.
  FloatSetting UI_OVERLAY_BG = {"ui_overlay_bg", 0.84, 0.84, 0.0, 1.0, 0.05};
  FloatSetting UI_VERSION_BG = {"ui_version_bg", 0.84, 0.84, 0.0, 1.0, 0.05};
  FloatSetting UI_BAR_BG = {"ui_bar_bg", 0.84, 0.84, 0.0, 1.0, 0.05};
  FloatSetting UI_BAR_TEXT = {"ui_bar_text", 1.00, 1.00, 0.50, 1.50, 0.05};
  FloatSetting UI_DAMAGE_BG = {"ui_damage_bg", 0.84, 0.84, 0.0, 1.0, 0.05};
  FloatSetting UI_NOTE_BG = {"ui_note_bg", 0.84, 0.84, 0.0, 1.0, 0.05};
  bool g_saw_damage_bg = false;

  FloatSetting UI_TIMELINE_BG = {"ui_timeline_bg", 0.94, 0.94, 0.0, 1.0, 0.01};
  FloatSetting UI_SCALE_DAMAGE = {"ui_scale_damage", 1.00, 1.00, 0.50, 2.00, 0.05};
  FloatSetting UI_SCALE_VERSION = {"ui_scale_version", 1.00, 1.00, 0.50, 2.00, 0.05};
  // WM_CLOSE can flush pending preferences from the window thread while
  // the game thread is changing a section. Serialize file writes and edits.
  std::mutex config_mutex;
  std::set<std::string, std::less<>> open_sections;
  bool setSection(const char* key, bool open) {
    std::lock_guard<std::mutex> lock(config_mutex);
    return open ? open_sections.emplace(key).second : open_sections.erase(key) != 0;
  }
  std::vector<std::string> passthrough;

  std::array float_settings = {
      &BAR_CENTER_X_RATIO,    // 0
      &BAR_CENTER_Y_RATIO,    // 1
      &TENSION_LEFT_OFFSET,   // 2
      &TENSION_BOTTOM_GAP,    // 3
      &MENU_CENTER_X_RATIO,   // 4
      &MENU_CENTER_Y_RATIO,   // 5
      &DETAIL_MARGIN_T,       // 6
      &DETAIL_MARGIN_R,       // 7
      &DETAIL_PANEL_WIDTH,    // 8
      &MENU_WIDTH_EXTRA,      // 9
      &UI_OPACITY,            // 10
      &UI_SCALE,              // 11
      &UI_CUSTOM_R,           // 12
      &UI_CUSTOM_G,           // 13
      &UI_CUSTOM_B,           // 14
      &UI_SCALE_METERS,       // 15
      &UI_SCALE_BAR,          // 16
      &UI_SCALE_TIMELINE,     // 17
      &REWIND_DELAY_SECONDS,  // 18
      &REPLAY_ASSIST_SECONDS, // 19
      &STATUS_BG_OPACITY,     // 20
      &STATUS_TEXT_SIZE,      // 21
      &UI_OVERLAY_BG,         // 22
      &UI_VERSION_BG,         // 23
      &UI_BAR_BG,             // 24
      &UI_BAR_TEXT,           // 25
      &UI_DAMAGE_BG,          // 26
      &UI_NOTE_BG,            // 27
      &FREE_CAMERA_FOV,       // 28
      &UI_TIMELINE_BG, &UI_SCALE_DAMAGE, &UI_SCALE_VERSION,
      &UI_THEME_R, &UI_THEME_G, &UI_THEME_B,
  };

  const std::filesystem::path WORKING_DIRECTORY = UE4SSProgram::get_program().get_working_directory();
  const auto CONFIG_PATH = WORKING_DIRECTORY / "StriveLabs.txt";
  unsigned active_preset = 0;

  // Font for the meters and frame bar: a file the player picked, kept in
  // ue4ss/StriveLabs_fonts. Empty means Barlow. Read by the render thread.
  std::mutex overlay_font_mutex;
  std::string overlay_font;  // UTF-8 file name
  void setOverlayFont(const std::string& name) {
    std::lock_guard<std::mutex> lock(overlay_font_mutex);
    overlay_font = name;
  }
  std::atomic<bool> file_tips{true};
  std::atomic<bool> file_tips_dirty{false};
  std::string overlayFont() {
    std::lock_guard<std::mutex> lock(overlay_font_mutex);
    return overlay_font;
  }

  // Recording folder, created on first use so it is discoverable.
  std::filesystem::path recordingsDir() {
    auto dir = WORKING_DIRECTORY / "recordings";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
  }

  size_t FRAMEBAR_INDEX = 0;
  size_t HITBOX_INDEX = 1;

  int indexById(const std::string &id_) {
    for (int i = 0; i < static_cast<int>(settings.size()); i++) {
      if (id_ == settings[i]->id_) return i;
    }
    return -1;
  }

  int floatIndexById(const std::string &id_) {
    for (int i = 0; i < static_cast<int>(float_settings.size()); i++) {
      if (id_ == float_settings[i]->id_) return i;
    }
    return -1;
  }

  void readConfig() {
    std::lock_guard<std::mutex> lock(config_mutex);
    std::ifstream configFile(CONFIG_PATH);
    if (!configFile) return;

    bool saw_timeline_bg = false, saw_damage_scale = false, saw_version_scale = false;
    for (auto& entry : MINIMUM_WALL_DAMAGE) entry.reset();
    open_sections.clear();
    passthrough.clear();
    g_saw_damage_bg = false;
    std::string line;
    while (std::getline(configFile, line)) {
      size_t pos = line.find('=');
      if (pos == std::string::npos) { passthrough.push_back(line); continue; }

      std::string key = line.substr(0, pos);
      std::string val_str = line.substr(pos + 1);

      if (key == "keybind_preset_id") {
        unsigned id = 0;
        const auto last = val_str.data() + val_str.size();
        const auto parsed = std::from_chars(val_str.data(), last, id);
        if (parsed.ec == std::errc{} && parsed.ptr == last) active_preset = id;
        continue;
      }
      if (key == "ui_open_sections") {
        std::istringstream ids(val_str);
        for (std::string id; std::getline(ids, id, ','); )
          if (id.size() && id.size() <= 64 && id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos)
            open_sections.insert(id);
        continue;
      }
      if (key == "overlay_font") { setOverlayFont(val_str); continue; }
      if (key == "color_file_tips") { file_tips = val_str != "0"; continue; }

      {
        int index = indexById(key);
        if (index != -1) {
          if (settings[index] == &UI_THEME || settings[index] == &UI_THEME_ACCENT) {
            auto& entry = *settings[index];
            size_t parsed = 0;
            auto [end, error] = std::from_chars(val_str.data(), val_str.data() + val_str.size(), parsed);
            entry.value = error == std::errc{} && end == val_str.data() + val_str.size() && parsed < entry.display.count ? parsed : 0;
            continue;
          }
          try {
            const auto parsed = static_cast<size_t>(std::stoi(val_str));
            settings[index]->value = std::min(parsed, settings[index]->display.count - 1);
          }
          catch (...) {}
          continue;
        }
      }

      bool wall_key = false;
      for (auto& entry : MINIMUM_WALL_DAMAGE) {
        if (key != entry.id) continue;
        entry.load(val_str);
        wall_key = true;
        break;
      }
      if (wall_key) continue;

      if (binds::loadLine(key, val_str)) continue;

      {
        int index = floatIndexById(key);
        if (index != -1) {
          try {
            double v = std::stod(val_str);
            auto *f = float_settings[index];
            f->value = std::max(f->min_value, std::min(f->max_value, v));
            if (f == &UI_DAMAGE_BG) g_saw_damage_bg = true;
            if (f == &UI_TIMELINE_BG) saw_timeline_bg = true;
            if (f == &UI_SCALE_DAMAGE) saw_damage_scale = true;
            if (f == &UI_SCALE_VERSION) saw_version_scale = true;
          } catch (...) {}
          continue;
        }
      }

      passthrough.push_back(line);  // preserve other builds' keys and comments
    }

    configFile.close();
    // Migrate existing window appearance once. New controls are independent thereafter.
    if (!saw_timeline_bg) UI_TIMELINE_BG.value = UI_OPACITY.value;
    if (!saw_damage_scale) UI_SCALE_DAMAGE.value = UI_SCALE_METERS.value;
    if (!saw_version_scale) UI_SCALE_VERSION.value = UI_SCALE_METERS.value;
    if (!g_saw_damage_bg) UI_DAMAGE_BG.value = UI_OVERLAY_BG.value;
  }

  bool saveConfig(const binds::Mapping* next = nullptr, unsigned next_id = 0) {
    std::lock_guard<std::mutex> lock(config_mutex);
    auto tmpPath = CONFIG_PATH;
    tmpPath += ".new";
    std::ofstream configFile(tmpPath, std::ios::trunc);
    if (!configFile) {
      RC::Output::send<LogLevel::Error>(STR("Unable to save config file\n"));
      return false;
    }

    for (auto &entry : settings) {
      configFile << entry->id_ << "=" << entry->value << "\n";
    }
    for (auto &entry : float_settings) {
      configFile << entry->id_ << "=" << formatConfigFloat(entry->value) << "\n";
    }
    for (const auto& entry : MINIMUM_WALL_DAMAGE) {
      configFile << entry.id << "=" << entry.value << "\n";
    }
    configFile << "ui_open_sections=";
    for (auto i = open_sections.begin(); i != open_sections.end(); ++i)
      configFile << (i == open_sections.begin() ? "" : ",") << *i;
    configFile << "\n";
    for (const auto& line : passthrough) configFile << line << "\n";
    const unsigned id = next ? next_id : active_preset;
    if (id) configFile << "keybind_preset_id=" << id << "\n";
    if (next) binds::save(configFile, *next);
    else binds::save(configFile);
    configFile << "overlay_font=" << overlayFont() << "\n";
    configFile << "color_file_tips=" << (file_tips ? 1 : 0) << "\n";
    configFile.flush();
    const bool written = configFile.good();
    configFile.close();
    std::error_code ec;
    if (written) std::filesystem::rename(tmpPath, CONFIG_PATH, ec);
    if (!written || ec) {
      std::filesystem::remove(tmpPath, ec);
      RC::Output::send<LogLevel::Error>(STR("Unable to save config file\n"));
      return false;
    }
    if (next) {
      active_preset = next_id;
      binds::applyMapping(*next);  // switch live inputs only after the write succeeds
    }
    RC::Output::send<LogLevel::Verbose>(STR("Saved config file\n"));
    return true;
  }

  void resetLayout() {
    for (auto *f : float_settings)
      if (f != &REWIND_DELAY_SECONDS && f != &REPLAY_ASSIST_SECONDS && f != &FREE_CAMERA_FOV && f != &STATUS_BG_OPACITY && f != &STATUS_TEXT_SIZE && f->id_.rfind("ui_", 0) != 0) f->reset();  // positions only, not the look
    saveConfig();
  }
}

namespace {
  // Menu position defaults (overridden by MENU_CENTER_X/Y_RATIO float settings)
  constexpr double CENTER_X_RATIO = 0.58;
  constexpr double CENTER_Y_RATIO = 0.5;

  constexpr double PANEL_PADDING_X = 36;
  constexpr double PANEL_PADDING_TOP = 48;
  constexpr double PANEL_PADDING_BOTTOM = 28;
  constexpr double COL_SPACING = 32;
  constexpr double OPTION_HEIGHT = 52;
  constexpr double OPTION_SPACING = 6;
  constexpr double SECTION_GAP = 20;
  constexpr double HEADER_HEIGHT = 38;
  constexpr double TITLE_SCALE = 2.4;
  constexpr double LABEL_SCALE = 1.5;
  constexpr double VALUE_SCALE = 1.5;
  constexpr double HEADER_SCALE = 1.2;
  constexpr double TITLE_BOTTOM_MARGIN = 14;

  FLinearColor PANEL_BG{0.001f, 0.0015f, 0.005f, 0.94f};
  FLinearColor BORDER_COLOR{0.015f, 0.020f, 0.045f, 1.00f};
  FLinearColor BORDER_ACCENT{sRGBToLinear(255), 0.0f, 0.0f, 0.30f};
  FLinearColor CURSOR_BG{sRGBToLinear(255), 0.0f, 0.0f, 0.15f};
  FLinearColor CURSOR_STRIPE{sRGBToLinear(255), sRGBToLinear(60), sRGBToLinear(60), 0.60f};
  FLinearColor SECTION_BG{0.006f, 0.010f, 0.025f, 0.90f};
  FLinearColor ACCENT_COLOR{sRGBToLinear(255), 0.0f, 0.0f, 1.00f};
  FLinearColor DIVIDER_COLOR{1.0f, 1.0f, 1.0f, 0.03f};
  constexpr double ACCENT_W = 3.0;
  constexpr double STRIPE_H = 2.0;

  enum class MenuPage : size_t {
    Root = 0,
    FrameBar,
    TimingInput,
    Tension,
    Layout,
    LayoutBar,
    LayoutTension,
    LayoutDetail,
    LayoutMenu,
    Recordings,
    Keybinds,
    Takeover,
    Hitboxes,
    Timeline,
    ComboTrials,
    ComboSearch,
  };

  // ---- Combo Trials page state ----------------------------------------------
  // Row 0 refreshes the list; each combo after it loads into training's recipe.
  std::vector<combo_trials::Entry> g_trials;
  std::wstring g_trials_status;
  // Battle versions offered: the current one, and those this character's saved combos
  // were made on (so the game surely has that version of the character).
  std::vector<int> g_version_choices{0};
  MenuPage g_trials_last_shown = MenuPage::Root;
  int g_trials_version = 0;  // the picked battle version, 0 = current
  // Combo Search page: Combo Maker online for the character played, sorted (downloads,
  // likes, newest, clear rate) and paged; a download lands in Combo Trials.
  int g_online_sort = 0, g_online_page = 0;
  // Filters: opponent (0 anyone, else character + 1), version (any / current),
  // position (any / corner / outside of corner), gauge (any / 0 / 50 / 100%).
  int g_online_vs = 0, g_online_ver = 0, g_online_pos = 0, g_online_gauge = 0;
  // Creator: anyone, or the one picked with "Other combos from this player" (their
  // account only goes to the game's request, never shown or logged).
  int g_online_by = 0;
  std::string g_online_by_id, g_online_by_name;
  int g_online_number = -1, g_online_type = 0, g_online_sit = 0, g_online_official = 0, g_online_cleared = 0, g_online_platform = 0;
  int g_online_nexus = 0, g_online_vs_nexus = 0;
  constexpr int kOnlineSorts = 7;
  constexpr int kSituationTags[] = {0, 8, 9, 10, 7, 11};
  constexpr size_t kOnlineFirstFilter = 3;
  constexpr size_t kOnlineFilters = 12;
  bool onlinePageRow() { return !combo_online::results().empty() || g_online_page > 0; }
  size_t onlineHead() { return kOnlineFirstFilter + kOnlineFilters + (onlinePageRow() ? 1 : 0); }
  const auto& kCharaNames = gameinfo::chara_names;
  constexpr int kCharaCount = gameinfo::chara_count;
  struct OnlineFilterRow { int* value; int count; };
  std::vector<OnlineFilterRow> onlineFilterRows() {
    return {{&g_online_nexus, 3}, {&g_online_vs, kCharaCount + 1}, {&g_online_vs_nexus, 3}, {&g_online_ver, 2}, {&g_online_type, 3},
            {&g_online_pos, 3}, {&g_online_gauge, 4}, {&g_online_sit, 6}, {&g_online_official, 2},
            {&g_online_by, g_online_by_id.empty() ? 5 : 6}, {&g_online_cleared, 2}, {&g_online_platform, 2}};
  }
  std::wstring g_search_status;
  int g_detail = -1;  // the result shown in full, -1 = the list
  bool g_search_again = false;
  std::string clipName(const std::string& s, size_t max_bytes) {
    if (s.size() <= max_bytes) return s;
    size_t n = max_bytes;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;
    return s.substr(0, n) + "...";
  }
  bool detailShown() {
    if (g_detail >= 0 && g_detail >= static_cast<int>(combo_online::results().size())) g_detail = -1;
    return g_detail >= 0;
  }
  std::wstring versionName(int index);
  std::string utf8(const std::wstring& w);
  // A result in full: what it is, then each step, as the game words them.
  std::vector<std::string> detailLines(const combo_online::Result& r) {
    std::vector<std::string> l;
    l.push_back(utf8(r.title.empty() ? L"No." + std::to_wstring(r.number) : r.title));
    l.push_back("No." + std::to_string(r.number) + "  " + utf8(versionName(r.version)) + "  by " + (r.author.empty() ? "?" : r.author));
    l.push_back(std::string("Control type: ") + (r.nexus ? "Nexus" : "Classic") + " vs " + (r.vs_nexus ? "Nexus" : "Classic"));
    l.push_back(std::to_string(r.downloads) + " downloads \xC2\xB7 " + std::to_string(r.likes) + " likes \xC2\xB7 " + std::to_string(r.clear_rate) + "% clear");
    if (!r.stage.empty()) l.push_back("Stage: " + utf8(r.stage));
    if (!r.tags.empty()) l.push_back("Tags: " + utf8(r.tags));
    if (!r.comment.empty()) l.push_back("\"" + r.comment + "\"");
    int n = 0;
    for (const auto& s : r.steps) l.push_back(s.empty() ? std::string() : std::to_string(++n) + ".  " + utf8(s));
    return l;
  }
  constexpr size_t kDetailActions = 4;  // back, try, keep, this player's combos
  void searchOnline() {
    const int chara = combo_trials::playerChara();
    if ((!ReplayManager::instance().status().training && !combo_trials::nativeFight()) || chara < 0) { g_search_status = L"Open this in training mode"; return; }
    if (combo_online::searching()) { g_search_again = true; g_search_status = L"Searching Combo Maker..."; return; }
    g_search_again = false;
    combo_online::Filter f;
    f.chara = chara;
    f.vs = g_online_vs - 1;
    f.current = g_online_ver == 1;
    if (g_online_pos) f.tags.push_back(g_online_pos == 1 ? 2 : 3);
    if (g_online_gauge) f.tags.push_back(3 + g_online_gauge);
    if (g_online_sit > 0 && g_online_sit < 6) f.tags.push_back(kSituationTags[g_online_sit]);
    if (g_online_official) f.tags.push_back(1);
    if (g_online_by >= 1 && g_online_by <= 4) f.player = g_online_by - 1;
    if (g_online_by == 5 && !g_online_by_id.empty()) f.creator_id = g_online_by_id;
    f.type = g_online_type;
    f.number = g_online_number;
    f.not_cleared = g_online_cleared == 1;
    f.own_platform = g_online_platform == 1;
    f.chara_nexus = g_online_nexus - 1;
    f.vs_nexus = g_online_vs_nexus - 1;
    const std::wstring why = combo_online::search(f, g_online_sort, g_online_page);
    g_search_status = why.empty() ? L"Searching Combo Maker..." : why;
    if (why.empty()) g_detail = -1;
  }
  std::string onlineLabel(const combo_online::Result& r) {
    const std::string vs = (r.vs_chara >= 0 && r.vs_chara < kCharaCount ? kCharaNames[r.vs_chara] : "anyone") + std::string(r.vs_nexus ? " (Nexus)" : "");
    std::wstring t = r.title.empty() ? L"No." + std::to_wstring(r.number) : r.title;
    if (t.size() > 48) t = t.substr(0, 46) + L"...";
    const std::string dot = " \xC2\xB7 ";
    return utf8(t) + dot + utf8(versionName(r.version)) + dot + (r.nexus ? "Nexus" + dot : std::string()) + std::to_string(std::count_if(r.steps.begin(), r.steps.end(), [](const std::wstring& s) { return !s.empty(); })) + " steps" + dot + "vs " + vs + dot +
           std::to_string(r.likes) + " likes";
  }
  std::wstring versionName(int index);
  // Online version choices: off, then every version newest first (the current one isn't
  // needed: that's off).
  constexpr int kNewestVersion = gameinfo::newest_version;
  std::vector<int> onlineChoices() {
    std::vector<int> c{0};
    for (int k = kNewestVersion - 1; k >= 1; k--) c.push_back(k);
    return c;
  }
  void pickOnline(int version) {
    combo_trials::setOnlineVersion(version);
    g_trials_status = combo_trials::onlineVersion()
        ? L"Online: " + versionName(version) + L". Park and rooms only; opponent must match. Resets at main menu."
        : version ? L"Online version unavailable in this game version (see the log)."
                  : L"Online version off.";
  }
  std::wstring versionName(int index);
  void refreshTrials() {
    if (!combo_trials::available()) { g_trials.clear(); g_trials_status = L"Not available in this game version"; return; }
    if (!ReplayManager::instance().status().training && !combo_trials::nativeFight()) { g_trials.clear(); g_trials_status = L"Open this in training mode"; return; }
    g_trials = combo_trials::list();
    // Grouped by battle version, newest first; by number within a version (your own unsent
    // ones, numbered 0, first). A combo in both lists (yours and kept) shows once.
    std::stable_sort(g_trials.begin(), g_trials.end(), [](const combo_trials::Entry& a, const combo_trials::Entry& b) {
      return a.version != b.version ? a.version > b.version : a.number < b.number;
    });
    g_trials.erase(std::unique(g_trials.begin(), g_trials.end(), [](const combo_trials::Entry& a, const combo_trials::Entry& b) {
      return a.number && a.number == b.number;
    }), g_trials.end());
    // Every version both characters were in the game for, newest first. If a character
    // isn't known (newer than this list), only the versions saved combos were made on.
    g_version_choices = {0};
    if (const int oldest = combo_trials::oldestVersion(); oldest > 0) {
      for (int k = kNewestVersion - 1; k >= oldest; k--) g_version_choices.push_back(k);
    } else {
      for (const auto& e : g_trials)
        if (e.version > 0 && e.version < kNewestVersion &&
            std::find(g_version_choices.begin(), g_version_choices.end(), e.version) == g_version_choices.end())
          g_version_choices.push_back(e.version);
      std::sort(g_version_choices.begin() + 1, g_version_choices.end(), std::greater<int>());
    }
    g_trials_status = g_trials.empty()
        ? L"No combos for this character yet. Get some in Combo Maker."
        : std::to_wstring(g_trials.size()) + L" combos";
  }
  // Plays the loaded combo's recording on your character, or stops it.
  void watchTrial() {
    if (combo_trials::watching()) { combo_trials::stopWatching(); g_trials_status = L"Your turn."; return; }
    if (combo_trials::nativeFight()) { g_trials_status = L"This is the game's own Combo Recipe fight: its demo is in the game's pause menu."; return; }
    if (!ReplayManager::instance().status().training) { g_trials_status = L"Open this in training mode"; return; }
    if (!combo_trials::active()) { g_trials_status = L"Load a combo first."; return; }
    g_trials_status = combo_trials::watch()
        ? L"Watching. You take over when it ends."
        : L"This combo has no recording to watch.";
  }
  // Training on the loaded combo's battle version, from the next time training loads.
  void practiceOnItsVersion() {
    const int v = combo_trials::trialVersion();
    if (!v) { g_trials_status = L"Load a combo first."; return; }
    const int pick = v >= kNewestVersion ? 0 : v;
    // Only versions both characters were in (the dummy may be newer than the combo).
    const int oldest = combo_trials::oldestVersion();
    if (pick && (oldest <= 0 || pick < oldest)) {
      g_trials_status = L"The dummy's character isn't in " + versionName(v) + L". Pick another.";
      return;
    }
    g_trials_version = pick;
    combo_trials::setTrainingVersion(pick);
    g_trials_status = pick
        ? L"Set to " + versionName(v) + L". Reload training, then Try again."
        : L"Already on the current version.";
  }
  // The page's rows in order: the loaded combo's actions (always there, so the rows never
  // move under the mouse or a held key), the two version pickers, then the combos.
  enum class TrialRow { Stop, Watch, Practice, Version, Record, Online, Group, Combo };
  struct TrialRowRef { TrialRow kind; size_t combo = 0; int version = 0; int count = 0; };
  std::set<int> g_trials_open = {kNewestVersion};
  std::vector<TrialRowRef> trialRows() {
    std::vector<TrialRowRef> r;
    r.push_back({TrialRow::Stop});
    r.push_back({TrialRow::Watch});
    r.push_back({TrialRow::Practice});
    r.push_back({TrialRow::Version});
    r.push_back({TrialRow::Record});
    r.push_back({TrialRow::Online});
    for (size_t i = 0; i < g_trials.size();) {
      size_t j = i;
      while (j < g_trials.size() && g_trials[j].version == g_trials[i].version) j++;
      r.push_back({TrialRow::Group, i, g_trials[i].version, static_cast<int>(j - i)});
      if (g_trials_open.count(g_trials[i].version))
        for (size_t k = i; k < j; k++) r.push_back({TrialRow::Combo, k});
      i = j;
    }
    return r;
  }
  void loadTrial(size_t i) {
    if (i >= g_trials.size()) return;
    if (!ReplayManager::instance().status().training && !combo_trials::nativeFight()) { g_trials_status = L"Open this in training mode"; return; }
    bool reloading = false;
    const std::wstring err = combo_trials::start(g_trials[i], reloading);
    g_trials_version = combo_trials::trainingVersion();
    const int opp = g_trials[i].opponent;
    const std::wstring vs = opp >= 0 && opp < kCharaCount ? std::wstring(kCharaNames[opp], kCharaNames[opp] + std::strlen(kCharaNames[opp])) : std::wstring(L"its dummy");
    g_trials_status = !err.empty() ? err : reloading ? L"Loading the fight against " + vs + L" for this combo." : L"Combo loaded.";
  }
  // A combo's battle version counts the game's versions in order from 1: 1.00..1.09,
  // 2.00..2.06, 3.00..3.07, 4.00..4.09, 5.00..5.05 (35 is 4.09, 39 is 5.03, 40 is 5.04;
  // the game's text file names them under Battle_Ver000NN, 41 included).
  std::wstring versionName(int index) {
    static const int kPerSeason[] = {10, 7, 8, 10, 6};
    int i = index - 1;
    if (i < 0) return {};
    if (index > 41) return L"Ver. newer than 5.05";
    for (int s = 0; s < static_cast<int>(std::size(kPerSeason)); s++) {
      if (i < kPerSeason[s]) {
        wchar_t b[16]; swprintf_s(b, L"Ver. %d.%02d", s + 1, i);
        return b;
      }
      i -= kPerSeason[s];
    }
    return {};
  }
  // The version is the row's section, so it isn't repeated here.
  std::wstring trialLabel(const combo_trials::Entry& e) {
    std::wstring s = e.number ? L"No." + std::to_wstring(e.number) : std::wstring(L"Your combo");
    if (!e.title.empty()) s += L"  \u00B7  " + e.title;
    s += L"  \u00B7  " + std::to_wstring(e.steps) + L" steps";
    if (e.opponent >= 0 && e.opponent < kCharaCount) s += L"  \u00B7  vs " + std::wstring(kCharaNames[e.opponent], kCharaNames[e.opponent] + std::strlen(kCharaNames[e.opponent]));
    if (!e.creator.empty()) s += L"  \u00B7  by " + e.creator;
    return s;
  }

  // ---- Recordings page state ----------------------------------------------
  // Profiles, slot, save, file, browse, side, load, stream, capture side, capture.
  constexpr size_t RECORDINGS_ROW_COUNT = 10;
  size_t visibleRecordingRows() {
    return Timeline::instance().mode()==2 ? RECORDINGS_ROW_COUNT : RECORDINGS_ROW_COUNT-2;
  }

  std::vector<std::filesystem::path> g_rec_files;
  size_t       g_rec_file_idx = 0;
  int          g_rec_slot     = 0;               // 0-based; shown as 1-5
  int32_t      g_rec_side     = recordings::kDirLeft;   // dummy is P2 by default
  std::wstring g_rec_status   = L"";
  std::filesystem::path g_stream_file;

  // buildValueWidth() only measures static strings, so long filenames overrun.
  // Elide the front: the tail identifies the recording.
  std::wstring fitValue(const std::wstring& in, size_t max_chars = 26) {
    if (in.size() <= max_chars) return in;
    return L"…" + in.substr(in.size() - (max_chars - 1));
  }

  void refreshRecordingFiles() {
    const auto was=recordings::streamMix() && !g_stream_file.empty()?g_stream_file:
        (g_rec_file_idx<g_rec_files.size()?g_rec_files[g_rec_file_idx]:std::filesystem::path{});
    g_rec_files = recordings::scanDir(Settings::recordingsDir());
    if (!was.empty()) {
      const auto where=std::find(g_rec_files.begin(),g_rec_files.end(),was);
      if(where!=g_rec_files.end())g_rec_file_idx=static_cast<size_t>(where-g_rec_files.begin());
      else if(recordings::streamMix()){g_rec_file_idx=g_rec_files.size();g_rec_files.push_back(was);}
    }
    if (g_rec_file_idx >= g_rec_files.size()) g_rec_file_idx = 0;
  }

  #include "menu/file_import.inc"
  void beginRecordingStream(recordings::ParseResult parsed, const std::filesystem::path& source);
  #include "menu/recording_profiles.inc"

  // Slot -> .txt. Independent of GGST's save system, which only flushes on exit.
  void saveSelectedSlot() {
    // Self-describing name: frames first, then the opening inputs, so the
    // folder is readable without opening files. Falls back to the slot number
    // if the slot is empty or unreadable.
    // Timestamp first so the folder sorts chronologically.
    char stamp[32] = "";
    {
      const std::time_t t = std::time(nullptr);
      std::tm tm{};
      if (localtime_s(&tm, &t) == 0)
        std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H%M%S", &tm);
    }
    std::string desc = recordings::suggestName(g_rec_slot);
    if (desc.empty()) desc = "slot" + std::to_string(g_rec_slot + 1);
    std::string stem = std::string(stamp[0] ? stamp : "recording") + "_" + desc;

    auto dir = Settings::recordingsDir();
    auto path = dir / (stem + ".txt");
    for (int n = 2; std::filesystem::exists(path) && n < 100; n++)
      path = dir / (stem + "_" + std::to_string(n) + ".txt");
    const std::wstring name = path.filename().wstring();
    std::wstring err;
    if (!recordings::exportSlot(g_rec_slot, path, err)) { g_rec_status = err; return; }
    g_rec_status = L"Saved " + name;
    refreshRecordingFiles();
  }

  // Feed the selected file to the dummy through the input hook instead of a
  // slot: no 2700-frame ceiling, and still frame-exact.
  // Pull the opponent's inputs for the current replay round straight out of the
  // replay buffer and save them as a .txt, ready to stream at the dummy.
  // ---- Capture from a replay: start / stop, 40 seconds at most -------------
  int g_cap_side = 1;  // 0 = P1, 1 = P2
  // Timeline window switch, saved in the config
  bool g_timeline_closed = false;
  int g_timeline_last_mode = 0;
  bool replayTimelineOn() { return Settings::TIMELINE_REPLAY.value != 0; }
  bool timelineOn() {
    const int mode = Timeline::instance().mode();
    if (mode == 2 && g_timeline_last_mode != 2) g_timeline_closed = false;
    g_timeline_last_mode = mode;
    if (mode == 2 && replayTimelineOn()) return !g_timeline_closed;
    return Settings::TIMELINE_ON.value != 0;
  }
  void setTimelineOn(bool on) {
    if (Timeline::instance().mode() == 2 && replayTimelineOn()) { g_timeline_closed = !on; return; }
    Settings::TIMELINE_ON.value = on ? 1 : 0;
    Settings::saveConfig();
  }

  std::wstring secondsText(uint32_t frames) {
    wchar_t buf[32];
    swprintf_s(buf, L"%.1f s", frames / 60.0);
    return buf;
  }
  // A running stream or capture: "Stop . 1.2 / 40 s" (a middle dot).
  std::string stopLabel(size_t frames, size_t total) {
    char buf[48];
    snprintf(buf, sizeof(buf), "Stop \xC2\xB7 %.1f / %.*f s", frames / 60.0, total % 60 ? 1 : 0, total / 60.0);
    return buf;
  }

  void finishCapture() {
    std::wstring err;
    auto frames = ReplayManager::instance().stopCapture(err);
    if (frames.empty()) { g_rec_status = err.empty() ? L"Nothing was captured" : err; return; }
    char stamp[32] = "";
    { const std::time_t t = std::time(nullptr); std::tm tm{};
      if (localtime_s(&tm, &t) == 0) std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H%M%S", &tm); }
    const auto path = Settings::recordingsDir() /
        (std::string(stamp[0] ? stamp : "capture") + "_replay_" + (g_cap_side == 0 ? "P1_" : "P2_") +
         std::to_string(frames.size()) + "f.txt");
    std::wstring werr;
    if (!recordings::writeFramesToFile(frames, path, g_cap_side == 0 ? recordings::kDirRight : recordings::kDirLeft, werr)) {
      g_rec_status = werr;
      return;
    }
    refreshRecordingFiles();
    for (size_t i = 0; i < g_rec_files.size(); i++)
      if (g_rec_files[i].filename() == path.filename()) { g_rec_file_idx = i; break; }
    g_rec_status = L"Saved " + path.filename().wstring() + L" (" + secondsText(static_cast<uint32_t>(frames.size())) + L").";
  }

  void toggleCapture() {
    if (ReplayManager::instance().captureActive()) { finishCapture(); return; }
    std::wstring err;
    if (!ReplayManager::instance().startCapture(g_cap_side, err)) { g_rec_status = err; return; }
    g_rec_status = std::wstring(L"Capturing ") + (g_cap_side == 0 ? L"P1" : L"P2") + L" (40 s max)";
  }

  void streamSelectedRecording() {
    if (recordings::streamActive() || recordings::streamArmed()) {
      const bool was_mix = recordings::streamMix();
      recordings::streamStop();
      combo_trials::streamRestore(true);
      g_stream_file.clear();
      refreshRecordingFiles();
      g_rec_status = was_mix ? L"Mix stopped" : L"Stream stopped";
      return;
    }
    if (g_rec_files.empty()) { g_rec_status = L"No recordings found"; return; }
    if (!Timeline::instance().inTraining()) { g_rec_status=L"Open Training to stream to the dummy."; return; }
    auto parsed = recordings::parseFile(g_rec_files[g_rec_file_idx], g_rec_side, recordings::Destination::Stream);
    if (!parsed.ok()) { g_rec_status = parsed.error; return; }
    beginRecordingStream(std::move(parsed),g_rec_files[g_rec_file_idx]);
  }

  void beginRecordingStream(recordings::ParseResult parsed, const std::filesystem::path& source) {
    g_stream_file=source;
    recordings::streamArm(std::move(parsed.frames),std::move(parsed.mix));
    if (recordings::streamMix() && !g_stream_file.empty())refreshRecordingFiles();
    const bool dummy_on_left = g_rec_side == recordings::kDirRight;
    const bool mix = recordings::streamMix();
    COMBO_LOG(mix ? (g_stream_file.empty() ? "mix: armed from recorded slots" : "mix: armed from weighted TXT")
                  : "stream to dummy: armed one fixed TXT");
    const bool reset = combo_trials::streamSetup(dummy_on_left,!mix);
    if (mix) {
      g_rec_status=L"Mix ready";
    } else {
      g_rec_status = reset
          ? std::wstring(L"Fixed TXT. Round Call on, dummy on the ") + (dummy_on_left ? L"P1" : L"P2") + L" side."
          : std::wstring(L"Fixed TXT ready. Reset to start playback.");
      if (parsed.timing_cues) g_rec_status+=L" Menu and beep cues only count time.";
    }
  }

  void loadSelectedRecording() {
    if (!Timeline::instance().inTraining()) { g_rec_status=L"Open Training to load a slot."; return; }
    if (recordings::streamArmed() || recordings::streamActive()) { g_rec_status=L"Stop the dummy stream before loading a slot."; return; }
    char dbg[512];
    if (g_rec_files.empty()) {
      COMBO_LOG("LOAD: no .txt files");
      g_rec_status = L"No recordings found"; return;
    }
    const auto& path = g_rec_files[g_rec_file_idx];
    snprintf(dbg, sizeof(dbg), "LOAD: file=%s slot=%d side=%d slots=%llx",
             utf8(path.filename().wstring()).c_str(), g_rec_slot + 1, (int)g_rec_side,
             (unsigned long long)(uintptr_t)recordings::findSlots());
    COMBO_LOG(dbg);

    auto parsed = recordings::parseFile(path, g_rec_side);
    if (!parsed.ok()) {
      snprintf(dbg, sizeof(dbg), "LOAD: parse failed");
      COMBO_LOG(dbg);
      g_rec_status = parsed.error; return;
    }
    snprintf(dbg, sizeof(dbg), "LOAD: parsed %d frames, first=%04X %04X %04X",
             (int)parsed.frames.size(),
             parsed.frames.size() > 0 ? parsed.frames[0] : 0,
             parsed.frames.size() > 1 ? parsed.frames[1] : 0,
             parsed.frames.size() > 2 ? parsed.frames[2] : 0);
    COMBO_LOG(dbg);

    std::wstring err;
    if (!recordings::writeSlot(g_rec_slot, parsed.frames, g_rec_side,
                               recordings::kKeepCharaId, err)) {
      COMBO_LOG("LOAD: writeSlot returned false");
      g_rec_status = err;
      return;
    }
    g_rec_status = L"Loaded into slot " + std::to_wstring(g_rec_slot + 1);
    if (parsed.mix) g_rec_status+=L". One route saved. Open Mixtree recordings to roll on each playback.";
    if (parsed.timing_cues) g_rec_status+=L" Menu and beep cues only count time.";
  }

  struct RootPageDef {
    MenuPage page;
    const wchar_t* label;
  };

  constexpr RootPageDef ROOT_PAGES[] = {
    {MenuPage::Layout, L"Appearance"},
    {MenuPage::Keybinds, L"Controls"},
    {MenuPage::FrameBar, L"Frame Bar"},
    {MenuPage::Hitboxes, L"Hitboxes"},
    {MenuPage::Tension, L"Meters"},
    {MenuPage::Recordings, L"Recordings"},
    {MenuPage::Takeover, L"Takeover"},
    {MenuPage::Timeline, L"Timeline"},
    {MenuPage::TimingInput, L"Training"},
    {MenuPage::ComboTrials, L"Combo Trials"},
    {MenuPage::ComboSearch, L"Combo Search"},
  };

  constexpr size_t ROOT_PAGE_COUNT = sizeof(ROOT_PAGES) / sizeof(ROOT_PAGES[0]);

  struct LayoutRowDef { const wchar_t* label; size_t float_idx; };

  constexpr LayoutRowDef LAYOUT_BAR_ROWS[] = {
    {L"X Position (screen ratio)",  0},
    {L"Y Position (screen ratio)",  1},
  };
  constexpr size_t LAYOUT_BAR_ROW_COUNT = 2;

  constexpr LayoutRowDef LAYOUT_TENSION_ROWS[] = {
    {L"X Offset (draw units)",  2},
    {L"Y Gap above bar",        3},
  };
  constexpr size_t LAYOUT_TENSION_ROW_COUNT = 2;

  constexpr LayoutRowDef LAYOUT_DETAIL_ROWS[] = {
    {L"Y from top edge",   6},
    {L"X from right edge", 7},
    {L"Width",             8},
  };
  constexpr size_t LAYOUT_DETAIL_ROW_COUNT = 3;

  constexpr LayoutRowDef LAYOUT_MENU_ROWS[] = {
    {L"X Position (screen ratio)", 4},
    {L"Y Position (screen ratio)", 5},
    {L"Extra Width",               9},
  };
  constexpr size_t LAYOUT_MENU_ROW_COUNT = 3;

  struct LayoutSubDef { MenuPage page; const wchar_t* label; };
  constexpr LayoutSubDef LAYOUT_SUBS[] = {
    {MenuPage::LayoutTension,  L"Tension Box"},
    {MenuPage::LayoutDetail,   L"Detail Panel"},
    {MenuPage::LayoutMenu,     L"Mod Menu"},
  };
  constexpr size_t LAYOUT_SUB_COUNT = sizeof(LAYOUT_SUBS) / sizeof(LAYOUT_SUBS[0]);

  bool isLayoutSubPage(MenuPage page) {
    return page == MenuPage::LayoutBar || page == MenuPage::LayoutTension ||
           page == MenuPage::LayoutDetail || page == MenuPage::LayoutMenu;
  }

  MenuPage parentPage(MenuPage page) {
    return isLayoutSubPage(page) ? MenuPage::Layout : MenuPage::Root;
  }

  const LayoutRowDef* layoutRowsForPage(MenuPage page, size_t& count) {
    switch (page) {
      case MenuPage::LayoutBar:     count = LAYOUT_BAR_ROW_COUNT;     return LAYOUT_BAR_ROWS;
      case MenuPage::LayoutTension: count = LAYOUT_TENSION_ROW_COUNT; return LAYOUT_TENSION_ROWS;
      case MenuPage::LayoutDetail:  count = LAYOUT_DETAIL_ROW_COUNT;  return LAYOUT_DETAIL_ROWS;
      case MenuPage::LayoutMenu:    count = LAYOUT_MENU_ROW_COUNT;    return LAYOUT_MENU_ROWS;
      default: count = 0; return nullptr;
    }
  }

  size_t layoutSubIndexForPage(MenuPage page) {
    for (size_t i = 0; i < LAYOUT_SUB_COUNT; i++)
      if (LAYOUT_SUBS[i].page == page) return i + 1;
    return 0;
  }

  int buildTitleWidth() {
    int w = 0;
    for (const auto &e : Settings::settings)
      w = std::max<int>(w, static_cast<int>(std::wstring_view(e->display.title).size()));
    for (const auto &r : LAYOUT_BAR_ROWS)
      w = std::max<int>(w, static_cast<int>(std::wstring_view(r.label).size()));
    for (const auto &r : LAYOUT_TENSION_ROWS)
      w = std::max<int>(w, static_cast<int>(std::wstring_view(r.label).size()));
    for (const auto &r : LAYOUT_DETAIL_ROWS)
      w = std::max<int>(w, static_cast<int>(std::wstring_view(r.label).size()));
    for (const auto &r : LAYOUT_MENU_ROWS)
      w = std::max<int>(w, static_cast<int>(std::wstring_view(r.label).size()));
    for (const auto &s : LAYOUT_SUBS)
      w = std::max<int>(w, static_cast<int>(std::wstring_view(s.label).size()));
    w = std::max<int>(w, 40);
    return w;
  }

  int buildValueWidth() {
    int w = 0;
    for (const auto &e : Settings::settings)
      for (size_t i = 0; i < e->display.count; i++)
        w = std::max<int>(w, static_cast<int>(std::wstring_view(e->display.label(i)).size()));
    w = std::max<int>(w, static_cast<int>(std::wstring_view(L"<< open >>").size()));
    w = std::max<int>(w, static_cast<int>(std::wstring_view(L"<< back >>").size()));
    w = std::max<int>(w, static_cast<int>(std::wstring_view(L"<< disabled >>").size()));
    w = std::max<int>(w, static_cast<int>(std::wstring_view(L"<< press >>").size()));
    w = std::max<int>(w, static_cast<int>(std::wstring_view(L"<< RECORDING >>").size()));
    return w;
  }

  constexpr double CHAR_PX = 20.0;

  double TITLE_WIDTH = buildTitleWidth() * CHAR_PX * (LABEL_SCALE / 2.0);
  double VALUE_WIDTH = std::max(buildValueWidth() * CHAR_PX * (VALUE_SCALE / 2.0), 430.0);
  double MENU_WIDTH_BASE = std::max(TITLE_WIDTH + COL_SPACING + VALUE_WIDTH + 2 * PANEL_PADDING_X, 900.0);

  std::wstring formatMenuFloat(double v) {
    wchar_t buf[32]{};
    swprintf_s(buf, L"%.4f", v);
    return buf;
  }

  std::wstring formatMenuNumber(const FloatSetting& setting) {
    if (&setting == &Settings::STATUS_BG_OPACITY || &setting == &Settings::STATUS_TEXT_SIZE)
      return std::to_wstring(static_cast<int>(setting.value * 100.0 + 0.5)) + L"%";
    if (&setting == &Settings::REWIND_DELAY_SECONDS || &setting == &Settings::REPLAY_ASSIST_SECONDS) {
      if (setting.value <= 0) return L"Off";
      wchar_t buf[16]{};
      swprintf_s(buf, L"%.1f s", setting.value);
      return buf;
    }
    if (&setting == &Settings::FREE_CAMERA_FOV) {
      if (setting.value <= 0) return L"Game's own";
      wchar_t buf[16]{};
      swprintf_s(buf, L"%.0f\u00B0", setting.value);
      return buf;
    }
    return formatMenuFloat(setting.value);
  }

  static const Palette color_palettes[] = {
      Palette{// SF6
              convSRGB(201, 128, 0, 255), convSRGB(0, 0, 0, 255),
              {convSRGB(26, 26, 26, 255), convSRGB(253, 177, 46, 255),
               convSRGB(253, 245, 46, 255), convSRGB(1, 182, 149, 255),
               convSRGB(205, 43, 103, 255), convSRGB(1, 111, 188, 255),
               convSRGB(1, 111, 188, 255), convSRGB(26, 26, 26, 255),
               convSRGB(241, 241, 240, 255), convSRGB(190, 120, 240, 255), convSRGB(110, 20, 215, 255)}},
      Palette{// CLASSIC
              FLinearColor{.8f, .1f, .1f, 1.f},
              FLinearColor{0.05f, 0.05f, 0.05f, 0.7f},
              {FLinearColor{.2f, .2f, .2f, .9f}, FLinearColor{.1f, .1f, .8f, .9f},
               FLinearColor{.1f, .6f, .1f, .9f}, FLinearColor{.7f, .7f, .1f, .9f},
               FLinearColor{.8f, .1f, .1f, .9f}, FLinearColor{.8f, .4f, .1f, .9f},
               FLinearColor{.8f, .4f, .1f, .9f}, FLinearColor{.2f, .2f, .2f, .9f},
               FLinearColor{.82f, .82f, .82f, .9f}, FLinearColor{.6f, .3f, .8f, .9f}, FLinearColor{.35f, .0f, .95f, .9f}}},
      Palette{// DUSTLOOP
              convSRGB(255, 0, 0, 255), convSRGB(23, 28, 38, 255),
              {convSRGB(128, 128, 128, 255), convSRGB(233, 172, 4, 255),
               convSRGB(233, 215, 4, 255), convSRGB(54, 179, 126, 255),
               convSRGB(255, 93, 93, 255), convSRGB(0, 105, 182, 255),
               convSRGB(0, 105, 182, 255), convSRGB(128, 128, 128, 255),
               convSRGB(213, 216, 222, 255), convSRGB(190, 130, 235, 255), convSRGB(104, 0, 204, 255)}},
      Palette{// COLORBLIND
              convSRGB(0, 114, 178, 255), convSRGB(23, 28, 38, 255),
              {convSRGB(100, 100, 100, 255), convSRGB(230, 159, 0, 255),
               convSRGB(240, 228, 66, 255), convSRGB(0, 158, 115, 255),
               convSRGB(0, 114, 178, 255), convSRGB(86, 180, 233, 255),
               convSRGB(86, 180, 233, 255), convSRGB(100, 100, 100, 255),
               convSRGB(225, 225, 225, 255), convSRGB(204, 121, 167, 255), convSRGB(213, 94, 0, 255)}},
  };

  const wchar_t* pageLabel(MenuPage page) {
    switch (page) {
      case MenuPage::Root:          return L"-- MENU --";
      case MenuPage::FrameBar:      return L"-- FRAME BAR --";
      case MenuPage::Hitboxes:      return L"-- HITBOXES --";
      case MenuPage::TimingInput:   return L"-- TRAINING --";
      case MenuPage::Tension:       return L"-- METERS --";
      case MenuPage::Layout:        return L"-- APPEARANCE --";
      case MenuPage::LayoutBar:     return L"-- FRAME BAR --";
      case MenuPage::LayoutTension: return L"-- TENSION BOX --";
      case MenuPage::LayoutDetail:  return L"-- DETAIL PANEL --";
      case MenuPage::LayoutMenu:    return L"-- MOD MENU --";
      case MenuPage::Recordings:    return L"-- RECORDINGS --";
      case MenuPage::Keybinds:      return L"-- CONTROLS --";
      case MenuPage::Takeover:      return L"-- TAKEOVER --";
      case MenuPage::Timeline:      return L"-- TIMELINE --";
      case MenuPage::ComboTrials:   return L"-- COMBO TRIALS --";
      case MenuPage::ComboSearch:   return L"-- COMBO SEARCH --";
    }
    return L"-- MENU --";
  }

  // Row order, section headings and actions share one definition for mouse,
  // keyboard/controller navigation and both menu renderers. Config IDs stay put.
  enum class SettingsAction { None, ResetWindows, PickColor, PickFont, ResetFont, TakeoverToggle, CopyDiagnostics, Notice, TrainingVersion, LayoutUndo, LayoutRedo, Group, ResetSection, ResetPosition, Legend, KeyPresets };
  ULONGLONG g_diag_copied_at = 0;
  ULONGLONG g_diag_failed_at = 0;

  size_t diagFind(const std::string& line, const char* what) {
    const size_t n = strlen(what);
    for (size_t i = 0; i + n <= line.size(); i++)
      if (_strnicmp(line.c_str() + i, what, n) == 0) return i;
    return std::string::npos;
  }

  std::vector<std::string> diagLines(const std::filesystem::path& file) {
    std::vector<std::string> lines;
    std::ifstream in(file, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      lines.push_back(std::move(line));
    }
    return lines;
  }

  std::string diagSettings() {
    std::string out;
    for (const std::string& line : diagLines(Settings::CONFIG_PATH)) {
      const size_t eq = line.find('=');
      if (eq == std::string::npos) continue;
      const std::string value = line.substr(eq + 1);
      const bool number = !value.empty() && value.find_first_not_of("0123456789.-+eE ") == std::string::npos;
      out += line.substr(0, eq + 1) + (number ? value : std::string(value.empty() ? "" : "(set)")) + "\n";
    }
    return out;
  }

  struct DiagText {
    std::vector<std::string> head, tail;
    bool whole = true;
  };

  DiagText diagRead(const std::filesystem::path& file) {
    DiagText text;
    std::ifstream in(file, std::ios::binary);
    if (!in) return text;
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    const std::streamoff kTail = 512 * 1024, kHead = 64 * 1024;
    auto lines = [&](std::streamoff from, std::streamoff count, bool cut_first, bool cut_last) {
      std::string buf(static_cast<size_t>(count), '\0');
      in.clear();
      in.seekg(from);
      in.read(buf.data(), count);
      buf.resize(static_cast<size_t>(in.gcount()));
      std::vector<std::string> out;
      for (size_t at = 0; at < buf.size();) {
        const size_t end = buf.find('\n', at);
        if (end == std::string::npos) {
          if (!cut_last) out.push_back(buf.substr(at));
          break;
        }
        out.push_back(buf.substr(at, end - at));
        at = end + 1;
      }
      if (cut_first && !out.empty()) out.erase(out.begin());
      for (std::string& line : out)
        if (!line.empty() && line.back() == '\r') line.pop_back();
      return out;
    };
    if (size <= 0) return text;
    if (size <= kTail) {
      text.tail = lines(0, size, false, false);
      return text;
    }
    text.whole = false;
    text.head = lines(0, kHead, false, true);
    text.tail = lines(size - kTail, kTail, true, false);
    return text;
  }

  bool diagScrub(std::string& line, size_t& named, size_t& effects) {
    line.erase(std::remove(line.begin(), line.end(), '\0'), line.end());
    static const char* const kNamesFiles[] = {".stpl", ".bbs", ".ttf", ".otf", ".slpn", ".png", ".bmp", ".tif", ".txt", "palette", "share:", "exported", "imported", "label"};
    if (diagFind(line, " emitter ") != std::string::npos && diagFind(line, " takes ") != std::string::npos) {
      effects++;
      return false;
    }
    if (std::any_of(std::begin(kNamesFiles), std::end(kNamesFiles), [&](const char* w) { return diagFind(line, w) != std::string::npos; }) ||
        (diagFind(line, ".pak") != std::string::npos && diagFind(line, "| bake:") == std::string::npos)) {
      named++;
      return false;
    }
    static const char* const kKnownModules[] = {"main.dll", "UE4SS.dll", "GGST-Win64-Shipping.exe", "RED-Win64-Shipping.exe", "ntdll.dll", "KERNELBASE.dll",
                                                "kernel32.dll", "ucrtbase.dll", "VCRUNTIME140.dll", "d3d11.dll", "dxgi.dll", "user32.dll"};
    for (const char* ext : {".dll", ".exe"})
      for (size_t at = diagFind(line, ext); at != std::string::npos;) {
        size_t from = line.find_last_of(" \t(|", at);
        from = from == std::string::npos ? 0 : from + 1;
        const std::string name = line.substr(from, at + 4 - from);
        size_t next = at + 4;
        if (std::none_of(std::begin(kKnownModules), std::end(kKnownModules), [&](const char* k) { return _stricmp(name.c_str(), k) == 0; })) {
          from = 0;
          for (const char* before : {" at ", " from ", " and ", " in ", ", ", "| "})
            if (const size_t found = line.rfind(before, at); found != std::string::npos) from = (std::max)(from, found + strlen(before));
          line.replace(from, at + 4 - from, "(another module)");
          next = from + 16;
        }
        const size_t more = next < line.size() ? diagFind(line.substr(next), ext) : std::string::npos;
        at = more == std::string::npos ? more : next + more;
      }
    for (size_t at = 0; at + 2 < line.size(); at++)
      if (std::isalpha(static_cast<unsigned char>(line[at])) && line[at + 1] == ':' && (line[at + 2] == '\\' || line[at + 2] == '/') &&
          (at == 0 || !std::isalnum(static_cast<unsigned char>(line[at - 1])))) {
        line = line.substr(0, at) + "(a path)";
        break;
      }
    for (const char* users : {"\\users\\", "/users/"})
      if (const size_t at = diagFind(line, users); at != std::string::npos) line = line.substr(0, at) + "(a path)";
    for (const char* mods : {"~mods/", "~mods\\"})
      if (const size_t at = diagFind(line, mods); at != std::string::npos) line = line.substr(0, at + 6) + "(a mod)";
    if (line.size() > 300) line = line.substr(0, 300) + "...";
    return true;
  }

  std::string diagLog(const std::filesystem::path& file, size_t first, size_t last) {
    DiagText text = diagRead(file);
    size_t named = 0, effects = 0;
    for (std::vector<std::string>* part : {&text.head, &text.tail})
      part->erase(std::remove_if(part->begin(), part->end(), [&](std::string& line) { return !diagScrub(line, named, effects); }), part->end());
    std::string out;
    auto add = [&](const std::vector<std::string>& lines, size_t from, size_t to) {
      for (size_t i = from; i < to && i < lines.size(); i++) out += lines[i] + "\n";
    };
    const size_t tail_from = text.tail.size() > last ? text.tail.size() - last : 0;
    if (text.whole && text.tail.size() <= first + last) {
      add(text.tail, 0, text.tail.size());
    } else {
      add(text.whole ? text.tail : text.head, 0, first);
      out += first ? "(lines in between skipped)\n" : "(earlier lines skipped)\n";
      add(text.tail, tail_from, text.tail.size());
    }
    if (out.empty()) out = "(no log)\n";
    if (named || effects) out += "(left out: " + std::to_string(named) + " lines that name files, " + std::to_string(effects) + " effect color lines)\n";
    return out;
  }

  bool copyDiagnostics() {
    const std::string text = std::string("StriveLabs ") + update_check::kVersion + "\n\n-- settings --\n" + diagSettings() + "\n-- this run's log --\n" +
                             diagLog(Settings::WORKING_DIRECTORY / "combo_log.txt", 60, 150) + "\n-- the run before --\n" +
                             diagLog(Settings::WORKING_DIRECTORY / "combo_log.1.txt", 0, 60);
    UINT page = CP_UTF8;
    int count = MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (count <= 0) {
      page = CP_ACP;
      count = MultiByteToWideChar(page, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    }
    if (count <= 0 || !OpenClipboard(nullptr)) return false;
    bool ok = false;
    if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (static_cast<size_t>(count) + 1) * sizeof(wchar_t))) {
      if (auto* to = static_cast<wchar_t*>(GlobalLock(mem))) {
        MultiByteToWideChar(page, 0, text.data(), static_cast<int>(text.size()), to, count);
        to[count] = 0;
        GlobalUnlock(mem);
        EmptyClipboard();
        ok = SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
      }
      if (!ok) GlobalFree(mem);
    }
    CloseClipboard();
    return ok;
  }
  struct SettingsRowDef {
    const wchar_t* section = L"";
    const wchar_t* label = L"";
    SettingsEntry* setting = nullptr;
    FloatSetting* number = nullptr;
    SettingsAction action = SettingsAction::None;
    int capture = -1;  // stable binds::Action or GAME_BASE + GameAction ID
    unsigned id = 0;
    const char* group = "";
    const char* keywords = "";
    imgui_overlay::Window window = imgui_overlay::Window::FrameBar;
    MinimumWallDamageSetting* wall_damage = nullptr;
    bool wall_mode = false;
  };

  constexpr binds::Action TAKEOVER_HOTKEYS[] = {binds::SAVE, binds::TAKEOVER_P1, binds::TAKEOVER_P2, binds::LOAD};

  bool isTakeoverHotkey(int action) {
    return std::find(std::begin(TAKEOVER_HOTKEYS), std::end(TAKEOVER_HOTKEYS), action) != std::end(TAKEOVER_HOTKEYS);
  }

  // Keep the legacy HUD renderer usable if the ImGui overlay cannot start.
  std::vector<SettingsRowDef> hudSettingsRows(MenuPage page) {
    using namespace Settings;
    if (page == MenuPage::FrameBar) {
      std::vector<SettingsRowDef> rows = {
        {L"", L"Show", &FRAMEBAR},
        {L"", L"Dash frames", &SHOW_DASH_FRAMES},
        {L"", L"Crossups", &CROSSUP_ENABLED},
        {L"", L"Rows", &BAR_ROWS},
        {L"Folding", L"Fold after", &BAR_FOLD_AFTER},
        {L"", L"Unfold last frames", &BAR_UNFOLD},
        {L"Appearance", L"Color scheme", &COLOR_SCHEME},
        {L"", L"Fade effect", &FADE},
        {L"", L"Segment borders", &DELIM},
        {L"", L"Position", &BAR_POSITION},
      };
      if (BAR_POSITION.value == 0) rows.push_back({L"", L"X position (screen ratio)", nullptr, &BAR_CENTER_X_RATIO});
      rows.push_back({L"", L"Y position (screen ratio)", nullptr, &BAR_CENTER_Y_RATIO});
      return rows;
    }
    if (page == MenuPage::Hitboxes)
      return {{L"", L"Hitboxes", &HITBOXES}};
    if (page == MenuPage::TimingInput) {
      std::vector<SettingsRowDef> rows = {{L"", L"Input delay", &INPUT_DELAY},
                                          {L"", L"Slow motion", &DELAY_AMOUNT},
                                          {L"Battle version", L"Training runs on", nullptr, nullptr, SettingsAction::TrainingVersion},
                                          {L"", L"Fighters with edits keep today's script", &EDITS_KEEP_TODAY},
                                          {L"Rules from older versions", L"Hurtboxes when hit or blocking", &OLD_HURTBOXES},
                                          {L"", L"R.I.S.C. rules", &OLD_RISC_DAMAGE}};
      for (int side = 0; side < 2; ++side) {
        auto* entry = &MINIMUM_WALL_DAMAGE[side];
        rows.push_back({.section = side ? L"" : L"Minimum wall damage",
                        .label = side ? L"P2" : L"P1", .wall_damage = entry, .wall_mode = true});
        if (entry->mode() == 1)
          rows.push_back({.label = side ? L"P2 minimum" : L"P1 minimum", .wall_damage = entry});
      }
      return rows;
    }
    if (page == MenuPage::Tension) {
      std::vector<SettingsRowDef> rows = {
        {L"", L"Show", &TENSION_ENABLED},
        {L"", L"Tension", &TENSION_CURRENT},
        {L"", L"Tension gain", &TENSION_GAIN},
        {L"", L"Tension advantage", &TENSION_ADVANTAGE},
        {L"", L"Tension advantage change", &TENSION_ADV_CHANGE},
        {L"", L"Tension pulse", &TENSION_PULSE},
        {L"", L"Tension penalty", &TENSION_PENALTY},
        {L"", L"Burst", &TENSION_BURST},
        {L"", L"Wall damage", &WALL_DAMAGE},
        {L"Appearance", L"Meters windows", &METERS_SPLIT},
        {L"", L"Side", &TENSION_SIDE},
        {L"", L"Position", &METERS_SNAP},
        {L"", L"Decimal places", &METERS_DECIMALS},
      };
      return rows;
    }
    if (page == MenuPage::Timeline) {
      std::vector<SettingsRowDef> rows = {{L"Settings", L"Timeline window", &TIMELINE_ON}, {L"Experimental", L"Run on replay startup", &TIMELINE_REPLAY}};
      return rows;
    }
    if (page == MenuPage::Keybinds || page == MenuPage::Takeover) {
      std::vector<SettingsRowDef> rows;
      auto hotkey = [&](int action) {
        SettingsRowDef row; row.label = binds::LABELS[action]; row.capture = action;
        rows.push_back(row);
      };
      if (page == MenuPage::Keybinds) {
        static const struct { const wchar_t* section; int action; } CONTROLS[] = {
          {L"Menu", binds::MENU}, {L"", binds::UP}, {L"", binds::DOWN}, {L"", binds::LEFT}, {L"", binds::RIGHT},
          {L"Show and hide", binds::FRAMEBAR}, {L"", binds::HITBOXES}, {L"", binds::ONLINE_VERSION}, {L"", binds::HIDE_HUD},
          {L"Pause the whole game", binds::PAUSE}, {L"", binds::ADVANCE},
          {L"Timeline (replays)", binds::TICK_BACK}, {L"", binds::TICK_FORWARD},
          {L"Hold the fight (training and replays)", binds::BOX_PAUSE}, {L"", binds::BOX_STEP}, {L"", binds::STEP_BACK},
          {L"Rewind and takeover", binds::SAVE}, {L"", binds::LOAD}, {L"", binds::TAKEOVER_P1}, {L"", binds::TAKEOVER_P2},
          {L"Training", binds::TRAINING_RECORD}, {L"", binds::TRAINING_PLAYBACK}, {L"", binds::TRAINING_RESET},
          {L"", binds::FREE_CAMERA}, {L"", binds::COLOR_EDITOR}, {L"", binds::BOX_EDITOR}, {L"", binds::RELOAD_SCRIPT},
        };
        const wchar_t* section = L"";
        for (const auto& c : CONTROLS) {
          if (c.section[0]) section = c.section;
          const bool timeline_only = c.action == binds::STEP_BACK || c.action == binds::TICK_BACK || c.action == binds::TICK_FORWARD;
          if (timeline_only && !replayTimelineOn()) continue;
          hotkey(c.action);
          rows.back().section = section;
          section = L"";
        }
        hotkey(binds::FREE_CAMERA_WIDER);
        rows.back().section = L"Free camera";
        hotkey(binds::FREE_CAMERA_NARROWER);
        for(int a=binds::PRESET_NEXT;a<binds::ROW_COUNT;++a)hotkey(a);
        for(const auto& x:binds::extras)if(x.group!=binds::Group::Animation && x.group!=binds::Group::Colors && x.group!=binds::Group::Script)hotkey(x.id);
        rows.push_back({L"", L"Field of view", nullptr, &FREE_CAMERA_FOV});
      } else {
        rows.push_back({L"Rewind", L"Playback delay", nullptr, &REWIND_DELAY_SECONDS});
        rows.push_back({L"", L"Replay assist", nullptr, &REPLAY_ASSIST_SECONDS});
        const auto hotkeysBegin = rows.size();
        for (int action : TAKEOVER_HOTKEYS) hotkey(action);
        rows[hotkeysBegin].section = L"Hotkeys";
        rows.push_back({L"Takeover buttons", L"Use custom buttons", nullptr, nullptr, SettingsAction::TakeoverToggle});
        for (int action = 0; action < binds::G_COUNT; action++) {
          SettingsRowDef row; row.label = binds::G_LABELS[action]; row.capture = binds::GAME_BASE + action;
          rows.push_back(row);
        }
      }
      return rows;
    }
    return {};
  }

  bool isSettingsPage(MenuPage page) {
    return page == MenuPage::FrameBar || page == MenuPage::Hitboxes ||
           page == MenuPage::TimingInput || page == MenuPage::Tension ||
           page == MenuPage::Timeline || page == MenuPage::Keybinds || page == MenuPage::Takeover ||
           (page == MenuPage::Layout && imgui_overlay::running());
  }

  const char* pageTip(MenuPage page) {
    switch (page) {
      case MenuPage::Layout:      return "How the menu and the overlay windows look: colors, font, size and window frames.";
      case MenuPage::Keybinds:    return "Choose Key or Pad. Left edits a key, Right edits a controller button. Backspace clears just the selected binding.";
      case MenuPage::FrameBar:    return "The frame bar: startup, active and recovery as you play. Folded cells show how many frames they hold.";
      case MenuPage::Hitboxes:    return "Hitboxes and hurtboxes drawn on the fighters.";
      case MenuPage::Tension:     return "The meters window (tension, burst, wall damage) and the damage panel windows.";
      case MenuPage::Recordings:  return "Play Mixtree recordings, share five slots as a profile or stream a single TXT to the dummy.";
      case MenuPage::Takeover:    return "Replay takeover: jump into either side of a replay, with a rewind point to go back to.";
      case MenuPage::Timeline:    return "A small window with rewind, pause, frame step and record.";
      case MenuPage::TimingInput: return "Input delay for training, slow motion for training and replays, and the battle version window.";
      case MenuPage::ComboTrials: return "Try a combo you saved or downloaded in Combo Maker. Training starts where the combo starts.";
      case MenuPage::ComboSearch: return "Find Combo Maker combos online for the character you're playing and keep them for Combo Trials.";
      default: return "";
    }
  }

  const char* bindTip(int action) {
    if(action>=binds::LEGACY_COUNT && action<binds::COUNT)return binds::extras[action-binds::LEGACY_COUNT].tip;
    if(action==binds::PRESET_NEXT)return "Switch to the next layout with the menu open or closed. This binding works in every preset.";
    if(action==binds::PRESET_PREVIOUS)return "Switch to the previous layout. The list wraps at the first preset.";
    if(action==binds::PRESET_LAST)return "Alternate between the two layouts you most recently used. This shortcut works across presets.";
    if(action==binds::PRESET_DIRECT)return "Assign a shortcut for the active preset. Use that shortcut from any other layout to return here. It follows the preset when renamed.";
    switch (action) {
      case binds::FRAMEBAR:          return "Shows or hides the frame bar.";
      case binds::HITBOXES:          return "Shows or hides hitboxes and hurtboxes.";
      case binds::PAUSE:             return "In training, with the fight held or Script & boxes or the color editor open, it holds the fight or lets it go, like Hold fight. Otherwise it freezes the whole game, drawing included. With the free camera on in training, only the fight stops. Press again to go on.";
      case binds::ADVANCE:           return "While frozen with Pause, goes one frame forward. In training, with the fight held or Script & boxes or the color editor open, it steps the held fight one frame, like Step forward one frame. Hold it to keep stepping.";
      case binds::MENU:              return "Opens and closes this menu.";
      case binds::SAVE:              return "Sets the rewind point at this frame, in training or a replay.";
      case binds::TAKEOVER_P1:       return "In a replay, asks to take over P1. Press again for yes. Later it asks to stop and goes back to the rewind point.";
      case binds::TAKEOVER_P2:       return "In a replay, asks to take over P2. Press again for yes. Later it asks to stop and goes back to the rewind point.";
      case binds::LOAD:              return "Goes back to your rewind point.";
      case binds::UP:                return "Moves up in this menu.";
      case binds::DOWN:              return "Moves down in this menu.";
      case binds::LEFT:              return "Goes back, or changes a value down.";
      case binds::RIGHT:             return "Selects, or changes a value up.";
      case binds::TRAINING_RECORD:   return "The game's own Record button for the dummy, on a key or pad button of your choice.";
      case binds::TRAINING_PLAYBACK: return "Plays the training dummy. In Mixtree recordings, each press makes a fresh weighted choice.";
      case binds::TRAINING_RESET:    return "The game's own Reset Position, on a key or pad button of your choice.";
      case binds::ONLINE_VERSION:    return "Opens or closes StriveLabs Online: the battle version for Park and room matches. Not in training or replays.";
      case binds::BOX_PAUSE:         return "Training and replays: holds the fight but keeps the game drawing, so the mouse and the editors still work. With the free camera on, this is what lets the keyboard move it (WASD, Q/E, R, arrows). Press again to let it go.";
      case binds::BOX_STEP:          return "Training and replays: with the fight held by Hold fight, goes one frame forward. Hold it to keep stepping.";
      case binds::STEP_BACK:         return "Replays: goes one frame back and holds the fight there. Hold it to keep stepping back.";
      case binds::TICK_BACK:         return "Replays: jumps back to the previous mark on the Timeline (the marks are one second apart) and holds the fight there.";
      case binds::TICK_FORWARD:      return "Replays: jumps forward to the next mark on the Timeline (the marks are one second apart) and holds the fight there.";
      case binds::FREE_CAMERA:       return "Training and replays: a camera you move yourself. In training it works with or without the color editor. The mouse moves it anytime; the keyboard moves it only while the fight is held with Hold fight, or with the color editor open.";
      case binds::COLOR_EDITOR:      return "Training: opens and closes the color editor.";
      case binds::BOX_EDITOR:        return "Training: opens and closes Script & boxes (each fighter's move, boxes and script).";
      case binds::RELOAD_SCRIPT:     return "Script & boxes: loads every move and shared routine that came from a .bbs file again, after you changed the files outside the game.";
      case binds::FREE_CAMERA_WIDER:  return "With the free camera on: widens its view by 5 degrees. Hold it to keep going. Sets Field of view below.";
      case binds::FREE_CAMERA_NARROWER: return "With the free camera on: narrows its view by 5 degrees, like zooming in. Hold it to keep going. Sets Field of view below.";
      case binds::HIDE_HUD:          return "Hides the game's own HUD and every StriveLabs window and overlay, for screenshots and recording. Press it again to bring them back. Hitboxes keep their own key.\nAn option on the Appearance page keeps the editor panels usable while it is on.";
      default: return "";
    }
  }

  const char* rowTip(const SettingsRowDef& def) {
    static const struct { const char* id; const char* tip; } tips[] = {
      {"framebar", "Shows the frame bar in training and replays."},
      {"show_dash", "Gives dash frames their own color. Off, they look like standing still."},
      {"crossup_enabled", "Marks the frame where the players switch sides."},
      {"framebar_rows", "Which player's row the bar shows."},
      {"framebar_position", "Free to drag, or kept horizontally centered on screen at the height you choose. Recenters after dragging or resizing."},
      {"framebar_fold_after", "When both players stay in one state longer than this, it folds into one cell with its length. Active frames never fold."},
      {"framebar_compact", "Folds stretches over 2 frames: one number per cell, lengths on brackets, the punish window in green."},
      {"framebar_blocks", "Joins each stretch's cells into one block, or keeps them as separate cells."},
      {"framebar_perfect", "Marks a move that came out on the first frame it could."},
      {"framebar_hits", "Marks the active frame a move connected on."},
      {"framebar_gaps", "Numbers the free frames between two stuns."},
      {"framebar_countdown", "Draws the stun or recovery still to come as outlined cells, with a blue line where it ends."},
      {"input_bar", "A row of inputs under each player's bar row, for both players or one."},
      {"framebar_unfold", "Keeps the last frames of a folded stretch as cells, so its end lines up with the other player."},
      {"framebar_unfold_recovery", "Keeps those last frames only on stretches where a player is recovering."},
      {"color_scheme", "The colors of the bar's states. A legend shows under the settings when the menu is tall enough."},
      {"fade", "Each frame of a stretch is drawn a little darker than the one before."},
      {"delim", "Draws a line where one state ends and the next begins."},
      {"ui_timeline_bg", "Set the Timeline background opacity. Playback buttons and labels stay readable."},
      {"ui_scale_version", "Scale the battle version window and its text."},
      {"ui_scale_damage", "Scale the damage panels and their text."},
      {"ui_bar_bg", "How dark the frame bar's background is."},
      {"ui_scale_bar", "The size of the frame bar window."},
      {"ui_bar_text", "The size of the numbers on the frame bar, without changing the bar itself."},
      {"framebar_knockdown", "Marks a knockdown on the bar: a line under the frames where a hit on the ground still connects (OTG), and a pale block while the fighter can't be hit."},
      {"hitboxes", "Draws hitboxes and hurtboxes on the fighters in training and replays."},
      {"delay_amount", "Holds every fight frame this long before it runs, in training and replays. The fight plays slower."},
      {"input_delay_frames", "Your own inputs reach your fighter this many frames late, in training. For practicing with online delay."},
      {"battle_version_shown", "A small window naming the battle version the fight is running on."},
      {"edits_keep_today", "On an older battle version, a fighter you have Script & boxes edits loaded for keeps today's script and box files, so every edit fits. Rules, the shared script and the other fighter are the old version's. Load the edits, then reload training."},
      {"hide_hud_keeps_editors", "With the Hide all HUD key on, the Color editor and Script & boxes stay usable (with every window they open), so you can edit on a clean screen. Open them with their own keys. The frame bar, meters, damage window, timeline and this menu stay hidden. Disabled: the key hides every StriveLabs window too."},
      {"old_hurtboxes", "Ver. 4.09 gives every character its own hurtboxes back while it is hit or blocks, as before 5.00. Training only, on the current battle version. Dashes keep today's."},
      {"old_risc_damage", "Ver. 4.09 brings back the damage bonus on the counter hit itself: 10%, or 20% when it lands on a full R.I.S.C. gauge, as before 5.00. Ver. 4.06 also brings back R.I.S.C. as before 4.07: the gauge is the combo scaling itself, each hit burns a quarter of it, and attacks build it at the old rate. Training only, on the current battle version."},
      {"ui_version_bg", "How dark the battle version window's background is."},
      {"tension_enabled", "Shows the meters window."},
      {"tension_current", "A line with the tension each side has."},
      {"tension_gain", "Tension each side gained since the round started or the last position reset."},
      {"tension_advantage", "A line with P1's tension gain minus P2's."},
      {"tension_adv_change", "The last change in tension advantage. It stays until the advantage changes again."},
      {"tension_pulse", "A line with each side's tension pulse."},
      {"tension_penalty", "A line with each side's tension penalty."},
      {"tension_burst", "A line with each side's burst."},
      {"wall_damage", "A line with each side's wall damage."},
      {"meters_windows", "One meters window for both players, or one for each."},
      {"tension_side", "Moves the meters window left or right. On the frame bar it picks the bar's end. Not used with P1 and P2 windows."},
      {"meters_snap", "Free to drag, kept on top of the frame bar, or kept under the damage panel."},
      {"meters_decimals", "How many decimals the meter numbers show."},
      {"ui_scale_meters", "Scale the meters window and its text."},
      {"ui_overlay_bg", "How dark the meters window's background is."},
      {"ui_damage_bg", "How dark the damage window's background is."},
      {"ui_note_bg", "How dark the box behind on-screen messages is (reloads, rewind points, prompts)."},
      {"damage_panel", "The game's training damage panel in a window of its own, for P1, P2 or both."},
      {"damage_hide_game", "Hides the game's damage panel for the sides shown above. Only with Position on Free."},
      {"damage_position", "Free: the mod's own window. Game's spot: no extra window, the game's panel stays and Meters can sit under it."},
      {"timeline_on", "Shows the timeline window: rewind, pause, frame step and record."},
      {"timeline_replay_startup", "Yes: every replay starts with the timeline window open and its jumps on, whatever Timeline window says. Closing the window hides it for that replay. Changes count from the next replay."},
      {"ui_scale_timeline", "The size of the timeline window."},
      {"rewind_delay_seconds", "After Rewind, the fight stays paused this long. Training and replays. Not used with Replay Assist."},
      {"free_camera_fov", "The free camera's field of view, in degrees across the screen. Game's own keeps the view the game had when the camera was turned on."},
      {"replay_assist_seconds", "While taking over, Rewind goes back at least this much earlier. The replay plays both sides, then hands you control."},
      {"status_line", "Shows Training, whether a mix is ready, playing or finished, the rewind point, Replay Assist and who you're taking over."},
      {"status_bg_opacity", "How dark the status line's background is."},
      {"status_text_size", "The size of the status line's text."},
      {"ui_accent", "The menu's highlight color."},
      {"ui_theme", "Select the theme name to browse 48 ImThemes designs. Left and Right switch instantly. Choose StriveLabs to restore your original look."},
      {"ui_theme_accent", "Theme uses the designer's accent. Choose a color to override it without changing your original StriveLabs accent."},
      {"ui_window_spacing", "Compact uses less space around controls and keeps text the same size. Standard restores the usual spacing."},
      {"ui_opacity", "How see-through the menu's background is."},
      {"ui_scale", "The size of this menu."},
      {"ui_hide_window_decorations", "Menu closed: hides the overlay windows' title and background. A window's own Title or Background setting wins."},
    };
    if (def.capture >= binds::GAME_BASE) return "Your button for this during takeover, with Use custom buttons on.";
    if (def.capture >= 0) return bindTip(def.capture);
    switch (def.action) {
      case SettingsAction::ResetWindows:   return "Puts every window back to its default place and size.";
      case SettingsAction::LayoutUndo:     return "Takes back the last change to a window's place or size, or to a look setting. Up to 20 steps, until the game closes.";
      case SettingsAction::LayoutRedo:     return "Puts back the change Undo took away.";
      case SettingsAction::PickColor:      return "Pick any color for the highlight. Sets Accent color to Custom.";
      case SettingsAction::PickFont:       return "Choose a TTF or OTF for the meters and frame bar. External fonts are copied into StriveLabs_fonts.";
      case SettingsAction::ResetFont:      return "Back to the Barlow font.";
      case SettingsAction::TakeoverToggle: return "During takeover, play with the buttons below. Off, the game's own button setup is used.";
      case SettingsAction::TrainingVersion: return "The battle version training runs on, from the next time it loads. Only versions both characters were in.";
      case SettingsAction::CopyDiagnostics: return "Copies the version, settings and parts of the log to paste into a report. File, folder and mod names are left out.";
      default: break;
    }
    const std::string* id = def.setting ? &def.setting->id_ : def.number ? &def.number->id_ : nullptr;
    if (!id) return "";
    if (id->size() > 6 && id->compare(id->size() - 6, 6, "_title") == 0)
      return "This window's title bar. Default follows Appearance > Hide window frames. Menu open: point at the window to see its frame.";
    if (id->size() > 11 && id->compare(id->size() - 11, 11, "_background") == 0)
      return "This window's background. Default follows Appearance > Hide window frames. Menu open: point at the window to see its frame.";
    for (const auto& t : tips) if (*id == t.id) return t.tip;
    return "";
  }

  size_t rootIndexForPage(MenuPage page);
  std::string clean(const wchar_t* w);
  #include "menu/keybind_presets.inc"
  #include "menu/settings_pages.inc"
  void layoutMark();
  #include "menu/settings_controls.inc"
  #include "menu/settings_search.inc"

  size_t rowCountForPage(MenuPage page) {
    switch (page) {
      case MenuPage::Root: return ROOT_PAGE_COUNT;
      case MenuPage::FrameBar:
      case MenuPage::Hitboxes:
      case MenuPage::TimingInput:
      case MenuPage::Tension:
      case MenuPage::Timeline:
      case MenuPage::Keybinds:
      case MenuPage::Takeover:
        return settingsRowsForPage(page).size() + 1;
      case MenuPage::Layout:        return imgui_overlay::running() ? settingsRowsForPage(page).size() + 1 : LAYOUT_SUB_COUNT + 2;
      case MenuPage::LayoutBar:     return LAYOUT_BAR_ROW_COUNT + 1;
      case MenuPage::LayoutTension: return LAYOUT_TENSION_ROW_COUNT + 1;
      case MenuPage::LayoutDetail:  return LAYOUT_DETAIL_ROW_COUNT + 1;
      case MenuPage::LayoutMenu:    return LAYOUT_MENU_ROW_COUNT + 1;
      case MenuPage::Recordings:    return visibleRecordingRows() + 1;
      case MenuPage::ComboTrials:   return trialRows().size() + 1;
      case MenuPage::ComboSearch:
        if (g_detail >= 0 && g_detail < static_cast<int>(combo_online::results().size()))
          return 1 + kDetailActions + detailLines(combo_online::results()[static_cast<size_t>(g_detail)]).size();
        return combo_online::results().size() + 1 + onlineHead();
    }
    return ROOT_PAGE_COUNT;
  }

  size_t rootIndexForPage(MenuPage page) {
    for (size_t i = 0; i < ROOT_PAGE_COUNT; i++) {
      if (ROOT_PAGES[i].page == page) return i;
    }
    return 0;
  }

  // Headings belong to the following control and do not consume a cursor index.
  const wchar_t* sectionForRow(MenuPage page, size_t row) {
    if (isSettingsPage(page)) {
      const auto rows = settingsRowsForPage(page);
      return row < rows.size() ? rows[row].section : L"";
    }
    return L"";
  }

  constexpr double DESC_LINE_H  = 26.0;
  constexpr double DESC_SCALE   = 1.05;
  constexpr double DESC_LINES   = 2.0; // description line + disclaimer line
  constexpr double DESC_BLOCK_H = DESC_LINES * DESC_LINE_H + 10.0; // +padding below

  constexpr double CREDIT_LINE_H = 28.0; // extra height reserved for the WistfulHopes credit footer

  // Bottom-right logo watermark, drawn inside the panel under the text.
  constexpr int LOGO_SIZE = 320;
  constexpr int LOGO_PAD = 12;
  constexpr float LOGO_OPACITY = 0.70f;
  Unreal::UObject* g_logo = nullptr;
  bool g_logo_tried = false;
  // Loads ue4ss/StriveLabs_logo.png once through the engine's own PNG importer and roots it against GC.
  Unreal::UObject* logoTexture(Unreal::UObject* world_context) {
    if (g_logo || g_logo_tried || !world_context) return g_logo;
    g_logo_tried = true;
    auto* lib = UObjectGlobals::StaticFindObject<Unreal::UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__KismetRenderingLibrary"));
    if (!lib) return nullptr;
    static auto fn_name = Unreal::FName(STR("ImportFileAsTexture2D"), Unreal::FNAME_Add);
    auto* fn = lib->GetFunctionByNameInChain(fn_name);
    if (!fn) return nullptr;
    struct { Unreal::UObject* WorldContextObject; Unreal::FString Filename; Unreal::UObject* ReturnValue; } params{
        world_context, Unreal::FString((Settings::WORKING_DIRECTORY / "StriveLabs_logo.png").wstring().c_str()), nullptr};
    lib->ProcessEvent(fn, &params);
    if (params.ReturnValue) {
      // Root it against GC. The shipped UE4SS.dll exports UObject::SetRootSet as a function, while the
      // headers we build against inline it through FUObjectArray::IndexToObject, which that dll does not
      // export. Resolve the export by name so the mod loads on the shipped UE4SS.
      using SetRootSetFn = void (*)(Unreal::UObject*);
      static auto set_root = reinterpret_cast<SetRootSetFn>(
          GetProcAddress(GetModuleHandleA("UE4SS.dll"), "?SetRootSet@UObject@Unreal@RC@@QEAAXXZ"));
      if (set_root) set_root(params.ReturnValue);
      g_logo = params.ReturnValue;
    }
    return g_logo;
  }

  double computePageHeight(MenuPage page) {
    double base = PANEL_PADDING_TOP + PANEL_PADDING_BOTTOM + OPTION_HEIGHT + TITLE_BOTTOM_MARGIN +
                  HEADER_HEIGHT + OPTION_SPACING;
    if (page == MenuPage::Root) {
      return base + ROOT_PAGE_COUNT * (OPTION_HEIGHT + OPTION_SPACING) - OPTION_SPACING + CREDIT_LINE_H;
    }
    const size_t row_count = rowCountForPage(page);
    double headings = 0;
    for (size_t i = 1; i < row_count; i++)
      if (*sectionForRow(page, i - 1)) headings += HEADER_HEIGHT + OPTION_SPACING;
    return base + row_count * (OPTION_HEIGHT + OPTION_SPACING) - OPTION_SPACING + headings;
  }
}

size_t rotateVal(size_t val, bool positive, size_t max) {
  if (positive)      return (val + 1) % max;
  else if (val == 0) return max - 1;
  else               return val - 1;
}

void ModMenu::changeSetting(size_t idx, bool right) {
  auto &setting = Settings::settings[idx];
  setting->value = rotateVal(setting->value, right, setting->display.count);
  Settings::saveConfig();
}

int g_picker_seq = 0;  // bumped to open the custom color picker
std::atomic<unsigned long long> g_number_unsaved{0};

void changeLayoutFloat(size_t float_idx, bool right) {
  auto *f = Settings::float_settings[float_idx];
  f->value += right ? f->step : -f->step;
  f->value = std::max(f->min_value, std::min(f->max_value, f->value));
  Settings::saveConfig();
}

namespace {
  struct LayoutState {
    std::vector<size_t> s;
    std::vector<double> f;
    std::vector<imgui_overlay::WinLayout> w;
  };
  constexpr size_t kLayoutSteps = 20;
  std::vector<LayoutState> g_lay_undo, g_lay_redo;
  LayoutState g_lay_at;
  bool g_lay_have = false;
  unsigned long long g_lay_settle = 0, g_lay_pushed = 0;

  bool layoutCovers(const SettingsEntry* e) {
    using namespace Settings;
    return e != &FRAMEBAR && e != &HITBOXES && e != &PAUSE_TYPE && e != &DELAY_AMOUNT && e != &TIMELINE_ON &&
           e != &TIMELINE_REPLAY && e != &OLD_HURTBOXES && e != &OLD_RISC_DAMAGE && e != &EDITS_KEEP_TODAY && e != &INPUT_DELAY;
  }
  bool layoutCovers(const FloatSetting* f) {
    using namespace Settings;
    return f != &REWIND_DELAY_SECONDS && f != &REPLAY_ASSIST_SECONDS && f != &FREE_CAMERA_FOV;
  }
  void layoutSettings(LayoutState& out) {
    out.s.assign(Settings::settings.size(), 0);
    out.f.assign(Settings::float_settings.size(), 0.0);
    for (size_t i = 0; i < Settings::settings.size(); i++)
      if (layoutCovers(Settings::settings[i])) out.s[i] = Settings::settings[i]->value;
    for (size_t i = 0; i < Settings::float_settings.size(); i++)
      if (layoutCovers(Settings::float_settings[i])) out.f[i] = Settings::float_settings[i]->value;
  }
  bool layoutWindowsDiffer(const std::vector<imgui_overlay::WinLayout>& a, const std::vector<imgui_overlay::WinLayout>& b) {
    for (const auto& x : a)
      for (const auto& y : b) {
        if (x.id != y.id) continue;
        if (x.collapsed != y.collapsed || std::fabs(x.x - y.x) > 0.5f || std::fabs(x.y - y.y) > 0.5f ||
            std::fabs(x.w - y.w) > 0.5f || std::fabs(x.h - y.h) > 0.5f) return true;
        break;
      }
    return false;
  }
  void layoutKeep(std::vector<LayoutState>& to, const LayoutState& st) {
    to.push_back(st);
    if (to.size() > kLayoutSteps) to.erase(to.begin());
  }
  void layoutMark() {
    if (!g_lay_have) return;
    layoutKeep(g_lay_undo, g_lay_at);
    g_lay_redo.clear();
    g_lay_pushed = GetTickCount64();
    g_lay_settle = g_lay_pushed + 400;
  }
  void layoutTick() {
    if (!imgui_overlay::running()) return;
    LayoutState cur;
    bool busy = false, touched = false;
    layoutSettings(cur);
    if (!imgui_overlay::windowLayout(cur.w, busy, touched)) return;
    const unsigned long long now = GetTickCount64();
    if (!g_lay_have) { g_lay_at = std::move(cur); g_lay_have = true; return; }
    if (now < g_lay_settle) { if (!busy) g_lay_at = std::move(cur); return; }
    if (busy) return;
    const bool changed = cur.s != g_lay_at.s || cur.f != g_lay_at.f || (touched && layoutWindowsDiffer(cur.w, g_lay_at.w));
    if (changed) {
      if (g_lay_undo.empty() || now - g_lay_pushed > 500) layoutKeep(g_lay_undo, g_lay_at);
      g_lay_redo.clear();
      g_lay_pushed = now;
    }
    g_lay_at = std::move(cur);
  }
  void layoutStep(bool undo) {
    auto& from = undo ? g_lay_undo : g_lay_redo;
    auto& to = undo ? g_lay_redo : g_lay_undo;
    if (from.empty() || !g_lay_have) return;
    LayoutState cur;
    bool busy = false, touched = false;
    layoutSettings(cur);
    if (!imgui_overlay::windowLayout(cur.w, busy, touched)) cur.w = g_lay_at.w;
    layoutKeep(to, cur);
    const LayoutState st = from.back();
    from.pop_back();
    for (size_t i = 0; i < Settings::settings.size() && i < st.s.size(); i++)
      if (layoutCovers(Settings::settings[i]))
        Settings::settings[i]->value = (std::min)(st.s[i], Settings::settings[i]->display.count - 1);
    for (size_t i = 0; i < Settings::float_settings.size() && i < st.f.size(); i++)
      if (layoutCovers(Settings::float_settings[i])) {
        auto* f = Settings::float_settings[i];
        f->value = std::max(f->min_value, std::min(f->max_value, st.f[i]));
      }
    Settings::saveConfig();
    imgui_overlay::applyWindowLayout(st.w);
    g_lay_at = st;
    g_lay_settle = GetTickCount64() + 400;
    COMBO_LOG(undo ? "layout: undo" : "layout: redo");
  }
}

ModMenu &ModMenu::instance() {
  static ModMenu me;
  return me;
}

ModMenu::~ModMenu() = default;
ModMenu::ModMenu()
: tool(CENTER_X_RATIO, CENTER_Y_RATIO) {
  Settings::readConfig();
  key_presets.load();
  binds::onAssign([](int row,binds::Device device,int code){
    const bool ok=key_presets.assign(row,device,code);
    if(!ok && !key_presets.error.empty())imgui_overlay::note(key_presets.error);
    return ok;
  });
  if (binds::menuUnassigned()) binds::refreshFilter();
}

void changeLayoutFloat(size_t float_idx, bool right);
extern int g_picker_seq;

namespace {
  std::mutex g_view_mutex;
  std::shared_ptr<const MenuView> g_view = std::make_shared<const MenuView>();
  std::vector<MenuClick> g_clicks;
  std::atomic<unsigned> g_popped{0};
  std::atomic<bool> g_menu_minimized{false}, g_menu_restore{false}, g_preset_editing{false};
}

bool ModMenu::takesInput() const { return is_showing && (!g_menu_minimized || binds::capturing >= 0) && !hud_hide::hidden(); }
void ModMenu::setMinimized(bool minimized) { g_menu_minimized = minimized; }
void ModMenu::setPresetEditing(bool active) { g_preset_editing = active; }
void ModMenu::replayStarted() { g_timeline_closed = false; }
bool ModMenu::takeRestore() { return g_menu_restore.exchange(false); }

bool ModMenu::replayTimeline() const { return replayTimelineOn(); }

int ModMenu::takeFileWindow() { return g_file_window_want.exchange(0); }
bool ModMenu::fileWindowOpen() const { return g_file_window_open.load(); }
void ModMenu::setFileWindowOpen(bool open) { g_file_window_open = open; }

std::filesystem::path ModMenu::fileWindowDir(bool font) const { return font ? fontsDir() : Settings::recordingsDir(); }

void ModMenu::fileWindowPick(const std::filesystem::path& file, bool font) {
  std::lock_guard<std::mutex> lock(g_browse_mutex);
  g_browse_pick = file;
  g_browse_font = font;
}

#include "menu/shortcut_dispatch.inc"

void ModMenu::update(PressedKeys data) {
  recording_profiles.tick();
  std::vector<MenuClick> clicks;
  {
    std::lock_guard<std::mutex> lock(g_view_mutex);
    clicks.swap(g_clicks);
  }
  for (const auto& c : clicks)
    if (c.type == MenuClick::Type::BindClear || c.type == MenuClick::Type::BindCancel ||
        c.type == MenuClick::Type::CloseMenu || c.type == MenuClick::Type::Move || (c.type >= MenuClick::Type::TlRewind && c.type != MenuClick::Type::SetNumber) ||
        (binds::capturing < 0 && (is_showing || c.page >= 0))) applyClick(c);
  {
    std::wstring msg;
    if (combo_online::update(msg)) {
      refreshTrials();  // a download is in the kept list now
      g_search_status = msg;
      if (g_search_again) searchOnline();
    }
  }
  applyBrowsePick();
  if (ReplayManager::instance().captureFull()) finishCapture();
  // Capture can finish on the same tick as Close. Persist it even when the
  // last click has already hidden Controls.
  const bool bindsChanged = binds::consumeDirty();
  const bool tipsChanged = Settings::file_tips_dirty.exchange(false);
  if (bindsChanged || tipsChanged) Settings::saveConfig();
  updateInner(data);
  if (bindsChanged || is_showing || !clicks.empty()) key_presets.edited();
  layoutTick();
  buildView();
}

void ModMenu::openSearchResult(unsigned id) {
  if (!id || !settings_search.contains(id)) return;
  const auto page = static_cast<MenuPage>(id >> 16);
  const auto* found = lookupSetting(page, id);
  if (found && *found->group && Settings::setSection(found->group, true))
    g_number_unsaved = GetTickCount64();
  settings_search.clear();
  ++settings_search.reveal;
  current_page = static_cast<size_t>(page);
  cursor_position = found ? restoreFocus(page, id) : (rowCountForPage(page) > 1 ? 1 : 0);
  if (page == MenuPage::Recordings) refreshRecordingFiles();
  if (page == MenuPage::ComboTrials || page == MenuPage::TimingInput) refreshTrials();
}

void ModMenu::updateInner(PressedKeys data) {
  if (data.toggle_framebar) changeSetting(Settings::FRAMEBAR_INDEX);
  if (data.toggle_hitbox)   changeSetting(Settings::HITBOX_INDEX);
  if (data.toggle_menu) {
    g_preset_editing = false;
    reset_review = 0;
    settings_search.clear();
    // Keep the current page and cursor when reopening the menu.
    if (is_showing && g_menu_minimized) g_menu_restore = true;
    else {
      is_showing = !is_showing;
      if (is_showing) { g_menu_restore = true; g_menu_minimized = false; }
    }
  }

  if (!is_showing) return;

  if (binds::capturing >= 0 && g_menu_minimized) binds::cancelCapture();
  if (binds::capturing >= 0) return;  // waiting for a key/button; inputs go to the capture
  if ((g_preset_editing || fileWindowOpen()) && imgui_overlay::running()) return;
  if (g_menu_minimized || !imgui_overlay::running()) {
    if (settings_search.active()) settings_search.clear();
    reset_review = 0;
    if (g_menu_minimized) return;
  }
  if (settings_search.active()) {
    if (data.go_up) settings_search.step(-1);
    if (data.go_down) settings_search.step(1);
    if (data.rotate_left) settings_search.clear();
    else if (data.rotate_right) openSearchResult(settings_search.selection());
    return;
  }
  if (data.go_down || data.go_up) reset_review = 0;

  const auto page = static_cast<MenuPage>(current_page);

  {
    const size_t row_count = rowCountForPage(page);
    // Rows can go away under the cursor (a trial ending, a shorter list).
    if (row_count && static_cast<size_t>(cursor_position) >= row_count) cursor_position = static_cast<int>(row_count - 1);
    if (data.go_up)   cursor_position = static_cast<int>(rotateVal(static_cast<size_t>(cursor_position), false, row_count));
    if (data.go_down) cursor_position = static_cast<int>(rotateVal(static_cast<size_t>(cursor_position), true,  row_count));
  }

  const size_t cp = static_cast<size_t>(cursor_position);
  if (page == MenuPage::Root) {
    if ((data.rotate_left || data.rotate_right) && cp < ROOT_PAGE_COUNT) {
      current_page = static_cast<size_t>(ROOT_PAGES[cp].page);
      // Start on the first setting, not on Back.
      cursor_position = rowCountForPage(static_cast<MenuPage>(current_page)) > 1 ? 1 : 0;
      // Create + scan on entry so the folder exists to drop files into.
      if (static_cast<MenuPage>(current_page) == MenuPage::Recordings)
        refreshRecordingFiles();
      if (static_cast<MenuPage>(current_page) == MenuPage::ComboTrials)
        refreshTrials();
    }
    return;
  }

  if (cp == 0) {
    if (data.rotate_left || data.rotate_right) {
      const MenuPage parent = parentPage(page);
      current_page = static_cast<size_t>(parent);
      if (parent == MenuPage::Layout)
        cursor_position = static_cast<int>(layoutSubIndexForPage(page));
      else
        cursor_position = static_cast<int>(rootIndexForPage(page));
    }
    return;
  }

  const size_t local_idx = cp - 1;
  if (isSettingsPage(page)) {
    if (!(data.rotate_left || data.rotate_right)) return;
    const auto rows = settingsRowsForPage(page);
    if (local_idx >= rows.size()) return;
    const auto& row = rows[local_idx];
    if (row.id != reset_review) reset_review = 0;
    if (*blockedReason(row)) return;
    if (row.action == Action::KeyPresets) {
      key_presets.cycle(data.rotate_right);
      return;
    }
    if (row.action == Action::Group) {
      if (Settings::setSection(row.group, data.rotate_right)) g_number_unsaved = GetTickCount64();
      return;
    }
    if (row.id && (row.action == Action::ResetSection || row.action == Action::ResetWindows)) {
      reviewReset(page, row, data.rotate_left);
      return;
    }
    if (row.action == Action::ResetPosition) {
      layoutMark();
      imgui_overlay::resetWindow(row.window);
      return;
    }
    if (row.action == Action::Legend) {
      if (data.rotate_left) {
        Settings::setSection(row.group, false);
        cursor_position = restoreFocus(page, row.id);
        g_number_unsaved = GetTickCount64();
      }
      return;
    }
    if (row.setting == &Settings::TIMELINE_ON) {
      setTimelineOn(!timelineOn());
      return;
    }
    if (row.capture >= 0)
      binds::beginCapture(row.capture, !row.id ? binds::Device::Either :
          (data.rotate_right ? binds::Device::Controller : binds::Device::Keyboard));
    else if (row.setting)
      changeSetting(static_cast<size_t>(Settings::indexById(row.setting->id_)), data.rotate_right);
    else if (row.number)
      changeLayoutFloat(static_cast<size_t>(Settings::floatIndexById(row.number->id_)), data.rotate_right);
    else if (auto* damage = row.wall_damage) {
      if (row.wall_mode) damage->select(static_cast<int>(rotateVal(damage->mode(),data.rotate_right,3)));
      else if (damage->mode() == 1) damage->set(std::max(0, damage->value + (data.rotate_right ? 100 : -100)));
      Settings::saveConfig();
    }
    else switch (row.action) {
      case SettingsAction::ResetWindows: layoutMark(); Settings::resetLayout(); imgui_overlay::resetWindows(); break;
      case SettingsAction::LayoutUndo: layoutStep(true); break;
      case SettingsAction::LayoutRedo: layoutStep(false); break;
      case SettingsAction::PickColor: Settings::useCustomAccent(); Settings::saveConfig(); g_picker_seq++; break;
      case SettingsAction::PickFont: startBrowse(true); break;
      case SettingsAction::ResetFont: g_font_status.clear(); Settings::setOverlayFont(""); Settings::saveConfig(); break;
      case SettingsAction::TakeoverToggle: binds::use_mod_binds = !binds::use_mod_binds; Settings::saveConfig(); break;
      case SettingsAction::TrainingVersion: {
        const auto it = std::find(g_version_choices.begin(), g_version_choices.end(), g_trials_version);
        const size_t idx = it == g_version_choices.end() ? 0 : static_cast<size_t>(it - g_version_choices.begin());
        g_trials_version = g_version_choices[rotateVal(idx, data.rotate_right, g_version_choices.size())];
        combo_trials::setTrainingVersion(g_trials_version);
        break;
      }
      case SettingsAction::CopyDiagnostics: {
        const bool copied = copyDiagnostics();
        g_diag_copied_at = copied ? GetTickCount64() : 0;
        g_diag_failed_at = copied ? 0 : GetTickCount64();
        break;
      }
      default: break;
    }
    return;
  }

  if (page == MenuPage::Recordings) {
    const bool right = data.rotate_right;
    const bool left  = data.rotate_left;
    if (!left && !right) return;
    if (recordings::streamMix() && local_idx>=3 && local_idx<=5)return;
    switch (local_idx) {
      case 0:
        recording_profiles.open();
        break;
      case 1:                                   // Slot 1-5
        g_rec_slot = static_cast<int>(
            rotateVal(static_cast<size_t>(g_rec_slot), right, recordings::kSlotCount));
        break;
      case 2:                                   // Save slot -> file
        saveSelectedSlot();
        break;
      case 3:                                   // File
        if (g_rec_files.empty()) { refreshRecordingFiles(); break; }
        g_rec_file_idx = rotateVal(g_rec_file_idx, right, g_rec_files.size());
        break;
      case 4:                                   // Browse for a file
        startBrowse();
        break;
      case 5:                                   // Side
        g_rec_side = (g_rec_side == recordings::kDirLeft) ? recordings::kDirRight
                                                          : recordings::kDirLeft;
        break;
      case 6:                                   // Fixed slot, or replay the armed mix
        if (recordings::streamMix() && Timeline::instance().inTraining()) {
          recordings::streamPlayMix();
          g_rec_status=L"Mix playing";
        } else loadSelectedRecording();
        break;
      case 7:                                   // Stream file -> dummy
        streamSelectedRecording();
        break;
      case 8:                                   // Capture side
        g_cap_side ^= 1;
        break;
      case 9:                                   // Capture from replay: start / stop
        toggleCapture();
        break;

      default: break;
    }
    return;
  }

  if (page == MenuPage::ComboTrials) {
    if (!(data.rotate_left || data.rotate_right)) return;
    const auto rows = trialRows();
    if (local_idx >= rows.size()) return;
    const TrialRowRef was = rows[local_idx];
    if (was.kind == TrialRow::Version) {
      const auto it = std::find(g_version_choices.begin(), g_version_choices.end(), g_trials_version);
      const size_t idx = it == g_version_choices.end() ? 0 : static_cast<size_t>(it - g_version_choices.begin());
      g_trials_version = g_version_choices[rotateVal(idx, data.rotate_right, g_version_choices.size())];
      combo_trials::setTrainingVersion(g_trials_version);
    } else if (was.kind == TrialRow::Online) {
      const auto c = onlineChoices();
      const auto it = std::find(c.begin(), c.end(), combo_trials::onlineVersion());
      const size_t idx = it == c.end() ? 0 : static_cast<size_t>(it - c.begin());
      pickOnline(c[rotateVal(idx, data.rotate_right, c.size())]);
    } else if (was.kind == TrialRow::Stop) {
      if (!ReplayManager::instance().status().training && !combo_trials::nativeFight()) { g_trials_status = L"Open this in training mode"; return; }
      if (!combo_trials::active()) { g_trials_status = L"No combo is loaded."; return; }
      const bool native = combo_trials::nativeFight();
      combo_trials::stop();
      g_trials_status = native ? L"Trial stopped. Going back to training." : L"Trial stopped.";
    } else if (was.kind == TrialRow::Group) {
      if (!g_trials_open.erase(was.version)) g_trials_open.insert(was.version);
    } else if (was.kind == TrialRow::Record) {
      int v = 0;
      const std::wstring err = combo_trials::record(v);
      g_trials_status = !err.empty() ? err : L"Loading the game's Combo Maker recording on " + versionName(v) + L".";
    } else if (was.kind == TrialRow::Watch) watchTrial();
    else if (was.kind == TrialRow::Practice) practiceOnItsVersion();
    else loadTrial(was.combo);
    // The cursor stays on the row it was on (the combo list can change under it).
    const auto now = trialRows();
    for (size_t k = 0; k < now.size(); k++)
      if (now[k].kind == was.kind && now[k].combo == was.combo) { cursor_position = static_cast<int>(k + 1); break; }
    return;
  }

  if (page == MenuPage::ComboSearch) {
    if (!(data.rotate_left || data.rotate_right)) return;
    const auto& res = combo_online::results();
    if (g_detail >= 0 && g_detail < static_cast<int>(res.size())) {  // one combo in full
      const auto& r = res[static_cast<size_t>(g_detail)];
      if (local_idx == 0) {
        cursor_position = static_cast<int>(1 + onlineHead() + static_cast<size_t>(g_detail));
        g_detail = -1;
      } else if (local_idx == 1) {
        if (!ReplayManager::instance().status().training && !combo_trials::nativeFight()) { g_search_status = L"Open this in training mode"; return; }
        const std::wstring why = combo_online::tryIt(r);
        g_search_status = why.empty() ? L"Getting the combo..." : why;
      } else if (local_idx == 2) {
        const std::wstring why = combo_online::download(r);
        g_search_status = why.empty() ? L"Downloading..." : why;
      } else if (local_idx == 3 && !r.creator_id.empty()) {
        g_online_by_id = r.creator_id;
        g_online_by_name = r.author;
        g_online_by = 5;
        g_online_page = 0;
        cursor_position = 1;
        searchOnline();
      }
      return;
    }
    if (local_idx == 0) {
      searchOnline();
    } else if (local_idx == 1) {
      g_online_sort = static_cast<int>(rotateVal(static_cast<size_t>(g_online_sort), data.rotate_right, kOnlineSorts));
      g_online_page = 0;
      if (!combo_online::results().empty()) searchOnline();
    } else if (local_idx == 2) {
      if (g_online_number > 0) {
        g_online_number = -1;
        g_online_page = 0;
        searchOnline();
      }
    } else if (local_idx >= kOnlineFirstFilter && local_idx < kOnlineFirstFilter + kOnlineFilters) {
      const auto rows = onlineFilterRows();
      const OnlineFilterRow& fr = rows[local_idx - kOnlineFirstFilter];
      *fr.value = static_cast<int>(rotateVal(static_cast<size_t>(*fr.value), data.rotate_right, static_cast<size_t>(fr.count)));
      g_online_page = 0;
      searchOnline();
    } else if (onlinePageRow() && local_idx == kOnlineFirstFilter + kOnlineFilters) {
      g_online_page = static_cast<int>(rotateVal(static_cast<size_t>(g_online_page), data.rotate_right, 20));
      searchOnline();
    } else if (local_idx >= onlineHead() && local_idx < onlineHead() + res.size()) {
      g_detail = static_cast<int>(local_idx - onlineHead());
      cursor_position = 2;  // on Try
    }
    return;
  }

  if (page == MenuPage::Layout) {
    if (local_idx < LAYOUT_SUB_COUNT) {
      // Enter the submenu
      if (data.rotate_left || data.rotate_right) {
        current_page = static_cast<size_t>(LAYOUT_SUBS[local_idx].page);
        cursor_position = rowCountForPage(static_cast<MenuPage>(current_page)) > 1 ? 1 : 0;
      }
    } else if (data.rotate_left || data.rotate_right) {
      Settings::resetLayout();
    }
    return;
  }

  if (isLayoutSubPage(page)) {
    size_t count = 0;
    const LayoutRowDef* rows = layoutRowsForPage(page, count);
    if (rows && local_idx < count) {
      if (data.rotate_left)  changeLayoutFloat(rows[local_idx].float_idx, false);
      if (data.rotate_right) changeLayoutFloat(rows[local_idx].float_idx, true);
    }
    return;
  }
}

void ModMenu::notifyRewindPointCreated() {
  rewind_point_notification_until = GetTickCount64() + 2000;
}

bool ModMenu::isRewindPointNotificationVisible() const {
  return GetTickCount64() < rewind_point_notification_until.load();
}

void ModMenu::draw() {
  if (!imgui_overlay::running()) {
    DrawContext status(0.5, 0.25);
    status.update();
    int row = 0;
    auto drawStatus = [&](const std::wstring& label, float bar = -1.0f) {
      const int y = row++ * 72;
      status.drawRect(-180, y - 12, 360, 60, FLinearColor{0.01f, 0.02f, 0.04f, 0.9f});
      status.drawOutlinedText(-165, y, FString(label.c_str()), 1.4);
      if (bar >= 0.0f) {
        status.drawRect(-180, y + 42, 360, 6, FLinearColor{0.02f, 0.03f, 0.06f, 0.8f});
        status.drawRect(-180, y + 42, static_cast<int>(360.0f * bar), 6, FLinearColor{0.8f, 0.1f, 0.1f, 1.0f});
      }
    };
    const auto rs = ReplayManager::instance().status();
    if (rs.prompt) {
      const std::wstring side = L"P" + std::to_wstring(rs.prompt);
      drawStatus(rs.promptStop ? (rs.promptRewinds ? L"Stop " + side + L", back to the rewind point?" : L"Stop taking over " + side + L"?")
                               : L"Take over " + side + L"?");
      const int a = rs.prompt == 1 ? binds::TAKEOVER_P1 : binds::TAKEOVER_P2;
      drawStatus((binds::key[a] ? binds::keyName(binds::key[a]) : binds::padName(binds::pad[a])) + L" yes   Esc no   (pad: Right / Left)");
    }
    if (const auto player = ReplayManager::instance().takeoverPlayer())
      drawStatus(L"Takeover: P" + std::to_wstring(*player));
    float assistLeft = 0.0f;
    if (const int assist = ReplayManager::instance().assistState(assistLeft))
      drawStatus(assist == 1 ? L"Replay Assist: Standby" : L"Replay Assist: Active");
    if (rs.rewindLeftSeconds > 0.0f) {
      wchar_t label[64]{};
      swprintf_s(label, L"Playback in %.1f s", rs.rewindLeftSeconds);
      drawStatus(label, rs.rewindFraction);
    }
    if (isRewindPointNotificationVisible()) drawStatus(L"Rewind point created");
  }
  if (!is_showing) return;
  hud_panel = !imgui_overlay::running();
  if (!hud_panel) {
    if (isLayoutSubPage(static_cast<MenuPage>(current_page))) drawLayoutGhost(static_cast<int>(current_page));
    return;
  }

  // Apply configurable menu position
  tool.setRatios(Settings::MENU_CENTER_X_RATIO.value, Settings::MENU_CENTER_Y_RATIO.value);
  tool.update();

  const auto page = static_cast<MenuPage>(current_page);

  // Per-frame width: MENU_WIDTH_BASE only measures static strings, so measure
  // this page's actual content and grow to fit, then add the Layout offset.
  double MENU_WIDTH = ::MENU_WIDTH_BASE + Settings::MENU_WIDTH_EXTRA.value;
  if (page == MenuPage::Recordings) {
    const double label_px = CHAR_PX * (LABEL_SCALE / 2.0);
    const double value_px = CHAR_PX * (VALUE_SCALE / 2.0);
    const std::wstring slot_no = std::to_wstring(g_rec_slot + 1);
    const std::wstring longest_label = L"Load into Game's Slot " + slot_no;
    std::wstring longest_value = L"<     2P     >";
    if (!g_rec_files.empty()) {
      const auto f = L"< " + fitValue(g_rec_files[g_rec_file_idx].stem().wstring()) + L" >";
      if (f.size() > longest_value.size()) longest_value = f;
    }
    // CHAR_PX is nominal and real glyphs are wider, so pad the measurement.
    constexpr double GLYPH_SLACK = 1.25;
    const double needed = 2 * PANEL_PADDING_X
                        + std::max(TITLE_WIDTH, longest_label.size() * label_px * GLYPH_SLACK)
                        + COL_SPACING
                        + longest_value.size() * value_px * GLYPH_SLACK;
    MENU_WIDTH = std::max(MENU_WIDTH, needed);
  }
  const double menu_height = computePageHeight(page);
  const double menu_top = -menu_height / 2.0;
  const double menu_left = -MENU_WIDTH / 2.0;
  const double label_left = menu_left + PANEL_PADDING_X;
  const double value_left = label_left + TITLE_WIDTH + COL_SPACING;

  constexpr double BORDER_INSET = 3.0;
  // Outer border
  tool.drawRect(menu_left - BORDER_INSET, menu_top - BORDER_INSET,
                MENU_WIDTH + BORDER_INSET * 2, menu_height + BORDER_INSET * 2, BORDER_COLOR);
  // Accent border (top + left)
  tool.drawRect(menu_left - BORDER_INSET, menu_top - BORDER_INSET,
                MENU_WIDTH + BORDER_INSET * 2, BORDER_INSET, BORDER_ACCENT);
  tool.drawRect(menu_left - BORDER_INSET, menu_top - BORDER_INSET,
                BORDER_INSET, menu_height + BORDER_INSET * 2, BORDER_ACCENT);
  // Panel background
  tool.drawRect(menu_left, menu_top, MENU_WIDTH, menu_height, PANEL_BG);
  // Top accent line
  tool.drawRect(menu_left, menu_top, MENU_WIDTH, 1.0, BORDER_ACCENT);
  // Logo watermark, bottom-right, under the text
  if (auto* logo = logoTexture(tool.hud())) {
    const int size = static_cast<int>(std::min<double>(LOGO_SIZE, menu_height - 2 * LOGO_PAD));
    tool.drawTexture(logo,
                     static_cast<int>(menu_left + MENU_WIDTH) - size - LOGO_PAD,
                     static_cast<int>(menu_top + menu_height) - size - LOGO_PAD,
                     size, size, LOGO_OPACITY);
  }

  double cy = menu_top + PANEL_PADDING_TOP;
  // Accent mark next to title
  tool.drawRect(label_left - 8.0, cy + 4.0, ACCENT_W, OPTION_HEIGHT - 16.0, ACCENT_COLOR);
  tool.drawOutlinedText(label_left, cy, FString(L"STRIVE LABS"), TITLE_SCALE);
  cy += OPTION_HEIGHT + TITLE_BOTTOM_MARGIN;
  // Divider under title
  tool.drawRect(menu_left, cy - TITLE_BOTTOM_MARGIN / 2.0, MENU_WIDTH, 1.0, DIVIDER_COLOR);

  // Section header
  tool.drawRect(menu_left, cy, MENU_WIDTH, HEADER_HEIGHT, SECTION_BG);
  tool.drawRect(menu_left, cy, ACCENT_W, HEADER_HEIGHT, ACCENT_COLOR);
  tool.drawRect(menu_left, cy + HEADER_HEIGHT - 1.0, MENU_WIDTH, 1.0, DIVIDER_COLOR);
  tool.drawOutlinedText(label_left + 8.0, cy + 4.0, FString(pageLabel(page)), HEADER_SCALE);
  cy += HEADER_HEIGHT + OPTION_SPACING;

  if (page == MenuPage::Root) {
    for (size_t i = 0; i < ROOT_PAGE_COUNT; i++) {
      const bool sel = (static_cast<size_t>(cursor_position) == i);
      if (sel) {
        tool.drawRect(menu_left, cy, MENU_WIDTH, OPTION_HEIGHT, CURSOR_BG);
        tool.drawRect(menu_left, cy, MENU_WIDTH, STRIPE_H, CURSOR_STRIPE);
        tool.drawRect(menu_left, cy, ACCENT_W, OPTION_HEIGHT, ACCENT_COLOR);
      }
      tool.drawOutlinedText(label_left, cy + 8.0, FString(ROOT_PAGES[i].label), LABEL_SCALE);
      tool.drawOutlinedText(value_left, cy + 8.0, FString(L"<< open >>"), VALUE_SCALE);
      cy += OPTION_HEIGHT + OPTION_SPACING;
    }
    // Credit footer
    {
      constexpr double CREDIT_SCALE = 0.82;
      FLinearColor CREDIT_COL{0.55f, 0.55f, 0.55f, 0.70f};
      tool.drawColoredText(static_cast<int>(label_left), static_cast<int>(cy + 6.0),
        FString(L"Foundation by WistfulHopes  \u2014  github.com/WistfulHopes"), CREDIT_COL, CREDIT_SCALE);
    }
    return;
  }

  const bool back_sel = (cursor_position == 0);
  if (back_sel) {
    tool.drawRect(menu_left, cy, MENU_WIDTH, OPTION_HEIGHT, CURSOR_BG);
    tool.drawRect(menu_left, cy, MENU_WIDTH, STRIPE_H, CURSOR_STRIPE);
    tool.drawRect(menu_left, cy, ACCENT_W, OPTION_HEIGHT, ACCENT_COLOR);
  }
  tool.drawOutlinedText(label_left, cy + 8.0, FString(L"Back"), LABEL_SCALE);
  tool.drawOutlinedText(value_left, cy + 8.0, FString(L"<< back >>"), VALUE_SCALE);
  cy += OPTION_HEIGHT + OPTION_SPACING;

  auto drawSection = [&](size_t row) {
    const auto* title = sectionForRow(page, row);
    if (!*title) return;
    tool.drawRect(menu_left, cy, MENU_WIDTH, HEADER_HEIGHT, SECTION_BG);
    tool.drawOutlinedText(label_left, cy + 4.0, FString(title), HEADER_SCALE);
    cy += HEADER_HEIGHT + OPTION_SPACING;
  };

  if (page == MenuPage::Recordings) {
    const std::wstring file_val = recordings::streamMix() && g_stream_file.empty() ? L"Recorded slots" :
        g_rec_files.empty()
            ? std::wstring(L"< no .txt files >")
            : (L"< " + fitValue(g_rec_files[g_rec_file_idx].stem().wstring()) + L" >");
    const std::wstring slot_no = std::to_wstring(g_rec_slot + 1);
    const std::wstring rows[RECORDINGS_ROW_COUNT][2] = {
      {L"Mixtree recordings",          L">>  manage"},
      {L"Slot",                        L"<   " + slot_no + L"   >   " +
                                       recordings::describeSlot(g_rec_slot)},
      {L"Save Slot " + slot_no + L" into txt", L">>  save"},
      {L"File Selection",              file_val},
      {L"Browse for a file",           L">>  browse"},
      {L"Player Side",                 g_rec_side == recordings::kDirLeft
                                           ? L"<     2P     >" : L"<     1P     >"},
      {recordings::streamMix() ? L"Play mix" : L"Load into Game's Slot " + slot_no,
       recordings::streamMix() ? L">>  play again" : L">>  load"},
      {recordings::streamMix() ? L"Stop mix" : L"Stream to dummy", recordings::streamMix() ? std::wstring(L">>  stop") :
                                        (recordings::streamActive() || recordings::streamArmed())
                                           ? (L">>  stop  (" + std::to_wstring(recordings::streamPos())
                                              + L"/" + std::to_wstring(recordings::streamLen()) + L")")
                                           : std::wstring(L">>  start  (up to 1 h)")},
      {L"Capture Side",                g_cap_side == 0 ? L"<     1P     >" : L"<     2P     >"},
      {L"Capture from Replay",         ReplayManager::instance().captureActive()
                                           ? (L">>  stop  (" + secondsText(ReplayManager::instance().captureFrames()) + L" / 40 s)")
                                           : std::wstring(L">>  start  (40 s max)")},
    };
    for (size_t i = 0; i < visibleRecordingRows(); i++) {
      drawSection(i);
      const bool sel = (static_cast<size_t>(cursor_position) == i + 1);
      if (sel) {
        tool.drawRect(menu_left, cy, MENU_WIDTH, OPTION_HEIGHT, CURSOR_BG);
        tool.drawRect(menu_left, cy, MENU_WIDTH, STRIPE_H, CURSOR_STRIPE);
        tool.drawRect(menu_left, cy, ACCENT_W, OPTION_HEIGHT, ACCENT_COLOR);
      }
      tool.drawOutlinedText(label_left, cy + 8.0, FString(rows[i][0].c_str()), LABEL_SCALE);
      tool.drawOutlinedText(value_left, cy + 8.0, FString(rows[i][1].c_str()), VALUE_SCALE);
      cy += OPTION_HEIGHT + OPTION_SPACING;
    }
    const std::wstring recording_status=recordings::streamMix()
      ? RecordingProfiles::widen(recordings::mixProgressText()) : g_rec_status;
    if (!recording_status.empty()) {
      FLinearColor STATUS_COL{0.65f, 0.65f, 0.65f, 0.85f};
      tool.drawColoredText(static_cast<int>(label_left), static_cast<int>(cy + 6.0),
                           FString(recording_status.c_str()), STATUS_COL, 0.85);
    }
    return;
  }

  if (isSettingsPage(page)) {
    const auto rows = settingsRowsForPage(page);
    for (size_t i = 0; i < rows.size(); i++) {
      drawSection(i);
      const bool sel = (static_cast<size_t>(cursor_position) == i + 1);
      if (sel) {
        tool.drawRect(menu_left, cy, MENU_WIDTH, OPTION_HEIGHT, CURSOR_BG);
        tool.drawRect(menu_left, cy, MENU_WIDTH, STRIPE_H, CURSOR_STRIPE);
        tool.drawRect(menu_left, cy, ACCENT_W, OPTION_HEIGHT, ACCENT_COLOR);
      }
      const auto& row = rows[i];
      std::wstring value;
      if (row.capture >= 0) {
        const auto pair=binds::row(row.capture);
        value = binds::capturing == row.capture ? L"< Esc cancel | Bksp clear key | Ctrl+Bksp clear pad >"
          : binds::keyName(pair.key) + L"  |  " + binds::padName(pair.pad);
      } else if (row.setting) value = row.setting->display.label(row.setting->value);
      else if (row.number) value = formatMenuNumber(*row.number);
      else if (const auto* w = row.wall_damage) {
        if (!row.wall_mode) value = std::to_wstring(w->value);
        else if (w->mode() == 2) value = w->rolled < 0 ? L"Random" : L"Random  " + std::to_wstring(w->rolled);
        else value = w->mode() == 1 ? L"Fixed" : L"Off";
      }
      else if (row.action == SettingsAction::TakeoverToggle)
        value = binds::use_mod_binds ? L"<  Enabled   >" : L"<  Disabled  >";
      else if (row.action == SettingsAction::TrainingVersion)
        value = g_trials_version ? versionName(g_trials_version) : std::wstring(L"Current");
      tool.drawOutlinedText(label_left, cy + 8.0, FString(row.label), LABEL_SCALE);
      tool.drawOutlinedText(value_left, cy + 8.0, FString(value.c_str()), VALUE_SCALE);
      cy += OPTION_HEIGHT + OPTION_SPACING;
    }
    if (page == MenuPage::FrameBar) drawLayoutGhost(static_cast<int>(MenuPage::LayoutBar));
    return;
  }

  if (page == MenuPage::Layout) {
    // Layout submenus for the HUD renderer.
    for (size_t i = 0; i < LAYOUT_SUB_COUNT; i++) {
      drawSection(i);
      const bool sel = (static_cast<size_t>(cursor_position) == i + 1);
      if (sel) {
        tool.drawRect(menu_left, cy, MENU_WIDTH, OPTION_HEIGHT, CURSOR_BG);
        tool.drawRect(menu_left, cy, MENU_WIDTH, STRIPE_H, CURSOR_STRIPE);
        tool.drawRect(menu_left, cy, ACCENT_W, OPTION_HEIGHT, ACCENT_COLOR);
      }
      tool.drawOutlinedText(label_left, cy + 8.0, FString(LAYOUT_SUBS[i].label), LABEL_SCALE);
      tool.drawOutlinedText(value_left, cy + 8.0, FString(L"<< open >>"), VALUE_SCALE);
      cy += OPTION_HEIGHT + OPTION_SPACING;
    }
    // Reset All row
    const bool sel_reset = (static_cast<size_t>(cursor_position) == LAYOUT_SUB_COUNT + 1);
    if (sel_reset) {
      tool.drawRect(menu_left, cy, MENU_WIDTH, OPTION_HEIGHT, CURSOR_BG);
      tool.drawRect(menu_left, cy, MENU_WIDTH, STRIPE_H, CURSOR_STRIPE);
      tool.drawRect(menu_left, cy, ACCENT_W, OPTION_HEIGHT, ACCENT_COLOR);
    }
    tool.drawOutlinedText(label_left, cy + 8.0, FString(L"Reset All to Defaults"), LABEL_SCALE);
    tool.drawOutlinedText(value_left, cy + 8.0, FString(L"<< press >>"), VALUE_SCALE);
    return;
  }

  if (isLayoutSubPage(page)) {
    size_t count = 0;
    const LayoutRowDef* rows = layoutRowsForPage(page, count);
    if (rows) {
      for (size_t i = 0; i < count; i++) {
        drawSection(i);
        const bool sel = (static_cast<size_t>(cursor_position) == i + 1);
        if (sel) {
          tool.drawRect(menu_left, cy, MENU_WIDTH, OPTION_HEIGHT, CURSOR_BG);
          tool.drawRect(menu_left, cy, MENU_WIDTH, STRIPE_H, CURSOR_STRIPE);
          tool.drawRect(menu_left, cy, ACCENT_W, OPTION_HEIGHT, ACCENT_COLOR);
        }
        auto val_str = formatMenuFloat(Settings::float_settings[rows[i].float_idx]->value);
        tool.drawOutlinedText(label_left, cy + 8.0, FString(rows[i].label), LABEL_SCALE);
        tool.drawOutlinedText(value_left, cy + 8.0, FString(val_str.c_str()), VALUE_SCALE);
        cy += OPTION_HEIGHT + OPTION_SPACING;
      }
    }

    drawLayoutGhost(static_cast<int>(page));
    return;
  }
}


void ModMenu::drawLayoutGhost(int page_i) {
  const auto page = static_cast<MenuPage>(page_i);
  tool.setRatios(Settings::MENU_CENTER_X_RATIO.value, Settings::MENU_CENTER_Y_RATIO.value);
  tool.update();
  // ── Always-on ghost preview for this sub-page ────────────────────
  const auto layout = getLayoutPositions();
  FLinearColor GHOST_FILL  {1.0f, 1.0f, 1.0f, 0.12f};
  FLinearColor GHOST_BORDER{sRGBToLinear(255), 0.0f, 0.0f, 0.85f};

  if (page == MenuPage::LayoutBar || page == MenuPage::LayoutTension) {
    tool.setRatios(layout.framebar_center_x_ratio, layout.framebar_center_y_ratio);
    tool.update();
    constexpr int BAR_L = -1442, BAR_W = 2884, BAR_H = 44;
    constexpr int ONE_TOP = -48, TWO_TOP = 4;
    tool.drawRect(BAR_L, ONE_TOP, BAR_W, BAR_H, GHOST_FILL);
    tool.drawRect(BAR_L, TWO_TOP, BAR_W, BAR_H, GHOST_FILL);
    tool.drawRect(BAR_L, ONE_TOP, BAR_W, 2, GHOST_BORDER);
    tool.drawRect(BAR_L, TWO_TOP, BAR_W, 2, GHOST_BORDER);
    if (page == MenuPage::LayoutTension) {
      constexpr int BOX_W = 620, BOX_H = 72;
      const int box_top = ONE_TOP - layout.tension_bottom_gap - BOX_H;
      tool.drawRect(layout.tension_left_offset, box_top, BOX_W, BOX_H, GHOST_FILL);
      tool.drawRect(layout.tension_left_offset, box_top, BOX_W, 2, GHOST_BORDER);
      tool.drawRect(layout.tension_left_offset, box_top + BOX_H - 2, BOX_W, 2, GHOST_BORDER);
    }
    tool.setRatios(Settings::MENU_CENTER_X_RATIO.value, Settings::MENU_CENTER_Y_RATIO.value);
    tool.update();
  }
  else if (page == MenuPage::LayoutDetail) {
    const double pw = static_cast<double>(layout.detail_panel_width);
    const double ph = 132.0;
    const double px = tool.screenRightEdge() - layout.detail_margin_r - pw;
    const double py = tool.screenTopEdge()   + layout.detail_margin_t;
    tool.drawRect(static_cast<int>(px), static_cast<int>(py),
                  static_cast<int>(pw), static_cast<int>(ph), GHOST_FILL);
    tool.drawRect(static_cast<int>(px), static_cast<int>(py),
                  static_cast<int>(pw), 2, GHOST_BORDER);
    tool.drawRect(static_cast<int>(px + pw - 2), static_cast<int>(py),
                  2, static_cast<int>(ph), GHOST_BORDER);
    tool.drawRect(static_cast<int>(px), static_cast<int>(py + ph - 2),
                  static_cast<int>(pw), 2, GHOST_BORDER);
  }
  else if (page == MenuPage::LayoutMenu) {
    // Crosshair at current menu anchor
    tool.drawRect(-1, -30, 2, 60, GHOST_BORDER);
    tool.drawRect(-30, -1, 60, 2, GHOST_BORDER);
  }
}

// ---- ImGui menu snapshot ------------------------------------------------------
namespace {
  std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
  }
  // "<  Enabled   >" -> "Enabled", "Frame Bar:" -> "Frame Bar"
  std::string clean(const wchar_t* w) {
    std::wstring s = w ? w : L"";
    for (wchar_t& c : s) if (c == L'<' || c == L'>') c = L' ';
    const auto a = s.find_first_not_of(L' ');
    const auto b = s.find_last_not_of(L' ');
    s = (a == std::wstring::npos) ? L"" : s.substr(a, b - a + 1);
    if (!s.empty() && s.back() == L':') s.pop_back();
    return utf8(s);
  }
}

std::filesystem::path ModMenu::dataDir() { return Settings::WORKING_DIRECTORY; }
std::string ModMenu::overlayFont() { return Settings::overlayFont(); }
bool ModMenu::fileTips() { return Settings::file_tips; }
void ModMenu::setFileTips(bool on) { Settings::file_tips = on; Settings::file_tips_dirty = true; }
float ModMenu::barTextScale() { return static_cast<float>(Settings::UI_BAR_TEXT.value); }
float ModMenu::uiScale(int which) {
  const FloatSetting* sizes[] = {&Settings::UI_SCALE, &Settings::UI_SCALE_METERS,
                                           &Settings::UI_SCALE_BAR, &Settings::UI_SCALE_TIMELINE,
                                           &Settings::UI_SCALE_DAMAGE, &Settings::UI_SCALE_VERSION};
  const auto* f = sizes[(which >= 0 && which < static_cast<int>(std::size(sizes))) ? which : 0];
  return static_cast<float>(std::clamp(f->value, f->min_value, f->max_value));
}

void ModMenu::hide() {
  recording_profiles.close(true);
  g_file_window_want = 0;
  g_file_window_open = false;
  g_preset_editing = false;
  rewind_point_notification_until = 0;
  reset_review = 0;
  if (settings_search.active()) settings_search.clear();
  // A bind left waiting for a key would take the next one pressed anywhere.
  if (binds::capturing >= 0) binds::cancelCapture();
  if (!is_showing) return;
  is_showing = false;
  buildView();
}

namespace {
  unsigned packColor(const FLinearColor& c) {  // linear -> sRGB bytes, IM_COL32 layout
    auto ch = [](float v) {
      v = std::clamp(v, 0.0f, 1.0f);
      const float s = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
      return static_cast<unsigned>(std::lround(s * 255.0f));
    };
    return ch(c.R) | (ch(c.G) << 8) | (ch(c.B) << 16) | (255u << 24);
  }
}

std::string battleVersionName(int index) { return utf8(versionName(index)); }

std::shared_ptr<const MenuView> ModMenu::view() const {
  std::lock_guard<std::mutex> lock(g_view_mutex);
  return g_view;
}

void ModMenu::click(const MenuClick& c) {
  std::lock_guard<std::mutex> lock(g_view_mutex);
  if (g_clicks.size() < 16) g_clicks.push_back(c);
}

void ModMenu::setPopped(unsigned mask) { g_popped = mask; }

void ModMenu::applyClick(const MenuClick& c) {
  using Type = MenuClick::Type;
  if (c.type>=Type::ProfileSave && c.type<=Type::ProfileClose) {
    recording_profiles.handle(c);
    return;
  }
  if (c.type >= Type::PresetUse && c.type <= Type::PresetUndo) {
    if (!is_showing || g_menu_minimized || settings_search.active() || binds::capturing >= 0 || !imgui_overlay::running()) return;
    reset_review = 0;
    key_presets.perform(c.type, c.a, c.b, c.id, c.query);
    return;
  }
  if (c.type == Type::BindClear || c.type == Type::BindCancel) {
    if (!is_showing || binds::capturing < 0 || !c.id) return;
    const auto* target = lookupSetting(static_cast<MenuPage>(c.id >> 16), c.id);
    const auto device = c.b ? binds::Device::Controller : binds::Device::Keyboard;
    if (!target || target->capture != binds::capturing || device != binds::captureDevice()) return;
    if (c.type == Type::BindClear) binds::clearBinding(target->capture, device);
    binds::cancelCapture();
    return;
  }
  if (c.type == Type::CloseMenu) {
    g_preset_editing = false;
    if (binds::capturing >= 0) binds::cancelCapture();
    is_showing = false;
    reset_review = 0;
    settings_search.clear();
    return;
  }
  if (c.type == Type::Find || c.type == Type::FindStep || c.type == Type::FindOpen || c.type == Type::FindClear) {
    if (!is_showing || g_menu_minimized || !imgui_overlay::running() || binds::capturing >= 0) return;
    reset_review = 0;
    if (c.type == Type::Find) settings_search.find(c.query);
    else if (c.type == Type::FindStep) settings_search.step(c.b);
    else if (c.type == Type::FindOpen) openSearchResult(c.id ? c.id : settings_search.selection());
    else settings_search.clear();
    return;
  }
  if (c.type == Type::OpenNav) { settings_search.clear(); reset_review = 0; }
  if (c.type == Type::Row || c.type == Type::SetNumber || c.type == Type::SetChoice) {
    if (settings_search.active() && c.page < 0) return;
    if (reset_review != c.id) reset_review = 0;
  }
  if (c.type == MenuClick::Type::SetColor) {
    // Discard a delayed drag from the picker for the previous palette.
    if (c.b != static_cast<int>(Settings::UI_THEME.value)) return;
    auto [red,green,blue] = Settings::customChannels();
    red->value = ((c.a >> 16) & 0xFF) / 255.0;
    green->value = ((c.a >> 8) & 0xFF) / 255.0;
    blue->value = (c.a & 0xFF) / 255.0;
    Settings::useCustomAccent();
    Settings::saveConfig();
    return;
  }
  if (c.type == MenuClick::Type::VersionWindow) {
    Settings::VERSION_SHOWN.value = 0;
    Settings::saveConfig();
    return;
  }
  if (c.type == MenuClick::Type::BarWindow) {
    Settings::FRAMEBAR.value = c.b ? 1 : 0;
    Settings::saveConfig();
    return;
  }
  switch (c.type) {  // timeline window
    case MenuClick::Type::TlRewind:
      Timeline::instance().pressHotkey(binds::LOAD);
      return;
    case MenuClick::Type::TlSetPoint: Timeline::instance().pressHotkey(binds::SAVE); return;
    case MenuClick::Type::TlPlay:
      if (!ReplayManager::instance().isRewindDelayActive() && !ReplayManager::instance().promptOpen())
        Timeline::instance().setPaused(!Timeline::instance().isPaused());
      return;
    case MenuClick::Type::TlStep:
      if (!ReplayManager::instance().isRewindDelayActive() && !ReplayManager::instance().promptOpen()
          && Timeline::instance().isPaused())
        Timeline::instance().advanceFrame();
      return;
    case MenuClick::Type::TlRecord:   toggleCapture(); return;
    case MenuClick::Type::TlSeek:     ReplayManager::instance().seekTo(c.a, c.b != 0); return;
    case MenuClick::Type::TlShow:     setTimelineOn(c.b != 0); return;
    default: break;
  }
  if (c.type == MenuClick::Type::TensionWindow) {
    if (c.a == 1 || c.a == 2) Settings::DAMAGE_PANEL.value = static_cast<int>(Settings::DAMAGE_PANEL.value) & ~c.a;
    else Settings::TENSION_ENABLED.value = c.b ? 1 : 0;
    Settings::saveConfig();
    return;
  }
  // A click in a popped-out window acts on that window's page, then the main
  // menu goes back to where it was.
  if (c.page >= 0 && (c.type == MenuClick::Type::Row || c.type == MenuClick::Type::SetChoice || c.type == MenuClick::Type::SetNumber)) {
    const size_t saved_page = current_page;
    const int saved_cursor = cursor_position;
    const bool saved_showing = is_showing;
    unsigned saved_id = 0;
    if (saved_page == static_cast<size_t>(c.page) && saved_cursor > 0 && isSettingsPage(static_cast<MenuPage>(saved_page))) {
      const auto before = settingsRowsForPage(static_cast<MenuPage>(saved_page));
      if (static_cast<size_t>(saved_cursor) <= before.size()) saved_id = before[saved_cursor - 1].id;
    }
    const bool saved_minimized = g_menu_minimized.exchange(false);
    current_page = static_cast<size_t>(c.page);
    is_showing = true;  // the timeline works with the F5 menu closed
    MenuClick inner = c;
    inner.page = -1;
    applyClick(inner);
    current_page = saved_page;
    cursor_position = saved_id ? restoreFocus(static_cast<MenuPage>(saved_page), saved_id) : saved_cursor;
    is_showing = saved_showing;
    g_menu_minimized = saved_minimized;
    return;
  }
  auto page = static_cast<MenuPage>(current_page);
  if (c.type == MenuClick::Type::Move) {  // dragged in ImGui: keep it there
    Settings::MENU_CENTER_X_RATIO.value = std::clamp(c.a / 10000.0, 0.0, 1.0);
    Settings::MENU_CENTER_Y_RATIO.value = std::clamp(c.b / 10000.0, 0.0, 1.0);
    Settings::saveConfig();
    return;
  }
  if (c.type == MenuClick::Type::OpenNav) {
    if (c.a < 0 || static_cast<size_t>(c.a) >= ROOT_PAGE_COUNT) return;
    current_page = static_cast<size_t>(MenuPage::Root);
    cursor_position = c.a;
    updateInner(PressedKeys{false, false, false, false, false, true, false});  // enter that page
    return;
  }
  if (page == MenuPage::Root) return;
  if (c.id) {
    if (!isSettingsPage(page) || !imgui_overlay::running()) return;
    const auto defs = settingsRowsForPage(page);
    const int at = visibleIndex(defs, c.id);
    if (at < 1 || *blockedReason(defs[at - 1])) return;
    if (c.a != at) {
      MenuClick target = c;
      target.a = at;
      applyClick(target);
      return;
    }
    const auto action = defs[at - 1].action;
    if ((action == Action::ResetSection || action == Action::ResetWindows) && c.type == Type::SetChoice) {
      if (reset_review == c.id) reviewReset(page, defs[at - 1], c.b == 1);
      return;
    }
  } else if (isSettingsPage(page) && imgui_overlay::running() && c.a > 0) {
    return;  // a stale click without a settings identity
  }
  if (c.a < 0 || static_cast<size_t>(c.a) >= rowCountForPage(page)) return;
  cursor_position = c.a;
  if (c.type == MenuClick::Type::SetNumber && page == MenuPage::ComboSearch) {
    if (detailShown() || c.a != 3) return;
    const int to = c.b > 0 ? c.b : -1;
    if (to == g_online_number) return;
    g_online_number = to;
    g_online_page = 0;
    searchOnline();
    return;
  }
  if (c.type == MenuClick::Type::SetNumber) {
    if (!isSettingsPage(page) || c.a < 1) return;
    const auto defs = settingsRowsForPage(page);
    const size_t k = static_cast<size_t>(c.a) - 1;
    if (k >= defs.size()) return;
    if (auto* damage = defs[k].wall_damage) {
      if (defs[k].wall_mode || damage->mode() != 1) return;
      damage->set(c.b);
      Settings::saveConfig();
      return;
    }
    if (!defs[k].number) return;
    const int fi = Settings::floatIndexById(defs[k].number->id_);
    if (fi < 0) return;
    auto* f = Settings::float_settings[static_cast<size_t>(fi)];
    const double to = std::clamp(f->min_value + c.b * f->step, f->min_value, f->max_value);
    if (to != f->value) { f->value = to; g_number_unsaved = GetTickCount64(); }
    return;
  }
  if (c.type == MenuClick::Type::Row) {
    updateInner(PressedKeys{false, false, false, false, false, c.b == 1, c.b == 0});
    return;
  }
  // SetChoice: jump straight to that option
  if (page == MenuPage::ComboTrials) {
    const auto rows = trialRows();
    const TrialRow kind = c.a >= 1 && static_cast<size_t>(c.a) <= rows.size() ? rows[static_cast<size_t>(c.a) - 1].kind : TrialRow::Combo;
    if (kind == TrialRow::Version) {
      g_trials_version = g_version_choices[static_cast<size_t>(std::clamp(c.b, 0, static_cast<int>(g_version_choices.size()) - 1))];
      combo_trials::setTrainingVersion(g_trials_version);
    }
    if (kind == TrialRow::Online) {
      const auto ch = onlineChoices();
      pickOnline(ch[static_cast<size_t>(std::clamp(c.b, 0, static_cast<int>(ch.size()) - 1))]);
    }
    return;
  }
  if (page == MenuPage::ComboSearch) {
    if (detailShown()) return;  // no choices in a combo's details
    if (c.a == 2) {
      g_online_sort = std::clamp(c.b, 0, kOnlineSorts - 1);
      g_online_page = 0;
      if (!combo_online::results().empty()) searchOnline();
    }
    if (onlinePageRow() && c.a == static_cast<int>(kOnlineFirstFilter + kOnlineFilters) + 1) {
      g_online_page = std::clamp(c.b, 0, 19);
      searchOnline();
    }
    if (c.a >= static_cast<int>(kOnlineFirstFilter) + 1 && c.a <= static_cast<int>(kOnlineFirstFilter + kOnlineFilters)) {
      const auto rows = onlineFilterRows();
      const OnlineFilterRow& fr = rows[static_cast<size_t>(c.a) - 1 - kOnlineFirstFilter];
      *fr.value = std::clamp(c.b, 0, fr.count - 1);
      g_online_page = 0;
      searchOnline();
    }
    return;
  }
  if (page == MenuPage::Recordings) {
    if (c.a == 2) g_rec_slot = std::clamp(c.b, 0, recordings::kSlotCount - 1);
    if (c.a == 9) g_cap_side = c.b ? 1 : 0;
    if (c.a == 6 && !recordings::streamMix()) g_rec_side = c.b == 0 ? recordings::kDirRight : recordings::kDirLeft;
    return;
  }
  if (isSettingsPage(page) && c.a >= 1) {
    const auto rows = settingsRowsForPage(page);
    const auto& row = rows[static_cast<size_t>(c.a - 1)];
    if (row.wall_damage) {
      if (!row.wall_mode || c.b < 0 || c.b > 2 || row.wall_damage->mode() == c.b) return;
      row.wall_damage->select(c.b);
      Settings::saveConfig();
      return;
    }
    if (row.action == SettingsAction::TakeoverToggle) {
      binds::use_mod_binds = c.b ? 1 : 0;
      Settings::saveConfig();
      return;
    }
    if (row.action == SettingsAction::TrainingVersion) {
      g_trials_version = g_version_choices[static_cast<size_t>(std::clamp(c.b, 0, static_cast<int>(g_version_choices.size()) - 1))];
      combo_trials::setTrainingVersion(g_trials_version);
      return;
    }
    auto* setting = row.setting;
    if (setting == &Settings::TIMELINE_ON) {
      setTimelineOn(c.b != 0);
      return;
    }
    if (setting && c.b >= 0 && static_cast<size_t>(c.b) < setting->display.count) {
      setting->value = static_cast<size_t>(c.b);
      Settings::saveConfig();
    }
  }
}

void ModMenu::savePending(bool now) {
  auto pending = g_number_unsaved.load();
  const bool due = pending && (now || GetTickCount64() - pending > 400);
  const bool write = due && g_number_unsaved.compare_exchange_strong(pending, 0);
  if (Settings::file_tips_dirty.exchange(false) || write) Settings::saveConfig();
}

void ModMenu::buildView() {
  savePending();
  MenuView v;
  v.showing = is_showing;
  const auto page = static_cast<MenuPage>(current_page);
  if (is_showing) {
    v.nav_items.reserve(ROOT_PAGE_COUNT);
    for (size_t i = 0; i < ROOT_PAGE_COUNT; i++) v.nav_items.push_back(clean(ROOT_PAGES[i].label));
  }
  v.nav_focus = (page == MenuPage::Root);
  // On the root page the right pane previews the highlighted page.
  const MenuPage shown = v.nav_focus ? ROOT_PAGES[static_cast<size_t>(cursor_position) % ROOT_PAGE_COUNT].page : page;
  v.nav = static_cast<int>(v.nav_focus ? static_cast<size_t>(cursor_position) : rootIndexForPage(isLayoutSubPage(page) ? MenuPage::Layout : page));
  // The ImGui menu has no Back row: the side menu entry stands in for it.
  v.back_focus = !v.nav_focus && cursor_position == 0;
  v.cursor = v.nav_focus ? -1 : cursor_position - 1;
  v.title = clean(pageLabel(shown));
  for (auto& ch : v.title) ch = static_cast<char>(ch == '-' ? ' ' : ch);
  { const auto a = v.title.find_first_not_of(' '); const auto b = v.title.find_last_not_of(' ');
    v.title = a == std::string::npos ? "" : v.title.substr(a, b - a + 1); }
  v.x_ratio = static_cast<float>(Settings::MENU_CENTER_X_RATIO.value);
  v.y_ratio = static_cast<float>(Settings::MENU_CENTER_Y_RATIO.value);
  v.extra_width = static_cast<float>(Settings::MENU_WIDTH_EXTRA.value);

  // Rows of one page; used for the right pane and for every popped-out window.
  auto buildRows = [&](MenuPage shown, std::vector<MenuRowView>& out, std::string& status) {
  auto row = [&](MenuRowView::Kind k, const std::string& label, const std::string& value = {}, const char* tip = "") {
    MenuRowView r; r.kind = k; r.label = label; r.value = value; r.tip = tip; out.push_back(std::move(r));
  };

  if (isSettingsPage(shown)) {
    if (shown == MenuPage::Layout && GetTickCount64() < g_font_status_until) status = g_font_status;
    if (shown == MenuPage::Keybinds) {
      if (v.key_presets.names.empty()) key_presets.present(v.key_presets);
      const auto& p = v.key_presets;
      if (!p.notice.empty()) status = p.notice;
      else if (p.recovery) status = "Menu unbound. Ctrl+Shift+F5 opens it.";
      else if (p.can_undo) status = "Open the preset list to undo the last reset.";
    }
    const auto& defs = settingsRowsForPage(shown);
    out.reserve(defs.size());
    for (const auto& def : defs) {
      MenuRowView r; r.label = clean(def.label); r.section = utf8(def.section);
      r.tip = rowTip(def);
      if (presentSpecial(shown, def, r)) {
        out.push_back(std::move(r));
        continue;
      }
      if (def.capture >= 0) {
        const auto pair=binds::row(def.capture);
        if(def.capture==binds::PRESET_DIRECT && !key_presets.slots.empty())
          r.label="Switch to "+key_presets.slots[key_presets.active].name;
        r.kind = MenuRowView::Kind::Bind;
        r.capturing = binds::capturing == def.capture;
        r.capturing_pad = r.capturing && binds::captureDevice() == binds::Device::Controller;
        if (r.capturing) r.tip = r.capturing_pad ? "Hold the buttons together, then release. Backspace clears only the controller binding. Esc cancels." :
            "Press a key or a combination with Ctrl, Shift or Alt. Backspace clears only the key. Esc cancels.";
        if (r.capturing_pad && binds::collectingPad()) {
          r.collecting_pad = true;
          r.shortcut_help = utf8(binds::padName(binds::collectingPad())) +
              "   Add another button or release to assign this combination. Esc cancels.";
        }
        r.value = utf8(binds::keyName(pair.key));
        r.choices = {utf8(binds::padName(pair.pad))};
      } else if (def.action == SettingsAction::TakeoverToggle) {
        r.kind = MenuRowView::Kind::Choice;
        r.choices = {"Disabled", "Enabled"}; r.choice = binds::use_mod_binds ? 1 : 0;
      } else if (def.action == SettingsAction::TrainingVersion) {
        r.kind = MenuRowView::Kind::Choice;
        r.choice = 0;
        for (size_t k = 0; k < g_version_choices.size(); k++) {
          r.choices.push_back(k == 0 ? std::string("Current") : utf8(versionName(g_version_choices[k])));
          if (g_version_choices[k] == g_trials_version) r.choice = static_cast<int>(k);
        }
      } else if (def.setting == &Settings::UI_THEME) {
        r.kind = MenuRowView::Kind::Theme;
        r.choice = static_cast<int>(Settings::UI_THEME.value);
        r.value = clean(sl_themes::names[r.choice]);
      } else if (const auto* s = def.setting) {
        r.kind = MenuRowView::Kind::Choice;
        for (size_t c = 0; c < s->display.count; c++) r.choices.push_back(clean(s->display.label(c)));
        r.choice = s == &Settings::TIMELINE_ON ? static_cast<int>(timelineOn()) : static_cast<int>(s->value);
      } else if (const auto* f = def.number) {
        r.kind = MenuRowView::Kind::Number;
        r.ranged = f->max_value > f->min_value && f->step > 0;
        r.num = f->value; r.lo = f->min_value; r.hi = f->max_value; r.step = f->step;
        r.live = f->id_.find("scale") == std::string::npos && f->id_.find("text") == std::string::npos;
        if (f->id_.rfind("ui_", 0) == 0) {
          r.value = std::to_string(static_cast<int>(std::lround(f->value * 100))) + "%";
        } else r.value = utf8(formatMenuNumber(*f));
      } else if (def.wall_damage && def.wall_mode) {
        const auto& entry = *def.wall_damage;
        r.kind = MenuRowView::Kind::Choice;
        r.choice = entry.mode();
        r.choices = {"Off", "Fixed", "Random"};
        if (entry.mode() == 2 && entry.rolled >= 0) r.label += " (min " + std::to_string(entry.rolled) + ")";
        r.tip = "Random picks a minimum from 0 to 2999 for this player when selected and on each Training reset. Hits can raise it.";
      } else if (def.wall_damage) {
        r.kind = MenuRowView::Kind::Number;
        r.integer = def.wall_damage->value;
        r.value = std::to_string(*r.integer);
        r.tip = "Enter a minimum from 0 to 10000 and press Enter. Clear the field and press Enter to turn it off.";
      } else {
        r.kind = MenuRowView::Kind::Action;
        r.value = def.action == SettingsAction::PickColor ? "Pick" : "Reset";
        if (def.action == SettingsAction::LayoutUndo) {
          r.value = "Undo";
          if (g_lay_undo.empty()) r.disabled = "Nothing to undo";
        }
        if (def.action == SettingsAction::LayoutRedo) {
          r.value = "Redo";
          if (g_lay_redo.empty()) r.disabled = "Nothing to redo";
        }
        if (def.action == SettingsAction::CopyDiagnostics)
          r.value = g_diag_copied_at && GetTickCount64() - g_diag_copied_at < 3000 ? "Copied" : g_diag_failed_at && GetTickCount64() - g_diag_failed_at < 3000 ? "Clipboard busy" : "Copy";
        if (def.action == SettingsAction::Notice) {
          r.kind = MenuRowView::Kind::Text;
          r.caution = true;
          r.value.clear();
        }
        if (def.action == SettingsAction::PickFont) {
          std::string f = Settings::overlayFont();
          f = f.empty() ? "Barlow" : f.substr(0, f.find_last_of('.'));
          r.value = f;
        }
      }
      out.push_back(std::move(r));
    }
  } else if (shown == MenuPage::Recordings) {
    out.reserve(RECORDINGS_ROW_COUNT);
    const bool mixing=recordings::streamMix();
    // Keep the action row compact. Its help line follows the active preset.
    auto shortcutHint = [&](int id) {
      const auto binding = binds::row(id);
      if (!binding.key && !binding.pad) return;
      std::string hint;
      if (binding.key) hint = utf8(binds::keyName(binding.key));
      if (binding.pad) hint += (hint.empty() ? "" : " or ") + utf8(binds::padName(binding.pad));
      out.back().shortcut_help = hint + "   " + out.back().tip;
    };
    row(MenuRowView::Kind::Action, "Mixtree recordings", "Manage", "Play a weighted mix from the recorded slots, share it as TXT or save all five as a profile.");
    shortcutHint(binds::MIX_MANAGER);
    if(mixing)out.back().disabled="Stop mix first";
    else if(recordings::streamActive() || recordings::streamArmed())out.back().disabled="Stop stream first";
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Slot"; r.tip = "The game's training recording slot to save from or load into.";
      r.choices.reserve(recordings::kSlotCount);
      for (int i = 1; i <= recordings::kSlotCount; i++) r.choices.push_back(std::to_string(i));
      r.choice = g_rec_slot; r.value = utf8(recordings::describeSlot(g_rec_slot)); out.push_back(std::move(r)); }
    row(MenuRowView::Kind::Action, "Save slot as TXT", "Save", "Saves the selected slot as a .txt in ue4ss/recordings, named after the date, length and first inputs.");
    if(mixing){
      row(MenuRowView::Kind::Number, g_stream_file.empty() ? "Recorded slots" : utf8(g_stream_file.filename().wstring()), "", "The active mix. Stop it before changing its source.");
      out.back().disabled="In use";
    } else row(MenuRowView::Kind::Number, "File", g_rec_files.empty() ? "No recordings" : utf8(g_rec_files[g_rec_file_idx].stem().wstring()),
        "The .txt to load or stream. Left and Right step through the recordings folder.");
    row(MenuRowView::Kind::Action, "Browse", "Browse", "Choose a TXT recording. Files from other folders are copied into recordings. Use Load or Stream to play it.");
    if(mixing)out.back().disabled="Stop mix first";
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Player side"; r.tip = "Which way the file's inputs face: P1 faces right, P2 faces left. 4 and 6 turn with it.";
      r.choices = {"P1", "P2"}; r.choice = g_rec_side == recordings::kDirLeft ? 1 : 0; out.push_back(std::move(r)); }
    if(mixing)out.back().disabled=g_rec_side==recordings::kDirLeft?"P2":"P1";
    if(mixing)
      row(MenuRowView::Kind::Action, "Play mix", "Play again", "Start the current mix from frame one with a fresh weighted draw. The same option can come up again.");
    else
      row(MenuRowView::Kind::Action, "Load into slot", "Load", "Loads one fixed take for the game's playback button. For a mix, each Load picks a route. All routes must fit 5 to 2400 frames.");
    if (mixing) shortcutHint(binds::MIX_REPLAY);
    row(MenuRowView::Kind::Action, mixing ? "Stop mix" : "Stream to dummy",
        recordings::streamMix() ? "Stop" : (recordings::streamActive() || recordings::streamArmed())
          ? stopLabel(recordings::streamPos(), recordings::streamLen()) : "Start",
        mixing ? "Stop the mix and return Play dummy to normal playback. Your Round Call setting is unchanged."
               : "Stream the selected TXT without using a slot. A fixed recording starts at each round call. A mix rolls on each play and keeps your Round Call setting.");
    const auto stream = binds::row(binds::STREAM_DUMMY);
    if (stream.key || stream.pad) shortcutHint(binds::STREAM_DUMMY);
    else if (recordings::streamActive() || recordings::streamArmed()) shortcutHint(binds::STREAM_STOP);
    else out.back().shortcut_help = std::string(out.back().tip) + " Bind it in Controls, under Recordings and Mixtree.";
    if (visibleRecordingRows()==RECORDINGS_ROW_COUNT) {
      MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Capture side"; r.tip = "The player whose inputs Capture from replay records.";
      r.choices = {"P1", "P2"}; r.choice = g_cap_side; out.push_back(std::move(r));
      row(MenuRowView::Kind::Action, "Capture from replay",
          ReplayManager::instance().captureActive() ? stopLabel(ReplayManager::instance().captureFrames(), 2400) : std::string("Start"),
          "In a replay, records that player's inputs into a .txt, up to 40 seconds.");
    }
    status = recordings::streamMix() ? recordings::mixProgressText() : utf8(g_rec_status);
  } else if (shown == MenuPage::ComboTrials) {
    for (const TrialRowRef& t : trialRows()) {
      switch (t.kind) {
        case TrialRow::Stop:
          if (combo_trials::nativeFight()) row(MenuRowView::Kind::Action, "Stop trial", "Back to training", "Ends the trial and loads training again with the opponent, stage and colors you had.");
          else row(MenuRowView::Kind::Action, "Stop trial", "Stop", "Ends the trial.");
          out.back().section = combo_trials::active() ? utf8(combo_trials::trialName()) : std::string("No combo loaded");
          break;
        case TrialRow::Watch:
          row(MenuRowView::Kind::Action, "Watch demo", combo_trials::watching() ? "Stop" : "Watch", "The combo's own recording plays your character.");
          break;
        case TrialRow::Practice: {
          const int v = combo_trials::trialVersion();
          row(MenuRowView::Kind::Action, v > 0 && v < kNewestVersion ? "Use " + utf8(versionName(v)) : std::string("Use its version"), "Set");
          out.back().tip = "Runs training on the battle version this combo was made on. Applies next time training loads.";
          break;
        }
        case TrialRow::Version: {
          MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Battle version"; r.section = "Versions"; r.tip = "The battle version training runs on, from the next time it loads. Only versions of your saved combos are listed.";
          int sel = 0;
          for (size_t k = 0; k < g_version_choices.size(); k++) {
            r.choices.push_back(k == 0 ? std::string("Current") : utf8(versionName(g_version_choices[k])));
            if (g_version_choices[k] == g_trials_version) sel = static_cast<int>(k);
          }
          r.choice = sel; out.push_back(std::move(r));
          break;
        }
        case TrialRow::Record:
          row(MenuRowView::Kind::Action, "Record a combo", "Record",
              "Opens the game's own Combo Maker recording with your character and this dummy, on the battle version picked above. Save and upload it from the game's menu there.");
          break;
        case TrialRow::Online: {
          MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Online version"; r.tip = "The battle version for Park and room matches, until the main menu. Your opponent needs StriveLabs on the same version.";
          const auto c = onlineChoices();
          for (size_t k = 0; k < c.size(); k++) {
            r.choices.push_back(k == 0 ? std::string("Off") : utf8(versionName(c[k])));
            if (c[k] == combo_trials::onlineVersion()) r.choice = static_cast<int>(k);
          }
          out.push_back(std::move(r));
          break;
        }
        case TrialRow::Combo: {
          const auto& e = g_trials[t.combo];
          row(MenuRowView::Kind::Action, utf8(trialLabel(e)), "Try", "Starts this combo as a trial. Each move lights up as it lands.");
          break;
        }
        case TrialRow::Group: {
          const std::wstring v = versionName(t.version);
          MenuRowView r;
          r.kind = MenuRowView::Kind::Fold;
          r.label = v.empty() ? std::string("Unknown version") : utf8(v) + (t.version == kNewestVersion ? " (current)" : "");
          r.value = std::to_string(t.count) + (t.count == 1 ? " combo" : " combos");
          r.choice = g_trials_open.count(t.version) ? 1 : 0;
          r.tip = "Shows or hides this version's combos.";
          out.push_back(std::move(r));
          break;
        }
      }
    }
    status = utf8(g_trials_status);
  } else if (shown == MenuPage::ComboSearch && g_detail >= 0 && g_detail < static_cast<int>(combo_online::results().size())) {
    row(MenuRowView::Kind::Action, "Back", "Back");
    row(MenuRowView::Kind::Action, "Try", combo_online::busy() ? "Waiting..." : "Try", "Downloads this combo and starts it as a trial.");
    row(MenuRowView::Kind::Action, "Save to Combo Trials", combo_online::busy() ? "Waiting..." : "Keep", "Downloads this combo and keeps it on the Combo Trials page.");
    row(MenuRowView::Kind::Action, "More by this player", "Search", "Searches again for this player's combos only.");
    {
      const auto& r = combo_online::results()[static_cast<size_t>(g_detail)];
      const auto lines = detailLines(r);
      const size_t first_step = lines.size() - r.steps.size();
      for (size_t i = 0; i < lines.size(); i++) {
        MenuRowView t;
        t.kind = MenuRowView::Kind::Text;
        t.label = lines[i];
        if (i == 0) t.section = "Combo";
        if (i == first_step && !r.steps.empty()) t.section = "Steps";
        out.push_back(std::move(t));
      }
    }
    status = utf8(g_search_status);
  } else if (shown == MenuPage::ComboSearch) {
    row(MenuRowView::Kind::Action, "Search Combo Maker", combo_online::busy() ? "Waiting..." : "Search", "Looks up combos for the character you're playing, with the sort and filters below.");
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Sort by"; r.tip = "The order of the results.";
      r.choices = {"Most downloads", "Most likes", "Newest", "Oldest", "Highest clear rate", "Lowest clear rate", "Highest combo number"};
      r.arrows = true; r.choice = g_online_sort; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Field; r.label = "Combo number"; r.tip = "Finds one combo by its number. Leave it empty to search with the filters below.";
      r.value = g_online_number > 0 ? std::to_string(g_online_number) : std::string(); out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Control type"; r.section = "Filters"; r.tip = "Only combos made with this control type for your character.";
      r.choices = {"Any", "Classic", "Nexus"}; r.choice = g_online_nexus; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Opponent"; r.tip = "Only combos made against this character.";
      r.choices.push_back("Anyone");
      for (int k = 0; k < kCharaCount; k++) r.choices.push_back(kCharaNames[k]);
      r.choice = g_online_vs; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Opponent control type"; r.tip = "Only combos made against an opponent on this control type.";
      r.choices = {"Any", "Classic", "Nexus"}; r.choice = g_online_vs_nexus; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Version"; r.tip = "Any battle version, or only combos made on the current one.";
      r.choices = {"Any", "Current only"}; r.choice = g_online_ver; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Type"; r.tip = "Only combos, or only setplay recipes.";
      r.choices = {"Any", "Combo", "Setplay"}; r.choice = g_online_type; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Position"; r.tip = "Only combos tagged corner or midscreen.";
      r.choices = {"Any", "Corner", "Midscreen"}; r.choice = g_online_pos; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Gauge"; r.tip = "Only combos tagged with this tension.";
      r.choices = {"Any", "0%", "50%", "100%"}; r.choice = g_online_gauge; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Situation"; r.tip = "Only combos with this tag from Combo Maker.";
      static const char* const kFallback[] = {"", "Counter hit", "Crouching opponent", "Opponent in the air", "R.I.S.C. max", "Random"};
      r.choices = {"Any"};
      for (int k = 1; k < 6; k++) {
        const std::string name = utf8(combo_online::tagName(kSituationTags[k]));
        r.choices.push_back(name.empty() ? std::string(kFallback[k]) : name);
      }
      r.arrows = true; r.choice = g_online_sit; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Official"; r.tip = "Only combos tagged Official.";
      r.choices = {"Any", "Official only"}; r.choice = g_online_official; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Made by"; r.tip = "Anyone, yourself, your follow, rival or friend lists, or the player picked with More by this player.";
      r.choices = {"Anyone", "Me", "Players I follow", "My rivals", "My friends"};
      if (!g_online_by_id.empty()) r.choices.push_back(g_online_by_name.empty() ? std::string("That player") : g_online_by_name);
      r.arrows = true; r.choice = g_online_by; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Cleared"; r.tip = "Leaves out the combos you already cleared.";
      r.choices = {"Any", "Not cleared by me"}; r.choice = g_online_cleared; out.push_back(std::move(r)); }
    { MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Platform"; r.tip = "Combos from every platform, or only from Steam players.";
      r.choices = {"All", "Steam only"}; r.choice = g_online_platform; out.push_back(std::move(r)); }
    const size_t first_result = out.size();
    if (onlinePageRow()) {
      MenuRowView r; r.kind = MenuRowView::Kind::Choice; r.label = "Page"; r.tip = "The page of results shown below. Each page holds 20 combos.";
      for (int k = 1; k <= 20; k++) r.choices.push_back(std::to_string(k));
      r.arrows = true; r.choice = g_online_page; out.push_back(std::move(r));
    }
    for (const auto& o : combo_online::results()) row(MenuRowView::Kind::Action, onlineLabel(o), "Details", "Opens the combo: its steps, and Try or Save.");
    if (out.size() > first_result) out[first_result].section = "Results";
    status = utf8(g_search_status);
  } else if (shown == MenuPage::Layout) {
    for (size_t i = 0; i < LAYOUT_SUB_COUNT; i++) row(MenuRowView::Kind::Open, utf8(LAYOUT_SUBS[i].label), "Open");
    row(MenuRowView::Kind::Action, "Reset all to defaults", "Reset");
  } else if (isLayoutSubPage(shown)) {
    size_t count = 0;
    const LayoutRowDef* rows = layoutRowsForPage(shown, count);
    for (size_t i = 0; rows && i < count; i++)
      row(MenuRowView::Kind::Number, utf8(rows[i].label), utf8(formatMenuFloat(Settings::float_settings[rows[i].float_idx]->value)));
  }

  };
  // The list is read when the page comes up (mouse or keys), not every frame.
  if (!is_showing) g_trials_last_shown = MenuPage::Root;  // reopening the menu reads the list again
  if (is_showing && (shown == MenuPage::ComboTrials || shown == MenuPage::TimingInput) && g_trials_last_shown != shown) refreshTrials();
  g_trials_last_shown = is_showing ? shown : MenuPage::Root;
  if (is_showing && !settings_search.active()) buildRows(shown, v.rows, v.status);
  // The damage panel's frame rows (Total Action, Attack Startup...) come from the game,
  // which only works them out with its own frame data display on (training setting 87).
  if (is_showing && shown == MenuPage::Tension && Settings::DAMAGE_PANEL.value != 0 && v.status.empty()) {
    const uintptr_t root = combo_trials::saveRoot();
    if (root && *reinterpret_cast<const int32_t*>(root + 0x282D4 + 87 * 4) == 0)
      v.status = "Frame rows need the game's Frame Data display on.";
  }
  if (is_showing && v.status.empty()) {
    if (shown == MenuPage::Tension && !Settings::TENSION_ENABLED.value)
      v.status = "Turn on Show meters to display meter values.";
    if (shown == MenuPage::FrameBar && !Settings::FRAMEBAR.value)
      v.status = "Turn on Show frame bar to see changes.";
  }
  v.page = static_cast<int>(shown);
  v.page_tip = pageTip(shown);
  v.tension_page = shown == MenuPage::Tension;
  v.poppable = isSettingsPage(shown) || shown == MenuPage::Recordings;
  v.tension_on = Settings::TENSION_ENABLED.value != 0;
  v.meters_right = Settings::TENSION_SIDE.value == 1;
  v.meters_snap = Settings::METERS_SNAP.value == 1;
  v.bar_legend = shown == MenuPage::FrameBar && sectionOpen("bar_legend");
  v.bar_compact = compactBar();
  v.version_shown = Settings::VERSION_SHOWN.value != 0;
  v.meters_title = Settings::METERS_TITLE.value;
  v.damage_title = Settings::DAMAGE_TITLE.value;
  v.damage_panel_bg = Settings::DAMAGE_BG.value;
  v.version_title = Settings::VERSION_TITLE.value;
  v.version_panel = Settings::VERSION_BG.value;
  v.version_bg = static_cast<float>(Settings::UI_VERSION_BG.value);
  // The palettes are immutable. Only the selection changes between frames.
  using Legend = std::array<unsigned, std::size(v.bar_colors)>;
  static const auto legends = [] {
    std::array<Legend, std::size(color_palettes)> packed{};
    for (size_t k = 0; k < packed.size(); ++k)
      for (size_t i = 0; i < packed[k].size(); ++i)
        packed[k][i] = packColor(color_palettes[k].state_colors[i]);
    return packed;
  }();
  const auto& legend = legends[Settings::COLOR_SCHEME.value];
  std::copy(legend.begin(), legend.end(), v.bar_colors);
  v.bar_knockdown = Settings::BAR_KNOCKDOWN.value != 0;
  v.meters_under_damage = Settings::METERS_SNAP.value == 2;
  v.damage_at_game = Settings::DAMAGE_AT_GAME.value != 0;
  v.hide_window_decorations = Settings::UI_HIDE_WINDOW_DECORATIONS.value != 0;
  v.compact_windows = Settings::UI_SPACING.value != 0;
  v.theme = static_cast<int>(Settings::UI_THEME.value);
  v.theme_accent = v.theme && Settings::UI_THEME_ACCENT.value == 0;
  v.bar_title = Settings::BAR_TITLE.value;
  v.bar_panel = Settings::BAR_PANEL.value;
  v.bar_centered = Settings::BAR_POSITION.value == 1;
  v.meters_panel = Settings::METERS_PANEL.value;
  v.meters_split = Settings::METERS_SPLIT.value != 0;
  v.replay = ReplayManager::instance().status();
  {
    static constexpr unsigned kAccents[6] = {0xFF0000, 0x2B8CFF, 0x00C8AA, 0xA05AFF, 0xFFBE00, 0xE6E6EB};
    auto byte = [](double x) { return static_cast<unsigned>(std::lround(std::clamp(x, 0.0, 1.0) * 255.0)); };
    auto [red,green,blue] = Settings::customChannels();
    v.custom_rgb = (byte(red->value) << 16) | (byte(green->value) << 8) | byte(blue->value);
    const size_t chosen = v.theme && !v.theme_accent ? Settings::UI_THEME_ACCENT.value - 1 : Settings::UI_ACCENT.value;
    v.accent_rgb = chosen < std::size(kAccents) ? kAccents[chosen] : v.custom_rgb;
    v.opacity = static_cast<float>(Settings::UI_OPACITY.value);
    v.overlay_bg = static_cast<float>(Settings::UI_OVERLAY_BG.value);
    v.damage_bg = static_cast<float>(Settings::UI_DAMAGE_BG.value);
    v.note_bg = static_cast<float>(Settings::UI_NOTE_BG.value);
    v.bar_bg = static_cast<float>(Settings::UI_BAR_BG.value);
    v.timeline_bg = static_cast<float>(Settings::UI_TIMELINE_BG.value);
    v.timeline_title = static_cast<int>(Settings::TIMELINE_TITLE.value);
    v.timeline_panel = static_cast<int>(Settings::TIMELINE_PANEL.value);
    v.picker_seq = g_picker_seq;
  }
  v.mode = Timeline::instance().mode();
  v.recording_profile = recording_profiles.view;
  v.timeline_on = timelineOn();
  v.paused = Timeline::instance().isPaused();
  v.takeover_player = ReplayManager::instance().takeoverPlayer();
  v.recording = ReplayManager::instance().captureActive();
  v.rec_frames = ReplayManager::instance().captureFrames();
  v.rec_status = recordings::streamMix() ? recordings::mixProgressText() : utf8(g_rec_status);
  v.seek_shown = v.mode == 2 && ReplayManager::instance().seekAvailable();
  v.seek_on = v.seek_shown && ReplayManager::instance().seekRange(v.seek_min, v.seek_max, v.seek_pos);
  v.seek_calm.clear();
  if (v.seek_on) ReplayManager::instance().seekPoints(v.seek_origin, v.seek_calm);
  if (v.mode != 0) {
    static bool scanned = false;  // the timeline lists files before the Recordings page is ever opened
    if (!scanned) { scanned = true; refreshRecordingFiles(); }
    if (v.timeline_on) {
      std::string unused;
      buildRows(MenuPage::Recordings, v.rec_rows, unused);
    }
  }
  settings_search.present(v);
  const unsigned mask = is_showing && !v.searching ? g_popped.load() : 0u;
  for (size_t i = 0; i < 32; i++) {
    if (!(mask & (1u << i))) continue;
    MenuPanelView pv;
    pv.page = static_cast<int>(i);
    pv.title = clean(pageLabel(static_cast<MenuPage>(i)));
    for (auto& ch : pv.title) ch = static_cast<char>(ch == '-' ? ' ' : ch);
    { const auto a2 = pv.title.find_first_not_of(' '); const auto b2 = pv.title.find_last_not_of(' ');
      pv.title = a2 == std::string::npos ? "" : pv.title.substr(a2, b2 - a2 + 1); }
    buildRows(static_cast<MenuPage>(i), pv.rows, pv.status);
    v.panels.push_back(std::move(pv));
  }

  std::shared_ptr<const MenuView> next = std::make_shared<const MenuView>(std::move(v));
  std::lock_guard<std::mutex> lock(g_view_mutex);
  g_view.swap(next);
}

bool ModMenu::inputBarEnabled() const { return Settings::INPUT_BAR.value != 0; }
int ModMenu::inputBarRows() const {
  switch (Settings::INPUT_BAR.value) { case 1: return 3; case 2: return 1; case 3: return 2; default: return 0; }
}
int ModMenu::barRows() const {
  switch (Settings::BAR_ROWS.value) { case 1: return 1; case 2: return 2; default: return 3; }
}
int ModMenu::unfoldFrames() const {
  static const int frames[] = {0, 3, 5, 8};
  return frames[std::clamp(static_cast<int>(Settings::BAR_UNFOLD.value), 0, 3)];
}
int ModMenu::foldAfter() const {
  if (compactBar()) return 2;  // compact: everything folds
  static const int frames[] = {10, 5, 3, 2, 30, 1000000};
  return frames[std::clamp(static_cast<int>(Settings::BAR_FOLD_AFTER.value), 0, 5)];
}
bool ModMenu::compactBar() const { return Settings::BAR_COMPACT.value != 0 && imgui_overlay::running(); }
bool ModMenu::unfoldOnlyRecovery() const { return Settings::BAR_UNFOLD_REC.value != 0; }
bool ModMenu::barBlocks() const { return Settings::BAR_BLOCKS.value != 0; }
bool ModMenu::markPerfect() const { return Settings::BAR_PERFECT.value != 0; }
bool ModMenu::markHits() const { return Settings::BAR_HITS.value != 0; }
bool ModMenu::markGaps() const { return Settings::BAR_GAPS.value != 0; }
int ModMenu::damagePanel() const { return imgui_overlay::running() ? static_cast<int>(Settings::DAMAGE_PANEL.value) & 3 : 0; }
bool ModMenu::hideGameDamagePanel() const { return Settings::DAMAGE_HIDE_GAME.value != 0 && Settings::DAMAGE_AT_GAME.value == 0; }
bool ModMenu::countdown() const { return Settings::BAR_COUNTDOWN.value != 0; }
bool ModMenu::markKnockdown() const { return Settings::BAR_KNOCKDOWN.value != 0; }
bool ModMenu::statusLineEnabled() const { return Settings::STATUS_LINE.value != 0; }
float ModMenu::statusLineOpacity() const { return static_cast<float>(Settings::STATUS_BG_OPACITY.value); }
float ModMenu::statusLineSize() const { return static_cast<float>(Settings::STATUS_TEXT_SIZE.value); }
bool ModMenu::barEnabled() const { return Settings::FRAMEBAR.value; }
bool ModMenu::hitboxEnabled() const { return Settings::HITBOXES.value; }
bool ModMenu::fadeEnabled() const { return Settings::FADE.value; }
bool ModMenu::delimEnabled() const { return Settings::DELIM.value; }
bool ModMenu::cancelEnabled() const { return false; }
bool ModMenu::dashEnabled() const { return Settings::SHOW_DASH_FRAMES.value; }
bool ModMenu::oldHurtboxes() const { return Settings::OLD_HURTBOXES.value != 0; }
bool ModMenu::editsKeepToday() const { return Settings::EDITS_KEEP_TODAY.value != 0; }
bool ModMenu::hudKeepsEditors() const { return Settings::HUD_KEEPS_EDITORS.value != 0; }
int ModMenu::oldRiscDamage() const { return Settings::OLD_RISC_DAMAGE.value; }
bool ModMenu::crossupEnabled() const { return Settings::CROSSUP_ENABLED.value; }
double ModMenu::rewindDelaySeconds() const { return Settings::REWIND_DELAY_SECONDS.value; }
double ModMenu::replayAssistSeconds() const { return Settings::REPLAY_ASSIST_SECONDS.value; }
double ModMenu::freeCameraFov() const { return Settings::FREE_CAMERA_FOV.value; }
void ModMenu::nudgeFreeCameraFov(int dir, double from) {
  auto& f = Settings::FREE_CAMERA_FOV;
  const double start = f.value > 0 ? f.value : std::round(from / f.step) * f.step;
  const double to = std::clamp(start + dir * f.step, f.step, f.max_value);
  if (to != f.value) { f.value = to; g_number_unsaved = GetTickCount64(); }
}

int ModMenu::pauseType() const { return Settings::PAUSE_TYPE.value; }

TensionOptions ModMenu::getTensionOptions() const {
  return TensionOptions{
      static_cast<bool>(Settings::TENSION_ENABLED.value),
      static_cast<PlayerDisplayMode>(Settings::TENSION_GAIN.value),
      static_cast<bool>(Settings::TENSION_ADVANTAGE.value),
      static_cast<bool>(Settings::TENSION_ADV_CHANGE.value),
      static_cast<PlayerDisplayMode>(Settings::TENSION_BURST.value),
      static_cast<PlayerDisplayMode>(Settings::TENSION_PULSE.value),
      static_cast<PlayerDisplayMode>(Settings::TENSION_PENALTY.value),
      static_cast<PlayerDisplayMode>(Settings::TENSION_CURRENT.value),
      static_cast<PlayerDisplayMode>(Settings::WALL_DAMAGE.value),
      Settings::TENSION_SIDE.value == 1,
      static_cast<int>(Settings::METERS_DECIMALS.value),
  };
}

LayoutPositions ModMenu::getLayoutPositions() const {
  return LayoutPositions{
      Settings::BAR_POSITION.value == 1 ? 0.5 : Settings::BAR_CENTER_X_RATIO.value,
      Settings::BAR_CENTER_Y_RATIO.value,
      static_cast<int>(Settings::TENSION_LEFT_OFFSET.value),
      static_cast<int>(Settings::TENSION_BOTTOM_GAP.value),
      Settings::DETAIL_MARGIN_T.value,
      Settings::DETAIL_MARGIN_R.value,
      static_cast<int>(Settings::DETAIL_PANEL_WIDTH.value),
  };
}

constexpr int delayAmounts[4] = {0, 20, 30, 60};
int ModMenu::delayAmount() const { return delayAmounts[Settings::DELAY_AMOUNT.value]; }
int ModMenu::inputDelay() const { return Settings::INPUT_DELAY.value; }
int ModMenu::minimumWallDamage(int side) const {
  return side >= 0 && side < 2 ? Settings::MINIMUM_WALL_DAMAGE[side].floor() : -1;
}

unsigned ModMenu::rollWallDamage(bool battle_start) {
  unsigned fresh = 0;
  for (int side = 0; side < 2; ++side) {
    auto& entry = Settings::MINIMUM_WALL_DAMAGE[side];
    if (entry.value != MinimumWallDamageSetting::random) continue;
    static std::mt19937 engine(static_cast<unsigned>(GetTickCount64()));
    entry.update(battle_start, engine);
    if (battle_start) fresh |= 1u << side;
  }
  return fresh;
}

CurrentOptions ModMenu::getScheme() const {
  return CurrentOptions{color_palettes[Settings::COLOR_SCHEME.value],
                        fadeEnabled(), delimEnabled(), cancelEnabled(), crossupEnabled()};
}
