// Standalone regression test, no game or UE4SS required.
// cl /EHsc /std:c++20 /Iinclude/core tests/effect_moves.cpp
#include "effect_moves.h"
#include <cassert>
#include <iostream>
using namespace recolor_test::fx_search;

int main() {
  const std::vector<std::string> phases{"kao_409_n01","kao_409_n02","kao_409_n03","kao_409_n04"};
  Index index{{"@kao_409_start","Dead Spike"}, {"@kao_409_deadspike_del","Dead Spike"}, {"@kao_200_n01","5P"}};
  for (const auto& n : phases) index["@" + n] = "Dead Spike";
  assert(followSide("KAO","KAO","RAM",1,false) == 1);
  assert(followSide("KAO","KAO","KAO",1,true) == 0);
  assert(!usedBy("Hell's Fang follow-up", "Hell's Fang"));

  PlayedMove p;
  MoveGroup group;
  std::set<std::string> listed;
  auto step = [&](const std::string& state, int frame, std::set<std::string> effects) {
    p.sample(state, frame, true);
    listed.insert(effects.begin(), effects.end());
    group.update("KAO/Color07", "KAO", 0, p, &index, effects, listed);
  };
  step("CmnActStand", 1, {});
  assert(group.state.empty());
  step("KAO_SP08_DS", 0, {});
  assert(group.active && group.title == "Dead Spike" && group.phases == phases);
  const auto serial = group.serial;
  // kao_409_deadspike_start_sub links the four phases for 3, 2, 2 and 2 frames.
  int frame = 8;
  for (int i : {0,0,0,1,1,2,2,3,3}) {
    step("KAO_SP08_DS", frame, {phases[i], "kao_409_start"});
    step("KAO_SP08_DS", frame++, {phases[i], "kao_409_start"});
    assert(group.serial == serial && group.effects.size() == size_t(i + 2));
  }
  step("CmnActStand", 1, {});
  assert(!group.active && group.title == "Dead Spike" && group.effects.size() == 5);
  std::vector<std::string> pins{phases[1]};
  includePhases(pins, group.phases);
  assert(pins.front() == phases[1] && pins.size() == 4);
  step("NmlAtk5A", 0, {phases[3], "kao_200_n01"});
  assert(group.title == "5P" && group.effects == std::set<std::string>{"kao_200_n01"});
  assert(listStartup(group.slot, group.phases, pins) == phases);
  assert(listStartup("SOL/Color01", group.phases, pins).empty());
  pins.pop_back();
  assert(listStartup(group.slot, group.phases, pins).empty());
  step("CustomMove", 0, {"kao_409_deadspike_del"});
  assert(group.title == "CustomMove" && group.phases.empty());

  assert(group.recent.size()==2 && group.recent[0].title=="5P" && group.recent[1].title=="Dead Spike");
  assert(listStartup(group.slot,group.phases,group.recent[1].names)==phases);
  step("NmlAtk5A",0,{"kao_200_n01"});
  assert(group.recent.size()==2 && group.recent[0].title=="CustomMove");
  for (int n=0;n<10;++n) step("Attack"+std::to_string(n),0,{"fx"+std::to_string(n)});
  assert(group.recent.size()==6 && group.recent.front().title=="Attack8");
  group.update("KAO/Color01","KAO",0,p,&index,{},listed);
  assert(group.recent.empty());
  Index names{{"@trail","Stun Edge 1, Stun Edge 2"},{"@start","Stun Edge 1"}};
  assert(indexedTitle(names,"StunEdge1")=="Stun Edge 1" && indexedTitle(names,"StunEdge").empty());
  p.sample("StunEdge1",0,true);
  group.update("KYK/Color02","KYK",1,p,&names,{},{"trail","start"});
  assert(group.title=="Stun Edge 1" && group.effects.size()==2 && group.recent.empty());
  names["@collision"]="StunEdge 1";
  assert(indexedTitle(names,"StunEdge1").empty());
  struct Row { std::string effect, key; };
  struct Rows { std::vector<Row> captured; } view;
  view.captured.push_back({"kao_409_start","flash\t2"});
  for (const auto& n : phases) {
    assert(startupKeys(view, phases).empty());
    view.captured.push_back({n,n + "\t2"});
  }
  const auto keys = startupKeys(view, phases);
  assert(keys.size() == 4 && !keys.count({"","flash\t2"}));
  std::cout << "Move tracking, pins and four-phase selection OK\n";
}
