  std::atomic<bool> shortcut_modal{false};
  void draw() {
    const bool modal=ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    shortcut_modal=modal;
    recording_ui::Watch profile_watch;
    file_ui::Frame file_frame;
    box_ui::poseOwnsMouse=false;
    struct PublishPoseInput {
      ~PublishPoseInput(){pose_guide::editingPose.store(box_ui::poseOwnsMouse);}
    } publishPoseInput;
    // Outside a training or replay fight (menus, loading, character select): show nothing
    if (!modScreenActive() && !onlineVersionScreen() && !g_online_picker) { editor_keys::frame(false); g_timeline_visible = false; return; }
    const bool timed = perf::on;
    const auto copy_t0 = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const std::shared_ptr<const MenuView> view_held = ModMenu::instance().view();
    const MenuView& v = *view_held;
    editor_keys::frame(!modal && !v.capturing_key && !v.searching && !ImGui::IsMouseDown(0) &&
                       !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() && !g_game_menu_open &&
                       !ModMenu::instance().fileWindowOpen() && modScreenActive());
    if (timed) g_copy_ms = perf::since(copy_t0);
    set_spacing(v.compact_windows);
    apply_theme(v);
    const bool only_editors = hud_hide::editors();
    if (hud_hide::hidden() && !only_editors) {
      if (modScreenActive() && !recolor_test::isOpen() && recolor_test::soloCamera() && !g_game_menu_open) {
        ImGuiIO& cio = ImGui::GetIO();
        if (!cio.WantCaptureMouse) {
          if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) recolor_test::cameraInput(cio.MouseDelta.x, cio.MouseDelta.y, 0.0f);
          if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) recolor_test::cameraPan(cio.MouseDelta.x, cio.MouseDelta.y);
          if (cio.MouseWheel != 0.0f) recolor_test::cameraInput(0.0f, 0.0f, cio.MouseWheel);
        }
      }
      return;
    }
    if (!modScreenActive()) {  // outside the mod's fights: the online version window, or an online fight on it
      g_timeline_visible = false;
      if (only_editors) return;
      if (g_online_picker) { draw_online_picker(); return; }
      if (v.version_shown) draw_version(false, v.hide_window_decorations, v.version_panel - 1, v.version_title - 1, v.version_bg);
      return;
    }
    // The game's pause menu draws under us, so while it's open the overlays stay out of its
    // way, unless our own menu is open (to move them).
    const bool behind_game_menu = g_game_menu_open && !v.showing;
    if (!behind_game_menu && !only_editors) {
    draw_framebar(v.showing, v.hide_window_decorations, v.bar_title - 1, v.bar_panel - 1, v.bar_centered);
    draw_damage(v.showing, v.hide_window_decorations, v.damage_panel_bg - 1, v.damage_at_game, v.damage_title - 1);
    if (v.version_shown) draw_version(v.showing, v.hide_window_decorations, v.version_panel - 1, v.version_title - 1, v.version_bg);
    draw_meters(v.showing, v.meters_right, v.meters_snap, v.hide_window_decorations, v.meters_panel - 1, v.meters_split,
                v.meters_under_damage, v.meters_title - 1);
    }
    if (only_editors) g_timeline_visible = false;
    else draw_timeline(v);
    use(E_MENU);
    if (!only_editors) {
      draw_replay_status(v);
      if(!recording_ui::draw(v))file_window_draw(v.showing);
    } else {
      draw_note(0);
    }
    {  // The color editor. Once it's closed (either way), its selection goes too.
      static bool was_open = false;
      const bool open = recolor_test::isOpen();
      if (was_open && !open) forget_selection();
      was_open = open;
      if (open && !behind_game_menu) draw_colors();
      static bool solo_was = false;
      static ULONGLONG solo_since = 0;
      const bool solo_now = !open && recolor_test::soloCamera() && !behind_game_menu;
      if (solo_now && !solo_was) solo_since = GetTickCount64();  // (its help shows for a few seconds each time it turns on)
      solo_was = solo_now;
      if (solo_now) {  // the free camera without the editor: its mouse, and how it works
        ImGuiIO& cio = ImGui::GetIO();
        if (!only_editors && pose_guide::active()<0 && GetTickCount64() - solo_since < 7000) {
          const int hold = binds::BOX_PAUSE;
          const std::wstring hk = binds::key[hold] ? binds::keyName(binds::key[hold]) : binds::pad[hold] ? binds::padName(binds::pad[hold]) : std::wstring();
          char hk8[48]{};
          if (!hk.empty()) WideCharToMultiByte(CP_UTF8, 0, hk.c_str(), -1, hk8, sizeof(hk8) - 1, nullptr, nullptr);
          char help[320];
          snprintf(help, sizeof(help), "Free camera: left drag orbits, right drag pans, wheel zooms. Hold the fight with Hold fight (%s) and WASD, Q/E and the arrows move it and R shows the whole fighter.", hk8[0] ? hk8 : "no key set, Controls page");
          ImDrawList* fg = ImGui::GetForegroundDrawList();
          const ImVec2 sz = ImGui::CalcTextSize(help);
          const ImVec2 p((cio.DisplaySize.x - sz.x) * 0.5f, 60 * S);
          fg->AddRectFilled(ImVec2(p.x - 10 * S, p.y - 6 * S), ImVec2(p.x + sz.x + 10 * S, p.y + sz.y + 6 * S), IM_COL32(0, 0, 0, 190), 4 * S);
          fg->AddText(p, IM_COL32(255, 255, 255, 255), help);
        }
      }
      if (box_editor::isOpen() && !behind_game_menu) draw_box_editor(v);
      if(solo_now){
        ImGuiIO& cio = ImGui::GetIO();
        if (!cio.WantCaptureMouse && !box_ui::poseOwnsMouse) {
          if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) recolor_test::cameraInput(cio.MouseDelta.x, cio.MouseDelta.y, 0.0f);
          if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) recolor_test::cameraPan(cio.MouseDelta.x, cio.MouseDelta.y);
          if (cio.MouseWheel != 0.0f) recolor_test::cameraInput(0.0f, 0.0f, cio.MouseWheel);
        }
      }
      if (open && !behind_game_menu && g_texview) draw_texture_view();
      else recolor_test::textureViewOpen(false);
    }
    if (!v.showing || only_editors) { draw_preset_dialog(v); return; }
    ImGuiIO& io = ImGui::GetIO();
    const float pad = PAD * S;

    // The main menu keeps its saved center (Layout page, or the last drag).
    static float applied_x = -1, applied_y = -1;
    static bool pending = false;
    static ImVec2 last_size(0, 0);
    if (ImGui::GetTime() - g_lay_applied_time < 0.15) { applied_x = v.x_ratio; applied_y = v.y_ratio; pending = false; }
    if (pending && std::fabs(v.x_ratio - applied_x) < 0.0005f && std::fabs(v.y_ratio - applied_y) < 0.0005f) {
      // Saving rounds the ratios. Acknowledge that result without moving the
      // window again: ImGui's pixel rounding would otherwise feed back into saves.
      applied_x = v.x_ratio; applied_y = v.y_ratio;
      pending = false;
    }
    if (!pending && (v.x_ratio != applied_x || v.y_ratio != applied_y) && last_size.x > 0) {
      ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * v.x_ratio - last_size.x * 0.5f,
                                     io.DisplaySize.y * v.y_ratio - last_size.y * 0.5f), ImGuiCond_Always);
      applied_x = v.x_ratio; applied_y = v.y_ratio;
    }
    const ImVec2 def_size((NAV_W + (tight ? 500 : 540)) * S + v.extra_width * 0.5f * S, (tight ? 448 : 500) * S);
    if (ModMenu::instance().takeRestore()) g_win["StriveLabs##sl_menu"].collapsed = false;
    Frame f = begin_window("StriveLabs##sl_menu", "",
                           ImVec2(io.DisplaySize.x * v.x_ratio - def_size.x * 0.5f, io.DisplaySize.y * v.y_ratio - def_size.y * 0.5f),
                           def_size, ImVec2((NAV_W + 320) * S, (HEAD + v.nav_items.size() * NAV_ROW + 40) * S), true);
    if (f.closed) ModMenu::instance().click(MenuClick{MenuClick::Type::CloseMenu, 0, 0});
    ModMenu::instance().setMinimized(f.collapsed);
    ImDrawList* dl = f.dl;
    const ImVec2 o = f.o;
    const float w = f.w, h = f.h;
    last_size = ImVec2(w, f.collapsed ? h : h);
    {  // remember where it was dragged, as a screen-center ratio
      const float cx = std::clamp((o.x + w * 0.5f) / std::max(io.DisplaySize.x, 1.0f), 0.0f, 1.0f);
      const float cy = std::clamp((o.y + h * 0.5f) / std::max(io.DisplaySize.y, 1.0f), 0.0f, 1.0f);
      if (applied_x < 0) { applied_x = v.x_ratio; applied_y = v.y_ratio; }
      if (!f.collapsed && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !pending &&
          (std::fabs(cx - applied_x) > 0.0005f || std::fabs(cy - applied_y) > 0.0005f)) {
        applied_x = cx; applied_y = cy;
        pending = true;
        ModMenu::instance().click(MenuClick{MenuClick::Type::Move, static_cast<int>(applied_x * 10000), static_cast<int>(applied_y * 10000)});
      }
    }

    // Logo text in the title strip
    text(dl, f_title, ImVec2(o.x + pad, o.y + (f.head - f_title->FontSize) * 0.5f + 1 * S), TEXT, "STRIVE");
    text(dl, f_title, ImVec2(o.x + pad + text_w(f_title, "STRIVE") + 1 * S, o.y + (f.head - f_title->FontSize) * 0.5f + 1 * S), appearance::active ? RED_TEXT : RED, "LABS");
    update_check::start();  // Looks up a newer release in the background, once
    if (const std::string nv = update_check::newer(); !nv.empty()) {  // A newer release is shown beside the name. A click opens its page.
      const std::string say = "Update available: " + nv;
      const float ux = o.x + pad + text_w(f_title, "STRIVELABS") + 14 * S, uy = o.y + (f.head - f_small->FontSize) * 0.5f;
      const ImVec2 ua(ux, o.y), ub(ux + text_w(f_small, say), o.y + f.head);
      ImGui::PushID("update");
      if (clicked_rect("upd", ua, ub)) update_check::openReleases();
      const bool hov = ImGui::IsItemHovered();
      ImGui::PopID();
      text(dl, f_small, ImVec2(ux, uy), hov ? TEXT : RED, say);
      if (hov) ImGui::SetTooltip("Opens the release page on GitHub (this version: v%s)", update_check::kVersion);
    }

    if (!f.collapsed) {
      const float nav_w = NAV_W * S;
      const float nav_row = std::min(NAV_ROW * S, (h - f.head - 76 * S) / std::max(1.0f, static_cast<float>(v.nav_items.size())));
      const float body_top = o.y + f.head;
      dl->AddRectFilled(ImVec2(o.x + 1, body_top), ImVec2(o.x + nav_w, o.y + h - 1), NAV_BG);
      dl->AddLine(ImVec2(o.x + nav_w, body_top), ImVec2(o.x + nav_w, o.y + h), BORDER);

      // Side menu
      settings_finder(v, dl, {o.x + 10 * S, body_top + 7 * S}, nav_w - 20 * S);
      float y = body_top + 44 * S;
      for (int i = 0; i < static_cast<int>(v.nav_items.size()); i++) {
        const ImVec2 a(o.x, y), b(o.x + nav_w, y + nav_row);
        const bool sel = i == v.nav;
        ImGui::PushID(1000 + i);
        if (clicked_rect("nav", a, b)) ModMenu::instance().click(MenuClick{MenuClick::Type::OpenNav, i, 0});
        const bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        if (sel) {
          dl->AddRectFilled(a, b, (v.nav_focus || v.back_focus) ? FOCUS : CURSOR);
          dl->AddRectFilled(a, ImVec2(a.x + 3 * S, b.y), RED);
        } else if (hov) dl->AddRectFilled(a, b, HOVER);
        text(dl, sel ? f_bold : f_body, ImVec2(a.x + pad + 3 * S, a.y + (nav_row - f_body->FontSize) * 0.5f), sel ? TEXT : MUTED, v.nav_items[i]);
        y += nav_row;
      }

      // Logo, bottom left, under the side menu; credit line under it
      const float credit_y = o.y + h - 22 * S;
      bool logo_drawn = false;
      if (logo) {
        const float room_h = credit_y - 6 * S - (y + 8 * S);
        const float lw = std::min(nav_w - 2 * pad, room_h / std::max(logo_aspect, 0.01f));
        if (lw > 24 * S) {
          const float lh = lw * logo_aspect;
          const ImVec2 la(o.x + (nav_w - lw) * 0.5f, credit_y - 6 * S - lh);
          dl->AddImage(logo, la, ImVec2(la.x + lw, la.y + lh), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 230));
          logo_drawn = true;
          if (ImGui::IsMouseHoveringRect(la, ImVec2(la.x + lw, la.y + lh)) && over_window()) ImGui::SetTooltip("StriveLabs v%s", update_check::kVersion);
        }
      }
      if (!logo_drawn) text(dl, f_small, ImVec2(o.x + pad, credit_y), DIM, std::string("StriveLabs v") + update_check::kVersion);

      // Page header
      const float px = o.x + nav_w;
      {
        const ImVec2 a(px, body_top + 6 * S), b(o.x + w - 1, a.y + 30 * S);
        dl->AddRectFilled(a, b, CHIP);
        dl->AddRectFilled(a, ImVec2(a.x + 3 * S, b.y), RED);
        float title_end = b.x;
        // Header button that pops the page out. The meters page has none, since its Show row is the switch.
        if (!v.tension_page && v.poppable) {
          const std::string label = popped_has(v.page) ? "Close window" : "Pop out";
          const float bw = text_w(f_small, label) + 20 * S;
          const ImVec2 ba(b.x - 6 * S - bw, a.y + 4 * S), bb(b.x - 6 * S, b.y - 4 * S);
          ImGui::PushID("hdr");
          if (clicked_rect("btn", ba, bb)) toggle_popped(v.page);
          const bool hov = ImGui::IsItemHovered();
          ImGui::PopID();
          dl->AddRectFilled(ba, bb, hov ? RED : PANEL,appearance::radius);
          dl->AddRect(ba, bb, RED,appearance::radius);
          text(dl, f_small, ImVec2(ba.x + 10 * S, (ba.y + bb.y) * 0.5f - f_small->FontSize * 0.5f), TEXT, label);
          title_end = ba.x - 8 * S;
        }
        dl->PushClipRect(a, ImVec2(std::max(a.x, title_end), b.y), true);
        text(dl, f_bold, ImVec2(a.x + pad, (a.y + b.y) * 0.5f - f_bold->FontSize * 0.5f), RED_TEXT, upper(v.title));
        dl->PopClipRect();
      }

      // Rows and footer
      static ScrollState main_scroll;
      const float help_w = std::max(1.f,w-nav_w-2*pad);
      const float top = body_top + 42*S;
      const auto footer = measure_footer(v,help_w,o.y+h-top);
      const float bottom = o.y+h-footer.height();
      const char* hovered_tip = "";
      static unsigned last_reveal = 0;
      if (last_reveal != v.reveal_epoch) {
        last_reveal = v.reveal_epoch;
        main_scroll.last_cursor = -1;  // reveal even the row we had before searching
      }
      draw_rows(dl, v.rows, v.nav_focus ? -1 : v.cursor, v.title, px, o.x + w - 1, top, bottom, main_scroll,
                [&v](MenuClick c) { send(v, c); }, &hovered_tip, &v);
      if (v.searching && v.rows.empty())
        text(dl, f_body, {px + pad, top + 12 * S}, MUTED, "No settings match your search.");
      const float lx = px + pad;
      static bool mouse_led = false;
      static int led_page = -1, led_cursor = -1, led_nav = -1;
      const ImGuiIO& hio = ImGui::GetIO();
      if (hio.MouseDelta.x != 0.0f || hio.MouseDelta.y != 0.0f || hio.MouseWheel != 0.0f) mouse_led = true;
      if (led_page != v.page || led_cursor != v.cursor || led_nav != v.nav) {
        mouse_led = false;
        led_page = v.page; led_cursor = v.cursor; led_nav = v.nav;
      }
      const bool row_selected = !v.nav_focus && v.cursor >= 0 && v.cursor < static_cast<int>(v.rows.size());
      const char* current_help = mouse_led && hovered_tip[0] ? hovered_tip
                       : row_selected && v.rows[static_cast<size_t>(v.cursor)].help()[0] ? v.rows[static_cast<size_t>(v.cursor)].help()
                       : v.page_tip;
      static std::string last_help;
      if (!mouse_led || !ImGui::IsMouseHoveringRect({lx,bottom},{o.x+w-pad,o.y+h}) || last_help.empty())
        last_help = current_help;
      const char* help = last_help.c_str();
      if (help[0] || !v.status.empty()) dl->AddLine(ImVec2(lx, bottom + 2 * S), ImVec2(o.x + w - pad, bottom + 2 * S), DIVIDER);
      draw_note(dl,"help",help,{lx,bottom+6*S},help_w,footer.help,LABEL);
      draw_note(dl,"status",v.status.c_str(),{lx,o.y+h-footer.status-6*S},help_w,footer.status,MUTED);
    }
    end_window();

    for (const auto& pv : v.panels) draw_panel(pv, v);
    draw_picker(v);
    draw_preset_dialog(v);
  }
