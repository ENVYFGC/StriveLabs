#pragma once
#include "leg_bake.h"
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <algorithm>
#include <cstdint>
#include <memory>
#include <mutex>
#include <atomic>

namespace pose_guide {
struct V {
  float x=0,y=0,z=0;
  V operator+(V a) const {return {x+a.x,y+a.y,z+a.z};}
  V operator-(V a) const {return {x-a.x,y-a.y,z-a.z};}
  V operator*(float n) const {return {x*n,y*n,z*n};}
  float dot(V a) const {return x*a.x+y*a.y+z*a.z;}
  V cross(V a) const {return {y*a.z-z*a.y,z*a.x-x*a.z,x*a.y-y*a.x};}
  float length() const {return std::sqrt(dot(*this));}
  V unit() const {float n=length();return n>1.e-5f?*this*(1.f/n):V{};}
  bool finite() const {return std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z);}
};
inline V turn(V v,V axis,float degrees) {
  float r=degrees*.01745329252f,c=std::cos(r);
  return v*c+axis.cross(v)*std::sin(r)+axis*(axis.dot(v)*(1-c));
}
// Editable joints come first, followed by guide endpoints. All source data
// stays in the game thread. A snapshot contains only the numeric transforms.
struct Joint {
  V p,axis[3]; bool ok=false;
  // A reflected joint reverses the sense of a rotation. Keep the original
  // directions for drawing fingers and for converting between bone spaces.
  bool reflected=false;
  V spin(int k) const { return axis[k]*(reflected?-1.f:1.f); }
};
// Keep the original fourteen indices stable for existing projects and poses.
// Elbows were always sampled as points 14 and 15, between upper arm and hand.
constexpr int legEnd=14, controls=16, points=22;
constexpr bool isLeg(int j) { return j>=8 && j<legEnd; }
constexpr bool isForearm(int j) { return j==14 || j==15; }
constexpr int legMask=((1<<legEnd)-1)&~255;
constexpr int upperMask=((1<<controls)-1)&~legMask;
using Joints=std::array<Joint,points>;
using Angles=std::array<std::array<int,3>,controls>;
// Numeric copies only. The render thread never holds a game object or asset.
struct LegPair {
  leg_bake::Q first{},second{};
  int mirror=-2;
};
inline constexpr char halfTurnNote[]="These leg poses are nearly 180 degrees apart. Check the turn on replay. If it flips, reduce the angle on one sprite.";
inline V keyAxis(leg_bake::Q key,int mirror,int i){
  constexpr V axes[]={{0,-1,0},{0,0,1},{-1,0,0}};
  const V q{float(key.x),float(key.y),float(key.z)};
  const auto a=axes[i];
  const auto v=(a+(q.cross(a)*float(key.w)+q.cross(q.cross(a)))*2)*(i==mirror?-1.f:1.f);
  auto dot=[&](int k){return v.dot(axes[k])*(k==mirror?-1.f:1.f);};
  return {dot(0),dot(1),dot(2)};
}
inline bool gripTurn(const Joint& before,const Joint& after,V& q,float& w) {
  if(!before.ok || !after.ok)return false;
  auto map=[&](V v){
    V r{};
    for(int k=0;k<3;++k) r=r+after.axis[k]*before.axis[k].dot(v);
    return r;
  };
  V x=map({1,0,0}),y=map({0,1,0}),z=map({0,0,1});
  if(!x.finite() || !y.finite() || !z.finite() || std::fabs(x.cross(y).dot(z)-1)>.01f)return false;
  const float trace=x.x+y.y+z.z;
  if(trace>0) {
    w=trace+1;q={y.z-z.y,z.x-x.z,x.y-y.x};
  } else if(x.x>=y.y && x.x>=z.z) {
    w=y.z-z.y;q={1+x.x-y.y-z.z,x.y+y.x,x.z+z.x};
  } else if(y.y>=z.z) {
    w=z.x-x.z;q={x.y+y.x,1+y.y-x.x-z.z,y.z+z.y};
  } else {
    w=x.y-y.x;q={x.z+z.x,y.z+z.y,1+z.z-x.x-y.y};
  }
  const float n=std::sqrt(q.dot(q)+w*w);
  if(!std::isfinite(n) || n<.001f)return false;
  q=q*(1.f/n);w/=n;
  return true;
}
// Published by the game thread once per free-camera update. The editor
// reprojects immutable captured poses, including while a live preview is up.
struct Camera {
  V eye,forward,right,up;
  float focal=0,aspect=1;
  bool usable() const {
    return focal>0 && aspect>0 && std::isfinite(focal) && std::isfinite(aspect)
      && eye.finite() && forward.finite() && right.finite() && up.finite()
      && std::abs(forward.length()-1)<.01f && std::abs(right.length()-1)<.01f && std::abs(up.length()-1)<.01f;
  }
  V project(V p)const{
    V d=p-eye;
    float z=d.dot(forward);
    if(!(z>1))return {-4,-4,-1};
    return {.5f+focal*d.dot(right)/z,.5f-focal*aspect*d.dot(up)/z,0};
  }
};
inline std::mutex viewLock;
inline Camera currentView;
inline std::atomic<bool> requestView{false},editingPose{false};
inline void publishView(Camera v){
  std::lock_guard<std::mutex> guard(viewLock);currentView=v;
}
inline Camera readView(){
  std::lock_guard<std::mutex> guard(viewLock);return currentView;
}
struct Sample {
  bool hasRoot=false,shadowBody=false,provisional=false,earlyImpact=false;
  struct Blend {
    int weight=0;
    // An inferred mix can fall between the script's integer thousandths.
    float measured=0;
    float fraction() const {
      return measured>0.f && measured<1.f ? measured : weight*.001f;
    }
    std::string next;
    std::array<Joint,6> source{};
    std::array<LegPair,6> keys{};
    Angles other{};
  } blend;
  V rootAxes[3]{},rootOrigin{};
  Joints joints{};
  V origin, screen, basis[3];
  V feet, forward, up; // local combat plane, positive X toward opponent
  float units=0;
  Angles applied{};
  std::string sprite;
  int frame=-1;
  float scale=1;
  int boxScaleX=0,boxScaleY=0,boxAngle=0;
  Camera view{};
  V project(V q) const {
    if(view.focal>0)return view.project(q);
    V d=q-origin;
    return screen+basis[0]*d.x+basis[1]*d.y+basis[2]*d.z;
  }
};
inline Sample forDisplay(const Sample& captured,const Camera& camera,const Sample* restored){
  Sample out=captured;
  if(camera.usable())out.view=camera;
  else if(restored){
    out.view={};out.screen=restored->project(captured.origin);
    for(int i=0;i<3;i++)out.basis[i]=restored->basis[i];
  }
  return out;
}
constexpr int parent[]={16,-1,1,1,2,3,14,15,21,21,8,9,10,11,4,5,1,6,7,12,13,-1};
static_assert(std::size(parent)==points);
constexpr int ends[]={-1,16,4,5,14,15,17,18,10,11,12,13,19,20,6,7};
static_assert(std::size(ends)==controls);
inline bool childOf(int j,int parentId) {
  for(;j>=0;j=parent[j]) if(j==parentId) return true;
  return false;
}
// Recover a local animation blend from the unblended sample and the
// measured pose. Leg keys change the source before the engine blends it.
// Upper-body script rotations are instead evaluated on the finished pose.
struct BlendTurn {
  V q{};float w=1;
  BlendTurn thenLocal(BlendTurn b) const {
    return {q*b.w+b.q*w+q.cross(b.q),w*b.w-q.dot(b.q)};
  }
  V apply(V v)const{return v+q.cross(v*w+q.cross(v))*2.f;}
};
// Match the order, storage precision and non-negative W convention of
// the exported leg track. A different W can flip the shortest arc.
inline leg_bake::Q editedKey(leg_bake::Q key,const std::array<int,3>& angles){
  if(angles==std::array<int,3>{})return key;
  for(int k:{1,0,2})if(angles[k]){
    const double a=(k==1?1.:-1.)*angles[k]*.008726646259971648;
    const double s=std::sin(a);
    key=leg_bake::mul(key,{k==2?s:0.,k==0?s:0.,k==1?s:0.,std::cos(a)});
  }
  const double sign=(key.w<0?-1.:1.)/std::sqrt(key.x*key.x+key.y*key.y+key.z*key.z+key.w*key.w);
  const double x=float(key.x*sign),y=float(key.y*sign),z=float(key.z*sign);
  return {x,y,z,std::sqrt((std::max)(0.,1.-x*x-y*y-z*z))};
}
inline bool pairedTurn(const LegPair& keys,float y,const Joint& joint,const Joint& basis,
    const std::array<int,3>& first,const std::array<int,3>& second,BlendTurn& out,bool* half){
  if(keys.mirror< -1 || keys.mirror>2 || !basis.ok || basis.reflected!=joint.reflected)return false;
  const auto a=editedKey(keys.first,first),b=editedKey(keys.second,second);
  const double d=a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w;
  const double l=1.-y,r=d<0?-double(y):double(y);
  leg_bake::Q q{a.x*l+b.x*r,a.y*l+b.y*r,a.z*l+b.z*r,a.w*l+b.w*r};
  const double n=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
  if(!(n>=.5 && n<=1.001))return false;
  q={q.x/n,q.y/n,q.z/n,q.w/n};
  Joint goal=joint;
  for(int k=0;k<3;k++){
    const auto v=keyAxis(q,keys.mirror,k);
    goal.axis[k]=basis.axis[0]*v.x+basis.axis[1]*v.y+basis.axis[2]*v.z;
  }
  if(!gripTurn(joint,goal,out.q,out.w))return false;
  if(half && std::fabs(d)<.0005)*half=true;
  return true;
}
inline bool blendTurn(const Sample& s,const Joints& a,int j,const Angles& target,BlendTurn& out,bool* half=nullptr){
  if(!isLeg(j) || s.blend.weight<=0 || s.blend.weight>=1000 ||
     s.applied[j]!=Angles{}[j] || !a[j].ok)return false;
  const float y=s.blend.fraction(),x=1.f-y;
  const auto& joint=a[j];
  const auto& basis=a[parent[j]];
  const auto& src=s.blend.source[j-8];
  if(src.ok && joint.reflected==src.reflected &&
     pairedTurn(s.blend.keys[j-8],y,joint,basis,target[j],s.blend.other[j],out,half))return true;
  BlendTurn left{},right{};
  if(src.ok && basis.ok && joint.reflected==src.reflected){
    Joint aligned=joint;
    for(int k=0;k<3;k++){
      const auto v=src.axis[k];
      aligned.axis[k]=basis.axis[0]*v.x+basis.axis[1]*v.y+basis.axis[2]*v.z;
    }
    if(!gripTurn(joint,aligned,left.q,left.w))return false;
    if(left.w<0){left.w=-left.w;left.q=left.q*(-1.f);}
    // In the measured joint's coordinates the interpolated rotation
    // is identity. Its weighted vector terms therefore cancel.
    right.q=left.q*(-x/y);
    const float w2=1.f-right.q.dot(right.q);
    if(w2<0 || !std::isfinite(w2))return false;
    right.w=std::sqrt(w2);
    if(left.w*right.w+left.q.dot(right.q)<-.001f)return false;
  }
  auto edit=[&](const auto& row){
    Joint end=joint;
    for(int k:{1,0,2})if(row[k]){
      const auto axis=end.spin(k).unit();
      for(auto& v:end.axis)v=turn(v,axis,float(row[k]));
    }
    BlendTurn t;
    if(!gripTurn(joint,end,t.q,t.w))t={};
    return t;
  };
  left=left.thenLocal(edit(target[j]));
  right=right.thenLocal(edit(s.blend.other[j]));
  const float dot=left.w*right.w+left.q.dot(right.q);
  if(half && std::fabs(dot)<.0005f)*half=true;
  const float sign=dot<0?-1.f:1.f;
  out={left.q*x+right.q*(y*sign),left.w*x+right.w*(y*sign)};
  const float len=std::sqrt(out.q.dot(out.q)+out.w*out.w);
  if(!std::isfinite(len) || len<.5f)return false;
  out.q=out.q*(1.f/len);out.w/=len;
  return true;
}

// Apply local angle differences to the captured chain, instead of accumulating
// the drag on every paint. The live fighter's transforms are never written.
inline Joints rotate(const Sample& s,const Angles& target,bool* half=nullptr) {
  if(half)*half=false;
  Joints a=s.joints;
  for(int j:{1,2,3,4,5,14,15,6,7,0,8,9,10,11,12,13}) if(a[j].ok) {
    if(target[j]==s.applied[j] && (!isLeg(j) || s.blend.other[j]==Angles{}[j]))continue;
    BlendTurn blended;
    if(s.blend.weight && blendTurn(s,a,j,target,blended,half)){
      const auto pivot=a[j].p;
      for(int t=0;t<int(a.size());++t)if(a[t].ok && childOf(t,j)){
        a[t].p=pivot+blended.apply(a[t].p-pivot);
        for(auto& dir:a[t].axis)dir=blended.apply(dir);
      }
      continue;
    }
    // Undo the captured local rotation in reverse order, then pose from neutral.
    // Axis subtraction is only equivalent for edits about a single axis.
    for(int step=0;step<6;++step) {
      // Script fields are pitch, yaw, roll. Compose yaw before pitch.
      constexpr int order[]={2,0,1,1,0,2};
      const int k=order[step];
      int angle=step<3?-s.applied[j][k]:target[j][k];
      if(!angle) continue;
      const auto axis=a[j].spin(k).unit(),pivot=a[j].p;
      for(int t=0;t<int(a.size());++t) if(a[t].ok && childOf(t,j)) {
        a[t].p=pivot+turn(a[t].p-pivot,axis,float(angle));
        for(auto& dir:a[t].axis) dir=turn(dir,axis,float(angle)).unit();
      }
    }
  }
  return a;
}
inline V tip(const Joints& a,int j,float unit) {
  if(j==0) return a[0].p+(a[0].axis[0]*4.f+a[0].axis[1]*14.f)*unit;
  if(a[ends[j]].ok) return a[ends[j]].p;
  return a[j].p+a[j].axis[2]*((j==6?-1.f:1.f)*11.f*unit);
}

// The COL authoring space uses negative X toward the opponent and negative
// Y above the feet. Undo the draw transform using that sprite's own scale
// and angle. The sample's forward vector already accounts for facing.
struct StrikeMotion { V from,delta; bool ok=false; };
inline StrikeMotion strikeMotion(const Sample& s,const Angles& before,const Angles& after) {
  if(!s.feet.finite() || !s.forward.finite() || !s.up.finite() || !std::isfinite(s.units) ||
     s.units<=0 || s.units>10000 || std::abs(s.forward.length()-1.f)>.05f ||
     std::abs(s.up.length()-1.f)>.05f || std::abs(s.forward.dot(s.up))>.05f ||
     s.boxScaleX<1 || s.boxScaleY<1 || s.boxScaleX>10000 || s.boxScaleY>10000 ||
     s.boxAngle>360000 || s.boxAngle< -360000 || before[1]!=after[1])return {};
  int end=-1;
  for(int j=2;j<controls;j++) if(before[j]!=after[j]) {
    int e=(isLeg(j)?12:6)+(j%2);
    if(end!=-1 && end!=e)return {};
    end=e;
  }
  if(end<0 || !s.joints[end].ok || !s.joints[end-2].ok || !s.joints[end-4].ok)return {};
  const int point=end<8 && s.joints[end+11].ok ? end+11 : end;
  auto local=[&](V p) {
    V v=p-s.feet;
    float a=float(s.boxAngle)*.00001745329252f,c=std::cos(a),t=std::sin(a);
    float x=v.dot(s.forward),y=v.dot(s.up);
    return V{-(x*c+y*t)*s.units/s.boxScaleX,(x*t-y*c)*s.units/s.boxScaleY,0};
  };
  auto src=local(rotate(s,before)[point].p),dst=local(rotate(s,after)[point].p);
  if(!src.finite() || !dst.finite() || src.length()>2000 || dst.length()>2000)return {};
  return {src,dst-src,true};
}
// Only one unambiguous normal strike. Preserve follow-up, hurt and push boxes.
template<class Boxes> inline int shiftStrike(const StrikeMotion& motion,Boxes& boxes) {
  if(!motion.ok || !motion.delta.finite() || !motion.from.finite())return -1;
  int pick=-1;
  float best=1e9f,next=1e9f;
  for(size_t i=0;i<boxes.size();i++) {
    const auto& b=boxes[i];
    if(int(b.type)!=1)continue;
    if(!(b.w>0 && b.h>0 && b.w<=2000 && b.h<=2000 && std::abs(b.x)<=1000 && std::abs(b.y)<=1000))return -1;
    float dx=std::clamp(motion.from.x,b.x,b.x+b.w)-motion.from.x;
    float dy=std::clamp(motion.from.y,b.y,b.y+b.h)-motion.from.y;
    float dist=std::hypot(dx,dy);
    if(dist<best){next=best;best=dist;pick=int(i);}
    else if(dist<next)next=dist;
  }
  if(pick<0 || best>40.f || next-best<10.f)return -1;
  auto& b=boxes[pick];
  float x=b.x+std::round(motion.delta.x),y=b.y+std::round(motion.delta.y);
  if(std::abs(x)>1000 || std::abs(y)>1000 || (x==b.x && y==b.y))return -1;
  b.x=x;b.y=y;return pick;
}
struct History {
  unsigned id=0;
  std::string move, fighter;
  int side=-1,last=-1,target=-1;
  bool waiting=false, unavailable=false,detached=false;
  std::array<std::shared_ptr<const Sample>,360> frames{};
  // Only the camera mapping is copied on exit, never the posed skeleton.
  std::shared_ptr<const Sample> restoredCamera;
  // Keep measured poses for the same capture across replays. Never substitute
  // them for the live guide or carry them into a different move.
  std::array<std::shared_ptr<const Sample>,360> reference{};
  // The next clip replay will include the new keys, even with a neutral script.
  std::shared_ptr<const Sample> clipBase;
  Angles clipWanted{};
  bool armPreview=false;
};
// Compare local orientations, so player facing, locomotion, camera movement
// and an edited parent cannot hide a child that stayed at its original angle.
// Report a stationary joint separately from one that turned off target.
// Use the latter as replay feedback only. No edit depends on this estimate.
inline unsigned unchangedControls(const Sample& base,const Sample& actual,const Angles& target,unsigned* different=nullptr) {
  if(different)*different=0;
  if(base.shadowBody!=actual.shadowBody || target==base.applied)return 0;
  const auto goal=rotate(base,target);
  auto local=[](const Sample& s,const Joints& joints,int j,Joint& out){
    const int p=parent[j];
    const auto& a=joints[j];
    if(!a.ok || (p>=0?!joints[p].ok:!s.hasRoot))return false;
    for(int i=0;i<3;++i){
      const auto basis=[&](int n){return p>=0?joints[p].axis[n]:s.rootAxes[n].unit();};
      const auto& v=a.axis[i];
      out.axis[i]={v.dot(basis(0)),v.dot(basis(1)),v.dot(basis(2))};
      if(!out.axis[i].finite() || std::fabs(out.axis[i].length()-1.f)>.002f)return false;
    }
    out.ok=true;
    return true;
  };
  unsigned ignored=0;
  for(int j=0;j<controls;++j) {
    if(target[j]==base.applied[j] || base.joints[j].reflected!=actual.joints[j].reflected)continue;
    Joint before,want,seen;
    if(!local(base,base.joints,j,before) || !local(base,goal,j,want) || !local(actual,actual.joints,j,seen))continue;
    V moved,asked,miss;float w;
    if(!gripTurn(before,want,asked,w) || asked.length()<=.005f || !gripTurn(before,seen,moved,w))continue;
    if(moved.length()<.001f)ignored|=1u<<j;
    // Quaternion vector norm is sin(angle/2). Tolerate about two degrees
    // of compression and other small differences between performances.
    else if(different && gripTurn(want,seen,miss,w) && miss.length()>.0175f)*different|=1u<<j;
  }
  return ignored;
}
inline unsigned unchangedScript(const History& h,unsigned* different=nullptr) {
  if(different)*different=0;
  const int f=h.last;
  if(h.detached || h.unavailable || h.waiting || f<0 || f>=int(h.frames.size()) ||
     !h.frames[f] || !h.reference[f])return 0;
  const auto& base=*h.reference[f];
  const auto& now=*h.frames[f];
  if(base.provisional || now.provisional || base.frame!=f || now.frame!=f ||
     base.sprite.empty() || base.sprite!=now.sprite || base.applied!=Angles{} ||
     now.applied==Angles{} || base.blend.weight || now.blend.weight)return 0;
  return unchangedControls(base,now,now.applied,different) & 0xffu;
}
inline unsigned unchangedClip(const History& h,unsigned* different=nullptr) {
  if(different)*different=0;
  const int f=h.last;
  if(!h.clipBase || h.detached || h.unavailable || h.waiting || f<0 ||
     f>=int(h.frames.size()) || !h.frames[f] || h.frames[f]==h.clipBase)return 0;
  const auto& base=*h.clipBase;
  const auto& now=*h.frames[f];
  if(base.provisional || now.provisional || base.frame!=f || now.frame!=f ||
     base.sprite.empty() || base.sprite!=now.sprite || now.applied!=base.applied ||
     base.blend.weight || now.blend.weight)return 0;
  return unchangedControls(base,now,h.clipWanted,different);
}
inline std::string unchangedMessage(unsigned mask,int frame,bool turned=false) {
  constexpr const char* names[]={"Head","Chest","Left clavicle","Right clavicle","Left upper arm","Right upper arm",
    "Left hand","Right hand","Left thigh","Right thigh","Left calf","Right calf","Left foot","Right foot",
    "Left forearm","Right forearm"};
  static_assert(std::size(names)==controls);
  std::string label;
  for(int j=0;j<controls;j++)if(mask&(1u<<j)){
    if(!label.empty())label+=", ";
    label+=names[j];
  }
  if(label.empty())return {};
  return label+(turned?" differs from the guide on F":" unchanged on F")+std::to_string(frame+1)+".";
}
// The last unshared key in the stock opening ends on F14. The air
// variation uses the same samples. An edited track can have different timing.
inline bool chaosSharedHandSprite(std::string_view fighter,std::string_view move,std::string_view sprite) {
  if(fighter!="COS" || (move!="NmlAtkAir5D" && move!="NmlAtkAir2B"))return false;
  for(auto shared:{"cos254_06","cos254_07","cos254_08","cos254_09","cos254_10","cos254_11","cos254_12"})
    if(sprite==shared)return true;
  return false;
}
inline std::string replayMessage(const History& h,bool clip=false) {
  unsigned different=0;
  const unsigned same=clip?unchangedClip(h,&different):unchangedScript(h,&different);
  const auto stayed=unchangedMessage(same,h.last);
  const auto off=unchangedMessage(clip?different:(different&0xffu),h.last,true);
  std::string text=stayed.empty()?off:off.empty()?stayed:stayed+" "+off;
  if(h.fighter=="COS" && (same&((1u<<4)|(1u<<6)|(1u<<14))))
    text+=" If aiming, holster the gun and capture again.";
  if(!clip && h.fighter=="COS" && (same|different)){
    const auto& sprite=h.frames[h.last]->sprite;
    if((same|different)&((1u<<6)|(1u<<7))){
      if(chaosSharedHandSprite(h.fighter,h.move,sprite))
        text+=" Undo and try F14 with Use animation keys on the original move.";
      else text+=" Undo and try Use animation keys.";
    }else if((same&(1u<<4)) && h.move=="Decoy" && sprite=="cos402_00")
      text+=" If already holstered, undo and enable Use animation keys.";
  }
  return text;
}
inline const char* stillWarning(const std::string& fighter,const Angles& wanted){
  if(fighter=="COS" && (wanted[4]!=Angles{}[4] || wanted[6]!=Angles{}[6] || wanted[14]!=Angles{}[14]))
    return "Guide only. Aiming can override the left arm. Try capturing with the gun holstered.";
  return "Guide only. A joint stayed at its original angle. Try another frame.";
}
// The actor can add a fighter-specific variant to the scripted sprite.
// Share only a numeric body clip and sample. The exact sprite remains
// the key for boxes, live capture and equality across replays.
inline std::string_view motionName(std::string_view name) {
  if(name.ends_with("ex") && name.size()>=10 && name.size()<=12 && name[6]=='_' &&
     name.find_first_not_of("abcdefghijklmnopqrstuvwxyz")==3 &&
     name.find_first_not_of("0123456789",3)==6 &&
     name.find_first_not_of("0123456789",7)==name.size()-2)
    return name.substr(0,name.size()-2);
  const auto split=name.rfind('_');
  if(split==std::string_view::npos)return name;
  const auto type=name.substr(split);
  const bool known=(name.starts_with("nag") &&
                      (type=="_lv1" || type=="_lv2" || type=="_lv3" || type=="_lvB" || type=="_lvb")) ||
                   (name.starts_with("ram") &&
                      (type=="_LR" || type=="_R" || type=="_lr" || type=="_r")) ||
                   (name.starts_with("kao") && (type=="_BK" || type=="_bk"));
  if(!known)return name;
  const auto base=name.substr(0,split);
  const auto sep=base.find('_');
  if(sep==std::string_view::npos || sep!=6 || sep+1>=base.size() || base.size()-sep>4 ||
     base.find_first_not_of("0123456789",3)!=sep ||
     base.find_first_not_of("0123456789",sep+1)!=std::string_view::npos)return name;
  return base;
}
inline bool sameCell(const std::string& scripted,const std::string& captured) {
  return scripted==captured || scripted==motionName(captured);
}

// A draft can start on a frame that was never measured. Offer only a
// frame actually observed on this sprite, inside this exact interval.
template<class Cells>
inline int capturedIn(const History& h,const Cells& cells,int first,int stop,int prefer,int end=360){
  if(first<0 || first>=stop || stop>int(cells.size()) || end<=0)return -1;
  prefer=std::clamp(prefer,0,int(h.frames.size())-1);
  end=(std::min)(end,int(h.frames.size()));
  int choice=-1;
  for(int i=first;i<stop;i++){
    const auto& cell=cells[i];
    if(cell.first<0 || cell.first>=end || cell.dur<1 || cell.dur>=1000)continue;
    for(int t=cell.first;t<end && t-cell.first<cell.dur;t++){
      const auto& sample=h.frames[t];
      if(!sample || sample->provisional || sample->frame!=t || !sameCell(cell.sprite,sample->sprite))continue;
      if(choice<0 || std::abs(t-prefer)<std::abs(choice-prefer))choice=t;
    }
  }
  return choice;
}
// While playing, the mesh at the script callback still belongs to the
// previous tick. Pair it only with a consecutive frame from this pass.
// Keep that frame's script metadata, even on a one-tick cel.
inline bool settleRunningFrame(History& h,const Sample& mesh,bool continuous) {
  const int i=h.last;
  if(!continuous || i<0 || i>=int(h.frames.size()) || mesh.frame!=i+1 ||
     !h.frames[i] || h.frames[i]->frame!=i || !mesh.hasRoot)return false;
  auto corrected=std::make_shared<Sample>(mesh);
  corrected->frame=i; corrected->sprite=h.frames[i]->sprite;corrected->provisional=false;
  corrected->applied=h.frames[i]->applied;
  corrected->blend=h.frames[i]->blend;
  if(corrected->joints[6].ok && corrected->joints[7].ok && corrected->applied==Angles{})
    h.reference[i]=corrected;
  h.frames[i]=corrected;
  return true;
}
bool measure(int side,const std::string& fighter,Sample& sample);
void start(int side,const std::string& skip={});
void stop();
int active();
History history();
void catchAt(int frame);
void cancelWait();
}
