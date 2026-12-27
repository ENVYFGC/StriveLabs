#include "weapon_pose.h"
#include <cassert>
#include <iostream>
using namespace weapon_pose;
int main(){
  std::string stem;int time=0;
  assert(parseSprite("abc123_04","abc",stem,time)&&stem=="abc123"&&time==20);
  for(auto bad:{"abc101_01/","abc../_01","abc000_","abc_1","def123_08","abc111_0000"})
    assert(!parseSprite(bad,"abc",stem,time));
  Layout layout;
  for(int n:{0,32,129,1024})assert(!layout.parse(Bytes(n,0xff),100));
  Channel c;c.times={0,10};c.values={{0,0,0},{20,0,0}};c.offset=64;
  assert(c.index(5)==-1 && c.sample(5,false).x==0 && c.sample(10,false).x==20);
  assert(c.slots(5).size()==1 && c.slots(5).front()==64 && c.slots(10).front()==76 && c.slots(11).empty());
  c.duplicateEnd=true;
  assert(c.slots(5).size()==1 && c.slots(5).back()==64 && c.slots(0).size()==1);
  c.duplicateEnd=false;
  {
    ReplayKeys pending;
    Bytes before(100),draft=before;
    std::vector<size_t> offsets;
    assert(pending.stage(c,0,{1,2,3},16,100,draft));
    assert(pending.stage(c,5,{1,2,3},16,100,draft));
    assert(!pending.stage(c,5,{1,2,4},16,100,draft));
    auto alias=c;alias.field=99;
    assert(!pending.stage(alias,0,{1,2,3},16,100,draft));
    assert(!pending.stage(c,10,{1,2,3},16,87,draft));
    assert(pending.stage(c,10,{0,0,0},16,100,draft));
    assert(pending.changed(before,draft,16,offsets) && offsets==std::vector<size_t>{48});
    auto other=c;other.offset=68;
    assert(pending.stage(other,0,{1,2,3},16,100,draft));
    assert(!pending.changed(before,draft,16,offsets));
  }
  Track sparse;sparse.pos=sparse.rot=c;
  assert(sparse.exact(0) && !sparse.isolated(0,15) && !sparse.exact(5));
  assert(sparse.isolated(10,15));
  c.times={0,5,15};c.values={{0,0,0},{0,.2f,0},{0,.5f,0}};
  assert(c.sample(10,true).y==.2f && c.slots(10).front()==76);
  sparse.pos=sparse.rot=c;
  assert(sparse.isolated(0,15) && !sparse.isolated(5,15));
  c.times={0};c.values={{3,4,5}};assert(c.sample(15,false).y==4 && c.slots(15).size()==1);
  Sample s;s.hasRoot=true;s.rootAxes[0].x=s.rootAxes[1].y=s.rootAxes[2].z=1;
  for(int id:{6,7}){
    auto& j=s.joints[id];j.ok=true;j.axis[0].x=j.axis[1].y=j.axis[2].z=1;
    j.p.x=id==6?20.f:-20.f;
  }
  Binding bind;
  for(int mode:{LeftGuided,RightGuided}){
    const int i=6+mode-LeftGuided,j=13-i;
    assert(bind.bind(s,{},s.joints[i].p,mode) && bind.guided && bind.hand==i-6);
    Transform d;
    assert(bind.delta(s.joints,d) && same(d,{}));
    for(int k=-80;k<=80;k++){
      auto moved=s.joints;
      moved[i].p.y+=k*.17f;
      for(auto& v:moved[i].axis)v=turn(v,{0,0,1},float(k)*.3f);
      moved[j].p=moved[i].p+turn(s.joints[j].p-s.joints[i].p,{0,1,0},float(k))*.75f;
      assert(bind.delta(moved,d));
      assert((d.point(s.joints[i].p)-moved[i].p).length()<.001f);
      auto line=d.point(s.joints[j].p)-moved[i].p;
      assert(std::fabs(line.length()-40)<.001f);
      assert((line*.75f-(moved[j].p-moved[i].p)).length()<.001f);
    }
    auto bad=s.joints;bad[j].p=bad[i].p;assert(!bind.delta(bad,d));
    bad[j].p=bad[i].p*2;assert(!bind.delta(bad,d));
    bad[j].p.x=NAN;assert(!bind.delta(bad,d));
    bad=s.joints;bad[j].ok=false;assert(!bind.delta(bad,d));
  }
  assert(!bind.bind(s,{},V{},6) && !bind.guided);
  assert(!bind.bind(s,{},{0,0,0},Automatic));
  assert(!bind.bind(s,{},{120,0,0},Automatic));
  assert(!bind.bind(s,{},{20,0,0},Independent));
  assert(bind.bind(s,{},{20,0,0},Automatic)&&bind.hand==0);
  assert(bind.bind(s,{},{-19,0,0},Automatic)&&bind.hand==1);
  assert(bind.bind(s,{},{-19,0,0},Left)&&bind.hand==0);
  auto target=s.joints;target[6].p.y=3;
  for(auto& a:target[6].axis)a=turn(a,{0,0,1},90);
  Transform change;
  assert(bind.delta(target,change));
  assert((change.point({27,0,0})-V{20,10,0}).length()<.0001f);
  assert(same(change*change.inverse(),{}));
  assert(!bind.bind(s,{},V{NAN,0,0},Right));
  // With a translated, half-size weapon root, local point 48 is
  // (20 + 4) / .5. Moving the wrist by 3 should move it by 6.
  Transform root;root.p={4,0,0};
  assert(!bind.bind(s,root,{48,0,0},Left,1,0));
  assert(bind.bind(s,root,{48,0,0},Automatic,1,.5f) && bind.hand==0);
  assert(bind.delta(target,change));
  assert((change.point({48,0,0})-V{48,6,0}).length()<.001f);
  std::cout<<"Weapon grip, switch, ambiguity, pivot, held keys and invalid-input tests passed.\n";
}
