// Game thread only. The hotkeys reuse the page actions. File writes, imports,
// baking and project exports keep their normal UI and confirmations.
namespace {
  bool shortcutsAvailable() {
    return binds::capturing<0 && !g_preset_editing && !g_file_window_open &&
           !settings_search.active() && !imgui_overlay::shortcutBlocked() &&
           !ReplayManager::instance().promptOpen() && !ReplayManager::instance().isRewindDelayActive();
  }
  bool streaming() {return recordings::streamActive() || recordings::streamArmed();}
  void recordingShortcut(int id) {
    using namespace binds;
    auto show=[](){if(!g_rec_status.empty())imgui_overlay::note(utf8(g_rec_status));};
    if(id==STREAM_STOP){
      if(streaming()){streamSelectedRecording();show();}
      return;
    }
    if(id==STREAM_DUMMY){
      // A closed Recordings page may never have been scanned. Keep the
      // selected path even if a different TXT has since sorted ahead of it.
      if(!streaming() && g_rec_files.empty())refreshRecordingFiles();
      streamSelectedRecording();
      show();return;
    }
    if(id==MIX_REPLAY || (id==MIX_SLOTS && recordings::streamMix())){
      if(recordings::streamMix() && recordings::streamPlayMix())g_rec_status=L"Mix playing";
      else g_rec_status=L"Start a mix first.";
      show();return;
    }
    if(id==MIX_MANAGER || id==MIX_SLOTS) {
      recording_profiles.open(true);
      if(!recording_profiles.view){show();return;}
      if(id==MIX_SLOTS){
        MenuClick play{MenuClick::Type::StreamSlots,1};
        play.id=recording_profiles.view->revision;
        play.weights=recording_profiles.view->weights;
        recording_profiles.handle(play);
        if(!recording_profiles.view)show();
      }
      return;
    }
    if(id==SLOT_PREV || id==SLOT_NEXT){
      g_rec_slot=static_cast<int>(rotateVal(g_rec_slot,id==SLOT_NEXT,recordings::kSlotCount));
      imgui_overlay::note("Target slot   "+std::to_string(g_rec_slot+1));
      return;
    }
    if(streaming()){imgui_overlay::note("Stop playback before changing sides or files.");return;}
    if(id==DUMMY_SIDE){
      g_rec_side=g_rec_side==recordings::kDirLeft?recordings::kDirRight:recordings::kDirLeft;
      imgui_overlay::note(g_rec_side==recordings::kDirLeft?"Dummy   P2":"Dummy   P1");
      return;
    }
    if(id==FILE_PREV || id==FILE_NEXT){
      const bool hadSelection=g_rec_file_idx<g_rec_files.size();
      refreshRecordingFiles();
      if(g_rec_files.empty()){imgui_overlay::note("No TXT recordings found.");return;}
      if(hadSelection)g_rec_file_idx=rotateVal(g_rec_file_idx,id==FILE_NEXT,g_rec_files.size());
      else g_rec_file_idx=id==FILE_NEXT ? 0 : g_rec_files.size()-1;
      imgui_overlay::note("Recording   "+utf8(g_rec_files[g_rec_file_idx].filename().wstring()));
    }
  }
}

void ModMenu::presetShortcut(int request,bool hardPaused) {
  const auto mode=Timeline::instance().mode();
  if(!shortcutsAvailable() || (mode!=1 && mode!=2))return;
  reset_review=0;
  key_presets.shortcut(request,hardPaused);
}

void ModMenu::runShortcut(int id) {
  using namespace binds;
  if(id<LEGACY_COUNT || id>=COUNT || !shortcutsAvailable())return;
  const int mode=Timeline::instance().mode();
  if(mode!=1 && mode!=2)return;
  const Group group=extras[id-LEGACY_COUNT].group;
  if(id==BINDS_PAGE || id==RECORDINGS_PAGE){
    if(hud_hide::hidden())return;
    const auto page=id==BINDS_PAGE ? MenuPage::Keybinds : MenuPage::Recordings;
    reset_review=0;
    current_page=static_cast<size_t>(page);cursor_position=1;
    is_showing=true;g_menu_restore=true;g_menu_minimized=false;
    if(id==RECORDINGS_PAGE)refreshRecordingFiles();
    return;
  }
  if(group==Group::Recording) {
    if(mode==1)recordingShortcut(id);
    return;
  }
  if(group==Group::Replay) {
    if(mode!=2)return;
    if(id==CAPTURE_REPLAY){toggleCapture();imgui_overlay::note(utf8(g_rec_status));}
    else if(id==CAPTURE_SIDE && !ReplayManager::instance().captureActive()){
      g_cap_side^=1;
      imgui_overlay::note(g_cap_side?"Capture   P2":"Capture   P1");
    }
    return;
  }
  if(group==Group::Display) {
    auto change=[&](SettingsEntry& s,int step=0){
      const size_t old=s.value;
      if(!step)s.value=rotateVal(old,true,s.display.count);
      else if(step>0 && old+1<s.display.count)++s.value;
      else if(step<0 && old>0)--s.value;
      if(old!=s.value && !Settings::saveConfig()){
        s.value=old;imgui_overlay::note("Could not save this setting.");return;
      }
      imgui_overlay::note(clean(s.display.title)+"   "+clean(s.display.label(s.value)));
    };
    switch(id) {
      case SHOW_TIMELINE: setTimelineOn(!timelineOn());break;
      case SHOW_METERS: change(Settings::TENSION_ENABLED);break;
      case SHOW_DAMAGE: change(Settings::DAMAGE_PANEL);break;
      case SHOW_INPUTS: change(Settings::INPUT_BAR);break;
      case COMPACT_BAR: change(Settings::BAR_COMPACT);break;
      case BAR_PLAYERS: change(Settings::BAR_ROWS);break;
      case SHOW_VERSION: change(Settings::VERSION_SHOWN);break;
      case SHOW_STATUS: change(Settings::STATUS_LINE);break;
      case SLOWER: change(Settings::DELAY_AMOUNT,1);break;
      case FASTER: change(Settings::DELAY_AMOUNT,-1);break;
    }
    return;
  }
  if(mode!=1)return;
  if(group==Group::Shots) {
    switch(id) {
      case FIGHTER_ONE:case FIGHTER_TWO:{
        const int side=id==FIGHTER_ONE?1:2;
        shot_tools::setHiddenFighter(shot_tools::hiddenFighter()==side?0:side);
        break;
      }
      case BOX_SIDE: shot_tools::setBoxes((shot_tools::boxes()+1)%3);break;
      case SHOT_STAGE: shot_tools::setStage((shot_tools::stage()+1)%5);break;
      case SHOT_RESTORE: shot_tools::setHiddenFighter(0);shot_tools::setBoxes(0);shot_tools::setStage(0);break;
    }
    return;
  }
  if(!imgui_overlay::running() || (hud_hide::hidden() && !hud_hide::editors()))return;
  if(id==ANIM_OPEN)box_editor::openForAnimation();
  editor_keys::send(id);
}
