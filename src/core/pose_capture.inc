namespace pose_guide {
namespace {
  std::mutex lock;
  History capture;
  unsigned serial=0;

  int settled=0;
  bool newPass=false;
  int pendingMesh=-1;
  std::string skipMove;
  std::atomic<int> which{-1};
}
void stop() {
  if(which.load()<0) return;
  std::lock_guard<std::mutex> guard(lock);
  which=-1; capture=History{}; ++serial;
}
void start(int side,const std::string& skip) {
  if(side<0 || side>1) return;
  std::lock_guard<std::mutex> guard(lock);
  capture=History{}; capture.id=++serial; capture.side=side;
  pendingMesh=-1;newPass=false;skipMove=skip; capture.waiting=true; settled=0; which=side;
}
int active(){return which.load();}
History history(){std::lock_guard<std::mutex> guard(lock);return capture;}
// Replay checks run every tick. Avoid copying up to 360 captured samples.
static bool sameCapture(unsigned id){
  std::lock_guard<std::mutex> guard(lock);
  return id!=0 && capture.id==id;
}
static void rememberClip(unsigned id,int f,const box_editor::pose::Plan& p) {
  std::lock_guard<std::mutex> guard(lock);
  if(!id || capture.id!=id)return;
  capture.clipBase.reset();capture.armPreview=p.armAnimation;
  if(f<0 || f>=int(capture.frames.size()) || !capture.frames[f] ||
     p.fighter!=capture.fighter || p.state!=capture.move)return;
  std::vector<Angles> rows;
  if(!box_editor::pose::preview(p,rows).empty())return;
  const auto& base=*capture.frames[f];
  for(size_t i=0;i<rows.size();++i){
    size_t n=p.draft.first+i;
    if(n>=p.sprites.size() || n>=p.original.size())return;
    const auto off=p.sprites[n];
    if(off>p.before.size() || p.before.size()-off<40)return;
    if(!sameCell(box_editor::ops::cstr(p.before.data()+off+4,32),base.sprite))continue;
    if(p.original[n]!=base.applied)return;
    capture.clipBase=capture.frames[f];
    capture.clipWanted=rows[i];
    return;
  }
}
// A leg replay measures the temporary clip as its baseline. Once the
// clip is restored, sample the paused fighter again before projecting
// the draft, or the guide will add the same rotation a second time.
static void invalidateLegReplay(unsigned id) {
  std::lock_guard<std::mutex> guard(lock);
  if(capture.id!=id) return;
  capture.frames={};
  capture.clipBase.reset();capture.armPreview=false;
  capture.reference={};
  capture.last=-1;
  pendingMesh=-1;
  settled=0;
}
void catchAt(int frame) {
  std::lock_guard<std::mutex> guard(lock);
  skipMove=capture.move;
  capture.target=std::clamp(frame,0,359);
  capture.waiting=true;
  settled=0;
}
void cancelWait() {
  std::lock_guard<std::mutex> guard(lock);
  capture.waiting=false; capture.target=-1; skipMove.clear();
}
// Report the settled wrist and ankle offsets relative to the chest. This
// allows comparing separate jump timings without recording player inputs.
void tracePose(const char* label,const Sample& sample,const Joints& a,int frame) {
  if(!a[1].ok)return;
  std::string msg=std::string("pose check: ")+label+" F"+std::to_string(frame+1)+
    (a[4].reflected?" mirrored":" regular")+" (1/10000 screen)";
  for(int j:{6,7,12,13})if(a[j].ok){
    V d=sample.project(a[j].p)-sample.project(a[1].p);
    if(d.finite())msg+=" "+std::to_string(j)+"="+std::to_string(std::lround(d.x*10000))+","+std::to_string(std::lround(d.y*10000));
  }
  COMBO_LOG(msg);
}
// When freecam closes, the first view can still be the outgoing camera.
// Sample the returning projection independently of live preview. Never use
// the previewed bones as the reference for another edit.
void refreshCamera(int side){
  static unsigned lastId=0;
  static int pending=0;
  if(readView().focal>0){
    std::lock_guard<std::mutex> guard(lock);
    lastId=capture.id;pending=4;
    capture.restoredCamera.reset();
    return;
  }
  if(!pending)return;
  --pending;
  std::string fighter;
  {
    std::lock_guard<std::mutex> guard(lock);
    if(lastId!=capture.id || capture.side!=side || !Timeline::instance().isPaused()){
      pending=0;return;
    }
    fighter=capture.fighter;
  }
  if(fighter.empty())return;
  auto s=std::make_shared<Sample>();
  if(!measure(side,fighter,*s))return;
  std::lock_guard<std::mutex> guard(lock);
  if(lastId==capture.id && capture.side==side)capture.restoredCamera=std::move(s);
}
// An explicit sprite blend takes priority. When a held sprite displays a
// transition without a command, the following sprite is only a candidate.
// The paused pose must independently match both animation keys below.
static void noteBlend(const box_editor::SideView& s,Sample& sample){
  if(sample.frame<0)return;
  const auto& cells=s.sel_frames.cells;
  size_t at=0;
  while(at<cells.size() && !(cells[at].first<=sample.frame && sample.frame-cells[at].first<cells[at].dur &&
        sameCell(cells[at].sprite,s.sprite)))++at;
  if(at==cells.size())return;
  const int index=cells[at].line;
  if(index<0 || index>=int(s.sel_script.size()))return;
  bool declared=false;
  for(size_t i=size_t(index)+1;i<s.sel_script.size();i++){
    const auto& r=s.sel_script[i];
    if(r.op==2){
      if(declared || sample.provisional || sample.shadowBody || sample.frame<=cells[at].first ||
         cells[at].held || cells[at].sprite!=s.sprite || at+1>=cells.size() ||
         r.depth!=1 || cells[at+1].line!=int(i))return;
      const auto& keys=s.sel_frames.bodySamples;
      const auto& next=cells[at+1].sprite;
      if(keys.loaded && keys.resolve(next)==next && keys.resolve(s.sprite)==s.sprite &&
         box_editor::pose::pairedSample(s.sprite,next)>=0)sample.blend.next=next;
      return;
    }
    if(r.op==1695)declared=true;
    if(r.op!=1695 || r.depth!=1 || r.offset<0 || size_t(r.offset)+44>s.sel_code.size())continue;
    auto ptr=s.sel_code.data()+r.offset;
    if(box_editor::ops::rd(ptr)!=1695 || box_editor::ops::rd(ptr+36)!=0)return;
    int weight=box_editor::ops::rd(ptr+40);
    auto next=box_editor::ops::cstr(ptr+4,32);
    if(weight<=0 || weight>=1000 || next.empty() ||
       box_editor::pose::sampleId(next)==box_editor::pose::sampleId(s.sprite))return;
    sample.blend.weight=weight;sample.blend.next=next;
    return;
  }
}
static void priorLegSource(const box_editor::SideView& s,const History& h,Sample& sample){
    if(!sample.blend.weight || sample.frame<0 || sample.frame>=int(h.frames.size()))return;
    for(int f=sample.frame-1;f>=0;--f){
      const auto& p=h.frames[f];
      if(!p || p->provisional || p->frame!=f || p->blend.weight || p->sprite!=s.sprite)continue;
      for(int j=8;j<legEnd;++j){
        const auto& part=p->joints[j];
        const auto& basis=p->joints[parent[j]];
        if(sample.blend.source[j-8].ok || !part.ok || !basis.ok)continue;
        auto& local=sample.blend.source[j-8];
        local.ok=true;local.reflected=part.reflected;
        for(int k=0;k<3;k++){
          const auto v=part.axis[k];
          local.axis[k]={v.dot(basis.axis[0]),v.dot(basis.axis[1]),v.dot(basis.axis[2])};
        }
      }
      break;
    }
}

// History restores the script after the current side view has been built.
// Resolve Undo against the next view, never the pre-Undo rows. Only the game
// thread owns the pending request. The UI keeps immutable capture snapshots.
namespace {
  struct PendingRestore { unsigned id=0; int frame=-1; unsigned long long tried=0; };
  PendingRestore pendingRestore;
}
static bool restorePending(){return pendingRestore.id!=0;}
static void cancelRestore(){pendingRestore={};}
static void scriptRestored(){
  std::lock_guard<std::mutex> guard(lock);
  pendingRestore={};
  int f=capture.last;
  if(!capture.id || !Timeline::instance().isPaused() || capture.waiting || capture.detached || capture.unavailable ||
     capture.clipBase || capture.armPreview || f<0 || f>=int(capture.frames.size()) ||
     !capture.frames[f] || !capture.reference[f] || capture.frames[f]->applied==Angles{})return;
  if(settled>=3 && !unchangedScript(capture))return;
  pendingRestore={capture.id,f};
}
static bool restoreReady(int side,const box_editor::SideView& s,unsigned long long readAt){
  if(!pendingRestore.id)return true;
  std::lock_guard<std::mutex> guard(lock);
  const int f=pendingRestore.frame;
  const auto done=[](){pendingRestore={};return true;};
  auto& clock=Timeline::instance();
  if(pendingRestore.id!=capture.id || capture.last!=f || side!=capture.side || !clock.isPaused() ||
     clock.canAdvanceFrame() || newPass || capture.waiting || capture.unavailable ||
     capture.clipBase || capture.armPreview || !capture.frames[f] || !s.present || s.object>=0 ||
     s.state!=capture.move || s.move_owner!=capture.fighter || s.sprite!=capture.frames[f]->sprite ||
     s.earlyContact || (!s.selected.empty() && s.selected!=s.state))return done();
  if(s.selected.empty() || capture.detached || s.sel_frames.now<0)return false;
  if(s.sel_frames.now!=f)return done();
  // Let the unmodified mesh settle before comparing. A temporary key here
  // would prevent observe() from finishing the capture.
  if(settled<3)return false;
  const auto ignored=unchangedScript(capture);
  if(!ignored)return done();
  using Playback=box_editor::SideView::Playback;
  if(s.playback==Playback::Preparing || s.playback==Playback::Unconfirmed ||
     !readAt || readAt==pendingRestore.tried)return false;
  pendingRestore.tried=readAt; // Retry an incomplete script only after a new read.
  const auto& rows=s.sel_script;
  const auto& code=s.sel_code;
  if(!s.sel_off.empty() || code.size()<40 || rows.empty() || rows.front().op!=0 || rows.front().offset!=0 ||
     rows.back().op!=1 || rows.back().offset<0 || size_t(rows.back().offset)+4!=code.size() ||
     box_editor::ops::rd(code.data())!=0 || box_editor::ops::rd(code.data()+rows.back().offset)!=1 ||
     box_editor::ops::cstr(code.data()+4,32)!=s.state)return false;
  // A stale decoded list can skip a rotation while its bytes are still there.
  for(size_t k=0;k+1<rows.size();++k){
    const auto& r=rows[k];
    if(r.offset<0 || size_t(r.offset)+4>code.size() || box_editor::ops::rd(code.data()+r.offset)!=r.op ||
       rows[k+1].offset<=r.offset)return false;
    const int bytes=rows[k+1].offset-r.offset;
    if((r.op==2 && bytes!=40) || (r.op==box_editor::pose::rotation && bytes!=64))return false;
  }
  const auto plan=box_editor::pose::inspectAt(s,f);
  if(!plan.error.empty() || !box_editor::pose::inBounds(plan))return false;
  const auto& cells=s.sel_frames.cells;
  int i=plan.draft.first;
  while(i<plan.draft.stop && f>=cells[i].first+cells[i].dur)++i;
  if(i>=plan.draft.stop || f<cells[i].first || !sameCell(cells[i].sprite,s.sprite) ||
     box_editor::ops::cstr(code.data()+plan.sprites[i]+4,32)!=cells[i].sprite)return false;
  // A script command that left a joint neutral never needs an inverse key.
  // Keep unchanged commands and their raw replay warnings. Restoring an
  // older, different angle must also start from the actual neutral pose.
  auto& frame=capture.frames[f];
  auto baseline=frame->applied;
  for(int j=0;j<8;++j)
    if((ignored&(1u<<j)) && plan.original[i][j]!=baseline[j])baseline[j]={};
  if(baseline!=frame->applied){
    auto corrected=std::make_shared<Sample>(*frame);
    corrected->applied=baseline;
    frame=std::move(corrected);
  }
  return done();
}

// Automatic catches can have just one or two editable frames in a
// follow-up. Resolve the script before building this tick's cells, as
// for an explicit F1 catch. Never select the move we are leaving.
static void selectFirst(int side,const box_editor::SideView& s){
  if(which.load()!=side || s.object>=0 || !s.present || s.state.empty() ||
     s.state.rfind("Cmn",0)==0 || s.state.rfind("Event",0)==0)return;
  std::lock_guard<std::mutex> guard(lock);
  if(capture.side!=side || !capture.waiting || capture.target>0 ||
     !capture.move.empty() || skipMove==s.state || Timeline::instance().isPaused())return;
  if(std::find(s.states.begin(),s.states.end(),s.state)!=s.states.end())
    box_editor::selectState(side,s.state);
}

void observe(int side,const box_editor::SideView& s) {
  if(which.load()!=side || s.object>=0 || !s.present) return;
  auto& timeline=Timeline::instance();
  bool paused=timeline.isPaused();
  unsigned id=0;
  int at=s.sel_frames.now;
  bool shouldPause=false,fresh=false;
  {
    std::lock_guard<std::mutex> guard(lock);
    if(capture.side!=side) return;
    if(!paused)capture.restoredCamera.reset();
    if(!skipMove.empty()) {
      if(s.state==skipMove) return;
      if(!paused) {skipMove.clear();newPass=true;}
      else return;
    }
    if(capture.move.empty()) {
      if(s.state.empty() || s.state.rfind("Cmn",0)==0 || s.state.rfind("Event",0)==0 ||
         std::find(s.states.begin(),s.states.end(),s.state)==s.states.end()) return;
      capture.reference={};capture.move=s.state; capture.fighter=s.move_owner;
      if(s.selected!=s.state) {box_editor::selectState(side,s.state);return;}
    }
    if(s.state!=capture.move || s.selected!=capture.move || s.move_owner!=capture.fighter) {
      settled=0;
      pendingMesh=-1;
      if(!paused && s.state!=capture.move)newPass=true;
      if(!paused && capture.waiting && capture.target<0) capture.move.clear();
      return;
    }
    // On this Dust route a wall break can skip the ordinary line
    // altogether. Keep the actual hit sample and ask about its lead-in.
    if(s.earlyContact && !paused && !box_editor::pose::impactSample(s)){pendingMesh=-1;return;}
    if(at<0 || at>=int(capture.frames.size()) || s.sel_frames.cells.empty())pendingMesh=-1;
    capture.detached=at<0;
    if(at<0 || at>=int(capture.frames.size()) || s.sel_frames.cells.empty()) return;
    if(capture.waiting && !paused) {
      int stopFrame=capture.target;
      if(stopFrame<0){
        stopFrame=s.sel_frames.startup>0 ? s.sel_frames.startup-1 : 2;
        if(!s.sel_frames.linear || std::any_of(s.sel_script.begin(),s.sel_script.end(),[](const auto& r){return box_editor::ops::gotoOp(r.op);})){
          const auto opening=box_editor::pose::inspectAnimation(s);
          if(opening.opening)stopFrame=box_editor::pose::openingFrame(opening,stopFrame);
        }
      }
      stopFrame=std::clamp(stopFrame,0,(std::min)(359,(std::max)(0,s.sel_frames.total-1)));
      shouldPause=capture.target>=0 ? at==capture.target : at>=stopFrame;
    }
    if(paused || shouldPause) capture.waiting=false;
    fresh=newPass || shouldPause || (!paused && at<capture.last);
    if(paused && !fresh && capture.last==at && ++settled>3) return;
    if(!paused || capture.last!=at) settled=0;
    id=capture.id;
  }
  if(shouldPause) timeline.setPaused(true);
  auto sample=std::make_shared<Sample>();
  const bool ok=measure(side,s.move_owner,*sample);
  sample->frame=at; sample->sprite=s.sprite;
  // During playback the first mesh can still show the previous sprite.
  // Only offer a settled frame when choosing a visible fallback.
  sample->provisional=!paused;
  sample->earlyImpact=box_editor::pose::impactSample(s);
  if(ok){
    noteBlend(s,*sample);
    // File access is limited to a settled pause and stays outside the
    // history lock. A missing or mismatched clip leaves the fallback intact.
    if(paused && !sample->blend.next.empty()){
      box_editor::readLegSource(id,s.move_owner,*sample);
      if(!sample->blend.weight)sample->blend.next.clear();
    }
  }
  std::lock_guard<std::mutex> guard(lock);
  if(id!=capture.id) return;
  // Re-evaluation of the script only happens on playback. Keep the true
  // baseline while frozen, even if the newly edited script is already visible.
  if(paused && !fresh && capture.frames[at] && capture.last==at){
    sample->applied=capture.frames[at]->applied;
    sample->earlyImpact=capture.frames[at]->earlyImpact;
  }
  else if(ok) {
    const auto plan=box_editor::pose::inspect(s,at);
    if(plan.error.empty()) sample->applied=plan.original[plan.draft.first];
    else if(std::any_of(s.sel_script.begin(),s.sel_script.end(),[](const auto& row){return row.op==box_editor::pose::rotation;})){
      auto opening=box_editor::pose::inspectAnimation(s);
      if(opening.opening || opening.sharedStart>0)for(size_t i=0;i<opening.original.size();++i){
        const auto& cell=s.sel_frames.cells[i];
        if(at>=cell.first && at<cell.first+cell.dur && sameCell(cell.sprite,s.sprite)){sample->applied=opening.original[i];break;}
      }
    }
  }
  if(ok && pendingMesh==capture.last)
    settleRunningFrame(capture,*sample,!paused && !newPass);
  pendingMesh=ok && !paused && !shouldPause ? at : -1;
  if(ok) {
    if(fresh){
      if(newPass || at<=capture.last){capture.frames={};capture.restoredCamera.reset();}
      newPass=false;
    }
    if((paused || shouldPause) && (fresh || capture.last!=at || !capture.frames[at]))
      COMBO_LOG("pose capture: "+s.move_owner+" "+s.selected+" F"+std::to_string(at+1)+" "+s.sprite+
        " script Y/Z/X "+box_editor::pose::describeAngles(sample->applied));
    if(paused && settled==3)tracePose("capture",*sample,sample->joints,at);
    priorLegSource(s,capture,*sample);
    capture.frames[at]=sample;
    if(sample->hasRoot && sample->joints[6].ok && sample->joints[7].ok && sample->applied==Angles{})
      capture.reference[at]=sample;
    capture.last=at;
  }
  capture.unavailable=!ok;
}
}
