  // ---- Export textures: every part of the shown slot, into a new dated folder (older exports are never touched) ----
  // export/<CHR>/<ColorNN>/<stamp>/ holds <Part>_Lit.png and <Part>_Shadow.png (alpha full, since some maps keep data
  // in alpha, Jam's skin is 0, and viewers show that see-through or black) and <Part>_material_colors.txt. alpha/ has
  // the exact game copies (PNG and TGA, alpha kept), and .exported/ has what Import compares an edited file with. One
  // part per worker job.
  // An uncompressed 32-bit TGA (BGRA, top-left first), which is what the modding tools take, with alpha kept exactly.
  std::vector<uint8_t> encodeTga(const Image& im) {
    std::vector<uint8_t> out(18, 0);
    out[2] = 2;  // uncompressed true color
    out[12] = static_cast<uint8_t>(im.w & 0xFF); out[13] = static_cast<uint8_t>(im.w >> 8);
    out[14] = static_cast<uint8_t>(im.h & 0xFF); out[15] = static_cast<uint8_t>(im.h >> 8);
    out[16] = 32;
    out[17] = 0x28;  // 8 alpha bits, rows from the top
    out.reserve(18 + im.px.size());
    for (size_t p = 0; p + 3 < im.px.size(); p += 4) {
      out.push_back(im.px[p + 2]); out.push_back(im.px[p + 1]); out.push_back(im.px[p]); out.push_back(im.px[p + 3]);
    }
    return out;
  }
  // The picture as exported (what Import compares an edited file with), out of the way of the user's files.
  std::filesystem::path exportedCopy(const std::filesystem::path& dir, const std::string& file) { return dir / ".exported" / file; }
  std::mutex g_tex_pick_m;               // Import textures' window: what was ticked, and where it opens (the slot's newest export)
  std::deque<std::filesystem::path> g_tex_pick;  // the files ticked, imported one by one (the editor's window adds, under the lock)
  int g_tex_added = 0;                   // files added since the game thread last looked (under the lock)
  // The rest is the game thread's:
  std::string g_tex_home;                // the part shown when the batch started, shown again after
  std::filesystem::path g_tex_front;     // the file at the front, and since when (30 s to go in)
  Clock::time_point g_tex_front_at;
  bool g_tex_switched = false;           // its part was asked for
  int g_tex_done = 0, g_tex_all = 0;     // of this batch
  std::wstring g_tex_pick_dir;
  std::string fileSafe(std::string s) {  // A part's name made safe for a file name: "DI wing" stays, "a/b" -> "a_b"
    for (char& c : s) if (static_cast<unsigned char>(c) < 32 || std::strchr("<>:\"/\\|?*", c)) c = '_';
    return s;
  }
  std::wstring newestExport(const std::string& chr, const std::string& color) {  // Only complete ones (export.done). The stamps sort by time
    const std::filesystem::path root = g_dir / "export" / chr / color;
    std::error_code ec, ec2;
    std::filesystem::path best;
    for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
      if (it->path().filename().wstring().front() != L'.' && std::filesystem::exists(it->path() / "export.done", ec2) &&
          (best.empty() || it->path().filename() > best.filename()))
        best = it->path();
    return (!best.empty() ? best : std::filesystem::exists(root, ec) ? root : g_dir / "export").wstring();
  }
  std::string exportStem(const Target& o) {  // One per kind in the slot. A name two kinds share gets the kind, "Flare (DI_FLARE_UNIQUEC)"
    const std::string n = fileSafe(partName(o.kind));
    const bool shared = std::any_of(g_targets.begin(), g_targets.end(), [&](const Target& x) {
      return x.chr == o.chr && x.color == o.color && x.kind != o.kind && _stricmp(fileSafe(partName(x.kind)).c_str(), n.c_str()) == 0;
    });
    return shared ? fileSafe(partName(o.kind) + " (" + o.kind + ")") : n;
  }
  bool writeBytes(const std::filesystem::path& file, const std::vector<uint8_t>& bytes) {  // (whole or not at all: a temp file, then renamed)
    if (bytes.empty()) return false;
    std::filesystem::path tmp = file;
    tmp += L".tmp";
    std::error_code ec;
    {
      std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
      if (!f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())).good()) { f.close(); std::filesystem::remove(tmp, ec); return false; }
    }
    std::filesystem::rename(tmp, file, ec);
    if (ec) { std::filesystem::remove(tmp, ec); return false; }
    return true;
  }
  void writeMatColors(const std::vector<VecGroup>& rows, const std::filesystem::path& file) {  // the colors the materials draw with besides the textures (glow, edges)
    std::ofstream f(file, std::ios::trunc);
    f << "# material instance, label, vector parameter, R G B A (linear; above 1 glows brighter)\n";
    f << "# a parameter starting with # is a number: its value is the first of the four\n";
    f << "# a parameter starting with $ is a picture: the first value is the color whose picture it takes (0: a PNG, whose id the other three make)\n";
    for (const VecGroup& g : rows) {
      if (g.label == kDecalLabel) {  // Not a parameter but a texture made from the decal
        f << "# " << kDecalLabel << ": the decal texture tinted (white stays, the strongest line becomes " << g.cur[0] << ' ' << g.cur[1] << ' ' << g.cur[2]
          << ")" << (g.edited ? "" : " (unchanged)") << "\n";
        continue;
      }
      std::set<std::string> parents;
      for (UObject* m : g.mids) parents.insert(parentOf(m) ? narrow(parentOf(m)->GetName()) : narrow(m->GetName()));
      for (const std::string& pn : parents)
        f << pn << "\t" << g.label << "\t" << g.param << "\t" << matpics::num(g.cur[0]) << ' ' << matpics::num(g.cur[1]) << ' ' << matpics::num(g.cur[2]) << ' '
          << matpics::num(g.cur[3]) << (g.edited ? "" : "\t(unchanged)") << "\n";
    }
  }
  // A part that isn't shown: its material color rows as buildVecs lists them.
  // Decal lines are left out since they're read when the part is shown.
  std::vector<VecGroup> vecsOf(const Target& t) {
    std::vector<const Target*> all_parts;
    for (const Target& o : g_targets) if (o.pawn == t.pawn) all_parts.push_back(&o);
    std::vector<VecGroup> rows = partRows(vecMats(t, [&](UObject* m) {
      if (auto ow = g_vec_owner.find(m); ow != g_vec_owner.end() && ow->second != partKey(t)) return true;  // (another part's)
      return std::any_of(g_targets.begin(), g_targets.end(), [&](const Target& o) {
        return o.pawn == t.pawn && o.kind != t.kind && std::find(o.mids.begin(), o.mids.end(), m) != o.mids.end();
      });
    }, all_parts, mirrorOf(t)));
    const auto saved = g_vec_saved.find(partKey(t));
    for (VecGroup& g : rows) {
      getVector(g.mids.front(), wide(g.params.front()).c_str(), g.cur);
      if (saved == g_vec_saved.end()) continue;
      if (auto c = saved->second.find(g.label); c != saved->second.end()) { std::memcpy(g.cur, c->second.data(), sizeof(g.cur)); g.edited = true; }
    }
    return rows;
  }
  struct ExportPart {
    std::string file;                // its name in the folder ("DI wing")
    std::string kind, ids;           // For palette looks: the part, and its textures' ids now
    std::shared_ptr<const std::vector<uint8_t>> look;  // When a look is put on: the palette's packed textures
    bool look_plain = false;
    std::shared_ptr<std::vector<uint8_t>> out;         // For palette looks: what the job made, the packed look or the paint
    std::shared_ptr<Pngs> pngs;                        // (3) the part's textures made
    std::shared_ptr<std::vector<Edit>> eds;            // (2) The region colors the look is put on as
    std::shared_ptr<CharMap> map;
    std::shared_ptr<Worn> worn;      // If none, made from the cache's files on the worker
    std::filesystem::path base, sss;
    std::vector<Edit> ed;
    PaintBytes paint;
  };
  struct Export {
    int mode = 0;                    // 0 an export, 1 a palette's looks packed into it, 2 a palette's looks put on as paint, 3 a slot's other parts made again
    std::vector<std::pair<std::string, std::shared_ptr<Pngs>>> made;  // (3) target key -> its textures
    std::vector<std::tuple<std::string, std::shared_ptr<std::vector<Edit>>, std::shared_ptr<CharMap>>> eds;  // (2) kind -> region colors, on that map
    std::vector<std::string> keys;   // (3) the parts still to gather, by key (one at a time, as their turn comes)
    uint64_t gen = 0;                // (3) The slot's recolor this was made for (if it changed since, not put on)
    std::filesystem::path palette;   // (1) the palette file
    std::string chr, color;          // (2) the slot
    std::vector<std::pair<std::string, std::shared_ptr<std::vector<uint8_t>>>> results;  // (1, 2) per part kind
    std::filesystem::path dir;
    std::vector<ExportPart> todo;    // (each let go once its job has it)
    size_t next = 0;
    int done = 0;
    std::string running, later;      // The part being made, and the parts not ready (reported at the end)
    std::vector<std::string> failed;
    bool follow = true;
    std::future<bool> job;
  };
  std::unique_ptr<Export> g_export;
  std::vector<std::future<bool>> g_bool_orphans;  // Export jobs that were dropped, let go once done (a future waits when destroyed)
  bool exportPart(ExportPart p, bool follow, std::filesystem::path dir) {  // Worker. Reads only what it's given
    struct Count { ~Count() { g_encoding--; } } done;
    if (!p.worn) p.worn = prepareWorn(p.map, p.base, p.sss);
    if (!p.worn) return false;
    Image ob, os;
    buildW(*p.worn, follow, p.ed, {}, ob, os);
    p.worn.reset();
    paintOver(p.paint, ob, os);
    for (const auto& [tail, im] : {std::pair<const char*, Image*>{"_Lit", &ob}, {"_Shadow", &os}}) {
      const std::string f = p.file + tail;
      const std::vector<uint8_t> exact = encodePng(*im, false);  // (the texture's own values, as the game has them)
      if (!writeBytes(dir / "alpha" / (f + ".png"), exact) || !writeBytes(dir / "alpha" / (f + ".tga"), encodeTga(*im))) return false;
      bool full = true;
      for (size_t i = 3; i < im->px.size(); i += 4) if (im->px[i] != 255) { full = false; im->px[i] = 255; }
      if (!writeBytes(dir / (f + ".png"), full ? exact : encodePng(*im, false)) || !writeBytes(dir / ".exported" / (f + ".png"), exact)) return false;
    }
    return true;
  }
  void put32(std::vector<uint8_t>& o, uint32_t v);
  // A part's finished textures, packed: [w][h][lit bytes][lit][shadow bytes][shadow] (u32s), LZMS'd RGBA.
  bool lookPackPart(ExportPart p, bool follow) {  // (worker)
    struct Count { ~Count() { g_encoding--; } } done;
    if (underWine()) return false;  // Unpacked, a look is tens of MB in the palette file, so a palette made there has none
    if (!p.worn) p.worn = prepareWorn(p.map, p.base, p.sss);
    if (!p.worn) return false;
    Image ob, os;
    buildW(*p.worn, follow, p.ed, {}, ob, os);
    p.worn.reset();
    paintOver(p.paint, ob, os);
    const std::vector<uint8_t> zl = lzmsPack(ob.px), zs = lzmsPack(os.px);
    if (zl.empty() || zs.empty() || ob.w != os.w || ob.h != os.h) return false;
    p.out->clear();
    put32(*p.out, static_cast<uint32_t>(ob.w));
    put32(*p.out, static_cast<uint32_t>(ob.h));
    put32(*p.out, static_cast<uint32_t>(zl.size()));
    p.out->insert(p.out->end(), zl.begin(), zl.end());
    put32(*p.out, static_cast<uint32_t>(zs.size()));
    p.out->insert(p.out->end(), zs.begin(), zs.end());
    const std::string b = base64(*p.out);  // The palette's lines, made here and not on the game thread
    std::string lines;
    lines.reserve(b.size() + b.size() / 4096 * 2 + 2);
    for (size_t i = 0; i < b.size(); i += 4096) lines += "|" + b.substr(i, 4096) + "\n";
    p.out->assign(lines.begin(), lines.end());
    return true;
  }
  // The palette's look on this slot's part. Each region gets its color in the look, then paint goes wherever that
  // doesn't show it.
  bool lookApplyPart(ExportPart p, bool follow) {  // Worker. p.out is the part's paint file
    struct Count { ~Count() { g_encoding--; } } done;
    const std::vector<uint8_t>& d = *p.look;
    auto u32 = [&](size_t at) { return at + 4 <= d.size() ? uint32_t(d[at]) | uint32_t(d[at + 1]) << 8 | uint32_t(d[at + 2]) << 16 | uint32_t(d[at + 3]) << 24 : 0u; };
    const uint32_t w = u32(0), h = u32(4), nl = u32(8);
    if (!w || !h || w > 8192 || h > 8192 || 12 + static_cast<size_t>(nl) + 4 > d.size()) return false;
    const uint32_t ns = u32(12 + nl);
    if (16 + static_cast<size_t>(nl) + ns > d.size()) return false;
    if (!p.worn) p.worn = prepareWorn(p.map, p.base, p.sss);
    if (!p.worn) return false;
    const Worn& wn = *p.worn;
    if (wn.base.w != static_cast<int>(w) || wn.base.h != static_cast<int>(h) || wn.sss.w != wn.base.w || wn.sss.h != wn.base.h) return false;  // Another size isn't this look's, so nothing is unpacked
    const size_t raw = static_cast<size_t>(w) * h * 4;
    std::vector<Edit> eds_made;  // Handed out only with the paint: one look, both halves or neither
    paint::Image want[2] = {{static_cast<int>(w), static_cast<int>(h), lzmsUnpack(d.data() + 12, nl, raw)},
                            {static_cast<int>(w), static_cast<int>(h), lzmsUnpack(d.data() + 16 + nl, ns, raw)}};
    if (want[0].px.empty() || want[1].px.empty()) return false;
    {  // Each region's color in the look, from its own-color texels (the edges are left to the paint)
      const int R = static_cast<int>(wn.lit.size());
      std::vector<Edit> ed = p.ed;
      ed.resize(static_cast<size_t>(R));
      // Lit and shadow as a pair, from texels that are the region's own color in both. Every other texel is plenty.
      std::vector<std::unordered_map<uint64_t, uint32_t>> pairs(static_cast<size_t>(R));
      std::vector<uint32_t> counted(static_cast<size_t>(R), 0);
      const size_t N = wn.owner.size();
      auto at = [](const std::vector<uint8_t>& px, size_t i) { return (uint32_t(px[i * 4]) << 16) | (uint32_t(px[i * 4 + 1]) << 8) | px[i * 4 + 2]; };
      for (size_t i = 0; i < N; i += 2) {
        const uint16_t r = wn.owner[i];
        if (r == 0xFFFF || r >= R || rgbAt(wn.base, i) != wn.lit[r] || rgbAt(wn.sss, i) != wn.shadow[r]) continue;
        pairs[r][(uint64_t(at(want[0].px, i)) << 32) | at(want[1].px, i)]++;
        counted[r]++;
      }
      if (p.look_plain) {
        uint64_t top = 0, all = 0;
        for (int r = 0; r < R; r++) {
          std::unordered_map<uint32_t, uint32_t> lit;
          uint32_t n = 0;
          for (const auto& [pr, k] : pairs[r]) n = std::max(n, lit[uint32_t(pr >> 32)] += k);
          top += n;
          all += counted[r];
        }
        if (!all || top * 10 < all * 8) {
          COMBO_LOG("color editor: " + p.kind + "'s look in the palette doesn't line up with this model's textures (" + std::to_string(all ? top * 100 / all : 0) + "% of it does), so it isn't put on");
          return false;
        }
      }
      bool changed = false;
      for (int r = 0; r < R; r++) {
        uint64_t best = 0;
        uint32_t n = 0;
        for (const auto& [pr, k] : pairs[r]) if (k > n) { n = k; best = pr; }
        if (!n) continue;
        uint32_t l = uint32_t(best >> 32), sh = uint32_t(best & 0xFFFFFFFFu);
        if (n * 5 < counted[r]) {  // No pair has a fifth of it (a shaded look): the average of each, and the paint shows the rest
          uint64_t a[6] = {};
          for (const auto& [pr, k] : pairs[r]) {
            const uint32_t pl = uint32_t(pr >> 32), ps = uint32_t(pr & 0xFFFFFFFFu);
            a[0] += uint64_t(pl >> 16 & 255) * k; a[1] += uint64_t(pl >> 8 & 255) * k; a[2] += uint64_t(pl & 255) * k;
            a[3] += uint64_t(ps >> 16 & 255) * k; a[4] += uint64_t(ps >> 8 & 255) * k; a[5] += uint64_t(ps & 255) * k;
          }
          const uint64_t c = counted[r];
          l = static_cast<uint32_t>((a[0] / c) << 16 | (a[1] / c) << 8 | (a[2] / c));
          sh = static_cast<uint32_t>((a[3] / c) << 16 | (a[4] / c) << 8 | (a[5] / c));
        }
        const std::pair<uint32_t, uint32_t> now = pairOfW(wn, follow, r, ed);
        if (l == now.first && sh == now.second) continue;  // Already its color, so leave it
        Edit& e = ed[static_cast<size_t>(r)];
        e.has_lit = true; e.lit = l;
        e.has_shadow = true; e.shadow = sh;
        e.derive = false;
        changed = true;
      }
      p.ed = ed;
      if (!changed) ed.clear();  // No region changed, so the part's save stays as it is
      eds_made = std::move(ed);
    }
    Image ob, os;
    buildW(wn, follow, p.ed, {}, ob, os);
    p.worn.reset();
    paint::Canvas c;
    if (!(p.paint && !p.paint->empty() && c.load(*p.paint, ob.w, ob.h)) && !c.reset(ob.w, ob.h)) return false;
    int k = 0;
    for (auto [im, map] : {std::pair<Image*, paint::Map>{&ob, paint::Map::Lit}, std::pair<Image*, paint::Map>{&os, paint::Map::Shadow}}) {
      paint::Image base{im->w, im->h, std::move(im->px)}, shown;
      if (!c.compose(map, base, shown)) shown = paint::Image{base.w, base.h, base.px};
      if (!c.set_texels(map, shown, want[k++])) return false;
    }
    *p.out = c.save();
    if (p.out->empty()) return false;
    *p.eds = std::move(eds_made);
    return true;
  }
  bool refreshPart(ExportPart p, bool follow) {  // Worker. Makes a part's textures from what's saved for it
    struct Count { ~Count() { g_encoding--; } } done;
    if (!p.worn) p.worn = prepareWorn(p.map, p.base, p.sss);
    if (!p.worn) return false;
    *p.pngs = encodeEdited(std::move(p.worn), std::move(p.ed), follow, std::move(p.paint));
    return !p.pngs->base.empty() && !p.pngs->sss.empty();
  }
  // The ids of the textures a part's look is made from, as the cache read them ("" if not known). Only while what
  // the fighter wears is still those (texState 0). Otherwise the cache is old (a skin mod changed) and it's "" too.
  std::string cacheIds(const Target& o) {
    if (texState(o) != 0) return {};
    const auto& ids = texIds(o.chr, o.kind);
    auto it = ids.find(prefixOf(srcOf(o), o.kind));
    return it == ids.end() || it->second.find(' ') == std::string::npos || it->second.front() == ' ' || it->second.back() == ' ' ? std::string() : it->second;
  }
  // A part the editor hasn't opened, made again in the background: its saved material colors put on as the editor
  // would (each material's own taken first, so a reset puts it back). Decal lines wait until it's opened.
  void putSavedVecs(const Target& o) {
    std::map<std::string, std::array<float, 4>> saved;
    if (g_edits_loaded.count(keyOf(o))) { if (auto v = g_vec_saved.find(partKey(o)); v != g_vec_saved.end()) saved = v->second; }  // Opened before: its colors as they are now, unsaved ones too
    else for (const std::string& l : readLines(editsFile(o))) readVecLine(l, saved);
    if (saved.empty()) return;
    for (const VecGroup& row : vecsOf(o)) {
      auto c = saved.find(row.label);
      if (c == saved.end()) continue;
      for (size_t i = 0; i < row.mids.size(); i++) {
        UObject* m = row.mids[i];
        const std::string& prm = row.paramOf(i);
        if (!g_vec_orig.count({m, prm})) getVector(m, wide(prm).c_str(), g_vec_orig[{m, prm}].data());
        g_vec_owner.emplace(m, partKey(o));
        setVector(m, wide(prm).c_str(), c->second.data());
      }
    }
  }
  void lateTwins(const std::vector<UObject*>& fresh) {
    std::vector<Twin> cand;
    for (UObject* m : fresh) {
      UObject* p = m ? parentOf(m) : nullptr;
      if (!p || !m->GetObjectItem() || std::any_of(g_twins.begin(), g_twins.end(), [&](const Twin& x) { return x.obj == m; })) continue;
      std::string c, sl;
      if (!slotOfPath(narrow(p->GetFullName()), c, sl)) continue;
      if (std::none_of(g_targets.begin(), g_targets.end(), [&](const Target& t) { return t.chr == c && t.color == sl; })) continue;
      if (std::any_of(g_targets.begin(), g_targets.end(), [&](const Target& t) { return std::find(t.mids.begin(), t.mids.end(), m) != t.mids.end(); })) continue;
      if (std::any_of(g_fx_mids.begin(), g_fx_mids.end(), [&](const auto& kv) { return kv.second == m; })) continue;
      cand.push_back({m, reinterpret_cast<const uint8_t*>(m->GetObjectItem()), m->GetClassPrivate(), p});
    }
    if (cand.empty()) return;
    std::set<UObject*> on;
    {
      for (UObject* c : fighterParts())
        if (c) for (int i = 0, n = (std::min)(numMaterials(c), 64); i < n; i++) on.insert(material(c, i));
      cand.erase(std::remove_if(cand.begin(), cand.end(), [&](const Twin& tw) { return on.count(tw.obj) > 0; }), cand.end());
    }
    if (cand.empty()) return;
    std::string keys;
    for (const Target& t : g_targets) {
      if (!t.src.empty() || !equipOf(t.kind).empty() || t.mids.empty() || mirrorOf(t)) continue;
      std::vector<Twin> mine;
      for (const Twin& tw : cand) {
        std::string c, sl;
        if (slotOfPath(narrow(tw.parent->GetFullName()), c, sl) && c == t.chr && sl == t.color && tw.obj->GetOuterPrivate() == t.mids.front()->GetOuterPrivate()) mine.push_back(tw);
      }
      if (mine.empty()) continue;
      int put = 0;
      if (g_open && g_vecs_for == partKey(t)) {
        for (const Twin& tw : mine) {
          UObject* sib = nullptr;
          for (const VecGroup& g : g_vecs) {
            if (g.label == kDecalLabel) continue;
            for (UObject* x : g.mids) {
              if (sib || x == tw.obj) continue;
              if (!on.count(x) && std::none_of(g_twins.begin(), g_twins.end(), [&](const Twin& o) { return o.obj == x && o.alive(); })) continue;
              if (parentOf(x) == tw.parent) sib = x;
            }
          }
          if (!sib) continue;
          const auto owner = g_vec_owner.emplace(tw.obj, partKey(t)).first;
          if (owner->second != partKey(t)) continue;
          for (VecGroup& g : g_vecs) {
            if (g.label == kDecalLabel) continue;
            const size_t n = g.mids.size();
            for (size_t k = 0; k < n; k++) {
              if (g.mids[k] != sib) continue;
              const std::string prm = g.paramOf(k);
              if (!g.params.empty() && g.params.size() < g.mids.size()) g.params.resize(g.mids.size(), g.param);
              g.mids.push_back(tw.obj);
              if (!g.params.empty()) g.params.push_back(prm);
              if (!g_vec_orig.count({tw.obj, prm})) getVector(tw.obj, wide(prm).c_str(), g_vec_orig[{tw.obj, prm}].data());
              if (g.edited) vecSet(tw.obj, prm, g.cur);
            }
          }
          twinKeep(tw);
          put++;
        }
      } else {
        bool whole = t.items.size() == t.mids.size() + t.comps.size();
        for (size_t k = 0; whole && k < t.comps.size(); k++) {
          const uint8_t* it = t.items[t.mids.size() + k];
          whole = it && *reinterpret_cast<UObject* const*>(it) == t.comps[k] && !(*reinterpret_cast<const int32_t*>(it + 8) & ((1 << 28) | (1 << 29)));
        }
        if (!whole) continue;
        const size_t before = g_twins.size();
        struct Only { ~Only() { g_twin_only = nullptr; } } only;
        g_twin_only = &mine;
        putSavedVecs(t);
        put = static_cast<int>(g_twins.size() - before);
      }
      if (put) keys += " " + partKey(t) + " (" + std::to_string(put) + ")";
    }
    if (!keys.empty()) COMBO_LOG("color editor: new material copies of a summon or effect were made, material colors go on them too:" + keys);
  }
  bool gatherPart(const Target& o, ExportPart& p);
  void exportStart(const Target& t) {  // Game thread. Reads what each part needs now, and exportTick makes the pictures
    if (g_export) { g_status = "An export is still running."; return; }
    auto ex = std::make_unique<Export>();
    ex->follow = g_follow;
    std::vector<const Target*> parts;
    std::string skipped;
    int n_skipped = 0;
    for (const Target& o : g_targets) {
      if (o.chr != t.chr || o.color != t.color || o.no_part) continue;
      if (std::any_of(parts.begin(), parts.end(), [&](const Target* x) { return x->kind == o.kind; })) continue;  // A mirror match gets one each
      ExportPart p;
      if (!gatherPart(o, p)) {
        skipped += (skipped.empty() ? "" : ", ") + partLabel(o.chr, o.kind);
        n_skipped++;
        continue;
      }
      parts.push_back(&o);
      ex->todo.push_back(std::move(p));
    }
    if (n_skipped) ex->later = skipped + " not ready, open " + (n_skipped > 1 ? "them" : "it") + " once and export again.";
    if (ex->todo.empty()) { g_status = "Nothing exported: " + ex->later; return; }
    char stamp[32];
    { const std::time_t now = std::time(nullptr); std::tm tm{}; localtime_s(&tm, &now); std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S", &tm); }
    std::error_code ec;
    ex->dir = g_dir / "export" / t.chr / t.color / stamp;
    for (int n = 2; std::filesystem::exists(ex->dir, ec); n++) ex->dir = g_dir / "export" / t.chr / t.color / (std::string(stamp) + "_" + std::to_string(n));  // Two in one second
    std::filesystem::create_directories(ex->dir / "alpha", ec);
    if (!ec) std::filesystem::create_directories(ex->dir / ".exported", ec);
    if (ec) { g_status = "Couldn't make the export folder."; return; }
    for (size_t i = 0; i < parts.size(); i++) {
      const std::vector<VecGroup> rows = g_vecs_for == partKey(*parts[i]) ? g_vecs : vecsOf(*parts[i]);
      if (!rows.empty()) writeMatColors(rows, ex->dir / (ex->todo[i].file + "_material_colors.txt"));
    }
    if (g_fx_for == t.chr + "/" + t.color && !fxList().empty()) {  // The slot's effect colors as they are (a skin's own too), for Import
      std::ofstream f(ex->dir / "effects.txt", std::ios::trunc);
      f << "# effect color, R G B (the hue its effects take)\n";
      for (const FxColor& c : fxList()) f << c.label << '\t' << c.rgb[0] << ' ' << c.rgb[1] << ' ' << c.rgb[2] << "\n";
    }
    g_export = std::move(ex);
    g_status = "Exporting...";
  }
  // What a part needs for the export's workers, read now (a part not opened this session gets its map from disk).
  // Returns false if it's not ready.
  bool gatherPart(const Target& o, ExportPart& p) {
    p.file = exportStem(o);
    const std::filesystem::path cache = g_dir / "cache" / o.chr;
    auto mp = g_maps.find(mapKey(o));
    if (mp == g_maps.end() && !(g_map_job.valid() && kindOfKey(g_map_job_key, o.chr, o.kind)) &&
        std::none_of(g_menu_maps.begin(), g_menu_maps.end(), [&](const auto& kv) { return kindOfKey(kv.first, o.chr, o.kind); })) {  // Not opened this session: the map saved with its colors, as the menus use, not while a map is made
      const auto prefixes = cachedPrefixes(o.chr, o.kind);
      const std::string own = ownOfKey(mapKey(o));
      const auto mf = own.empty() ? cache / ("map_" + o.kind + ".bin") : cache / "own" / ("map_" + own + ".bin");
      std::error_code mec;
      const bool fresh = own.empty() || (std::filesystem::last_write_time(mf, mec) >= std::filesystem::last_write_time(cache / (own + "_BaseMap.png"), mec) &&
                                         std::filesystem::last_write_time(mf, mec) >= std::filesystem::last_write_time(cache / (own + "_SssMap.png"), mec) && !mec);
      auto m = prefixes.empty() || !fresh ? nullptr : readMapFile(mf);
      if (m && m->regions > 0 && m->prefixes == prefixes) {
        if (own.empty()) try { migrateSaves(o.chr, o.kind, *m); } catch (...) {}  // Saves made on an older map are moved onto it, as the editor's own map job does
        {
          const std::string fk = mapKey(o);
          const size_t fa = fk.find('/'), fb = fk.rfind('/');
          withFixes(cache, fb > fa ? fk.substr(fa + 1, fb - fa - 1) : o.kind, own, *m, false);
        }
        mp = g_maps.emplace(mapKey(o), m).first;
        g_old_fits.clear();
      }
    }
    p.base = cache / (prefixOf(srcOf(o), o.kind) + "_BaseMap.png");
    p.sss = cache / (prefixOf(srcOf(o), o.kind) + "_SssMap.png");
    std::error_code ec;
    if (mp == g_maps.end() || !std::filesystem::exists(p.base, ec) || !std::filesystem::exists(p.sss, ec)) return false;
    p.map = mp->second;
    if (g_worn && g_worn_key == keyOf(o)) p.worn = g_worn;
    if (g_edits_loaded.count(keyOf(o))) p.ed = g_edits[keyOf(o)];
    else {  // Never opened, so read as the editor would: a recovered copy first, moved onto the map in memory only
      auto st = g_edit_restore.find(keyOf(o));
      std::map<std::string, std::array<float, 4>> vecs;  // The editor's own material colors are left alone
      if (st == g_edit_restore.end() || !loadEdits(o, p.ed, p.map->regions, false, st->second, true, &vecs)) loadEdits(o, p.ed, p.map->regions, false, {}, true, &vecs);
    }
    p.paint = paintBytes(o);
    p.kind = o.kind;
    return true;
  }
  std::string g_look_note;  // Reported after the palette's own message
  // A palette just saved gets each part's finished look packed into it, on the export's workers. Parts that aren't
  // ready are left out.
  void lookSaveStart(const Target& t, const std::filesystem::path& palette) {
    if (g_export) return;
    auto ex = std::make_unique<Export>();
    ex->mode = 1;
    ex->palette = palette;
    ex->follow = g_follow;
    std::set<std::string> kinds;  // A mirror match gets one each
    for (const Target& o : g_targets) {
      if (o.chr != t.chr || o.color != t.color || o.no_part || !kinds.insert(o.kind).second) continue;
      ExportPart p;
      p.ids = g_reading ? std::string() : cacheIds(o);
      if (p.ids.empty() || !gatherPart(o, p)) { ex->later += (ex->later.empty() ? "" : ", ") + partLabel(o.chr, o.kind); continue; }  // Its textures aren't known yet, so leave it out
      p.out = std::make_shared<std::vector<uint8_t>>();
      ex->results.push_back({o.kind + "\t" + p.ids, p.out});
      ex->todo.push_back(std::move(p));
    }
    if (ex->todo.empty()) { if (!ex->later.empty()) g_look_note = " Its look couldn't be kept yet: open each part once, then save again."; return; }
    g_export = std::move(ex);
  }
  // Puts a palette's looks on (region colors, then paint for the rest) for each part whose textures aren't the
  // ones it was made on.
  void lookApplyStart(const Target& t, const std::vector<LookIn>& looks) {
    if (looks.empty()) return;
    if (g_export) { for (const LookIn& l : looks) g_look_wait.push_back({t.chr + "/" + t.color, l}); return; }
    auto ex = std::make_unique<Export>();
    ex->mode = 2;
    ex->chr = t.chr;
    ex->color = t.color;
    ex->follow = g_follow;
    for (const LookIn& l : looks) {
      auto o = std::find_if(g_targets.begin(), g_targets.end(), [&](const Target& x) { return x.chr == t.chr && x.color == t.color && x.kind == l.kind; });
      if (o == g_targets.end()) continue;
      if (l.ids.empty()) continue;  // Made where its textures weren't known, so leave it as it is
      const std::string now = g_reading ? std::string() : cacheIds(*o);
      if (!now.empty() && now == l.ids && g_maps.count(mapKey(*o)) && (l.stamp.empty() || l.stamp == mapStamp(*o))) continue;  // On the textures and map it was made on, its edits stay as they are
      ExportPart p;
      const bool ready = !now.empty() && gatherPart(*o, p);
      if (ready && now == l.ids && (l.stamp.empty() || l.stamp == mapStamp(*o))) continue;  // (its map was read just now)
      if (!ready) {  // The part has to be read again first, then it goes on
        g_look_wait.push_back({t.chr + "/" + t.color, l});
        g_look_note += (g_look_note.empty() ? "" : ", ") + partLabel(t.chr, l.kind);
        continue;
      }
      p.look = l.data;
      p.look_plain = l.plain;
      p.out = std::make_shared<std::vector<uint8_t>>();
      p.eds = std::make_shared<std::vector<Edit>>();
      ex->results.push_back({o->kind, p.out});
      ex->eds.push_back({o->kind, p.eds, p.map});
      ex->todo.push_back(std::move(p));
    }
    if (!g_look_note.empty()) g_look_note = " Its look goes on " + g_look_note + " once each is shown (open them once).";  // Reported after the load's message
    if (ex->todo.empty()) return;
    COMBO_LOG("color editor: " + t.chr + " " + t.color + ": " + std::to_string(ex->todo.size()) + " parts on other textures than the palette's, its look put on");
    g_status = "Putting on the palette's look...";
    g_export = std::move(ex);
  }
  std::vector<LookIn> looksOf(const std::map<std::string, std::vector<std::string>>& blocks) {  // ("<KIND>_look.slkl" blocks)
    std::vector<LookIn> out;
    for (const auto& [name, lines] : blocks) {
      if (name.size() <= 10 || name.compare(name.size() - 10, 10, "_look.slkl") != 0 || lines.size() < 3 || lines[0] != "look 1" || lines[1].rfind("ids ", 0) != 0) continue;
      const std::string kind = name.substr(0, name.size() - 10);
      if (kind.empty() || !std::all_of(kind.begin(), kind.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; })) continue;
      std::string all;
      size_t n = 0;
      for (size_t i = 2; i < lines.size(); i++) n += lines[i].size();
      all.reserve(n);
      for (size_t i = 2; i < lines.size(); i++) all += lines[i];
      auto data = std::make_shared<std::vector<uint8_t>>(unbase64(all));
      if (data->size() < 16) continue;
      const auto ed = blocks.find(kind + ".txt"), pt = blocks.find(kind + "_paint.slpn");
      const bool regions = ed != blocks.end() && std::any_of(ed->second.begin(), ed->second.end(), [](const std::string& l) {
                             return !l.empty() && std::isdigit(static_cast<unsigned char>(l[0]));
                           });
      const bool plain = !regions && (pt == blocks.end() || pt->second.empty());
      out.push_back({kind, lines[1].substr(4), data, ed != blocks.end() && !ed->second.empty() ? ed->second[0] : std::string(), plain});
    }
    return out;
  }
  // The finished looks go into the palette (1), or the parts' paint is written and the slot read again (2).
  void lookFinish(Export& ex) {
    std::error_code ec;
    if (ex.mode == 1) {
      std::string add;
      for (const auto& [head, out] : ex.results) {
        if (!out || out->empty()) continue;
        const size_t tab = head.find('\t');
        add += "file\t" + head.substr(0, tab) + "_look.slkl\n|look 1\n|ids " + head.substr(tab + 1) + "\n";
        add.append(out->begin(), out->end());  // (its lines, made on the worker)
        add += "end\n";
      }
      if (add.empty()) return;
      const auto bytes = readBytes(ex.palette);
      if (bytes.empty()) return;  // (deleted meanwhile)
      {
        std::ofstream f(withSuffix(ex.palette, ".new"), std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        f << add;
        f.flush();
        if (!f.good()) { f.close(); std::filesystem::remove(withSuffix(ex.palette, ".new"), ec); return; }
      }
      std::filesystem::rename(withSuffix(ex.palette, ".new"), ex.palette, ec);
      if (ec) { std::filesystem::remove(withSuffix(ex.palette, ".new"), ec); return; }
      COMBO_LOG("color editor: palette " + narrow(ex.palette.filename().wstring()) + ": its look kept (" + std::to_string(ex.done) + " parts)");
      return;
    }
    std::string parts;
    bool wrote = false;  // If anything of the slot's was written, it's read again
    for (const auto& [kind, out] : ex.results) {
      if (!out || out->empty()) continue;
      auto o = std::find_if(g_targets.begin(), g_targets.end(), [&](const Target& x) { return x.chr == ex.chr && x.color == ex.color && x.kind == kind; });
      if (o == g_targets.end()) continue;
      auto e = std::find_if(ex.eds.begin(), ex.eds.end(), [&](const auto& t) { return std::get<0>(t) == kind; });
      if (e == ex.eds.end()) continue;
      const auto& eds = std::get<1>(*e);
      if (eds && !eds->empty()) {  // Only on the map its region colors were made on. Otherwise neither half, and the look stays as it was
        auto mp = g_maps.find(mapKey(*o));
        if (mp == g_maps.end() || mp->second != std::get<2>(*e)) continue;
      }
      const auto to = paintFile(*o);
      {  // Write the paint beside it first
        std::lock_guard<std::mutex> lk(g_files_m);
        std::ofstream f(withSuffix(to, ".new"), std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(out->data()), static_cast<std::streamsize>(out->size()));
        f.flush();
        if (!f.good()) { f.close(); std::filesystem::remove(withSuffix(to, ".new"), ec); continue; }
      }
      if (eds && !eds->empty()) {  // Then its region colors, into the part's save with its material colors kept
        auto& vecs = g_vec_saved[partKey(*o)];
        if (vecs.empty())
          for (const std::string& l : readLines(editsFile(*o))) readVecLine(l, vecs);
        if (g_vec_meta[partKey(*o)].empty())
          for (const std::string& l : readLines(editsFile(*o))) readVecMeta(l, g_vec_meta[partKey(*o)]);
        if (!saveEditsTo(*o, *eds, editsFile(*o))) { std::lock_guard<std::mutex> lk(g_files_m); std::filesystem::remove(withSuffix(to, ".new"), ec); continue; }
        wrote = true;
      }
      std::lock_guard<std::mutex> lk(g_files_m);  // Then put the paint in place
      std::filesystem::rename(withSuffix(to, ".new"), to, ec);
      if (ec) std::filesystem::remove(withSuffix(to, ".new"), ec);
      else { parts += (parts.empty() ? "" : ", ") + partLabel(ex.chr, kind); wrote = true; }
    }
    if (wrote && !g_hold.count(ex.chr + "/" + ex.color)) reloadSlot(ex.chr, ex.color);
    g_status = parts.empty() ? "Loaded. Its look couldn't be put on." : "Loaded, with its look on " + parts + " (made on other textures).";
  }
  void refreshStart(const std::string& slot) {
    if (g_export) { g_refresh_wait.insert(slot); return; }
    if (!g_open) return;  // The editor closed, so the saved recolors go on through the queue instead
    auto ex = std::make_unique<Export>();
    ex->mode = 3;
    ex->follow = g_follow;
    ex->gen = g_slot_gen[slot];
    const Target* shown = target();
    for (const Target& o : g_targets)
      if (o.chr + "/" + o.color == slot && !(shown && partKey(o) == partKey(*shown)) &&
          std::find(ex->keys.begin(), ex->keys.end(), keyOf(o)) == ex->keys.end())
        ex->keys.push_back(keyOf(o));
    if (ex->keys.empty()) return;
    g_refresh_wait.erase(slot);
    g_export = std::move(ex);
  }
  void refreshGatherNext(Export& ex) {  // Game thread. The next part with something saved, ready for its job
    std::error_code ec;
    while (!ex.keys.empty()) {
      const std::string key = ex.keys.front();
      ex.keys.erase(ex.keys.begin());
      auto o = std::find_if(g_targets.begin(), g_targets.end(), [&](const Target& x) { return keyOf(x) == key; });
      if (o == g_targets.end() || (target() && partKey(*target()) == key)) continue;  // Gone, or the part on screen, which the editor makes
      const bool has = g_edits_loaded.count(key) ? anyEdit(g_edits[key]) || hasPaint(*o) : std::filesystem::exists(editsFile(*o), ec) || hasPaint(*o);
      if (!has) continue;  // Nothing saved, so the game's own stays as it is
      ExportPart p;
      if (!gatherPart(*o, p)) continue;  // Not ready. It's made when it's opened, or when the editor closes
      p.pngs = std::make_shared<Pngs>();
      ex.made.push_back({key, p.pngs});
      ex.todo.push_back(std::move(p));
      return;
    }
  }
  void refreshOne(Export& ex, size_t i) {  // Game thread. Puts a part's new textures on if the slot hasn't changed since
    if (i >= ex.made.size()) return;
    const auto& [key, pngs] = ex.made[i];
    if (!pngs || pngs->base.empty() || (target() && partKey(*target()) == key)) return;  // Shown in the editor meanwhile, so the editor makes this part itself
    std::vector<Target*> on;  // Every model with that key. A mirror's two share one texture, kept once in g_shown
    for (Target& o : g_targets) {
      if (keyOf(o) != key || g_slot_gen[o.chr + "/" + o.color] != ex.gen || o.mids.empty() || o.items.size() < o.mids.size()) continue;
      bool alive = true;
      for (size_t k = 0; alive && k < o.mids.size(); k++) alive = Kept{o.mids[k], o.items[k]}.alive();
      if (alive) on.push_back(&o);
    }
    Shown fresh;
    if (on.empty() || !importPngs(ctxOf(*on.front()), *pngs, fresh)) return;
    for (Target* o : on) { show(*o, fresh); putSavedVecs(*o); }
    unroot(edited(*on.front()));  // The one before, once the new one is on everywhere
    edited(*on.front()) = fresh;
    std::error_code fec;
    const Target& o0 = *on.front();
    if (g_fx_slots.count(o0.chr + "/" + o0.color) || !std::filesystem::exists(fxFile(o0.chr, o0.color), fec))  // (else its slot's effect colors go on when the editor closes)
      g_auto_paused.erase(std::remove(g_auto_paused.begin(), g_auto_paused.end(), key), g_auto_paused.end());  // Made, so not again when the editor closes
    g_smear_stale = true;
    g_view_dirty = true;
  }
  void refreshDrop() {  // Lets go of the background rebuild (the editor closed, or the fighters changed)
    g_refresh_wait.clear();
    if (g_export && g_export->mode == 3) {
      if (g_export->job.valid()) g_bool_orphans.push_back(std::move(g_export->job));
      g_export.reset();
    }
  }
  void lookWaitTick() {  // Game thread. The looks waiting for their parts go on once those are read again
    if (g_look_wait.empty() || g_export || g_reading || g_map_job.valid() || g_worn_job.valid()) return;
    static int every = 0;
    if (++every % 30) return;
    std::map<std::string, std::vector<LookIn>> ready;
    for (auto it = g_look_wait.begin(); it != g_look_wait.end();) {
      auto o = std::find_if(g_targets.begin(), g_targets.end(), [&](const Target& x) { return x.chr + "/" + x.color == it->first && x.kind == it->second.kind; });
      if (o == g_targets.end()) { it = g_look_wait.erase(it); continue; }  // Not on stage any more, so dropped
      if (cacheIds(*o).empty() || !g_maps.count(mapKey(*o))) { ++it; continue; }
      ready[it->first].push_back(it->second);
      it = g_look_wait.erase(it);
    }
    for (const auto& [slot, looks] : ready) {
      auto o = std::find_if(g_targets.begin(), g_targets.end(), [&](const Target& x) { return x.chr + "/" + x.color == slot; });
      if (o != g_targets.end()) lookApplyStart(*o, looks);  // One job at a time, so a slot after the first goes back on the list
    }
    if (!ready.empty()) g_look_note.clear();  // (a load's note, said already)
  }
  void bakeTick();
  void bakeMountAll();
  std::atomic<int> g_bake_left{0};  // slots still to bake, for the UI (read off the game thread)
  void exportTick() {  // Game thread, every update. One part at a time when no other encode runs (each ~half a GB at 4K)
    bakeMountAll();
    bakeTick();
    g_bool_orphans.erase(std::remove_if(g_bool_orphans.begin(), g_bool_orphans.end(),
                                        [](auto& f) { return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }), g_bool_orphans.end());
    lookWaitTick();
    if (!g_export && !g_refresh_wait.empty() && !g_reading && !g_map_job.valid()) { const std::string sl = *g_refresh_wait.begin(); g_refresh_wait.erase(sl); refreshStart(sl); }
    if (!g_export) return;
    Export& ex = *g_export;
    if (ex.job.valid()) {
      if (ex.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
      bool ok = false;
      try { ok = ex.job.get(); } catch (...) {}  // Out of memory on the worker, so that part isn't made
      if (ok) ex.done++; else ex.failed.push_back(ex.running);
      if (ok && ex.mode == 3) { refreshOne(ex, ex.next - 1); return; }  // On now. The next one goes next frame
    }
    if (ex.mode == 3 && ex.next == ex.todo.size()) refreshGatherNext(ex);
    if (ex.next < ex.todo.size()) {
      if (g_encoding != 0) return;
      ex.running = ex.todo[ex.next].file;
      g_encoding++;
      try {
        if (ex.mode == 3) ex.job = std::async(std::launch::async, refreshPart, std::move(ex.todo[ex.next]), ex.follow);
        else if (ex.mode == 1) ex.job = std::async(std::launch::async, lookPackPart, std::move(ex.todo[ex.next]), ex.follow);
        else if (ex.mode == 2) ex.job = std::async(std::launch::async, lookApplyPart, std::move(ex.todo[ex.next]), ex.follow);
        else ex.job = std::async(std::launch::async, exportPart, std::move(ex.todo[ex.next]), ex.follow, ex.dir);
      }
      catch (...) { g_encoding--; ex.failed.push_back(ex.running); }  // No thread, so that part isn't made
      ex.next++;
      if (ex.mode != 3)  // The other parts were made again quietly, so the status stays as it was
        g_status = (ex.mode == 1 ? "Keeping the palette's look " : ex.mode == 2 ? "Putting on the palette's look " : "Exporting ") + std::to_string(ex.next) + "/" +
                   std::to_string(ex.todo.size()) + "...";
      g_view_dirty = true;
      return;
    }
    if (ex.mode == 3) {  // (each part went on as it was made)
      g_export.reset();
      return;
    }
    if (ex.mode != 0) {
      lookFinish(ex);
      if (ex.mode == 1) {  // (a palette, or an exported recolor file)
        const std::string f = narrow(ex.palette.filename().wstring());
        g_status = !ex.failed.empty() ? "Saved " + f + (underWine() ? " (without its look: that isn't kept on Linux / Proton)." : " (some parts' look couldn't be kept).")
                   : ex.later.empty() ? "Saved " + f + ", with its look."
                                      : "Saved " + f + ", with its look (not " + ex.later + ": open them once, then save again).";
      }
      g_view_dirty = true;
      g_export.reset();
      return;
    }
    const std::filesystem::path rel = ex.dir.lexically_relative(g_dir);
    g_status = "Exported " + std::to_string(ex.done) + (ex.done == 1 ? " part" : " parts") + " to " + narrow((rel.empty() ? ex.dir : rel).wstring());
    if (!ex.failed.empty()) { g_status += "; couldn't make "; for (size_t i = 0; i < ex.failed.size(); i++) g_status += (i ? ", " : "") + ex.failed[i]; }
    if (!ex.later.empty()) g_status += "; " + ex.later;
    COMBO_LOG("color editor: " + g_status);
    if (ex.done > 0) {  // Done. The folder is marked complete and Import opens there
      std::ofstream(ex.dir / "export.done", std::ios::trunc) << ex.done << " parts\n";
      std::lock_guard<std::mutex> lk(g_tex_pick_m);
      g_tex_pick_dir = ex.dir.wstring();
    }
    g_view_dirty = true;
    g_export.reset();
  }
