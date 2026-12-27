#include "frame_pause.h"
#include <cassert>
#include <iostream>
using namespace frame_pause;
int main(){
  SideView s;
  s.present=true; s.selected="NmlAtk5A"; s.move_owner="KAO"; s.sel_code={10,20}; s.sel_frames.total=510;
  Request r;
  int a,b;
  for(int p:{0,1}) for(int f=0;f<510;++f) {
    s.state=s.selected;
    r.arm(p,s,f);
    assert(r.tick(p,s,{{&a,2,1}},true)==Request::Resume);
    assert(r.tick(p,s,{{&a,3,f}},false)==Request::Wait);
    s.state="Other";
    assert(r.tick(p,s,{},false)==Request::Wait);
    assert(r.tick(1-p,s,{{&a,1,f}},false)==Request::Wait);
    for(int t=0;t<f;++t) assert(r.tick(p,s,{{&a,t,t}},false)==Request::Wait);
    assert(r.tick(p,s,{{&a,f,f}},false)==Request::Pause);
    assert(r.tick(p,s,{{&a,f,f}},false)==Request::Wait);
  }
  r.arm(0,s,0); assert(r.tick(0,s,{{&a,1,0}},false)==Request::Pause);
  r.arm(0,s,3); assert(r.tick(0,s,{{&a,5,4}},false)==Request::Wait);
  assert(r.tick(0,s,{},false)==Request::Wait);
  assert(r.tick(0,s,{{&a,4,3}},false)==Request::Pause);
  s.state=s.selected;
  r.arm(0,s,0); r.tick(0,s,{{&a,7,6}},false);
  assert(r.tick(0,s,{{&a,1,0}},false)==Request::Pause);
  for(int i=0;i<5;++i) {
    auto changed=s;
    if(i==0) changed.move_owner="RAM";
    if(i==1) changed.move_version++;
    if(i==2) changed.selected="NmlAtk5B";
    if(i==3) changed.sel_code[0]++;
    if(i==4) changed.present=false;
    r.arm(0,s,4); assert(r.tick(0,changed,{},true)==Request::Wait && r.player()<0);
  }
  r.arm(0,s,-1); r.arm(0,s,510); assert(r.player()<0);
  r.arm(0,s,2); r.arm(0,s,4); assert(r.frame()==4); r.clear(); assert(r.player()<0);
  s.sel_kind=2; s.objects.push_back({&a,"","fireball"});
  r.arm(1,s,5); assert(r.tick(1,s,{{&a,6,5}},false)==Request::Wait);
  assert(r.tick(1,s,{{&a,7,6},{&b,6,5}},false)==Request::Pause);
  assert(label(0)=="Pause on F1 next play");
  std::cout<<"1020 exact frame targets, replays, replacement, cancellation, player and projectile isolation passed\n";
}
