  void colors_selection_tag(const recolor_test::View& v, const int R, ImGuiIO& io) {
    {  // The selection's tag on the fighter, naming the part and pointing at it
      float tx = 0, ty = 0;
      if (!g_sel.empty() && g_sel[0] < R && recolor_test::tagAt(tx, ty)) {
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        const ImVec2 p(tx * io.DisplaySize.x, ty * io.DisplaySize.y), e(p.x + 34 * S, p.y - 34 * S);
        const std::string n = g_sel.size() == 1 ? region_label(v, g_sel[0]) : std::to_string(g_sel.size()) + " parts";
        bg->AddLine(p, e, RED, 2 * S);
        bg->AddCircleFilled(p, 4 * S, RED);
        const float th = f_body->FontSize;
        const ImVec2 a(e.x, e.y - th * 0.5f - 5 * S), b(e.x + text_w(f_body, n) + 16 * S, e.y + th * 0.5f + 5 * S);
        bg->AddRectFilled(a, b, PANEL);
        bg->AddRect(a, b, RED);
        text(bg, f_body, ImVec2(a.x + 8 * S, a.y + 5 * S), TEXT, n);
      }
    }
  }
  void colors_bake_result() {
    {  // A bake's result, until OK. Fixed size: the lists scroll, nothing moves as they fill
      static recolor_test::BakeResult r;
      const bool up = recolor_test::bakeResult(r);
      if (up && !ImGui::IsPopupOpen("bake_result")) ImGui::OpenPopup("bake_result");
      push_widget_style();
      const float bw = (std::min)(620*S, ImGui::GetIO().DisplaySize.x-18*S);
      ImGui::SetNextWindowSize(ImVec2(bw, 0), ImGuiCond_Always);
      ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
      if (ImGui::BeginPopupModal("bake_result", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
        ImGui::PushTextWrapPos(bw - ImGui::GetStyle().WindowPadding.x);
        ImGui::TextUnformatted(r.title.c_str());
        if (!r.notice.empty()) {
          ImGui::Spacing();
          ImGui::PushStyleColor(ImGuiCol_Text, editorInk(ImVec4(1.0f, 0.86f, 0.25f, 1)));
          ImGui::TextUnformatted(r.notice.c_str());
          ImGui::PopStyleColor();
        }
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        auto list = [&](const char* id, const char* head, const std::vector<std::string>& lines, float h) {
          ImGui::TextDisabled("%s (%d)", head, static_cast<int>(lines.size()));
          if (!lines.empty()) {
            ImGui::SameLine();
            ImGui::PushID(id);
            if (ImGui::SmallButton("Copy all")) {
              std::string all;
              for (const std::string& l : lines) all += l + "\r\n";
              ImGui::SetClipboardText(all.c_str());
            }
            ImGui::PopID();
          }
          ImGui::SetNextWindowSizeConstraints(ImVec2(0, 60 * S), ImVec2(FLT_MAX, ImGui::GetMainViewport()->Size.y * 0.6f));
          ImGui::BeginChild(id, ImVec2(0, h), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeY);
          if (lines.empty()) ImGui::TextDisabled("none");
          for (size_t i = 0; i < lines.size(); i++) {
            ImGui::TextWrapped("%s", lines[i].c_str());
            if (ImGui::IsItemHovered()) {
              ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(255, 255, 255, 22));
              if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) ImGui::SetClipboardText(lines[i].c_str());
              ImGui::SetTooltip("Click to copy this line");
            }
          }
          ImGui::EndChild();
        };
        if (r.ok) list("bake_in", "Baked", r.baked, 170 * S);
        list("bake_out", r.ok ? "Not baked" : "Why", r.not_baked, (r.ok ? 110 : 200) * S);
        ImGui::Spacing();
        const float okw = 90 * S;
        ImGui::SetCursorPosX(bw - okw - ImGui::GetStyle().WindowPadding.x);
        if (ImGui::Button("OK", ImVec2(okw, 0)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false)) { recolor_test::bakeResultSeen(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
      }
      pop_widget_style();
    }
  }
  void colors_questions(const recolor_test::View& v) {
    // The editor's questions, shown when the window is collapsed too
    static bool recovered_answered = false;
    if (v.offer_recovery.empty()) recovered_answered = false;
    if (!v.offer_recovery.empty() && !recovered_answered) ImGui::OpenPopup("recovery_offer");
    push_widget_style();
    if (ImGui::BeginPopupModal("recovery_offer", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
      ImGui::Text("You have unsaved changes to %s from last time.", v.offer_recovery.c_str());
      ImGui::Spacing();
      if (ImGui::Button("Restore")) { recolor_test::restoreRecovery(true); recovered_answered = true; ImGui::CloseCurrentPopup(); }
      ImGui::SameLine();
      if (ImGui::Button("Discard")) { recolor_test::restoreRecovery(false); recovered_answered = true; ImGui::CloseCurrentPopup(); }
      ImGui::EndPopup();
    }
    pop_widget_style();
    static bool answered = false;  // An answer is on its way, but the view still says "asking" for a frame or two
    if (!v.confirm_close) answered = false;
    if (v.confirm_close && !answered) ImGui::OpenPopup("unsaved_close");
    push_widget_style();
    if (ImGui::BeginPopupModal("unsaved_close", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
      ImGui::PushTextWrapPos((std::min)(360*S,ImGui::GetIO().DisplaySize.x-54*S));
      ImGui::TextUnformatted("Save your Training edits before closing?");
      if (!v.dirty_slots.empty()) {
        std::string names;
        for (const auto& key:v.dirty_slots) {
          const auto cut=key.find('/');
          if (cut!=std::string::npos) names+=(names.empty() ? "" : ", ")+key.substr(0,cut)+" "+recolor_test::slotLabel(key.substr(cut+1));
        }
        ImGui::TextUnformatted(names.c_str());
      }
      ImGui::TextDisabled("Your bakes stay as they are. Region moves save immediately and can be undone separately.");
      ImGui::PopTextWrapPos();
      ImGui::Spacing();
      if (ImGui::Button(v.dirty_slots.size()>1?"Save all":"Save")) { recolor_test::saveRecolor(v); answered = true; ImGui::CloseCurrentPopup(); }
      ImGui::SameLine();
      if (ImGui::Button("Discard")) { recolor_test::discardAndClose(); answered = true; ImGui::CloseCurrentPopup(); }
      ImGui::SameLine();
      if (ImGui::Button("Cancel")) { recolor_test::cancelClose(); answered = true; ImGui::CloseCurrentPopup(); }
      ImGui::EndPopup();
    }
    pop_widget_style();
    // The first-time setup: the editor can't be used until it's done (the keys are held too)
    const bool setup_up = v.setup && recolor_test::setupShown() && v.offer_recovery.empty() && !v.confirm_close;  // (not over the other questions)
    if (setup_up && !ImGui::IsPopupOpen("first_setup")) ImGui::OpenPopup("first_setup");
    push_widget_style();
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("first_setup", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove)) {
      if (!setup_up) ImGui::CloseCurrentPopup();
      ImGui::TextUnformatted("One-time setup");
      ImGui::Spacing();
      ImGui::TextUnformatted("This is the first time the editor is used on this fighter, so it's scanning each of its parts.");
      ImGui::TextUnformatted("It only happens once per character. Please wait: the controls come back when it's done.");
      ImGui::Spacing();
      ImGui::Text("Now: %s", v.setup_part.c_str());
      ImGui::ProgressBar(v.mapping >= 0 ? v.mapping : 0.0f, ImVec2(-1.0f, 0.0f), v.mapping >= 0 ? "Scanning" : "Getting ready");
      ImGui::Spacing();
      if (ImGui::Button("Close editor")) recolor_test::toggle();
      ImGui::EndPopup();
    }
    pop_widget_style();
  }
  static recolor_test::fx_search::Filter effect_filter;
  static recolor_test::fx_search::Selection swatches;
  #include "effect_reset.inc"
  #include "color_replace.inc"
  struct ColorsFrame {
    const recolor_test::View& v;
    const int R;
    ImGuiIO& io;
    const float pad, row, sw;
    const Frame& f;
    ImDrawList* dl;
    const float x0, x1;
    float& y;
    int preview_row = -1;
    int compare_source = 0, compare_scope = 0;
    recolor_test::fx_search::Swatch hover_color;
    void tint_on_hover(int scope, const recolor_test::fx_search::Swatch& key) {
      if (!io.KeyShift || !ImGui::IsItemHovered() || ImGui::IsAnyItemActive() || v.spot_busy || compare_source) return;
      compare_scope = scope;
      compare_source = 4;
      hover_color = key;
    }
#include "bake_panel.inc"
    void share_section(ImDrawList* cl,float cw,const std::string& title,const std::string& detail={}) {
      auto at=ImGui::GetCursorScreenPos();
      const auto w=cw-2*pad;
      cl->AddLine({at.x+pad,at.y+3*S},{at.x+cw-pad,at.y+3*S},BORDER);
      float hh=10*S;
      text(cl,f_bold,{at.x+pad,at.y+hh},TEXT,title);
      hh+=f_bold->FontSize+4*S;
      if (!detail.empty()) {
        cl->AddText(f_small,f_small->FontSize,{at.x+pad,at.y+hh},MUTED,detail.c_str(),nullptr,w);
        hh+=f_small->CalcTextSizeA(f_small->FontSize,FLT_MAX,w,detail.c_str()).y+4*S;
      }
      ImGui::Dummy({cw,hh});
      ImGui::SetCursorScreenPos({at.x+pad,ImGui::GetCursorScreenPos().y});
    }
    void share_recolor(ImDrawList* cl, const float cw) {
        {
          push_widget_style();
          const auto color=recolor_test::slotLabel(v.slot);
          const bool other_dirty=std::any_of(v.dirty_slots.begin(),v.dirty_slots.end(),[&](const auto& key){return key!=v.effect_slot;});
          share_section(cl,cw,"Recolors",other_dirty ? "Save other colors before exporting or creating a palette." :
                        "Export a complete color or copy it to another slot. Loading a recolor replaces the destination.");
          ImGui::BeginDisabled(other_dirty || v.exporting);
          if (ImGui::SmallButton(v.unsaved?"Save & export":"Export recolor")) recolor_test::exportRecolor();
          ImGui::EndDisabled();
          ImGui::SameLine();
          ImGui::BeginDisabled(v.exporting);
          if (ImGui::SmallButton("Import recolor...")) file_ui::open_color(v,file_ui::Kind::Recolor);
          ImGui::EndDisabled();
          files_tip("Changes: every file the controls of " + recolor_test::slotLabel(v.slot) + " change that the recolor holds a value for (hover a control to see its files)");
          if (ImGui::GetItemRectMax().x+ImGui::CalcTextSize("Copy to slot...").x+24*S<x1) ImGui::SameLine();
          else ImGui::SetCursorScreenPos({x0,ImGui::GetCursorScreenPos().y});
          if (ImGui::SmallButton("Copy to slot...")) { recolor_test::listRecolors(); ImGui::OpenPopup("copy_slot"); }
          files_tip("Changes: the same files in the slot you pick (its own textures, materials and palette)");
          if (ImGui::BeginPopup("copy_slot")) {
            ImGui::TextDisabled("Choose the color to replace");
            for (const std::string& s : v.slots)
              if (s != v.slot && ImGui::MenuItem(recolor_test::slotLabel(s).c_str(), nullptr, false, !v.exporting)) color_review.review(v,ReplaceColorDialog::Copy,s);
            ImGui::EndPopup();
          }
          {  // Palettes are whole recolors of this character, kept by name with an author and note (like IM's)
            static std::string listed_for;
            const auto key=v.effect_slot + "/" + std::to_string(v.project_id);
            if (listed_for != key) { listed_for = key; recolor_test::listRecolors(); }
            static char p_name[64] = "", p_author[48] = "", p_note[160] = "";
            static std::string p_file;  // The palette being edited ("" for a new one)
            static bool p_info_only = false;
            ImGui::Dummy({cw,5*S});
            share_section(cl,cw,"Palettes ("+std::to_string(v.palettes.size())+")","A palette keeps a named copy of your colors, paint and effects.");
            ImGui::BeginDisabled(other_dirty || v.exporting);
            if (ImGui::SmallButton("Save as palette...")) {
              p_file.clear(); p_info_only = false;
              p_name[0] = 0; p_note[0] = 0;
              snprintf(p_author, sizeof(p_author), "%s", v.palette_author.c_str());
              ImGui::OpenPopup("palette_form");
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Save a named copy for this fighter.");
            std::string del;
            bool open_form = false;  // Opened after the rows, because the form lives outside their IDs
            for (const auto& pal : v.palettes) {
              ImGui::PushID(pal.file.c_str());
              { const ImVec2 at = ImGui::GetCursorScreenPos(); ImGui::SetCursorScreenPos(ImVec2(at.x + pad + 8 * S, at.y)); }
              ImGui::PushTextWrapPos(cw-pad);
              ImGui::TextUnformatted((pal.name+(pal.author.empty()?std::string():"   by "+pal.author)).c_str());
              ImGui::PopTextWrapPos();
              if (ImGui::IsItemHovered())  // Hovering shows its note and the slot it was made on
                ImGui::SetTooltip("%s%s(made on %s)", pal.note.c_str(), pal.note.empty() ? "" : "\n", pal.from.empty() ? "?" : pal.from.c_str());
              ImGui::SetCursorScreenPos({x0+8*S,ImGui::GetCursorScreenPos().y});
              ImGui::BeginDisabled(v.exporting);
              if (ImGui::SmallButton("Load...")) color_review.review(v,ReplaceColorDialog::Load,pal.file,pal.name);
              ImGui::EndDisabled();
              if (ImGui::IsItemHovered()) ImGui::SetTooltip("Load onto %s (the current one is backed up in recolors/palettes/%s/.trash)", recolor_test::slotLabel(v.slot).c_str(), v.title.substr(0, v.title.find(' ')).c_str());
              files_tip("Changes: every file the controls of " + recolor_test::slotLabel(v.slot) + " change that the palette holds a value for (hover a control to see its files)");
              ImGui::SameLine();
              ImGui::BeginDisabled(other_dirty || v.exporting);
              if (ImGui::SmallButton("Overwrite...")) {
                p_file = pal.file; p_info_only = false;
                snprintf(p_name, sizeof(p_name), "%s", pal.name.c_str());
                snprintf(p_author, sizeof(p_author), "%s", pal.author.c_str());
                snprintf(p_note, sizeof(p_note), "%s", pal.note.c_str());
                open_form = true;
              }
              if (ImGui::IsItemHovered()) ImGui::SetTooltip("Replace it with %s's recolor as it is now", recolor_test::slotLabel(v.slot).c_str());
              ImGui::EndDisabled();
              ImGui::SameLine();
              if (ImGui::SmallButton("Edit")) {
                p_file = pal.file; p_info_only = true;
                snprintf(p_name, sizeof(p_name), "%s", pal.name.c_str());
                snprintf(p_author, sizeof(p_author), "%s", pal.author.c_str());
                snprintf(p_note, sizeof(p_note), "%s", pal.note.c_str());
                open_form = true;
              }
              if (ImGui::IsItemHovered()) ImGui::SetTooltip("Its name, author and note");
              ImGui::SameLine();
              if (ImGui::SmallButton("Delete")) ImGui::OpenPopup("palette_delete");
              if (ImGui::BeginPopup("palette_delete")) {
                ImGui::Text("Delete \"%s\"?", pal.name.c_str());
                ImGui::TextDisabled("It's moved to recolors/palettes/%s/.trash (move it back out to restore it).", v.title.substr(0, v.title.find(' ')).c_str());
                if (ImGui::SmallButton("Delete")) { del = pal.file; ImGui::CloseCurrentPopup(); }
                ImGui::SameLine();
                if (ImGui::SmallButton("Cancel")) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
              }
              ImGui::PopID();
            }
            if (!del.empty()) recolor_test::deletePalette(del);
            if (open_form) ImGui::OpenPopup("palette_form");
            if (ImGui::BeginPopup("palette_form")) {
              ImGui::TextUnformatted(p_info_only ? "Palette details" : p_file.empty() ? "Save as a new palette" : "Overwrite this palette");
              ImGui::SetNextItemWidth(260 * S);
              ImGui::InputText("Name", p_name, sizeof(p_name));
              ImGui::SetNextItemWidth(260 * S);
              ImGui::InputText("Author", p_author, sizeof(p_author));
              ImGui::SetNextItemWidth(260 * S);
              ImGui::InputText("Note", p_note, sizeof(p_note));
              const bool can = p_name[0] != 0;
              if (!can) ImGui::BeginDisabled();
              if (ImGui::SmallButton(p_info_only ? "Save details" : p_file.empty() ? "Save palette" : "Overwrite palette")) {
                if (p_info_only) recolor_test::editPalette(p_file, p_name, p_author, p_note);
                else recolor_test::savePalette(p_file, p_name, p_author, p_note);
                ImGui::CloseCurrentPopup();
              }
              if (!can) ImGui::EndDisabled();
              ImGui::SameLine();
              if (ImGui::SmallButton("Cancel")) ImGui::CloseCurrentPopup();
              ImGui::EndPopup();
            }
          }
          pop_widget_style();
          ImGui::Dummy(ImVec2(cw, 6 * S));
        }
    }
    void share_textures(ImDrawList* cl, const float cw) {
        if (R > 0) {  // the slot's textures out, the shown part's in, and everything back
          push_widget_style();
          share_section(cl,cw,"Textures");
          ImGui::BeginDisabled(v.exporting);  // One at a time. The status line shows how far it has got.
          if (ImGui::SmallButton("Export textures")) recolor_test::exportTextures();
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("All parts of this color, into a new dated folder. The _Lit/_Shadow PNGs open anywhere; alpha/ has the exact game copies.");
          ImGui::SameLine();
          if (ImGui::SmallButton("Import textures...")) file_ui::open_color(v,file_ui::Kind::Textures);
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("An export's <Part>_Lit/_Shadow PNGs and <Part>_material_colors.txt and effects.txt (each goes on its part), or any PNG, BMP or TIFF at the shown part's size. The regions take a picture's colors (an edited copy of this color's own export only brings what was changed in it); the rest comes in as paint.");
          files_tip(v.part_files.empty() ? std::string() : "For the shown part, and the same files of each part an export file names:\n" + v.part_files);
          ImGui::EndDisabled();
          ImGui::Dummy({cw,7*S});
          const auto target_color=recolor_test::slotLabel(v.slot);
          share_section(cl,cw,"Reset and restore","These controls change Training edits. Your bakes stay as they are.");
          const auto part=v.part>=0 && static_cast<size_t>(v.part)<v.parts.size()?part_label(v,v.parts[static_cast<size_t>(v.part)]):std::string("part");
          auto next=[&](const char* title) {
            if (ImGui::GetItemRectMax().x+ImGui::CalcTextSize(title).x+24*S<x1) ImGui::SameLine();
            else ImGui::SetCursorScreenPos({x0,ImGui::GetCursorScreenPos().y});
          };
          if (ImGui::SmallButton(("Reset "+part+"...").c_str())) color_review.review(v,ReplaceColorDialog::Part,{},part);
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Keep all paint and effects. Reset the selected part's colors.");
          files_tip(v.part_files);
          next("Reset all effects...");
          effect_reset_dialog.button(v);
          ImGui::SetCursorScreenPos({x0,ImGui::GetCursorScreenPos().y+3*S});
          if (ImGui::SmallButton("Reset whole color...")) color_review.review(v,ReplaceColorDialog::Reset);
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Clear all saved outfit, weapon, paint and effect edits on %s.",target_color.c_str());
          next("Restore previous color...");
          ImGui::BeginDisabled(v.previous_color.empty() || v.exporting);
          if (ImGui::SmallButton("Restore previous color...")) color_review.review(v,ReplaceColorDialog::Restore,v.previous_color);
          ImGui::EndDisabled();
          if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s",v.previous_color.empty() ? "No backup for this color in this project yet." : "Restore the saved color from before the last replacement or whole-color reset.");
          pop_widget_style();
          ImGui::Dummy(ImVec2(cw, 6 * S));
        }
    }
    // In Multi, both the swatch and its label toggle selection. The only
    // picker that writes is the one kept above the scrolling list.
    bool effect_swatch(const char* label, float* rgb, const recolor_test::fx_search::Swatch& key) {
      if (!swatches.active) return ImGui::ColorEdit3(label, rgb, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_PickerHueWheel);
      bool on = swatches.keys.count(key) != 0;
      bool clicked = ImGui::Checkbox("##include", &on);
      ImGui::SameLine();
      clicked |= ImGui::ColorButton("##sample", ImVec4(rgb[0], rgb[1], rgb[2], 1), ImGuiColorEditFlags_NoDragDrop | ImGuiColorEditFlags_NoTooltip);
      const bool hover = ImGui::IsItemHovered();
      ImGui::SameLine();
      clicked |= ImGui::Selectable(label, on, 0, ImVec2(0, ImGui::GetFrameHeight()));
      if (clicked) swatches.toggle(key);
      if (hover && io.KeyShift && key.first.empty()) ImGui::SetTooltip("Shift + hover the emitter name to preview.");
      return false;
    }
    void adjust_tools(int& gesture) {
      namespace fx = recolor_test::fx_search;
      static fx::Adjust options;
      static fx::Colors input;
      static bool textures = false;
      if (ImGui::SmallButton("Adjust")) {
        input = fx::currentColors(swatches.keys, v);
        options = {};
        if (const float* source = swatches.source(v)) options.from = fx::readRGB(source);
        textures = std::any_of(input.begin(), input.end(), [](const auto& row) { return fx::textureKey(row.first); });
        ImGui::OpenPopup("adjust_fx");
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Shift colors together or replace a range. Preview before committing.");
      if (!ImGui::BeginPopup("adjust_fx")) return;
      if (input.size() != swatches.keys.size() || input.empty()) {
        ImGui::TextDisabled("Selection changed. Choose the colors again.");
        ImGui::EndPopup();
        return;
      }
      ImGui::PushItemWidth(205 * S);
      ImGui::Checkbox("Replace range", &options.replace);
      if (options.replace) {
        ImGui::ColorEdit3("From", options.from.data(), ImGuiColorEditFlags_NoInputs);
        ImGui::SameLine();
        ImGui::ColorEdit3("To", options.to.data(), ImGuiColorEditFlags_NoInputs);
        ImGui::SliderFloat("Range", &options.range, 0, 180, "%.0f deg");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Distance from the source hue. Gray sources match by value instead.");
      }
      ImGui::SliderFloat("Hue", &options.hue, -180, 180, "%+.0f deg");
      ImGui::SliderFloat("Saturation", &options.saturation, -100, 100, "%+.0f%%");
      if (textures) ImGui::SliderFloat("Texture value", &options.brightness, -100, 100, "%+.0f%%");
      ImGui::Checkbox("Keep whites", &options.whites);
      ImGui::SameLine();
      ImGui::Checkbox("Keep blacks", &options.blacks);
      ImGui::TextDisabled("Emitters keep their original intensity.");
      ImGui::PopItemWidth();
      const auto result = fx::adjusted(input, options);
      int n = 0;
      for (const auto& [key, value] : result) {
        if (n == 10) break;
        ImGui::PushID(n++);
        if (n > 1) ImGui::SameLine();
        ImGui::BeginGroup();
        const auto& old = input.at(key);
        auto sample = [&](const char* id, const fx::RGB& col) {
          ImGui::ColorButton(id, ImVec4(col[0],col[1],col[2],1), ImGuiColorEditFlags_NoDragDrop, ImVec2(22*S,22*S));
        };
        sample("##before",old);
        sample("##after",value);
        ImGui::EndGroup();
        ImGui::PopID();
      }
      ImGui::TextDisabled("%d of %d swatches will change", static_cast<int>(result.size()), static_cast<int>(input.size()));
      if (!result.empty()) {
        if (ImGui::Button("Apply")) {
          recolor_test::adjustSwatches(result, v.effect_slot, v.cap_gen, ++gesture);
          ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
      }
      if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
    }
    static int& colorGesture() { static int id = 0; return id; }
    void multi_tools() {
      auto& sel = swatches;
      auto& filter = effect_filter;
      if (sel.slot != v.effect_slot || sel.generation != v.cap_gen || filter.backTop || v.spot_busy) {
        sel.clear();
        sel.slot = v.effect_slot;
        sel.generation = v.cap_gen;
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(sel.active ? "Done" : "Multi")) {
        sel.active = !sel.active;
        sel.clear();
        if (sel.active && !filter.searching() && filter.pinned.empty() && v.fx_follow && !v.on_screen.empty())
          filter.pinned = v.on_screen;
      }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Select swatches across effects and change them with one picker.");
      if (!sel.active || v.spot_busy) return;
      ImGui::SetCursorScreenPos(ImVec2(x0, ImGui::GetCursorScreenPos().y + 2 * S));
      const float* source = sel.source(v);
      if (!source) {
        sel.clear();
        if (ImGui::SmallButton("Select listed colors")) recolor_test::fx_search::selectColors(sel, v, filter, {}, nullptr);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add ordinary colors across the filtered effects. Shared, advanced, palette and scale controls remain manual.");
        ImGui::SameLine();
        ImGui::TextDisabled("or tick swatches");
        return;
      }
      static float color[3] = {};
      auto& gesture = colorGesture();
      const std::string title = "Color " + std::to_string(sel.keys.size()) + " selected###choose_multi";
      bool choose = ImGui::ColorButton("##group_color", ImVec4(source[0], source[1], source[2], 1), ImGuiColorEditFlags_NoDragDrop);
      ImGui::SameLine();
      choose |= ImGui::SmallButton(title.c_str());
      if (choose) {
        ++gesture;
        std::copy_n(source, 3, color);
        ImGui::OpenPopup("multi_picker");
      }
      if (ImGui::BeginPopup("multi_picker")) {
        ImGui::SetNextItemWidth(240 * S);
        bool changed = ImGui::ColorPicker3("##multi_rgb", color, ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoSidePreview);
        if (ImGui::Button("Apply this color")) { changed = true; ImGui::CloseCurrentPopup(); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Also works without dragging, to copy the first selected color.");
        if (changed) recolor_test::setSwatchColors(sel.keys, color, v.effect_slot, v.cap_gen, gesture);
        ImGui::EndPopup();
      }
      ImGui::SameLine();
      adjust_tools(gesture);
      if (ImGui::GetItemRectMax().x + 155 * S < x1) ImGui::SameLine();
      else ImGui::SetCursorScreenPos(ImVec2(x0, ImGui::GetCursorScreenPos().y));
      if (ImGui::SmallButton("Same color")) recolor_test::fx_search::selectColors(sel, v, filter, {}, source);
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add colors matching the first selection in the filtered list.\nShared materials, palettes, scales and advanced values stay manual.");
      ImGui::SameLine();
      if (ImGui::SmallButton("None")) sel.clear();
    }
    void effect_colors(ImDrawList* cl, const float cw) {
        if (!v.effect_colors.empty()) {  // The color slot's particle colors (fire ...). Hue only, the game's brightness kept
          ImGui::Dummy(ImVec2(cw, 8 * S));
          { const ImVec2 at = ImGui::GetCursorScreenPos(); text(cl, f_small, ImVec2(at.x + pad, at.y), MUTED, "Effect colors"); }
          ImGui::Dummy(ImVec2(cw, f_small->FontSize + 6 * S));
          push_widget_style();
          const auto& filter = effect_filter;
          const bool narrow_fx = filter.searching() || !filter.pinned.empty() || (v.fx_follow && !v.on_screen.empty());
          auto playing = [&](const recolor_test::EffectColor& ec) {
            if (filter.searching() && (recolor_test::fx_search::match(ec.label, filter.needle) ||
                recolor_test::fx_search::match(ec.uses, filter.needle) || recolor_test::fx_search::match(ec.used_by, filter.needle))) return true;
            auto uses = [&](const std::string& n) {
              if (std::any_of(ec.per.begin(), ec.per.end(), [&](const recolor_test::EffectUse& p) { return p.effect == n; })) return true;
              for (size_t at = ec.used_by.find(n); at != std::string::npos; at = ec.used_by.find(n, at + 1)) {
                const size_t end = at + n.size();
                if ((at == 0 || (at >= 2 && ec.used_by.compare(at - 2, 2, ", ") == 0)) && (end == ec.used_by.size() || ec.used_by.compare(end, 2, ", ") == 0)) return true;
              }
              for (const auto& [eff, pat] : v.captured_named)
                if (eff == n && _stricmp(pat.c_str(), ec.label.c_str()) == 0) return true;
              return false;
            };
            if (filter.searching()) return std::any_of(filter.found.begin(), filter.found.end(), uses);
            const auto& names = filter.pinned.empty() ? v.on_screen : filter.pinned;
            return std::any_of(names.begin(), names.end(), uses);
          };
          int fx_shown = 0;
          for (int i = 0; i < static_cast<int>(v.effect_colors.size()); i++) {
            const auto& ec = v.effect_colors[static_cast<size_t>(i)];
            if (narrow_fx && !playing(ec)) continue;
            if (filter.edited_only && !ec.edited && std::none_of(ec.per.begin(), ec.per.end(), [&](const auto& p) {
              return p.edited && (!narrow_fx || filter.shown(p.effect,v.fx_follow,v.on_screen));
            })) continue;
            fx_shown++;
            ImGui::PushID(6000 + i);
            { const ImVec2 at = ImGui::GetCursorScreenPos(); ImGui::SetCursorScreenPos(ImVec2(at.x + pad, at.y)); }
            float c[3] = {ec.rgb[0], ec.rgb[1], ec.rgb[2]};
            if (effect_swatch(ec.label.c_str(), c, {ec.label, ""}))
              recolor_test::setEffectColor(i, c, v.fx_slot);
            if ((!ec.uses.empty() || !ec.used_by.empty()) && ImGui::IsItemHovered())  // What it colors: the game's moves, and the effects taking it by name
              ImGui::SetTooltip("%s%s%s%s", ec.uses.c_str(), !ec.uses.empty() && !ec.used_by.empty() ? "\n" : "", ec.used_by.empty() ? "" : "Used by: ", ec.used_by.c_str());
            tint_on_hover(3, {ec.label, ""});
            files_tip(ec.files);
            if (!swatches.active && ec.edited) {
              ImGui::SameLine();
              if (ImGui::SmallButton("Reset")) recolor_test::resetEffectColor(i, v.fx_slot);
              files_tip(ec.files);
            }
            const int own = static_cast<int>(std::count_if(ec.per.begin(), ec.per.end(), [](const recolor_test::EffectUse& p) { return p.edited; }));
            if (ec.per.size() > 1 || own > 0) {  // Each effect taking it can have its own color over this one. A saved one shows even alone
              { const ImVec2 at = ImGui::GetCursorScreenPos(); ImGui::SetCursorScreenPos(ImVec2(at.x + pad + 14 * S, at.y)); }
              const std::string head = "Each effect (" + std::to_string(ec.per.size()) + (own ? ", " + std::to_string(own) + " changed" : std::string()) + ")###per";
              if (ImGui::TreeNodeEx(head.c_str(), own ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
                for (int k = 0; k < static_cast<int>(ec.per.size()); k++) {
                  const auto& p = ec.per[static_cast<size_t>(k)];
                  if ((filter.edited_only && !p.edited) || (narrow_fx && !filter.shown(p.effect,v.fx_follow,v.on_screen))) continue;
                  ImGui::PushID(k);
                  float pc[3] = {p.rgb[0], p.rgb[1], p.rgb[2]};
                  const std::string nm = (p.says.empty() ? p.effect : p.says) + "###c";
                  if (effect_swatch(nm.c_str(), pc, {ec.label, p.effect}))
                    recolor_test::setEffectColorFor(i, p.effect, pc, v.fx_slot);
                  if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s\n%s", p.effect.c_str(), p.edited ? "Its own color" : "Takes the color above (pick one to give it its own)");
                  tint_on_hover(3, {ec.label, p.effect});
                  files_tip(p.files);
                  if (!swatches.active && p.edited) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Reset")) recolor_test::resetEffectColorFor(i, p.effect, v.fx_slot);
                    files_tip(p.files);
                  }
                  ImGui::PopID();
                }
                ImGui::TreePop();
              }
            }
            ImGui::PopID();
          }
          if (narrow_fx && fx_shown == 0) {
            { const ImVec2 at = ImGui::GetCursorScreenPos(); ImGui::SetCursorScreenPos(ImVec2(at.x + pad, at.y)); }
            ImGui::TextDisabled("No matching palette colors.");
          }
          pop_widget_style();
          ImGui::Dummy(ImVec2(cw, 6 * S));
        }
    }
    void effect_tools() {
      auto& filter = effect_filter;
      filter.refresh(v);
      static std::string shown;
      const bool following = v.fx_follow && !filter.searching() && filter.pinned.empty();
      const auto current = following ? v.effect_slot + "/" + v.move_state : std::string{};
      if (shown != current && following) filter.backTop = true;
      shown = current;
      const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
      ImGui::SetCursorScreenPos(ImVec2(x0, y));
      push_widget_style();
      effect_reset_dialog.toolbar(v, x1);
      y = ImGui::GetCursorScreenPos().y + 3 * S;
      ImGui::SetCursorScreenPos(ImVec2(x0, y));
      if (!v.spot_busy) {
        if (ImGui::SmallButton("Pick effect")) recolor_test::scanEffects();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pause on the move, then scan once.\nEffects blink briefly. Hover the scene and click to pin.");
      } else if (ImGui::SmallButton(v.spot_map ? "End pick" : "Cancel scan") || escape || ImGui::IsMouseClicked(1)) {
        recolor_test::endEffectScan();
      } else if (v.spot_map && !io.WantCaptureMouse && ImGui::IsMousePosValid()) {
        const ImVec2 mp = io.MousePos;
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
        auto* fg = ImGui::GetForegroundDrawList();
        fg->AddCircle(mp, 6 * S, IM_COL32(0,0,0,230), 24, 3 * S);
        fg->AddCircle(mp, 6 * S, IM_COL32(255,255,255,255), 24, S);
        fg->AddCircleFilled(mp, 1.2f * S, IM_COL32(255,255,255,255));
        const auto hits = v.spot_map->at(mp.x / std::max(1.0f, io.DisplaySize.x), mp.y / std::max(1.0f, io.DisplaySize.y));
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(330 * S);
        if (hits.empty()) ImGui::TextDisabled("No clear particle here");
        for (size_t i = 0; i < hits.size() && i < 3; ++i) {
          const auto& name = hits[i];
          if (i) ImGui::Separator();
          ImGui::TextUnformatted(name.c_str());
          if (std::find(v.move_phases.begin(), v.move_phases.end(), name) != v.move_phases.end())
            ImGui::TextDisabled("Pin includes all four startup phases");
          if (v.effect_index) {
            const auto& moves = recolor_test::fx_search::moves(*v.effect_index, name);
            if (!moves.empty()) ImGui::TextDisabled("%s", moves.c_str());
          }
          int emitters = 0, materials = 0;
          for (const auto& cc : v.captured) if (cc.effect == name) ++emitters;
          for (const auto& m : v.captured_mats) if (m.effect == name && (!m.advanced || m.edited || filter.advanced)) ++materials;
          if (emitters || materials) ImGui::TextDisabled("Emitter controls  %d    Material controls  %d", emitters, materials);
          for (const auto& [effect, palette] : v.captured_named)
            if (effect == name) ImGui::TextDisabled("Palette  %s", palette.c_str());
        }
        if (hits.size() > 3) ImGui::TextDisabled("+ %d more", static_cast<int>(hits.size() - 3));
        if (!hits.empty()) ImGui::TextUnformatted(hits.size() == 1 ? "Click to pin" : "Click to pin all, strongest first");
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
        if (!hits.empty() && ImGui::IsMouseClicked(0)) {
          filter.clear();
          filter.pinned = hits;
          if (std::any_of(hits.begin(), hits.end(), [&](const auto& n) {
                return std::find(v.move_phases.begin(), v.move_phases.end(), n) != v.move_phases.end();
              })) recolor_test::fx_search::includePhases(filter.pinned, v.move_phases);
          recolor_test::endEffectScan(true);
        }
      }
      ImGui::SameLine();
      if (!filter.pinned.empty()) {
        if (ImGui::SmallButton("Unpin")) { filter.pinned.clear(); filter.backTop = true; }
      } else if (v.fx_follow && !v.on_screen.empty()) {
        if (ImGui::SmallButton(v.move_title.empty() ? "Pin recent" : "Pin move")) {
          filter.clear();
          filter.pinned = v.on_screen;
          recolor_test::fx_search::includePhases(filter.pinned, v.move_phases);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Keep this group while other moves play.");
      } else {
        if (ImGui::SmallButton(v.fx_follow ? "All listed" : "Follow moves")) { filter.clear(); recolor_test::onScreen(!v.fx_follow); }
      }
      ImGui::SameLine();
      if (!v.recent_moves.empty() && !v.spot_busy && !swatches.active) {
        if (ImGui::SmallButton("Recent")) ImGui::OpenPopup("fx_recent");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pin an earlier move without replaying it.");
        if (ImGui::BeginPopup("fx_recent")) {
          ImGui::TextDisabled("Pin a previous move");
          for (const auto& r : v.recent_moves) {
            ImGui::PushID(r.state.c_str());
            if (ImGui::Selectable(r.title.c_str())) {
              filter.clear();
              filter.pinned = r.names;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s   (%d effects)",r.state.c_str(),static_cast<int>(r.names.size()));
            ImGui::PopID();
          }
          ImGui::EndPopup();
        }
        ImGui::SameLine();
      }
      if (ImGui::SmallButton("Tools")) ImGui::OpenPopup("fx_tools");
      if (ImGui::BeginPopup("fx_tools")) {
        ImGui::MenuItem("Show advanced values", nullptr, &filter.advanced);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Include distortion, tiling and other material controls.");
        if (ImGui::MenuItem(v.fx_follow ? "Show all listed effects" : "Follow moves")) {
          filter.clear();
          recolor_test::onScreen(!v.fx_follow);
        }
        if (ImGui::MenuItem("List all loaded effects")) { recolor_test::listAllEffects(); if (!filter.searching()) { filter.clear(); recolor_test::onScreen(false); } }
        if (ImGui::MenuItem(v.capturing ? "Capturing..." : "Capture effects for 5 seconds", nullptr, false, !v.capturing)) recolor_test::captureEffects();
        const bool all = std::find(v.hidden_effects.begin(), v.hidden_effects.end(), "*") != v.hidden_effects.end();
        if (ImGui::MenuItem(all ? "Show all effects" : "Hide all effects")) {
          if (all) for (const auto& h : v.hidden_effects) recolor_test::hideEffect(h, false);
          else recolor_test::hideEffect("*", true);
        }
        if (ImGui::MenuItem("Clear list (keep edits)")) { filter.clear(); recolor_test::clearEffectList(); }
        ImGui::EndPopup();
      }
      if (ImGui::GetItemRectMax().x + 115 * S < x1) ImGui::SameLine();
      else ImGui::SetCursorScreenPos(ImVec2(x0, ImGui::GetCursorScreenPos().y));
      if (ImGui::Checkbox("Edited only", &filter.edited_only)) { filter.backTop = true; swatches = {}; }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Limit the current list to changes. Reset all effects also includes unloaded moves.");
      y = ImGui::GetCursorScreenPos().y + 3 * S;
      ImGui::SetCursorScreenPos(ImVec2(x0, y));
      ImGui::SetNextItemWidth((std::max)(x1 - x0 - 115 * S, 60.0f));
      if (ImGui::InputTextWithHint("##cap_find", "Move, effect or material", filter.query, sizeof(filter.query))) {
        filter.backTop = true;
        filter.refresh(v);
      }
      ImGui::SameLine();
      if (ImGui::SmallButton("Clear")) { filter.query[0] = 0; filter.refresh(v); filter.backTop = true; }
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Clear the search text. Effect edits stay in place.");
      multi_tools();
      if (v.fx_follow && !v.move_title.empty()) {
        ImGui::SetCursorScreenPos(ImVec2(x0, ImGui::GetCursorScreenPos().y + 3 * S));
        if (!following) {
          if (ImGui::SmallButton("Follow")) filter.clear();
          ImGui::SameLine();
        }
        ImGui::TextWrapped("P%d  %s   %s", v.move_side + 1, v.move_active ? "Playing" : "Last move", v.move_title.c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s", v.move_state.c_str(),
          following ? "Includes known effects already loaded for this move." : "The list is pinned or filtered. Follow returns to this move.");
      }
      y = ImGui::GetCursorScreenPos().y + 3 * S;
      pop_widget_style();
    }
    void captured_effects(ImDrawList* cl, const float cw) {
          auto& filter = effect_filter;
          push_widget_style();
          const auto indent = [&](float extra = 0.0f) {
            auto at = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos(ImVec2(at.x + pad + extra * S, at.y));
          };
          auto& folds = effect_reset_dialog.folds;
          folds.select(v.effect_slot, v.effect_reset_info.project, filter.limited(v.fx_follow));
          if (filter.backTop) {
            ImGui::SetScrollY(0);
            if (folds.limited) folds.setAll(true);
            filter.backTop = false;
          }
          if (!v.hidden_effects.empty()) {  // So a hidden effect isn't mistaken for a missing one
            { const ImVec2 at = ImGui::GetCursorScreenPos(); ImGui::SetCursorScreenPos(ImVec2(at.x + pad, at.y)); }
            const bool all = std::find(v.hidden_effects.begin(), v.hidden_effects.end(), "*") != v.hidden_effects.end();
            ImGui::TextColored(editorInk(ImVec4(1.0f, 0.55f, 0.2f, 1.0f)), all ? "Every effect is hidden" : "%d effects hidden", static_cast<int>(v.hidden_effects.size()));
            ImGui::SameLine();
            if (ImGui::SmallButton("Show them")) for (const auto& h : v.hidden_effects) recolor_test::hideEffect(h, false);
          }
          // One live control, backed by the four independent emitter keys.
          // A partial capture never silently colors only part of the animation.
          const auto& phases = recolor_test::fx_search::listStartup(v.effect_slot, v.move_phases, filter.pinned);
          if (!phases.empty() && !filter.searching() && !filter.edited_only && !swatches.active && !v.spot_busy) {
            const auto keys = recolor_test::fx_search::startupKeys(v, phases);
            indent();
            if (keys.empty()) {
              ImGui::TextWrapped("Waiting for all four startup colors. Let Dead Spike play through.");
            } else {
              const auto src = std::find_if(v.captured.begin(), v.captured.end(), [&](const auto& c) { return c.key == keys.begin()->second; });
              const bool mixed = std::any_of(v.captured.begin(), v.captured.end(), [&](const auto& c) {
                return keys.count({"", c.key}) && !recolor_test::fx_search::sameColor(c.rgb, src->rgb);
              });
              ImGui::PushID(v.effect_slot.c_str());
              static float color[3] = {};
              static int editing = 0;
              if (ImGui::ColorButton("##startup", ImVec4(src->rgb[0], src->rgb[1], src->rgb[2], 1), ImGuiColorEditFlags_NoDragDrop)) {
                std::copy_n(src->rgb, 3, color);
                editing = ++colorGesture();
                ImGui::OpenPopup("startup_picker");
              }
              if (ImGui::IsItemHovered()) ImGui::SetTooltip("One edit for n01 to n04. The flash, materials and hit effects stay separate.");
              ImGui::SameLine();
              ImGui::TextWrapped("%sStartup sprite   4 phases%s", filter.pinned.empty() ? "" : "Dead Spike   ", mixed ? "   (mixed)" : "");
              if (ImGui::BeginPopup("startup_picker")) {
                ImGui::SetNextItemWidth(240 * S);
                bool changed = ImGui::ColorPicker3("##startup_rgb", color, ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoSidePreview);
                if (ImGui::Button("Apply to all four")) { changed = true; ImGui::CloseCurrentPopup(); }
                if (changed) recolor_test::setSwatchColors(keys, color, v.effect_slot, v.cap_gen, editing);
                ImGui::EndPopup();
              }
              ImGui::PopID();
            }
          }
          struct Group {
            std::vector<int> emitters, materials;
            std::vector<std::string> palettes;
            int advanced = 0;
            int changes = 0;
            std::vector<ImU32> chips;
            void note(const float* color) {
              ++changes;
              if (chips.size() == 3) return;
              const auto c = ImGui::ColorConvertFloat4ToU32({color[0],color[1],color[2],1});
              if (std::find(chips.begin(),chips.end(),c)==chips.end()) chips.push_back(c);
            }
          };
          std::map<std::string, Group> groups;
          std::vector<std::string> order;
          auto add = [&](const std::string& name) -> Group& {
            auto [it, inserted] = groups.try_emplace(name);
            if (inserted && filter.shown(name, v.fx_follow, v.on_screen)) order.push_back(name);
            return it->second;
          };
          for (int i = 0; i < static_cast<int>(v.captured.size()); ++i) {
            const auto& cc = v.captured[static_cast<size_t>(i)];
            if (filter.edited_only && !cc.edited) continue;
            auto& g = add(cc.effect);
            g.emitters.push_back(i);
            if (cc.edited) g.note(cc.rgb);
          }
          if (!filter.edited_only) for (const auto& [eff, pat] : v.captured_named) add(eff).palettes.push_back(pat);
          for (const auto& ec : v.effect_colors) for (const auto& p : ec.per) if (p.edited) {
            auto& g = add(p.effect);
            g.note(p.rgb);
            if (std::find(g.palettes.begin(),g.palettes.end(),ec.label)==g.palettes.end()) g.palettes.push_back(ec.label);
          }
          for (int k = 0; k < static_cast<int>(v.captured_mats.size()); ++k) {
            const auto& m = v.captured_mats[static_cast<size_t>(k)];
            if (filter.edited_only && !m.edited) continue;
            auto& g = add(m.effect);
            if (m.edited) g.note(m.rgb);
            if (m.advanced && !filter.advanced && !m.edited && !recolor_test::fx_search::match(m.label, filter.needle)) ++g.advanced;
            else g.materials.push_back(k);
          }
          if (filter.searching()) {
            indent();
            ImGui::TextDisabled("%d listed of %d matching effects", static_cast<int>(order.size()), static_cast<int>(filter.found.size()));
            if (!filter.found.empty()) {
              indent();
              if (ImGui::SmallButton(filter.pinned.empty() ? "Pin matches" : "Add matches to pins")) {
                for (const auto& name : filter.found)
                  if (std::find(filter.pinned.begin(), filter.pinned.end(), name) == filter.pinned.end()) filter.pinned.push_back(name);
                filter.query[0] = 0;
                filter.backTop = true;
              }
            }
            if (filter.found.size() > order.size()) {
              indent();
              if (ImGui::SmallButton("List loaded effects")) { recolor_test::listAllEffects(); if (v.fx_follow) recolor_test::onScreen(true); }
              ImGui::SameLine();
              ImGui::TextDisabled("or replay the move");
              indent();
              if (ImGui::TreeNode("Not listed yet")) {
                for (const auto& name : filter.found) if (!groups.count(name)) {
                  ImGui::TextDisabled("%s", name.c_str());
                  if (ImGui::IsItemHovered() && v.effect_index) {
                    const auto& moves = recolor_test::fx_search::moves(*v.effect_index, name);
                    if (!moves.empty()) ImGui::SetTooltip("%s", moves.c_str());
                  }
                }
                ImGui::TreePop();
              }
            }
          } else if (!filter.pinned.empty()) {
            order = filter.pinned;
            indent();
            const auto previous = std::find_if(v.recent_moves.begin(),v.recent_moves.end(),
              [&](const auto& r) { return r.names == order; });
            if (previous != v.recent_moves.end())
              ImGui::TextDisabled("%s   (%d pinned)",previous->title.c_str(),static_cast<int>(order.size()));
            else ImGui::TextDisabled("%d pinned", static_cast<int>(order.size()));
          } else if (v.fx_follow && order.empty()) {
            indent();
            ImGui::TextWrapped(v.move_state.empty() ? "Play a move to see its effects here." : "No effects listed for this move yet.");
          } else {
            const std::string mine = "/" + v.slot;
            auto rank = [&](const std::string& n) {
              if (n.rfind("Materials: ", 0) != 0 || n.find("/Color") == std::string::npos) return 2;
              return n.size() >= mine.size() && n.compare(n.size() - mine.size(), mine.size(), mine) == 0 ? 0 : 1;
            };
            std::stable_sort(order.begin(), order.end(), [&](const auto& a, const auto& b) { return rank(a) < rank(b); });
          }
          if (filter.edited_only) std::erase_if(order, [&](const auto& name) {
            const auto it = groups.find(name);
            return it == groups.end() || it->second.changes == 0;
          });
          if (order.empty() && filter.edited_only) {
            indent();
            ImGui::TextWrapped("No edited groups in this list. Check the palette below or play a move to load its effects.");
          }
          if (!order.empty()) { indent(); ImGui::TextDisabled("Shift + hover a color to preview its tint."); }
          for (const std::string& eff : order) {
            const auto& group = groups[eff];
            const bool open = folds.isOpen(eff);
            ImGui::PushID(eff.c_str());
            ImGui::Dummy(ImVec2(cw, 3 * S));
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const std::string move = v.effect_index ? recolor_test::fx_search::moves(*v.effect_index,eff) : std::string{};
            std::string title = std::string(open ? "[-]  " : "[+]  ") + (move.empty() ? eff : move);
            const auto& sequence = recolor_test::fx_search::startup(v.effect_slot.substr(0,3),"KAO_SP08_DS");
            if (!move.empty() && !sequence.empty()) {
              const auto it = std::find(sequence.begin(),sequence.end(),eff);
              if (it != sequence.end()) title += "   /   Startup " + std::to_string(1 + (it - sequence.begin()));
              else if (eff == "kao_409_start") title += "   /   Flash";
            }
            const auto changes = group.changes ? std::to_string(group.changes) + (group.changes==1 ? " edit" : " edits") : std::string{};
            const float titleH = f_body->FontSize + (move.empty() ? 0 : f_small->FontSize + 1*S) + 8*S;
            if (ImGui::InvisibleButton("cap_hdr", {(std::max)(cw, 1.0f), titleH})) folds.toggle(eff);
            const bool hov = ImGui::IsItemHovered();
            const float right=at.x+cw-pad, cy=at.y+titleH/2;
            cl->AddRectFilled({at.x+pad-3*S,at.y},{right+3*S,at.y+titleH},hov ? BORDER : CHIP);
            float tx=right-text_w(f_small,changes)-5*S;
            if (!changes.empty()) text(cl,f_small,{tx,cy-f_small->FontSize/2},LABEL,changes);
            for (const auto& chip:group.chips) {
              tx-=14*S;
              cl->AddCircleFilled({tx+2*S,cy},5*S,chip);
              cl->AddCircle({tx+2*S,cy},5*S,RGBA(220,220,236,98));
            }
            cl->PushClipRect({at.x,at.y},{tx-6*S,at.y+titleH},true);
            text(cl,f_body,{at.x+pad+3*S,at.y+4*S},TEXT,title);
            if (!move.empty()) text(cl,f_small,{at.x+pad+24*S,at.y+f_body->FontSize+5*S},MUTED,eff);
            cl->PopClipRect();
            if (hov) ImGui::SetTooltip("%s%s%s", move.c_str(),move.empty() ? "" : "\n",eff.c_str());
            if (open) {
              if (text_w(f_body,title)>tx-at.x-pad-10*S) { indent(8); ImGui::TextWrapped("%s",move.empty()?eff.c_str():move.c_str()); }
              if (eff.rfind("Materials: ", 0) != 0) {
                indent(8);
                const bool hid = std::find(v.hidden_effects.begin(), v.hidden_effects.end(), eff) != v.hidden_effects.end();
                const bool all_hid = std::find(v.hidden_effects.begin(), v.hidden_effects.end(), "*") != v.hidden_effects.end();
                if (!all_hid && ImGui::SmallButton(hid ? "Show" : "Hide")) recolor_test::hideEffect(eff, !hid);
                if (swatches.active && (!group.emitters.empty() || !group.materials.empty())) {
                  if (!all_hid) ImGui::SameLine();
                  if (ImGui::SmallButton("Select colors")) recolor_test::fx_search::selectColors(swatches, v, filter, eff, nullptr);
                  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add this effect's colors. Shared materials, scales and advanced values stay manual.");
                } else if (!group.emitters.empty()) {
                  if (!all_hid) ImGui::SameLine();
                  const auto& first = v.captured[static_cast<size_t>(group.emitters.front())];
                  float all[3] = {first.rgb[0], first.rgb[1], first.rgb[2]};
                  if (ImGui::ColorEdit3("Emitters##all", all, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_PickerHueWheel))
                    for (int i : group.emitters)
                      if (v.captured[static_cast<size_t>(i)].label.find("color scale") == std::string::npos) recolor_test::setCapturedColor(i, all, v.cap_gen);
                  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Set emitter colors together. Keeps color scales and material values.");
                }
              }
              if (group.emitters.empty() && group.materials.empty() && group.palettes.empty() && !group.advanced) {
                indent(8); ImGui::TextWrapped("No direct controls found. Check the palette colors below.");
              }
              for (int i : group.emitters) {
                const auto& cc = v.captured[static_cast<size_t>(i)];
                ImGui::PushID(7000 + i);
                indent(8);
                float c[3] = {cc.rgb[0], cc.rgb[1], cc.rgb[2]};
                if (effect_swatch(cc.label.c_str(), c, {"", cc.key})) recolor_test::setCapturedColor(i, c, v.cap_gen);
                if (io.KeyShift && ImGui::IsItemHovered() && !ImGui::IsAnyItemActive() && !v.spot_busy) {
                  preview_row = i;
                  ImGui::SetTooltip("Temporary tint. Replay if it only changes when the particle starts.");
                } else files_tip(cc.files);
                if (!swatches.active && cc.edited) {
                  ImGui::SameLine();
                  if (ImGui::SmallButton("Reset")) recolor_test::resetCapturedColor(i, v.cap_gen);
                  files_tip(cc.files);
                }
                ImGui::PopID();
              }
              for (int k : group.materials) {
                const auto& m = v.captured_mats[static_cast<size_t>(k)];
                ImGui::PushID(9000 + k);
                indent(8);
                float c[3] = {m.rgb[0], m.rgb[1], m.rgb[2]};
                const auto label = (m.shared > 1 ? "[Shared] " : std::string()) + m.label;
                if (effect_swatch(label.c_str(), c, {"", m.key})) recolor_test::setCapturedMatColor(k, c, v.cap_gen);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nChanges every effect using this material (%d listed).", m.label.c_str(), m.shared);
                if (!m.advanced) tint_on_hover(3, {"", m.key});
                files_tip(m.files);
                if (!swatches.active && m.edited) {
                  ImGui::SameLine();
                  if (ImGui::SmallButton("Reset")) recolor_test::resetCapturedMatColor(k, v.cap_gen);
                  files_tip(m.files);
                }
                ImGui::PopID();
              }
              if (group.advanced) {
                indent(8);
                if (ImGui::SmallButton("Show advanced values")) filter.advanced = true;
                ImGui::SameLine(); ImGui::TextDisabled("(%d)", group.advanced);
              }
              for (const auto& pat : group.palettes) {
                indent(8); ImGui::TextDisabled("Uses %s", pat.c_str());
              }
            }
            ImGui::PopID();
          }
          pop_widget_style();
    }

    void tab_auto(ImDrawList* cl, const float cw) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        float ay = at.y + 4 * S;
        draw_auto(cl, at.x + pad, at.x + cw - pad, ay, v);
        ImGui::SetCursorScreenPos(ImVec2(at.x, ay));
        ImGui::Dummy(ImVec2(cw, 1));  // The page's height, for its scroll
    }
    void regions_rows(ImDrawList* cl, const float cw) {
        static bool details_open = false;  // The small regions' group. While it's closed, the list stays the outfit's parts
        static bool away_open = false;
        // Small details sit under the big region they're on, and its row's "+3" opens them. The rest (none near)
        // go in the group.
        static std::vector<char> kids_open;
        static int kids_part = -2, kids_r = -1;
        if (kids_part != v.part || kids_r != R) { kids_open.assign(static_cast<size_t>(R), 0); kids_part = v.part; kids_r = R; }
        auto is_row = [&](int k) { return k >= 0 && k < R && v.regions[static_cast<size_t>(k)].listed && !v.regions[static_cast<size_t>(k)].detail; };
        std::vector<std::vector<int>> kids(static_cast<size_t>(R));
        std::vector<int> loose;  // small ones with no row to sit under
        for (int i = 0; i < R; i++) {
          const auto& r = v.regions[static_cast<size_t>(i)];
          if (!r.detail) continue;
          if (r.listed && is_row(r.parent)) kids[static_cast<size_t>(r.parent)].push_back(i);
          else loose.push_back(i);
        }
        static std::vector<int> sel_seen;
        if (sel_seen != g_sel) {  // A newly selected one shows by opening its row once. Closing it again keeps it closed
          sel_seen = g_sel;
          for (int s : g_sel)
            if (s >= 0 && s < R && v.regions[static_cast<size_t>(s)].detail && is_row(v.regions[static_cast<size_t>(s)].parent))
              kids_open[static_cast<size_t>(v.regions[static_cast<size_t>(s)].parent)] = 1;
        }
        std::vector<std::pair<int, int>> order;  // (region, depth): the rows in list order
        for (int i = 0; i < R; i++) {
          if (v.regions[static_cast<size_t>(i)].detail || v.regions[static_cast<size_t>(i)].off_model) continue;
          order.push_back({i, 0});
          for (int k : kids[static_cast<size_t>(i)])  // Open, or the selected one, which always shows
            if (kids_open[static_cast<size_t>(i)] || std::find(g_sel.begin(), g_sel.end(), k) != g_sel.end()) order.push_back({k, 1});
        }
        for (int k : loose) if (!v.regions[static_cast<size_t>(k)].off_model) order.push_back({k, 0});
        int away = 0;
        for (int i = 0; i < R; i++)
          if (v.regions[static_cast<size_t>(i)].off_model) { order.push_back({i, 0}); away++; }
        bool away_done = false;
        int details = 0;
        bool header_done = false;
        for (int k : loose) details += v.regions[static_cast<size_t>(k)].listed;
        for (const auto& [i, depth] : order) {
          const auto& r = v.regions[static_cast<size_t>(i)];
          const bool chosen = std::find(g_sel.begin(), g_sel.end(), i) != g_sel.end();
          if (r.off_model && !away_done) {
            away_done = true;
            ImGui::PushID("away");
            const ImVec2 ha = ImGui::GetCursorScreenPos(), hb(ha.x + cw, ha.y + row);
            if (ImGui::InvisibleButton("hdr", ImVec2(cw, row))) away_open = !away_open;
            const bool hov = ImGui::IsItemHovered();
            if (hov) ImGui::SetTooltip("The editor has not seen the model draw these yet (a prop or a form that only shows during a move).\nThey can be edited like any other.");
            const std::string h = std::string(away_open ? "[-]  " : "[+]  ") + "Not seen on the model (" + std::to_string(away) + ")";
            text(cl, f_body, ImVec2(ha.x + pad, (ha.y + hb.y) * 0.5f - f_body->FontSize * 0.5f), hov ? TEXT : LABEL, h);
            ImGui::PopID();
          }
          if (r.off_model && !away_open && !chosen) continue;
          if (!r.listed && !r.off_model && !chosen) continue;  // A twin is listed under its row
          if (r.detail && !r.off_model && depth == 0 && !header_done && details > 0) {  // the group's header, before the first loose small region
            header_done = true;
            ImGui::PushID("details");
            const ImVec2 ha = ImGui::GetCursorScreenPos(), hb(ha.x + cw, ha.y + row);
            const bool hit = ImGui::InvisibleButton("hdr", ImVec2(cw, row));
            if (hit) details_open = !details_open;
            const std::string h = std::string(details_open ? "[-]  " : "[+]  ") + "Small details (" + std::to_string(details) + ")";
            text(cl, f_body, ImVec2(ha.x + pad, (ha.y + hb.y) * 0.5f - f_body->FontSize * 0.5f), ImGui::IsItemHovered() ? TEXT : LABEL, h);
            ImGui::PopID();
          }
          if (r.detail && !r.off_model && depth == 0 && !details_open && !chosen) continue;
          ImGui::PushID(i);
          const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + cw, a.y + row);
          const auto it = std::find(g_sel.begin(), g_sel.end(), i);
          const bool sel = it != g_sel.end(), picking = g_pick_region == i;
          if (sel) {
            cl->AddRectFilled(a, b, CURSOR);
            cl->AddRectFilled(a, ImVec2(a.x + 3 * S, b.y), RED);
          }
          const float cy = a.y + row * 0.5f, sx = a.x + pad + depth * 18 * S;  // Indented when it's under its region
          if (depth > 0) cl->AddLine(ImVec2(a.x + pad + 6 * S, a.y), ImVec2(a.x + pad + 6 * S, cy), BORDER);
          const ImVec2 la(sx, cy - sw * 0.5f), lb(sx + sw, cy + sw * 0.5f), sa(lb.x + 4 * S, la.y), sb(sa.x + sw, lb.y);
          const uint32_t lit = picking && g_pick_which == 0 ? pack_rgb(g_pick_col) : r.lit;
          const uint32_t shadow = picking && g_pick_which == 1 ? pack_rgb(g_pick_col) : r.shadow;
          cl->AddRectFilled(la, lb, rgb_u32(lit));
          cl->AddRect(la, lb, picking && g_pick_which == 0 ? RED : BORDER);
          cl->AddRectFilled(sa, sb, rgb_u32(shadow));
          cl->AddRect(sa, sb, picking && g_pick_which == 1 ? RED : BORDER);
          float lx = sb.x + 10 * S;
          if (sel && g_sel.size() > 1) {  // the order a gradient goes in
            const std::string ord = std::to_string(it - g_sel.begin() + 1);
            text(cl, f_small, ImVec2(lx, cy - f_small->FontSize * 0.5f), RED_TEXT, ord);
            lx += text_w(f_small, "00") + 4 * S;
          }
          const std::string label = region_label(v, i);
          const bool renaming = g_rename_region == i;
          if (!renaming) text(cl, f_body, ImVec2(lx, cy - f_body->FontSize * 0.5f), sel ? TEXT : r.unseen || r.off_model ? DIM : LABEL, label);  // Unseen means the camera can't show it
          float name_w = renaming ? 200 * S : std::max(text_w(f_body, label.c_str()), text_w(f_body, "Region 000"));
          if (!renaming && r.twins > 1) {  // Regions that look the same in this color share one row and are edited together
            const std::string tw = "x" + std::to_string(r.twins);
            const float tx = lx + name_w + 6 * S;
            text(cl, f_small, ImVec2(tx, cy - f_small->FontSize * 0.5f), DIM, tw);
            if (ImGui::IsMouseHoveringRect(ImVec2(tx, a.y), ImVec2(tx + text_w(f_small, tw.c_str()), b.y)) && over_window())
              ImGui::SetTooltip("%d regions share this color", r.twins);
            name_w += 6 * S + text_w(f_small, tw.c_str());
          }
          if (!renaming && !r.only_on.empty()) {  // Only a hidden model draws it, like Ky's Dragon Install glow
            const std::string tg = r.only_on + " only";
            const float tx = lx + name_w + 6 * S;
            text(cl, f_small, ImVec2(tx, cy - f_small->FontSize * 0.5f), DIM, tg);
            if (ImGui::IsMouseHoveringRect(ImVec2(tx, a.y), ImVec2(tx + text_w(f_small, tg.c_str()), b.y)) && over_window())
              ImGui::SetTooltip("Only the %s model draws this (seen during its move)", r.only_on.c_str());
            name_w += 6 * S + text_w(f_small, tg.c_str());
          }
          text(cl, f_small, ImVec2(lx + name_w + 8 * S, cy - f_small->FontSize * 0.5f), DIM, hex_of(lit));
          char pct[16];
          snprintf(pct, sizeof(pct), "%.1f%%", r.share * 100.0f);
          float rx = a.x + cw - pad;
          if (r.edited) {
            const float bw = small_button_w("Reset");
            if (small_button(cl, "reset", "Reset", ImVec2(rx - bw, cy - CHIP_H * S * 0.5f))) recolor_test::reset(i);
            files_tip(v.part_files);
            rx -= bw + 8 * S;
          }
          if (depth == 0 && !r.detail && !kids[static_cast<size_t>(i)].empty()) {  // Open or close its small details here
            const int nk = static_cast<int>(kids[static_cast<size_t>(i)].size());
            const std::string kl = (kids_open[static_cast<size_t>(i)] ? "- " : "+ ") + std::to_string(nk);
            const float kw = small_button_w(kl.c_str());
            if (small_button(cl, "kids", kl.c_str(), ImVec2(rx - kw, cy - CHIP_H * S * 0.5f), true, kids_open[static_cast<size_t>(i)] != 0))
              kids_open[static_cast<size_t>(i)] = !kids_open[static_cast<size_t>(i)];
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s %d detail%s", kids_open[static_cast<size_t>(i)] ? "Hide" : "Show", nk, nk == 1 ? "" : "s");
            rx -= kw + 8 * S;
          }
          // A swatch opens (or closes) its picker; the rest of the row selects the region.
          for (int which = 0; which < 2; which++) {
            const bool sw_hit = clicked_rect(which ? "sw_s" : "sw_l", which ? sa : la, which ? sb : lb);
            files_tip(v.part_files);
            if (!sw_hit) continue;
            if (picking && g_pick_which == which) { g_pick_region = -1; continue; }
            g_pick_region = i;
            g_pick_which = which;
            unpack_rgb(which ? r.shadow : r.lit, g_pick_col);
          }
          if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && ImGui::IsMouseHoveringRect(ImVec2(lx, a.y), ImVec2(lx + name_w, b.y)) && over_window() && !renaming) {
            g_rename_region = i;
            g_rename_focus = true;
            snprintf(g_rename_buf, sizeof(g_rename_buf), "%s", r.name.c_str());
          }
          const bool row_hit = clicked_rect("row", ImVec2(sb.x + 4 * S, a.y), ImVec2(rx - text_w(f_small, pct) - 6 * S, b.y));
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s of the texture", pct);
          files_tip(v.part_files);
          if (row_hit) {
            if (io.KeyShift && g_sel_anchor >= 0) {
              std::vector<int> range;  // In the list's order, where a region's details sit under it
              int from = -1, to = -1;
              for (int k = 0; k < static_cast<int>(order.size()); k++) {
                if (order[static_cast<size_t>(k)].first == g_sel_anchor) from = k;
                if (order[static_cast<size_t>(k)].first == i) to = k;
              }
              if (from < 0) from = to;
              for (int k = std::min(from, to); k >= 0 && k <= std::max(from, to); k++) {
                const int rg = order[static_cast<size_t>(k)].first;
                if (v.regions[static_cast<size_t>(rg)].listed || v.regions[static_cast<size_t>(rg)].off_model) range.push_back(rg);
              }
              if (to < from) std::reverse(range.begin(), range.end());
              set_selection(range);
            } else if (io.KeyCtrl) {
              std::vector<int> s = g_sel;
              if (sel) s.erase(std::find(s.begin(), s.end(), i)); else s.push_back(i);
              set_selection(s);
              g_sel_anchor = i;
            } else {
              set_selection(sel && g_sel.size() == 1 ? std::vector<int>{} : std::vector<int>{i});
              g_sel_anchor = i;
            }
          }
          push_widget_style();
          if (ImGui::BeginPopupContextItem("ctx")) {
            const std::vector<int> targets = sel ? g_sel : std::vector<int>{i};
            if (ImGui::MenuItem("Copy colors")) { g_clip_set = true; g_clip_lit = r.lit; g_clip_shadow = r.shadow; }
            if (ImGui::MenuItem("Group same colors", nullptr, v.group_same)) recolor_test::groupSame(!v.group_same);
            if (ImGui::MenuItem(targets.size() > 1 ? "Paste colors to the selection" : "Paste colors", nullptr, false, g_clip_set)) paste_to(targets);
            if (ImGui::MenuItem(targets.size() > 1 ? "Reset the selection" : "Reset", nullptr, false, true))
              for (int t : targets) recolor_test::reset(t);
            {
              const bool own = std::any_of(targets.begin(), targets.end(), [&](int t) { return t >= 0 && t < static_cast<int>(v.regions.size()) && v.regions[static_cast<size_t>(t)].own_shadow; });
              if (ImGui::MenuItem("Link shadow to the color again", nullptr, false, own))
                for (int t : targets) recolor_test::relinkShadow(t);
            }
            if (ImGui::MenuItem("Rename")) {
              g_rename_region = i;
              g_rename_focus = true;
              snprintf(g_rename_buf, sizeof(g_rename_buf), "%s", r.name.c_str());
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Remap regions", nullptr, false, !v.exporting)) recolor_test::remap();
            if (ImGui::MenuItem("Reload colors", nullptr, false, !v.exporting)) recolor_test::readColorsAgain();
            ImGui::EndPopup();
          }
          if (renaming) {  // Typed in place of the label. Enter keeps it, Escape leaves it as it was, empty clears it
            ImGui::SetCursorScreenPos(ImVec2(lx, cy - ImGui::GetFrameHeight() * 0.5f));
            ImGui::SetNextItemWidth(200 * S);
            if (g_rename_focus) { ImGui::SetKeyboardFocusHere(); g_rename_focus = false; }
            const bool done = ImGui::InputTextWithHint("##rename", ("Region " + std::to_string(i + 1)).c_str(), g_rename_buf, sizeof(g_rename_buf),
                                                       ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) g_rename_region = -1;
            else if (done || ImGui::IsItemDeactivated()) { recolor_test::renameRegion(i, g_rename_buf); g_rename_region = -1; }
          }
          pop_widget_style();
          cl->AddLine(ImVec2(a.x + pad, b.y - 1), ImVec2(b.x - pad, b.y - 1), DIVIDER);
          ImGui::SetCursorScreenPos(a);
          ImGui::Dummy(ImVec2(cw, row));
          if (picking) {
            push_widget_style();
            ImGui::SetCursorScreenPos(ImVec2(sx, ImGui::GetCursorScreenPos().y + 4 * S));
            ImGui::SetNextItemWidth(std::min(cw - 2 * pad, 280 * S));
            ImGui::ColorPicker3("##pick", g_pick_col, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview |
                                                      ImGuiColorEditFlags_PickerHueBar | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_DisplayHex);
            files_tip(v.part_files);
            if (ImGui::IsItemDeactivatedAfterEdit()) {
              if (g_pick_which == 0) recolor_test::setLit(i, pack_rgb(g_pick_col));
              else recolor_test::setShadow(i, pack_rgb(g_pick_col));
            }
            pop_widget_style();
            ImGui::Dummy(ImVec2(cw, 8 * S));
          }
          ImGui::PopID();
        }
    }
    void material_colors(ImDrawList* cl, const float cw) {
        if (!v.material_colors.empty()) {  // colors the materials draw with besides the texture (glow, edges)
          if (std::any_of(v.material_colors.begin(), v.material_colors.end(), [](const auto& m) { return !m.picture; })) {
            ImGui::Dummy(ImVec2(cw, 8 * S));
            { const ImVec2 at = ImGui::GetCursorScreenPos(); text(cl, f_small, ImVec2(at.x + pad, at.y), MUTED, "Material colors"); }
            ImGui::Dummy(ImVec2(cw, f_small->FontSize + 6 * S));
          }
          push_widget_style();
          for (int i = 0; i < static_cast<int>(v.material_colors.size()); i++) {
            const auto& mc = v.material_colors[static_cast<size_t>(i)];
            if (mc.number || mc.picture) continue;
            ImGui::PushID(5000 + i);
            { const ImVec2 at = ImGui::GetCursorScreenPos(); ImGui::SetCursorScreenPos(ImVec2(at.x + pad, at.y)); }
            float c[4] = {mc.rgba[0], mc.rgba[1], mc.rgba[2], mc.rgba[3]};
            if (ImGui::ColorEdit4(mc.label.c_str(), c, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoInputs |
                                                       ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_PickerHueWheel))
              recolor_test::setMaterialColor(i, c);
            tint_on_hover(2, {"", mc.label});
            if (mc.label == "Lines (decal)" && ImGui::IsItemHovered()) ImGui::SetTooltip("The decal lines' color shows in training only for now.");
            files_tip(mc.files);
            if (mc.edited) {
              ImGui::SameLine();
              if (ImGui::SmallButton("Reset")) recolor_test::resetMaterialColor(i);
              files_tip(mc.files);
            }
            ImGui::PopID();
          }
          if (std::any_of(v.material_colors.begin(), v.material_colors.end(), [](const auto& m) { return m.number; })) {
            pop_widget_style();
            ImGui::Dummy(ImVec2(cw, 8 * S));
            { const ImVec2 at = ImGui::GetCursorScreenPos(); text(cl, f_small, ImVec2(at.x + pad, at.y), MUTED, "Material numbers"); }
            ImGui::Dummy(ImVec2(cw, f_small->FontSize + 6 * S));
            push_widget_style();
            for (int i = 0; i < static_cast<int>(v.material_colors.size()); i++) {
              const auto& mc = v.material_colors[static_cast<size_t>(i)];
              if (!mc.number) continue;
              ImGui::PushID(5000 + i);
              { const ImVec2 at = ImGui::GetCursorScreenPos(); ImGui::SetCursorScreenPos(ImVec2(at.x + pad, at.y)); }
              float n = mc.rgba[0];
              const float step = (std::max)(std::fabs(mc.base), 0.01f) * 0.01f;
              ImGui::SetNextItemWidth(90 * S);
              if (ImGui::DragFloat(mc.label.c_str(), &n, step, 0.0f, 0.0f, "%.4f", ImGuiSliderFlags_NoRoundToFormat) && std::isfinite(n)) {
                const float c[4] = {n, 0.0f, 0.0f, 1.0f};
                recolor_test::setMaterialColor(i, c);
              }
              if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drag to change, or Ctrl+click to type. The game's own value is %.4f.", mc.base);
              files_tip(mc.files);
              if (mc.edited) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Reset")) recolor_test::resetMaterialColor(i);
                files_tip(mc.files);
              }
              ImGui::PopID();
            }
          }
          if (std::any_of(v.material_colors.begin(), v.material_colors.end(), [](const auto& m) { return m.picture; })) {
            pop_widget_style();
            ImGui::Dummy(ImVec2(cw, 8 * S));
            { const ImVec2 at = ImGui::GetCursorScreenPos(); text(cl, f_small, ImVec2(at.x + pad, at.y), MUTED, "Material pictures"); }
            ImGui::Dummy(ImVec2(cw, f_small->FontSize + 6 * S));
            push_widget_style();
            for (int i = 0; i < static_cast<int>(v.material_colors.size()); i++) {
              const auto& mc = v.material_colors[static_cast<size_t>(i)];
              if (!mc.picture) continue;
              ImGui::PushID(5000 + i);
              { const ImVec2 at = ImGui::GetCursorScreenPos(); ImGui::SetCursorScreenPos(ImVec2(at.x + pad, at.y)); }
              auto holds = [&](size_t k, int c) { return std::find(mc.pic_members[k].begin(), mc.pic_members[k].end(), c) != mc.pic_members[k].end(); };
              std::string shown = mc.pic_now == 0 ? (mc.pic_note.empty() ? "PNG " + mc.pic_file : std::string("PNG file missing"))
                                                  : "Color " + std::to_string(mc.pic_now) + "'s (not one of this material's)";
              for (size_t k = 0; k < mc.pic_colors.size() && k < mc.pic_members.size(); k++)
                if (mc.pic_now > 0 && holds(k, mc.pic_now)) shown = mc.pic_labels[k];
              ImGui::SetNextItemWidth((std::min)(cw - 2 * pad - 120 * S, 220 * S));
              if (ImGui::BeginCombo(mc.label.c_str(), shown.c_str())) {
                for (size_t k = 0; k < mc.pic_colors.size() && k < mc.pic_members.size(); k++) {
                  if (ImGui::Selectable(mc.pic_labels[k].c_str(), mc.pic_now > 0 && holds(k, mc.pic_now))) {
                    if (holds(k, mc.pic_own)) recolor_test::resetMaterialColor(i);
                    else {
                      const float c[4] = {static_cast<float>(mc.pic_colors[k]), 0.0f, 0.0f, 0.0f};
                      recolor_test::setMaterialColor(i, c);
                    }
                  }
                  if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", mc.pic_tips[k].c_str());
                }
                if (ImGui::Selectable("From an image file...", mc.pic_now == 0)) file_ui::open_color(v,file_ui::Kind::Picture,i);
                ImGui::EndCombo();
              }
              if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s%s%s", mc.tip.c_str(), mc.pic_note.empty() ? "" : "\n", mc.pic_note.c_str());
              files_tip(mc.files);
              if (mc.edited) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Reset")) recolor_test::resetMaterialColor(i);
                files_tip(mc.files);
              }
              if (!mc.pic_note.empty()) {
                { const ImVec2 at = ImGui::GetCursorScreenPos(); ImGui::SetCursorScreenPos(ImVec2(at.x + pad, at.y)); }
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + cw - 2 * pad);
                ImGui::TextUnformatted(mc.pic_note.c_str());
                ImGui::PopTextWrapPos();
              }
              ImGui::PopID();
            }
          }
          pop_widget_style();
          ImGui::Dummy(ImVec2(cw, 6 * S));
        }
    }
    void regions_toggles() {
        {  // shadow follows the lit color (a toggle like the menu's)
          const float tw = 36 * S, th = 18 * S;
          const ImVec2 ta(x1 - tw, y), tb(x1, y + th);
          text(dl, f_small, ImVec2(x0, y + (th - f_small->FontSize) * 0.5f), LABEL, "Link shadow color");
          if (clicked_rect("follow", ImVec2(x0, y), tb)) recolor_test::setShadowFollows(!v.shadow_follows);
          dl->AddRectFilled(ta, tb, v.shadow_follows ? RED : CHIP);
          const float k = th - 6 * S, kx = v.shadow_follows ? tb.x - 3 * S - k : ta.x + 3 * S;
          dl->AddRectFilled(ImVec2(kx, ta.y + 3 * S), ImVec2(kx + k, ta.y + 3 * S + k), v.shadow_follows ? ON_ACCENT : MUTED);
          y += th + 8 * S;
          const ImVec2 ba(x1 - tw, y), bb(x1, y + th);
          text(dl, f_small, ImVec2(x0, y + (th - f_small->FontSize) * 0.5f), LABEL, "Highlight selection");
          if (clicked_rect("blackout", ImVec2(x0, y), bb)) recolor_test::setBlackout(!v.blackout);
          dl->AddRectFilled(ba, bb, v.blackout ? RED : CHIP);
          const float bkx = v.blackout ? bb.x - 3 * S - k : ba.x + 3 * S;
          dl->AddRectFilled(ImVec2(bkx, ba.y + 3 * S), ImVec2(bkx + k, ba.y + 3 * S + k), v.blackout ? ON_ACCENT : MUTED);
          y += th + 8 * S;
          {  // free camera
            const ImVec2 ca(x1 - tw, y), cb(x1, y + th);
            text(dl, f_small, ImVec2(x0, y + (th - f_small->FontSize) * 0.5f), LABEL, "Free camera");
            if (ImGui::IsMouseHoveringRect(ImVec2(x0, y), ImVec2(x0 + text_w(f_small, "Free camera"), y + th)) && over_window()) ImGui::SetTooltip("%s", recolor_test::kCamHelp);
            if (clicked_rect("freecam", ImVec2(x0, y), cb)) recolor_test::setFreeCamera(!v.free_cam);
            dl->AddRectFilled(ca, cb, v.free_cam ? RED : CHIP);
            const float ckx = v.free_cam ? cb.x - 3 * S - k : ca.x + 3 * S;
            dl->AddRectFilled(ImVec2(ckx, ca.y + 3 * S), ImVec2(ckx + k, ca.y + 3 * S + k), v.free_cam ? ON_ACCENT : MUTED);
            y += th + 8 * S;
            {  // follow the selection, a row of its own like the others
              const ImVec2 fa(x1 - tw, y), fb(x1, y + th);
              text(dl, f_small, ImVec2(x0, y + (th - f_small->FontSize) * 0.5f), LABEL, "Follow selection");
              if (clicked_rect("follow_sel", ImVec2(x0, y), fb)) recolor_test::setFollow(!v.follow);
              dl->AddRectFilled(fa, fb, v.follow ? RED : CHIP);
              const float fkx = v.follow ? fb.x - 3 * S - k : fa.x + 3 * S;
              dl->AddRectFilled(ImVec2(fkx, fa.y + 3 * S), ImVec2(fkx + k, fa.y + 3 * S + k), v.follow ? ON_ACCENT : MUTED);
            }
            y += th + 4 * S;
            if (!v.cam_info.empty() && v.cam_info != recolor_test::kCamHelp) { text(dl, f_small, ImVec2(x0, y), MUTED, v.cam_info); y += f_small->FontSize + 4 * S; }
            y += 6 * S;
          }
        }
    }
    void regions_tools() {
        {  // the selection's tools
          const bool any = !g_sel.empty();
          float bx = x0;
          if (small_button(dl, "copy", "Copy", ImVec2(bx, y), any)) {
            g_clip_set = true;
            g_clip_lit = v.regions[static_cast<size_t>(g_sel[0])].lit;
            g_clip_shadow = v.regions[static_cast<size_t>(g_sel[0])].shadow;
          }
          bx += small_button_w("Copy") + 4 * S;
          if (small_button(dl, "paste", "Paste", ImVec2(bx, y), any && g_clip_set)) paste_to(g_sel);
          bx += small_button_w("Paste") + 4 * S;
          if (small_button(dl, "grad", "Gradient", ImVec2(bx, y), true, g_grad_open)) g_grad_open = !g_grad_open;
          bx += small_button_w("Gradient") + 4 * S;
          if (small_button(dl, "reset_sel", "Reset", ImVec2(bx, y), any))
            for (int r : g_sel) recolor_test::reset(r);
          bx += small_button_w("Reset") + 10 * S;
          {  // Chroma key colors paint the selection flat (lit and shadow the same pure color) to key out later
            const struct { const char* name; uint32_t rgb; } keys[3] = {{"G", 0x00FF00}, {"B", 0x0000FF}, {"R", 0xFF0000}};
            for (const auto& k : keys) {
              ImGui::PushID(k.name);
              if (small_button(dl, "key", k.name, ImVec2(bx, y), any)) {
                std::vector<recolor_test::Pick> picks;
                for (int r : g_sel) picks.push_back({r, k.rgb, 1, k.rgb});  // Shadow exactly the same, so no shading breaks the key
                recolor_test::setPairs(picks, 2);  // Exactly the key color, on a gradient row too
              }
              if (ImGui::IsItemHovered()) ImGui::SetTooltip("Flat chroma %s, for keying", k.rgb == 0x00FF00 ? "green" : k.rgb == 0x0000FF ? "blue" : "red");
              ImGui::PopID();
              bx += small_button_w(k.name) + 2 * S;
            }
            bx += 8 * S;
          }
          if (g_clip_set) {  // what's on the clipboard
            const ImVec2 ca(bx, y + 3 * S), cb(bx + 16 * S, y + CHIP_H * S - 3 * S);
            dl->AddRectFilled(ca, ImVec2(ca.x + 8 * S, cb.y), rgb_u32(g_clip_lit));
            dl->AddRectFilled(ImVec2(ca.x + 8 * S, ca.y), cb, rgb_u32(g_clip_shadow));
            dl->AddRect(ca, cb, BORDER);
            bx += 22 * S;
          }
          y += CHIP_H * S + 8 * S;
        }
    }
    void regions_gradient() {
        if (g_grad_open) {  // options, presets, then a custom one
          {
            push_widget_style();
            ImGui::SetCursorScreenPos(ImVec2(x0, y));
            ImGui::Checkbox("Every region", &g_grad_each);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Each region its own step, the look-alikes under a row too (more steps). Off: one step per row.");
            ImGui::SameLine();
            ImGui::Checkbox("Dark to light", &g_grad_dark);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Steps go from the darkest region to the lightest, as worn. Off: the order you picked them.");
            pop_widget_style();
            y += CHIP_H * S + 6 * S;
          }
          const auto& ps = grad_presets();
          const float gw = (x1 - x0 - 4 * S * 3) / 4.0f, gh = 34 * S;
          for (size_t i = 0; i < ps.size(); i++) {
            const float gx = x0 + static_cast<float>(i % 4) * (gw + 4 * S), gy = y + static_cast<float>(i / 4) * (gh + 4 * S);
            const ImVec2 a(gx, gy), b(gx + gw, gy + gh);
            const uint32_t base = !g_sel.empty() ? v.regions[static_cast<size_t>(g_sel[0])].lit : 0xC0303A;
            for (int s = 0; s < 16; s++) {  // the gradient as 16 slices
              const float sx0 = a.x + (b.x - a.x) * s / 16.0f, sx1 = a.x + (b.x - a.x) * (s + 1) / 16.0f;
              dl->AddRectFilled(ImVec2(sx0, a.y), ImVec2(sx1, a.y + gh - f_small->FontSize - 6 * S),
                                rgb_u32(grad_at(static_cast<int>(i), s / 15.0f, base)));
            }
            ImGui::PushID(static_cast<int>(i));
            const bool hit = clicked_rect("preset", a, b);
            const bool hov = ImGui::IsItemHovered();
            files_tip(v.part_files);
            ImGui::PopID();
            dl->AddRect(a, b, hov ? RED : BORDER);
            text(dl, f_small, ImVec2(a.x + 4 * S, b.y - f_small->FontSize - 2 * S), hov ? TEXT : LABEL, ps[i].name);
            if (hit) apply_gradient(static_cast<int>(i), v);
          }
          y += (gh + 4 * S) * static_cast<float>((ps.size() + 3) / 4) + 2 * S;
          {  // a palette's colors as the gradient
            const char* pl = "A palette's colors...";
            if (small_button(dl, "gpal", pl, ImVec2(x0, y), !g_sel.empty())) ImGui::OpenPopup("grad_palettes");
            files_tip(v.part_files);
            push_widget_style();
            if (ImGui::BeginPopup("grad_palettes")) {
              ImGui::BeginChild("gpals", ImVec2(272 * S, 320 * S));
              for (size_t i = 0; i < palettes().size(); i++)
                if (palette_row(i)) { apply_gradient(static_cast<int>(ps.size() + i), v); ImGui::CloseCurrentPopup(); }
              ImGui::EndChild();
              ImGui::EndPopup();
            }
            pop_widget_style();
            y += CHIP_H * S + 6 * S;
          }
          // custom: from -> to, then apply
          push_widget_style();
          ImGui::SetCursorScreenPos(ImVec2(x0, y));
          ImGui::TextUnformatted("Custom");
          ImGui::SameLine();
          ImGui::ColorEdit3("##gfrom", g_grad_from, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_PickerHueBar);
          ImGui::SameLine();
          ImGui::TextUnformatted(g_grad_use_mid ? "via" : "to");
          ImGui::SameLine();
          if (g_grad_use_mid) {
            ImGui::ColorEdit3("##gmid", g_grad_mid, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_PickerHueBar);
            ImGui::SameLine();
            ImGui::TextUnformatted("to");
            ImGui::SameLine();
          }
          ImGui::ColorEdit3("##gto", g_grad_to, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_PickerHueBar);
          ImGui::SameLine();
          ImGui::Checkbox("Middle", &g_grad_use_mid);
          const float after_custom = ImGui::GetItemRectMax().x + 12 * S;
          pop_widget_style();
          const bool enough = g_sel.size() > 1 || (g_grad_each && !g_sel.empty());
          const char* apply = enough ? "Apply custom" : "Select 2+ rows first";
          const bool apply_below = after_custom + text_w(f_small, "Select 2+ rows first") + 22 * S > x1;
          if (apply_below) y += CHIP_H * S + 6 * S;
          if (small_button(dl, "gapply", apply, ImVec2(apply_below ? x0 : after_custom, y - 2 * S), enough)) apply_gradient(-1, v);
          files_tip(v.part_files);
          y += CHIP_H * S + 10 * S;
        }
    }
    void regions_select_row() {
        {  // select all (a tick box), and how many are selected
          const float bs = 16 * S;
          int listed = 0, picked = 0;  // Every region but the small ones off the model, and how many of those are selected
          for (const auto& r : v.regions) listed += r.listed;
          for (int i : g_sel) picked += i >= 0 && i < R && v.regions[static_cast<size_t>(i)].listed;
          const bool all = R > 0 && picked == listed;
          const char* al = "Select all";
          const ImVec2 ba(x0, y), bb(x0 + bs, y + bs);
          dl->AddRectFilled(ba, bb, all ? RED : CHIP);
          dl->AddRect(ba, bb, BORDER);
          if (all) ImGui::RenderCheckMark(dl, ImVec2(ba.x + 3 * S, ba.y + 3 * S), ON_ACCENT, bs - 6 * S);
          text(dl, f_small, ImVec2(bb.x + 8 * S, y + (bs - f_small->FontSize) * 0.5f), R > 0 ? LABEL : DIM, al);
          if (R > 0 && clicked_rect("sel_all", ba, ImVec2(bb.x + 8 * S + text_w(f_small, al), bb.y))) {
            std::vector<int> s;
            if (!all) for (int i = 0; i < R; i++) if (v.regions[static_cast<size_t>(i)].listed) s.push_back(i);  // Only the rows, so no twins and none off the model
            set_selection(s);
            g_sel_anchor = -1;
          }
          {  // Regions in the selection's worn color, where the same paint went (Jam's stocking stripes are her skin)
            const char* sl = "+ Same color";
            const float sx0 = bb.x + 8 * S + text_w(f_small, al) + 18 * S;
            const bool can = !g_sel.empty();
            text(dl, f_small, ImVec2(sx0, y + (bs - f_small->FontSize) * 0.5f), can ? LABEL : DIM, sl);
            if (can && clicked_rect("same_col", ImVec2(sx0, y), ImVec2(sx0 + text_w(f_small, sl), y + bs))) {
              std::vector<uint32_t> cols;
              for (int r : g_sel) if (r >= 0 && r < R) cols.push_back(v.regions[static_cast<size_t>(r)].orig_lit);
              std::vector<int> s = g_sel;
              for (int i = 0; i < R; i++)
                if (std::find(cols.begin(), cols.end(), v.regions[static_cast<size_t>(i)].orig_lit) != cols.end() && std::find(s.begin(), s.end(), i) == s.end())
                  s.push_back(i);
              set_selection(s);
            }
            if (can && ImGui::IsItemHovered()) ImGui::SetTooltip("Add all regions with this color");
          }
          const char* wl = "+ Whole piece";
          {
            const float wx0 = bb.x + 8 * S + text_w(f_small, al) + 18 * S + text_w(f_small, "+ Same color") + 18 * S;
            std::vector<std::string> on;
            for (int r : g_sel)
              if (r >= 0 && r < R && !v.regions[static_cast<size_t>(r)].piece.empty() && std::find(on.begin(), on.end(), v.regions[static_cast<size_t>(r)].piece) == on.end())
                on.push_back(v.regions[static_cast<size_t>(r)].piece);
            const bool can = !on.empty();
            text(dl, f_small, ImVec2(wx0, y + (bs - f_small->FontSize) * 0.5f), can ? LABEL : DIM, wl);
            if (can && clicked_rect("whole_piece", ImVec2(wx0, y), ImVec2(wx0 + text_w(f_small, wl), y + bs))) {
              std::vector<int> s = g_sel;
              for (int i = 0; i < R; i++) {
                const auto& ri = v.regions[static_cast<size_t>(i)];
                if ((ri.listed || ri.off_model) && std::find(on.begin(), on.end(), ri.piece) != on.end() && std::find(s.begin(), s.end(), i) == s.end()) s.push_back(i);
              }
              set_selection(s);
            }
            if (can && ImGui::IsItemHovered()) {
              std::string names;
              for (const std::string& n : on) names += (names.empty() ? "" : ", ") + n;
              ImGui::SetTooltip("Add every region of this piece of the model (%s)", names.c_str());
            }
          }
          std::string n = g_sel.empty() ? std::string()
                                : g_sel.size() == 1 ? region_label(v, g_sel[0])
                                : std::to_string(g_sel.size()) + " selected";
          const float aw = 18 * S;
          {  // Shortened to fit between the buttons on the left and the arrows
            const float left = bb.x + 8 * S + text_w(f_small, al) + 18 * S + text_w(f_small, "+ Same color") + 18 * S + text_w(f_small, wl) + 12 * S;
            const float room = x1 - aw - 16 * S - aw - left;
            while (n.size() > 3 && text_w(f_small, n) > room) n = n.substr(0, n.size() - 4) + "...";
          }
          const float nw = text_w(f_small, n);
          const ImVec2 na(x1 - aw, y), nb(x1, y + bs), pa(na.x - 16 * S - nw - aw, y), pb(pa.x + aw, y + bs);
          text(dl, f_small, ImVec2(pb.x + 8 * S, y + (bs - f_small->FontSize) * 0.5f), g_sel.empty() ? DIM : TEXT, n);
          for (int d : {-1, 1}) {
            const ImVec2 a = d < 0 ? pa : na, b = d < 0 ? pb : nb;
            const bool hit = R > 0 && clicked_rect(d < 0 ? "sel_prev" : "sel_next", a, b);
            const bool hov = R > 0 && ImGui::IsItemHovered();
            arrow(dl, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f), 5 * S, d > 0, hov ? RED : R > 0 ? MUTED : DIM);
            if (hit) {
              const int from = g_sel.empty() ? (d > 0 ? -1 : R) : g_sel[0];
              int to = ((from + d) % R + R) % R;
              auto under = [&](int k) {  // A small one is listed under its region, and the arrows go by the rows
                const auto& rk = v.regions[static_cast<size_t>(k)];
                const int pr = rk.parent;
                return rk.detail && pr >= 0 && pr < R && v.regions[static_cast<size_t>(pr)].listed && !v.regions[static_cast<size_t>(pr)].detail;
              };
              for (int n = 0; n < R && (!v.regions[static_cast<size_t>(to)].listed || under(to)); n++) to = ((to + d) % R + R) % R;
              set_selection({to});
              g_sel_anchor = to;
            }
          }
          y += bs + 10 * S;
        }
    }
    void pick() {
      {  // A pick: the next click on the fighter selects what's under it. Works on any tab, so a pick under way lands
        static int pick_seen = 0;
        bool& pick_armed = g_pick_armed;
        static std::vector<int> choices;  // When several regions are there, choose from a list at the click
        static int choices_part = -1;
        if (v.pick_serial != pick_seen) {
          pick_seen = v.pick_serial;
          if (v.picked >= 0 && v.picked < R) { set_selection({v.picked}); g_sel_anchor = v.picked; }
          choices.clear();
          for (int c : v.pick_choices) if (c >= 0 && c < R) choices.push_back(c);
          if (choices.size() > 1) { ImGui::OpenPopup("pick_choices"); choices_part = v.part; }
        }
        ImGui::SetNextWindowPos(g_pick_click, ImGuiCond_Appearing);
        if (ImGui::BeginPopup("pick_choices")) {
          if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { ImGui::CloseCurrentPopup(); g_esc_used = ImGui::GetFrameCount(); }  // Esc closes the list and the selection stays
          if (v.part != choices_part || v.pick_choices.empty()) ImGui::CloseCurrentPopup();  // Another part or fighter now, or another selection
          for (int c : choices) {
            if (c >= R || v.part != choices_part) continue;
            const auto& rg = v.regions[static_cast<size_t>(c)];
            ImGui::PushID(c);
            const ImVec2 a = ImGui::GetCursorScreenPos();
            const float hh = 24 * S;
            const std::string lab = region_label(v, c) + (rg.edited ? "  (edited)" : "");
            const bool hit = ImGui::InvisibleButton("c", ImVec2(260 * S, hh));
            ImDrawList* pdl = ImGui::GetWindowDrawList();
            if (ImGui::IsItemHovered()) pdl->AddRectFilled(a, ImVec2(a.x + 260 * S, a.y + hh), CURSOR);
            auto rgb = [](uint32_t x) { return IM_COL32(x >> 16 & 0xFF, x >> 8 & 0xFF, x & 0xFF, 255); };
            pdl->AddRectFilled(ImVec2(a.x + 4 * S, a.y + 4 * S), ImVec2(a.x + 4 * S + hh - 8 * S, a.y + hh - 4 * S), rgb(rg.lit));
            text(pdl, f_body, ImVec2(a.x + hh + 6 * S, a.y + (hh - f_body->FontSize) * 0.5f), c == g_sel_anchor ? TEXT : LABEL, lab);
            if (hit) { set_selection({c}); g_sel_anchor = c; ImGui::CloseCurrentPopup(); }
            ImGui::PopID();
          }
          ImGui::EndPopup();
        }
        const char* pl = v.picking ? "Picking..." : pick_armed ? "Click the fighter" : "Pick on fighter";
        if (g_tab == 0 && small_button(dl, "pick_btn", pl, ImVec2(x0, y), R > 0 && !v.picking, pick_armed || v.picking)) pick_armed = !pick_armed;
        else if (pick_armed && ImGui::IsMouseClicked(0) && !io.WantCaptureMouse) {  // A click on the game, not on our windows
          const ImVec2 mp = ImGui::GetIO().MousePos;
          recolor_test::pickAt(mp.x / std::max(1.0f, io.DisplaySize.x), mp.y / std::max(1.0f, io.DisplaySize.y));
          g_pick_click = mp;
          pick_armed = false;
        }
        if (pick_armed && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) pick_armed = false;
        else deselect_on_escape();
        if (g_tab == 0 && small_button(dl, "texview_btn", "Texture", ImVec2(x0 + small_button_w(pl) + 6 * S, y), R > 0, g_texview)) g_texview = !g_texview;
        const float ppx = x0 + small_button_w(pl) + 6 * S + small_button_w("Texture") + 6 * S;
        const bool probe_wraps = ppx + small_button_w("What draws this") > x1;
        {
          static bool probe_armed = false;
          if (pick_armed || g_tab != 0) probe_armed = false;
          if (g_tab == 0) {
            const char* wl = probe_armed ? "Click the spot" : "What draws this";
            const float wx = probe_wraps ? x0 : ppx;
            const float wy = probe_wraps ? y + CHIP_H * S + 6 * S : y;
            if (small_button(dl, "probe_btn", wl, ImVec2(wx, wy), R > 0 && !v.picking, probe_armed)) probe_armed = !probe_armed;
            else if (probe_armed && ImGui::IsMouseClicked(0) && !io.WantCaptureMouse) {
              const ImVec2 mp = ImGui::GetIO().MousePos;
              recolor_test::probeAt(mp.x / std::max(1.0f, io.DisplaySize.x), mp.y / std::max(1.0f, io.DisplaySize.y));
              probe_armed = false;
            }
            if (probe_armed && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) probe_armed = false;
          }
        }
        const float probe_y = probe_wraps ? y + CHIP_H * S + 6 * S : y;
        float remap_x = (probe_wraps ? x0 : ppx) + small_button_w("What draws this") + 6 * S, remap_y = probe_y;
        const bool remap_wraps = remap_x + small_button_w("Remap regions") > x1;
        if (remap_wraps) { remap_x = x0; remap_y = probe_y + CHIP_H * S + 6 * S; }
        if (g_tab == 0 && small_button(dl, "remap_btn", "Remap regions", ImVec2(remap_x, remap_y), R > 0 && !v.exporting && !v.picking)) recolor_test::remap();
        if (g_tab == 0) y += CHIP_H * S + 8 * S + (probe_wraps ? CHIP_H * S + 6 * S : 0.0f) + (remap_wraps ? CHIP_H * S + 6 * S : 0.0f);
      }
    }
    void header() {
      std::string heading = v.title.empty() ? std::string("No fighter yet") : v.title;
      if (v.effect_reset_info.ready && v.effect_slot == v.effect_reset_info.slot) {
        const auto name = EffectResetDialog::target(v.effect_reset_info);
        if (x0 + text_w(f_bold,name) + (v.can_switch ? small_button_w("Switch")+10*S : 0) < x1) heading = name;
      }
      text(dl, f_bold, ImVec2(x0, y), TEXT, heading);
      {  // the other fighter, and this one's body or weapon
        float bx = x1;
        if (v.can_switch) {
          bx -= small_button_w("Switch");
          if (small_button(dl, "switch", "Switch", ImVec2(bx, y - 2 * S))) { recolor_test::nextTarget(); forget_selection(); }
          bx -= 10 * S;
        }
        float parts_h = 0;  // Height of the parts on lines of their own, when they don't fit beside the title
        if (v.parts.size() > 1) {
          const int n = static_cast<int>(v.parts.size());
          float row_w = 0;
          for (int i = 0; i < n; i++) row_w += small_button_w(part_label(v, v.parts[static_cast<size_t>(i)]).c_str()) + (i ? 4 * S : 0);
          const float title_end = x0 + text_w(f_bold, heading) + 12 * S;
          const bool beside = bx - row_w >= title_end;  // Otherwise below the title, left to right, wrapping
          float cx = beside ? bx - row_w : x0, cy = beside ? y - 2 * S : y + f_bold->FontSize + 8 * S;
          if (!beside) parts_h = CHIP_H * S + 6 * S;
          for (int i = 0; i < n; i++) {  // the body first
            const std::string name = part_label(v, v.parts[static_cast<size_t>(i)]);
            const float w = small_button_w(name.c_str());
            if (!beside && cx > x0 && cx + w > x1) { cx = x0; cy += CHIP_H * S + 4 * S; parts_h += CHIP_H * S + 4 * S; }
            ImGui::PushID(i);
            if (small_button(dl, "part", name.c_str(), ImVec2(cx, cy), true, i == v.part) && i != v.part) {
              recolor_test::showPart(v.part_ids[static_cast<size_t>(i)]);
              forget_selection();
            }
            if (ImGui::IsItemHovered()) {
              const std::string when = recolor_test::partWhen(v.title.substr(0, v.title.find(' ')), v.parts[static_cast<size_t>(i)]);
              if (!when.empty()) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(420 * S);
                ImGui::TextUnformatted(when.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
              } else if (v.part_hidden[static_cast<size_t>(i)]) ImGui::SetTooltip("Only seen during a move");
            }
            ImGui::PopID();
            cx += w + 4 * S;
          }
        }
        y += parts_h;
        if (v.powered) {
          const std::string look_chr = v.fx_slot.substr(0, v.fx_slot.find('/'));
          const std::string look2 = recolor_test::lookName(look_chr), look_when = recolor_test::lookWhen(look_chr);
          const char* looks[2] = {"Normal", look2.c_str()};
          float lx = x0;
          const float ly = y + f_bold->FontSize + 8 * S;
          for (int i = 0; i < 2; i++) {
            ImGui::PushID(i);
            if (small_button(dl, "look", looks[i], ImVec2(lx, ly), true, v.look == i) && v.look != i) {
              recolor_test::showLook(i);
              forget_selection();
            }
            if (i == 1 && ImGui::IsItemHovered()) {
              ImGui::BeginTooltip();
              ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
              ImGui::TextUnformatted("A second set of pictures the game keeps for this part. While this is selected the editor shows it on the fighter so you can edit it.");
              if (!look_when.empty()) ImGui::Text("The game itself only switches to it in: %s.", look_when.c_str());
              ImGui::PopTextWrapPos();
              ImGui::EndTooltip();
            }
            ImGui::PopID();
            lx += small_button_w(looks[i]) + 4 * S;
          }
          y += CHIP_H * S + 6 * S;
        }
      }
      y += f_bold->FontSize + 10 * S;
      if (v.mapping >= 0) {  // the parts of the model, mapped once per character
        text(dl, f_small, ImVec2(x0, y), MUTED, "Mapping regions...");
        y += f_small->FontSize + 6 * S;
        dl->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + 4 * S), CHIP);
        dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + (x1 - x0) * v.mapping, y + 4 * S), RED);
        y += 14 * S;
      }
      if (update_check::gamePatchedSince()) {  // The game was patched since this build was tested. Say so, but don't block
        text(dl, f_small, ImVec2(x0, y), RED_TEXT, "Strive was updated after this StriveLabs. Colors may not apply right: check for a StriveLabs update.");
        y += f_small->FontSize + 8 * S;
      }
      if (!v.status.empty()) {
        const float available = (std::max)(60.0f, x1 - x0);
        const float h = f_small->CalcTextSizeA(f_small->FontSize, FLT_MAX, available, v.status.c_str()).y;
        dl->AddText(f_small, f_small->FontSize, ImVec2(x0, y), MUTED, v.status.c_str(), nullptr, available);
        y += h + 8 * S;
      }
      if (!v.drawn_from.empty() && v.part >= 0 && v.part < static_cast<int>(v.parts.size())) {  // A hidden model partly colored from another part's texture
        const std::string n = part_label(v, v.parts[static_cast<size_t>(v.part)]);
        text(dl, f_small, ImVec2(x0, y), MUTED, "Some of it is colored from " + v.drawn_from + ": edit those rows there (marked \"" + n + " only\").");
        y += f_small->FontSize + 8 * S;
      }
      if (v.progress >= 0) {
        dl->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + 4 * S), CHIP);
        dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + (x1 - x0) * v.progress, y + 4 * S), RED);
        y += 14 * S;
      }
    }
    void color_links() {
      namespace fx = recolor_test::fx_search;
      static std::string current, slot;
      static char name[64] = {};
      static float color[] = {.65f,.25f,1.f};
      static bool shade = true;
      if (slot != v.effect_slot) { slot = v.effect_slot; current.clear(); name[0] = 0; }
      if (ImGui::SmallButton("Links")) ImGui::OpenPopup("color_links");
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Keep named groups of colors across effects, regions and materials.");
      if (!ImGui::BeginPopup("color_links")) return;
      if (!v.links) { ImGui::TextDisabled("Links unavailable for this slot."); ImGui::EndPopup(); return; }
      const auto& book = *v.links;
      if (!book.empty()) {
        if (ImGui::BeginCombo("##existing_link", current.empty() ? "Choose a group" : current.c_str())) {
          for (const auto& [n, members] : book)
            if (ImGui::Selectable(n.c_str(), current == n)) { current = n; name[0] = 0; }
          ImGui::EndCombo();
        }
      }
      ImGui::SetNextItemWidth(180*S);
      ImGui::InputTextWithHint("##link_name","New group name",name,sizeof(name));
      ImGui::SameLine();
      if (ImGui::SmallButton("New") && name[0] && !book.count(name)) { current = name; name[0] = 0; }
      ImGui::TextDisabled("Groups save locally for %s.", slot.c_str());
      if (!current.empty()) {
        auto it = book.find(current);
        std::vector<recolor_test::ColorMember> members = it == book.end() ? std::vector<recolor_test::ColorMember>{} : it->second;
        ImGui::Separator();
        ImGui::Text("%s  (%d)",current.c_str(),static_cast<int>(members.size()));
        auto store = [&]() {
          auto copy = book;
          if (members.empty()) copy.erase(current); else copy[current] = members;
          recolor_test::storeLinks(slot, std::move(copy));
        };
        auto level = [](const float* c) { return std::clamp((std::max)({c[0],c[1],c[2]}),0.f,1.f); };
        if (g_tab == 2) {
          if (swatches.active && !swatches.keys.empty() && !effect_filter.backTop &&
              swatches.slot == slot && swatches.generation == v.cap_gen) {
            if (ImGui::SmallButton("Add selected swatches")) {
              const auto values = fx::currentColors(swatches.keys,v);
              for (const auto& [key, rgb] : values) {
                std::string label = key.first;
                if (label.empty()) {
                  for (const auto& row : v.captured) if (row.key == key.second) { label = row.effect + " / " + row.label; break; }
                  for (const auto& row : v.captured_mats) if (row.key == key.second) { label = row.effect + " / " + row.label; break; }
                } else if (!key.second.empty()) label += " / " + key.second;
                recolor_test::addMember(members, {'E', {}, {}, label, key, -1, fx::textureKey(key) ? level(rgb.data()) : 1.f});
              }
              store();
            }
          } else ImGui::TextDisabled("Select swatches with Multi to add them.");
        } else {
          if (!g_sel.empty() && ImGui::SmallButton("Add selected regions")) {
            for (int r = 0; r < R; ++r) {
              const auto& region = v.regions[static_cast<size_t>(r)];
              const int lead = region.lead < 0 ? r : region.lead;
              if (std::find(g_sel.begin(),g_sel.end(),lead) == g_sel.end()) continue;
              const auto c = region.lit;
              const float intensity = static_cast<float>((std::max)({c >> 16 & 255u,c >> 8 & 255u,c & 255u}))/255.f;
              recolor_test::addMember(members, {'R',v.color_key,v.color_stamp,region_label(v,r),{},r,intensity});
            }
            store();
          }
          if (ImGui::BeginMenu("Add material color", !v.material_colors.empty())) {
            for (const auto& m : v.material_colors) if (!m.number && !m.picture && ImGui::MenuItem(m.label.c_str())) {
              recolor_test::addMember(members, {'M',v.color_key,{},m.label,{"",m.label},-1,level(m.rgba)});
              store();
            }
            ImGui::EndMenu();
          }
        }
        if (it != book.end()) {
          ImGui::Separator();
          ImGui::ColorEdit3("Group color", color, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_PickerHueWheel);
          ImGui::SameLine();
          ImGui::Checkbox("Keep shading", &shade);
          if (ImGui::Button("Apply to group")) { recolor_test::recolorLink(slot,current,color,shade); ImGui::CloseCurrentPopup(); }
          ImGui::SameLine();
          if (ImGui::SmallButton("Delete group")) ImGui::OpenPopup("delete_group");
          if (ImGui::BeginPopup("delete_group")) {
            if (ImGui::MenuItem("Remove links and keep colors")) { members.clear(); store(); current.clear(); ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
          }
          ImGui::BeginChild("##members", ImVec2(345*S,135*S),false);
          for (size_t i = 0; i < members.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            const bool remove = ImGui::SmallButton("x");
            ImGui::SameLine();
            const auto& m = members[i];
            const std::string part = m.part.empty() ? "FX" : m.part.substr(m.part.rfind('/') + 1);
            ImGui::TextWrapped("%s   %s",part.c_str(),m.label.c_str());
            ImGui::PopID();
            if (remove) { members.erase(members.begin()+static_cast<std::ptrdiff_t>(i)); store(); break; }
          }
          ImGui::EndChild();
        }
      }
      ImGui::EndPopup();
    }
    void compare_bar() {
      static int source = 0;
      static bool materials = false;
      bool held = false;
      const int scope = g_tab == 2 ? 3 : materials ? 2 : 1;
      if (g_tab == 0 || g_tab == 2) {
        push_widget_style();
        ImGui::SetCursorScreenPos(ImVec2(x0, y));
        color_links();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(111*S);
        ImGui::Combo("##compare_src", &source, "Original\0Last save\0Before edit\0");
        if (g_tab == 0) {
          ImGui::SameLine();
          if (ImGui::SmallButton(materials ? "Materials" : "Part")) materials = !materials;
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Switch between the current part's region colors and its material colors.");
        }
        if (ImGui::GetItemRectMax().x + 143 * S < x1) ImGui::SameLine();
        else ImGui::SetCursorScreenPos(ImVec2(x0,ImGui::GetCursorScreenPos().y));
        ImGui::Button("Hold to compare");
        held = ImGui::IsItemActive() || (!io.WantTextInput && !io.KeyCtrl && !io.KeyAlt &&
          !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
          ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyDown(ImGuiKey_Backslash));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Hold this button or the backslash key. Release to return.\nEffects may need a replay. Before edit uses the previous color step.");
        y = ImGui::GetCursorScreenPos().y + 4 * S;
        pop_widget_style();
      }
      if (held) { compare_source = source+1; compare_scope = scope; }
    }
#include "color_save.inc"
    void tab_strip() {
      {  // The tabs. The last one stays when the editor is closed and opened again
        const char* const tabs[5] = {"Regions", "Auto", "Effects", "Save & share", "Bake"};
        float tx = x0;
        for (int i = 0; i < 5; i++) {
          ImGui::PushID(i);
          if (small_button(dl, "tab", tabs[i], ImVec2(tx, y), true, g_tab == i) && g_tab != i) { g_tab = i; g_pick_armed = false; }  // An armed pick is dropped, since its button is gone
          ImGui::PopID();
          tx += small_button_w(tabs[i]) + 4 * S;
        }
        const char* info = "Files";
        const float fw = small_button_w(info);
        const bool on = ModMenu::fileTips();
        if (tx + fw > x1) y += CHIP_H * S + 4 * S;
        if (small_button(dl, "show_files", info, ImVec2(x1-fw,y), true, false)) ModMenu::setFileTips(!on);
        if (on) dl->AddRectFilled(ImVec2(x1-fw+4*S,y+CHIP_H*S-3*S),ImVec2(x1-4*S,y+CHIP_H*S-1*S),RED_TEXT);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("File details on hover are %s. Click to toggle.",on?"on":"off");
        y += CHIP_H * S + 8 * S;
        dl->AddLine(ImVec2(f.o.x + 1, y - 1), ImVec2(f.o.x + f.w - 1, y - 1), BORDER);
        y += 8 * S;
      }
    }
  };
  void draw_colors() {
    use(E_MENU);
    const auto heldView = recolor_test::viewSnapshot();
    const auto& v = *heldView;
    const int R = static_cast<int>(v.regions.size());
    g_regions_n = R;
    g_leads.resize(static_cast<size_t>(R));
    for (int i = 0; i < R; i++) g_leads[static_cast<size_t>(i)] = v.regions[static_cast<size_t>(i)].lead < 0 ? i : v.regions[static_cast<size_t>(i)].lead;
    static bool rows_were = true;
    if (v.group_same != rows_were) {  // "Same colors as one row" was toggled, so the selection moves to its rows
      rows_were = v.group_same;
      std::vector<int> rows;
      for (int r : g_sel) { const int l = lead_of(r); if (std::find(rows.begin(), rows.end(), l) == rows.end()) rows.push_back(l); }
      if (rows != g_sel) set_selection(rows);
    }
    if (R == 0) forget_selection();  // A new fighter or color is getting ready, so the old numbers mean nothing
    g_sel.erase(std::remove_if(g_sel.begin(), g_sel.end(), [&](int r) { return r >= R; }), g_sel.end());
    if (g_pick_region >= R) g_pick_region = -1;
    ImGuiIO& io = ImGui::GetIO();
    const float pad = PAD * S, row = 32 * S, sw = 22 * S;
    const ImVec2 size((412 + PAD * 2) * S, 680 * S);
    Frame f = begin_window("Colors##sl_colors", "Colors", ImVec2(io.DisplaySize.x - size.x - 24 * S, io.DisplaySize.y * 0.08f),
                           size, ImVec2(360 * S, 300 * S), true);
    if (f.closed) recolor_test::toggle();
    colors_selection_tag(v, R, io);
    if (!f.collapsed) {
      ImDrawList* dl = f.dl;
      const float x0 = f.o.x + pad, x1 = f.o.x + f.w - pad;
      float y = f.o.y + f.head + 10 * S;
      ColorsFrame c{v, R, io, pad, row, sw, f, dl, x0, x1, y};
      c.header();
      c.save_bar();
      c.tab_strip();
      if(mod_projects::current.load()) {const auto p=mod_projects::view(); text(dl,f_small,ImVec2(x0,y),LABEL,"Project   "+p.active.meta.name); y+=f_small->FontSize+6*S;}
      c.compare_bar();
      // Drags and the wheel outside our windows turn and zoom the camera (any tab).
      if (g_tab != 2 || f.closed) swatches = {};
      if (g_tab != 2 && v.spot_busy) recolor_test::endEffectScan();
      const bool block_camera = v.spot_busy;
      if (g_tab == 2) c.effect_tools();
      if (v.free_cam && !io.WantCaptureMouse && !block_camera) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && !g_pick_armed && !v.picking) recolor_test::cameraInput(io.MouseDelta.x, io.MouseDelta.y, 0.0f);
        if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) recolor_test::cameraPan(io.MouseDelta.x, io.MouseDelta.y);
        if (io.MouseWheel != 0.0f) recolor_test::cameraInput(0.0f, 0.0f, io.MouseWheel);
      }
      if (g_tab == 0) {  // Regions: the view, the selection's tools, gradients
        c.regions_toggles();
        c.regions_tools();
        c.regions_gradient();
      }
      c.pick();
      if (g_tab == 0) {
        c.regions_select_row();
        dl->AddLine(ImVec2(f.o.x + 1, y - 1), ImVec2(f.o.x + f.w - 1, y - 1), BORDER);
      }
      // The tab's scrolling page: the regions (biggest first), Auto, the effects, or saving and sharing.
      const float list_h = (std::max)(f.o.y + f.h - pad - y, 40 * S);
      ImGui::SetCursorScreenPos(ImVec2(f.o.x + 1, y));
      ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
      ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0));
      const char* const pages[5] = {"##sl_color_rows", "##sl_color_auto", "##sl_color_effects", "##sl_color_share", "##sl_color_bake"};  // Each has its own scroll
      ImGui::BeginChild(pages[(std::min)((std::max)(g_tab, 0), 4)], ImVec2(f.w - 2, list_h), false);
      ImDrawList* cl = ImGui::GetWindowDrawList();
      const float cw = ImGui::GetContentRegionAvail().x;
      if (g_tab == 0) {
        c.regions_rows(cl, cw);
        c.material_colors(cl, cw);
      } else if (g_tab == 1) {
        c.tab_auto(cl, cw);
      } else if (g_tab == 2) {
        c.captured_effects(cl, cw);
        c.effect_colors(cl, cw);
      } else if (g_tab == 4) {  // Bake: saved recolors written into paks, and the list of baked slots
        c.tab_bake(cl, cw);
      } else {
        c.share_recolor(cl, cw);
        c.share_textures(cl, cw);
      }
      ImGui::EndChild();
      ImGui::PopStyleColor(2);
      recolor_test::compareColors(c.compare_source, c.compare_scope, v.color_key, c.hover_color);
      recolor_test::previewEmitter(c.preview_row, v.cap_gen);
    } else {
      if (v.spot_busy) recolor_test::endEffectScan();
      recolor_test::compareColors(0,0,{});
      recolor_test::previewEmitter(-1, v.cap_gen);
    }
    effect_reset_dialog.draw(v);
    color_review.draw(v);
    const auto recolor_file=file_ui::draw_color(v);
    if (!recolor_file.empty()) color_review.review(v,ReplaceColorDialog::Import,recolor_file);
    colors_bake_result();
    colors_questions(v);
    end_window();
  }
