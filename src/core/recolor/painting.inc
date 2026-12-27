  // ---- Painting (the Texture window's brush, eraser and fill). Layers over a part's region colors, one per part
  // and color slot (paint_layer.h). Saved beside the edits as <Color>_<KIND>_paint.slpn and put on whenever the
  // part's textures are made (a snapshot, composed on the worker). It's texel exact, so a new region map doesn't
  // touch it. ----------------------------------------------------------------------------------------------
  struct PaintPart {
    paint::Canvas canvas;
    bool ready = false, bad_file = false;  // bad_file means the saved one couldn't be read (left on disk as .old)
    std::vector<uint8_t> mask;              // Mask for "keep inside the region"
    std::vector<std::pair<float, float>> pts;  // the open stroke's points (the shadow takes them too for "both")
    paint::Map map = paint::Map::Lit;
    bool both = false, stroking = false;
    paint::Blend blend = paint::Blend::Normal;
    paint::Rgba rgb{255, 255, 255, 255};
    float size = 16, hardness = 0.8f, opacity = 1, flow = 1;
    bool eraser = false;
    PaintBytes snap;                        // What save() gives, for encodes. Made again after a change
    bool snap_stale = true;
    paint::Image base[2], comp[2];          // For the texture view: region colors alone and with the paint (full size)
    uint64_t base_sig = 0;
    uint64_t gen = 0;                       // Bumped on every change so the view's picture is made again
  };
  std::map<std::string, PaintPart> g_paint;                          // Keyed by part key (read when first painted or shown)
  std::map<std::string, std::filesystem::path> g_paint_restore;      // recovered copies waiting to be read
  std::filesystem::path paintFile(const Target& t) { return mod_projects::colors(g_dir) / t.chr / (t.color + "_" + kindOf(t) + "_paint.slpn"); }
  std::vector<uint8_t> readBytes(const std::filesystem::path& f) {  // (whole, in one read)
    std::ifstream in(f, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const std::streamoff n = in.tellg();
    if (n <= 0) return {};
    std::vector<uint8_t> out(static_cast<size_t>(n));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(out.data()), n)) return {};
    return out;
  }
  // The part's paint for an encode. That's the open canvas's snapshot, or else what's on disk (a recovery first).
  PaintBytes paintBytes(const Target& t) {
    auto it = g_paint.find(keyOf(t));
    if (it != g_paint.end() && it->second.ready) {
      PaintPart& p = it->second;
      if (p.canvas.empty()) return nullptr;
      if (p.snap_stale || !p.snap) { p.snap = std::make_shared<const std::vector<uint8_t>>(p.canvas.save()); p.snap_stale = false; }
      return p.snap;
    }
    auto st = g_paint_restore.find(keyOf(t));
    std::error_code ec;
    const std::filesystem::path f = st != g_paint_restore.end() ? st->second : paintFile(t);
    if (!std::filesystem::exists(f, ec)) return nullptr;
    auto bytes = std::make_shared<std::vector<uint8_t>>(readBytes(f));
    return bytes->empty() ? nullptr : PaintBytes(bytes);
  }
  bool hasPaint(const Target& t) {
    auto it = g_paint.find(keyOf(t));
    if (it != g_paint.end() && it->second.ready) return !it->second.canvas.empty();
    std::error_code ec;
    return g_paint_restore.count(keyOf(t)) || std::filesystem::exists(paintFile(t), ec);
  }
  void markUnsaved(const Target& t);
  PaintPart* paintFor(const Target& t, int w, int h) {  // the shown part's canvas, sized to its texture and read from disk once
    PaintPart& p = g_paint[keyOf(t)];
    if (p.ready) return p.canvas.width() == w && p.canvas.height() == h ? &p : nullptr;
    if (w <= 0 || h <= 0 || !p.canvas.reset(w, h)) return nullptr;
    p.ready = true;
    auto st = g_paint_restore.find(keyOf(t));
    std::error_code ec;
    bool loaded = false;
    if (st != g_paint_restore.end()) {  // a recovered copy first (unsaved changes)
      if (std::filesystem::exists(st->second, ec) && p.canvas.load(readBytes(st->second), w, h)) { loaded = true; markUnsaved(t); }
      else COMBO_LOG("color editor: " + keyOf(t) + "'s recovered paint couldn't be read: the saved one instead");
      g_paint_restore.erase(st);
    }
    const std::filesystem::path f = paintFile(t);
    if (!loaded && std::filesystem::exists(f, ec) && !p.canvas.load(readBytes(f), w, h)) {  // Another size or damaged, so set it aside and allow saving
      std::filesystem::rename(f, withSuffix(f, ".old"), ec);
      g_status = "Saved paint couldn't load; kept a backup.";
      COMBO_LOG("color editor: " + keyOf(t) + "'s paint couldn't be read: set aside");
    }
    p.snap_stale = true;
    return &p;
  }
  bool savePaintTo(const Target& t, const std::filesystem::path& to) {  // If empty, the file is removed
    auto it = g_paint.find(keyOf(t));
    if (it == g_paint.end() || !it->second.ready) return false;
    std::error_code ec;
    std::lock_guard<std::mutex> lk(g_files_m);
    if (it->second.canvas.empty()) { std::filesystem::remove(to, ec); return true; }
    std::filesystem::create_directories(to.parent_path(), ec);
    const auto bytes = it->second.canvas.save();
    const auto tmp = withSuffix(to, ".new");
    bool ok;
    {
      std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
      f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
      f.flush();
      ok = f.good();
    }
    if (ok) std::filesystem::rename(tmp, to, ec);
    if (!ok || ec) { std::filesystem::remove(tmp, ec); return false; }
    return true;
  }
  void readVecLine(const std::string& l, std::map<std::string, std::array<float, 4>>& to) {  // "vec <label>\t<r g b a>" (other lines are skipped)
    const size_t tab = l.find('\t');
    if (l.rfind("vec ", 0) != 0 || tab == std::string::npos) return;
    std::array<float, 4> c{};
    std::istringstream v(l.substr(tab + 1));
    if (v >> c[0] >> c[1] >> c[2] >> c[3]) to[l.substr(4, tab - 4)] = c;
  }
  std::string g_aside_note;  // Said once the part is ready: its region colors were set aside
  bool loadEdits(const Target& t, std::vector<Edit>& ed, int regions, bool may_set_aside = true, const std::filesystem::path& from = {}, bool in_memory = false,
                 std::map<std::string, std::array<float, 4>>* vecs = nullptr) {  // vecs is where the material colors go (null for the editor's)
    const bool may_move = may_set_aside || !from.empty() || in_memory;  // The menus only read, so nothing is moved or written
    if (!from.empty()) may_set_aside = false;  // A recovery copy is never set aside here
    std::vector<std::string> moved;  // With in_memory, it's moved here and the file is left as it is
    if (auto mp = g_maps.find(mapKey(t)); mp != g_maps.end() && may_move)  // Made on a kept old map, so move it onto this one first
      moveOntoMap(from.empty() ? editsFile(t) : from, t.chr, kindOf(t), *mp->second, false, in_memory ? &moved : nullptr);
    std::ifstream file(from.empty() ? editsFile(t) : from);
    std::istringstream mem([&] { std::string all; for (const std::string& l : moved) all += l + "\n"; return all; }());
    std::istream& f = moved.empty() ? static_cast<std::istream&>(file) : mem;
    std::string line;
    if (!f || !std::getline(f, line)) return false;
    if (line != mapStamp(t)) {  // Made for another region map, so keep it aside instead of loading it onto the wrong parts
      // Its material colors go by name, not region, so they're read and kept (a recovery copy's aren't)
      std::vector<std::string> kept;
      bool regions_in = false;
      if (from.empty())
        for (std::string l; std::getline(f, l);) {
          if (!l.empty() && l.back() == '\r') l.pop_back();
          if (l.rfind("vec ", 0) == 0 && !t.look_p) { readVecLine(l, vecs ? *vecs : g_vec_saved[partKey(t)]); kept.push_back(l); }
          if (l.rfind("vecm ", 0) == 0 && !t.look_p) { if (!vecs) readVecMeta(l, g_vec_meta[partKey(t)]); kept.push_back(l); }
          regions_in = regions_in || (!l.empty() && std::isdigit(static_cast<unsigned char>(l[0])));
        }
      if (!may_set_aside) return false;  // The menus only read
      file.close();
      if (!regions_in && !kept.empty()) {  // Material colors only (no regions to place), so it's simply moved onto this map
        saveEditsTo(t, {}, editsFile(t));
        COMBO_LOG("color editor: " + keyOf(t) + "'s material colors moved onto map " + mapStamp(t));
        return false;
      }
      std::error_code ec;
      std::filesystem::path aside = withSuffix(editsFile(t), ".old");  // An older one set aside is never replaced
      for (int n = 2; std::filesystem::exists(aside, ec) && n < 100; n++) aside = withSuffix(editsFile(t), (".old" + std::to_string(n)).c_str());
      std::filesystem::rename(editsFile(t), aside, ec);
      if (!ec && !kept.empty()) saveEditsTo(t, {}, editsFile(t));  // Its material colors on this map, the region colors in the .old
      COMBO_LOG("color editor: " + keyOf(t) + "'s save was made on another region map: its region colors set aside (.old)" +
                (kept.empty() ? std::string() : ", its " + std::to_string(kept.size()) + " material colors kept"));
      g_aside_note = partLabel(t.chr, t.kind) + "'s region colors were made on another region map, so they couldn't be placed (kept as a .old file)" +
                     (kept.empty() ? std::string(".") : ". Its material colors are on.");
      return false;
    }
    ed.assign(static_cast<size_t>(regions), Edit{});
    int r = 0;
    Edit e;
    while (f >> r >> e.has_lit >> e.lit >> e.has_shadow >> e.shadow >> e.derive)
      if (r >= 0 && r < regions) ed[static_cast<size_t>(r)] = e;
    f.clear();  // then the material colors
    std::string minors, blobs;
    while (std::getline(f, line)) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.rfind("minors ", 0) == 0) minors = line;
      if (line.rfind("blobs ", 0) == 0) blobs = line;
      if (!t.look_p) readVecLine(line, vecs ? *vecs : g_vec_saved[partKey(t)]);
      if (!t.look_p && !vecs) readVecMeta(line, g_vec_meta[partKey(t)]);
    }
    if (auto mp = g_maps.find(mapKey(t)); mp != g_maps.end()) {  // (other small regions or strokes: theirs dropped)
      const size_t from = minors != minorsLine(*mp->second) ? static_cast<size_t>(mp->second->major)
                          : blobs != blobsLine(*mp->second) ? static_cast<size_t>(mp->second->pieces) : ed.size();
      for (size_t r = from; r < ed.size(); r++) ed[r] = Edit{};
    }
    return true;
  }
  // ---- Default names from the community's texture templates, converted to layouts/<CHR>_<KIND>.png + .txt (a
  // part index per texel, the part names, and "@ x y name" text labels written onto parts). A region gets the
  // part covering at least half of it, or else the name of a text label on it. -------------------
  std::map<std::string, std::vector<std::string>> g_tpl_names;  // Keyed by map key ("" for a region with no name)
  const std::vector<std::string>& templateNames(const Target& t) {
    auto it = g_tpl_names.find(mapKey(t));
    if (it != g_tpl_names.end()) return it->second;
    std::vector<std::string>& out = g_tpl_names[mapKey(t)];
    auto mp = g_maps.find(mapKey(t));
    if (mp == g_maps.end()) { g_tpl_names.erase(mapKey(t)); static const std::vector<std::string> none; return none; }  // Asked again once mapped
    const CharMap& m = *mp->second;
    out.assign(static_cast<size_t>(m.regions), std::string());
    const auto dir = g_dir / "layouts";
    std::ifstream f(dir / (t.chr + "_" + t.kind + ".txt"));
    if (!f) return out;
    std::vector<std::string> names;
    std::vector<std::tuple<int, int, std::string>> points;
    std::string line;
    while (std::getline(f, line)) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.rfind("@ ", 0) == 0) {
        std::istringstream ls(line.substr(2));
        int x = 0, y = 0;
        std::string name;
        if (ls >> x >> y && std::getline(ls >> std::ws, name)) points.emplace_back(x, y, name);
      } else {
        names.push_back(line);
      }
    }
    Image lab;
    const bool have_mask = decodePng(dir / (t.chr + "_" + t.kind + ".png"), lab) && lab.w > 0 && lab.h > 0;
    if (have_mask) {  // each region's most common part, if it covers half of it
      std::vector<std::map<int, int>> votes(static_cast<size_t>(m.regions));
      std::vector<int> total(static_cast<size_t>(m.regions), 0);
      for (int y = 0; y < m.h; y += 2)
        for (int x = 0; x < m.w; x += 2) {
          const uint16_t r = m.owner[static_cast<size_t>(y) * m.w + x];
          if (r == 0xFFFF) continue;
          const int lx = x * lab.w / m.w, ly = y * lab.h / m.h;
          const int part = lab.px[(static_cast<size_t>(ly) * lab.w + lx) * 4];
          total[r]++;
          if (part > 0) votes[r][part]++;
        }
      for (int r = 0; r < m.regions; r++) {
        int best = 0, n = 0;
        for (const auto& [part, c] : votes[static_cast<size_t>(r)]) if (c > n) { n = c; best = part; }
        if (best > 0 && n * 2 >= total[static_cast<size_t>(r)] && best <= static_cast<int>(names.size())) out[static_cast<size_t>(r)] = names[static_cast<size_t>(best - 1)];
      }
    }
    const int tw = have_mask ? lab.w : m.w, th = have_mask ? lab.h : m.h;  // Labels are in the template's pixels
    for (const auto& [px, py, name] : points) {  // a text label names the region under it (the most common one nearby)
      std::map<int, int> around;
      const int cx = px * m.w / (std::max)(tw, 1), cy = py * m.h / (std::max)(th, 1);
      for (int dy = -6; dy <= 6; dy += 2)
        for (int dx = -6; dx <= 6; dx += 2) {
          const int x = cx + dx, y = cy + dy;
          if (x < 0 || y < 0 || x >= m.w || y >= m.h) continue;
          const uint16_t r = m.owner[static_cast<size_t>(y) * m.w + x];
          if (r != 0xFFFF) around[r]++;
        }
      int best = -1, n = 0;
      for (const auto& [r, c] : around) if (c > n) { n = c; best = r; }
      if (best >= 0 && out[static_cast<size_t>(best)].empty()) out[static_cast<size_t>(best)] = name;
    }
    int named = 0;
    for (const auto& n : out) named += !n.empty();
    COMBO_LOG("color editor: template names for " + mapKey(t) + ": " + std::to_string(named) + " of " + std::to_string(m.regions) + " regions");
    return out;
  }

  // The user's names for regions, per character and part (every color shares the regions), to remember what each
  // one is. Guarded by the region map's stamp, like the edits.
  std::map<std::string, std::vector<std::string>> g_names;  // Keyed by map key
  std::filesystem::path namesFile(const Target& t) {
    const std::string own = ownOfKey(mapKey(t));
    return mod_projects::colors(g_dir) / t.chr / ("names_" + kindOf(t) + (own.empty() ? std::string() : "_" + own) + ".txt");
  }
  std::vector<std::string>& namesOf(const Target& t, int regions) {
    auto it = g_names.find(mapKey(t));
    if (it == g_names.end()) {
      it = g_names.emplace(mapKey(t), std::vector<std::string>(static_cast<size_t>(regions))).first;
      if (!ownOfKey(mapKey(t)).empty()) {  // A slot's own map starts from the shared names, moved onto it below
        std::lock_guard<std::mutex> lk(g_files_m);
        std::error_code ec;
        const auto shared = mod_projects::colors(g_dir) / t.chr / ("names_" + kindOf(t) + ".txt");
        if (!std::filesystem::exists(namesFile(t), ec) && std::filesystem::exists(shared, ec)) std::filesystem::copy_file(shared, namesFile(t), ec);
      }
      if (auto mp = g_maps.find(mapKey(t)); mp != g_maps.end()) moveOntoMap(namesFile(t), t.chr, kindOf(t), *mp->second, true);  // Same as the edits
      std::ifstream f(namesFile(t));
      std::string line, minors, blobs;
      if (f && std::getline(f, line) && line == mapStamp(t))
        while (std::getline(f, line)) {
          if (!line.empty() && line.back() == '\r') line.pop_back();
          if (line.rfind("minors ", 0) == 0) { minors = line; continue; }
          if (line.rfind("blobs ", 0) == 0) { blobs = line; continue; }
          const size_t tab = line.find('\t');
          if (tab == std::string::npos || line.rfind("colors ", 0) == 0) continue;
          const int r = std::atoi(line.substr(0, tab).c_str());
          if (r >= 0 && r < regions) it->second[static_cast<size_t>(r)] = line.substr(tab + 1);
        }
      if (auto mp = g_maps.find(mapKey(t)); mp != g_maps.end()) {
        const size_t from = minors != minorsLine(*mp->second) ? static_cast<size_t>(mp->second->major)
                            : blobs != blobsLine(*mp->second) ? static_cast<size_t>(mp->second->pieces) : it->second.size();
        for (size_t r = from; r < it->second.size(); r++) it->second[r].clear();
      }
    }
    if (static_cast<int>(it->second.size()) < regions) it->second.resize(static_cast<size_t>(regions));
    return it->second;
  }
  void saveNames(const Target& t, const std::vector<std::string>& names) {
    std::lock_guard<std::mutex> lk(g_files_m);
    std::error_code ec;
    std::filesystem::create_directories(namesFile(t).parent_path(), ec);
    const std::filesystem::path to = namesFile(t);
    std::filesystem::path tmp = to;
    tmp += ".new";
    std::ofstream f(tmp, std::ios::trunc);
    f << mapStamp(t) << "\n";
    for (size_t r = 0; r < names.size(); r++) if (!names[r].empty()) f << r << '\t' << names[r] << "\n";
    if (auto mp = g_maps.find(mapKey(t)); mp != g_maps.end())
      f << colorsLine(*mp->second) << "\n" << minorsLine(*mp->second) << "\n" << blobsLine(*mp->second) << "\n";
    f.flush();
    const bool ok = f.good();
    f.close();
    if (ok) std::filesystem::rename(tmp, to, ec);
    if (!ok || ec) std::filesystem::remove(tmp, ec);
  }
