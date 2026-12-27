#pragma once
#include "bake_pkg.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <set>
#include <map>
namespace leg_bake {
using bake::Bytes;
struct Edit { std::string bone; int frame; std::array<int,3> angles; std::array<int,3> playing{}; };
inline int read(const Bytes& b,size_t i) {
  if(i>b.size() || b.size()-i<4) return -1;
  int v;std::memcpy(&v,b.data()+i,4);return v;
}
// Locate the reference bone tree by its parent order and the matching pose array.
// Do not assume identical indices across characters or costumes.
inline bool skeleton(const bake::Package& sk,std::vector<std::string>& names,std::vector<int>* parents=nullptr) {
  const auto& b=sk.uexp;
  for(size_t i=0;i+16<b.size();++i) {
    int n=read(b,i);
    if(n<12 || n>8192 || read(b,i+12)!=-1 || read(b,i+4+12*n)!=n) continue;
    std::vector<std::string> temp;
    for(int j=0;j<n;++j) {
      size_t at=i+4+12*j;int idx=read(b,at),p=read(b,at+8);
      if(idx<0 || idx>=int(sk.names.size()) || p>=j || (j && p<0)) break;
      temp.push_back(read(b,at+4)==0?sk.name(idx):"");
    }
    if(temp.size()==size_t(n)) {
      if(parents){
        parents->clear();
        for(int j=0;j<n;++j)parents->push_back(read(b,i+12+12*j));
      }
      names=std::move(temp);return true;
    }
  }
  return false;
}
struct Q { double x,y,z,w; };
inline Q mul(Q a,Q b) {
  return {a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y, a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
          a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w, a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
// UE 4.25 variable-key Float96NoW. Only touch exact rotation keys and
// keep the two offset tables, timing, positions and scales byte-identical.
struct Stream { size_t first=0,end=0; std::set<size_t> keys; size_t map=0; };
inline std::string apply(Bytes& file,const std::vector<std::string>& names,const std::vector<Edit>& edits,Stream* stream=nullptr,bool paused=false,bool pairedPreview=false) {
  const std::string unsupported="Unsupported animation compression or layout.";
  if(file.size()<256 || file.size()>128*1024*1024 || edits.empty()) return unsupported;
  auto b=file;const size_t tail=b.size()-32;
  int frames=read(b,tail),size=read(b,tail+8),n=read(b,tail+12)/4;
  const int scales=read(b,tail+16);
  const bool uniform=read(b,tail+4)==65536;
  if(frames<5 || frames>65535 || (!uniform && read(b,tail+4)!=65537) ||
     size<12 || size>int(tail) || n<1 || n>8192 || read(b,tail+12)!=4*n ||
     (scales && scales!=2*n) || read(b,tail+20)!=2 || read(b,tail+24)!=0) return unsupported;
  const std::string marker=uniform?"AnimCompress_LeastDestructive_0":"AnimCompress_Constant_0";
  auto it=std::search(b.begin(),b.end(),marker.begin(),marker.end());
  if(it==b.end() || it-b.begin()<size+20*n+4*scales+20 || read(b,it-b.begin()-4)!=int(marker.size()+1)) return unsupported;
  const size_t data=it-b.begin()-4-size, tables=data-16*n-4*scales;
  // Some clips carry padded frames and a counted FName array between
  // the track map and the stream. Require a unique map and exact key times.
  const int last=frames==5?5:frames-1-(frames-1)%5;
  size_t map=0;
  for(int c=0;c<=8192 && size_t(16+4*n+8*c)<=tables;++c){
    size_t at=tables-12-4*n-8*c;
    if(read(b,at-4)==n && read(b,at+4*n)==c) {
      if(map)return unsupported;
      map=at;
    }
  }
  if(!map)return unsupported;
  if(read(b,tables-4)!=0 || read(b,tables-8)!=size+16*n+4*scales || read(b,map-4)!=n) return unsupported;
  std::set<int> ids;
  for(int i=0;i<n;++i) {
    int k=read(b,map+4*i);
    if(k<0 || k>=int(names.size()) || !ids.insert(k).second) return unsupported;
  }
  if(pairedPreview && (!paused || !stream))return unsupported;
  std::set<size_t> written;
  std::map<size_t,const Edit*> previewKeys;
  for(auto& edit:edits) {
    if(edit.frame<0 || edit.frame>=last || edit.frame%5 || edit.bone.empty()) return "Sprite outside animation.";
    auto k=std::find(names.begin(),names.end(),edit.bone);
    if(k==names.end()) return "Missing "+edit.bone;
    int i=0;while(i<n && read(b,map+4*i)!=int(k-names.begin())) ++i;
    if(i==n) return "No animation track for "+edit.bone;
    int off=read(b,tables+16*i+8),count=read(b,tables+16*i+12);
    int step=uniform?0:frames>255?2:1;
    // A static rotation has one xyz sample and no time table. Its sole
    // key is shared unless the entire clip has just one pose.
    const bool single=(paused || frames==5) && count==1;
    if((uniform && count!=1 && count!=frames) || (count<=1 && !single) || count>frames || off<0 || off%4 ||
       off+int64_t(count)*(single?12:12+step)>size) return unsupported;
    const size_t keys=data+off, times=keys+12*count;
    int index=single?0:-1,prev=single?last:-1,low=-1,high=-1;
    for(int j=0;!single && j<count;++j) {
      int t=uniform?j:b[times+j*step]+(step==2?256*b[times+j*step+1]:0);
      // Accept only an identical duplicate at the padded, non-editable end.
      const bool tailDuplicate=(frames-1)%5>0 && j>0 && j==count-1 && t==last && t==prev &&
        !std::memcmp(b.data()+keys+12*j,b.data()+keys+12*(j-1),12);
      if((t<=prev && !tailDuplicate) || t>=frames || (j==0 && t)) return unsupported;
      if(t==edit.frame) index=j;
      if(t<edit.frame)low=j;
      if(t>edit.frame && high<0)high=j;
      prev=t;
    }
    // Sparse clips hold the prior key. A frozen preview can borrow just
    // that key. Export inserts a release, and live playback must refuse
    // edits which would spill into a later sprite.
    if((prev<last && frames!=5) || (index<0 && (!paused || low<0)))
      return "No exact key for "+edit.bone+" on this sprite.";
    if(!paused && !uniform && edit.frame+5<last && (high<0 ||
       b[times+high*step]+(step==2?256*b[times+high*step+1]:0)>edit.frame+5))
      return "This leg key also drives the next sprite. Export the animation.";
    if(index<0)index=low;
    if(!paused && edit.playing!=std::array<int,3>{})return unsupported;
    if(index>=0)low=high=index;
    for(int sample=low;sample<=high;++sample){
    size_t at=keys+12*sample;
    if(!written.insert(at).second) {
      // Two neighboring samples can share a constant or sparse track.
      // During a paired still, rotate that track exactly once. Both
      // samples must request the identical change on the very same bone.
      if(pairedPreview){
        auto it=previewKeys.find(at);
        const auto* prior=it==previewKeys.end()?nullptr:it->second;
        if(prior && prior->bone==edit.bone && prior->frame!=edit.frame &&
           prior->angles==edit.angles && prior->playing==edit.playing){
          it->second=nullptr;
          continue;
        }
      }
      return "The same sprite appears twice. Select one occurrence.";
    }
    if(pairedPreview)previewKeys.emplace(at,&edit);
    float v[3];std::memcpy(v,b.data()+at,12);
    double w2=1.-double(v[0])*v[0]-double(v[1])*v[1]-double(v[2])*v[2];
    if(!std::isfinite(w2) || w2<-.0001) return unsupported;
    Q q{v[0],v[1],v[2],std::sqrt((std::max)(0.,w2))};
    // The paused script rotation is already present on the fighter.
    // Apply target * inverse(playing) to the clean animation sample so
    // evaluating the script again leaves exactly the requested orientation.
    for(int stepIndex=0;stepIndex<(paused?6:3);++stepIndex) {
      // Match the game's local yaw, pitch, roll and undo in reverse.
        constexpr int order[]={1,0,2,2,0,1};
        const int j=order[stepIndex];
      int value=stepIndex<3?edit.angles[j]:edit.playing[j];
      if(value< -90 || value>90)return "Angle outside range.";
      if(!value)continue;
      double a=(j==1?1.:-1.)*(stepIndex<3?value:-value)*.008726646259971648;
      double s=std::sin(a);
      q=mul(q,{j==2?s:0.,j==0?s:0.,j==1?s:0.,std::cos(a)});
    }
    double sign=(q.w<0?-1.:1.)/std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
    float xyz[]={float(q.x*sign),float(q.y*sign),float(q.z*sign)};
    std::memcpy(b.data()+at,xyz,12);
    }
  }
  if(stream) *stream=Stream{tables,data+size,std::move(written),map};
  file.swap(b);return {};
}
}
