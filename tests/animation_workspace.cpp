#include "animation_workspace.h"
#include <iostream>
#include <chrono>
#include <cassert>
using namespace animation_workspace;
int main() {
  int cases=0;
  for(int mask=0;mask<256;mask++)for(int arm=0;arm<3;arm++)for(int leg=0;leg<2;leg++){
    bool machine=mask&1,opening=mask&2,upper=mask&4,legs=mask&8,posed=mask&16;
    bool active=mask&32,strike=mask&64,copy=mask&128;
    auto o=destination(machine,opening,upper,legs,posed,arm,leg,active,strike,copy);
    bool valid=!machine && !opening && (upper || legs);
    assert(o.weapon==(valid && (legs?(upper || posed)&&leg==1:arm==2)));
    assert(o.replay==(valid && !legs && arm==1));
    assert(o.strike==(valid && active && strike && !o.weapon));
    assert(o.copy==(valid && (legs?(!upper && (!posed || leg==0)):arm==0) && !(active && strike) && copy));
    assert(!o.weapon || !(o.strike || o.replay || o.copy));
    ++cases;
  }
  std::cout<<cases<<" pose output choices and hidden setting guards passed.\n";
  po::Plan p;p.duration={2,3,5,4,2};p.sprites={0,40,80,120,160};p.original.resize(5);
  assert(scrub(0,1,450,48,28)==0 && scrub(450,1,450,48,28)==27);
  assert(scrub(73,14,450,48,28)==4);
  for(float x:{-1.f,-10000.f,451.f,50000.f})assert(scrub(x,8,450,48,28)==-1);
  assert(scrub(NAN,1,450,48,28)==-1 && scrub(20,-100,450,48,28)==-1 && scrub(10,10,0,48,28)==-1);
  p.state="Punch";p.fighter="ABC";auto edited=p;edited.before={1,2,3};
  assert(keepCursor(p,edited,4,16) && !keepCursor(p,edited,16,16));
  edited.duration[0]++;assert(!keepCursor(p,edited,4,16));
  p.original[1][10]={18,0,6};
  Draft d;
  auto& t=d.track;
  Pose a{},b{};b[4][1]=50;b[5][0]=89;
  auto orig=t;t.set(0,1<<4,a);t.set(3,1<<4,b);t.curve=Linear;d.save(orig);
  std::vector<Pose> rows;assert(evaluate(p,t,rows));
  assert(rows[0]==a && rows[1][4][1]==10 && rows[2][4][1]==25 && rows[3][4][1]==50);
  assert(rows[1][10]==p.original[1][10] && rows[3][5]==a[5] && rows[4]==a);
  d.undo();assert(t.keys.empty());d.undo(true);assert(t.keys.size()==2);
  t.curve=Smooth; assert(evaluate(p,t,rows) && rows[1][4][1]==5);
  t.curve=Hold;assert(evaluate(p,t,rows) && rows[2][4][1]==0);
  assert(limb(4)==0x4054 && limb(4)==limb(14) && limb(15)==limb(7) && limb(11)==0x2a00 && limb(0)==1);
  auto copy=p;bool upper,legs;
  assert(compile(copy,t,upper,legs).empty() && upper && !legs);
  t.set(4,1<<4,a);assert(!evaluate(p,t,rows));t.erase(4,all);
  unsigned seed=12345;auto rng=[&](){seed=1664525*seed+1013904223;return seed;};
  for(int n=0;n<1500;++n) {
    po::Plan src;int length=3+rng()%29;
    src.original.resize(length);src.sprites.resize(length);
    Track seq;seq.curve=rng()%3;
    for(int i=0;i<length;++i) {
      src.duration.push_back(1+rng()%37);
      if(i==length-1 || (rng()%3 && i))continue;
      int j=rng()%po::count;Pose v{};v[j][rng()%3]=1+rng()%90;seq.set(i,1<<j,v);
    }
    assert(evaluate(src,seq,rows));auto check=src;
    assert(compile(check,seq,upper,legs).empty());std::vector<Pose> out;
    assert(po::preview(check,out).empty() && std::equal(out.begin(),out.end(),rows.begin()+check.draft.first));
    assert(po::legs(check)==legs);
  }
  pg::Sample s;s.basis[0]={.001f,0,0};s.basis[2]={0,-.001f,0};s.screen={.5f,.5f,0};
  for(int side:{0,1}) for(int end:{6+side,12+side}) {
    for(int j:{end-4,end-2,end}) {
      auto& joint=s.joints[j];joint.ok=true;
      joint.axis[0]={1,0,0};joint.axis[1]={0,1,0};joint.axis[2]={0,0,1};
      joint.p={float(side?-1:1)*(j==end?140.f:j==end-2?52.f:0.f),0,j==end-2?34.f:0.f};
    }
    for(int y=-65;y<=65;++y) {
      auto result=reach(s,a,end,{side?360.f:640.f,500.f+y,0},1000,1000);
      assert(result.ok && result.error<(end<8 && y>60?6.f:5.f) && po::valid(result.pose));
      if(y==0)assert(result.pose==a);
      for(int j=0;j<po::count;++j)if(!(chain(end)&(1<<j)))assert(result.pose[j]==a[j]);
      auto rot=pg::rotate(s,result.pose);
      assert(std::fabs((rot[end].p-rot[end-2].p).length()-(s.joints[end].p-s.joints[end-2].p).length())<.001f);
    }
    assert(reach(s,a,end,{5000,5000,0},1000,1000).error>1000);
  }
  assert(!reach(s,a,2,{},1000,1000).ok && !reach(s,a,12,{NAN,0,0},1000,1000).ok);
  auto path=std::filesystem::current_path()/("strivelabs-pose-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  assert(write(path,{"Reach",{b,limb(4)}}));assert(!write(path,{"",{b,limb(4)}}));
  auto items=read(path);assert(items.size()==1 && items[0].data.values==b && items[0].data.mask==limb(4));
  std::filesystem::remove(path/"pose-1.slpose");std::filesystem::remove(path);
  std::cout<<"Passed 1500 timed tracks, 524 reach targets, mask isolation, history and saved poses.\n";
}
