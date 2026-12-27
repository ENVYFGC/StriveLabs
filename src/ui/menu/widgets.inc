  // StriveLabs colors (sRGB of the HUD menu's linear colors)
  constexpr ImU32 RGBA(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }
  // Theme colors: set every frame by apply_theme() from the Appearance settings.
  ImU32 PANEL     = RGBA(4, 6, 14, 240);
  ImU32 NAV_BG    = RGBA(9, 11, 20, 250);
  ImU32 BORDER    = RGBA(33, 39, 60);
  ImU32 SECTION   = RGBA(18, 26, 44, 235);
  ImU32 RED       = RGBA(255, 0, 0);        // accent
  ImU32 RED_TEXT  = RGBA(255, 60, 60);      // accent, lighter, for titles
  ImU32 RED_LINE  = RGBA(255, 60, 60, 153);
  ImU32 CURSOR    = RGBA(255, 0, 0, 38);
  ImU32 FOCUS     = RGBA(255, 0, 0, 72);
  ImU32 ON_ACCENT = RGBA(232, 234, 240);    // text and knobs drawn on the accent color
  ImU32 OVERLAY_BG = RGBA(4, 6, 14, 215);   // meters and frame bar background
  ImU32 DAMAGE_BG  = RGBA(4, 6, 14, 215);
  ImU32 NOTE_BG    = RGBA(4, 6, 14, 215);
  ImU32 BAR_BG     = RGBA(4, 6, 14, 200);
  float opacity = 0.94f;
  ImU32 HOVER     = RGBA(255, 255, 255, 12);
  ImU32 DIVIDER   = RGBA(255, 255, 255, 16);
  ImU32 CHIP      = RGBA(24, 29, 44);
  ImU32 TEXT      = RGBA(232, 234, 240);
  ImU32 LABEL     = RGBA(205, 208, 216);
  ImU32 MUTED     = RGBA(140, 146, 160);
  ImU32 CAUTION   = RGBA(255, 214, 77);
  ImU32 DIM       = RGBA(92, 98, 112);

  ImFont* f_body = nullptr;
  ImFont* f_bold = nullptr;
  ImFont* f_title = nullptr;
  ImFont* f_small = nullptr;
  ImFont* f_framebar = nullptr;
  ImFont* f_framebar_stats = nullptr;
  ImFont* f_meters = nullptr;
  ImFont* f_meters_bold = nullptr;
  float S = 1.0f;  // UI scale, 1.0 at 1080p

  // Sizes at 1080p, multiplied by S
  // Spacing is in layout units. Type, toggle targets and title buttons use
  // their normal sizes at both densities. Only the render thread changes these.
  constexpr float HEAD = 32, CHIP_H = 22;
  bool tight = false;
  float ROW_H = 36, PAD = 14, NAV_W = 190, NAV_ROW = 34;
  void set_spacing(bool compact) {
    tight = compact;
    ROW_H = tight ? 31.f : 36.f;
    PAD = tight ? 10.f : 14.f;
    NAV_W = tight ? 160.f : 190.f;
    NAV_ROW = tight ? 30.f : 34.f;
  }

  ImTextureID logo = 0;      // StriveLabs_logo.png, set by imgui_overlay.cpp
  // Makes a texture from RGBA pixels and lets the old one go. Set by imgui_overlay.cpp.
  ImTextureID (*upload_rgba)(const uint8_t* px, int w, int h, ImTextureID old) = nullptr;
  int device_gen = 0;  // Bumped by imgui_overlay.cpp when it (re)starts. Textures made before belong to an old device
  ImDrawCallback point_sampling = nullptr;  // Set by imgui_overlay.cpp. Draws texels sharp until ImDrawCallback_ResetRenderState
  float logo_aspect = 1.0f;  // height / width

  std::string loaded_font;    // overlay font the fonts were built with ("" = Barlow)

  // Each window has its own size setting. S and the shared fonts follow the
  // window being drawn: call use() before drawing it.
  enum Elem { E_MENU, E_METERS, E_BAR, E_TIMELINE, E_DAMAGE, E_VERSION, E_COUNT };
  float SE[E_COUNT] = {1, 1, 1, 1, 1, 1};             // screen scale * that window's size
  float loaded_scales[E_COUNT] = {1, 1, 1, 1, 1, 1};  // sizes the fonts were built at
  float loaded_bar_text = 1;
  struct FontSet { ImFont *body = nullptr, *bold = nullptr, *title = nullptr, *small_ = nullptr; };
  FontSet fs_menu, fs_timeline;
  ImFont* f_bar_title = nullptr;
  ImFont* f_input = nullptr;  // input bar letters
  ImFont* f_status = nullptr; // status line, only the screen scale (it has its own size setting)
  ImFont* f_meters_title = nullptr;

  struct MeterFonts { ImFont *normal, *bold, *title; };
  MeterFonts meters_fonts[E_COUNT]{};
  void use(Elem e) {
    const auto& mf = meters_fonts[e == E_DAMAGE || e == E_VERSION ? e : E_METERS];
    f_meters = mf.normal; f_meters_bold = mf.bold; f_meters_title = mf.title;
    S = SE[e];
    const FontSet& fs = e == E_TIMELINE ? fs_timeline : fs_menu;
    f_body = fs.body; f_bold = fs.bold; f_title = fs.title; f_small = fs.small_;
  }

  float loaded_height = 0.0f;
  void load_fonts(float screen_h) {
    loaded_height = screen_h;
    const float base = screen_h > 0 ? screen_h / 1080.0f : 1.0f;
    for (int e = 0; e < E_COUNT; e++) {
      loaded_scales[e] = ModMenu::uiScale(e);
      SE[e] = base * loaded_scales[e];
    }
    ImGuiIO& io = ImGui::GetIO();
    const auto dir = ModMenu::dataDir() / "StriveLabs_fonts";
    auto add = [&](const char* file, float px, float s) -> ImFont* {
      const std::wstring wpath = (dir / file).wstring();
      if (GetFileAttributesW(wpath.c_str()) == INVALID_FILE_ATTRIBUTES) return nullptr;
      const int m = WideCharToMultiByte(CP_UTF8, 0, wpath.c_str(), -1, nullptr, 0, nullptr, nullptr);
      if (m <= 0) return nullptr;
      std::string path(static_cast<size_t>(m - 1), '\0');
      WideCharToMultiByte(CP_UTF8, 0, wpath.c_str(), -1, path.data(), m, nullptr, nullptr);
      ImFontConfig cfg; cfg.OversampleH = 2;
      return io.Fonts->AddFontFromFileTTF(path.c_str(), px * s, &cfg);
    };
    auto fallback = [&](float px, float s) -> ImFont* {  // fonts missing: ImGui's own font
      ImFontConfig cfg; cfg.SizePixels = px * s;
      return io.Fonts->AddFontDefault(&cfg);
    };
    // Meters and frame bar: the font the player picked, if it is there and looks
    // like a .ttf/.otf. Otherwise Barlow. ImGui opens UTF-8 paths.
    loaded_font = ModMenu::overlayFont();
    std::string ov_path;
    if (!loaded_font.empty()) {
      const int n = MultiByteToWideChar(CP_UTF8, 0, loaded_font.c_str(), -1, nullptr, 0);
      std::wstring wname(static_cast<size_t>(n > 0 ? n - 1 : 0), L'\0');
      if (n > 0) MultiByteToWideChar(CP_UTF8, 0, loaded_font.c_str(), -1, wname.data(), n);
      const std::wstring wpath = (dir / wname).wstring();
      char magic[4] = {};
      std::ifstream in(wpath, std::ios::binary);
      if (in.read(magic, 4) && (!memcmp(magic, "OTTO", 4) || !memcmp(magic, "\0\1\0\0", 4) || !memcmp(magic, "true", 4))) {
        const int m = WideCharToMultiByte(CP_UTF8, 0, wpath.c_str(), -1, nullptr, 0, nullptr, nullptr);
        ov_path.assign(static_cast<size_t>(m > 0 ? m - 1 : 0), '\0');
        if (m > 0) WideCharToMultiByte(CP_UTF8, 0, wpath.c_str(), -1, ov_path.data(), m, nullptr, nullptr);
      } else {
        COMBO_LOG("imgui: overlay font missing or not a .ttf/.otf, using Barlow");
      }
    }
    auto add_ov = [&](const char* file, float px, float s) -> ImFont* {
      ImFont* f = nullptr;
      if (!ov_path.empty()) {
        ImFontConfig cfg; cfg.OversampleH = 2;
        f = io.Fonts->AddFontFromFileTTF(ov_path.c_str(), px * s, &cfg);
      }
      if (!f) f = add(file, px, s);
      return f ? f : fallback(px, s);
    };
    // Japanese for the menu text (player names and comments from Combo Maker): merged
    // into the menu fonts from a Japanese font Windows ships, if there is one. Only the
    // menu's: every font would make the atlas far too big.
    std::string jp_path;
    for (const char* f : {"YuGothM.ttc", "meiryo.ttc", "msgothic.ttc"}) {
      char win[MAX_PATH] = {};
      if (!GetWindowsDirectoryA(win, MAX_PATH)) break;
      const std::string p = std::string(win) + "\\Fonts\\" + f;
      if (GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES) { jp_path = p; break; }
    }
    bool jp = true;  // off for the timeline's set, which never shows Combo Maker text
    auto merge_jp = [&](ImFont* into, float px, float s) {
      if (!jp || !into || jp_path.empty() || px * s > 48.0f) return;
      ImFontConfig cfg;
      cfg.MergeMode = true;
      cfg.OversampleH = 1;
      cfg.PixelSnapH = true;
      static ImVector<ImWchar> ranges;
      if (ranges.empty()) {
        ImFontGlyphRangesBuilder b;
        b.AddRanges(io.Fonts->GetGlyphRangesJapanese());
        b.AddChar(static_cast<ImWchar>(0x2605));
        b.AddChar(static_cast<ImWchar>(0x2606));
        b.BuildRanges(&ranges);
      }
      io.Fonts->AddFontFromFileTTF(jp_path.c_str(), px * s, &cfg, ranges.Data);
    };
    auto menu_set = [&](float s) {
      FontSet fs;
      fs.body = add("Barlow-Medium.ttf", 17.0f, s);
      merge_jp(fs.body, 17.0f, s);
      fs.bold = add("Barlow-SemiBold.ttf", 17.0f, s);
      merge_jp(fs.bold, 17.0f, s);
      fs.title = add("BarlowCondensed-Bold.ttf", 24.0f, s);
      fs.small_ = add("Barlow-Medium.ttf", 14.0f, s);
      merge_jp(fs.small_, 14.0f, s);
      if (!fs.body || !fs.bold || !fs.title || !fs.small_) {
        fs.body = fs.bold = fs.title = fs.small_ = fallback(14.0f, s);
        COMBO_LOG("imgui: StriveLabs_fonts not found, using the default font");
      }
      return fs;
    };
    fs_menu = menu_set(SE[E_MENU]);
    jp = false;
    fs_timeline = std::fabs(SE[E_TIMELINE] - SE[E_MENU]) < 0.001f ? fs_menu : menu_set(SE[E_TIMELINE]);
    loaded_bar_text = ModMenu::barTextScale();
    f_framebar = add_ov("Barlow-Medium.ttf", 20.0f * loaded_bar_text, SE[E_BAR]);
    f_framebar_stats = add_ov("Barlow-Medium.ttf", 24.0f * loaded_bar_text, SE[E_BAR]);
    f_bar_title = add_ov("Barlow-SemiBold.ttf", 20.0f, SE[E_BAR]);
    f_input = add_ov("Barlow-SemiBold.ttf", 32.0f, SE[E_BAR]);
    f_status = add_ov("Barlow-SemiBold.ttf", 48.0f, base);
    for (Elem e : {E_METERS, E_DAMAGE, E_VERSION}) {
      // Reuse the same fonts when the windows have equal sizes.
      if (e != E_METERS && std::fabs(SE[e] - SE[E_METERS]) < 0.001f) meters_fonts[e] = meters_fonts[E_METERS];
      else if (e == E_VERSION && std::fabs(SE[e] - SE[E_DAMAGE]) < 0.001f) meters_fonts[e] = meters_fonts[E_DAMAGE];
      else meters_fonts[e] = {add_ov("Barlow-Medium.ttf", 32.0f, SE[e]),
                              add_ov("Barlow-SemiBold.ttf", 32.0f, SE[e]),
                              add_ov("Barlow-SemiBold.ttf", 20.0f, SE[e])};
    }
    use(E_MENU);
  }

  #include "theme.inc"

  void style() {
    appearance::reset();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = st.ChildRounding = st.FrameRounding = st.PopupRounding = 0.0f;
    st.ScrollbarRounding = st.GrabRounding = st.TabRounding = 0.0f;
    st.WindowBorderSize = 0.0f;
    st.WindowPadding = ImVec2(0, 0);
    st.ItemSpacing = ImVec2(0, 0);
    st.WindowMinSize = ImVec2(40, 20);
    st.Colors[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
    st.Colors[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(TEXT);
    // We draw our own square grip; hide ImGui's triangle
    st.Colors[ImGuiCol_ResizeGrip] = st.Colors[ImGuiCol_ResizeGripHovered] = st.Colors[ImGuiCol_ResizeGripActive] = ImVec4(0, 0, 0, 0);
    ImGui::GetIO().ConfigWindowsResizeFromEdges = true;
    appearance::stock()=st;
  }

  // Small solid triangles stand in for arrow glyphs, so no font coverage is needed.
  void arrow(ImDrawList* dl, ImVec2 c, float r, bool right, ImU32 col) {
    if (right) dl->AddTriangleFilled(ImVec2(c.x - r * 0.6f, c.y - r), ImVec2(c.x - r * 0.6f, c.y + r), ImVec2(c.x + r * 0.7f, c.y), col);
    else       dl->AddTriangleFilled(ImVec2(c.x + r * 0.6f, c.y - r), ImVec2(c.x + r * 0.6f, c.y + r), ImVec2(c.x - r * 0.7f, c.y), col);
  }

  bool clicked_rect(const char* id, ImVec2 a, ImVec2 b) {
    ImGui::SetCursorScreenPos(a);
    return ImGui::InvisibleButton(id, ImVec2(std::max(b.x - a.x, 1.0f), std::max(b.y - a.y, 1.0f)));
  }

  bool over_window() {
    return ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_NoPopupHierarchy | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
  }

  constexpr float kSpinW = 14.0f;
  int spin_buttons(const char* id) {
    const float w = kSpinW * S, h = ImGui::GetFrameHeight(), half = std::floor(h * 0.5f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    int step = 0;
    bool hovered = false;
    static ImGuiID quiet = 0;
    static int quiet_frame = 0;
    if (quiet && ImGui::GetFrameCount() > quiet_frame + 1) quiet = 0;
    ImGui::PushID(id);
    const ImGuiID self = ImGui::GetID("spin");
    ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
    ImGui::BeginGroup();
    for (int k = 0; k < 2; k++) {
      const ImVec2 a(p.x, p.y + (k ? half : 0.0f)), b(p.x + w, k ? p.y + h : p.y + half);
      ImGui::SetCursorScreenPos(a);
      if (ImGui::InvisibleButton(k ? "down" : "up", ImVec2(w, b.y - a.y))) step = k ? -1 : 1;
      const bool hov = ImGui::IsItemHovered();
      hovered |= hov;
      dl->AddRectFilled(a, b, ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_FrameBgActive : hov ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg));
      const ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
      const float r = 3.0f * S, d = k ? r * 0.6f : -r * 0.6f;
      dl->AddTriangleFilled(ImVec2(c.x, c.y + d), ImVec2(c.x - r, c.y - d), ImVec2(c.x + r, c.y - d), ImGui::GetColorU32(ImGuiCol_Text));
    }
    ImGui::EndGroup();
    ImGui::PopItemFlag();
    ImGui::PopID();
    if (hovered && step) quiet = self;
    if (hovered && quiet == self) quiet_frame = ImGui::GetFrameCount();
    if (hovered && quiet != self) {
      ImGui::SetNextWindowPos(ImVec2(p.x + w, p.y + h + 4.0f * S), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
      ImGui::SetTooltip("Click: 1 up or down. With Ctrl: 10. Hold to repeat.");
    }
    return step * (ImGui::GetIO().KeyCtrl ? 10 : 1);
  }

  // size 0 = the font's own size
  void text(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 col, const std::string& s, float size = 0.0f) {
    dl->AddText(f, size > 0.0f ? size : f->FontSize, p, col, s.c_str());
  }
  void text_outlined(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 col, const std::string& s, float size = 0.0f) {
    const float width = std::max(S, 1.0f);
    const ImU32 halo = appearance::light && appearance::luminance(col) < .179f
                        ? RGBA(255, 255, 255) : RGBA(0, 0, 0);
    for (int dy = -1; dy <= 1; dy++)
      for (int dx = -1; dx <= 1; dx++)
        if (dx || dy) {
          // Equal radius on axes and diagonals, rather than a square stencil.
          const float step = (dx && dy) ? width * 0.70710678f : width;
          const int first_vertex = dl->VtxBuffer.Size;
          text(dl, f, p, halo, s, size);
          // AddText snaps positions to pixels. Offset the emitted vertices so
          // fractional shifts stay symmetric and are filtered by the renderer.
          for (int i = first_vertex; i < dl->VtxBuffer.Size; i++) {
            dl->VtxBuffer[i].pos.x += dx * step;
            dl->VtxBuffer[i].pos.y += dy * step;
          }
        }
    text(dl, f, p, col, s, size);
  }
  float text_w(ImFont* f, const std::string& s) { return f->CalcTextSizeA(f->FontSize, FLT_MAX, 0.0f, s.c_str()).x; }
  std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    return s;
  }

  bool is_toggle(const MenuRowView& r) {
    if (r.choices.size() != 2) return false;
    const auto& a = r.choices[0]; const auto& b = r.choices[1];
    return (a == "Disabled" && b == "Enabled") || (a == "Off" && b == "On");
  }

  // Click helper: the menu's row 0 is Back, which the ImGui menu does not show,
  // so shift by one. On the root page, open the previewed page first.
  void send(const MenuView& v, MenuClick c) {
    if (v.nav_focus) ModMenu::instance().click(MenuClick{MenuClick::Type::OpenNav, v.nav, 0});
    c.a += 1;
    ModMenu::instance().click(c);
  }

  struct ScrollState {
    float scroll = 0;
    int last_cursor = -1;
    std::string key;
    unsigned reveal = 0, last_id = 0;
    bool open = false;
    float view_h = 0, room = 0, previous_rows_h = 0;
  };

  void draw_scrollbar(ImDrawList* dl, float x1, float top, float bottom, float content_h, float scroll) {
    const float view_h = std::max(bottom - top, 0.0f);
    const float max_scroll = content_h - view_h;
    if (max_scroll <= 0 || view_h <= 0) return;
    const float tx = x1 - 5 * S;
    const float thumb_h = std::min(view_h, std::max(view_h * view_h / content_h, 20 * S));
    const float thumb_y = top + (view_h - thumb_h) * (scroll / max_scroll);
    dl->AddRectFilled(ImVec2(tx, top), ImVec2(tx + 3 * S, bottom), CHIP);
    dl->AddRectFilled(ImVec2(tx, thumb_y), ImVec2(tx + 3 * S, thumb_y + thumb_h), RED);
  }

  #include "settings_widgets.inc"
  #include "binding_widgets.inc"
  #include "preset_dialog.inc"
  #include "theme_picker.inc"

  // Rows of one page between top and bottom, scrolled with the wheel and kept on
  // the selected row. cursor = -1 when nothing is selected.
  // Returns where the rows end on screen.
  float draw_rows(ImDrawList* dl, const std::vector<MenuRowView>& rows, int cursor, const std::string& key,
                 float px, float x1, float top, float bottom, ScrollState& st,
                 const std::function<void(MenuClick)>& dispatch, const char** tip_out = nullptr, const MenuView* view = nullptr) {
    ImGuiIO& io = ImGui::GetIO();
    const float row_h = ROW_H * S, pad = PAD * S, ch = CHIP_H * S * 0.5f;
    const float caution_w = std::max(x1 - px - pad * 2 - 6 * S, 60 * S);
    float pick_w = 96 * S;
    for (const auto& r : rows) {
      const bool picker = r.kind == MenuRowView::Kind::Number ? !(r.ranged && r.hi > r.lo && r.step > 0)
                          : r.kind == MenuRowView::Kind::Choice && !is_toggle(r) && (r.arrows || r.choices.size() > 6 || r.choices.empty());
      if (!picker) continue;
      if (r.kind == MenuRowView::Kind::Number || r.choices.empty()) pick_w = std::max(pick_w, text_w(f_small, r.value));
      for (const auto& c : r.choices) pick_w = std::max(pick_w, text_w(f_small, c));
    }
    const float room = std::max(60.0f * S, x1 - px - 2 * pad - 6 * S);
    pick_w = std::min(pick_w, std::max(62.0f * S, room * 0.58f - 2 * CHIP_H * S));
    std::vector<float> offsets;
    std::vector<RowFlow> flow;
    flow.reserve(rows.size());
    offsets.reserve(rows.size());
    float rows_h = 0;
    for (const auto& r : rows) {
      offsets.push_back(rows_h);
      flow.push_back(measure_row(r,room,view,pick_w));
      rows_h += flow.back().h + flow.back().section;
    }
    const float view_h = std::max(bottom - top, 0.0f);
    if (key != st.key) { st = {}; st.key = key; }
    float& scroll = st.scroll;
    if (ImGui::IsMouseHoveringRect(ImVec2(px, top), ImVec2(x1, bottom), false) && over_window()) scroll -= io.MouseWheel * row_h;
    int focus = cursor;
    if (st.reveal) {
      for (int i = 0; i < static_cast<int>(rows.size()); ++i)
        if (rows[i].id == st.reveal) { focus = i; break; }
    }
    if (focus >= 0 && focus < static_cast<int>(rows.size())) {
      const auto& row = rows[focus];
      const bool open = (row.kind == MenuRowView::Kind::Fold && row.id && row.choice == 1) || row.confirming;
      if (focus != st.last_cursor || row.id != st.last_id || st.open != open || st.reveal || st.view_h != view_h ||
          st.room != room || st.previous_rows_h != rows_h) {
        // Show the content below a newly opened heading, including a legend or
        // reset preview. Keep its heading reachable even in a small pop-out.
        const float rt = offsets[focus];
        float rb = rt + flow[focus].h + flow[focus].section;
        if (open && row.kind == MenuRowView::Kind::Fold) {
          size_t stop = focus + 1;
          while (stop < rows.size() && rows[stop].kind != MenuRowView::Kind::Fold) ++stop;
          rb = stop < rows.size() ? offsets[stop] : rows_h;
        }
        scroll = std::min(rt, std::max(scroll, rb - view_h));
      }
      st.last_id = row.id;
      st.open = open;
      if (st.reveal && row.id == st.reveal) st.reveal = 0;
    } else st.reveal = 0;
    st.last_cursor = cursor;
    st.view_h = view_h;
    st.room = room;
    st.previous_rows_h = rows_h;
    const float max_scroll = std::max(0.0f, rows_h - view_h);
    scroll = std::clamp(scroll, 0.0f, max_scroll);
    ImGui::PushClipRect(ImVec2(px, top), ImVec2(x1, bottom), true);

    float y = top - scroll;
    const float lx = px + pad, rx = x1 - pad - (max_scroll > 0 ? 6 * S : 0);
    for (int i = 0; i < static_cast<int>(rows.size()); i++) {
      const MenuRowView& r = rows[i];
      const RowFlow& m = flow[i];
      const float section_h = m.section;
      if (!r.section.empty()) {
        dl->AddRectFilled(ImVec2(px, y), ImVec2(x1, y + section_h), SECTION);
        dl->AddRectFilled(ImVec2(px, y), ImVec2(px + 3 * S, y + section_h), RED_LINE);
        dl->PushClipRect(ImVec2(lx, y), ImVec2(std::max(lx, rx), y + section_h), true);
        const auto section = upper(r.section);
        const float needed = wrap_height(f_small,section.c_str(),room);
        wrap_text(dl,f_small,{lx,y+(section_h-needed)*.5f},MUTED,section.c_str(),room);
        dl->PopClipRect();
        y += section_h;
      }
      const float this_h = m.h;
      const ImVec2 a(px, y), b(x1, y + this_h);
      if (b.y <= top || a.y >= bottom) { y += this_h; continue; }  // off screen: no drawing, no clicks
      const bool sel = i == cursor;
      const float cy = m.below ? b.y - 6*S - m.control_h*.5f : y + this_h * 0.5f;
      ImGui::PushID(r.id ? static_cast<int>(r.id) : i);
      auto sendf = [&](MenuClick c) {
        if (r.id && (r.kind == MenuRowView::Kind::Fold || r.kind == MenuRowView::Kind::Reset)) st.reveal = r.id;
        c.id = r.id;
        dispatch(c);
      };
      if (r.kind == MenuRowView::Kind::Result) {
        const bool click = clicked_rect("jump", a, b);
        const bool hover = ImGui::IsItemHovered();
        if (sel || hover) dl->AddRectFilled(a, b, hover ? HOVER : CURSOR);
        if (sel) dl->AddRectFilled(a, {a.x + 3 * S, b.y}, RED);
        dl->AddLine({lx, b.y - S}, {rx, b.y - S}, DIVIDER);
        dl->PushClipRect({lx, a.y}, {std::max(lx, rx - 16 * S), b.y}, true);
        wrap_text(dl,f_bold,{lx,a.y+5*S},TEXT,r.label.c_str(),m.label_w);
        wrap_text(dl,f_small,{lx,a.y+7*S+m.label_h},MUTED,r.value.c_str(),m.label_w);
        dl->PopClipRect();
        arrow(dl, {rx - 5 * S, cy}, 4 * S, true, sel || hover ? RED_TEXT : MUTED);
        if (click) sendf(MenuClick{MenuClick::Type::FindOpen, i, 0});
        ImGui::PopID();
        y += this_h;
        continue;
      }
      if (r.kind == MenuRowView::Kind::Fold) {
        const bool click = clicked_rect("fold", a, b);
        const bool hov = ImGui::IsItemHovered();
        dl->AddRectFilled(a, b, sel ? FOCUS : hov ? (appearance::active ? CURSOR : RGBA(33, 43, 65)) : SECTION);
        dl->AddLine({a.x, b.y - S}, {b.x, b.y - S}, PANEL);
        dl->AddRectFilled(a, ImVec2(a.x + 3 * S, b.y), sel ? RED : RED_LINE);
        const float tx = lx + 3 * S, tr = 4 * S;
        if (r.choice == 1) dl->AddTriangleFilled(ImVec2(tx - tr, cy - tr * 0.6f), ImVec2(tx + tr, cy - tr * 0.6f), ImVec2(tx, cy + tr * 0.7f), RED_TEXT);
        else dl->AddTriangleFilled(ImVec2(tx - tr * 0.6f, cy - tr), ImVec2(tx - tr * 0.6f, cy + tr), ImVec2(tx + tr * 0.7f, cy), RED_TEXT);
        const float cw = text_w(f_small, r.value);
        dl->PushClipRect(ImVec2(lx, a.y), ImVec2(std::max(lx, rx - cw - 8 * S), b.y), true);
        ImFont* label_font = r.id ? f_bold : f_small;
        wrap_text(dl,label_font,{lx+14*S,cy-m.label_h*.5f},hov || sel ? TEXT : LABEL,
                  r.id ? r.label.c_str() : upper(r.label).c_str(),m.label_w);
        dl->PopClipRect();
        text(dl, f_small, ImVec2(rx - cw, cy - f_small->FontSize * 0.5f), MUTED, r.value);
        if (click) sendf(MenuClick{MenuClick::Type::Row, i, r.id && r.choice == 1 ? 0 : 1});
        if (r.help()[0] && hov && tip_out) *tip_out = r.help();
        ImGui::PopID();
        y += this_h;
        continue;
      }
      if (sel) {
        dl->AddRectFilled(a, b, CURSOR);
        dl->AddRectFilled(a, ImVec2(b.x, a.y + 2 * S), RED_LINE);
        dl->AddRectFilled(a, ImVec2(a.x + 3 * S, b.y), RED);
      }
      dl->AddLine(ImVec2(a.x + pad, b.y - 1), ImVec2(b.x - pad, b.y - 1), DIVIDER);
      float ctrl_left = rx;
      if (r.kind == MenuRowView::Kind::Legend && view) {
        draw_bar_legend(dl, lx, lx + caution_w, a.y + 7 * S, b.y, *view, true);
      } else if (r.kind == MenuRowView::Kind::Reset) {
        setting_reset(dl, r, m, i, lx, rx, a.y, sel, sendf);
      } else if (*r.disabled) {
        ctrl_left = rx-m.width;
        wrap_text(dl,f_small,{ctrl_left,cy-m.value_h*.5f},MUTED,r.disabled,m.width);
      } else if (r.caution) {
        dl->AddText(f_small, f_small->FontSize, ImVec2(lx, a.y + 7 * S), CAUTION, r.label.c_str(), nullptr, caution_w);
      } else if (r.kind == MenuRowView::Kind::Choice && is_toggle(r)) {
        const float tw = 36 * S, th = 18 * S;
        const ImVec2 ta(rx - tw, cy - th * 0.5f), tb(rx, cy + th * 0.5f);
        ctrl_left = ta.x;
        const bool on = r.choice == 1;
        dl->AddRectFilled(ta, tb, on ? RED : CHIP, appearance::radius);
        const float k = th - 6 * S;
        const float kx = on ? tb.x - 3 * S - k : ta.x + 3 * S;
        dl->AddRectFilled(ImVec2(kx, ta.y + 3 * S), ImVec2(kx + k, ta.y + 3 * S + k), on ? ON_ACCENT : MUTED, appearance::radius);
        if (clicked_rect("tgl", ta, tb)) sendf(MenuClick{MenuClick::Type::SetChoice, i, on ? 0 : 1});
      } else if (r.kind == MenuRowView::Kind::Field) {
        const float fw = m.width;
        const ImVec2 fa(rx - fw, cy - ch), fb(rx, cy + ch);
        ctrl_left = fa.x;
        static ImGuiID editing = 0;
        static bool focus = false;
        static char buf[12] = "";
        static int drawn_frame = 0, began_frame = 0;
        const ImGuiID fid = ImGui::GetID("fld");
        const int frame_now = ImGui::GetFrameCount();
        if (editing && frame_now - drawn_frame > 1) editing = 0;
        if (editing == fid) {
          drawn_frame = frame_now;
          ImGui::SetCursorScreenPos(fa);
          ImGui::SetNextItemWidth(fw);
          if (focus) { ImGui::SetKeyboardFocusHere(); focus = false; }
          ImGui::PushFont(f_small);
          ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8 * S, std::max(0.0f, (CHIP_H * S - f_small->FontSize) * 0.5f)));
          ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
          ImGui::PushStyleColor(ImGuiCol_FrameBg, CHIP);
          ImGui::PushStyleColor(ImGuiCol_Border, RED);
          ImGui::PushStyleColor(ImGuiCol_Text, TEXT);
          ImGui::InputText("##fld", buf, sizeof(buf), ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
          const bool done = ImGui::IsItemDeactivated() || (!ImGui::IsItemActive() && frame_now - began_frame > 3);
          ImGui::PopStyleColor(3);
          ImGui::PopStyleVar(2);
          ImGui::PopFont();
          if (done) {
            editing = 0;
            int n = 0;
            for (const char* q = buf; *q; q++) if (*q >= '0' && *q <= '9' && n < 100000000) n = n * 10 + (*q - '0');
            sendf(MenuClick{MenuClick::Type::SetNumber, i, n > 0 ? n : -1});
          }
        } else {
          const bool click = clicked_rect("fld", fa, fb);
          const bool hov = ImGui::IsItemHovered();
          dl->AddRectFilled(fa, fb, hov ? (appearance::active ? FOCUS : RGBA(35, 43, 68)) : CHIP);
          const bool empty = r.value.empty();
          const std::string shown_text = empty ? std::string("Any") : r.value;
          text(dl, f_small, ImVec2(fa.x + (fw - text_w(f_small, shown_text)) * 0.5f, cy - f_small->FontSize * 0.5f), empty ? MUTED : TEXT, shown_text);
          if (click) {
            editing = fid;
            focus = true;
            drawn_frame = began_frame = frame_now;
            snprintf(buf, sizeof(buf), "%s", r.value.c_str());
          }
        }
      } else if (m.chips) {
        float total = 0;
        for (const auto& c : r.choices) total += text_w(f_small, c) + 16 * S;
        float cx = rx - total - 3 * S * (r.choices.size() - 1);
        ctrl_left = cx;
        if (!r.value.empty()) {
          ctrl_left = cx - text_w(f_small, r.value) - 10 * S;
          text(dl, f_small, ImVec2(ctrl_left, cy - f_small->FontSize * 0.5f), DIM, r.value);
        }
        for (int c = 0; c < static_cast<int>(r.choices.size()); c++) {
          const float cw = text_w(f_small, r.choices[c]) + 16 * S;
          const ImVec2 ca(cx, cy - ch), cb(cx + cw, cy + ch);
          const bool act = c == r.choice;
          const bool off = r.choices[c] == "Disabled" || r.choices[c] == "Off" || r.choices[c] == "No";
          dl->AddRectFilled(ca, cb, !act ? CHIP : off ? appearance::off : RED, appearance::radius);
          if (act && off) dl->AddRect(ca, cb, appearance::active ? MUTED : RGBA(93,104,129),appearance::radius);
          text(dl, f_small, ImVec2(ca.x + 8 * S, cy - f_small->FontSize * 0.5f), !act ? MUTED : off ? TEXT : ON_ACCENT, r.choices[c]);
          ImGui::PushID(c);
          if (clicked_rect("chip", ca, cb)) sendf(MenuClick{MenuClick::Type::SetChoice, i, c});
          ImGui::PopID();
          cx += cw + 3 * S;
        }
      } else if (r.kind == MenuRowView::Kind::Number && r.ranged && r.hi > r.lo && r.step > 0) {
        const float width = m.width, gw = 10 * S;
        const float sw = std::max(48 * S, width - 48 * S);
        const ImVec2 sa(rx - width, cy - ch), sb(sa.x + sw, cy + ch);
        ctrl_left = sa.x;
        clicked_rect(("s##" + key).c_str(), sa, sb);
        const bool held = ImGui::IsItemActive(), over = ImGui::IsItemHovered();
        const float span = std::max(1.0f, sw - gw - 4 * S);
        const int steps = static_cast<int>(std::lround((r.hi - r.lo) / r.step));
        const int at_now = static_cast<int>(std::lround((r.num - r.lo) / r.step));
        static ImGuiID pending_id = 0, sent_id = 0;
        static int pending_to = 0, pending_frame = 0, sent_to = 0;
        static ULONGLONG sent_ms = 0;
        const ImGuiID sid = ImGui::GetItemID();
        const int frame_no = ImGui::GetFrameCount();
        int shown_at = at_now;
        if (held) {
          const float t = std::clamp((io.MousePos.x - sa.x - 2 * S - gw * 0.5f) / span, 0.0f, 1.0f);
          const int to = static_cast<int>(std::lround(t * static_cast<float>(steps)));
          if (r.live) { if (to != at_now) sendf(MenuClick{MenuClick::Type::SetNumber, i, to}); }
          else { pending_id = sid; pending_to = to; pending_frame = frame_no; shown_at = to; }
        } else if (pending_id == sid) {
          if (frame_no - pending_frame <= 1 && pending_to != at_now) {
            sendf(MenuClick{MenuClick::Type::SetNumber, i, pending_to});
            sent_id = sid; sent_to = pending_to; sent_ms = GetTickCount64();
          }
          pending_id = 0;
        }
        if (pending_id && pending_id != sid && frame_no - pending_frame > 1) pending_id = 0;
        if (!held && sent_id == sid) {
          if (at_now == sent_to || GetTickCount64() - sent_ms > 600) sent_id = 0;
          else shown_at = sent_to;
        }
        std::string shown_text = r.value;
        if (shown_at != at_now) {
          const double pv = r.lo + shown_at * r.step;
          char pb[32];
          if (!r.value.empty() && r.value.back() == '%') snprintf(pb, sizeof(pb), "%d%%", static_cast<int>(std::lround(pv * 100)));
          else snprintf(pb, sizeof(pb), "%g", pv);
          shown_text = pb;
        }
        const float frac = steps > 0 ? static_cast<float>(shown_at) / static_cast<float>(steps) : 0.0f;
        const float gx = sa.x + 2 * S + span * std::clamp(frac, 0.0f, 1.0f);
        const float mid = gx + 0.5f * gw;
        dl->AddRectFilled({sa.x, cy - 2 * S}, {sb.x, cy + 2 * S}, appearance::track);
        dl->AddRectFilled({sa.x, cy - 2 * S}, {mid, cy + 2 * S}, RED);
        dl->AddRectFilled({gx, cy - 7 * S}, {gx + gw, cy + 7 * S}, held || over ? RED_TEXT : TEXT);
        text(dl, f_small, ImVec2(rx - text_w(f_small, shown_text), cy - f_small->FontSize * 0.5f), TEXT, shown_text);
      } else if (r.kind == MenuRowView::Kind::Choice || r.kind == MenuRowView::Kind::Number) {
        const auto& val = arrow_value(r);
        const float aw = CHIP_H * S;
        const float vw = m.width - 2*aw - 8*S;
        const ImVec2 la(rx - vw - 2 * aw - 8 * S, cy - ch), lb(la.x + aw, cy + ch);
        const ImVec2 ra(rx - aw, cy - ch), rb(rx, cy + ch);
        ctrl_left = la.x;
        dl->AddRectFilled(la, lb, CHIP, appearance::radius); dl->AddRectFilled(ra, rb, CHIP, appearance::radius);
        arrow(dl, ImVec2((la.x + lb.x) * 0.5f, cy), 4 * S, false, sel ? TEXT : MUTED);
        arrow(dl, ImVec2((ra.x + rb.x) * 0.5f, cy), 4 * S, true, sel ? TEXT : MUTED);
        dl->PushClipRect({lb.x + S, a.y}, {ra.x - S, b.y}, true);
        if (r.integer) {
          char buffer[16]{};
          if (*r.integer >= 0) std::snprintf(buffer, sizeof(buffer), "%d", *r.integer);
          ImGui::PushFont(f_small);
          ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5 * S, 2 * S));
          ImGui::SetCursorScreenPos(ImVec2(lb.x + 4 * S, cy - ImGui::GetFrameHeight() * 0.5f));
          ImGui::SetNextItemWidth(vw);
          const bool submitted = ImGui::InputTextWithHint("##number", "Off", buffer, sizeof(buffer),
              ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
          ImGui::PopStyleVar();
          ImGui::PopFont();
          if (submitted) {
            int value = -1;
            const char* end = buffer + std::strlen(buffer);
            const auto parsed = std::from_chars(buffer, end, value);
            if (end == buffer || (parsed.ec == std::errc{} && parsed.ptr == end))
              sendf(MenuClick{MenuClick::Type::SetNumber, i, value});
          }
        } else {
          wrap_text(dl,f_small,{lb.x+4*S+std::max(0.f,(vw-text_w(f_small,val))*.5f),cy-m.value_h*.5f},TEXT,val.c_str(),vw);
        }
        dl->PopClipRect();
        if (clicked_rect("l", la, lb)) sendf(MenuClick{MenuClick::Type::Row, i, 0});
        if (clicked_rect("r", ra, rb)) sendf(MenuClick{MenuClick::Type::Row, i, 1});
      } else if (r.kind == MenuRowView::Kind::Action || r.kind == MenuRowView::Kind::Open) {
        const float bw = m.width;
        const ImVec2 ba(rx - bw, cy-m.control_h*.5f), bb(rx,cy+m.control_h*.5f);
        ctrl_left = ba.x;
        if (clicked_rect("act", ba, bb)) sendf(MenuClick{MenuClick::Type::Row, i, 1});
        const bool hov = ImGui::IsItemHovered();
        dl->AddRectFilled(ba, bb, hov || sel ? RED : CHIP, appearance::radius);
        dl->AddRect(ba, bb, RED, appearance::radius);
        wrap_text(dl,f_small,{ba.x+11*S,cy-m.value_h*.5f},hov || sel ? ON_ACCENT : TEXT,r.value.c_str(),bw-22*S);
      } else if (r.kind == MenuRowView::Kind::Bind) {
        ctrl_left = binding_buttons(dl, r, i, rx, cy, m, sendf);
      } else if (r.kind == MenuRowView::Kind::Theme) {
        ctrl_left = appearance::picker(dl,r,i,rx,cy,m,sendf);
      } else if (r.kind == MenuRowView::Kind::Preset && view) {
        ctrl_left = preset_selector(dl, view->key_presets, rx, cy, m);
      }
      if (!r.caution && r.kind != MenuRowView::Kind::Reset && r.kind != MenuRowView::Kind::Legend) {
        const float label_right = m.below ? rx : ctrl_left - (m.width>0 ? 6*S : 0);
        dl->PushClipRect(ImVec2(lx, a.y), ImVec2(std::max(lx, label_right), b.y), true);
        const float label_y = m.below ? a.y + 4*S : cy - m.label_h*.5f;
        wrap_text(dl,sel ? f_bold : f_body,{lx,label_y},*r.disabled ? MUTED : sel ? TEXT : LABEL,r.label.c_str(),m.label_w);
        dl->PopClipRect();
      }
      if (r.help()[0] && ImGui::IsMouseHoveringRect(a, b) && ImGui::IsWindowHovered()) {
        if (tip_out) *tip_out = r.help();
        else if (ImGui::BeginTooltip()) {
          ImGui::PushTextWrapPos(360 * S);
          ImGui::TextUnformatted(r.help());
          ImGui::PopTextWrapPos();
          ImGui::EndTooltip();
        }
      }
      ImGui::PopID();
      y += this_h;
    }
    ImGui::PopClipRect();

    // Square scrollbar, only when the page is longer than the pane
    draw_scrollbar(dl, x1, top, bottom, rows_h, scroll);
    return top - scroll + rows_h;
  }

  // Frame Bar page: what the bar's colors and marks mean, in the room under the settings.
  float draw_bar_legend(ImDrawList* dl, float x0, float x1, float y, float bottom, const MenuView& v, bool draw = true) {
    const float fs = f_small->FontSize, sw = fs * 0.9f, gx = 18 * S, line = fs + 9 * S;
    if (y + line > bottom) return y;
    // The expandable row above supplies the heading.
    float x = x0;
    // Room for an item of width w on this line, or the next one; where it goes.
    auto place = [&](float w) {
      if (x > x0 && x + w > x1) { x = x0; y += line; }
      const float at = x;
      x += w + gx;
      return at;
    };
    auto label = [&](float at, const char* s) { if (draw) text(dl, f_small, ImVec2(at, y), LABEL, s); };
    struct Swatch { int state; const char* name; };
    static const Swatch SW[] = {{0, "Neutral"}, {3, "Startup"}, {4, "Active"}, {5, "Projectile active"},
                                {6, "Recovery"}, {1, "Blockstun"}, {2, "Hitstun"}};
    static const Swatch DOWN[] = {{10, "Can hit on ground (OTG)"}, {8, "Knocked down, can't be hit"}};
    std::vector<Swatch> shown(std::begin(SW), std::end(SW));
    if (v.bar_knockdown) shown.insert(shown.end(), std::begin(DOWN), std::end(DOWN));
    for (const auto& s : shown) {
      const float at = place(sw + 6 * S + text_w(f_small, s.name));
      if (y + fs > bottom) return y;
      if (draw) {
        const ImVec2 qa(at, y + (fs - sw) * 0.5f), qb(at + sw, y + (fs + sw) * 0.5f);
        dl->AddRectFilled(qa, qb, v.bar_colors[s.state == 10 ? 2 : s.state]);
        if (s.state == 10) dl->AddRectFilled(ImVec2(qa.x, qb.y - std::max(2.0f, sw * 0.22f)), qb, v.bar_colors[10]);
      }
      label(at + sw + 6 * S, s.name);
    }
    x = x0; y += line;
    // A glyph, then its meaning.
    auto mark = [&](float gw, const char* s, const std::function<void(float, float)>& glyph) {
      const float at = place(gw + 6 * S + text_w(f_small, s));
      if (y + fs > bottom) return;
      if (draw) glyph(at, y);
      label(at + gw + 6 * S, s);
    };
    auto sample = [&](const char* n, ImU32 col, const char* s) {
      mark(text_w(f_small, n), s, [&](float at, float ty) { text_outlined(dl, f_small, ImVec2(at, ty), col, n); });
    };
    mark(sw, "Hit", [&](float at, float ty) {
      dl->AddTriangleFilled(ImVec2(at, ty + fs * 0.2f), ImVec2(at + sw, ty + fs * 0.2f), ImVec2(at + sw * 0.5f, ty + fs * 0.8f), TEXT);
    });
    mark(sw, "Frame perfect move", [&](float at, float ty) {
      ImVec2 p[10];
      const float cx = at + sw * 0.5f, cy = ty + fs * 0.5f, r = sw * 0.55f;
      for (int k = 0; k < 10; k++) {
        const float a = -IM_PI / 2 + k * IM_PI / 5, rr = (k & 1) ? r * 0.4f : r;
        p[k] = ImVec2(cx + std::cos(a) * rr, cy + std::sin(a) * rr);
      }
      dl->AddConcavePolyFilled(p, 10, TEXT);
    });
    sample("12", TEXT, "Frame count");
    sample("3", RGBA(255, 214, 0), "Gap");
    if (v.bar_compact) {
      sample("6", RGBA(124, 255, 107), "Punish window");
      mark(sw * 1.6f, "Stretch length", [&](float at, float ty) {
        const float ly = ty + fs * 0.75f, w = sw * 1.6f, t = std::max(1.0f, S * 1.2f);
        dl->AddRectFilled(ImVec2(at, ly - t), ImVec2(at + w, ly), TEXT);
        dl->AddRectFilled(ImVec2(at, ly - t * 4), ImVec2(at + t, ly), TEXT);
        dl->AddRectFilled(ImVec2(at + w - t, ly - t * 4), ImVec2(at + w, ly), TEXT);
      });
    }
    mark(sw * 0.4f, "Stun/recovery end", [&](float at, float ty) {
      dl->AddRectFilled(ImVec2(at, ty), ImVec2(at + sw * 0.4f, ty + fs), RGBA(120, 200, 255));
    });
    return y + fs;
  }
