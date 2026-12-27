// Search is a view over the game thread's settings catalog. Keep uncommitted
// text local until it changes. Focus changes never apply a value.
ImGuiID settings_input_id = 0;
void settings_finder(const MenuView& v, ImDrawList* dl, ImVec2 a, float width) {
  static char query[96]{};
  static unsigned epoch = 0;
  const float h = 29 * S;
  const ImVec2 b(a.x + width, a.y + h);
  ImGui::PushID("settings_search");
  const ImGuiID field = ImGui::GetID("##query");
  settings_input_id = field;
  const bool focused = ImGui::GetActiveID() == field;
  if (v.search_epoch != epoch || v.capturing_key) {
    epoch = v.search_epoch;
    query[0] = 0;
    if (focused) ImGui::ClearActiveID();
  }
  const bool hot = !v.capturing_key && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
                   !ImGui::IsAnyItemActive() && ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt &&
                   editor_keys::localCtrl('F', ImGui::GetIO().KeyShift) && ImGui::IsKeyPressed(ImGuiKey_F, false);
  dl->AddRectFilled(a, b, CHIP, appearance::radius);
  const ImU32 tint = (focused || hot || v.searching) ? RED_TEXT : MUTED;
  dl->AddRect(a, b, (focused || hot || v.searching) ? RED_LINE : BORDER, appearance::radius);
  const ImVec2 icon(a.x + 13 * S, a.y + h * 0.46f);
  dl->AddCircle(icon, 4.5f * S, tint, 16, 1.5f * S);
  dl->AddLine(ImVec2(icon.x + 3 * S, icon.y + 3 * S), ImVec2(icon.x + 7 * S, icon.y + 7 * S), tint, 1.6f * S);
  ImGui::SetCursorScreenPos({a.x + 24 * S, a.y});
  ImGui::PushFont(f_small);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S, (h - f_small->FontSize) * 0.5f));
  ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImGui::ColorConvertU32ToFloat4(MUTED));
  ImGui::SetNextItemWidth(width - 48 * S);
  ImGui::BeginDisabled(v.capturing_key);
  if (hot) ImGui::SetKeyboardFocusHere();
  if (ImGui::InputTextWithHint("##query", "Find settings", query, sizeof(query), ImGuiInputTextFlags_AutoSelectAll)) {
    MenuClick event{MenuClick::Type::Find};
    event.query = query;
    ModMenu::instance().click(event);
  }
  const bool typing = ImGui::IsItemActive() || focused;
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Search settings and controls (Ctrl+F)");
  ImGui::EndDisabled();
  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar();
  ImGui::PopFont();
  auto clear = [&] {
    query[0] = 0;
    if (ImGui::GetActiveID() == field) ImGui::ClearActiveID();
    ModMenu::instance().click(MenuClick{MenuClick::Type::FindClear});
  };
  if (query[0] || v.searching) {
    const bool clicked = clicked_rect("clear", {b.x - 24 * S, a.y}, b);
    const float cx = b.x - 12 * S, cy = (a.y + b.y) * 0.5f, d = 4 * S;
    const ImU32 col = ImGui::IsItemHovered() ? TEXT : MUTED;
    dl->AddLine({cx - d, cy - d}, {cx + d, cy + d}, col, 1.6f * S);
    dl->AddLine({cx - d, cy + d}, {cx + d, cy - d}, col, 1.6f * S);
    if (clicked || (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && (typing || ImGui::IsWindowFocused()))) clear();
    else if (typing) {
      if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) ModMenu::instance().click(MenuClick{MenuClick::Type::FindStep, 0, -1});
      if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) ModMenu::instance().click(MenuClick{MenuClick::Type::FindStep, 0, 1});
      if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
        ModMenu::instance().click(MenuClick{MenuClick::Type::FindOpen});
    }
  }
  ImGui::PopID();
}

float draw_bar_legend(ImDrawList*, float, float, float, float, const MenuView&, bool);

#include "row_flow.inc"

void setting_reset(ImDrawList* dl, const MenuRowView& r, const RowFlow& m, int i, float lx, float rx, float top, bool sel,
                   const std::function<void(MenuClick)>& sendf) {
  const float heading = m.h - (r.confirming ? m.value_h + 5*S : 0.f);
  const float cy = top + heading * .5f, h = 11 * S;
  auto button = [&](const char* label, const char* id, int action, ImU32 ink) {
    const float w = text_w(f_small, label) + 18 * S;
    const ImVec2 a(rx - w, cy - h), b(rx, cy + h);
    if (clicked_rect(id, a, b))
      sendf(MenuClick{action < 0 ? MenuClick::Type::Row : MenuClick::Type::SetChoice, i, action < 0 ? 1 : action});
    const bool hover = ImGui::IsItemHovered();
    dl->AddRectFilled(a, b, hover ? FOCUS : CHIP, appearance::radius);
    dl->AddRect(a, b, hover ? RED : BORDER, appearance::radius);
    text(dl, f_small, {a.x + 9 * S, cy - f_small->FontSize * 0.5f}, hover ? TEXT : ink, label);
    rx = a.x - 6 * S;
  };
  if (r.confirming) {
    wrap_text(dl,f_small,{lx,top+heading},LABEL,r.value.c_str(),rx-lx);
    button("Cancel", "cancel", 0, TEXT);
    button("Reset", "confirm", 1, CAUTION);
  } else if (r.layout_reset || r.choice > 0) button("Reset...", "review", -1, sel ? TEXT : LABEL);
  wrap_text(dl,f_small,{lx,cy-m.label_h*.5f},r.confirming ? CAUTION : MUTED,reset_label(r).c_str(),m.label_w);
}
