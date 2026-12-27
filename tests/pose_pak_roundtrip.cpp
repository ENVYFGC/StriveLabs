// Compile without NDEBUG. Arguments are a local op database, size table,
// cached SLY .uasset + .uexp and an unused path in a private temp directory.
// This fixture never installs its output or opens the game.
#include "pose_test_script.h"
#include "script_pak.h"
#include "bake_core.h"
#include <stdexcept>
#include <filesystem>
namespace ex=po::ex;
namespace fs=std::filesystem;
using Bytes=ops::Bytes;
#define NEED(a) do{if(!(a))throw std::runtime_error(std::to_string(__LINE__)+" "+#a);}while(false)
int main(int argc,char** argv)try{
  NEED(argc==6);
  ops::Db db;db.ok=ops::readRon(argv[1],db);NEED(db.ok);ops::nameOps(db);
  auto raw=bytes(argv[2]);NEED(!raw.empty() && !(raw.size()%2));
  std::vector<short> sizes(raw.size()/2);std::memcpy(sizes.data(),raw.data(),raw.size());
  const ops::Ctx c{sizes.data(),int(sizes.size()),&db};
  const auto header=bytes(argv[3]),file=bytes(argv[4]);
  const auto jump=savedMove(c,file,"HomingJump");
  const auto taunt=savedMove(c,file,"NmlAtk5F");
  auto s=view(c,jump,0);s.move_owner=s.chr="SLY";s.state=s.selected="HomingJump";s.move_version=0;
  const auto keys=ex::controls(s);
  NEED(keys.size()==1 && keys[0].at==932 && keys[0].time==28 && keys[0].channel->track=="ex0");
  const ex::Angles target={-12750,8630,1125};
  auto change=ex::edit(c,{"SLY","HomingJump",0,jump,keys[0].at,target},"SLY","HomingJump",0,jump);
  NEED(change.err.empty() && change.sp.size()==1);
  const auto after=ops::applied(jump,change.sp);
  auto first=branchView(c,taunt,"SLY",0);
  auto p=po::inspectAt(first,0);
  NEED(p.error.empty() && p.branchScript && po::usesTauntSetup(p) && p.sprites.size()==23);
  NEED(po::selectorLayout(p,ops::lineStarts(c,taunt)));
  p.draft.values[5]={3,7,-6};
  auto rotate=po::edit(c,p);NEED(rotate.err.empty() && !rotate.sp.empty());
  const auto pose=ops::applied(taunt,rotate.sp);
  NEED(pose.size()==taunt.size()+128);
  const auto release=p.sprites.back()+40;
  NEED(std::equal(taunt.begin()+release,taunt.end(),pose.begin()+release+128));
  std::cout<<"PASS  distinct EX and first-route script edits. The later route bytes are unchanged.\n";
  auto rebuild=[&](const Bytes& a,const Bytes& b,const Bytes& h,const Bytes& t){
    script_pak::Result built;std::string err;
    if(!script_pak::rebuild(b,a,sizes.data(),int(sizes.size()),{{0,"HomingJump",h},{0,"NmlAtk5F",t}}, {},built,err))
      throw std::runtime_error(err);
    if(!built.left_out.empty())throw std::runtime_error(built.left_out.front());
    NEED(built.blocks==2 && built.lines==0);return built;
  };
  const auto out=rebuild(header,file,after,pose);
  const fs::path destination=argv[5];NEED(destination.extension()==".pak" && !fs::exists(destination));
  const std::string stem="RED/Content/Chara/SLY/Common/Data/BBS_SLY";
  std::vector<bake::PakFile> expected={{stem+".uasset",out.uasset},{stem+".uexp",out.uexp}},got;
  std::string why;
  if(!bake::writePak(destination.wstring(),expected,why) || !bake::checkPak(destination.wstring(),expected,why)
       || !bake::readPak(destination.wstring(),got,why))throw std::runtime_error(why);
  NEED(got.size()==2);
  auto read=[&](const std::string& suffix)->Bytes{
    for(const auto& item:got)if(item.name==stem+suffix)return item.data;
    throw std::runtime_error("Missing "+suffix);
  };
  const auto aa=read(".uasset"),bb=read(".uexp");
  const auto h=savedMove(c,bb,"HomingJump"),t=savedMove(c,bb,"NmlAtk5F");
  NEED(h==after && t==pose && h.size()==jump.size());
  const auto exKey=ex::keyAt("SLY",h,keys[0].at);
  NEED(exKey.channel==keys[0].channel && exKey.time==28 && exKey.value==target);
  for(size_t i=0;i<jump.size();++i)if(i<keys[0].at+36 || i>=keys[0].at+48)NEED(jump[i]==h[i]);
  std::cout<<"PASS  reopened both script files from the private PAK. HomingJump keeps 28 frames and all non-angle bytes.\n";
  auto reset=ex::edit(c,{"SLY","HomingJump",0,h,keys[0].at,keys[0].value},"SLY","HomingJump",0,h);
  NEED(reset.err.empty() && reset.sp.size()==1 && ops::applied(h,reset.sp)==jump);
  auto applied=po::inspectAt(branchView(c,t,"SLY",0),0);
  NEED(applied.error.empty() && applied.branchScript && applied.draft.values==p.draft.values);
  applied.draft.values={};
  auto undo=po::edit(c,applied);
  NEED(undo.err.empty() && ops::applied(t,undo.sp)==taunt);
  auto restored=rebuild(aa,bb,ops::applied(h,reset.sp),ops::applied(t,undo.sp));
  NEED(restored.uasset==header && restored.uexp==file);
  std::cout<<"PASS  removing both edits restores the complete source .uasset and .uexp byte for byte.\n";
  return 0;
}catch(const std::exception& e){
  std::cerr<<e.what()<<"\n";return 1;
}
