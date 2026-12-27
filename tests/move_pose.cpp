#include "move_pose.h"
#include <cassert>
#include <iostream>
using namespace box_editor;
using namespace box_editor::pose;
int main(int argc,char** argv) {
  if(argc!=2) return 2;
  ops::Db db;
  db.ok=ops::readRon(argv[1],db);
  assert(db.ok);
  ops::nameOps(db);
  {
    ops::Db slots;
    slots.instr[1442].name="beginStylishComboSlot";slots.instr[1442].size=68;
    slots.instr[1410].name="endMove";slots.instr[1410].size=4;slots.instr[1410].block=-1;
    auto other=slots;other.instr[1442].name="unknown";
    ops::nameOps(other);assert(!other.instr[1442].block && !other.ends.count(1442));
    ops::nameOps(slots);ops::nameOps(slots);
    assert(slots.instr[1442].block==1 && slots.ends.at(1442)==1410);
  }
  std::vector<short> sizes(10000);
  for(const auto& [op,i]:db.instr) if(op>=0 && op<int(sizes.size())) sizes[op]=short(i.size);
  ops::Ctx c{sizes.data(),int(sizes.size()),&db};
  ops::Bytes original(36);
  memcpy(original.data()+4,"Move",5);
  for(int i=0;i<9;++i) {
    size_t off=original.size(); original.resize(off+40);
    original[off]=2; original[off+4]='a'; original[off+5]=uint8_t('0'+i); original[off+36]=2;
  }
  original.push_back(1); original.resize(original.size()+3);
  auto read=[&](const ops::Bytes& b){
    SideView s; s.move_owner="test"; s.selected="Move"; s.sel_code=b;
    for(auto at:ops::lineStarts(c,b)) {
      InstrView i; i.offset=int(at); i.op=ops::rd(b.data()+at); i.depth=1;
      if(i.op==2) {
        auto& f=s.sel_frames.cells.emplace_back();
        f.line=int(s.sel_script.size()); f.dur=2; f.first=int(s.sel_frames.cells.size()-1)*2;
      }
      s.sel_script.push_back(i);
    }
    return s;
  };
  auto run=[&](const Plan& p){
    auto ch=edit(c,p);
    if(!ch.err.empty()) std::cerr<<ch.err<<std::endl;
    assert(ch.err.empty() && !ch.sp.empty());
    return ops::applied(p.before,ch.sp);
  };
  for(auto pair:{std::pair{3,10},std::pair{10,3}}) {
    auto range=inspect(read(original),pair.first,pair.second);
    assert(range.draft.first==1 && range.draft.stop==6);
  }
  assert(!inspect(read(original),17).error.empty());
  assert(inspect(read(original),3,17).draft.stop==8);
  auto first=inspect(read(original),2);
  assert(first.error.empty() && first.draft.first==1);
  assert(!edit(c,first).err.empty());
  first.draft.values[0]={30,-2,10};
  first.draft.stop=4;
  auto a=run(first);
  assert(a.size()==original.size()+128);
  auto update=inspect(read(a),7);
  assert(update.editing==0 && update.draft.values==first.draft.values);
  update.draft.first=0; update.draft.stop=5;
  // Forearm controls are animation keys and must never emit BBScript lowarm names.
  for(int j=0;j<pose::scriptCount;++j)update.draft.values[j]={-90,0,90};
  auto b=run(update);
  assert(b.size()==original.size()+128*pose::scriptCount);
  auto erase=inspect(read(b),0);
  assert(erase.draft.values==update.draft.values);
  erase.draft.values={}; assert(run(erase)==original);
  auto second=inspect(read(a),12);
  second.draft.values[1]={1,2,3};
  auto both=run(second);
  assert(inspect(read(both),14).spans.size()==2);
  second.draft.first=4; assert(edit(c,second).err.empty());
  second.draft.first=6; second.draft.stop=9; assert(!edit(c,second).err.empty());
  auto tamper=update; tamper.before[116+36]++; assert(!edit(c,tamper).err.empty());
  a[116+48]=1; assert(!inspect(read(a),2).error.empty());
  auto s=read(original); s.sel_frames.linear=false; assert(!inspect(s,0).error.empty());
  s=read(original); s.sel_script[1].depth=2; assert(!inspect(s,0).error.empty());
  auto ramp=inspect(read(original),0,7);
  ramp.mode=Rise;
  ramp.draft.values[0]={-40,0,20};
  auto rampBytes=run(ramp);
  auto pick=inspect(read(rampBytes),0,7);
  assert(pick.spans.size()==4 && pick.original[1][0][0]==-20 && pick.original[4]==Pose{});
  auto clip=copySequence(pick);
  assert(clip.steps.size()==4);
  auto fit=inspect(read(original),0,15); fit.clip=clip; fit.mode=Fit;
  auto pasted=run(fit);
  auto result=inspect(read(pasted),0,15);
  assert(result.error.empty() && result.spans.size()==4);
  for(int i=0;i<8;++i) assert(result.original[i]==pick.original[i/2]);
  auto cut=inspect(read(pasted),4,9);cut.draft.values={};
  auto partial=run(cut);
  auto checkCut=inspect(read(partial),0,15);
  assert(checkCut.error.empty());
  for(int i=0;i<9;++i) assert(checkCut.original[i]==(i>=2 && i<=4?Pose{}:result.original[i]));
  auto gaps=copySequence(checkCut);
  assert(gaps.steps.size()==4 && gaps.steps[1].values==Pose{} && gaps.steps[1].frames==6);
  fit.clip=gaps;
  assert(run(fit)==partial);
  fit.draft.stop=3; assert(!edit(c,fit).err.empty());
  fit.draft.stop=8;
  fit.clip.steps[0].values[0][1]=91; assert(!edit(c,fit).err.empty());
  fit.clip=clip;
  fit.clip.steps[0].frames=0;assert(!edit(c,fit).err.empty());
  fit.clip=clip;
  fit.clip.steps[0].frames=12;
  auto stretched=inspect(read(run(fit)),0);
  assert(stretched.spans.size()==4 && stretched.spans[0].stop==5);
  auto eraseAll=inspect(read(partial),0,15);
  eraseAll.draft.values={};
  assert(run(eraseAll)==original);
  auto resize=inspect(read(rampBytes),2,5);resize.mode=Fall;
  resize.draft.values[1]={50,10,-10};
  auto changed=inspect(read(run(resize)),0);
  assert(changed.error.empty() && changed.original[1][1][0]==50 && changed.original[2][1][0]==25 &&
         changed.original[0]==pick.original[0] && changed.original[3]==pick.original[3]);
  auto mixed=original;
  mixed[36+36]=6; mixed[36+40+36]=2;
  auto uneven=read(mixed);
  uneven.sel_frames.cells[0].dur=6;
  for(size_t i=1;i<9;++i) uneven.sel_frames.cells[i].first+=4;
  auto unevenRamp=inspect(uneven,0,7);
  unevenRamp.draft.values[0]={-40,0,20}; unevenRamp.mode=Rise;
  std::vector<Pose> vis;
  assert(preview(unevenRamp,vis).empty() && vis.size()==2 && vis[0][0][0]==-30);
  auto wide=inspect(uneven,0,19);wide.mode=Fit;wide.clip=clip;
  assert(preview(wide,vis).empty() && vis.size()==8 && vis[0]!=vis[1]);
  auto bytes=original;
  unsigned seed=17;
  auto next=[&](){seed=1664525u*seed+1013904223u;return seed>>8;};
  for(int trial=0;trial<1500;++trial) {
    int from=next()%8,to=from+next()%(8-from);
    auto trialPlan=inspect(read(bytes),from*2,to*2+1);
    assert(trialPlan.error.empty() && trialPlan.draft.first==from && trialPlan.draft.stop==to+1);
    trialPlan.mode=from==to?Hold:Mode(next()%3);
    trialPlan.draft.values={};
    trialPlan.draft.values[next()%pose::scriptCount]={int(next()%181)-90,12,-16};
    if(trial%5==0) {trialPlan.draft.values={};trialPlan.mode=Hold;}
    if(!validatePose(trialPlan).empty()) continue;
    std::vector<Pose> expected=trialPlan.original;
    assert(preview(trialPlan,vis).empty());
    std::copy(vis.begin(),vis.end(),expected.begin()+from);
    bytes=run(trialPlan);
    auto actual=inspect(read(bytes),0,15);
    assert(actual.error.empty() && actual.original==expected);
  }
  std::cout<<"1500 randomized range trials, ramps, timed fits, gaps and neighbor preservation passed.\n";


  {
    // Two startups jump to the same active sprite. A change to that sprite
    // must survive reinspection without making either entry route writable.
    auto script=[&](int op,int bytes,const char* label,int frames=0){
      ops::Bytes b(bytes);memcpy(b.data(),&op,4);
      if(label)memcpy(b.data()+4,label,strlen(label));
      if(frames)memcpy(b.data()+36,&frames,4);
      return b;
    };
    ops::Bytes joined;
    for(auto block:{script(0,36,"Move"),script(24,44,"repeat"),script(2,40,"one",2),
        script(12,36,"strike"),script(11,36,"repeat"),script(2,40,"fast",2),
        script(11,36,"strike"),script(2,40,"active",2),script(2,40,"fast",2),script(2,40,"end",2),script(1,4,nullptr)})
      joined.insert(joined.end(),block.begin(),block.end());
    auto route=[&](const ops::Bytes& b){
      auto s=read(b);s.sel_frames.linear=false;
      auto& cells=s.sel_frames.cells;cells.erase(cells.begin()+1);
      int first=0;
      for(auto& cell:cells){
        cell.first=first;first+=2;
        cell.sprite=ops::cstr(b.data()+s.sel_script[cell.line].offset+4,32);
      }
      return s;
    };
    auto s=route(joined);auto plan=inspectAnimation(s);
    assert(plan.error.empty() && plan.sharedStart==1 && plan.draft.first==1 && plan.draft.stop==2);
    plan.draft.values[4]={11,12,13};
    auto changed=run(plan);
    assert(std::equal(joined.begin(),joined.begin()+plan.sprites[1]+40,changed.begin()));
    auto back=inspectAnimation(route(changed));
    assert(back.error.empty() && back.original[1]==plan.draft.values && back.original[2]==Pose{});
    back.draft.values={};assert(run(back)==joined);
    plan.draft.first=0;assert(!validatePose(plan).empty());
    plan.draft.first=2;plan.draft.stop=3;Pose leg{};leg[8][2]=12;std::vector<bool> dup;
    assert(!checkLegSamples(plan,{leg},dup).empty());
    s.sel_code[s.sel_script[6].offset+4]='x';assert(!inspectAnimation(s).error.empty());
    s=route(joined);s.sel_script[4].depth=2;assert(!inspectAnimation(s).error.empty());
    s=route(joined);s.sel_frames.cells[1].line++;assert(!inspectAnimation(s).error.empty());
    std::cout<<"Joined startup, unchanged routes, ambiguous repeats and label checks passed.\n";
  }


  int cases=0;
  for(int i=0;i<8;++i) for(int end=i+1;end<=8;++end) for(int joint=0;joint<scriptCount;++joint) {
    auto p=inspect(read(original),i*2); p.draft.stop=end;
    p.draft.values[joint]={-5,10,12};
    auto restored=inspect(read(run(p)),end*2-1);
    assert(restored.editing==0 && restored.draft.values==p.draft.values);
    restored.draft.values={}; assert(run(restored)==original); ++cases;
  }
  std::cout<<cases<<" joint/range round trips, multi-joint re-edit, release, overlap and rejection checks passed.\n";
}
