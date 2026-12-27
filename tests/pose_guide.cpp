#include "pose_guide.h"
#include <cassert>
#include <iostream>
using namespace pose_guide;
int main(){
 History h;
 Sample s;
 assert(!settleRunningFrame(h,s,true));
 s.hasRoot=true;s.frame=5;s.sprite="hit";s.applied[8][1]=22;
 h.frames[5]=std::make_shared<const Sample>(s);h.last=5;
 auto old=h.frames[5];
 s.frame=6;s.sprite="return";s.applied={};s.joints[12].p={45,80,0};
 s.joints[6].ok=s.joints[7].ok=true;
 assert(!settleRunningFrame(h,s,false));
 assert(settleRunningFrame(h,s,true));
 assert(h.frames[5]->sprite=="hit" && h.frames[5]->frame==5 &&
        h.frames[5]->applied[8][1]==22 && h.frames[5]->joints[12].p.x==45 &&
        !h.reference[5] && old->joints[12].p.x==0);
 h.frames[6]=std::make_shared<const Sample>(s);h.last=6;
 s.frame=8;assert(!settleRunningFrame(h,s,true));
 s.frame=6;assert(!settleRunningFrame(h,s,true));
 s.frame=7;s.hasRoot=false;assert(!settleRunningFrame(h,s,true));
 s.hasRoot=true;assert(settleRunningFrame(h,s,true));
 assert(h.reference[6]==h.frames[6]);
 std::cout<<"Running pose capture, one-tick cels, gaps and frozen samples passed.\n";
 s={};
 for(int i=0;i<points;i++) {
   auto& a=s.joints[i];a.p={float(i),float(i*2),10.f};
   a.axis[0]={0,1,0};a.axis[1]={0,0,1};a.axis[2]={1,0,0};a.ok=true;
 }
 for(int j=0;j<controls;++j) for(int k=0;k<3;++k) for(int d=-90;d<=90;++d){
   auto q=s.applied; q[j][k]=d;
   auto a=rotate(s,q);
   for(int i=0;i<points;++i){
     assert(a[i].p.finite());
     if(!childOf(i,j) || i==j) assert((a[i].p-s.joints[i].p).length()<.0001f);
     int p=parent[i];
     if(p>=0) assert(std::fabs((a[i].p-a[p].p).length()-(s.joints[i].p-s.joints[p].p).length())<.001f);
   }
 }
 std::cout<<"7602 checks of joint pivots, branch isolation and limb lengths passed.\n";
}
