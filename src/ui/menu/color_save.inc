    void save_bar() {
      const bool multi = v.dirty_slots.size() > 1;
      const std::string label = multi ? "Save all (" + std::to_string(v.dirty_slots.size()) + ")..." : "Save";
      float rx = x1 - small_button_w(label.c_str());
      const bool save_hit = small_button(dl,"save",label.c_str(),{rx,y},v.unsaved,v.unsaved);
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Save Training edits (Ctrl+S). This leaves existing bakes as they are.");
      rx -= 4*S + small_button_w("Redo");
      if (small_button(dl, "redo", "Redo", {rx,y}, v.can_redo)) recolor_test::redo();
      rx -= 4*S + small_button_w("Undo");
      if (small_button(dl, "undo", "Undo", {rx,y}, v.can_undo)) recolor_test::undo();
      const bool focused = !io.WantTextInput &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
        (!box_editor::isOpen() || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows));
      const bool keys=focused && io.KeyCtrl && !io.KeyAlt;
      if(focused && editor_keys::pressed(binds::COLOR_UNDO)){if(v.can_undo)recolor_test::undo();}
      else if(focused && editor_keys::pressed(binds::COLOR_REDO)){if(v.can_redo)recolor_test::redo();}
      else if (keys && editor_keys::localCtrl('Z',io.KeyShift) && ImGui::IsKeyPressed(ImGuiKey_Z,false)) {
        if (io.KeyShift) recolor_test::redo(); else recolor_test::undo();
      }
      else if (keys && editor_keys::localCtrl('Y',io.KeyShift) && ImGui::IsKeyPressed(ImGuiKey_Y,false)) recolor_test::redo();
      static std::vector<std::string> save_list;
      static int save_project = -1;
      const bool other = !multi && !v.dirty_slots.empty() && v.dirty_slots.front() != v.effect_slot;
      if (v.unsaved && (save_hit || (focused && editor_keys::pressed(binds::COLOR_SAVE)) || (keys && editor_keys::localCtrl('S',io.KeyShift) && ImGui::IsKeyPressed(ImGuiKey_S,false)))) {
        if (multi || other) {
          save_list = v.dirty_slots;
          save_project = v.project_id;
          ImGui::OpenPopup("review_save");
        } else recolor_test::saveRecolor(v);
      }
      push_widget_style();
      if (ImGui::BeginPopup("review_save")) {
        const bool current = save_project == v.project_id && save_list == v.dirty_slots && !v.confirm_close;
        if (!current) ImGui::CloseCurrentPopup();
        ImGui::TextUnformatted("Save these Training edits?");
        ImGui::TextDisabled("Bakes stay unchanged.");
        ImGui::Separator();
        const bool scroll = save_list.size()>7;
        if (scroll) ImGui::BeginChild("pending_colors",ImVec2(246*S,7*ImGui::GetTextLineHeightWithSpacing()),true);
        for (const auto& s : save_list) {
          const auto cut = s.find('/');
          if (cut != std::string::npos) ImGui::BulletText("%s   %s", s.substr(0,cut).c_str(),recolor_test::slotLabel(s.substr(cut+1)).c_str());
        }
        if (scroll) ImGui::EndChild();
        ImGui::Spacing();
        ImGui::BeginDisabled(!current);
        if (ImGui::Button(multi ? "Save all colors" : "Save color")) { recolor_test::saveRecolor(v); ImGui::CloseCurrentPopup(); }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
      }
      pop_widget_style();
      const std::string hint = v.unsaved ? (other ? "Unsaved on another color" : "Unsaved edits") :
                               (v.project_id ? "Project saved" : "Training edits saved");
      if (!v.effect_slot.empty() && x0 + text_w(f_small, hint) < rx - 4*S)
        text(dl,f_small,{x0,y+(CHIP_H*S-f_small->FontSize)*0.5f},v.unsaved?RGBA(255,207,98):MUTED,hint);
      y += CHIP_H*S + 8*S;
    }
