  // ---- Timeline window: rewind, set point, play / pause, step, record ---------
  std::atomic<bool> g_timeline_visible{false};  // mouse goes to ImGui while it's up
  double g_copy_ms = 0;

  bool icon_button(ImDrawList* dl, const char* id, ImVec2 a, ImVec2 b, bool active, bool enabled,
                   const char* tip, const std::function<void(ImVec2, ImU32)>& icon) {
    const bool hit = clicked_rect(id, a, b) && enabled;
    const bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(a, b, active ? RED : (hov && enabled ? (appearance::active ? FOCUS : RGBA(40, 47, 68)) : CHIP));
    icon(ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f), !enabled ? DIM : (active ? ON_ACCENT : hov ? TEXT : LABEL));
    if (hov) ImGui::SetTooltip("%s", tip);
    return hit;
  }

  void draw_timeline(const MenuView& v) {
    use(E_TIMELINE);
    if (!v.timeline_on || v.mode == 0) { g_timeline_visible = false; return; }
    g_timeline_visible = true;
    ImGuiIO& io = ImGui::GetIO();
    const ImU32 timeline_bg = appearance::background(v.timeline_bg);
    const ImVec2 initial((tight ? 500 : 540) * S, (tight ? 376 : 420) * S);
    Frame f = begin_window("Timeline##sl_timeline", "Timeline",
                           ImVec2((io.DisplaySize.x - initial.x) * 0.5f, io.DisplaySize.y - initial.y - 40*S),
                           initial, ImVec2((v.seek_shown ? 470 : 380) * S, (HEAD + (v.seek_shown ? 124 : 92)) * S), true,
                           timeline_bg, false, nullptr, v.timeline_title - 1, v.timeline_panel - 1);
    if (f.closed) ModMenu::instance().click(MenuClick{MenuClick::Type::TlShow, 0, 0});
    if (!f.collapsed) {
      ImDrawList* dl = f.dl;
      const float pad = PAD * S, bw = 38 * S, bh = 30 * S, gap = 4 * S;
      float x = f.o.x + pad;
      const float y = f.o.y + f.head + 10 * S;
      const float r = 7 * S;
      auto next = [&](float w) { const ImVec2 a(x, y); x += w + gap; return std::make_pair(a, ImVec2(a.x + w, a.y + bh)); };

      auto keyed = [](const char* what, int a) {  // Labels like "Rewind (F9)", with the key bound now
        const std::wstring k = binds::key[a] ? binds::keyName(binds::key[a]) : binds::pad[a] ? binds::padName(binds::pad[a]) : std::wstring();
        if (k.empty()) return std::string(what);
        char k8[48]{};
        WideCharToMultiByte(CP_UTF8, 0, k.c_str(), -1, k8, sizeof(k8) - 1, nullptr, nullptr);
        return std::string(what) + " (" + k8 + ")";
      };
      const std::string rw_tip = keyed("Rewind", binds::LOAD), sp_tip = keyed("Set rewind point", binds::SAVE);
      auto [ra, rb] = next(bw);   // rewind: bar + two triangles
      if (icon_button(dl, "rw", ra, rb, false, true, rw_tip.c_str(), [&](ImVec2 c, ImU32 col) {
            dl->AddRectFilled(ImVec2(c.x - r - 2 * S, c.y - r), ImVec2(c.x - r, c.y + r), col);
            arrow(dl, ImVec2(c.x - 1 * S, c.y), r * 0.8f, false, col);
            arrow(dl, ImVec2(c.x + r - 1 * S, c.y), r * 0.8f, false, col); }))
        ModMenu::instance().click(MenuClick{MenuClick::Type::TlRewind});
      auto [sa, sb] = next(bw);   // set point: flag
      if (icon_button(dl, "sp", sa, sb, false, true, sp_tip.c_str(), [&](ImVec2 c, ImU32 col) {
            dl->AddRectFilled(ImVec2(c.x - r * 0.7f, c.y - r), ImVec2(c.x - r * 0.7f + 2 * S, c.y + r), col);
            dl->AddRectFilled(ImVec2(c.x - r * 0.7f, c.y - r), ImVec2(c.x + r * 0.9f, c.y), col); }))
        ModMenu::instance().click(MenuClick{MenuClick::Type::TlSetPoint});
      auto [pa, pb] = next(bw);   // play / pause
      if (icon_button(dl, "pp", pa, pb, v.paused, true, v.paused ? "Play" : "Pause", [&](ImVec2 c, ImU32 col) {
            if (v.paused) arrow(dl, ImVec2(c.x + 1 * S, c.y), r, true, col);
            else {
              dl->AddRectFilled(ImVec2(c.x - r * 0.7f, c.y - r), ImVec2(c.x - r * 0.2f, c.y + r), col);
              dl->AddRectFilled(ImVec2(c.x + r * 0.2f, c.y - r), ImVec2(c.x + r * 0.7f, c.y + r), col);
            } }))
        ModMenu::instance().click(MenuClick{MenuClick::Type::TlPlay});
      auto [ta, tb] = next(bw);   // step one frame
      if (icon_button(dl, "st", ta, tb, false, v.paused, v.paused ? "Step one frame" : "Pause first to step", [&](ImVec2 c, ImU32 col) {
            arrow(dl, ImVec2(c.x - 2 * S, c.y), r * 0.9f, true, col);
            dl->AddRectFilled(ImVec2(c.x + r * 0.6f, c.y - r), ImVec2(c.x + r * 0.6f + 2 * S, c.y + r), col); }))
        ModMenu::instance().click(MenuClick{MenuClick::Type::TlStep});
      if (v.seek_shown) {
        auto [ba, bb] = next(bw);
        const bool can = v.seek_on && v.paused && v.seek_pos > v.seek_min;
        if (icon_button(dl, "sb", ba, bb, false, can, can ? "Back one frame" : !v.paused ? "Pause first to step back" : "No earlier save to step back to", [&](ImVec2 c, ImU32 col) {
              dl->AddRectFilled(ImVec2(c.x - r * 0.6f - 2 * S, c.y - r), ImVec2(c.x - r * 0.6f, c.y + r), col);
              arrow(dl, ImVec2(c.x + 2 * S, c.y), r * 0.9f, false, col); }))
          ModMenu::instance().click(MenuClick{MenuClick::Type::TlSeek, v.seek_pos - 1, 1});
        int prev_point = -1, next_point = -1;
        if (v.seek_on) {
          const int rel = v.seek_pos - v.seek_origin;
          if (rel > 0) {
            const int p = v.seek_origin + ((rel - 1) / 60) * 60;
            if (p >= v.seek_min && p < v.seek_pos) prev_point = p;
          }
          const int n = (std::min)(v.seek_origin + ((std::max)(rel, 0) / 60 + 1) * 60, v.seek_max);
          if (n > v.seek_pos) next_point = n;
        }
        auto [qa, qb] = next(bw);
        if (icon_button(dl, "pv", qa, qb, false, prev_point >= 0, prev_point >= 0 ? "Previous point (one second marks)" : "No earlier point", [&](ImVec2 c, ImU32 col) {
              arrow(dl, ImVec2(c.x - r * 0.45f, c.y), r * 0.8f, false, col);
              arrow(dl, ImVec2(c.x + r * 0.45f, c.y), r * 0.8f, false, col); }))
          ModMenu::instance().click(MenuClick{MenuClick::Type::TlSeek, prev_point, 0});
        auto [na, nb] = next(bw);
        if (icon_button(dl, "np", na, nb, false, next_point >= 0, next_point >= 0 ? "Next point" : "At the furthest point played", [&](ImVec2 c, ImU32 col) {
              arrow(dl, ImVec2(c.x - r * 0.45f, c.y), r * 0.8f, true, col);
              arrow(dl, ImVec2(c.x + r * 0.45f, c.y), r * 0.8f, true, col); }))
          ModMenu::instance().click(MenuClick{MenuClick::Type::TlSeek, next_point, 0});
      }
      x += 10 * S;
      auto [ca, cb] = next(bw);   // record
      const bool can_rec = v.mode == 2;
      if (icon_button(dl, "rec", ca, cb, v.recording, can_rec,
                      !can_rec ? "Replays only" : v.recording ? "Stop and save" : "Record (40 s max)",
                      [&](ImVec2 c, ImU32 col) {
            if (v.recording) dl->AddRectFilled(ImVec2(c.x - r * 0.75f, c.y - r * 0.75f), ImVec2(c.x + r * 0.75f, c.y + r * 0.75f), col);
            else dl->AddCircleFilled(c, r * 0.85f, can_rec ? RED_TEXT : col); }))
        ModMenu::instance().click(MenuClick{MenuClick::Type::TlRecord});

      // State text, right of the buttons
      std::string state;
      ImU32 state_col = MUTED;
      if (v.recording) {
        char buf[48];
        snprintf(buf, sizeof(buf), "REC  %.1f s / 40 s", v.rec_frames / 60.0);
        state = buf; state_col = RED_TEXT;
      } else if (v.paused) state = "PAUSED";
      text(dl, f_bold, ImVec2(f.o.x + f.w - pad - text_w(f_bold, state), y + (bh - f_bold->FontSize) * 0.5f), state_col, state);

      // 40 second track: fills while recording, ticks every 10 s
      const float tx0 = f.o.x + pad, tx1 = f.o.x + f.w - pad;
      const float ty = y + bh + 12 * S, th = 8 * S;
      if (v.recording) {  // Only while recording
        dl->AddRectFilled(ImVec2(tx0, ty), ImVec2(tx1, ty + th), CHIP);
        const float frac = std::clamp(v.rec_frames / 2400.0f, 0.0f, 1.0f);
        dl->AddRectFilled(ImVec2(tx0, ty), ImVec2(tx0 + (tx1 - tx0) * frac, ty + th), RED);
        for (int s = 0; s <= 40; s += 10) {
          const float tx = tx0 + (tx1 - tx0) * (s / 40.0f);
          dl->AddLine(ImVec2(tx, ty + th), ImVec2(tx, ty + th + 4 * S), DIM);
          const std::string lab = std::to_string(s) + (s == 40 ? " s" : "");
          const float lx = std::clamp(tx - text_w(f_small, lab) * 0.5f, tx0, tx1 - text_w(f_small, lab));
          text(dl, f_small, ImVec2(lx, ty + th + 5 * S), DIM, lab);
        }
      }
      const bool seek_row = v.seek_shown && !v.recording;
      static bool dragging = false;
      static int drag_to = 0;
      if (!seek_row) dragging = false;
      if (seek_row) {
        dl->AddRectFilled(ImVec2(tx0, ty + 2 * S), ImVec2(tx1, ty + 6 * S), CHIP);
        std::string where = "No point to jump to yet in this round";
        if (v.seek_on && v.seek_max > v.seek_min) {
          const float span = static_cast<float>(v.seek_max - v.seek_min);
          auto at = [&](int p) { return tx0 + (tx1 - tx0) * std::clamp((p - v.seek_min) / span, 0.0f, 1.0f); };
          const int first_point = v.seek_origin + (((std::max)(v.seek_min - v.seek_origin, 0) + 59) / 60) * 60;
          auto snap = [&](int p) {
            int q = v.seek_origin + (((std::max)(p - v.seek_origin, 0) + 30) / 60) * 60;
            if (q < v.seek_min) q = first_point;
            if (q > v.seek_max || v.seek_max - p <= 30) q = v.seek_max;
            return q;
          };
          const int count = first_point <= v.seek_max ? (v.seek_max - first_point) / 60 + 1 : 0;
          const int every = count > 0 && (tx1 - tx0) / static_cast<float>(count) < 3.0f * S ? 2 : 1;
          for (int p = first_point; p <= v.seek_max; p += 60) {
            if (((p - v.seek_origin) / 60) % every) continue;
            bool clean = false;
            for (int c : v.seek_calm)
              if (c < p && p - c <= 600) { clean = true; break; }
            const float x = at(p);
            dl->AddRectFilled(ImVec2(x - 0.5f * S, ty - 1 * S), ImVec2(x + 0.5f * S, ty + 9 * S), clean ? MUTED : RED);
          }
          ImGui::SetCursorScreenPos(ImVec2(tx0, ty - 3 * S));
          ImGui::InvisibleButton("tl_seek", ImVec2((std::max)(tx1 - tx0, 1.0f), 14 * S));
          if (ImGui::IsItemHovered() && !ImGui::IsItemActive())
            ImGui::SetTooltip("Click or drag to a mark: the replay jumps there and stays paused.\nMarks are one second apart. A coloured mark has no calm moment in the 10 s before it: effects may look wrong there.");
          if (ImGui::IsItemActive()) {
            const float t = std::clamp((io.MousePos.x - tx0) / (std::max)(tx1 - tx0, 1.0f), 0.0f, 1.0f);
            drag_to = snap(v.seek_min + static_cast<int>(t * span + 0.5f));
            dragging = true;
          } else if (dragging) {
            dragging = false;
            ModMenu::instance().click(MenuClick{MenuClick::Type::TlSeek, drag_to, 0});
          }
          const int shown = dragging ? drag_to : std::clamp(v.seek_pos, v.seek_min, v.seek_max);
          const float hx = at(shown);
          dl->AddRectFilled(ImVec2(tx0, ty + 2 * S), ImVec2(hx, ty + 6 * S), RED);
          dl->AddRectFilled(ImVec2(hx - 2 * S, ty - 3 * S), ImVec2(hx + 2 * S, ty + 11 * S), TEXT);
          char buf[96];
          if (shown >= v.seek_max) snprintf(buf, sizeof(buf), "At the furthest point played (%.0f s kept)", span / 60.0f);
          else snprintf(buf, sizeof(buf), "%.1f s back (of %.0f s kept)", (v.seek_max - shown) / 60.0f, span / 60.0f);
          where = buf;
        } else {
          dragging = false;
        }
        text(dl, f_small, ImVec2(tx0, ty + 13 * S), DIM, where);
      }
      // Last message (saved file, errors)
      const float sy = v.recording ? ty + th + 5 * S + f_small->FontSize + 4 * S : seek_row ? ty + 13 * S + f_small->FontSize + 4 * S : ty;
      const float room_h=std::max(0.f,f.o.y+f.h-sy-60*S);
      const float status_h=std::max(f_small->FontSize,std::min({3*f_small->FontSize,room_h,
        wrap_height(f_small,v.rec_status.c_str(),tx1-tx0)}));
      if (!v.rec_status.empty() && sy + status_h < f.o.y + f.h)
        draw_note(dl,"##rec_status",v.rec_status.c_str(),{tx0,sy},tx1-tx0,status_h,MUTED);

      // Replay capture has its own start/stop button. Training also has
      // recording profiles and streams. Indices follow the Recordings page.
      static constexpr int kShown[] = {0, 1, 2, 3, 4, 5, 6, 7, 8};
      std::vector<MenuRowView> rows;
      std::vector<int> index;
      for (int k : kShown)
        if (k < static_cast<int>(v.rec_rows.size()) && (v.mode==1 || (k!=0 && k!=6 && k!=7))) {
          rows.push_back(v.rec_rows[k]); index.push_back(k);
        }
      const float rows_top = sy + status_h + 8 * S;
      if (!rows.empty() && rows_top < f.o.y + f.h - 8 * S) {
        dl->AddLine(ImVec2(f.o.x + pad, rows_top - 3 * S), ImVec2(f.o.x + f.w - pad, rows_top - 3 * S), DIVIDER);
        static ScrollState tl_scroll;
        const int rec_page = 9;  // MenuPage::Recordings
        const char* unshown_tip = "";
        draw_rows(dl, rows, -1, "timeline", f.o.x, f.o.x + f.w, rows_top, f.o.y + f.h - 6 * S, tl_scroll,
                  [&index, rec_page](MenuClick c) {
                    if (c.a < 0 || c.a >= static_cast<int>(index.size())) return;
                    c.a = index[c.a] + 1;  // + Back row
                    c.page = rec_page;
                    ModMenu::instance().click(c);
                  }, v.showing ? nullptr : &unshown_tip);
      }
    }
    end_window();
  }

  // ---- Appearance -------------------------------------------------------------
  unsigned preview_rgb = 0;  // custom color being dragged in the picker (0 = none)
  int picker_theme = -1;

  void apply_theme(const MenuView& v) {
    if (v.theme != picker_theme) preview_rgb = 0;
    const unsigned rgb = preview_rgb ? preview_rgb : v.accent_rgb;
    const int r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    auto mix = [](int c, float t) { return static_cast<int>(c + (255 - c) * t); };
    RED = RGBA(r, g, b);
    RED_TEXT = RGBA(mix(r, 0.25f), mix(g, 0.25f), mix(b, 0.25f));
    RED_LINE = RGBA(mix(r, 0.25f), mix(g, 0.25f), mix(b, 0.25f), 153);
    CURSOR = RGBA(r, g, b, 38);
    FOCUS = RGBA(r, g, b, 72);
    const float lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    ON_ACCENT = lum > 160 ? RGBA(12, 14, 20) : RGBA(232, 234, 240);
    opacity = std::clamp(v.opacity, 0.3f, 1.0f);
    auto a = [](float base) { return static_cast<int>(std::clamp(base * opacity / 0.94f, 0.0f, 255.0f)); };
    PANEL = RGBA(4, 6, 14, a(240));
    NAV_BG = RGBA(9, 11, 20, a(250));
    SECTION = RGBA(18, 26, 44, a(235));
    // The meters' and the frame bar's backgrounds, each with its own opacity setting.
    OVERLAY_BG = RGBA(4, 6, 14, static_cast<int>(std::clamp(v.overlay_bg, 0.0f, 1.0f) * 255.0f));
    DAMAGE_BG = RGBA(4, 6, 14, static_cast<int>(std::clamp(v.damage_bg, 0.0f, 1.0f) * 255.0f));
    NOTE_BG = RGBA(4, 6, 14, static_cast<int>(std::clamp(v.note_bg, 0.0f, 1.0f) * 255.0f));
    BAR_BG = RGBA(4, 6, 14, static_cast<int>(std::clamp(v.bar_bg, 0.0f, 1.0f) * 255.0f));
    appearance::apply(v,preview_rgb!=0);
  }

  // Custom accent color picker, opened from Appearance > Custom color.
  void draw_picker(const MenuView& v) {
    static int seen_seq = -1;
    static bool open = false;
    static float col[3] = {1, 0, 0};
    if (seen_seq < 0) seen_seq = v.picker_seq;
    if (v.picker_seq != seen_seq) {
      seen_seq = v.picker_seq;
      picker_theme = v.theme;
      open = true;
      col[0] = ((v.custom_rgb >> 16) & 0xFF) / 255.0f;
      col[1] = ((v.custom_rgb >> 8) & 0xFF) / 255.0f;
      col[2] = (v.custom_rgb & 0xFF) / 255.0f;
    }
    if (picker_theme != v.theme) open = false;
    if (!open) { preview_rgb = 0; return; }
    ImGuiIO& io = ImGui::GetIO();
    Frame f = begin_window("Accent color##sl_picker", "Accent color",
                           ImVec2(io.DisplaySize.x * 0.5f - 160 * S, io.DisplaySize.y * 0.3f),
                           ImVec2(320 * S, (HEAD + 300) * S), ImVec2(220 * S, (HEAD + 180) * S), true);
    if (f.closed) open = false;
    if (!f.collapsed) {
      ImGui::SetCursorScreenPos(ImVec2(f.o.x + 12 * S, f.o.y + f.head + 10 * S));
      ImGui::PushItemWidth(f.w - 24 * S);
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6 * S, 6 * S));
      ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6 * S, 4 * S));
      ImGui::PushFont(f_small);
      ImGui::ColorPicker3("##accent", col, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview |
                                            ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_PickerHueBar);
      const unsigned rgb = (static_cast<unsigned>(col[0] * 255 + 0.5f) << 16) |
                           (static_cast<unsigned>(col[1] * 255 + 0.5f) << 8) | static_cast<unsigned>(col[2] * 255 + 0.5f);
      preview_rgb = rgb | 0x1000000u;  // marker outside RGB also allows a pure black preview
      if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && rgb != v.custom_rgb)  // save once the drag ends
        ModMenu::instance().click(MenuClick{MenuClick::Type::SetColor, static_cast<int>(rgb), picker_theme});
      ImGui::PopFont();
      ImGui::PopStyleVar(2);
      ImGui::PopItemWidth();
    }
    end_window();
    if (!open) preview_rgb = 0;
  }

  // bar >= 0 adds a draining bar under the text (1 = full).
  void draw_status_message(const char* label, int row, float bar = -1.0f) {
    ImFont* font = f_title ? f_title : ImGui::GetFont();
    const float size = 30.0f * S;
    const ImVec2 text = font->CalcTextSizeA(size, FLT_MAX, 0.0f, label);
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const ImVec2 pos(screen.x * 0.5f - text.x * 0.5f, screen.y * 0.25f + row * 72.0f * S);
    const float pad = 14.0f * S;
    auto* dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(ImVec2(pos.x - pad, pos.y - pad),
                      ImVec2(pos.x + text.x + pad, pos.y + text.y + pad), NOTE_BG);
    dl->AddText(font, size, pos, TEXT, label);
    if (bar >= 0.0f) {
      const float y = pos.y + text.y + pad - 6.0f * S;
      const float x0 = pos.x - pad, x1 = pos.x + text.x + pad;
      dl->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + 6.0f * S), BAR_BG);
      dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + (x1 - x0) * bar, y + 6.0f * S), RED);
    }
  }

  // Takeover state in one line, in its own window: dragged while the menu is open,
  // and the place is kept like the other windows. Starts above P1's health bar.
  void draw_status_line(const ReplayManager::Status& s, bool interactive) {
    std::string t;
    auto add = [&t](const std::string& part) { t += (t.empty() ? "" : "  \xC2\xB7  ") + part; };
    if (!s.replay) {
      const auto progress=recordings::mixProgressText();
      if(!progress.empty())add(progress);
    }
    if (s.rewindPoint) add(s.rewindStale ? "Rewind point is from another stage area" : "Rewind point set");
    char buf[64];
    if (s.assist == 1) { snprintf(buf, sizeof(buf), "Assist %.1f s", std::max(0.0f, s.assistLeftSeconds)); add(buf); }
    else if (s.assist == 2) add("Assist: Active");
    else if (s.assistSeconds > 0.0) { snprintf(buf, sizeof(buf), "Assist %.1f s", s.assistSeconds); add(buf); }
    if (s.takeover) { snprintf(buf, sizeof(buf), "Takeover: P%d", s.takeover); add(buf); }
    if (t.empty()) t = s.replay ? "Replay" : "Training";  // Nothing else to say, but keep a line to see and drag

    // Its own font at twice the normal size, so it stays sharp when made bigger.
    ImFont* font = f_status ? f_status : ImGui::GetFont();
    const float size = font->FontSize * 0.5f * std::clamp(ModMenu::instance().statusLineSize(), 0.5f, 2.0f);
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    static int placed_gen = -1;  // "Reset all window positions" puts it back too
    ImGui::SetNextWindowPos(ImVec2(screen.x * (340.0f / 1920.0f), screen.y * (66.0f / 1080.0f)),
                            placed_gen != g_layout_gen && placed_gen != -1 ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
    placed_gen = g_layout_gen;
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;
    if (!interactive) flags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs;
    // Black at the chosen opacity. While the menu is open it never goes fully clear,
    // so there is something to grab.
    float bg = std::clamp(ModMenu::instance().statusLineOpacity(), 0.0f, 1.0f);
    if (interactive) bg = std::max(bg, 0.3f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(size * 0.25f, size * 0.12f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, bg));
    if (ImGui::Begin("Status##sl_status", nullptr, flags)) {
      const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, t.c_str());
      text_outlined(ImGui::GetWindowDrawList(), font, ImGui::GetCursorScreenPos(), RGBA(232,234,240), t, size);
      ImGui::Dummy(extent);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
  }

  bool draw_note(int row) {
    if (GetTickCount64() - g_note_ms.load() >= 5000) return false;
    std::string said;
    { std::lock_guard<std::mutex> lk(g_note_m); said = g_note; }
    if (said.size() > 150) said = said.substr(0, 147) + "...";
    if (said.empty()) return false;
    draw_status_message(said.c_str(), row);
    return true;
  }

  void draw_replay_status(const MenuView& v) {
    int row = 0;
    const auto& rs = v.replay;
    const bool status_line = ModMenu::instance().statusLineEnabled();
    if (status_line) draw_status_line(rs, v.showing);
    // The finder has inline key hints. Avoid covering the menu with a second prompt.
    const bool finding = v.showing && (v.searching || (settings_input_id && ImGui::GetActiveID() == settings_input_id));
    if (ImGui::GetIO().WantTextInput && !finding && !ModMenu::instance().fileWindowOpen() && !ImGui::IsPopupOpen("Keybind presets##sl_keybinds")) draw_status_message("Press Enter or Esc to finish typing", row++);
    if (GetTickCount64() - g_online_note_ms.load() < 3000) {
      const std::wstring ok = binds::key[binds::ONLINE_VERSION] ? binds::keyName(binds::key[binds::ONLINE_VERSION]) : std::wstring(L"The key");
      char ok8[48]{}, note[128];
      WideCharToMultiByte(CP_UTF8, 0, ok.c_str(), -1, ok8, sizeof(ok8) - 1, nullptr, nullptr);
      snprintf(note, sizeof(note), "%s opens the Online window outside training and replays", ok8);
      draw_status_message(note, row++);
    }
    if (draw_note(row)) row++;
    if (rs.prompt) {
      char q[96], keys[128];
      if (!rs.promptStop) snprintf(q, sizeof(q), "Take over P%d?", rs.prompt);
      else if (rs.promptRewinds) snprintf(q, sizeof(q), "Stop P%d and rewind?", rs.prompt);
      else snprintf(q, sizeof(q), "Stop taking over P%d?", rs.prompt);
      const int a = rs.prompt == 1 ? binds::TAKEOVER_P1 : binds::TAKEOVER_P2;
      const std::wstring key = binds::key[a] ? binds::keyName(binds::key[a]) : binds::padName(binds::pad[a]);
      char key8[48]{};
      WideCharToMultiByte(CP_UTF8, 0, key.c_str(), -1, key8, sizeof(key8) - 1, nullptr, nullptr);
      snprintf(keys, sizeof(keys), "%s Yes \xC2\xB7 Esc No \xC2\xB7 Pad Right / Left", key8);
      draw_status_message(q, row++);
      draw_status_message(keys, row++);
    }
    if (v.takeover_player && !status_line) {
      char label[32];
      snprintf(label, sizeof(label), "Takeover: P%d", *v.takeover_player);
      draw_status_message(label, row++);
    }
    if (rs.assist == 1 && !status_line) draw_status_message("Replay Assist: Standby", row++, rs.assistFraction);  // Otherwise it's on the status line
    else if (rs.assist == 2 && !status_line) draw_status_message("Replay Assist: Active", row++);
    if (rs.rewindLeftSeconds > 0.0f) {
      char label[64];
      snprintf(label, sizeof(label), "Playback in %.1f s", rs.rewindLeftSeconds);
      draw_status_message(label, row++, rs.rewindFraction);
    }
    if (ModMenu::instance().isRewindPointNotificationVisible() && !status_line)  // Otherwise "Rewind point set" shows on the status line
      draw_status_message("Rewind point created", row++);
  }
