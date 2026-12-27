#include "pose_follow.h"
#include <cassert>
#include <iostream>
using namespace box_editor;
using namespace box_editor::pose;
using namespace box_editor::pose::follow;
int main(int argc,char** argv) {
  if(argc!=2) return 2;
  ops::Db db;
  db.ok=ops::readRon(argv[1],db);
  assert(db.ok);
  ops::nameOps(db);
  std::vector<short> sizes(10000);
  for(const auto& [op,i]:db.instr) if(op>=0 && op<int(sizes.size())) sizes[op]=short(i.size);
  ops::Ctx c{sizes.data(),int(sizes.size()),&db};
  auto bytes=[&](std::string text){
    ops::Bytes b; std::string err;
    if(!ops::assembleRange(c,text,1,INT_MAX,b,err)) {std::cerr<<err;std::abort();}
    return b;
  };
  Plan p;
  p.state="TestPunch";p.fighter="ABC";
  p.before=bytes("beginState: s32'TestPunch'\nsprite: s32'phase1', 3\ncreateObject: s32'Fist', (PLAYER)\nsprite: s32'phase2', 4\nsprite: s32'phase3', 1\nendState: \n");
  for(auto at:ops::lineStarts(c,p.before)) if(ops::rd(p.before.data()+at)==2) p.sprites.push_back(at);
  p.original.resize(3);p.duration={3,4,1};
  auto obj=spawns(c,p);
  assert(obj.size()==1 && obj[0].index==0 && obj[0].name=="Fist");
  auto base=bytes("beginState: s32'Fist'\nupon: (IMMEDIATE)\nlinkObjPosition: 2\nstopLinkObject: 2\nendUpon: \nsprite: s32'null', 3\nlinkParticle: s32'streak'\nsprite: s32'null', 4\nlinkParticle: s32'trail'\nendState: \n");
  auto strip=phases(c,p,obj[0],base);
  assert(strip.size()==2 && strip[1].particle=="trail" && strip[1].index==1);
  {
    auto audio=bytes("characterSfx: s32'cue'\nprivateSE: s32'last'\n");
    auto sound=base;
    sound.insert(sound.begin()+strip[0].at+36,audio.begin(),audio.end());
    auto seq=phases(c,p,obj[0],sound);
    assert(seq.size()==2 && seq[0].at==strip[0].at && seq[1].at==strip[1].at+audio.size());
    assert(priority(seq.front())>priority(strip.front()));
    std::vector<Transform> none(2),turn{{200,100,1500},{300,220,3300}},readback;
    auto changed=ops::applied(sound,replace(c,seq,none,turn).sp);
    assert(read(c,sound,changed,seq,std::vector<char>(ops::lineStarts(c,changed).size(),1),readback));
    assert(turn==readback && ops::applied(changed,replace(c,seq,turn,none).sp)==sound);
    sound.insert(sound.begin()+strip[0].at,audio.begin(),audio.end());
    assert(phases(c,p,obj[0],sound).empty());
  }
  p.duration[1]=2; assert(phases(c,p,obj[0],base).empty());p.duration[1]=4;
  Sample s;
  s.feet={333,5,124};s.forward={1,0,0};s.up={0,0,1};s.units=2000;
  for(int j:{4,5,6,7,14,15}) {
    auto& joint=s.joints[j];joint.ok=true;joint.axis[0]={1,0,0};joint.axis[1]={0,1,0};joint.axis[2]={0,0,1};
    joint.p=s.feet+V{(j%2?-1.f:1.f)*(j<6?20.f:j<8?80.f:48.f),0,155};
  }
  Bounds mesh{{60,30,155},{32,12,14},"abc_hand"};
  assert(match(s,mesh).arm==4);
  mesh.center.x=-60;assert(match(s,mesh).arm==5);
  mesh.center.x=0;assert(match(s,mesh).arm==-1);
  auto close=s;
  close.joints[6].p.x=close.joints[7].p.x=s.feet.x;
  assert(match(close,mesh).arm==-1);
  assert(match(close,mesh,1).arm==4 && match(close,mesh,2).arm==5);
  assert(match(close,mesh,3).arm==-1 && match(close,mesh,5).arm==-1);
  mesh.center.x=300;assert(match(s,mesh).arm==-1);
  assert(match(s,mesh,1).arm==-1 && match(s,mesh,2).arm==-1);
  mesh.center.x=60;
  Pose target{};target[4][1]=24;
  Transform t{};
  assert(project(s,4,target,t) && t.a==-24000 && t.x<0 && t.y>0);
  // Compare the exported script transform at the glove to the live
  // projection, including foreshortening, wrist turns and mirrored facing.
  int checked=0;
  for(int face:{1,-1})for(int a=-60;a<=60;a+=5)for(int wrist:{-15,0,15}){
    auto hand=s;
    hand.forward.x=float(face);
    hand.joints[17]=s.joints[6];hand.joints[17].p.x+=9;
    Pose edit{};edit[4][1]=a;edit[6][1]=wrist;
    auto live=hand;live.joints=rotate(hand,edit);
    Transform emitted;
    assert(project(hand,4,edit,emitted));
    V q,from,to;
    float w=std::cos(float(a)*.00872664626f);
    assert(punchPlane(hand,live,4,q,w,from,to));
    auto start=plane(hand,from),finish=plane(hand,to);
    float rad=emitted.a*.00001745329252f,cs=std::cos(rad),sn=std::sin(rad);
    V mapped{cs*start.x-sn*start.y+emitted.x/hand.units,sn*start.x+cs*start.y+emitted.y/hand.units,0};
    assert((mapped-finish).length()<.01f);
    assert((mapped-plane(hand,live.joints[17].p)).length()<.01f);
    ++checked;
  }
  std::cout<<"Passed "<<checked<<" glove preview and export comparisons."<<std::endl;
  auto shortened=s;
  shortened.joints[6].p=shortened.joints[4].p+V{12,45,0};
  shortened.joints[4].axis[1]=V{.7f,.71414284f,0};
  shortened.joints[4].axis[0]=V{.71414284f,-.7f,0};
  Transform shortTurn;
  assert(project(shortened,4,target,shortTurn) && std::abs(shortTurn.a)<=24001);
  {
    ClipLayers fill("elp_201_bake01");
    fill.add("elp_201_n01_ol");assert(!fill.valid());
    fill.add("elp_201_n01");assert(fill.valid());
    fill.add("elp_201_n02");assert(!fill.valid());
    ClipLayers linked("sly_201_bake01");
    for(auto m:{"sly_201_wind02","sly_201_bake","sly_201_bake","sly_201_wind01"})linked.add(m);
    assert(linked.valid());
    linked.add("sly_201_wind02");assert(!linked.valid());
    ClipLayers solo("ven_201_bake02");
    solo.add("ven_201_wind");assert(solo.valid());
    ClipLayers line("jko_201_strike01");
    line.add("jko_201_strike");assert(line.valid());
    for(auto name:{"jko_201_strike01_3on3","abc_201_strike01","jko_202_strike01","jko_201_smoke01"}){
      ClipLayers miss(name);miss.add("jko_201_strike");assert(!miss.valid());
    }
    Bounds arc{{52,0,67},{82,22,88},"body",true};
    box_editor::pose::Pose single{};
    single[9][1]=22;assert(sweepChoice(arc,{},single,0)==4);
    assert(sweepChoice(arc,{},single,3)==3);
    single[8][0]=3;assert(sweepChoice(arc,{},single,0)==0);
    single[9]={};assert(sweepChoice(arc,{},single,0)==3);
    arc.sweep=false;assert(sweepChoice(arc,{},single,0)==0);
    ClipLayers compact("abs_231_bake02");
    compact.add("abs231_bake01");assert(!compact.valid());
    compact.add("abs231_bake01");assert(compact.valid());
    ClipLayers mismatch("abs_231_bake02");
    mismatch.add("abs231_bake01");mismatch.add("abs_231_bake");assert(!mismatch.valid());
    LayerSet slash;
    assert(slash.add("abc_200_slash") && slash.add("abc_200_slash") && slash.valid());
    assert(!slash.add("abc_201_slash") && !slash.add("abc_200_bake"));
    LayerSet wind;
    assert(wind.add("abc_200_wind") && !wind.valid());
    assert(wind.add("abc_200_bake") && wind.valid());
    assert(!wind.add("xyz_200_wind") && !wind.add("abc_201_wind"));
    LayerSet invalid;
    assert(!invalid.add("abc_x00_wind") && !invalid.add("abc_200_weapon_slash"));
    auto clone=base,owner=p.before;auto privateName=std::string("SLF1_Fist");
    assert(privateSource(privateName)=="Fist" && privateSource("SLF0_Fist").empty());
    assert(renameEffect("Fist",privateName,clone));
    assert(redirectEffect(c,"Fist",privateName,owner));
    auto copy=p;copy.before=owner;
    auto spawned=spawns(c,copy);
    assert(spawned.size()==1 && spawned[0].name==privateName);
    assert(phases(c,copy,spawned[0],clone).size()==2);
    assert(renameEffect(privateName,"Fist",clone) && clone==base);
    assert(!renameEffect("Fist",std::string(32,'x'),clone) && clone==base);
    auto twice=bytes("beginState: s32'Punch'\nsprite: s32'abc200_02', 3\ncreateObject: s32'Fist', (PLAYER)\ncreateObject: s32'Fist', (PLAYER)\nendState: \n");
    auto untouched=twice;
    assert(!redirectEffect(c,"Fist",privateName,twice) && twice==untouched);
    assert(!redirectEffect(c,"Fist","SLF1_Miss",twice) && twice==untouched);
    Plan anchored=p;
    memcpy(anchored.before.data()+p.sprites[0]+4,"abc200_01",10);
    auto tail=[&](int first,int last,std::string particle,std::string pre=""){
      return bytes("beginState: s32'Fist'\nupon: (IMMEDIATE)\nlinkObjPosition: 3\nstopLinkObject: 2\nsetLinkObjectDestroyOnStateChange: 2\nsetLinkObjectDestroyOnDamage: 2\n"+pre+"endUpon: \nsprite: s32'null', "+std::to_string(first)+"\nlinkParticle: s32'abc_200_bake01'\nsprite: s32'null', "+std::to_string(last)+"\nlinkParticle: s32'"+particle+"'\nendState: \n");
    };
    auto visual=tail(3,10,"abc_200_bake02","addPositionY: 0, -12000\n");
    auto seq=phases(c,anchored,obj[0],visual);
    assert(seq.size()==2 && seq[0].anchored && seq[0].raise==-12000 && seq[1].ticks==10 && seq[1].index==1);
    assert(priority(seq[0])>priority(strip[0]));
    assert(phases(c,anchored,obj[0],tail(4,10,"abc_200_bake02")).empty());
    assert(phases(c,anchored,obj[0],tail(3,21,"abc_200_bake02")).empty());
    assert(phases(c,anchored,obj[0],tail(3,10,"xyz_200_bake02")).empty());
    assert(phases(c,anchored,obj[0],tail(3,10,"abc_200_wep01")).empty());
    assert(phases(c,anchored,obj[0],tail(3,10,"abc_200_bake02","addPositionY: 0, 50001\n")).empty());
    std::vector<Transform> none(2),turn(2),got;
    turn[0]={-5500,16000,22500};
    auto tested=ops::applied(visual,replace(c,seq,none,turn).sp);
    assert(read(c,visual,tested,seq,std::vector<char>(ops::lineStarts(c,tested).size(),1),got) && turn==got);
    assert(ops::applied(tested,replace(c,seq,turn,none).sp)==visual);
    auto held=bytes("beginState: s32'Fist'\nupon: (IMMEDIATE)\nlinkObjPosition: 2\nstopLinkObject: 2\nendUpon: \nsprite: s32'null', 16\nlinkParticle: s32'streak'\nendState: \n");
    auto floor=bytes("beginState: s32'Fist'\nupon: (IMMEDIATE)\nlinkObjPosition: 2\nendUpon: \nsprite: s32'null', 3\nlinkParticle: s32'dust'\nendState: \n");
    assert(phases(c,p,obj[0],held).size()==1);
    assert(phases(c,p,obj[0],floor).empty());
    Sample leg=s;
    for(int k=0;k<2;++k) for(int j:{8,10,12,19}) {
      auto& bone=leg.joints[j+k];bone=s.joints[4];
      bone.p=leg.feet+V{(k?-1.f:1.f)*(j==8?10.f:j==10?45.f:j==12?80.f:94.f),0,65};
    }
    Bounds trail{{60,0,65},{32,12,12},"leg"};
    assert(match(leg,trail).arm==8);
    auto partial=leg;partial.joints[6].ok=false;
    assert(match(partial,trail).arm==8);
    assert(match(leg,trail,3).arm==8 && match(leg,trail,1).arm==-1);
    trail.tag="body";trail.center.x=-60;assert(match(leg,trail).arm==9);
    trail.center.z=155;assert(match(leg,trail).arm==5);
    trail.center.z=110;assert(match(leg,trail).arm==-1);
    for(int j=8;j<14;++j) {
      Pose kick{};kick[j][1]=24;
      Transform turn;
      assert(project(leg,8+j%2,kick,turn) && std::abs(turn.a)==24000);
      assert(project(leg,9-j%2,kick,turn) && turn==Transform{});
    }
  }

  auto replay=s;replay.joints=pose_guide::rotate(s,target);replay.applied=target;
  assert(match(replay,mesh).arm==4);
  Transform same;assert(project(replay,4,target,same) && same==t);
  s.forward.x=-1;assert(match(s,mesh).arm==5);
  s.forward.x=1;
  std::vector<Transform> old(2),now;
  std::vector<char> flags(ops::lineStarts(c,base).size());
  auto code=base;
  for(int i=-90;i<=90;++i) {
    target[4][1]=i;
    assert(project(s,4,target,t));
    std::vector<Transform> next{t,i%2?t:Transform{}};
    auto ch=replace(c,strip,old,next);
    assert(ch.err.empty());
    auto after=ops::applied(code,ch.sp);
    flags=ops::carryFlags(c,code,flags,ch.sp,after);
    assert(read(c,base,after,strip,flags,now) && now==next);
    assert(replace(c,strip,now,next).sp.empty());
    auto bad=after;bad[5]^=1;
    assert(!read(c,base,bad,strip,flags,now));
    if(after!=base) assert(!read(c,base,after,strip,{},now));
    assert(ops::applied(after,replace(c,strip,next,std::vector<Transform>(2)).sp)==base);
    code=after;old=next;
  }
  std::cout<<"Automatic follow: 181 edits, reset, re-edit, mirroring, ambiguous arms, timing and edit protection passed.\n";
}
