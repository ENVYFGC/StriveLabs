#pragma once
#include "box_editor.h"
#include "pose_guide.h"
#include "pose_ex.h"
#include <array>
#include <map>
#include <set>

namespace box_editor::pose {
constexpr int rotation = 2524;
constexpr const char* bones[] = {"Head_Attach","chest","clavicle_L","clavicle_R","uparm_L","uparm_R","hand_L","hand_R","thigh_L","thigh_R","calf_L","calf_R","foot_L","foot_R","lowarm_L","lowarm_R"};
constexpr int count = sizeof(bones)/sizeof(*bones);
static_assert(count==pose_guide::controls);
// The BBScript writer only owns the existing fourteen canonical names.
// Lower arms use local animation keys. Native EX commands keep their own
// interpolation and are edited explicitly through pose::ex.
constexpr int scriptCount=pose_guide::legEnd;
using Angles = std::array<int,3>;
using Pose = std::array<Angles,count>;
inline std::string describeAngles(const Pose& value){
  std::string text;
  for(int i=0;i<count;++i){
    if(value[i]==Angles{})continue;
    if(!text.empty())text+=" ";
    text+=std::string(bones[i])+"("+std::to_string(value[i][0])+","+
          std::to_string(value[i][1])+","+std::to_string(value[i][2])+")";
  }
  return text.empty()?"neutral":text;
}
struct Span {
  int first=0, stop=1; // index of first sprite, index of release sprite (exclusive)
  Pose values{};
};
struct Step { Pose values{}; int frames=0; };
struct Clip { std::vector<Step> steps; std::string name; };
enum Mode { Hold, Rise, Fall, Fit };
struct Plan {
  BodySamples bodySamples;
  std::vector<int> duration;
  std::vector<Pose> original;
  Mode mode=Hold;
  Clip clip;
  std::string fighter,state;
  int version=-1;
  ops::Bytes before;
  std::vector<size_t> sprites;
  std::vector<Span> spans;
  int editing=-1;
  Span draft;
  int chargeJoin=-1;
  std::vector<size_t> eventReleases;
  bool opening=false,checkedTail=false;
  int sharedStart=0;
  bool splitAttack=false;
  std::vector<std::string> alternateSprites;
  unsigned strikeCapture=0,weaponCapture=0,replayCapture=0;
  bool separateSmear=false;
  bool savedMotion=false;
  bool armAnimation=false;
  bool keysOnly=false;
  bool branchScript=false; // A checked selector with a self-contained first route.
  std::vector<int> strikeSprites;
  std::string error;
};
inline bool valid(const Pose& v) {
  for (const auto& row:v) for(int a:row) if(a < -90 || a > 90) return false;
  return true;
}
// Keep the original EX tracks unchanged when composing an ordinary pose.
inline bool preservedTrack(const ops::Bytes& bytes,size_t at){
  if(at>bytes.size() || bytes.size()-at<64)return false;
  auto ptr=bytes.data()+at;
  int op=ops::rd(ptr);
  if(op!=rotation && op!=2559 && op!=2523)return false;
  auto name=ops::cstr(ptr+4,32);
  // Jealous Rage moves can animate ex3/ex4 on the same sprites.
  // Keep the original position, scale and rotation records byte for byte.
  if(name=="ex3" || name=="ex4")
    return at>=36 && ops::rd(bytes.data())==0 && ops::cstr(bytes.data()+4,32).ends_with("_Moroha") &&
           std::all_of(bytes.begin()+at+7,bytes.begin()+at+36,[](auto x){return x==0;});
  return (op!=2523 && (name=="ex1" || name=="ex0")) || (op==rotation && name=="LowArm_L");
}

// A contact event can show a sprite whose normal script line is still
// ahead. The edit belongs to the normal line. Wait for that boundary even
// when the event also spawns effects and cannot safely mirror rotations.
inline bool aheadOfBoundary(const SideView& s,int next,int target){
  if(next<=0 || target<next || size_t(target)>=s.sel_script.size() ||
     s.sprite.empty() || s.sel_code.size()<40)return false;
  const auto& b=s.sel_code;
  const auto& dest=s.sel_script[target];
  if(dest.op!=2 || dest.sprite!=s.sprite || dest.offset<0 ||
     size_t(dest.offset)>b.size()-40 || ops::rd(b.data()+dest.offset)!=2 ||
     ops::cstr(b.data()+dest.offset+4,32)!=s.sprite)return false;
  bool requested=false,previous=false;
  for(int i=0;i<next;++i){
    const auto& r=s.sel_script[i];
    if(r.op==2){
      if(r.sprite==s.sprite)return false;
      previous=true;
    }
    if(r.op!=2266 || r.offset<0 || size_t(r.offset)>b.size()-36 ||
       r.offset>=dest.offset || ops::rd(b.data()+r.offset)!=2266)continue;
    if(ops::cstr(b.data()+r.offset+4,32)==s.sprite)requested=true;
  }
  return requested && previous;
}

// A hit can display the next sprite early. In that case the ordinary
// boundary has not executed yet. Mirror its rotation changes in a simple,
// single-use hit event. A miss must still use the ordinary boundary only.
struct HitMirror {
  size_t at=0,bytes=0,target=0;
};
inline HitMirror hitMirror(const ops::Bytes& b,const std::vector<size_t>& lines){
  if(b.size()<128 || b.size()>(1u<<20) || lines.size()<9 || lines.front()!=0)return {};
  for(size_t i=0;i<lines.size();++i)
    if(lines[i]>b.size()-4 || (i && lines[i]<=lines[i-1]))return {};
  const auto op=[&](size_t i){return i<lines.size()?ops::rd(b.data()+lines[i]):-1;};
  const auto event=[&](size_t i,int id){
    return i+1<lines.size() && op(i)==id && lines[i+1]-lines[i]==8 && ops::rd(b.data()+lines[i]+4)==8;
  };
  HitMirror found;
  for(size_t i=2;i+1<lines.size() && op(i)!=2;++i){
    if(op(i)!=2266 || lines[i+1]-lines[i]!=36 || !event(i-2,21) || !event(i-1,23))continue;
    const auto name=ops::cstr(b.data()+lines[i]+4,32);
    if(name.empty())continue;
    size_t past=i+1;
    auto skipKeys=[&](size_t& at){
      const size_t first=at;
      while(at+1<lines.size() && op(at)==rotation && !preservedTrack(b,lines[at])){
        if(lines[at+1]-lines[at]!=64 || at-first>=8)return false;
        ++at;
      }
      return at<lines.size();
    };
    if(!skipKeys(past) || op(past)!=22)continue;
    const size_t at=lines[i+1],len=lines[past]-at;
    size_t matched=0;
    bool haveSource=false,hit=false,seenHit=false;
    for(size_t j=past+1;j+1<lines.size();++j){
      if(op(j)==234){
        if(seenHit && !matched)return {};
        hit=seenHit=true;
      }
      if(op(j)!=2)continue;
      if(lines[j+1]-lines[j]!=40)return {};
      if(ops::cstr(b.data()+lines[j]+4,32)==name){
        if(!haveSource || !hit || matched)return {};
        size_t end=j+1;
        if(!skipKeys(end) || !event(end,23))return {};
        matched=lines[j];
        // Only accept an existing event patch when all bytes match
        // the normal, independently validated sprite boundary.
        if(len && (len!=lines[end]-lines[j+1] ||
           !std::equal(b.begin()+at,b.begin()+at+len,b.begin()+lines[j+1])))return {};
      }
      haveSource=true;hit=false;
    }
    if(matched){
      if(found.at)return {};
      found={at,len,matched};
    }
  }
  return found;
}

// Only manage immediate rotations at sprite boundaries. Leave native
// interpolation, conditional instructions and unpaired controls to the script editor.
// The hold checks below register a request to jump to a label in the
// calling state. Their requests do not occur in the state's own rows.
// Keep each recognized call bound to its fighter, code and actual name.
enum class HoldRoute {None, Attack, Release, Invalid};
inline HoldRoute holdRoute(const SideView& s){
  HoldRoute route=HoldRoute::None;
  if(s.move_owner!="TST" && s.move_owner!="VEN")return route;
  for(const auto& r:s.sel_script){
    if(r.op==2)break;
    if(r.op!=17 && r.op!=75)continue;
    const auto& code=s.sel_code;
    if(r.offset<0 || size_t(r.offset)+(r.op==17?36:68)>code.size())return HoldRoute::Invalid;
    auto name=ops::cstr(code.data()+r.offset+4,32);
    auto identify=[&](const std::string& n){
      if(s.move_owner=="TST" && n=="GraveRiperHoldCheck")return HoldRoute::Attack;
      if(s.move_owner=="VEN" && (n=="VEN_Special_04_Check" || n=="VEN_Special_05_Check"))return HoldRoute::Release;
      return HoldRoute::None;
    };
    const auto target=identify(name);
    if(target==HoldRoute::None && identify(r.call)==HoldRoute::None)continue;
    if(route!=HoldRoute::None || name!=r.call || r.depth!=2 || ops::rd(code.data()+r.offset)!=r.op ||
       (target==HoldRoute::Attack?r.op!=75:r.op!=17))return HoldRoute::Invalid;
    route=target;
  }
  return route;
}
inline unsigned touchedArms(const Pose& pose){
  unsigned mask=0;
  for(int j=0;j<8;j++)if(pose[j]!=Angles{})mask|=1u<<j;
  return mask;
}


inline Plan inspect(const SideView& s,int frame,int through=-1) {
  Plan p;
  auto reject=[&](const char* msg){ p.error=msg; return std::move(p); };
  const auto& b=s.sel_code;
  const auto& f=s.sel_frames;
  if(s.sel_kind || !f.linear || f.cells.size()<2 || s.move_owner.empty() ||
     s.selected.empty() || b.size()<40 || b.size()>(1u<<20))
    return reject("Choose a move with at least two fixed sprites and no branching.");
  p.bodySamples=f.bodySamples;
  int picked=0,last=0;
  if(through>=0 && through<frame) std::swap(frame,through);
  for(const auto& cell:f.cells) {
    if(cell.held || cell.dur<1 || cell.dur>=1000 || cell.line<0 || size_t(cell.line)>=s.sel_script.size())
      return reject("This sprite has no fixed duration.");
    const auto& row=s.sel_script[cell.line];
    if(row.op!=2 || row.depth!=1 || row.offset<36 || size_t(row.offset)+40>b.size() ||
       (!p.sprites.empty() && p.sprites.back()>=size_t(row.offset)) ||
       ops::rd(b.data()+row.offset)!=2 || ops::rd(b.data()+row.offset+36)!=cell.dur)
      return reject("The strip and script disagree. Reopen the move.");
    if(frame>=cell.first && frame<cell.first+cell.dur) picked=int(p.sprites.size());
    if(through>=cell.first && through<cell.first+cell.dur) last=int(p.sprites.size());
    p.duration.push_back(cell.dur);
    p.sprites.push_back(size_t(row.offset));
  }
  // Read the contiguous, ordered rotation changes at each sprite boundary.
  // Each command must be immediate and effective. All joints must be released
  // before the end of the move. Preserve unrecognized script patterns verbatim.
  const char* conflict="This move has complex bone controls. Its instructions are protected.";
  HitMirror hit;
  if(std::any_of(s.sel_script.begin(),s.sel_script.end(),[](const auto& r){return r.op==2266;})){
    std::vector<size_t> lines;
    for(const auto& row:s.sel_script)lines.push_back(size_t(row.offset));
    hit=hitMirror(b,lines);
  }
  const auto hold=holdRoute(s);
  if(hold==HoldRoute::Invalid)return reject(conflict);
  unsigned touched=0,required=0;
  int idx=-1,lastBone=-1;
  size_t next=0;
  Pose live{};
  auto finish=[&]() {
    if(idx<0) return;
    if(live!=Pose{}) {
      if(!p.spans.empty() && p.spans.back().stop==idx && p.spans.back().values==live)
        ++p.spans.back().stop;
      else p.spans.push_back({idx,idx+1,live});
    }
    if(hold==HoldRoute::Attack)touched|=touchedArms(live);
    p.original.push_back(live);
  };
  for(const auto& row:s.sel_script) {
    if((row.op==rotation || row.op==2559 || row.op==2523) && row.offset>=0 && preservedTrack(b,size_t(row.offset)))continue;
    if(ops::gotoOp(row.op))return reject("A jump can bypass the pose reset. This section is protected.");
    if(hold==HoldRoute::Attack && row.op==11){
      if(p.chargeJoin>=0 || idx<0 || idx+1>=int(p.sprites.size()) || row.depth!=1 || row.call!="atk" ||
         row.offset<0 || size_t(row.offset)+36!=p.sprites[idx+1] || ops::rd(b.data()+row.offset)!=11 ||
         ops::cstr(b.data()+row.offset+4,32)!=row.call)return reject(conflict);
      p.chargeJoin=idx+1;
    }
    if(row.op==2523 || row.op==2559) return reject(conflict);
    if(row.op==2) {
      finish();
      lastBone=-1;
      if(++idx>=int(p.sprites.size()) || size_t(row.offset)!=p.sprites[idx])
        return reject("Nested sprites cannot be edited as a single range.");
      next=p.sprites[idx]+40;
      if(required)return reject(conflict);
      if(idx==p.chargeJoin)required=touched;
    }
    if(row.op!=rotation) continue;
    if(hit.bytes && idx<0 && row.offset>=0 && size_t(row.offset)>=hit.at &&
       size_t(row.offset)-hit.at<hit.bytes)continue;
    if(idx<0 || row.depth!=1 || size_t(row.offset)!=next || next+64>b.size()) return reject(conflict);
    const auto* ptr=b.data()+next;
    next+=64;
    int j=0;
    while(j<scriptCount && std::strncmp(reinterpret_cast<const char*>(ptr+4),bones[j],32)) ++j;
    if(j>=scriptCount || j<=lastBone || ops::rd(ptr)!=rotation) return reject(conflict);
    lastBone=j;
    for(int k=48;k<64;k+=4) if(ops::rd(ptr+k)) return reject(conflict);
    Angles a{};
    for(int k=0;k<3;++k) {
      int n=ops::rd(ptr+36+4*k);
      if(n%1000 || n < -90000 || n > 90000) return reject(conflict);
      a[k]=n/1000;
    }
    if(live[j]==a && !(required&(1u<<j)))return reject(conflict);
    required&=~(1u<<j);
    live[j]=a;
  }
  finish();
  if(required || (hold==HoldRoute::Attack && p.chargeJoin<0))return reject(conflict);
  if(live!=Pose{} || idx+1!=int(p.sprites.size())) return reject(conflict);
  if(picked==idx) return reject("The last sprite is for release. Pick an earlier frame on the strip.");
  p.before=b; p.fighter=s.move_owner; p.state=s.selected; p.version=s.move_version;
  p.draft.first=picked;
  p.draft.stop=(std::min)(idx,(std::max)(picked,last)+1);
  p.draft.values=p.original[picked];
  // Click edits the existing hold. A drag always targets exactly the chosen sprites.
  if(through<0) for(int i=0;i<int(p.spans.size());++i) {
    const auto& span=p.spans[i];
    if(picked>=span.first && picked<span.stop) { p.editing=i; p.draft=span; break; }
  }
  return p;
}
// A forward choice between two startups can rejoin for one common attack.
// Inspect the same route as the frame strip, keeping original script offsets.
// Never retime jumps or infer an unobserved pose on the other branch.
inline Plan inspectJoined(const SideView& s,const Plan& rejected) {
  const auto& rows=s.sel_script;
  const auto& data=s.sel_code;
  if(s.sel_frames.linear || rows.empty() || rows.size()>20000 || rows.back().op!=1)return rejected;
  std::vector<int> flow;
  for(int i=0;i<int(rows.size());++i){
    const auto& r=rows[i];
    if(r.offset<0 || size_t(r.offset)+4>data.size() || ops::rd(data.data()+r.offset)!=r.op ||
       (i && rows[i-1].offset>=r.offset))return rejected;
    if(r.op==2523 || r.op==2559 || r.op==26 || r.op==27 || (r.op==1 && i+1!=int(rows.size())))return rejected;
    if(r.op==11 || ops::gotoOp(r.op)){
      if(r.depth!=1 || size_t(r.offset)+36>data.size() || flow.size()>=4)return rejected;
      flow.push_back(i);
    }
  }
  if(flow.size()!=4 || (rows[flow[0]].op!=24 && rows[flow[0]].op!=25 && rows[flow[0]].op!=13) ||
     rows[flow[1]].op!=12 || rows[flow[2]].op!=11 || rows[flow[3]].op!=11 ||
     flow[1]+1!=flow[2])return rejected;
  auto label=[&](int n){return ops::cstr(data.data()+rows[flow[n]].offset+4,32);};
  if(label(0).empty() || label(1).empty() || label(0)==label(1) || label(0)!=label(2) || label(1)!=label(3))return rejected;
  const bool splitAttack=rows[flow[0]].op==13;
  SideView route;
  route.move_owner=s.move_owner;route.selected=s.selected;route.move_version=s.move_version;
  route.sel_code=data;route.sel_frames=s.sel_frames;route.sel_frames.linear=true;
  auto& cells=route.sel_frames.cells;
  int shared=0,n=0,time=0;
  std::vector<std::string> alternate;
  for(int i=0;i<int(rows.size());++i){
    const auto& row=rows[i];
    if(i<=flow[3] && row.op==rotation &&
       (!splitAttack || i<=flow[0] || i>=flow[1]))return rejected;
    if(i==flow[0])continue;
    if(i>=flow[1] && i<=flow[3]){
      if(row.op==2){
        if(row.depth!=1 || size_t(row.offset)+40>data.size())return rejected;
        alternate.push_back(ops::cstr(data.data()+row.offset+4,32));
      }
      continue;
    }
    if(row.op==2){
      if(i<flow[0] || n>=int(cells.size()) || cells[n].line!=i || cells[n].first!=time ||
         cells[n].dur<1 || cells[n].dur>=1000 || size_t(row.offset)+40>data.size() ||
         cells[n].sprite!=ops::cstr(data.data()+row.offset+4,32))return rejected;
      if(i<flow[1])++shared;
      time+=cells[n].dur;
      cells[n++].line=int(route.sel_script.size());
    }
    route.sel_script.push_back(row);
  }
  if(!shared || alternate.empty() || n!=int(cells.size()) || shared+1>=n)return rejected;
  auto p=inspect(route,cells[shared].first,cells[shared].first);
  if(!p.error.empty())return rejected;
  // Some moves branch into two entire attacks. A rotation on the
  // displayed route must reset before its jump to the common recovery.
  if(p.original[shared-1]!=Pose{})return rejected;
  p.sharedStart=shared;p.splitAttack=splitAttack;p.alternateSprites=std::move(alternate);
  return p;
}


inline bool allowsLegs(const Plan& p){return !p.opening || p.checkedTail;}
// A body clip can be shared across different branches. Keep every sprite
// outside the visible prefix in the conflict check before allowing legs.
inline void rememberTail(Plan& p,const std::vector<InstrView>& rows,size_t cut) {
  const auto& data=p.before;
  if(!p.opening || rows.empty() || rows.size()>20000 ||
     rows.back().op!=1 || cut>=rows.size() || data.size()<40 ||
     rows.back().offset<0 || size_t(rows.back().offset)+4!=data.size())return;
  std::vector<std::string> other;
  for(size_t i=cut;i<rows.size();++i){
    const auto& r=rows[i];
    if(r.offset<0 || size_t(r.offset)+4>data.size() || ops::rd(data.data()+r.offset)!=r.op ||
       (i && rows[i-1].offset>=r.offset) || (r.op==1 && i+1!=rows.size()))return;
    if(r.op!=2)continue;
    if(size_t(r.offset)+40>data.size())return;
    auto sprite=ops::cstr(data.data()+r.offset+4,32);
    if(sprite.empty() || sprite!=r.sprite)return;
    other.push_back(std::move(sprite));
  }
  p.alternateSprites=std::move(other);
  p.checkedTail=true;
}

// An event may jump past the normal release. Limit the edited strip to
// the fixed opening and release the same joints on the first sprite of
// every possible destination. Several events can use the same label.
inline Pose releaseMask(const std::vector<Pose>& rows){
  Pose mask{};
  for(const auto& row:rows)for(int j=0;j<8;++j)if(row[j]!=Angles{})mask[j][0]=1;
  return mask;
}
inline Plan eventPrefix(const SideView& s,const Plan& rejected) {
  const auto& rows=s.sel_script;const auto& data=s.sel_code;
  if(rows.size()<6 || rows.size()>20000 || rows.back().op!=1 || s.move_owner=="BED")return rejected;
  int first=-1,cut=int(rows.size());
  std::map<std::string,bool> requested;
  const auto hold=holdRoute(s);
  if(hold==HoldRoute::Invalid)return rejected;
  if(hold==HoldRoute::Release)requested.emplace("hold_off",false);
  std::vector<int> landings;
  for(int i=0;i<int(rows.size());++i){
    const auto& r=rows[i];
    if(r.offset<0 || size_t(r.offset)+4>data.size() || ops::rd(data.data()+r.offset)!=r.op ||
       (i && rows[i-1].offset>=r.offset) || (r.op==1 && i+1!=int(rows.size())))return rejected;
    if(r.op==2523 || (r.op==2559 && !preservedTrack(data,size_t(r.offset))))return rejected;
    if(r.op==27){
      // A runOnObject containing only a state change runs on a different actor.
      if(i==0 || i+1>=int(rows.size()) || rows[i-1].op!=41 || rows[i+1].op!=40 ||
         r.depth!=rows[i-1].depth+1 || rows[i-1].depth!=rows[i+1].depth)return rejected;
    }
    if(r.op==2){
      if(r.depth!=1 || size_t(r.offset)+40>data.size())return rejected;
      if(first<0)first=i;
    }
    if(r.op==26)cut=(std::min)(cut,i);
    if(r.op!=11 && !ops::gotoOp(r.op))continue;
    if(size_t(r.offset)+36>data.size())return rejected;
    const auto name=ops::cstr(data.data()+r.offset+4,32);
    if(name.empty())return rejected;
    if(first<0){
      if(r.op!=14 || r.depth<=1 || name!=r.call || name.size()>=32 ||
         i+1>=int(rows.size()) || rows[i+1].offset!=r.offset+36)return rejected;
      requested.emplace(name,false);
    }else{
      // The attack joins the short and long startup at this label.
      // Its first sprite writes all upper joints touched on the way in.
      if(hold==HoldRoute::Attack && r.op==11 && name=="atk" && r.call==name)continue;
      cut=(std::min)(cut,i);
      if(r.op!=11)continue;
      auto it=requested.find(name);
      if(it==requested.end())continue;
      if(it->second || r.depth!=1 || r.call!=name || i+2>=int(rows.size()) ||
         rows[i+1].op!=2 || rows[i+1].offset!=r.offset+36 ||
         size_t(r.offset)+76>data.size() || rows[i+2].offset!=r.offset+76 ||
         ops::rd(data.data()+r.offset+72)<1)return rejected;
      it->second=true;
      landings.push_back(i);
    }
  }
  if(first<1 || requested.empty() || landings.size()!=requested.size() ||
     cut<=first || landings.front()<cut)return rejected;
  SideView prefix;
  prefix.sel_code=data;prefix.selected=s.selected;prefix.move_owner=s.move_owner;prefix.move_version=s.move_version;
  int frames=0;
  for(int i=0;i<cut;++i){
    const auto& r=rows[i];
    if(r.op==14 && i<first)continue;
    if(r.op==2){
      size_t n=prefix.sel_frames.cells.size();
      if(n>=s.sel_frames.cells.size())return rejected;
      auto c=s.sel_frames.cells[n];
      if(c.held || c.dur<1 || c.dur>=1000){cut=i;break;}
      if(c.line!=i || c.first!=frames || c.sprite!=ops::cstr(data.data()+r.offset+4,32))return rejected;
      c.line=int(prefix.sel_script.size());
      prefix.sel_frames.cells.push_back(c);frames+=c.dur;
    }
    prefix.sel_script.push_back(r);
  }
  prefix.sel_frames.bodySamples=s.sel_frames.bodySamples;
  prefix.sel_frames.total=frames;
  auto p=inspect(prefix,0,0);
  if(!p.error.empty() || p.original.size()<2 || p.original.back()!=Pose{})return rejected;
  const auto mask=releaseMask(p.original);
  int i=cut;
  for(int label:landings){
    const int start=label+2;
    for(;i<start;++i)if(rows[i].op==rotation)return rejected;
    auto cursor=size_t(rows[label+1].offset)+40;
    p.eventReleases.push_back(cursor);
    for(int j=0;j<8;++j)if(mask[j]!=Angles{}){
      if(i>=int(rows.size()) || rows[i].op!=rotation || rows[i].depth!=1 ||
         size_t(rows[i].offset)!=cursor || cursor+64>data.size())return rejected;
      const auto* ptr=data.data()+cursor;
      if(std::strncmp(reinterpret_cast<const char*>(ptr+4),bones[j],32))return rejected;
      for(int k=36;k<64;k+=4)if(ops::rd(ptr+k))return rejected;
      ++i;cursor+=64;
    }
  }
  for(;i<int(rows.size());++i)if(rows[i].op==rotation)return rejected;
  p.opening=true;
  rememberTail(p,rows,size_t(cut));
  return p;
}


// One forward jump can skip a startup and then rejoin an attack whose
// later sprites are fixed. Do not expose the skipped or retimed cells.
inline Plan fixedTail(const SideView& s,const Plan& rejected){
  const auto& rows=s.sel_script;
  if(rows.size()<6 || rows.size()>20000 || rows.back().op!=1 || s.move_owner=="BED")return rejected;
  int first=-1,branch=-1,join=-1,limit=-1;
  const auto& data=s.sel_code;
  std::string target;
  for(int i=0;i<int(rows.size());++i){
    const auto& r=rows[i];
    if(r.offset<0 || size_t(r.offset)+4>data.size() || ops::rd(data.data()+r.offset)!=r.op ||
       (i && rows[i-1].offset>=r.offset) || (r.op==1 && i+1!=int(rows.size())))return rejected;
    if(r.op==2523 || r.op==2559 || r.op==27)return rejected;
    if(r.op==2 && first<0)first=i;
    if(r.op==26) {
      if(r.depth!=1 || join<0 || i<1 || rows[i-1].op!=2)return rejected;
      limit=i;
    }
    if(r.op!=11 && !ops::gotoOp(r.op))continue;
    if(r.depth!=1 || size_t(r.offset)+36>data.size())return rejected;
    auto name=ops::cstr(data.data()+r.offset+4,32);
    if(name.empty())return rejected;
    if((r.op==24 || r.op==25 || r.op==13) && branch<0 && first<0){branch=i;target=name;}
    else if(r.op==11 && branch>=0 && first>=0 && join<0 && name==target){join=i;limit=i;}
    else return rejected;
  }
  if(join<0 || branch<0 || first<=branch)return rejected;
  SideView route;
  route.move_owner=s.move_owner;route.move_version=s.move_version;route.selected=s.selected;
  route.sel_code=data;route.sel_frames=s.sel_frames;route.sel_frames.linear=true;
  int n=0,shared=0,time=0;
  auto& cells=route.sel_frames.cells;
  for(int i=0;i<int(rows.size());++i) {
    const auto& r=rows[i];
    if(i==branch)continue;
    if(i<=limit && r.op==rotation)return rejected;
    if(r.op==2){
      if(n>=int(cells.size()) || cells[n].line!=i || cells[n].first!=time || r.depth!=1 ||
         cells[n].held || cells[n].dur<=0 || cells[n].dur>=1000 || size_t(r.offset)+40>data.size() ||
         cells[n].sprite!=ops::cstr(data.data()+r.offset+4,32))return rejected;
      if(i<=limit)++shared;
      time+=cells[n].dur;
      cells[n++].line=int(route.sel_script.size());
    }
    route.sel_script.push_back(r);
  }
  if(shared<1 || shared+1>=n || n!=int(cells.size()))return rejected;
  auto p=inspect(route,cells[shared].first,cells[shared].first);
  if(!p.error.empty() || p.original[shared-1]!=Pose{})return rejected;
  p.sharedStart=shared;
  return p;
}

// A branching move can start with an ordinary run of sprites. Keep the
// whole state for the stale-edit check, but expose only this first run.
inline Plan inspectRoutes(const SideView& s) {
  auto original=inspect(s,0,0);
  if(original.error.empty() || s.sel_kind || s.sel_code.size()<40 || s.sel_code.size()>(1u<<20) ||
     s.sel_frames.cells.size()<2 || s.sel_script.empty()) return original;
  const auto hold=holdRoute(s);
  if(hold==HoldRoute::Invalid || (hold==HoldRoute::Attack && s.sel_frames.linear))return original;
  if(hold!=HoldRoute::None)return eventPrefix(s,original);
  if(std::any_of(s.sel_script.begin(),s.sel_script.end(),[](const auto& row){return row.op==14;})){
    auto p=eventPrefix(s,original);
    if(p.error.empty())return p;
  }
  auto joined=inspectJoined(s,original);
  if(joined.error.empty())return joined;
  auto tail=fixedTail(s,original);
  if(tail.error.empty())return tail;
  const auto& rows=s.sel_script;
  const auto& cells=s.sel_frames.cells;
  size_t end=0,n=0;
  int frames=0;
  for(;end<rows.size();++end) {
    const auto& r=rows[end];
    if(r.offset<0 || size_t(r.offset)+4>s.sel_code.size() || ops::rd(s.sel_code.data()+r.offset)!=r.op ||
       (end && rows[end-1].offset>=r.offset))return original;
    // Do not allow a branch or a label in the edited range. A later jump
    // could otherwise enter it after the initial rotation instruction.
    if(r.op==11 || ops::gotoOp(r.op) || r.op==26 || r.op==27 || r.op==1)break;
    if(r.op!=2)continue;
    if(r.depth!=1 || n>=cells.size() || cells[n].line!=int(end) || cells[n].first!=frames ||
       size_t(r.offset)+40>s.sel_code.size()) return original;
    const auto& cell=cells[n];
    int dur=ops::rd(s.sel_code.data()+r.offset+36);
    if(cell.held || dur<1 || dur>=1000)break;
    if(dur!=cell.dur || cell.sprite!=ops::cstr(s.sel_code.data()+r.offset+4,32))return original;
    frames+=dur;
    if(++n>20000)return original;
  }
  if(n<2 || end==rows.size() || rows[end].op==1) return original;
  // A native control outside the window could interact with an inserted
  // reset on a loop. Keep such moves on the manual editing path.
  for(size_t j=end;j<rows.size();++j)
    if((rows[j].op==rotation || rows[j].op==2523 || rows[j].op==2559) &&
       (rows[j].offset<0 || !preservedTrack(s.sel_code,size_t(rows[j].offset))))return original;
  SideView prefix;
  prefix.move_owner=s.move_owner;prefix.move_version=s.move_version;prefix.selected=s.selected;
  prefix.sel_code=s.sel_code;
  prefix.sel_frames.bodySamples=s.sel_frames.bodySamples;
  prefix.sel_frames.total=frames;
  prefix.sel_frames.cells.assign(cells.begin(),cells.begin()+n);
  prefix.sel_script.assign(rows.begin(),rows.begin()+end);
  auto p=inspect(prefix,0,0);
  if(!p.error.empty() || p.sprites.size()!=n || p.original.back()!=Pose{})return original;
  p.opening=true;
  rememberTail(p,rows,end);
  return p;
}

// A conditional executed before any sprite can skip the entire opening.
// It cannot enter the middle of that opening. Require exactly one forward
// destination, keep the original bytes and offsets, and let the normal
// opening checks prove the release before the destination.
inline Plan inspectScriptAnimation(const SideView& s){
  auto rejected=inspectRoutes(s);
  if(holdRoute(s)!=HoldRoute::None)return rejected;
  const auto& rows=s.sel_script;
  const auto& data=s.sel_code;
  if(rejected.error.empty() || s.sel_kind || s.move_owner=="BED" ||
     s.selected.empty() || s.selected.starts_with("Cmn") || s.selected.starts_with("Event") ||
     data.size()<40 || data.size()>(1u<<20) || rows.size()<6 || rows.size()>20000 ||
     rows.front().offset!=0 || rows.front().op!=0 || rows.back().op!=1 ||
     s.sel_frames.cells.size()<2 || s.sel_frames.cells.size()>20000)return rejected;
  // Keep this path limited to attack scripts. Other conditional
  // sequences such as taunts are not covered by this capture rule.
  if(std::none_of(rows.begin(),rows.end(),[](const auto& r){return r.op==234;}))return rejected;
  size_t jump=rows.size(),label=rows.size(),first=rows.size();
  std::string name;
  for(size_t i=0;i<rows.size();++i){
    const auto& r=rows[i];
    if(r.offset<0 || size_t(r.offset)+4>data.size() || ops::rd(data.data()+r.offset)!=r.op ||
       (i && r.offset<=rows[i-1].offset) || (r.op==1 && i+1!=rows.size()) ||
       (r.op==0 && i) || r.op==35 || r.op==27)return rejected;
    if(r.op==2 && first==rows.size())first=i;
    if(first==rows.size()){
      if(r.op==26 || r.op==11 || r.op==rotation || r.op==2559 || r.op==2523)return rejected;
      if(!ops::gotoOp(r.op) || r.op==14)continue;
      if(jump!=rows.size() || r.depth!=1 || (r.op!=13 && r.op!=24 && r.op!=25) ||
         i+1>=rows.size() || size_t(r.offset)+(r.op==13?56:44)>data.size() ||
         rows[i+1].offset!=r.offset+(r.op==13?56:44))return rejected;
      name=ops::cstr(data.data()+r.offset+4,32);
      if(name.empty() || name.size()>=32 || name!=r.call)return rejected;
      jump=i;
    }else if(r.op==11){
      if(size_t(r.offset)+36>data.size())return rejected;
      if(ops::cstr(data.data()+r.offset+4,32)!=name)continue;
      if(label!=rows.size() || r.call!=name || r.depth!=1 || i+1>=rows.size() ||
         rows[i+1].offset!=r.offset+36)return rejected;
      label=i;
    }
  }
  if(jump>=first || first>=label || label>=rows.size() || size_t(rows.back().offset)+4!=data.size())return rejected;
  SideView path;
  path.move_owner=s.move_owner;path.selected=s.selected;path.move_version=s.move_version;
  path.sel_code=data;path.sel_script=rows;path.sel_frames=s.sel_frames;
  path.sel_script.erase(path.sel_script.begin()+jump);
  for(auto& c:path.sel_frames.cells){
    if(c.line<int(first) || c.line>=int(rows.size()) || rows[c.line].op!=2)return rejected;
    --c.line;
  }
  auto plan=inspectRoutes(path);
  if(!plan.error.empty() || !plan.opening || !plan.checkedTail || plan.sprites.size()<2 ||
     plan.original.back()!=Pose{} || plan.sprites.back()+40>size_t(rows[label].offset))return rejected;
  return plan;
}


inline Plan inspectAnimation(const SideView& s);

// Resolve a captured frame against the same validated route in both
// workspaces. Never fall back to the first sprite for a missing frame.
inline Plan inspectAt(const SideView& s,int frame){
  auto p=inspectAnimation(s);
  if(!p.error.empty())return p;
  const auto& cells=s.sel_frames.cells;
  auto fail=[&](const char* why){p.error=why;return std::move(p);};
  if(frame<0 || p.sprites.size()>cells.size() || p.sprites.size()!=p.original.size())return fail("Recapture this move.");
  int at=-1;
  for(int i=0;i<int(p.sprites.size());++i)if(frame>=cells[i].first && frame<cells[i].first+cells[i].dur){at=i;break;}
  if(at<0 || at+1>=int(p.sprites.size()))return fail(p.keysOnly?
    "This variation is outside the editable opening. Capture the first part of the move.":p.opening?
    "This part of the move is protected. Catch the opening or select an earlier frame.":
    "The last sprite resets the pose. Select an earlier frame.");
  if(at<p.sharedStart && (!p.splitAttack || at+1>=p.sharedStart))return fail("Choose a frame after the startup paths join.");
  p.draft={at,at+1,p.original[at]};p.editing=-1;
  for(int i=0;i<int(p.spans.size());++i)if(at>=p.spans[i].first && at<p.spans[i].stop){
    p.editing=i;p.draft=p.spans[i];break;
  }
  return p;
}

inline bool inBounds(const Plan& p) {
  return p.draft.first>=0 && p.draft.stop>p.draft.first && p.draft.stop<int(p.sprites.size()) &&
         p.sprites.size()==p.original.size() && p.duration.size()==p.sprites.size() &&
         p.sprites.size()<=20000 && p.editing>=-1 && p.editing<int(p.spans.size());
}
inline Clip copySequence(const Plan& p) {
  Clip out;
  if(!inBounds(p)) return out;
  for(int i=p.draft.first;i<p.draft.stop;++i) {
    if(!out.steps.empty() && out.steps.back().values==p.original[i])
      out.steps.back().frames+=p.duration[i];
    else out.steps.push_back({p.original[i],p.duration[i]});
  }
  if(out.steps.size()==1 && out.steps.front().values==Pose{}) out.steps.clear();
  out.name=p.fighter+" / "+p.state;
  return out;
}
// Align each transition to the nearest available sprite boundary in elapsed
// frames. Leave at least one sprite for every later step, including neutral gaps.
inline std::string preview(const Plan& p,std::vector<Pose>& out) {
  if(!p.error.empty()) return p.error;
  if(!inBounds(p) || !valid(p.draft.values)) return "Invalid pose or range.";
  if(p.draft.first<p.sharedStart && (!p.splitAttack || p.draft.stop>=p.sharedStart))
    return p.splitAttack?"Release the pose before the branch joins recovery.":"Choose a pose after the startup paths join.";
  const auto& d=p.draft;
  const int n=d.stop-d.first;
  if(n>512) return "Choose 512 sprites or fewer.";
  int frames=0;
  for(int i=d.first;i<d.stop;++i) {
    if(p.duration[i]<=0 || p.duration[i]>=1000) return "Invalid sprite duration.";
    frames+=p.duration[i];
  }
  out.clear();
  if(p.mode==Fit) {
    const auto& steps=p.clip.steps;
    if(steps.empty()) return "Copy a sequence first.";
    if(int(steps.size())>n) return "Choose at least "+std::to_string(steps.size())+" sprites to keep every step.";
    long long total=0,sourceEnd=0,targetEnd=0;
    for(const auto& step:steps) {
      if(step.frames<=0 || step.frames>512000 || !valid(step.values)) return "Invalid sequence.";
      total+=step.frames;
    }
    int i=d.first;
    for(int k=0;k<int(steps.size());++k) {
      sourceEnd+=steps[k].frames;
      const int limit=d.stop-(int(steps.size())-k-1);
      do {
        targetEnd+=p.duration[i++];
        out.push_back(steps[k].values);
      } while(i<limit && (2*targetEnd+p.duration[i])*total <= 2*sourceEnd*frames);
    }
    if(i!=d.stop) return "Sequence could not fit the selected sprites.";
  } else {
    if(p.mode!=Hold && p.mode!=Rise && p.mode!=Fall) return "Invalid curve.";
    if(p.mode!=Hold && (n<2 || d.values==Pose{})) return "Set angles across at least two sprites.";
    int elapsed=0;
    for(int i=d.first;i<d.stop;++i) {
      Pose pose=d.values;
      const int factor=p.mode==Rise?elapsed+p.duration[i]:p.mode==Fall?frames-elapsed:frames;
      for(auto& row:pose) for(int& a:row) a=(a*factor+(a>=0?frames/2:-frames/2))/frames;
      out.push_back(pose);
      elapsed+=p.duration[i];
    }
  }
  return {};
}
inline bool changesForearm(const Plan& p,const std::vector<Pose>& values){
  if(!inBounds(p) || values.size()!=size_t(p.draft.stop-p.draft.first))return false;
  for(size_t k=0;k<values.size();++k)for(int j=14;j<=15;++j)
    if(values[k][j]!=p.original[p.draft.first+k][j])return true;
  return false;
}
inline bool changesForearm(const Plan& p){
  std::vector<Pose> values;
  return preview(p,values).empty() && changesForearm(p,values);
}
inline std::string validatePose(const Plan& p) {
  std::vector<Pose> out;
  auto why=preview(p,out);
  if(!why.empty()) return why;
  if((p.keysOnly || p.branchScript) && (!p.opening || !p.checkedTail || !p.bodySamples.loaded || p.weaponCapture ||
     p.replayCapture || p.separateSmear || p.savedMotion || p.strikeCapture || !p.strikeSprites.empty() ||
     !p.eventReleases.empty() || p.chargeJoin!=-1 || p.sharedStart || p.splitAttack))
    return "Recapture the opening and edit the body animation alone.";
  if(p.fighter=="BED"){
    if(!allowsLegs(p))return "The other machine sprites could not be checked.";
    for(size_t i=0;i<out.size();++i)for(int j=0;j<count;j++)
      if(out[i][j]!=p.original[p.draft.first+i][j] && (j<2 || p.original[p.draft.first+i][j]!=Angles{}))
        return "Use an unedited arm or leg on the machine.";
  }else if(p.opening){
    bool lower=false,upper=false;
    const bool forearm=changesForearm(p,out);
    if(forearm && !allowsLegs(p))return "The forearm animation is shared with an unchecked part of the move.";
    for(size_t i=0;i<out.size();++i)for(int j=0;j<count;++j)
      if(out[i][j]!=p.original[p.draft.first+i][j])(pose_guide::isLeg(j)?lower:upper)=true;
    if(lower && !allowsLegs(p))return "The other sprites could not be checked. Use upper body joints only.";
    if(lower && upper && !p.keysOnly && !forearm) {
      if(p.fighter=="COS" || (p.fighter=="JKO" && p.state=="SummonGhostA"))
        return "Choose arms or legs for this opening. Two animation exports of the same clip cannot be combined.";
      return "Apply the upper body separately. Then export only the leg keys for this opening.";
    }
  }
  if(std::equal(out.begin(),out.end(),p.original.begin()+p.draft.first))
    return p.mode==Hold && p.draft.values==Pose{}?"Drag a number to rotate a joint.":"Already applied.";
  return {};
}
// Decoy calls HoldGunAtkCheck before its first sprite. ForceBoneReset
// then asks OnIdling to clear UpArm_L and Hand_L. A script preview on
// that sprite may look right while paused and disappear on replay.
// Check the actual first step, including fitted tracks and rounded curves.
// Always permit removal of an existing script rotation.
inline bool decoyNeedsKeys(const Plan& p,const Pose& first){
  if(p.fighter!="COS" || p.state!="Decoy" || !p.opening || !inBounds(p) ||
     p.draft.first!=0 || p.duration[0]!=3 || p.sprites[0]!=324 || p.before.size()<364)return false;
  const auto* b=p.before.data();
  if(ops::rd(b)!=0 || ops::cstr(b+4,32)!="Decoy" ||
     ops::rd(b+148)!=2030 || ops::cstr(b+152,32)!="Sniper" ||
     ops::rd(b+196)!=75 || ops::cstr(b+200,32)!="HoldGunAtkCheck" ||
     ops::rd(b+324)!=2 || ops::cstr(b+328,32)!="cos402_00" || ops::rd(b+360)!=3)return false;
  for(int j:{4,6})if(first[j]!=Angles{} && first[j]!=p.original[0][j])return true;
  return false;
}
inline constexpr char decoyKeyPrompt[]="Turn on Use animation keys to keep the edit on F1-3.";

// Moving an edit is a separate, explicit choice. The original F1-3
// draft remains untouched until the player sees F4 and chooses to move it.
enum class DecoyChoice { None, Keys, Step, Move };
inline DecoyChoice decoyChoice(const Plan& p,const pose_guide::History& h,const SideView& s,int side){
  if(p.armAnimation || p.fighter!="COS" || p.state!="Decoy" || p.draft.first!=0)
    return DecoyChoice::None;
  std::vector<Pose> rows;
  if(!preview(p,rows).empty() || !decoyNeedsKeys(p,rows.front()))return DecoyChoice::None;
  // Only a single left upper arm draft has a verified script alternative.
  // Hand edits can still drift on F4. Never shift a range or another joint.
  Pose arm{};arm[4]=rows.front()[4];
  if(rows.size()!=1 || rows.front()!=arm || arm==Pose{} || p.editing>=0 || !p.checkedTail ||
     (p.mode!=Hold && p.mode!=Fit) || p.sprites.size()<3 || p.sprites[1]!=432 || p.duration[1]!=3 ||
     p.sharedStart || p.before.size()!=1536 || p.weaponCapture || p.replayCapture || p.savedMotion ||
     p.separateSmear || p.strikeCapture || !p.strikeSprites.empty() ||
     std::any_of(p.original.begin(),p.original.end(),[](const Pose& v){return v!=Pose{};}))
    return DecoyChoice::Keys;
  // Pin the optional timing change to the measured 5.05 Decoy script.
  // A modified move may use a different landing reset or gun transition.
  uint32_t stamp=2166136261u;
  for(auto byte:p.before)stamp=(stamp^byte)*16777619u;
  if(stamp!=0x0f521c9eu || !h.id || h.side!=side || side<0 || side>1 ||
     h.fighter!=p.fighter || h.move!=p.state || h.waiting || h.detached || h.unavailable ||
     h.armPreview || (h.last!=2 && h.last!=3) || !s.present || s.object>=0 || s.sel_kind ||
     s.state!=p.state || s.selected!=p.state || s.move_owner!=p.fighter || s.move_version!=p.version ||
     s.sel_code!=p.before || s.sel_frames.now!=h.last || s.sel_frames.cells.size()<3)return DecoyChoice::Keys;
  for(int i=0;i<2;++i){
    const auto& cell=s.sel_frames.cells[i];
    if(cell.first!=i*3 || cell.dur!=3 || cell.held || cell.sprite!=(i?"cos402_01":"cos402_00") ||
       p.bodySamples.resolve(cell.sprite)!=cell.sprite || s.sel_frames.bodySamples.resolve(cell.sprite)!=cell.sprite)
      return DecoyChoice::Keys;
  }
  const auto& current=h.frames[h.last];
  if(!current || current->provisional || current->frame!=h.last || !current->joints[4].ok ||
     current->applied!=Pose{} || current->sprite!=s.sprite || s.sprite!=s.sel_frames.cells[h.last/3].sprite)
    return DecoyChoice::Keys;
  return h.last==2?DecoyChoice::Step:DecoyChoice::Move;
}
// The one external setup allowed in a scriptable branch. Verify the actual
// loaded routine again on the game thread. A custom goto, action change,
// nested call or bone instruction must close this path.
inline constexpr char tauntSetup[]="cmnChouhatsuKeii";
inline bool usesTauntSetup(const Plan& p){
  return p.branchScript && p.before.size()>=40 && ops::rd(p.before.data()+36)==21;
}
inline bool safeTauntSetup(const ops::Ctx& c,const ops::Bytes& bytes){
  if(bytes.size()!=288 || !ops::walks(c,bytes) || ops::rd(bytes.data())!=15 ||
     ops::cstr(bytes.data()+4,32)!=tauntSetup)return false;
  // Compare the whole operation sequence, including TIMER and AFTER_EXIT.
  static constexpr int setup[]={15,2362,4,2247,235,2192,36,5,2362,4,235,2192,36,5,
                                 21,4,1361,5,22,7,21,23,613,22,5,16};
  const auto lines=ops::lineStarts(c,bytes);
  if(lines.size()!=std::size(setup))return false;
  for(size_t i=0;i<lines.size();++i)if(ops::rd(bytes.data()+lines[i])!=setup[i])return false;
  // The stock 5.05 routine also fixes the callback IDs and cancel timers.
  // Refuse changed operands even when every instruction name still matches.
  uint64_t stamp=14695981039346656037ull;
  for(const auto b:bytes){stamp^=b;stamp*=1099511628211ull;}
  return stamp==0x4c43e4e03a7703d1ull;
}
// No target label, callback or control transfer may sit between the first
// sprite and its release. Inspect the decoded rows, then repeat the check
// against the authoritative instruction boundaries immediately before edit.
inline bool selectorLayout(const Plan& p,const std::vector<size_t>& lines){
  const auto& data=p.before;
  if(!p.branchScript || p.keysOnly || !p.opening || !p.checkedTail ||
     p.sprites.size()<2 || data.size()<40 || data.size()>(1u<<20) ||
     lines.size()<5 || lines.size()>20000 || lines.front()!=0 || lines[1]!=36 ||
     lines.back()!=data.size()-4 || ops::rd(data.data())!=0 ||
     ops::cstr(data.data()+4,32)!=p.state || ops::rd(data.data()+lines.back())!=1)return false;
  size_t start=1;
  if(usesTauntSetup(p)){
    if((p.state!="NmlAtk5F" && p.state!="NmlAtk6F") || data.size()<88 ||
       lines[2]!=44 || lines[3]!=80 || lines[4]!=84 || ops::rd(data.data()+40)!=0 ||
       ops::rd(data.data()+44)!=17 || ops::cstr(data.data()+48,32)!=tauntSetup ||
       ops::rd(data.data()+80)!=22)return false;
    start=4;
  }
  std::set<std::string> labels,targets;
  size_t n=0;
  bool tail=false;
  for(size_t i=start;i+1<lines.size();++i){
    const size_t at=lines[i];
    if(at>data.size()-4 || lines[i+1]<=at || lines[i+1]>data.size()-4)return false;
    const auto* q=data.data()+at;
    const int op=ops::rd(q);
    const auto len=lines[i+1]-at;
    if(op==0 || op==1)return false;
    if(n==p.sprites.size() && op!=rotation)tail=true;
    if(op==11){
      // A label before the first sprite would let a later event re-enter
      // the edit with callbacks already armed. Keep it animation-only.
      if(!tail || len!=36 || !labels.insert(ops::cstr(q+4,32)).second)return false;
      continue;
    }
    if(tail){
      if(op==rotation || op==2523 || op==2559)return false;
      continue;
    }
    if(op==2){
      if(len!=40 || n>=p.sprites.size() || at!=p.sprites[n++])return false;
    }else if(!n){
      if(op==44 && len==16)continue;
      if((op!=13 && op!=24 && op!=25) || len!=(op==13?56u:44u))return false;
      auto name=ops::cstr(q+4,32);
      if(name.empty() || name.size()>=32)return false;
      targets.insert(name);
    }else if(op==rotation){
      if(len!=64)return false;
    }else if(op!=612 && op!=613 && op!=615 && op!=1702 && op!=2108){
      // Only sound, voice, mesh visibility and mouth changes.
      return false;
    }
  }
  return n==p.sprites.size() && !targets.empty() &&
    std::includes(labels.begin(),labels.end(),targets.begin(),targets.end());
}
inline ops::Change edit(const ops::Ctx& c,const Plan& p) {
  ops::Change ch;
  if(p.armAnimation || p.keysOnly || changesForearm(p)){ch.err="This pose uses animation keys.";return ch;}
  ch.err=validatePose(p);
  if(!ch.err.empty()) return ch;
  auto fail=[](std::string msg){ ops::Change result; result.err=std::move(msg); return result; };
  if(ops::sizeOf(c,rotation)!=64 || ops::sizeOf(c,2)!=40 || ops::nameOf(c,rotation)!="boneRotation")
    return fail("The instruction database does not support bone rotation.");
  std::vector<Pose> values;
  if(auto why=preview(p,values);!why.empty()) return fail(why);
  if(decoyNeedsKeys(p,values.front()))return fail(decoyKeyPrompt);
  const auto lines=ops::lineStarts(c,p.before);
  if(p.branchScript && (!ops::walks(c,p.before) || !selectorLayout(p,lines)))
    return fail("The branch changed. Recapture the opening.");
  const auto hit=hitMirror(p.before,lines);
  auto delta=[&](const Pose& a,const Pose& b,ops::Bytes& bytes,unsigned absolute=0) {
    std::string text;
    for(int j=0;j<scriptCount;++j) if(a[j]!=b[j] || (absolute&(1u<<j))) {
      text+="boneRotation: s32'"+std::string(bones[j])+"'";
      for(int angle:b[j]) text+=", "+std::to_string(angle*1000);
      text+=", 0, (ACTV_NOT_ACTIVE), 0, 0\n";
    }
    std::string err;
    return text.empty() || ops::assembleRange(c,text,1,INT_MAX,bytes,err);
  };
  const int first=p.draft.first,stop=p.draft.stop;
  Pose prev=first?p.original[first-1]:Pose{}, newPrev=prev;
  size_t limit=0;
  if(p.chargeJoin>=int(p.sprites.size()) || p.chargeJoin==0 || p.chargeJoin< -1)
    return fail("Charge path changed. Reopen Pose.");
  for(int i=first;i<=(std::max)(stop,p.chargeJoin);++i) {
    if(i>stop && i!=p.chargeJoin)continue;
    const size_t at=p.sprites[i];
    if(at<limit || at>p.before.size() || p.before.size()-at<40 || !std::binary_search(lines.begin(),lines.end(),at) ||
       ops::rd(p.before.data()+at)!=2 || ops::rd(p.before.data()+at+36)!=p.duration[i])
      return fail("The sprite moved. Reopen Pose.");
    const Pose& current=p.original[i];
    const Pose& next=i>=stop?current:values[i-first];
    unsigned oldMask=0,newMask=0;
    if(i==p.chargeJoin){
      if(at<36 || !std::binary_search(lines.begin(),lines.end(),at-36) ||
         ops::rd(p.before.data()+at-36)!=11 || ops::cstr(p.before.data()+at-32,32)!="atk")
        return fail("Charge target changed. Reopen Pose.");
      for(int k=0;k<i;++k){
        oldMask|=touchedArms(p.original[k]);
        newMask|=touchedArms(k>=first && k<stop ? values[k-first] : p.original[k]);
      }
      if(i>stop)prev=newPrev=p.original[i-1];
    }
    ops::Bytes before,after;
    if(!delta(prev,current,before,oldMask) || !delta(newPrev,next,after,newMask)) return fail("Cannot assemble pose changes.");
    limit=at+40+before.size();
    if(limit>p.before.size() || !std::equal(before.begin(),before.end(),p.before.begin()+at+40) ||
       (limit+4<=p.before.size() && ops::rd(p.before.data()+limit)==rotation && !preservedTrack(p.before,limit)))
      return fail("The original rotations changed. Reopen Pose.");
    if(before!=after){
      if(at==hit.target && hit.at){
        if(hit.bytes && (hit.bytes!=before.size() ||
           !std::equal(before.begin(),before.end(),p.before.begin()+hit.at)))
          return fail("The contact pose changed. Reopen Pose.");
        ch.sp.insert(ch.sp.begin(),{hit.at,hit.bytes,after});
      }
      ch.sp.push_back({at+40,before.size(),std::move(after)});
    }
    prev=current; newPrev=next;
  }
  if(!p.eventReleases.empty()){
    auto updated=p.original;
    std::copy(values.begin(),values.end(),updated.begin()+first);
    ops::Bytes before,after;
    if(!delta(releaseMask(p.original),Pose{},before) || !delta(releaseMask(updated),Pose{},after))
      return fail("Could not build the event reset.");
    for(const size_t at:p.eventReleases){
      if(!p.opening || at<76 || at<limit || at>p.before.size() ||
         !std::binary_search(lines.begin(),lines.end(),at-76) || ops::rd(p.before.data()+at-76)!=11 ||
         !std::binary_search(lines.begin(),lines.end(),at-40) || ops::rd(p.before.data()+at-40)!=2)
        return fail("Event target changed. Recapture the move.");
      if(before.size()>p.before.size()-at || !std::equal(before.begin(),before.end(),p.before.begin()+at))
        return fail("The event reset changed. Recapture the move.");
      if(before!=after)ch.sp.push_back({at,before.size(),after});
      limit=at+before.size();
    }
  }
  ch.done=p.mode==Fit?"Applied sequence.":p.draft.values==Pose{}?"Removed pose.":"Applied pose.";
  return ch;
}
// A native key is shared by every occurrence of the same clip and sample.
// Duration variants with a numeric animation sample share the body track.
// The full sprite string is still used for the script, boxes and capture.
inline std::string bodySprite(std::string name){
  const size_t length=pose_guide::motionName(name).size();
  if(length<name.size()){name.resize(length);return name;}
  // The action can name a duration or collision variant. Only map a
  // numeric sample on a numeric fighter clip. Keep the full script and
  // collision names, including the suffix, everywhere else.
  const size_t tail=name.ends_with("ex2")?3:name.ends_with("_nohasei")?8:0;
  if(tail && name.size()>=tail+8 && name.size()<=tail+10 && name[6]=='_' &&
     name.find_first_not_of("abcdefghijklmnopqrstuvwxyz")==3 &&
     name.find_first_not_of("0123456789",3)==6 &&
     name.find_first_not_of("0123456789",7)==name.size()-tail)
    name.resize(name.size()-tail);
  if(name.ends_with("_short") && name.size()>7){
    size_t end=name.size()-6,sep=name.rfind('_',end-1);
    if(sep!=std::string::npos && sep+1<end && end-sep<=4 &&
       name.find_first_not_of("0123456789",sep+1)==end)name.resize(end);
  }
  return name;
}
inline std::string sampleId(std::string name){
  for(char& c:name)if(c>='A' && c<='Z')c+='a'-'A';
  name=bodySprite(std::move(name));
  auto pos=name.rfind('_');
  if(pos!=std::string::npos && name.find_first_not_of("0123456789",pos+1)==std::string::npos){
    while(pos+2<name.size() && name[pos+1]=='0')name.erase(pos+1,1);
  }
  return name;
}
// On the stock 6H startup the body keeps key 0 through F7. F4 has its
// own script sprite and boxes, but moving key 0 also moves F4 through F7.
// Never reinterpret that label in a different state or edited sequence.
inline bool shared6HStart(const Plan& p){
  if(p.fighter!="RAM" || p.state!="NmlAtk6D" || p.opening || p.sharedStart ||
     p.sprites.size()<5 || p.duration.size()!=p.sprites.size() ||
     p.before.size()<40 || ops::rd(p.before.data())!=0 ||
     ops::cstr(p.before.data()+4,32)!=p.state)return false;
  constexpr const char* name[]={"ram213_00","ram213_00","ram213_00","ram213_01","ram213_02"};
  constexpr int frames[]={1,1,1,4,4};
  for(int i=0;i<5;i++){
    const size_t at=p.sprites[i];
    if(at<36 || at>p.before.size()-40 || (i && at<p.sprites[i-1]+40))return false;
    const auto* row=p.before.data()+at;
    if(ops::rd(row)!=2 || ops::cstr(row+4,32)!=name[i] || ops::rd(row+36)!=frames[i] ||
       p.duration[i]!=frames[i])return false;
  }
  return true;
}
inline std::string bodySample(const Plan& p,std::string name){
  if(p.bodySamples.loaded)return p.bodySamples.resolve(name);
  // Preserve the verified stock fallback when the box file is unavailable.
  if(name=="ram213_01" && shared6HStart(p))return "ram213_00";
  return name;
}
// A conditional can select a different attack before the first sprite.
// An event can also leave a move without passing a scripted rotation reset.
// In either case only offer body keys in the verified first run of sprites.
// Never make the branch linear or infer the timing of a skipped path.
inline bool branchSampleOp(int op){return op==2 || op==1695 || op==2266;}
inline int branchFrame(const Plan& p,int requested){
  if(!p.keysOnly || !inBounds(p) || p.before.size()<40)return -1;
  auto key=[&](const std::string& s){return sampleId(bodySample(p,s));};
  std::map<std::string,int> uses;
  std::vector<std::string> ids;
  for(const auto& s:p.alternateSprites)++uses[key(s)];
  for(auto at:p.sprites){
    if(at>p.before.size()-40 || ops::rd(p.before.data()+at)!=2)return -1;
    ids.push_back(key(ops::cstr(p.before.data()+at+4,32)));
    ++uses[ids.back()];
  }
  int first=0,best=-1;
  for(size_t i=0;i+1<ids.size() && first<360;++i){
    if(p.duration[i]<1 || p.duration[i]>=1000)return -1;
    int stop=(std::min)(360,first+p.duration[i]);
    if(uses.at(ids[i])==1){
      if(first>requested)return best<0?first:best;
      if(requested<stop)return requested;
      best=stop-1;
    }
    first=stop;
  }
  return best;
}
inline Plan inspectAnimation(const SideView& s){
  auto rejected=inspectScriptAnimation(s);
  if(rejected.error.empty() || s.sel_kind || s.object>=0 || !s.sel_off.empty() ||
     s.move_owner.size()!=3 || s.move_owner=="BED" || s.move_owner.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ")!=std::string::npos ||
     s.selected.empty() || s.selected.starts_with("Cmn") || s.selected.starts_with("Event") ||
     holdRoute(s)!=HoldRoute::None)return rejected;
  const auto& rows=s.sel_script;
  const auto& data=s.sel_code;
  const auto& cells=s.sel_frames.cells;
  if(rows.size()<5 || rows.size()>20000 || cells.size()<2 || cells.size()>20000 ||
     data.size()<40 || data.size()>(1u<<20) || rows.front().op!=0 || rows.front().offset!=0 ||
     rows.front().depth!=0 || rows[1].offset!=36 || rows.back().op!=1 || rows.back().depth!=0 ||
     rows.back().offset<0 || size_t(rows.back().offset)+4!=data.size() ||
     ops::rd(data.data())!=0 || ops::cstr(data.data()+4,32)!=s.selected ||
     ops::rd(data.data()+data.size()-4)!=1)return rejected;
  Plan p;
  std::set<std::string> labels,destinations;
  bool cut=false,branched=false,turns=false;
  int elapsed=0;
  for(size_t i=1;i+1<rows.size();++i){
    const auto& r=rows[i];
    if(r.offset<36 || size_t(r.offset)>data.size()-4 || r.offset%4 || rows[i+1].offset<=r.offset ||
       size_t(rows[i+1].offset)>data.size()-4 || r.depth<1 || r.op<=1 ||
       ops::rd(data.data()+r.offset)!=r.op)return rejected;
    const int len=rows[i+1].offset-r.offset;
    const auto* q=data.data()+r.offset;
    if(r.op==2523 || r.op==2559)return rejected;
    if(r.op==rotation){
      if(cut || p.sprites.empty() || r.depth!=1 || len!=64)return rejected;
      turns=true;
    }
    if(r.op==11 || ops::gotoOp(r.op)){
      const int bytes=r.op==13 || r.op==31?56:r.op==24 || r.op==25?44:r.op==35?40:36;
      if(len!=bytes || (r.depth!=1 && r.op!=14 && r.op!=35))return rejected;
      const auto name=ops::cstr(q+ops::labelAt(r.op),32);
      if(name.empty() || name.size()>=32 || (r.op!=35 && name!=r.call))return rejected;
      if(r.op==11){
        if(!labels.insert(name).second)return rejected;
      }else{
        if(p.sprites.empty() && (r.op==12 || r.op==31))return rejected;
        destinations.insert(name);
        branched=true;
      }
      if(!p.sprites.empty())cut=true;
    }
    if(r.op==18 || r.op==20 || r.op==26 || r.op==27 || r.op==28 || r.op==29 || r.op==34){
      if(p.sprites.empty()){
        if(r.depth==1 || r.op==26)return rejected;
      }else cut=true;
    }
    if(!branchSampleOp(r.op))continue;
    if(len!=(r.op==2?40:r.op==1695?44:36))return rejected;
    const auto sprite=ops::cstr(q+4,32);
    if(sprite.empty() || sprite.size()>=32)return rejected;
    if(r.op!=2){p.alternateSprites.push_back(sprite);continue;}
    if(r.depth!=1 || r.sprite!=sprite || r.sprite_time!=ops::rd(q+36))return rejected;
    if(r.sprite_time<=0 || r.sprite_time>=1000)cut=true;
    if(cut){p.alternateSprites.push_back(sprite);continue;}
    const size_t n=p.sprites.size();
    if(n>=cells.size() || cells[n].line!=int(i) || cells[n].sprite!=sprite ||
       cells[n].held || cells[n].dur!=r.sprite_time || cells[n].first!=elapsed)return rejected;
    p.sprites.push_back(size_t(r.offset));p.duration.push_back(r.sprite_time);
    elapsed+=r.sprite_time;
  }
  if(!branched || p.sprites.size()<2 ||
     !std::includes(labels.begin(),labels.end(),destinations.begin(),destinations.end()))return rejected;
  if(!s.sel_frames.bodySamples.loaded){
    rejected.error="Body keys unavailable. Capture this opening with the fighter visible.";
    return rejected;
  }
  p.opening=p.checkedTail=true;
  p.bodySamples=s.sel_frames.bodySamples;
  p.before=data;p.fighter=s.move_owner;p.state=s.selected;p.version=s.move_version;
  // A pure up-front selection may safely keep its upper-body edit local to
  // the script even when an unrelated move uses the same body animation.
  std::vector<size_t> lines;
  lines.reserve(rows.size());
  for(const auto& r:rows)lines.push_back(size_t(r.offset));
  p.branchScript=true;
  if(selectorLayout(p,lines)){
    const int begin=cells.front().line;
    int end=cells[p.sprites.size()-1].line+1;
    while(end<int(rows.size()) && rows[end].op==rotation)++end;
    SideView route;
    route.move_owner=s.move_owner;route.selected=s.selected;route.move_version=s.move_version;
    route.sel_code=data;route.sel_script.assign(rows.begin()+begin,rows.begin()+end);
    route.sel_frames.cells.assign(cells.begin(),cells.begin()+p.sprites.size());
    for(auto& cell:route.sel_frames.cells)cell.line-=begin;
    auto script=inspect(route,0,0);
    if(!script.error.empty() || script.sprites!=p.sprites || script.original.back()!=Pose{})return rejected;
    script.bodySamples=std::move(p.bodySamples);
    script.alternateSprites=std::move(p.alternateSprites);
    script.branchScript=script.opening=script.checkedTail=true;
    return script;
  }
  if(turns)return rejected;
  p.branchScript=false;
  p.keysOnly=true;
  p.original.resize(p.sprites.size());
  if(branchFrame(p,0)<0){
    rejected.error="This opening has no separate animation key. Choose a different move.";
    return rejected;
  }
  return p;
}

// A body sample belongs to the clip. Report a concrete other state
// that names this key, without changing or blocking either move.
struct SampleUse {
  const BodySamples* bodySamples=nullptr;
  std::string owner,current,other;
  std::set<std::string> targets;
  bool visit(const uint8_t* p,int op,int size){
    if(!p || size<4 || !other.empty())return false;
    if(op==0 || op==8 || op==15 || op==77 || op==78){
      current=op==0 && size>=36?ops::cstr(p+4,32):std::string{};
      if(current==owner || current.starts_with("Cmn") || current.starts_with("Event") ||
         current.starts_with("3on3_") || current.size()>=32 ||
         current.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos)
        current.clear();
    }else if(!current.empty() && (op==2 || op==2266) && size>=36){
      auto name=ops::cstr(p+4,32);
      if(!name.empty() && name.size()<32 && targets.count(sampleId(bodySamples?bodySamples->resolve(name):name))){
        other=current;return false;
      }
    }
    return true;
  }
  std::string note()const{
    return other.empty()?std::string{}:" Shared sample. Check "+other+" too.";
  }
};

// Check the byte stream again at Apply/Export. A missing sprite in a UI
// snapshot must not hide a use of this key on an unobserved branch.
inline bool branchLayout(const ops::Ctx& c,const Plan& p){
  if((!p.keysOnly && !p.branchScript) || !p.opening || !p.checkedTail || !inBounds(p) || !p.bodySamples.loaded ||
     p.before.size()<40 || p.before.size()>(1u<<20) || ops::rd(p.before.data())!=0 ||
     ops::cstr(p.before.data()+4,32)!=p.state || !ops::walks(c,p.before) ||
     std::any_of(p.original.begin(),p.original.end(),[](const Pose& x){return x!=Pose{};}))return false;
  size_t visible=0,other=0;
  bool branch=false;
  for(auto at:ops::lineStarts(c,p.before)){
    const auto* q=p.before.data()+at;
    const int op=ops::rd(q);
    if(op==rotation || op==2523 || op==2559 || (op==0 && at) || (op==1 && at+4!=p.before.size()))return false;
    if(ops::gotoOp(op))branch=true;
    if(!branchSampleOp(op))continue;
    if(ops::sizeOf(c,op)!=(op==2?40:op==1695?44:36))return false;
    if(op==2 && visible<p.sprites.size()){
      if(at!=p.sprites[visible] || ops::rd(q+36)!=p.duration[visible])return false;
      ++visible;
    }else{
      if(other>=p.alternateSprites.size() || ops::cstr(q+4,32)!=p.alternateSprites[other])return false;
      ++other;
    }
  }
  return branch && visible==p.sprites.size() && other==p.alternateSprites.size();
}
// Other moves normally get an advisory. For a protected branch, a shared
// key or incomplete walk instead prevents the change, including in routines.
struct BranchUse {
  const SampleUse& keys;
  size_t states=0,owners=0;
  bool inside=false;
  std::string current,other;
  bool uses(const uint8_t* q,int op,int size)const{
    if(!branchSampleOp(op))return false;
    if(!q || size<36 || !keys.bodySamples)return true;
    const auto name=ops::cstr(q+4,32);
    return !name.empty() && keys.targets.count(sampleId(keys.bodySamples->resolve(name)))!=0;
  }
  bool visit(const uint8_t* q,int op,int size){
    if(!q || size<4 || !other.empty())return false;
    if(op==1 || op==16){inside=false;current.clear();return true;}
    if(op==0 || op==15 || op==77 || op==78 || (op==8 && !inside)){
      inside=true;
      current=size>=36?ops::cstr(q+4,32):std::string{};
      if(current.empty())current="another script block";
      if(op==0){
        ++states;
        if(current==keys.owner){++owners;current.clear();}
      }
    }else if(!current.empty() && uses(q,op,size)){other=current;return false;}
    return true;
  }
  bool complete(size_t expected)const{
    return !inside && expected>0 && states==expected && owners==1 && other.empty();
  }
  bool separate(const ops::Ctx& c,const ops::Bytes& bytes)const{
    if(!ops::walks(c,bytes))return false;
    for(const auto at:ops::lineStarts(c,bytes)){
      const auto* q=bytes.data()+at;
      const auto op=ops::rd(q);
      if(uses(q,op,ops::sizeOf(c,op)))return false;
    }
    return true;
  }
};

// Only temporary, paused upper-body poses can mirror the same local
// rotation on both sides of a blend. Never follow the name into another
// asset or imply that the other sprite should change on replay.
inline int pairedSample(const std::string& sprite,const std::string& other) {
  const auto a=bodySprite(sprite),b=bodySprite(other);
  const size_t sep=a.rfind('_');
  if(sep==std::string::npos || sep<4 || sep>24 || b.rfind('_')!=sep ||
     a.compare(0,sep,b,0,sep)!=0 || sampleId(a)==sampleId(b))return -1;
  for(auto* s:{&a,&b})if(s->size()<=sep+1 || s->size()>sep+4 ||
     s->find_first_not_of("0123456789",sep+1)!=std::string::npos)return -1;
  int key=0;
  for(size_t i=sep+1;i<b.size();++i)key=key*10+(b[i]-'0');
  return key;
}

// When a draft includes both sides of a blend, project both edits.
inline void blendTarget(pose_guide::Sample& sample,const std::vector<CellView>& cells,
                        const std::vector<Pose>& rows,int first=0,const BodySamples* keys=nullptr){
  if(!sample.blend.weight || first<0 || size_t(first)>cells.size() || rows.size()>cells.size()-first)return;
  auto key=[&](const std::string& sprite){return sampleId(keys?keys->resolve(sprite):sprite);};
  const auto name=key(sample.blend.next);
  for(size_t i=0;i<rows.size();i++)if(key(cells[first+i].sprite)==name){
    sample.blend.other=rows[i];break;
  }
}

inline std::string checkLegSamples(const Plan& p,const std::vector<Pose>& rows,std::vector<bool>& duplicate){
  if(!inBounds(p) || p.original.size()!=p.sprites.size() ||
     rows.size()!=size_t(p.draft.stop-p.draft.first))return "Stale pose range.";
  duplicate.assign(rows.size(),false);
  std::map<std::string,Pose> seen;
  for(int i=0;i<int(p.sprites.size());++i){
    const auto at=p.sprites[i];
    if(at>p.before.size() || p.before.size()-at<40)return "Stale sprite.";
    auto name=bodySample(p,ops::cstr(p.before.data()+at+4,32));
    Pose legs{};
    const int k=i-p.draft.first;
    const bool inside=k>=0 && k<int(rows.size());
    if(inside)for(int j=p.fighter=="BED" || p.armAnimation || p.keysOnly?0:8;j<count;++j)for(int a=0;a<3;++a)
       legs[j][a]=rows[k][j][a]-p.original[i][j][a];
    if(legs!=Pose{})for(const auto& other:p.alternateSprites){
      if(sampleId(bodySample(p,other))!=sampleId(name))continue;
      if(p.keysOnly || p.branchScript)return name+" is shared with another route or blend. Select a different sprite.";
      if(p.armAnimation && p.opening)
        return name+" also plays outside this opening. Choose a different sprite or turn off Use animation keys to try a script edit.";
      return name+(p.opening?" also appears outside the opening. Choose a different sprite.":" also appears in the alternate startup. Its animation is shared.");
    }
    auto [it,fresh]=seen.emplace(sampleId(name),legs);
    if(!fresh && it->second!=legs){
      if(name=="ram213_00" && shared6HStart(p))return "6H uses one leg pose for F1 through F7. Match all four sprites or start on F8.";
      return name+" repeats in this move. Give each use the same adjustment.";
    }
    if(inside && !fresh)duplicate[k]=true;
  }
  return {};
}
// On Happy Chaos the opening left-arm rotation can be cleared even in
// attacks without HoldGunAtkCheck. A script rotation can also send either
// hand away from its guide on later sprites. Offer a body key explicitly.
inline const char* armKeyAdvice(const Plan& p) {
  if(p.keysOnly)return "A jump can skip the script reset. This opening uses animation keys.";
  if(p.fighter!="BED" && changesForearm(p))
    return "Forearms use animation keys. The existing script and its EX rotations stay intact.";
  const bool summon=p.fighter=="JKO" && p.state=="SummonGhostA";
  if((!summon && p.fighter!="COS") || !inBounds(p) || p.state.empty() || p.state.starts_with("Cmn") ||
     p.state.starts_with("Event") || p.before.size()<40 || ops::rd(p.before.data())!=0 ||
     ops::cstr(p.before.data()+4,32)!=p.state)return nullptr;
  std::vector<Pose> rows;
  if(!preview(p,rows).empty())return nullptr;
  if(decoyNeedsKeys(p,rows.front()))
    return "Decoy resets the left arm and hand on F1-3. Holster the gun before you replay.";
  // In the servant summon, the editor can save script changes but Training
  // does not reliably reload that script until the next launch. Only the
  // measured six-sprite opening is offered as a live animation preview.
  if(summon){
    if(!p.opening || !p.checkedTail || p.sprites.size()!=7 || p.duration.size()!=7 || p.draft.stop>6)return nullptr;
    static constexpr int frames[]={1,1,3,2,2,2,2};
    for(int n=0;n<7;++n){
      const auto at=p.sprites[n];
      if(at<36 || at>p.before.size()-40 || (n && at<p.sprites[n-1]+40) || p.duration[n]!=frames[n])return nullptr;
      const auto* row=p.before.data()+at;
      if(ops::rd(row)!=2 || ops::rd(row+36)!=frames[n] ||
         ops::cstr(row+4,32)!="jko400_0"+std::to_string(n))return nullptr;
    }
  }
  bool hand=false,arm=false;
  for(int n=p.draft.first;n<p.draft.stop;++n){
    const auto off=p.sprites[n];
    if(off<36 || off>p.before.size()-40 || (n && off<=p.sprites[n-1]))return nullptr;
    const auto* row=p.before.data()+off;
    if(ops::rd(row)!=2 || ops::rd(row+36)!=p.duration[n] ||
       !ops::cstr(row+4,32).starts_with(summon?"jko400_":"cos"))return nullptr;
    const auto& wanted=rows[n-p.draft.first];
    auto changed=[&](int j){return wanted[j]!=Angles{} && wanted[j]!=p.original[n][j];};
    if(summon){
      for(int j=0;j<8;++j)if(changed(j))arm=true;
      continue;
    }
    // Ending aim already accepts a script edit on its opening sprite.
    if(n==0 && p.state!="SniperEnd" && changed(4))arm=true;
    if(changed(6) || changed(7))hand=true;
  }
  if(summon)return arm?"Summon can skip script changes in Training. Use animation keys to check the pose on replay.":nullptr;
  if(hand)return "A script edit can turn the hand away from the guide. Check the fingers on replay.";
  return arm?"This move can reset the left arm on its first sprite. Check it on replay.":nullptr;
}
inline std::string armKeyError(const Plan& p){
  if(!p.armAnimation || !armKeyAdvice(p) || !allowsLegs(p) || p.weaponCapture || p.replayCapture ||
     p.separateSmear || p.savedMotion || p.strikeCapture || !p.strikeSprites.empty())
    return "Use an unmodified animation track for this pose.";
  if(std::any_of(p.original.begin(),p.original.end(),[](const auto& v){return v!=Pose{};}))
    return "Undo the existing script pose before using animation keys.";
  if(auto why=validatePose(p);!why.empty())return why;
  std::vector<Pose> rows;
  auto why=preview(p,rows);
  if(!why.empty())return why;
  std::vector<bool> duplicates;
  return checkLegSamples(p,rows,duplicates);
}
// All occurrences of one body sample use the same leg key. Offer an
// explicit way to include them, while leaving recovery and other paths alone.
inline std::vector<int> repeatedCells(const Plan& p,int selected){
  if(!inBounds(p) || !allowsLegs(p) || selected<0 ||
     selected>=int(p.sprites.size())-1)return {};
  auto name=[&](size_t at){
    if(at>p.before.size() || p.before.size()-at<40 || ops::rd(p.before.data()+at)!=2)return std::string();
    return sampleId(bodySample(p,ops::cstr(p.before.data()+at+4,32)));
  };
  const auto sample=name(p.sprites[selected]);
  if(sample.empty())return {};
  for(auto& str:p.alternateSprites)if(sampleId(bodySample(p,str))==sample)return {};
  std::vector<int> indices;
  for(int k=0;k<int(p.sprites.size());k++){
    auto id=name(p.sprites[k]);
    if(id.empty())return {};
    if(id!=sample)continue;
    if(k+1>=int(p.sprites.size()) || (k<p.sharedStart && (!p.splitAttack || k+1>=p.sharedStart)) ||
       (k<p.sharedStart)!=(selected<p.sharedStart))return {};
    for(int j=p.armAnimation?0:p.fighter=="BED"?2:8;j<count;j++)if(p.original[k][j]!=Angles{})return {};
    indices.push_back(k);
  }
  if(indices.size()<2 || indices.back()-indices.front()>=512)return {};
  return indices;
}
// Match detached uses of the same pose without holding the adjustment
// across the intervening sprites. Only run on an explicit user choice.
inline bool matchRepeated(const Plan& p,Plan& out,int& countUsed) {
  if(!inBounds(p) || p.mode!=Hold || p.draft.stop!=p.draft.first+1 ||
     p.editing>=0 || !validatePose(p).empty())return false;
  const auto cells=repeatedCells(p,p.draft.first);
  if(cells.empty())return false;
  const int limb=p.armAnimation?0:p.fighter=="BED"?2:8;
  // Only the animation key repeats. An arm edit kept in the fighter
  // script must stay on the sprite the user selected.
  if(limb==8 && std::equal(p.draft.values.begin()+8,p.draft.values.end(),
                          p.original[p.draft.first].begin()+8))return false;
  if(limb==2)for(int j=0;j<limb;++j)
    if(p.original[p.draft.first][j]!=p.draft.values[j])return false;
  Plan candidate=p;candidate.mode=Fit;candidate.clip={};
  candidate.draft.first=cells.front();candidate.draft.stop=cells.back()+1;
  for(int i=cells.front();i<=cells.back();i++){
    auto next=p.original[i];
    if(i==p.draft.first)next=p.draft.values;
    else if(std::binary_search(cells.begin(),cells.end(),i))
      for(int j=limb;j<count;j++)next[j]=p.draft.values[j];
    candidate.clip.steps.push_back({next,p.duration[i]});
  }
  std::vector<Pose> rows;std::vector<bool> duplicates;
  if(!validatePose(candidate).empty() || !preview(candidate,rows).empty() ||
     !checkLegSamples(candidate,rows,duplicates).empty())return false;
  if(candidate.armAnimation && !armKeyError(candidate).empty())return false;
  countUsed=int(cells.size());out=std::move(candidate);return true;
}
// A machine pose is an animation-only export. Avoid catching a repeated
// release sample when an earlier unique sprite in the opening is available.
inline int openingFrame(const Plan& p,int frame){
  if(!p.opening || p.duration.size()<2 || p.duration.size()!=p.sprites.size())return frame;
  if(p.keysOnly)return branchFrame(p,frame);
  int total=0,k=0;
  for(int i=0;i+1<int(p.duration.size());++i){
    if(p.duration[i]<1 || p.duration[i]>=1000)return frame;
    if(total<=frame)k=i;
    total+=p.duration[i];
  }
  frame=(std::min)(frame,total-1);
  if(p.fighter!="BED" || !p.checkedTail || !inBounds(p))return frame;
  int start=0;
  for(int i=0;i<k;i++)start+=p.duration[i];
  for(int i=k;i>=0;i--){
    Plan trial=p;trial.draft={i,i+1,p.original[i]};trial.mode=Hold;
    if(i!=k)start-=p.duration[i];
    trial.draft.values[4][0]=1;
    std::vector<Pose> rows;std::vector<bool> dup;
    if(preview(trial,rows).empty() && checkLegSamples(trial,rows,dup).empty())
      return i==k?frame:start+p.duration[i]-1;
  }
  return frame;
}

// Keep the upper half in the fighter state. The asset writer can only
// change per-sprite rotation keys and many clavicles have a single key.
inline std::string upperOverlay(const ops::Ctx& c,const Plan& p,const std::vector<Pose>& rows,ops::Bytes& output){
  output.clear();
  if(!inBounds(p) || !allowsLegs(p) || rows.size()!=size_t(p.draft.stop-p.draft.first))return "Pose range changed.";
  if(changesForearm(p,rows))return "Use animation keys to include the forearms.";
  bool upper=false,lower=false;
  Plan split=p;split.mode=Fit;split.clip={};
  for(int i=p.draft.first;i<p.draft.stop;i++){
    auto value=rows[i-p.draft.first];
    for(int j=0;j<count;j++){
      if(value[j]!=p.original[i][j])(pose_guide::isLeg(j)?lower:upper)=true;
      if(pose_guide::isLeg(j))value[j]=p.original[i][j];
    }
    split.clip.steps.push_back({value,p.duration[i]});
  }
  if(p.opening && (upper || p.weaponCapture))return "Export leg keys alone for this opening.";
  if(!lower && !p.weaponCapture)return "No leg edits to bake.";
  if(!upper){
    // A leg-only draft may follow an applied arm pose. The weapon track
    // depends on that earlier pose, so carry its script into the package.
    // The writer still checks upperOnly against the mounted source.
    if(p.weaponCapture && lower){
      for(const auto& pose:p.original)for(int j=1;j<8;++j)
        if(pose[j]!=Angles{}){output=p.before;return {};}
    }
    return {};
  }
  auto change=edit(c,split);
  if(!change.err.empty())return change.err;
  if(change.sp.empty())return "Upper body changes could not be isolated.";
  auto result=ops::applied(p.before,change.sp);
  if(result.empty() || result==p.before || result.size()>(1u<<20) || !ops::walks(c,result))
    return "Upper body changes could not be verified.";
  output=std::move(result);return {};
}
// A project imports an animation's fighter script only when the supplied
// state is the original plus ordered, balanced upper-body rotations.
inline bool upperOnly(const ops::Ctx& c,const ops::Bytes& current,const ops::Bytes& after){
  if(current.size()<40 || current.size()>=after.size() || after.size()>(1u<<20) ||
     ops::rd(current.data())!=0 || ops::rd(current.data()+current.size()-4)!=1 ||
     !ops::walks(c,current) || !ops::walks(c,after))return false;
  size_t at=0;
  const auto hit=hitMirror(after,ops::lineStarts(c,after));
  unsigned touched=0,required=0;
  bool checkHold=false,joined=false;
  const bool testament=ops::cstr(current.data()+4,32).starts_with("TST_");
  Pose active{};
  for(auto pos:ops::lineStarts(c,current)){
    const int op=ops::rd(current.data()+pos),size=ops::sizeOf(c,op);
    if((op==rotation && !preservedTrack(current,pos)) || size<4 || pos+size>current.size() || at+size>after.size() ||
      !std::equal(current.begin()+pos,current.begin()+pos+size,after.begin()+at))return false;
    at+=size;
    if(testament && op==75 && size==68 && ops::cstr(current.data()+pos+4,32)=="GraveRiperHoldCheck")checkHold=true;
    if(op==11 && checkHold && size==36 && ops::cstr(current.data()+pos+4,32)=="atk"){
      if(joined || at+40>after.size() || ops::rd(after.data()+at)!=2)return false;
      joined=true;required=touched;
    }
    if(op==2266 && hit.at==at)at+=hit.bytes;
    if(op!=2)continue;
    int prev=-1;
    while(at+4<=after.size() && ops::rd(after.data()+at)==rotation){
      if(preservedTrack(after,at))break; // checked byte for byte by the outer loop
      if(at+64>after.size() || ops::sizeOf(c,rotation)!=64)return false;
      auto ptr=after.data()+at;
      int j=0;while(j<8 && ops::cstr(ptr+4,32)!=bones[j])++j;
      if(j>=8 || j<=prev)return false;
      prev=j;
      Angles v{};
      for(int axis=0;axis<3;++axis){
        int a=ops::rd(ptr+36+4*axis);
        if(a%1000 || a< -90000 || a>90000)return false;
        v[axis]=a/1000;
      }
      if(active[j]==v && !(required&(1u<<j)))return false;
      required&=~(1u<<j);touched|=1u<<j;
      std::string text="boneRotation: s32'"+std::string(bones[j])+"'";
      for(int a:v)text+=", "+std::to_string(a*1000);
      ops::Bytes check;std::string why;
      if(!ops::assembleRange(c,text+", 0, (ACTV_NOT_ACTIVE), 0, 0\n",1,INT_MAX,check,why) ||
         check.size()!=64 || !std::equal(check.begin(),check.end(),ptr))return false;
      active[j]=v;at+=64;
    }
    if(required)return false;
  }
  return (!checkHold || joined) && at==after.size() && active==Pose{};
}

inline bool legs(const Plan& p) {
  std::vector<Pose> rows;
  if(!preview(p,rows).empty()) return false;
  for(size_t i=0;i<rows.size();++i)
    for(int j=8;j<pose_guide::legEnd;++j) if(rows[i][j]!=p.original[p.draft.first+i][j]) return true;
  return false;
}
inline bool hasPunchSmear(const Plan& p) { return p.fighter=="KAO" && p.state=="NmlAtk5A"; }
int onFrame(unsigned capture,int frame,const Pose& base,const Pose& value);
bool testingLeg();
void undoLeg();
void saveLegPreview(unsigned capture);
inline bool changesUpper(const Plan& p){
  std::vector<Pose> rows;
  if(!preview(p,rows).empty())return true;
  for(size_t i=0;i<rows.size();++i)for(int j=0;j<count;j++)
    if(!pose_guide::isLeg(j) && rows[i][j]!=p.original[p.draft.first+i][j])return true;
  return false;
}
void tryLeg(int side,Plan p,int frame);
bool replayingWeapon();
void stopWeapon();
void exportMotion(int side,Plan p,unsigned id,bool saved,bool replay=false);
int smearMode(unsigned id,int set=-1);
int gripMode(unsigned id,const std::string& sprite,int set=-1);
int gripStatus();
std::vector<std::string> weaponParts(unsigned id,const std::string& sprite);
// During Ky's Dust finisher, a hit can put the body on the second
// sprite while the arm rotation still comes from the first. Never modify
// effect events to work around it. Offer the two-sprite hold only when
// the captured frame actually skipped ahead on that route.
inline bool impactSample(const SideView& s){
  return s.earlyContact && s.move_owner=="KYK" && s.state=="DustFinish" &&
         s.selected==s.state && s.object<0 && s.sprite=="kyk404_08";
}
inline int impactHold(const Plan& p,const pose_guide::History& h){
  if(p.fighter!="KYK" || p.state!="DustFinish" || h.fighter!=p.fighter || h.move!=p.state ||
     !p.error.empty() || !inBounds(p) || !changesUpper(p) || legs(p))return -1;
  std::vector<Pose> rows;
  if(!preview(p,rows).empty())return -1;
  auto name=[&](int k,const char* sample){
    if(k<0 || k>=int(p.sprites.size()))return false;
    const auto at=p.sprites[k];
    return at<=p.before.size() && p.before.size()-at>=40 &&
      ops::rd(p.before.data()+at)==2 && ops::cstr(p.before.data()+at+4,32)==sample;
  };
  int first=0;
  for(int i=0;i<p.draft.stop;++i){
    if(p.duration[i]<=0 || p.duration[i]>360 || first>359)return -1;
    if(i>=p.draft.first && name(i,"kyk404_08") && name(i-1,"kyk404_07")){
      const auto& sample=h.frames[first];
      if(!sample || sample->provisional || !sample->earlyImpact || sample->frame!=first ||
         sample->sprite!="kyk404_08")return -1;
      const int at=i-p.draft.first;
      const auto& lead=at>0 ? rows[at-1] : p.original[i-1];
      for(int j=0;j<count;++j)if(!pose_guide::isLeg(j) && lead[j]!=rows[at][j])return i;
    }
    first+=p.duration[i];
  }
  return -1;
}
inline bool canIncludeHit(const Plan& p,int i){
  return i>0 && inBounds(p) && p.draft.first==i && p.draft.stop==i+1 &&
         p.original[i-1]==p.original[i] && p.editing<0;
}

void apply(int side,Plan p,bool alignOnly=false);
}
