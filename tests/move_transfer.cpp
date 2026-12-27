#include "move_transfer.h"
#include <cassert>
#include <iostream>
using namespace box_editor;
using namespace box_editor::transfer;
static SideView fixture(std::string fighter,std::string name,int d,int l,int rate) {
  SideView s;
  s.move_owner=fighter; s.move_version=0; s.selected=name;
  auto& sc=s.sel_script;auto& b=s.sel_code;auto& f=s.sel_frames;
  auto line=[&](int op,int size)->InstrView& {
    auto &i=sc.emplace_back();i.offset=int(b.size());i.op=op;
    b.resize(b.size()+size);memcpy(b.data()+i.offset,&op,4);return i;
  };
  line(0,36);memcpy(b.data()+4,name.c_str(),name.size()+1);
  auto& level=line(17,36);level.call="cmn_AtkLv"+std::to_string(l);
  memcpy(b.data()+level.offset+4,level.call.c_str(),11);f.levels.push_back({1,l,""});
  auto& damage=line(133,8);damage.name="damage";damage.argv.push_back({0,4,d,true});memcpy(b.data()+damage.offset+4,&d,4);
  for(int phase : {0,0,1,3,3,3,4}) {
    auto& i=line(2,40);i.sprite_time=rate;
    memcpy(b.data()+i.offset+4,fighter.c_str(),fighter.size()+1);memcpy(b.data()+i.offset+36,&rate,4);
    CellView a; a.line=int(sc.size())-1;a.dur=rate;a.phase=phase;f.cells.push_back(a);
  }
  line(1,4);f.startup=rate*2+1;f.active=rate;f.recovery=rate*3;
  return s;
}
int main(){
  auto a=fixture("a","NmlAtk5D",44,3,3),b=fixture("b","NmlAtk5A",18,1,2);
  auto x=capture(a),y=capture(b);
  assert(options(x,y)==31);assert(!make(x,y,Entire).mask);
  const auto mixed=make(x,y,31);
  auto expected=fixture("b","NmlAtk5A",44,3,3);
  auto end=y.phase[2].offsets.back()+40;
  assert(std::equal(mixed.after.begin(),mixed.after.begin()+end,expected.sel_code.begin()));
  assert(std::equal(mixed.after.begin()+end,mixed.after.end(),b.sel_code.begin()+end));
  assert(mixed.before==b.sel_code && a.sel_code==x.code);
  b.move_owner="a"; y=capture(b); assert(options(x,y)==63);
  auto all=make(x,y,Entire);assert(all.mask==Entire && !make(x,y,Entire|Damage).mask);
  assert(!memcmp(all.after.data(),y.code.data(),36));
  assert(std::equal(all.after.begin()+36,all.after.end(),x.code.begin()+36));
  b.move_version=1;assert(!(options(x,capture(b))&Entire));
  b.sel_frames.linear=false;assert(options(x,capture(b))==24);
  b.sel_script[2].argv[0].kind=1;b.sel_script[2].argv[0].tag=2;assert(options(x,capture(b))==16);
  b.sel_frames.levels[0].event="HIT";assert(!options(x,capture(b)));
  b.sel_code.pop_back();assert(!capture(b).valid());
  assert(!options(x,x));
  for(int t=1;t<=998;++t){
    auto dest=capture(fixture("b","X",90,4,t));
    for(int frames:{1,2,3,5,17,37,999,1817,2996,3000}){
      auto donor=x;donor.phase[2].frames=frames;
      auto z=make(donor,dest,Recovery);
      if(frames<3 || frames>2997 || frames==t*3){assert(!z.mask);continue;}
      assert(z.mask);int n=0;
      for(auto at:dest.phase[2].offsets){int d=ops::rd(z.after.data()+at+36);assert(d>=1&&d<1000);n+=d;}
      assert(n==frames);
    }
  }
  std::cout<<"Move previews, pose preservation, script replacement, mismatch guards and 9980 timing cases passed.\n";
}
