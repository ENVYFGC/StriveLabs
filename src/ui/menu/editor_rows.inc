    // Both editors use this in resizable children. The content edge accounts
    // for padding, scrollbars and the current font, unlike a fixed window width.
    static void fitNext(const char* text, bool button=true) {
      const auto& style=ImGui::GetStyle();
      const float width=ImGui::CalcTextSize(text).x+(button?2*style.FramePadding.x:0);
      const float edge=ImGui::GetCursorScreenPos().x+ImGui::GetContentRegionAvail().x;
      if(ImGui::GetItemRectMax().x+style.ItemSpacing.x+width<edge) ImGui::SameLine();
    }
    static void showProjectName(const std::string& name, bool dirty, const std::string& status) {
      const auto label=name+(dirty?" *":"");
      fitNext(label.c_str(),false);
      ImGui::PushStyleColor(ImGuiCol_Text,editorInk(ImVec4(.52f,.92f,.83f,1)));
      ImGui::TextWrapped("%s",label.c_str());
      ImGui::PopStyleColor();
      if(ImGui::IsItemHovered() && !status.empty()) ImGui::SetTooltip("%s",status.c_str());
    }
