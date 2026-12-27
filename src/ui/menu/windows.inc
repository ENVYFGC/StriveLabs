  // ---- Window chrome: title strip, minimize, close, resize --------------------
  struct WinState { bool collapsed = false; float open_h = 0; int gen = 0; bool pinned = false; };
  std::atomic<int> g_layout_gen{0};  // bumped by Layout > Reset all window positions
  std::map<std::string, WinState> g_win;

  std::mutex g_lay_m;
  std::vector<imgui_overlay::WinLayout> g_lay_now, g_lay_to;
  bool g_lay_ready = false, g_lay_busy = false, g_lay_pending = false, g_lay_touch_pub = false;
  std::atomic<bool> g_lay_touched{false};
  double g_lay_applied_time = -1000.0;
  const char* const kMenuWin = "StriveLabs##sl_menu";
  const char* const kStatusWin = "Status##sl_status";
  const char* const kBarWin = "Frame bar##sl_bar";
  float g_bar_off_h = 0.0f, g_bar_on_base = 0.0f;
  int g_bar_seen_gen = -1;
  #include "window_fit.inc"

  // Game thread requests a reset. Only the render thread touches ImGui windows.
  std::atomic<unsigned> window_resets{0};
  void apply_resets() {
    const auto pending = window_resets.exchange(0);
    if (!pending) return;
    using W = imgui_overlay::Window;
    auto wanted = [&](W w) { return (pending & (1u << static_cast<unsigned>(w))) != 0; };
    auto reset = [](const char* name) { g_win[name].gen = g_layout_gen.load() - 1; };
    if (wanted(W::FrameBar)) {
      reset(kBarWin);
      g_bar_seen_gen = -1;
      g_bar_off_h = g_bar_on_base = 0;
    }
    if (wanted(W::Meters)) {
      reset("Meters##sl_tension");
      reset("P1 Meters##sl_tension_p1");
      reset("P2 Meters##sl_tension_p2");
    }
    if (wanted(W::Damage)) { reset("P1 Damage##sl_damage_p1"); reset("P2 Damage##sl_damage_p2"); }
    if (wanted(W::Timeline)) reset("Timeline##sl_timeline");
    if (wanted(W::Version)) reset("Battle version##sl_version");
  }

  void layout_apply() {
    apply_resets();
    std::vector<imgui_overlay::WinLayout> to;
    {
      std::lock_guard<std::mutex> lock(g_lay_m);
      if (!g_lay_pending) return;
      to.swap(g_lay_to);
      g_lay_pending = false;
    }
    g_lay_applied_time = ImGui::GetTime();
    for (const auto& l : to) {
      const ImGuiWindow* w = ImGui::FindWindowByName(l.id.c_str());
      if (!w) continue;
      // Undo positions already use the saved spacing. Only convert if the
      // current viewport or settings differ from that snapshot.
      if (l.unit_x > 0) window_units[w->ID] = {l.display_w,l.display_h,l.unit_x,l.unit_y,l.open_h};
      ImVec2 size(l.w, l.h);
      const auto it = g_win.find(l.id);
      if (it != g_win.end()) {
        WinState& ws = it->second;
        ws.gen = g_layout_gen;
        if (l.id == kMenuWin) {
          const float open_h = l.collapsed ? l.open_h : l.h;
          if (ws.collapsed) {
            if (open_h > 0) ws.open_h = open_h;
            size.y = w->SizeFull.y;
          } else if (open_h > 0) {
            size.y = open_h;
          } else {
            size.y = w->SizeFull.y;
          }
        } else {
          ws.collapsed = l.collapsed;
          ws.open_h = l.collapsed ? l.open_h : 0.0f;
        }
        if (l.id == kBarWin) { g_bar_off_h = l.aux_a; g_bar_on_base = l.aux_b; g_bar_seen_gen = g_layout_gen; }
      }
      ImGui::SetWindowPos(l.id.c_str(), ImVec2(l.x, l.y), ImGuiCond_Always);
      if (l.id != kStatusWin) ImGui::SetWindowSize(l.id.c_str(), size, ImGuiCond_Always);
    }
  }

  void layout_publish() {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    const ImGuiIO& io = ImGui::GetIO();
    std::vector<imgui_overlay::WinLayout> now;
    for (const auto& [id, ws] : g_win) {
      ImGuiWindow* w = ImGui::FindWindowByName(id.c_str());
      if (!w) continue;
      imgui_overlay::WinLayout l;
      l.id = id; l.x = w->Pos.x; l.y = w->Pos.y; l.w = w->Size.x; l.h = w->Size.y;
      l.collapsed = ws.collapsed; l.open_h = ws.open_h;
      if (auto it = window_units.find(w->ID); it != window_units.end()) {
        const auto& q = it->second;
        l.display_w = q.display_w; l.display_h = q.display_h;
        l.unit_x = q.unit_x; l.unit_y = q.unit_y;
      }
      if (id == kBarWin) { l.aux_a = g_bar_off_h; l.aux_b = g_bar_on_base; }
      now.push_back(std::move(l));
      if (ctx->MovingWindow == w) g_lay_touched = true;
      if (ctx->ActiveId != 0 && ctx->ActiveIdWindow == w)
        for (int n = 0; n < 4; n++)
          if (ctx->ActiveId == ImGui::GetWindowResizeCornerID(w, n) ||
              ctx->ActiveId == ImGui::GetWindowResizeBorderID(w, static_cast<ImGuiDir>(n))) g_lay_touched = true;
    }
    if (ImGuiWindow* w = ImGui::FindWindowByName(kStatusWin)) {
      imgui_overlay::WinLayout l;
      l.id = kStatusWin; l.x = w->Pos.x; l.y = w->Pos.y;
      now.push_back(std::move(l));
      if (ctx->MovingWindow == w) g_lay_touched = true;
    }
    const bool touched = g_lay_touched.exchange(false);
    std::lock_guard<std::mutex> lock(g_lay_m);
    g_lay_now.swap(now);
    g_lay_touch_pub = g_lay_touch_pub || touched;
    g_lay_busy = io.MouseDown[0] || io.MouseDown[1] || ctx->MovingWindow != nullptr || ImGui::IsAnyItemActive();
    g_lay_ready = true;
  }

  struct Frame {
    ImDrawList* dl = nullptr;
    ImVec2 o;           // top-left
    float w = 0, h = 0; // current size
    float head = 0;     // title strip height
    bool collapsed = false;
    bool closed = false;
  };

  // Starts a window with our square chrome. Always pair with end_window().
  // pos_anchor: (0,0) top-left, (0.5,0.5) centered on pos.
  Frame begin_window(const std::string& id, const std::string& title, ImVec2 def_pos, ImVec2 def_size,
                     ImVec2 min_size, bool interactive, ImU32 bg = PANEL, bool hide_decorations = false,
                     ImFont* title_font = nullptr, int title_mode = -1, int panel_mode = -1) {
    WinState& ws = g_win[id];
    // While the menu is closed: title 0 shown, 1 only its accent line, 2 hidden;
    // panel shown or not. -1 = follow "Hide decorations" like the other windows.
    // With the menu open everything is shown, so windows can still be moved.
    const ImGuiWindow* existing = ImGui::FindWindowByName(id.c_str());
    const ImGuiContext* ctx = ImGui::GetCurrentContext();
    const bool touched = !existing || ctx->MovingWindow == existing || ctx->ActiveIdWindow == existing ||
                         (ctx->HoveredWindow && ctx->HoveredWindow->RootWindow == existing);
    const bool chrome = interactive && (touched || ws.collapsed);
    const int title_state = chrome ? 0 : title_mode >= 0 ? title_mode : (!interactive && hide_decorations ? 2 : 0);
    const bool panel = chrome || (panel_mode >= 0 ? panel_mode == 0 : (interactive || !hide_decorations));
    Frame f;
    f.head = HEAD * S;
    const int gen = g_layout_gen;
    const bool reset = ws.gen != gen;
    if (reset) { ws.gen = gen; ws.collapsed = false; ws.open_h = 0; }
    fit_window(id, ws, existing, def_pos, def_size, min_size, reset);
    if (ws.collapsed) {
      const bool pending_size = ctx->NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasSize;
      const float w = pending_size ? ctx->NextWindowData.SizeVal.x : existing ? existing->SizeFull.x : def_size.x;
      ImGui::SetNextWindowSize(ImVec2(w, f.head), ImGuiCond_Always);
    } else {
      if (ws.open_h > 0 && existing) {  // just restored: back to the height it had
        if (!(ctx->NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasSize))
          ImGui::SetNextWindowSize(ImVec2(existing->Size.x, ws.open_h), ImGuiCond_Always);
        ws.open_h = 0;
      } else if (!(ImGui::GetCurrentContext()->NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasSize)) {
        ImGui::SetNextWindowSize(def_size, reset ? ImGuiCond_Always : ImGuiCond_FirstUseEver);  // unless the caller set it
      }
      const auto area = ImGui::GetIO().DisplaySize;
      ImGui::SetNextWindowSizeConstraints(min_size, ImVec2(std::max(min_size.x,area.x),std::max(min_size.y,area.y)));
    }
    if (!(ImGui::GetCurrentContext()->NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasPos))
      ImGui::SetNextWindowPos(def_pos, reset ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                             ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;
    if (ws.collapsed) flags |= ImGuiWindowFlags_NoResize;
    if (!interactive) flags |= ImGuiWindowFlags_NoInputs;
    if (title_state != 0 || !panel) flags |= ImGuiWindowFlags_NoBackground;
    ImGui::Begin(id.c_str(), nullptr, flags);
    f.dl = ImGui::GetWindowDrawList();
    f.o = ImGui::GetWindowPos();
    f.w = ImGui::GetWindowSize().x;
    f.h = ImGui::GetWindowSize().y;
    f.collapsed = ws.collapsed;
    ImDrawList* dl = f.dl;
    const ImVec2 o = f.o;

    // Title as a line or hidden: the title space stays empty and the content keeps
    // its place, so nothing moves when the menu opens again.
    if (title_state != 0) {
      const float top = o.y + f.head - (title_state == 1 ? 3 * S : 0.0f);
      if (panel) {
        dl->AddRectFilled(ImVec2(o.x, top), ImVec2(o.x + f.w, o.y + f.h), bg);
        dl->AddRect(ImVec2(o.x, top), ImVec2(o.x + f.w, o.y + f.h), BORDER);
      }
      if (title_state == 1) dl->AddRectFilled(ImVec2(o.x, top), ImVec2(o.x + f.w, top + 3 * S), RED);
      return f;
    }

    if (panel) dl->AddRectFilled(o, ImVec2(o.x + f.w, o.y + f.h), bg);
    dl->AddRectFilled(o, ImVec2(o.x + f.w, o.y + f.head), SECTION);
    if (panel) dl->AddRect(o, ImVec2(o.x + f.w, o.y + f.h), BORDER);
    dl->AddRectFilled(o, ImVec2(o.x + f.w, o.y + 3 * S), RED);
    // Buttons, right to left: close, minimize
    const float bs = f.head - 12 * S;
    if (!title.empty()) {
      if (!title_font) title_font = f_bold;
      const float title_end = interactive ? o.x + f.w - 8 * S - 2 * (bs + 4 * S) - 6 * S
                                          : o.x + f.w - PAD * S;
      dl->PushClipRect(ImVec2(o.x, o.y), ImVec2(std::max(o.x, title_end), o.y + f.head), true);
      text(dl, title_font, ImVec2(o.x + PAD * S, o.y + (f.head - title_font->FontSize) * 0.5f + 1 * S), RED_TEXT, upper(title));
      dl->PopClipRect();
    }
    float bx = o.x + f.w - 8 * S - bs;
    const float by = o.y + 6 * S + 1 * S;
    auto square_button = [&](const char* bid, bool is_close) {
      const ImVec2 ba(bx, by), bb(bx + bs, by + bs);
      const bool hit = clicked_rect(bid, ba, bb);
      const bool hov = ImGui::IsItemHovered();
      if (hov) dl->AddRectFilled(ba, bb, is_close ? RED : CHIP);
      const ImU32 col = hov ? TEXT : MUTED;
      const float m = bs * 0.3f;
      if (is_close) {
        dl->AddLine(ImVec2(ba.x + m, ba.y + m), ImVec2(bb.x - m, bb.y - m), col, 1.6f * S);
        dl->AddLine(ImVec2(bb.x - m, ba.y + m), ImVec2(ba.x + m, bb.y - m), col, 1.6f * S);
      } else if (ws.collapsed) {  // restore: empty square
        dl->AddRect(ImVec2(ba.x + m, ba.y + m), ImVec2(bb.x - m, bb.y - m), col, 0.0f, 0, 1.6f * S);
      } else {                    // minimize: bar
        dl->AddRectFilled(ImVec2(ba.x + m, bb.y - m - 2 * S), ImVec2(bb.x - m, bb.y - m), col);
      }
      bx -= bs + 4 * S;
      return hit;
    };
    // Passive overlays keep their title and content, but have no window controls.
    if (interactive) {
      if (square_button("close", true)) f.closed = true;
      if (square_button("min", false)) {
        if (!ws.collapsed) { ws.collapsed = true; ws.open_h = f.h; }
        else { ws.collapsed = false; }
        if (id != kMenuWin) g_lay_touched = true;
      }
    }

    // Our own square resize grip, bottom-right
    if (interactive && !ws.collapsed) {
      const float g = 10 * S;
      const ImVec2 c(o.x + f.w - 3 * S, o.y + f.h - 3 * S);
      dl->AddRectFilled(ImVec2(c.x - 3 * S, c.y - g), c, RED_LINE);
      dl->AddRectFilled(ImVec2(c.x - g, c.y - 3 * S), c, RED_LINE);
    }
    return f;
  }

  void end_window() { ImGui::End(); }

  // ---- Popped-out pages and the meters overlay window -------------------------
  unsigned g_popped = 0;  // bit per MenuPage shown in its own window
  bool popped_has(int page) { return (g_popped >> page) & 1u; }
  void toggle_popped(int page) {
    g_popped ^= 1u << page;
    ModMenu::instance().setPopped(g_popped);
  }

  // Meter lines from the game thread (imgui_overlay::setTensionLines)
  std::mutex t_mutex;
  std::vector<std::string> t_lines;
  unsigned long long t_time = 0;
  // The game's training damage panel, per side, from the game thread.
  std::mutex d_mutex;
  std::vector<imgui_overlay::DamageRow> d_rows[2];
  // The game's own pause menu is open: the overlays step out of its way.
  std::atomic<bool> g_game_menu_open{false};
  // The online version window, opened by its own key outside fights.
  std::atomic<bool> g_online_picker{false};
  std::atomic<unsigned long long> g_typing_ms{0}, g_online_note_ms{0}, g_note_ms{0};
  std::mutex g_note_m;
  std::string g_note;
  std::atomic<int> g_online_pick_step{0};
  // The battle version's name, from the game thread.
  std::mutex bv_mutex;
  std::string bv_text;
  unsigned long long bv_time = 0;
  unsigned long long d_time = 0;

  void draw_panel(const MenuPanelView& pv, const MenuView& view) {
    const std::string id = pv.title + "##sl_panel" + std::to_string(pv.page);
    const float width = tight ? 430.f : 470.f;
    auto status_height = [&](float w) {
      return pv.status.empty() ? 0.f : std::min(3*f_small->FontSize,wrap_height(f_small,pv.status.c_str(),w-2*PAD*S))+12*S;
    };
    float def_h = HEAD * S + status_height(width*S) + 6 * S;
    for (size_t i = 0; i < std::min(pv.rows.size(), size_t{8}); i++) {
      const MenuRowView& r = pv.rows[i];
      const auto item = measure_row(r, (width - PAD * 2 - 6) * S, &view);
      def_h += item.h + item.section;
    }
    Frame f = begin_window(id, pv.title, ImVec2(60 * S + 36 * S * pv.page, 100 * S + 36 * S * pv.page),
                           ImVec2(width * S, def_h), ImVec2(300 * S, HEAD * S + ROW_H * S * 2), true);
    if (f.closed) toggle_popped(pv.page);
    if (!f.collapsed) {
      static std::map<int, ScrollState> scrolls;
      const int page = pv.page;
      const float status_h = std::min(status_height(f.w),std::max(0.f,f.h-f.head-ROW_H*S-6*S));
      const float bottom = f.o.y + f.h - status_h - 6 * S;
      draw_rows(f.dl, pv.rows, -1, pv.title, f.o.x, f.o.x + f.w, f.o.y + f.head, bottom, scrolls[page],
                [page](MenuClick c) { c.a += 1; c.page = page; ModMenu::instance().click(c); }, nullptr, &view);
      draw_note(f.dl,"status",pv.status.c_str(),{f.o.x+PAD*S,bottom+6*S},f.w-2*PAD*S,status_h-6*S,MUTED);
    }
    end_window();
  }
