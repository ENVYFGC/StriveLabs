#pragma once
#include "box_editor.h"
#include <mutex>

namespace frame_pause {
using box_editor::SideView;
struct Instance {
  const void* entity;
  int age, frame;
};

// The UI selects a script frame. Only the Training tick reads live entities
// and changes playback. Existing projectiles can coexist with a new one.
class Request {
  int side=-1, target=-1, version=-1;
  std::string owner, move;
  std::vector<uint8_t> script;
  std::map<const void*,int> old;
  bool first=false, playing=false;
public:
  enum Result { Wait, Resume, Pause };
  void clear() { *this=Request{}; }
  int player() const { return side; }
  int frame() const { return target; }
  bool matches(int p,const SideView& s) const {
    return side>=0 && p==side && s.present && s.selected==move && s.move_owner==owner &&
      version==s.move_version && target<s.sel_frames.total && script==s.sel_code;
  }
  void arm(int p,const SideView& s,int f) {
    if(p<0 || p>1 || !s.present || s.selected.empty() || (s.sel_kind!=0 && s.sel_kind!=2)
        || f<0 || f>=s.sel_frames.total) return;
    clear();
    side=p; target=f; owner=s.move_owner; move=s.selected; version=s.move_version;
    script=s.sel_code; first=true;
    playing=s.sel_kind==0 && (s.object>=0 || s.state==move);
    if(s.sel_kind==2) for(const auto& o:s.objects) old[o.id]=INT_MIN;
  }
  Result tick(int p,const SideView& s,const std::vector<Instance>& live,bool paused) {
    if(side!=p || side<0) return Wait;
    if(!matches(p,s)) { clear(); return Wait; }
    const bool resume=first && paused;
    if(first) {
      first=false;
      if(playing) for(const auto& x:live) old[x.entity]=x.age;
    }
    for(auto it=old.begin();it!=old.end();) {
      const auto found=std::find_if(live.begin(),live.end(),[&](const auto& x){return x.entity==it->first;});
      if(found==live.end() || found->age<it->second) it=old.erase(it);
      else { it->second=found->age; ++it; }
    }
    for(const auto& x:live) if(!old.count(x.entity) && x.frame==target) {
      clear(); return Pause;
    }
    return resume?Resume:Wait;
  }
};
inline std::mutex guard;
inline Request request;
inline void cancel() { std::lock_guard<std::mutex> lk(guard); request.clear(); }
inline void arm(int p,const SideView& s,int f) {
  std::lock_guard<std::mutex> lk(guard);
  request.arm(p,s,f);
}
inline int pending(int p,const SideView& s) {
  std::lock_guard<std::mutex> lk(guard);
  return request.matches(p,s)?request.frame():-1;
}
inline std::string label(int f) {return "Pause on F"+std::to_string(f+1)+" next play";}
}
