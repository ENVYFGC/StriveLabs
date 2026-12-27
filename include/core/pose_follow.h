#pragma once
#include "move_pose.h"
#include "pose_guide.h"
#include <cmath>

namespace box_editor::pose::follow {
using namespace pose_guide;
struct Spawn { std::string name; int index; };
struct Phase { std::string particle; int index; size_t at; bool timed=false; int offset=0,ticks=0; bool withSound=false; bool anchored=false; int raise=0; };
// A newly recognised audio-bearing overlay must never displace a strip
// which already matched the original rules, or resolve an existing tie.
inline int priority(const Phase& p){return p.anchored?4:(p.withSound?2:0)+(p.timed?1:0);}
// Allow wind only as a matched local overlay of the same numbered mesh.
// A wind layer on its own must never serve as the anchor for a limb.
// Local mesh layouts tied to a particular fighter, clip and particle phase.
// A partial set, another clip or a world-space emitter is never sufficient.
struct ClipLayers {
  std::string clip,phase,kind;
  int fill=0,outline=0,sweep=0,wind=0,w1=0,w2=0,strike=0;
  bool good=false;
  std::string bakedName;
  explicit ClipLayers(const std::string& name) {
    if(name.size()<14 || name[3]!='_' || name[7]!='_' ||
       name.substr(0,3).find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789")!=std::string::npos ||
       name.substr(4,3).find_first_not_of("0123456789")!=std::string::npos)return;
    kind=name.substr(8,name.size()-10);phase=name.substr(name.size()-2);
    if((kind!="strike" && kind!="bake") || phase=="00" ||
       phase.find_first_not_of("0123456789")!=std::string::npos)return;
    clip=name.substr(0,7);
    good=true;
  }
  void add(const std::string& id){
    if(!good)return;
    if(kind=="strike"){
      if(id==clip+"_strike" || id==clip+"_strike"+phase)++strike;
      else good=false;
      return;
    }
    if(id==clip+"_n"+phase)++fill;
    else if(id==clip+"_n"+phase+"_ol")++outline;
    else if(id==clip+"_bake" || id==clip.substr(0,3)+clip.substr(4)+"_bake01"){
      if(!bakedName.empty() && id!=bakedName)good=false;
      bakedName=id;++sweep;
    }
    else if(id==clip+"_wind")++wind;
    else if(id==clip+"_wind01")++w1;
    else if(id==clip+"_wind02")++w2;
    else good=false;
  }
  bool valid()const {
    int n=fill+outline+sweep+wind+w1+w2+strike;
    return good && ((n==1 && (strike || wind)) ||
        (n==2 && (sweep==2 || (fill==1 && outline==1))) ||
        (n==4 && sweep==2 && bakedName==clip+"_bake" && w1==1 && w2==1));
  }
};
struct LayerSet {
  std::string group;
  bool hasWind=false,hasBody=false;
  bool slash=false;
  bool add(std::string id) {
    // Some meshes reuse a clip-wide name for every linked phase.
    // Require both the fighter prefix and the exact three-digit clip.
    const bool clip=id.size()>=8 && id[3]=='_' && id[7]=='_' &&
      id.substr(4,3).find_first_not_of("0123456789")==std::string::npos &&
      id.substr(0,3).find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789")==std::string::npos;
    if(clip && id.ends_with("_slash") && id.size()==13){
      if(!group.empty() && id!=group)return false;
      group=id;slash=true;return true;
    }
    if(slash)return false;
    auto w=id.rfind("_wind");
    if(w!=std::string::npos){
      if(!w || (w+5==id.size() && !(clip && w==7)) || id.find_first_not_of("0123456789",w+5)!=std::string::npos)return false;
      id.replace(w,5,"_bake");hasWind=true;
    }else{
      auto line=id.find("redline");
      if(line!=std::string::npos)id.replace(line,7,"bake");
      else if(id.find("bake")!=std::string::npos)hasBody=true;
    }
    if(id.find("bake")==std::string::npos || (!group.empty() && id!=group))return false;
    group=std::move(id);return true;
  }
  bool valid() const{return !group.empty() && (!hasWind || hasBody);}
};

struct Transform {
  int x=0,y=0,a=0;
  bool operator==(const Transform&) const = default;
};
struct Match { int arm=-1; float left=0,right=0; V shoulder{},hand{}; };
// Preserve the source object's name in a private state so that we can
// verify an exported or restored draft against the original particle strip.
inline std::string privateSource(const std::string& name){
  if(name.size()<6 || name.size()>31 || name.compare(0,3,"SLF")!=0 ||
     name[3]<'1' || name[3]>'9' || name[4]!='_')return {};
  return name.substr(5);
}
inline bool renameEffect(const std::string& from,const std::string& to,ops::Bytes& block){
  if(block.size()<40 || ops::rd(block.data())!=0 || ops::rd(block.data()+block.size()-4)!=1 ||
     ops::cstr(block.data()+4,32)!=from || to.empty() || to.size()>31 || to==from ||
     to.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")!=std::string::npos)return false;
  std::memset(block.data()+4,0,32);std::memcpy(block.data()+4,to.data(),to.size());
  return true;
}
inline bool redirectEffect(const ops::Ctx& c,const std::string& from,const std::string& to,ops::Bytes& code){
  if(privateSource(to)!=from || from.empty())return false;
  size_t field=0;
  for(auto at:ops::lineStarts(c,code)){
    if(at+4>code.size())return false;
    const auto ptr=code.data()+at;
    const int op=ops::rd(ptr);
    auto key=ops::nameOf(c,op);
    if(key.rfind("createObject",0)!=0 || ops::sizeOf(c,op)<36 || at+36>code.size())continue;
    const auto name=ops::cstr(ptr+4,32);
    if(name==to)return false;
    if(name!=from)continue;
    if(field || key!="createObject" || ops::sizeOf(c,op)!=40 || at+40>code.size())return false;
    field=at+4;
  }
  if(!field)return false;
  std::memset(code.data()+field,0,32);std::memcpy(code.data()+field,to.data(),to.size());
  return true;
}
struct Bounds { V center,extent; std::string tag; bool sweep=false; };
void releaseStreak();
void bindStreak(const Sample& sample,const std::string& fighter,const std::vector<std::string>& names,int mode=0);
bool moveStreak(const Sample& sample,int side,const std::string& fighter,bool edited);
bool limbMesh(const std::string& fighter,const std::string& name,Bounds& bounds,bool localOnly=false);

inline std::vector<Spawn> spawns(const ops::Ctx& c,const Plan& p) {
  std::vector<Spawn> result;
  if(p.duration.size()!=p.sprites.size() || p.original.size()!=p.sprites.size()) return {};
  int i=-1;
  size_t skipped=0;bool alternate=false;
  const bool joined=!p.alternateSprites.empty();
  if(joined && (p.sharedStart<=0 || p.sharedStart>=int(p.sprites.size())))return {};
  std::set<std::string> other;
  for(auto at:ops::lineStarts(c,p.before)) {
    auto ptr=p.before.data()+at;
    int op=ops::rd(ptr);
    // inspectJoined already verified the branch labels and sprite
    // offsets. Ignore only that exact alternate route, never a repeated
    // effect also used by the other attack.
    const bool gap=joined && at>p.sprites[p.sharedStart-1] && at<p.sprites[p.sharedStart];
    if(gap && op==12)alternate=true;
    if(gap && op==2){
      if(!alternate)return {};
      if(skipped>=p.alternateSprites.size() || at+40>p.before.size() ||
         ops::cstr(ptr+4,32)!=p.alternateSprites[skipped++])return {};
      continue;
    }
    if(gap && alternate && ops::sizeOf(c,op)>=36 && ops::nameOf(c,op).rfind("createObject",0)==0){
      other.insert(ops::cstr(ptr+4,32));continue;
    }
    if(op==2) {
      if(++i>=int(p.sprites.size()) || p.sprites[i]!=at || p.duration[i]!=ops::rd(ptr+36)) return {};
    } else if(i>=0 && ops::sizeOf(c,op)==40 && ops::nameOf(c,op)=="createObject") {
      const auto name=ops::cstr(ptr+4,32);
      if(name.empty() || name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos) continue;
      ops::Bytes test; std::string why;
      if(ops::assembleRange(c,"createObject: s32'"+name+"', (PLAYER)\n",1,INT_MAX,test,why) &&
         test.size()==40 && std::equal(test.begin(),test.end(),ptr)) result.push_back({name,i});
    }
  }
  if((joined && !alternate) || skipped!=p.alternateSprites.size() || size_t(i+1)!=p.sprites.size())return {};
  if(joined){
    result.erase(std::remove_if(result.begin(),result.end(),[&](const Spawn& item){
      return other.count(item.name) || (item.index<p.sharedStart && !p.splitAttack);
    }),result.end());
  }
  return result;
}

// Accept a passive, player-relative visual object with an uninterrupted strip
// of particles. Its boundaries must coincide with the fighter's sprite changes.
inline std::vector<Phase> parsePhases(const ops::Ctx& c,const Plan& p,const Spawn& spawn,const ops::Bytes& base,bool timed,bool anchored=false) {
  std::vector<Phase> out;
  auto lines=ops::lineStarts(c,base);
  if(lines.size()<5 || lines.size()>128 || ops::rd(base.data())!=0 || base.size()<40 ||
      ops::cstr(base.data()+4,32)!=spawn.name || ops::rd(base.data()+lines.back())!=1 ||
      lines.back()+4!=base.size()) return {};
  size_t i=1;
  bool linked=false, stops=false,direct=false,protect=false,freeze=false;
  bool damage=false,leave=false;int raise=0;bool shifted=false;
  if(anchored && (!timed || spawn.index<0 || spawn.index>=int(p.sprites.size())))return {};
  for(;i+1<lines.size();++i) {
    auto ptr=base.data()+lines[i];
    int op=ops::rd(ptr);
    if(op==2) break;
    const auto name=ops::nameOf(c,op);
    if(timed && name=="linkObjPosition" && ops::sizeOf(c,op)==8 && ops::rd(ptr+4)==3)direct=linked=true;
    else if(timed && name=="stopLinkObject" && ops::sizeOf(c,op)==8 && ops::rd(ptr+4)==3)stops=true;
    else if(timed && name=="setLinkObjectDestroyOnDamage" && ops::sizeOf(c,op)==8 && ops::rd(ptr+4)==3)protect=true;
    else if(timed && name=="ignoreSuperFreezeFromAlly" && ops::sizeOf(c,op)==8 && ops::rd(ptr+4)==1)freeze=true;
    else if(name=="linkObjPosition" && ops::sizeOf(c,op)==8 && ops::rd(ptr+4)==2) linked=true;
    else if(name=="stopLinkObject" && ops::sizeOf(c,op)==8 && ops::rd(ptr+4)==2) stops=true;
    else if(stops && name=="stopLinkObject" && ops::sizeOf(c,op)==8 && ops::rd(ptr+4)==0) continue;
    else if(anchored && name=="setLinkObjectDestroyOnStateChange" && ops::sizeOf(c,op)==8 && ops::rd(ptr+4)==2)leave=true;
    else if(anchored && name=="setLinkObjectDestroyOnDamage" && ops::sizeOf(c,op)==8 && ops::rd(ptr+4)==2)damage=true;
    else if(anchored && name=="addPositionY" && ops::sizeOf(c,op)==12 && ops::rd(ptr+4)==0 && !shifted && i>=2 &&
            ops::nameOf(c,ops::rd(base.data()+lines[1]))=="upon" && ops::rd(base.data()+lines[1]+4)==0){
      for(size_t k=2;k<i;++k){
        auto prev=ops::nameOf(c,ops::rd(base.data()+lines[k]));
        if(prev=="upon" || prev=="endUpon" || prev.rfind("if",0)==0)return {};
      }
      shifted=true;raise=ops::rd(ptr+8);
      if(raise>50000 || raise< -50000)return {};
    }
    else if(name=="modifyVar") {
      ops::Bytes check; std::string why;
      if(!ops::assembleRange(c,"modifyVar: (ADD), Mem(ActReg0), Val(1)\n",1,INT_MAX,check,why) ||
         check.size()!=ops::sizeOf(c,op) || !std::equal(check.begin(),check.end(),ptr)) return {};
    }
    else if(name=="callSubroutineWithArgs" && ops::sizeOf(c,op)>=36) {
      auto sub=ops::cstr(ptr+4,32);
      if(anchored && sub=="luc_eff_finish" && spawn.name.rfind("LUC_",0)==0)continue;
      if(sub!="cmnWSB_Effect_Angle" && sub!="cmnWSB_Effect_NoStop_or_Delete") return {};
    } else if(name!="upon" && name!="endUpon" && name!="ifOperation" &&
              name!="setLinkObjectDestroyOnStateChange" && name!="setLinkObjectDestroyOnDamage" &&
              name!="ignoreSlowdown" && name!="reverseDisplay" && name!="ifNotInObject" &&
              name!="ifOperationInObject" && name!="ifNot" && name!="clearRegisteredUponCode" &&
              name!="ignoreFinishStop" && name!="endIf" && name!="linkObjectZ" && name!="zLine") return {};
  }
  // A sound cue after a particle does not move the object or change its
  // duration. Preserve its bytes and use the original link offset.
  bool withSound=false;
  for(size_t k=i+2;k+1<lines.size();k+=2){
    if(lines[k]!=lines[k-1]+36) return {};
    while(k+1<lines.size()){
      const auto sound=ops::nameOf(c,ops::rd(base.data()+lines[k]));
      if(sound!="characterSfx" && sound!="privateSE")break;
      if(lines[k+1]!=lines[k]+36)return {};
      withSound=true;lines.erase(lines.begin()+k);
    }
  }
  if(!timed){
    if(!linked || !stops || (lines.size()-1-i)%2) return {};
    for(int j=spawn.index;i+2<lines.size();i+=2,++j) {
      auto ptr=base.data()+lines[i];
      if(j<0 || j>=int(p.duration.size()) || ops::rd(ptr)!=2 || lines[i+1]!=lines[i]+40 ||
         ops::cstr(ptr+4,32)!="null" || (ops::rd(ptr+36)!=p.duration[j] &&
         !(out.empty() && i+3==lines.size() && ops::rd(ptr+36)>p.duration[j] && ops::rd(ptr+36)<=20)) ||
         lines[i+2]<lines[i]+76 || (ops::nameOf(c,ops::rd(ptr+40))!="linkParticle" &&
         ops::nameOf(c,ops::rd(ptr+40))!="linkParticleWithArg2")) return {};
      out.push_back({ops::cstr(ptr+44,32),j,lines[i+1],false,0,0,withSound});
    }
    return out;
  }
  if(anchored){
    if(!damage || !leave || (!direct && !stops))return {};
  }else if(!stops && !(direct && protect && freeze))return {};
  if(!linked || (lines.size()-1-i)%2)return {};
  const int start=spawn.index;
  if(start<0 || start>=int(p.duration.size()))return {};
  int j=start,offset=0;
  for(;i+2<lines.size();i+=2) {
    if(j>=int(p.duration.size()) || p.duration[j]<1 || p.duration[j]>=1000 || lines[i]+76>base.size() ||
       lines[i+1]!=lines[i]+40 || lines[i+2]<lines[i]+76)return {};
    auto ptr=base.data()+lines[i];
    const int ticks=ops::rd(ptr+36);
    auto cmd=ops::nameOf(c,ops::rd(ptr+40));
    if(ops::rd(ptr)!=2 || ops::cstr(ptr+4,32)!="null" || ticks<1 || ticks>20 ||
       (cmd!="linkParticle" && cmd!="linkParticleWithArg2"))return {};
    auto name=ops::cstr(ptr+44,32);
    std::string id=name;
    for(auto& ch:id)if(ch>='A' && ch<='Z')ch+='a'-'A';
    if(anchored){
      // A terminal flash can outlast its source pose. Only accept local
      // mesh candidates bearing the fighter and source clip number.
      const auto sprite=p.sprites[spawn.index];
      if(sprite+40>p.before.size())return {};
      auto token=ops::cstr(p.before.data()+sprite+4,32);
      if(token.size()<7 || token[6]!='_' || token.find_first_not_of("0123456789",3)!=6 ||
         id.rfind(token.substr(0,3)+"_"+token.substr(3,3)+"_",0)!=0)return {};
      const std::string suffix=id.substr(8);
      if(suffix!="eff" && suffix!="slash01" && suffix!="slash02" && suffix!="bake01" && suffix!="bake02" && suffix!="bake03" && suffix!="bake04")return {};
    }else if(id.find("bake")==std::string::npos || id.find("wep")!=std::string::npos ||
       id.find("weapon")!=std::string::npos || id.find("smoke")!=std::string::npos)return {};
    // Multiple visual phases can fit inside a single held fighter sprite.
    // Reject straddling phases: a transform cannot change halfway through one.
    if(offset+ticks>p.duration[j] && !(anchored && !offset && i+3==lines.size()))return {};
    out.push_back({name,j,lines[i+1],true,offset,ticks,withSound,anchored,raise});
    offset+=ticks;
    if(offset==p.duration[j]){offset=0;++j;}
  }
  return out;
}
inline std::vector<Phase> phases(const ops::Ctx& c,const Plan& p,const Spawn& spawn,const ops::Bytes& base) {
  auto old=parsePhases(c,p,spawn,base,false);
  if(!old.empty())return old;
  auto timed=parsePhases(c,p,spawn,base,true);
  if(!timed.empty())return timed;
  return parsePhases(c,p,spawn,base,true,true);
}

inline V plane(const Sample& s,V world) {
  auto v=world-s.feet;
  return {v.dot(s.forward),v.dot(s.up),0};
}
inline float distance(V p,V a,V b) {
  auto d=b-a;
  return (p-a-d*std::clamp((p-a).dot(d)/(std::max)(.0001f,d.dot(d)),0.f,1.f)).length();
}
// Compare the mesh's authored center with the unedited elbow-to-hand segments.
// Color alone cannot distinguish the two hands. Reject uncertain matches.
// A long swept arc can be closer to the planted foot than to the foot
// at its end. Only resolve it from a single edited leg. The projection
// still has to pass the mesh distance and extent checks.
inline int sweepChoice(const Bounds& b,const Pose& before,const Pose& after,int manual) {
  if(manual || !b.sweep || b.tag!="body" || std::hypot(b.extent.x,b.extent.z)<80.f)return manual;
  int limb=0;
  for(int k=0;k<count;++k)if(before[k]!=after[k]){
    if(!pose_guide::isLeg(k) || (limb && limb!=3+k%2))return 0;
    limb=3+k%2;
  }
  return limb;
}
inline Match match(const Sample& s,const Bounds& mesh,int mode=0) {
  Match r;
  if(!mesh.center.finite() || !mesh.extent.finite() || !s.feet.finite() ||
     s.forward.length()<.9f || s.up.length()<.9f || !s.forward.finite() || !s.up.finite()) return r;
  const V center{mesh.center.x,mesh.center.z,0};
  const auto neutral=rotate(s,{});
  if(mesh.tag!="leg")for(int k=0;k<2;k++) {
    const auto& hand=neutral[6+k];const auto& elbow=neutral[14+k];
    if(!hand.ok || !elbow.ok || !neutral[4+k].ok) return r;
    auto h=plane(s,hand.p),e=plane(s,elbow.p);
    if(!h.finite() || !e.finite()) return r;
    (k?r.right:r.left)=distance(center,e,h);
  }
  const bool leg=mesh.tag=="leg",body=mesh.tag=="body";
  // A user choice resolves a close call, never an incompatible mesh.
  if(mode<0 || mode>4 || (mode && (mode>=3 ? !leg && !body : leg)))return r;
  if(leg || body) {
    float lows[2];
    for(int k=0;k<2;k++) {
      for(int j:{8,10,12}) if(!neutral[j+k].ok || !neutral[j+k].p.finite()) return r;
      auto knee=plane(s,neutral[10+k].p),ankle=plane(s,neutral[12+k].p);
      lows[k]=distance(center,knee,ankle);
      if(neutral[19+k].ok)
        lows[k]=(std::min)(lows[k],distance(center,ankle,plane(s,neutral[19+k].p)));
    }
    float gap=(std::min)(r.left,r.right)-(std::min)(lows[0],lows[1]);
    if(mode)gap=mode>=3?6.f:-6.f;
    if(body && std::fabs(gap)<5) return r;
    if(leg || gap>0) {r.left=lows[0];r.right=lows[1];}
    else if(body) {
      // A body material covers both arms and legs. Use the nearest chain.
      if(gap> -5) return r;
    }
    if(leg || gap>0) r.arm=8;
  }
  int j=(r.arm==8?8:4)+(mode?(mode-1)%2:(r.left<r.right?0:1));
  r.arm=-1;
  r.shoulder=plane(s,neutral[j].p);r.hand=plane(s,neutral[j+(j>=8?4:2)].p);
  const float span=std::hypot(mesh.extent.x,mesh.extent.z);
  const float distanceToLimb=j%2?r.right:r.left;
  if(!std::isfinite(span+distanceToLimb) || span<4 || span>125 || distanceToLimb>std::clamp(span*.8f,18.f,(mesh.sweep && mode>=3)?72.f:48.f) ||
     (!mode && std::fabs(r.left-r.right)<5.f) || !r.shoulder.finite() || !r.hand.finite()) return r;
  r.arm=j;
  return r;
}
// The drawn hand and the streak use the fighter's horizontal/vertical
// battle plane. Using the view ray here moves a foreground effect behind
// the sleeve on a downward punch, and makes placement camera-dependent.
inline bool punchPlane(const Sample& s,const Sample& live,int limb,
                       V& q,float& w,V& from,V& to,float* radians=nullptr) {
  if(limb!=4 && limb!=5)return false;
  const int wrist=limb+2,finger=limb+13;
  const bool knuckle=s.joints[finger].ok && live.joints[finger].ok;
  const int end=knuckle?finger:wrist;
  if(!s.joints[end].ok || !live.joints[end].ok || !s.joints[limb].ok || !live.joints[limb].ok)return false;
  V n=s.forward.cross(s.up).unit();
  if(!n.finite() || n.length()<.99f)return false;
  auto flat=[&](V v){return v-n*n.dot(v);};
  from=s.joints[end].p;
  to=from+flat(live.joints[end].p-from);
  const V a=flat(from-s.joints[limb].p),b=flat(live.joints[end].p-live.joints[limb].p);
  if(!a.finite() || !b.finite() || a.length()<8 || b.length()<8)return false;
  float angle=std::atan2(a.cross(b).dot(n),a.dot(b));
  const float limit=2.f*std::acos(std::clamp(std::fabs(w),0.f,1.f));
  angle=std::clamp(angle,-limit,limit);
  // Rotate around the original contact point. Reapplying a separate
  // horizontal rim correction here leaves the mesh behind the glove.
  q=n*std::sin(angle*.5f);w=std::cos(angle*.5f);
  if(radians)*radians=angle;
  return to.finite() && q.finite() && std::isfinite(w);
}

inline bool project(const Sample& s,int arm,const Pose& pose,Transform& result) {
  if(arm!=4 && arm!=5 && arm!=8 && arm!=9) return false;
  const auto src=rotate(s,{}),dst=rotate(s,pose);
  // Use the same glove contact point and angle limit as the live preview.
  // Export expresses the rotation about the fighter origin and a translation.
  if(arm<8){
    if(!std::isfinite(s.units) || s.units<=0 || s.units>10000)return false;
    auto original=s,changed=s;
    original.joints=src;changed.joints=dst;
    int axis=src[arm+10].ok && dst[arm+10].ok?arm+10:arm;
    if(!src[axis].ok || !dst[axis].ok)return false;
    float trace=0;
    for(int i=0;i<3;++i)trace+=src[axis].axis[i].dot(dst[axis].axis[i]);
    if(!std::isfinite(trace))return false;
    float w=std::sqrt(std::clamp((1.f+trace)*.25f,0.f,1.f)),angle=0;
    V q,from,to;
    if(!punchPlane(original,changed,arm,q,w,from,to,&angle))return false;
    auto a=plane(s,from),b=plane(s,to);
    float cs=std::cos(angle),sn=std::sin(angle);
    V d=(b-V{cs*a.x-sn*a.y,sn*a.x+cs*a.y,0})*s.units;
    if(!d.finite() || d.length()>1200000)return false;
    result={int(std::lround(d.x)),int(std::lround(d.y)),int(std::lround(angle*57295.779513))};
    return true;
  }
  int joint=arm,tipIndex=arm+2;
  if(arm>=8) {
    // The calf starts at the knee. Follow the rotated shin even when
    // thigh and knee turn in opposite directions.
    joint=arm+2;tipIndex=arm+4;
    if(pose[arm]==pose_guide::Angles::value_type{} && pose[arm+2]==pose_guide::Angles::value_type{} && pose[arm+4]!=pose_guide::Angles::value_type{}) {
      joint=arm+4;tipIndex=arm+11;
    }
  }
  if(!src[joint].ok || !src[tipIndex].ok) return false;
  const auto pivot=plane(s,src[joint].p),to=plane(s,dst[joint].p);
  auto a=plane(s,src[tipIndex].p)-pivot,b=plane(s,dst[tipIndex].p)-to;
  if(!a.finite() || !b.finite() || a.length()<8 || b.length()<8 ||
     !std::isfinite(s.units) || s.units<=0 || s.units>10000) return false;
  // The projected wrist can pass very close to the shoulder when the
  // forearm points into the camera. Limit its apparent change to the actual
  // 3D rotation of the joint, including its parents. Use the relative
  // rotation matrix trace, so several opposing edits cancel correctly.
  float trace=0;
  for(int k=0;k<3;++k) trace+=src[joint].axis[k].dot(dst[joint].axis[k]);
  if(!std::isfinite(trace)) return false;
  const float limit=std::acos(std::clamp((trace-1.f)*.5f,-1.f,1.f));
  const float angle=std::clamp(std::atan2(a.x*b.y-a.y*b.x,a.dot(b)),-limit,limit);
  float cs=std::cos(angle),sn=std::sin(angle);
  // Fit the projected lower leg or foot as a whole.
  auto anchor=pivot+a*.5f, dest=to+b*.5f;
  V d=(dest-V{cs*anchor.x-sn*anchor.y,sn*anchor.x+cs*anchor.y,0})*s.units;
  if(!d.finite() || d.length()>1200000) return false;
  result={int(std::lround(d.x)),int(std::lround(d.y)),int(std::lround(angle*57295.779513))};
  return true;
}
inline bool emit(const ops::Ctx& c,Transform a,Transform b,ops::Bytes& bytes) {
  if(a==b) return true;
  std::string why;
  return ops::assembleRange(c,"addPositionX: 0, "+std::to_string(b.x-a.x)+
    "\naddPositionY: 0, "+std::to_string(b.y-a.y)+"\nsetAngle: "+std::to_string(b.a)+"\n",
    1,INT_MAX,bytes,why) && bytes.size()==32;
}
// Only accept our exact layout, with the editor's inserted-line flags.
// Compare all other bytes against the loaded original before replacing anything.
inline bool read(const ops::Ctx& c,const ops::Bytes& base,const ops::Bytes& live,
    const std::vector<Phase>& phases,const std::vector<char>& flags,std::vector<Transform>& prev) {
  prev.assign(phases.size(),{});
  if(live==base) return true;
  const auto lines=ops::lineStarts(c,live);
  if(flags.size()!=lines.size()) return false;
  std::vector<ops::Splice> expected;
  size_t shift=0;
  Transform last{};
  for(size_t i=0;i<phases.size();++i) {
    size_t at=phases[i].at+shift;
    if(at+36>live.size()) return false;
    const auto ptr=live.data()+at;
    if(ops::nameOf(c,ops::rd(ptr))=="addPositionX") {
      auto idx=size_t(std::lower_bound(lines.begin(),lines.end(),at)-lines.begin());
      if(idx+2>=flags.size() || !flags[idx] || !flags[idx+1] || !flags[idx+2]) return false;
      long long x=static_cast<long long>(last.x)+ops::rd(ptr+8);
      long long y=static_cast<long long>(last.y)+ops::rd(ptr+20);
      int angle=ops::rd(ptr+28);
      if(std::abs(x)>1200000 || std::abs(y)>1200000 || angle< -180000 || angle>180000) return false;
      Transform now{int(x),int(y),angle};
      ops::Bytes b;
      if(!emit(c,last,now,b) || b.empty()) return false;
      shift+=b.size();
      expected.push_back({phases[i].at,0,std::move(b)});
      last=now;
    }
    prev[i]=last;
  }
  return ops::applied(base,expected)==live;
}
inline ops::Change replace(const ops::Ctx& c,const std::vector<Phase>& phases,
    const std::vector<Transform>& prev,const std::vector<Transform>& next) {
  ops::Change result;
  size_t shift=0;
  for(size_t i=0;i<phases.size();++i) {
    ops::Bytes a,b;
    if(!emit(c,i?prev[i-1]:Transform{},prev[i],a) || !emit(c,i?next[i-1]:Transform{},next[i],b))
      return {{},{},"Unsupported effect instructions."};
    if(a!=b) result.sp.push_back({phases[i].at+shift,a.size(),std::move(b)});
    shift+=a.size();
  }
  return result;
}
}
