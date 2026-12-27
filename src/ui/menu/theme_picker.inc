// Compact theme selector. Left and right on the settings row also work on a pad.
namespace appearance {
  void swatches(ImDrawList* dl, int index, ImVec2 pos, float w, float h) {
    const auto* t = find(index);
    const ImU32 inks[4] = {
      t ? t->colors.panel_ : RGBA(4,6,14), t ? t->colors.chip_ : RGBA(24,29,44),
      t ? t->colors.red_ : RGBA(255,0,0), t ? t->colors.text_ : RGBA(232,234,240)
    };
    for(int j=0;j<4;++j)
      dl->AddRectFilled({pos.x+w*j/4,pos.y},{pos.x+w*(j+1)/4,pos.y+h},alpha(inks[j],255));
    dl->AddRect(pos,{pos.x+w,pos.y+h},BORDER);
  }

  float picker(ImDrawList* dl, const MenuRowView& r, int row, float right, float cy,
               const RowFlow& m, const std::function<void(MenuClick)>& sendf) {
    using T=MenuClick::Type;
    const float x=right-m.width, half=m.control_h*.5f, step=24*S;
    auto change = [&](bool next) {
      const ImVec2 a{next ? right-step : x,cy-half}, b{a.x+step,cy+half};
      if(clicked_rect(next?"theme_next":"theme_prev",a,b)) sendf(MenuClick{T::Row,row,int(next)});
      const bool hovered=ImGui::IsItemHovered();
      dl->AddRectFilled(a,b,hovered ? FOCUS : CHIP,radius);
      arrow(dl,{a.x+step*.5f,cy},4*S,next,hovered ? TEXT : LABEL);
    };
    change(false); change(true);
    const ImVec2 a{x+step+4*S,cy-half}, b{right-step-4*S,cy+half};
    if (clicked_rect("theme_list",a,b)) ImGui::OpenPopup("##theme_library");
    const bool over = ImGui::IsItemHovered();
    dl->AddRectFilled(a,b,over ? FOCUS : CHIP,radius);
    dl->AddRect(a,b,over ? RED_TEXT : BORDER,radius);
    dl->PushClipRect(a,b,true);
    swatches(dl,r.choice,{a.x+6*S,cy-6*S},30*S,12*S);
    wrap_text(dl,f_small,{a.x+41*S,cy-m.value_h*.5f},TEXT,r.value.c_str(),std::max(1.f,m.width-116*S));
    dl->AddTriangleFilled({b.x-13*S,cy-2*S},{b.x-5*S,cy-2*S},{b.x-9*S,cy+3*S},RED_TEXT);
    dl->PopClipRect();
    if(over)ImGui::SetTooltip("%s","Browse themes");
    if(!ImGui::IsPopupOpen("##theme_library"))return x;

    PresetStyle scope;
    const auto screen=ImGui::GetIO().DisplaySize;
    const float w=std::min(382*S,screen.x-12*S), h=std::min(424*S,screen.y-12*S);
    auto clamp = [&](float at, float edge) { return std::clamp(at,6*S,std::max(6*S,edge-6*S)); };
    ImGui::SetNextWindowPos({clamp(b.x-w,screen.x-w),clamp(b.y+4*S,screen.y-h)},ImGuiCond_Always);
    ImGui::SetNextWindowSize({w,h},ImGuiCond_Always);
    if (ImGui::BeginPopup("##theme_library",ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings)) {
      static char query[96]{};
      static int group=0;
      const bool entering=ImGui::IsWindowAppearing();
      if(entering){query[0]=0;group=0;}
      ImGui::TextUnformatted("Theme");
      ImGui::SameLine();
      ImGui::TextDisabled("48 ImThemes designs");
      ImGui::SetNextItemWidth(-1);
      if(entering) ImGui::SetKeyboardFocusHere();
      const bool changed=ImGui::InputTextWithHint("##filter_theme","Search name or designer",query,sizeof(query));
      const bool pickFirst=ImGui::IsItemActive() &&
         (ImGui::IsKeyPressed(ImGuiKey_Enter,false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter,false)) && query[0];
      bool reset=changed;
      const char* filters[]={"All","Dark","Light"};
      for(int f=0;f<3;++f) {
        if (f) ImGui::SameLine();
        if (f==group) {ImGui::PushStyleColor(ImGuiCol_Button,FOCUS);ImGui::PushStyleColor(ImGuiCol_Text,RED_TEXT);}
        const bool action=ImGui::Button(filters[f],{(w-42*S)/3.f,27*S});
        if(f==group) ImGui::PopStyleColor(2);
        if(action){group=f;reset=true;}
      }
      const auto lower=[](std::string s){
        for(char& c:s) if(c>='A' && c<='Z')c+=char('a'-'A');
        return s;
      };
      const std::string needle=lower(query);
      int selected=-1,shown=0;
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{0,0});
      if(ImGui::BeginChild("##theme_choices",{0,-36*S})) {
        if(reset)ImGui::SetScrollY(0);
        for(int i=0;i<count;++i){
          const Theme* t=find(i);
          const char* name=t?t->name:"StriveLabs";
          if(group==1 && t && t->light)continue;
          if(group==2 && (!t || !t->light))continue;
          if(needle.size() && lower(std::string(name)+" "+(t?t->author:"original")).find(needle)==std::string::npos)continue;
          ++shown;
          ImGui::PushID(i);
          const float available=ImGui::GetContentRegionAvail().x;
          const float label=std::max(1.f,available-88*S);
          const float ht=wrap_height(f_body,name,label);
          const float line=std::max(33*S,ht+10*S);
          auto* canvas=ImGui::GetWindowDrawList();
          const auto pos=ImGui::GetCursorScreenPos();
          if(ImGui::InvisibleButton("pick",{std::max(available,1.f),line}) || (shown==1 && pickFirst)) selected=i;
          if(entering && i==r.choice)ImGui::SetScrollHereY(.4f);
          if(ImGui::IsItemVisible()){
            const bool hover=ImGui::IsItemHovered();
            const ImVec2 end(pos.x+available,pos.y+line);
            if(i==r.choice||hover)canvas->AddRectFilled(pos,end,hover?FOCUS:CURSOR,radius);
            swatches(canvas,i,{pos.x+7*S,pos.y+(line-16*S)*.5f},48*S,16*S);
            wrap_text(canvas,f_body,{pos.x+65*S,pos.y+(line-ht)*.5f},TEXT,name,label);
            if(i==r.choice) ImGui::RenderCheckMark(canvas,{end.x-19*S,pos.y+line*.5f-6*S},RED_TEXT,12*S);
            if(hover && t) ImGui::SetTooltip("%s  /  %s",t->author,t->light?"Light":"Dark");
          }
          ImGui::PopID();
        }
        if(!shown)ImGui::TextDisabled("No matching themes");
      }
      ImGui::EndChild();
      ImGui::PopStyleVar();
      if(ImGui::Button("Restore StriveLabs",{-1,28*S})) selected=0;
      if(selected>=0){
        if(selected!=r.choice)sendf(MenuClick{T::SetChoice,row,selected});
        ImGui::CloseCurrentPopup();
      }
      ImGui::EndPopup();
    }
    return x;
  }
}
