// Screenless interaction with the real controls. ImGui receives only its
// own synthetic events. There are no engine, window, or keyboard backends.
#include "pose_panel_fixture.h"
namespace ex=po::ex;
static void exercise(const ops::Ctx& c,const ops::Bytes& jump,int id,bool timeline,bool native,bool machine,const SideView* branch=nullptr,int joint=14){
  auto* context=ImGui::CreateContext();auto& io=ImGui::GetIO();
  io.DisplaySize={1760,1590};io.IniFilename=io.LogFilename=nullptr;
  io.DeltaTime=1.f/60.f;context->TestEngineHookItems=true;
  unsigned char* pixels;int w,h;
  io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
  Panel panel;
  const char* who=branch?branch->move_owner.c_str():machine?"BED":"SLY";
  std::cout<<who<<" / "<<(timeline?"Advanced":"Quick")<<(branch?" / "+branch->selected+" / joint "+std::to_string(joint):native?" / native EX":" / handle")<<std::endl;
  sent.clear();previews.clear();ex::native.clear();
  auto script=jump;
  const auto first=native?"HomingJump":"TestArm";
  int at=0;
  if(!native && !branch){
    script.clear();
    auto append=[&](int op,const char* name){
      auto off=script.size();script.resize(off+ops::sizeOf(c,op));
      ops::wr(script.data()+off,op);
      if(*name)ops::putName(script.data()+off+4,32,name);
      if(op==2)ops::wr(script.data()+off+36,3);
    };
    append(0,first);
    append(2,machine?"bed000_03":"sly025_03");
    append(2,machine?"bed000_04":"sly025_04");
    append(2,machine?"bed000_05":"sly025_05");
    append(1,"");
  }
  if(branch)panel.s=*branch;
  else{
    panel.s=view(c,script,at);
    panel.s.move_version=0;panel.s.chr=panel.s.move_owner=who;
    panel.s.selected=panel.s.state=first;
    panel.s.sel_frames.linear=true;panel.s.sel_frames.bodySamples.loaded=true;
  }
  panel.v.side[1].present=true;panel.v.side[1].chr=panel.v.side[1].move_owner="SOL";
  captured=frame(panel.s);
  captured.id=id;
  auto sample=std::make_shared<pg::Sample>(*captured.frames[at]);
  sample->screen={.8f,.45f,0};sample->basis[0]={.002f,0,0};sample->basis[1]={0,-.002f,0};
  for(int j=0;j<pg::points;++j){
    auto& joint=sample->joints[j];joint.ok=true;joint.p={float(j)*1.5f,float(j)*-.6f,0};
    joint.axis[0]={1,0,0};joint.axis[1]={0,1,0};joint.axis[2]={0,0,1};
  }
  captured.frames[at]=sample;
  auto draw=[&](){
    names.clear();bounds.clear();
    ImGui::NewFrame();ImGui::SetNextWindowPos({10,10});ImGui::SetNextWindowSize({820,1530});
    ImGui::Begin("Forearm fixture",nullptr,ImGuiWindowFlags_NoSavedSettings);
    panel.animate(timeline);
    const auto joint=ImGui::GetID("##joint");
    if(bounds.count(joint))names["picker"]=bounds.at(joint);
    ImGui::End();ImGui::Render();
  };
  auto click=[&](const char* name,float x=.5f){
    auto r=findControl(name).rect;
    io.AddMousePosEvent(r.Min.x+x*r.GetWidth(),r.GetCenter().y);draw();
    io.AddMouseButtonEvent(0,true);draw();io.AddMouseButtonEvent(0,false);draw();draw();draw();
  };
  draw();draw();
  if(native){
    assert(findControl("Apply EX rotation").disabled);
    click("Zero angles");assert(!findControl("Apply EX rotation").disabled);
    click("Discard");assert(findControl("Apply EX rotation").disabled);
    click("Zero angles");click("Apply EX rotation");
    assert(ex::native.size()==1 && sent.empty() && previews.empty());
    const auto& r=ex::native.front();
    assert(r.at==932 && r.angles==ex::Angles{});
    auto change=ex::edit(c,r,"SLY","HomingJump",0,jump);
    assert(change.err.empty() && change.sp.size()==1);
    const auto after=ops::applied(jump,change.sp);
    assert(ex::keyAt("SLY",after,r.at).time==28);
    panel.s.sel_code=after;++panel.s.move_version;draw();draw();
    assert(findControl("Apply EX rotation").disabled);
    panel.s.sel_code=jump;++panel.s.move_version;draw();draw();
    assert(findControl("Apply EX rotation").disabled);
    for(size_t i=0;i<jump.size();++i)if(i<r.at+36 || i>=r.at+48)assert(jump[i]==after[i]);
  }else{
    if(timeline)click("Joint angles",.15f);
    click("picker",.18f);
    click(joint==5?"Right upper arm":joint==8?"Left thigh":machine?"Left forearm":"Left forearm (ex0)",.18f);
    click("Local Z",.64f);
    assert(!findControl("Apply pose").disabled && !names.count("Use animation keys"));
    click("Apply pose");
    if(branch && branch->selected=="NmlAtk5F"){
      assert(previews.empty() && sent.size()==1 && sent.front().branchScript);
      assert(sent.front().draft.values[5][1]!=0 && po::edit(c,sent.front()).err.empty());
      ImGui::DestroyContext(context);return;
    }
    click(machine?"Export machine pose":joint==8?"Export legs":"Export pose");
    assert(sent.size()==1 && previews.size()==1);
    const auto& p=sent.front();
    assert(p.draft.values[joint][1]!=0 && p.draft.values==previews.front().draft.values);
    assert(po::legs(p)==(joint==8) && po::changesForearm(p)==(joint==14));
    assert(p.armAnimation==(!machine && joint!=8) && previews.front().armAnimation==p.armAnimation);
    if(branch)assert(p.keysOnly && !p.branchScript && po::branchLayout(c,p));
    if(machine){
      panel.v.side[1].chr="OBJ";panel.v.side[1].move_owner="BED";draw();draw();
      assert(findControl("Apply pose").disabled && !findControl("Export machine pose").disabled);
      click("Apply pose");assert(previews.size()==1);
    }else if(p.armAnimation)assert(po::armKeyError(p).empty());
  }
  ImGui::DestroyContext(context);
}
int main(int argc,char** argv){
  assert(argc==5);
  ops::Db db;db.ok=ops::readRon(argv[1],db);assert(db.ok);
  auto raw=bytes(argv[2]);assert(!(raw.size()%2));
  std::vector<short> sizes(raw.size()/2);std::memcpy(sizes.data(),raw.data(),raw.size());
  const ops::Ctx c{sizes.data(),int(sizes.size()),&db};
  auto data=savedMove(c,bytes(argv[3]),"HomingJump");
  auto taunt=branchView(c,savedMove(c,bytes(argv[3]),"NmlAtk5F"),"SLY",0);
  auto reload=branchView(c,savedMove(c,bytes(argv[4]),"Reload"),"COS",0);
  int id=606;
  for(bool timeline:{false,true}){
    exercise(c,data,id++,timeline,true,false);
    exercise(c,data,id++,timeline,false,false);
    exercise(c,data,id++,timeline,false,true);
    exercise(c,data,id++,timeline,false,false,&taunt,5);
    exercise(c,data,id++,timeline,false,false,&reload,5);
    exercise(c,data,id++,timeline,false,false,&reload,8);
  }
  std::cout<<"PASS  both modes send native EX rotations, forearms, machine and branch edits to the correct endpoints.\n";
}
