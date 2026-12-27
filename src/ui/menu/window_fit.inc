// Positions and sizes in Dear ImGui's [Window] entries are absolute pixels.
// Record the display and layout units used by each StriveLabs panel. A panel
// may have been closed for a resolution or spacing change, so each has its
// own reference. Leave the original Window entries readable by older builds.
struct WindowUnits {
  float display_w = 0, display_h = 0;
  float unit_x = 0, unit_y = 0;
  float expanded_h = 0;
  // Keep unrounded dimensions and relative center between automatic fits.
  // Resizing one edge only changes the corresponding axis.
  float width = 0, height = 0, cx = 0, cy = 0;
  bool valid() const {
    return display_w >= 64 && display_h >= 64 && display_w <= 65535 && display_h <= 65535 &&
           unit_x >= .05f && unit_x <= 64 && unit_y >= .05f && unit_y <= 64 &&
           expanded_h >= 0 && expanded_h <= 65535 && width >= 0 && width <= 65535 &&
           height >= 0 && height <= 65535 && cx >= 0 && cx <= 1 && cy >= 0 && cy <= 1;
  }
};
std::map<ImGuiID, WindowUnits> window_units;

void register_window_units() {
  constexpr const char* name = "StriveLabsLayout";
  if (ImGui::FindSettingsHandler(name)) return;
  window_units.clear();
  ImGuiSettingsHandler handler;
  handler.TypeName = name;
  handler.TypeHash = ImHashStr(name);
  handler.ClearAllFn = [](ImGuiContext*, ImGuiSettingsHandler*) { window_units.clear(); };
  handler.ReadOpenFn = [](ImGuiContext*, ImGuiSettingsHandler* h, const char* section) -> void* {
    return strcmp(section, "Units") == 0 ? h : nullptr;
  };
  handler.ReadLineFn = [](ImGuiContext*, ImGuiSettingsHandler*, void*, const char* line) {
    ImGuiID id = 0;
    WindowUnits q;
    if (sscanf_s(line, "%8x=%f,%f,%f,%f,%f,%f,%f,%f,%f", &id, &q.display_w, &q.display_h, &q.unit_x,
        &q.unit_y, &q.expanded_h, &q.width, &q.height, &q.cx, &q.cy) == 10 &&
        id && q.valid() && window_units.size() < 512) window_units[id] = q;
  };
  handler.WriteAllFn = [](ImGuiContext*, ImGuiSettingsHandler*, ImGuiTextBuffer* out) {
    out->append("[StriveLabsLayout][Units]\n");
    for (const auto& [id, q] : window_units)
      if (q.valid()) out->appendf("%08X=%.0f,%.0f,%.7f,%.7f,%.0f,%.6f,%.6f,%.8f,%.8f\n",
        id, q.display_w, q.display_h, q.unit_x, q.unit_y, q.expanded_h, q.width, q.height, q.cx, q.cy);
    out->append("\n");
  };
  ImGui::AddSettingsHandler(&handler);
}

// Only the window footprint changes. Text is still rendered from the same
// atlas, and the same spacing values drive both hit testing and drawing.
ImVec2 spacing_factor(const std::string& id) {
  if (!tight) return {1,1};
  if (id == kMenuWin) return {660.0f / 730, 448.0f / 500};
  if (id.find("##sl_panel") != std::string::npos) return {430.0f / 470, .90f};
  if (id == "Timeline##sl_timeline") return {500.0f / 540, 376.0f / 420};
  if (id == kBarWin) return {1560.0f / 1660, .96f};
  if (id.find("##sl_tension") != std::string::npos || id.find("##sl_damage") != std::string::npos)
    return {292.0f / 300, .93f};
  if (id == "Colors##sl_colors") return {432.0f / 440, 1};
  if (id == "Script & boxes##sl_boxes") return {532.0f / 540, 1};
  return {1,1};
}

void fit_window(const std::string& id, WinState& ws, const ImGuiWindow* win,
                ImVec2& pos, ImVec2& size, ImVec2& minimum, bool reset) {
  auto& ctx = *ImGui::GetCurrentContext();
  const auto area = ctx.IO.DisplaySize;
  if (area.x < 64 || area.y < 64) return;
  const auto step = spacing_factor(id);
  const auto hash = ImHashStr(id.c_str());
  auto& before = window_units[hash];
  WindowUnits now{area.x, area.y, S * step.x, S * step.y, ws.collapsed ? ws.open_h : 0.f};
  const bool known = before.valid();
  const bool changed = known && (area.x != before.display_w || area.y != before.display_h ||
        std::fabs(now.unit_x - before.unit_x) > .0001f || std::fabs(now.unit_y - before.unit_y) > .0001f);
  auto fitSize = [&](ImVec2 v) {
    return ImVec2(std::clamp(v.x, minimum.x, area.x), std::clamp(v.y, minimum.y, area.y));
  };
  auto fitPos = [&](ImVec2 p, ImVec2 wh) {
    return ImVec2(std::clamp(p.x, 0.f, std::max(0.f, area.x - wh.x)),
                  std::clamp(p.y, 0.f, std::max(0.f, area.y - wh.y)));
  };
  minimum = {std::min(area.x, minimum.x), std::min(area.y, minimum.y)};
  size = fitSize(size);
  pos = fitPos(pos, size);
  const auto* saved = !win && !reset ? ImGui::FindWindowSettingsByID(hash) : nullptr;
  const bool stored = saved && saved->Size.x > 0 && saved->Size.y > 0;
  if (!reset && (win || stored)) {
    const ImVec2 origin = win ? win->Pos : ImVec2(float(saved->Pos.x), float(saved->Pos.y));
    const ImVec2 old = win ? win->SizeFull : ImVec2(float(saved->Size.x), float(saved->Size.y));
    const bool restore = !win && known && before.expanded_h > 0;
    const float open_h = restore ? before.expanded_h : ws.open_h > 0 ? ws.open_h : old.y;
    const float sy = changed ? now.unit_y / before.unit_y : 1;
    const auto& prior = known ? before : now;
    auto measure = [](float start, float pixels, float screen, float unit, float extent, float center,
                      float& size_out, float& center_out) {
      const bool same_size = extent > 0 && std::abs(std::min(screen, std::round(extent*unit))-pixels) < .5f;
      size_out = same_size ? extent : pixels/unit;
      const float placed = std::clamp(std::round(center*screen - pixels*.5f), 0.f, std::max(0.f,screen-pixels));
      center_out = same_size && std::abs(placed-start) < .5f ? center :
                   std::clamp((start+pixels*.5f)/screen,0.f,1.f);
    };
    measure(origin.x, old.x, prior.display_w, prior.unit_x, prior.width, prior.cx, now.width, now.cx);
    measure(origin.y, open_h, prior.display_h, prior.unit_y, prior.height, prior.cy, now.height, now.cy);
    ImVec2 target = fitSize({std::round(now.width*now.unit_x),std::round(now.height*now.unit_y)});
    const bool sized = (ctx.NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasSize) != 0;
    const bool positioned = (ctx.NextWindowData.HasFlags & ImGuiNextWindowDataFlags_HasPos) != 0;
    if (sized) target = fitSize(ctx.NextWindowData.SizeVal); // pinned or content-sized by the caller
    if (ws.open_h > 0) ws.open_h = target.y;
    now.expanded_h = ws.collapsed ? ws.open_h : 0.f;
    if (!sized && (changed || restore || old.x > area.x || old.y > area.y))
      ImGui::SetNextWindowSize(ws.collapsed ? ImVec2(target.x,HEAD*S) : target, ImGuiCond_Always);
    ImVec2 dest = origin;
    if (changed) {
      dest.x = std::round(now.cx*area.x - target.x*.5f);
      dest.y = std::round(now.cy*area.y - target.y*.5f);
      if (id == kBarWin) { g_bar_on_base *= sy; g_bar_off_h *= sy; }
    }
    if (!positioned && (changed || ctx.MovingWindow != win || !win)) {
      const auto fitted = fitPos(dest, target);
      if (fitted.x != origin.x || fitted.y != origin.y)
        ImGui::SetNextWindowPos(fitted, ImGuiCond_Always);
    }
  }
  if (changed || !known || now.expanded_h != before.expanded_h) ImGui::MarkIniSettingsDirty();
  before = now;
}
