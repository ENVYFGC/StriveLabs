// This window never reads or writes the game's slot array. Requests go to
// RecordingProfiles on the game thread with the revision the player saw.
namespace recording_ui {
using Action=MenuClick::Type;
constexpr char title[]="Mixtree recordings###sl_recording_profiles";
struct Panel {
  unsigned revision=0;
  int seen=-1;
  bool from_menu=false, mix=true, keep=false, pending=false, show_notice=false;
  std::array<uint32_t,5> weights{};
  char name[321]{};
  void send(Action type, std::string query={}) {
    if(pending)return;
    MenuClick c{type};
    c.page=9; // Recordings, including the timeline when F5 is closed
    c.a=mix?1:0;c.b=keep?1:0;c.id=revision;
    c.query=std::move(query);c.weights=weights;
    ModMenu::instance().click(c);
    pending=true;
  }
  void dismiss() {
    if(file_ui::browser.in_profile())file_ui::Frame::dismiss();
    const auto* window=ImGui::FindWindowByName(title);
    const auto& stack=ImGui::GetCurrentContext()->OpenPopupStack;
    for(int i=stack.Size-1;window && i>=0;--i)if(stack[i].Window==window) {
      ImGui::ClosePopupToLevel(i,true);break;
    }
    *this=Panel{};
    ModMenu::instance().setFileWindowOpen(false);
  }
};
Panel panel;
struct Watch {
  ~Watch() {
    if(panel.revision && panel.seen!=ImGui::GetFrameCount())panel.dismiss();
  }
};
void wrapped(const std::string& label,ImU32 color=LABEL) {
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+std::max(1.f,ImGui::GetContentRegionAvail().x));
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(color),"%s",label.c_str());
  ImGui::PopTextWrapPos();
}
void cell(const std::string& label,ImU32 ink=TEXT,ImFont* face=nullptr) {
  const auto at=ImGui::GetCursorScreenPos();
  float w=std::max(1.f,ImGui::GetContentRegionAvail().x),h=ImGui::GetFrameHeight();
  bool cut=file_ui::line(face?face:f_body,at.x,at.y+h*.5f,w,ink,label);
  ImGui::Dummy({w,h});
  if(cut)file_ui::tip(label);
}
std::string percent(uint32_t weight,uint64_t total) {
  if(!weight || !total)return "Off";
  if(weight==total)return "100%";
  const double pct=100.0*weight/total;
  if(pct<.05)return "<0.1%";
  if(pct>99.95)return ">99.9%";
  char result[20]{};
  snprintf(result,sizeof(result),(uint64_t(weight)*100)%total ? "%.1f%%":"%.0f%%",pct);
  return result;
}
int digitsOnly(ImGuiInputTextCallbackData* d) {
  return d->EventChar>='0' && d->EventChar<='9' ? 0 : 1;
}
void weight(int index) {
  auto& number=panel.weights[index];
  const float h=ImGui::GetFrameHeight();
  const float gap=3*S;
  const float w=ImGui::GetContentRegionAvail().x;
  const bool buttons=w>=h*2+gap*2+56*S;
  if(buttons) {
    if(file_ui::button("-",h,number>0))--number;
    ImGui::SameLine(0,gap);
  }
  ImGui::SetNextItemWidth(buttons?w-2*(h+gap):w);
  char input[11]{};
  snprintf(input,sizeof(input),"%u",number);
  if(ImGui::InputText("##weight",input,sizeof(input),
      ImGuiInputTextFlags_AutoSelectAll|ImGuiInputTextFlags_CallbackCharFilter|ImGuiInputTextFlags_CharsDecimal,digitsOnly)) {
    const auto raw=std::strtoull(input,nullptr,10);
    number=static_cast<uint32_t>(std::min<uint64_t>(raw,UINT32_MAX));
  }
  file_ui::tip("Type a weight. Zero skips this slot during playback and export.");
  if(buttons){
    ImGui::SameLine(0,gap);
    if(file_ui::button("+",h,number<UINT32_MAX))++number;
  }
}
struct Counts {
  int recorded=0,incoming=0,erased=0,enabled=0;
  uint64_t total=0;
};
Counts count(const RecordingProfileView& view) {
  Counts c;
  for(size_t i=0;i<view.current.size();++i){
    const bool full=!view.current[i].empty();
    const bool incoming=!view.incoming[i].empty();
    c.recorded+=full;c.incoming+=incoming;c.erased+=full&&!incoming;
    if(view.review?incoming:full){c.total+=panel.weights[i];c.enabled+=panel.weights[i]!=0;}
  }
  return c;
}
void slots(const RecordingProfileView& v,const Counts& c) {
  const bool review=v.review, weighted=!review && panel.mix;
  const auto avail=ImGui::GetContentRegionAvail().x;
  const int cols=review || weighted ? 4:3;
  const auto flags=ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings;
  ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt,appearance::active ? HOVER : RGBA(24,30,47,138));
  ImGui::PushStyleColor(ImGuiCol_TableHeaderBg,SECTION);
  ImGui::PushStyleVar(ImGuiStyleVar_CellPadding,{7*S,3*S});
  if(ImGui::BeginTable("##drill_slots",cols,flags)) {
    ImGui::TableSetupColumn("Slot",ImGuiTableColumnFlags_WidthFixed,40*S);
    ImGui::TableSetupColumn(review?"Current":"Recording",ImGuiTableColumnFlags_WidthStretch,review?1.f:weighted?1.f:.65f);
    if(review) {
      ImGui::TableSetupColumn("Incoming",ImGuiTableColumnFlags_WidthStretch,1.f);
      ImGui::TableSetupColumn("Result",ImGuiTableColumnFlags_WidthStretch,1.f);
    } else if(weighted) {
      ImGui::TableSetupColumn("Weight",ImGuiTableColumnFlags_WidthFixed,avail>=444*S ? 158*S : 80*S);
      ImGui::TableSetupColumn("Chance",ImGuiTableColumnFlags_WidthFixed,avail>=480*S ? 120*S : 72*S);
    } else ImGui::TableSetupColumn("First inputs",ImGuiTableColumnFlags_WidthStretch,1.3f);
    ImGui::TableHeadersRow();
    for(int i=0;i<5;++i) {
      ImGui::PushID(i);
      const bool full=!v.current[i].empty(), fresh=!v.incoming[i].empty();
      ImGui::TableNextRow();
      ImGui::TableNextColumn();cell(std::to_string(i+1),full||fresh?TEXT:MUTED);
      ImGui::TableNextColumn();
      if(full && weighted && !v.openings[i].empty() && ImGui::GetContentRegionAvail().x>=144*S) {
        const auto p=ImGui::GetCursorScreenPos();
        const float height=ImGui::GetFrameHeight(),room=ImGui::GetContentRegionAvail().x;
        file_ui::line(f_body,p.x,p.y+height*.5f,91*S,TEXT,v.current[i]);
        file_ui::line(f_small,p.x+95*S,p.y+height*.5f,room-95*S,MUTED,v.openings[i]);
        ImGui::Dummy({room,height});file_ui::tip(v.openings[i]);
      } else cell(full?v.current[i]:"Empty",full?TEXT:MUTED);
      ImGui::TableNextColumn();
      if(review) {
        cell(fresh?v.incoming[i]:"Empty",fresh?TEXT:MUTED);
        ImGui::TableNextColumn();
        if(fresh)cell(v.mix_file?percent(panel.weights[i],c.total):full?"Replace":"Load",TEXT);
        else if(full && !panel.keep)cell("Clear",CAUTION);
        else cell(full?"Keep":"Empty",MUTED);
      } else if(weighted) {
        if(full)weight(i);else cell("-",DIM);
        ImGui::TableNextColumn();
        const auto value=full?panel.weights[i]:0u;
        const auto p=ImGui::GetCursorScreenPos();
        const auto room=ImGui::GetContentRegionAvail().x;
        if(full && room>=100*S){
          const auto dl=ImGui::GetWindowDrawList();
          const float left=p.x+66*S,y=p.y+ImGui::GetFrameHeight()*.5f;
          dl->AddRectFilled({left,y-2*S},{p.x+room,y+2*S},BORDER,2*S);
          if(value && c.total)dl->AddRectFilled({left,y-2*S},{left+(room-66*S)*std::min(1.f,float(value)/c.total),y+2*S},RED_TEXT,2*S);
        }
        cell(full?percent(value,c.total):"-",value?TEXT:MUTED);
      } else {
        cell(full ? (v.openings[i].empty()?"Wait":v.openings[i]) : "-",full?LABEL:DIM);
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  ImGui::PopStyleVar();ImGui::PopStyleColor(2);
}

bool draw(const MenuView& host) {
  using file_ui::button;
  auto& d=panel;
  auto& b=file_ui::browser;
  if(!host.recording_profile || !ModMenu::instance().fileWindowOpen() || host.mode!=1) {
    if(d.revision)d.dismiss();
    return false;
  }
  const auto& v=*host.recording_profile;
  if(!d.revision)d.from_menu=host.showing;
  if(!v.standalone && (d.from_menu?!host.showing:!g_timeline_visible.load())){
    d.dismiss();return false;
  }
  d.seen=ImGui::GetFrameCount();
  if(d.revision!=v.revision) {
    if(!d.revision || !v.failed || v.slots_changed)d.weights=v.weights;
    d.revision=v.revision;d.pending=false;d.show_notice=!v.notice.empty();
    if(v.review){d.mix=v.mix_file;d.keep=v.mix_file;}
  }
  if(b.in_profile()){
    auto selected=file_ui::draw();
    if(selected.files.size()==1)d.send(Action::ProfileReview,tb_narrow(selected.files.front()));
    return true;
  }
  if(b.opened()){d.dismiss();return false;}
  if(!ImGui::IsPopupOpen(title))ImGui::OpenPopup(title);
  PresetStyle style;
  const auto* vp=ImGui::GetMainViewport();
  const float w=std::max(120.f,std::min((tight?535.f:570.f)*S,vp->WorkSize.x-16*S));
  const float cap=std::max(120.f,vp->WorkSize.y-16*S);
  ImGui::SetNextWindowPos(vp->GetWorkCenter(),ImGuiCond_Always,{.5f,.5f});
  ImGui::SetNextWindowSizeConstraints({w,0},{w,cap});
  const auto flags=ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_AlwaysAutoResize|
                   ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize;
  bool browse=false;
  ImGui::PushStyleColor(ImGuiCol_Text,TEXT);
  ImGui::PushStyleColor(ImGuiCol_CheckMark,RED_TEXT);
  if(ImGui::BeginPopupModal(title,nullptr,flags)){
    const auto at=ImGui::GetWindowPos();
    ImGui::GetWindowDrawList()->AddRectFilled(at,{at.x+w,at.y+3*S},RED);
    const auto p=ImGui::GetCursorScreenPos();
    const float avail=ImGui::GetContentRegionAvail().x;
    const float h=ImGui::GetFrameHeight(), gap=ImGui::GetStyle().ItemSpacing.x;
    const bool tiny=avail<425*S;
    file_ui::line(f_title,p.x,p.y+h*.5f,avail-h-gap,TEXT,!v.review?"Mixtree recordings":v.mix_file?"Preview mix":"Review recordings");
    ImGui::SetCursorScreenPos({p.x+avail-h,p.y});
    bool close=file_ui::icon_button("##close_profiles",file_ui::Icon::Cross,"Close");
    if(ImGui::IsKeyPressed(ImGuiKey_Escape,false)) {
      if(v.review)d.send(Action::ProfileBack);
      else close=true;
    }
    if(close){d.send(Action::ProfileClose);ImGui::CloseCurrentPopup();}
    ImGui::BeginDisabled(d.pending);
    if(v.review) {
      wrapped(v.name,LABEL);
      const auto c=count(v);
      if(v.stream_only)wrapped(v.notice,LABEL);
      else slots(v,c);
      if(!v.stream_only && c.erased){
        ImGui::Checkbox("Keep my slots where the file is empty",&d.keep);
        if(!d.keep)wrapped(c.erased==1?"One current recording will be cleared.":
                         std::to_string(c.erased)+" current recordings will be cleared.",CAUTION);
      } else if(!v.mix_file)wrapped("You can undo this load until a recording changes or you leave Training.",MUTED);
      if(v.mix_file)wrapped("Play on "+v.stream_side+" without changing your slots or Round Call.",LABEL);
      ImGui::Separator();
      if(button("Back",85*S))d.send(Action::ProfileBack);
      if(!v.stream_only){
        ImGui::SameLine();
        const bool clears=c.erased && !d.keep;
        std::string label="Load "+std::to_string(c.incoming)+(clears ? ", clear "+std::to_string(c.erased) : c.incoming==1?" slot":" slots");
        const float remaining=ImGui::GetContentRegionAvail().x;
        if(button(label.c_str(),v.mix_file&&!tiny?(remaining-gap)*.5f:-1,true,!v.mix_file))d.send(Action::ProfileLoad);
      }
      if(v.mix_file){
        if(!tiny || v.stream_only)ImGui::SameLine();
        if(button("Play mix",-1,true,true))d.send(Action::ProfileStream);
      }
    } else {
      const float half=std::floor((avail-gap)*.5f);
      auto tab=[&](const char* label,bool mix,float width){
        const bool on=d.mix==mix;
        if(on)ImGui::PushStyleColor(ImGuiCol_Button,FOCUS);
        if(button(label,width) && !on){d.mix=mix;d.show_notice=false;}
        if(on){
          ImGui::PopStyleColor();
          const auto a=ImGui::GetItemRectMin(),z=ImGui::GetItemRectMax();
          ImGui::GetWindowDrawList()->AddRectFilled({a.x,z.y-2*S},z,RED_TEXT);
        }
      };
      tab("Mix slots",true,half);ImGui::SameLine();tab("All five slots",false,-1);
      if(d.mix) {
        if(button("Equal weights",132*S)){d.weights.fill(1);d.show_notice=false;}
        if(!tiny)ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        wrapped("Set a weight for each option. Zero skips a slot.",LABEL);
      } else {
        wrapped("Save a .slrec file with all five recordings, sides, lead-ins and empty slots.",LABEL);
      }
      const auto before=d.weights;
      slots(v,count(v));
      if(d.weights!=before)d.show_notice=false;
      const auto c=count(v);
      if(d.mix) {
        if(button("Play slot mix",-1,c.enabled>=2,true))d.send(Action::StreamSlots);
        if(c.enabled<2)
          wrapped("Give two different recordings a weight above zero to play a mix.",MUTED);
        else
          wrapped("Each play or reset picks from "+std::to_string(c.enabled)+" slots on "+v.stream_side+". No file needed.",LABEL);
        ImGui::Separator();
      }
      ImGui::SetNextItemWidth(-1.f);
      if(ImGui::InputTextWithHint("##drill_name","Drill name, e.g. Slayer 5K or throw",d.name,sizeof(d.name)))d.show_notice=false;
      const bool named=std::string_view(d.name).find_first_not_of(' ')!=std::string_view::npos;
      const bool ok=named && (d.mix?c.total>0:c.recorded>0);
      if(button(d.mix?"Open mix TXT":"Open profile",half))browse=true;
      ImGui::SameLine();
      if(button(d.mix?"Export mix TXT":"Save profile",-1,ok,!d.mix))d.send(Action::ProfileSave,d.name);
      if(v.can_undo && button("Undo load",-1))d.send(Action::ProfileUndo);
      ImGui::Separator();
      if(d.show_notice)wrapped(v.notice,v.failed?CAUTION:TEXT);
      else if(!c.recorded)wrapped("Record in Training or open a shared drill to get started.",MUTED);
      else if(d.mix && !c.total)wrapped("Set at least one weight above zero.",CAUTION);
      else if(d.mix)wrapped("Export saves a TXT to share. Open mix TXT previews a file.",MUTED);
      else wrapped("Share the file from ue4ss/recordings/profiles. Open profile previews all five slots.",MUTED);
      if(browse)ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::EndPopup();
  }
  ImGui::PopStyleColor(2);
  if(browse){
    auto home=ModMenu::instance().fileWindowDir(false);
    if(!d.mix)home/="profiles";
    b.open(d.mix?file_ui::Kind::Mix:file_ui::Kind::Profile,home,home,
        d.mix?"TXT   /   Weighted mixes and nested choices":"SLREC   /   Five training slots");
    b.last_frame=ImGui::GetFrameCount();
  }
  return true;
}
} // recording_ui
