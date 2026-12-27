#pragma once
#include "animation_workspace.h"
#include <cassert>
#include <iostream>
using namespace box_editor;
namespace po=box_editor::pose;
namespace aw=animation_workspace;
namespace pg=pose_guide;
using Choice=po::DecoyChoice;

static ops::Bytes bytes(const char* path){
  std::ifstream f(path,std::ios::binary);assert(f);
  return {(std::istreambuf_iterator<char>(f)),{}};
}
static ops::Bytes savedMove(const ops::Ctx& c,const ops::Bytes& file,const std::string& move){
  assert(file.size()>60);
  const auto count=ops::rd(file.data()+52);assert(count>0 && count<=10000);
  assert(56+36*size_t(count)<file.size());
  for(int i=0;i<count;++i){
    const auto* entry=file.data()+56+36*i;
    if(ops::cstr(entry,32)!=move)continue;
    auto start=size_t(56+36*count+ops::rd(entry+32)),at=start;
    while(at<file.size()-4){
      const int op=ops::rd(file.data()+at),n=ops::sizeOf(c,op);
      assert(n>=4 && size_t(n)<=file.size()-at);
      at+=n;
      if(op==1)return {file.begin()+start,file.begin()+at};
    }
  }
  assert(false);return {};
}
static ops::Bytes decoy(const ops::Ctx& c,const ops::Bytes& file){return savedMove(c,file,"Decoy");}
static SideView view(const ops::Ctx& c,const ops::Bytes& script,int f){
  SideView s;
  s.present=true;s.move_owner=s.chr="COS";s.selected=s.state="Decoy";s.sel_code=script;
  auto& strip=s.sel_frames;strip.linear=false;strip.now=f;
  int depth=0;
  for(size_t at:ops::lineStarts(c,script)){
    const auto* ptr=script.data()+at;
    InstrView r;r.op=ops::rd(ptr);r.offset=int(at);
    const int change=ops::blockOf(c,r.op);
    if(change<0)--depth;
    r.depth=depth;
    if(change>0)++depth;
    if(r.op==11 || r.op==14 || r.op==17 || r.op==75)r.call=ops::cstr(ptr+4,32);
    if(r.op==2){
      auto& cell=strip.cells.emplace_back();
      cell.sprite=r.sprite=ops::cstr(ptr+4,32);cell.dur=ops::rd(ptr+36);
      cell.line=int(s.sel_script.size());cell.first=strip.total;strip.total+=cell.dur;
      if(f>=cell.first && f<strip.total)s.sprite=cell.sprite;
    }
    s.sel_script.push_back(std::move(r));
  }
  assert(depth==0 && !s.sprite.empty());return s;
}
// Reconstruct the first straight section of a saved move. Stop on an
// unconditional jump or held sprite. Leave every alternate command in the
// decoded rows for the production selector and ownership checks.
static SideView branchView(const ops::Ctx& c,const ops::Bytes& data,const std::string& who,int frame){
  SideView v;v.present=true;v.state=v.selected=ops::cstr(data.data()+4,32);
  v.move_owner=v.chr=who;v.sel_code=data;v.move_version=0;
  auto& strip=v.sel_frames;
  strip.bodySamples.loaded=true;strip.now=frame;
  int depth=0;bool stop=false;
  for(size_t at:ops::lineStarts(c,data)){
    const auto* ptr=data.data()+at;int op=ops::rd(ptr),d=ops::blockOf(c,op);
    if(d<0 && depth>0)--depth;
    auto& r=v.sel_script.emplace_back();r.offset=int(at);r.op=op;r.depth=op==1?0:depth;
    if(op==11 || op==17 || op==75 || (ops::gotoOp(op)&&op!=35))r.call=ops::cstr(ptr+4,32);
    if(op==2){r.sprite=ops::cstr(ptr+4,32);r.sprite_time=ops::rd(ptr+36);}
    if(d>0)++depth;
    if(r.depth!=1)continue;
    if(ops::gotoOp(op))strip.linear=false;
    if(op==12)stop=true;
    if(op==2 && !stop){
      auto& cell=strip.cells.emplace_back();cell.sprite=r.sprite;
      cell.line=int(v.sel_script.size())-1;cell.first=strip.total;
      cell.held=r.sprite_time<=0 || r.sprite_time>=1000;
      cell.dur=cell.held?1:r.sprite_time;strip.total+=cell.dur;
      if(frame>=cell.first && frame<strip.total)v.sprite=cell.sprite;
      if(cell.held)stop=true;
    }
  }
  return v;
}
static pg::History frame(const SideView& s,int side=0,bool provisional=false){
  pg::History h;h.move=s.state;h.fighter=s.move_owner;h.id=74;h.side=side;h.last=s.sel_frames.now;
  auto v=std::make_shared<pg::Sample>();v->frame=h.last;v->sprite=s.sprite;v->hasRoot=true;
  v->joints[4].ok=true;v->provisional=provisional;h.frames[h.last]=v;return h;
}
