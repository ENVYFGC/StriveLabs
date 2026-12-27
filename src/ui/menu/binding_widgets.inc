// A binding has two separate targets. Keep the device visible even when a
// controller and a keyboard key have the same name.
float binding_buttons(ImDrawList* dl, const MenuRowView& row, int index, float rx, float cy, const RowFlow& m,
                      const std::function<void(MenuClick)>& sendf) {
  using T = MenuClick::Type;
  const float half = m.control_h * 0.5f;
  auto button = [&](const char* id, float width, const std::string& label, const char* hint, bool accent, const char* device = "") {
    const ImVec2 a(rx - width, cy - half), b(rx, cy + half);
    const bool hit = clicked_rect(id, a, b);
    const bool over = ImGui::IsItemHovered();
    dl->AddRectFilled(a, b, over ? FOCUS : CHIP, appearance::radius);
    if (over || accent) dl->AddRect(a, b, over ? RED : RED_LINE, appearance::radius);
    if (over) ImGui::SetTooltip("%s", hint);
    const float prefix = *device ? text_w(f_small, device) + 7 * S : 0;
    const float left = a.x + 7 * S, y = cy - f_small->FontSize * 0.5f;
    if (*device) text(dl, f_small, {left, y}, MUTED, device);
    const float available = std::max(1.0f, width - prefix - 14 * S);
    dl->PushClipRect({left + prefix, a.y}, {left + prefix + available, b.y}, true);
    const float lines = wrap_height(f_small,label.c_str(),available);
    wrap_text(dl,f_small,{left+prefix+std::max(0.f,available-text_w(f_small,label))*.5f,cy-lines*.5f},
              label=="none" ? MUTED : accent ? CAUTION : TEXT,label.c_str(),available);
    dl->PopClipRect();
    rx = a.x - 5 * S;
    return hit;
  };
  if (row.capturing) {
    const bool pad = row.capturing_pad;
    if (button("cancel_bind", 54*S, "Cancel", "Cancel without changing either input (Esc)", false))
      sendf(MenuClick{T::BindCancel, index, pad});
    if (button("clear_bind", 49*S, "Clear", pad ? "Clear this controller binding only (Backspace)" :
                                                    "Clear this keyboard binding only (Backspace)", true))
      sendf(MenuClick{T::BindClear, index, pad});
    const char* prompt = pad ? (row.collecting_pad ? "Release" : "Press pad...") : "Press key...";
    rx -= text_w(f_small, prompt);
    text(dl, f_small, {rx, cy - f_small->FontSize * 0.5f}, RED_TEXT, prompt);
    return rx;
  }
  const std::string pad = row.choices.empty() ? "none" : row.choices.front();
  auto device = [&](bool controller, const std::string& value) {
    const char* tag = controller ? "Pad" : "Key";
    const std::string tip = std::string(controller ? "Controller" : "Keyboard") + "  " + value +
        "\nClick to replace or clear only this binding.";
    const float width = controller ? m.pad_width : m.key_width;
    if (button(controller ? "pad_bind" : "key_bind", width, value, tip.c_str(), false, tag))
      sendf(MenuClick{T::Row, index, controller ? 1 : 0});
  };
  device(true, pad);
  device(false, row.value);
  return rx + 5 * S;
}

struct PresetDialog {
  using T = MenuClick::Type;
  T action = T::PresetNew;
  bool requested = false;
  unsigned revision = 0;
  int index = 0, start = 0, device = 0;
  char name[49]{};
  void ask(const KeyPresetView& p, T type, int at) {
    action = type; requested = true; revision = p.revision; index = at;
    start = 0; device = (p.swappable & 2) ? 2 : 1;
    name[0] = 0;
    if (type == T::PresetRename) snprintf(name, sizeof(name), "%s", p.names[at].c_str());
  }
};
PresetDialog preset_dialog;
bool preset_list_open = false;
void post_preset(MenuClick::Type type, int index, unsigned revision, int option = 0, const char* name = "") {
  MenuClick event{type, index, option, -1, revision};
  event.query = name;
  ModMenu::instance().click(event);
}

struct PresetStyle {
  PresetStyle() {
    auto color = [](ImGuiCol i, ImU32 c) { ImGui::PushStyleColor(i, ImGui::ColorConvertU32ToFloat4(c)); };
    color(ImGuiCol_WindowBg, appearance::popup); color(ImGuiCol_PopupBg, appearance::popup);
    color(ImGuiCol_Border, BORDER); color(ImGuiCol_Separator, BORDER);
    color(ImGuiCol_Button, CHIP); color(ImGuiCol_ButtonHovered, FOCUS); color(ImGuiCol_ButtonActive, appearance::active ? CURSOR : RED_LINE);
    color(ImGuiCol_Header, CURSOR); color(ImGuiCol_HeaderHovered, FOCUS); color(ImGuiCol_HeaderActive, appearance::active ? CURSOR : RED_LINE);
    color(ImGuiCol_FrameBg, CHIP); color(ImGuiCol_FrameBgActive, SECTION); color(ImGuiCol_FrameBgHovered, SECTION);
    color(ImGuiCol_TextDisabled, MUTED); color(ImGuiCol_TextSelectedBg, RED_LINE);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {14*S, 14*S});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {7*S, 8*S});
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {11*S, 6*S});
    ImGui::PushFont(f_body);
  }
  ~PresetStyle(){ ImGui::PopFont(); ImGui::PopStyleVar(3); ImGui::PopStyleColor(15); }
};

float preset_selector(ImDrawList* dl, const KeyPresetView& p, float rx, float cy, const RowFlow& m) {
  using T = MenuClick::Type;
  if (p.names.empty()) return rx;
  if (p.blocked) {
    const char* msg = "Presets unavailable";
    const float left = rx - text_w(f_small, msg);
    text(dl, f_small, {left, cy - f_small->FontSize*0.5f}, CAUTION, msg);
    return left;
  }
  const float h = m.control_h*.5f;
  auto chip = [&](const char* id, float width, const std::string& label, bool list) {
    const ImVec2 a(rx-width, cy-h), b(rx, cy+h);
    bool clicked = clicked_rect(id, a, b);
    const bool over = ImGui::IsItemHovered();
    dl->AddRectFilled(a,b,over ? FOCUS : CHIP, appearance::radius);
    dl->AddRect(a,b,over || !list ? RED : BORDER, appearance::radius);
    const float end = b.x - (list ? 21 : 7) * S;
    dl->PushClipRect({a.x + 5*S, a.y}, {end,b.y}, true);
    const float wrap = list ? width-30*S : width-15*S;
    wrap_text(dl,f_small,{a.x+8*S,cy-wrap_height(f_small,label.c_str(),wrap)*.5f},TEXT,label.c_str(),wrap);
    dl->PopClipRect();
    if (list) {
      const float x = b.x-12*S;
      dl->AddTriangleFilled({x-4*S,cy-2*S},{x+4*S,cy-2*S},{x,cy+3*S},RED_TEXT);
    }
    if (over) ImGui::SetTooltip("%s", list ? (label + "\nSwitch, rename or reset a preset").c_str() : "Create a new preset from these bindings");
    rx = a.x - 6*S;
    return clicked;
  };
  if (chip("new_preset", 54*S, "New...", false)) preset_dialog.ask(p, T::PresetNew, p.active);
  const float width = m.width - 60*S;
  const float anchor = rx - width;
  if (chip("preset_list", width, p.names[p.active], true)) ImGui::OpenPopup("##bindings");
  // Keep the reset commands accessible even with a full set of presets, or
  // when the Controls window has been detached and moved to the lower right.
  const auto display = ImGui::GetIO().DisplaySize;
  const float w = std::min(255*S, display.x - 8*S);
  const float row_h = f_body->FontSize + 12*S;
  const float wrap = std::max(40*S,w-67*S);
  float total = 0;
  auto shortcutHeight=[&](size_t i){
    return i<p.jumps.size() && !p.jumps[i].empty() ? wrap_height(f_small,p.jumps[i].c_str(),wrap)+3*S : 0.f;
  };
  for (size_t i=0;i<p.names.size();++i) total += wrap_height(f_body,p.names[i].c_str(),wrap)+12*S+shortcutHeight(i);
  const float limit = std::min(6*row_h,std::max(row_h,display.y-216*S));
  const float budget = std::min(display.y - 8*S,std::min(total,limit)+208*S);
  auto fit = [&](float v,float limit) { return std::clamp(v, 4*S, std::max(4*S, limit - 4*S)); };
  ImGui::SetNextWindowPos({fit(anchor,display.x-w), fit(cy+h+3*S,display.y-budget)}, ImGuiCond_Appearing);
  ImGui::SetNextWindowSizeConstraints({w,0}, {w,display.y-8*S});
  PresetStyle style;
  if (ImGui::BeginPopup("##bindings")) {
    preset_list_open = true;
    ImGui::TextDisabled("SWITCH PRESET");
    auto option = [&](const char* title, T type, int at) {
      if (ImGui::Selectable(title)) preset_dialog.ask(p, type, at);
    };
    const bool scroll = total > limit + .1f;
    const bool entering = ImGui::IsWindowAppearing();
    if (scroll) ImGui::BeginChild("##preset_scroll",{0,limit}, ImGuiChildFlags_None);
    for (int i=0; i < static_cast<int>(p.names.size()); ++i) {
      ImGui::PushID(i);
      const float h_text = wrap_height(f_body,p.names[i].c_str(),wrap);
      if (ImGui::Selectable("##activate", p.active==i, 0, {0,h_text+4*S+shortcutHeight(i)}))
        post_preset(T::PresetUse, i, p.revision);
      if (scroll && entering && i==p.active) ImGui::SetScrollHereY(0.5f);
      const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
      auto* list = ImGui::GetWindowDrawList();
      list->PushClipRect(a,b,true);
      wrap_text(list,f_body,{a.x+13*S,a.y+5*S},i==p.active ? RED_TEXT : TEXT,p.names[i].c_str(),wrap);
      if(shortcutHeight(i)>0)wrap_text(list,f_small,{a.x+13*S,a.y+7*S+h_text},MUTED,p.jumps[i].c_str(),wrap);
      list->PopClipRect();
      ImGui::PopID();
    }
    if (scroll) ImGui::EndChild();
    ImGui::Separator();
    option("Rename active preset...", T::PresetRename, p.active);
    if (p.names.size() > 1) option("Delete a preset...", T::PresetDelete, p.active==0 ? 1 : 0);
    ImGui::Separator();
    option("Clear all bindings...", T::PresetClear, p.active);
    option("Restore default bindings...", T::PresetDefaults, p.active);
    if (p.can_undo && ImGui::Selectable("Undo last reset")) post_preset(T::PresetUndo, p.active, p.revision);
    ImGui::EndPopup();
  }
  return anchor;
}
