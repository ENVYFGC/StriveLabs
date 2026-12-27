// Standalone C++20 check. All move scripts and sample aliases are synthetic.
#include "move_pose.h"
#include <iostream>
#include <stdexcept>

namespace p = box_editor::pose;
namespace op = box_editor::ops;
using box_editor::SideView;
using namespace std;
#define REQUIRE(expr) do {if(!(expr)) throw runtime_error(string(#expr)+" at "+to_string(__LINE__));} while(false)

struct Fixture {
  vector<short> sizes = vector<short>(2596);
  op::Ctx ctx{sizes.data(), int(sizes.size()), nullptr};
  SideView v;
  Fixture(string selected="BranchProbe") {
    v.selected=v.state=selected;v.move_owner="TMP";v.sel_frames.linear=false;
    v.sel_frames.bodySamples.loaded=true;
    add(0,36,v.state,0);
  }
  void write(size_t off,int value){
    REQUIRE(off+4<=v.sel_code.size());
    memcpy(v.sel_code.data()+off,&value,4);
  }
  void add(int command,int len,string name={},int depth=1,int duration=0){
    REQUIRE(command>=0 && command<int(sizes.size()));
    REQUIRE(!sizes[command] || sizes[command]==len);
    sizes[command]=short(len);
    auto& r=v.sel_script.emplace_back(); r.op=command;r.depth=depth;
    r.offset=int(v.sel_code.size());v.sel_code.resize(size_t(r.offset)+len);
    write(r.offset,command);
    if(!name.empty()){
      int offset=op::labelAt(command);REQUIRE(offset+int(name.size())<len);
      memcpy(v.sel_code.data()+r.offset+offset,name.c_str(),name.size());
      if(command==11 || command==17 || op::gotoOp(command))r.call=name;
    }
    if(command==2){
      write(r.offset+36,duration); r.sprite=name;r.sprite_time=duration;
      auto& c=v.sel_frames.cells.emplace_back();
      c.sprite=name;c.dur=duration;c.first=v.sel_frames.total;
      c.line=int(v.sel_script.size())-1;v.sel_frames.total+=duration;
    }
  }
  void cell(string name,int duration=3){add(2,40,name,1,duration);}
  void finish(){add(1,4,{},0);}
  void fork(bool callback=true){
    add(24,44,"alternate");
    if(callback)add(11,36,"main");
    cell("tmp100_00");
    if(callback)add(17,36,"UnknownSetup");
    cell("tmp100_01");cell("tmp100_02");cell("tmp100_03");
    if(!callback)add(27,36,"_NEUTRAL");
    add(18,4);add(11,36,"alternate");
    cell("tmp100_07");cell("tmp100_08");finish();
  }
  void interrupt(){
    add(21,8);add(21,8,{},2);add(27,36,"OtherState",3);add(22,4,{},2);add(22,4);
    cell("tmp200_00",2);cell("tmp200_01",3);cell("tmp200_02",3);
    add(11,36,"loop");cell("tmp200_03");cell("tmp200_04");add(12,36,"loop");finish();
  }
  void scan(p::BranchUse& keys)const{
    for(const auto& r:v.sel_script)
      if(!keys.visit(v.sel_code.data()+r.offset,r.op,sizes[r.op]))break;
  }
};

static void branchSelection(){
  Fixture f;f.fork();
  auto& s=f.v;
  REQUIRE(!p::inspectScriptAnimation(s).error.empty());
  auto a=p::inspectAt(s,3);
  REQUIRE(a.error.empty() && a.keysOnly && a.opening && a.checkedTail);
  REQUIRE(a.sprites.size()==4 && a.alternateSprites.size()==2 && a.before==s.sel_code);
  REQUIRE(a.draft.first==1 && a.draft.stop==2 && p::branchLayout(f.ctx,a));
  REQUIRE(p::openingFrame(a,20)==8);
  REQUIRE(!p::inspectAt(s,9).error.empty() && !p::inspectAt(s,12).error.empty());
  a.draft.values[4]={7,-3,12};
  REQUIRE(p::edit(f.ctx,a).sp.empty() && !p::edit(f.ctx,a).err.empty());
  a.armAnimation=true;
  REQUIRE(p::armKeyAdvice(a) && p::armKeyError(a).empty());
  REQUIRE(p::edit(f.ctx,a).sp.empty());
  a.draft.stop=3;
  REQUIRE(p::armKeyError(a).empty());
  a.draft.stop=4;
  REQUIRE(!p::armKeyError(a).empty());
  a.draft.stop=2;
  auto copy=a;copy.weaponCapture=4;
  REQUIRE(!p::validatePose(copy).empty());
  copy=a;copy.alternateSprites.pop_back();
  REQUIRE(!p::branchLayout(f.ctx,copy));
  copy=a;copy.before[copy.sprites[0]+36]++;
  REQUIRE(!p::branchLayout(f.ctx,copy));
  copy=a;copy.sprites[1]++;
  REQUIRE(!p::branchLayout(f.ctx,copy));
  copy=a;copy.checkedTail=false;
  REQUIRE(!p::branchLayout(f.ctx,copy));
  copy=a;copy.original[2][5][1]=27;
  REQUIRE(!p::branchLayout(f.ctx,copy));
  REQUIRE(a.before==s.sel_code);
}

static void aliasProtection(){
  Fixture f;f.fork();
  auto& aliases=f.v.sel_frames.bodySamples.aliases;
  aliases["tmp100_07"]="tmp100_00";
  auto a=p::inspectAt(f.v,0);
  REQUIRE(a.error.empty() && a.keysOnly && p::openingFrame(a,0)==3);
  a.armAnimation=true;a.draft.values[5]={9,0,0};
  REQUIRE(p::armKeyError(a).find("shared")!=string::npos);
  vector<bool> duplicates;
  p::Pose leg{};leg[9]={-4,2,0};
  a.armAnimation=false;
  REQUIRE(!p::checkLegSamples(a,{leg},duplicates).empty());
  a.draft={1,2,leg};
  REQUIRE(p::checkLegSamples(a,{leg},duplicates).empty());
  aliases["tmp100_08"]="tmp100_01";
  aliases["tmp100_03"]="tmp100_02";
  REQUIRE(!p::inspectAnimation(f.v).error.empty());
}

static void interruptAndBlend(){
  Fixture f;f.interrupt();
  auto a=p::inspectAt(f.v,4);
  REQUIRE(a.keysOnly && a.sprites.size()==3 && p::branchLayout(f.ctx,a));
  REQUIRE(p::openingFrame(a,120)==4);
  a.armAnimation=true;a.draft.values[1]={1,2,3};
  REQUIRE(p::armKeyError(a).empty() && p::edit(f.ctx,a).sp.empty());
  Fixture b;
  b.add(21,8);b.add(14,36,"land",2);b.add(22,4);
  b.add(11,36,"front");
  b.cell("tmp250_00");b.cell("tmp250_01");b.cell("tmp250_02");b.cell("tmp250_03");
  b.add(11,36,"land");b.cell("tmp250_07");
  b.add(1695,44,"tmp250_00");b.add(2266,36,"tmp250_01");b.finish();
  auto v=p::inspectAnimation(b.v);
  REQUIRE(v.keysOnly && v.alternateSprites.size()==3 && p::branchLayout(b.ctx,v));
  REQUIRE(p::openingFrame(v,0)==6);
  v.armAnimation=true;v.draft.values[2]={9,0,1};
  REQUIRE(!p::armKeyError(v).empty());
  v.draft.first=1;v.draft.stop=2;
  REQUIRE(!p::armKeyError(v).empty());
  v.draft.first=2;v.draft.stop=3;
  REQUIRE(p::armKeyError(v).empty());
}

static void staleAndMalformed(){
  Fixture f;f.fork();
  auto rejected=[](const auto& s){REQUIRE(!p::inspectAnimation(s).error.empty());};
  auto s=f.v;s.sel_frames.bodySamples.loaded=false;rejected(s);
  s=f.v;s.sel_frames.cells[1].line++;rejected(s);
  s=f.v;s.sel_frames.cells[2].first++;rejected(s);
  s=f.v;s.sel_frames.cells[0].held=true;rejected(s);
  s=f.v;s.sel_script[1].call="unknown";rejected(s);
  s=f.v;s.sel_script[3].depth=2;rejected(s);
  s=f.v;s.sel_script[9].depth=2;rejected(s);
  s=f.v;s.sel_script[1].offset=-1;rejected(s);
  s=f.v;s.sel_script[2].offset+=4;rejected(s);
  s=f.v;s.sel_code.push_back(1);rejected(s);
  s=f.v;s.sel_code[4]++;rejected(s);
  s=f.v;s.sel_script.back().offset--;rejected(s);
  s=f.v;s.sel_script[3].sprite_time++;rejected(s);
  s=f.v;s.sel_script[10].sprite="tmp100_00";rejected(s);
  s=f.v;s.move_owner="BED";rejected(s);
  s=f.v;s.object=1;rejected(s);
  s=f.v;s.sel_kind=1;rejected(s);
  s=f.v;s.sel_off="offline";rejected(s);
  s=f.v;s.sel_code[40]='z';s.sel_script[1].call[0]='z';rejected(s);
  Fixture g;g.add(24,44,"other");g.add(11,36,"start");
  g.cell("tmp300_01");g.cell("tmp300_02");g.add(11,36,"other");
  g.add(p::rotation,64,"hand_L");g.cell("tmp300_03");g.finish();
  rejected(g.v);
}

static void ownership(){
  Fixture f;f.fork();
  p::SampleUse use;use.owner=f.v.selected;use.bodySamples=&f.v.sel_frames.bodySamples;
  use.targets.insert("tmp100_1");
  auto ext=[](Fixture& other){
    memcpy(other.v.sel_code.data()+4,"OtherMove\0",10);
    other.cell("tmp300_01");other.cell("tmp300_02");other.finish();
  };
  p::BranchUse scan{use};f.scan(scan);REQUIRE(scan.complete(1) && !scan.complete(2));
  Fixture other;ext(other);other.scan(scan);
  REQUIRE(scan.complete(2) && scan.separate(other.ctx,other.v.sel_code));
  f.v.sel_frames.bodySamples.aliases["tmp300_01"]="tmp100_01";
  p::BranchUse alias{use};f.scan(alias);other.scan(alias);
  REQUIRE(alias.other=="OtherMove" && !alias.complete(2));
  REQUIRE(!alias.separate(other.ctx,other.v.sel_code));
  f.v.sel_frames.bodySamples.aliases.clear();
  p::BranchUse event{use};f.scan(event);
  Fixture routine;routine.v.sel_script.clear();routine.v.sel_code.clear();
  routine.add(15,36,"EventRoutine",0);routine.add(2266,36,"tmp100_01");routine.add(16,4,{},0);
  routine.scan(event);REQUIRE(event.other=="EventRoutine" && !event.complete(1));
  p::BranchUse half{use};f.scan(half);
  REQUIRE(half.visit(other.v.sel_code.data(),0,36) && !half.complete(2));
}

static void selector(){
  Fixture reenter;
  reenter.add(24,44,"alt");reenter.add(11,36,"entry");
  reenter.cell("tmp101_00");reenter.cell("tmp101_01");reenter.cell("tmp101_02");
  reenter.add(11,36,"alt");reenter.cell("tmp101_03");reenter.add(12,36,"entry");reenter.finish();
  auto protectedPath=p::inspectAnimation(reenter.v);
  REQUIRE(protectedPath.keysOnly && !protectedPath.branchScript);
  op::Db db;
  auto& rot=db.instr[p::rotation];rot.name="boneRotation";rot.size=64;
  rot.args.resize(8);rot.args[0].kind=op::Arg::String32;
  rot.args[5]={op::Arg::Enum,"activeState"};
  db.enums["activeState"][0]="ACTV_NOT_ACTIVE";
  op::nameOps(db);db.ok=true;
  for(bool setup:{false,true}){
    Fixture f(setup?"NmlAtk5F":"Selector");
    if(setup){f.add(21,8);f.add(17,36,p::tauntSetup,2);f.add(22,4);}
    f.fork(false);
    f.sizes[p::rotation]=64;
    f.ctx.db=&db;
    auto a=p::inspectAt(f.v,3);
    REQUIRE(a.error.empty() && a.branchScript && !a.keysOnly);
    REQUIRE(p::usesTauntSetup(a)==setup);
    REQUIRE(p::selectorLayout(a,op::lineStarts(f.ctx,a.before)));
    a.draft.values[4]={12,2,-5};a.draft.stop=3;
    auto change=p::edit(f.ctx,a);
    REQUIRE(change.err.empty() && change.sp.size()==2);
    auto bytes=op::applied(a.before,change.sp);
    REQUIRE(bytes.size()==a.before.size()+128);
    const auto afterRelease=a.sprites.back()+40;
    REQUIRE(equal(a.before.begin()+afterRelease,a.before.end(),bytes.begin()+afterRelease+128));
    REQUIRE(op::rd(bytes.data()+afterRelease+64)==p::rotation);
    for(size_t i=36;i<64;i+=4)REQUIRE(op::rd(bytes.data()+afterRelease+64+i)==0);
    auto original=f.v;
    f.v.sel_code.clear();f.v.sel_script.clear();f.v.sel_frames.cells.clear();f.v.sel_frames.total=0;
    for(auto off:op::lineStarts(f.ctx,bytes)){
      const auto* ptr=bytes.data()+off;int code=op::rd(ptr);
      auto name=(op::gotoOp(code) || code==11 || code==0 || code==17 || code==2)?op::cstr(ptr+4,32):"";
      f.add(code,f.sizes[code],name,code==0 || code==1?0:code==17?2:1,code==2?op::rd(ptr+36):0);
    }
    f.v.sel_code=bytes;
    auto applied=p::inspectAt(f.v,3);
    REQUIRE(applied.branchScript && applied.draft.values==a.draft.values);
    applied.draft.values={};
    auto undo=p::edit(f.ctx,applied);
    REQUIRE(undo.err.empty() && op::applied(applied.before,undo.sp)==original.sel_code);
    auto invalid=a;
    invalid.before[invalid.sprites[2]]=27;
    REQUIRE(!p::selectorLayout(invalid,op::lineStarts(f.ctx,a.before)));
    REQUIRE(p::edit(f.ctx,invalid).sp.empty());
    if(setup){
      invalid=a;invalid.before[48]='X';
      REQUIRE(p::edit(f.ctx,invalid).sp.empty());
    }
  }
}

int main()try{
  branchSelection();aliasProtection();interruptAndBlend();staleAndMalformed();ownership();selector();
  cout<<"Synthetic branch selection, alias protection, interrupts, stale data and ownership checks passed.\n";
}catch(const exception& e){cerr<<e.what()<<'\n';return 1;}
