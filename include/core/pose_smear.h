#pragma once
#include "move_pose.h"
#include <cmath>

namespace box_editor::pose::smear {
inline constexpr char object[]="obj:kao_200_atk";
using Pair=std::array<int,2>;

// Only the two fixed sprites with this particular effect have been calibrated.
// Poses on other sprites and rotations on other axes leave the object alone.
inline bool angles(const ops::Ctx& c,const Plan& p,bool align,Pair& old,Pair& next) {
  if(!hasPunchSmear(p) || !p.error.empty() || p.original.size()!=p.sprites.size() ||
     p.duration.size()!=p.sprites.size()) return false;
  std::vector<Pose> draft;
  if(!align && !preview(p,draft).empty()) return false;
  int phase=-1;
  for(int i=0;i<int(p.sprites.size());++i) {
    auto at=p.sprites[i];
    if(at>p.before.size() || p.before.size()-at<40 || ops::rd(p.before.data()+at)!=2) return false;
    if(ops::cstr(p.before.data()+at+4,32)!="kao200_02") continue;
    if(phase>=0) return false;
    phase=i;
  }
  if(phase<0 || phase+1>=int(p.sprites.size()) ||
     ops::cstr(p.before.data()+p.sprites[phase+1]+4,32)!="kao200_03") return false;
  int count=0;
  for(auto at:ops::lineStarts(c,p.before)) {
    int op=ops::rd(p.before.data()+at);
    if(ops::sizeOf(c,op)<36 || ops::nameOf(c,op)!="createObject" ||
       ops::cstr(p.before.data()+at+4,32)!="kao_200_atk") continue;
    if(at<=p.sprites[phase] || at>=p.sprites[phase+1]) return false;
    ++count;
  }
  if(count!=1) return false;
  for(int k=0;k<2;++k) {
    const int i=phase+k;
    if(p.duration[i]!=3 || !valid(p.original[i])) return false;
    old[k]=p.original[i][4][1]; // uparm_L, local Z
    next[k]=!align && i>=p.draft.first && i<p.draft.stop ? draft[i-p.draft.first][4][1] : old[k];
  }
  return true;
}

// The effect rotates around the fighter's origin. Counter-translate it to
// rotate about the projected shoulder instead. Units measured in Training.
inline Pair offset(int degrees) {
  const double t=degrees*3.141592653589793/180.0, s=std::sin(t), v=1.0-std::cos(t);
  return {int(std::lround(52*v-358*s))*1000,int(std::lround(358*v+52*s))*1000};
}
inline bool transition(const ops::Ctx& c,int from,int to,ops::Bytes& out) {
  if(from==to) return true;
  const auto x=offset(from), y=offset(to);
  std::string err;
  return ops::assembleRange(c,"setAngle: "+std::to_string(-to*1000)+
    "\naddPositionX: 0, "+std::to_string(y[0]-x[0])+
    "\naddPositionY: 0, "+std::to_string(y[1]-x[1])+"\n",1,INT_MAX,out,err);
}

// Work from the loaded original. Only replace a byte-for-byte match for our
// previous output or the original effect (including projects predating sync).
inline ops::Change edit(const ops::Ctx& c,const ops::Bytes& base,const ops::Bytes& current,Pair old,Pair next) {
  ops::Change ch;
  auto reject=[] {ops::Change bad; bad.err="5P smear unchanged. Its script differs from the supported version."; return bad;};
  auto lines=ops::lineStarts(c,base);
  if(lines.size()<6 || ops::cstr(base.data()+4,32)!="kao_200_atk" ||
     ops::rd(base.data()+lines.back())!=1 || lines.back()+4!=base.size()) return reject();
  if(current==base) old={};
  std::vector<ops::Splice> expected;
  size_t shift=0;
  int phase=0;
  for(size_t i=0;i<lines.size();++i) {
    const auto at=lines[i];
    if(ops::rd(base.data()+at)!=2) continue;
    if(phase>=2 || i!=lines.size()-5+phase*2 || lines[i+1]!=at+40 ||
       ops::cstr(base.data()+at+4,32)!="null" || ops::rd(base.data()+at+36)!=3 ||
       lines[i+2]<at+76 || ops::nameOf(c,ops::rd(base.data()+at+40))!="linkParticle" ||
       ops::cstr(base.data()+at+44,32)!=(phase?"kao_200_n02":"kao_200_n01")) return reject();
    ops::Bytes a,b;
    if(!transition(c,phase?old[0]:0,old[phase],a) ||
       !transition(c,phase?next[0]:0,next[phase],b)) return reject();
    if(a!=b) ch.sp.push_back({at+40+shift,a.size(),std::move(b)});
    shift+=a.size();
    if(!a.empty()) expected.push_back({at+40,0,std::move(a)});
    ++phase;
  }
  if(phase!=2 || ops::applied(base,expected)!=current) return reject();
  ch.done=ch.sp.empty()?"5P smear already aligned.":next==Pair{}?"Restored 5P smear.":"Aligned 5P smear.";
  return ch;
}
}
