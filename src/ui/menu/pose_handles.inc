    // The overlay is a projected guide. It never changes collision boxes.
    // Rebuild the draft on the next frame. Preserve this frame's scroll extent
    // so the scrollbar and Apply button do not jump when drawing ends early.
    static void keepPoseScroll() {
      const float extent=ImGui::GetScrollMaxY();
      if(extent<=0.f)return;
      const float remaining=extent+ImGui::GetContentRegionAvail().y;
      if(remaining>0.f)ImGui::Dummy(ImVec2(0.f,remaining));
    }
    // A script-only draft must never be converted to animation keys or
    // retimed without a user action. Advancing the game preserves the draft.
    template<class Move>
    bool decoyScriptChoice(const box_editor::pose::Plan& plan,const pose_guide::History& h,
                           bool canMove,std::string& error,Move move) {
      namespace po=box_editor::pose;
      if(!error.empty())return false;
      const auto option=po::decoyChoice(plan,h,s,side);
      if(option==po::DecoyChoice::None)return false;
      error=po::allowsLegs(plan)?po::decoyKeyPrompt:"Restore the original move to use animation keys for F1-3.";
      if(!canMove || !mv.paused)return false;
      if(option==po::DecoyChoice::Step && ImGui::SmallButton("Step to F4 and keep draft")){
        ModMenu::instance().click(MenuClick{MenuClick::Type::TlStep});return true;
      }
      if(option==po::DecoyChoice::Move && ImGui::SmallButton("Move script draft to F4-6")){
        move();return true;
      }
      return false;
    }
    // This bar sits outside the scrolling body. It can change the view only.
    static void animationModes(bool& advanced,float width) {
      if(editor_keys::pressed(binds::ANIM_MODE))advanced=!advanced;
      const auto& style=ImGui::GetStyle();
      const float w=(std::max)(1.f,(width-style.ItemSpacing.x)*.5f);
      auto mode=[&](const char* label,bool value,const char* tip){
        const bool selected=value==advanced;
        if(!selected)ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        if(ImGui::Button(label,{w,0.f}))advanced=value;
        if(!selected)ImGui::PopStyleColor();
        if(advanced==value){
          auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();
          auto* draw=ImGui::GetWindowDrawList();
          const float check=ImGui::GetFontSize()*.75f;
          if(w>ImGui::CalcTextSize(label).x+4*check)
            ImGui::RenderCheckMark(draw,{a.x+.65f*check,(a.y+b.y-check)*.5f},ImGui::GetColorU32(ImGuiCol_Text),check);
          a.y=b.y-(std::max)(2.f,ImGui::GetFontSize()*.13f);
          draw->AddRectFilled(a,b,ImGui::GetColorU32(ImGuiCol_CheckMark));
        }
        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",tip);
      };
      ImGui::PushID("animation_modes");
      mode("Quick",false,"Pose the fighter and adjust the range. All keys stay in the draft.");
      ImGui::SameLine();
      mode("Advanced",true,"Edit keyframes, paths, camera and weapons in the same draft.");
      ImGui::PopID();
    }
