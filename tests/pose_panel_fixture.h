#pragma once
#include "pose_test_script.h"
#include "frame_pause.h"
#include <imgui.h>
#include <imgui_internal.h>
#include "../include/ui/editor_shortcuts.h"
#include "../src/ui/menu/editor_ink.inc"
#include <stdexcept>

static pg::History captured;
static int steps=0,runs=0,catchRequests=0,catchTarget=-1;
static std::vector<po::Plan> sent,previews;
namespace pose_guide {
  History history(){return captured;}
  void stop(){assert(false);}
  void start(int,const std::string&){assert(false);}
  void catchAt(int target){++catchRequests;catchTarget=target;}
  void cancelWait(){assert(false);}
}
namespace box_editor {
  void undo(){assert(false);}
  void redo(){assert(false);}
  namespace pose {
    int onFrame(unsigned,int,const Pose&,const Pose&){return 1;}
    int gripMode(unsigned,const std::string&,int){return 0;}
    int gripStatus(){return 0;}
    bool replayingWeapon(){return false;}
    void stopWeapon(){assert(false);}
    int smearMode(unsigned,int){return 0;}
    std::vector<std::string> weaponParts(unsigned,const std::string&){return {};}
    void exportMotion(int,Plan,unsigned,bool,bool){assert(false);}
    void apply(int side,Plan p,bool align){assert(!side && !align);sent.push_back(std::move(p));}
    void tryLeg(int side,Plan p,int f){assert(!side && f>=0 && f<360 && (p.armAnimation || p.fighter=="BED" || legs(p)));previews.push_back(std::move(p));}
  }
}
namespace recolor_test {
  bool isOpen(){return false;}
  bool soloCamera(){return false;}
}
namespace mod_projects {static const std::filesystem::path root="no-project";static std::atomic<int> current{0};}
namespace box_editor::pose::ex {
  static std::vector<Request> native;
  void apply(int side,const SideView& s,const Key& key,const Angles& angles){
    assert(side==0);
    native.push_back({s.move_owner,s.selected,s.move_version,s.sel_code,key.at,angles,key.op});
  }
}
struct MenuClick { enum class Type{TlStep,TlPlay}; Type type; };
struct ModMenu {
  static ModMenu& instance(){static ModMenu m;return m;}
  void click(MenuClick c){(c.type==MenuClick::Type::TlStep?steps:runs)++;}
};
struct Panel {
  SideView s;
  int side=0;
  struct {bool paused=true;} mv;
  View v{};
  struct {ImVec2 o{};float w=870;} f;
  bool poseOwnsMouse=false;
  struct {bool manual=false,place=false,right=false;} posePanel;
  float S=1;
  ImGuiIO& io=ImGui::GetIO();
  const std::string* label_of(const std::string&){return nullptr;}
  void project_menu(bool){}
  #include "../src/ui/menu/editor_rows.inc"
  #include "../src/ui/menu/ex_rotations.inc"
  #include "../src/ui/menu/pose_handles.inc"
  #include "../src/ui/menu/animation_workspace.inc"
};
struct Item { ImRect rect;bool disabled=false,checked=false; };
static std::map<ImGuiID,Item> bounds;
static std::map<std::string,Item> names;
void ImGuiTestEngineHook_ItemAdd(ImGuiContext* ctx,ImGuiID id,const ImRect& r,const ImGuiLastItemData*){
  bounds[id]={r,(ctx->CurrentItemFlags&ImGuiItemFlags_Disabled)!=0,false};
}
void ImGuiTestEngineHook_ItemInfo(ImGuiContext*,ImGuiID id,const char* label,ImGuiItemStatusFlags flags){
  if(!label || !bounds.count(id))return;
  names[label]=bounds.at(id);names[label].checked=(flags&ImGuiItemStatusFlags_Checked)!=0;
}
void ImGuiTestEngineHook_Log(ImGuiContext*,const char*,...){}
const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*,ImGuiID){return nullptr;}
static Item findControl(const char* name){
  auto i=names.find(name);
  if(i!=names.end())return i->second;
  std::cerr<<"Missing "<<name<<". Current controls\n";
  for(auto& [n,item]:names)std::cerr<<"["<<n<<"] ";
  std::cerr<<"\n";throw std::runtime_error(name);
}
