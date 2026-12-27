#pragma once
#include "move_pose.h"
#include "pose_guide.h"
#include "rotation_gizmo.h"
#include <map>
#include <filesystem>
#include <fstream>
namespace animation_workspace {
namespace po=box_editor::pose;
namespace pg=pose_guide;
using Pose=po::Pose;
using V=pg::V;
constexpr int all=(1<<po::count)-1;
static_assert(pg::controls==po::count);
inline int scrub(float x,float y,float width,float height,int total) {
  if(!std::isfinite(x) || !std::isfinite(y) || !(width>0 && height>0) ||
      total<1 || total>360 || x<0 || x>width || y<0 || y>height) return -1;
  return (std::min)(total-1,int((x/width)*total));
}
inline bool keepCursor(const po::Plan& before,const po::Plan& after,int frame,int total) {
  return frame>=0 && frame<total && !before.state.empty() && before.state==after.state &&
         before.fighter==after.fighter && before.duration==after.duration;
}
constexpr int limb(int j) {
  if(j<0 || j>=po::count) return 0;
  if(j<2) return 1<<j;
  return (pg::isLeg(j)?0x1500:0x4054)<<(j%2);
}
struct Key { Pose values{};int mask=0;bool operator==(const Key&)const=default; };
enum Curve { Linear, Smooth, Hold };
struct Track {
  std::map<int,Key> keys;
  int curve=Smooth;
  bool operator==(const Track&)const=default;
  void set(int at,int mask,const Pose& p) {
    if(at<0 || !mask || (mask&~all) || !po::valid(p)) return;
    auto& k=keys[at];k.mask|=mask;
    for(int j=0;j<po::count;++j) if(mask&(1<<j)) k.values[j]=p[j];
  }
  void erase(int at,int mask) {
    auto it=keys.find(at);if(it==keys.end()) return;
    it->second.mask&=~mask;
    if(!it->second.mask) keys.erase(it);
  }
};
// Interpolate only joints keyed at both ends. A lone adjustment affects one
// sprite. Each sprite starts with its own current rotations.
inline bool evaluate(const po::Plan& plan,const Track& track,std::vector<Pose>& out) {
  if(!plan.error.empty() || !po::inBounds(plan) || track.curve<Linear || track.curve>Hold) return false;
  auto n=plan.duration.size();
  std::vector<int> t(n+1);
  for(size_t i=0;i<n;++i) {
    if(plan.duration[i]<1 || plan.duration[i]>=1000) return false;
    t[i+1]=t[i]+plan.duration[i];
  }
  out=plan.original;
  std::array<int,po::count> prev{};prev.fill(-1);
  for(const auto& [at,k]:track.keys) {
    if(at<0 || at>=int(n)-1 || !k.mask || (k.mask&~all) || !po::valid(k.values)) return false;
    for(int j=0;j<po::count;++j) if(k.mask&(1<<j)) {
      int from=prev[j];prev[j]=at;
      out[at][j]=k.values[j];
      if(from<0) continue;
      for(int i=from+1;i<at;++i) {
        float u=float(t[i]-t[from])/float(t[at]-t[from]);
        if(track.curve==Smooth) u=u*u*(3.f-2.f*u);
        if(track.curve==Hold) u=0;
        for(int axis=0;axis<3;++axis) {
          int start=out[from][j][axis],end=out[at][j][axis];
          out[i][j][axis]=int(std::lround(start+u*(end-start)));
        }
      }
    }
  }
  return true;
}
// Moving a key never changes script timing, merges keys, or crosses a branch.
inline std::string moveKey(const po::Plan& plan,Track& track,int from,int to){
  if(!track.keys.count(from))return "Select a key first.";
  if(from==to)return {};
  const int end=int(plan.original.size())-1;
  if(from<0 || from>=end || to<0 || to>=end)return "The last pose restores the move.";
  if(track.keys.count(to))return "There is already a key here.";
  if(plan.sharedStart>0 && ((from<plan.sharedStart)!=(to<plan.sharedStart) ||
     (to<plan.sharedStart && (!plan.splitAttack || to+1>=plan.sharedStart))))
    return "Stay within the same part of the attack.";
  auto candidate=track;
  candidate.keys.emplace(to,track.keys.at(from));candidate.keys.erase(from);
  std::vector<Pose> rows;
  if(!evaluate(plan,candidate,rows))return "This move changed. Capture it again.";
  track=std::move(candidate);return {};
}
inline std::string compile(po::Plan& p,const Track& track,bool& upper,bool& legs) {
  upper=legs=false;
  if(track.keys.empty()) return "Drag a handle or set a key.";
  std::vector<Pose> rows;
  if(!evaluate(p,track,rows)) return "Move changed. Capture it again.";
  int lo=track.keys.begin()->first,hi=track.keys.rbegin()->first;
  if(hi-lo>=512) return "Select fewer sprites.";
  p.mode=po::Fit;p.draft={lo,hi+1,rows[lo]};p.clip={};
  for(int i=lo;i<=hi;++i) {
    p.clip.steps.push_back({rows[i],p.duration[i]});
    for(int j=0;j<po::count;++j) if(rows[i][j]!=p.original[i][j]) (pg::isLeg(j)?legs:upper)=true;
  }
  if(!upper && !legs) return "The keys match the current move.";
  auto err=po::validatePose(p);
  if(!err.empty()) return err;
  std::vector<Pose> check;
  if(!po::preview(p,check).empty() || int(check.size())!=hi-lo+1 ||
     !std::equal(check.begin(),check.end(),rows.begin()+lo)) return "Could not preserve the timing.";
  return {};
}
// The preview, strike and shared-effect options refer to different outputs.
// Derive them from the visible choice on each frame so a hidden option
// from a previous draft can never alter gameplay or start a replay.
struct Output {
  bool weapon=false,replay=false,strike=false,copy=false;
};
inline Output destination(bool machine,bool opening,bool upper,bool legs,bool posed,
                          int armAction,int legAction,bool active,bool strike,bool copy) {
  Output o;
  if(machine || opening || (!upper && !legs))return o;
  o.weapon=legs?((upper || posed) && legAction==1):armAction==2;
  o.replay=!legs && armAction==1;
  o.strike=!o.weapon && active && strike;
  o.copy=(!legs || !upper) && !o.weapon && !o.replay && !o.strike && copy;
  return o;
}
struct Draft {
  Track track;
  std::vector<Track> past,future;
  void save(const Track& before) {
    if(before==track) return;
    if(past.size()>=48) past.erase(past.begin());
    past.push_back(before);future.clear();
  }
  void undo(bool redo=false) {
    auto& src=redo?future:past; auto& dest=redo?past:future;
    if(src.empty()) return;
    dest.push_back(std::move(track));track=std::move(src.back());src.pop_back();
  }
};
// A single edited key can also drive the same sprite later in the move.
// Keep the other samples exactly where they were, even with a smooth curve.
inline bool repeatLegKey(const po::Plan& base,const Track& src,Track& result){
  if(src.keys.size()!=1)return false;
  auto [at,key]=*src.keys.begin();
  const int limb=base.armAnimation?0:base.fighter=="BED"?2:8;
  int mask=key.mask & (all & ~((1<<limb)-1));
  if(!mask)return false;
  auto indices=po::repeatedCells(base,at);
  if(indices.empty())return false;
  std::vector<Pose> wanted,actual;
  if(!evaluate(base,src,wanted))return false;
  bool moved=false;
  for(int j=limb;j<po::count;j++)if(mask&(1<<j)){
    if(wanted[at][j]!=base.original[at][j])moved=true;
    for(int i:indices)wanted[i][j]=wanted[at][j];
  }
  if(!moved)return false;
  Track next=src;
  for(int i=indices.front();i<=indices.back();++i)next.set(i,mask,wanted[i]);
  if(!evaluate(base,next,actual) || actual!=wanted)return false;
  bool upper=false,legs=false;
  auto check=base;std::vector<Pose> rows;std::vector<bool> duplicates;
  if(!compile(check,next,upper,legs).empty() || (!legs && base.fighter!="BED" && !base.armAnimation) || !po::preview(check,rows).empty() ||
     !po::checkLegSamples(check,rows,duplicates).empty())return false;
  if(check.armAnimation && !po::armKeyError(check).empty())return false;
  result=std::move(next);return true;
}

// Validate a proposed edit before touching the shared history.
inline std::string commitRange(const po::Plan& plan,Draft& draft,Track next){
  po::Plan check=plan;bool upper=false,legs=false;
  if(auto err=compile(check,next,upper,legs);!err.empty())return err;
  if(upper && plan.fighter!="BED" && (plan.keysOnly || po::changesForearm(check))){
    check.armAnimation=true;
    if(auto err=po::armKeyError(check);!err.empty())return err;
  }else if(legs || plan.fighter=="BED"){
    std::vector<po::Pose> rows;std::vector<bool> duplicates;
    if(auto err=po::preview(check,rows);!err.empty())return err;
    if(auto err=po::checkLegSamples(check,rows,duplicates);!err.empty())return err;
  }
  auto previous=std::move(draft.track);draft.track=std::move(next);draft.save(previous);return {};
}

// Recognize a simple held pose or timed ramp without converting the track.
// Independent keys, masks or gaps must never be flattened to fit Quick.
struct SimpleRange {
  int first=-1,last=-1;
  po::Mode shape=po::Hold;
  Key peak;
};
inline SimpleRange simpleRange(const po::Plan& base,const Track& track) {
  if(track.keys.empty())return {};
  const int first=track.keys.begin()->first,last=track.keys.rbegin()->first;
  if(first<0 || last+1>=int(base.original.size()) || last-first>=512 ||
     int(track.keys.size())!=last-first+1)return {};
  auto plan=base;
  std::vector<Pose> rows;
  for(auto shape:{po::Hold,po::Rise,po::Fall}) {
    const Key& peak=shape==po::Rise?track.keys.rbegin()->second:track.keys.begin()->second;
    plan.draft={first,last+1,peak.values};plan.mode=shape;
    if(!peak.mask || !po::preview(plan,rows).empty())continue;
    bool same=true;
    for(const auto& [at,key]:track.keys) {
      if(key.mask!=peak.mask){same=false;break;}
      for(int j=0;j<po::count;++j)
        if((key.mask&(1<<j)) && key.values[j]!=rows[at-first][j]){same=false;break;}
      if(!same)break;
    }
    if(same)return {first,last,shape,peak};
  }
  return {};
}
inline std::string reshapeRange(const po::Plan& base,Draft& draft,int first,int last,po::Mode shape) {
  auto range=simpleRange(base,draft.track);
  if(range.first<0)return "This draft has individual keys. Adjust them in Advanced.";
  if(first<0 || last<first || last>=int(base.original.size())-1 || shape==po::Fit)
    return "Leave the last pose for the reset.";
  if(base.sharedStart>0 && ((range.first<base.sharedStart)!=(first<base.sharedStart)))
    return "Stay within one attack branch.";
  auto plan=base;
  plan.draft={first,last+1,range.peak.values};
  plan.mode=first==last?po::Hold:shape;
  std::vector<Pose> rows;
  if(auto error=po::preview(plan,rows);!error.empty())return error;
  Track next;
  next.curve=draft.track.curve;
  for(int i=first;i<=last;++i)next.set(i,range.peak.mask,rows[i-first]);
  return commitRange(base,draft,std::move(next));
}

// Extend just the joints in the outer key. Do not overwrite keys inside the range.
inline std::string extendRange(const po::Plan& plan,Draft& draft,int to){
  const auto& src=draft.track;
  if(src.keys.empty())return "Edit a pose first.";
  const int lo=src.keys.begin()->first,hi=src.keys.rbegin()->first;
  if(to>=lo && to<=hi)return "Already inside this range.";
  if(to<0 || to+1>=int(plan.original.size()))return "Leave the last pose for the reset.";
  const int from=to<lo?lo:hi;
  if(plan.sharedStart>0 && ((from<plan.sharedStart)!=(to<plan.sharedStart) ||
     (to<plan.sharedStart && (!plan.splitAttack || to+1>=plan.sharedStart))))
    return "Stay within one attack branch.";
  Track next=src;
  const auto key=src.keys.at(from);
  const int step=to<from?-1:1;
  for(int i=from+step;i!=to+step;i+=step)next.set(i,key.mask,key.values);
  return commitRange(plan,draft,std::move(next));
}
// Minimize endpoint error in the captured camera plane. Use only rotations
// the editor already knows how to apply. Start from the original drag on every
// update to avoid accumulating rounding error as the pointer changes direction.
inline int chain(int end) {
  if(end==6 || end==7 || end==12 || end==13) return (1<<(end-4))|(1<<(end-2));
  return 0;
}
struct Fit {Pose pose{};float error=0;bool ok=false;};
inline Fit reach(const pg::Sample& s,const Pose& start,int end,V target,float width,float height,int point=-1) {
  if(point<0)point=end;
  Fit result{start};
  if(!chain(end) || (point!=end && !(end<8 && point==end+11)) || !s.joints[point].ok || !target.finite() || !(width>0 && height>0 && width<=32768 && height<=32768) ||
     !po::valid(start) || !s.joints[end].ok || !s.joints[end-2].ok || !s.joints[end-4].ok) return result;
  auto project=[&](const Pose& a) {
    auto v=s.project(pg::rotate(s,a)[point].p);
    return V{v.x*width,v.y*height,0};
  };
  target.z=0;
  auto cur=project(start);if(!cur.finite())return result;
  result.error=(target-cur).length();
  if(!std::isfinite(result.error) || result.error>100000.f)return result;
  result.ok=true;
  for(int iter=0;iter<14 && result.error>1.0f;iter++) {
    V grad[6];float xx=.18f,xy=0,yy=.18f;
    for(int k=0;k<6;++k) {
      int j=end-2-2*(k/3);
      auto b=result.pose;int sign=b[j][k%3]<90?1:-1;
      b[j][k%3]+=sign;
      grad[k]=(project(b)-cur)*float(sign);
      const float weight=(k>=3 && end<8)?.30f:1.f;
      auto v=grad[k];xx+=v.x*v.x*weight;xy+=v.x*v.y*weight;yy+=v.y*v.y*weight;
    }
    float det=xx*yy-xy*xy;if(!std::isfinite(det) || det<1.e-5f) break;
    V d=target-cur;
    V correction{(yy*d.x-xy*d.y)/det,(xx*d.y-xy*d.x)/det,0};
    if(!correction.finite()) break;
    const auto old=result.pose;
    auto attempt=[&](const Pose& p) {
      V v=project(p);float err=(target-v).length();
      if(v.finite() && err+.01f<result.error) {result.error=err;result.pose=p;cur=v;}
    };
    for(float f:{1.f,.5f,.25f}) {
      auto p=old;
      for(int k=0;k<6;++k) {
        int j=end-2-2*(k/3),axis=k%3;
        float step=f*grad[k].dot(correction)*((k>=3 && end<8)?.30f:1.f);
        int limit=j<4?35:90;
        if(!std::isfinite(step))return Fit{start};
        p[j][axis]=std::clamp(old[j][axis]+int(std::lround(std::clamp(step,-10.f,10.f))),
          (std::min)(-limit,start[j][axis]),(std::max)(limit,start[j][axis]));
      }
      attempt(p);
    }
    if(old==result.pose) {
      for(int k=0;k<6;++k) for(int delta:{-1,1}) {
        auto p=old;int j=end-2-2*(k/3);int& v=p[j][k%3];
        v+=delta;
        if(std::abs(v)<=(j<4?35:90)) attempt(p);
      }
      if(result.pose==old) break;
    }
  }
  return result;
}

// Coordinates in the camera plane, sampled by distance along the stroke.
// A held sprite is one pose regardless of how many battle frames it spans.
struct Stroke {
  std::vector<V> points;
  std::vector<float> distances;
  void add(V p,float spacing=1.f) {
    if(!p.finite() || points.size()>=4096)return;
    p.z=0;
    float d=points.empty()?0.f:(p-points.back()).length();
    if(!std::isfinite(d) || (!points.empty() && (d<spacing || d<.01f)))return;
    points.push_back(p);distances.push_back(distances.empty()?0.f:distances.back()+d);
  }
  float length()const{return distances.empty()?0:distances.back();}
  V at(float t)const {
    if(points.empty() || !std::isfinite(t))return {};
    float d=std::clamp(t,0.f,1.f)*length();
    auto it=std::lower_bound(distances.begin(),distances.end(),d);
    if(it==distances.end())return points.back();
    auto i=it-distances.begin();if(!i)return points.front();
    return points[i-1]+(points[i]-points[i-1])*((d-distances[i-1])/(distances[i]-distances[i-1]));
  }
};
inline int pathEnd(int j) {
  return j>=2 && j<po::count ? (pg::isLeg(j)?12:6)+(j%2) : -1;
}
inline int pathPoint(int end,const pg::Sample& s) {
  return end==6 || end==7 ? (s.joints[end+11].ok?end+11:end) : end;
}
inline V pixel(const pg::Sample& s,const Pose& p,int point,float w,float h) {
  auto v=s.project(pg::rotate(s,p)[point].p);return {v.x*w,v.y*h,0};
}
struct PathRow {int index,frame;const pg::Sample* sample;};
struct PathResult {
  Track keys;
  std::vector<V> targets,hits;
  float worst=0;
  int worstFrame=-1;
  std::string error;
};
inline PathResult trace(const po::Plan& plan,const Track& src,const Stroke& line,
                        const std::vector<PathRow>& steps,int end,float w,float h) {
  PathResult out;
  auto fail=[](const char* why){PathResult r;r.error=why;return r;};
  std::vector<Pose> rows;
  const int mask=chain(end);
  if(!mask || steps.size()<2 || steps.size()>25 || !(line.length()>2) ||
     !(w>=1 && h>=1 && w<=32768 && h<=32768) || !evaluate(plan,src,rows))
    return fail("Choose a longer path and at least two poses.");
  const int first=steps.front().index,last=steps.back().index;
  if(first<0 || last>=int(rows.size())-1 || last-first!=int(steps.size())-1)
    return fail("Path must end before the release pose.");
  int point=-1;
  int start=0;for(int j=0;j<first;++j)start+=plan.duration[j];
  for(int i=0;i<int(steps.size());++i) {
    const auto& r=steps[i];const auto* s=r.sample;
    if(r.index!=first+i || !s || s->frame!=r.frame || r.frame<start || r.frame>=start+plan.duration[r.index] ||
       !s->joints[end].ok || !s->joints[end-2].ok || !s->joints[end-4].ok)
      return fail("Missing a limb sample. Capture the move again.");
    start+=plan.duration[r.index];
    if(!i)point=pathPoint(end,*s);
    if(!s->joints[point].ok)return fail("Lost the starting joint. Shorten the path.");
    auto key=src.keys.find(r.index);
    if(i && key!=src.keys.end() && (key->second.mask&limb(end)))return fail("There is already a key on that limb.");
  }
  out.keys=src;
  for(const auto& r:steps) {
    const auto& s=*r.sample;
    float t=float(r.frame-steps.front().frame)/float(steps.back().frame-steps.front().frame);
    V target=line.at(t);
    auto p=rows[r.index];
    if(r.index!=first) {
      auto fit=reach(s,p,end,target,w,h,point);
      if(!fit.ok)return fail("Could not fit this path.");
      p=fit.pose;
    }
    V hit=pixel(s,p,point,w,h);
    float miss=(hit-target).length();
    if(!std::isfinite(miss))return fail("Could not project this pose.");
    if(miss>out.worst){out.worst=miss;out.worstFrame=r.frame;}
    out.targets.push_back(target);out.hits.push_back(hit);
    out.keys.set(r.index,mask,p);
  }
  // Protect interpolation on either side, including unkeyed lead-in poses.
  std::vector<Pose> check;
  if(!evaluate(plan,out.keys,check))return fail("Invalid path keys.");
  for(int i=0;i<int(rows.size());++i) if((i<first || i>last) && rows[i]!=check[i])
    out.keys.set(i,mask,rows[i]);
  if(!evaluate(plan,out.keys,check))return fail("Could not preserve the other poses.");
  for(int i=0;i<int(rows.size());++i)if((i<first || i>last) && rows[i]!=check[i])
    return fail("Existing keys would change. Shorten the path.");
  return out;
}
struct Saved {
  std::string name;
  Key data;
};
inline bool nameOK(const std::string& s) {
  return !s.empty() && s.size()<=48 && s.find_first_not_of(' ')!=std::string::npos &&
         s.find_first_of("\r\n\t") == std::string::npos && s.find('\0')==std::string::npos;
}
inline bool write(const std::filesystem::path& folder,const Saved& item) {
  const auto& k=item.data;
  if(!nameOK(item.name) || !k.mask || (k.mask&~all) || !po::valid(k.values)) return false;
  std::error_code ec;
  std::filesystem::create_directories(folder,ec);if(ec)return false;
  for(int i=1;i<=1024;++i) {
    auto p=folder/("pose-"+std::to_string(i)+".slpose"),tmp=p;tmp+=".tmp";
    if(std::filesystem::exists(p,ec) || ec || std::filesystem::exists(tmp,ec) || ec)continue;
    std::ofstream f(tmp,std::ios::binary);if(!f)return false;
    // Write the original layout whenever it can represent all selected joints.
    const bool forearms=(k.mask & (3<<14))!=0;
    f<<(forearms?"SLPOSE 2\n":"SLPOSE 1\n")<<item.name<<"\n"<<k.mask<<"\n";
    for(int i=0;i<(forearms?po::count:pg::legEnd);++i){
      const auto& a=k.values[i];f<<a[0]<<" "<<a[1]<<" "<<a[2]<<"\n";
    }
    f.close();if(!f)return false;
    std::filesystem::rename(tmp,p,ec);return !ec;
  }
  return false;
}
inline std::vector<Saved> read(const std::filesystem::path& folder) {
  std::vector<Saved> items; std::error_code ec;
  for(std::filesystem::directory_iterator it(folder,ec),end;!ec && it!=end && items.size()<1024;it.increment(ec)) {
    if(it->path().extension()!=".slpose" || !it->is_regular_file(ec) || it->file_size(ec)>1024)continue;
    std::ifstream f(it->path(),std::ios::binary);std::string version;
    Saved item;
    if(!std::getline(f,version) || (version!="SLPOSE 1" && version!="SLPOSE 2") ||
       !std::getline(f,item.name) || !nameOK(item.name))continue;
    const int n=version=="SLPOSE 1"?pg::legEnd:po::count;
    auto& k=item.data;
    if(!(f>>k.mask) || k.mask<=0 || k.mask>=(1<<n))continue;
    for(int i=0;i<n;++i){auto& a=k.values[i];f>>a[0]>>a[1]>>a[2];}
    if(f && po::valid(k.values)){f>>std::ws;if(f.eof())items.push_back(item);}
  }
  std::sort(items.begin(),items.end(),[](auto& a,auto& b){return a.name<b.name;});
  return items;
}
}
