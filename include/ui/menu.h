#pragma once

#include "draw_utils.h"
#include "replay_manager.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct Palette {
  FLinearColor projectile_color;
  FLinearColor background_color;
  FLinearColor state_colors[11];
};

struct CurrentOptions {
  const Palette& palette;
  bool show_fade;
  bool show_delim;
  bool show_cancels;
  bool show_crossups;
};

enum class PlayerDisplayMode {
  Disabled = 0,
  P1 = 1,
  P2 = 2,
  Both = 3,
};

struct TensionOptions {
  bool enabled;
  PlayerDisplayMode gains;
  bool show_advantage;
  bool show_adv_change;
  PlayerDisplayMode bursts;
  PlayerDisplayMode pulses;
  PlayerDisplayMode penalties;
  PlayerDisplayMode current_tension;
  PlayerDisplayMode wall_damage;
  bool right_side;  // mirror the box to the other side of the frame bar anchor
  int decimals;     // digits after the decimal point for gain, burst, tension...
};

// Positions for the two repositionable overlays.
//
// Coordinate systems are intentionally kept distinct here:
//
//   framebar_center_x_ratio  — screen-space anchor, 0.0 = left edge, 1.0 = right edge
//   framebar_center_y_ratio  — screen-space anchor, 0.0 = top edge,  1.0 = bottom edge
//
//   tension_left_offset      — draw-space horizontal offset from the framebar anchor
//   tension_bottom_gap       — draw-space vertical gap between the tension box bottom
//                              edge and the top of the framebar background rect.
//                              Positive = further above the bar.
//
// The tension box uses the same DrawContext anchor as the framebar, so both
// overlays move together when the bar is repositioned.  tension_left_offset and
// tension_bottom_gap only describe the tension box's position *relative to the bar*.
struct LayoutPositions {
  double framebar_center_x_ratio;
  double framebar_center_y_ratio;
  int tension_left_offset;   // draw-space units, negative = left of center
  int tension_bottom_gap;    // draw-space units, positive = above bar top edge
  double detail_margin_t;    // draw-space units from screenTopEdge()  (Y position)
  double detail_margin_r;    // draw-space units from screenRightEdge() (right inset)
  int detail_panel_width;    // draw-space width of the detail panel (default 903)
};

struct PressedKeys {
  bool toggle_framebar;
  bool toggle_hitbox;
  bool toggle_menu;
  bool go_up;
  bool go_down;
  bool rotate_right;
  bool rotate_left;
};


// What the ImGui menu draws. Built on the game thread at the end of each menu
// update and copied under a lock by the render thread, so ImGui never touches
// live menu state. Strings are UTF-8.
struct MenuRowView {
  enum class Kind { Back, Open, Choice, Action, Number, Bind, Text, Fold, Field, Result, Reset, Legend, Preset, Theme } kind = Kind::Open;  // Text: a line to read, no control
  std::string label;
  std::string section;               // heading before this row; not a selectable row
  std::string value;                 // Action/Number/Bind/Open text
  std::vector<std::string> choices;  // Choice options, cleaned of the old "<  >" padding
  int choice = -1;                   // selected index for Choice
  bool capturing = false, capturing_pad = false;  // device selected on a Bind row
  const char* tip = "";              // help text, "" = none
  bool caution = false;
  bool arrows = false;
  bool ranged = false;               // Number with a range: drawn as a slider
  std::optional<int> integer;        // editable Number, -1 displays Off
  bool live = true;                  // applied while dragging (false: when the handle is let go)
  double num = 0, lo = 0, hi = 0, step = 0;
  unsigned id = 0;  // fixed catalog identity, independent of expanded sections
  const char* disabled = "";  // reason shown in place of an inactive control
  bool confirming = false, layout_reset = false;
  bool collecting_pad = false;
  std::string shortcut_help;        // owned by this snapshot, including after a row copy
  const char* help() const { return shortcut_help.empty() ? tip : shortcut_help.c_str(); }
};

// A page popped out into its own ImGui window.
struct MenuPanelView {
  int page = 0;
  std::string title;
  std::vector<MenuRowView> rows;
  std::string status;
};

struct KeyPresetView {
  unsigned revision = 0;
  int active = 0, swappable = 0;
  std::vector<std::string> names, jumps;
  std::array<std::string, 4> keys{}, pads{}; // Record, Play, Pause, Advance
  std::string notice;
  bool blocked = false, can_undo = false, recovery = false;
};

struct RecordingProfileView {
  unsigned revision = 0;
  bool standalone = false;  // opened by shortcut, independent of F5 and the timeline
  bool review = false, failed = false, can_undo = false, mix_file = false, stream_only = false, slots_changed = false;
  std::string stream_side;
  std::string name, notice;
  std::array<std::string,5> current{}, incoming{};  // empty string = empty slot
  std::array<uint32_t,5> weights{};
  std::array<std::string,5> openings{};
};

struct MenuView {
  KeyPresetView key_presets;
  std::shared_ptr<const RecordingProfileView> recording_profile;
  bool showing = false;
  bool searching = false, capturing_key = false;
  unsigned search_epoch = 0, reveal_epoch = 0;
  int page = 0;              // page shown in the right pane (MenuPage value)
  bool poppable = false;     // that page can be popped out into its own window
  bool tension_page = false; // its header button toggles the tension overlay window instead
  bool tension_on = false;   // Tension Overlay setting
  bool meters_right = false; // Overlay Side setting: put the meters window on the right
  bool meters_snap = false;  // Layout: keep the meters window on top of the frame bar
  bool bar_centered = false; // keep the frame bar horizontally centered on screen
  bool bar_legend = false;   // Frame Bar page: the legend under the settings
  bool version_shown = false;  // the battle version's small window
  // Each window's own look while the menu is closed, as bar_title / bar_panel.
  int meters_title = 0, damage_title = 0, damage_panel_bg = 0, version_title = 0, version_panel = 0;
  float version_bg = 0.84f;  // battle version background alpha
  bool bar_compact = false;  // folded compact mode is on (its marks go in the legend)
  unsigned bar_colors[11] = {};  // the frame bar's state colors, IM_COL32 layout
  bool bar_knockdown = true;
  bool meters_under_damage = false;  // or right under the damage panel (each side under its own)
  bool damage_at_game = false;       // damage windows where the game draws its own panel
  // Appearance
  bool hide_window_decorations = false; // hide passive overlay chrome while the menu is closed
  bool compact_windows = false;
  int theme = 0; // 0 restores StriveLabs, the remaining IDs are stable ImThemes entries.
  bool theme_accent = false;
  // Frame bar's own look while the menu is closed, 0 = like the other windows.
  int bar_title = 0;  // 1 shown, 2 only the accent line, 3 hidden
  int bar_panel = 0;  // 1 shown, 2 hidden
  int meters_panel = 0;  // the same for the meters
  bool meters_split = false;  // a meters window for each side
  ReplayManager::Status replay;  // takeover state for the status line and the prompt
  unsigned accent_rgb = 0xFF0000;  // 0xRRGGBB
  unsigned custom_rgb = 0xFF0000;
  float opacity = 0.94f;           // panel background alpha
  float overlay_bg = 0.84f;        // meters background alpha
  float damage_bg = 0.84f;         // damage panel background alpha
  float note_bg = 0.84f;           // on-screen messages background alpha
  float bar_bg = 0.84f;            // frame bar background alpha
  int picker_seq = 0;              // changes when the custom color picker should open
  // Timeline window
  int mode = 0;              // 0 = other, 1 = training, 2 = replay
  bool timeline_on = true;
  int timeline_title = 0, timeline_panel = 0;
  float timeline_bg = 0.94f;
  bool paused = false;
  std::optional<int> takeover_player;
  bool recording = false;
  unsigned rec_frames = 0;
  std::string rec_status;
  std::vector<MenuRowView> rec_rows;  // Recordings page rows, for the timeline window
  bool seek_shown = false, seek_on = false;
  int seek_min = 0, seek_max = 0, seek_pos = 0, seek_origin = 0;
  std::vector<int> seek_calm;
  std::vector<MenuPanelView> panels;
  int nav = 0;               // highlighted entry in the side menu
  bool nav_focus = true;     // true on the root page: the cursor is in the side menu
  bool back_focus = false;   // in a page, on the hidden Back row: shown on the side menu entry
  std::vector<std::string> nav_items;
  std::string title;
  std::vector<MenuRowView> rows;
  int cursor = 0;            // selected row in the right pane, -1 = none (rows never include Back)
  std::string status;
  const char* page_tip = "";
  float x_ratio = 0.5f, y_ratio = 0.5f, extra_width = 0.0f;
};

// Mouse actions from the ImGui menu, applied on the game thread in update().
struct MenuClick {
  enum class Type { OpenNav, Row, SetChoice, Move, TensionWindow, CloseMenu, Find, FindStep, FindOpen, FindClear, PresetUse, PresetNew, PresetRename, PresetDelete, PresetClear, PresetDefaults, PresetUndo, BindClear, BindCancel,
                    ProfileSave, ProfileReview, ProfileStream, StreamSlots, ProfileLoad, ProfileBack, ProfileUndo, ProfileClose,
                    TlRewind, TlSetPoint, TlPlay, TlStep, TlRecord, TlShow, BarWindow, SetColor, VersionWindow, TlSeek, SetNumber } type;  // SetColor: a = 0xRRGGBB  // Move: a, b = center x, y ratio * 10000
  int a = 0;          // nav index or row index
  int b = 0;          // Row direction, SetChoice index, or SetNumber value
  int page = -1;      // Row / SetChoice in a popped-out window: that window's page
  unsigned id = 0;    // discard stale actions rather than applying to a different row
  std::string query;  // finder text or a proposed preset name
  std::array<uint32_t,5> weights{}; // Weights in the recording dialog at the time of the click.
};

class ModMenu {
  DrawContext tool;

  bool is_showing = false;
  int cursor_position = 0;
  size_t current_page = 0;
  std::atomic<uint64_t> rewind_point_notification_until{0};

  void changeSetting(size_t idx, bool right=true);
  void buildView();
  void applyClick(const MenuClick& click);
  void updateInner(PressedKeys data);
  void openSearchResult(unsigned id);
  void drawLayoutGhost(int page);   // layout sub-page preview boxes, drawn on the HUD
  bool hud_panel = true;            // false while ImGui draws the menu

  ModMenu();
public:
  ~ModMenu();
  static ModMenu& instance();

  void update(PressedKeys data);
  void draw();

  void notifyRewindPointCreated();
  bool isRewindPointNotificationVisible() const;

  bool isShowing() const { return is_showing; }
  bool takesInput() const;
  void setMinimized(bool minimized);
  void setPresetEditing(bool active);
  void presetShortcut(int request, bool hardPaused);
  void runShortcut(int action);
  void replayStarted();
  bool takeRestore();
  bool replayTimeline() const;
  int takeFileWindow();
  bool fileWindowOpen() const;
  void setFileWindowOpen(bool open);
  std::filesystem::path fileWindowDir(bool font) const;
  void fileWindowPick(const std::filesystem::path& file, bool font);
  void hide();                           // game thread: close the menu (left training / replay)
  std::shared_ptr<const MenuView> view() const;  // render thread: the latest snapshot
  // Game thread, outside the mod's fights: the snapshot from the current settings, so
  // what the overlay shows there (online) follows them without a training fight first.
  void refreshView() { buildView(); }
  void savePending(bool now = false);
  void click(const MenuClick& click);    // render thread: queue a mouse action
  void setPopped(unsigned mask);         // render thread: bit per MenuPage shown in its own window
  static std::filesystem::path dataDir(); // ue4ss folder (fonts, logo, config)
  static float uiScale(int which = 0);    // size setting: 0 menu, 1 meters, 2 frame bar, 3 timeline, 4 damage, 5 version
  static float barTextScale();
  static std::string overlayFont();       // meters and frame bar font file in StriveLabs_fonts, "" = Barlow (any thread)
  static bool fileTips();
  static void setFileTips(bool on);
  bool barEnabled() const;
  bool inputBarEnabled() const;
  int inputBarRows() const;   // bits: 1 = P1's input row, 2 = P2's
  int barRows() const;        // bits: 1 = P1's frame bar row, 2 = P2's
  int unfoldFrames() const;   // last frames of a folded stretch shown as cells, 0 = off
  int foldAfter() const;      // stretches longer than this many frames fold
  bool compactBar() const;    // folded compact mode: one number per cell, brackets, punish window
  bool unfoldOnlyRecovery() const;  // the last frames kept unfolded only on recovery
  bool barBlocks() const;     // long stretches drawn as one block
  bool markPerfect() const;   // frame perfect moves marked on the bar
  bool markHits() const;      // the active frame a move connected on, and what a later one would give
  bool markGaps() const;      // free frames between two stuns numbered
  int damagePanel() const;           // sides with the game's training damage panel in our windows: bit 1 = 1P, 2 = 2P
  bool hideGameDamagePanel() const;  // and the game's own one hidden
  bool countdown() const;     // frames of stun and recovery left, while both sides are stuck
  bool markKnockdown() const;
  bool statusLineEnabled() const;
  float statusLineOpacity() const;  // black background behind the status line, 0..1
  float statusLineSize() const;     // status line text size, 1 = normal
  bool hitboxEnabled() const;
  bool fadeEnabled() const;
  bool delimEnabled() const;
  bool cancelEnabled() const;
  bool dashEnabled() const;
  bool oldHurtboxes() const;
  int oldRiscDamage() const;
  bool editsKeepToday() const;
  bool hudKeepsEditors() const;
  int pauseType() const;
  int delayAmount() const;
  int inputDelay() const;
  unsigned rollWallDamage(bool battle_start);  // sides to initialize once on this battle start
  int minimumWallDamage(int side) const;  // -1 leaves the game's value alone
  double rewindDelaySeconds() const;
  double replayAssistSeconds() const;
  double freeCameraFov() const;
  void nudgeFreeCameraFov(int dir, double from);
  bool crossupEnabled() const;
  TensionOptions getTensionOptions() const;
  LayoutPositions getLayoutPositions() const;

  CurrentOptions getScheme() const;
};

// A battle version as the game counts them (39 = 5.03), as "Ver. 5.03".
std::string battleVersionName(int index);
