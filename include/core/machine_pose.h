#pragma once
#include "weapon_pose.h"

// Bedman? has two independently loaded animation streams. The same mounted
// clips, skeleton names and joint mapping drive pause, replay and export.
namespace machine_pose {
namespace wp=weapon_pose;
using bake::Bytes;
struct Source {
  std::string stem,asset,path,skeleton;
  int slot=-1;
  bake::Package anim;
  std::vector<std::string> bones;

  template<class Read,class Spell>
  std::string load(const std::string& clip,int which,Read read,Spell spell){
    slot=-1;
    if((which!=0 && which!=1) || !clip.starts_with("bed") || clip.size()<4 || clip.size()>24 ||
       clip.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos)
      return "Invalid machine animation.";
    const std::string part=which?"wlegs":"warms";
    skeleton=which?"bed_wlegs_limb_joints_Skeleton":"bed_warms_Skeleton";
    const std::string root="RED/Content/Chara/BED/Costume01/";
    const std::string relative=root+"Animation/Default/bed_"+part+"/"+clip+"_"+part+"01";
    std::string err;
    Bytes a,b;
    bake::Package rig;
    if(!read(root+"Mesh/"+skeleton,a,b) || !rig.parse(a,b,err) || !leg_bake::skeleton(rig,bones) ||
       bones.empty() || bones.front()!=(which?"G_Legs_root":"G_arms_root"))
      return "Missing machine skeleton "+skeleton+". "+err;
    if(!read(relative,a,b) || !anim.parse(a,b,err) || anim.nameIndex(skeleton,false)<0)
      return "Missing or incompatible "+part+" animation for "+clip+". "+err;
    const auto canonical=spell(anim,"/Game/"+relative.substr(12));
    path=canonical+"."+canonical.substr(canonical.find_last_of('/')+1);
    asset="RED/Content/"+canonical.substr(6);
    stem=clip;slot=which;
    return {};
  }
};

// Keep no live pointer across frames. Clip::find re-resolves the exact
// AnimSequence, track map and compressed byte array before each write.
template<class Clip> struct Preview {
  struct Part {Clip clip;wp::BorrowedFrames changes;};
  std::array<Part,2> parts;
  std::string stem;
  int active=-1;

  // A still is displayed only while paused. Replay also compares every
  // requested key with the isolated, independently expanded export.
  std::string add(const Source& src,const std::vector<leg_bake::Edit>& edits,bool paused=false){
    const std::string bad="Cannot verify this machine pose. Try Export machine pose.";
    if(active>=0 || edits.empty() || src.slot<0 || src.slot>1 || src.path.empty() ||
       (!stem.empty() && src.stem!=stem) || !parts[src.slot].changes.empty())return bad;
    for(auto& e:edits)if(wp::machineSlot(e.bone)!=src.slot || e.playing!=std::array<int,3>{})return bad;
    const auto& raw=src.anim.uexp;
    leg_bake::Stream stream;
    wp::BorrowedFrames changes;
    if(paused){
      const int time=edits.front().frame;
      for(auto& e:edits)if(e.frame!=time)return bad;
      auto draft=raw;
      if(!leg_bake::apply(draft,src.bones,edits,&stream,true).empty() ||
         stream.end>raw.size() || stream.keys.size()!=edits.size())return bad;
      for(size_t at:stream.keys){
        if(at<stream.first || at>stream.end || stream.end-at<12)return bad;
        wp::BorrowedKey key{at-stream.first,{}};
        std::memcpy(key.value.data(),draft.data()+at,12);
        changes[time/5].push_back(key);
      }
    }else if(auto why=wp::planBorrowed(src.anim,src.bones,edits,stream,changes,wp::BorrowScope::Machine);
             !why.empty())return why;
    if(changes.empty() || raw.size()<32 || stream.first>=stream.end || stream.end>raw.size())return bad;
    const int bytes=leg_bake::read(raw,raw.size()-20);
    if(bytes<4 || bytes>32768 || !stream.map || stream.map+size_t(bytes)+12>stream.first)return bad;
    const size_t size=stream.end-stream.first;
    size_t capacity=0;
    for(auto& [sample,keys]:changes){
      if(sample<0 || keys.empty())return bad;
      capacity=(std::max)(capacity,keys.size());
      for(const auto& key:keys)if(key.offset>size || size-key.offset<12 ||
         !std::memcmp(raw.data()+stream.first+key.offset,key.value.data(),12))return bad;
    }
    auto& dest=parts[src.slot];
    auto& clip=dest.clip;
    clip.path.assign(src.path.begin(),src.path.end());
    clip.trackMap.assign(raw.begin()+stream.map,raw.begin()+stream.map+bytes);
    clip.before.assign(raw.begin()+stream.first,raw.begin()+stream.end);
    clip.after=clip.before;
    clip.keys.reserve(capacity);
    dest.changes=std::move(changes);
    stem=src.stem;
    return {};
  }
  bool ready()const{
    if(stem.empty())return false;
    for(const auto& p:parts)if(!p.changes.empty() && !p.clip.find(p.clip.before))return false;
    return true;
  }
  void resetKeys(){
    for(auto& p:parts){
      auto& clip=p.clip;
      clip.write(clip.after.data(),clip.before);
      clip.keys.clear();
    }
    active=-1;
  }
  bool release(){
    if(active<0)return true;
    bool ok=true;
    for(auto& p:parts){
      auto& clip=p.clip;
      if(clip.keys.empty())continue;
      // Even when one clip disappeared, restore the other if still owned.
      auto* data=clip.find(clip.after,false);
      if(!data){ok=false;continue;}
      clip.write(data,clip.before);
      if(std::memcmp(data,clip.before.data(),clip.before.size()))ok=false;
    }
    resetKeys();
    return ok;
  }
  bool show(int sample){
    if(active==sample)return true;
    if(!release())return false;
    if(sample<0)return true;
    std::array<uint8_t*,2> ptr{};
    for(size_t i=0;i<parts.size();++i){
      auto& p=parts[i];
      auto it=p.changes.find(sample);
      if(it==p.changes.end())continue;
      auto& clip=p.clip;
      ptr[i]=clip.find(clip.before,false);
      if(!ptr[i]){resetKeys();return false;}
      for(const auto& k:it->second){
        clip.keys.push_back(k.offset);
        std::memcpy(clip.after.data()+k.offset,k.value.data(),12);
      }
    }
    if(!ptr[0] && !ptr[1])return true;
    if(ptr[0] && ptr[1]){
      const auto a=reinterpret_cast<uintptr_t>(ptr[0]),b=reinterpret_cast<uintptr_t>(ptr[1]);
      if(a<=b?b-a<parts[0].clip.before.size():a-b<parts[1].clip.before.size()){
        resetKeys();return false;
      }
    }
    // Preflight both streams before changing either. Roll back the whole
    // edit on a write mismatch. Only these rotation slots are ever touched.
    for(size_t i=0;i<parts.size();++i)if(ptr[i])parts[i].clip.write(ptr[i],parts[i].clip.after);
    for(size_t i=0;i<parts.size();++i)if(ptr[i]){
      const auto& clip=parts[i].clip;
      if(std::memcmp(ptr[i],clip.after.data(),clip.after.size())){
        for(size_t j=0;j<parts.size();++j)if(ptr[j])parts[j].clip.write(ptr[j],parts[j].clip.before);
        resetKeys();return false;
      }
    }
    active=sample;
    return true;
  }
};
} // namespace machine_pose
