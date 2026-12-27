// The editor saves by slot, while a shared pak can replace an effect for a
// whole fighter. The two actions are deliberately separate and reversible.
struct EffectResetDialog {
  using Editor = recolor_test::effect_reset::Editor;
  Editor shown;
  bool has_backup = false;
  recolor_test::effect_reset::Matches subset;
  recolor_test::effect_reset::GroupFolds folds;
  int chosen = -1;
  bool requested = false;
  static ImVec4 muted() { return editorInk({0.65f, 0.69f, 0.76f, 1}); }
  static ImVec4 amber() { return editorInk({1, 0.82f, 0.37f, 1}); }
  static ImVec4 green() { return editorInk({0.40f, 0.84f, 0.67f, 1}); }

  void open(const Editor& e) {
    if (!e.ready) return;
    shown = e;
    chosen = -1;
    requested = true;
  }

  void button(const recolor_test::View& v) {
    const auto& e = v.effect_reset_info;
    ImGui::BeginDisabled(!e.ready || v.spot_busy || v.exporting);
    if (ImGui::SmallButton("Reset all effects...")) open(e);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Reset or restore the effect edits for this color. Keeps outfit colors and paint.");
  }

  void toolbar(const recolor_test::View& v, float right) {
    button(v);
    const auto& e = v.effect_reset_info;
    if (!e.ready) return;
    const bool busy = recolor_test::bakeQueueLeft() > 0;
    const auto& filter = effect_filter;
    folds.select(e.slot, e.project, filter.limited(v.fx_follow));
    auto nextTo = [&](const char* text) {
      if (ImGui::GetItemRectMax().x + ImGui::CalcTextSize(text).x + 24 * S < right) ImGui::SameLine();
    };
    if (filter.searching() || !filter.pinned.empty() || (v.fx_follow && !v.on_screen.empty())) {
      nextTo("Reset matches...");
      ImGui::BeginDisabled(v.spot_busy || v.exporting || busy || !e.changes());
      if (ImGui::SmallButton("Reset matches...")) {
        subset = recolor_test::effect_reset::matchingRows(v, filter);
        open(e);
        chosen = -3;
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Review edited effects in the current results, including collapsed groups.");
    }
    const char* toggle = folds.expanded() ? "Collapse all" : "Expand all";
    nextTo(toggle);
    if (ImGui::SmallButton(toggle)) folds.setAll(!folds.expanded());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Open or close every effect group in this list. Colors stay unchanged.");
    const auto count = e.changes();
    const auto info = busy ? std::string("Baking saved colors...") :
                      count ? std::to_string(count) + (count == 1 ? " effect edit" : " effect edits") :
                              std::string("No editor changes");
    if (ImGui::GetItemRectMax().x + ImGui::CalcTextSize(info.c_str()).x + 14 * S < right) {
      ImGui::SameLine();
      ImGui::TextColored(count ? amber() : muted(), "%s", info.c_str());
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("All effect edits for this color, including moves outside the current list.");
    }
  }

  static std::string slotLabelOf(const Editor& e) {
    const auto cut = e.slot.find('/');
    return cut == std::string::npos ? e.slot : recolor_test::slotLabel(e.slot.substr(cut + 1));
  }
  static std::string fighterName(const Editor& e) {
    return e.fighter.empty() ? e.slot.substr(0,3) : e.fighter;
  }
  static std::string target(const Editor& e) {
    const auto cut = e.slot.find('/');
    const auto suffix = cut == 7 && e.slot.substr(3, 2) == "_C" ? "    Costume " + e.slot.substr(5,2) : std::string();
    return fighterName(e) + suffix + "    /    " + slotLabelOf(e);
  }
  static void wrap(const std::string& text) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
  }

  // Draw on the parent so the same dialog opens from Save & share and
  // the fixed toolbar, regardless of the child scroll position.
  void draw(const recolor_test::View& v) {
    const auto popup = chosen == -3 ? "Reset matches###sl_effect_reset" : "Reset effects###sl_effect_reset";
    if (requested) {
      requested = false;
      has_backup = chosen != -3 && recolor_test::hasEffectBackup(shown);
      ImGui::OpenPopup(popup);
    }
    if (!ImGui::IsPopupOpen(popup)) return;
    const auto& e = v.effect_reset_info;
    auto* vp = ImGui::GetMainViewport();
    const float width = (std::min)(474.0f * S, vp->WorkSize.x - 18 * S);
    const float height = (std::max)(120.0f * S, vp->WorkSize.y - 36 * S);
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0), ImVec2(width, height));
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    push_widget_style();
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, muted());
    bool visible = true;
    if (ImGui::BeginPopupModal(popup, &visible, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
      const bool same = e.ready && shown.slot == e.slot && shown.project == e.project;
      const bool blocked = v.exporting || v.spot_busy || recolor_test::bakeQueueLeft();
      const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
      if (!same || v.confirm_close || !v.offer_recovery.empty()) {
        ImGui::CloseCurrentPopup();
      } else if (chosen == -3) {
        ImGui::TextColored(green(), "%s", target(e).c_str());
        if (e.project) { ImGui::SameLine(); ImGui::TextDisabled("Current project"); }
        ImGui::Spacing();
        wrap(subset.title);
        ImGui::Spacing();
        auto now = recolor_test::effect_reset::matchingRows(v, effect_filter);
        now.include_shared = subset.include_shared;
        if (!(now == subset)) {
          wrap("The results changed. Reopen Reset matches to review the current list.");
        } else if (!subset.hasRows()) {
          wrap("No edited effects in these results. Play the move or clear the search to see more effects.");
        } else {
          if (ImGui::TreeNode("Matches", "%d edited %s", static_cast<int>(subset.groups.size()),
                              subset.groups.size() == 1 ? "group" : "groups")) {
            for (const auto& name : subset.groups) wrap(name);
            ImGui::TreePop();
          }
          if (!subset.shared.empty()) {
            ImGui::Spacing();
            ImGui::Checkbox("Include shared materials", &subset.include_shared);
            ImGui::TextColored(amber(), "%d %s groups outside this list.", static_cast<int>(subset.shared.size()),
                               subset.shared.size() == 1 ? "edit also affects" : "edits also affect");
          }
          ImGui::Spacing();
          wrap("Includes collapsed matches. Keeps base palettes, outfits, other colors and bakes.");
          if (subset.cap.end() != std::find_if(subset.cap.begin(), subset.cap.end(),
              [](const auto& row){ return row.first.find("\t@") != std::string::npos; }))
            wrap("A material can also appear in moves that have not loaded yet.");
          ImGui::Spacing();
          wrap("Undo restores all of these edits in one step. Save keeps the change.");
          ImGui::Separator();
          const auto count = subset.count();
          const auto label = "Reset " + std::to_string(count) + (count == 1 ? " edit" : " edits");
          ImGui::BeginDisabled(blocked || !count);
          if (ImGui::Button(label.c_str())) {
            recolor_test::resetMatchingEffects(subset);
            swatches = {};
            ImGui::CloseCurrentPopup();
          }
          ImGui::EndDisabled();
          ImGui::SameLine();
        }
        if (ImGui::Button("Cancel") || escape) ImGui::CloseCurrentPopup();
      } else if (chosen == -2) {
        ImGui::TextColored(green(), "%s", target(e).c_str());
        wrap("Restore this color's effects from before the last reset? Your outfit and all other colors stay as they are.");
        if (e.changes()) wrap("This replaces your current effect edits. Undo brings them back.");
        ImGui::Spacing();
        ImGui::BeginDisabled(blocked);
        if (ImGui::Button("Restore effects")) {
          recolor_test::resetEffects(e, true);
          swatches = {};
          ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Back") || escape) chosen = -1;
      } else {
        ImGui::TextColored(green(), "%s", target(e).c_str());
        if (e.project) { ImGui::SameLine(); ImGui::TextDisabled("Current project"); }
        ImGui::Spacing();
        if (e.changes()) {
          wrap("Reset every effect on this color, including hidden and unloaded moves. Other colors, outfit edits and paint stay as they are.");
          ImGui::Spacing();
          ImGui::TextDisabled("Palette  %d     Emitters  %d     Materials  %d", e.palette, e.emitters, e.materials);
          ImGui::Spacing();
          ImGui::BeginDisabled(blocked);
          if (ImGui::Button(("Reset " + slotLabelOf(e) + " effects").c_str())) {
            recolor_test::resetEffects(e);
            swatches = {};
            ImGui::CloseCurrentPopup();
          }
          ImGui::EndDisabled();
          if (ImGui::GetItemRectMax().x + ImGui::CalcTextSize("Save to keep. Undo to restore.").x + 22*S < ImGui::GetWindowPos().x + width) ImGui::SameLine();
          ImGui::TextDisabled("Save to keep. Undo to restore.");
          wrap("A backup lets you restore this color's effects after restarting.");
        } else {
          wrap(e.pending ? "No effect edits left. Save to keep the reset or Undo to bring them back." :
                           "There are no effect edits for this color in the editor.");
        }
        if (has_backup) {
          ImGui::Spacing();
          if (ImGui::SmallButton("Restore previous effects...")) chosen = -2;
        }
        if (!v.hidden_effects.empty()) {
          ImGui::Spacing();
          if (ImGui::SmallButton("Show hidden effects"))
            for (const auto& h : v.hidden_effects) recolor_test::hideEffect(h, false);
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Restore visibility without changing any colors.");
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        const auto code=e.slot.substr(0,3);
        bool local=false, shared=false, global=false, pending=false;
        for (const auto& b : recolor_test::bakedSlots()) {
          if (b.stale) continue;
          const bool own=b.chr+"/"+b.color==e.slot;
          const bool all=b.chr==code && b.color=="ColorAll";
          const bool common=b.chr=="Shared" && b.color=="ColorAll";
          if (!own && !all && !common) continue;
          if (b.unbaked) { pending=true; continue; }
          local|=own; shared|=all; global|=common;
        }
        wrap("Reset changes Training edits only.");
        if (local || shared || global) {
          std::string list;
          auto add=[&](const std::string& name){ list+=(list.empty()?"":", ")+name; };
          if (local) add(slotLabelOf(e));
          if (shared) add(fighterName(e)+" / All colors");
          if (global) add("Multiple fighters");
          ImGui::PushStyleColor(ImGuiCol_Text,amber());
          wrap("These bakes can still change what you see.");
          wrap(list);
          ImGui::PopStyleColor();
          wrap("Review these separately on the Bake tab.");
        }
        if (pending) wrap("A bake marked for removal can stay visible until you restart Strive.");
        if (blocked) wrap("Finish the current operation first.");
        ImGui::Spacing();
        ImGui::Separator();
        if (ImGui::Button("Close", ImVec2(84*S, 0)) || escape) ImGui::CloseCurrentPopup();
      }
      ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    pop_widget_style();
  }
};
static EffectResetDialog effect_reset_dialog;
