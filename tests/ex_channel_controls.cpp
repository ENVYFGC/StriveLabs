// Screenless ImGui check of EX editing only. Uses a RON file, sizes.dat and
// the saved 5.05 BBS_LUC, ABA, COS, BED and KAO fighter .uexp files.
#include "pose_panel_fixture.h"
namespace ex=po::ex;
namespace fs=std::filesystem;
#define CHECK(x) do {if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" "+#x);}while(0)
static SideView loadUnit(const ops::Ctx& c,const fs::path& dir,std::string owner,std::string name){
  const auto raw=bytes((dir/("BBS_"+owner+".uexp")).string().c_str());
  size_t at=56+size_t(ops::rd(raw.data()+52))*36;
  while(at+4<=raw.size()-4){
    auto* p=raw.data()+at;
    int op=ops::rd(p),n=ops::sizeOf(c,op);
    CHECK(n>0 && at+n<=raw.size()-4);
    if(ops::unitBegin(op) && ex::unitName(p,op)==name){
      SideView s;s.sel_kind=op?1:0;s.selected=s.state=name;
      s.move_owner=s.chr=owner;s.move_version=0;
      const size_t start=at;
      while(at+4<=raw.size()-4){
        auto r=raw.data()+at;
        auto& line=s.sel_script.emplace_back();
        line.op=ops::rd(r);line.offset=int(at-start);
        int size=ops::sizeOf(c,line.op);CHECK(size>0 && at+size<=raw.size()-4);
        if(line.op==2)line.sprite=ops::cstr(r+4,32);
        at+=size;
        if(ops::unitEnd(line.op)){
          s.sel_code.assign(raw.begin()+start,raw.begin()+at);
          return s;
        }
      }
      throw std::runtime_error("invalid script");
    }
    at+=n;
  }
  throw std::runtime_error("missing "+name);
}
static void exercise(const ops::Ctx& c,const fs::path& dir,float width){
  auto* context=ImGui::CreateContext();auto& io=ImGui::GetIO();
  io.DisplaySize={1200,960};io.IniFilename=io.LogFilename=nullptr;
  io.DeltaTime=1.f/60.f;context->TestEngineHookItems=true;
  unsigned char* pixels;int w,h;
  io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
  Panel p;
  ex::native.clear();
  bool draft=false;
  auto draw=[&](){
    names.clear();bounds.clear();
    ImGui::NewFrame();ImGui::SetNextWindowPos({10,10});ImGui::SetNextWindowSize({width,850});
    ImGui::Begin("EX",nullptr,ImGuiWindowFlags_NoSavedSettings);
    ImGui::SetNextItemOpen(true,ImGuiCond_Always);
    p.ex_rotations(draft);
    // BeginCombo registers the bounds but does not emit an item label.
    ImGui::PushID(p.side);
    ImGui::PushID(p.s.move_owner.c_str());
    ImGui::PushID(p.s.selected.c_str());
    ImGui::PushID("ex_channels");
    for(auto label:{"##ex_track","##ex_command"}){
      auto id=ImGui::GetID(label);
      if(bounds.count(id))names[label]=bounds.at(id);
    }
    ImGui::PopID();ImGui::PopID();ImGui::PopID();ImGui::PopID();
    ImGui::End();ImGui::Render();
    for(auto& [name,item]:names)
      if(name.starts_with("Apply EX") || name=="Discard" || name=="Undo applied##ex" || name=="Redo##ex"){
        CHECK(item.rect.Max.x<10+width+1);
      }
  };
  auto click=[&](const std::string& name){
    auto target=findControl(name.c_str());
    CHECK(!target.disabled);
    io.AddMousePosEvent(target.rect.GetCenter().x,target.rect.GetCenter().y);draw();
    io.AddMouseButtonEvent(0,true);draw();
    io.AddMouseButtonEvent(0,false);draw();draw();draw();
  };
  auto open=[&](const std::string& fighter,const std::string& name){
    p.s=loadUnit(c,dir,fighter,name);draw();draw();
  };
  auto select=[&](const std::string& key){
    click("##ex_track");click(key);
  };
  auto submit=[&](int op,size_t at){
    const char* label=op==2523?"Apply EX position":op==2524?"Apply EX rotation":"Apply EX scale";
    const char* reset=op==2523?"Zero offsets":op==2524?"Zero angles":"Normal size";
    CHECK(findControl(label).disabled);
    draft=true;draw();CHECK(findControl(reset).disabled);draft=false;draw();
    click(reset);CHECK(!findControl(label).disabled);
    if(names.count("##ex_track"))CHECK(findControl("##ex_track").disabled);
    click("Discard");CHECK(findControl(label).disabled);
    size_t count=ex::native.size();
    click(reset);click(label);CHECK(ex::native.size()==count+1);
    auto& r=ex::native.back();CHECK(r.op==op && r.at==at);
    auto result=ex::edit(c,r,p.s.move_owner,p.s.selected,0,p.s.sel_code);
    CHECK(result.err.empty() && result.sp.size()==1);
    p.s.sel_code=ops::applied(p.s.sel_code,result.sp);
    draw();draw();CHECK(findControl(label).disabled);
    std::cout<<p.s.move_owner<<" / "<<p.s.selected<<" / "<<label<<" +"<<at<<" / "<<width<<" OK\n";
  };
  open("LUC","HomingJump");
  submit(2559,504);
  select("ex0   Position");submit(2523,568);
  select("ex0   Rotation");submit(2524,1472);
  select("ex1   Rotation");submit(2524,2272);
  open("ABA","CmnActCrouch");
  select("ex3   Scale");
  click("##ex_command");
  auto it=std::find_if(names.begin(),names.end(),[](auto& kv){return kv.first.ends_with("+4332");});
  CHECK(it!=names.end());std::string row=it->first;click(row);
  submit(2559,4332);
  select("ex4   Rotation");submit(2524,5772);
  open("COS","OnIdling");
  submit(2524,592);
  select("ex3   Scale");submit(2559,1336);
  open("BED","BoneControl_1");
  select("ex1   Position");submit(2523,124);
  select("ex2   Scale");submit(2559,380);
  open("KAO","HomingJump");
  submit(2559,624);
  CHECK(ex::native.size()==11);
  ImGui::DestroyContext(context);
}
int main(int argc,char** argv)try{
  CHECK(argc==4);
  ops::Db db;db.ok=ops::readRon(argv[1],db);CHECK(db.ok);
  auto raw=bytes(argv[2]);CHECK(!(raw.size()%2));
  std::vector<short> sizes(raw.size()/2);std::memcpy(sizes.data(),raw.data(),raw.size());
  const ops::Ctx c{sizes.data(),int(sizes.size()),&db};
  for(float width:{280.f,460.f})exercise(c,argv[3],width);
  std::cout<<"PASS  Group selection, repeated lines, property isolation, pose draft guard and exact emitted requests.\n";
  return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
