// The catalog is immutable. The same IDs drive gamepad focus, mouse events,
// pop-out panels, search and section resets. Collapsing never renumbers a control.
using WindowKind = imgui_overlay::Window;
using Action = SettingsAction;
unsigned pageId(MenuPage page) { return static_cast<unsigned>(page) << 16; }
bool sectionOpen(const char* key) { return Settings::open_sections.contains(key); }

struct SettingsPageBuilder {
  MenuPage page;
  std::vector<SettingsRowDef> rows;
  const char* group = "";
  bool has_defaults = false;

  void add(SettingsRowDef row, const char* tags = "") {
    row.group = group;
    row.keywords = tags;
    row.id = pageId(page) + static_cast<unsigned>(rows.size()) + 1;
    rows.push_back(row);
    if (row.number || row.setting || row.wall_damage || row.capture >= 0) has_defaults = true;
  }
  void option(const wchar_t* label, SettingsEntry& setting, const char* tags = "") {
    add({L"", label, &setting}, tags);
  }
  void number(const wchar_t* label, FloatSetting& setting, const char* tags = "") {
    add({L"", label, nullptr, &setting}, tags);
  }
  void action(const wchar_t* label, Action a, const char* tags = "") {
    add({L"", label, nullptr, nullptr, a}, tags);
  }
  void bind(int id, const char* tags = "") {
    const auto* label = id < binds::GAME_BASE ? binds::LABELS[id] : binds::G_LABELS[id - binds::GAME_BASE];
    add({L"", label, nullptr, nullptr, Action::None, id}, tags);
  }
  void finish() {
    if (*group && has_defaults && std::string_view(group)!="keys_switch") action(L"Restore defaults", Action::ResetSection);
    group = "";
    has_defaults = false;
  }
  void section(const char* key, const wchar_t* title, const char* tags = "") {
    finish();
    group = key;
    action(title, Action::Group, tags);
  }
  void window(WindowKind kind, SettingsEntry& title, SettingsEntry& panel, FloatSetting& opacity,
              FloatSetting& size, FloatSetting* text = nullptr) {
    number(L"Size", size, "scale");
    if (text) number(L"Text size", *text, "font");
    option(L"Title", title, "header");
    option(L"Background", panel, "panel");
    number(L"Opacity", opacity, "transparency background");
    action(L"Window placement", Action::ResetPosition, "position size reset move drag restore placement");
    rows.back().window = kind;
  }
};

std::vector<SettingsRowDef> makeSettingsPage(MenuPage page) {
  using namespace Settings;
  SettingsPageBuilder q{page};
  switch (page) {
    case MenuPage::FrameBar:
      q.option(L"Show frame bar", FRAMEBAR);
      q.option(L"Rows", BAR_ROWS, "player p1 p2");
      q.option(L"Input bar", INPUT_BAR, "buttons directions");
      q.section("bar_marks", L"Markers", "indicators hits");
      q.option(L"Dash frames", SHOW_DASH_FRAMES);
      q.option(L"Crossups", CROSSUP_ENABLED);
      q.option(L"Frame-perfect marks", BAR_PERFECT);
      q.option(L"Hit marks", BAR_HITS);
      q.option(L"Gap counts", BAR_GAPS);
      q.option(L"Stun countdown", BAR_COUNTDOWN, "recovery");
      q.option(L"Knockdown colors", BAR_KNOCKDOWN, "otg");
      q.section("bar_folding", L"Folding", "long moves");
      q.option(L"Fold after", BAR_FOLD_AFTER, "threshold");
      q.option(L"Compact", BAR_COMPACT);
      q.option(L"Long moves as", BAR_BLOCKS, "one block cells");
      q.option(L"Unfold last frames", BAR_UNFOLD);
      q.option(L"Unfold recovery only", BAR_UNFOLD_REC);
      q.section("bar_colors", L"Colors and borders");
      q.option(L"Color scheme", COLOR_SCHEME, "palette colorblind dustloop classic sf6");
      q.option(L"Fade effect", FADE);
      q.option(L"Segment borders", DELIM);
      q.section("bar_window", L"Frame bar window", "appearance");
      q.option(L"Position", BAR_POSITION, "horizontal center centred centered lock drag");
      q.window(WindowKind::FrameBar, BAR_TITLE, BAR_PANEL, UI_BAR_BG, UI_SCALE_BAR, &UI_BAR_TEXT);
      q.section("bar_legend", L"Legend", "frame colors symbols");
      q.action(L"Legend", Action::Legend);
      break;
    case MenuPage::Tension:
      q.option(L"Show meters", TENSION_ENABLED);
      q.option(L"Tension", TENSION_CURRENT);
      q.option(L"Burst", TENSION_BURST);
      q.option(L"Wall damage", WALL_DAMAGE, "wall stick break");
      q.option(L"Damage panel", DAMAGE_PANEL, "combo damage");
      q.section("meter_details", L"Meter details", "tension");
      q.option(L"Tension gain", TENSION_GAIN);
      q.option(L"Tension advantage", TENSION_ADVANTAGE);
      q.option(L"Advantage change", TENSION_ADV_CHANGE, "tension");
      q.option(L"Tension pulse", TENSION_PULSE);
      q.option(L"Tension penalty", TENSION_PENALTY);
      q.option(L"Decimal places", METERS_DECIMALS);
      q.section("meter_window", L"Meters window", "appearance");
      q.option(L"Windows", METERS_SPLIT, "split p1 p2");
      q.option(L"Position", METERS_SNAP, "snap frame bar under damage");
      q.option(L"Side", TENSION_SIDE, "left right");
      q.window(WindowKind::Meters, METERS_TITLE, METERS_PANEL, UI_OVERLAY_BG, UI_SCALE_METERS);
      q.section("damage_window", L"Damage window", "appearance panel");
      q.option(L"Hide game's panel", DAMAGE_HIDE_GAME, "damage");
      q.option(L"Position", DAMAGE_AT_GAME, "game spot free");
      q.window(WindowKind::Damage, DAMAGE_TITLE, DAMAGE_BG, UI_DAMAGE_BG, UI_SCALE_DAMAGE);
      break;
    case MenuPage::Timeline:
      q.option(L"Show timeline", TIMELINE_ON, "rewind pause play");
      q.option(L"Run on replay startup", TIMELINE_REPLAY, "experimental seek");
      q.action(L"Replay startup uses about 450 MB of extra memory to let you jump back in a replay.", Action::Notice);
      q.section("timeline_window", L"Timeline window", "appearance");
      q.window(WindowKind::Timeline, TIMELINE_TITLE, TIMELINE_PANEL, UI_TIMELINE_BG, UI_SCALE_TIMELINE);
      break;
    case MenuPage::TimingInput:
      q.option(L"Input delay", INPUT_DELAY);
      q.option(L"Slow motion", DELAY_AMOUNT);
      q.action(L"Training runs on", Action::TrainingVersion, "battle version patch");
      q.option(L"Show battle version", VERSION_SHOWN);
      q.section("training_wall_floor", L"Minimum wall damage", "practice wall stick wall break random");
      for (int side = 0; side < 2; ++side) {
        auto* entry = &MINIMUM_WALL_DAMAGE[side];
        q.add({.label = side ? L"P2" : L"P1", .wall_damage = entry, .wall_mode = true},
              "wall damage minimum off fixed random defender reset");
        q.add({.label = side ? L"P2 minimum" : L"P1 minimum", .wall_damage = entry});
      }
      q.section("battle_rules", L"Older battle rules", "versions");
      q.option(L"Edited fighters use today's script", EDITS_KEEP_TODAY, "edits keep today");
      q.option(L"Hurtboxes on hit or block", OLD_HURTBOXES, "blocking");
      q.option(L"R.I.S.C. rules", OLD_RISC_DAMAGE, "risc");
      q.section("version_window", L"Battle version window", "appearance");
      q.window(WindowKind::Version, VERSION_TITLE, VERSION_BG, UI_VERSION_BG, UI_SCALE_VERSION);
      break;
    case MenuPage::Layout:
      q.option(L"Theme", UI_THEME, "imthemes imgui style colors palette skin design light dark");
      q.option(L"Accent color", UI_ACCENT, "ui_theme_accent highlight");
      q.action(L"Custom color", Action::PickColor, "accent picker");
      q.number(L"Panel opacity", UI_OPACITY, "menu transparency");
      q.number(L"Menu size", UI_SCALE, "scale");
      q.option(L"Window spacing", UI_SPACING, "smaller windows padding density compact layout");
      q.option(L"Hide window frames", UI_HIDE_WINDOW_DECORATIONS, "decorations");
      q.action(L"Copy diagnostics", Action::CopyDiagnostics, "report problem log");
      q.section("layout_windows", L"Window layout", "position");
      q.action(L"Undo layout change", Action::LayoutUndo);
      q.action(L"Redo layout change", Action::LayoutRedo);
      q.action(L"Reset all window positions", Action::ResetWindows, "restore sizes");
      q.section("layout_font", L"Font and HUD");
      q.action(L"Overlay font", Action::PickFont, "typeface");
      q.action(L"Reset font", Action::ResetFont, "barlow");
      q.option(L"Keep editors with HUD hidden", HUD_KEEPS_EDITORS, "hide");
      break;
    case MenuPage::Hitboxes:
      q.option(L"Show hitboxes", HITBOXES, "hurtboxes boxes");
      break;
    case MenuPage::Keybinds: {
      q.action(L"Keybind preset", Action::KeyPresets, "bindings profiles controller keyboard swap record play pause advance clear all restore defaults");
      q.bind(binds::MENU, "open menu");
      q.section("keys_switch", L"Preset shortcuts", "global keybind profile keyboard pad switch last toggle");
      for(int id=binds::PRESET_NEXT;id<binds::ROW_COUNT;++id)q.bind(id,"preset shortcut global keyboard controller profile");
      q.section("keys_navigation", L"Menu navigation");
      for (int id : {binds::UP, binds::DOWN, binds::LEFT, binds::RIGHT}) q.bind(id);
      auto extra = [&](int id) { q.bind(id, binds::extras[id - binds::LEGACY_COUNT].tip); };
      extra(binds::BINDS_PAGE);
      q.section("keys_show", L"Show and hide");
      for (int id : {binds::FRAMEBAR, binds::HITBOXES, binds::ONLINE_VERSION, binds::HIDE_HUD}) q.bind(id);
      auto group = [&](binds::Group g) {
        for (const auto& x : binds::extras)
          if (x.group == g && x.id != binds::BINDS_PAGE && x.id != binds::SLOWER && x.id != binds::FASTER)
            q.bind(x.id, x.tip);
      };
      group(binds::Group::Display);
      q.section("keys_pause", L"Pause and step");
      for (int id : {binds::PAUSE, binds::ADVANCE, binds::BOX_PAUSE, binds::BOX_STEP}) q.bind(id);
      extra(binds::SLOWER);
      extra(binds::FASTER);
      q.section("keys_training", L"Training and editors");
      for (int id : {binds::TRAINING_RECORD, binds::TRAINING_PLAYBACK, binds::TRAINING_RESET}) q.bind(id);
      q.bind(binds::COLOR_EDITOR, "colors recolor paint effects");
      q.bind(binds::BOX_EDITOR, "animation pose bone script editor");
      q.bind(binds::RELOAD_SCRIPT);
      q.section("keys_record",L"Recordings and Mixtree","stream to dummy txt profile drill mix");
      group(binds::Group::Recording);
      q.section("keys_animation",L"Animation Editor","quick advanced pose keyframe");
      group(binds::Group::Animation);
      q.section("keys_edit",L"Colors and scripts");
      group(binds::Group::Colors);
      group(binds::Group::Script);
      q.section("keys_shot",L"Fighters and background","hide fighter stage green screen");
      group(binds::Group::Shots);
      q.section("keys_camera", L"Free camera");
      for (int id : {binds::FREE_CAMERA, binds::FREE_CAMERA_WIDER, binds::FREE_CAMERA_NARROWER}) q.bind(id);
      q.number(L"Field of view", FREE_CAMERA_FOV, "fov zoom");
      q.section("keys_rewind", L"Rewind and takeover");
      for (int id : TAKEOVER_HOTKEYS) q.bind(id);
      q.section("keys_timeline", L"Timeline in replays");
      for (int id : {binds::TICK_BACK, binds::TICK_FORWARD, binds::STEP_BACK}) q.bind(id);
      group(binds::Group::Replay);
      break;
    }
    case MenuPage::Takeover:
      q.number(L"Playback delay", REWIND_DELAY_SECONDS, "rewind");
      q.number(L"Replay assist", REPLAY_ASSIST_SECONDS);
      q.option(L"Status line", STATUS_LINE, "mix playback ready playing finished recording");
      q.action(L"Use custom buttons", Action::TakeoverToggle, "controls");
      q.section("takeover_messages", L"Status and messages");
      q.number(L"Status opacity", STATUS_BG_OPACITY, "transparency");
      q.number(L"Status text size", STATUS_TEXT_SIZE);
      q.number(L"Message opacity", UI_NOTE_BG, "notifications transparency on-screen");
      q.section("takeover_keys", L"Rewind and takeover hotkeys");
      for (int id : TAKEOVER_HOTKEYS) q.bind(id);
      q.section("takeover_buttons", L"Takeover buttons", "custom controls");
      for (int id = 0; id < binds::G_COUNT; ++id) q.bind(binds::GAME_BASE + id);
      break;
    default: break;
  }
  q.finish();
  return std::move(q.rows);
}

const std::vector<SettingsRowDef>& catalog(MenuPage page) {
  static const auto pages = [] {
    std::array<std::vector<SettingsRowDef>, ROOT_PAGE_COUNT> r;
    for (size_t i = 0; i < ROOT_PAGE_COUNT; ++i) r[i] = makeSettingsPage(ROOT_PAGES[i].page);
    return r;
  }();
  const size_t i = rootIndexForPage(page);
  static const std::vector<SettingsRowDef> empty;
  return ROOT_PAGES[i].page == page ? pages[i] : empty;
}

std::vector<SettingsRowDef> settingsRowsForPage(MenuPage page) {
  if (!imgui_overlay::running()) return hudSettingsRows(page);
  std::vector<SettingsRowDef> rows;
  const auto& all = catalog(page);
  rows.reserve(all.size());
  bool expanded = true;
  for (const auto& def : all) {
    if (def.action == Action::Group) expanded = sectionOpen(def.group);
    else if (!expanded) continue;
    if (def.wall_damage && !def.wall_mode && def.wall_damage->mode() != 1) continue;
    rows.push_back(def);
    if (def.setting == &Settings::UI_ACCENT) rows.back().setting = &Settings::activeAccent();
  }
  return rows;
}
