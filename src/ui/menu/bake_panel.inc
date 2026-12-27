    void tab_bake(ImDrawList* cl, const float cw) {
      using recolor_test::slotLabel;
      using recolor_test::BakedSlot;
      const auto at = ImGui::GetCursorScreenPos();
      const float l = at.x + pad, r = at.x + cw - pad, gap = 6*S;
      const auto amber = RGBA(255,207,98);
      const float h = CHIP_H * S;
      float top = at.y + 6*S;
      const std::string chr = v.effect_slot.substr(0, v.effect_slot.find('/'));
      const std::string code = chr.substr(0, 3);
      const std::string who = v.effect_reset_info.fighter.empty() ? code : v.effect_reset_info.fighter;
      const auto slot = slotLabel(v.slot);
      const int left = recolor_test::bakeQueueLeft();
      const bool ready = !v.effect_slot.empty() && !v.slot.empty() && !v.exporting && !v.unsaved && !v.spike_active && left == 0;
      auto baked = recolor_test::bakedSlots();
      auto rank = [&](const BakedSlot& b) {
        if (b.chr == chr && b.color == v.slot) return 0;
        if (b.chr == code && b.color == "ColorAll") return 1;
        if (b.chr.substr(0,3) == code) return 2;
        return b.chr == "Shared" ? 3 : 4;
      };
      std::stable_sort(baked.begin(), baked.end(), [&](const auto& a, const auto& b) { return rank(a) < rank(b); });
      auto line = [&](const std::string& s, ImU32 col, ImFont* font = nullptr) {
        if (!font) font = f_small;
        cl->AddText(font, font->FontSize, ImVec2(l, top), col, s.c_str(), nullptr, r-l);
        top += font->CalcTextSizeA(font->FontSize, FLT_MAX, r-l, s.c_str()).y + 4*S;
      };
      auto divider = [&]() {
        top += 4*S;
        cl->AddLine(ImVec2(l,top), ImVec2(r,top), BORDER);
        top += 8*S;
      };
      const bool own = std::any_of(baked.begin(), baked.end(), [&](const auto& b) { return !rank(b) && !b.unbaked && !b.stale; });
      const bool pending = std::any_of(baked.begin(), baked.end(), [&](const auto& b) { return !rank(b) && b.unbaked; });
      const bool shared = std::any_of(baked.begin(), baked.end(), [&](const auto& b) {
        return (rank(b)==1 || rank(b)==3) && !b.unbaked && !b.stale;
      });
      line("Use saved edits outside Training", TEXT, f_bold);
      line("A color bake skips shared effects and shared weapon skins. Your saved edits stay in Training.", LABEL);
      if (shared) line("An existing shared bake can still affect this color.", amber);
      if (v.project_id) line("Bakes stay active across projects.", amber);
      if (v.spike_active) line("Stop the Dead Spike preview before baking. Only saved edits can be baked.",amber);
      else if (left > 0) line("Baking. " + std::to_string(left) + " remaining.", LABEL);
      else if (pending) line("Undo unbake or restart before baking this color again.", amber);
      else if (v.unsaved) line("Save your edits first.", amber);
      top += 4*S;
      const std::string label = (own ? "Rebake " : "Bake ") + slot + " only";
      if (small_button(cl, "bake_local", label.c_str(), {l,top}, ready && !pending, ready && !pending))
        recolor_test::bakeRecolor(v);
      files_tip("Writes this color's own files to StriveLabs_colors/baked. Existing shared bakes stay as they are.");
      float x = l + small_button_w(label.c_str()) + gap;
      if (x + small_button_w("More colors...") > r) { top += h+gap; x=l; }
      static std::vector<recolor_test::BakeCandidate> choices;
      static std::vector<char> ticked;
      static std::string reviewed;
      static int project = -1;
      auto review = [&](const char* popup) {
        reviewed = v.effect_slot;
        project = v.project_id;
        ImGui::OpenPopup(popup);
      };
      if (small_button(cl, "bake_more", "More colors...", {x,top}, ready)) {
        choices = recolor_test::bakeCandidates();
        ticked.assign(choices.size(), 0);
        for (size_t i=0; i<choices.size(); ++i)
          ticked[i] = (choices[i].chr + "/" + choices[i].color == v.effect_slot);
        review("bake_pick");
      }
      top += h + gap;
      if (small_button(cl, "bake_shared", "Include shared files...", {l,top}, ready && !pending)) review("bake_shared_check");
      files_tip("Review this color and all shared effects and weapon skins before baking.");
      top += h + gap;
      push_widget_style();
      const bool current = ready && project == v.project_id && reviewed == v.effect_slot;
      if (ImGui::BeginPopup("bake_shared_check")) {
        if (!current) ImGui::CloseCurrentPopup();
        const float wrap = (std::min)(325*S, ImGui::GetIO().DisplaySize.x-55*S);
        ImGui::PushTextWrapPos(wrap);
        ImGui::TextColored(editorInk({1,0.82f,0.37f,1}), "Bake across colors?");
        ImGui::TextUnformatted((who + "   " + slot).c_str());
        ImGui::Separator();
        ImGui::TextUnformatted("This also updates shared effects and weapon skins. Every color that uses those files can change. Some effects are shared by multiple fighters.");
        if (v.spike_edits)
          ImGui::TextColored(editorInk({1,0.82f,0.37f,1}), "Dead Spike will also affect other colors. To keep it on %s in Training, cancel and export a Dead Spike profile.",slot.c_str());
        ImGui::Spacing();
        ImGui::TextUnformatted("This can replace an earlier shared edit or remove a previous contribution from this color. Other colors' Training saves stay intact.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        ImGui::BeginDisabled(!current);
        if (ImGui::Button("Bake across colors")) { recolor_test::bakeRecolor(v, true); ImGui::CloseCurrentPopup(); }
        ImGui::EndDisabled();
        ImGui::EndPopup();
      }
      if (ImGui::BeginPopup("bake_pick")) {
        if (!current) ImGui::CloseCurrentPopup();
        const float wrap = (std::min)(400*S, ImGui::GetIO().DisplaySize.x-55*S);
        ImGui::PushTextWrapPos(wrap);
        ImGui::TextUnformatted("Bake saved colors");
        ImGui::TextDisabled("Shared files stay unchanged.");
        if (choices.empty()) ImGui::TextUnformatted("No saved colors found.");
        ImGui::PopTextWrapPos();
        const float listH = (std::min)(ImGui::GetIO().DisplaySize.y*0.52f, (std::min)(8.0f, static_cast<float>(choices.size())+0.6f)*ImGui::GetFrameHeightWithSpacing()*2.2f);
        if (ImGui::BeginChild("bake_pick_list", ImVec2(wrap, listH), true)) {
          for (size_t i=0; i<choices.size(); ++i) {
            const auto& c = choices[i];
            ImGui::PushID(static_cast<int>(i));
            bool on = ticked[i] != 0;
            if (ImGui::Checkbox((c.chr + "   " + slotLabel(c.color)).c_str(), &on)) ticked[i] = on;
            const auto desc = c.parts + (c.effects ? std::string(c.parts.empty() ? "" : ", ") + "Effects" : "");
            ImGui::PushTextWrapPos(wrap-24*S);
            ImGui::TextDisabled("%s", desc.c_str());
            if (!c.missing.empty()) ImGui::TextColored(editorInk({1,0.82f,0.37f,1}), "Open %s first to include %s.", c.chr.c_str(), c.missing.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Separator();
            ImGui::PopID();
          }
        }
        ImGui::EndChild();
        std::vector<std::string> pick;
        for (size_t i=0; i<choices.size(); ++i) if (ticked[i]) pick.push_back(choices[i].chr + "/" + choices[i].color);
        ImGui::BeginDisabled(pick.empty() || !current);
        if (ImGui::Button(("Bake selected (" + std::to_string(pick.size()) + ")").c_str())) { recolor_test::bakeSlots(v, pick); ImGui::CloseCurrentPopup(); }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
      }
      pop_widget_style();
      if (chr=="KAO") {
        divider();
        line("Dead Spike   /   "+slot,TEXT,f_bold);
        if (v.spike_active) {
          line("Profile preview in Training. Stop to return to your colors.", LABEL);
          if (small_button(cl,"spike_stop","Stop preview",{l,top},true,true))
            recolor_test::deadSpike(v,recolor_test::SpikeAction::Stop);
          top+=h+gap;
        } else {
          line("Share a .slfx file for this color in StriveLabs Training. Use the same Ragna color against a different fighter. The profile leaves paks and saved colors alone.",LABEL);
          const auto exp="Export profile ("+std::to_string(v.spike_edits)+")";
          if (small_button(cl,"spike_export",exp.c_str(),{l,top},ready && v.spike_edits>0))
            recolor_test::deadSpike(v,recolor_test::SpikeAction::Export);
          files_tip("Write saved Dead Spike colors to StriveLabs_colors/export. The number counts supported settings.");
          float pos=l+small_button_w(exp.c_str())+gap;
          if (pos+small_button_w("Try profile...")>r) { pos=l; top+=h+gap; }
          if (small_button(cl,"spike_preview","Try profile...",{pos,top},ready && v.spike_unavailable.empty()))
            file_ui::open_color(v,file_ui::Kind::SlotFx);
          files_tip("Choose a matching .slfx file. Stop preview, edit a color or leave the fight to end it.");
          top+=h+gap;
          if (!v.spike_unavailable.empty()) line(v.spike_unavailable,MUTED);
          else if (!v.spike_edits) line("Save Dead Spike edits under Effects before exporting.",MUTED);
        }
        if (!v.spike_message.empty()) line(v.spike_message,LABEL);
      }
      divider();
      line("StriveLabs bakes (" + std::to_string(baked.size()) + ")", TEXT, f_bold);
      line("Unbake removes one bake on restart. Your Training saves stay intact.", MUTED);
      if (baked.empty()) line("No StriveLabs bakes yet.", LABEL);
      for (const auto& b : baked) {
        divider();
        const bool skin = b.chr.size() == 7 && b.chr.substr(3,2) == "_E";
        const bool all = b.color == "ColorAll" || skin;
        const bool global = b.chr == "Shared";
        const auto name = global ? std::string("Multiple fighters") : ((b.chr.substr(0,3) == code) ? who :
                          !b.fighter.empty() ? b.fighter : b.chr.substr(0,3));
        std::string target = name;
        if (skin) target += "  Weapon " + b.chr.substr(5);
        else if (!global && b.chr.size() > 5) target += "  Costume " + b.chr.substr(5);
        target += all ? "  /  All colors" : "  /  " + slotLabel(b.color);
        const std::string action = b.pending_removal ? "Undo unbake" : all ? "Unbake shared..." : "Unbake " + slotLabel(b.color) + "...";
        const bool button = !b.unbaked || b.pending_removal;
        const float labelW = text_w(f_body,target);
        const float actionW = small_button_w(action.c_str());
        const bool split = button && labelW + actionW + gap > r-l;
        const float y0 = top;
        if (split || labelW > r-l) line(target, all ? amber : TEXT, f_body);
        else text(cl, f_body, ImVec2(l,top+(h-f_body->FontSize)/2), all ? amber : TEXT, target);
        if (button) {
          ImGui::PushID((b.chr+"/"+b.color+"/"+std::to_string(b.revision)).c_str());
          if (small_button(cl,"unbake",(action.c_str()),{split ? l : r-actionW,top}, left==0 && !v.exporting)) {
            if (b.pending_removal) recolor_test::unbake(b,true);
            else ImGui::OpenPopup("unbake_confirm");
          }
          push_widget_style();
          if (ImGui::BeginPopup("unbake_confirm")) {
            ImGui::PushTextWrapPos((std::min)(330*S, ImGui::GetIO().DisplaySize.x-55*S));
            ImGui::TextUnformatted(("Unbake " + target + "?").c_str());
            ImGui::Separator();
            if (all) ImGui::TextColored(editorInk({1,0.82f,0.37f,1}), "%s", global ?
              "This removes the whole shared bake for multiple fighters." : "This removes the whole shared bake for every color that uses it.");
            else ImGui::TextUnformatted("This removes all baked changes for this color, including outfit colors. Shared bakes stay in place.");
            ImGui::TextUnformatted("Your saved edits stay in Training. You can undo this removal until you restart Strive.");
            ImGui::PopTextWrapPos();
            if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            ImGui::SameLine();
            ImGui::BeginDisabled(left > 0 || v.exporting);
            if (ImGui::Button(all ? "Remove shared bake" : "Remove color bake")) { recolor_test::unbake(b); ImGui::CloseCurrentPopup(); }
            ImGui::EndDisabled();
            ImGui::EndPopup();
          }
          pop_widget_style();
          ImGui::PopID();
        }
        top = (std::max)(y0+h,top+(button?h:0)) + 3*S;
        if (b.unbaked) line("Pending removal on restart", amber);
        else if (b.stale) line("Inactive after a game update. Bake again to use it.", MUTED);
        else {
          char size[28];
          snprintf(size, sizeof size, "%.1f MB", b.mb);
          line((rank(b)==0 ? "This color    " : "") + b.when + "    " + size, MUTED);
        }
        if (!b.sources.empty()) {
          std::string from;
          for (const auto& s : b.sources) from += (from.empty() ? "" : ", ") + s;
          line("Includes changes from " + from, MUTED);
        }
      }
      ImGui::SetCursorScreenPos({at.x,top+gap});
      ImGui::Dummy({cw,1});
    }
