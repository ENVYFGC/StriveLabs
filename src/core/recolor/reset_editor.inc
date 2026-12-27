// An effect edit belongs to the slot, not to whichever body part happened to
// be displayed. Save and recovery already handle g_unsaved_slots separately.
void markEffectPalette(const std::string& slot) {
  g_unsaved_slots.insert(slot);
  g_recovery_due = true;
  g_recovery_change = Clock::now();
  g_view_dirty = true;
}

void syncEffectPalette(const std::string& slot, const effect_reset::Colors& palette) {
  if (g_fx_saved[slot] == palette) return;
  g_fx_saved[slot] = palette;
  if (auto it = g_fx_slots.find(slot); it != g_fx_slots.end())
    effect_reset::applyPalette(it->second.list, palette, [](FxColor& f) { fxApply(f); });
  markEffectPalette(slot);
  auto checkpoint = g_fx_checkpoint.find(slot);
  if (checkpoint == g_fx_checkpoint.end() || checkpoint->second != palette || g_fx_restore.count(slot)) return;
  std::error_code ec;
  std::filesystem::remove(recoveryDir(chrOf(slot)) / (colorOf(slot) + "_effects.txt"), ec);
  if (!ec) g_unsaved_slots.erase(slot);
}

void resetSlotEffects(const Target& t, const effect_reset::Editor& editor, bool restore,
                      const effect_reset::Matches* selection = nullptr) {
  const auto slot = slotOf(t);
  if (!editor.ready || editor.slot != slot || slot != g_cap_slot || slot != g_fx_for ||
      !g_fx_saved.count(slot) || effect_reset::backupPath(g_dir, editor).empty()) {
    g_status = "Wait for this color to finish loading.";
    return;
  }
  const effect_reset::Snapshot before{g_fx_saved.at(slot), g_cap_saved};
  effect_reset::Snapshot next;
  if (selection) {
    next = before;
    if (restore || !effect_reset::removeMatches(*selection, editor, g_cap_gen, next.fx, next.cap)) {
      g_status = "The selected effects changed. Check the matches again. Nothing was reset.";
      return;
    }
  }
  if (restore && !effect_reset::readSnapshot(effect_reset::backupPath(g_dir, editor), editor, next)) {
    g_status = "The previous effects could not be read. Nothing changed.";
    return;
  }
  if (restore && before == next) {
    g_status = "These effects are already restored.";
    return;
  }
  if (!restore && before.empty()) {
    g_status = "This color has no effect edits.";
    return;
  }
  if (!before.empty() && !effect_reset::writeSnapshot(g_dir, editor, before)) {
    g_status = "Could not back up this color's effects. Nothing changed.";
    return;
  }
  // Use the complete saved maps, including filtered, advanced, and not-yet-
  // loaded entries. capSync restores material copies and emitter originals.
  pushUndo(t, kResetEffects, -1);
  syncEffectPalette(slot, next.fx);
  capSync(next.cap);
  if (!selection) {
    g_cap_queue.clear();
    g_mat_queue.clear();
  }
  if (restore) {
    std::set<std::string> paths;
    for (const auto& [k, rgb] : next.cap)
      if (k.find("\t@") == std::string::npos) paths.insert(k.substr(0, k.find('\t')));
    g_cap_queue.assign(paths.begin(), paths.end());
    g_cap_queue_slot = slot;
    g_mat_owed = true;
  }
  checkEffectHistory(slot);
  ++g_cap_gen;  // discard picker events issued against the old rows
  g_view_dirty = true;
  g_status = selection ? std::to_string(selection->count()) +
              (selection->count() == 1 ? " effect edit reset. " : " effect edits reset. ") +
              "Replay the move. Save to keep or Undo to restore." :
             restore ? "Previous effects restored. Replay the move. Save to keep." :
             g_cap_unsaved || g_unsaved_slots.count(slot)
                 ? "Effects reset. Replay the move. Save to keep or Undo to restore."
                 : "Effect edits cleared. Replay the move. Undo restores them.";
}
