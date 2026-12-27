  // ---- Frame bar window ------------------------------------------------------
  std::mutex b_mutex;
  imgui_overlay::FrameBarView b_view;
  std::string b_info[2];
  unsigned long long b_time = 0;
  ImVec4 bar_rect(0, 0, 0, 0);   // x, y, w, h of the frame bar window this frame
  int bar_frame = -1;            // ImGui frame the bar was drawn on

  void draw_framebar(bool interactive, bool hide_decorations, int title_mode, int panel_mode, bool centered) {
    use(E_BAR);
    imgui_overlay::FrameBarView fb;
    std::string info[2];
    {
      std::lock_guard<std::mutex> lock(b_mutex);
      if (GetTickCount64() - b_time > 1000) return;  // bar off, or a loading screen
      fb = b_view;
      info[0] = b_info[0]; info[1] = b_info[1];
    }
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 def_size((tight ? 1560 : 1660) * S, (tight ? 144 : 150) * S);
    const float lh = f_framebar_stats->FontSize + 4 * S;
    const float min_h = HEAD * S + 2 * lh + (fb.inputs ? 220 : 60) * S;
    {
      static bool had_inputs = false, synced = false;
      WinState& bws = g_win[kBarWin];
      const ImGuiWindow* bw = ImGui::FindWindowByName(kBarWin);
      if (!synced) { synced = true; had_inputs = fb.inputs; g_bar_seen_gen = g_layout_gen; }
      if (g_bar_seen_gen != g_layout_gen) {
        g_bar_seen_gen = g_layout_gen;
        if (fb.inputs) { g_bar_off_h = def_size.y; g_bar_on_base = std::max(def_size.y, min_h); }
      }
      if (bw) {
        const bool folded = bws.collapsed && bws.open_h > 0;
        const float h = folded ? bws.open_h : bw->SizeFull.y;
        const bool just_applied = ImGui::GetTime() - g_lay_applied_time < 0.5;
        if (fb.inputs && !had_inputs) {
          if (!just_applied || g_bar_off_h <= 0.0f) {
            if (g_bar_off_h <= 0.0f) g_bar_off_h = h;
            g_bar_on_base = std::max(g_bar_off_h, min_h);
          }
        } else if (!fb.inputs && had_inputs) {
          if (g_bar_off_h > 0.0f) {
            const float extra = g_bar_on_base > 0.0f && h > g_bar_on_base + 1.0f ? h - g_bar_on_base : 0.0f;
            const float back = std::max(g_bar_off_h + extra, min_h);
            if (h > back) {
              if (folded) bws.open_h = back;
              else if (!bws.collapsed) ImGui::SetNextWindowSize(ImVec2(bw->SizeFull.x, back), ImGuiCond_Always);
            }
          }
        } else if (!fb.inputs && !just_applied && !(bws.collapsed && !folded) && h >= min_h - 1.0f) {
          g_bar_off_h = h;
        }
      }
      had_inputs = fb.inputs;
    }
    const char* id = kBarWin;
    static bool held = false;
    const ImGuiWindow* win = ImGui::FindWindowByName(id);
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && win && ImGui::GetCurrentContext()->HoveredWindow == win) held = true;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) held = false;
    // Like snapped meters, wait for the drag/resize to finish. The pivot uses
    // the current width, while Y stays at the height chosen by the user.
    if (centered && !held && win && g_win[id].gen == g_layout_gen)
      ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, win->Pos.y), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    Frame f = begin_window(id, "Frame bar",
                           ImVec2(io.DisplaySize.x * 0.5f - def_size.x * 0.5f, io.DisplaySize.y * 0.8f - def_size.y * 0.5f),
                           def_size, ImVec2(360 * S, min_h), interactive, BAR_BG, hide_decorations, f_bar_title, title_mode, panel_mode);
    if (f.closed) ModMenu::instance().click(MenuClick{MenuClick::Type::BarWindow, 0, 0});
    bar_rect = ImVec4(f.o.x, f.o.y, f.w, f.h);
    bar_frame = ImGui::GetFrameCount();
    if (!f.collapsed) {
      ImDrawList* dl = f.dl;
      const float pad = 10 * S, gap = 4 * S;
      const float x0 = f.o.x + pad, x1 = f.o.x + f.w - pad;
      float y = f.o.y + f.head + 3 * S;
      // Each shown side: its stats line, its bar and, if on, an input row with three
      // lanes (direction, buttons, macro) sharing the height with the bars.
      const int nbars = int(fb.show[0]) + int(fb.show[1]);
      const int nin = int(fb.show_inputs[0]) + int(fb.show_inputs[1]);
      const float br_h = fb.compact ? f_framebar_stats->FontSize + 8 * S : 0.0f;  // compact: a row's brackets
      const float avail = std::max(0.0f, f.o.y + f.h - 4 * S - y - nbars * (lh + br_h) - (nbars > 1 ? gap : 0.0f));
      const float in_h = nin ? std::min((x1 - x0) / 120.0f * 8.0f, avail * (nin > 1 ? 0.35f : 0.5f)) : 0.0f;
      const float bar_h = std::max((avail - nin * (in_h + gap)) / static_cast<float>(std::max(nbars, 1)), 6 * S);
      // Like the HUD bar, fit 120 cells plus a trailing gap into the background.
      // Keep enough space for the delimiter and crossup markers at either edge.
      const float desired_sp = std::max((x1 - x0) * (4.0f / (120 * 24.0f + 4.0f)), std::max(1.5f * S, 1.0f));
      const float sp = std::min(desired_sp, (x1 - x0) / (120 * 2.0f + 1.0f));
      const float cell = (x1 - x0 - sp) / 120.0f;
      const float seg_w = cell - sp;
      // Folds occupy two fixed grid positions on both rows. Their width includes
      // the internal spacing, so recording a fold never rescales earlier cells.
      float xs[121];
      for (int i = 0; i <= 120; i++) xs[i] = x0 + i * cell;
      auto columns = [&](int i) { return std::max(int(fb.rows[0][i].columns), int(fb.rows[1][i].columns)); };
      auto right = [&](int i) { return xs[i + columns(i)]; };
      auto segw = [&](int i) { return right(i) - xs[i] - sp; };
      const float vsp = bar_h * (4.0f / 44.0f);
      auto stats = [&](const std::string& s, float ty) {
        const float outline = std::max(S, 1.0f);
        dl->PushClipRect(ImVec2(x0 - outline, ty - outline), ImVec2(x1 + outline, ty + lh + outline), true);
        text_outlined(dl, f_framebar_stats, ImVec2(x0, ty), TEXT, s);
        dl->PopClipRect();
      };
      auto bar = [&](int row, float top) {
        dl->AddRectFilled(ImVec2(x0, top), ImVec2(x1, top + bar_h), fb.bg);
        const float sy = top + vsp, sh = bar_h - 2 * vsp, bt = std::min(sp, std::max(1.5f * S, 1.0f));
        // One block: a stretch has its cells joined, all but its last few (as many as
        // were set when it began). A stretch ends at a segment end or an empty cell; one
        // that runs past the right end goes on at the left, so that part is all block.
        bool join[120] = {};
        if (fb.blocks) {
          for (int s = 0; s < 120;) {
            if (!fb.rows[row][s].on) { s++; continue; }
            int e = s;
            while (!(fb.rows[row][e].mods & 4) && e + columns(e) < 120 && fb.rows[row][e + columns(e)].on) e += columns(e);
            const bool wraps = e + columns(e) == 120 && !(fb.rows[row][e].mods & 4) && fb.rows[row][0].on;
            for (int j = s; j < (wraps ? e : e - fb.rows[row][e].keep); j += columns(j)) join[j] = true;
            s = e + columns(e);
          }
          // Where the other side gets free while this one is still stuck, the block keeps
          // a border: the frames from there on are the other side's window to act (a
          // punish, or the advantage), with their own count.
          const auto& other = fb.rows[1 - row];
          for (int j = 0; j < 120; j++) {
            const int n = (j + columns(j)) % 120;
            if (join[j] && !fb.rows[row][j].free && (other[j].mods & 4) && other[n].on && other[n].free) join[j] = false;
          }
        }
        for (int i = 0; i < 120; i++) {
          const auto& c = fb.rows[row][i];
          if (!c.on) continue;
          const float left = xs[i] + sp, seg_w = segw(i);
          if (c.mods & 2) dl->AddRectFilled(ImVec2(left - bt, sy - bt), ImVec2(left + seg_w + bt, sy + sh + bt), fb.bg);
          dl->AddRectFilled(ImVec2(left, sy), ImVec2(left + seg_w, sy + sh), c.color);
          if (join[i]) dl->AddRectFilled(ImVec2(left + seg_w, sy), ImVec2(right(i) + sp, sy + sh), c.color);
          if (c.under) {
            const float uh = std::max(2.0f, sh * 0.2f);
            dl->AddRectFilled(ImVec2(left, sy + sh - uh), ImVec2(join[i] ? right(i) + sp : left + seg_w, sy + sh), c.under);
          }
          if (fb.perfect && (c.mods & 0x20)) {
            // White outline, and a white cap on top with a black star.
            dl->AddRect(ImVec2(left - bt * 0.5f, sy - bt * 0.5f), ImVec2(left + seg_w + bt * 0.5f, sy + sh + bt * 0.5f), RGBA(255, 255, 255), 0, 0, bt);
            const float ch = std::min(seg_w, sh * 0.45f), r = ch * 0.42f;
            dl->AddRectFilled(ImVec2(left, sy), ImVec2(left + seg_w, sy + ch), RGBA(255, 255, 255));
            ImVec2 p[10];
            for (int k = 0; k < 10; k++) {
              const float a = -IM_PI / 2 + k * IM_PI / 5, rr = (k & 1) ? r * 0.4f : r;
              p[k] = ImVec2(left + seg_w * 0.5f + std::cos(a) * rr, sy + ch * 0.5f + std::sin(a) * rr);
            }
            dl->AddConcavePolyFilled(p, 10, RGBA(0, 0, 0));
          }
          if (fb.hits && (c.mods & 0x40)) {
            // Where the move connected: a white notch at the top of that active cell.
            const float hw = seg_w * 0.45f, th = std::min(hw * 1.4f, sh * 0.4f);
            dl->AddTriangleFilled(ImVec2(left + seg_w * 0.5f - hw, sy), ImVec2(left + seg_w * 0.5f + hw, sy),
                                  ImVec2(left + seg_w * 0.5f, sy + th), RGBA(255, 255, 255));
          }
          if (fb.delim && (c.mods & 4)) dl->AddRectFilled(ImVec2(left + seg_w, sy - bt), ImVec2(left + seg_w + bt, sy + sh + bt), RGBA(255, 255, 255));
          if (fb.cancels && (c.mods & 1)) dl->AddRectFilled(ImVec2(left, sy + sh * 2 / 3), ImVec2(left + seg_w, sy + sh), RGBA(255, 255, 255));
          if (fb.crossups && (c.mods & 8)) dl->AddRectFilled(ImVec2(left + seg_w - bt, sy - bt), ImVec2(left + seg_w + bt, sy + sh + bt), RED);
        }
        if (fb.compact) {
          // Folded compact mode: one number per cell at most. A folded cell shows how many
          // frames it holds (not in stun: only where stun ends matters, and its bracket
          // says that); a stretch in one cell shows its length; a stretch over several
          // cells gets a bracket beside the bar with its length, P1's above, P2's below.
          // In green, a punish window: how long this side was free while the other was
          // still recovering. Gaps keep their yellow count.
          const auto& me = fb.rows[row];
          const auto& other = fb.rows[1 - row];
          auto free_vs_recovery = [&](int i) { return me[i].on && other[i].on && me[i].free && other[i].recovering; };
          int window[120] = {};  // on a punish window's last cell: its length
          for (int i = 0, n = 0; i < 120; i += columns(i)) {
            n = free_vs_recovery(i) ? n + me[i].frames : 0;
            if (n && (i + columns(i) == 120 || !free_vs_recovery(i + columns(i)))) window[i] = n;
          }
          // Numbers go where they don't touch another one: the punish windows and gaps
          // first, then single-cell stretches, then folded counts. One with no room is left
          // out (narrow cells side by side would pile them up).
          struct Num { int i, n, prio; ImU32 col; };
          std::vector<Num> nums;
          auto num = [&](int i, int n, ImU32 col, int prio) { nums.push_back({i, n, prio, col}); };
          struct Label { float x, y; std::string t; };
          std::vector<Label> labels;  // bracket totals, left to right
          auto fits = [&](std::vector<std::pair<float, float>>& taken, float a, float b) {
            for (const auto& [l, r] : taken)
              if (a < r + 3 * S && b + 3 * S > l) return false;
            taken.emplace_back(a, b);
            return true;
          };
          const float bfs = f_framebar_stats->FontSize, line = std::max(1.0f, S * 1.2f), tick = 5 * S;
          for (int s = 0; s < 120;) {
            if (!me[s].on) { s++; continue; }
            int e = s, total = me[s].frames;
            while (!(me[e].mods & 4) && e + columns(e) < 120 && me[e + columns(e)].on) {
              e += columns(e);
              total += me[e].frames;
            }
            for (int i = s; i <= e; i += columns(i)) {
              const auto& c = me[i];
              if (fb.gaps && c.gap > 0) num(i, c.gap, RGBA(255, 214, 0), 2);
              else if (window[i]) num(i, window[i], RGBA(124, 255, 107), 2);
              else if (s == e) { if (total > 2) num(i, total, TEXT, 1); }
              else if (c.frames > 1 && !c.stun) num(i, c.frames, TEXT, 0);
            }
            if (e > s && total > 2) {
              const float bx0 = xs[s] + sp + 1 * S, bx1 = right(e) - 1 * S;
              const std::string t = std::to_string(total);
              const float tx = (bx0 + bx1 - text_w(f_framebar_stats, t)) * 0.5f;
              if (row == 0) {  // above the bar, ticks down
                const float ly = top - 3 * S;
                dl->AddRectFilled(ImVec2(bx0, ly - line), ImVec2(bx1, ly), TEXT);
                dl->AddRectFilled(ImVec2(bx0, ly - line), ImVec2(bx0 + line, ly - line + tick), TEXT);
                dl->AddRectFilled(ImVec2(bx1 - line, ly - line), ImVec2(bx1, ly - line + tick), TEXT);
                labels.push_back({tx, ly - line - bfs - 1 * S, t});
              } else {  // below the bar, ticks up
                const float ly = top + bar_h + 3 * S;
                dl->AddRectFilled(ImVec2(bx0, ly), ImVec2(bx1, ly + line), TEXT);
                dl->AddRectFilled(ImVec2(bx0, ly + line - tick), ImVec2(bx0 + line, ly + line), TEXT);
                dl->AddRectFilled(ImVec2(bx1 - line, ly + line - tick), ImVec2(bx1, ly + line), TEXT);
                labels.push_back({tx, ly + line + 1 * S, t});
              }
            }
            s = e + columns(e);
          }
          std::stable_sort(nums.begin(), nums.end(), [](const Num& a, const Num& b) { return a.prio > b.prio; });
          std::vector<std::pair<float, float>> taken;
          for (const Num& n : nums) {
            // Smaller (down to 65%) where it's wider than its own cell.
            const std::string t = std::to_string(n.n);
            float fs = f_framebar->FontSize, w = text_w(f_framebar, t);
            if (const float room = right(n.i) - xs[n.i]; w > room) {
              fs = std::max(fs * 0.65f, fs * room / w);
              w = f_framebar->CalcTextSizeA(fs, FLT_MAX, 0.0f, t.c_str()).x;
            }
            const float x = right(n.i) - w;
            if (fits(taken, x, x + w)) text_outlined(dl, f_framebar, ImVec2(x, sy + (sh - fs) * 0.5f), n.col, t, fs);
          }
          taken.clear();
          for (const Label& l : labels)
            if (fits(taken, l.x, l.x + text_w(f_framebar_stats, l.t))) text_outlined(dl, f_framebar_stats, ImVec2(l.x, l.y), TEXT, l.t);
        }
        for (int i = 0; i < 120 && !fb.compact; i++) {  // numbers on top of the cells
          const auto& c = fb.rows[row][i];
          if (!c.on) continue;
          // A folded cell's own length, small at its top, so no folded cell is a guess.
          // Not when it holds its whole stretch: the total below says the same.
          const bool own = c.frames > 1 && c.frames != c.trunc;
          if (own) {
            const std::string n = std::to_string(c.frames);
            const float fs = std::min(f_framebar->FontSize * 0.62f, sh * 0.42f);
            const float tw = f_framebar->CalcTextSizeA(fs, FLT_MAX, 0.0f, n.c_str()).x;
            text_outlined(dl, f_framebar, ImVec2(right(i) - tw - sp, sy), RGBA(200, 200, 200), n, fs);
          }
          // Gaps: the free frames between two stuns, in yellow, instead of a count.
          // Otherwise the stretch's total length, at its end; under a cell's own length
          // when it has one.
          const bool gap = fb.gaps && c.gap > 0;
          if (!gap && c.trunc <= 0) continue;
          const std::string n = std::to_string(gap ? c.gap : c.trunc);
          const float fs = own ? std::min(f_framebar->FontSize, sh * 0.58f) : f_framebar->FontSize;
          const float tx = right(i) - f_framebar->CalcTextSizeA(fs, FLT_MAX, 0.0f, n.c_str()).x;
          const float ty = own ? sy + sh - fs : sy + (sh - fs) * 0.5f;
          text_outlined(dl, f_framebar, ImVec2(tx, ty), gap ? RGBA(255, 214, 0) : TEXT, n, fs);
        }
        if (fb.left[row] > 0) {
          // The rest of the stun or recovery, drawn ahead as outlined cells in its color,
          // with a blue line where it ends. The line stays put as the real cells fill in.
          const int n = std::min(fb.left[row], 119);
          const ImU32 col = (fb.rows[row][fb.newest].color & 0x00FFFFFF) | (170u << 24);
          const float th = std::max(1.0f, bt * 0.7f);
          const int last_column = fb.newest + columns(fb.newest) - 1;
          for (int k = 1; k <= n; k++) {
            const int ci = (last_column + k) % 120;
            const float l = xs[ci] + sp, w = seg_w;
            dl->AddRect(ImVec2(l + th * 0.5f, sy + th * 0.5f), ImVec2(l + w - th * 0.5f, sy + sh - th * 0.5f), col, 0, 0, th);
          }
          const int e = (last_column + n) % 120;
          const float lx = xs[e + 1] + sp * 0.5f, lw = std::max(2.0f, bt * 1.5f);
          dl->AddRectFilled(ImVec2(lx - lw * 0.5f, sy - bt * 2), ImVec2(lx + lw * 0.5f, sy + sh + bt * 2), RGBA(120, 200, 255));
          if (fb.both) {
            const std::string a = (fb.adv[row] > 0 ? "+" : "") + std::to_string(fb.adv[row]);
            float tx = lx + lw + sp;
            if (tx + text_w(f_framebar, a) > x1) tx = lx - lw - sp - text_w(f_framebar, a);
            text_outlined(dl, f_framebar, ImVec2(tx, sy + (sh - f_framebar->FontSize) * 0.5f), RGBA(120, 200, 255), a);
          }
        }
      };
      // Input row: arrow for the direction, P K S H D letters (bright = new
      // press, faint = held), and a box for a macro (dash, RC, FD, Respect).
      struct Btn { unsigned short bit; const char* s; ImU32 col; };
      static const Btn BTNS[] = {{0x10, "P", RGBA(232, 90, 168)}, {0x20, "K", RGBA(61, 139, 255)},
                                 {0x40, "S", RGBA(63, 195, 90)},  {0x80, "H", RGBA(232, 70, 60)},
                                 {0x100, "D", RGBA(243, 154, 30)}};
      static const Btn MACROS[] = {{0x400, "\xC2\xBB", RGBA(90, 99, 114)}, {0x800, "R", RGBA(142, 68, 214)},
                                   {0x8000, "F", RGBA(31, 163, 163)}, {0x200, "T", RGBA(184, 134, 43)}};
      static const char* MACRO_NAMES[] = {"Dash", "Roman Cancel", "Faultless Defense", "Respect"};
      auto with_alpha = [](ImU32 c, int a) { return (c & 0x00FFFFFF) | (static_cast<ImU32>(a) << 24); };
      auto inputs = [&](int row, float top) {
        dl->AddRectFilled(ImVec2(x0, top), ImVec2(x1, top + in_h), fb.bg);
        // Three lanes of the same size in every row: direction, buttons, macro.
        // Symbols only on the frame an input starts; while it is held, a thin line
        // carries on. Buttons active on the same frame share the button lane, so only
        // that frame gets smaller letters. The next cells are usually empty, so a
        // symbol may spread into them.
        const float u = in_h / 3.0f;
        const float sym = std::min(u * 0.9f, cell * 2.6f);
        const float fs = std::min(f_input->FontSize, sym * 1.1f);
        const float thin = std::max(1.0f, u * 0.08f);
        float cur_w = seg_w;  // the width of the cell being drawn
        auto hold_line = [&](float left, float ly, ImU32 col) {
          dl->AddRectFilled(ImVec2(left - sp, ly - thin), ImVec2(left + cur_w, ly + thin), col);
        };
        int prev_dir = -1;
        unsigned short prev_macro = 0;
        int hovered = -1;
        for (int i = 0; i < 120; i += columns(i)) {
          const auto& c = fb.rows[row][i];
          if (!c.on || c.dir == 0) {
            prev_dir = -1; prev_macro = 0;
            continue;
          }
          const float seg_w = cur_w = segw(i), left = xs[i] + sp, cx = left + seg_w * 0.5f;
          if (interactive && ImGui::IsMouseHoveringRect(ImVec2(left, top), ImVec2(left + seg_w, top + in_h), false) && over_window()) hovered = i;
          // Direction
          const float ay = top + u * 0.5f;
          if (c.dir != 5 && c.dir == prev_dir) {
            hold_line(left, ay, with_alpha(TEXT, 110));
          } else if (c.dir != 5) {
            const int col = (c.dir - 1) % 3 - 1, rw = (c.dir - 1) / 3 - 1;
            float vx = static_cast<float>(col), vy = static_cast<float>(-rw);
            const float len = std::sqrt(vx * vx + vy * vy); vx /= len; vy /= len;
            const float r = sym * 0.42f;
            const ImVec2 tip(cx + vx * r, ay + vy * r), tail(cx - vx * r, ay - vy * r);
            dl->AddLine(tail, tip, TEXT, std::max(1.0f, sym * 0.12f));
            const float hw = r * 0.6f;
            dl->AddTriangleFilled(tip, ImVec2(tip.x - vx * hw - vy * hw * 0.8f, tip.y - vy * hw + vx * hw * 0.8f),
                                  ImVec2(tip.x - vx * hw + vy * hw * 0.8f, tip.y - vy * hw - vx * hw * 0.8f), TEXT);
          }
          prev_dir = c.dir;
          // Buttons: every active one gets an equal share of the button lane, in P K S H D order
          int n = 0;
          for (const auto& b : BTNS) if ((c.held | c.pressed) & b.bit) n++;
          const float share = u / static_cast<float>(std::max(n, 1));
          const float bfs = std::min(fs, share * 1.1f);
          int slot = 0;
          for (const auto& b : BTNS) {
            if (!((c.held | c.pressed) & b.bit)) continue;
            const float ly = top + u + share * slot++;
            if (c.pressed & b.bit) {
              const float tw = f_input->CalcTextSizeA(bfs, FLT_MAX, 0.0f, b.s).x;
              dl->AddText(f_input, bfs, ImVec2(cx - tw * 0.5f, ly + (share - bfs) * 0.5f), b.col, b.s);
            } else {
              hold_line(left, ly + share * 0.5f, with_alpha(b.col, 150));
            }
          }
          // Macro: a box on the frame it starts, a line while held
          unsigned short macro = 0;
          for (const auto& m : MACROS) {
            if (!((c.held | c.pressed) & m.bit)) continue;
            macro = m.bit;
            const float by = top + in_h - u;
            if ((c.pressed & m.bit) || prev_macro != m.bit) {
              const float bw = std::min(sym, cell * 2.6f - sp);
              dl->AddRectFilled(ImVec2(cx - bw * 0.5f, by + (u - sym) * 0.5f), ImVec2(cx + bw * 0.5f, by + (u + sym) * 0.5f), m.col);
              const float tw = f_input->CalcTextSizeA(fs, FLT_MAX, 0.0f, m.s).x;
              dl->AddText(f_input, fs, ImVec2(cx - tw * 0.5f, by + (u - fs) * 0.5f), RGBA(255, 255, 255), m.s);
            } else {
              hold_line(left, by + u * 0.5f, with_alpha(m.col, 170));
            }
            break;
          }
          prev_macro = macro;
        }
        if (hovered >= 0) {  // details for the cell under the mouse (menu open)
          const auto& c = fb.rows[row][hovered];
          std::string pressed, held;
          auto add = [](std::string& s, const char* t) { if (!s.empty()) s += " + "; s += t; };
          for (const auto& b : BTNS) { if (c.pressed & b.bit) add(pressed, b.s); else if (c.held & b.bit) add(held, b.s); }
          for (int k = 0; k < 4; k++) { if (c.pressed & MACROS[k].bit) add(pressed, MACRO_NAMES[k]); else if (c.held & MACROS[k].bit) add(held, MACRO_NAMES[k]); }
          std::string t = std::string(row == 0 ? "P1" : "P2") + ", direction " + std::to_string(c.dir);
          if (!pressed.empty()) t += "\nPressed: " + pressed;
          if (!held.empty()) t += "\nHeld: " + held;
          if (c.frames > 1) t += "\nCovers " + std::to_string(c.frames) + " frames";
          ImGui::SetTooltip("%s", t.c_str());
        }
      };
      if (fb.show[0]) {
        stats(info[0], y);          y += lh + br_h;
        bar(0, y);                  y += bar_h;
        if (fb.show_inputs[0]) { y += gap; inputs(0, y); y += in_h; }
      }
      if (fb.show[1]) {
        if (fb.show[0]) y += gap;
        bar(1, y);                  y += bar_h + br_h;
        if (fb.show_inputs[1]) { y += gap; inputs(1, y); y += in_h; }
        stats(info[1], y + 1 * S);
      }
    }
    end_window();
  }

  // The meters overlay as its own window. Always on screen while enabled; it can
  // be moved, resized or minimized only while the F5 menu is open.
  // One meters window. Its own scroll, snap and side state, kept by id.
  // Where each of our windows ended up this frame, so another can be pinned to it.
  struct PlacedRect { ImVec4 r; int frame = -1; };
  std::map<std::string, PlacedRect> g_placed;
  const ImVec4* placedThisFrame(const char* id) {
    auto it = g_placed.find(id);
    return it != g_placed.end() && it->second.frame == ImGui::GetFrameCount() ? &it->second.r : nullptr;
  }

  // under: sit right below that window (pinned). fill: take exactly that spot and size.
  void draw_meters_window(const char* id, const char* title, const std::vector<std::string>& lines, ImVec2 def_pos,
                          bool interactive, bool right_side, bool snap, bool hide_decorations, int panel_mode,
                          const ImVec4* under = nullptr, const ImVec4* fill = nullptr, int title_mode = -1, int closes = 0, const ImU32* bg = nullptr) {
    ImGuiIO& io = ImGui::GetIO();
    // Line pitch 1.4x the font size, like the game's own training text (Damage, Combo Damage)
    const float lh = std::max(f_meters->FontSize, f_meters_bold->FontSize) * (tight ? 1.28f : 1.4f);
    const float pad = (tight ? 8 : 12) * S;
    const float def_h = HEAD * S + lh * static_cast<float>(lines.size()) + pad;
    struct State { bool held = false; int last_side = -1; float scroll = 0; };
    static std::map<std::string, State> states;
    State& st = states[id];
    // Snapped: sit right on top of the frame bar, on this window's edge. While the
    // mouse is held on the window (resizing or dragging it), the snap waits, so it
    // doesn't fight the resize; on release it snaps back at the new size.
    {
      ImGuiContext& g = *ImGui::GetCurrentContext();
      const ImGuiWindow* mw = ImGui::FindWindowByName(id);
      if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && mw && g.HoveredWindow == mw) st.held = true;
      if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) st.held = false;
    }
    if (fill) {
      ImGui::SetNextWindowPos(ImVec2(fill->x, fill->y), ImGuiCond_Always);
      ImGui::SetNextWindowSize(ImVec2(fill->z, fill->w), ImGuiCond_Always);
    } else if (under && !st.held) {
      ImGui::SetNextWindowPos(ImVec2(under->x, under->y + under->w + 4 * S), ImGuiCond_Always);
      if (const ImGuiWindow* win = ImGui::FindWindowByName(id))
        ImGui::SetNextWindowSize(ImVec2(under->z, win->Size.y), ImGuiCond_Always);  // same width, own height
    } else if (snap && !st.held && bar_frame == ImGui::GetFrameCount()) {
      if (const ImGuiWindow* win = ImGui::FindWindowByName(id)) {
        const float x = right_side ? bar_rect.x + bar_rect.z - win->Size.x : bar_rect.x;
        ImGui::SetNextWindowPos(ImVec2(x, bar_rect.y - win->Size.y - 4 * S), ImGuiCond_Always);
      }
    }
    // Overlay Side: when it changes, jump to that side of the screen at the same height.
    const int side = right_side ? 1 : 0;
    if (!snap && !under && !fill && st.last_side != -1 && side != st.last_side) {
      if (const ImGuiWindow* win = ImGui::FindWindowByName(id)) {
        const float x = right_side ? io.DisplaySize.x - win->Size.x - 40 * S : 40 * S;
        ImGui::SetNextWindowPos(ImVec2(x, win->Pos.y), ImGuiCond_Always);
      }
    }
    st.last_side = side;
    Frame f = begin_window(id, title, def_pos, ImVec2((tight ? 292 : 300) * S, def_h), ImVec2(200 * S, HEAD * S + lh * 2), interactive,
                           bg ? *bg : OVERLAY_BG, hide_decorations, f_meters_title, title_mode, panel_mode);
    if (f.closed) ModMenu::instance().click(MenuClick{MenuClick::Type::TensionWindow, closes, 0});
    g_placed[id] = PlacedRect{ImVec4(f.o.x, f.o.y, f.w, f.h), ImGui::GetFrameCount()};
    if (!f.collapsed) {
      const float top = f.o.y + f.head + 4 * S, bottom = f.o.y + f.h - 4 * S;
      const float content = lh * static_cast<float>(lines.size());
      const float view_h = std::max(bottom - top, 0.0f);
      const float max_scroll = std::max(0.0f, content - view_h);
      if (interactive && ImGui::IsMouseHoveringRect(ImVec2(f.o.x, top), ImVec2(f.o.x + f.w, bottom), false) && over_window()) st.scroll -= io.MouseWheel * lh;
      st.scroll = std::clamp(st.scroll, 0.0f, max_scroll);
      // Reserve the same space even when the menu is closed, so text stays put.
      const float rx = f.o.x + f.w - pad - (max_scroll > 0 ? 6 * S : 0);
      ImGui::PushClipRect(ImVec2(f.o.x, top), ImVec2(f.o.x + f.w, bottom), true);
      float y = top - st.scroll;
      for (const auto& line : lines) {
        if (line.empty()) { y += lh * 0.35f; continue; }  // a small gap between groups
        const auto cut = line.find(": ");
        const std::string label = cut == std::string::npos ? line : line.substr(0, cut);
        const std::string value = cut == std::string::npos ? std::string() : line.substr(cut + 2);
        const bool hot = value.rfind("STICK", 0) == 0;
        const float vx = rx - text_w(f_meters_bold, value);
        text_outlined(f.dl, f_meters_bold, ImVec2(vx, y + (lh - f_meters_bold->FontSize) * 0.5f), hot ? RED_TEXT : TEXT, value);
        f.dl->PushClipRect(ImVec2(f.o.x, y), ImVec2(std::max(f.o.x, vx - 8 * S), y + lh), true);
        text_outlined(f.dl, f_meters, ImVec2(f.o.x + pad, y + (lh - f_meters->FontSize) * 0.5f), hot ? RED_TEXT : TEXT, label);
        f.dl->PopClipRect();
        y += lh;
      }
      ImGui::PopClipRect();
      if (interactive) draw_scrollbar(f.dl, f.o.x + f.w, top, bottom, content, st.scroll);
    }
    end_window();
  }

  void draw_meters(bool interactive, bool right_side, bool snap, bool hide_decorations, int panel_mode, bool split, bool under_damage,
                   int title_mode) {
    use(E_METERS);
    std::vector<std::string> lines;
    {
      std::lock_guard<std::mutex> lock(t_mutex);
      if (GetTickCount64() - t_time > 1000) return;  // overlay hidden (loading screen, disabled)
      lines = t_lines;
    }
    if (lines.empty()) return;
    ImGuiIO& io = ImGui::GetIO();
    if (!split) {
      draw_meters_window("Meters##sl_tension", "Meters", lines, ImVec2(40 * S, io.DisplaySize.y * 0.40f),
                         interactive, right_side, snap, hide_decorations, panel_mode,
                         under_damage ? placedThisFrame("P1 Damage##sl_damage_p1") : nullptr, nullptr, title_mode);
      return;
    }
    // A window per side, like the game's own 1P and 2P training panels. "P1 "/"P2 "
    // come off each line, since the window title says it; lines for both sides (tension
    // advantage, seen from P1) stay with P1.
    std::vector<std::string> p1, p2;
    for (const auto& l : lines) {
      if (l.rfind("P2 ", 0) == 0) p2.push_back(l.substr(3));
      else p1.push_back(l.rfind("P1 ", 0) == 0 ? l.substr(3) : l);
    }
    if (!p1.empty())
      draw_meters_window("P1 Meters##sl_tension_p1", "P1 Meters", p1, ImVec2(40 * S, io.DisplaySize.y * 0.40f),
                         interactive, false, snap, hide_decorations, panel_mode,
                         under_damage ? placedThisFrame("P1 Damage##sl_damage_p1") : nullptr, nullptr, title_mode);
    if (!p2.empty())
      draw_meters_window("P2 Meters##sl_tension_p2", "P2 Meters", p2, ImVec2(io.DisplaySize.x - 340 * S, io.DisplaySize.y * 0.40f),
                         interactive, true, snap, hide_decorations, panel_mode,
                         under_damage ? placedThisFrame("P2 Damage##sl_damage_p2") : nullptr, nullptr, title_mode);
  }


  // The game's training damage panel in our own windows, one per side.
  // The game's own panel is used as is: just note where it is on screen, so meters
  // pinned under the damage panel sit under it.
  bool game_bounds(const std::vector<imgui_overlay::DamageRow>& rows, ImVec2& lo, ImVec2& hi);
  bool note_game_panel(const char* id, const std::vector<imgui_overlay::DamageRow>& rows) {
    ImVec2 lo, hi;
    if (!game_bounds(rows, lo, hi)) return false;
    const float pad = 10 * S;
    g_placed[id] = PlacedRect{ImVec4(lo.x - pad, lo.y - pad, hi.x - lo.x + 2 * pad, hi.y - lo.y + 2 * pad), ImGui::GetFrameCount()};
    return true;
  }

  // The game's rows' screen rects, all of them, or none when the game hasn't laid them out.
  bool game_bounds(const std::vector<imgui_overlay::DamageRow>& rows, ImVec2& lo, ImVec2& hi) {
    lo = ImVec2(FLT_MAX, FLT_MAX); hi = ImVec2(-FLT_MAX, -FLT_MAX);
    for (const auto& r : rows) {
      if (r.label.empty()) continue;
      if (!r.placed) return false;
      for (const float* q : {r.label_rect, r.value_rect}) {
        lo = ImVec2(std::min(lo.x, q[0]), std::min(lo.y, q[1]));
        hi = ImVec2(std::max(hi.x, q[0] + q[2]), std::max(hi.y, q[1] + q[3]));
      }
    }
    return lo.x < hi.x && lo.y < hi.y;
  }

  // StriveLabs Online: the online features, from anywhere outside a fight (main menu, Park, private lobby)
  // without going to training. That covers the online version (arrows or the menu's Left / Right) and
  // recolor sharing (its switch and what it's doing).
  void draw_online_picker() {
    use(E_MENU);
    ImGuiIO& io = ImGui::GetIO();
    const float pad = PAD * S, lh = f_body->FontSize + 8 * S, bh = f_bold->FontSize + 10 * S;
    const std::string rx_info = recolor_share::enabled() ? recolor_test::shareInfo() : std::string();  // The opponent's recolor, if one came
    static bool confirm = false;
    const std::string saved = recolor_test::shareSaveStatus();
    const bool result_line = !rx_info.empty() && (confirm || !saved.empty());
    const int ver = combo_trials::onlineVersion();
    const bool share_on = recolor_share::enabled();
    const bool share_shown = recolor_share::available();  // (sharing is off in this build: no switch)
    const float h = HEAD * S + pad + bh + 6 * S + (ver ? lh : 0.0f) + (share_shown ? pad + bh + 6 * S + (share_on ? lh : 0.0f) : 0.0f) +
                    (rx_info.empty() ? 0.0f : 6 * S + bh) + (result_line ? 6 * S + lh : 0.0f) + pad;
    const ImVec2 size(440 * S, h);
    Frame f = begin_window("Online version##sl_online", "StriveLabs Online", ImVec2((io.DisplaySize.x - size.x) * 0.5f, io.DisplaySize.y * 0.3f),
                           size, ImVec2(360 * S, size.y), true);
    if (f.closed) g_online_picker = false;
    if (!f.collapsed) {
      auto chip = [&](const char* id, ImVec2 a, ImVec2 b, const std::string& label, ImU32 col) {  // A button with its rect and its text
        ImGui::PushID(id);
        const bool hit = clicked_rect(id, a, b);
        const bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        f.dl->AddRectFilled(a, b, CHIP);
        if (hov) f.dl->AddRectFilled(a, b, HOVER);
        text(f.dl, f_bold, ImVec2((a.x + b.x - text_w(f_bold, label)) * 0.5f, a.y + 5 * S), col, label);
        return hit;
      };
      // The online version can only be picked between fights (both players must be on the same one).
      const std::string name = ver ? battleVersionName(ver) : std::string("Off");
      const float bw = 34 * S;
      float y = f.o.y + f.head + pad;
      const bool fighting = recolor_share::fightRunning();
      if (chip("ver_prev", ImVec2(f.o.x + pad, y), ImVec2(f.o.x + pad + bw, y + bh), "<", TEXT) && !fighting) g_online_pick_step = -1;
      if (chip("ver_next", ImVec2(f.o.x + f.w - pad - bw, y), ImVec2(f.o.x + f.w - pad, y + bh), ">", TEXT) && !fighting) g_online_pick_step = 1;
      text(f.dl, f_bold, ImVec2(f.o.x + (f.w - text_w(f_bold, name)) * 0.5f, y + 5 * S), ver ? RED_TEXT : TEXT, name);
      y += bh + 6 * S;
      if (ver) {
        text(f.dl, f_body, ImVec2(f.o.x + pad, y), MUTED, "Park and rooms only. Opponent must match.");
        y += lh;
      }
      // Recolor sharing, with its switch, what it's doing, and the opponent's recolor to keep.
      if (share_shown) {
      y += pad;
      f.dl->AddLine(ImVec2(f.o.x + pad, y - pad * 0.5f), ImVec2(f.o.x + f.w - pad, y - pad * 0.5f), DIVIDER);
      const bool on = share_on;
      const std::string label = std::string("Recolor sharing: ") + (on ? "On" : "Off");
      if (chip("share", ImVec2(f.o.x + pad, y), ImVec2(f.o.x + pad + text_w(f_bold, label) + 20 * S, y + bh), label, on ? RED_TEXT : TEXT))
        recolor_share::setEnabled(!on);
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Both players need it on. Shares your Steam ID with them.");
      y += bh + 6 * S;
      if (on) {  // When off, the switch already says so
        text(f.dl, f_body, ImVec2(f.o.x + pad, y), TEXT, recolor_share::status());
        y += lh;
      }
      if (!rx_info.empty()) {
        static std::string for_info;
        static int slot = 1;
        const std::string chr = rx_info.substr(0, rx_info.find(' '));
        if (for_info != rx_info) {
          for_info = rx_info;
          confirm = false;
          const size_t c = rx_info.find("Color");
          slot = c != std::string::npos ? std::clamp(std::atoi(rx_info.c_str() + c + 5), 1, 99) : 1;
        }
        char slot_name[16];
        snprintf(slot_name, sizeof(slot_name), "Color%02d", slot);
        y += 6 * S;
        const std::string slot_shown = recolor_test::slotLabel(slot_name);  // Shown as "Color 5", while slot_name stays "Color05"
        const float sw = 30 * S, nw = text_w(f_bold, "Color 00") + 20 * S;
        const ImVec2 l0(f.o.x + pad, y), r0(l0.x + sw + nw, y);
        if (chip("slot_prev", l0, ImVec2(l0.x + sw, y + bh), "<", TEXT)) { slot = slot > 1 ? slot - 1 : 99; confirm = false; }
        text(f.dl, f_bold, ImVec2(l0.x + sw + (nw - text_w(f_bold, slot_shown)) * 0.5f, y + 5 * S), TEXT, slot_shown);
        if (chip("slot_next", r0, ImVec2(r0.x + sw, y + bh), ">", TEXT)) { slot = slot < 99 ? slot + 1 : 1; confirm = false; }
        const std::string save_label = confirm ? "Replace it" : "Save";
        const ImVec2 s0(r0.x + sw + 10 * S, y);
        if (chip("save", s0, ImVec2(s0.x + text_w(f_bold, save_label) + 20 * S, y + bh), save_label, confirm ? RED_TEXT : TEXT)) {
          if (!confirm && recolor_test::slotHasRecolor(chr, slot_name)) confirm = true;  // Ask first, since yours gets replaced
          else { recolor_test::shareSave(slot_name); confirm = false; }
        }
        y += bh + 6 * S;
        if (confirm) text(f.dl, f_body, ImVec2(f.o.x + pad, y), RED_TEXT, "Replaces your " + slot_shown + ".");
        else if (!saved.empty()) text(f.dl, f_body, ImVec2(f.o.x + pad, y), MUTED, saved);
      }
      }  // (share_shown)
    }
    end_window();
  }

  // A small window with the battle version the fight runs on: its own spot, moved like
  // the other windows while the menu is open.
  void draw_version(bool interactive, bool hide_decorations, int panel_mode, int title_mode, float bg_alpha) {
    use(E_VERSION);
    std::string t;
    {
      std::lock_guard<std::mutex> lock(bv_mutex);
      if (GetTickCount64() - bv_time > 1000) return;  // no battle running
      t = bv_text;
    }
    ImGuiIO& io = ImGui::GetIO();
    const float pad = 10 * S, tw = text_w(f_meters_bold, t), th = f_meters_bold->FontSize;
    const ImVec2 size(tw + 2 * pad, HEAD * S + th + 2 * pad);
    Frame f = begin_window("Battle version##sl_version", "Battle version", ImVec2((io.DisplaySize.x - size.x) * 0.5f, 4 * S),
                           size, ImVec2(60 * S, HEAD * S + th), interactive,
                           (OVERLAY_BG & 0x00FFFFFF) | (static_cast<ImU32>(std::clamp(bg_alpha, 0.0f, 1.0f) * 255.0f) << 24),
                           hide_decorations, f_meters_title, title_mode, panel_mode);
    if (f.closed) ModMenu::instance().click(MenuClick{MenuClick::Type::VersionWindow, 0, 0});
    if (!f.collapsed)
      text_outlined(f.dl, f_meters_bold, ImVec2(f.o.x + (f.w - tw) * 0.5f, f.o.y + f.head + (f.h - f.head - th) * 0.5f), TEXT, t);
    end_window();
  }

  void draw_damage(bool interactive, bool hide_decorations, int panel_mode, bool at_game, int title_mode) {
    use(E_DAMAGE);
    std::vector<imgui_overlay::DamageRow> rows[2];
    {
      std::lock_guard<std::mutex> lock(d_mutex);
      if (GetTickCount64() - d_time > 1000) return;  // not in training, or turned off
      rows[0] = d_rows[0];
      rows[1] = d_rows[1];
    }
    ImGuiIO& io = ImGui::GetIO();
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    const char* ids[2] = {"P1 Damage##sl_damage_p1", "P2 Damage##sl_damage_p2"};
    const char* titles[2] = {"P1 Damage", "P2 Damage"};
    for (int side = 0; side < 2; side++) {
      if (rows[side].empty()) continue;
      if (at_game) { note_game_panel(ids[side], rows[side]); continue; }
      const ImVec2 def_pos(side ? W - 340 * S : 40 * S, H * 0.22f);
      std::vector<std::string> lines;
      for (const auto& r : rows[side]) lines.push_back(r.label.empty() ? std::string() : r.label + ": " + r.value);
      draw_meters_window(ids[side], titles[side], lines, def_pos,
                         interactive, side == 1, false, hide_decorations, panel_mode, nullptr, nullptr, title_mode, side + 1, &DAMAGE_BG);
    }
  }
