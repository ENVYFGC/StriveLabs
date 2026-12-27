// Run in an empty test folder. The optional arguments are copies of the
// editor's effects.txt and captured.txt (read only).
#include "effect_backup.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <cstring>
namespace fs = std::filesystem;
namespace effect_reset = recolor_test::effect_reset;
using Colors = effect_reset::Colors;
using Clock = std::chrono::steady_clock;
struct Target { std::string slot; };
struct FxColor {
  std::string label;
  std::vector<float> orig{1.0f, 2.0f, 4.0f};
  float rgb[3]{};
  bool edited = false;
  Colors per;
};
struct Palette { std::vector<FxColor> list; };
int calls = 0;
constexpr int kResetEffects = 777;
fs::path g_dir;
std::string g_status, g_cap_slot, g_fx_for, g_cap_queue_slot;
std::vector<std::string> g_cap_queue, g_mat_queue;
std::map<std::string, Palette> g_fx_slots;
std::map<std::string, Colors> g_fx_saved, g_fx_checkpoint;
std::set<std::string> g_unsaved_slots, g_fx_restore;
Colors g_cap_saved, baseline;
Clock::time_point g_recovery_change;
bool g_view_dirty = false, g_recovery_due = false, g_cap_unsaved = false, g_mat_owed = false;
uint32_t g_cap_gen = 1;
std::vector<effect_reset::Snapshot> history;
std::string slotOf(const Target& t) { return t.slot; }
std::string chrOf(const std::string& slot) { return slot.substr(0, slot.find('/')); }
std::string colorOf(const std::string& slot) { return slot.substr(slot.find('/') + 1); }
fs::path recoveryDir(const std::string& chr) { return g_dir / "recovery" / chr; }
void fxApply(FxColor&) { ++calls; }
void capSync(const Colors& colors) { g_cap_saved=colors; }
void checkEffectHistory(const std::string& s) { assert(s==g_cap_slot); g_cap_unsaved=g_cap_saved!=baseline; }
void pushUndo(const Target& t, int kind, int) {
  assert(kind==kResetEffects);
  history.push_back({g_fx_saved.at(t.slot),g_cap_saved});
}
#include "../src/core/recolor/reset_editor.inc"

static Colors load(const char* path) {
  std::ifstream f(path);
  assert(f);
  Colors m;
  std::string line;
  while(std::getline(f,line)){
    auto t=line.rfind('\t');
    if(t==std::string::npos)continue;
    std::istringstream input(line.substr(t+1));
    std::array<float,3> rgb;
    if(input>>rgb[0]>>rgb[1]>>rgb[2]) m[line.substr(0,t)]=rgb;
  }
  return m;
}
int main(int argc,char** argv) {
  auto at=fs::temp_directory_path()/("sl-effects-test-"+std::to_string(Clock::now().time_since_epoch().count()));
  if(!fs::create_directory(at)) return 2;
  g_dir=at;
  namespace er=effect_reset;
  const std::string old="KAO/Color07", newer="KAO/Color09";
  const Colors fx=argc>1?load(argv[1]):Colors{{"kao_fire",{.1f,.2f,1}},{"kao_fire@move",{1,0,.5f}}};
  const Colors cap=argc>2?load(argv[2]):Colors{{"/Game/Chara/KAO/Common/Effect/DeadSpike\t2",{.55f,.1f,1}},
    {"/Game/Chara/KAO/Common/Effect/MIC\t@tex:base_tex",{.5f,0,1}},{"/Game/Chara/KAO/Common/Effect/MIC\t@EdgeColor",{.7f,.04f,1}}};
  const auto description=er::describe(old,1,fx,cap,false);
  assert(description.changes()==int(fx.size()+cap.size()) && description.may_share);
  assert(er::matches(description,old,1,old,old));
  assert(!er::matches(description,old,2,old,old));
  assert(!er::matches(description,newer,1,old,old));
  assert(!er::matches(description,old,1,old,newer));
  assert(!er::matches(description,old,1,newer,old));
  assert(!er::matches({},old,1,old,old));
  assert(!er::validScope("../Color07") && !er::validScope("KAO_../Color07"));
  const auto newerInfo=er::describe(newer,1,{},{{"unused\t@tex:base_tex",{.82f,.66f,0}}},false);
  g_fx_checkpoint[old]=g_fx_saved[old]=fx;
  g_fx_for=g_cap_slot=newer;
  g_fx_checkpoint[newer]=g_fx_saved[newer]=Colors{{"bright@a",{.8f,1,.01f}},{"bright",{1,.1f,.6f}}};
  const Colors before=g_fx_saved[newer];
  g_fx_slots[newer].list={{"bright"},{"brightly"}};
  er::applyPalette(g_fx_slots[newer].list, before, fxApply);
  assert(calls==1);
  baseline=g_cap_saved=Colors{{"unused\t@tex:base_tex",{.82f,.66f,0}}};
  const auto originalCap=baseline;
  const auto path7=er::backupPath(g_dir,description);
  const auto path9=er::backupPath(g_dir,newerInfo);
  assert(path7!=path9);
  assert(er::writeSnapshot(g_dir,description,{fx,cap}));
  const auto otherProject=er::describe(old,2,fx,cap,false);
  assert(er::backupPath(g_dir,otherProject)!=path7);
  er::Snapshot readback;
  assert(er::readSnapshot(path7,description,readback) && readback.cap==cap && readback.fx==fx);
  assert(!er::readSnapshot(path7,newerInfo,readback));
  assert(!er::readSnapshot(path7,otherProject,readback));
  resetSlotEffects(Target{newer},description,false);
  resetSlotEffects(Target{newer},description,true);
  auto waiting = newerInfo;
  waiting.ready = false;
  resetSlotEffects(Target{newer},waiting,false);
  assert(history.empty() && !fs::exists(path9) && g_fx_saved[newer]==before && g_cap_saved==originalCap);
  assert(er::readSnapshot(path7,description,readback) && readback.cap==cap && readback.fx==fx);
  resetSlotEffects(Target{newer},newerInfo,false);
  const auto& row=g_fx_slots[newer].list.front();
  assert(history.size()==1 && g_fx_saved[old]==fx && g_fx_saved[newer].empty() && g_cap_saved.empty());
  assert(!row.edited && row.per.empty() && row.rgb[0]==.25f && row.rgb[1]==.5f && row.rgb[2]==1);
  assert(g_cap_unsaved && g_unsaved_slots.size()==1 && g_unsaved_slots.count(newer));
  assert(er::readSnapshot(path7,description,readback) && readback.cap==cap);
  assert(er::readSnapshot(path9,newerInfo,readback) && readback.fx==before && readback.cap==originalCap);
  resetSlotEffects(Target{newer},newerInfo,false); // empty reset never replaces a good backup
  assert(history.size()==1);
  syncEffectPalette(newer,history.back().fx);
  capSync(history.back().cap);
  checkEffectHistory(newer);
  assert(!g_cap_unsaved && g_unsaved_slots.empty() && row.edited && row.per.size()==1);
  assert(row.per.at("a")==before.at("bright@a"));
  resetSlotEffects(Target{newer},newerInfo,false);
  // A new process starts with cleared state, no in-memory undo list.
  history.clear(); g_fx_checkpoint[newer].clear(); baseline.clear(); g_cap_unsaved=false; g_unsaved_slots.clear();
  resetSlotEffects(Target{newer},newerInfo,true);
  assert(g_cap_saved==originalCap && g_fx_saved[newer]==before && g_fx_saved[old]==fx);
  assert(g_cap_unsaved && g_unsaved_slots.count(newer));
  assert(history.size()==1 && history.back().empty());
  // If backup verification fails, the live color and its undo list survive.
  const auto savedDir=g_dir;
  g_dir=at/"blocked"; std::ofstream(g_dir)<<"not a directory";
  resetSlotEffects(Target{newer},newerInfo,false);
  assert(history.size()==1 && g_fx_saved[newer]==before && g_cap_saved==originalCap);
  g_dir=savedDir;
  std::ofstream(path9)<<"Effects1 KAO/Color09 1 1 0\n";
  resetSlotEffects(Target{newer},newerInfo,true);
  assert(history.size()==1 && g_fx_saved[newer]==before && g_cap_saved==originalCap);
  // Undo and restore from a full captured set, with the opposite color untouched.
  g_fx_for=g_cap_slot=old;
  g_cap_saved=baseline=cap;
  resetSlotEffects(Target{old},description,false);
  assert(g_fx_saved[old].empty() && g_cap_saved.empty() && g_fx_saved[newer]==before);
  resetSlotEffects(Target{old},description,true);
  assert(g_fx_saved[old]==fx && g_cap_saved==cap && g_fx_saved[newer]==before);
  assert(g_unsaved_slots.count(old)==0 && g_unsaved_slots.count(newer)==1);
  for (const std::string& code: {"SOL","ANJ_C02","BKN","EPU","BGT","KAO"}) {
    for(int i=1;i<=30;++i) {
      const std::string color="Color"+std::to_string(i+100).substr(1);
      const std::string sl=code+"/"+color;
      assert(er::localScope(sl)==code+"_"+color);
      assert(er::sharedScope(sl)==code.substr(0,3)+"_ColorAll");
    }
  }
  fs::remove_all(at);
  std::cout<<"PASS. Saved palette rows "<<fx.size()<<", captured rows "<<cap.size()<<". Scope, save checkpoint, undo, recovery, restart and failure handling.\n";
}
