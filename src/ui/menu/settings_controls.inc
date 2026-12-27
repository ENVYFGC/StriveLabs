// Game thread only. The HUD fallback never sees folded rows.
const SettingsRowDef* lookupSetting(MenuPage page, unsigned id) {
  const auto& rows = catalog(page);
  const auto n = id & 0xffffu;
  if (n == 0 || n > rows.size() || rows[n - 1].id != id) return nullptr;
  return &rows[n - 1];
}

int visibleIndex(const std::vector<SettingsRowDef>& rows, unsigned id) {
  for (size_t i = 0; i < rows.size(); ++i) if (rows[i].id == id) return static_cast<int>(i) + 1;
  return -1;  // the menu reserves index zero for Back
}

int restoreFocus(MenuPage page, unsigned id) {
  const auto* entry = lookupSetting(page, id);
  if (!entry) return 0;
  const auto visible = settingsRowsForPage(page);
  const int at = visibleIndex(visible, id);
  if (at > 0) return at;
  for (const auto& row : visible)
    if (row.action == Action::Group && std::string_view(row.group) == entry->group)
      return visibleIndex(visible, row.id);
  return 0;
}

const char* blockedReason(const SettingsRowDef& d) {
  using namespace Settings;
  if (!d.id) return "";  // HUD
  if (binds::isSwitch(d.capture) && key_presets.blocked) return "Presets unavailable";
  if (d.setting == &BAR_FOLD_AFTER && BAR_COMPACT.value) return "Compact controls folding";
  if (d.setting == &BAR_UNFOLD_REC && !BAR_UNFOLD.value) return "Choose last frames first";
  if (d.setting == &TENSION_SIDE && METERS_SPLIT.value) return "Separate P1 and P2 windows";
  if (d.setting == &TENSION_SIDE && METERS_SNAP.value == 2) return "Follows damage panel";
  if (DAMAGE_AT_GAME.value && (d.setting == &DAMAGE_TITLE || d.setting == &DAMAGE_BG ||
      d.number == &UI_DAMAGE_BG || d.number == &UI_SCALE_DAMAGE ||
      (d.action == Action::ResetPosition && d.window == WindowKind::Damage))) return "Set position to Free";
  if (d.action == Action::ResetPosition && d.window == WindowKind::Meters && METERS_SNAP.value) return "Set position to Free";
  if ((d.capture == binds::STEP_BACK || d.capture == binds::TICK_BACK || d.capture == binds::TICK_FORWARD) &&
      !replayTimelineOn()) return "Enable replay startup";
  if (!STATUS_LINE.value && (d.number == &STATUS_BG_OPACITY || d.number == &STATUS_TEXT_SIZE)) return "Turn on Status line";
  if (d.number) {
    const auto hidden = [](const SettingsEntry& bg) { return bg.value == 2 || (bg.value == 0 && UI_HIDE_WINDOW_DECORATIONS.value); };
    if ((d.number == &UI_BAR_BG && hidden(BAR_PANEL)) || (d.number == &UI_OVERLAY_BG && hidden(METERS_PANEL)) ||
        (d.number == &UI_DAMAGE_BG && hidden(DAMAGE_BG)) || (d.number == &UI_VERSION_BG && hidden(VERSION_BG)) ||
        (d.number == &UI_TIMELINE_BG && TIMELINE_PANEL.value == 2)) return "Background hidden";
  }
  return "";
}

const char* blockedTip(const SettingsRowDef& d, const char* reason) {
  if (d.setting == &Settings::BAR_FOLD_AFTER)
    return "Compact uses a two-frame threshold and respects the last frames you keep. Turn off Compact to use your saved Fold after value.";
  if (d.setting == &Settings::BAR_UNFOLD_REC) return "Set Unfold last frames to 3, 5 or 8 before limiting it to recovery.";
  if (binds::isSwitch(d.capture)) return "Check StriveLabs_keybinds.txt before assigning preset shortcuts.";
  if (d.capture >= 0) return "Enable Run on replay startup in Timeline to use these shortcuts.";
  if (d.setting == &Settings::TENSION_SIDE) return "Side applies to one meters window, free or on the frame bar.";
  if (std::string_view(reason) == "Background hidden") return "Set Background to Shown to adjust opacity. Your previous value is saved.";
  if (std::string_view(reason) == "Set position to Free") return "This window follows another panel. Set Position to Free to change its layout.";
  return reason;
}

unsigned reset_review = 0;
bool changedSetting(const SettingsRowDef& d) {
  if (d.setting) return d.setting->value != d.setting->default_value;
  if (d.wall_damage && d.wall_mode) return d.wall_damage->mode() != 0;
  if (d.number) return std::fabs(d.number->value - d.number->default_value) > 0.000001;
  return d.capture >= 0 && !binds::isDefault(d.capture);
}

struct SectionInfo {
  std::string label, names;
  int count = 0, changed = 0;
};
SectionInfo inspectSection(MenuPage page, std::string_view group, bool details) {
  SectionInfo info;
  for (const auto& row : catalog(page)) {
    if (group != row.group) continue;
    if (row.action == Action::Group) { if (details) info.label = clean(row.label); continue; }
    if (row.action == Action::ResetSection || row.action == Action::Legend) continue;
    if (row.wall_damage && !row.wall_mode) continue;
    ++info.count;
    if (!changedSetting(row)) continue;
    if (details) {
      if (info.changed) info.names += ", ";
      info.names += clean(row.label);
    }
    ++info.changed;
  }
  return info;
}

void reviewReset(MenuPage page, const SettingsRowDef& row, bool confirm) {
  const bool armed = reset_review == row.id;
  reset_review = 0;
  if (row.action == Action::ResetWindows) {
    if (!armed && !confirm) reset_review = row.id;
    if (armed && confirm) {
      layoutMark();
      Settings::resetLayout();
      imgui_overlay::resetWindows();
    }
    return;
  }
  if (row.action != Action::ResetSection || !row.group[0] || !sectionOpen(row.group)) return;
  if (!armed) {
    if (!confirm && inspectSection(page, row.group, false).changed) reset_review = row.id;
    return;
  }
  if (!confirm) return;
  if (page == MenuPage::Keybinds) {
    auto proposed = binds::currentMapping();
    auto defaults = binds::defaultMapping();
    std::array<bool, binds::COUNT> restoring{};
    for (const auto& d : catalog(page)) {
      const int id = d.capture;
      if (std::string_view(d.group) != row.group || id < 0 || id >= binds::COUNT || !changedSetting(d)) continue;
      restoring[id] = true;
      proposed.keys[id] = defaults.keys[id];
      proposed.pads[id] = defaults.pads[id];
    }
    if (!key_presets.canRestore(proposed)) return;
    for (int id = 0; id < binds::COUNT; ++id) {
      if (!restoring[id]) continue;
      for (int j = 0; j < binds::COUNT; ++j) {
        if (j == id || !KeyPresets::clashes({proposed.keys[id], proposed.pads[id]},
                                           {proposed.keys[j], proposed.pads[j]})) continue;
        key_presets.error = utf8(binds::LABELS[id]) + " conflicts with " + utf8(binds::LABELS[j]) + ". Clear that binding first.";
        imgui_overlay::note(key_presets.error);
        return;
      }
    }
  }
  for (const auto& d : catalog(page)) {
    if (std::string_view(d.group) != row.group || !changedSetting(d)) continue;
    if (d.setting) d.setting->value = d.setting->default_value;
    else if (d.number) d.number->reset();
    else if (d.wall_damage) d.wall_damage->reset();
    else if (d.capture >= 0) binds::restoreDefault(d.capture);
  }
  Settings::saveConfig();
}

bool presentSpecial(MenuPage page, const SettingsRowDef& d, MenuRowView& r) {
  r.id = d.id;
  r.disabled = blockedReason(d);
  if (*r.disabled) r.tip = blockedTip(d, r.disabled);
  if (d.action == Action::KeyPresets) {
    r.kind = MenuRowView::Kind::Preset;
    r.value = key_presets.slots[key_presets.active].name;
    r.tip = "Left and Right switch presets. To switch with the menu closed, open Preset shortcuts. Edits stay in the active preset.";
    return true;
  }
  if (d.action == Action::Group) {
    r.kind = MenuRowView::Kind::Fold;
    r.choice = sectionOpen(d.group);
    const auto info = inspectSection(page, d.group, false);
    if (info.count) r.value = std::to_string(info.count) + (info.count == 1 ? " option" : " options");
    r.tip = r.choice ? "Click or press Left to close this section." : "Click or press Right to open this section.";
    return true;
  }
  if (d.action == Action::Legend) {
    r.kind = MenuRowView::Kind::Legend;
    r.tip = "The frame bar uses these colors and marks. Close the section to hide the legend.";
    return true;
  }
  if (d.id && d.action == Action::ResetWindows) {
    r.kind = MenuRowView::Kind::Reset;
    r.layout_reset = true;
    r.confirming = reset_review == d.id;
    r.value = "All windows return to their original positions and sizes. Colors and shortcuts stay the same.";
    r.tip = r.confirming ? "Press Left to confirm or Right to cancel. Leaving the row also cancels."
                         : "Review before resetting the whole layout. For one window, use Restore in its settings.";
    return true;
  }
  if (d.action == Action::ResetSection) {
    r.kind = MenuRowView::Kind::Reset;
    const auto info = inspectSection(page, d.group, true);
    r.label = info.label;
    r.confirming = reset_review == d.id && info.changed;
    r.value = info.names;
    r.choice = info.changed;
    r.tip = !info.changed ? "This section already uses its defaults." : r.confirming
      ? "Press Left to confirm or Right to cancel. Leaving the row also cancels."
      : "Review the changed settings in this section before resetting them. Other sections and window positions stay as they are.";
    return true;
  }
  if (d.action == Action::ResetPosition) {
    r.kind = MenuRowView::Kind::Action;
    r.value = "Restore";
    if (!*r.disabled) r.tip = "Drag the title or resize an edge with the menu open. Restore returns just this window to its original position and size.";
    return true;
  }
  if (d.setting == &Settings::TIMELINE_TITLE || d.setting == &Settings::TIMELINE_PANEL)
    r.tip = "The Timeline stays interactive. Default keeps its frame visible. Point at it to show the window controls.";
  return false;
}
