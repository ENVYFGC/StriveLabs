  struct ReplaceColorDialog {
    enum Action { Import, Load, Copy, Reset, Restore, Part };
    Action action = Import;
    std::string slot, part, value, display;
    std::vector<std::string> dirty;
    int project = -1;
    bool requested = false;
    void review(const recolor_test::View& v, Action what, std::string file = {}, std::string name = {}) {
      if (v.effect_slot.empty() || v.exporting) return;
      action=what;
      project=v.project_id;
      slot=v.effect_slot;
      part=v.color_key;
      dirty=v.dirty_slots;
      value=std::move(file);
      display=std::move(name);
      requested=true;
    }
    void draw(const recolor_test::View& v) {
      const char* id="Review color change###review_color_change";
      if (requested) { requested=false; ImGui::OpenPopup(id); }
      if (!ImGui::IsPopupOpen(id)) return;
      const auto vp=ImGui::GetMainViewport();
      const float width=(std::min)(420*S,vp->WorkSize.x-24*S);
      ImGui::SetNextWindowSizeConstraints({width,0},{width,vp->WorkSize.y-30*S});
      ImGui::SetNextWindowPos(vp->GetCenter(),ImGuiCond_Always,{.5f,.5f});
      push_widget_style();
      bool visible=true;
      if (ImGui::BeginPopupModal(id,&visible,ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove)) {
        using recolor_test::slotLabel;
        const bool same = slot==v.effect_slot && project==v.project_id && dirty==v.dirty_slots &&
          (action!=Part || part==v.color_key) && (action!=Restore || value==v.previous_color);
        if (!same || v.confirm_close || !v.offer_recovery.empty()) ImGui::CloseCurrentPopup();
        else {
          const auto color=slotLabel(v.slot);
          const auto shown=v.effect_reset_info.ready?EffectResetDialog::target(v.effect_reset_info):v.title;
          ImGui::TextColored(editorInk({.55f,.85f,.79f,1}),"%s",shown.c_str());
          ImGui::Spacing();
          ImGui::PushTextWrapPos(0);
          std::string confirm;
          if (action==Part) {
            confirm="Reset "+display;
            ImGui::TextUnformatted(("Reset colors on "+display+"? Your paint, effects and other parts stay as they are.").c_str());
            ImGui::TextUnformatted("Save to keep the change. Undo brings the colors back.");
          } else {
            const auto dest=action==Copy?slotLabel(value):color;
            if (action==Copy) {
              confirm="Replace "+dest;
              ImGui::TextUnformatted(("Copy all edits from "+color+" onto "+dest+"? "+color+" stays intact.").c_str());
            } else if (action==Reset) {
              confirm="Reset "+color;
              ImGui::TextUnformatted(("Remove all Training edits for "+color+"?").c_str());
            } else if (action==Restore) {
              confirm="Restore "+color;
              ImGui::TextUnformatted(("Restore the previous saved version of "+color+"?").c_str());
            } else {
              confirm="Replace "+color;
              ImGui::TextUnformatted(("Replace "+color+" with "+(display.empty()?value:display)+"?").c_str());
            }
            ImGui::Spacing();
            ImGui::TextColored(editorInk({1,.82f,.37f,1}),"%s",("This changes the saved outfit, weapon, paint and effects for "+dest+". Bakes stay as they are.").c_str());
            if (!dirty.empty()) {
              std::string list;
              for (const auto& key:dirty) {
                const auto at=key.find('/');
                if (at!=std::string::npos) list+=(list.empty()?"":", ")+key.substr(0,at)+" "+slotLabel(key.substr(at+1));
              }
              ImGui::TextUnformatted(("Unsaved edits will be saved first for "+list+".").c_str());
            }
            ImGui::Spacing();
            ImGui::TextUnformatted(("StriveLabs backs up the current edits first. Use Restore previous color on "+dest+" to bring them back.").c_str());
          }
          ImGui::PopTextWrapPos();
          ImGui::Spacing();
          ImGui::Separator();
          ImGui::Spacing();
          if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape,false)) ImGui::CloseCurrentPopup();
          if (ImGui::GetItemRectMax().x+ImGui::CalcTextSize(confirm.c_str()).x+30*S < ImGui::GetWindowPos().x+width) ImGui::SameLine();
          ImGui::BeginDisabled(v.exporting || v.spot_busy || recolor_test::bakeQueueLeft()>0);
          if (ImGui::Button(confirm.c_str())) {
            switch(action) {
              case Copy: recolor_test::copyToSlot(v,value); break;
              case Import: recolor_test::importRecolor(v,value); break;
              case Load: recolor_test::loadPalette(v,value); break;
              case Reset: recolor_test::resetColor(v); g_pick_region=-1; break;
              case Restore: recolor_test::restorePreviousColor(v); break;
              case Part: recolor_test::resetPart(v); g_pick_region=-1; break;
            }
            ImGui::CloseCurrentPopup();
          }
          ImGui::EndDisabled();
        }
        ImGui::EndPopup();
      }
      pop_widget_style();
    }
  };
  static ReplaceColorDialog color_review;
