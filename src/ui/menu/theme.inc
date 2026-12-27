// Palette state belongs to the render thread. The game thread supplies a saved
// index and a separate accent setting through the immutable menu snapshot.
#include "theme_colors.inc"
#include "editor_ink.inc"
namespace appearance {
  constexpr int count = 1 + IM_ARRAYSIZE(themes);
  const Theme* find(int id) { return id > 0 && id < count ? &themes[id-1] : nullptr; }
  bool active = false, light = false;
  float radius = 0;
  ImU32 popup = RGBA(10,14,25), track = RGBA(59,66,84), off = RGBA(50,61,82);
  ImGuiStyle& stock() { static ImGuiStyle s; return s; }
  ImU32 alpha(ImU32 color, int a) {
    return (color & ~IM_COL32_A_MASK) | (ImU32(std::clamp(a,0,255)) << IM_COL32_A_SHIFT);
  }
  ImU32 background(float amount) { return alpha(PANEL, int(std::clamp(amount,0.f,1.f)*255.f)); }
  void reset() {
    active = light = false;
    editorInkScale = 1.f;
    radius = 0;
    BORDER = RGBA(33,39,60); HOVER = RGBA(255,255,255,12); DIVIDER = RGBA(255,255,255,16);
    CHIP = RGBA(24,29,44); TEXT = RGBA(232,234,240); LABEL = RGBA(205,208,216);
    MUTED = RGBA(140,146,160); CAUTION = RGBA(255,214,77); DIM = RGBA(92,98,112);
    popup = RGBA(10,14,25); track = RGBA(59,66,84); off = RGBA(50,61,82);
  }
  // A custom accent can be very close to the background. Preserve its hue
  // for the fill while using high contrast ink on it and on headings.
  float luminance(ImU32 color) {
    auto lin = [&](int shift) {
      const float v = float((color >> shift) & 255) / 255.f;
      return v <= .04045f ? v/12.92f : std::pow((v + .055f)/1.055f,2.4f);
    };
    return .2126f*lin(IM_COL32_R_SHIFT)+.7152f*lin(IM_COL32_G_SHIFT)+.0722f*lin(IM_COL32_B_SHIFT);
  }
  // Keep the same ink contrast through hover and press. RED_TEXT is a
  // foreground on PANEL and may have the same luminance as ON_ACCENT.
  void pushAccentButton() {
    const float edge = luminance(ON_ACCENT) < luminance(RED) ? 1.f : 0.f;
    auto shade = [edge](float amount) {
      auto color = ImGui::ColorConvertU32ToFloat4(RED);
      color.x += (edge-color.x)*amount;
      color.y += (edge-color.y)*amount;
      color.z += (edge-color.z)*amount;
      return color;
    };
    ImGui::PushStyleColor(ImGuiCol_Button,RED);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,shade(.14f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,shade(.24f));
    ImGui::PushStyleColor(ImGuiCol_Text,ON_ACCENT);
  }
  void popAccentButton() { ImGui::PopStyleColor(4); }
  void apply(const MenuView& v, bool preview) {
    const Theme* t = find(v.theme);
    ImGuiStyle& style = ImGui::GetStyle();
    if (!t) {
      if (active) { reset(); style = stock(); }
      return;
    }
    active = true;
    light = t->light;
    radius = t->radius * SE[E_MENU];
    const auto& p = t->colors;
    // Keep the player's independent window opacity controls, including Timeline.
    PANEL = alpha(p.panel_,int(std::clamp(240.f*opacity/.94f,0.f,255.f)));
    NAV_BG = alpha(p.nav_bg_,int(std::clamp(250.f*opacity/.94f,0.f,255.f)));
    SECTION = alpha(p.section_,int(std::clamp(255.f*opacity/.94f,0.f,255.f)));
    OVERLAY_BG = background(v.overlay_bg); BAR_BG = background(v.bar_bg);
    DAMAGE_BG = background(v.damage_bg); NOTE_BG = background(v.note_bg);
    CHIP = p.chip_; BORDER = p.border_; HOVER = p.hover_; DIVIDER = p.divider_;
    TEXT = p.text_; LABEL = p.label_; MUTED = p.muted_; DIM = p.dim_; CAUTION = p.caution_;
    CURSOR = p.cursor_; FOCUS = p.focus_;
    popup = p.popup_; track = p.track_; off = p.off_;
    editorInkScale = 1.f;
    if (light) {
      const float base = std::min({luminance(PANEL),luminance(CHIP),luminance(popup),
                                   luminance(SECTION),luminance(FOCUS),luminance(CURSOR)});
      // Bound the brightest possible label by a 4.5:1 contrast ratio.
      const float y = std::max(0.f,(base+.05f)/4.5f-.05f);
      editorInkScale = y<=.0031308f ? y*12.92f : 1.055f*std::pow(y,1.f/2.4f)-.055f;
    }
    if (v.theme_accent && !preview) {
      RED = p.red_; RED_TEXT = p.red_text_; RED_LINE = p.red_line_; ON_ACCENT = p.on_accent_;
    } else {
      const float a = luminance(RED), b = luminance(PANEL);
      ON_ACCENT = a > .179f ? RGBA(0,0,0) : RGBA(255,255,255);
      RED_TEXT = (std::max(a,b)+.05f)/(std::min(a,b)+.05f) >= 4.5f ? RED : TEXT;
      RED_LINE = alpha(RED_TEXT,153);
    }

    // Never import layout, font metrics or hit target sizes from a preset.
    auto col = [](ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); };
    for (int j=0; j<IM_ARRAYSIZE(theme_native_ids); ++j) style.Colors[theme_native_ids[j]]=col(t->native[j]);
    auto& c=style.Colors;
    c[ImGuiCol_Text]=col(TEXT); c[ImGuiCol_TextDisabled]=col(MUTED);
    c[ImGuiCol_PopupBg]=col(popup); c[ImGuiCol_Border]=col(BORDER);
    c[ImGuiCol_WindowBg]=c[ImGuiCol_ChildBg]={0,0,0,0};
    c[ImGuiCol_ResizeGrip]=c[ImGuiCol_ResizeGripHovered]=c[ImGuiCol_ResizeGripActive]={0,0,0,0};
    c[ImGuiCol_FrameBg]=c[ImGuiCol_Button]=col(CHIP);
    c[ImGuiCol_Header]=c[ImGuiCol_FrameBgHovered]=c[ImGuiCol_ButtonHovered]=col(CURSOR);
    c[ImGuiCol_HeaderHovered]=c[ImGuiCol_HeaderActive]=c[ImGuiCol_FrameBgActive]=c[ImGuiCol_ButtonActive]=col(FOCUS);
    c[ImGuiCol_CheckMark]=col(RED_TEXT); c[ImGuiCol_TextSelectedBg]=col(alpha(RED_TEXT,60));
    c[ImGuiCol_TableHeaderBg]=col(SECTION);
    c[ImGuiCol_TableRowBg]=col(0); c[ImGuiCol_TableRowBgAlt]=col(alpha(TEXT,10));
    c[ImGuiCol_Tab]=c[ImGuiCol_TabDimmed]=col(CHIP);
    c[ImGuiCol_TabHovered]=c[ImGuiCol_TabSelected]=c[ImGuiCol_TabDimmedSelected]=col(FOCUS);
    c[ImGuiCol_TabSelectedOverline]=c[ImGuiCol_TabDimmedSelectedOverline]=col(RED_TEXT);
    c[ImGuiCol_SliderGrab]=col(RED); c[ImGuiCol_SliderGrabActive]=col(RED_TEXT);
    style.FrameRounding=style.GrabRounding=style.ScrollbarRounding=radius;
    style.PopupRounding=std::min(6*SE[E_MENU],radius);
  }
}
