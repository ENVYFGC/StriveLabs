// Run the production editor in Dear ImGui without an OS or game backend.
// All interaction is delivered to this test context only.
#include "pose_panel_fixture.h"
namespace ex=po::ex;
static ops::Bytes example(const ops::Ctx& c) {
  ops::Bytes b;
  auto append=[&](int op,const char* name,int frames=0){
    const auto at=b.size();
    b.resize(at+ops::sizeOf(c,op));
    ops::wr(b.data()+at,op);
    if(*name)ops::putName(b.data()+at+4,32,name);
    if(op==2)ops::wr(b.data()+at+36,frames);
  };
  append(0,"TestPose");
  for(int i=0;i<7;++i)append(2,("sly025_0"+std::to_string(i+1)).c_str(),i%3+2);
  append(1,"");
  return b;
}
static void exercise(const ops::Ctx& c,const ops::Bytes& jump) {
  auto* ctx=ImGui::CreateContext();
  auto& io=ImGui::GetIO();
  io.DisplaySize={1770,1810};io.IniFilename=io.LogFilename=nullptr;
  io.DeltaTime=1.f/60.f;ctx->TestEngineHookItems=true;
  unsigned char* pixels;int w,h;
  io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
  Panel p;
  // The Projects and Save buttons share a row with the fighter when they
  // fit. Neither the project label nor the preview actions may disappear
  // past the right edge, even with an unbroken name or a scrollbar.
  for(const float w:{310.f,365.f,510.f,820.f})for(float scale:{1.f,1.35f}){
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({10,10});ImGui::SetNextWindowSize({w,930});
    ImGui::Begin("Project layout",nullptr,ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_AlwaysVerticalScrollbar);
    ImGui::SetWindowFontScale(scale);
    const float right=ImGui::GetCursorScreenPos().x+ImGui::GetContentRegionAvail().x;
    auto onScreen=[&](){
      assert(ImGui::GetItemRectMax().x<=right+1.f);
      assert(ImGui::IsItemVisible());
    };
    for(const auto& label:{std::string("Training QA 123456789012"),std::string(80,'W')}) {
      ImGui::PushID(label.c_str());
      ImGui::Dummy({(std::min)(310.f,ImGui::GetContentRegionAvail().x-12.f),18});
      Panel::fitNext("Projects...");ImGui::SmallButton("Projects...");onScreen();
      Panel::fitNext("Save project");ImGui::SmallButton("Save project");onScreen();
      const float before=ImGui::GetItemRectMax().y;
      const float available=right-ImGui::GetItemRectMax().x-ImGui::GetStyle().ItemSpacing.x;
      const float needed=ImGui::CalcTextSize((label+" *").c_str()).x;
      Panel::showProjectName(label,true,"");onScreen();
      if(needed>available+1) assert(ImGui::GetItemRectMin().y>=before);
      if(needed<available-1) assert(ImGui::GetItemRectMin().y<before);
      ImGui::Button("Export machine pose");onScreen();
      for(const char* button:{"Undo upper body preview","Resume fight","Step"}) {
        Panel::fitNext(button);ImGui::Button(button);onScreen();
      }
      ImGui::PopID();
    }
    ImGui::SetWindowFontScale(1.f);
    ImGui::End();ImGui::Render();
  }
  std::cout<<"PASS  Project labels and replay buttons at four widths and two font sizes\n";
  bool advanced=false;
  auto& e=p.animationSession();
  auto& d=e.edit;
  int capture=325;
  auto prepare=[&](bool native){
    p.s=view(c,native?jump:example(c),0);
    p.s.move_version=0;p.s.chr=p.s.move_owner="SLY";
    p.s.selected=p.s.state=native?"HomingJump":"TestPose";
    p.s.sel_frames.linear=true;p.s.sel_frames.bodySamples.loaded=true;
    p.s.sel_frames.cells[0].phase=1;
    p.v.side[1].present=true;p.v.side[1].chr=p.v.side[1].move_owner="SOL";
    captured=frame(p.s);
    captured.id=++capture;
    for(const auto& cell:p.s.sel_frames.cells)for(int k=0;k<cell.dur && k+cell.first<360;++k){
      const int at=cell.first+k;
      auto sample=std::make_shared<pg::Sample>(*captured.frames[0]);
      sample->screen={.8f,.45f,0};sample->basis[0]={.002f,0,0};sample->basis[1]={0,-.002f,0};
      sample->frame=at;sample->sprite=cell.sprite;
      for(int j=0;j<pg::points;++j){
        auto& joint=sample->joints[j];joint.ok=true;
        joint.p={float(j)*1.5f,float(j)*-.6f,0};
        joint.axis[0]={1,0,0};joint.axis[1]={0,1,0};joint.axis[2]={0,0,1};
      }
      captured.frames[at]=sample;
    }
  };
  float width=525,height=1630,scroll=-1;
  auto draw=[&](){
    names.clear();bounds.clear();
    editor_keys::frame(true);
    ImGui::NewFrame();ImGui::SetNextWindowPos({10,10});ImGui::SetNextWindowSize({width,height});
    ImGui::Begin("Animation Editor",nullptr,ImGuiWindowFlags_NoSavedSettings);
    const bool prev=advanced;
    Panel::animationModes(advanced,ImGui::GetContentRegionAvail().x);
    const auto reserve=Panel::actionBarHeight(ImGui::GetContentRegionAvail().x);
    ImGui::BeginChild("be_body",ImVec2(0,-reserve),false);
    if(prev!=advanced)ImGui::SetScrollY(0);
    if(scroll>=0){ImGui::SetScrollY(scroll);scroll=-1;}
    const auto joint=ImGui::GetID("##joint");
    const auto between=ImGui::GetID("Between keys");
    ImGui::PushID("Range and shape");const auto shape=ImGui::GetID("Shape");ImGui::PopID();
    p.animate(advanced,reserve);
    if(bounds.count(joint))names["Picker"]=bounds.at(joint);
    if(bounds.count(between))names["Between keys"]=bounds.at(between);
    if(bounds.count(shape))names["Shape"]=bounds.at(shape);
    ImGui::EndChild();ImGui::End();ImGui::Render();
  };
  auto mouse=[&](ImVec2 pos){
    io.AddMousePosEvent(pos.x,pos.y);draw();
    io.AddMouseButtonEvent(0,true);draw();io.AddMouseButtonEvent(0,false);draw();draw();draw();
  };
  auto click=[&](const char* label,float x=.5f){
    auto item=findControl(label);
    if(item.disabled)throw std::runtime_error(std::string("Disabled control ")+label);
    auto r=item.rect;
    mouse({r.Min.x+x*r.GetWidth(),r.GetCenter().y});
  };
  auto selectCell=[&](int idx){
    const auto& cell=p.s.sel_frames.cells.at(idx);
    const auto r=findControl("##keys").rect;
    const float label=advanced && e.tracks?68*p.S:0;
    mouse({r.Min.x+label+(cell.first+0.5f)*(r.GetWidth()-label)/p.s.sel_frames.total,r.Min.y+10*p.S});
    assert(e.frame==cell.first);
  };
  int switches=0;
  auto toggle=[&](){
    const auto prev=d;
    const auto prior=advanced;
    const auto originalCapture=e.id;
    const int frame=e.frame,joint=e.joint;
    const auto before=e.base.before;
    const int action=e.armAction,legs=e.legAction;
    const auto rings=e.rings,tracks=e.tracks,strike=e.followStrike,copy=e.separateSmear,keys=e.armKeys,preview=e.live;
    const auto strokes=e.path.line.points;
    const auto pathKeys=e.path.result.keys;
    const auto end=e.path.end,mode=e.path.mode;
    const auto requests=sent.size()+previews.size()+ex::native.size();
    const int priorSteps=steps,priorRuns=runs;
    click(advanced?"Quick":"Advanced");
    assert(prior!=advanced && originalCapture==e.id && e.id==captured.id && e.base.before==before);
    assert(frame==e.frame && joint==e.joint && d.track==prev.track && d.past==prev.past && d.future==prev.future);
    assert(action==e.armAction && legs==e.legAction && rings==e.rings && tracks==e.tracks);
    assert(strike==e.followStrike && copy==e.separateSmear && keys==e.armKeys && preview==e.live);
    assert(e.path.line.points.size()==strokes.size() && e.path.result.keys==pathKeys && end==e.path.end && mode==e.path.mode);
    assert(requests==sent.size()+previews.size()+ex::native.size() && steps==priorSteps && runs==priorRuns);
    ++switches;
  };
  auto hotkey=[&](int id){
    editor_keys::send(id);draw();draw();draw();
    assert(!editor_keys::pressed(id));
  };
  prepare(false);draw();draw();
  click("Local Z",.68f);
  const auto quick=d.track;
  assert(quick.keys.size()==1);
  hotkey(binds::ANIM_MODE);assert(advanced && d.track==quick);
  hotkey(binds::ANIM_TRACKS);assert(e.tracks);
  hotkey(binds::ANIM_RINGS);assert(e.rings);
  hotkey(binds::ANIM_GHOST);assert(!e.ghost);
  hotkey(binds::ANIM_GUIDES);assert(!e.guide);
  hotkey(binds::ANIM_LIVE);assert(!e.live);
  hotkey(binds::ANIM_FORWARD);assert(e.frame==1);
  hotkey(binds::ANIM_BACK);assert(e.frame==0);
  hotkey(binds::ANIM_EXTEND);assert(d.track.keys.size()==2);
  selectCell(3);
  hotkey(binds::ANIM_EXTEND_HERE);assert(d.track.keys.size()==4);
  auto extended=d.track;
  hotkey(binds::ANIM_MODE);assert(!advanced && d.track==extended);
  hotkey(binds::ANIM_UNDO);assert(d.track.keys.size()==2);
  hotkey(binds::ANIM_REDO);assert(d.track==extended);
  hotkey(binds::ANIM_APPLY);assert(sent.size()==1);
  sent.clear();
  hotkey(binds::ANIM_MODE);selectCell(4);
  assert(advanced && !names.count("Set key"));
  hotkey(binds::ANIM_KEY);assert(d.track.keys.count(4));
  hotkey(binds::ANIM_LOOP);assert(e.loop);
  hotkey(binds::ANIM_MODE);hotkey(binds::ANIM_LOOP);assert(!advanced && !e.loop);
  assert(!advanced && !e.live && !e.guide && e.rings && e.tracks && !e.ghost);
  std::cout<<"PASS  Editor shortcuts for mode, joint guide, tracks, angles, preview, frame, extension, undo, redo, apply, set key and loop\n";
  // Drag a projected dot in the empty viewport, release, and hit the
  // other mode straight away. Every movement should be one Undo step.
  for(int pass=0;pass<2;++pass){
    prepare(false);draw();draw();
    assert(advanced==bool(pass));
    const auto& sample=*captured.frames.at(e.frame);
    auto joints=pg::rotate(sample,e.base.original.front());
    constexpr int j=8;
    const auto point=joints[j].p;
    const auto projected=sample.project(point+(pg::tip(joints,j,sample.scale)-point)*.51f);
    const ImVec2 at{projected.x*io.DisplaySize.x,projected.y*io.DisplaySize.y};
    io.AddMousePosEvent(at.x,at.y);draw();
    io.AddMouseButtonEvent(0,true);draw();
    assert(e.drag==j && e.grab<0);
    for(int i=1;i<=5;++i){
      io.AddMousePosEvent(at.x+3*i,at.y-7*i);draw();
    }
    io.AddMouseButtonEvent(0,false);draw();
    assert(e.drag<0 && d.track.keys.size()==1 && d.past.size()==1);
    auto dragged=d.track;
    assert(dragged.keys.begin()->second.mask==(1<<j));
    toggle();click("Undo draft");assert(d.track.keys.empty());
    click("Redo");assert(d.track==dragged);
  }
  std::cout<<"PASS  Projected thigh drag, immediate mode change and one-step Undo and Redo both ways\n";
  // Ctrl-click gives the slider a temporary text input. Click the mode
  // selector while the text field still owns focus, without hitting Enter.
  prepare(false);draw();draw();
  const auto slider=findControl("Local Z").rect.GetCenter();
  io.AddMousePosEvent(slider.x,slider.y);draw();
  io.AddKeyEvent(ImGuiMod_Ctrl,true);draw();
  io.AddMouseButtonEvent(0,true);draw();
  io.AddMouseButtonEvent(0,false);draw();
  io.AddKeyEvent(ImGuiMod_Ctrl,false);draw();
  assert(ImGui::IsAnyItemActive());
  io.AddInputCharactersUTF8("36");draw();draw();
  assert(d.track.keys.size()==1 && d.track.keys.at(0).values[e.joint][1]==36);
  auto typed=d.track;
  click("Advanced");
  assert(advanced && d.track==typed && d.past.size()==1);
  ++switches;
  click("Undo draft");assert(d.track.keys.empty());
  toggle();click("Redo");assert(d.track==typed);
  std::cout<<"PASS  Direct angle text entry committed on mode change without Enter and restored by Redo\n";
  prepare(false);draw();draw();
  assert(!advanced && !names.count("Tracks") && names.count("Local Z"));
  toggle();assert(names.count("Tracks") && !names.count("Local Z"));toggle();
  click("Local Z",.72f);
  assert(d.track.keys.size()==1 && !d.past.empty());
  const auto single=d.track;
  toggle();click("Undo draft");
  assert(d.track.keys.empty() && !d.future.empty());
  toggle();click("Redo");assert(d.track==single);
  click("Extend one sprite");click("Extend one sprite");
  assert(d.track.keys.size()==3);
  click("Range and shape",.1f);
  click("Shape",.2f);click("Build up",.2f);
  auto range=aw::simpleRange(e.base,d.track);
  assert(range.first==0 && range.last==2 && range.shape==po::Rise);
  auto rise=d.track;
  toggle();assert(names.count("Draw path") && !names.count("Shape"));
  click("Tracks",.06f);click("Rotate",.06f);
  assert(e.rings && e.tracks);
  click("Keyframes and saved poses",.12f);
  click("Between keys",.11f);click("Hold",.12f);
  assert(d.track.curve==aw::Hold);
  click("Move strike hitbox",.05f);assert(e.followStrike);
  toggle();assert(!names.count("Move strike hitbox"));
  click("Undo draft");assert(d.track==rise);
  toggle();click("Redo");assert(d.track.curve==aw::Hold);
  click("Move strike hitbox",.05f);assert(!e.followStrike);
  click("Joint angles",.1f);
  selectCell(4);
  click("Local X",.27f);
  assert(d.track.keys.size()==4 && !d.track.keys.count(3));
  const auto multi=d.track;
  toggle();assert(!names.count("Shape"));
  assert(!aw::reshapeRange(e.base,d,0,4,po::Hold).empty() && d.track==multi);
  click("Local Z",.59f);
  assert(d.track!=multi && d.track.keys.size()==4);
  for(int i=0;i<3;++i)assert(d.track.keys.at(i)==multi.keys.at(i));
  toggle();click("Undo draft");assert(d.track==multi);
  toggle();click("Redo");assert(d.track!=multi);
  const auto saved=d.track;
  click("Clear draft");assert(d.track.keys.empty());
  click("Change move");assert(e.exit!=0);
  toggle();click("Keep editing");click("Undo draft");assert(d.track==saved);
  click("Apply pose");assert(sent.size()==1);
  toggle();click("Apply pose");assert(sent.size()==2);
  std::vector<po::Pose> q,a;
  assert(po::preview(sent.front(),a).empty() && po::preview(sent.back(),q).empty() && q==a && q.size()==5);
  std::cout<<"PASS  Quick sliders, range shaping, individual keys, Hold, Undo and Redo across modes, identical applied poses\n";
  click("Picker",.12f);click("Left thigh",.13f);click("Local Y",.66f);
  assert(e.joint==8 && findControl("Apply pose").disabled);
  const auto mixed=d.track;
  hotkey(binds::ANIM_APPLY);
  assert(d.track==mixed && sent.size()==2 && previews.empty());
  std::cout<<"PASS  Apply shortcut cannot fire Export body on a mixed draft\n";
  click("Export body");assert(sent.size()==3);
  toggle();assert(findControl("Apply pose").disabled);click("Export body");assert(sent.size()==4);
  assert(po::preview(sent.at(2),a).empty() && po::preview(sent.at(3),q).empty() && a==q);
  click("Keep upper only");assert(d.track!=mixed);
  toggle();click("Undo draft");assert(d.track==mixed);
  std::cout<<"PASS  Mixed poses retained, two export requests matched, split and restore across modes\n";
  for(float size:{365.f,435.f,510.f,820.f}){
    width=size;height=325;draw();draw();
    const auto y=findControl("Advanced").rect.Min.y;
    const auto actionY=findControl("Apply pose").rect.Min.y;
    auto checkActions=[&](){
      const auto a=findControl("Apply pose"),b=findControl("Export body"),u=findControl("Undo draft");
      assert(a.disabled && !b.disabled && !u.disabled && a.rect.Min.y==actionY);
      assert(actionY>y && a.rect.Max.x<b.rect.Min.x && b.rect.Max.x<u.rect.Min.x);
      assert(a.rect.Min.x>=10 && u.rect.Max.x<=10+width && u.rect.Max.y<=10+height);
    };
    checkActions();
    for(int i=0;i<12;++i){
      scroll=970;draw();draw();
      assert(findControl("Quick").rect.Min.y==y && findControl("Advanced").rect.Min.y==y);
      checkActions();
      toggle();
    }
  }
  assert(!advanced && d.track==mixed);
  std::cout<<"PASS  Apply, Export and Undo stay pinned across mode switches, resizing and scrolling\n";
  width=520;height=1560;draw();draw();
  toggle();click("Change move");assert(e.exit!=0);toggle();
  click("Keep editing");assert(!e.exit && d.track==mixed);
  prepare(false);draw();draw();
  toggle();click("Draw path");
  assert(e.path.end>=0);
  e.path.line.add({20,35,0});e.path.line.add({40,55,0});
  toggle();assert(names.count("Cancel path"));toggle();
  click("Cancel path");assert(e.path.end<0);
  std::cout<<"PASS  Change move cancellation and unfinished path preserved across switches\n";
  // Trace a real mouse stroke in the ImGui fixture. Supply the next
  // synthetic frame as a stepped capture would, then switch with a complete
  // preview that has not yet been added to the draft.
  click("Draw path");
  const auto& startSample=*captured.frames.at(e.path.start);
  auto from=aw::pixel(startSample,e.base.original.front(),aw::pathPoint(e.path.end,startSample),
                      e.path.w,e.path.h);
  io.AddMousePosEvent(from.x,from.y);draw();
  io.AddMouseButtonEvent(0,true);draw();
  assert(e.path.drawing);
  for(int i=1;i<=5;++i){io.AddMousePosEvent(from.x+i,from.y-3*i);draw();}
  io.AddMouseButtonEvent(0,false);draw();
  assert(e.path.mode==1);
  captured.last=p.s.sel_frames.cells.at(e.path.count).first;
  for(int i=0;i<15;++i)draw();
  assert(e.path.mode==2 && !e.path.result.keys.keys.empty() && d.track.keys.empty());
  const auto traced=e.path.result.keys;
  toggle();assert(!advanced && names.count("Keep keys"));
  click("Keep keys");assert(e.path.end<0 && d.track==traced);
  toggle();click("Undo draft");assert(d.track.keys.empty());
  toggle();click("Redo");assert(d.track==traced);
  std::cout<<"PASS  Uncommitted path preview, Keep keys from Quick, cross-mode Undo and Redo\n";
  prepare(true);draw();draw();
  assert(findControl("Apply EX rotation").disabled);
  click("Zero angles");assert(!findControl("Apply EX rotation").disabled);
  toggle();assert(!findControl("Apply EX rotation").disabled);
  click("Apply EX rotation");assert(ex::native.size()==1 && ex::native.back().at==932);
  assert(!steps && !runs);
  std::cout<<"PASS  Pending Slayer HomingJump EX values survived the switch\n";
  prepare(false);draw();draw();
  assert(catchRequests==0);
  hotkey(binds::ANIM_PAUSE_TARGET);
  assert(catchRequests==1 && catchTarget==e.frame && runs==1);
  std::cout<<"PASS  Pause on next play shortcut targeted the selected frame once\n";
  std::cout<<"PASS  "<<switches<<" mouse mode changes plus 4 hotkey switches. No recapture, playback, automatic apply, export or lost draft history\n";
  ImGui::DestroyContext(ctx);
}
int main(int argc,char** argv) {
  assert(argc==4);
  std::cout<<std::unitbuf;
  ops::Db db;db.ok=ops::readRon(argv[1],db);assert(db.ok);
  auto raw=bytes(argv[2]);assert(!(raw.size()%2));
  std::vector<short> sizes(raw.size()/2);std::memcpy(sizes.data(),raw.data(),raw.size());
  const ops::Ctx c{sizes.data(),int(sizes.size()),&db};
  exercise(c,savedMove(c,bytes(argv[3]),"HomingJump"));
}
