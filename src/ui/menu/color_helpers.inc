  // The live color editor (recolor_test), in a window of its own so the fighter stays in view. Clicking a
  // row makes that part blink on the fighter (Ctrl+click adds, Shift+click selects a range). Clicking a
  // swatch opens a picker with a hex field, and the fighter changes when it's let go. Right-clicking a row
  // gives copy, paste and reset. Gradient spreads colors over the selection, in the order it was picked.
  int g_pick_region = -1, g_pick_which = 0;  // The open picker's region, and 0 for lit or 1 for shadow
  float g_pick_col[3] = {};
  std::vector<int> g_sel;                    // selected regions, in the order picked
  int g_sel_anchor = -1;                     // where a Shift range starts
  bool g_pick_armed = false;                 // With "Pick on fighter" on, the next click on the game picks
  bool g_texview = false;                    // The "Texture" window, showing the flat texture with the selection lit
  ImVec2 g_pick_click;                       // Where the pick click was
  bool g_clip_set = false;                   // Set once a color pair has been copied
  uint32_t g_clip_lit = 0, g_clip_shadow = 0;
  bool g_grad_open = false;
  int g_tab = 0;  // The editor's tab (0 Regions, 1 Auto, 2 Effects, 3 Save & share, 4 Bake), kept while closed
  float g_grad_from[3] = {0.55f, 0.05f, 0.08f}, g_grad_to[3] = {1.0f, 0.75f, 0.2f}, g_grad_mid[3] = {0.95f, 0.30f, 0.10f};
  bool g_grad_use_mid = false;  // The custom gradient also has a middle color
  bool g_grad_each = true;      // Every region gets its own step, a row's look-alikes too, instead of one step per row
  bool g_grad_dark = true;      // Dark to light by the worn color, otherwise in the order picked
  ImU32 rgb_u32(uint32_t c) { return RGBA(static_cast<int>(c >> 16 & 0xFF), static_cast<int>(c >> 8 & 0xFF), static_cast<int>(c & 0xFF)); }
  uint32_t pack_rgb(const float c[3]) {
    uint32_t v = 0;
    for (int k = 0; k < 3; k++) v = (v << 8) | static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(c[k] * 255.0f)), 0, 255));
    return v;
  }
  void unpack_rgb(uint32_t v, float c[3]) { for (int k = 0; k < 3; k++) c[k] = static_cast<float>(v >> (16 - 8 * k) & 0xFF) / 255.0f; }
  std::string region_label(const recolor_test::View& v, int r) {
    if (r >= 0 && r < static_cast<int>(v.regions.size()) && !v.regions[static_cast<size_t>(r)].name.empty()) return v.regions[static_cast<size_t>(r)].name;
    return "Region " + std::to_string(r + 1);
  }
  int g_rename_region = -1;  // the row whose name is being typed
  bool g_rename_focus = false;
  char g_rename_buf[64] = {};
  std::string hex_of(uint32_t c) {
    char b[8];
    snprintf(b, sizeof(b), "#%06X", static_cast<unsigned>(c & 0xFFFFFF));
    return b;
  }
  bool small_button(ImDrawList* dl, const char* id, const char* label, ImVec2 a, bool enabled = true, bool on = false) {
    const float bw = text_w(f_small, label) + 22 * S, bh = CHIP_H * S;
    const ImVec2 b(a.x + bw, a.y + bh);
    const bool hit = clicked_rect(id, a, b) && enabled;
    const bool hov = enabled && ImGui::IsItemHovered();
    dl->AddRectFilled(a, b, on || hov ? RED : CHIP);
    dl->AddRect(a, b, enabled ? RED : BORDER);
    text(dl, f_small, ImVec2(a.x + 11 * S, a.y + (bh - f_small->FontSize) * 0.5f), !enabled ? DIM : on || hov ? ON_ACCENT : TEXT, label);
    return hit;
  }
  float small_button_w(const char* label) { return text_w(f_small, label) + 22 * S; }
  void files_tip(const std::string& files) {
    if (files.empty() || !ModMenu::fileTips() || ImGui::IsAnyItemActive() || !ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_ForTooltip)) return;
    ImGui::BeginTooltip();
    if (ImGui::GetCursorPosY() > ImGui::GetStyle().WindowPadding.y + 1.0f) ImGui::Separator();
    ImGui::TextUnformatted(files.c_str());
    ImGui::EndTooltip();
  }
  // ImGui's own widgets (picker, popups) in the menu's colors.
  void push_widget_style() {
    const auto c = [](ImU32 v) { return ImGui::ColorConvertU32ToFloat4(v); };
    ImGui::PushStyleColor(ImGuiCol_FrameBg, c(CHIP));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, c(appearance::active ? CURSOR : RGBA(36, 42, 60)));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, c(appearance::active ? FOCUS : RGBA(46, 52, 72)));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, c(appearance::active ? appearance::popup : RGBA(9, 11, 20, 250)));
    ImGui::PushStyleColor(ImGuiCol_Border, c(BORDER));
    ImGui::PushStyleColor(ImGuiCol_Text, c(TEXT));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, c(DIM));
    ImGui::PushStyleColor(ImGuiCol_Header, c(CURSOR));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, c(appearance::active ? FOCUS : RGBA(255, 0, 95, 90)));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, c(appearance::active ? FOCUS : RGBA(255, 0, 95, 140)));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6 * S, 4 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8 * S, 8 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6 * S, 5 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
  }
  void pop_widget_style() { ImGui::PopStyleVar(4); ImGui::PopStyleColor(10); }

  // Palettes: 50 picked from Color Hunt, Coolors, Lospec and SchemeColor, each ordered darkest to lightest.
  // Auto can fill its slots from one (Palettes), and each also works as a gradient with its colors as stops.
  struct Palette { const char* name; const char* mood; std::vector<uint32_t> colors; };
  const std::vector<Palette>& palettes() {
    static const std::vector<Palette> p = {
        {"Nightshade", "gothic", {0x2E073F, 0x7A1CAC, 0xAD49E1, 0xEBD3F8}},
        {"Ink Pink", "gothic", {0x260D34, 0x452459, 0x87286A, 0xD03791, 0xFE6C90, 0xFFFFFF}},
        {"Vampire", "vampire", {0x000000, 0x8E1616, 0xE8C999, 0xF8EEDF}},
        {"Evil Rose", "dark", {0x000A05, 0x6B0D0D, 0x805232, 0xC80027, 0xE49470, 0xF3CFBF}},
        {"Demon Eyes", "demonic", {0x221622, 0x4C3A4B, 0x725D6F, 0x968496, 0xFFC200}},
        {"Inferno", "fiery", {0x03071E, 0x6A040F, 0xDC2F02, 0xF48C06, 0xFFBA08}},
        {"Ember", "fiery", {0x3B060A, 0x8A0000, 0xC83F12, 0xFFF287}},
        {"Rust Flame", "warm", {0x521C0D, 0xD5451B, 0xFF9B45, 0xF4E7E1}},
        {"Glacier", "icy", {0x0F2854, 0x1C4D8D, 0x4988C4, 0xBDE8F5}},
        {"Deep Steel", "cold", {0x0D1321, 0x1D2D44, 0x3E5C76, 0x748CAB, 0xF0EBD8}},
        {"Polar", "icy", {0x070810, 0x18284A, 0x52A5DE, 0xACD6F6, 0xEBF9FF}},
        {"Sea Slate", "calm", {0x2C3333, 0x395B64, 0xA5C9CA, 0xE7F6F2}},
        {"Arcade", "neon", {0x272727, 0x900DFF, 0xFF0181, 0x32DBF0, 0xFAE100}},
        {"Synth Gold", "neon", {0x090040, 0x471396, 0xB13BFF, 0xFFCC00}},
        {"Vaporwave", "neon", {0x000000, 0x9929EA, 0xFF5FCF, 0xFAEB92}},
        {"Toxic", "toxic", {0x000000, 0x4100C2, 0xEE1111, 0x00E6BF, 0xC0FF38}},
        {"Cyber Gum", "cyber", {0x3A2B3B, 0x2D4A54, 0x0C7475, 0xBC4A9B, 0xEB8D9C, 0xFFD8BA}},
        {"Dragon Volt", "neon", {0x010506, 0xE82B2B, 0x018AE6, 0x46FDFF, 0xF7F21D}},
        {"Oil Pastel", "pastel", {0x272744, 0x494D7E, 0x8B6D9C, 0xC69FA5, 0xF2D3AB, 0xFBF5EF}},
        {"Twilight", "pastel", {0x292831, 0x333F58, 0x4A7A96, 0xEE8695, 0xFBBBAD}},
        {"Sweet Bloom", "pastel", {0x253657, 0x6F4367, 0xE76D8A, 0xF5A1A1, 0xF8E9E5}},
        {"Candy Navy", "pastel", {0x15173D, 0x982598, 0xE491C9, 0xF1E9E9}},
        {"Field Camo", "military", {0x322822, 0x454E35, 0x6C5744, 0x957A5A, 0xDBB57E}},
        {"Olive Drab", "earthy", {0x283618, 0x606C38, 0xBC6C25, 0xDDA15E, 0xFEFAE0}},
        {"Fern Sand", "earthy", {0x1B211A, 0x628141, 0x8BAE66, 0xEBD5AB}},
        {"Earth Tone", "earthy", {0x0A0908, 0x22333B, 0x5E503F, 0xC6AC8F, 0xEAE0D5}},
        {"Navy Khaki", "earthy", {0x0A2947, 0x8B5E3C, 0xD3D4C0, 0xF3E4C9}},
        {"Black Gold", "royal", {0x000000, 0x14213D, 0xFCA311, 0xE5E5E5, 0xFFFFFF}},
        {"Purple Knight", "royal", {0x301C51, 0x6A5A85, 0x9D8BB3, 0xF5DB9B}},
        {"Majesty", "royal", {0x000D80, 0xBD1000, 0xBD8A00, 0xF9AD15}},
        {"Amethyst", "royal", {0x210F37, 0x4F1C51, 0xA55B4B, 0xDCA06D}},
        {"Violet Night", "royal", {0x10002B, 0x3C096C, 0x7B2CBF, 0xC77DFF, 0xE0AAFF}},
        {"Gunmetal Gold", "sleek", {0x222831, 0x393E46, 0xFFD369, 0xEEEEEE}},
        {"Carbon Teal", "sleek", {0x212121, 0x323232, 0x0D7377, 0x14FFEC}},
        {"Rustic Charm", "sleek", {0x252422, 0x403D39, 0xEB5E28, 0xCCC5B9, 0xFFFCF2}},
        {"Summer Hero", "heroic", {0x023047, 0x219EBC, 0xFB8500, 0x8ECAE6, 0xFFB703}},
        {"Flag Bearer", "heroic", {0x003049, 0xD62828, 0xF77F00, 0xFCBF49, 0xEAE2B7}},
        {"Star Captain", "heroic", {0x1D3557, 0x457B9D, 0xE63946, 0xA8DADC, 0xF1FAEE}},
        {"Pico Hero", "heroic", {0x1D2B53, 0x7E2553, 0xFF004D, 0xFAEF5D}},
        {"Angel Devil", "heroic", {0x1C1C1C, 0xE60100, 0xEEB720, 0xC5EFF6, 0xFDFBFA}},
        {"Dusk Ramp", "vintage", {0x0D2B45, 0x544E68, 0x8D697A, 0xD08159, 0xFFAA5E, 0xFFECD6}},
        {"Old Banner", "vintage", {0x540B0E, 0x335C67, 0x9E2A2B, 0xE09F3E, 0xFFF3B0}},
        {"Faded Coral", "vintage", {0x0F3040, 0x464858, 0xA56F63, 0xD99B7F}},
        {"Oxblood", "vintage", {0x2D0000, 0x6D0808, 0x757D6F, 0xEEEAD7}},
        {"Samurai", "samurai", {0x04373A, 0xB42D1C, 0x378673, 0xC09554, 0x91BF9F, 0xE5DFA3}},
        {"Pirate", "pirate", {0x010307, 0x395461, 0x835211, 0x449FAF, 0xF4D499, 0xB1F4FC}},
        {"Red Dragon", "draconic", {0x180606, 0x610008, 0xA32015, 0xC57200, 0xCDB023}},
        {"Jester", "chaotic", {0x000200, 0x270E42, 0x084605, 0x710A03, 0xCCD1D4, 0xFCFCFC}},
        {"Saiyan Kid", "anime", {0x252525, 0x8C2D0B, 0x076700, 0xC60209, 0xE4BF55, 0xE4CDBC}},
        {"Monk Orange", "anime", {0x101010, 0x4A5779, 0xC58945, 0xEF8028, 0xF5B877, 0xF9F8F2}},
    };
    return p;
  }
  // Gradient presets as color stops, dark to light. Rainbow and Mono are made on the fly. The palettes come
  // after them.
  struct GradPreset { const char* name; std::vector<uint32_t> stops; };
  const std::vector<GradPreset>& grad_presets() {
    static const std::vector<GradPreset> p = {
        {"Rainbow", {}},  // The first seven stay in their old places, since a slot's gradient is kept by its number
        {"Fire", {0x2A0000, 0x7A0000, 0xD42A00, 0xFF7A00, 0xFFD54A}},
        {"Ice", {0x060B2E, 0x0B1D51, 0x2F6FD6, 0x6FC3FF, 0xDDF9FF}},
        {"Toxic", {0x061A0A, 0x0F3D0F, 0x2E9E1F, 0x8BFF3A, 0xEFFFB0}},
        {"Sunset", {0x1B0A3C, 0x4B1673, 0xB52E6B, 0xF26B4F, 0xFFC46B}},
        {"Royal", {0x12002A, 0x3D0A6B, 0x7A2DB8, 0xB98A2E, 0xF2D58A}},
        {"Mono", {}},
        {"Blood", {0x120004, 0x3D0010, 0x7A0A1E, 0xB8122B, 0xE85A5A}},
        {"Ocean", {0x021821, 0x05374D, 0x0B6E7F, 0x2DB3A6, 0xB6F2DC}},
        {"Gold", {0x1F1203, 0x5C3A0A, 0xA6741C, 0xE0B341, 0xFFF0B3}},
        {"Neon", {0x14002E, 0x5B00B5, 0xFF00A8, 0xFF7AD9, 0x7AF6FF}},
        {"Forest", {0x0B1408, 0x22331A, 0x4A5E2A, 0x8C8A4B, 0xD9CFA0}},
        {"Steel", {0x0E1116, 0x2B323C, 0x56606E, 0x9AA5B1, 0xE6ECF2}},
        {"Rose", {0x2A0A16, 0x6B1F3C, 0xB44B73, 0xE89AB4, 0xFFE3EC}},
        {"Ember", {0x140A08, 0x3A1B12, 0x7A3418, 0xC7561E, 0xF2A65A}},
        {"Void", {0x05030A, 0x150B2B, 0x2E1B5C, 0x5E3FA8, 0xB9A6F2}},
    };
    return p;
  }
  uint32_t lerp_rgb(uint32_t a, uint32_t b, float t) {
    uint32_t v = 0;
    for (int sh = 16; sh >= 0; sh -= 8) {
      const float x = static_cast<float>(a >> sh & 0xFF) + (static_cast<float>(b >> sh & 0xFF) - static_cast<float>(a >> sh & 0xFF)) * t;
      v |= static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(x)), 0, 255)) << sh;
    }
    return v;
  }
  uint32_t hsv_rgb(float h, float s, float v) {
    float r, g, b;
    ImGui::ColorConvertHSVtoRGB(h - std::floor(h), std::clamp(s, 0.0f, 1.0f), std::clamp(v, 0.0f, 1.0f), r, g, b);
    const float c[3] = {r, g, b};
    return pack_rgb(c);
  }
  // OKLab (Bjorn Ottosson's) gives lightness, chroma and hue as the eye sees them. Gradients blend in it
  // (no muddy middle), and New colors builds its palettes in it (h in turns, 0..1).
  float to_lin(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
  float to_srgb(float c) { return c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f; }
  void rgb_oklab(uint32_t v, float lab[3]) {
    float c[3];
    unpack_rgb(v, c);
    const float r = to_lin(c[0]), g = to_lin(c[1]), b = to_lin(c[2]);
    const float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float q = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    lab[0] = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * q;
    lab[1] = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * q;
    lab[2] = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * q;
  }
  bool oklab_rgb(const float lab[3], float out[3]) {  // Returns false when outside sRGB (the result is clamped)
    const float l = lab[0] + 0.3963377774f * lab[1] + 0.2158037573f * lab[2];
    const float m = lab[0] - 0.1055613458f * lab[1] - 0.0638541728f * lab[2];
    const float q = lab[0] - 0.0894841775f * lab[1] - 1.2914855480f * lab[2];
    const float L3 = l * l * l, M3 = m * m * m, Q3 = q * q * q;
    const float lin[3] = {4.0767416621f * L3 - 3.3077115913f * M3 + 0.2309699292f * Q3,
                          -1.2684380046f * L3 + 2.6097574011f * M3 - 0.3413193965f * Q3,
                          -0.0041960863f * L3 - 0.7034186147f * M3 + 1.7076147010f * Q3};
    bool in = true;
    for (int k = 0; k < 3; k++) {
      in = in && lin[k] >= -0.001f && lin[k] <= 1.001f;
      out[k] = std::clamp(to_srgb(std::clamp(lin[k], 0.0f, 1.0f)), 0.0f, 1.0f);
    }
    return in;
  }
  uint32_t oklch_rgb(float L, float C, float h) {  // Lowers the chroma until it fits, keeping the hue and lightness
    float c[3];
    for (int i = 0; i < 40; i++, C *= 0.92f) {
      const float lab[3] = {L, C * std::cos(h * 6.2831853f), C * std::sin(h * 6.2831853f)};
      if (oklab_rgb(lab, c) || C < 0.002f) break;
    }
    return pack_rgb(c);
  }
  uint32_t lerp_oklab(uint32_t a, uint32_t b, float t) {
    float la[3], lb[3], m[3], c[3];
    rgb_oklab(a, la);
    rgb_oklab(b, lb);
    for (int k = 0; k < 3; k++) m[k] = la[k] + (lb[k] - la[k]) * t;
    oklab_rgb(m, c);
    return pack_rgb(c);
  }
  // A preset's color at t (0..1). A preset of -1 is the custom one. base is the first selected region's color.
  uint32_t grad_at(int preset, float t, uint32_t base) {
    if (preset < 0) {
      if (!g_grad_use_mid) return lerp_oklab(pack_rgb(g_grad_from), pack_rgb(g_grad_to), t);
      return t < 0.5f ? lerp_oklab(pack_rgb(g_grad_from), pack_rgb(g_grad_mid), t * 2.0f) : lerp_oklab(pack_rgb(g_grad_mid), pack_rgb(g_grad_to), t * 2.0f - 1.0f);
    }
    const size_t np = grad_presets().size();
    if (static_cast<size_t>(preset) >= np) {  // A palette, with its colors as the stops
      const auto& st = palettes()[(std::min)(static_cast<size_t>(preset) - np, palettes().size() - 1)].colors;
      const float x = std::clamp(t, 0.0f, 1.0f) * static_cast<float>(st.size() - 1);
      const size_t i = std::min(static_cast<size_t>(x), st.size() - 2);
      return lerp_oklab(st[i], st[i + 1], x - static_cast<float>(i));
    }
    const GradPreset& p = grad_presets()[static_cast<size_t>(preset)];
    if (!std::strcmp(p.name, "Rainbow")) {  // Yellow lighter, as the eye sees it, so it isn't mustard
      const float h = 0.08f + t * 0.85f;
      return oklch_rgb(0.70f + 0.17f * (std::max)(0.0f, 1.0f - std::fabs(h - 0.30f) / 0.12f), 0.16f, h);
    }
    if (!std::strcmp(p.name, "Mono")) {  // The base color's hue, dark to light
      float lab[3];
      rgb_oklab(base, lab);
      const float C = std::sqrt(lab[1] * lab[1] + lab[2] * lab[2]), h = std::atan2(lab[2], lab[1]) / 6.2831853f;
      return oklch_rgb(0.18f + 0.74f * t, C * (0.6f + 0.4f * std::sin(t * 3.14159f)), h);
    }
    const auto& st = p.stops;
    if (st.size() == 1) return st[0];
    const float x = std::clamp(t, 0.0f, 1.0f) * static_cast<float>(st.size() - 1);
    const size_t i = std::min(static_cast<size_t>(x), st.size() - 2);
    return lerp_oklab(st[i], st[i + 1], x - static_cast<float>(i));
  }
  int g_regions_n = 0;  // the regions listed now
  std::string part_name(const std::string& k) { return recolor_test::partName(k); }
  std::string part_label(const recolor_test::View& v, const std::string& k) { return recolor_test::partLabel(v.title.substr(0, v.title.find(' ')), k); }
  std::vector<int> g_leads;  // Per region, the row it's listed under. Regions that look the same share one
  int lead_of(int r) { return r >= 0 && r < static_cast<int>(g_leads.size()) ? g_leads[static_cast<size_t>(r)] : r; }
  void set_selection(const std::vector<int>& s) {
    g_sel.clear();
    for (int r : s) {
      if (r < 0 || r >= g_regions_n) continue;  // another target's numbers don't carry over
      const int l = lead_of(r);                 // For a twin, its row
      if (std::find(g_sel.begin(), g_sel.end(), l) == g_sel.end()) g_sel.push_back(l);
    }
    recolor_test::selectMany(g_sel);
  }

  // Auto colors spread two to ten slots (each a color or a gradient) over the outfit's parts. Lines and (by
  // default) skin stay. The biggest parts take the slots in turn, and smaller parts go with the big part
  // their color was closest to. Neutrals (metal, white cloth) get a faint tint. Every part keeps its
  // brightness relative to the others on its slot, so darker parts stay darker.
  // Swap moves the slots around under the same rules, and New colors gives the slots new colors.
  struct Slot { bool gradient = false; int preset = 0; float col[3] = {}; };
  constexpr int kMaxSlots = 10;
  Slot g_slots[kMaxSlots] = {{false, 0, {0.72f, 0.08f, 0.14f}}, {false, 0, {0.10f, 0.12f, 0.18f}},
                             {false, 0, {0.90f, 0.84f, 0.72f}}, {false, 0, {0.86f, 0.64f, 0.14f}}};
  const char* const kSlotNames[kMaxSlots] = {"Main", "Second", "Third", "Accent", "Extra 1", "Extra 2", "Extra 3", "Extra 4", "Extra 5", "Extra 6"};
  int g_nslots = 4;  // 2 to kMaxSlots
  bool g_keep_skin = true;
  int g_seed = 0;
  struct AutoLook { int seed = 0, n = 0; Slot slots[kMaxSlots]; };
  std::vector<AutoLook> g_looks;  // Earlier looks (from Swap, New colors), newest last. Previous goes back through them
  std::vector<int> g_slot_regions[kMaxSlots];  // Where each slot went last time, for showing them
  // The skin before Auto changed it, per fighter and part ("SOL Color 8#0"). Maps region -> lit, shadow, and
  // whether you had edited it then. Turning Keep skin back on puts it back: your own edits exactly, and
  // untouched regions reset (not turned into edits).
  struct SkinSnap { uint32_t lit = 0, shadow = 0; bool edited = false; };
  struct SkinSnaps { uint64_t map_sig = 0; std::map<int, SkinSnap> regions; };  // map_sig is the regions as they were. If they were remapped since, the snapshot is dropped
  std::map<std::string, SkinSnaps> g_skin_snap;
  uint64_t map_sig(const recolor_test::View& v) {  // The part's region map as numbered now (count and the game's colors)
    uint64_t h = 1469598103934665603ull ^ v.regions.size();
    for (const auto& rg : v.regions) h = (h ^ rg.orig_lit) * 1099511628211ull;
    return h;
  }
  // Called when it's another fighter, the body / weapon switches, or the editor closes, since what was picked
  // belongs to the old one.
  void forget_selection() {
    g_sel.clear();
    g_sel_anchor = -1;
    g_pick_region = -1;
    for (auto& sr : g_slot_regions) sr.clear();
  }
  float luma(uint32_t c) { return (0.2126f * (c >> 16 & 0xFF) + 0.7152f * (c >> 8 & 0xFF) + 0.0722f * (c & 0xFF)) / 255.0f; }
  uint32_t slot_color(int s, float t, uint32_t base) {
    const Slot& sl = g_slots[s];
    return sl.gradient ? grad_at(sl.preset, t, base) : pack_rgb(sl.col);
  }
  float hue_gap(uint32_t a, uint32_t b) {
    float ca[3], cb[3], ha, sa, va, hb, sb, vb;
    unpack_rgb(a, ca); unpack_rgb(b, cb);
    ImGui::ColorConvertRGBtoHSV(ca[0], ca[1], ca[2], ha, sa, va);
    ImGui::ColorConvertRGBtoHSV(cb[0], cb[1], cb[2], hb, sb, vb);
    const float dh = std::min(std::fabs(ha - hb), 1.0f - std::fabs(ha - hb));
    return dh * 2.0f * std::min(sa, sb) + std::fabs(va - vb) + std::fabs(sa - sb) * 0.5f;
  }
  std::mt19937& auto_rng() { static std::mt19937 r(std::random_device{}()); return r; }
  float auto_rand(float a, float b) { return a + (b - a) * std::uniform_real_distribution<float>(0.0f, 1.0f)(auto_rng()); }
  // The skin is about to change. Save its colors now, the first time only, so Keep skin can put them back.
  void snap_skin(const recolor_test::View& v, const std::vector<int>& regions) {
    auto& snaps = g_skin_snap[v.title + "#" + std::to_string(v.part)];
    const uint64_t sig = map_sig(v);
    if (snaps.map_sig != sig) snaps = SkinSnaps{sig, {}};
    auto& snap = snaps.regions;
    for (int r : regions)
      if (r >= 0 && r < static_cast<int>(v.regions.size())) {
        const auto& rg = v.regions[static_cast<size_t>(r)];
        snap.emplace(r, SkinSnap{rg.lit, rg.shadow, rg.edited});
      }
  }
  // Keep skin turned back on restores the skin as it was (your edits exactly, untouched regions back to the
  // game's own), and the snapshot is done with.
  std::vector<recolor_test::Pick> skin_restore(const recolor_test::View& v) {
    std::vector<recolor_test::Pick> picks;
    auto it = g_skin_snap.find(v.title + "#" + std::to_string(v.part));
    if (it == g_skin_snap.end()) return picks;
    if (it->second.map_sig == map_sig(v))  // If remapped since, the numbers mean other regions now, so nothing is put back
      for (const auto& [r, c] : it->second.regions) {
        if (r >= static_cast<int>(v.regions.size())) continue;
        picks.push_back(c.edited ? recolor_test::Pick{r, c.lit, 1, c.shadow} : recolor_test::Pick{r, 0, 3, 0});  // Your edit exactly, otherwise the game's color
      }
    g_skin_snap.erase(it);
    return picks;
  }
  // picks holds more picks for the same update (Keep skin's restore), applied first.
  void auto_apply(const recolor_test::View& v, std::vector<recolor_test::Pick> picks = {}) {
    const int n = g_nslots;
    std::vector<const recolor_test::GroupView*> colored, neutral;
    for (const auto& g : v.groups) {
      if (g.line || (g.skin && g_keep_skin) || g.regions.empty()) continue;
      if (g.skin) snap_skin(v, g.regions);  // With Keep skin off the skin changes, so save it to put back later
      (g.neutral ? neutral : colored).push_back(&g);
    }
    auto worn = [&](const recolor_test::GroupView* g) { return v.regions[static_cast<size_t>(g->regions[0])].orig_lit; };
    std::mt19937 rng(static_cast<uint32_t>(g_seed) * 7919u + 13u);
    std::vector<int> perm(static_cast<size_t>(n));
    for (int i = 0; i < n; i++) perm[static_cast<size_t>(i)] = i;
    if (g_seed > 0) std::shuffle(perm.begin(), perm.end(), rng);
    std::vector<int> slot(colored.size(), 0);
    const size_t big = (std::min)(static_cast<size_t>(n), colored.size());
    for (size_t i = 0; i < big; i++) slot[i] = perm[i];
    for (size_t i = big; i < colored.size(); i++) {  // Each goes with the big part it looked most like
      size_t best = 0;
      float gap = 1e9f;
      for (size_t b = 0; b < big; b++) {
        const float d = hue_gap(worn(colored[i]), worn(colored[b]));
        if (d < gap) { gap = d; best = b; }
      }
      slot[i] = slot[best];
      if (g_seed > 0 && rng() % 5 == 0) slot[i] = perm.back();  // Now and then use the last slot (the accent)
    }
    for (auto& sr : g_slot_regions) sr.clear();
    for (int s = 0; s < n; s++) {
      std::vector<size_t> mine;
      for (size_t i = 0; i < colored.size(); i++) if (slot[i] == s) mine.push_back(i);
      if (mine.empty()) continue;
      if (g_slots[s].gradient) {  // Every region of its parts gets its own step, dark to light as worn, so the whole gradient shows
        std::vector<int> rs;
        for (size_t k : mine) rs.insert(rs.end(), colored[k]->regions.begin(), colored[k]->regions.end());
        std::stable_sort(rs.begin(), rs.end(), [&](int a, int b) {
          return luma(v.regions[static_cast<size_t>(a)].orig_lit) < luma(v.regions[static_cast<size_t>(b)].orig_lit);
        });
        for (size_t i = 0; i < rs.size(); i++) {
          const float t = rs.size() == 1 ? 0.5f : static_cast<float>(i) / static_cast<float>(rs.size() - 1);
          picks.push_back({rs[i], grad_at(g_slots[s].preset, t, pack_rgb(g_slots[s].col)), 2, 0});
          g_slot_regions[s].push_back(rs[i]);
        }
        continue;
      }
      const float anchor = std::max(luma(worn(colored[mine[0]])), 0.04f);
      for (size_t k = 0; k < mine.size(); k++) {
        const auto* g = colored[mine[k]];
        const float t = mine.size() == 1 ? 0.0f : static_cast<float>(k) / static_cast<float>(mine.size() - 1);
        float c[3], h, sat, val;
        unpack_rgb(slot_color(s, t, worn(g)), c);
        ImGui::ColorConvertRGBtoHSV(c[0], c[1], c[2], h, sat, val);
        const float ratio = luma(worn(g)) / anchor;
        val = std::clamp(val * std::pow(ratio, 0.85f), 0.04f, 1.0f);
        const uint32_t out = hsv_rgb(h, sat, val);
        for (int r : g->regions) { picks.push_back({r, out, 2, 0}); g_slot_regions[s].push_back(r); }
      }
    }
    const int tint = perm[static_cast<size_t>(1 % n)];  // Neutrals get a faint tint of one slot and keep their own brightness
    for (const auto* g : neutral) {
      float c[3], h, sat, val, wc[3], wh, ws, wv;
      unpack_rgb(slot_color(tint, 0.5f, worn(g)), c);
      ImGui::ColorConvertRGBtoHSV(c[0], c[1], c[2], h, sat, val);
      unpack_rgb(worn(g), wc);
      ImGui::ColorConvertRGBtoHSV(wc[0], wc[1], wc[2], wh, ws, wv);
      const uint32_t out = hsv_rgb(h, sat * 0.18f, wv);
      for (int r : g->regions) { picks.push_back({r, out, 2, 0}); g_slot_regions[tint].push_back(r); }
    }
    if (!picks.empty()) recolor_test::setPairs(picks, 0);  // Each region gets its own part's color, since twins may be different parts
  }
  bool has_eye(const std::string& s) {  // Any case, so "Eye" and "eyelash" both match
    std::string l = s;
    for (auto& ch : l) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return l.find("eye") != std::string::npos;
  }
  // Skin & eyes: a new skin tone (natural to stylised) on the skin groups and a new eye color on the rows
  // named with "eye", nothing else. Each keeps its brightness next to the others, as auto_apply does.
  // It was asked for, so Keep skin is set aside.
  void skin_and_eyes(const recolor_test::View& v) {
    const int R = static_cast<int>(v.regions.size());
    std::vector<char> eye(static_cast<size_t>(R), 0);
    for (int r = 0; r < R; r++) eye[static_cast<size_t>(r)] = has_eye(region_label(v, r)) || has_eye(region_label(v, lead_of(r)));  // For a twin, its row's name
    float sh, ss, sv;  // the skin
    if (auto_rand(0.0f, 1.0f) < 0.6f) { sh = auto_rand(0.02f, 0.10f); ss = auto_rand(0.18f, 0.6f); sv = auto_rand(0.3f, 0.95f); }  // Natural, pale to dark
    else { sh = auto_rand(0.0f, 1.0f); ss = auto_rand(0.1f, 0.55f); sv = auto_rand(0.4f, 0.95f); }  // Stylised, like blue, green or grey
    const float eh = auto_rand(0.0f, 1.0f), es = auto_rand(0.45f, 0.9f), ev = auto_rand(0.5f, 0.95f);  // the eyes
    auto keep = [](uint32_t worn, float anchor, float h, float s, float val) {  // Keeps its brightness next to the first one's
      return hsv_rgb(h, s, std::clamp(val * std::pow(luma(worn) / anchor, 0.85f), 0.04f, 1.0f));
    };
    std::vector<recolor_test::Pick> picks;
    float anchor = -1.0f;
    for (const auto& g : v.groups) {
      if (!g.skin || g.line || g.regions.empty()) continue;
      std::vector<int> mine;
      for (int r : g.regions) if (r >= 0 && r < R && !eye[static_cast<size_t>(r)]) mine.push_back(r);
      if (mine.empty()) continue;
      const uint32_t w = v.regions[static_cast<size_t>(g.regions[0])].orig_lit;
      if (anchor < 0) anchor = (std::max)(luma(w), 0.04f);
      snap_skin(v, mine);  // So turning Keep skin back on can put it back
      const uint32_t out = keep(w, anchor, sh, ss, sv);
      for (int r : mine) picks.push_back({r, out, 2, 0});
    }
    anchor = -1.0f;
    for (int r = 0; r < R; r++) {
      if (!eye[static_cast<size_t>(r)]) continue;
      const uint32_t w = v.regions[static_cast<size_t>(r)].orig_lit;
      if (anchor < 0) anchor = (std::max)(luma(w), 0.04f);
      picks.push_back({r, keep(w, anchor, eh, es, ev), 2, 0});
    }
    if (!picks.empty()) recolor_test::setPairs(picks, 0);
  }
  bool palette_row(size_t i, bool on = false) {  // A popup row with the name, then the colors
    const Palette& p = palettes()[i];
    ImGui::PushID(static_cast<int>(i));
    const bool hit = ImGui::Selectable("##pal", on, 0, ImVec2(250 * S, ImGui::GetTextLineHeight()));
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddText(ImVec2(a.x + 2 * S, a.y), ImGui::GetColorU32(ImGuiCol_Text), p.name);
    const float sw = 18 * S, x = b.x - sw * static_cast<float>(p.colors.size());  // Right-aligned
    for (size_t k = 0; k < p.colors.size(); k++)
      d->AddRectFilled(ImVec2(x + sw * k, a.y + 1 * S), ImVec2(x + sw * (k + 1), b.y - 1 * S), rgb_u32(p.colors[k]));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", p.mood);
    ImGui::PopID();
    return hit;
  }
  void remember_look();
  // A palette onto the slots, one role each. Main gets its most colorful middle color, Second the darkest,
  // Third the lightest, Accent the most colorful one left, then the rest. Uses as many slots as it has colors.
  void fill_from_palette(size_t i) {
    remember_look();
    std::vector<uint32_t> left = palettes()[i].colors;
    auto lc = [](uint32_t c, float& L, float& C) { float lab[3]; rgb_oklab(c, lab); L = lab[0]; C = std::sqrt(lab[1] * lab[1] + lab[2] * lab[2]); };
    auto take = [&](auto score) {
      size_t best = 0;
      float bs = -1e9f;
      for (size_t k = 0; k < left.size(); k++) {
        float L, C;
        lc(left[k], L, C);
        const float sc = score(L, C);
        if (sc > bs) { bs = sc; best = k; }
      }
      const uint32_t c = left[best];
      left.erase(left.begin() + static_cast<std::ptrdiff_t>(best));
      return c;
    };
    std::vector<uint32_t> out;
    out.push_back(take([](float L, float C) { return C * (1.0f - std::fabs(L - 0.55f)); }));
    if (!left.empty()) out.push_back(take([](float L, float) { return -L; }));
    if (!left.empty()) out.push_back(take([](float L, float) { return L; }));
    if (!left.empty()) out.push_back(take([](float, float C) { return C; }));
    out.insert(out.end(), left.begin(), left.end());
    g_nslots = std::clamp(static_cast<int>(out.size()), 2, kMaxSlots);
    for (int k = 0; k < g_nslots; k++) {
      unpack_rgb(out[static_cast<size_t>(k) % out.size()], g_slots[k].col);
      g_slots[k].gradient = false;
    }
  }
  void remember_look() {  // For Previous. Keeps the last 32
    AutoLook l;
    l.seed = g_seed;
    l.n = g_nslots;
    std::copy(g_slots, g_slots + kMaxSlots, l.slots);
    g_looks.push_back(l);
    if (g_looks.size() > 32) g_looks.erase(g_looks.begin());
  }
  // New colors: a palette that holds together. It picks a color scheme (related hues: close, opposite,
  // split, three apart, one hue, or neutrals with one accent) from a base hue, and gives each slot a role by
  // lightness. Main is the base color, Second a dark, Third a light, Accent the scheme's other hue, and extras
  // are shades of the scheme's hues. It never uses more than the scheme's two or three hues, so the slots
  // never repeat a strong green three times.
  void new_colors() {
    remember_look();
    float h0 = auto_rand(0.0f, 1.0f);
    if (h0 > 0.30f && h0 < 0.40f && auto_rand(0.0f, 1.0f) < 0.7f) h0 = auto_rand(0.0f, 1.0f);  // Yellow-greens are the muddy ones, so pick them less often
    static const std::vector<std::vector<float>> schemes = {
        {0.0f, 1.0f / 12.0f, -1.0f / 12.0f},  // close hues
        {0.0f, 0.5f},                         // opposites
        {0.0f, 0.42f, 0.58f},                 // split opposites
        {0.0f, 1.0f / 3.0f, 2.0f / 3.0f},     // three apart
        {0.0f},                               // one hue
        {0.0f, 0.5f},                         // neutrals and one accent (Main and Second barely colored)
    };
    const uint32_t weights[6] = {3, 3, 2, 1, 2, 3};
    uint32_t pick = auto_rng()() % (g_nslots < 4 ? 11u : 14u), k = 0;  // Under four slots, skip neutrals-and-accent since it would be all grey
    while (pick >= weights[k]) pick -= weights[k++];
    const auto& H = schemes[k];
    const bool neutral = k == 5;
    auto hue = [&](size_t i) { return h0 + H[i % H.size()] + auto_rand(-0.015f, 0.015f); };
    for (int s = 0; s < g_nslots; s++) {
      float L, C, h;
      switch (g_nslots < 4 && s == g_nslots - 1 ? 3 : s) {  // Under four slots, the last one is the accent
        case 0: L = auto_rand(0.42f, 0.68f); C = neutral ? auto_rand(0.01f, 0.04f) : auto_rand(0.09f, 0.17f); h = hue(0); break;  // Main
        case 1: L = auto_rand(0.14f, 0.28f); C = auto_rand(0.01f, 0.06f); h = hue(auto_rand(0.0f, 1.0f) < 0.5f ? 0 : 1); break;     // a dark
        case 2: L = auto_rand(0.80f, 0.93f); C = auto_rand(0.01f, 0.05f); h = hue(0); break;                                         // a light
        case 3: L = auto_rand(0.55f, 0.80f); C = auto_rand(0.12f, 0.20f); h = hue(H.size() - 1); break;                              // Accent
        default: {  // shades of the scheme's hues, dark, mid or light
          const float steps[3] = {0.32f, 0.52f, 0.72f};
          L = steps[auto_rng()() % 3] + auto_rand(-0.05f, 0.05f);
          C = auto_rand(0.03f, 0.13f);
          h = hue(static_cast<size_t>(s - 3));
        }
      }
      if (H.size() == 1 && (s == 3 || (g_nslots < 4 && s == g_nslots - 1))) h = h0 + auto_rand(-0.04f, 0.04f);  // With one hue, the accent is a brighter version of it
      unpack_rgb(oklch_rgb(L, C, h), g_slots[s].col);
      g_slots[s].gradient = false;
    }
  }
  void add_slot() {  // Uses a hue turned away from Main's, so it stands apart
    float h, s, val;
    ImGui::ColorConvertRGBtoHSV(g_slots[0].col[0], g_slots[0].col[1], g_slots[0].col[2], h, s, val);
    const int i = g_nslots++;
    g_slots[i] = Slot{};
    unpack_rgb(hsv_rgb(h + 0.618034f * static_cast<float>(i), (std::max)(s, 0.45f), (std::max)(val, 0.5f)), g_slots[i].col);
  }
  void remove_slot(int s) {
    for (int k = s; k + 1 < g_nslots; k++) g_slots[k] = g_slots[k + 1];
    g_nslots--;
  }
  // The Auto tab shows the slots, then the looks. Clicking a slot shows its color or gradient and where it
  // went, right-click removes it, and "+" adds one more.
  void draw_auto(ImDrawList* dl, float x0, float x1, float& y, const recolor_test::View& v) {
    if (v.groups.empty()) {
      text(dl, f_small, ImVec2(x0, y), MUTED, "Loading...");
      y += f_small->FontSize + 10 * S;
      return;
    }
    const float tw = (x1 - x0 - 4 * S * 3) / 4.0f, th = 40 * S;  // Four to a row
    const int tiles = (std::min)(g_nslots + 1, kMaxSlots);    // The slots, plus "+" while under ten
    for (int s = 0; s < tiles; s++) {
      const ImVec2 a(x0 + static_cast<float>(s % 4) * (tw + 4 * S), y + static_cast<float>(s / 4) * (th + 4 * S)), b(a.x + tw, a.y + th);
      ImGui::PushID(s);
      if (s == g_nslots) {  // The "+" tile adds one more
        const bool hit = clicked_rect("slot_add", a, b);
        const bool hov = ImGui::IsItemHovered();
        dl->AddRect(a, b, hov ? RED : BORDER);
        text(dl, f_bold, ImVec2((a.x + b.x - text_w(f_bold, "+")) * 0.5f, (a.y + b.y - f_bold->FontSize) * 0.5f), hov ? TEXT : MUTED, "+");
        if (hov) ImGui::SetTooltip("Add a slot");
        if (hit) { add_slot(); auto_apply(v); }
        ImGui::PopID();
        continue;
      }
      const float sh = th - f_small->FontSize - 6 * S;
      if (g_slots[s].gradient)
        for (int k = 0; k < 16; k++)
          dl->AddRectFilled(ImVec2(a.x + tw * k / 16.0f, a.y), ImVec2(a.x + tw * (k + 1) / 16.0f, a.y + sh),
                            rgb_u32(grad_at(g_slots[s].preset, k / 15.0f, pack_rgb(g_slots[s].col))));
      else
        dl->AddRectFilled(a, ImVec2(b.x, a.y + sh), rgb_u32(pack_rgb(g_slots[s].col)));
      const bool hit = clicked_rect("slot", a, b);
      const bool hov = ImGui::IsItemHovered();
      dl->AddRect(a, b, hov ? RED : BORDER);
      text(dl, f_small, ImVec2(a.x + 4 * S, b.y - f_small->FontSize - 2 * S), hov ? TEXT : LABEL, kSlotNames[s]);
      bool removed = false;
      push_widget_style();
      if (ImGui::BeginPopupContextItem("slot_ctx")) {
        if (ImGui::MenuItem("Remove", nullptr, false, g_nslots > 2)) { remove_slot(s); removed = true; }
        ImGui::EndPopup();
      }
      pop_widget_style();
      if (removed) { auto_apply(v); ImGui::PopID(); break; }  // The rest moved down, so they're drawn next frame
      if (hit) {
        ImGui::OpenPopup("slotpop");
        if (!g_slot_regions[s].empty()) set_selection(g_slot_regions[s]);
      }
      push_widget_style();
      if (ImGui::BeginPopup("slotpop")) {
        ImGui::TextUnformatted(kSlotNames[s]);
        if (!g_slots[s].gradient) {
          ImGui::SetNextItemWidth(240 * S);
          ImGui::ColorPicker3("##slotcol", g_slots[s].col, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview |
                                                          ImGuiColorEditFlags_PickerHueBar | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_DisplayHex);
          if (ImGui::IsItemDeactivatedAfterEdit()) auto_apply(v);
        }
        ImGui::Separator();
        ImGui::TextDisabled("Or a gradient:");
        const auto& ps = grad_presets();
        for (size_t i = 0; i < ps.size(); i++) {
          if (i % 4) ImGui::SameLine();
          if (ImGui::Selectable(ps[i].name, g_slots[s].gradient && g_slots[s].preset == static_cast<int>(i), 0, ImVec2(56 * S, 0))) {
            g_slots[s].gradient = true;
            g_slots[s].preset = static_cast<int>(i);
            auto_apply(v);
          }
        }
        if (ImGui::BeginMenu("A palette's colors")) {
          for (size_t i = 0; i < palettes().size(); i++) {
            const int id = static_cast<int>(ps.size() + i);
            if (palette_row(i, g_slots[s].gradient && g_slots[s].preset == id)) { g_slots[s].gradient = true; g_slots[s].preset = id; auto_apply(v); }
          }
          ImGui::EndMenu();
        }
        if (g_slots[s].gradient && ImGui::Selectable("Single color")) { g_slots[s].gradient = false; auto_apply(v); }
        ImGui::EndPopup();
      }
      pop_widget_style();
      ImGui::PopID();
    }
    y += static_cast<float>((tiles + 3) / 4) * (th + 4 * S) + 4 * S;
    float bx = x0;
    auto at = [&](const char* label) {  // The next button's place, on another row when it doesn't fit
      const float w = small_button_w(label);
      if (bx > x0 && bx + w > x1) { bx = x0; y += CHIP_H * S + 4 * S; }
      const ImVec2 p(bx, y);
      bx += w + 4 * S;
      return p;
    };
    if (small_button(dl, "auto_apply", "Apply", at("Apply"))) auto_apply(v);
    if (small_button(dl, "auto_swap", "Swap", at("Swap"))) { remember_look(); g_seed++; auto_apply(v); }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Your colors trade places");
    if (small_button(dl, "auto_new", "New colors", at("New colors"))) { new_colors(); auto_apply(v); }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("New colors for the slots");
    if (small_button(dl, "auto_pal", "Palettes", at("Palettes"))) ImGui::OpenPopup("auto_palettes");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("One of 50 palettes onto the slots");
    push_widget_style();
    if (ImGui::BeginPopup("auto_palettes")) {
      if (ImGui::Selectable("Random palette")) { fill_from_palette(auto_rng()() % palettes().size()); auto_apply(v); }
      ImGui::Separator();
      ImGui::BeginChild("pals", ImVec2(272 * S, 320 * S));
      for (size_t i = 0; i < palettes().size(); i++)
        if (palette_row(i)) { fill_from_palette(i); auto_apply(v); ImGui::CloseCurrentPopup(); }
      ImGui::EndChild();
      ImGui::EndPopup();
    }
    pop_widget_style();
    if (small_button(dl, "auto_skin", "Skin & eyes", at("Skin & eyes"))) skin_and_eyes(v);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Only skin and eyes (rows named with \"eye\")");
    if (small_button(dl, "auto_back", "Previous", at("Previous"), !g_looks.empty())) {
      const AutoLook l = g_looks.back();
      g_looks.pop_back();
      g_seed = l.seed;
      g_nslots = l.n;
      std::copy(l.slots, l.slots + kMaxSlots, g_slots);
      auto_apply(v);
    }
    y += CHIP_H * S + 8 * S;
    {  // Keep skin (turned on again, the skin Auto changed goes back as it was), and which look this is
      const float tw2 = 36 * S, th2 = 18 * S;
      const ImVec2 ta(x1 - tw2, y), tb(x1, y + th2);
      const char* ks = "Keep skin";
      const float kx0 = ta.x - 8 * S - text_w(f_small, ks);
      text(dl, f_small, ImVec2(kx0, y + (th2 - f_small->FontSize) * 0.5f), LABEL, ks);
      if (clicked_rect("keepskin", ImVec2(kx0, y), tb)) {
        g_keep_skin = !g_keep_skin;
        auto_apply(v, g_keep_skin ? skin_restore(v) : std::vector<recolor_test::Pick>{});
      }
      dl->AddRectFilled(ta, tb, g_keep_skin ? RED : CHIP);
      const float k = th2 - 6 * S, kx = g_keep_skin ? tb.x - 3 * S - k : ta.x + 3 * S;
      dl->AddRectFilled(ImVec2(kx, ta.y + 3 * S), ImVec2(kx + k, ta.y + 3 * S + k), g_keep_skin ? ON_ACCENT : MUTED);
      text(dl, f_small, ImVec2(x0, y + (th2 - f_small->FontSize) * 0.5f), DIM, "Look " + std::to_string(g_seed + 1));
      y += th2 + 10 * S;
    }
  }
  void apply_gradient(int preset, const recolor_test::View& v) {
    if (g_sel.empty()) return;
    const int R = static_cast<int>(v.regions.size());
    const uint32_t base = g_sel[0] < R ? v.regions[static_cast<size_t>(g_sel[0])].lit : 0;
    std::vector<int> rs;  // the steps, in order
    for (int row : g_sel) {
      if (row < 0 || row >= R) continue;
      if (!g_grad_each) { rs.push_back(row); continue; }
      for (int r = 0; r < R; r++) if (r == row || lead_of(r) == row) rs.push_back(r);  // The row and its look-alikes, each its own step
    }
    if (g_grad_dark)
      std::stable_sort(rs.begin(), rs.end(), [&](int a, int b) { return luma(v.regions[static_cast<size_t>(a)].orig_lit) < luma(v.regions[static_cast<size_t>(b)].orig_lit); });
    std::vector<recolor_test::Pick> picks;
    const size_t n = rs.size();
    for (size_t k = 0; k < n; k++)
      picks.push_back({rs[k], grad_at(preset, n == 1 ? 0.5f : static_cast<float>(k) / static_cast<float>(n - 1), base), 2, 0});
    recolor_test::setPairs(picks, g_grad_each ? 0 : 1);  // Each region its own step, otherwise a row's look-alikes move with it
  }
  void paste_to(const std::vector<int>& regions) {
    if (!g_clip_set) return;
    std::vector<recolor_test::Pick> picks;
    for (int r : regions) picks.push_back({r, g_clip_lit, 1, g_clip_shadow});
    recolor_test::setPairs(picks);
  }
  int g_esc_used = -1;  // the frame Esc was used for something else (closing the pick's list)
  // Esc with the mouse on (or focus in) the current window clears the selection.
  void deselect_on_escape() {
    if (g_esc_used == ImGui::GetFrameCount()) return;
    if (g_sel.empty() || !ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return;
    if (ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive()) return;  // Esc there cancels the typing, not the selection
    if (!ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && !ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) return;
    set_selection({});
    g_sel_anchor = -1;
  }
  // The flat texture of the shown part (edits on), with the selection lit and boxed in red. Shown whole, or
  // zoomed to the selection.
  void draw_texture_view() {
    static int seen = 0, tw = 0, th = 0;
    static ImTextureID tex = 0;
    static float box[4] = {};
    static float zl = 1.0f, zc[2] = {0.5f, 0.5f};  // zoom level (1: the whole texture) and the middle of what's seen (0..1)
    static int map = 0;  // 0 lit, 1 shadow, 2 decal lines
    // Painting state: the tool, its brush, and what's under the mouse (Photoshop-like)
    enum Tool { kPick, kBrush, kEraser, kFill, kDropper, kLine, kRect, kEllipse, kRegions };
    static bool rg_out = false, rg_loose = false, rg_drag = false;
    static float rg_size = 16.0f;
    static std::vector<float> rg_pts;
    static int rg_part = -1, rg_frame = 0;
    static int tool = kPick, tool_before_dropper = kBrush;
    static recolor_test::PaintBrush brush;
    static bool shadow_too = true, contiguous = true;
    static int tolerance = 24;
    static bool shape_filled = false, shaping = false;  // Shapes are filled or outline (a line is always outline), and whether one is being dragged
    static float shape_u = 0, shape_v = 0;              // Where the shape was pressed
    static int shape_frame = 0;                         // The last frame it was seen. A gap drops it
    static bool stroking = false, have_last = false;
    static float last_u = 0, last_v = 0, prev_u = -1, prev_v = -1;
    static std::vector<uint8_t> view_px;  // the picture as shown (for the eyedropper)
    static int stroke_part = -1, stroke_map = -1, stroke_tool = -1;
    static int view_w = 0, view_h = 0;
    const auto heldView = recolor_test::viewSnapshot();
    const auto& v = *heldView;
    if (map == 2 && !v.decal_lines) map = 0;
    recolor_test::textureViewMap(map);
    recolor_test::textureViewPlain(tool != kPick && tool != kRegions);  // With a paint tool out, show the picture undimmed
    recolor_test::textureViewOpen(true);
    {
      std::vector<uint8_t> px;
      int w = 0, h = 0;
      static int gen = -1;
      if (gen != device_gen) { gen = device_gen; tex = 0; seen = 0; }  // From an old device, so it's dropped, not released
      if (recolor_test::textureView(seen, px, w, h, box) && upload_rgba) {
        if (!px.empty() && w > 0 && h > 0) { tex = upload_rgba(px.data(), w, h, tex); tw = w; th = h; view_px = px; view_w = w; view_h = h; }
        else { tex = upload_rgba(nullptr, 0, 0, tex); tw = th = 0; }  // Nothing to show, so the old picture goes
      }
    }
    ImGuiIO& io = ImGui::GetIO();
    Frame f = begin_window("Texture##sl_texview", "Texture", ImVec2(io.DisplaySize.x * 0.02f, io.DisplaySize.y * 0.30f), ImVec2(380 * S, 430 * S),
                           ImVec2(220 * S, 240 * S), true);
    if (f.closed) g_texview = false;
    deselect_on_escape();
    if (!f.collapsed) {
      ImDrawList* dl = f.dl;
      const float pad = PAD * S;
      float y = f.o.y + f.head + pad * 0.6f;
      {  // Which part (shared with the editor, so switching it here switches the editor) and which texture
        auto partName = [&](const std::string& k) { return part_label(v, k); };
        const char* maps[3] = {"Lit", "Shadow", "Lines"};
        const float cw = (f.w - 2 * pad - 6 * S) * 0.5f;
        push_widget_style();
        ImGui::SetCursorScreenPos(ImVec2(f.o.x + pad, y));
        ImGui::SetNextItemWidth(cw);
        const std::string cur = v.part >= 0 && v.part < static_cast<int>(v.parts.size()) ? partName(v.parts[static_cast<size_t>(v.part)]) : std::string("-");
        if (ImGui::BeginCombo("##tv_part", cur.c_str())) {
          for (int i = 0; i < static_cast<int>(v.parts.size()); i++) {
            const std::string n = partName(v.parts[static_cast<size_t>(i)]) + (v.part_hidden.size() > static_cast<size_t>(i) && v.part_hidden[static_cast<size_t>(i)] ? "  (move only)" : "");
            if (ImGui::Selectable(n.c_str(), i == v.part) && i != v.part && i < static_cast<int>(v.part_ids.size()))
              recolor_test::showPart(v.part_ids[static_cast<size_t>(i)]);
          }
          ImGui::EndCombo();
        }
        ImGui::SetCursorScreenPos(ImVec2(f.o.x + pad + cw + 6 * S, y));
        ImGui::SetNextItemWidth(cw);
        if (ImGui::BeginCombo("##tv_map", maps[map])) {
          for (int i = 0; i < 3; i++) {
            if (i == 2 && !v.decal_lines) continue;  // This part has no decal lines
            if (ImGui::Selectable(maps[i], i == map)) map = i;
          }
          ImGui::EndCombo();
        }
        pop_widget_style();
        y += ImGui::GetFrameHeight() + pad * 0.5f;
      }
      const bool can_paint = map != 2 && v.tex_w > 0;  // The decal's lines aren't painted here
      if (!can_paint && tool != kPick) tool = kPick;
      const bool shape = tool == kLine || tool == kRect || tool == kEllipse;
      const bool outline = tool == kLine || (shape && !shape_filled);  // Drawn with the brush
      {  // the tools
        const char* names[9] = {"Pick", "Brush", "Eraser", "Fill", "Eyedropper", "Line", "Rectangle", "Ellipse", "Regions"};
        const char* tips[9] = {"Select a region (Shift adds)", "Paint \xC2\xB7 Shift: line \xC2\xB7 Alt: pick color",
                               "Erase paint", "Fill similar colors \xC2\xB7 Alt: pick color", "Click to take a color for the brush",
                               "Drag a line \xC2\xB7 Shift: 0/45/90\xC2\xB0 \xC2\xB7 Alt: pick color", "Drag a rectangle \xC2\xB7 Shift: square \xC2\xB7 Alt: pick color",
                               "Drag an ellipse \xC2\xB7 Shift: circle \xC2\xB7 Alt: pick color",
                               "Brush texels into the selected region, or out of every region \xC2\xB7 Alt: pick the region"};
        float bx = f.o.x + pad;
        for (int i = 0; i < 9; i++) {
          if (i > 0 && bx + small_button_w(names[i]) > f.o.x + f.w - pad) { y += CHIP_H * S + pad * 0.3f; bx = f.o.x + pad; }  // Too narrow, so go to the next row
          ImGui::PushID(9100 + i);
          if (small_button(dl, "tool", names[i], ImVec2(bx, y), i == kPick || can_paint, tool == i)) {
            if (i == kDropper && tool != kDropper) tool_before_dropper = tool == kPick || tool == kRegions ? kBrush : tool;
            tool = i;
          }
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tips[i]);
          if (i != kPick && i != kDropper) files_tip(v.part_files);
          ImGui::PopID();
          bx += small_button_w(names[i]) + 4 * S;
        }
        if (v.painted && small_button(dl, "tv_clear", "Clear paint", ImVec2(bx + 8 * S, y), can_paint)) recolor_test::paintClear(map == 1 ? 1 : shadow_too ? 2 : 0);
        if (v.painted) files_tip(v.part_files);
        if (v.painted) bx += 8 * S + small_button_w("Clear paint") + 4 * S;
        {  // Undo and redo are the editor's own (paint and colors, in the order they were made)
          float rx = f.o.x + f.w - pad - small_button_w("Redo") - 4 * S - small_button_w("Undo");
          if (rx < bx + 8 * S) { y += CHIP_H * S + pad * 0.3f; rx = f.o.x + pad; }  // Too narrow, so they get their own row
          if (small_button(dl, "tv_undo", "Undo", ImVec2(rx, y), v.can_undo)) recolor_test::undo();
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ctrl+Z");
          if (small_button(dl, "tv_redo", "Redo", ImVec2(rx + small_button_w("Undo") + 4 * S, y), v.can_redo)) recolor_test::redo();
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ctrl+Y or Ctrl+Shift+Z");
        }
        y += CHIP_H * S + pad * 0.5f;
      }
      if (tool == kRegions && can_paint) {
        const float left = f.o.x + pad, right = f.o.x + f.w - pad, step = CHIP_H * S + pad * 0.3f;
        float bx = left;
        auto chip = [&](const char* id, const char* label, bool enabled, bool on, const char* tip) {
          if (bx > left && bx + small_button_w(label) > right) { y += step; bx = left; }
          const bool hit = small_button(dl, id, label, ImVec2(bx, y), enabled, on);
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
          bx += small_button_w(label) + 4 * S;
          return hit;
        };
        auto note = [&](ImU32 col, const char* s) {
          const float wrap = right - left;
          const ImVec2 sz = f_small->CalcTextSizeA(f_small->FontSize, FLT_MAX, wrap, s);
          dl->AddText(f_small, f_small->FontSize, ImVec2(left, y), col, s, nullptr, wrap);
          y += sz.y + pad * 0.4f;
        };
        if (chip("rg_in", "Into the selected region", true, !rg_out, "Brushed texels join the region selected in the list")) rg_out = false;
        if (chip("rg_out", "Out of every region", true, rg_out, "Brushed texels leave their region and keep the game's own color")) rg_out = true;
        y += step;
        const int target = g_sel.empty() ? -1 : g_sel.front();
        if (rg_out) {
          note(MUTED, "Brushed texels keep the game's own color.");
        } else if (target >= 0 && target < static_cast<int>(v.regions.size())) {
          const uint32_t c = v.regions[static_cast<size_t>(target)].lit;
          const float sw = 16 * S, sh = CHIP_H * S - 6 * S;
          dl->AddRectFilled(ImVec2(left, y), ImVec2(left + sw, y + sh), IM_COL32(c >> 16 & 0xFF, c >> 8 & 0xFF, c & 0xFF, 255));
          dl->AddRect(ImVec2(left, y), ImVec2(left + sw, y + sh), BORDER);
          text(dl, f_small, ImVec2(left + sw + 6 * S, y + (sh - f_small->FontSize) * 0.5f), TEXT, region_label(v, target));
          y += sh + pad * 0.4f;
        } else {
          note(RED_TEXT, "Select a region first: Alt+click it here, or click it in the list.");
        }
        push_widget_style();
        ImGui::SetCursorScreenPos(ImVec2(left, y));
        ImGui::SetNextItemWidth((right - left) * 0.48f);
        ImGui::SliderFloat("##rg_size", &rg_size, 1.0f, 256.0f, "Size %.0f", ImGuiSliderFlags_Logarithmic);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("[ and ] change it too");
        y += ImGui::GetFrameHeight() + pad * 0.3f;
        pop_widget_style();
        bx = left;
        if (chip("rg_loose", "Only texels in no region", !rg_out, rg_loose && !rg_out, "The brush leaves texels that already have a region alone")) rg_loose = !rg_loose;
        if (chip("rg_reset", "Reset regions", v.region_changes, false, "Every texel of this part back to the region the mod found for it")) recolor_test::resetRegionChanges();
        y += step;
        note(MUTED, "Kept for every color of this character, right away.");
        y += pad * 0.2f;
      }
      if (tool != kPick && tool != kRegions && can_paint) {  // the brush's options
        push_widget_style();
        const float cw = f.w - 2 * pad;
        ImGui::SetCursorScreenPos(ImVec2(f.o.x + pad, y));
        ImGui::ColorEdit3("##tv_col", brush.rgb, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_PickerHueWheel);
        ImGui::SameLine();
        const char* blends[4] = {"Normal", "Color (keeps shading)", "Multiply (darker)", "Screen (lighter)"};
        ImGui::SetNextItemWidth(cw * 0.42f);
        if (ImGui::BeginCombo("##tv_blend", blends[brush.blend])) {
          for (int i = 0; i < 4; i++) if (ImGui::Selectable(blends[i], i == brush.blend)) brush.blend = i;
          ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (map == 0) ImGui::Checkbox("Shadow too", &shadow_too);
        ImGui::SetCursorScreenPos(ImVec2(f.o.x + pad, ImGui::GetCursorScreenPos().y));
        ImGui::SetNextItemWidth(cw * 0.48f);
        if (tool == kBrush || tool == kEraser || outline) {
          ImGui::SliderFloat("##tv_size", &brush.size, 1.0f, 256.0f, "Size %.0f", ImGuiSliderFlags_Logarithmic);
          ImGui::SameLine();
          ImGui::SetNextItemWidth(cw * 0.48f);
          ImGui::SliderFloat("##tv_hard", &brush.hardness, 0.0f, 1.0f, "Hardness %.2f");
          ImGui::SetCursorScreenPos(ImVec2(f.o.x + pad, ImGui::GetCursorScreenPos().y));
          ImGui::SetNextItemWidth(cw * 0.48f);
          ImGui::SliderFloat("##tv_opac", &brush.opacity, 0.01f, 1.0f, "Opacity %.2f");
          ImGui::SameLine();
          ImGui::SetNextItemWidth(cw * 0.48f);
          ImGui::SliderFloat("##tv_flow", &brush.flow, 0.01f, 1.0f, "Flow %.2f");
        } else if (tool == kFill) {
          ImGui::SliderInt("##tv_tol", &tolerance, 0, 128, "Tolerance %d");
          ImGui::SameLine();
          ImGui::SetNextItemWidth(cw * 0.48f);
          ImGui::SliderFloat("##tv_fopac", &brush.opacity, 0.01f, 1.0f, "Opacity %.2f");
          ImGui::SetCursorScreenPos(ImVec2(f.o.x + pad, ImGui::GetCursorScreenPos().y));
          ImGui::Checkbox("Contiguous", &contiguous);
          ImGui::SameLine();
        } else if (shape) {  // A filled shape is crisp, so it only has the opacity
          ImGui::SliderFloat("##tv_sopac", &brush.opacity, 0.01f, 1.0f, "Opacity %.2f");
        }
        if (tool == kRect || tool == kEllipse) {
          ImGui::SetCursorScreenPos(ImVec2(f.o.x + pad, ImGui::GetCursorScreenPos().y));
          if (ImGui::RadioButton("Outline", !shape_filled)) shape_filled = false;
          ImGui::SameLine();
          if (ImGui::RadioButton("Filled", shape_filled)) shape_filled = true;
          ImGui::SameLine();
        }
        if (tool == kBrush || tool == kEraser || tool == kFill || shape) {
          if (tool != kFill && tool != kRect && tool != kEllipse) ImGui::SetCursorScreenPos(ImVec2(f.o.x + pad, ImGui::GetCursorScreenPos().y));
          ImGui::Checkbox("Stay in region", &brush.keep_region);
        }
        y = ImGui::GetCursorScreenPos().y + pad * 0.3f;
        pop_widget_style();
      }
      const bool has_box = box[2] > box[0] && box[3] > box[1];
      if (small_button(dl, "tv_whole", "Whole", ImVec2(f.o.x + pad, y), true, zl <= 1.0f)) { zl = 1.0f; zc[0] = zc[1] = 0.5f; }
      const float zx = f.o.x + pad + small_button_w("Whole") + 4 * S;
      if (small_button(dl, "tv_zoom", "Zoom", ImVec2(zx, y), has_box, false)) {  // Zoom onto the selection, to a tenth of the texture at least
        zc[0] = (box[0] + box[2]) * 0.5f;
        zc[1] = (box[1] + box[3]) * 0.5f;
        zl = std::clamp(1.0f / ((std::max)(box[2] - box[0], box[3] - box[1]) * 2.5f), 1.0f, 64.0f);
      }
      {
        char zt[64];
        snprintf(zt, sizeof(zt), "%.0fx", zl);
        const ImVec2 zp(zx + small_button_w("Zoom") + 10 * S, y + (CHIP_H * S - f_small->FontSize) * 0.5f);
        text(dl, f_small, zp, MUTED, zt);
        if (ImGui::IsMouseHoveringRect(zp, ImVec2(zp.x + text_w(f_small, zt), zp.y + f_small->FontSize)) && over_window())
          ImGui::SetTooltip(tool == kPick ? "Wheel: zoom, right-drag: move, click: pick" : "Wheel: zoom, right-drag: move, [ ]: size");
      }
      y += CHIP_H * S + pad * 0.6f;
      const float sz = 1.0f / zl;  // the part of the texture seen
      zc[0] = std::clamp(zc[0], sz * 0.5f, 1.0f - sz * 0.5f);
      zc[1] = std::clamp(zc[1], sz * 0.5f, 1.0f - sz * 0.5f);
      ImVec2 uv0(zc[0] - sz * 0.5f, zc[1] - sz * 0.5f), uv1(zc[0] + sz * 0.5f, zc[1] + sz * 0.5f);
      const float aw = f.w - 2 * pad, ah = f.o.y + f.h - pad - y;
      if (tex && tw > 0 && th > 0 && aw > 10 && ah > 10) {
        const float iw = tw * (uv1.x - uv0.x), ih = th * (uv1.y - uv0.y), k = (std::min)(aw / iw, ah / ih);
        const ImVec2 a(f.o.x + pad + (aw - iw * k) * 0.5f, y), b(a.x + iw * k, a.y + ih * k);
        dl->AddRectFilled(a, b, IM_COL32(0, 0, 0, 255));
        if (point_sampling && zl > 1.5f) dl->AddCallback(point_sampling, nullptr);  // When zoomed in, draw texels sharp so thin lines stay lines
        dl->AddImage(tex, a, b, uv0, uv1);
        if (point_sampling && zl > 1.5f) dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
        {  // Mouse on the picture. Wheel zooms around it, right-drag moves, a click picks the region (Shift adds/removes)
          ImGui::SetCursorScreenPos(a);
          ImGui::InvisibleButton("tv_img", ImVec2(b.x - a.x, b.y - a.y), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
          ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);  // The wheel zooms the picture and nothing else
          const bool hov = ImGui::IsItemHovered();
          const ImVec2 mp = io.MousePos;
          const float fu = (mp.x - a.x) / (b.x - a.x), fv = (mp.y - a.y) / (b.y - a.y);  // 0..1 across the picture
          const float u = uv0.x + fu * (uv1.x - uv0.x), vv = uv0.y + fv * (uv1.y - uv0.y);
          if (hov && io.MouseWheel != 0.0f) {
            const float nz = std::clamp(zl * std::pow(1.25f, io.MouseWheel), 1.0f, 64.0f), ns = 1.0f / nz;
            zc[0] = u - (fu - 0.5f) * ns;  // Keeps the point under the mouse under it
            zc[1] = vv - (fv - 0.5f) * ns;
            zl = nz;
          }
          if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f)) {
            zc[0] -= io.MouseDelta.x / (b.x - a.x) * (uv1.x - uv0.x);
            zc[1] -= io.MouseDelta.y / (b.y - a.y) * (uv1.y - uv0.y);
          }
          if (tool == kRegions && can_paint) {
            const int target = g_sel.empty() ? -1 : g_sel.front();
            const bool can = rg_out || (target >= 0 && target < static_cast<int>(v.regions.size()));
            const float per = v.tex_w > 0 ? (b.x - a.x) / ((uv1.x - uv0.x) * v.tex_w) : 1.0f;
            if (hov && ImGui::IsKeyPressed(ImGuiKey_LeftBracket)) rg_size = (std::max)(1.0f, rg_size / 1.25f);
            if (hov && ImGui::IsKeyPressed(ImGuiKey_RightBracket)) rg_size = (std::min)(256.0f, rg_size * 1.25f);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
              if (io.KeyAlt) {
                const int at = lead_of(recolor_test::textureRegionAt(u, vv));
                if (at >= 0 && at < static_cast<int>(v.regions.size())) { set_selection({at}); g_sel_anchor = at; }
              } else if (can) {
                rg_drag = true;
                rg_part = v.part;
                rg_pts = {std::clamp(u, 0.0f, 1.0f), std::clamp(vv, 0.0f, 1.0f)};
              }
            }
            if (rg_drag && (v.part != rg_part || !can || ImGui::GetFrameCount() - rg_frame > 1)) { rg_drag = false; rg_pts.clear(); }
            rg_frame = ImGui::GetFrameCount();
            if (rg_drag) {
              if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                const float cu = std::clamp(u, 0.0f, 1.0f), cv = std::clamp(vv, 0.0f, 1.0f);
                const float du = (cu - rg_pts[rg_pts.size() - 2]) * v.tex_w, dv = (cv - rg_pts[rg_pts.size() - 1]) * v.tex_h;
                const float gap = (std::max)(0.5f, rg_size * 0.1f);
                if (rg_pts.size() < 8000 && du * du + dv * dv >= gap * gap) { rg_pts.push_back(cu); rg_pts.push_back(cv); }
                auto scr = [&](float pu, float pv) { return ImVec2(a.x + (pu - uv0.x) / (uv1.x - uv0.x) * (b.x - a.x), a.y + (pv - uv0.y) / (uv1.y - uv0.y) * (b.y - a.y)); };
                const ImU32 col = rg_out ? IM_COL32(255, 60, 60, 110) : IM_COL32(255, 255, 255, 110);
                const float th = (std::max)(2.0f, rg_size * per);
                dl->PushClipRect(a, b, true);
                for (size_t i = 0; i + 1 < rg_pts.size(); i += 2) {
                  const ImVec2 p0 = scr(rg_pts[i], rg_pts[i + 1]);
                  dl->AddCircleFilled(p0, th * 0.5f, col, 16);
                  if (i + 3 < rg_pts.size()) dl->AddLine(p0, scr(rg_pts[i + 2], rg_pts[i + 3]), col, th);
                }
                dl->PopClipRect();
              } else {
                recolor_test::moveTexels(rg_pts, rg_size, rg_out ? -1 : target, rg_loose && !rg_out);
                rg_drag = false;
                rg_pts.clear();
              }
            }
            if (hov && v.tex_w > 0) {
              dl->PushClipRect(a, b, true);
              dl->AddCircle(mp, (std::max)(2.0f, rg_size * 0.5f * per), IM_COL32(255, 255, 255, 200), 0, 1.5f * S);
              dl->AddCircle(mp, (std::max)(2.0f, rg_size * 0.5f * per) + 1.5f * S, IM_COL32(0, 0, 0, 160), 0, 1.0f * S);
              dl->PopClipRect();
            }
          }
          if (tool != kPick && tool != kRegions && can_paint) {  // painting
            brush.map = map == 1 ? 1 : shadow_too ? 2 : 0;
            brush.eraser = tool == kEraser;
            const bool alt = io.KeyAlt;
            auto dropper = [&]() {  // the color under the mouse, as the picture shows it
              if (view_px.empty() || view_w <= 0 || view_h <= 0) return;
              const int px = std::clamp(static_cast<int>(u * view_w), 0, view_w - 1), py = std::clamp(static_cast<int>(vv * view_h), 0, view_h - 1);
              const uint8_t* c = &view_px[(static_cast<size_t>(py) * view_w + px) * 4];
              for (int k = 0; k < 3; k++) brush.rgb[k] = c[k] / 255.0f;
            };
            if (hov && ImGui::IsKeyPressed(ImGuiKey_LeftBracket)) brush.size = (std::max)(1.0f, brush.size / 1.25f);
            if (hov && ImGui::IsKeyPressed(ImGuiKey_RightBracket)) brush.size = (std::min)(256.0f, brush.size * 1.25f);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
              if (tool == kDropper || alt) {
                dropper();
                if (tool == kDropper) tool = tool_before_dropper;
              } else if (tool == kFill) {
                recolor_test::paintFill(u, vv, brush, tolerance, contiguous);
              } else if (shape) {  // A shape goes from here to where the button goes up
                shaping = true;
                shape_u = u; shape_v = vv;
                shape_frame = ImGui::GetFrameCount();
                stroke_part = v.part; stroke_map = map; stroke_tool = tool;
              } else if (io.KeyShift && have_last) {  // a straight line from the last point
                recolor_test::paintBegin(last_u, last_v, brush);
                recolor_test::paintTo(u, vv);
                recolor_test::paintEnd();
                last_u = u; last_v = vv;
              } else {
                recolor_test::paintBegin(u, vv, brush);
                stroking = true;
                stroke_part = v.part; stroke_map = map; stroke_tool = tool;
                prev_u = u; prev_v = vv;
              }
            }
            if (stroking && (v.part != stroke_part || map != stroke_map || tool != stroke_tool)) {  // Switched mid-stroke, so the stroke ends here
              recolor_test::paintEnd();
              stroking = false;
            }
            if (stroking) {
              if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                if (u != prev_u || vv != prev_v) { recolor_test::paintTo(u, vv); prev_u = u; prev_v = vv; }
              } else {
                recolor_test::paintEnd();
                stroking = false;
                have_last = true;
                last_u = prev_u; last_v = prev_v;
              }
            }
            if (shaping && (v.part != stroke_part || map != stroke_map || tool != stroke_tool || ImGui::GetFrameCount() - shape_frame > 1)) shaping = false;  // Switched or hidden mid-shape, so it's dropped
            shape_frame = ImGui::GetFrameCount();
            if (shaping && v.tex_w > 0 && v.tex_h > 0) {
              float eu = u, ev = vv;  // The end point. Shift makes a square or circle, or a line at 0/45/90 degrees (in texels)
              if (io.KeyShift) {
                const float dx = (u - shape_u) * v.tex_w, dy = (vv - shape_v) * v.tex_h;
                if (tool == kLine) {
                  const float len = std::sqrt(dx * dx + dy * dy), ang = std::round(std::atan2(dy, dx) / 0.78539816f) * 0.78539816f;
                  eu = shape_u + len * std::cos(ang) / v.tex_w;
                  ev = shape_v + len * std::sin(ang) / v.tex_h;
                } else {
                  const float d = (std::max)(std::fabs(dx), std::fabs(dy));
                  eu = shape_u + std::copysign(d, dx) / v.tex_w;
                  ev = shape_v + std::copysign(d, dy) / v.tex_h;
                }
              }
              const bool filled = !outline;
              if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {  // The preview. The canvas takes it on release
                auto scr = [&](float pu, float pv) { return ImVec2(a.x + (pu - uv0.x) / (uv1.x - uv0.x) * (b.x - a.x), a.y + (pv - uv0.y) / (uv1.y - uv0.y) * (b.y - a.y)); };
                const float per = (b.x - a.x) / ((uv1.x - uv0.x) * v.tex_w);  // screen pixels per texel
                const ImU32 col = IM_COL32(static_cast<int>(brush.rgb[0] * 255), static_cast<int>(brush.rgb[1] * 255), static_cast<int>(brush.rgb[2] * 255),
                                           static_cast<int>(60 + 195 * brush.opacity));
                const float th = (std::max)(1.5f * S, brush.size * per);
                dl->PushClipRect(a, b, true);
                if (filled) {  // the texels it covers, as painted
                  const float tx0 = std::floor((std::min)(shape_u, eu) * v.tex_w), tx1 = std::floor((std::max)(shape_u, eu) * v.tex_w) + 1;
                  const float ty0 = std::floor((std::min)(shape_v, ev) * v.tex_h), ty1 = std::floor((std::max)(shape_v, ev) * v.tex_h) + 1;
                  const ImVec2 q0 = scr(tx0 / v.tex_w, ty0 / v.tex_h), q1 = scr(tx1 / v.tex_w, ty1 / v.tex_h);
                  if (tool == kRect) dl->AddRectFilled(q0, q1, col);
                  else dl->AddEllipseFilled(ImVec2((q0.x + q1.x) * 0.5f, (q0.y + q1.y) * 0.5f), ImVec2((q1.x - q0.x) * 0.5f, (q1.y - q0.y) * 0.5f), col, 0.0f, 96);
                } else {
                  const ImVec2 p0 = scr(shape_u, shape_v), p1 = scr(eu, ev);
                  const ImVec2 lo((std::min)(p0.x, p1.x), (std::min)(p0.y, p1.y)), hi((std::max)(p0.x, p1.x), (std::max)(p0.y, p1.y));
                  if (tool == kLine) dl->AddLine(p0, p1, col, th);
                  else if (tool == kRect) dl->AddRect(lo, hi, col, 0.0f, 0, th);
                  else dl->AddEllipse(ImVec2((lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f), ImVec2((hi.x - lo.x) * 0.5f, (hi.y - lo.y) * 0.5f), col, 0.0f, 96, th);
                }
                dl->PopClipRect();
              } else {
                recolor_test::paintShape(shape_u, shape_v, eu, ev, brush, tool - kLine, filled);
                shaping = false;
              }
            }
            if (hov && (tool == kBrush || tool == kEraser || outline) && v.tex_w > 0) {  // the brush's outline
              const float per = (b.x - a.x) / ((uv1.x - uv0.x) * v.tex_w);  // screen pixels per texel
              dl->PushClipRect(a, b, true);
              dl->AddCircle(mp, (std::max)(2.0f, brush.size * 0.5f * per), IM_COL32(255, 255, 255, 200), 0, 1.5f * S);
              dl->AddCircle(mp, (std::max)(2.0f, brush.size * 0.5f * per) + 1.5f * S, IM_COL32(0, 0, 0, 160), 0, 1.0f * S);
              dl->PopClipRect();
            }
          }
          const int at = hov && map != 2 && (tool == kPick || (tool == kRegions && !rg_drag)) ? lead_of(recolor_test::textureRegionAt(u, vv)) : -1;  // Its row
          if (hov && map != 2 && tool == kRegions && !rg_drag && at < 0 && !view_px.empty()) ImGui::SetTooltip("No region");
          if (at >= 0 && at < static_cast<int>(v.regions.size())) {
            const auto& rg = v.regions[static_cast<size_t>(at)];
            ImGui::SetTooltip("%s%s", region_label(v, at).c_str(), rg.edited ? "  (edited)" : "");
            if (tool == kPick && ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
              std::vector<int> s;
              if (io.KeyShift) {
                s = g_sel;
                auto it = std::find(s.begin(), s.end(), at);
                if (it != s.end()) s.erase(it); else s.push_back(at);
              } else {
                s = {at};
              }
              set_selection(s);
              g_sel_anchor = at;
            }
          }
        }
        if (has_box) {  // Where the selection is (red), a little wider so a thin line's box shows
          auto at = [&](float u, float v) { return ImVec2(a.x + (u - uv0.x) / (uv1.x - uv0.x) * (b.x - a.x), a.y + (v - uv0.y) / (uv1.y - uv0.y) * (b.y - a.y)); };
          ImVec2 p0 = at(box[0], box[1]), p1 = at(box[2], box[3]);
          p0.x -= 3 * S; p0.y -= 3 * S; p1.x += 3 * S; p1.y += 3 * S;
          dl->PushClipRect(a, b, true);
          dl->AddRect(p0, p1, RED, 0.0f, 0, 2 * S);
          dl->PopClipRect();
        }
      } else {
        text(dl, f_small, ImVec2(f.o.x + pad, y), DIM, "Loading texture...");
      }
    }
    end_window();
  }
