  // Only explicitly edited effect files belong to this save. Two files for one
  // slot move as a unit, independent of body, paint, other slots and bakes.
  bool persistEffects(const std::string& slot, bool recovery) {
    namespace cf = color_files;
    if (effect_reset::localScope(slot).empty()) return false;
    const bool palette=g_unsaved_slots.count(slot)!=0;
    const bool live=g_cap_unsaved && g_cap_slot==slot;
    const auto pending=g_cap_staged.find(slot);
    const bool captured=live || pending!=g_cap_staged.end() || g_cap_restore.count(slot);
    if ((palette && g_fx_unread.count(slot)) || (captured && g_cap_unread.count(slot))) return false;
    const int project=mod_projects::current.load();
    const auto chr=chrOf(slot), color=colorOf(slot);
    const auto dir=recovery?recoveryDir(chr):savedDir(chr);
    cf::Selection only;
    cf::Items before, next;
    std::lock_guard<std::mutex> guard(g_files_m);
    auto prepare=[&](const std::string& suffix, const effect_reset::Colors* colors, const auto& restores) {
      const auto path=restores.find(slot);
      if (!colors && path==restores.end()) return false;
      if (recovery && !colors) return true; // an existing recovery that has not been loaded
      const bool cap=suffix=="captured.txt";
      effect_reset::Colors check;
      if (colors) {
        const auto encoded=effect_reset::formatRows(*colors);
        std::istringstream stream(encoded);
        if (!effect_reset::parseRows(stream,cap,check) || check!=*colors) return false;
        if (recovery || !colors->empty()) next[suffix]={encoded.begin(),encoded.end()};
      } else {
        cf::Bytes raw;
        if (!cf::read(path->second,raw)) return false;
        std::istringstream stream(std::string(raw.begin(),raw.end()));
        if (!effect_reset::parseRows(stream,cap,check)) return false;
        if (!check.empty()) next[suffix]=std::move(raw);
      }
      only.insert(suffix);
      return true;
    };
    const auto fx=g_fx_saved.find(slot);
    if (palette && !prepare("effects.txt",fx==g_fx_saved.end()?nullptr:&fx->second,g_fx_restore)) return false;
    const auto* cap=live?&g_cap_saved:pending==g_cap_staged.end()?nullptr:&pending->second;
    if (captured && !prepare("captured.txt",cap,g_cap_restore)) return false;
    if (only.empty()) return true;
    if (!cf::readSlot(dir,color,before,&only) || project!=mod_projects::current.load()) return false;
    if (!recovery) {
      for (const auto& suffix : only) {
        const bool isCap=suffix=="captured.txt";
        effect_reset::Colors old;
        if (const auto src=before.find(suffix); src!=before.end()) {
          std::istringstream stream(std::string(src->second.begin(),src->second.end()));
          if (!effect_reset::parseRows(stream,isCap,old)) return false;
        }
        // A different program or instance changed these files since they were
        // loaded. Do not replace an edit the player has never seen.
        if (isCap) {
          if (live && g_cap_checkpoint_slot==slot && g_cap_checkpoint!=old) return false;
          if (!live && g_cap_staged_base.count(slot) && g_cap_staged_base.at(slot)!=old) return false;
        } else if (g_fx_checkpoint.count(slot) && g_fx_checkpoint.at(slot)!=old) return false;
      }
    }
    std::string error;
    cf::Replace change;
    if (before!=next && !change.install(dir,color,before,next,error,&only)) return false;
    if (!recovery) {
      if (palette && fx!=g_fx_saved.end()) g_fx_checkpoint[slot]=fx->second;
      if (live) capCheckpoint();
      else if (pending!=g_cap_staged.end()) g_cap_staged_base[slot]=pending->second;
    }
    return true;
  }
  std::set<std::string> pendingEffectSlots() {
    auto slots=g_unsaved_slots;
    if (g_cap_unsaved && !g_cap_slot.empty()) slots.insert(g_cap_slot);
    for (const auto& [slot,path] : g_cap_restore) slots.insert(slot);
    return slots;
  }
  void recoverEffects(const std::string& slot) {
    if (!persistEffects(slot,true)) {
      g_status="Could not write the effects recovery copy. Keep the editor open and save your changes.";
      g_view_dirty=true;
    }
  }
