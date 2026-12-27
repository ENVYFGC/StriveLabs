// Standalone EX script test. Optional arguments: BBScript RON database,
// sizes.dat, and a folder of already extracted BBS_XXX.uexp fighter files.
// No engine, process, project or settings access.
#include "pose_ex.h"
#include <cassert>
#include <iostream>
#include <stdexcept>
using namespace box_editor;
namespace ex=box_editor::pose::ex;
namespace fs=std::filesystem;
using Bytes=ops::Bytes;
#define CHECK(x) do {if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" "+#x);}while(0)
static Bytes read(const fs::path& path){
  std::ifstream in(path,std::ios::binary);CHECK(in.good());
  return {std::istreambuf_iterator<char>(in),{}};
}
static void append(Bytes& b,int op,const char* name,ex::Values triple={}){
  size_t start=b.size();
  b.resize(start+(ops::unitBegin(op)?36:ops::unitEnd(op)?4:64));
  auto* p=b.data()+start;
  ops::wr(p,op);
  if(name)ops::putName(p+4,32,name);
  if(!ops::unitBegin(op) && !ops::unitEnd(op)){
    for(int i=0;i<3;++i)ops::wr(p+36+4*i,triple[i]);
    ops::wr(p+48,8);ops::wr(p+52,3);ops::wr(p+56,2);ops::wr(p+60,1);
  }
}
struct Count {
  int move=0,routine=0,known=0,raw=0,extra=0,legacy=0;
  std::map<int,int> by_op;
};
static void checkUnit(Count& count,const ops::Ctx& ctx,std::string fighter,const Bytes& b,const ExScript& expected){
  SideView view;
  view.move_owner=fighter;view.move_version=0;
  view.sel_kind=expected.routine?1:0;
  view.selected=expected.name;
  view.sel_code=b;
  int records=0;
  for(auto off:ops::lineStarts(ctx,b)){
    auto& row=view.sel_script.emplace_back();
    auto p=b.data()+off;
    row.op=ops::rd(p);row.offset=int(off);
    if(row.op==2)row.sprite=ops::cstr(p+4,32);
    if((row.op==2523 || row.op==2524 || row.op==2559) &&
       (ops::cstr(p+4,32).starts_with("ex") || ops::cstr(p+4,32)=="LowArm_L"))++records;
  }
  auto keys=ex::controls(view);
  CHECK(int(keys.size())==records && !keys.empty());
  view.sel_kind+=2;CHECK(ex::controls(view).empty());view.sel_kind-=2;
  view.sel_kind^=1;CHECK(ex::controls(view).empty());view.sel_kind^=1;
  if(expected.routine)++count.routine;else ++count.move;
  for(const auto& key:keys){
    CHECK(std::find(expected.tracks.begin(),expected.tracks.end(),std::make_pair(key.op,key.track))!=expected.tracks.end());
    ++count.by_op[key.op];
    if(key.channel)++count.known;else ++count.raw;
    if(key.track=="LowArm_L")++count.extra;
    else if(!expected.routine && key.channel && key.op==2524)++count.legacy;
    auto v=key.value;
    for(auto& x:v)x+=x>0?-1:1;
    ex::Request r{fighter,expected.name,0,b,key.at,v,key.op};
    auto apply=[&](const auto& req,const Bytes& bytes){return ex::edit(ctx,req,fighter,expected.name,0,bytes);};
    auto change=apply(r,b);
    CHECK(change.err.empty() && change.sp.size()==1);
    const auto after=ops::applied(b,change.sp);
    CHECK(b.size()==after.size());
    CHECK(std::equal(b.begin(),b.begin()+key.at+36,after.begin()));
    CHECK(std::equal(b.begin()+key.at+48,b.end(),after.begin()+key.at+48));
    auto result=ex::commandAt(fighter,after,key.at);
    CHECK(result && result.op==key.op && result.track==key.track && result.value==v && result.time==key.time);
    CHECK(!apply(r,after).err.empty());
    auto undo=r;undo.before=after;undo.angles=key.value;
    auto reverse=apply(undo,after);
    CHECK(reverse.err.empty() && ops::applied(after,reverse.sp)==b);
    auto wrong=r;wrong.op=r.op==2524?2523:2524;
    CHECK(!apply(wrong,b).err.empty());
  }
}
static void inspect(Count& count,const ops::Ctx& c,std::string fighter,const Bytes& bytes,size_t from,size_t end) {
  ex::Index index;
  size_t start=0,found=0,ptr=from;
  int indexed=0,original=0;
  while(ptr+4<=end){
    auto p=bytes.data()+ptr;
    int op=ops::rd(p),size=ops::sizeOf(c,op);
    CHECK(size>=4 && ptr+size_t(size)<=end);
    if(ops::unitBegin(op))start=ptr;
    if((op==2523 || op==2524 || op==2559) && (ops::cstr(p+4,32).starts_with("ex") || ops::cstr(p+4,32)=="LowArm_L"))
      ++original;
    index.observe(p,op,size);
    ptr+=size;
    if(index.files.size()>found){
      const auto& row=index.files[found++];
      CHECK(ops::unitEnd(op));
      for(const auto& x:row.tracks)CHECK(ex::describe(fighter,row).find(x.second)!=std::string::npos);
      int before=count.known+count.raw;
      checkUnit(count,c,fighter,Bytes(bytes.begin()+start,bytes.begin()+ptr),row);
      indexed+=count.known+count.raw-before;
    }
  }
  CHECK(ptr==end && original==indexed);
}
static void fixtures(){
  std::array<short,2596> sizes{};
  sizes[0]=sizes[15]=sizes[77]=sizes[78]=36;sizes[1]=sizes[16]=4;sizes[2]=40;
  ops::Db db;
  for(int op:{2523,2524,2559}){
    sizes[op]=64;
    db.instr[op].name=ex::command(op);
  }
  const ops::Ctx c{sizes.data(),int(sizes.size()),&db};
  CHECK(ex::binding("LUC","ex0")->bone=="G_lowarm_L");
  CHECK(ex::binding("LUC","ex0",2523)->bone=="G_pelvis");
  CHECK(ex::binding("LUC","ex0",2559)->bone=="G_thigh_L");
  CHECK(!ex::binding("KAO","ex0",2559));
  CHECK(!ex::binding("ABA","ex4"));
  CHECK(ex::binding("COS","ex0",2559)->bone=="G_stomach_def + G_chest_def");
  CHECK(std::string(ex::forearmName("COS",false))=="Left forearm");
  CHECK(!ex::valid({-1,200,400},2559) && !ex::valid({200,3001,400},2559));
  CHECK(!ex::valid({100,150001,0},2523) && !ex::valid({-360001,0,0},2524));
  for(auto bad:{"EX0","ex","ex-1","ex0_","ex1a","hand_R","G_chest","ex0/other"})CHECK(!ex::trackName(bad,2524));
  Count count;
  for(int h:{0,15}){
    Bytes b;
    append(b,h,"Fixture");
    append(b,2523,"ex0",{120,-300,240});
    append(b,2524,"ex0",{-1234,44,0});
    append(b,2559,"ex0",{900,1000,1200});
    append(b,2524,"ex4",{3000,2000,1000});
    append(b,2524,"ex4",{1000,-500,7000});
    append(b,2524,"LowArm_L",{1000,-500,7000});
    append(b,2524,"chest");
    append(b,h?16:1,nullptr);
    inspect(count,c,"LUC",b,0,b.size());
  }
  CHECK(count.move==1 && count.routine==1 && count.known==6 && count.raw==6);
  for(int h:{77,78}){
    Bytes callback;append(callback,h,"Test");append(callback,2524,"ex1");append(callback,16,nullptr);
    const auto name=ex::unitName(callback.data(),h);
    CHECK(!ex::editableUnit(callback));
    CHECK(!ex::edit(c,{"LUC",name,0,callback,36,{1000,0,1000}},"LUC",name,0,callback).err.empty());
  }
  Bytes b;append(b,0,"Test");append(b,2524,"ex1");append(b,1,nullptr);
  ex::Request r{"LUC","Test",0,b,36,{1000,0,1000}};
  auto reject=[&](const ex::Request& op){CHECK(!ex::edit(c,op,"LUC","Test",0,op.before).err.empty());};
  auto changed=r;changed.version=1;reject(changed);
  changed=r;changed.fighter="SLY";reject(changed);
  changed=r;changed.state="Other";reject(changed);
  changed=r;changed.at=37;reject(changed);
  changed=r;changed.at=size_t(-1);reject(changed);
  changed=r;changed.before.pop_back();reject(changed);
  changed=r;ops::wr(changed.before.data()+100,16);reject(changed);
  changed=r;changed.before.insert(changed.before.begin()+36,{1,0,0,0});changed.at=40;reject(changed);
  changed=r;changed.before.insert(changed.before.begin()+36,b.begin(),b.begin()+36);changed.at=72;reject(changed);
  db.instr[2524].name="boneScale";reject(r);
  db.instr[2524].name="boneRotation";sizes[2524]=60;reject(r);
  std::cout<<"PASS  EX identifier, typed targets, bounds, stale script, property and terminal checks\n";
}
int main(int argc,char** argv)try{
  fixtures();
  if(argc==1)return 0;
  CHECK(argc==4);
  ops::Db db;db.ok=ops::readRon(argv[1],db);CHECK(db.ok);
  auto b=read(argv[2]);CHECK(b.size()%2==0);
  std::vector<short> sizes(b.size()/2);std::memcpy(sizes.data(),b.data(),b.size());
  ops::Ctx c{sizes.data(),int(sizes.size()),&db};
  Count count;int scanned=0,used=0;
  for(const auto& f:fs::directory_iterator(argv[3])){
    auto name=f.path().stem().string();
    if(name.size()!=7 || !name.starts_with("BBS_") || f.path().extension()!=".uexp" || name=="BBS_CMN" || name=="BBS_DMY")continue;
    auto bytes=read(f.path());CHECK(bytes.size()>=60);
    int n=ops::rd(bytes.data()+52);CHECK(n>0 && n<=8000);
    size_t from=56+size_t(n)*36;CHECK(from<bytes.size()-4);
    int old=count.known+count.raw;
    inspect(count,c,name.substr(4),bytes,from,bytes.size()-4);++scanned;
    used+=old!=count.known+count.raw;
  }
  CHECK(scanned && count.known && count.raw);
  std::cout<<"PASS  "<<scanned<<" saved scripts, "<<used<<" with controls. "<<count.move<<" states, "<<count.routine
           <<" routines. "<<count.by_op[2524]<<" rotations (including "<<count.extra<<" LowArm_L), "
           <<count.by_op[2523]<<" positions, "<<count.by_op[2559]<<" scales. "<<count.known<<" named, "
           <<count.raw<<" raw. Prior strict rotation filter reached "<<count.legacy<<" commands.\n"
           <<"PASS  Every command changed and reversed in local copies, all bytes except the selected triple preserved.\n";
  return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
