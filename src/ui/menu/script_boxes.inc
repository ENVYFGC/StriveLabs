  // ---- Script & boxes. Each fighter's state, sprite, boxes (editable) and the state's script ----
  namespace box_ui {
    static bool poseOwnsMouse=false;
      auto disclaimer = []() {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("Experimental. Not every script has been tested: an edit can crash or freeze the game. Restart the game to get its own scripts back.");
        ImGui::PopStyleColor();
      };
      // Fixed places: every item on a line at a fixed x, numbers right-aligned in a fixed slot, so nothing moves as values
      // change (a line starting with a slot begins with an empty item)
      auto at = [](float x) { ImGui::SameLine((std::max)(1.0f, x * S)); };
      auto right = [](float x_end, const std::string& t, bool dim) {
        ImGui::SameLine((std::max)(1.0f, x_end * S - ImGui::CalcTextSize(t.c_str()).x));
        if (dim) ImGui::TextDisabled("%s", t.c_str());
        else ImGui::TextUnformatted(t.c_str());
      };
      auto line_start = []() { ImGui::Dummy(ImVec2(1, ImGui::GetTextLineHeight())); };
      auto wid = [](const char* t) { return ImGui::CalcTextSize(t).x / S; };  // (in the units at() takes)
      // Fields on one line: each a label, then a value slot as wide as the widest value given; returns where each label
      // starts and where its value ends. (Measured with the font in use, so nothing overlaps.)
      struct Slot { float label = 0, value_from = 0, value_end = 0; };
      auto slots = [](std::initializer_list<std::pair<const char*, const char*>> fields, float x0) {
        std::vector<Slot> out;
        float x = x0;
        for (const auto& [lab, widest] : fields) {
          Slot sl;
          sl.label = x;
          sl.value_from = x + (lab[0] ? wid(lab) + 6 : 0);
          sl.value_end = sl.value_from + wid(widest);
          out.push_back(sl);
          x = sl.value_end + 14;
        }
        return out;
      };
      auto after_item = [](float gap) { return (ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x) / S + gap; };  // (x just past the last item)
      float g_row_w = 0;
      auto need_px = [](float x) { g_row_w = (std::max)(g_row_w, x); };
      auto row_end = [](float extra = 0.0f) { need_px(ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + extra); };
      auto field = [](const Slot& sl, const char* lab, const std::string& val, bool num) {  // its label, its value
        if (lab[0]) { at(sl.label); ImGui::TextDisabled("%s", lab); }
        if (num) right(sl.value_end, val, false);
        else { at(sl.value_from); ImGui::TextUnformatted(val.c_str()); }
      };
        const auto flow = [](const char* label, bool framed) {
          const float w = ImGui::CalcTextSize(label, nullptr, true).x + (framed ? ImGui::GetStyle().FramePadding.x * 2 : ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
          ImGui::SameLine();
          if (ImGui::GetCursorPosX() + w > ImGui::GetWindowContentRegionMax().x) ImGui::NewLine();
        };
          struct ScriptRow { const box_editor::InstrView* in; const box_editor::SideView::UnitView* u; int i; int indent; const std::string* head = nullptr; int head_state = 0; bool block = false; };
  // Keep the small capture prompt independent of the resizable pose editor.
  // Only position the panel on entry or an explicit side change. Dragging
  // it during the session remains possible.
  struct PosePanel {int capture=-1;bool right=true,place=true,compact=false,manual=false;};
  static PosePanel posePanel;
  struct BoxEd {
    const MenuView& mv;
    const box_editor::View& v;
    ImGuiIO& io;
    const float pad;
    const Frame& f;
    int& side;
    int& picked;
    std::string& picked_of;
    std::vector<std::string> (&back_to)[2];
    bool (&whole_file)[2];
    std::vector<std::string> (&whole_open)[2];
    std::string (&whole_scroll)[2];
    const box_editor::SideView& s;
    const std::map<std::string, std::string>& labels;
    std::string& label_err;
    const char* const kLabelErr;
    const std::string* label_of(const std::string& n) {
        const auto it = labels.find(n);
        return it == labels.end() ? nullptr : &it->second;
    }
    void object_combo(const float obj_w) {
      if (s.present && !s.objects.empty()) {  // the fighter, or one of its objects (a projectile...)
        at(110);
        auto label = [](const box_editor::ObjView& o) { return (o.state.empty() ? std::string("object") : o.state) + " (" + o.sprite + ")"; };
        const std::string now = s.object >= 0 ? label(s.objects[static_cast<size_t>(s.object)]) : std::string("Fighter");
        ImGui::SetNextItemWidth(obj_w);
        if (ImGui::BeginCombo("##be_obj", now.c_str())) {
          if (ImGui::Selectable("Fighter", s.object < 0)) box_editor::showObject(side, nullptr);
          for (size_t k = 0; k < s.objects.size(); k++) {
            ImGui::PushID(static_cast<int>(k));
            if (ImGui::Selectable(label(s.objects[k]).c_str(), static_cast<int>(k) == s.object)) box_editor::showObject(side, s.objects[k].id);
            ImGui::PopID();
          }
          ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Show one of this fighter's objects (a projectile...) instead.\nPause first: most are only out for a moment.");
      } else {
        at(110);
        ImGui::Dummy(ImVec2(obj_w, ImGui::GetFrameHeight()));  // (its place, kept when there are no objects)
      }
    }
    void playing_row() {
        {  // the move playing, on a row of its own (names run to 32 letters)
          const auto r = slots({{"Move", ""}}, 1);
          line_start();
          field(r[0], "Move", s.state.empty() ? std::string("?") : s.state, false);
          std::string now_key;
          if (s.object < 0) { if (std::find(s.states.begin(), s.states.end(), s.state) != s.states.end()) now_key = s.state; }
          else if (std::find(s.obj_states.begin(), s.obj_states.end(), s.state) != s.obj_states.end()) now_key = std::string(box_editor::kObjectPrefix) + s.state;
          else if (std::find(v.shared_objects.begin(), v.shared_objects.end(), s.state) != v.shared_objects.end()) now_key = std::string(box_editor::kCommonObjPrefix) + s.state;
          ImGui::SameLine();
          ImGui::BeginDisabled(now_key.empty() || now_key == s.selected);
          if (ImGui::SmallButton("Open script##be_open_now")) { box_editor::selectState(side, now_key); back_to[side].clear(); }
          ImGui::EndDisabled();
          if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(now_key.empty() ? "This move's script isn't in the list" : "Opens the script of the move playing now");
          ImGui::SameLine();
          if (ImGui::SmallButton("Whole script##be_whole_now")) {
            std::string to = !s.selected.empty() ? s.selected : !now_key.empty() ? now_key : !s.states.empty() ? s.states.front() : std::string();
            if (to.rfind(box_editor::kSharedPrefix, 0) == 0 || to.rfind(box_editor::kCommonObjPrefix, 0) == 0) to = !s.states.empty() ? s.states.front() : std::string();
            if (!to.empty()) {
              if (s.selected != to) { box_editor::selectState(side, to); back_to[side].clear(); }
              whole_file[side] = true;
              if (std::find(whole_open[side].begin(), whole_open[side].end(), to) == whole_open[side].end() && whole_open[side].size() < 24) whole_open[side].push_back(to);
              whole_scroll[side] = to;
            }
          }
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Opens the whole script file as blocks, one for each move and routine.\nClick a block to unfold it. Its lines are edited like any move's.");
          row_end();
        }
    }
    void sprite_rows(const bool sprite_edited) {
        {  // pause and step first (one fixed width each), then the sprite and its frame in fixed slots
          auto bound = [](int a) {  // what it's bound to in Controls
            const std::wstring k = binds::key[a] ? binds::keyName(binds::key[a]) : binds::pad[a] ? binds::padName(binds::pad[a]) : std::wstring();
            return k.empty() ? std::string("(bind it in Controls: ") + tb_narrow(binds::LABELS[a]) + ")" : tb_narrow(k);
          };
          const float bw = (std::max)({ImGui::CalcTextSize("Pause").x, ImGui::CalcTextSize("Play").x, ImGui::CalcTextSize("Step").x}) + 2 * ImGui::GetStyle().FramePadding.x + 4 * S;
          const ImVec2 bsz(bw, 0);
          ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 0));
          if (ImGui::Button(mv.paused ? "Play##be_pp" : "Pause##be_pp", bsz)) ModMenu::instance().click(MenuClick{MenuClick::Type::TlPlay});
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", bound(binds::BOX_PAUSE).c_str());
          at(after_item(6));  // (Pause is one fixed width, so Step's place is fixed)
          ImGui::BeginDisabled(!mv.paused);
          if (ImGui::Button("Step##be_st", bsz)) ModMenu::instance().click(MenuClick{MenuClick::Type::TlStep});
          if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", bound(binds::BOX_STEP).c_str());
          ImGui::EndDisabled();
          ImGui::PopStyleVar();
          const auto r = slots({{"Sprite", "sol000_00_ex_00_abcdefgh *"}, {"frame", "9999"}, {"of", "9999"}}, after_item(14));
          field(r[0], "Sprite", s.sprite + (sprite_edited ? " *" : ""), false);
          field(r[1], "frame", std::to_string(s.sprite_frame), true);
          field(r[2], "of", std::to_string(s.sprite_frames), true);
          need_px(r[2].value_end * S);
        }
        {  // each in its own fixed slot, blank when off; the row is always there (the game keeps these in game units,
           // 1000 to a box unit)
          char t[96];
          const auto r1 = slots({{"", "strike invulnerable"}, {"", "throw invulnerable"}}, 1);
          need_px(r1[1].value_end * S);
          line_start();
          if (s.strike_invuln) { at(r1[0].label); ImGui::TextDisabled("strike invulnerable"); }
          if (s.throw_invuln) { at(r1[1].label); ImGui::TextDisabled("throw invulnerable"); }
          const auto r2 = slots({{"throw range", "9999.9"}, {"collision", "9999.9 x 9999.9"}}, 1);
          need_px(r2[1].value_end * S);
          line_start();
          if (s.throw_range >= 0) { snprintf(t, sizeof(t), "%g", s.throw_range / 1000.0); field(r2[0], "throw range", t, true); }
          if (s.push_on) {
            snprintf(t, sizeof(t), "%g x %g", std::abs(s.push[2] - s.push[0]) / 1000.0, std::abs(s.push[1] - s.push[3]) / 1000.0);
            field(r2[1], "collision", t, true);
          }
        }
    }
    void boxes_head() {
        ImGui::Separator();
        ImGui::TextUnformatted("Boxes");
        {
          const auto r = slots({{"", "999"}, {"", "(?)"}}, after_item(6));
          right(r[0].value_end, std::to_string(s.boxes.size()), true);
          at(r[1].label);
          ImGui::TextDisabled("(?)");
        }
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("X, Y is a corner of the box; W, H reach from it, in the game's box units.\n+Y is down, the feet are at 0.\nW and H change only the width and the height: the corner at X, Y stays where it is.\nDrag a value's blue handle, or double-click to type. Shift drags faster, Alt slower.\nWith Hitboxes on: hover a hurtbox or hitbox on the fighter to light it, click to pick it, drag an edge or corner to resize, the middle to move.\nHover a row to light its box; click its name to keep it lit.");
        if (picked_of != s.sprite + "|" + std::to_string(side)) { picked = -1; picked_of = s.sprite + "|" + std::to_string(side); }
    }
    template <class Spread>
    void boxes_table(int& hovered, const std::string& only_move, ImGuiID& drag_id, const Spread& spread) {
        const float cell_y = 2 * ImGui::GetStyle().CellPadding.y;  // the header and 8 rows, always (more scroll)
        const float box_rows_h = ImGui::GetTextLineHeight() + cell_y + 8 * (ImGui::GetFrameHeight() + cell_y) + 2 * S;  // (+2: rounding never adds a scrollbar)
        if (ImGui::BeginTable("be_boxes", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollY, ImVec2(0, box_rows_h))) {
          ImGui::TableSetupScrollFreeze(0, 1);
          {  // fixed, measured widths: a scrollbar coming or going never moves them
            const float name_w = ImGui::CalcTextSize("Combo hit 9 (invulnerable)").x + 8 * S, num_w = ImGui::CalcTextSize("-99999").x + 12 * S;
            ImGui::TableSetupColumn("Box", ImGuiTableColumnFlags_WidthFixed, name_w);
            for (const char* c : {"X", "Y", "W", "H"}) ImGui::TableSetupColumn(c, ImGuiTableColumnFlags_WidthFixed, num_w);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 22 * S);
            need_px(name_w + 4 * num_w + 22 * S + 12 * ImGui::GetStyle().CellPadding.x + ImGui::GetStyle().ScrollbarSize);
          }
          ImGui::TableHeadersRow();
          ImGui::PushID(s.sprite.c_str());  // (another sprite, other IDs: a drag can't carry over into it)
          int of_kind[19] = {};
          for (int i = 0; i < static_cast<int>(s.boxes.size()); i++) {
            const box_editor::BoxView& b = s.boxes[static_cast<size_t>(i)];
            const int nth = b.kind >= 0 && b.kind < 19 ? ++of_kind[b.kind] : 0;
            ImGui::PushID(i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const ImVec4 col = b.kind == 0 ? ImVec4(0.21f, 0.84f, 0.42f, 1) : b.kind == 1 || b.kind == 18 ? ImVec4(0.95f, 0.30f, 0.30f, 1) : b.kind == 5 ? ImVec4(1.0f, 0.9f, 0.3f, 1) : ImVec4(0.7f, 0.7f, 0.7f, 1);
            const std::string name = std::string(b.kind == 0 ? "Hurt" : b.kind == 1 ? "Hit" : b.kind == 5 ? "Push" : b.kind == 18 ? "Combo hit" : box_editor::kindName(b.kind)) + " " + std::to_string(nth) +
                                     (b.kind == 0 && s.strike_invuln ? " (invulnerable)" : "");
            ImGui::PushStyleColor(ImGuiCol_Text, editorInk(col));
            if (ImGui::Selectable(name.c_str(), picked == i)) picked = picked == i ? -1 : i;
            ImGui::PopStyleColor();
            if (s.can_shape && ImGui::BeginPopupContextItem("##box_shape")) {
              if (ImGui::BeginMenu("Change type")) {
                for (int k = 0; k < 19; k++)
                  if (ImGui::MenuItem(box_editor::kindName(k), nullptr, b.kind == k) && b.kind != k) { box_editor::setBoxKind(side, s.sprite, i, k, only_move); picked = -1; }
                ImGui::EndMenu();
              }
              if (ImGui::MenuItem("Copy as a new box")) { box_editor::addBox(side, s.sprite, b.kind, i, only_move); picked = -1; }
              if (ImGui::MenuItem("Remove box")) { box_editor::removeBox(side, s.sprite, i, only_move); picked = -1; }
              ImGui::EndPopup();
            }
            if (s.can_shape && ImGui::IsItemHovered()) ImGui::SetTooltip("Right-click: change its type, copy it as a new box, or remove it");
            const bool can = box_editor::editable(b.kind);
            const float now[4] = {b.x, b.y, b.w, b.h}, was[4] = {b.ox, b.oy, b.ow, b.oh};
            static const char* const ids[4] = {"##x", "##y", "##w", "##h"};
            for (int c = 0; c < 4; c++) {
              ImGui::TableNextColumn();
              if (!can) { ImGui::TextDisabled("%g", now[c]); continue; }
              const bool changed_here = b.edited && now[c] != was[c];
              float val = now[c];
              const bool held = ImGui::GetActiveID() == ImGui::GetID(ids[c]);
              static ImGuiID typing_id = 0;
              const ImGuiID field_id = ImGui::GetID(ids[c]);
              if (!held) { if (typing_id == field_id) typing_id = 0; }
              else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) typing_id = field_id;
              const bool typed = held && typing_id == field_id;
              int pushed = 0;
              if (!typed) {
                const ImVec2 fp = ImGui::GetCursorScreenPos();
                const float fw = ImGui::GetContentRegionAvail().x, fh = ImGui::GetFrameHeight();
                const bool over = ImGui::IsMouseHoveringRect(fp, ImVec2(fp.x + fw, fp.y + fh));
                ImDrawList* bdl = ImGui::GetWindowDrawList();
                bdl->AddRectFilled(fp, ImVec2(fp.x + fw, fp.y + fh), changed_here ? (appearance::light ? IM_COL32(255, 223, 164, 255) : IM_COL32(140, 82, 20, 255)) : ImGui::GetColorU32(held || over ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg));
                const float gw = 14 * S, reach = std::max(0.0f, (fw - gw) * 0.5f - 2 * S);
                const float off = held ? std::clamp(ImGui::GetIO().MousePos.x - ImGui::GetIO().MouseClickedPos[0].x, -reach, reach) : 0.0f;
                const float gx = fp.x + (fw - gw) * 0.5f + off;
                bdl->AddRectFilled(ImVec2(gx, fp.y + 2 * S), ImVec2(gx + gw, fp.y + fh - 2 * S), appearance::light ? IM_COL32(140, 196, 252, 255) : held ? IM_COL32(110, 170, 255, 255) : IM_COL32(61, 133, 224, 255));
                for (const ImGuiCol col_id : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive}) ImGui::PushStyleColor(col_id, ImVec4(0, 0, 0, 0));
                pushed = 3;
              } else if (changed_here) {
                ImGui::PushStyleColor(ImGuiCol_FrameBg, appearance::light ? ImVec4(1.f, .875f, .645f, 1) : ImVec4(0.55f, 0.32f, 0.08f, 1));
                pushed = 1;
              }
              ImGui::SetNextItemWidth(-FLT_MIN);
              if (ImGui::DragFloat(ids[c], &val, 1.0f, 0.0f, 0.0f, "%g", ImGuiSliderFlags_NoRoundToFormat) && std::isfinite(val)) {
                box_editor::BoxView nb = b;
                if (c == 0) nb.x = val;
                else if (c == 1) nb.y = val;
                else if (c == 2) nb.w = val;
                else nb.h = val;
                const ImGuiID id = ImGui::GetItemID();
                box_editor::editBox(side, s.sprite, i, nb, id != drag_id, only_move);
                drag_id = id;
              }
              if (ImGui::IsItemDeactivatedAfterEdit()) spread(i, c == 0 ? 1 : c == 1 ? 2 : c == 2 ? 4 : 8);
              if (pushed) ImGui::PopStyleColor(pushed);
              if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) {
                if (changed_here) ImGui::SetTooltip("was %g\nDrag the blue handle left or right. Double-click to type.", was[c]);
                else ImGui::SetTooltip("Drag the blue handle left or right. Double-click to type.");
              }
            }
            ImGui::TableNextColumn();
            if (b.edited) {
              if (ImGui::SmallButton("x")) box_editor::resetBox(side, s.sprite, i);
              if (ImGui::IsItemHovered()) ImGui::SetTooltip("Put this box back as the game has it");
            }
            if (ImGui::TableGetHoveredRow() == ImGui::TableGetRowIndex()) hovered = i;
            ImGui::PopID();
          }
          ImGui::PopID();
          ImGui::EndTable();
          if (s.can_shape) {
            ImGui::TextDisabled("Add");
            ImGui::SameLine();
            if (ImGui::SmallButton("Hurtbox##add_box")) { box_editor::addBox(side, s.sprite, 0, -1, only_move); picked = -1; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Adds a hurtbox to this sprite. It works in training; Save edits keeps it.");
            ImGui::SameLine();
            if (ImGui::SmallButton("Hitbox##add_box")) { box_editor::addBox(side, s.sprite, 1, -1, only_move); picked = -1; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Adds a hitbox to this sprite. It works in training; Save edits keeps it.");
            ImGui::SameLine();
            if (ImGui::SmallButton("Combo hitbox##add_box")) { box_editor::addBox(side, s.sprite, 18, -1, only_move); picked = -1; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Adds a combo-only hitbox to this sprite. It works in training; Save edits keeps it.");
            row_end();
            if (s.shaped) { ImGui::SameLine(); ImGui::TextDisabled("%s", s.move_boxes ? "(its own boxes in this move)" : "(boxes added, removed or retyped)"); }
          }
        }
    }
    template <class Spread>
    void on_fighter(int& hovered, const std::string& only_move, const Spread& spread) {
        {  // On the fighter: hover a box to light it, click to pick it, drag an edge or corner to resize, the middle to move
          struct Drag { bool on = false, first = false; int index = -1, edges = 0, side = 0; ImVec2 from; box_editor::BoxView start; std::string sprite; };
          static Drag drag;
          if (drag.on && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {  // let go: the change goes to the other frames chosen
            drag.on = false;
            if (drag.side == side && drag.sprite == s.sprite && drag.index < static_cast<int>(s.boxes.size())) {
              const int e = drag.edges;  // what the drag moves: the whole box, or its sides
              spread(drag.index, (e & 16 ? 1 | 2 : 0) | (e & 1 ? 1 | 4 : 0) | (e & 2 ? 4 : 0) | (e & 4 ? 2 | 8 : 0) | (e & 8 ? 8 : 0));
            }
          }
          box_editor::ScreenMap m;
          if (box_editor::screenMap(side, m)) {
            const ImVec2 D = io.DisplaySize, mp = io.MousePos;
            auto at = [&](float x, float y) { return ImVec2((m.ox + m.ax * x + m.bx * y) * D.x, (m.oy + m.ay * x + m.by * y) * D.y); };
            auto near_seg = [&](ImVec2 a, ImVec2 b, float tol) {
              const float dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
              const float t = l2 > 0 ? (std::max)(0.0f, (std::min)(1.0f, ((mp.x - a.x) * dx + (mp.y - a.y) * dy) / l2)) : 0.0f;
              const float ex = a.x + t * dx - mp.x, ey = a.y + t * dy - mp.y;
              return ex * ex + ey * ey < tol * tol;
            };
            // edges: 1 the X side, 2 the X+W side, 4 the Y side, 8 the Y+H side, 16 the whole box
            auto cursor = [&](const box_editor::BoxView& b, int edges) {
              if (edges & 16) { ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll); return; }
              const bool xs = (edges & 3) != 0, ys = (edges & 12) != 0;
              if (xs && ys) {
                const ImVec2 c = at((edges & 1) ? b.x : b.x + b.w, (edges & 4) ? b.y : b.y + b.h), mid = at(b.x + b.w / 2, b.y + b.h / 2);
                ImGui::SetMouseCursor((c.x - mid.x) * (c.y - mid.y) > 0 ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW);
              } else {
                const ImVec2 d = xs ? ImVec2(m.ax * D.x, m.ay * D.y) : ImVec2(m.bx * D.x, m.by * D.y);  // the way that edge moves on screen
                ImGui::SetMouseCursor(std::fabs(d.x) >= std::fabs(d.y) ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
              }
            };
            const int n = static_cast<int>(s.boxes.size());
            if (drag.on && (drag.side != side || drag.sprite != s.sprite || drag.index >= n)) drag.on = false;  // (the sprite changed under it)
            if (drag.on) {
              const ImVec2 d(mp.x - drag.from.x, mp.y - drag.from.y);
              const float ax = m.ax * D.x, ay = m.ay * D.y, bx = m.bx * D.x, by = m.by * D.y, det = ax * by - bx * ay;
              if (std::fabs(det) > 1e-9f) {
                const float du = std::round((d.x * by - bx * d.y) / det), dv = std::round((ax * d.y - d.x * ay) / det);  // the mouse's move, in box units
                box_editor::BoxView nb = drag.start;
                if (drag.edges & 16) { nb.x += du; nb.y += dv; }
                if (drag.edges & 1) { nb.x += du; nb.w -= du; }
                if (drag.edges & 2) nb.w += du;
                if (drag.edges & 4) { nb.y += dv; nb.h -= dv; }
                if (drag.edges & 8) nb.h += dv;
                const box_editor::BoxView& cur = s.boxes[static_cast<size_t>(drag.index)];
                if (nb.x != cur.x || nb.y != cur.y || nb.w != cur.w || nb.h != cur.h) { box_editor::editBox(side, s.sprite, drag.index, nb, drag.first, only_move); drag.first = false; }
              }
              cursor(drag.start, drag.edges);
              hovered = drag.index;
            } else if (!ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) && !ImGui::IsAnyItemActive()) {
              const float tol = 7 * S;
              int hit = -1, hit_edges = 0;
              float hit_area = FLT_MAX;
              for (int i = 0; i < n; i++) {
                const box_editor::BoxView& b = s.boxes[static_cast<size_t>(i)];
                // (on the fighter: the boxes the overlay draws - hurt, hit, combo hit - and the one picked in the table; the
                // other kinds aren't drawn and many are tiny, so they'd snatch drags meant for a hurtbox)
                if (!box_editor::editable(b.kind) || !(b.kind == 0 || b.kind == 1 || b.kind == 18 || i == picked)) continue;
                const ImVec2 c[4] = {at(b.x, b.y), at(b.x + b.w, b.y), at(b.x + b.w, b.y + b.h), at(b.x, b.y + b.h)};
                float x0 = c[0].x, x1 = c[0].x, y0 = c[0].y, y1 = c[0].y;
                for (const ImVec2& q : c) { x0 = (std::min)(x0, q.x); x1 = (std::max)(x1, q.x); y0 = (std::min)(y0, q.y); y1 = (std::max)(y1, q.y); }
                if (mp.x < x0 - tol || mp.x > x1 + tol || mp.y < y0 - tol || mp.y > y1 + tol) continue;
                int edges = (near_seg(c[0], c[3], tol) ? 1 : 0) | (near_seg(c[1], c[2], tol) ? 2 : 0) | (near_seg(c[0], c[1], tol) ? 4 : 0) | (near_seg(c[3], c[2], tol) ? 8 : 0);
                if ((edges & 3) == 3) edges &= ~2;  // (a box too thin to tell its sides apart)
                if ((edges & 12) == 12) edges &= ~8;
                const bool inside = mp.x >= x0 && mp.x <= x1 && mp.y >= y0 && mp.y <= y1;
                if (!edges && !inside) continue;
                const float area = i == picked ? -1.0f : (x1 - x0) * (y1 - y0);  // the picked box first, then the smallest
                const bool point = b.w == 0 && b.h == 0;  // (a point box: dragging it moves it, there's no side to pull)
                if (area < hit_area) { hit = i; hit_edges = edges && !point ? edges : 16; hit_area = area; }
              }
              if (hit >= 0) {
                hovered = hit;
                cursor(s.boxes[static_cast<size_t>(hit)], hit_edges);
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                  picked = hit;
                  drag.on = true;
                  drag.first = true;
                  drag.index = hit;
                  drag.edges = hit_edges;
                  drag.side = side;
                  drag.from = mp;
                  drag.start = s.boxes[static_cast<size_t>(hit)];
                  drag.sprite = s.sprite;
                }
              }
            }
            const int shown = hovered >= 0 ? hovered : picked >= 0 && picked < n ? picked : -1;
            if (shown >= 0 && box_editor::editable(s.boxes[static_cast<size_t>(shown)].kind)) {  // handles: the corners and the sides' middles
              const box_editor::BoxView& b = s.boxes[static_cast<size_t>(shown)];
              ImDrawList* bg = ImGui::GetBackgroundDrawList();
              const float r = 4 * S;
              for (float fx : {0.0f, 0.5f, 1.0f})
                for (float fy : {0.0f, 0.5f, 1.0f}) {
                  if (fx == 0.5f && fy == 0.5f) continue;
                  const ImVec2 p = at(b.x + b.w * fx, b.y + b.h * fy);
                  bg->AddRectFilled(ImVec2(p.x - r, p.y - r), ImVec2(p.x + r, p.y + r), IM_COL32(255, 255, 255, 255));
                  bg->AddRect(ImVec2(p.x - r, p.y - r), ImVec2(p.x + r, p.y + r), IM_COL32(0, 0, 0, 255));
                }
            }
          }
        }
    }
    void box_reach(const int hovered) {
        const int lit = hovered >= 0 ? hovered : picked < static_cast<int>(s.boxes.size()) ? picked : -1;
        box_editor::setHighlight(lit >= 0 ? side : -1, lit);
        if (lit >= 0) {  // where the box reaches, from the fighter's feet: + is forward and up
          const box_editor::BoxView& b = s.boxes[static_cast<size_t>(lit)];
          const float x0 = -b.x * s.sx, x1 = -(b.x + b.w) * s.sx, y0 = -b.y * s.sy, y1 = -(b.y + b.h) * s.sy;
          char t[32];
          const auto r = slots({{"front", "-9999.9"}, {"back", "-9999.9"}, {"top", "-9999.9"}, {"bottom", "-9999.9"}}, 1);
          need_px(r[3].value_end * S);
          ImGui::BeginGroup();
          line_start();
          snprintf(t, sizeof(t), "%g", (std::max)(x0, x1)); field(r[0], "front", t, true);
          snprintf(t, sizeof(t), "%g", (std::min)(x0, x1)); field(r[1], "back", t, true);
          snprintf(t, sizeof(t), "%g", (std::max)(y0, y1)); field(r[2], "top", t, true);
          snprintf(t, sizeof(t), "%g", (std::min)(y0, y1)); field(r[3], "bottom", t, true);
          ImGui::EndGroup();
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Where the box reaches, from the fighter's feet: + is forward and up.");
        } else {
          ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
          ImGui::TextWrapped("Hover a box to see where it reaches%s.", ModMenu::instance().hitboxEnabled() ? " and light it on the fighter" : " (turn on Hitboxes to see it on the fighter)");
          ImGui::PopStyleColor();
        }
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("Drag a number's blue handle left or right to change it. Double-click to type.");
        ImGui::PopStyleColor();
    }
    void scope_rows(int& scope, const std::vector<std::string>& scope_to, const bool scope_has) {
        {  // which frames an edit goes to
          const std::string& move = s.selected.empty() ? s.state : s.selected;
          ImGui::TextUnformatted("Edits apply to:");
          flow("this sprite", false);
          ImGui::RadioButton("this sprite", &scope, 0);
          flow("the rest of the move", false);
          ImGui::RadioButton("the rest of the move", &scope, 1);
          flow("the whole move", false);
          ImGui::RadioButton("the whole move", &scope, 2);
          flow("this move only", false);
          ImGui::BeginDisabled(!s.can_shape || s.move_key.empty());
          ImGui::RadioButton("this move only", &scope, 3);
          ImGui::EndDisabled();
          if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", !s.can_shape ? "The game's box reader wasn't found, so a sprite can't have its own boxes in one move."
                                    : s.move_key.empty() ? "The state playing now isn't one of this script's own moves."
                                                         : "Box changes made with this stay inside the move the fighter is in now.\nThe same sprite keeps its other boxes in every other move.\nMake mod pak gives the move its own copy of the sprite.");
          if (scope == 3 && !s.move_key.empty())
            ImGui::TextDisabled("%s", (s.move_boxes ? s.sprite + " has its own boxes in " + s.state + "." : "The next change gives " + s.sprite + " its own boxes in " + s.state + ".").c_str());
          if (scope == 1 || scope == 2)
            ImGui::TextDisabled("%s", !v.db ? "The move's frames need the instruction database (StriveLabs_scripts/db)."
                                      : !scope_has ? (move + " doesn't use " + s.sprite + ". Open a move that does, or close the Move panel to use the one playing.").c_str()
                                      : scope_to.empty() ? ("No other sprites in " + move + ".").c_str()
                                                       : ("Also " + std::to_string(scope_to.size()) + (scope_to.size() == 1 ? " other sprite" : " other sprites") + " of " + move +
                                                          ", when you let go of a drag or finish typing.").c_str());
          if (scope == 1 || scope == 2) {  // or now, with the picked box as it is (the row is there whenever a range is chosen)
            const bool ok = !scope_to.empty() && picked >= 0 && picked < static_cast<int>(s.boxes.size()) && box_editor::editable(s.boxes[static_cast<size_t>(picked)].kind);
            ImGui::BeginDisabled(!ok);
            if (ImGui::SmallButton("Apply to those sprites now")) {
              const box_editor::BoxView& pb = s.boxes[static_cast<size_t>(picked)];
              const int fields = pb.edited ? (pb.x != pb.ox ? 1 : 0) | (pb.y != pb.oy ? 2 : 0) | (pb.w != pb.ow ? 4 : 0) | (pb.h != pb.oh ? 8 : 0) : 15;
              box_editor::copyBox(side, s.sprite, picked, fields ? fields : 15, scope_to);
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
              ImGui::SetTooltip("%s", ok ? "Copies the picked box's changed values (all four if none changed) to those sprites now"
                                    : scope_to.empty() ? "No other sprites to apply to" : "Click a box first (its name, or on the fighter)");
          }
        }
    }
#include "editor_rows.inc"
#include "project_menu.inc"
    void edits_files() {
        {  // Save / load everything edited (boxes, script lines, versions), by name
          static char save_name[64] = "";
          if (ImGui::SmallButton("Save edits...")) ImGui::OpenPopup("be_save");
          ImGui::SameLine();
          if (ImGui::SmallButton("Load edits...")) file_ui::open_script(file_ui::Kind::Edits,side,s);
          if (ImGui::BeginPopup("be_save")) {
            ImGui::TextUnformatted("Save every edit (boxes, script lines, versions) as:");
            ImGui::SetNextItemWidth(220 * S);
            const bool enter = ImGui::InputTextWithHint("##be_save_name", "name", save_name, sizeof(save_name), ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            std::string nm = save_name;
            for (char& ch : nm) if (std::strchr("\\/:*?\"<>|", ch)) ch = '_';
            ImGui::BeginDisabled(nm.empty());
            if ((ImGui::SmallButton("Save") || enter) && !nm.empty()) { box_editor::saveEdits(nm); ImGui::CloseCurrentPopup(); }
            ImGui::EndDisabled();
            ImGui::EndPopup();
          }
        }
        {
          if (ImGui::SmallButton("Load whole file...")) file_ui::open_script(file_ui::Kind::Whole,side,s);
          if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Loads every state and routine of a .bbs text file at once: a whole character script from StriveLabs_scripts/%s/,\n"
                              "or a whole object (EF) script from StriveLabs_scripts/%s/objects/.\n"
                              "Blocks the same as the game's are skipped. Blocks the game's file doesn't have are kept as new:\n"
                              "they are added to the running game when its list allows it (the \"new\" count says for each one), and go into the pak that \"Make mod pak\" writes.", s.chr.c_str(), s.chr.c_str());
          ImGui::SameLine();
          if (ImGui::SmallButton("Save whole file as text...")) ImGui::OpenPopup("be_whole_export");
          if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Export the fighter, its objects or the shared CMNEF script as .bbs text.");
          if (ImGui::BeginPopup("be_whole_export")) {
            if (ImGui::Selectable((s.chr + "_whole.bbs  (fighter script)").c_str())) box_editor::exportWholeFile(side, false);
            ImGui::BeginDisabled(s.obj_states.empty());
            if (ImGui::Selectable((s.chr + "_objects_whole.bbs  (object script)").c_str())) box_editor::exportWholeFile(side, true);
            ImGui::EndDisabled();
            if (s.obj_states.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
              ImGui::SetTooltip("%s", s.obj_note.empty() ? "This fighter's object script isn't loaded yet." : s.obj_note.c_str());
            const bool ready=v.db && !v.shared_objects.empty() && !v.shared_routines.empty();
            ImGui::BeginDisabled(!ready);
            if(ImGui::Selectable("CMNEF_whole.bbs  (shared states and routines)"))box_editor::exportCommonFile(side);
            ImGui::EndDisabled();
            if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
              ImGui::SetTooltip("%s",ready?"Saves current shared states and routines in StriveLabs_scripts/CMN. Text export only.":"Waiting for shared states, routines and the instruction database.");
            ImGui::EndPopup();
          }
          ImGui::SameLine();
          if (ImGui::SmallButton("Reload database")) box_editor::reloadDatabase();
          row_end();
          if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Reads StriveLabs_scripts/db/ again (GGSTRonRemake.ron, labels.json, idNameWithDescription.json),\nso a file you replaced there is used without restarting the game.");
          if(ImGui::SmallButton("New state..."))ImGui::OpenPopup("##author_state");
          if(ImGui::BeginPopup("##author_state")){
            static char label[32]{},body[16384]{};
            static int mode=0,hold=12,project=0,ownerSide=0;
            static std::string source,owner,sprite;
            if(ImGui::IsWindowAppearing()){
              label[0]=0;body[0]=0;owner=s.chr;source=s.selected;
              project=mod_projects::current.load();ownerSide=side;
              sprite=s.object<0?s.sprite:"";hold=12;
              mode=box_editor::author::grounded(sprite,hold).empty()?0:3;
            }
            const bool obj=source.starts_with("obj:");
            const bool canCopy=!source.empty() && (obj?
              std::find(s.obj_states.begin(),s.obj_states.end(),source.substr(4))!=s.obj_states.end():
              std::find(s.states.begin(),s.states.end(),source)!=s.states.end());
            ImGui::Text("New BBScript state   /   %s",owner.c_str());
            ImGui::SetNextItemWidth(270*S);
            ImGui::InputTextWithHint("Name","MyFollowUp",label,sizeof label);
            ImGui::RadioButton("Grounded pose",&mode,3);ImGui::SameLine();
            ImGui::RadioButton("Fighter script",&mode,0);ImGui::SameLine();
            ImGui::RadioButton("Object",&mode,1);
            if(canCopy){ImGui::SameLine();ImGui::RadioButton("Copy selected",&mode,2);}
            std::string generated;
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+425*S);
            if(mode==3){
              ImGui::Text("Sprite   %s",sprite.empty()?"Choose a fighter sprite":sprite.c_str());
              if(!s.sel_frames.cells.empty() && s.sel_kind==0 && s.move_owner==owner){
                if(ImGui::BeginCombo("From open move",sprite.c_str())){
                  for(const auto& cell:s.sel_frames.cells){
                    if(box_editor::author::grounded(cell.sprite,1).empty())continue;
                    ImGui::PushID(cell.line);
                    auto text="F"+std::to_string(cell.first+1)+"   "+cell.sprite;
                    if(ImGui::Selectable(text.c_str(),cell.sprite==sprite))sprite=cell.sprite;
                    ImGui::PopID();
                  }
                  ImGui::EndCombo();
                }
              }
              ImGui::SetNextItemWidth(115*S);
              ImGui::InputInt("Frames",&hold,1,5);
              generated=box_editor::author::grounded(sprite,hold);
              if(generated.empty())ImGui::TextDisabled("Choose a fighter sprite and 1 to 999 frames.");
              else{
                ImGui::TextDisabled("Holds for %d frames, then returns to standing. Use on the ground only.",hold);
                ImGui::TextUnformatted(generated.c_str());
                if(!body[0] && ImGui::SmallButton("Edit as script")){
                  snprintf(body,sizeof body,"%s",generated.c_str());mode=0;
                }
              }
            }else if(mode==2)ImGui::Text("Source   %s",source.c_str());
            else{
              ImGui::TextDisabled("Enter the body. The editor adds beginState and endState.");
              ImGui::InputTextMultiline("##state_body",body,sizeof body,ImVec2(410*S,133*S),ImGuiInputTextFlags_AllowTabInput);
              if(!mode)ImGui::TextDisabled("A sprite alone can hold forever. Include an exit or use Grounded pose.");
            }
            const bool object=mode==1 || (mode==2 && obj);
            const auto& names=object?s.obj_states:s.states;
            const bool taken=std::find(names.begin(),names.end(),std::string(label))!=names.end();
            const bool stale=owner!=s.chr || project!=mod_projects::current.load() || side!=ownerSide;
            if(stale) ImGui::TextDisabled("Selection changed. Reopen New state.");
            else if(taken)ImGui::TextDisabled("This name is already in use.");
            else if(label[0] && !box_editor::author::nameOk(label))ImGui::TextDisabled("Use letters, digits or underscores.");
            if(object && s.obj_states.empty())ImGui::TextDisabled("Wait for the object script.");
            ImGui::BeginDisabled(taken || stale || !box_editor::author::nameOk(label) ||
              (mode==3?generated.empty():mode==2?!canCopy:!body[0]) || (object && s.obj_states.empty()));
            if(ImGui::Button("Create and open")){
              box_editor::newState(side,owner,std::string(object?"obj:":"")+label,mode==3?generated:mode==2?source:std::string(body),mode==2);
              ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();ImGui::SameLine();
            if(ImGui::Button("Cancel"))ImGui::CloseCurrentPopup();
            ImGui::TextDisabled("To use it, open a fighter move and select a sprite line, then Link new state.");
            ImGui::PopTextWrapPos();ImGui::EndPopup();
          }
          if (!v.new_units.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("%d new", static_cast<int>(v.new_units.size()));
            row_end();
            if (ImGui::IsItemHovered()) {
              std::string all;
              for (const std::string& n : v.new_units) all += n + "\n";
              ImGui::SetTooltip("%sStates and routines the game's file doesn't have. Each line says whether it is in the running game. Make mod pak adds them to the pak too.", all.c_str());
            }
          }
        }
    }
    void export_rows(const std::string (&picked_move)[2]) {
        {
          const std::string exp_key = !picked_move[side].empty() ? picked_move[side] : s.selected;
          std::string exp_name = exp_key;
          for (const char* pre : {box_editor::kCommonObjPrefix, box_editor::kObjectPrefix, box_editor::kSharedPrefix})
            if (exp_name.rfind(pre, 0) == 0) exp_name = exp_name.substr(strlen(pre));
          const std::string exp_label = "Save " + (exp_name.empty() ? std::string("move") : exp_name) + " as text";
          ImGui::SameLine();
          ImGui::BeginDisabled(exp_key.empty());
          if (ImGui::SmallButton((exp_label + "###be_export_move").c_str())) box_editor::exportMove(side, exp_key);
          ImGui::EndDisabled();
          if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", exp_key.empty() ? "Click a move in the list once to pick it, then save it."
                                                    : "Writes the picked move as a .bbs text file in StriveLabs_scripts. Click another move in the list to pick that one.");
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Make mod pak")) box_editor::exportPak(side);
        if (ImGui::IsItemHovered() && mod_projects::current.load()) ImGui::SetTooltip("Writes this project's gameplay pak in its scripts/export folder. Colors bake separately.");
        else if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Writes %s's whole script file with every script change made here (loaded moves, changed lines, shared routines)\n"
                            "as a real game file and a .pak, into StriveLabs_scripts/export/%s/.\n"
                            "Put the .pak and its .sig in the game's Paks/~mods folder to use it without the editor, or send both to a friend.\n"
                            "A script pak changes the character in every mode, online too: both players need the same one.\n"
                            "Box changes are in it too.", s.chr.c_str(), s.chr.c_str());
    }
    void history_row() {
        ImGui::BeginDisabled(!v.can_undo);
        ImGui::SameLine();
        if (ImGui::SmallButton("Undo")) box_editor::undo();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Ctrl+Z\nTakes back the last change made anywhere in the editor: boxes, script lines, loaded files.");
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!v.can_redo);
        ImGui::SameLine();
        if (ImGui::SmallButton("Redo")) box_editor::redo();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Ctrl+Y or Ctrl+Shift+Z");
        ImGui::EndDisabled();
        ImGui::BeginDisabled(v.history.size() < 2);
        ImGui::SameLine();
        if (ImGui::SmallButton("History")) ImGui::OpenPopup("be_history");
        row_end();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Every change made in the editor, newest first. Click one to go back to that point.");
        ImGui::EndDisabled();
        if (ImGui::BeginPopup("be_history")) {
          const int n = static_cast<int>(v.history.size());
          ImGui::TextDisabled("Click a change to go to that point. Greyed ones are undone.");
          if (ImGui::BeginChild("be_history_list", ImVec2(420 * S, (std::min)(12.0f, static_cast<float>(n) + 0.5f) * ImGui::GetTextLineHeightWithSpacing()), true)) {
            for (int i = n - 1; i >= 0; i--) {
              ImGui::PushID(i);
              const bool undone = i > v.history_at;
              if (undone) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
              const std::string row = (i == 0 ? std::string("Start") : std::to_string(i) + ". " + v.history[static_cast<size_t>(i)]);
              if (ImGui::Selectable(row.c_str(), i == v.history_at)) box_editor::historyGo(i);
              if (undone) ImGui::PopStyleColor();
              ImGui::PopID();
            }
          }
          ImGui::EndChild();
          ImGui::EndPopup();
        }
        if (!io.WantTextInput && io.KeyCtrl && !io.KeyAlt &&
            (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) || !ImGui::IsWindowFocused(ImGuiFocusedFlags_AnyWindow))) {  // (also after a drag on the fighter)
          if (editor_keys::localCtrl('Z',io.KeyShift) && ImGui::IsKeyPressed(ImGuiKey_Z, false)) { if (io.KeyShift) box_editor::redo(); else box_editor::undo(); }
          else if (editor_keys::localCtrl('Y',io.KeyShift) && ImGui::IsKeyPressed(ImGuiKey_Y, false)) box_editor::redo();
        }
    }
    void extras() {
        if (ImGui::TreeNode("Screenshots")) {
          static const char* const kHide[] = {"Nobody", "Player 1", "Player 2"};
          static const char* const kBoxes[] = {"Both players", "Player 1 only", "Player 2 only"};
          static const char* const kStage[] = {"The stage", "Green", "Blue", "Red", "Black"};
          int hide = shot_tools::hiddenFighter(), boxes_of = shot_tools::boxes(), stage = shot_tools::stage();
          ImGui::SetNextItemWidth(150.0f);
          if (ImGui::Combo("Hide fighter", &hide, kHide, 3)) shot_tools::setHiddenFighter(hide);
          row_end();
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Hides that fighter, the models on them and their particle effects.\nAttacks and throws go through them while hidden.");
          ImGui::SetNextItemWidth(150.0f);
          if (ImGui::Combo("Boxes shown", &boxes_of, kBoxes, 3)) shot_tools::setBoxes(boxes_of);
          row_end();
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Whose boxes the box display draws, with their projectiles' and summons'.");
          ImGui::SetNextItemWidth(150.0f);
          if (ImGui::Combo("Background", &stage, kStage, 5)) shot_tools::setStage(stage);
          row_end();
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Hides the stage and puts a flat color behind the fight, for keying.");
          ImGui::TreePop();
        }
        {
          bool keep = v.keep || mod_projects::current.load()!=0;
          ImGui::BeginDisabled(mod_projects::current.load()!=0);
          if (ImGui::Checkbox("Keep edits for new fights", &keep)) box_editor::setKeep(keep);
          ImGui::EndDisabled();
          row_end();
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Puts your edits back on when a new training fight loads.\nEdits stay when this window closes. Reset all puts the game's boxes back.");
        }
        if (!v.edits.empty()) {
          int boxes = 0;
          for (const box_editor::EditedView& ev : v.edits) boxes += 1 + static_cast<int>(std::count(ev.boxes.begin(), ev.boxes.end(), ','));
          const std::string head = "Edited (" + std::to_string(v.edits.size()) + (v.edits.size() == 1 ? " sprite, " : " sprites, ") + std::to_string(boxes) + (boxes == 1 ? " box)" : " boxes)") + "###be_edited";
          if (ImGui::TreeNode(head.c_str())) {
            for (size_t k = 0; k < v.edits.size(); k++) {
              const box_editor::EditedView& ev = v.edits[k];
              ImGui::PushID(static_cast<int>(k));
              if (ImGui::SmallButton("Reset")) box_editor::resetSprite(ev.chr, ev.sprite, ev.move);
              ImGui::SameLine();
              ImGui::Text("%s  %s", ev.sprite.c_str(), ev.boxes.c_str());
              ImGui::PopID();
            }
            if (ImGui::SmallButton("Reset all")) box_editor::resetAll();
            ImGui::TreePop();
          }
        }
    }
    void move_panel();
    void move_list(std::string (&picked_move)[2]) {
        ImGui::Separator();
        static char filter[64] = "";
        static int list_kind = 0;
        const std::vector<std::string> fav_keys = s.present ? box_editor::favourites(s.chr) : std::vector<std::string>();
        const std::vector<std::string> recent_keys = s.present ? box_editor::recent(s.chr) : std::vector<std::string>();
        auto is_fav = [&](const std::string& key) { return std::find(fav_keys.begin(), fav_keys.end(), key) != fav_keys.end(); };
        const bool star_glyph = ImGui::GetFont() && ImGui::GetFont()->FindGlyphNoFallback(static_cast<ImWchar>(0x2605)) != nullptr;
        const char* const fav_mark = star_glyph ? "\xE2\x98\x85" : "fav";
        {
          static const char* const kinds[] = {"Moves", "Routines", "Objects", "Shared", "Favourites", "Recent", "Shared objects", "EX channels"};
          static const int kind_order[] = {0, 1, 7, 2, 3, 6, 4, 5};
          static const char* const tips[] = {
              "The fighter's moves (states).",
              "The routines the moves call, in this fighter's script file.\nRoundInit holds the move definitions: each move's input, stance and whether it's a follow-up.",
              "The states of this fighter's objects (projectiles, effects), from its second script file.\nOpen one to read or edit it without spawning the object.",
              "The routines of the common script: every character's moves call them.\nOpen one to read or change it. A change makes your own copy of it, for both fighters; Put the game's routine back undoes it.",
              "Everything you starred in its panel: this fighter's moves, routines and objects, and shared routines.\nKept in StriveLabs_scripts/favourites.txt.",
              "The last 20 opened for this fighter (and shared routines), most recent first.\nKept in StriveLabs_scripts/recent.txt.",
              "The states of the common script's objects (finish cameras, shared effects): every character creates them.\n"
              "Open one to read or change it. A change applies to every character that creates it, for both fighters; Reset move puts the game's back.",
              "Moves and routines with EX or forearm commands in this fighter's base script. Search by channel, property or known bone. Open an entry to inspect the active script."};
          const size_t counts[] = {s.states.size(), s.routines.size(), s.obj_states.size(), v.shared_routines.size(), fav_keys.size(), recent_keys.size(), v.shared_objects.size(), s.ex_scripts?s.ex_scripts->size():0};
          static_assert(std::size(kinds)==std::size(tips) && std::size(kinds)==std::size(counts) && std::size(kinds)==std::size(kind_order));
          list_kind = std::clamp(list_kind, 0, int(std::size(kinds))-1);
          std::string items[std::size(kinds)];
          float widest = 0;
          for (int k = 0; k < int(std::size(kinds)); k++) {
            items[k] = std::string(kinds[k]) + " " + std::to_string(counts[k]);
            widest = (std::max)(widest, ImGui::CalcTextSize(items[k].c_str()).x);
          }
          const float combo_w = widest + ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.x * 2 + 4 * S;
          ImGui::SetNextItemWidth(combo_w);
          if (ImGui::BeginCombo("##be_kind", items[list_kind].c_str())) {
            for (const int k : kind_order) {
              if (ImGui::Selectable(items[k].c_str(), list_kind == k)) list_kind = k;
              if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tips[k]);
            }
            ImGui::EndCombo();
          }
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tips[list_kind]);
          const float min_search = 120 * S;
          if (ImGui::GetContentRegionAvail().x - combo_w - ImGui::GetStyle().ItemSpacing.x >= min_search) ImGui::SameLine();
          ImGui::SetNextItemWidth((std::max)(min_search, ImGui::GetContentRegionAvail().x));
          ImGui::InputTextWithHint("##be_filter", list_kind==7?"ex0, rotation, forearm...":"Name or label", filter, sizeof(filter));
        }
        ImGui::TextDisabled("Click: pick   Double-click: open   Right-click: label");
        row_end();
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Click a move once to pick it (Save as text writes the picked one). Double-click opens it in its own panel.\n"
                            "Right-click a move to give it your own label.\nLabels are kept in StriveLabs_scripts/move_labels.txt. The game's script isn't changed.");
        if (!s.note.empty()) ImGui::TextDisabled("%s", s.note.c_str());
        if (!label_err.empty()) ImGui::TextDisabled("%s", label_err.c_str());
        const float foot = ImGui::GetTextLineHeightWithSpacing() * 2.2f;
        if (ImGui::BeginChild("be_moves", ImVec2(0, -foot), true)) {
          auto lower = [](std::string t) {
            for (auto& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return t;
          };
          const std::string low_f = lower(filter);
          auto matches = [&](const std::string& n, const std::string& key) {
            if (low_f.empty() || lower(n).find(low_f) != std::string::npos) return true;
            const std::string* lb = label_of(key);
            return lb && lower(*lb).find(low_f) != std::string::npos;
          };
          static char label_buf[64] = "";
          auto button_color = [](const std::string& n, ImVec4& col) {
            if (n.compare(0, 6, "NmlAtk") != 0) return false;
            size_t k = 6;
            if (n.compare(k, 3, "Air") == 0) k += 3;
            const size_t digits = k;
            while (k < n.size() && n[k] >= '0' && n[k] <= '9') k++;
            if (k == digits || k >= n.size()) return false;
            if (k + 1 < n.size() && std::islower(static_cast<unsigned char>(n[k + 1]))) return false;
            switch (n[k]) {
              case 'A': col = ImVec4(1.0f, 0.55f, 0.8f, 1); return true;
              case 'B': col = ImVec4(0.4f, 0.65f, 1.0f, 1); return true;
              case 'C': col = ImVec4(0.45f, 0.9f, 0.5f, 1); return true;
              case 'D': col = ImVec4(1.0f, 0.4f, 0.4f, 1); return true;
              case 'E': col = ImVec4(1.0f, 0.65f, 0.25f, 1); return true;
            }
            return false;
          };
          auto move_row = [&](const std::string& n, const std::string& key, bool running) {
            const std::string* lb = label_of(key);
            const bool open_one = key == s.selected;
            ImVec4 button(0.55f, 0.8f, 1.0f, 1);
            const bool normal = button_color(n, button);
            const bool tinted = running || normal;
            if (tinted) ImGui::PushStyleColor(ImGuiCol_Text, editorInk(running ? ImVec4(1.0f, 0.85f, 0.3f, 1) : button));
            if (ImGui::Selectable(n.c_str(), key == picked_move[side], ImGuiSelectableFlags_AllowDoubleClick)) {
              picked_move[side] = key;
              if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !open_one) { box_editor::selectState(side, key); back_to[side].clear(); }
            }
            if (tinted) ImGui::PopStyleColor();
            if (n == "RoundInit" && ImGui::IsItemHovered()) ImGui::SetTooltip("The move definitions: each move's input, stance and whether it's a follow-up.");
            if (ImGui::BeginPopupContextItem("be_label")) {
              ImGui::TextDisabled("Your label for %s", n.c_str());
              if (ImGui::IsWindowAppearing()) {
                snprintf(label_buf, sizeof(label_buf), "%s", lb ? lb->c_str() : "");
                ImGui::SetKeyboardFocusHere();
              }
              ImGui::SetNextItemWidth(240 * S);
              bool done = ImGui::InputTextWithHint("##be_label_text", "Label", label_buf, sizeof(label_buf), ImGuiInputTextFlags_EnterReturnsTrue);
              ImGui::SameLine();
              if (ImGui::SmallButton("Save")) done = true;
              ImGui::SameLine();
              if (ImGui::SmallButton("Clear")) { label_buf[0] = 0; done = true; }
              if (done) {
                label_err = box_editor::setMoveLabel(s.chr, key, label_buf) ? "" : kLabelErr;
                ImGui::CloseCurrentPopup();
              }
              ImGui::EndPopup();
            }
            if (open_one) {
              ImGui::SameLine();
              ImGui::TextDisabled("(open)");
            }
            if (std::find(s.new_keys.begin(), s.new_keys.end(), key) != s.new_keys.end()) {
              ImGui::SameLine();
              ImGui::TextColored(editorInk(ImVec4(0.45f, 0.9f, 0.55f, 1)), "new");
              if (ImGui::IsItemHovered()) ImGui::SetTooltip("From a file you loaded: the game's own script doesn't have it.");
            }
            if (is_fav(key)) {
              ImGui::SameLine();
              ImGui::TextDisabled("%s", fav_mark);
            }
            if (lb) {
              ImGui::SameLine();
              ImGui::TextColored(editorInk(button), "%s", lb->c_str());
            }
          };
          auto kind_of = [&](const std::string& key) -> int {
            if (key.rfind(box_editor::kCommonObjPrefix, 0) == 0)
              return std::find(v.shared_objects.begin(), v.shared_objects.end(), key.substr(std::strlen(box_editor::kCommonObjPrefix))) != v.shared_objects.end() ? 5 : -1;
            if (key.rfind(box_editor::kSharedPrefix, 0) == 0) return 4;
            if (key.rfind(box_editor::kObjectPrefix, 0) == 0) {
              const std::string n = key.substr(std::strlen(box_editor::kObjectPrefix));
              if (std::find(s.obj_states.begin(), s.obj_states.end(), n) != s.obj_states.end()) return 2;
              if (std::find(s.obj_routines.begin(), s.obj_routines.end(), n) != s.obj_routines.end()) return 3;
              return -2;
            }
            if (std::find(s.states.begin(), s.states.end(), key) != s.states.end()) return 0;
            if (std::find(s.routines.begin(), s.routines.end(), key) != s.routines.end()) return 1;
            return -1;
          };
          auto saved_list = [&](std::vector<std::string> keys, bool sort, int id0) {
            static const char* const words[6] = {"move", "routine", "object", "object routine", "shared", "shared object"};
            if (sort)
              std::stable_sort(keys.begin(), keys.end(), [&](const std::string& x, const std::string& y) {
                const int kx = kind_of(x), ky = kind_of(y);
                const int ox = kx < 0 ? (kx == -2 ? 2 : 0) : kx, oy = ky < 0 ? (ky == -2 ? 2 : 0) : ky;
                return ox != oy ? ox < oy : x < y;
              });
            if (keys.empty()) ImGui::TextDisabled("%s", sort ? "Nothing starred yet: open a move or routine and click Favourite in its panel." : "Nothing opened yet for this fighter.");
            for (size_t i = 0; i < keys.size(); i++) {
              const std::string& key = keys[i];
              std::string n = key;
              for (const char* pre : {box_editor::kCommonObjPrefix, box_editor::kObjectPrefix, box_editor::kSharedPrefix})
                if (n.rfind(pre, 0) == 0) n = n.substr(std::strlen(pre));
              if (!matches(n, key)) continue;
              const int k = kind_of(key);
              ImGui::PushID(id0 + static_cast<int>(i));
              if (k < 0) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
              move_row(n, key, false);
              if (k < 0) ImGui::PopStyleColor();
              ImGui::SameLine();
              ImGui::TextDisabled("%s", k >= 0 ? words[k] : k == -2 ? "object (not loaded yet)" : "not in the loaded script");
              ImGui::PopID();
            }
          };
          if (list_kind == 4) saved_list(fav_keys, true, 400000);
          if (list_kind == 5) saved_list(recent_keys, false, 500000);
          if (list_kind == 7) {
            namespace ex=box_editor::pose::ex;
            const bool known=std::any_of(std::begin(ex::channels),std::end(ex::channels),
                [&](const auto& b){return b.fighter==s.move_owner;});
            if(known && ImGui::TreeNode("Default body targets")){
              ImGui::TextWrapped("A channel can target a different bone for each property. Only commands present in the script can be edited here.");
              for(const auto& b:ex::channels)if(b.fighter==s.move_owner)
                ImGui::TextWrapped("%s %s   /   %s (%s)",b.track.data(),ex::property(b.op),b.label,b.bone.data());
              ImGui::TreePop();
            }
            int shown=0;
            if(s.ex_scripts)for(const auto& row:*s.ex_scripts){
              if(!matches(row.name,row.name) && lower(ex::describe(s.move_owner,row)).find(low_f)==std::string::npos &&
                 std::none_of(row.tracks.begin(),row.tracks.end(),[&](const auto& track){
                   const auto* b=ex::binding(s.move_owner,track.second,track.first);
                   return b && lower(std::string(b->bone)).find(low_f)!=std::string::npos;
                 }))continue;
              ImGui::PushID(row.name.c_str());
              ++shown;
              move_row(row.name,row.name,!row.routine && row.name==s.state);
              const bool hovered=ImGui::IsItemHovered();
              ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
              ImGui::TextWrapped("%s",ex::summary(row).c_str());
              ImGui::PopStyleColor();
              if(hovered || ImGui::IsItemHovered()){
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+340*S);
                ImGui::TextUnformatted(ex::describe(s.move_owner,row).c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
              }
              ImGui::PopID();
            }
            if(!shown)ImGui::TextWrapped("%s",s.ex_scripts && !s.ex_scripts->empty()?
                "No matches. Try a channel such as ex0 or clear the search.":
                "This fighter's base script has no EX commands. Use the Animation Editor for ordinary joints.");
          }
          if (list_kind == 0)
            for (int i = 0; i < static_cast<int>(s.states.size()); i++) {
              const std::string& n = s.states[static_cast<size_t>(i)];
              if (!matches(n, n)) continue;
              ImGui::PushID(i);
              move_row(n, n, n == s.state && n != "CmnActStand");
              ImGui::PopID();
            }
          if (list_kind == 1) {  // the routines (RoundInit: the move definitions, inputs and follow-ups)
            if (s.routines.empty()) ImGui::TextDisabled("No routines in this fighter's script file.");
            for (int i = 0; i < static_cast<int>(s.routines.size()); i++) {
              const std::string& n = s.routines[static_cast<size_t>(i)];
              if (!matches(n, n)) continue;
              ImGui::PushID(100000 + i);
              move_row(n, n, false);
              ImGui::PopID();
            }
          }
          if (list_kind == 2) {
            if (s.obj_states.empty()) {
              ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
              ImGui::TextWrapped("%s", s.obj_note.c_str());
              ImGui::PopStyleColor();
            }
            for (int i = 0; i < static_cast<int>(s.obj_states.size()); i++) {
              const std::string& n = s.obj_states[static_cast<size_t>(i)];
              const std::string key = box_editor::kObjectPrefix + n;
              if (!matches(n, key)) continue;
              bool out = false;
              for (const box_editor::ObjView& o : s.objects) out |= o.state == n;
              ImGui::PushID(200000 + i);
              move_row(n, key, out);
              ImGui::PopID();
            }
          }
          if (list_kind == 3) {
            if (v.shared_routines.empty()) ImGui::TextDisabled("The common script isn't loaded yet.");
            for (int i = 0; i < static_cast<int>(v.shared_routines.size()); i++) {
              const std::string& n = v.shared_routines[static_cast<size_t>(i)];
              const std::string key = box_editor::kSharedPrefix + n;
              if (!matches(n, key)) continue;
              ImGui::PushID(300000 + i);
              move_row(n, key, false);
              ImGui::PopID();
            }
          }
          if (list_kind == 6) {
            if (v.shared_objects.empty()) ImGui::TextDisabled("The common script isn't loaded yet.");
            for (int i = 0; i < static_cast<int>(v.shared_objects.size()); i++) {
              const std::string& n = v.shared_objects[static_cast<size_t>(i)];
              const std::string key = box_editor::kCommonObjPrefix + n;
              if (!matches(n, key)) continue;
              ImGui::PushID(600000 + i);
              move_row(n, key, false);
              ImGui::PopID();
            }
          }
        }
        ImGui::EndChild();
    }
    void move_head() {
          {
            static char move_label[64] = "";
            const bool label_editing = ImGui::GetActiveID() == ImGui::GetID("##be_move_label");
            const std::string* lb = label_of(s.selected);
            if (!label_editing) snprintf(move_label, sizeof(move_label), "%s", lb ? lb->c_str() : "");
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("Label");
            ImGui::SameLine(60 * S);
            ImGui::SetNextItemWidth(260 * S);
            ImGui::InputTextWithHint("##be_move_label", "Your own name for this move", move_label, sizeof(move_label));
            if (ImGui::IsItemDeactivatedAfterEdit()) label_err = box_editor::setMoveLabel(s.chr, s.selected, move_label) ? "" : kLabelErr;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Shown next to the move in the list, and the search finds it.\nThe game's script isn't changed.");
            ImGui::SameLine(340 * S);
            ImGui::BeginDisabled(back_to[side].empty());
            if (ImGui::SmallButton("Back##be_back") && !back_to[side].empty()) {
              const std::string to = back_to[side].back();
              back_to[side].pop_back();
              box_editor::selectState(side, to);
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
              if (back_to[side].empty()) ImGui::SetTooltip("After you open a routine from a call line, this takes you back.");
              else ImGui::SetTooltip("Back to %s", back_to[side].back().c_str());
            }
            ImGui::SameLine();
            const bool fav_on = box_editor::isFavourite(s.chr, s.selected);
            const bool star_glyph = ImGui::GetFont() && ImGui::GetFont()->FindGlyphNoFallback(static_cast<ImWchar>(0x2605)) != nullptr;
            if (fav_on) appearance::pushAccentButton();
            if (ImGui::SmallButton(star_glyph ? (fav_on ? "\xE2\x98\x85##be_fav" : "\xE2\x98\x86##be_fav") : "Favourite##be_fav")) box_editor::setFavourite(s.chr, s.selected, !fav_on);
            row_end();
            if (fav_on) appearance::popAccentButton();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", fav_on ? "In your Favourites list. Click to take it out." : "Keeps this in the Favourites list.");
          }
    }
    void shared_notes(const bool sel_shared, const bool sel_cmnobj) {
          if (sel_shared) {
            ImGui::PushStyleColor(ImGuiCol_Text, editorInk(ImVec4(1.0f, 0.78f, 0.35f, 1)));
            ImGui::TextWrapped("Shared routine: every character that calls it runs it, for both fighters. Any change here makes your own copy of it "
                               "(Save as text and From file... work too). Your copy can break moves of any character, runs only in training, and stays until you put the game's routine back. "
                               "If the game seems off afterwards, put the game's routine back first.");
            ImGui::PopStyleColor();
            const bool has_copy = !s.sel_loaded.empty() && s.sel_loaded != "4.06 R.I.S.C. rules";
            ImGui::BeginDisabled(!has_copy);
            if (ImGui::SmallButton("Put the game's routine back")) box_editor::resetMove(side, s.selected);
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
              ImGui::SetTooltip("%s", !has_copy ? "No copy of yours is loaded for this routine." : "Takes your copy off: the game's own routine runs again.");
          }
          if (sel_cmnobj) {
            ImGui::PushStyleColor(ImGuiCol_Text, editorInk(ImVec4(1.0f, 0.78f, 0.35f, 1)));
            ImGui::TextWrapped("Shared object: every character that creates it runs these lines, for both fighters. A change here stays until Reset move, "
                               "and runs only in training. Objects already out keep the old lines; the next one created runs yours.");
            ImGui::PopStyleColor();
          }
    }
#include "ex_rotations.inc"
#include "pose_handles.inc"
#include "animation_workspace.inc"
    void pose_popup(int frame,int through) {
      using namespace box_editor::pose;
      static Plan p;
      static Pose saved{};
      static box_editor::pose::Clip sequence;
      static std::string source;
      static int owner=-1;
      ImGui::SameLine();
      if(ImGui::SmallButton("Pose...")) {
        p=inspect(s,frame,through); owner=side;
        ImGui::OpenPopup("be_pose");
      }
      if(ImGui::IsItemHovered()) ImGui::SetTooltip("Click or drag across frames to set a pose range. The final sprite is reserved for release.");
      ImGui::SetNextWindowSizeConstraints(ImVec2(345*S,0),ImVec2(470*S,ImGui::GetIO().DisplaySize.y*.85f));
      if(!ImGui::BeginPopup("be_pose")) return;
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+325*S);
      ImGui::Text("Pose    /    %s",s.selected.c_str());
      ImGui::Separator();
      if(!p.error.empty()) ImGui::TextWrapped("%s",p.error.c_str());
      else if(owner!=side || p.fighter!=s.move_owner || p.state!=s.selected ||
              p.version!=s.move_version || p.before!=s.sel_code || p.sprites.size()!=s.sel_frames.cells.size())
        ImGui::TextWrapped("The move changed. Close this window and reopen Pose.");
      else {
        auto& d=p.draft;
        const auto& cells=s.sel_frames.cells;
        auto label=[&](int i) {
          const auto& cell=cells[i];
          return "F"+std::to_string(cell.first+1)+"-"+std::to_string(cell.first+cell.dur)+"   "+cell.sprite;
        };
        auto choose=[&](const char* title,int current,int low) {
          ImGui::PushID(title);
          ImGui::TextUnformatted(title); ImGui::SameLine(105*S);
          ImGui::SetNextItemWidth(214*S);
          if(ImGui::BeginCombo("##sprite",label(current).c_str())) {
            for(int i=low;i<int(cells.size())-1;++i) {
              if(ImGui::Selectable(label(i).c_str(),i==current)) current=i;
              if(i==current) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
          }
          ImGui::PopID();
          return current;
        };
        d.first=choose("From",d.first,0);
        d.stop=1+choose("Through",(std::max)(d.first,d.stop-1),d.first);
        const char* names[]={"Head","Chest","L shoulder","R shoulder","L upper arm","R upper arm","L hand","R hand",
                            "L thigh","R thigh","L knee","R knee","L foot","R foot",
                            ex::forearmName(p.fighter,false),ex::forearmName(p.fighter,true)};
        static_assert(std::size(names)==box_editor::pose::count);
        const auto applied=copySequence(p);
        ImGui::TextDisabled("F%d-%d    /    %d sprites    /    %d frames",cells[d.first].first+1,cells[d.stop].first,
                            d.stop-d.first,cells[d.stop].first-cells[d.first].first);
        ImGui::BeginDisabled(applied.steps.empty() || d.stop-d.first>512);
        if(ImGui::SmallButton("Copy sequence")) sequence=applied;
        ImGui::EndDisabled();
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
          ImGui::SetTooltip("Copy the applied rotations and pauses in this range. Apply new changes first.");
        ImGui::SameLine();
        ImGui::BeginDisabled(sequence.steps.empty());
        if(ImGui::SmallButton("Fit sequence")) { p.clip=sequence; p.mode=Fit; }
        ImGui::EndDisabled();
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
          ImGui::SetTooltip("Preview the copied poses at this move's sprite boundaries. Timing and boxes stay the same.");
        ImGui::SameLine();
        if(ImGui::SmallButton("Clear range")) { d.values={}; p.mode=Hold; }
        if(!sequence.steps.empty() && p.mode!=Fit) ImGui::TextDisabled("%s    /    %d steps",sequence.name.c_str(),int(sequence.steps.size()));
        if(p.mode==Fit) {
          std::vector<Pose> fitted;
          if(preview(p,fitted).empty()) {
            ImGui::Separator();
            ImGui::Text("From %s    /    %d steps",p.clip.name.c_str(),int(p.clip.steps.size()));
            int k=0;
            ImGui::BeginChild("##fit_preview",ImVec2(320*S,(std::min)(160.0f,26.0f*float(p.clip.steps.size())+8)*S));
            while(k<int(fitted.size())) {
              int end=k+1;
              while(end<int(fitted.size()) && fitted[k]==fitted[end]) ++end;
              int joints=0;
              for(const auto& row:fitted[k]) if(row!=Angles{}) ++joints;
              ImGui::Text("F%d-%d",cells[d.first+k].first+1,cells[d.first+end].first);
              ImGui::SameLine(105*S);
              if(joints) {
                if(joints==1) {
                  for(int j=0;j<box_editor::pose::count;++j) if(fitted[k][j]!=Angles{}) {
                    const auto& a=fitted[k][j];
                    ImGui::Text("%s  %d / %d / %d",names[j],a[0],a[1],a[2]);
                  }
                } else ImGui::Text("%d joints",joints);
                if(ImGui::IsItemHovered()) {
                  ImGui::BeginTooltip();
                  ImGui::TextDisabled("Turn / Tilt / Nod");
                  for(int j=0;j<box_editor::pose::count;++j) if(fitted[k][j]!=Angles{}) {
                    const auto& a=fitted[k][j];
                    ImGui::Text("%s   %d / %d / %d",names[j],a[0],a[1],a[2]);
                  }
                  ImGui::EndTooltip();
                }
              }
              else ImGui::TextDisabled("Neutral");
              k=end;
            }
            ImGui::EndChild();
            ImGui::TextWrapped("Replace rotations in this range only. Sprite lengths and boxes stay the same.");
          }
          if(ImGui::SmallButton("Back to angles")) p.mode=Hold;
        } else {
          ImGui::TextUnformatted("Shape"); ImGui::SameLine(105*S);
          ImGui::SetNextItemWidth(214*S);
          const char* curves[]={"Hold","Build up","Fade out"};
          int curve=int(p.mode);
          if(ImGui::Combo("##shape",&curve,curves,3)) p.mode=static_cast<box_editor::pose::Mode>(curve);
          if(ImGui::IsItemHovered()) ImGui::SetTooltip("Build up increases rotation toward the last sprite. Fade out starts at full strength. Both follow sprite durations.");
          ImGui::Separator();
          static int group=0;
          ImGui::RadioButton("Upper body",&group,0); ImGui::SameLine();
          ImGui::RadioButton("Legs",&group,1);
          ImGui::TextDisabled("Degrees"); ImGui::SameLine(113*S); ImGui::TextDisabled("Turn"); ImGui::SameLine(180*S);
          ImGui::TextDisabled("Tilt"); ImGui::SameLine(240*S); ImGui::TextDisabled("Nod");
          for(int j=0;j<box_editor::pose::count;++j) {
            if(pose_guide::isLeg(j)!=(group==1))continue;
            ImGui::PushID(j);
            ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(names[j]); ImGui::SameLine(105*S);
            ImGui::SetNextItemWidth(180*S);
            ImGui::DragInt3("##angle",d.values[j].data(),.4f,-90,90,"%d",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SameLine();
            if(ImGui::SmallButton("0")) d.values[j]={};
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("Reset %s",names[j]);
            ImGui::PopID();
          }
          ImGui::Separator();
          ImGui::BeginDisabled(d.values==Pose{});
          if(ImGui::SmallButton("Copy angles")) { saved=d.values; source=p.fighter+" / "+p.state; }
          ImGui::EndDisabled(); ImGui::SameLine();
          ImGui::BeginDisabled(source.empty());
          if(ImGui::SmallButton("Paste angles")) d.values=saved;
          ImGui::EndDisabled();
          if(!source.empty()) ImGui::TextDisabled("Copied from %s",source.c_str());
          if(p.mode!=Hold) ImGui::TextDisabled("%s over %d sprites",curves[int(p.mode)],d.stop-d.first);
          else ImGui::TextDisabled("Each joint rotates around its own axes.");
        }
        if(applied.steps.size()>1 && p.mode!=Fit && d.values!=Pose{})
          ImGui::TextWrapped("Applying will replace %d steps. Copy sequence keeps them together.",int(applied.steps.size()));
        else if(!applied.steps.empty() && p.mode!=Fit)
          ImGui::TextWrapped("This range contains rotations. Applying replaces them within the range.");
        p.armAnimation=p.fighter!="BED" && (changesForearm(p) || (p.keysOnly && changesUpper(p)));
        const auto err=p.armAnimation?armKeyError(p):validatePose(p);
        if(!err.empty()) ImGui::TextWrapped("%s",err.c_str());
        ImGui::BeginDisabled(!err.empty());
        if(legs(p) || p.armAnimation || p.fighter=="BED") ImGui::TextWrapped("Animation export only. Shared sprites change wherever used. Live playback stays unchanged.");
          if(ImGui::Button(p.fighter=="BED"?"Export machine pose":p.armAnimation?"Export pose":legs(p)?"Export leg pose":p.mode==Fit?"Apply sequence":d.values==Pose{} && !applied.steps.empty()?"Remove pose":"Apply pose")) {
          box_editor::pose::apply(side,p); ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled(); ImGui::SameLine();
      }
      if(ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
      ImGui::PopTextWrapPos();
      ImGui::EndPopup();
    }
    void move_transfer(int frame,int through) {
      using namespace box_editor::transfer;
      static Move copied, target;
      static int chosen = 0, eligible = 0;
      if (s.sel_kind != 0 || s.selected.empty() || s.sel_code.empty()) return;
      if (ImGui::SmallButton("Copy move")) copied = capture(s);
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("Keep this move in the editor. Open another move on either side to paste.");
      ImGui::SameLine();
      ImGui::BeginDisabled(!copied.valid());
      if (ImGui::SmallButton("Paste move...")) {
        target = capture(s);
        eligible = options(copied,target);
        chosen = eligible & (Startup | Active | Recovery);
        ImGui::OpenPopup("be_transfer");
      }
      ImGui::EndDisabled();
      pose_popup(frame,through);
      if (copied.valid()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s / %s",copied.fighter.c_str(),copied.state.c_str());
      }
      ImGui::SetNextWindowSizeConstraints(ImVec2(340*S,0),ImVec2(470*S,ImGui::GetIO().DisplaySize.y*.82f));
      if (!ImGui::BeginPopup("be_transfer")) return;
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+320*S);
      ImGui::Text("From   %s / %s",copied.fighter.c_str(),copied.state.c_str());
      ImGui::Text("To        %s / %s",target.fighter.c_str(),target.state.c_str());
      ImGui::Separator();
      const bool fresh=target.valid() && target.fighter==s.move_owner && target.state==s.selected &&
                       target.version==s.move_version && target.code==s.sel_code;
      if (!fresh) ImGui::TextWrapped("The destination changed. Close this preview and reopen it.");
      else {
        bool entire = chosen == Entire;
        if (eligible & Entire) {
          if (ImGui::Checkbox("Replace entire move script",&entire)) chosen=entire ? Entire : eligible & 7;
        }
        if (entire) {
          ImGui::TextWrapped("Replaces the destination's script, including its edits, poses and calls. Keeps its name and input. Follow-ups still point to the original moves. Custom boxes are separate.");
        } else {
          ImGui::TextWrapped("Keep the destination's poses, weapon, boxes, inputs and effects. Choose which values to take.");
          auto option = [&](int bit, const char* label, int before, int after) {
            if (!(eligible & bit)) return;
            bool use=(chosen & bit)!=0;
            if (ImGui::Checkbox(label,&use)) chosen ^= bit;
            ImGui::SameLine(164*S);
            ImGui::Text("%d  to  %d",before,after);
          };
          if (!copied.timingError.empty() || !target.timingError.empty()) {
            ImGui::TextWrapped("%s",(!copied.timingError.empty()?copied:target).timingError.c_str());
          } else {
            const char* names[]={"Startup","Active","Recovery"};
            for (int i=0;i<3;i++) {
              const int a=target.phase[i].frames, b=copied.phase[i].frames;
              option(1<<i,names[i],a+(i==0),b+(i==0));
              if (a!=b && !(eligible & (1<<i))) ImGui::TextWrapped("%s stays as is. The timing won't fit the destination poses.",names[i]);
            }
          }
          option(Damage,"Damage",target.damage,copied.damage);
          option(Level,"Attack level",target.level,copied.level);
          if (!(eligible & ~Entire)) ImGui::TextWrapped("No different, compatible values found.");
          else ImGui::TextDisabled("Only different values with a direct match are shown.");
        }
      }
      ImGui::Separator();
      ImGui::BeginDisabled(!fresh || !chosen);
      if (ImGui::Button(chosen==Entire ? "Replace script" : "Apply selected")) {
        apply(side,make(copied,target,chosen));
        ImGui::CloseCurrentPopup();
      }
      ImGui::EndDisabled();
      ImGui::SameLine();
      if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
      ImGui::PopTextWrapPos();
      ImGui::EndPopup();
    }
    void move_files(const bool sel_obj, const bool sel_shared, const bool sel_cmnobj, const std::string& files_dir, const char* const kind_word) {
          ImGui::TextDisabled("%s", s.sel_current >= 0 ? "Playing now" : "Not playing");
          {  // (experimental) the move as it was in another battle version
            const auto& vs = s.sel_versions;
            if (vs.size() > 1) {
              ImGui::SameLine(150 * S);
              ImGui::TextDisabled("Version");
              ImGui::SameLine(210 * S);
              need_px(360 * S);
              ImGui::SetNextItemWidth(150 * S);
              std::string shown = s.sel_loaded.empty() ? "today's" : s.sel_loaded;
              for (const auto& vv : vs) if (s.sel_loaded.empty() && vv.now) shown = vv.label + " (today's)";
              if (ImGui::BeginCombo("##c2_ver", shown.c_str())) {
                for (const auto& vv : vs) {
                  const std::string item = vv.label + (vv.now ? " (today's)" : "");
                  if (ImGui::Selectable(item.c_str(), vv.label == s.sel_loaded)) box_editor::loadVersion(side, s.selected, vv.now ? std::string() : vv.folder);
                }
                ImGui::EndCombo();
              }
              if (ImGui::IsItemHovered())
                ImGui::SetTooltip("This %s as it was in an older battle version (the game keeps every version's scripts).\nReset move puts today's back.", kind_word);
            }
            if (!s.selected.empty()) {  // the move from a .bbs text file
              if (ImGui::SmallButton("Save as text")) box_editor::exportState(side);
              if (ImGui::IsItemHovered()) {
                const std::string into = sel_shared ? std::string("CMN") : sel_cmnobj ? std::string("CMN/objects") : sel_obj ? s.chr + "/objects" : s.chr;
                ImGui::SetTooltip("Writes this %s as a .bbs text file in StriveLabs_scripts/%s/.\nChange the file in any text editor, then From file... loads it.", kind_word, into.c_str());
              }
              ImGui::SameLine();
              const std::string from_dir = sel_cmnobj ? std::string("CMN/objects") : sel_obj ? s.chr + "/objects" : files_dir;
              if (ImGui::SmallButton("From file...")) file_ui::open_script(file_ui::Kind::Move,side,s,from_dir);
              if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Load this %s from a .bbs text file in StriveLabs_scripts/%s/ (Save as text writes one to start from).\n"
                                  "The file can hold one or many: a whole script file works, the one with this name is taken.\n"
                                  "You can add and remove lines in it. Reset move puts today's back.%s%s", kind_word, from_dir.c_str(),
                                  sel_obj || sel_cmnobj ? "\nObjects already out keep the old code: the next one put out runs the file." : "",
                                  s.sel_kind == 1 && s.selected == "RoundInit" ? "\nRoundInit runs when a round starts: a loaded copy shows from the next round start or training reset." : "");
              ImGui::SameLine();
              ImGui::BeginDisabled(s.sel_file.empty());
              if (ImGui::SmallButton("Reload file")) box_editor::loadMoveFile(side, s.selected, s.sel_file);
              row_end();
              ImGui::EndDisabled();
              if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                if (s.sel_file.empty()) ImGui::SetTooltip("Loads the file again after you change it in another program.\nLoad one with From file... first.");
                else ImGui::SetTooltip("Loads %s.bbs again, after you change it in another program.\nChanges you made here since then are undone.\n"
                                       "The reload hotkey (Controls page) does this for every move and routine loaded from a file.", s.sel_file.c_str());
              }
              ImGui::SameLine();
              ImGui::PushTextWrapPos(0.0f);
              using Playback=box_editor::SideView::Playback;
              if(s.playback==Playback::Preparing) ImGui::TextColored(editorInk(ImVec4(1,.82f,.32f,1)),"Preparing edit...");
              else if(s.playback==Playback::Ready) ImGui::TextColored(editorInk(ImVec4(.55f,.9f,.72f,1)),"Ready to replay");
              else if(s.playback==Playback::Unconfirmed) ImGui::TextDisabled("Playback unconfirmed");
              else ImGui::TextDisabled("%s", s.sel_loaded.empty() ? " " : ("Loaded: " + s.sel_loaded).c_str());
              if(s.playback!=Playback::Original && ImGui::IsItemHovered())
                ImGui::SetTooltip("The script updates first. Perform the move when its playback copy is ready.");
              ImGui::PopTextWrapPos();
              if (!s.sel_off.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("%s", s.sel_off.c_str());
                ImGui::PopStyleColor();
              }
            }
          }
    }
    void frame_strip(const box_editor::FramesView& fr, int& poseEnd, int& pick_frame, int& pick_line, int& scrolled_to) {
              const int pending=frame_pause::pending(side,s);
              const float q = 9 * S, gap = 1 * S, step = q + gap;
              const float hgt = q + 2 * ImGui::GetStyle().WindowPadding.y + ImGui::GetStyle().ScrollbarSize + 2 * S;  // (fits: no vertical bar)
              if (ImGui::BeginChild("be_strip", ImVec2(0, hgt), false, ImGuiWindowFlags_HorizontalScrollbar)) {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 o = ImGui::GetCursorScreenPos();
                static const int bar_state[] = {3, 4, 4, 6, 0};  // startup, active, on without hitbox, recovery, can act
                int hover = -1;
                const ImVec2 mp = ImGui::GetIO().MousePos;
                ImGui::InvisibleButton("##pose_span",ImVec2((std::max)(step,fr.total*step),q));
                const bool activated=ImGui::IsItemActivated();
                const bool dragging=ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left);
                const bool in_strip = ImGui::IsItemHovered() || (dragging && mp.y>=o.y-8*S && mp.y<o.y+q+8*S);
                const float clip0 = ImGui::GetWindowPos().x - step, clip1 = ImGui::GetWindowPos().x + ImGui::GetWindowSize().x;
                for (const box_editor::CellView& c : fr.cells)
                  for (int k = 0; k < c.dur; k++) {
                    const int f = c.first + k;
                    const ImVec2 a(o.x + f * step, o.y), b(a.x + q, a.y + q);
                    if (f == pick_frame) pick_line = c.line;
                    if (a.x < clip0 || a.x > clip1) continue;  // (off screen: not drawn)
                    ImU32 col = mv.bar_colors[bar_state[c.phase]];
                    if (c.phase == 2) col = (col & 0x00FFFFFF) | 0x70000000;  // (the attack is on, but this sprite has no hitbox)
                    dl->AddRectFilled(a, b, col);
                    if (k == 0) dl->AddLine(ImVec2(a.x - gap, a.y - 1 * S), ImVec2(a.x - gap, b.y + 1 * S), IM_COL32(0, 0, 0, 255), 1.5f * S);  // (a new sprite)
                    if(k==0 && c.line>=0 && size_t(c.line)+1<s.sel_script.size() &&
                       s.sel_script[size_t(c.line)+1].op==box_editor::pose::rotation)
                      dl->AddCircleFilled(ImVec2(a.x+q*.5f,a.y+q*.5f),2.35f*S,IM_COL32(245,247,255,255));
                    if (f == fr.now) dl->AddRect(ImVec2(a.x - 1 * S, a.y - 1 * S), ImVec2(b.x + 1 * S, b.y + 1 * S), IM_COL32(255, 255, 255, 255), 0, 0, 1.5f * S);
                    if (pick_frame>=0 && poseEnd>=0 && f>=(std::min)(pick_frame,poseEnd) && f<=(std::max)(pick_frame,poseEnd))
                      dl->AddLine(ImVec2(a.x,b.y+S),ImVec2(b.x,b.y+S),IM_COL32(255,220,80,255),2*S);
                    if(f==pending) dl->AddRectFilled(ImVec2(a.x+2*S,a.y+2*S),ImVec2(b.x-2*S,b.y-2*S),IM_COL32(63,255,225,255));
                    if (f == pick_frame) dl->AddRect(a, b, IM_COL32(255, 220, 80, 255), 0, 0, 1.5f * S);
                    if (in_strip && mp.x >= a.x && mp.x < a.x + step) hover = f;
                  }
                // Own the click so drag selection never moves the floating editor.
                static int anchor=-1;
                if (hover >= 0) {
                  for (const box_editor::CellView& c : fr.cells)
                    if (hover >= c.first && hover < c.first + c.dur) {
                      static const char* const ph[] = {"startup", "active", "attack on, but this sprite has no hitbox", "recovery", "can act again"};
                      ImGui::SetTooltip("Frame %d: %s (frame %d of %d)\n%s%s\nboxes: %s", hover + 1, c.sprite.c_str(), hover - c.first + 1, c.dur, ph[c.phase], c.held ? " (held until an event)" : "",
                                        c.hits < 0 ? "the box file wasn't found" : (std::to_string(c.hurts) + " hurt, " + std::to_string(c.hits) + " hit").c_str());
                    }
                  if (activated) {
                    anchor=hover;
                    pick_frame = pick_frame==hover && poseEnd<0 ? -1 : hover;
                    poseEnd=-1;
                    scrolled_to=-1;
                  }
                  if (dragging && anchor>=0) {
                    pick_frame=anchor;
                    poseEnd=hover==anchor?-1:hover;
                  }
                }
              }
              ImGui::EndChild();
    }
    void frame_sums(const box_editor::FramesView& fr) {
              {  // the frame data it adds up to
                int first_active = -1, last_active = -1, can_act = -1;
                for (const box_editor::CellView& c : fr.cells) {
                  if (c.phase == 1) { if (first_active < 0) first_active = c.first; last_active = c.first + c.dur - 1; }
                  if (c.phase == 4 && can_act < 0) can_act = c.first;
                }
                const auto r = slots({{"", "9999"}, {"frames   startup", "999"}, {"active", "999-999"}, {"can act", "999"}}, 1);
                need_px(r[3].value_end * S);
                ImGui::BeginGroup();  // (each in a measured slot)
                line_start();
                right(r[0].value_end, std::to_string(fr.total), false);
                at(r[1].label); ImGui::TextDisabled("frames");
                if (first_active >= 0) {
                  at(r[1].label + wid("frames   ")); ImGui::TextDisabled("startup");
                  right(r[1].value_end, std::to_string(first_active + 1), false);
                  field(r[2], "active", std::to_string(first_active + 1) + "-" + std::to_string(last_active + 1), true);
                }
                if (can_act >= 0) field(r[3], "can act", std::to_string(can_act + 1), true);
                ImGui::EndGroup();
                if (!fr.linear) ImGui::TextDisabled("then %s", fr.note.c_str());  // (its own line, there for every move)
                else ImGui::TextDisabled(" ");
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Worked out from the script (sprite frames, hit, recoveryState) and which sprites have hitboxes.\nCheck it against the frame bar. Click a frame to light its sprite line below.");
              }
    }
    void frame_edit(const box_editor::FramesView& fr, const int pick_frame) {
              {  // The frame data to edit, the attack level, and what it gives on block / on hit
                const float x0 = ImGui::GetCursorPosX();
                const float lw = ImGui::CalcTextSize("Level (other)").x + 8 * S, iw = 56 * S, colw = lw + iw + 12 * S;
                need_px(x0 + 3 * colw);
                auto num = [&](int col, const char* label, const char* id, int value, int lo, int hi, bool can, auto&& set) {
                  ImGui::SetCursorPosX(x0 + col * colw);
                  ImGui::AlignTextToFramePadding();
                  ImGui::TextDisabled("%s", label);
                  ImGui::SameLine(x0 + col * colw + lw);
                  int val = value;
                  ImGui::BeginDisabled(!can);
                  ImGui::BeginGroup();
                  ImGui::SetNextItemWidth(iw - kSpinW * S);
                  ImGui::InputInt(id, &val, 0, 0);
                  int to = value;
                  if (ImGui::IsItemDeactivatedAfterEdit() && can && val != value) to = std::clamp(val, lo, hi);
                  ImGui::SameLine(0, 0);
                  if (const int step = spin_buttons(id); step && can) to = std::clamp(to + step, lo, hi);
                  if (to != value) set(to);
                  ImGui::EndGroup();
                  ImGui::EndDisabled();
                };
                auto cellSet = [&](int cell, int delta) {  // a part's length: longer on its last sprite; shorter from its last sprite back
                  const int phase = fr.cells[static_cast<size_t>(cell)].phase;
                  std::vector<int> used;  // (a sprite line shown twice is changed once)
                  for (int i = cell; i >= 0 && delta != 0; i--) {
                    const box_editor::CellView& c = fr.cells[static_cast<size_t>(i)];
                    if (c.phase != phase && !(phase == 1 && c.phase == 2)) break;  // (active: its gaps without a hitbox too)
                    if (c.held || c.line < 0 || std::find(used.begin(), used.end(), c.line) != used.end()) continue;
                    used.push_back(c.line);
                    const int to = (std::max)(1, c.dur + delta);
                    if (to != c.dur) box_editor::setFrames(side, s.selected, s.sel_script[static_cast<size_t>(c.line)].offset, to);
                    delta -= to - c.dur;
                  }
                };
                auto editable = [&](int cell) { return cell >= 0 && !fr.cells[static_cast<size_t>(cell)].held; };
                if (fr.startup > 0) {
                  num(0, "Startup", "##c1_su", fr.startup, 1, 999, editable(fr.last_startup), [&](int v) { cellSet(fr.last_startup, v - fr.startup); });
                  ImGui::SameLine();
                  num(1, "Active", "##c1_ac", fr.active, 1, 999, editable(fr.last_active), [&](int v) { cellSet(fr.last_active, v - fr.active); });
                  ImGui::SameLine();
                  num(2, "Recovery", "##c1_rc", fr.recovery, 1, 999, editable(fr.last_recovery), [&](int v) { cellSet(fr.last_recovery, v - fr.recovery); });
                  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Longer: the part's last sprite gets the frames. Shorter: they come off its last sprite, then the ones before it (each keeps 1). Click a frame on the strip to change one sprite.");
                  // the attack level of each hit that sets one, then on block / on hit
                  for (size_t k = 0; k < fr.levels.size() && k < 3; k++) {
                    const auto& lv = fr.levels[k];
                    int own = 0, own_k = 0;  // (the move's own levels: numbered only if there are several, each a hit)
                    for (size_t q = 0; q < fr.levels.size(); q++) if (fr.levels[q].event.empty()) { own++; if (q < k) own_k++; }
                    const std::string label = !lv.event.empty() ? (lv.event == "HIT" ? std::string("Level (hit)") : std::string("Level (other)"))
                                              : own > 1 ? "Level " + std::to_string(own_k + 1) : std::string("Level");
                    num(static_cast<int>(k), label.c_str(), ("##c1_lv" + std::to_string(k)).c_str(), lv.level, 0, 4, true,
                        [&](int v) { box_editor::setLevel(side, s.selected, s.sel_script[static_cast<size_t>(lv.line)].offset, v); });
                    if (ImGui::IsItemHovered())
                      ImGui::SetTooltip(lv.event.empty() ? "Attack level (0-4): sets hitstun, blockstun and hitstop."
                                                         : "Attack level when %s happens (Sidewinder's clean hit, for one): (0-4), sets hitstun, blockstun and hitstop.",
                                        lv.event.c_str());
                    if (k + 1 < fr.levels.size() && k < 2) ImGui::SameLine();
                  }
                  if (fr.levels.empty()) ImGui::TextDisabled("Level: not set in this move's script");
                  else if (fr.levels.size() > 3) { ImGui::SameLine(); ImGui::TextDisabled("(+%d more in the script)", static_cast<int>(fr.levels.size()) - 3); }
                  auto adv = [](int v) { return (v > 0 ? "+" : "") + std::to_string(v); };
                  ImGui::SetCursorPosX(x0);
                  ImGui::TextDisabled("On block");
                  ImGui::SameLine(x0 + lw);
                  ImGui::TextUnformatted(fr.has_adv ? adv(fr.on_block).c_str() : fr.multi ? "multi-hit" : "varies");
                  ImGui::SameLine(x0 + colw);
                  ImGui::TextDisabled("On hit");
                  ImGui::SameLine(x0 + colw + lw);
                  ImGui::TextUnformatted(!fr.has_adv ? (fr.multi ? "multi-hit" : "varies") : fr.launches ? "launches" : adv(fr.on_hit).c_str());
                  if (ImGui::IsItemHovered() && fr.multi) ImGui::SetTooltip("Several hits (or levels): not worked out here. The frame bar has it.");
                  else if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", fr.launches ? "It has an attack angle, so the opponent floats: on hit depends on the float (see the frame bar)."
                                                       : "Against a standing opponent, from the first level's hitstun. Crouching: +1.");
                  ImGui::SameLine(x0 + 2 * colw);
                  if (ImGui::SmallButton("Reset move")) box_editor::resetMove(side, s.selected);
                  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Puts this move's script back as the game has it (edits, a loaded version or file)");
                  // the picked frame's sprite: its length
                  int pc = -1;
                  for (size_t k = 0; k < fr.cells.size(); k++)
                    if (pick_frame >= fr.cells[k].first && pick_frame < fr.cells[k].first + fr.cells[k].dur) pc = static_cast<int>(k);
                  if (pc >= 0) {
                    const box_editor::CellView& c = fr.cells[static_cast<size_t>(pc)];
                    num(0, "Sprite", "##c1_sp", c.dur, 1, 999, true, [&](int v) {
                      box_editor::setFrames(side, s.selected, s.sel_script[static_cast<size_t>(c.line)].offset, v);
                    });
                    if (c.held && ImGui::IsItemHovered())
                      ImGui::SetTooltip("The game shows this sprite until an event. A number here makes it end after that many frames instead.");
                    ImGui::SameLine(x0 + colw);
                    ImGui::TextDisabled("frames of %s%s", c.sprite.c_str(), s.sel_script[static_cast<size_t>(c.line)].edited ? " (edited)" : "");
                    row_end();
                  } else {
                    ImGui::SetCursorPosX(x0);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextDisabled("Click for timing. Drag across frames, then open Pose.");
                  }
                }
              }
    }
    static std::string bare(const std::string& key) {
          for (const char* pre : {box_editor::kCommonObjPrefix, box_editor::kObjectPrefix, box_editor::kSharedPrefix})
            if (key.rfind(pre, 0) == 0) return key.substr(std::strlen(pre));
          return key;
    }
    std::string created_key(const box_editor::InstrView& in) {
          if (in.op != 445 && in.op != 446) return {};
          for (const auto& a : in.argv) {
            if (a.kind != 3) continue;
            if (a.text.empty()) return {};
            if (std::find(s.obj_states.begin(), s.obj_states.end(), a.text) != s.obj_states.end()) return box_editor::kObjectPrefix + a.text;
            if (std::find(v.shared_objects.begin(), v.shared_objects.end(), a.text) != v.shared_objects.end()) return box_editor::kCommonObjPrefix + a.text;
            return {};
          }
          return {};
    }
    std::string routine_of(const box_editor::InstrView& in, const std::string& unit) {
          if ((in.op != 17 && in.op != 75) || in.call.empty()) return {};
          const bool u_obj = unit.rfind(box_editor::kObjectPrefix, 0) == 0;
          const bool u_shared = unit.rfind(box_editor::kSharedPrefix, 0) == 0 || unit.rfind(box_editor::kCommonObjPrefix, 0) == 0;
          if (u_obj && std::find(s.obj_routines.begin(), s.obj_routines.end(), in.call) != s.obj_routines.end()) return box_editor::kObjectPrefix + in.call;
          if (!u_shared && std::find(s.routines.begin(), s.routines.end(), in.call) != s.routines.end()) return in.call;
          if (in.call_shared) return box_editor::kSharedPrefix + in.call;
          return {};
    }
    void open_routine(const std::string& to) {
          if (to.empty() || to == s.selected) return;
          back_to[side].push_back(s.selected);
          if (back_to[side].size() > 32) back_to[side].erase(back_to[side].begin());
          box_editor::selectState(side, to);
    }
  };
  struct LineEd : BoxEd {
    const bool sel_obj, sel_shared, sel_cmnobj;
    const int pick_line;
    int& pick_frame;
    int& scrolled_to;
    int& edit_line;
    bool& paste_hover;
    bool& remove_hover;
    bool& remove_was;
    std::vector<int>& remove_rows;
    std::vector<uint8_t>& remove_code;
    std::string& remove_key;
    int& remove_hidden;
    std::string& edit_key;
    std::vector<std::string> (&inl_open)[2];
    const std::vector<ScriptRow>& rows;
    const std::vector<std::string>& file_keys;
    const bool whole;
    const int whole_shown;
    const box_editor::SideView::UnitView* const edit_unit;
    const bool edit_wait;
    const std::string& ek;
    const std::vector<box_editor::InstrView>& escript;
    const std::vector<uint8_t>& ecode;
    const std::string& ereset_words;
    const std::string& eunit_name;
    void line_replace(const box_editor::InstrView* in) {
                {  // the line as another instruction of its size (the button at a fixed place on the right)
                  const float bw = ImGui::CalcTextSize("Replace with...").x + ImGui::GetStyle().FramePadding.x * 2;
                  need_px(320 * S + ImGui::CalcTextSize("edited").x + 24 * S + bw + ImGui::CalcTextSize("Reset line").x + ImGui::GetStyle().FramePadding.x * 2 + 6 * S + ImGui::GetStyle().WindowPadding.x);
                  if (in->edited) {
                    const float rw = ImGui::CalcTextSize("Reset line").x + ImGui::GetStyle().FramePadding.x * 2;
                    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - bw - rw - 6 * S);
                    if (ImGui::SmallButton("Reset line")) box_editor::resetLine(side, ek, in->offset);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", edit_unit ? "Puts this line back as the game has it." : "Puts this line back as the game has it. Reset move does the whole move.");
                  }
                  ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - bw);
                  static std::vector<std::pair<int, std::string>> repl;
                  static char repl_find[48] = "";
                  if (ImGui::SmallButton("Replace with...")) {
                    const int base = in->replaced_op >= 0 ? in->replaced_op : in->op;  // (the instruction the line was)
                    repl = box_editor::replacements(base);
                    repl.erase(std::remove_if(repl.begin(), repl.end(), [&](const auto& x) { return x.first == in->op; }), repl.end());
                    if (base != in->op) repl.insert(repl.begin(), {base, in->replaced_from + "  (put back)"});
                    repl_find[0] = 0;
                    ImGui::OpenPopup("be_replace");
                  }
                  if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Turns this line into any other instruction. Its numbers start at 0 (a name starts as one the script already uses): set them here.\n"
                                      "A block's first line keeps its lines inside; the block gets the new instruction's end line, or loses its end line if the new one isn't a block.\n"
                                      "A label that goes takes the gotos to it along.");
                  if (ImGui::BeginPopup("be_replace")) {
                    if (repl.empty()) ImGui::TextDisabled("No instruction database.");
                    else {
                      ImGui::SetNextItemWidth(260 * S);
                      if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                      ImGui::InputTextWithHint("##be_repl_find", "Search instructions", repl_find, sizeof(repl_find));
                      std::string q = repl_find;
                      for (auto& c : q) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                      if (ImGui::BeginChild("be_repl_list", ImVec2(320 * S, 260 * S), true)) {
                        for (const auto& [o, n] : repl) {
                          std::string low = n;
                          for (auto& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                          if (!q.empty() && low.find(q) == std::string::npos) continue;
                          ImGui::PushID(o);
                          if (ImGui::Selectable(n.c_str())) { box_editor::replaceLine(side, ek, in->offset, o); ImGui::CloseCurrentPopup(); }
                          ImGui::PopID();
                        }
                      }
                      ImGui::EndChild();
                    }
                    ImGui::EndPopup();
                  }
                }
    }
    void line_buttons(const box_editor::InstrView* in) {
                if(in->op==2 && in->depth==1 && !edit_unit && !s.sel_kind && ek==s.selected &&
                    !s.new_keys.empty() && !sel_obj && !sel_shared && !sel_cmnobj && s.move_owner==s.chr){
                  ImGui::PushID(in->offset);
                  if(ImGui::SmallButton("Link new state...")) ImGui::OpenPopup("##link_state");
                  if(ImGui::BeginPopup("##link_state")){
                    ImGui::Text("%s   /   %s",ek.c_str(),in->sprite.c_str());
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+355*S);
                    ImGui::TextDisabled("Runs at the start of this sprite. Jump leaves the current move immediately. Spawn keeps the move playing.");
                    ImGui::PopTextWrapPos();
                    for(const auto& key:s.links){
                      auto command=box_editor::author::link(ek,key);
                      if(command.empty())continue;
                      const auto text=key.starts_with("obj:")?"Spawn   "+key.substr(4):"Jump to   "+key;
                      if(ImGui::Selectable(text.c_str())){
                        box_editor::linkState(side,s.chr,ek,in->offset,key,ecode);
                        ImGui::CloseCurrentPopup();
                      }
                      if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",command.c_str());
                    }
                    ImGui::TextDisabled("Only other new states loaded in this fight appear here.");
                    ImGui::EndPopup();
                  }
                  ImGui::PopID();
                }
                {
                  static std::vector<std::pair<int, std::string>> ins;
                  static char ins_find[48] = "";
                  if (ImGui::SmallButton("Insert after...")) { ins = box_editor::insertable(); ins_find[0] = 0; ImGui::OpenPopup("be_insert"); }
                  if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Adds an instruction after this line. Its numbers start at 0: set them here.\nA block (if, upon...) comes with its end line. A label gets a new name; a goto goes to the next label after it.\n"
                                      "Any other name starts as one the script already uses there: change it in its name box.");
                  if (ImGui::BeginPopup("be_insert")) {
                    ImGui::SetNextItemWidth(260 * S);
                    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                    ImGui::InputTextWithHint("##be_ins_find", "Search instructions", ins_find, sizeof(ins_find));
                    std::string q = ins_find;
                    for (auto& c : q) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (ImGui::BeginChild("be_ins_list", ImVec2(320 * S, 260 * S), true)) {
                      for (const auto& [o, n] : ins) {
                        std::string low = n;
                        for (auto& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        if (!q.empty() && low.find(q) == std::string::npos) continue;
                        ImGui::PushID(o);
                        if (ImGui::Selectable(n.c_str())) { box_editor::insertLine(side, ek, in->offset, o); ImGui::CloseCurrentPopup(); }
                        ImGui::PopID();
                      }
                      if (ins.empty()) ImGui::TextDisabled("No instruction database.");
                    }
                    ImGui::EndChild();
                    ImGui::EndPopup();
                  }
                  ImGui::SameLine();
                  if (ImGui::SmallButton("Duplicate line")) box_editor::copyLine(side, ek, in->offset);
                  if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Adds a copy of this line right after it. Then change its name or numbers here.\n"
                                      "A block's first or end line duplicates the whole block (with its else part and the blocks inside); a label gets a new name.");
                  ImGui::SameLine();
                  if (ImGui::SmallButton("Remove line")) box_editor::removeLine(side, ek, in->offset);
                  row_end(ImGui::GetStyle().WindowPadding.x);
                  if (ImGui::IsItemHovered()) {
                    remove_hover = true;
                    const std::string key = ek + "|" + std::to_string(in->offset);
                    if (!remove_was || key != remove_key || remove_code != ecode) {
                      remove_key = key;
                      remove_code = ecode;
                      remove_rows = box_editor::removalPreview(ecode, in->offset);
                    }
                    const int n_rows = static_cast<int>(remove_rows.size());
                    const std::string count = n_rows ? "\nRemoves " + std::to_string(n_rows) + (n_rows == 1 ? " line" : " lines") +
                                                           (remove_hidden ? " (" + std::to_string(remove_hidden) + " not in view)." : ".")
                                                     : std::string();
                    ImGui::SetTooltip("Removes this line. A block's first or end line removes the whole block with everything in it (an else line: just the else part).\n"
                                      "A label takes the gotos to it along. One Undo puts it all back. %s%s", ereset_words.c_str(), count.c_str());
                  }
                  const std::string target = routine_of(*in, ek);
                  if (!target.empty()) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Open routine")) open_routine(target);
                    row_end(ImGui::GetStyle().WindowPadding.x);
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Opens %s. Back brings you here again.", in->call.c_str());
                  } else if ((in->op == 17 || in->op == 75) && !in->call.empty()) {
                    ImGui::SameLine(275 * S);
                    ImGui::TextDisabled("not found");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s isn't in this fighter's script file or in the common script as loaded now, so it can't be opened.", in->call.c_str());
                  }
                  auto wrapped_tip = [&](const char* t) {
                    ImGui::BeginTooltip();
                    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28);
                    ImGui::TextUnformatted(t);
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                  };
                  if (ImGui::SmallButton("Paste lines")) {
                    const char* clip = ImGui::GetClipboardText();
                    box_editor::pasteLines(side, ek, in->offset, clip ? clip : "");
                  }
                  if (ImGui::IsItemHovered()) {
                    paste_hover = true;
                    wrapped_tip("Inserts script lines from the clipboard after this line. Same text as in a .bbs file from Save as text, one instruction per line. Ctrl+V does the same while a line is picked.");
                  }
                  ImGui::SameLine(100 * S);
                  need_px(100 * S + ImGui::CalcTextSize("Copy lines as text").x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetStyle().WindowPadding.x);
                  if (ImGui::SmallButton("Copy lines as text")) {
                    const std::string t = box_editor::linesText(ecode, in->offset);
                    if (!t.empty()) ImGui::SetClipboardText(t.c_str());
                  }
                  if (ImGui::IsItemHovered())
                    wrapped_tip("Puts this line on the clipboard as text, the same text a .bbs file from Save as text holds. A block's first or end line takes the whole block. Paste it into any move or routine, of any character, with Paste lines.");
                }
    }
    void line_args(const box_editor::InstrView* in, const float lw, const float iw) {
                auto fit = [&](const std::string& t, float w) {  // (a label cut to its column, "..." if longer: the tooltip has it whole)
                  if (ImGui::CalcTextSize(t.c_str()).x <= w - 10 * S) return t;
                  std::string c = t;
                  while (!c.empty() && ImGui::CalcTextSize((c + "...").c_str()).x > w - 10 * S) c.pop_back();
                  return c + "...";
                };
                const float nw = 120 * S;
                for (size_t k = 0; k < in->argv.size(); k++) {
                  const auto& a = in->argv[k];
                  ImGui::PushID(static_cast<int>(k));
                  ImGui::AlignTextToFramePadding();
                  const float kw = a.kind == 1 ? ImGui::CalcTextSize("Variable").x + ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.x * 2 + 4 * S : 0;
                  const float name_at = a.kind == 3 ? (std::max)(nw, ImGui::CalcTextSize(a.label.c_str()).x + 12 * S) : nw;
                  const float label_w = ImGui::CalcTextSize(a.label.c_str()).x;
                  const float kind_at = (std::max)(lw - kw - 4 * S, label_w + 12 * S);
                  const float value_at = a.kind == 1 ? (std::max)(lw, kind_at + kw + 6 * S) : (std::max)(lw, label_w + 12 * S);
                  ImGui::TextUnformatted(a.label.c_str());
                  if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s\n%s", a.label.c_str(), !a.tip.empty() ? a.tip.c_str() : !in->desc.empty() ? in->desc.c_str() : "No description in the database.");
                  if (a.kind == 3) {
                    static char names[8][40];
                    char* buf = names[k & 7];
                    ImGui::SameLine(name_at);
                    if (ImGui::GetActiveID() != ImGui::GetID("##n")) snprintf(buf, sizeof(names[0]), "%s", a.text.c_str());
                    ImGui::BeginDisabled(!a.editable);
                    ImGui::SetNextItemWidth(260 * S);
                    ImGui::InputText("##n", buf, sizeof(names[0]));
                    row_end(ImGui::GetStyle().WindowPadding.x);
                    if (ImGui::IsItemDeactivatedAfterEdit() && a.editable && a.text != buf) box_editor::setName(side, ek, in->offset, a.field, buf);
                    ImGui::EndDisabled();
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                      if (in->offset == 0 && (in->op == 0 || in->op == 15 || in->op == 77 || in->op == 78))
                        ImGui::SetTooltip("Type a name and press Enter (%d letters at most). This changes only this line's text:\nthe game finds moves and routines by the name in its own table, built when the file loads.", a.size - 1);
                      else if (in->op == 11)
                        ImGui::SetTooltip("Type a new name and press Enter (%d letters at most). Every goto to this label in it is renamed with it.", a.size - 1);
                      else
                        ImGui::SetTooltip("Type a name and press Enter (%d letters at most).\n"
                                          "If the game's files have nothing of that name (a sprite, a routine, a label, a move...), it is set anyway and the status says so.",
                                          a.size - 1);
                    }
                    ImGui::PopID();
                    continue;
                  }
                  if (a.kind == 1) {
                    ImGui::SameLine(kind_at);
                    ImGui::SetNextItemWidth(kw);
                    const char* const kinds[] = {"Number", "Variable"};
                    int k_now = a.tag == 2 ? 1 : 0;
                    if (ImGui::Combo("##vk", &k_now, kinds, 2) && (k_now == 1) != (a.tag == 2)) box_editor::setValueKind(side, ek, in->offset, a.field, k_now == 1 ? 2 : 0);
                    if (ImGui::IsItemHovered())
                      ImGui::SetTooltip("%s", a.tag == 2 ? "This value is read from a variable (Mem): the box holds the variable's number. Pick a plain number instead here."
                                                         : a.tag == 0 ? "A plain number (Val). Pick Variable to read the value from one of the game's variables (Mem) instead."
                                                                      : "This value has an unusual kind. Pick Number or Variable to set it.");
                  }
                  ImGui::SameLine(value_at);
                  int val = a.value;
                  ImGui::BeginGroup();
                  ImGui::SetNextItemWidth(iw - kSpinW * S);
                  ImGui::InputInt("##v", &val, 0, 0);
                  long long to = a.value;
                  if (ImGui::IsItemDeactivatedAfterEdit() && val != a.value) to = val;
                  ImGui::SameLine(0, 0);
                  if (const int step = spin_buttons("##v"); step) to = std::clamp(to + step, static_cast<long long>(INT_MIN), static_cast<long long>(INT_MAX));
                  if (to != a.value) box_editor::setArg(side, ek, in->offset, a.field, static_cast<int>(to));
                  ImGui::EndGroup();
                  if (a.kind == 1 && a.tag == 2) {
                    ImGui::SetCursorPosX(kind_at);
                    static std::vector<std::pair<int, std::string>> vars;
                    static char var_find[48] = "";
                    const std::string vlab = (a.value_name.empty() ? std::string("variable ") + std::to_string(a.value) : a.value_name) + "##vp";
                    if (ImGui::SmallButton(vlab.c_str())) { vars = box_editor::variables(); var_find[0] = 0; ImGui::OpenPopup("be_vars"); }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pick the variable by name, or type its number in the box.");
                    if (ImGui::BeginPopup("be_vars")) {
                      ImGui::SetNextItemWidth(260 * S);
                      if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                      ImGui::InputTextWithHint("##be_var_find", "Search variables", var_find, sizeof(var_find));
                      std::string q = var_find;
                      for (auto& c : q) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                      if (ImGui::BeginChild("be_var_list", ImVec2(320 * S, 260 * S), true)) {
                        for (const auto& [id, vn] : vars) {
                          std::string low = vn + " " + std::to_string(id);
                          for (auto& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                          if (!q.empty() && low.find(q) == std::string::npos) continue;
                          ImGui::PushID(id);
                          if (ImGui::Selectable((vn + "  (" + std::to_string(id) + ")").c_str(), id == a.value)) { box_editor::setArg(side, ek, in->offset, a.field, id); ImGui::CloseCurrentPopup(); }
                          ImGui::PopID();
                        }
                        if (vars.empty()) ImGui::TextDisabled("No variable names in the database.");
                      }
                      ImGui::EndChild();
                      ImGui::EndPopup();
                    }
                  } else {
                    ImGui::SameLine(lw + iw + 8 * S);
                    ImGui::TextDisabled("%s", a.value_name.c_str());
                  }
                  ImGui::PopID();
                }
    }
    void line_box() {
          {  // The picked line's numbers (a fixed-height box: the list below never moves)
            const float rowh = ImGui::GetFrameHeightWithSpacing();
            static float line_box_h = 0;
            if (line_box_h <= 0) line_box_h = rowh * 7 + 8 * S;
            line_box_h = std::clamp(line_box_h, rowh * 2, (std::max)(rowh * 2, ImGui::GetContentRegionAvail().y - rowh * 5));
            if (ImGui::BeginChild("be_line_edit", ImVec2(0, line_box_h), true)) {
              const box_editor::InstrView* in = !edit_wait && edit_line >= 0 && edit_line < static_cast<int>(escript.size()) ? &escript[static_cast<size_t>(edit_line)] : nullptr;
              if (!in) ImGui::TextDisabled("Click a line of the script below to change its numbers.");
              else {
                ImGui::TextUnformatted(in->name.c_str());
                if (ImGui::IsItemHovered() && !in->desc.empty()) ImGui::SetTooltip("%s", in->desc.c_str());
                const float lw = 320 * S, iw = 90 * S;
                ImGui::SameLine(lw);
                const std::string state_own = !in->replaced_from.empty() ? "replaced (was " + in->replaced_from + ")" : in->edited ? std::string("edited") : in->call;
                const std::string state_text = !edit_unit ? state_own : "in " + eunit_name + (state_own.empty() ? std::string() : ", " + state_own);
                const float state_room = ImGui::GetWindowContentRegionMax().x - lw - (ImGui::CalcTextSize("Replace with...").x + ImGui::GetStyle().FramePadding.x * 2 + 12 * S + (in->edited ? ImGui::CalcTextSize("Reset line").x + ImGui::GetStyle().FramePadding.x * 2 + 6 * S : 0.0f));
                std::string state_shown = state_text;
                if (ImGui::CalcTextSize(state_shown.c_str()).x > state_room) {
                  while (!state_shown.empty() && ImGui::CalcTextSize((state_shown + "...").c_str()).x > state_room) state_shown.pop_back();
                  state_shown += "...";
                }
                ImGui::TextDisabled("%s", state_shown.c_str());
                if (state_shown != state_text && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", state_text.c_str());
                line_replace(in);
                line_buttons(in);
                line_args(in, lw, iw);
                if (in->argv.empty()) ImGui::TextDisabled("No numbers on this line.");
              }
              if (!v.status.empty()) {
                const float wrap_w = ImGui::GetContentRegionAvail().x;
                const float th = ImGui::CalcTextSize(v.status.c_str(), nullptr, false, wrap_w).y;
                const float at_bottom = ImGui::GetScrollY() + ImGui::GetWindowHeight() - th - ImGui::GetStyle().WindowPadding.y;
                if (at_bottom > ImGui::GetCursorPosY()) ImGui::SetCursorPosY(at_bottom);
                ImGui::PushStyleColor(ImGuiCol_Text, editorInk(ImVec4(1.0f, 0.86f, 0.25f, 1)));
                ImGui::TextWrapped("%s", v.status.c_str());
                ImGui::PopStyleColor();
              }
            }
            ImGui::EndChild();
            {
              const float grip = 7 * S;
              ImGui::InvisibleButton("be_line_split", ImVec2(-1, grip));
              const bool grab = ImGui::IsItemActive();
              if (grab) line_box_h += io.MouseDelta.y;
              if (grab || ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
              const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
              const float mid = (a.y + b.y) * 0.5f, cx = (a.x + b.x) * 0.5f;
              ImGui::GetWindowDrawList()->AddLine(ImVec2(cx - 18 * S, mid), ImVec2(cx + 18 * S, mid), ImGui::GetColorU32(grab || ImGui::IsItemHovered() ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator), 2 * S);
              if (ImGui::IsItemHovered()) ImGui::SetTooltip("Drag up or down to resize the two boxes.");
            }
          }
    }
    void whole_row() {
          {
            bool wf = whole_file[side];
            ImGui::BeginDisabled(sel_shared || sel_cmnobj);
            if (ImGui::Checkbox("Whole file##be_whole", &wf)) {
              whole_file[side] = wf;
              if (wf) {
                if (whole_open[side].size() < 24 && std::find(whole_open[side].begin(), whole_open[side].end(), s.selected) == whole_open[side].end()) whole_open[side].push_back(s.selected);
                whole_scroll[side] = s.selected;
              }
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
              ImGui::SetTooltip(sel_shared || sel_cmnobj ? "The shared scripts open one routine at a time."
                                                         : "Shows every move and routine of this script file as a block.\nClick a block to unfold it. The search below also finds blocks by name.");
            if (whole) {
              ImGui::SameLine();
              if (ImGui::SmallButton("Fold all##be_whole_fold")) { whole_open[side].clear(); edit_key.clear(); edit_line = -1; }
              ImGui::SameLine();
              ImGui::BeginDisabled(!sel_obj || s.states.empty());
              if (ImGui::SmallButton("Fighter script##be_whole_f")) { box_editor::selectState(side, s.states.front()); back_to[side].clear(); whole_scroll[side] = s.states.front(); }
              ImGui::EndDisabled();
              ImGui::SameLine();
              ImGui::BeginDisabled(sel_obj || s.obj_states.empty());
              if (ImGui::SmallButton("Object script##be_whole_o")) {
                const std::string to = box_editor::kObjectPrefix + s.obj_states.front();
                box_editor::selectState(side, to);
                back_to[side].clear();
                whole_scroll[side] = to;
              }
              ImGui::EndDisabled();
              if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !sel_obj && s.obj_states.empty())
                ImGui::SetTooltip("%s", s.obj_note.empty() ? "This fighter's object script isn't loaded yet." : s.obj_note.c_str());
              ImGui::SameLine();
              ImGui::TextDisabled("%d blocks, %d open", static_cast<int>(file_keys.size()), whole_shown);
              row_end();
            }
          }
    }
    void search_row(char (&find)[64], int& find_at, int& find_scroll, std::string& find_was, std::string& find_of, std::vector<int>& found) {
          {
            auto low = [](std::string t) { for (auto& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return t; };
            const std::string q = low(find);
            if (!q.empty())
              for (int i = 0; i < static_cast<int>(rows.size()); i++) {
                if (const std::string* head = rows[static_cast<size_t>(i)].head) {
                  const std::string* lb = label_of(*head);
                  if (low(bare(*head)).find(q) != std::string::npos || (lb && low(*lb).find(q) != std::string::npos)) found.push_back(i);
                  continue;
                }
                const box_editor::InstrView& in = *rows[static_cast<size_t>(i)].in;
                if (low(in.name + ": " + in.args).find(q) != std::string::npos || low(in.desc).find(q) != std::string::npos) found.push_back(i);
              }
            if (find_was != q || find_of != s.selected) { find_was = q; find_of = s.selected; find_at = 0; find_scroll = found.empty() ? -1 : found[0]; }
            if (find_at >= static_cast<int>(found.size())) find_at = found.empty() ? 0 : static_cast<int>(found.size()) - 1;
            const float x0 = ImGui::GetCursorPosX();
            ImGui::SetNextItemWidth(200 * S);
            const bool enter = ImGui::InputTextWithHint("##be_find", "Search the script", find, sizeof(find), ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine(x0 + 208 * S);
            const std::string count = q.empty() ? std::string(" ") : found.empty() ? std::string("none") : std::to_string(find_at + 1) + " of " + std::to_string(found.size());
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", count.c_str());
            ImGui::SameLine(x0 + 208 * S + ImGui::CalcTextSize("999 of 999").x + 10 * S);
            ImGui::BeginDisabled(found.empty());
            const bool prev = ImGui::SmallButton("<");
            ImGui::SameLine();
            const bool next = ImGui::SmallButton(">") || (enter && !found.empty());
            row_end();
            ImGui::EndDisabled();
            if (enter) ImGui::SetKeyboardFocusHere(-1);  // (Enter keeps the box: Enter again for the next)
            if (!found.empty() && (prev || next)) {
              const int n = static_cast<int>(found.size());
              find_at = ((find_at + (next ? 1 : -1)) % n + n) % n;
              find_scroll = found[static_cast<size_t>(find_at)];
            }
          }
    }
    template <class SendInline>
    void script_lines(const std::vector<int>& found, const int find_at, int& find_scroll, const std::vector<std::string>& ghost, int& paste_scrolled, const SendInline& send_inline) {
          if (ImGui::BeginChild("be_move_lines", ImVec2(0, 0), true)) {
            int hidden_now = 0;
            const float gap_y = ImGui::GetStyle().ItemSpacing.y;
            for (int r = 0; r < static_cast<int>(rows.size()); r++) {
              const ScriptRow& row = rows[static_cast<size_t>(r)];
              if (row.head) {
                const std::string& key = *row.head;
                const bool hit = std::binary_search(found.begin(), found.end(), r);
                const bool hit_now = hit && !found.empty() && found[static_cast<size_t>(find_at)] == r;
                const ImVec2 row0 = ImGui::GetCursorScreenPos();
                const float row_h = ImGui::GetTextLineHeight();
                const float row_w = ImGui::GetContentRegionAvail().x;
                ImGui::GetWindowDrawList()->AddRectFilled(row0, ImVec2(row0.x + row_w, row0.y + row_h), hit ? (appearance::light ? IM_COL32(139, 210, 115, hit_now ? 155 : 75) : hit_now ? IM_COL32(90, 140, 40, 200) : IM_COL32(60, 90, 30, 140)) : IM_COL32(255, 255, 255, 14));
                if (r == find_scroll) { ImGui::SetScrollHereY(0.3f); find_scroll = -1; }
                if (whole_scroll[side] == key) { ImGui::SetScrollHereY(0.1f); whole_scroll[side].clear(); }
                const bool playing = !sel_obj && s.object < 0 && key == s.state;
                const std::string text = std::string(row.head_state ? "[-] " : "[+] ") + bare(key) + (row.head_state == 2 ? "   (reading...)" : "") + "###wh";
                if (playing) ImGui::PushStyleColor(ImGuiCol_Text, editorInk(ImVec4(1.0f, 0.85f, 0.3f, 1)));
                ImGui::PushID(r);
                if (ImGui::Selectable(text.c_str(), false, ImGuiSelectableFlags_AllowOverlap)) {
                  auto& open_list = whole_open[side];
                  const auto at_open = std::find(open_list.begin(), open_list.end(), key);
                  if (at_open != open_list.end()) {
                    open_list.erase(at_open);
                    if (edit_key == key || (key == s.selected && edit_key.empty())) { edit_key.clear(); edit_line = -1; }
                  } else if (whole_shown < 24) open_list.push_back(key);
                }
                ImGui::PopID();
                if (playing) ImGui::PopStyleColor();
                if (ImGui::IsItemHovered()) {
                  if (!row.head_state && whole_shown >= 24) ImGui::SetTooltip("24 blocks are unfolded already. Fold one away first, or press Fold all.");
                  else ImGui::SetTooltip("%s", row.head_state ? "Click to fold this block away." : "Click to unfold this block.");
                }
                if (const std::string* lb = label_of(key)) {
                  ImGui::SameLine();
                  ImGui::TextColored(editorInk(ImVec4(0.55f, 0.8f, 1.0f, 1)), "%s", lb->c_str());
                }
                if (r + 1 == static_cast<int>(rows.size())) remove_hidden = hidden_now;
                continue;
              }
              const box_editor::InstrView& in = *row.in;
              const int i = row.i;
              const std::string& unit = row.u ? row.u->key : s.selected;
              const std::vector<char>& added = row.u ? row.u->added : s.sel_added;
              const size_t unit_lines = row.u ? row.u->script.size() : s.sel_script.size();
              const int paste_id = row.u ? row.u->paste_id : s.sel_paste_id;
              const bool edit_row = !edit_wait && unit == ek && i == edit_line;
              if (whole && !edit_row && r != find_scroll && !(!row.u && i == pick_line) && !(added.size() == unit_lines && added[static_cast<size_t>(i)] == 2) &&
                  !(remove_hover && unit == ek)) {
                const ImVec2 c0 = ImGui::GetCursorScreenPos();
                if (!ImGui::IsRectVisible(c0, ImVec2(c0.x + 8.0f, c0.y + ImGui::GetTextLineHeight()))) {
                  ImGui::Dummy(ImVec2(1.0f, ImGui::GetTextLineHeight()));
                  if (r + 1 == static_cast<int>(rows.size())) remove_hidden = hidden_now;
                  continue;
                }
              }
              const std::string lead(static_cast<size_t>(row.indent + in.depth * 2), ' ');
              const std::string line = lead + in.name + ": " + in.args;
              const bool hit = std::binary_search(found.begin(), found.end(), r);
              const bool hit_now = hit && !found.empty() && found[static_cast<size_t>(find_at)] == r;
              const ImVec2 row0 = ImGui::GetCursorScreenPos();
              const float row_h = ImGui::GetTextLineHeight();
              const float row_w = ImGui::GetContentRegionAvail().x;
              const int mark = added.size() == unit_lines ? added[static_cast<size_t>(i)] : 0;
              if (row.u && !row.block) {
                ImGui::GetWindowDrawList()->AddRectFilled(row0, ImVec2(row0.x + row_w, row0.y + row_h + gap_y), (RED & 0x00FFFFFF) | 0x1A000000);
                ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(row0.x + 8 * S, row0.y), ImVec2(row0.x + 10 * S, row0.y + row_h + gap_y), RED);
              }
              if (hit) {
                ImGui::GetWindowDrawList()->AddRectFilled(row0, ImVec2(row0.x + row_w, row0.y + row_h), appearance::light ? IM_COL32(139, 210, 115, hit_now ? 155 : 75) : hit_now ? IM_COL32(90, 140, 40, 200) : IM_COL32(60, 90, 30, 140));
              } else if (mark == 2)
                ImGui::GetWindowDrawList()->AddRectFilled(row0, ImVec2(row0.x + row_w, row0.y + row_h), IM_COL32(255, 190, 60, 51));
              if (mark) ImGui::GetWindowDrawList()->AddRectFilled(row0, ImVec2(row0.x + 3 * S, row0.y + row_h), mark == 2 ? IM_COL32(255, 190, 60, 255) : IM_COL32(255, 190, 60, 140));
              if (mark == 2 && paste_id != paste_scrolled) { ImGui::SetScrollHereY(0.3f); paste_scrolled = paste_id; }
              ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 5 * S);
              if (r == find_scroll) { ImGui::SetScrollHereY(0.3f); find_scroll = -1; }
              const bool cur = !row.u && i == s.sel_current;
              const bool frame = in.op == 2;
              const bool picked = !row.u && i == pick_line;
              if (picked) ImGui::PushStyleColor(ImGuiCol_Text, editorInk(ImVec4(1.0f, 0.86f, 0.31f, 1)));
              else if (cur) ImGui::PushStyleColor(ImGuiCol_Text, editorInk(ImVec4(1.0f, 0.85f, 0.3f, 1)));
              else if (in.edited) ImGui::PushStyleColor(ImGuiCol_Text, editorInk(ImVec4(1.0f, 0.55f, 0.55f, 1)));
              else if (frame) ImGui::PushStyleColor(ImGuiCol_Text, editorInk(ImVec4(0.75f, 0.85f, 1.0f, 1)));
              const std::string target = routine_of(in, unit);
              const bool going = remove_hover && unit == ek && std::binary_search(remove_rows.begin(), remove_rows.end(), in.offset);
              if (going) {
                ImGui::PushStyleColor(ImGuiCol_Text, editorInk(ImVec4(1.0f, 0.45f, 0.45f, 0.6f)));
                ImGui::GetWindowDrawList()->AddRect(row0, ImVec2(row0.x + row_w + 5 * S, row0.y + row_h), IM_COL32(220, 60, 60, 220));
                if (!ImGui::IsRectVisible(row0, ImVec2(row0.x + 1, row0.y + row_h))) hidden_now++;
              }
              ImGui::PushID(r);
              if (ImGui::Selectable(line.c_str(), edit_row, ImGuiSelectableFlags_AllowDoubleClick | ImGuiSelectableFlags_AllowOverlap)) {
                if (!target.empty() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) open_routine(target);
                else if (edit_row) { edit_line = -1; edit_key.clear(); }
                else { edit_line = i; edit_key = row.u ? row.u->key : std::string(); }
              }
              ImGui::PopID();
              if (going) {
                const float tx = row0.x + 5 * S, ty = row0.y + row_h * 0.5f;
                ImGui::GetWindowDrawList()->AddLine(ImVec2(tx, ty), ImVec2(tx + ImGui::CalcTextSize(line.c_str()).x, ty), IM_COL32(230, 80, 80, 200), 1.0f);
                ImGui::PopStyleColor();
              }
              if (picked && scrolled_to != pick_frame) { ImGui::SetScrollHereY(0.3f); scrolled_to = pick_frame; }
              if (cur || frame || picked || in.edited) ImGui::PopStyleColor();
              if (ImGui::IsItemHovered() && !target.empty())
                ImGui::SetTooltip("%s (%d)%s%s\nDouble-click to open %s.", in.name.c_str(), in.op, in.desc.empty() ? "" : "\n", in.desc.c_str(), in.call.c_str());
              else if (ImGui::IsItemHovered() && !in.desc.empty()) ImGui::SetTooltip("%s (%d)\n%s", in.name.c_str(), in.op, in.desc.c_str());
              if (!target.empty())
                if (const std::string* called = label_of(target)) {
                  ImGui::SameLine();
                  ImGui::TextColored(editorInk(ImVec4(0.55f, 0.8f, 1.0f, 1)), "%s", called->c_str());
                }
              if (in.op == 445 || in.op == 446) {
                std::string made;
                for (const auto& a : in.argv) if (a.kind == 3) { made = a.text; break; }
                const std::string found_key = created_key(in);
                const bool known = !found_key.empty();
                const bool shared_made = found_key.rfind(box_editor::kCommonObjPrefix, 0) == 0;
                const std::string key = known ? found_key : box_editor::kObjectPrefix + made;
                if (!made.empty() && (known || s.obj_states.empty()) && key != s.selected) {
                  auto& open = inl_open[side];
                  const auto at = std::find(open.begin(), open.end(), key);
                  const bool is_open = at != open.end();
                  ImGui::SameLine();
                  ImGui::PushID(r);
                  const float th = ImGui::GetTextLineHeight();
                  const ImVec2 b0 = ImGui::GetCursorScreenPos();
                  const float tw = ImGui::CalcTextSize("its lines").x;
                  const bool clicked = ImGui::InvisibleButton("its_lines", ImVec2(th + tw, th)) && known;
                  const bool hov = ImGui::IsItemHovered();
                  const ImU32 col = known ? RED_TEXT : ImGui::GetColorU32(ImGuiCol_TextDisabled);
                  const float cx = b0.x + th * 0.5f, cy = b0.y + th * 0.5f, q = th * 0.26f;
                  ImDrawList* dl = ImGui::GetWindowDrawList();
                  if (is_open) dl->AddTriangleFilled(ImVec2(cx - q, cy - q * 0.6f), ImVec2(cx + q, cy - q * 0.6f), ImVec2(cx, cy + q * 0.9f), col);
                  else dl->AddTriangleFilled(ImVec2(cx - q * 0.6f, cy - q), ImVec2(cx - q * 0.6f, cy + q), ImVec2(cx + q * 0.9f, cy), col);
                  dl->AddText(ImVec2(b0.x + th, b0.y), col, "its lines");
                  if (hov && known) dl->AddLine(ImVec2(b0.x + th, b0.y + th), ImVec2(b0.x + th + tw, b0.y + th), col, 1.0f);
                  if (hov) {
                    if (!known) ImGui::SetTooltip("%s", s.obj_note.empty() ? "This fighter's object script isn't loaded yet." : s.obj_note.c_str());
                    else if (is_open) ImGui::SetTooltip("Folds the lines of %s away.", made.c_str());
                    else if (open.size() >= 16) ImGui::SetTooltip("16 objects are unfolded already. Fold one away first.");
                    else if (shared_made)
                      ImGui::SetTooltip("Shows the lines of %s, the shared object this line creates, right under it.\nThey are edited like the move's own lines: click one.\n"
                                        "It is shared: a change applies to every character that creates it, for both fighters.", made.c_str());
                    else ImGui::SetTooltip("Shows the lines of %s, the object this line creates, right under it.\nThey are edited like the move's own lines: click one.", made.c_str());
                  }
                  if (clicked) {
                    if (is_open) {
                      open.erase(at);
                      if (edit_key == key) { edit_key.clear(); edit_line = -1; }
                    } else if (open.size() < 16) open.push_back(key);
                    send_inline();
                  }
                  ImGui::PopID();
                }
              }
              if (r + 1 == static_cast<int>(rows.size())) remove_hidden = hidden_now;
              if (paste_hover && edit_row && !ghost.empty()) {
                const size_t shown = (std::min)(ghost.size(), static_cast<size_t>(12));
                for (size_t g = 0; g < shown; g++) {
                  const ImVec2 g0 = ImGui::GetCursorScreenPos();
                  ImGui::GetWindowDrawList()->AddRect(g0, ImVec2(g0.x + ImGui::GetContentRegionAvail().x, g0.y + row_h), IM_COL32(255, 190, 60, 160));
                  ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 5 * S);
                  ImGui::TextColored(editorInk(ImVec4(1.0f, 0.85f, 0.55f, 0.5f)), "%s", (lead + ghost[g]).c_str());
                }
                if (ghost.size() > shown) {
                  ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 5 * S);
                  ImGui::TextDisabled("... and %d more", static_cast<int>(ghost.size() - shown));
                }
              }
            }
          }
          ImGui::EndChild();
    }
  };
  void BoxEd::move_panel() {
        const ImVec2 msize(470 * S, 640 * S);  // (the frame data, the line editor and the script)
        static float need_mw = 0;
        Frame m = begin_window("Move##sl_move", s.selected, ImVec2(f.o.x + f.w + 12 * S, f.o.y), msize, ImVec2((std::max)(280 * S, (std::min)(need_mw, io.DisplaySize.x)), 200 * S), true);
        if (m.closed) { box_editor::selectState(side, std::string()); back_to[side].clear(); }
        const bool sel_obj = s.selected.rfind(box_editor::kObjectPrefix, 0) == 0;
        const bool sel_shared = s.selected.rfind(box_editor::kSharedPrefix, 0) == 0;
        const bool sel_cmnobj = s.selected.rfind(box_editor::kCommonObjPrefix, 0) == 0;
        const std::string files_dir = sel_shared ? std::string("CMN") : s.chr;
        static const char* const kKindWords[5] = {"move", "routine", "object state", "object routine", "shared routine"};
        const char* const kind_word = sel_cmnobj ? "shared object" : kKindWords[std::clamp(s.sel_kind, 0, 4)];
        if (!m.collapsed) {
          ImGui::SetCursorScreenPos(ImVec2(m.o.x + pad, m.o.y + m.head + 6 * S));
          push_widget_style();
          ImGui::BeginChild("be_move", ImVec2(m.w - 2 * pad, m.h - m.head - 12 * S), false);
          g_row_w = 0;
          disclaimer();
          move_head();
          shared_notes(sel_shared, sel_cmnobj);
          static int poseEnd = -1;
          static int pick_frame = -1;  // the frame clicked on the strip (its sprite line is lit below)
          static std::string pick_of;
          static int scrolled_to = -1;  // (the script below scrolls to the clicked frame's line once per click)
          const auto stripKey=std::to_string(side)+"/"+s.move_owner+"/"+s.selected;
          if (pick_of != stripKey || pick_frame >= s.sel_frames.total || poseEnd >= s.sel_frames.total) {
            pick_frame = poseEnd = -1; pick_of = stripKey; scrolled_to = -1;
          }
          if (!sel_obj && !sel_shared && !sel_cmnobj) move_transfer(pick_frame,poseEnd);
          move_files(sel_obj, sel_shared, sel_cmnobj, files_dir, kind_word);
          if(!sel_obj && !sel_shared && !sel_cmnobj)ex_rotations();
          int pick_line = -1;
          {  // The move's frames: a mini frame bar, colored as the frame bar is
            const box_editor::FramesView& fr = s.sel_frames;
            if (!fr.cells.empty()) {
              frame_strip(fr, poseEnd, pick_frame, pick_line, scrolled_to);
              if(s.sel_kind==0 || s.sel_kind==2) {
                const int pending=frame_pause::pending(side,s);
                if(pending>=0) {
                  ImGui::TextColored(editorInk(ImVec4(.39f,1.f,.86f,1.f)),"Waiting for F%d",pending+1);
                  ImGui::SameLine();
                  if(ImGui::SmallButton("Cancel##frame_pause")) frame_pause::cancel();
                }
                if(pick_frame>=0 && pending!=pick_frame) {
                  if(pending>=0) ImGui::SameLine();
                  if(ImGui::SmallButton(frame_pause::label(pick_frame).c_str())) frame_pause::arm(side,s,pick_frame);
                  if(ImGui::IsItemHovered()) ImGui::SetTooltip("Resume and pause once on P%d's next %s at frame %d.",side+1,s.selected.c_str(),pick_frame+1);
                } else if(pending<0) ImGui::TextDisabled("Click a frame to pause there on the next play.");
              }
              frame_sums(fr);
              frame_edit(fr, pick_frame);
            }
          }
          static int edit_line = -1;  // the script line picked to edit its numbers
          static bool paste_hover = false;
          paste_hover = false;
          static bool remove_hover = false, remove_was = false;
          static std::vector<int> remove_rows;
          static std::vector<uint8_t> remove_code;
          static std::string remove_key;
          static int remove_hidden = 0;
          remove_was = remove_hover;
          remove_hover = false;
          static std::string edit_of;
          static std::string edit_key;
          static std::vector<std::string> inl_open[2];
          if (edit_of != s.chr + "/" + s.selected) {
            edit_line = -1;
            edit_of = s.chr + "/" + s.selected;
            edit_key.clear();
            static std::string whole_chr[2];
            if (whole_chr[side] != s.chr) { whole_chr[side] = s.chr; whole_open[side].clear(); }
            if (whole_file[side] && !sel_shared && !sel_cmnobj) {
              if (whole_open[side].size() < 24 && std::find(whole_open[side].begin(), whole_open[side].end(), s.selected) == whole_open[side].end()) whole_open[side].push_back(s.selected);
              whole_scroll[side] = s.selected;
            }
          }
          std::vector<ScriptRow> rows;
          std::vector<std::string> file_keys;
          const bool whole = whole_file[side] && !sel_shared && !sel_cmnobj;
          if (whole) {
            if (sel_obj) {
              for (const std::string& n : s.obj_states) file_keys.push_back(box_editor::kObjectPrefix + n);
              for (const std::string& n : s.obj_routines) file_keys.push_back(box_editor::kObjectPrefix + n);
            } else {
              file_keys = s.states;
              file_keys.insert(file_keys.end(), s.routines.begin(), s.routines.end());
            }
          }
          int whole_shown = 0;
          for (const std::string& k : whole_open[side]) whole_shown += std::find(file_keys.begin(), file_keys.end(), k) != file_keys.end();
          auto send_inline = [&]() {
            std::vector<std::string> keys = inl_open[side];
            if (whole)
              for (const std::string& k : whole_open[side])
                if (k != s.selected && std::find(file_keys.begin(), file_keys.end(), k) != file_keys.end() && std::find(keys.begin(), keys.end(), k) == keys.end()) keys.push_back(k);
            box_editor::setInline(side, keys);
            box_editor::setInline(1 - side, std::vector<std::string>());
          };
          const box_editor::SideView::UnitView* edit_unit = nullptr;
          {
            std::vector<const box_editor::SideView::UnitView*> stack;
            std::vector<std::string> reach;
            bool partial = false;
            auto add = [&](auto&& self, const std::vector<box_editor::InstrView>& sc, const box_editor::SideView::UnitView* u, int indent) -> void {
              for (int i = 0; i < static_cast<int>(sc.size()); i++) {
                const box_editor::InstrView& in = sc[static_cast<size_t>(i)];
                rows.push_back({&in, u, i, indent});
                if ((in.op != 445 && in.op != 446) || inl_open[side].empty() || rows.size() > 20000) continue;
                std::string made;
                for (const auto& a : in.argv) if (a.kind == 3) { made = a.text; break; }
                if (made.empty()) continue;
                bool named_open = false;
                for (const char* pre : {box_editor::kObjectPrefix, box_editor::kCommonObjPrefix}) {
                  const std::string maybe = pre + made;
                  if (std::find(inl_open[side].begin(), inl_open[side].end(), maybe) == inl_open[side].end()) continue;
                  named_open = true;
                  if (std::find(reach.begin(), reach.end(), maybe) == reach.end()) reach.push_back(maybe);
                }
                const std::string key = created_key(in);
                if (key.empty() && named_open) partial = true;
                if (key.empty() || key == s.selected || std::find(inl_open[side].begin(), inl_open[side].end(), key) == inl_open[side].end()) continue;
                const box_editor::SideView::UnitView* child = nullptr;
                for (const auto& x : s.inl) if (x.key == key && x.found) child = &x;
                if (!child) { partial = true; continue; }
                if (std::find(stack.begin(), stack.end(), child) != stack.end()) continue;
                if (child->key == edit_key) edit_unit = child;
                stack.push_back(child);
                self(self, child->script, child, indent + in.depth * 2 + 4);
                stack.pop_back();
              }
            };
            if (!whole) add(add, s.sel_script, nullptr, 0);
            else
              for (const std::string& key : file_keys) {
                const bool open = std::find(whole_open[side].begin(), whole_open[side].end(), key) != whole_open[side].end();
                const box_editor::SideView::UnitView* unit = nullptr;
                bool have = key == s.selected;
                if (open && !have) {
                  for (const auto& x : s.inl) if (x.key == key && x.found) unit = &x;
                  have = unit != nullptr;
                  if (!have) partial = true;
                }
                ScriptRow h{nullptr, nullptr, 0, 0};
                h.head = &key;
                h.head_state = !open ? 0 : have ? 1 : 2;
                rows.push_back(h);
                if (!open || !have) continue;
                if (unit && unit->key == edit_key) edit_unit = unit;
                const size_t from = rows.size();
                if (unit) stack.push_back(unit);
                add(add, unit ? unit->script : s.sel_script, unit, 2);
                if (unit) stack.pop_back();
                for (size_t k = from; k < rows.size(); k++) if (rows[k].u == unit) rows[k].block = true;
              }
            if (!partial && reach.size() != inl_open[side].size()) {
              std::vector<std::string> keep;
              for (const std::string& k : inl_open[side]) if (std::find(reach.begin(), reach.end(), k) != reach.end()) keep.push_back(k);
              inl_open[side] = keep;
              send_inline();
            }
            send_inline();
          }
          if (!edit_key.empty() && std::find(inl_open[side].begin(), inl_open[side].end(), edit_key) == inl_open[side].end() &&
              !(whole && std::find(whole_open[side].begin(), whole_open[side].end(), edit_key) != whole_open[side].end())) { edit_key.clear(); edit_line = -1; }
          const bool edit_wait = !edit_key.empty() && !edit_unit;
          const std::string& ek = edit_unit ? edit_unit->key : s.selected;
          const std::vector<box_editor::InstrView>& escript = edit_unit ? edit_unit->script : s.sel_script;
          const std::vector<uint8_t>& ecode = edit_unit ? edit_unit->code : s.sel_code;
          const bool edit_block = edit_unit && whole && std::find(file_keys.begin(), file_keys.end(), edit_unit->key) != file_keys.end();
          const std::string ereset_words = edit_block ? std::string("To put the game's own back, double-click it in the Moves list and press Reset move.")
                                           : edit_unit ? std::string("To put the game's whole object state back, open it from the ") +
                                                           (edit_unit->key.rfind(box_editor::kCommonObjPrefix, 0) == 0 ? "Shared objects" : "Objects") + " list and press Reset move."
                                                     : std::string("Reset move puts the game's ") + kind_word + " back.";
          const std::string eunit_name = edit_unit ? bare(edit_unit->key) : std::string();
          LineEd le{*this, sel_obj, sel_shared, sel_cmnobj, pick_line, pick_frame, scrolled_to, edit_line, paste_hover, remove_hover, remove_was, remove_rows, remove_code, remove_key, remove_hidden, edit_key, inl_open, rows, file_keys, whole, whole_shown, edit_unit, edit_wait, ek, escript, ecode, ereset_words, eunit_name};
          le.line_box();
          le.whole_row();
          // Search the script: lines whose text (or description) holds it are lit; the current one is scrolled to
          static char find[64] = "";
          static int find_at = 0, find_scroll = -1;  // (which match is current; the line to scroll to once)
          static std::string find_was, find_of;
          std::vector<int> found;
          le.search_row(find, find_at, find_scroll, find_was, find_of, found);
          if (!edit_wait && edit_line >= 0 && edit_line < static_cast<int>(escript.size()) && !io.WantTextInput && io.KeyCtrl && !io.KeyShift && !io.KeyAlt && editor_keys::localCtrl('V',false) && ImGui::IsKeyPressed(ImGuiKey_V, false) &&
              ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
            const char* clip = ImGui::GetClipboardText();
            box_editor::pasteLines(side, ek, escript[static_cast<size_t>(edit_line)].offset, clip ? clip : "");
          }
          static std::vector<std::string> ghost;
          static double ghost_read = -1;
          if (!paste_hover) ghost_read = -1;
          else if (ghost_read < 0 || ImGui::GetTime() - ghost_read > 0.3) {
            ghost_read = ImGui::GetTime();
            ghost.clear();
            const char* clip = ImGui::GetClipboardText();
            std::string t = clip ? clip : "";
            for (size_t a = 0; a < t.size();) {
              size_t b = t.find('\n', a);
              if (b == std::string::npos) b = t.size();
              std::string l = t.substr(a, b - a);
              while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\t')) l.pop_back();
              size_t k = 0;
              while (k < l.size() && (l[k] == ' ' || l[k] == '\t')) k++;
              if (k < l.size()) ghost.push_back(l.substr(k));
              a = b + 1;
            }
          }
          static int paste_scrolled = 0;
          le.script_lines(found, find_at, find_scroll, ghost, paste_scrolled, send_inline);
          need_mw = g_row_w + 2 * pad + (ImGui::GetScrollMaxY() > 0 ? ImGui::GetStyle().ScrollbarSize : 0.0f);
          ImGui::EndChild();
          pop_widget_style();
        }
        end_window();
  }
  void draw_box_editor(const MenuView& mv) {
    use(E_MENU);
    const auto heldView = box_editor::viewSnapshot();
    const auto& v = *heldView;
    ImGuiIO& io = ImGui::GetIO();
    const float pad = PAD * S;
    const ImVec2 size((512 + PAD * 2) * S, 780 * S);
    static float need_w = 0;
    // A single capture drives both views. Keep the view preference across moves.
    static bool advanced=false;
    const int captureSide=pose_guide::active();
    const bool animating=captureSide>=0 && captureSide<2;
    if(animating || box_editor::pose::testingLeg())editor_keys::dismissOpen();
    bool compact=false;
    if(animating){
      auto current=pose_guide::history();
      compact=!mv.paused || current.move.empty() || current.fighter!=v.side[captureSide].move_owner ||
              current.move!=v.side[captureSide].selected;
      if(posePanel.capture!=captureSide){
        posePanel.manual=false;posePanel.capture=captureSide;posePanel.right=captureSide==0;posePanel.place=true;
      }
      if(compact!=posePanel.compact){posePanel.compact=compact;posePanel.place=true;}
      // A cross-up or reversed Training start can put P1 on the right.
      if(!compact && posePanel.place && !posePanel.manual && current.side==captureSide &&
          current.last>=0 && current.last<(int)current.frames.size()){
        if(const auto& sample=current.frames[current.last]){
          for(int j:{1,21,16,0}) if(sample->joints[j].ok){
            const float x=sample->project(sample->joints[j].p).x;
            if(x>0.f && x<1.f){posePanel.right=x<.5f;break;}
          }
        }
      }
    }else posePanel.capture=-1;
    const float aw=(std::min)(io.DisplaySize.x,480*S);
    const char* animationId=compact?"Animation##sl_capture":"Animation##sl_animation";
    const float panelHeight=(std::min)(io.DisplaySize.y*.88f,(compact?(box_editor::pose::replayingWeapon()?224.f:158.f):540.f)*S);
    if(animating){
      auto* win=ImGui::FindWindowByName(animationId);
      const float width=compact || !win?aw:std::clamp(win->SizeFull.x,(std::min)(aw,435*S),io.DisplaySize.x);
      if(compact && !g_win[animationId].collapsed)ImGui::SetNextWindowSize(ImVec2(aw,panelHeight),ImGuiCond_Always);
      if(posePanel.place){
        const float gap=(std::min)(16*S,(io.DisplaySize.x-width)*.5f);
        ImGui::SetNextWindowPos(ImVec2(posePanel.right?io.DisplaySize.x-width-gap:gap,io.DisplaySize.y*.08f),ImGuiCond_Always);
        posePanel.place=false;
      }
    }
    Frame f = animating ?
      begin_window(animationId, "Animation Editor", ImVec2((std::max)(0.f,io.DisplaySize.x-aw-16*S),io.DisplaySize.y*.08f),
        ImVec2(aw,panelHeight), ImVec2((std::min)(aw,435*S),compact?panelHeight:320*S),true) :
      begin_window("Script & boxes##sl_boxes", "Script & boxes", ImVec2(24 * S, io.DisplaySize.y * 0.08f), size, ImVec2((std::max)(380 * S, (std::min)(need_w, io.DisplaySize.x)), 320 * S), true);
    if (f.closed) box_editor::toggle();
    static int side = 0, picked = -1;  // the side shown, and the box picked (in the table or on the fighter)
    static std::string picked_of;
    static std::vector<std::string> back_to[2];
    static bool whole_file[2] = {false, false};
    static std::vector<std::string> whole_open[2];
    static std::string whole_scroll[2];
    if (!f.collapsed) {
      ImGui::SetCursorScreenPos(ImVec2(f.o.x + pad, f.o.y + f.head + 6 * S));
      push_widget_style();
      const bool wasAdvanced=advanced;
      const auto bodyStart=ImGui::GetCursorScreenPos();
      const bool testingPose=box_editor::pose::testingLeg();
      if(animating && !compact && !testingPose)BoxEd::animationModes(advanced,f.w-2*pad);
      const float barHeight=ImGui::GetCursorScreenPos().y-bodyStart.y;
      if(barHeight>0)ImGui::SetCursorScreenPos({bodyStart.x,bodyStart.y+barHeight});
      const float bodyHeight=(std::max)(1.f,f.h-f.head-12*S-barHeight);
      const float actionHeight=barHeight>0.f ? BoxEd::actionBarHeight(f.w-2*pad) : 0.f;
      ImGui::BeginChild("be_body", ImVec2(f.w - 2 * pad, (std::max)(1.f,bodyHeight-actionHeight)), false);
      if(wasAdvanced!=advanced)ImGui::SetScrollY(0.f);
      g_row_w = 0;
      if(!animating) {
      disclaimer();
      if (ImGui::RadioButton("P1", side == 0)) side = 0;
      ImGui::SameLine();
      if (ImGui::RadioButton("P2", side == 1)) side = 1;
      }
      box_editor::shownSide(side);
      if(!animating && !box_editor::pose::testingLeg()) {
        if(v.can_undo && editor_keys::pressed(binds::SCRIPT_UNDO))box_editor::undo();
        if(v.can_redo && editor_keys::pressed(binds::SCRIPT_REDO))box_editor::redo();
      }
      const box_editor::SideView& s = v.side[side];
      const std::map<std::string, std::string> labels = s.present ? box_editor::moveLabels(s.chr) : std::map<std::string, std::string>();
      static std::string label_err;
      static const char* const kLabelErr = "Couldn't write StriveLabs_scripts/move_labels.txt";
      BoxEd ed{mv, v, io, pad, f, side, picked, picked_of, back_to, whole_file, whole_open, whole_scroll, s, labels, label_err, kLabelErr};
      if(pose_guide::active()>=0 && (pose_guide::active()!=side || !s.present || s.object>=0)) pose_guide::stop();
      if(testingPose) {
        const auto h=pose_guide::history();
        const bool machine=h.fighter=="BED";
        const char* undoLabel=machine?"Undo machine preview":h.armPreview?"Undo upper body preview":"Undo leg preview";
        const char* exportLabel=machine?"Export machine pose":h.armPreview?"Export pose":"Export legs";
        ImGui::TextColored(editorInk(ImVec4(.54f,.92f,.87f,1)),"%s",machine?"Machine preview":h.armPreview?"Upper body preview on fighter":"Leg preview on fighter");
        if(mv.paused && h.last>=0) ImGui::Text("F%d   %s",h.last+1,h.move.c_str());
        else if(h.waiting && h.target>=0) ImGui::Text("Perform %s again to pause on F%d.",h.move.c_str(),h.target+1);
        if(mv.paused && h.last>=0 && !h.waiting){
          if(auto notice=pose_guide::replayMessage(h,true);!notice.empty()){
            ImGui::TextWrapped("%s Check another frame before exporting.",notice.c_str());
            for(const auto& cell:s.sel_frames.cells)if(cell.first<=h.last && h.last<cell.first+cell.dur-1 &&
               cell.first+cell.dur<=int(h.frames.size()) && pose_guide::sameCell(cell.sprite,h.frames[h.last]->sprite)){
              const auto text="Check F"+std::to_string(cell.first+cell.dur)+" on replay";
              if(ImGui::Button(text.c_str())){
                pose_guide::catchAt(cell.first+cell.dur-1);
                ModMenu::instance().click(MenuClick{MenuClick::Type::TlPlay});
              }
              break;
            }
          }
          if(ImGui::Button(exportLabel))box_editor::pose::saveLegPreview(h.id);
          if(ImGui::IsItemHovered())ImGui::SetTooltip("End the preview and save this pose as an animation file.");
          BoxEd::fitNext(undoLabel);
        }
        if(ImGui::Button(undoLabel))box_editor::pose::undoLeg();
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Restore the original animation. You can still edit or discard your draft.");
        if(mv.paused) {
          BoxEd::fitNext("Resume fight");
          if(ImGui::Button("Resume fight"))ModMenu::instance().click(MenuClick{MenuClick::Type::TlPlay});
          BoxEd::fitNext("Step");
          if(ImGui::Button("Step"))ModMenu::instance().click(MenuClick{MenuClick::Type::TlStep});
        }
        if(mod_projects::current.load()>0)
          ImGui::TextWrapped("%s saves this animation in your project. Then choose Save and export pak.",exportLabel);
        else ImGui::TextWrapped("No project open. %s saves a standalone pak under StriveLabs_scripts/export.",exportLabel);
        ImGui::TextWrapped("%s",machine?"Export ends the preview. Installed clips may affect other moves. Hitboxes stay unchanged.":
          "Export ends the preview. Both players can share this clip. Hitboxes stay unchanged.");
        if(!v.status.empty())ImGui::TextWrapped("%s",v.status.c_str());
        ImGui::EndChild();pop_widget_style();end_window();return;
      }
      if(pose_guide::active()==side) {
        ed.animate(advanced,actionHeight);
        ImGui::EndChild();
        pop_widget_style();
        end_window();
        return;
      }
      const float chr_w = s.present ? ImGui::CalcTextSize(s.chr.c_str()).x : 0.0f;
      const float obj_w = std::clamp(ImGui::GetWindowContentRegionMax().x - 110 * S - chr_w - 14 * S, 60 * S, 220 * S);
      ed.object_combo(obj_w);
      if (!s.present) {
        ImGui::TextDisabled("No fighter on this side yet.");
      } else {
        ImGui::SameLine(110 * S + obj_w + 10 * S);
        ImGui::TextUnformatted(s.chr.c_str());
        ed.project_menu();
        need_px(110 * S + 60 * S + 10 * S + chr_w);
        ed.playing_row();
        if(s.object<0 && pose_guide::active()<0) {
          flow("Animation Editor",true);
          if(ImGui::SmallButton("Animation Editor") || editor_keys::wantsOpen()) {
            editor_keys::dismissOpen();frame_pause::cancel();pose_guide::start(side);
          }
          if(ImGui::IsItemHovered()) ImGui::SetTooltip("Catch a move. Use Quick to pose the fighter or Advanced to edit keyframes.");
        }
        bool sprite_edited = false;
        for (const box_editor::BoxView& b : s.boxes) sprite_edited |= b.edited;
        ed.sprite_rows(sprite_edited);
        ed.boxes_head();
        int hovered = -1;
        // Where an edit to a box goes: 0 this frame only, 1 also the rest of the move, 2 the whole move (the move open in
        // the Move panel, else the one playing; its frames are its sprite lines)
        static int scope = 0;
        {  // (back to this sprite only when another move is opened: a choice never carries over unseen)
          static std::string scope_move;
          const std::string m = std::to_string(side) + "|" + std::to_string(s.object) + "|" + s.selected;  // (the move opened, not the one playing: that flips with every action)
          if (m != scope_move) { scope = 0; scope_move = m; }
        }
        const std::vector<box_editor::InstrView>& scope_sc = s.selected.empty() ? s.script : s.sel_script;
        std::vector<std::string> scope_to;
        bool scope_has = false;  // the move shows this sprite at all
        {
          bool after = false;
          for (const box_editor::InstrView& in : scope_sc) {
            if (in.op != 2) continue;  // sprite: s32'name', frames
            const size_t a = in.args.find('\''), b = a == std::string::npos ? a : in.args.find('\'', a + 1);
            if (b == std::string::npos) continue;
            const std::string name = in.args.substr(a + 1, b - a - 1);
            if (name == s.sprite) { after = scope_has = true; continue; }
            if ((scope == 2 || (scope == 1 && after)) && std::find(scope_to.begin(), scope_to.end(), name) == scope_to.end()) scope_to.push_back(name);
          }
        }
        const std::string only_move = scope == 3 ? (s.move_key.empty() ? std::string("|") : s.move_key) : std::string();
        auto spread = [&](int index, int fields) {  // the edit just made, to the other frames chosen (in its undo step)
          if ((scope == 1 || scope == 2) && !scope_to.empty() && fields) box_editor::copyBox(side, s.sprite, index, fields, scope_to, true);
        };
        static ImGuiID drag_id = 0;  // the value being dragged: one undo step for the whole drag
        if (!ImGui::IsAnyItemActive()) drag_id = 0;
        ed.boxes_table(hovered, only_move, drag_id, spread);
        ed.on_fighter(hovered, only_move, spread);
        ed.box_reach(hovered);
        ed.scope_rows(scope, scope_to, scope_has);
        ed.edits_files();
        if (ImGui::SmallButton("Export boxes (COL JSON)")) box_editor::exportBoxes(side);
        static std::string picked_move[2], picked_chr[2];
        if (picked_chr[side] != s.chr) { picked_move[side].clear(); picked_chr[side] = s.chr; }
        ed.export_rows(picked_move);
        ed.history_row();
        if (sprite_edited || !v.edits.empty())
          ImGui::TextWrapped("Box edits belong to the sprite: every move that uses it changes, on both sides in a mirror match. Edits made with \"this move only\" stay in that move.");
        ed.extras();
        ed.move_list(picked_move);
      }
      if (v.status.empty()) ImGui::TextDisabled("%s", v.db_note.c_str());
      else {
        ImGui::PushStyleColor(ImGuiCol_Text, editorInk(ImVec4(1.0f, 0.86f, 0.25f, 1)));
        ImGui::TextWrapped("%s", v.status.c_str());
        ImGui::PopStyleColor();
      }
      need_w = g_row_w + 2 * pad + (ImGui::GetScrollMaxY() > 0 ? ImGui::GetStyle().ScrollbarSize : 0.0f);
      ImGui::EndChild();
      pop_widget_style();
      // The opened move, in a small panel of its own: its script, the running line lit while it plays
      if (s.present && !s.selected.empty()) {
        ed.move_panel();
      }
      file_ui::draw_script(side,s);
    }
    end_window();
  }
  }
  using box_ui::draw_box_editor;
