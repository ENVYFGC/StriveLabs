// New Decoy-only unit checks. Inputs are the local 5.05 opcode database,
// instruction sizes, and the cached fighter script. No game or UI session.
#include "pose_test_script.h"
int main(int argc,char** argv){
  assert(argc==4);
  ops::Db db;db.ok=ops::readRon(argv[1],db);assert(db.ok);
  auto raw=bytes(argv[2]);assert(!(raw.size()%2));
  std::vector<short> sizes(raw.size()/2);std::memcpy(sizes.data(),raw.data(),raw.size());
  const ops::Ctx c{sizes.data(),int(sizes.size()),&db};
  const auto data=decoy(c,bytes(argv[3]));
  auto f3=view(c,data,2),f4=view(c,data,3);
  auto h3=frame(f3),h4=frame(f4);
  auto opening=po::inspectAt(f3,2);
  assert(opening.error.empty() && opening.opening && opening.checkedTail && opening.sprites.size()==10);
  assert(opening.draft.first==0 && opening.draft.stop==1 && opening.eventReleases.size()==1);
  auto p=opening;
  p.draft.values[4]={-13,23,17};
  auto value=p.draft.values;
  assert(po::decoyChoice(p,h3,f3,0)==Choice::Step);
  assert(po::decoyChoice(p,h4,f4,0)==Choice::Move);
  assert(po::decoyChoice(p,frame(f4,1),f4,1)==Choice::Move);
  auto blocked=po::edit(c,p);
  assert(blocked.err==po::decoyKeyPrompt && blocked.sp.empty() && p.before==data);
  for(int j:{4,6}){
    auto a=opening;a.draft.values[j][1]=17;
    assert(po::decoyChoice(a,h3,f3,0)==(j==4?Choice::Step:Choice::Keys));
    assert(po::edit(c,a).err==po::decoyKeyPrompt);
    a.armAnimation=true;
    assert(po::decoyChoice(a,h3,f3,0)==Choice::None && po::armKeyError(a).empty());
    assert(!po::edit(c,a).err.empty());
    std::vector<po::Pose> rows;std::vector<bool> duplicate;
    assert(po::preview(a,rows).empty() && rows.size()==1 && rows.front()==a.draft.values);
    assert(po::checkLegSamples(a,rows,duplicate).empty() && duplicate.size()==1 && !duplicate.front());
    assert(a.before==data && a.duration==opening.duration && a.eventReleases==opening.eventReleases);
  }
  for(int j:{0,5,7}){
    auto a=opening;a.draft.values[j][0]=-9;
    assert(po::decoyChoice(a,h3,f3,0)==Choice::None && po::edit(c,a).err.empty());
  }
  // Stale or aliased cells cannot enable the timing change.
  assert(po::decoyChoice(p,h3,f4,0)==Choice::Keys);
  assert(po::decoyChoice(p,h4,f4,1)==Choice::Keys);
  assert(po::decoyChoice(p,frame(f4,0,true),f4,0)==Choice::Keys);
  auto history=h4;history.detached=true;assert(po::decoyChoice(p,history,f4,0)==Choice::Keys);
  auto v=f4;v.sel_frames.cells[1].first=4;assert(po::decoyChoice(p,h4,v,0)==Choice::Keys);
  v=f4;v.sel_frames.bodySamples.loaded=true;v.sel_frames.bodySamples.aliases["cos402_01"]="cos402_00";
  assert(po::decoyChoice(p,h4,v,0)==Choice::Keys);
  auto custom=p;v=f4;custom.before[64]++;v.sel_code=custom.before;
  assert(po::decoyChoice(custom,h4,v,0)==Choice::Keys);
  custom=p;custom.before[200]='X';assert(po::decoyChoice(custom,h4,f4,0)==Choice::None);
  custom=p;custom.fighter="SOL";assert(po::decoyChoice(custom,h4,f4,0)==Choice::None);
  custom=p;custom.state="Other";assert(po::decoyChoice(custom,h4,f4,0)==Choice::None);
  custom=p;custom.draft.stop=2;assert(po::decoyChoice(custom,h4,f4,0)==Choice::Keys);
  custom=p;custom.draft.values[5][0]=28;assert(po::decoyChoice(custom,h4,f4,0)==Choice::Keys);
  custom=p;custom.draft.stop=3;custom.mode=po::Rise;custom.draft.values[4]={1,0,0};
  assert(po::decoyChoice(custom,h4,f4,0)==Choice::None);

  // Move the single draft, with ordinary editor Undo and Redo.
  aw::Draft edit;edit.track.set(0,1<<4,value);
  bool upper=false,lower=false;auto first=opening;
  assert(aw::compile(first,edit.track,upper,lower).empty() && upper && !lower);
  assert(po::decoyChoice(first,h4,f4,0)==Choice::Move && po::edit(c,first).err==po::decoyKeyPrompt);
  auto prior=edit.track;assert(aw::moveKey(opening,edit.track,0,1).empty());edit.save(prior);
  auto moved=edit.track;edit.undo();assert(edit.track==prior);edit.undo(true);assert(edit.track==moved);
  auto candidate=opening;assert(aw::compile(candidate,edit.track,upper,lower).empty());
  p.draft.first=1;p.draft.stop=2;
  assert(po::decoyChoice(p,h4,f4,0)==Choice::None && !po::armKeyAdvice(p));
  auto edit4=po::edit(c,p),animated=po::edit(c,candidate);
  assert(edit4.err.empty() && edit4.sp.size()==3 && animated.err.empty());
  const auto modified=ops::applied(data,edit4.sp);
  assert(modified==ops::applied(data,animated.sp));
  auto check=po::inspectAt(view(c,modified,3),3);
  assert(check.error.empty() && check.duration==opening.duration && check.eventReleases.size()==1);
  for(int i=0;i<int(check.original.size());++i)assert(check.original[i]==(i==1?value:po::Pose{}));
  check.draft.values={};auto restore=po::edit(c,check);
  assert(restore.err.empty() && ops::applied(modified,restore.sp)==data);

  // Simulate a legacy script pose and prove the new guard lets it be cleared.
  auto old=edit4.sp;old[0].at=opening.sprites[0]+40;old[1].at=opening.sprites[1]+40;
  auto legacy=ops::applied(data,old);
  auto existing=po::inspectAt(view(c,legacy,2),2);
  assert(existing.original[0]==value && existing.error.empty());
  existing.draft.values={};assert(po::decoyChoice(existing,h3,f3,0)==Choice::None);
  auto remove=po::edit(c,existing);assert(remove.err.empty() && ops::applied(legacy,remove.sp)==data);
  std::cout<<"Decoy opening guard, animation routing, F4 script boundaries, landing reset, draft history, legacy removal and stale capture checks passed.\n";
}
