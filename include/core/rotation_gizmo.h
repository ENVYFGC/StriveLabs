#pragma once
#include "pose_guide.h"
namespace pose_guide {
// Each ring rotates one script channel. The instantaneous axis of yaw
// precedes pitch and roll. Strip those later channels before finding it.
struct Ring {
  static constexpr int count=64;
  std::array<V,count> p{};
  bool valid=false;
  V operator[](int n)const{return p[(n+count)%count];}
  V tangent(int n)const{return ((*this)[n+1]-(*this)[n-1]).unit();}
  int pick(V mouse,float& distance)const{
    if(!valid || !mouse.finite())return -1;
    int hit=-1;
    for(int i=0;i<count;i++){
      V a=p[i],d=(*this)[i+1]-a;
      float l=d.dot(d);
      if(l<.0001f)continue;
      float u=std::clamp((mouse-a).dot(d)/l,0.f,1.f);
      float e=(mouse-a-d*u).length();
      int n=(i+int(u>.5f))%count;
      if(e<distance && tangent(n).length()>.9f){hit=n;distance=e;}
    }
    return hit;
  }
};
inline Ring makeRing(const Sample& s,Angles pose,int j,int k,float w,float h,float radius){
  Ring ring;
  if(j<0 || j>=controls || k<0 || k>=3 || !s.joints[j].ok ||
     !(w>0 && h>0 && radius>0) || !std::isfinite(radius))return ring;
  if(k!=2)pose[j][2]=0;
  if(k==1)pose[j][0]=0;
  const auto bone=rotate(s,pose)[j];
  const V axis=bone.spin(k).unit(),u=bone.axis[(k+1)%3].unit(),v=axis.cross(u).unit();
  if(axis.length()<.9f || u.length()<.9f || v.length()<.9f)return ring;
  const auto map=[&](V p){auto q=s.project(p);return V{q.x*w,q.y*h,q.z};};
  const V mid=map(bone.p);
  if(!mid.finite() || mid.z<0)return ring;
  const float px=(std::max)((map(bone.p+u)-mid).length(),(map(bone.p+v)-mid).length());
  if(!(px>.0001f && std::isfinite(px)))return ring;
  const float r=radius/px;
  for(int m=0;m<Ring::count;m++){
    float t=m*(6.28318530718f/Ring::count);
    V pt=map(bone.p+(u*std::cos(t)+v*std::sin(t))*r);
    if(!pt.finite() || pt.z<0 || (pt-mid).length()>radius*4)return Ring{};
    ring.p[m]=pt;
  }
  ring.valid=true;return ring;
}
struct AxisDrag {
  int joint=-1,axis=-1,cell=-1,initial=0;
  V start,direction;
  bool begin(const Ring& ring,int node,int j,int k,int index,V mouse,int angle){
    if(!ring.valid || node<0 || node>=Ring::count || !mouse.finite() || j<0 || j>=controls ||
       k<0 || k>2 || index<0 || ring.tangent(node).length()<.9f)return false;
    *this={j,k,index,angle,mouse,ring.tangent(node)};return true;
  }
  int value(V mouse,float scale)const{
    if(axis<0 || !mouse.finite() || !(scale>0))return initial;
    float degrees=(mouse-start).dot(direction)/(1.5f*scale);
    if(!std::isfinite(degrees))return initial;
    return std::clamp(initial+int(std::lround(std::clamp(degrees,-180.f,180.f))),-90,90);
  }
};
}
