#pragma once

// A small, declarative Training profile. Identifiers are matched to the
// editor's own captured rows. No object paths, scripts or texture files
// are accepted from a profile.
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace dead_spike {
using RGB = std::array<float,3>;
using Colors = std::map<std::string,RGB>;
struct Profile { std::string slot; Colors rows; };
constexpr std::size_t max_bytes = 32 * 1024, max_rows = 256;
inline constexpr std::string_view prefix = "/Game/Chara/KAO/Common/Effect/Particles/KAO_PTC01/";
inline constexpr std::string_view emitters[] = {
  "kao_409_deadspike_1st", "kao_409_deadspike_atk", "kao_409_deadspike_atk_EH",
  "kao_409_deadspike_atk_dust", "kao_409_deadspike_del", "kao_409_deadspike_del2",
  "kao_409_deadspike_del2_EH", "kao_409_deadspike_del_EH", "kao_409_n01", "kao_409_n02",
  "kao_409_n03", "kao_409_n04", "kao_409_start"
};
inline constexpr std::string_view materials[] = {
  "MI_kao_409start", "MI_kao_deadspike01", "MI_kao_deadspike01_ma", "MI_kao_deadspike01_mask",
  "MI_kao_deadspike02", "MI_kao_deadspike04", "MI_kao_deadspike_eye", "MI_kao_deadspike_kido",
  "MI_kao_deadspike_teeth", "MI_kao_deadspike_teeth_ol"
};
inline constexpr std::string_view params[] = {"@MasterColor","@MulColor","@EdgeColor","@distortion_tile","@tex:base_tex"};
template <std::size_t N>
inline bool has(const std::string_view (&names)[N],std::string_view value) {
  return std::find(names,names+N,value)!=names+N;
}
inline bool validSlot(std::string_view slot) {
  return slot.size()==11 && slot.starts_with("KAO/Color") &&
         slot[9]>='0' && slot[9]<='9' && slot[10]>='0' && slot[10]<='9' && slot.substr(9)!="00";
}
inline bool validRGB(const RGB& rgb) {
  return std::all_of(rgb.begin(),rgb.end(),[](float x){ return std::isfinite(x) && x>=0.f && x<=1.f; });
}
template <class T>
inline bool number(std::string_view s,T& n) {
  if (s.empty() || s.size()>24) return false;
  const auto read = std::from_chars(s.data(),s.data()+s.size(),n);
  return read.ec==std::errc{} && read.ptr==s.data()+s.size();
}
inline bool validPair(std::string_view name,std::string_view param) {
  if (param.starts_with("@")) return has(materials,name) && has(params,param);
  int index = -1;
  return has(emitters,name) && number(param,index) && index>=0 && index<6400 && index%100<64 &&
         std::to_string(index)==param;
}
inline std::string asset(std::string_view name,bool material) {
  return std::string(prefix)+(material?"MatInst/":"PTC/")+std::string(name)+"."+std::string(name);
}
inline bool particle(std::string_view object) {
  if (!object.starts_with(prefix)) return false;
  const auto dot = object.rfind('.');
  if (dot==std::string_view::npos) return false;
  const auto name=object.substr(dot+1);
  return has(emitters,name) && object==asset(name,false);
}
inline std::string rowID(std::string_view key) {
  if (!key.starts_with(prefix)) return {};
  const auto dot=key.find('.'),tab=key.find('\t');
  if (dot==std::string_view::npos || tab==std::string_view::npos || tab<=dot+1) return {};
  const auto name=key.substr(dot+1,tab-dot-1), param=key.substr(tab+1);
  if (!validPair(name,param) || key.substr(0,tab)!=asset(name,param.starts_with("@"))) return {};
  return std::string(key.substr(dot+1));
}
inline std::size_t count(const Colors& saved) {
  return std::count_if(saved.begin(),saved.end(),[](auto& row){ return !rowID(row.first).empty(); });
}
inline bool encode(std::string_view slot,const Colors& saved,std::string& text) {
  text.clear();
  if (!validSlot(slot)) return false;
  std::string body;
  std::size_t n=0;
  for (const auto& [key,color]:saved) {
    const auto id=rowID(key);
    if (id.empty()) continue;
    if (++n>max_rows || !validRGB(color)) return false;
    body+=id;
    for (std::size_t i=0;i<3;++i) {
      char v[48];
      const auto end=std::to_chars(v,v+sizeof(v),color[i]);
      if (end.ec!=std::errc{}) return false;
      body+=i?' ':'\t';
      body.append(v,end.ptr);
    }
    body+='\n';
  }
  if (!n) return false;
  auto result="SLFX/1\tDeadSpike\t"+std::string(slot)+"\t"+std::to_string(n)+"\n"+body;
  if (result.size()>max_bytes) return false;
  text=std::move(result);
  return true;
}
inline bool take(std::string_view& s,char delim,std::string_view& field) {
  const auto at=s.find(delim);
  if (at==std::string_view::npos || !at) return false;
  field=s.substr(0,at);
  s.remove_prefix(at+1);
  if (delim=='\n' && field.ends_with('\r')) field.remove_suffix(1);
  return !field.empty();
}
inline bool parse(std::string_view data,Profile& out) {
  if (data.empty() || data.size()>max_bytes) return false;
  std::string_view head,format,move,slot;
  std::size_t size=0;
  if (!take(data,'\n',head) || !take(head,'\t',format) || format!="SLFX/1" ||
      !take(head,'\t',move) || move!="DeadSpike" || !take(head,'\t',slot) ||
      !validSlot(slot) || !number(head,size) || size==0 || size>max_rows) return false;
  Profile next;
  next.slot=slot;
  for (std::size_t i=0;i<size;++i) {
    std::string_view line,name,param,r,g;
    RGB rgb{};
    if (!take(data,'\n',line) || line.size()>152 || !take(line,'\t',name) || !take(line,'\t',param) ||
        !validPair(name,param) || !take(line,' ',r) || !take(line,' ',g) ||
        !number(r,rgb[0]) || !number(g,rgb[1]) || !number(line,rgb[2]) || !validRGB(rgb)) return false;
    auto key=asset(name,param.starts_with("@"))+"\t"+std::string(param);
    if (!next.rows.emplace(std::move(key),rgb).second) return false;
  }
  if (!data.empty()) return false;
  out=std::move(next);
  return true;
}

// The reference is shared even when the other player's color differs.
// Never guess which fighter spawned a free-moving object in a mirror.
inline int sideFor(std::string_view local,std::string_view opponent,int localSide) {
  if (local.size()!=3 || opponent.size()!=3 || localSide<0 || localSide>1 ||
      (local=="KAO")== (opponent=="KAO")) return -1;
  return local=="KAO"?localSide:1-localSide;
}
struct Context {
  const void* fight=nullptr;
  const void* pawn=nullptr;
  std::string slot;
  int side=-1,project=-1;
  friend bool operator==(const Context&,const Context&)=default;
  bool allows(const Profile& profile) const {
    return fight && pawn && (side==0 || side==1) && project>=0 && validSlot(slot) &&
           slot==profile.slot && !profile.rows.empty();
  }
};
}
