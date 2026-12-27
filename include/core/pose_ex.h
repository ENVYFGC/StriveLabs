#pragma once
#include "box_editor.h"
#include <array>
#include <string_view>

// Target names come from the 5.05 default body graphs. A channel is keyed
// by fighter AND property. For example, Lucy's ex0 targets three different
// bones. A script may also drive a rig other than the default body.
namespace box_editor::pose::ex {
inline constexpr int positionOp=2523,rotationOp=2524,scaleOp=2559;
inline constexpr const char* command(int op) {
  return op==rotationOp?"boneRotation":op==positionOp?"bonePosition":op==scaleOp?"boneScale":nullptr;
}
inline constexpr const char* property(int op) {
  return op==rotationOp?"Rotation":op==positionOp?"Position":op==scaleOp?"Scale":"Unknown";
}
struct Binding {
  std::string_view fighter,track,bone;
  const char* label;
  int op=rotationOp;
};
inline constexpr Binding channels[]={
  {"ABA","ex0","G_pelvis","Pelvis"},
  {"COS","ex0","G_waist","Waist"},
  {"COS","ex1","G_stomach","Stomach"},
  {"COS","ex2","G_chest","Chest"},
  {"KAO","ex0","G_lowarm_L","Left forearm"},
  {"KAO","ex1","G_lowarm_R","Right forearm"},
  {"KYK","ex1","G_grip_R","Right grip"},
  {"LUC","ex0","G_lowarm_L","Left forearm"},
  {"LUC","ex1","G_lowarm_R","Right forearm"},
  {"NAG","ex1","G_grip_R","Right grip"},
  {"SLY","ex0","G_lowarm_L","Left forearm"},
  {"UNI","ex0","G_Cos_jacket_base","Jacket base"},
  {"VEN","ex0","G_neck","Neck"},
  {"COS","LowArm_L","G_lowarm_L","Left forearm"},
  {"LUC","ex0","G_pelvis","Pelvis",positionOp},
  {"UNI","ex0","G_Cos_jacket_base","Jacket base",positionOp},
  {"VEN","ex0","G_neck","Neck",positionOp},
  {"BGT","ex0","G_cloth_siwaAR_M","Cloth",scaleOp},
  {"COS","ex0","G_stomach_def + G_chest_def","Stomach and chest",scaleOp},
  {"COS","ex3","G_lowarm_L","Left forearm",scaleOp},
  {"COS","ex4","G_uparm_L","Left upper arm",scaleOp},
  {"LUC","ex0","G_thigh_L","Left thigh",scaleOp},
  {"UNI","ex0","G_Cos_jacket_base","Jacket base",scaleOp}
};
inline constexpr const Binding* binding(std::string_view fighter,std::string_view track,int op=rotationOp){
  for(const auto& b:channels)if(b.fighter==fighter && b.track==track && b.op==op)return &b;
  return nullptr;
}
inline const char* forearmName(std::string_view fighter,bool right){
  const auto bone=right?"G_lowarm_R":"G_lowarm_L";
  for(const auto& b:channels)if(b.fighter==fighter && b.op==rotationOp && b.bone==bone && b.track.starts_with("ex"))
    return right?"Right forearm (ex1)":"Left forearm (ex0)";
  return right?"Right forearm":"Left forearm";
}
using Values=std::array<int,3>; // BBScript integers. Angles use millidegrees and 1000 is normal scale.
using Angles=Values;
struct Key {
  const Binding* channel=nullptr;
  size_t at=0;
  std::string sprite;
  Values value{};
  int time=0;
  int op=rotationOp;
  std::string track;
  explicit operator bool()const{return !track.empty();}
  std::string name()const{return channel?std::string(channel->label)+" ("+track+")":track;}
};
inline bool valid(const Values& values,int op=rotationOp){
  if(!command(op))return false;
  const int lo=op==scaleOp?0:op==positionOp?-150000:-360000;
  const int hi=op==scaleOp?3000:op==positionOp?150000:360000;
  return std::all_of(values.begin(),values.end(),[=](int a){return a>=lo && a<=hi;});
}
inline bool trackName(std::string_view name,int op){
  if(op==rotationOp && name=="LowArm_L")return true;
  return name.size()>=3 && name.size()<32 && name.starts_with("ex") &&
    name.find_first_not_of("0123456789",2)==std::string_view::npos;
}
inline std::string unitName(const uint8_t* p,int op){
  return ops::cstr(p+4,32)+(op==77?" (pre)":op==78?" (post)":"");
}
// The pak writer accepts regular states and standalone fighter routines.
// Pre/post callbacks have a distinct header and remain inspectable only.
inline bool editableUnit(const ops::Bytes& code){
  return code.size()>=40 && (ops::rd(code.data())==0 || ops::rd(code.data())==15);
}
inline std::string describe(std::string_view fighter,const ExScript& row){
  std::string text=row.routine?"Routine":"Move";
  for(const auto& [op,name]:row.tracks){
    text+="  /  "+name+" "+property(op);
    if(const auto* target=binding(fighter,name,op))text+=" ("+std::string(target->label)+")";
  }
  return text;
}
inline std::string summary(const ExScript& row){
  std::string text=row.routine?"Routine   ":"Move   ";
  bool first=true;
  for(auto it=row.tracks.begin();it!=row.tracks.end();++it){
    if(std::any_of(row.tracks.begin(),it,[&](const auto& pair){return pair.second==it->second;}))continue;
    if(!first)text+=", ";
    text+=it->second;first=false;
  }
  return text;
}
// Called by the existing bounded script walk once when a fighter is loaded.
// Keep only complete entries and one item per property on each channel.
struct Index {
  ExDirectory files;
  const uint8_t* start=nullptr;
  int first=0;
  ExScript current;
  void observe(const uint8_t* p,int op,int size){
    if(ops::unitBegin(op)){
      first=op;start=size==36?p:nullptr;current={};return;
    }
    if(!start)return;
    if(ops::unitEnd(op)){
      if(!current.tracks.empty() && (op==1)==(first==0) && files.size()<8192)
        files.push_back(std::move(current));
      start=nullptr;return;
    }
    if(!command(op) || size!=64 || current.tracks.size()>=128)return;
    auto track=ops::cstr(p+4,32);
    if(!trackName(track,op))return;
    if(current.tracks.empty()){
      current.name=unitName(start,first);current.routine=first!=0;
      if(current.name.empty()){start=nullptr;return;}
    }
    auto item=std::make_pair(op,std::move(track));
    if(std::find(current.tracks.begin(),current.tracks.end(),item)==current.tracks.end())
      current.tracks.push_back(std::move(item));
  }
};
inline Key commandAt(std::string_view owner,const ops::Bytes& data,size_t at){
  if(at<36 || at>data.size() || data.size()-at<64)return {};
  const auto* row=data.data()+at;
  const int op=ops::rd(row);
  if(!command(op))return {};
  auto track=ops::cstr(row+4,32);
  if(!trackName(track,op))return {};
  Key key{binding(owner,track,op),at};
  key.track=std::move(track);
  key.op=op;
  for(int k=0;k<3;++k)key.value[k]=ops::rd(row+36+4*k);
  key.time=ops::rd(row+48);
  return valid(key.value,op)?key:Key{};
}
// A rotation-only reader for callers that specifically expect an angle.
inline Key keyAt(std::string_view owner,const ops::Bytes& data,size_t at){
  auto key=commandAt(owner,data,at);
  return key.op==rotationOp?key:Key{};
}
// Read only commands identified by the current instruction table. A string
// matching "ex0" inside another command is never a pose control.
inline std::vector<Key> controls(const SideView& view){
  std::vector<Key> result;
  if((view.sel_kind!=0 && view.sel_kind!=1) || view.selected.empty() || view.move_owner.empty() || view.move_version<0 ||
     view.sel_code.size()<40 || view.sel_code.size()>(1u<<20))return result;
  const int first=ops::rd(view.sel_code.data());
  if(!ops::unitBegin(first) || ((first!=0)!=(view.sel_kind==1)) || unitName(view.sel_code.data(),first)!=view.selected ||
     ops::rd(view.sel_code.data()+view.sel_code.size()-4)!=(first?16:1))return result;
  std::string sprite;
  for(const auto& row:view.sel_script){
    if(row.op==2)sprite=row.sprite;
    if(!command(row.op) || row.offset<0)continue;
    auto key=commandAt(view.move_owner,view.sel_code,size_t(row.offset));
    if(!key || row.op!=key.op)continue;
    key.sprite=sprite;
    result.push_back(std::move(key));
  }
  return result;
}
struct Request {
  std::string fighter,state;
  int version=-1;
  ops::Bytes before;
  size_t at=0;
  Values angles{}; // Existing request field. Units depend on op.
  int op=rotationOp;
};
// Re-check the identity and complete move or routine on the game thread before writing.
// One equal-size splice keeps all three values in a single undo step. The
// channel, interpolation, activity, event blocks and sprite timing stay intact.
inline ops::Change edit(const ops::Ctx& c,const Request& r,std::string_view fighter,
                        std::string_view state,int version,const ops::Bytes& bytes){
  auto fail=[](const char* why){ops::Change out;out.err=why;return out;};
  if(r.fighter!=fighter || fighter.empty() || r.state!=state || state.empty() || version<0 ||
     r.version!=version || r.before!=bytes || bytes.size()<40 || bytes.size()>(1u<<20))
    return fail("The script changed. Reopen its EX channels.");
  const int first=ops::rd(bytes.data());
  if(!editableUnit(bytes) || ops::sizeOf(c,first)!=36 || unitName(bytes.data(),first)!=state ||
     !valid(r.angles,r.op) || ops::sizeOf(c,r.op)!=64 || ops::nameOf(c,r.op)!=command(r.op))
    return fail("Cannot verify this EX command. Check the values and instruction database.");
  const auto key=commandAt(fighter,bytes,r.at);
  if(!key || key.op!=r.op)return fail("This script has no matching EX command here.");
  const auto lines=ops::lineStarts(c,bytes);
  const auto it=std::lower_bound(lines.begin(),lines.end(),r.at);
  if(it==lines.end() || *it!=r.at || it+1==lines.end() || *(it+1)!=r.at+64 ||
     lines.back()!=bytes.size()-4 || ops::rd(bytes.data()+lines.back())!=(first?16:1))
    return fail("The EX command is outside a complete script.");
  for(size_t p:lines){
    const int op=ops::rd(bytes.data()+p);
    if((p && ops::unitBegin(op)) || (p!=lines.back() && ops::unitEnd(op)))
      return fail("The EX command crosses a script boundary.");
  }
  if(key.value==r.angles)return fail("These values already match.");
  ops::Bytes line(bytes.begin()+r.at,bytes.begin()+r.at+64);
  for(int k=0;k<3;++k)ops::wr(line.data()+36+4*k,r.angles[k]);
  ops::Change out;
  out.sp.push_back({r.at,64,std::move(line)});
  out.done=key.name()+" / "+property(key.op)+" updated. "+(first?"Replay the routine's setup.":"Repeat the move to see it.");
  return out;
}
void apply(int side,const SideView& view,const Key& key,const Values& values);
}
