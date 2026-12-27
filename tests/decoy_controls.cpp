// Two new Decoy-only flows through the actual editor panels. Build against
// Dear ImGui with IMGUI_ENABLE_TEST_ENGINE and no OS clipboard/IME/shell.
// No platform or renderer backend. The timeline and game callbacks are spies.
#include "pose_panel_fixture.h"
static void exercise(const ops::Ctx& c,const ops::Bytes& data,bool timeline,bool extend){
  std::cout<<(timeline?"Advanced":"Quick")<<(extend?" / edit on the new sprite":" / move draft")<<std::endl;
  auto* ctx=ImGui::CreateContext();
  auto& io=ImGui::GetIO();io.DisplaySize={1700,1400};io.IniFilename=io.LogFilename=nullptr;
  io.DeltaTime=1.f/60.f;ctx->TestEngineHookItems=true;
  unsigned char* pixels;int w,h;
  io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
  Panel ui;
  auto set=[&](int f,bool provisional=false){
    ui.s=view(c,data,f);
    auto previous=captured.frames[2];
    captured=frame(ui.s,0,provisional);
    captured.id=unsigned(74+2*int(timeline)+int(extend));
    if(f==3)captured.frames[2]=previous;
    auto snap=std::make_shared<pg::Sample>(*captured.frames[f]);
    snap->screen={.85f,.56f,0};snap->basis[0]={.002f,0,0};snap->basis[1]={0,-.002f,0};
    for(int j=0;j<pg::points;++j){
      auto& v=snap->joints[j];v.ok=true;v.p={float(j)*1.3f,float(j)*-.8f,0};
      v.axis[0]={1,0,0};v.axis[1]={0,1,0};v.axis[2]={0,0,1};
    }
    captured.frames[f]=snap;
  };
  auto draw=[&](){
    names.clear();bounds.clear();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({10,10});ImGui::SetNextWindowSize({870,1350});
    ImGui::Begin("Decoy fixture",nullptr,ImGuiWindowFlags_NoSavedSettings);
    ui.animate(timeline);
    const auto joint=ImGui::GetID("##joint");
    if(bounds.count(joint))names["Joint"]=bounds.at(joint);
    ImGui::End();ImGui::Render();
  };
  auto click=[&](const char* name,float x=.5f){
    auto r=findControl(name).rect;
    io.AddMousePosEvent(r.Min.x+x*r.GetWidth(),r.GetCenter().y);draw();
    io.AddMouseButtonEvent(0,true);draw();
    io.AddMouseButtonEvent(0,false);draw();
    draw();draw();
  };
  steps=runs=0;sent.clear();previews.clear();set(2);draw();draw();
  if(timeline)click("Joint angles",.12f);
  else {click("Joint",.24f);click("Left upper arm",.1f);}
  click("Local Z",.62f);
  assert(findControl("Use animation keys").checked);
  click("Apply pose");
  assert(previews.size()==1 && po::armKeyError(previews.front()).empty());
  click("Export pose");
  assert(sent.size()==1 && sent.front().armAnimation && po::armKeyError(sent.front()).empty());
  auto target=sent.front().draft.values;
  assert(target[4]!=po::Angles{} && target==previews.front().draft.values);
  click("Use animation keys",.05f);
  assert(!findControl("Use animation keys").checked && findControl("Apply pose").disabled);
  click("Apply pose");
  assert(sent.size()==1 && previews.size()==1 && !runs && !steps && !names.count("Export pose"));
  click("Step to F4 and keep draft");
  assert(steps==1 && sent.size()==1 && !runs);
  set(3,true);draw();draw();
  assert(!names.count("Move script draft to F4-6") && findControl("Apply pose").disabled);
  set(3);draw();draw();
  if(extend){
    if(timeline)click("Local Z",.34f);
    else click("Extend to here");
    assert(!names.count("Move script draft to F4-6") && findControl("Apply pose").disabled);
    click("Use animation keys",.05f);click("Export pose");
    assert(sent.size()==2 && steps==1 && !runs && sent.back().armAnimation);
    std::vector<po::Pose> rows;
    assert(po::preview(sent.back(),rows).empty() && rows.size()==2);
    assert(rows[0]==target && rows[1][4]!=po::Angles{} && ((rows[1]!=target)==timeline));
    ImGui::DestroyContext(ctx);
    return;
  }
  click("Move script draft to F4-6");
  assert(!names.count("Use animation keys") && !findControl("Apply pose").disabled);
  assert(steps==1 && sent.size()==1 && !runs);
  if(timeline){
    click("Undo draft");assert(findControl("Apply pose").disabled);
    click("Redo");assert(!findControl("Apply pose").disabled);
  }
  click("Apply pose");
  assert(sent.size()==2 && steps==1 && !runs);
  const auto& script=sent.back();
  assert(!script.armAnimation && script.draft.first==1 && script.draft.stop==2);
  assert(script.draft.values==target && po::edit(c,script).err.empty());
  ImGui::DestroyContext(ctx);
}
int main(int argc,char** argv){
  assert(argc==4);
  ops::Db db;db.ok=ops::readRon(argv[1],db);assert(db.ok);
  auto raw=bytes(argv[2]);assert(!(raw.size()%2));
  std::vector<short> sizes(raw.size()/2);std::memcpy(sizes.data(),raw.data(),raw.size());
  const ops::Ctx c{sizes.data(),int(sizes.size()),&db};
  auto data=decoy(c,bytes(argv[3]));
  for(bool timeline:{false,true})for(bool extend:{false,true})exercise(c,data,timeline,extend);
  std::cout<<"Both animation modes kept the F3 draft through stepping and moved it only on request.\n";
}
