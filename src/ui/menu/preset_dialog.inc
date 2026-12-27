// Open once after the main menu and all pop-outs, at a stable ImGui ID.
// Only the game thread applies the confirmed request.
void draw_preset_dialog(const MenuView& view) {
  using T = MenuClick::Type;
  auto& d = preset_dialog;
  const auto& p = view.key_presets;
  const char* id = "Keybind presets##sl_keybinds";
  if (d.requested) ImGui::OpenPopup(id);
  d.requested = false;
  bool editing = preset_list_open;
  preset_list_open = false;
  if (ImGui::IsPopupOpen(id)) {
    PresetStyle style;
    const float w = 510*S;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f,0.5f});
    ImGui::SetNextWindowSize({w,0}, ImGuiCond_Always);
    const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                       ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::BeginPopupModal(id,nullptr,flags)) {
      const bool valid = view.showing && !p.blocked && !view.capturing_key && d.revision == p.revision &&
                         d.index >= 0 && d.index < static_cast<int>(p.names.size());
      if (!valid) ImGui::CloseCurrentPopup();
      else {
        editing = true;
        auto* dl = ImGui::GetWindowDrawList();
        const auto corner = ImGui::GetWindowPos();
        dl->AddRectFilled(corner,{corner.x+w,corner.y+3*S},RED);
        const bool create = d.action==T::PresetNew, rename = d.action==T::PresetRename;
        const bool remove = d.action==T::PresetDelete, clear = d.action==T::PresetClear;
        const char* title = create ? "New keybind preset" : rename ? "Rename preset" : remove ? "Delete a preset" :
                            clear ? "Clear all bindings?" : "Restore default bindings?";
        ImGui::PushFont(f_title);
        ImGui::TextUnformatted(title);
        ImGui::PopFont();
        ImGui::PushTextWrapPos(w-15*S);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(MUTED),"Active preset   %s",p.names[p.active].c_str());
        ImGui::PopTextWrapPos();
        ImGui::Separator();
        bool ok = true, enter = false;
        auto choice = [&](const char* name, int& value, int key, bool enabled = true) {
          const bool on = value == key;
          if (on) appearance::pushAccentButton();
          ImGui::BeginDisabled(!enabled);
          if (ImGui::Button(name)) value = key;
          ImGui::EndDisabled();
          if (on) appearance::popAccentButton();
        };
        auto line = [&](const char* msg, ImU32 ink) {
          ImGui::PushTextWrapPos(w-15*S);
          ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ink),"%s",msg);
          ImGui::PopTextWrapPos();
        };
        if (create || rename) {
          if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
          ImGui::SetNextItemWidth(-1);
          enter = ImGui::InputTextWithHint("##preset_name","Preset name",d.name,sizeof(d.name),
                                           ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
          const std::string raw = d.name;
          const auto first = raw.find_first_not_of(' ');
          ok = first != std::string::npos;
          if (ok) {
            const auto name = raw.substr(first,raw.find_last_not_of(' ')-first+1);
            for (int i=0; i < static_cast<int>(p.names.size()); ++i) {
              if (rename && i == p.active) continue;
              if (ImStricmp(name.c_str(),p.names[i].c_str()) == 0) {
                line("That preset name is already in use.",CAUTION); ok = false; break;
              }
            }
          }
        }
        if (create) {
          choice("Copy current",d.start,0); ImGui::SameLine();
          choice("Swap buttons",d.start,1,p.swappable!=0); ImGui::SameLine();
          choice("Defaults",d.start,2);
          if (d.start == 1) {
            line("Record dummy swaps with Pause. Play dummy swaps with Advance Frame.", LABEL);
            choice("Controller",d.device,2,(p.swappable&2)!=0); ImGui::SameLine();
            choice("Keyboard",d.device,1,(p.swappable&1)!=0); ImGui::SameLine();
            choice("Both",d.device,3,p.swappable==3);
            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding,{7*S,4*S});
            ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, ImGui::ColorConvertU32ToFloat4(SECTION));
            if (ImGui::BeginTable("swap_preview",3,ImGuiTableFlags_RowBg | ImGuiTableFlags_PadOuterX | ImGuiTableFlags_SizingStretchProp, {w-28*S,0})) {
              ImGui::TableSetupColumn("New bindings",ImGuiTableColumnFlags_WidthFixed,153*S);
              ImGui::TableSetupColumn("Key",ImGuiTableColumnFlags_WidthStretch,1);
              ImGui::TableSetupColumn("Pad",ImGuiTableColumnFlags_WidthStretch,1);
              ImGui::TableHeadersRow();
              const char* actions[] = {"Record dummy","Play dummy","Pause","Advance Frame"};
              for (int i=0; i<4; ++i) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(actions[i]);
                ImGui::TableNextColumn(); ImGui::TextWrapped("%s",p.keys[d.device&1 ? (i^2) : i].c_str());
                ImGui::TableNextColumn(); ImGui::TextWrapped("%s",p.pads[d.device&2 ? (i^2) : i].c_str());
              }
              ImGui::EndTable();
            }
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
          } else if (d.start == 0) {
            line("Copy the current keyboard, controller and takeover bindings. Changes to the copy stay in the new preset.",LABEL);
            if (!p.swappable) line("To swap buttons, first assign Record, Play, Pause or Advance Frame.",MUTED);
          } else line("Start from StriveLabs' default keyboard, controller and takeover bindings.",LABEL);
        } else if (remove) {
          ImGui::SetNextItemWidth(-1);
          if (ImGui::BeginCombo("##delete_choice",p.names[d.index].c_str())) {
            for (int i=0; i<static_cast<int>(p.names.size()); ++i) {
              if (i==p.active) continue;
              ImGui::PushID(i);
              const float space = std::max(40*S,ImGui::GetContentRegionAvail().x-12*S);
              const float lines = wrap_height(f_body,p.names[i].c_str(),space);
              const auto start = ImGui::GetCursorScreenPos();
              if (ImGui::Selectable("##delete_name",i==d.index,0,{0,lines+4*S})) d.index=i;
              wrap_text(ImGui::GetWindowDrawList(),f_body,{start.x+6*S,start.y+2*S},TEXT,p.names[i].c_str(),space);
              ImGui::PopID();
            }
            ImGui::EndCombo();
          }
          const auto text = "Delete \"" + p.names[d.index] + "\" permanently? Your active preset stays unchanged.";
          line(text.c_str(),CAUTION);
        } else if (!rename) {
          if (clear) {
            line("All keyboard and controller bindings in this preset will be cleared. Takeover will use the game's controls.",LABEL);
            line("Press Ctrl+Shift+F5 to reopen the menu while both Menu bindings are empty.",CAUTION);
          } else line("Restore the original keyboard and controller bindings in this preset, including takeover. F5 will open the menu.",LABEL);
          line("Preset shortcuts stay available. Other presets stay unchanged. Undo is available until you edit or switch.",MUTED);
        }
        ImGui::Separator();
        const char* accept = create ? "Create and use" : rename ? "Rename" : remove ? "Delete" :
                             clear ? "Clear all" : "Restore defaults";
        const float bw = std::max(124*S, text_w(f_body,accept) + 27*S);
        ImGui::SetCursorPosX(w - bw - 116*S);
        const bool cancel = ImGui::Button("Cancel", {94*S,30*S}) || ImGui::IsKeyPressed(ImGuiKey_Escape,false);
        ImGui::SameLine();
        ImGui::BeginDisabled(!ok);
        appearance::pushAccentButton();
        const bool submit = ImGui::Button(accept,{bw,30*S}) || enter;
        appearance::popAccentButton();
        ImGui::EndDisabled();
        if (cancel || (submit && ok)) {
          if (!cancel) {
            const int option = !create || d.start==0 ? 0 : d.start==1 ? d.device : 4;
            post_preset(d.action,d.index,d.revision,option,d.name);
          }
          editing = false;
          ImGui::CloseCurrentPopup();
        }
      }
      ImGui::EndPopup();
    }
  }
  ModMenu::instance().setPresetEditing(editing);
}
