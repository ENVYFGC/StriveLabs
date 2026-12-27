// Profile data belongs to the game thread. The overlay sees just five rows
// of display text and sends a command for a specific revision of the review.
struct RecordingProfiles {
  using Click=MenuClick::Type;
  using Bank=recordings::SlotBank;
  static_assert(recordings::kSlotCount==5);
  Bank current{},incoming{};
  recordings::ProfileEdit change;
  recordings::MixWeights odds{},previous{},pending{};
  recordings::ParseResult playback;
  std::filesystem::path mix_source;
  int32_t mix_side=recordings::kDirLeft;
  bool tagged=false,standalone=false;
  std::shared_ptr<const RecordingProfileView> view;
  unsigned serial=0;
  bool undo_saved=false;

  static std::wstring widen(const std::string& text) {
    if(text.empty() || text.size()>131068 || text.find('\0')!=std::string::npos)return {};
    const auto len=static_cast<int>(text.size());
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.c_str(),len,nullptr,0);
    std::wstring out(n,L'\0');
    if(n)MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.c_str(),len,out.data(),n);
    return out;
  }
  static std::string description(const recordings::MemorySlot& slot) {
    if(slot.max_time<=4)return {};
    return std::string(slot.direction==recordings::kDirLeft?"P2   ":"P1   ")+std::to_string(slot.max_time)+"f";
  }
  void close(bool leave=false) {
    if(view)g_file_window_open=false;
    view.reset();standalone=false;
    playback={};mix_source.clear();
    if(leave){change.forget();undo_saved=tagged=false;}
  }
  void tick() {
    if(!view && !undo_saved && !tagged)return;
    if(!Timeline::instance().inTraining()){close(true);return;}
    if(view && (!g_file_window_open || !imgui_overlay::running()))close();
  }
  void present(std::wstring message={},bool error=false,std::wstring name={},bool mix=false,bool stream_only=false,bool slots_changed=false) {
    auto next=std::make_shared<RecordingProfileView>();
    if(++serial==0)++serial;
    next->revision=serial;
    next->standalone=standalone;
    next->review=!name.empty();
    next->mix_file=mix;
    next->stream_only=stream_only;next->slots_changed=slots_changed;
    next->stream_side=(mix ? mix_side : g_rec_side)==recordings::kDirLeft?"P2":"P1";
    if(!mix){playback={};mix_source.clear();}
    next->failed=error;
    next->name=utf8(name);
    next->notice=utf8(message);
    if(undo_saved && !change.canUndo()){change.forget();undo_saved=false;}
    next->can_undo=undo_saved;
    for(int i=0;i<recordings::kSlotCount;i++){
      next->current[i]=description(current[i]);
      if(!next->current[i].empty()) {
        auto first=recordings::suggestName(i);
        const auto sep=first.find('_');
        if(sep!=std::string::npos){
          first.erase(0,sep+1);
          std::replace(first.begin(),first.end(),'_',' ');
          next->openings[i]=std::move(first);
        }
      }
      next->weights[i]=mix ? pending[i] : odds[i];
      if(next->review && !stream_only)next->incoming[i]=description(incoming[i]);
    }
    if(!message.empty())g_rec_status=message;
    view=std::move(next);
  }
  bool refresh() {
    std::wstring error;
    if(recordings::snapshotSlots(current,error))return true;
    g_rec_status=error;
    close();
    return false;
  }
  bool ready() {
    if(!Timeline::instance().inTraining()){g_rec_status=L"Open Training to use Mixtree recordings.";close(true);return false;}
    if(recordings::streamActive() || recordings::streamArmed()){
      g_rec_status=recordings::streamMix()?L"Stop mix before changing recordings.":L"Stop the TXT stream before opening Mixtree recordings.";
      close();return false;
    }
    if(!imgui_overlay::running() || !BindWatcherI::desktopInputEnabled()){
      g_rec_status=L"Open the interactive overlay to use Mixtree recordings.";close();return false;
    }
    return true;
  }
  void open(bool fromKey=false) {
    if(view || g_file_window_open || !ready())return;
    standalone=fromKey;
    const auto last=current;
    if(!refresh())return;
    // A new recording must not inherit a muted weight from an older drill.
    for(int i=0;i<recordings::kSlotCount;++i) {
      if(!tagged || current[i].max_time<=4 || std::memcmp(&last[i],&current[i],sizeof(last[i]))!=0)odds[i]=1;
    }
    tagged=true;
    std::error_code ec;
    std::filesystem::create_directories(Settings::recordingsDir()/"profiles",ec);
    g_file_window_open=true;
    present();
  }
  void handle(const MenuClick& c) {
    if(!view || c.id!=view->revision || !g_file_window_open)return;
    if(c.type==Click::ProfileClose){close();return;}
    if(!ready())return;
    std::wstring error;
    if(view->review) {
      if(c.type==Click::ProfileBack){if(refresh())present();return;}
      if(c.type==Click::ProfileStream && view->mix_file && playback.mix){
        g_rec_side=mix_side;
        beginRecordingStream(std::move(playback),mix_source);
        close();return;
      }
      if(c.type!=Click::ProfileLoad || view->stream_only)return;
      const bool keep=c.b!=0;
      bool changed=false;
      const bool loaded=change.commit(current,incoming,keep,error,&changed);
      if(changed){previous=odds;undo_saved=true;}
      if(loaded) {
        if(view->mix_file)odds=pending;
        else odds.fill(1);
      }
      const std::wstring result=changed?L"Loaded "+widen(view->name)+L". Undo load is available.":L"The slots already match this file.";
      if(refresh())present(loaded?result:error,!loaded);
      return;
    }
    if(c.type==Click::ProfileSave || c.type==Click::StreamSlots) {
      Bank fresh{};
      if(!recordings::snapshotSlots(fresh,error)){g_rec_status=error;close();return;}
      if(std::memcmp(fresh.data(),current.data(),sizeof(current))!=0) {
        for(size_t i=0;i<current.size();++i)
          odds[i]=std::memcmp(&fresh[i],&current[i],sizeof(current[i])) ? 1 : c.weights[i];
        current=fresh;
        present(L"The recordings changed. Check the updated slots and weights first.",true,{},false,false,true);
        return;
      }
      if(c.type==Click::StreamSlots) {
        if(c.a!=1){present(L"Choose Mix slots to play a slot mix.",true);return;}
        auto parsed=recordings::mixFromSlots(current,c.weights,g_rec_side);
        if(!parsed.ok()){present(parsed.error,true);return;}
        odds=c.weights;
        beginRecordingStream(std::move(parsed),{});
        close();return;
      }
    }
    if(!refresh())return;
    if(c.type==Click::ProfileSave) {
      std::filesystem::path saved;
      if(c.a==1){
        bool extended=false;
        if(!recordings::saveMix(Settings::recordingsDir(),widen(c.query),current,c.weights,saved,extended,error)){
          present(error,true);return;
        }
        odds=c.weights;
        refreshRecordingFiles();
        for(size_t i=0;i<g_rec_files.size();i++)
          if(g_rec_files[i].filename()==saved.filename()){g_rec_file_idx=i;break;}
        present(L"Saved "+saved.filename().wstring()+L" in recordings. Use Play slot mix to practice now."+
                (extended?L" Other readers need matching Dash, RC or FD symbols.":L""));
        return;
      }
      const bool ok=recordings::saveProfile(Settings::recordingsDir()/"profiles",widen(c.query),current,saved,error);
      present(ok?L"Saved "+saved.filename().wstring()+L" in recordings/profiles.":error,!ok);
    } else if(c.type==Click::ProfileReview) {
      odds=c.weights; // Back from a preview restores in-progress weight edits.
      const std::filesystem::path path=widen(c.query);
      const bool mix=c.a==1;
      if(mix){mix_source=path;mix_side=g_rec_side;}
      const bool ok=mix ? recordings::readMixSlots(path,g_rec_side,incoming,pending,error,&playback)
                        : recordings::readProfile(path,incoming,error);
      if(ok)present({},false,path.filename().wstring(),mix);
      else if(mix && playback.mix)present(error,false,path.filename().wstring(),true,true);
      else present(error,true);
    } else if(c.type==Click::ProfileUndo && view->can_undo) {
      const bool restored=change.undo(error);
      if(restored){undo_saved=false;odds=previous;}
      if(refresh())present(restored?L"Restored your five previous slots.":error,!restored);
    }
  }
};
RecordingProfiles recording_profiles;
