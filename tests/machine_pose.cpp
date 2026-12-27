// New offline pair fixture. No game process or input devices are used.
#include "machine_pose.h"
#include <filesystem>
static std::filesystem::path assets;
#include <iostream>
#include <fstream>
#include <stdexcept>
using bake::Bytes;
using E=leg_bake::Edit;
namespace wp=weapon_pose;
namespace mp=machine_pose;
int n=0;
void expect(bool ok,const std::string& s){if(!ok)throw std::runtime_error(s);++n;}
void expectOK(std::string why,const std::string& what){expect(why.empty(),what+" "+why);}
bool readPair(const std::string& relative,Bytes& a,Bytes& b){
  auto read=[](const std::string& name,Bytes& b){
    std::ifstream f(assets/name,std::ios::binary);
    if(!f)return false;
    b.assign(std::istreambuf_iterator<char>(f),{});
    return true;
  };
  return read(relative+".uasset",a) && read(relative+".uexp",b);
}
std::string spell(const bake::Package& pkg,std::string name){
  for(auto& x:pkg.names)if(x.s==name)return x.s;
  return name;
}
struct Heap {
  Bytes raw,trackMap;
  bool reject=false;
  int writes=0;
};
std::map<std::wstring,Heap> fake;
struct Mock {
  Bytes before,after,trackMap;
  std::wstring path;
  std::vector<size_t> keys;
  uint8_t* find(const Bytes& reference,bool=true)const {
    auto it=fake.find(path);
    if(it==fake.end() || it->second.raw!=reference || it->second.trackMap!=trackMap)return nullptr;
    return it->second.raw.data();
  }
  void write(uint8_t* data,const Bytes& source)const {
    if(keys.empty())return;
    if(data!=after.data()){
      auto& heap=fake.at(path);
      expect(heap.raw.data()==data,"foreign write");
      ++heap.writes;
      if(heap.reject){heap.reject=false;return;}
    }
    for(auto at:keys)std::memcpy(data+at,source.data()+at,12);
  }
};
using Preview=mp::Preview<Mock>;
std::string id(int part){
  std::string mesh=part?"wlegs":"warms";
  auto clip="bed000_"+mesh+"01";
  return "/Game/Chara/BED/Costume01/Animation/Default/bed_"+mesh+"/"+clip+"."+clip;
}
void mount(const mp::Source& src) {
  auto& raw=src.anim.uexp;wp::Layout l;
  expect(l.parse(raw,int(src.bones.size())),"layout");
  auto& mem=fake[std::wstring(src.path.begin(),src.path.end())];
  mem.raw.assign(raw.begin()+l.first,raw.begin()+l.end);
  mem.trackMap.assign(raw.begin()+l.map,raw.begin()+l.map+4*l.n);
  mem.writes=0;
}
int main(int argc,char** argv)try{
  if(argc!=2)throw std::runtime_error("Provide the directory containing RED/Content.");
  assets=argv[1];
  mp::Source src[2];
  for(int i=0;i<2;++i){
    expectOK(src[i].load("bed000",i,readPair,spell),"source load");
    expect(src[i].path==id(i),"wrong object");
    expect(src[i].asset.find("/Default/body/")==std::string::npos,"companion path");
    mount(src[i]);
  }
  mp::Source bad;
  expect(!bad.load("bed/../../",0,readPair,spell).empty(),"unsafe path");
  expect(!bad.load("bed000",2,readPair,spell).empty(),"bad slot");
  auto miss=[](const auto&,auto&,auto&){return false;};
  expect(!bad.load("bed000",0,miss,spell).empty(),"missing rig");
  auto swapped=[&](const std::string& n,Bytes& a,Bytes& b){
    if(n.find("/Animation/")!=std::string::npos){a=src[1].anim.uasset;b=src[1].anim.uexp;return true;}
    return readPair(n,a,b);
  };
  expect(!bad.load("bed000",0,swapped,spell).empty(),"wrong skeleton");
  expect(wp::machineSlot("G_chest")==-1 && wp::machineSlot("G_uparm_L")==-1 &&
     wp::machineSlot("G_arms_root")==-1 && wp::machineSlot("G_foot_L_scl")==-1,"forbidden joints");
  Preview trial,paused;
  std::array<std::vector<E>,2> edits;
  for(int j=2;j<16;++j){
    auto bone=wp::machineBones[j];
    expect(wp::machineSlot(bone.name)==(j>=8 && j<14?1:0),"routing");
    edits[bone.slot].push_back({bone.name,35,{3+j,5-j,j-4}});
  }
  for(int i=0;i<2;++i){
    expectOK(paused.add(src[i],edits[i],true),"paused keys");
    edits[i].push_back({i?"G_calf_R":"G_hand_L",45,{-8,14,3}});
    expectOK(trial.add(src[i],edits[i]),"replay keys");
  }
  auto &arms=fake.at(trial.parts[0].clip.path),&legs=fake.at(trial.parts[1].clip.path);
  const auto ar=arms.raw,le=legs.raw;
  expect(paused.ready() && trial.ready(),"ready");
  expect(paused.show(7) && arms.raw!=ar && legs.raw!=le,"mixed still");
  const auto frozenArms=arms.raw,frozenLegs=legs.raw;
  expect(!trial.ready(),"blocked overlap");
  expect(paused.release() && arms.raw==ar && legs.raw==le,"restore paused");
  expect(trial.show(7) && arms.raw==frozenArms && legs.raw==frozenLegs,"same edits on replay");
  for(int i=0;i<2;++i){
    const auto& rig=src[i];auto& original=rig.anim.uexp;
    wp::Layout a,b;
    auto active=original;
    expect(a.parse(original,int(rig.bones.size())),"before layout");
    const auto& changed=i?legs.raw:arms.raw;
    std::memcpy(active.data()+a.first,changed.data(),changed.size());
    expect(b.parse(active,int(rig.bones.size())),"after layout");
    auto allowed=original;
    for(const auto& edit:edits[i])if(edit.frame==35){
      int k=int(std::find(rig.bones.begin(),rig.bones.end(),edit.bone)-rig.bones.begin());
      wp::Channel old,now;
      expect(a.channel(original,k,1,old) && b.channel(active,k,1,now),"missing channel");
      const auto slots=old.slots(35);
      expect(slots.size()==1,"wrong slot count");
      std::memcpy(allowed.data()+slots[0],active.data()+slots[0],12);
      auto desired=pose_guide::editedKey(wp::quat(old.sample(35,true)),edit.angles);
      auto seen=wp::quat(now.sample(35,true));
      double dot=desired.x*seen.x+desired.y*seen.y+desired.z*seen.z+desired.w*seen.w;
      expect(std::abs(dot)>.999999,"rotation mismatch "+edit.bone);
    }
    expect(active==allowed,"edit outside requested keys");
  }
  expect(trial.show(8) && arms.raw==ar && legs.raw==le,"untouched next sprite");
  expect(trial.show(9) && arms.raw!=ar && legs.raw!=le,"second sprite");
  expect(trial.show(-1) && arms.raw==ar && legs.raw==le,"leave move");
  arms.writes=legs.writes=0;
  legs.trackMap[0]^=1;
  expect(!trial.show(7) && arms.raw==ar && legs.raw==le && arms.writes==0 && legs.writes==0,"preflight abort");
  legs.trackMap[0]^=1;legs.reject=true;
  expect(!trial.show(7) && arms.raw==ar && legs.raw==le,"atomic rollback");
  expect(trial.show(7),"reactivation");arms.raw[15]^=1;
  auto changed=arms.raw;
  expect(!trial.release() && arms.raw==changed && legs.raw==le,"foreign stream preservation");
  mount(src[0]);
  Preview single;
  expectOK(single.add(src[0],{{"G_lowarm_L",15,{0,-11,0}}}),"one arm");
  expect(single.show(3) && arms.raw!=ar && legs.raw==le && single.release() && arms.raw==ar,"single arm restore");
  Preview reject;
  expect(!reject.add(src[1],{{"G_hand_L",5,{0,7,0}}}).empty(),"wrong part");
  expect(!reject.add(src[0],{{"G_uparm_base_L",5,{0,7,0},{0,1,0}}},true).empty(),"script conflict");
  expect(!reject.add(src[0],{{"G_lowarm_R",-5,{0,7,0}}}).empty(),"negative key");
  expect(!reject.add(src[1],{{"G_thigh_L",35,{0,7,0}},{"G_thigh_L",35,{0,9,0}}}).empty(),"duplicate key");
  expect(!reject.add(src[1],{{"G_foot_R",35,{0,7,0}},{"G_calf_R",30,{0,9,0}}},true).empty(),"mixed frozen frame");
  expect(arms.raw==ar && legs.raw==le,"final drift");
  std::cout<<n<<" assertions passed. Cached bed000 idle. 14 machine joints across two local arrays. No game."<<std::endl;
  return 0;
}catch(const std::exception& e){
  std::cerr<<"failed after "<<n<<" assertions: "<<e.what()<<std::endl;return 1;
}
