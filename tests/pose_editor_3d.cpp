#include "animation_workspace.h"
#include <cassert>
#include <iostream>
using namespace animation_workspace;
pg::Camera orbit(float yaw,float pitch,float distance=330){
  auto f=pg::turn({0,1,0},{0,0,1},yaw);
  auto r=pg::turn({-1,0,0},{0,0,1},yaw);
  f=pg::turn(f,r,pitch);
  return {f*(-distance),f,r,f.cross(r),.85f,16.f/9.f};
}
int main(){
  pg::Sample s;
  for(int i=0;i<pg::points;i++){
    auto& b=s.joints[i];
    b.ok=true;b.p={float(i*2-20),float(i-8),float(i%3)*5-5};
    b.axis[0]={0,1,0};b.axis[1]={0,0,1};b.axis[2]={1,0,0};
  }
  s.joints[4].p={0,0,0};s.joints[6].p={44,0,0};
  Pose zero{},hit{};hit[4][1]=30;
  auto p=pg::rotate(s,hit)[6].p;
  assert(std::abs(p.y-22)<.001f);
  s.view=orbit(90,0);
  assert(s.view.usable() && (s.project(p)-s.project(s.joints[6].p)).length()>.04f);
  assert(s.project(s.view.eye).z<0);
  pg::Sample restored;restored.origin={4,12,9};restored.screen={.6f,.72f,0};
  restored.basis[0]={.02f,0,0};restored.basis[2]={0,-.008f,0};
  auto back=pg::forDisplay(s,{},&restored);
  assert((back.project(p)-restored.project(p)).length()<.0001f);
  assert(back.joints[6].p.x==44 && back.view.focal==0);
  auto front=pg::forDisplay(s,s.view,&restored);
  assert((front.project(p)-s.project(p)).length()<.0001f);
  auto unchanged=s.joints;
  int gestures=0;
  for(bool mirrored:{false,true})for(int j=0;j<pg::controls;++j)for(int k=0;k<3;++k){
    auto &b=s.joints[j];b.reflected=mirrored;b.axis[2]={mirrored?-1.f:1.f,0,0};
    for(float y:{0.f,35.f,90.f,127.f,180.f,270.f})for(float tilt:{-55.f,0.f,48.f}){
      s.view=orbit(y,tilt);
      Pose initial{};initial[j]={14,-23,12};initial[1]={-9,27,8};
      auto r=pg::makeRing(s,initial,j,k,1920,1080,60);
      assert(r.valid);
      int n=0;for(;n<64;n++)if(r.tangent(n).length()>.9f)break;
      assert(n<64);
      float d=6;int selected=r.pick(r[n],d);assert(selected>=0 && d<.01f);
      pg::AxisDrag drag;
      assert(drag.begin(r,selected,j,k,1,r[n],initial[j][k]));
      auto v=drag.direction;
      assert(drag.value(r[n]+v*30,1)==initial[j][k]+20);
      assert(drag.value(r[n]-v*30,1)==initial[j][k]-20);
      assert(drag.value(r[n],1)==initial[j][k]);
      assert(drag.value(r[n]+v*900,1)==90 && drag.value(r[n]-v*900,1)==-90);
      // Channel direction must match the composed, possibly mirrored joint.
      Pose moved=initial;moved[j][k]+=1;
      auto orig=pg::rotate(s,initial)[j],next=pg::rotate(s,moved)[j];
      Pose reduced=initial;if(k!=2)reduced[j][2]=0;if(k==1)reduced[j][0]=0;
      auto axis=pg::rotate(s,reduced)[j].spin(k);
      for(int m=0;m<3;m++)assert((pg::turn(orig.axis[m],axis,1)-next.axis[m]).length()<.001f);
      ++gestures;
    }
    b.reflected=false;b.axis[2]={1,0,0};
  }
  for(int i=0;i<pg::points;i++)assert((unchanged[i].p-s.joints[i].p).length()==0);
  assert(!pg::makeRing(s,zero,-1,0,1280,720,52).valid);
  s.view=orbit(90,0);
  auto target=pixel(s,hit,6,1920,1080);
  auto fit=reach(s,zero,6,target,1920,1080);
  assert(fit.ok && fit.error<4 && pg::rotate(s,fit.pose)[6].p.y>16);
  po::Plan plan;plan.duration={3,2,4,2,5};plan.original.resize(5);plan.sprites={0,40,80,120,160};
  Draft draft;auto& track=draft.track;
  track.set(0,1<<4,zero);track.set(1,1<<4,hit);
  auto before=track;
  for(int i:{-1,0,4,5})assert(!moveKey(plan,track,1,i).empty() && track==before);
  plan.sharedStart=2;assert(!moveKey(plan,track,1,3).empty() && track==before);
  plan.sharedStart=0;assert(moveKey(plan,track,1,3).empty());draft.save(before);
  auto after=track;assert(after.keys.at(3)==before.keys.at(1) && !after.keys.count(1));
  draft.undo();assert(track==before);draft.undo(true);assert(track==after);
  bool arm,legs;auto exportPlan=plan;assert(compile(exportPlan,track,arm,legs).empty() && arm && !legs);
  std::vector<Pose> result;assert(po::preview(exportPlan,result).empty() && result.at(3)==hit);
  assert(exportPlan.duration==plan.duration && moveKey(plan,track,3,1).empty() && track==before);
  std::cout<<gestures<<" projected ring selections, local rotations, depth reach, key retiming, undo and compiled pose checks passed.\n";
}
