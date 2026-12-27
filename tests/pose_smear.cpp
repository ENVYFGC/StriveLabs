#include "pose_smear.h"
#include <cassert>
#include <iostream>
using namespace box_editor;
using namespace box_editor::pose;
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
  auto base=bytes("beginState: s32'kao_200_atk'\nsprite: s32'null', 3\nlinkParticle: s32'kao_200_n01'\nsprite: s32'null', 3\nlinkParticle: s32'kao_200_n02'\nendState: \n");
  Plan p;
  p.state="NmlAtk5A";p.fighter="KAO";
  p.before=bytes("beginState: s32'NmlAtk5A'\nsprite: s32'kao200_02', 3\ncreateObject: s32'kao_200_atk', (PLAYER)\nsprite: s32'kao200_03', 3\nsprite: s32'kao200_04', 1\nendState: \n");
  for(auto at:ops::lineStarts(c,p.before)) if(ops::rd(p.before.data()+at)==2) p.sprites.push_back(at);
  p.original.resize(3);p.duration={3,3,1};p.draft.values[4][1]=24;
  smear::Pair a{},b{};
  assert(smear::angles(c,p,false,a,b) && a==smear::Pair{} && b==smear::Pair({24,0}));
  auto change=smear::edit(c,base,base,a,b);
  assert(change.err.empty() && change.sp.size()==2);
  auto punch=ops::applied(base,change.sp);
  assert(punch.size()==base.size()+64);
  assert(smear::offset(24)==smear::Pair({-141000,52000}));
  assert(smear::edit(c,base,punch,b,b).sp.empty());
  assert(ops::applied(punch,smear::edit(c,base,punch,b,a).sp)==base);
  auto custom=punch;custom[79]^=1;
  assert(!smear::edit(c,base,custom,b,a).err.empty());
  assert(ops::applied(base,smear::edit(c,base,base,b,b).sp)==punch);
  p.draft.stop=2;p.mode=Rise;
  assert(smear::angles(c,p,false,a,b) && b==smear::Pair({12,24}));
  p.original[0][4][1]=-24;
  assert(smear::angles(c,p,true,a,b) && a==b && a[0]==-24);
  p.duration[0]=4;assert(!smear::angles(c,p,false,a,b));
  p.duration[0]=3;p.fighter="SOL";assert(!smear::angles(c,p,false,a,b));
  auto now=base;smear::Pair previous{};
  for(int i=-90;i<=90;i++) {
    smear::Pair angle{i,i%3==0?i:i%3==1?0:-i};
    auto delta=smear::edit(c,base,now,previous,angle);
    assert(delta.err.empty());
    now=ops::applied(now,delta.sp);
    assert(now==ops::applied(base,smear::edit(c,base,base,{},angle).sp));
    assert(ops::applied(now,smear::edit(c,base,now,angle,{}).sp)==base);
    previous=angle;
  }
  std::cout<<"5P tests passed including 181 edits, restores, saved punches, protected effects and move guards.\n";
}
