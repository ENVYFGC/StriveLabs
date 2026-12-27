#pragma once
#include "leg_bake.h"
#include "pose_guide.h"
#include <map>
#include <limits>

// All transforms operate in the original weapon parent's coordinates.
// Preview never resizes a live buffer. Export can add missing samples.
namespace weapon_pose {
using namespace pose_guide;
using leg_bake::read;
using leg_bake::Q;
using bake::Bytes;
enum Mode { Automatic, Left, Right, Independent, LeftGuided, RightGuided };
inline void put(Bytes& b,size_t at,int n){std::memcpy(b.data()+at,&n,4);}
inline Q unit(Q a){
  double n=std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z+a.w*a.w);
  double k=(a.w<0?-1.:1.)/n;
  return {a.x*k,a.y*k,a.z*k,a.w*k};
}
inline Q inv(Q a){return {-a.x,-a.y,-a.z,a.w};}
inline V spin(Q a,V v){
  V q{float(a.x),float(a.y),float(a.z)};
  return v+(q.cross(v)*float(a.w)+q.cross(q.cross(v)))*2;
}
inline Q quat(V xyz){return unit({xyz.x,xyz.y,xyz.z,std::sqrt((std::max)(0.,1.-double(xyz.x)*xyz.x-double(xyz.y)*xyz.y-double(xyz.z)*xyz.z))});}
inline V xyz(Q r){auto q=unit(r);return {float(q.x),float(q.y),float(q.z)};}
struct Transform {
  V p{}; Q r{0,0,0,1};
  V point(V v) const{return p+spin(r,v);}
  Transform inverse()const{return {spin(inv(r),p*-1),inv(r)};}
  Transform operator*(Transform b)const{return {point(b.p),unit(leg_bake::mul(r,b.r))};}
};
inline bool valid(const Transform& t){
  auto r=t.r;double n=r.x*r.x+r.y*r.y+r.z*r.z+r.w*r.w;
  return t.p.finite() && t.p.length()<5000 && std::isfinite(n) && std::fabs(n-1)<.001;
}
struct Channel {
  size_t offset=0,field=0;
  bool duplicateEnd=false;
  std::vector<int> times;
  std::vector<V> values;
  int index(int frame)const{
    auto i=std::lower_bound(times.begin(),times.end(),frame);
    return i==times.end()||*i!=frame?-1:int(i-times.begin());
  }
  // Strive holds the last compressed key until the next key time.
  // Measured in Training on sparse body and weapon channels. Blending
  // here shifts unedited sprites when a missing key is materialized.
  V sample(int frame,bool)const{
    const auto it=std::upper_bound(times.begin(),times.end(),frame);
    return values[it==times.begin()?0:size_t(it-times.begin()-1)];
  }
  // A held sample uses the earlier key only. The still preview restores
  // it before advancing. Multi-frame playback checks every sibling.
  std::vector<size_t> slots(int frame)const{
    if(times.empty() || frame<0)return {};
    if(times.size()==1)return {offset};
    if(frame>times.back())return {};
    auto hi=std::upper_bound(times.begin(),times.end(),frame);
    if(hi==times.begin())return {};
    return {offset+12*size_t(hi-times.begin()-1)};
  }

};
struct Layout {
  int n=0,frames=0,endFrame=0,step=0,scales=0;
  size_t map=0,first=0,data=0,end=0;
  std::map<int,int> ids;
  bool parse(const Bytes& b,int bones){
    *this={};
    if(b.size()<128 || b.size()>128*1024*1024)return false;
    size_t tail=b.size()-32;
    frames=read(b,tail);n=read(b,tail+12)/4;scales=read(b,tail+16);
    const int size=read(b,tail+8);
    const bool uniform=read(b,tail+4)==65536;
    if(frames<5 || frames>65535 || (!uniform && read(b,tail+4)!=65537) || n<1 || n>8192 || n>bones ||
       read(b,tail+12)!=4*n || (scales!=0 && scales!=2*n) ||
       read(b,tail+20)!=2 || read(b,tail+24)!=0 || size<12 || size>int(tail))return false;
    // A five-sample clip has one pose and no extra boundary key.
    endFrame=frames==5?5:frames-1-(frames-1)%5;step=uniform?0:frames>255?2:1;
    const std::string marker=uniform?"AnimCompress_LeastDestructive_0":"AnimCompress_Constant_0";
    auto it=std::search(b.begin(),b.end(),marker.begin(),marker.end());
    if(it==b.end() || it-b.begin()<size+20*n+4*scales+20 || read(b,it-b.begin()-4)!=int(marker.size()+1))return false;
    end=it-b.begin()-4;data=end-size;first=data-16*n-4*scales;
    if(read(b,first-4)!=0 || read(b,first-8)!=int(end-first))return false;
    for(int c=0;c<=8192 && size_t(16+4*n+8*c)<=first;++c){
      size_t at=first-12-4*n-8*c;
      if(read(b,at-4)==n && read(b,at+4*n)==c){
        if(map)return false;
        map=at;
      }
    }
    if(!map)return false;
    for(int i=0;i<n;i++){
      int id=read(b,map+4*i);
      if(id<0 || id>=bones || !ids.emplace(id,i).second)return false;
    }
    return true;
  }
  bool channel(const Bytes& b,int bone,int part,Channel& out)const{
    auto it=ids.find(bone);
    if(it==ids.end() || (part==2 && !scales))return false;
    int i=it->second;
    size_t a=part==2?first+16*n+8*i:first+16*i+8*part;
    int off=read(b,a),count=read(b,a+4);
    if(count<1 || count>frames || (!step && count!=1 && count!=frames) || off<0 || off%4 ||
       data+size_t(off)+size_t(count)*(12+(count>1?step:0))>end)return false;
    out={};out.offset=data+off;out.field=a;
    for(int j=0;j<count;j++){
      V v;std::memcpy(&v,b.data()+out.offset+12*j,12);
      if(!v.finite() || v.length()>10000 || (part==1 && v.dot(v)>1.0001f))return false;
      int time=0;
      if(count>1){
        size_t k=out.offset+12*count+j*step;
        time=step?b[k]+(step==2?256*b[k+1]:0):j;
        if(time>=frames || (!j && time!=0))return false;
        if(j && time<=out.times.back()){
          if(j==count-1 && time==endFrame && time==out.times.back() &&
             !std::memcmp(&v,&out.values.back(),12)){out.duplicateEnd=true;continue;}
          return false;
        }
      }
      out.times.push_back(time);out.values.push_back(v);
    }
    return count==1 || frames==5 || out.times.back()>=endFrame;
  }
  bool root(const Bytes& b,int t,Transform& out,float* uniform=nullptr)const{
    Channel p,r,s;
    if(t<0 || t>=endFrame || !channel(b,0,0,p)||!channel(b,0,1,r))return false;
    // Use both animated root scales, never the imported rest scale.
    // A non-uniform scale would need shear, outside this rigid solver.
    float size=1;
    if(scales){
      if(!channel(b,0,2,s))return false;
      V v=s.sample(t,false);size=(v.x+v.y+v.z)/3.f;
      if(!v.finite() || size<.01f || size>20.f || (v-V{size,size,size}).length()>.0001f*size)return false;
    }
    if(uniform)*uniform=size;
    else if(std::fabs(size-1.f)>.0001f)return false;
    out={p.sample(t,false),quat(r.sample(t,true))};return valid(out);
  }
};
// Split shared lower-body keys in a package copy only. A live object must
// keep its original allocation and cannot accept a resized key table.
inline std::string isolateLegKeys(const bake::Package& package,const std::vector<std::string>& bones,
 const std::vector<leg_bake::Edit>& edits,Bytes& a,Bytes& e,bool live,bool* shared=nullptr){
  if(shared)*shared=false;
  const auto& b=package.uexp;
  Layout l;
  if(edits.empty() || !l.parse(b,int(bones.size())) || package.exports.size()!=1 ||
     package.exportSize(0)+4!=int64_t(b.size()))return "Unsupported body animation layout.";
  std::map<int,std::set<int>> needed;
  for(auto& edit:edits){
    auto it=std::find(bones.begin(),bones.end(),edit.bone);
    int id=int(it-bones.begin());
    if(it==bones.end() || !l.ids.count(id))return "Missing leg track "+edit.bone;
    if(edit.frame<0 || edit.frame%5 || edit.frame>=l.endFrame)return "Sprite outside animation.";
    if(!needed[id].insert(edit.frame).second)return "Duplicate leg edit.";
  }
  std::map<size_t,Channel> rewrite;
  for(auto& [id,frames]:needed){
    Channel c;
    if(!l.channel(b,id,1,c))return "Unsupported leg rotation.";
    auto times=std::set<int>(c.times.begin(),c.times.end());
    for(int t:frames){
      times.insert(t);
      // Restore the original value at the next sprite before normal playback.
      if(t+5<l.frames && t+5<=l.endFrame && std::upper_bound(c.times.begin(),c.times.end(),t)==
         std::lower_bound(c.times.begin(),c.times.end(),t+5))times.insert(t+5);
    }
    if(times.size()>1 && l.endFrame<l.frames && *times.rbegin()<l.endFrame)times.insert(l.endFrame);
    if(!l.step && times.size()>1)for(int t=0;t<l.frames;t++)times.insert(t);
    if(times.size()==c.times.size())continue;
    if(live){
      if(shared)*shared=true;
      return "This leg pose shares a key. Export the animation to isolate it.";
    }
    Channel fresh;fresh.field=c.field;
    for(int t:times){fresh.times.push_back(t);fresh.values.push_back(c.sample(t,true));}
    rewrite.emplace(c.field,std::move(fresh));
  }
  if(rewrite.empty())return {};
  Bytes dst(b.begin(),b.begin()+l.data);
  size_t consumed=l.data;
  for(int i=0;i<l.n;i++)for(int part=0;part<(l.scales?3:2);++part){
    size_t field=part==2?l.first+16*l.n+8*i:l.first+16*i+8*part;
    int off=read(b,field),n=read(b,field+4);
    if(n<1 || n>l.frames || (!l.step && n!=1 && n!=l.frames) || off<0 || l.data+off!=consumed)return "Unsupported body channel order.";
    size_t size=(size_t(n)*(12+(n==1?0:l.step))+3)&~size_t(3);
    if(consumed+size>l.end)return "Truncated body key data.";
    put(dst,field,int(dst.size()-l.data));
    auto found=rewrite.find(field);
    if(found==rewrite.end())dst.insert(dst.end(),b.begin()+consumed,b.begin()+consumed+size);
    else{
      auto& c=found->second;
      put(dst,field+4,int(c.times.size()));
      for(auto& v:c.values){dst.resize(dst.size()+12);std::memcpy(dst.data()+dst.size()-12,&v,12);}
      if(l.step)for(int t:c.times){dst.push_back(uint8_t(t));if(l.step==2)dst.push_back(uint8_t(t>>8));}
      while((dst.size()-l.data)%4)dst.push_back(0x55);
    }
    consumed+=size;
  }
  if(consumed!=l.end)return "Unexpected body data after the tracks.";
  auto size=int(dst.size()-l.data);
  put(dst,l.first-8,int(dst.size()-l.first));
  dst.insert(dst.end(),b.begin()+l.end,b.end());put(dst,dst.size()-24,size);
  Bytes ua,ue;std::string why;
  if(!package.build(dst,{int64_t(dst.size()-4)},ua,ue,why))return "Cannot expand the leg animation. "+why;
  bake::Package checked;Layout rebuilt;
  if(!checked.parse(ua,ue,why) || checked.uexp!=dst || !rebuilt.parse(ue,int(bones.size())) ||
      rebuilt.ids!=l.ids || rebuilt.frames!=l.frames || rebuilt.scales!=l.scales)return "Body layout verification failed.";
  for(auto& [id,frames]:needed){
    Channel old,now;
    if(!l.channel(b,id,1,old) || !rebuilt.channel(ue,id,1,now))return "Leg track verification failed.";
    for(int t=0;t<l.frames && t<=l.endFrame;t+=5)
      if((old.sample(t,true)-now.sample(t,true)).length()>0.f)return "A neighbouring leg pose changed.";
    for(auto t:frames)if(now.index(t)<0)return "Leg key unavailable.";
  }
  a.swap(ua);e.swap(ue);return {};
}


// For a compressed key shared by different poses, precompute a small patch
// per sprite. The game-thread preview borrows it only for that sprite.
// Check every borrowed rotation against the independently expanded export.
struct BorrowedKey {size_t offset;std::array<uint8_t,12> value;};
using BorrowedFrames=std::map<int,std::vector<BorrowedKey>>;
enum class BorrowScope { Legs, ChaosArm, SummonArm, Forearm, Machine };
// The companion's body is a different rig. Slots 0 and 1 below refer only
// to the machine's bed_warms and bed_wlegs clips, respectively.
struct MachineBone {const char* name;int slot;};
inline constexpr MachineBone machineBones[]={
  {"",-1},{"",-1},{"G_clavicle_L",0},{"G_clavicle_R",0},
  {"G_uparm_base_L",0},{"G_uparm_base_R",0},{"G_hand_L",0},{"G_hand_R",0},
  {"G_thigh_L",1},{"G_thigh_R",1},{"G_calf_L",1},{"G_calf_R",1},{"G_foot_L",1},{"G_foot_R",1},
  {"G_lowarm_L",0},{"G_lowarm_R",0}
};
inline int machineSlot(std::string_view name){
  for(auto& bone:machineBones)if(name==bone.name)return bone.slot;
  return -1;
}
inline std::string planBorrowed(const bake::Package& original,const std::vector<std::string>& bones,
 const std::vector<leg_bake::Edit>& edits,leg_bake::Stream& stream,BorrowedFrames& frames,BorrowScope scope=BorrowScope::Legs){
  const bool armKey=scope!=BorrowScope::Legs;
  const auto& b=original.uexp;
  const std::string fail=scope==BorrowScope::Machine?"Use Export machine pose to isolate this rotation.":
    armKey?"This shared rotation requires Export pose.":"This shared rotation requires Export legs.";
  if(edits.empty() || edits.size()>512 || b.empty() || b.size()>128*1024*1024)return fail;
  std::map<int,std::vector<leg_bake::Edit>> groups;
  for(auto& e:edits){
    if(scope==BorrowScope::Forearm){
      if(e.bone!="G_lowarm_L" && e.bone!="G_lowarm_R")return fail;
    }else if(scope==BorrowScope::Machine){
      if(machineSlot(e.bone)<0)return fail;
    }else if(scope==BorrowScope::SummonArm){
      if(e.bone!="G_clavicle_L" && e.bone!="G_clavicle_R")return fail;
    }else if(scope==BorrowScope::ChaosArm){
      if(e.bone!="G_uparm_L" && e.bone!="G_hand_L" && e.bone!="G_hand_R")return fail;
    }else if(!e.bone.starts_with("G_thigh_") && !e.bone.starts_with("G_calf_") && !e.bone.starts_with("G_foot_"))return fail;
    if(e.playing!=std::array<int,3>{} || e.frame<0 || e.frame%5)return fail;
    groups[e.frame].push_back(e);
  }
  if(groups.size()>128 || b.size()*groups.size()>256u*1024u*1024u)return fail;
  Bytes a=original.uasset,expanded=b;
  if(!isolateLegKeys(original,bones,edits,a,expanded,false).empty() ||
     !leg_bake::apply(expanded,bones,edits).empty())return fail;
  Layout old,full;
  if(!old.parse(b,int(bones.size())) || !full.parse(expanded,int(bones.size())) ||
     old.ids!=full.ids || old.frames!=full.frames)return fail;
  leg_bake::Stream info{old.first,old.end,{},old.map};
  BorrowedFrames result;
  for(auto& [t,group]:groups){
    Bytes frozen=b;leg_bake::Stream part;
    if(!leg_bake::apply(frozen,bones,group,&part,true).empty() ||
       part.first!=info.first || part.end!=info.end || part.map!=info.map || part.keys.size()!=group.size())return fail;
    for(auto& e:group){
      auto i=std::find(bones.begin(),bones.end(),e.bone);
      if(i==bones.end())return fail;
      int id=int(i-bones.begin());
      Channel src,dst;
      if(!old.channel(b,id,1,src) || !full.channel(expanded,id,1,dst))return fail;
      auto slots=src.slots(t);
      if(slots.size()!=1 || !part.keys.erase(slots[0]) || slots[0]<info.first || slots[0]+12>info.end ||
         dst.index(t)<0 || std::memcmp(frozen.data()+slots[0],&dst.values[dst.index(t)],12))return fail;
      BorrowedKey key{slots[0]-info.first,{}};
      std::memcpy(key.value.data(),frozen.data()+slots[0],12);
      if(!std::memcmp(key.value.data(),b.data()+slots[0],12))return fail;
      result[t/5].push_back(key);
    }
  }
  stream=std::move(info);frames=std::move(result);
  return {};
}

struct Track {
  Channel pos,rot;
  bool readFrom(const Layout& l,const Bytes& b,int id){
    return l.channel(b,id,0,pos) && l.channel(b,id,1,rot) &&
      pos.offset+pos.times.size()*12<=rot.offset;
  }
  Transform at(int t)const{return {pos.sample(t,false),quat(rot.sample(t,true))};}
  bool isolated(int t,int end)const{
    if(!exact(t))return false;
    if(t+5>=end)return true;
    for(const Channel* c:{&pos,&rot}){
      auto after=std::upper_bound(c->times.begin(),c->times.end(),t);
      if(after==c->times.end() || *after>t+5)return false;
    }
    return true;
  }
  bool exact(int t)const{return pos.times.size()>1 && rot.times.size()>1 && pos.index(t)>=0 && rot.index(t)>=0;}
};
// A compressed channel may represent multiple sprites with one key.
// Merge only identical requests for that key. Verify every sprite against
// the output stream afterwards, including the release and untouched poses.
struct ReplayKeys {
  std::map<size_t,size_t> owners;
  bool stage(const Channel& c,int t,V value,size_t first,size_t end,Bytes& scratch){
    auto slots=c.slots(t);
    if(slots.size()!=1 || !value.finite() || value.length()>5000 || end>scratch.size())return false;
    const auto off=slots.front();
    if(off<first || off>end || end-off<12)return false;
    auto [where,added]=owners.emplace(off,c.field);
    if(!added)return where->second==c.field && !std::memcmp(scratch.data()+off,&value,12);
    std::memcpy(scratch.data()+off,&value,12);
    return true;
  }
  bool changed(const Bytes& original,const Bytes& result,size_t begin,std::vector<size_t>& offsets)const{
    if(original.size()!=result.size())return false;
    std::vector<size_t> next;
    size_t end=begin;
    for(auto [off,field]:owners){
      if(off<end || off>result.size() || result.size()-off<12)return false;
      if(std::memcmp(original.data()+off,result.data()+off,12))next.push_back(off-begin);
      end=off+12;
    }
    offsets.swap(next);return !offsets.empty();
  }
};
struct Binding {
  Joint wrist[2];int hand=-1;bool guided=false;float left=0,right=0;
  V basis[3];V origin; Transform parent;float relativeScale=1;
  Joint local(Joint j)const{
    auto convert=[&](V v){return V{v.dot(basis[0]),v.dot(basis[1]),v.dot(basis[2])};};
    j.p=parent.point(convert(j.p-origin)*relativeScale);
    for(auto& a:j.axis)a=spin(parent.r,convert(a)).unit();
    return j;
  }
  bool bind(const Sample& original,Transform bodyInWeapon,V anchor,int mode,float bodyScale=1,float weaponScale=1){
    hand=-1;guided=false;
    if(!original.hasRoot || !valid(bodyInWeapon) || !anchor.finite() || mode<0 || mode==Independent || mode>RightGuided)return false;
    for(int k=0;k<3;k++)basis[k]=original.rootAxes[k];
    if(!std::isfinite(bodyScale+weaponScale) || bodyScale<.01f || weaponScale<.01f)return false;
    parent=bodyInWeapon;origin=original.rootOrigin;
    parent.p=parent.p*(1.f/weaponScale);
    relativeScale=bodyScale/weaponScale;
    wrist[0]=local(original.joints[6]);wrist[1]=local(original.joints[7]);
    if(!wrist[0].ok || !wrist[1].ok)return false;
    left=(anchor-wrist[0].p).length();right=(anchor-wrist[1].p).length();
    left*=weaponScale;right*=weaponScale;
    if(!std::isfinite(left+right))return false;
    // Infer from the unedited pose only. Never chase a hand during a drag.
    if(mode==Automatic && ((std::min)(left,right)>20 || std::fabs(left-right)<12))return false;
    guided=mode==LeftGuided || mode==RightGuided;
    if(guided && (wrist[0].p-wrist[1].p).length()<2)return false;
    hand=guided?mode-LeftGuided:mode==Automatic?(left<right?0:1):mode-1;
    return true;
  }
  bool delta(const Joints& target,Transform& change)const{
    if(hand<0 || hand>1)return false;
    auto a=wrist[hand],b=local(target[6+hand]);V q;float w=0;
    if(!gripTurn(a,b,q,w))return false;
    change.r=unit({q.x,q.y,q.z,w});
    if(guided){
      // Start with the anchored wrist's twist. Aim the old grip line at
      // the second wrist, allowing that hand to slide without scaling.
      auto guide=local(target[7-hand]);
      const V span=guide.p-b.p;
      if(!guide.ok || !span.finite() || span.length()<2)return false;
      const V from=spin(change.r,wrist[1-hand].p-a.p).unit(),to=span.unit();
      const float dot=from.dot(to);
      if(!std::isfinite(dot) || dot<-.9999f)return false;
      const V axis=from.cross(to);
      change.r=unit(leg_bake::mul(unit({axis.x,axis.y,axis.z,1.+dot}),change.r));
      if((spin(change.r,wrist[1-hand].p-a.p).unit()-to).length()>.001f)return false;
    }
    change.p=b.p-spin(change.r,a.p);
    return valid(change);
  }
};
inline bool same(Transform a,Transform b,double cosHalf=.99999999){
  auto q=a.r,r=b.r;
  return (a.p-b.p).length()<.001f && std::fabs(q.x*r.x+q.y*r.y+q.z*r.z+q.w*r.w)>cosHalf;
}
// Float96NoW reconstructs W from three floats. Near 180 degrees
// allow up to 0.05 degrees of roundoff when checking a serialized key.
inline bool serializedNear(Transform a,Transform b){return same(a,b,.999999904807058);}
inline bool parseSprite(const std::string& s,const std::string& lower,std::string& clip,int& time){
  const auto sep=s.rfind('_');
  if(lower.size()!=3 || sep==std::string::npos || sep<4 || sep>24 || s.rfind(lower,0)!=0 ||
     s.size()<=sep+1 || s.size()>sep+4 ||
     s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos ||
     s.find_first_not_of("0123456789",sep+1)!=std::string::npos)return false;
  clip=s.substr(0,sep);time=0;for(size_t j=sep+1;j<s.size();++j)time=time*10+s[j]-'0';
  time*=5;return true;
}
// Only accept a single rigid branch directly under the weapon root.
// Multi-piece weapons need separate bindings and must never move as a block.
inline bool rigid(const bake::Package& sk,int& count){
  std::vector<std::string> names;std::vector<int> parents;
  if(!leg_bake::skeleton(sk,names,&parents) || names.size()<2 || parents[1]!=0 ||
     std::count(parents.begin(),parents.end(),0)!=1)return false;
  count=int(names.size());return true;
}
struct Clip {
  bake::Package package;
  Layout weapon,body;
  Track track;
  Bytes sourceBody;
  int bones=0,branch=1;
  bool prepare(int boneCount,int id=1){
    branch=id;
    bones=boneCount;
    return weapon.parse(package.uexp,bones) && body.parse(sourceBody,8192) &&
      track.readFrom(weapon,package.uexp,branch);
  }
  bool bind(const Sample& neutral,int time,int mode,Binding& link)const{
    Transform a,b;float bodyScale=1,weaponScale=1;
    return time>=0 && !(time%5) && body.root(sourceBody,time,a,&bodyScale) && weapon.root(package.uexp,time,b,&weaponScale) &&
           link.bind(neutral,b.inverse()*a,track.at(time).p,mode,bodyScale,weaponScale);
  }
  // Store just the positions and quaternion XYZ values that can be restored
  // in place. Never borrow a shared sample while normal playback is running.
  bool preview(int time,Transform change,Bytes& stream,std::vector<size_t>& keys)const{
    if(time<0 || time>=weapon.endFrame || time%5 || !valid(change))return false;
    const auto& b=package.uexp;
    stream.assign(b.begin()+weapon.first,b.begin()+weapon.end);keys.clear();
    for(int kind=0;kind<2;++kind){
      auto offsets=(kind?track.rot:track.pos).slots(time);
      if(offsets.empty())return false;
      for(size_t off:offsets){
        V v;std::memcpy(&v,b.data()+off,12);
        V result=kind?xyz(leg_bake::mul(change.r,quat(v))):change.point(v);
        if(!result.finite() || result.length()>5000)return false;
        keys.push_back(off-weapon.first);
        std::memcpy(stream.data()+keys.back(),&result,12);
      }
    }
    return true;
  }
  // Rebuild two channels in a copy. Preserve every unrelated compressed byte.
  // Add a missing sample only for the edit and its release. Unrelated
  // gaps keep the authored timing, including the stale-key hold.
  bool cook(const std::map<int,Transform>& changes,Bytes& a,Bytes& e,std::string& why)const{
    auto fail=[&](const char* reason){why=reason;return false;};
    if(changes.empty() || weapon.n<1 || package.exports.size()!=1 ||
       package.exportSize(0)+4!=int64_t(package.uexp.size()))return fail("Unsupported weapon export layout.");
    for(auto& [t,x]:changes)if(t<0 || t%5 || t>=weapon.endFrame || !valid(x))return fail("Invalid weapon pose.");
    const auto& b=package.uexp;const auto& l=weapon;
    // Preserve the engine's position, rotation, scale order and 4-byte padding.
    Bytes dst(b.begin(),b.begin()+l.data);
    size_t consumed=l.data;
    for(int i=0;i<l.n;i++)for(int part=0;part<(l.scales?3:2);part++){
      const size_t field=part==2?l.first+16*l.n+8*i:l.first+16*i+8*part;
      int off=read(b,field),n=read(b,field+4);
      if(n<1 || n>l.frames || off<0 || l.data+off!=consumed)return fail("Unexpected channel order.");
      size_t bytes=(size_t(n)*(12+(n==1?0:l.step))+3)&~size_t(3);
      if(consumed+bytes>l.end)return fail("Truncated weapon channel.");
      put(dst,field,int(dst.size()-l.data));
      if(field!=track.pos.field && field!=track.rot.field){
        dst.insert(dst.end(),b.begin()+consumed,b.begin()+consumed+bytes);
      }else{
        const auto& ch=part?track.rot:track.pos;
        std::set<int> times(ch.times.begin(),ch.times.end());
        for(const auto& [t,delta]:changes){
          times.insert(t);
          if(t+5<l.frames && t+5<=l.endFrame && !changes.count(t+5) &&
             (ch.times.size()==1 || std::upper_bound(ch.times.begin(),ch.times.end(),t)==
                                      std::lower_bound(ch.times.begin(),ch.times.end(),t+5)))times.insert(t+5);
        }
        if(times.size()>1 && l.endFrame<l.frames && *times.rbegin()<l.endFrame)times.insert(l.endFrame);
        if(!l.step && times.size()>1)for(int t=0;t<l.frames;++t)times.insert(t);
        put(dst,field+4,int(times.size()));
        for(int t:times){
          V v=ch.sample(t,part!=0);
          if(auto it=changes.find(t);it!=changes.end()){
            auto& x=it->second;v=part?xyz(leg_bake::mul(x.r,quat(v))):x.point(v);
          }
          if(!v.finite() || v.length()>5000)return fail("Invalid weapon transform.");
          dst.resize(dst.size()+12);std::memcpy(dst.data()+dst.size()-12,&v,12);
        }
        if(l.step && times.size()>1)for(int t:times){dst.push_back(uint8_t(t));if(l.step==2)dst.push_back(uint8_t(t>>8));}
        while((dst.size()-l.data)%4)dst.push_back(0x55);
      }
      consumed+=bytes;
    }
    if(consumed!=l.end)return fail("Unknown data at end of weapon clip.");
    const int size=int(dst.size()-l.data);
    put(dst,l.first-8,int(dst.size()-l.first));
    dst.insert(dst.end(),b.begin()+l.end,b.end());
    put(dst,dst.size()-24,size);
    if(!package.build(dst,{int64_t(dst.size()-4)},a,e,why))return false;
    bake::Package checked;Layout check;Track verify;
    if(!checked.parse(a,e,why) || checked.uexp!=dst || !check.parse(e,bones) || !verify.readFrom(check,e,branch) ||
       check.frames!=l.frames || check.ids!=l.ids)return fail("Weapon output could not be reread.");
    for(int t=0;t<l.frames && t<=l.endFrame;t+=5){
      auto expected=track.at(t);
      if(auto it=changes.find(t);it!=changes.end())expected=it->second*expected;
      if(!serializedNear(verify.at(t),expected))return fail("Weapon verification failed.");
    }
    return true;
  }
};
// Reconstruct the wrist chain for an uncaptured sprite from this same
// costume and animation. No retargeting or guesses for stripped tracks.
// Accumulate the rig's real parents (including deformation bones), then
// expose the same seven controls as the live pose guide in body-root space.
struct BodyRig {
  std::vector<int> parent;
  int joint[8]{};
  bool load(const bake::Package& sk){
    std::vector<std::string> names;
    if(!leg_bake::skeleton(sk,names,&parent))return false;
    auto fold=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+='a'-'A';return s;};
    const char* control[]={"g_body_root","g_chest","g_clavicle_l","g_clavicle_r","g_uparm_l","g_uparm_r","g_hand_l","g_hand_r"};
    for(int k=0;k<8;k++){
      joint[k]=-1;
      for(int i=0;i<int(names.size());i++)if(fold(names[i])==control[k]){
        if(joint[k]!=-1)return false;
        joint[k]=i;
      }
      if(joint[k]<0)return false;
    }
    return joint[0]==0;
  }
  bool sample(const Clip& clip,int time,Sample& s)const{
    auto& l=clip.body;auto& b=clip.sourceBody;
    if(parent.empty() || time<0 || time%5 || time>=l.endFrame)return false;
    std::set<int> chain;
    for(int k=1;k<8;k++){
      if(joint[k]<=0 || joint[k]>=int(parent.size()))return false;
      int ancestor=k==1?0:k<=3?1:k-2;
      bool seen=false;
      for(int i=joint[k];i>=0;i=parent[i]){
        if(i==joint[ancestor])seen=true;
        if(i>0)chain.insert(i);
      }
      if(!seen)return false;
    }
    struct Node{Transform tr;V scale{1,1,1};};
    std::map<int,Node> states;states[0]={};
    auto by=[](V a,V b){return V{a.x*b.x,a.y*b.y,a.z*b.z};};
    for(int id:chain){
      Channel p,r,scale;
      if(!l.channel(b,id,0,p) || !l.channel(b,id,1,r) || (l.scales && !l.channel(b,id,2,scale)))return false;
      Node next;
      auto& prev=states.at(parent[id]);
      V factor=l.scales?scale.sample(time,false):V{1,1,1};
      // Negative or zero scale can mean a hidden or mirrored part.
      if(factor.x<=.0001f || factor.y<=.0001f || factor.z<=.0001f || factor.length()>20)return false;
      next.scale=by(prev.scale,factor);
      next.tr=prev.tr*Transform{by(p.sample(time,false),prev.scale),quat(r.sample(time,true))};
      if(!valid(next.tr) || !next.scale.finite())return false;
      states.emplace(id,next);
    }
    s={};s.hasRoot=true;s.rootAxes[0].x=s.rootAxes[1].y=s.rootAxes[2].z=1;
    for(int k=1;k<8;k++){
      const auto& tr=states.at(joint[k]).tr;auto& j=s.joints[k];
      j.ok=true;j.p=tr.p;
      j.axis[0]=spin(tr.r,{0,-1,0});
      j.axis[1]=spin(tr.r,{0,0,1});
      j.axis[2]=spin(tr.r,{-1,0,0});
    }
    return true;
  }
};
} // namespace weapon_pose
