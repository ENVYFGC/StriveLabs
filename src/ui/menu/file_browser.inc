// One resizable Dear ImGui browser. A normal picker can navigate the disk.
// An editor library only offers the entries its existing loader accepts.
namespace file_ui {
constexpr char window_name[] = "Files###sl_browser";
struct Frame {
  Frame() {
    if(browser.opened() && !ModMenu::instance().fileWindowOpen())dismiss();
  }
  static void dismiss() {
    auto* self=ImGui::FindWindowByName(window_name);
    auto& popups=ImGui::GetCurrentContext()->OpenPopupStack;
    for(int i=popups.Size-1;self && i>=0;--i)if(popups[i].Window==self){
      ImGui::ClosePopupToLevel(i,true);break;
    }
    browser.clear();
  }
  ~Frame() {
    auto& b=browser;
    if (b.opened() && b.last_frame!=ImGui::GetFrameCount()) {
      // The opening panel disappeared. Don't carry a pending file into the
      // next character, project or fight, or leave its modal blocking input.
      dismiss();
    }
  }
};
std::string bytes(unsigned long long value) {
  if (value<1024) return std::to_string(value)+" B";
  const char* units[]={"KB","MB","GB","TB"};
  double n=double(value)/1024;
  int unit=0;
  while(n>=1024 && unit<3){++unit;n/=1024;}
  char out[32]; snprintf(out,sizeof(out),n<10?"%.1f %s":"%.0f %s",n,units[unit]);
  return out;
}
std::string when(unsigned long long value) {
  if (!value) return {};
  FILETIME stamp{static_cast<DWORD>(value),static_cast<DWORD>(value>>32)}, local{};
  SYSTEMTIME t{};
  if (!FileTimeToLocalFileTime(&stamp,&local) || !FileTimeToSystemTime(&local,&t)) return {};
  char out[36];
  snprintf(out,sizeof(out),"%04u-%02u-%02u   %02u:%02u",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute);
  return out;
}
void tip(const std::string& value) {
  if (value.empty() || !ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) return;
  if (ImGui::BeginTooltip()) {
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+std::min(490*S,ImGui::GetIO().DisplaySize.x*.67f));
    ImGui::TextUnformatted(value.c_str());
    ImGui::PopTextWrapPos(); ImGui::EndTooltip();
  }
}
// Data is never an ImGui label/ID. A real filename can contain %, ## or ###.
// Cut on glyph boundaries in fixed-height lists, keep the original in the
// selection, the path editor and the wrapped tooltip.
bool line(ImFont* f, float x, float cy, float w, ImU32 ink, const std::string& value, bool filename=false) {
  if (w<=0 || value.empty()) return false;
  auto* dl=ImGui::GetWindowDrawList();
  const ImVec2 pos(x,cy-f->FontSize*.5f);
  const bool short_line=text_w(f,value)>w;
  if (!short_line) text(dl,f,pos,ink,value);
  else {
    const char* end=value.data();
    const float dots=text_w(f,"...");
    const char* tail=value.data()+value.size();
    float suffix=0;
    // Keep the extension and the distinguishing end of long export names.
    while(filename && tail>value.data()) {
      const char* prev=ImTextFindPreviousUtf8Codepoint(value.data(),tail);
      const float advance=f->CalcTextSizeA(f->FontSize,FLT_MAX,0,prev,tail).x;
      if(suffix+advance>(w-dots)*.42f)break;
      tail=prev;suffix+=advance;
    }
    f->CalcTextSizeA(f->FontSize,std::max(1.f,w-dots-suffix),0,value.data(),tail,&end);
    dl->PushClipRect({x,pos.y-1},{x+w,pos.y+f->FontSize+1},true);
    text(dl,f,pos,ink,std::string(value.data(),end)+"..."+tail);
    dl->PopClipRect();
  }
  return short_line;
}
bool button(const char* id, float w, bool enabled=true, bool accent=false) {
  accent=accent && enabled;
  ImGui::BeginDisabled(!enabled);
  if(accent) appearance::pushAccentButton();
  const bool hit=ImGui::Button(id,{w,0});
  if(accent) appearance::popAccentButton();
  ImGui::EndDisabled();
  return hit && enabled;
}
enum class Icon { Back, Next, Up, Cross };
bool icon_button(const char* name, Icon icon, const char* help, bool enabled=true) {
  const float h=ImGui::GetFrameHeight();
  const bool hit=button(name,h,enabled);
  const auto a=ImGui::GetItemRectMin();
  auto* dl=ImGui::GetWindowDrawList();
  const ImVec2 p{a.x+h*.5f,a.y+h*.5f};
  auto stroke=[&](float ax,float ay,float bx,float by){
    dl->AddLine({p.x+ax*S,p.y+ay*S},{p.x+bx*S,p.y+by*S},enabled?TEXT:DIM,std::max(1.2f,1.7f*S));
  };
  if(icon==Icon::Cross) {stroke(-4,-4,4,4);stroke(-4,4,4,-4);}
  else if(icon==Icon::Up) {stroke(0,6,0,-6);stroke(-5,-1,0,-6);stroke(0,-6,5,-1);}
  else {
    const float d=icon==Icon::Back?-1.f:1.f;
    stroke(-6*d,0,6*d,0);stroke(d,-5,6*d,0);stroke(d,5,6*d,0);
  }
  tip(help);return hit;
}
void glyph(float x,float cy,bool folder,ImU32 color) {
  auto* dl=ImGui::GetWindowDrawList();
  const float y=cy-6*S;
  if(folder) {
    dl->AddRectFilled({x,y},{x+7*S,y+6*S},color,1*S);
    dl->AddRectFilled({x,y+2*S},{x+16*S,y+12*S},color,1*S);
    dl->AddLine({x+S,y+4*S},{x+15*S,y+4*S},RGBA(34,30,12,75),S);
  } else {
    dl->AddRect({x+2*S,y-S},{x+13*S,y+13*S},color,S,0,std::max(1.f,1.2f*S));
    for(int a:{4,7})dl->AddLine({x+5*S,y+a*S},{x+10*S,y+a*S},color,S);
  }
}
using Places=std::vector<std::pair<std::string,Path>>;
Places places(const Browser& b) {
  Places out{{location(b.kind),b.home}};
  if (!b.start.empty() && !same(b.home,b.start)) out.push_back({"Latest export",b.start});
  // Resolve redirected folders by their real locations. Never create a
  // missing one or display a shell dialog. Only list it when clicked.
  static const auto shortcuts=[] {
    Places paths;
    auto add=[&](const char* label,REFKNOWNFOLDERID id) {
      PWSTR folder=nullptr;
      if(SUCCEEDED(SHGetKnownFolderPath(id,KF_FLAG_DONT_VERIFY,nullptr,&folder)) && folder)
        paths.emplace_back(label,folder);
      CoTaskMemFree(folder);
    };
    add("Downloads",FOLDERID_Downloads);
    add("Desktop",FOLDERID_Desktop);
    add("Documents",FOLDERID_Documents);
    return paths;
  }();
  out.insert(out.end(),shortcuts.begin(),shortcuts.end());
  out.push_back({"Drives",{}});
  return out;
}
void shortcuts(Browser& b,bool sidebar) {
  if(sidebar) {
    ImGui::PushFont(f_small);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(MUTED),"PLACES");
    ImGui::PopFont();
  }
  for (const auto& [label,path]:places(b)) {
    const bool here=same(b.dir,path) && !b.review;
    if (ImGui::Selectable(label.c_str(),here,0,{0,ImGui::GetFrameHeight()}))b.navigate(path);
    if(!path.empty())tip(tb_narrow(path.wstring()));
  }
}
void breadcrumbs(Browser& b,float width) {
  const float h=ImGui::GetFrameHeight();
  const auto at=ImGui::GetCursorScreenPos();
  ImGui::GetWindowDrawList()->AddRectFilled(at,{at.x+width,at.y+h},CHIP);
  std::vector<Path> chain;
  for(Path p=b.dir;!p.empty();p=p.parent_path()) {
    chain.push_back(p); if(p==p.root_path()) break;
  }
  if(chain.empty())chain.emplace_back();
  auto name=[](const Path& p) {
    return p.empty()?std::string("Drives"):tb_narrow((p==p.root_path()?p.root_name():p.filename()).wstring());
  };
  int last=0;
  auto part_width=[&](int i){return std::min(width,text_w(f_small,name(chain[i]))+24*S);};
  float n=part_width(0);
  while(last+1<static_cast<int>(chain.size()) && n+part_width(last+1)<=width) n+=part_width(++last);
  float x=at.x;
  for(int i=last;i>=0;--i) {
    const float len=std::max(1.f,std::min(at.x+width-x,part_width(i)));
    ImGui::PushID(i);
    ImGui::SetCursorScreenPos({x,at.y});
    const bool hit=ImGui::InvisibleButton("##crumb",{len,h});
    if (ImGui::IsItemHovered())ImGui::GetWindowDrawList()->AddRectFilled({x,at.y},{x+len,at.y+h},FOCUS);
    line(f_small,x+7*S,at.y+h*.5f,len-(i?20:12)*S,i?LABEL:TEXT,name(chain[i]));
    if(i)arrow(ImGui::GetWindowDrawList(),{x+len-7*S,at.y+h*.5f},3*S,true,MUTED);
    tip(i?tb_narrow(chain[i].wstring()):"Edit path   Ctrl+L");
    if(hit) {if(i)b.navigate(chain[i]);else b.edit_path();}
    ImGui::PopID();
    x+=len;
  }
  if(at.x+width>x+S) {
    ImGui::SetCursorScreenPos({x,at.y});
    if(ImGui::InvisibleButton("##address_blank",{at.x+width-x,h}))b.edit_path();
  }
}
void navigation(Browser& b,bool sidebar) {
  const auto& io=ImGui::GetIO();
  if (b.review) {
    if(button("Back to files",120*S)) b.toggle_review();
    ImGui::SameLine();ImGui::AlignTextToFramePadding();ImGui::TextDisabled("Uncheck files to leave them out.");
    return;
  }
  if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_L,false))b.edit_path();
  if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F,false))b.editing=b.focus_path=false;
  if (icon_button("##prev_folder",Icon::Back,"Back   Alt+Left",b.history_at>0))b.history_move(-1);
  ImGui::SameLine();
  if (icon_button("##next_folder",Icon::Next,"Forward   Alt+Right",b.history_at+1<static_cast<int>(b.history.size())))b.history_move(1);
  ImGui::SameLine();
  if (icon_button("##parent",Icon::Up,"Up a folder   Backspace",!b.dir.empty()))b.up();
  ImGui::SameLine();
  if(!sidebar) {
    if(button("Places",66*S)) ImGui::OpenPopup("##places");
    if(ImGui::BeginPopup("##places")){shortcuts(b,false);ImGui::EndPopup();}
    ImGui::SameLine();
  }
  const auto pos=ImGui::GetCursorScreenPos();
  const float suffix=(b.editing?48:64)*S;
  const float w=std::max(40*S,ImGui::GetContentRegionAvail().x-suffix-ImGui::GetStyle().ItemSpacing.x);
  const bool editing=b.editing;
  bool enter=false;
  if(editing) {
    if(b.focus_path){b.focus_path=false;ImGui::SetKeyboardFocusHere();}
    ImGui::SetNextItemWidth(w);
    enter=ImGui::InputText("##address",b.address.data(),b.address.size(),
      ImGuiInputTextFlags_AutoSelectAll|ImGuiInputTextFlags_EnterReturnsTrue);
  } else breadcrumbs(b,w);
  ImGui::SameLine();
  ImGui::SetCursorScreenPos({pos.x+w+ImGui::GetStyle().ItemSpacing.x,pos.y});
  if(editing) {
    if(button("Go",suffix) || enter)b.go();
  } else if(button("Path",suffix))b.edit_path();
  if(!editing)tip("Type or paste a folder   Ctrl+L");
}
void search_row(Browser& b) {
  const bool choose=(b.many() || b.kind==Kind::Whole) && !b.review;
  const bool all=b.many() && !b.review;
  const float gap=ImGui::GetStyle().ItemSpacing.x;
  const float w=ImGui::GetContentRegionAvail().x;
  const float combo=(w<515*S?107:135)*S;
  const float side=(choose?combo+gap:0)+(all?73*S+gap:0)+(b.review?0:76*S+gap);
  const ImVec2 p=ImGui::GetCursorScreenPos();
  const float find=std::max(70*S,w-side), h=ImGui::GetFrameHeight();
  if(ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F,false))ImGui::SetKeyboardFocusHere();
  ImGui::SetNextItemWidth(find-(b.search[0]?h:0));
  if(ImGui::InputTextWithHint("##file_search",w>510*S?"Search this list   Ctrl+F":"Search",b.search,sizeof(b.search))){
    b.cursor=b.anchor=-1;
    if(!b.read.busy())b.rebuild();
  }
  if(b.search[0]) {
    ImGui::SameLine();ImGui::SetCursorScreenPos({p.x+find-h,p.y});
    if(icon_button("##clear_filter",Icon::Cross,"Clear search")){
      b.search[0]=0;if(!b.read.busy())b.rebuild();
    }
  }
  if(b.review)return;
  ImGui::SameLine();ImGui::SetCursorScreenPos({p.x+find+gap,p.y});
  if(choose) {
    ImGui::SetNextItemWidth(combo);
    if(ImGui::Combo("##types",&b.filter,b.many()?"All types\0Images\0Colors\0":"All scripts\0Fighter\0Object\0"))
      if(!b.read.busy()) b.rebuild();
    ImGui::SameLine();
  }
  if(all) {
    if(button("All shown",73*S,b.listed_files>0 && !b.read.busy()))b.select_shown();
    tip("Select every matching file in this folder   Ctrl+A");
    ImGui::SameLine();
  }
  if(button("Refresh",76*S)) {
    if(b.catalog())b.refresh_catalog=true;
    else b.navigate(b.dir,false,true);
  }
}
struct Columns {
  float date=0,size=0,detail=0;
  explicit Columns(Browser& b,float w) {
    if(b.catalog()) detail=std::min(w*.29f,150*S);
    else if(!b.review && !b.dir.empty()) {
      if(w>=390*S) date=141*S;
      if(w>=330*S) size=81*S;
    }
  }
};
std::string type_label(Type type){
  switch(type){
    case Type::Object:return "Object script";
    case Type::Fighter:return "Fighter script";
    case Type::Recolor:return "Recolor";
    default:return "Saved edits";
  }
}
void column_header(Browser& b,const Columns& cols) {
  const auto p=ImGui::GetCursorScreenPos();
  const float h=27*S;
  const float w=ImGui::GetContentRegionAvail().x;
  auto* dl=ImGui::GetWindowDrawList();
  dl->AddRectFilled(p,{p.x+w,p.y+h},SECTION);
  auto header=[&](float x,float len,const char* label,Order order){
    ImGui::SetCursorScreenPos({x,p.y});
    if(ImGui::InvisibleButton(label,{len,h}) && !b.read.busy())b.sort(order);
    const bool active=b.order==order;
    if(ImGui::IsItemHovered())dl->AddRectFilled({x,p.y},{x+len,p.y+h},HOVER);
    line(f_small,x+8*S,p.y+h*.5f,len-18*S,active?TEXT:MUTED,label);
    if(active){
      const float ax=x+text_w(f_small,label)+18*S,cy=p.y+h*.5f;
      const float dy=b.descending?3*S:-3*S;
      dl->AddTriangleFilled({ax-4*S,cy-dy},{ax+4*S,cy-dy},{ax,cy+dy},RED_TEXT);
    }
  };
  const float end=p.x+w-ImGui::GetStyle().ScrollbarSize;
  const float right=end-cols.date-cols.size-cols.detail;
  header(p.x,right-p.x,b.review?"Path":"Name",Order::Name);
  if(cols.date)header(right,cols.date,"Modified",Order::Modified);
  if(cols.size)header(end-cols.size,cols.size,"Size",Order::Size);
  if(cols.detail)line(f_small,right+8*S,p.y+h*.5f,cols.detail-10*S,MUTED,"Type");
}
bool list(Browser& b,float height){
  bool submit=false;
  const auto origin=ImGui::GetCursorScreenPos();
  const float w=ImGui::GetContentRegionAvail().x;
  const Columns cols(b,w);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{0,0});
  column_header(b,cols);
  ImGui::SetCursorScreenPos({origin.x,origin.y+27*S});
  ImGui::PushStyleColor(ImGuiCol_ChildBg,(appearance::active?appearance::popup:RGBA(7,10,19)));
  if(ImGui::BeginChild("##files",{w,std::max(1.f,height-27*S)},ImGuiChildFlags_None,ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
    if(b.reset_scroll) {ImGui::SetScrollY(0.f);b.reset_scroll=false;}
    if (b.read.busy() || b.shown.empty()) {
      const std::string msg=b.read.busy()?"Reading folder...":b.search[0]?"No matches. Clear the search to see the full list.":
        !b.error.empty()?"This folder could not be read.":!b.empty_hint.empty()?b.empty_hint:
        b.review?"No files selected.":b.filter?"No files of this type.":"No folders or supported files here.";
      ImGui::SetCursorPos({12*S,14*S});ImGui::PushTextWrapPos(ImGui::GetWindowWidth()-28*S);
      ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(MUTED),"%s",msg.c_str());ImGui::PopTextWrapPos();
    } else {
      const float h=std::ceil(b.review?f_body->FontSize+f_small->FontSize+15*S:std::max((tight?27:31)*S,f_body->FontSize+7*S));
      ImGuiListClipper clip;
      clip.Begin(static_cast<int>(b.shown.size()),h);
      if(b.reveal && b.valid(b.cursor))clip.IncludeItemByIndex(b.cursor);
      auto* dl=ImGui::GetWindowDrawList();
      while (clip.Step()) {
        for (int i=clip.DisplayStart;i<clip.DisplayEnd;++i) {
          const auto& e=b.entry(i);
          ImGui::PushID(i);
          const ImVec2 p=ImGui::GetCursorScreenPos();
          const auto len=ImGui::GetContentRegionAvail().x;
          const bool hit=ImGui::InvisibleButton("##entry",{std::max(1.f,len),h});
          const bool hover=ImGui::IsItemHovered();
          // ImGui counts clicks by screen position. A freshly opened picker
          // or folder can put a *different* file under the previous click.
          const bool twice=hover && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && same(b.last_click,e.path);
          const bool selected=b.picked.count(e.path)!=0;
          if(twice) {
            if(e.folder() || !b.many()){b.select(i);submit=true;}
            b.last_click.clear();
            ImGui::ClearActiveID();
          } else if(hit) {
            b.last_click=e.path;
            b.select(i,ImGui::GetIO().KeyShift,ImGui::GetIO().KeyCtrl);
          }
          if((b.cursor==i && e.folder()) || selected) {
            dl->AddRectFilled(p,{p.x+len,p.y+h},CURSOR);
            dl->AddRectFilled(p,{p.x+3*S,p.y+h},RED);
          } else if(i&1) dl->AddRectFilled(p,{p.x+len,p.y+h},(appearance::active?appearance::alpha(TEXT,6):RGBA(255,255,255,4)));
          if(hover)dl->AddRectFilled(p,{p.x+len,p.y+h},HOVER);
          if(b.cursor==i && b.many())dl->AddRect(p,{p.x+len,p.y+h},b.error.empty()?RED_LINE:CAUTION);
          const float cy=p.y+h*.5f;
          const float right=p.x+len-cols.date-cols.size-cols.detail;
          float x=p.x+10*S;
          if(b.many() && !e.folder()) {
            const ImVec2 a{x,cy-7*S};
            dl->AddRectFilled(a,{x+14*S,cy+7*S},selected?RED:CHIP);
            dl->AddRect(a,{x+14*S,cy+7*S},selected?RED:MUTED);
            if(selected)ImGui::RenderCheckMark(dl,{x+S,cy-6*S},ON_ACCENT,12*S);
          } else glyph(x,cy,e.folder(),e.folder()?(appearance::active?CAUTION:RGBA(232,190,112)):MUTED);
          x+=24*S;
          line(f_body,x,cy-(b.review?(f_small->FontSize+3*S)*.5f:0.f),right-x-8*S,selected||hover||e.folder()?TEXT:LABEL,e.label,true);
          if(b.review) {
            auto parent=e.path.parent_path();
            auto folder=tb_narrow(parent.wstring());
            if(text_w(f_small,folder)>right-x-8*S) {
              auto tail=parent.filename();
              while(parent!=parent.root_path()) {
                parent=parent.parent_path();
                const Path more=parent.filename()/tail;
                if(text_w(f_small,"...\\"+tb_narrow(more.wstring()))>right-x-8*S)break;
                tail=more;
              }
              folder="...\\"+tb_narrow(tail.wstring());
            }
            line(f_small,x,cy+(f_body->FontSize+3*S)*.5f,right-x-8*S,MUTED,folder);
          }
          const auto date=when(e.modified);
          if(cols.date)line(f_small,right+8*S,cy,cols.date-10*S,MUTED,date);
          if(cols.size && !e.folder())line(f_small,right+cols.date+8*S,cy,cols.size-9*S,MUTED,bytes(e.size));
          if(cols.detail)line(f_small,right+8*S,cy,cols.detail-10*S,MUTED,type_label(e.type));
          if (hover) {
            std::string desc=tb_narrow(e.path.wstring());
            if (!b.catalog() && !b.review && !date.empty())desc+="\n"+date+(e.folder()?"":"    "+bytes(e.size));
            tip(desc);
          }
          if(i==b.cursor && b.reveal) ImGui::SetScrollHereY(.5f);
          ImGui::PopID();
        }
      }
      b.reveal=false;
    }
  }
  ImGui::EndChild();
  ImGui::PopStyleColor(); ImGui::PopStyleVar();
  return submit;
}

bool keys(Browser& b) {
  const auto& io=ImGui::GetIO();
  if (b.editing || b.read.busy() || ImGui::IsAnyItemActive() || io.WantTextInput ||
      !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))return false;
  if(!b.catalog() && !b.review) {
    if(ImGui::IsKeyPressed(ImGuiKey_Backspace,false))b.up();
    if(io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_LeftArrow,false))b.history_move(-1);
    if(io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_RightArrow,false))b.history_move(1);
  }
  if(b.shown.empty())return false;
  if(b.many() && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A,false))b.select_shown();
  const int step=ImGui::IsKeyPressed(ImGuiKey_UpArrow)?-1:ImGui::IsKeyPressed(ImGuiKey_DownArrow)?1:0;
  if(step) {
    const int dest=b.cursor<0?0:std::clamp(b.cursor+step,0,static_cast<int>(b.shown.size())-1);
    if(!b.many() || io.KeyShift)b.select(dest,io.KeyShift);
    else b.cursor=dest;
    b.reveal=true;
  }
  if(b.many() && ImGui::IsKeyPressed(ImGuiKey_Space,false))b.select(b.cursor,io.KeyShift);
  return ImGui::IsKeyPressed(ImGuiKey_Enter,false)||ImGui::IsKeyPressed(ImGuiKey_KeypadEnter,false);
}
void footer(Browser& b,bool& cancel,bool& submit) {
  const auto p=ImGui::GetCursorScreenPos();
  const float w=ImGui::GetContentRegionAvail().x, gap=ImGui::GetStyle().ItemSpacing.x;
  auto* dl=ImGui::GetWindowDrawList();
  dl->AddLine({p.x,p.y-4*S},{p.x+w,p.y-4*S},BORDER);
  const bool many=b.many(), folder=b.on_folder();
  const char* label=folder?"Open folder":action(b.kind);
  const float primary=std::max(100*S,text_w(f_body,label)+24*S), secondary=78*S;
  const float left=w-primary-secondary-2*gap;
  if (!b.error.empty()) {
    ImGui::Dummy({left,38*S});
    draw_note(dl,"##file_error",b.error.c_str(),{p.x,p.y+3*S},left,35*S,CAUTION);
    tip(b.error);
  } else if(many && (!b.picked.empty() || b.review)) {
    ImGui::PushFont(f_small);
    const auto count=std::to_string(b.picked.size())+" selected";
    const auto review_label=b.review?count:"Review   "+count;
    if(button(review_label.c_str(),std::min(left-gap-62*S,155*S),!b.review && !b.read.busy()))b.toggle_review();
    ImGui::SameLine();
    if(button("Clear",62*S)) {b.picked.clear();b.cursor=b.anchor=-1;if(b.review)b.toggle_review();}
    ImGui::PopFont();
  } else {
    const std::string counts=b.read.busy()?"Reading folder...":std::to_string(b.shown.size())+(b.shown.size()==1?" item":" items");
    const auto info=b.valid(b.cursor)?b.entry(b.cursor).label:counts;
    std::string help=folder?"Double-click a folder to open it.":many?"Click to select. Shift selects a range.":"Double-click a file or press Enter.";
    if(!b.picked.empty() && b.in_menu() && !same(b.dir,b.home))help=b.kind==Kind::Font?"Keeps a copy in StriveLabs_fonts.":"Keeps a copy in recordings.";
    if(b.kind==Kind::Recolor)help="Review before replacing the current color.";
    if(b.kind==Kind::SlotFx)help="Temporary preview. Your saved colors stay unchanged.";
    if(b.in_profile())help=b.kind==Kind::Mix?"Preview a mix before playing or loading.":"Preview the five slots before loading.";
    ImGui::Dummy({left,38*S});
    if(text_w(f_body,info)>left)draw_note(dl,"##chosen_name",info.c_str(),p,left,38*S,TEXT);
    else {
      line(f_body,p.x,p.y+9*S,left,TEXT,info);
      line(f_small,p.x,p.y+28*S,left,MUTED,help);
    }
    tip((b.valid(b.cursor)?tb_narrow(b.entry(b.cursor).path.wstring()):info)+"\n"+help);
  }
  ImGui::SameLine();
  ImGui::SetCursorScreenPos({p.x+left+gap,p.y+3*S});
  if(button("Cancel",secondary))cancel=true;
  ImGui::SameLine();
  ImGui::PushID("confirm");
  if(button(label,primary,!b.read.busy() && !b.editing && (folder || !b.picked.empty()),true))submit=true;
  ImGui::PopID();
}

Pick draw(bool valid=true) {
  auto& b=browser; Pick result;
  b.last_frame=ImGui::GetFrameCount();
  if (!b.opened())return result;
  if (b.requested) {
    if(!valid) {b.clear();return result;}
    ImGui::OpenPopup(window_name); b.requested=false;
  }
  if(!ImGui::IsPopupOpen(window_name)) {b.clear();return result;}
  PresetStyle style;
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{7*S,5*S});
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{6*S,6*S});
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize,12*S);
  ImGui::PushStyleColor(ImGuiCol_Text,TEXT);
  ImGui::PushStyleColor(ImGuiCol_ScrollbarBg,(appearance::active?CHIP:RGBA(5,8,15,140)));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab,(appearance::active?MUTED:RGBA(66,76,100)));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered,(appearance::active?LABEL:RGBA(94,106,133)));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive,RED_TEXT);
  const auto* vp=ImGui::GetMainViewport();
  const ImVec2 cap{std::max(120.f,vp->WorkSize.x-16*S),std::max(120.f,vp->WorkSize.y-16*S)};
  const ImVec2 min{std::min(492*S,cap.x),std::min(365*S,cap.y)};
  ImGui::SetNextWindowSizeConstraints(min,cap);
  const float width=(b.catalog()?660:tight?778:836)*S;
  const float height=(b.catalog()?445:tight?485:538)*S;
  const bool resized=b.scale>0 && (std::abs(b.scale-S)>.0001f || b.display.x!=vp->WorkSize.x || b.display.y!=vp->WorkSize.y);
  if(resized) {
    ImGui::SetNextWindowSize({std::round(b.units.x*S),std::round(b.units.y*S)},ImGuiCond_Always);
    ImGui::SetNextWindowPos({vp->WorkPos.x+b.center.x*vp->WorkSize.x,vp->WorkPos.y+b.center.y*vp->WorkSize.y},
                            ImGuiCond_Always,{.5f,.5f});
  } else {
    ImGui::SetNextWindowSize({std::min(width,cap.x),std::min(height,cap.y)},ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(vp->GetWorkCenter(),ImGuiCond_Appearing,{.5f,.5f});
  }
  const auto flags=ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse;
  if (ImGui::BeginPopupModal(window_name,nullptr,flags)) {
    const auto corner=ImGui::GetWindowPos(), size=ImGui::GetWindowSize();
    const auto lo=vp->WorkPos;
    const ImVec2 hi{std::max(lo.x,lo.x+vp->WorkSize.x-size.x),std::max(lo.y,lo.y+vp->WorkSize.y-size.y)};
    if(corner.x<lo.x || corner.y<lo.y || corner.x>hi.x || corner.y>hi.y)
      ImGui::SetWindowPos({std::clamp(corner.x,lo.x,hi.x),std::clamp(corner.y,lo.y,hi.y)});
    const auto at=ImGui::GetWindowPos();
    if(!resized && vp->WorkSize.x>0 && vp->WorkSize.y>0) {
      if(!b.scale || std::abs(std::round(b.units.x*S)-size.x)>.5f) b.units.x=size.x/S;
      if(!b.scale || std::abs(std::round(b.units.y*S)-size.y)>.5f) b.units.y=size.y/S;
      b.center={(at.x-lo.x+size.x*.5f)/vp->WorkSize.x,(at.y-lo.y+size.y*.5f)/vp->WorkSize.y};
    }
    b.display=vp->WorkSize;b.scale=S;
    auto* dl=ImGui::GetWindowDrawList();
    dl->AddRectFilled(at,{at.x+size.x,at.y+3*S},RED);
    b.step();
    const auto p=ImGui::GetCursorScreenPos();
    const float w=ImGui::GetContentRegionAvail().x,h=ImGui::GetFrameHeight();
    const float gap=ImGui::GetStyle().ItemSpacing.y;
    const float title_w=text_w(f_title,title(b.kind));
    line(f_title,p.x,p.y+h*.5f,w-h-10*S,TEXT,title(b.kind));
    if(line(f_small,p.x+title_w+15*S,p.y+h*.5f,w-title_w-h-23*S,MUTED,b.subtitle) &&
       ImGui::IsMouseHoveringRect(p,{p.x+w-h,p.y+h}) && ImGui::BeginTooltip()) {
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+std::min(w,420*S));
      ImGui::TextUnformatted(b.subtitle.c_str());ImGui::PopTextWrapPos();ImGui::EndTooltip();
    }
    ImGui::SetCursorScreenPos({p.x+w-h,p.y});
    bool cancel=icon_button("##close",Icon::Cross,"Cancel   Esc");
    const bool editing=b.editing;
    if(ImGui::IsKeyPressed(ImGuiKey_Escape,false)) {
      if(editing){b.editing=b.focus_path=false;b.error.clear();}
      else cancel=true;
    }
    const bool sidebar=!b.catalog() && !b.review && w>=636*S;
    if(!b.catalog())navigation(b,sidebar);
    const auto top=ImGui::GetCursorScreenPos();
    const float content=std::max(124*S,ImGui::GetContentRegionAvail().y-41*S-gap);
    if(sidebar) {
      ImGui::PushStyleColor(ImGuiCol_ChildBg,(appearance::active?CHIP:RGBA(13,18,31)));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{9*S,10*S});
      if(ImGui::BeginChild("##places_side",{136*S,content},ImGuiChildFlags_AlwaysUseWindowPadding))shortcuts(b,true);
      ImGui::EndChild();ImGui::PopStyleVar();ImGui::PopStyleColor();
      ImGui::SameLine();
    }
    const float origin=ImGui::GetCursorScreenPos().x;
    bool submit=!editing && keys(b);
    search_row(b);
    ImGui::SetCursorScreenPos({origin,top.y+h+gap});
    submit=list(b,content-h-gap)||submit;
    ImGui::SetCursorScreenPos({top.x,top.y+content+gap});
    footer(b,cancel,submit);
    if (!valid || cancel || (submit && b.confirm(result))) {
      ImGui::CloseCurrentPopup();b.clear();
    }
    ImGui::EndPopup();
  } else b.clear();
  ImGui::PopStyleColor(5);ImGui::PopStyleVar(3);
  return result;
}
} // file_ui

#include "recording_dialog.inc"

void file_window_draw(bool menu_showing) {
  using namespace file_ui;
  auto& host=ModMenu::instance();
  auto& b=browser;
  const int request=host.takeFileWindow();
  if(request && !b.opened() && (menu_showing || g_timeline_visible)) {
    const bool font=request==2;
    const auto home=host.fileWindowDir(font);
    b.open(font?Kind::Font:Kind::Recording,home,home,font?"TTF and OTF   /   Meters and Frame Bar":"TXT   /   Training recordings");
    b.from_menu=menu_showing;
  }
  if (!b.in_menu())return;
  const auto result=file_ui::draw(b.from_menu?menu_showing:g_timeline_visible.load());
  if (result.files.size()==1)host.fileWindowPick(result.files[0],result.kind==Kind::Font);
}
