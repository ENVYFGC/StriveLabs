// Build separately with src/core/bake_pkg.cpp. No game process or UI required.
// Optional arguments: sizes.dat, BBS_SLY.uexp, and folder of Slayer's cooked
// skeleton and sly025 body clip. User files are opened read-only.
#include "animation_workspace.h"
#include "weapon_pose.h"
#include <iostream>
#include <stdexcept>
#include <chrono>
namespace fs=std::filesystem;
namespace po=box_editor::pose;
namespace pg=pose_guide;
namespace aw=animation_workspace;
namespace ex=box_editor::pose::ex;
namespace op=box_editor::ops;
namespace wp=weapon_pose;
using Bytes=op::Bytes;
#define require(x) do { if(!(x))throw std::runtime_error(std::string("line ")+std::to_string(__LINE__)+" "+#x); } while(false)
static Bytes load(const fs::path& file) {
  std::ifstream f(file,std::ios::binary);
  require(f.good());
  return Bytes(std::istreambuf_iterator<char>(f),{});
}
static void append(Bytes& b,int code,size_t n,const char* label="",int duration=0){
  const auto start=b.size();b.resize(start+n);
  op::wr(b.data()+start,code);
  if(n>=36)op::putName(b.data()+start+4,32,label);
  if(n>=40)op::wr(b.data()+start+36,duration);
}
static void native(const op::Ctx& ctx,const Bytes& bytes){
  box_editor::SideView view;
  view.move_owner="SLY";view.selected="HomingJump";view.move_version=0;view.sel_code=bytes;
  for(auto offset:op::lineStarts(ctx,bytes)){
    box_editor::InstrView row;
    row.offset=int(offset);row.op=op::rd(bytes.data()+offset);
    if(row.op==2)row.sprite=op::cstr(bytes.data()+offset+4,32);
    view.sel_script.push_back(row);
  }
  const auto all=ex::controls(view);
  require(all.size()==1);
  const auto& key=all[0];
  require(key.channel->bone=="G_lowarm_L" && key.sprite=="sly025_03" && key.time==28);
  require((key.value==ex::Angles{-10000,0,0}));
  ex::Request r{"SLY","HomingJump",0,bytes,key.at,{-13250,7789,35000}};
  auto result=ex::edit(ctx,r,"SLY","HomingJump",0,bytes);
  require(result.err.empty() && result.sp.size()==1);
  auto changed=op::applied(bytes,result.sp);
  require(changed.size()==bytes.size());
  for(size_t i=0;i<bytes.size();++i)
    if(i<key.at+36 || i>=key.at+48)require(changed[i]==bytes[i]);
  require(ex::keyAt("SLY",changed,key.at).value==r.angles);
  auto reverse=r;reverse.before=changed;reverse.angles=key.value;
  require(op::applied(changed,ex::edit(ctx,reverse,"SLY","HomingJump",0,changed).sp)==bytes);
  require(!ex::edit(ctx,r,"SLY","HomingJump",1,bytes).err.empty());
  require(!ex::edit(ctx,r,"SLY","HomingJump",0,changed).err.empty());
  require(!ex::edit(ctx,r,"COS","HomingJump",0,bytes).err.empty());
  r.at++;require(!ex::edit(ctx,r,"SLY","HomingJump",0,bytes).err.empty());r.at--;
  r.angles[0]=360001;require(!ex::edit(ctx,r,"SLY","HomingJump",0,bytes).err.empty());
  for(int other:{2523,2559}){
    Bytes wrong=bytes;op::wr(wrong.data()+key.at,other);
    require(!ex::keyAt("SLY",wrong,key.at).channel);
  }
  require(!ex::binding("SLY","ex1") && !ex::binding("SOL","ex0"));
  require(ex::binding("COS","ex0")->bone=="G_waist");
  require(ex::binding("LUC","ex1")->bone=="G_lowarm_R");
  require(ex::binding("KAO","ex0")->bone=="G_lowarm_L");
  std::cout<<"PASS  EX rotation at +"<<key.at<<", exact angle change and reversal, timing preserved\n";
}
static void arms(){
  static_assert(pg::controls==16 && (pg::legMask&pg::upperMask)==0);
  for(int j:{14,15})for(bool reflected:{false,true}){
    const int hand=j-8,tip=hand+11;
    pg::Sample s;
    s.blend.weight=325; // Arm indices must bypass the six-entry leg blend.
    for(int i=0;i<pg::points;++i){
      auto& a=s.joints[i];a.ok=true;a.reflected=reflected;
      a.axis[0]={1,0,0};a.axis[1]={0,1,0};a.axis[2]={0,0,1};
    }
    s.joints[j].p={3,4,0};s.joints[hand].p={13,4,0};s.joints[tip].p={16,4,0};
    po::Pose value{};value[j][2]=90;
    auto goal=pg::rotate(s,value);
    require((goal[hand].p-pg::V{3,reflected?-6.f:14.f,0}).length()<.001f);
    require(std::abs((goal[tip].p-goal[hand].p).length()-3)<.001f);
    for(int i=0;i<pg::points;i++)if(i!=hand && i!=tip)
      require((goal[i].p-s.joints[i].p).length()==0);
    auto replay=s;replay.applied=value;replay.joints=goal;
    require((pg::rotate(replay,{})[hand].p-s.joints[hand].p).length()<.001f);
    require(aw::pathEnd(j)==hand && aw::limb(j)==aw::limb(hand));
    require((aw::limb(j)&pg::legMask)==0 && (aw::limb(j)&(1<<j)));
    require(pg::unchangedControls(s,s,value)==(1u<<j));
    require(pg::unchangedControls(s,replay,value)==0);
    require(pg::unchangedMessage(1u<<j,2).find("forearm")!=std::string::npos);
  }
  std::cout<<"PASS  independent left and right forearms, both facings, child joints and reversal\n";
}
static void motion(const op::Ctx& ctx){
  po::Plan p;p.state="Test";p.fighter="SLY";p.version=0;
  append(p.before,0,36,"Test");
  for(const auto* name:{"sly025_03","sly025_04","sly025_05","sly025_06"}){
    p.sprites.push_back(p.before.size());p.duration.push_back(3);
    p.original.emplace_back();append(p.before,2,40,name,3);
  }
  append(p.before,1,4);
  po::Pose pose{};pose[14]={-33,2,0};
  aw::Draft draft;draft.track.set(0,1<<14,pose);
  require(aw::extendRange(p,draft,2).empty());
  draft.undo();require(draft.track.keys.size()==1);draft.undo(true);
  bool upper,legs;require(aw::compile(p,draft.track,upper,legs).empty());
  require(upper && !legs && !po::legs(p) && po::changesUpper(p) && po::changesForearm(p));
  require(!po::edit(ctx,p).err.empty()); // no fake lowarm script commands
  p.armAnimation=true;
  require(po::armKeyError(p).empty());
  auto repeated=p;repeated.alternateSprites={"sly025_04"};
  require(!po::armKeyError(repeated).empty());
  auto mixed=p;pose[9][2]=6;draft.track.set(1,1<<9,pose);
  require(aw::compile(mixed,draft.track,upper,legs).empty() && upper && legs);
  require(po::legs(mixed) && po::changesForearm(mixed) && po::armKeyError(mixed).empty());
  std::cout<<"PASS  upper and mixed keys, range extension, draft Undo/Redo and shared-sprite protection\n";
}
static void saved(){
  auto folder=fs::current_path()/("ex-library-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  require(fs::create_directory(folder));
  aw::Saved one{"old",{}},two{"forearms",{}};
  one.data.mask=1<<13;one.data.values[13][2]=37;
  two.data.mask=(1<<14)|(1<<15);two.data.values[14]={1,2,3};two.data.values[15]={-5,-6,-7};
  require(aw::write(folder,one) && aw::write(folder,two));
  {std::ofstream f(folder/"short.slpose");f<<"SLPOSE 2\nTruncated\n16384\n0 0 0\n";}
  {std::ofstream f(folder/"bad.slpose");f<<"SLPOSE 1\nInvalid\n16384\n";for(int i=0;i<16;++i)f<<"1 1 1\n";}
  auto library=aw::read(folder);
  require(library.size()==2 && library[0].data==two.data && library[1].data==one.data);
  for(auto name:{"short.slpose","bad.slpose","pose-1.slpose","pose-2.slpose"})fs::remove(folder/name);
  fs::remove(folder);
  std::cout<<"PASS  legacy and extended pose libraries, invalid masks and truncated files\n";
}
static void cooked(const fs::path& dir){
  auto package=[&](std::string name){
    bake::Package p;std::string error;
    auto a=load(dir/(name+".uasset")),b=load(dir/(name+".uexp"));
    require(p.parse(a,b,error));return p;
  };
  auto rig=package("sly_body_Skeleton"),clip=package("sly025_body01");
  std::vector<std::string> names;require(leg_bake::skeleton(rig,names));
  std::vector<leg_bake::Edit> edits={{"G_lowarm_L",15,{-8,11,2}},{"G_lowarm_R",15,{4,-16,3}}};
  leg_bake::Stream stream;wp::BorrowedFrames frames;
  require(wp::planBorrowed(clip,names,edits,stream,frames,wp::BorrowScope::Forearm).empty());
  require(frames.size()==1 && frames.at(3).size()==2);
  auto rejected=edits;rejected.front().bone="G_thigh_L";
  require(!wp::planBorrowed(clip,names,rejected,stream,frames,wp::BorrowScope::Forearm).empty());
  auto a=clip.uasset,b=clip.uexp,preview=b;
  for(auto& k:frames.at(3))std::memcpy(preview.data()+stream.first+k.offset,k.value.data(),12);
  require(preview!=b);
  require(wp::isolateLegKeys(clip,names,edits,a,b,false).empty());
  require(leg_bake::apply(b,names,edits).empty());
  wp::Layout old,full,active;
  require(old.parse(clip.uexp,int(names.size())) && full.parse(b,int(names.size())) && active.parse(preview,int(names.size())));
  for(const auto& e:edits){
    int bone=int(std::find(names.begin(),names.end(),e.bone)-names.begin());
    wp::Channel src,out,replay;
    require(old.channel(clip.uexp,bone,1,src) && full.channel(b,bone,1,out) && active.channel(preview,bone,1,replay));
    for(int t=0;t<full.endFrame;t+=5){
      auto v=out.sample(t,true),p=src.sample(t,true);
      if(t==15){
        require((v-p).length()>.01f && (v-replay.sample(t,true)).length()==0);
      }else require((v-p).length()==0);
    }
  }
  for(auto& k:frames.at(3))std::memcpy(preview.data()+stream.first+k.offset,clip.uexp.data()+stream.first+k.offset,12);
  require(preview==clip.uexp);
  std::cout<<"PASS  Slayer two-arm borrowed preview bytes match isolated export, sibling sprites preserved and bytes restored\n";
}
int main(int argc,char** argv)try{
  std::array<short,2596> sizes{};
  sizes[0]=36;sizes[1]=4;sizes[2]=40;sizes[2524]=64;
  op::Db db;db.instr[2524].name="boneRotation";
  op::Ctx ctx{sizes.data(),int(sizes.size()),&db};
  Bytes synthetic;
  append(synthetic,0,36,"HomingJump");
  append(synthetic,2,40,"sly025_03",2);
  append(synthetic,2524,64,"ex0",-10000);
  op::wr(synthetic.data()+36+40+48,28);
  append(synthetic,1,4);
  native(ctx,synthetic);arms();motion(ctx);saved();
  if(argc==4){
    auto sz=load(argv[1]),data=load(argv[2]);require(sz.size()==sizeof(sizes));
    std::memcpy(sizes.data(),sz.data(),sz.size());
    require(data.size()>56);
    const int count=op::rd(data.data()+52);
    require(count>0 && count<10000);
    const auto table=56+36*count;
    require(size_t(table)<data.size());
    Bytes header;append(header,0,36,"HomingJump");
    auto it=std::search(data.begin()+table,data.end(),header.begin(),header.end());
    require(it!=data.end());auto pos=size_t(it-data.begin()),from=pos;
    require(op::rd(data.data()+pos)==0);
    while(pos+4<=data.size()){
      int code=op::rd(data.data()+pos),size=op::sizeOf(ctx,code);
      require(size>0 && pos+size<=data.size());
      pos+=size;if(code==1)break;
    }
    native(ctx,Bytes(data.begin()+from,data.begin()+pos));
    cooked(argv[3]);
  }else require(argc==1);
  return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
