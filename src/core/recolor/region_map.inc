  // ---- a character's region map (worker) ---------------------------------------------
  struct CharMap {
    int w = 0, h = 0, regions = 0;
    int major = 0;  // Regions big enough on their own (0.05% of the texture). The small ones come after.
    int pieces = 0;  // Where the small ones (same-color pieces) end. The strokes (texels close to each other) come after.
    std::vector<uint16_t> owner;  // region per pixel, 0xFFFF = none
    std::vector<float> share;
    std::vector<GroupView> groups;  // the outfit's parts, from how the official colors paint them
    std::vector<std::string> prefixes;  // the colors it was made from ("Color01", ...)
    std::vector<uint32_t> held;
    std::vector<uint16_t> piece;
    std::vector<std::string> piece_names;
    std::string piece_stamp;
  };
  struct PieceLabels { int w = 0, h = 0; std::vector<uint16_t> at; std::vector<std::string> names; };
  std::filesystem::path pickFile(const std::string& chr) { return g_dir / "atlas" / (chr + "_pick.bin"); }
  enum MeshFile { kMeshUv, kMeshAtlas, kMeshPick, kMeshSlots };
  std::filesystem::path meshFile(const std::string& chr, MeshFile which);
  std::map<std::string, std::set<std::string>> g_slot_tables;
  int g_mesh_files_serial = 0;
  bool piecesFor(const std::string& kind) { return kind.rfind("MAIN", 0) != 0; }
  std::string pieceStamp(const std::string& chr, const std::string& kind) {
    if (!piecesFor(kind)) return "pieces none";
    std::error_code ec;
    const auto f = pickFile(chr);
    const auto size = std::filesystem::file_size(f, ec);
    if (ec || size < 64) return "pieces none";
    const auto when = std::filesystem::last_write_time(f, ec);
    return "pieces 1 " + std::to_string(size) + " " + std::to_string(ec ? 0 : static_cast<long long>(when.time_since_epoch().count()));
  }
  struct PieceSlot { std::string mesh; std::vector<float> uv; std::vector<uint32_t> tris; };
  bool readPieceSlots(const std::vector<uint8_t>& b, const std::string& kind, std::vector<PieceSlot>& out) {
    size_t o = 0;
    auto take = [&](void* d, size_t n) { if (n > b.size() - o) return false; std::memcpy(d, b.data() + o, n); o += n; return true; };
    auto skip = [&](size_t n) { if (n > b.size() - o) return false; o += n; return true; };
    auto str = [&](std::string& s) {
      uint16_t n = 0;
      if (!take(&n, 2) || n > b.size() - o) return false;
      s.assign(reinterpret_cast<const char*>(b.data() + o), n);
      o += n;
      return true;
    };
    uint32_t magic = 0, ver = 0, meshes = 0;
    if (!take(&magic, 4) || magic != 0x4B504C53 || !take(&ver, 4) || ver != 2 || !take(&meshes, 4) || meshes > 4096) return false;
    for (uint32_t m = 0; m < meshes; m++) {
      std::string name, bone;
      uint16_t nb = 0;
      uint32_t ns = 0;
      if (!str(name) || !take(&nb, 2)) return false;
      for (uint16_t i = 0; i < nb; i++) if (!str(bone) || !skip(28)) return false;
      if (!take(&ns, 4) || ns > 256) return false;
      for (uint32_t s = 0; s < ns; s++) {
        std::string slot, k;
        float lo[2], span[2];
        uint32_t nv = 0, nt = 0, ni = 0;
        uint8_t wide = 0;
        if (!str(slot) || !str(k) || !take(lo, 8) || !take(span, 8) || !skip(24) || !take(&nv, 4) || !take(&nt, 4) || !take(&wide, 1) || !take(&ni, 4)) return false;
        if (nv > (b.size() - o) / 12) return false;
        const size_t verts = o;
        o += static_cast<size_t>(nv) * 12;
        if (ni > (b.size() - o) / 4) return false;
        o += static_cast<size_t>(ni) * 4;
        const size_t isz = wide ? 4 : 2;
        if (nt > (b.size() - o) / (3 * isz)) return false;
        const size_t tris = o;
        o += static_cast<size_t>(nt) * 3 * isz;
        if (k != kind) continue;
        PieceSlot ps;
        ps.mesh = name;
        ps.uv.resize(static_cast<size_t>(nv) * 2);
        for (uint32_t i = 0; i < nv; i++) {
          uint16_t q[2];
          std::memcpy(q, b.data() + verts + static_cast<size_t>(i) * 12 + 6, 4);
          ps.uv[static_cast<size_t>(i) * 2] = lo[0] + q[0] / 65535.0f * span[0];
          ps.uv[static_cast<size_t>(i) * 2 + 1] = lo[1] + q[1] / 65535.0f * span[1];
        }
        ps.tris.resize(static_cast<size_t>(nt) * 3);
        for (size_t i = 0; i < ps.tris.size(); i++) {
          uint32_t v = 0;
          std::memcpy(&v, b.data() + tris + i * isz, isz);
          if (v >= nv) return false;
          ps.tris[i] = v;
        }
        out.push_back(std::move(ps));
      }
    }
    return true;
  }
  void coverTriangle(std::vector<uint64_t>& mask, int W, int H, uint64_t bit, const double a[2], const double b[2], const double c[2]) {
    const double reach = 0.75;
    const int x0 = (std::max)(0, static_cast<int>(std::floor((std::min)({a[0], b[0], c[0]}) - reach))), x1 = (std::min)(W - 1, static_cast<int>(std::floor((std::max)({a[0], b[0], c[0]}) + reach)));
    const int y0 = (std::max)(0, static_cast<int>(std::floor((std::min)({a[1], b[1], c[1]}) - reach))), y1 = (std::min)(H - 1, static_cast<int>(std::floor((std::max)({a[1], b[1], c[1]}) + reach)));
    const double area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
    auto seg2 = [](double px, double py, const double u[2], const double v[2]) {
      const double dx = v[0] - u[0], dy = v[1] - u[1], len = dx * dx + dy * dy;
      const double t = len > 0 ? std::clamp(((px - u[0]) * dx + (py - u[1]) * dy) / len, 0.0, 1.0) : 0.0;
      const double ex = px - (u[0] + t * dx), ey = py - (u[1] + t * dy);
      return ex * ex + ey * ey;
    };
    for (int y = y0; y <= y1; y++)
      for (int x = x0; x <= x1; x++) {
        const double px = x + 0.5, py = y + 0.5;
        bool in = false;
        if (std::fabs(area) > 1e-12) {
          const double w0 = ((b[0] - px) * (c[1] - py) - (c[0] - px) * (b[1] - py)) / area, w1 = ((c[0] - px) * (a[1] - py) - (a[0] - px) * (c[1] - py)) / area;
          in = w0 >= 0 && w1 >= 0 && w0 + w1 <= 1;
        }
        if (!in) in = (std::min)({seg2(px, py, a, b), seg2(px, py, b, c), seg2(px, py, c, a)}) <= reach * reach;
        if (in) mask[static_cast<size_t>(y) * W + x] |= bit;
      }
  }
  std::shared_ptr<PieceLabels> labelPieces(const std::vector<PieceSlot>& slots, const std::string& chr, int W, int H) {
    std::vector<std::string> meshes;
    for (const PieceSlot& s : slots) if (std::find(meshes.begin(), meshes.end(), s.mesh) == meshes.end()) meshes.push_back(s.mesh);
    std::sort(meshes.begin(), meshes.end());
    if (meshes.empty() || W <= 0 || H <= 0) return nullptr;
    const size_t N = static_cast<size_t>(W) * H, M = (std::min)(meshes.size(), static_cast<size_t>(64));
    std::vector<uint64_t> mask(N, 0);
    for (const PieceSlot& s : slots) {
      const size_t mi = (std::min)(static_cast<size_t>(std::find(meshes.begin(), meshes.end(), s.mesh) - meshes.begin()), M - 1);
      for (size_t k = 0; k + 2 < s.tris.size(); k += 3) {
        double p[3][2];
        bool ok = true;
        for (int j = 0; j < 3; j++) {
          p[j][0] = s.uv[static_cast<size_t>(s.tris[k + j]) * 2];
          p[j][1] = s.uv[static_cast<size_t>(s.tris[k + j]) * 2 + 1];
          ok = ok && std::isfinite(p[j][0]) && std::isfinite(p[j][1]) && std::fabs(p[j][0]) < 64 && std::fabs(p[j][1]) < 64;
        }
        if (!ok) continue;
        const double bx = std::floor((std::min)({p[0][0], p[1][0], p[2][0]})), by = std::floor((std::min)({p[0][1], p[1][1], p[2][1]}));
        for (int j = 0; j < 3; j++) { p[j][0] = (p[j][0] - bx) * W; p[j][1] = (p[j][1] - by) * H; }
        coverTriangle(mask, W, H, 1ull << mi, p[0], p[1], p[2]);
      }
    }
    std::vector<uint64_t> size(M, 0), both(M * M, 0);
    for (uint64_t v : mask) {
      if (!v) continue;
      for (size_t i = 0; i < M; i++) {
        if (!(v >> i & 1)) continue;
        size[i]++;
        for (size_t j = i + 1; j < M; j++) if (v >> j & 1) both[i * M + j]++;
      }
    }
    std::vector<size_t> up(M);
    for (size_t i = 0; i < M; i++) up[i] = i;
    auto root = [&](size_t i) { while (up[i] != i) i = up[i] = up[up[i]]; return i; };
    for (size_t i = 0; i < M; i++)
      for (size_t j = i + 1; j < M; j++)
        if (size[i] && size[j] && both[i * M + j] * 2 >= (std::min)(size[i], size[j])) { const size_t a = root(i), b = root(j); if (a != b) up[(std::max)(a, b)] = (std::min)(a, b); }
    auto out = std::make_shared<PieceLabels>();
    out->w = W; out->h = H;
    out->names.push_back(std::string());
    std::vector<uint16_t> id(M, 0);
    std::string pre = chr;
    for (char& ch : pre) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    pre += "_";
    for (size_t i = 0; i < M; i++) {
      if (!size[i] || root(i) != i) continue;
      std::string best;
      for (size_t j = i; j < M; j++) {
        if (root(j) != i) continue;
        std::string n = meshes[j];
        if (n.rfind(pre, 0) == 0 && n.size() > pre.size()) n = n.substr(pre.size());
        if (best.empty() || n.size() < best.size()) best = n;
      }
      if (best.empty() || std::find(out->names.begin(), out->names.end(), best) != out->names.end()) best = meshes[i];
      id[i] = static_cast<uint16_t>(out->names.size());
      out->names.push_back(best);
    }
    if (out->names.size() < 2) return nullptr;
    std::vector<uint64_t> group(M, 0);
    for (size_t i = 0; i < M; i++) group[i] = 1ull << root(i);
    out->at.assign(N, 0);
    for (size_t p = 0; p < N; p++) {
      const uint64_t v = mask[p];
      if (!v) continue;
      uint64_t g = 0;
      for (size_t i = 0; i < M; i++) if (v >> i & 1) g |= group[i];
      if (g & (g - 1)) continue;
      size_t r = 0;
      while (!(g >> r & 1)) r++;
      out->at[p] = id[r];
    }
    std::vector<uint32_t> texels(out->names.size(), 0);
    for (uint16_t v : out->at) texels[v]++;
    int real = 0;
    for (size_t i = 1; i < texels.size(); i++) real += texels[i] >= 256;
    if (real < 2) return nullptr;
    for (uint16_t& v : out->at) if (v && texels[v] < 256) v = 0;
    return out;
  }
  std::vector<uint8_t> readBytes(const std::filesystem::path& f);
  std::shared_ptr<PieceLabels> pieceLabels(const std::string& chr, const std::string& kind, int W, int H) {
    try {
      const std::vector<uint8_t> b = readBytes(pickFile(chr));
      std::vector<PieceSlot> slots;
      if (!piecesFor(kind) || b.size() < 64 || !readPieceSlots(b, kind, slots) || slots.empty()) return nullptr;
      return labelPieces(slots, chr, W, H);
    } catch (...) {
      return nullptr;
    }
  }
  float hueOf(uint32_t c, float& s, float& v) {
    const float r = (c >> 16 & 0xFF) / 255.0f, g = (c >> 8 & 0xFF) / 255.0f, b = (c & 0xFF) / 255.0f;
    const float mx = (std::max)({r, g, b}), mn = (std::min)({r, g, b}), d = mx - mn;
    v = mx;
    s = mx > 0 ? d / mx : 0;
    if (d <= 0) return 0;
    float h = mx == r ? (g - b) / d : mx == g ? 2 + (b - r) / d : 4 + (r - g) / d;
    h /= 6;
    return h < 0 ? h + 1 : h;
  }
  // Regions that share their lit color in nearly every official color are one part. A part is a line (always near
  // black), skin (skin toned in most colors) or neutral (low saturation).
  void findParts(CharMap& m, const std::vector<std::vector<uint32_t>>& lit) {  // lit[region][color]
    const int R = m.regions;
    const size_t C = R ? lit[0].size() : 0;
    std::vector<int> up(R);
    for (int r = 0; r < R; r++) up[r] = r;
    auto root = [&](int r) { while (up[r] != r) r = up[r] = up[up[r]]; return r; };
    for (int a = 0; a < R; a++)
      for (int b = a + 1; b < R; b++) {
        size_t same = 0;
        for (size_t c = 0; c < C; c++) same += dist2(lit[a][c], lit[b][c]) <= 100;
        if (C && same * 100 >= C * 85) up[root(b)] = root(a);
      }
    std::map<int, size_t> at;
    for (int r = 0; r < R; r++) {
      const int g = root(r);
      if (!at.count(g)) { at[g] = m.groups.size(); m.groups.push_back({}); }
      GroupView& gv = m.groups[at[g]];
      gv.regions.push_back(r);
      gv.share += m.share[r];
    }
    for (GroupView& gv : m.groups) {
      size_t dark = 0, skin = 0, grey = 0;
      for (size_t c = 0; c < C; c++) {
        float s, v;
        const float h = hueOf(lit[gv.regions[0]][c], s, v);
        dark += v < 0.13f;
        skin += h >= 0.022f && h <= 0.133f && s >= 0.15f && s <= 0.75f && v >= 0.35f;
        grey += s < 0.18f;
      }
      gv.line = C && dark * 100 >= C * 80;
      gv.skin = !gv.line && C && skin * 100 >= C * 70;
      gv.neutral = !gv.line && !gv.skin && C && grey * 100 >= C * 70;
    }
    std::sort(m.groups.begin(), m.groups.end(), [](const GroupView& a, const GroupView& b) { return a.share > b.share; });
  }
  // prefixes are the colors' file names in dir ("Color01", or "Color01_WEP" for a weapon).
  std::mutex g_pin_m;  // Guards the pinned textures in cache/<CHR>/pinned (see syncPinned). Taken after buildMap's own lock, never before it.
  // own is the slot whose current textures go in (its own map). Every other slot uses its pinned textures (as first
  // read), if kept.
  std::shared_ptr<CharMap> buildMap(std::filesystem::path dir, std::vector<std::string> prefixes, std::string own = {}, const std::string* pieces_kind = nullptr) {
    static std::mutex one;  // One at a time, since a 4K map holds a few hundred MB while it's being made.
    std::lock_guard<std::mutex> only(one);
    std::lock_guard<std::mutex> pins(g_pin_m);  // So the pins don't change underneath, since they're read two or three times.
    auto m = std::make_shared<CharMap>();
    std::vector<uint64_t> h;
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> pairs;  // each color's lit and shadow textures, both read
    Image b0;  // The first color's lit texture, used by the ring growth.
    for (const auto& c : prefixes) {
      Image im[2];
      std::error_code pec;
      const std::filesystem::path at = c != own && std::filesystem::exists(dir / "pinned" / (c + "_BaseMap.png"), pec) &&
                                               std::filesystem::exists(dir / "pinned" / (c + "_SssMap.png"), pec) ? dir / "pinned" : dir;
      const bool got[2] = {decodePng(at / (c + "_BaseMap.png"), im[0]), decodePng(at / (c + "_SssMap.png"), im[1])};
      bool ok = got[0] && got[1];
      for (int t = 0; t < 2; t++) {
        if (!got[t]) continue;  // As before, whatever of the pair could be read goes into the hash.
        if (h.empty()) { m->w = im[t].w; m->h = im[t].h; h.assign(static_cast<size_t>(im[t].w) * im[t].h, 1469598103934665603ull); }
        if (im[t].w != m->w || im[t].h != m->h) { ok = false; continue; }
        for (size_t p = 0; p < h.size(); p++) h[p] = (h[p] ^ rgbAt(im[t], p)) * 1099511628211ull;
      }
      if (ok) {
        pairs.push_back({at / (c + "_BaseMap.png"), at / (c + "_SssMap.png")});
        if (!b0.w) b0 = std::move(im[0]);
      }
    }
    if (h.empty()) return m;
    const size_t N = h.size();
    std::shared_ptr<PieceLabels> pl = pieces_kind ? pieceLabels(dir.filename().string(), *pieces_kind, m->w, m->h) : nullptr;
    if (pl && pl->at.size() != N) pl = nullptr;
    const uint16_t* lab = pl ? pl->at.data() : nullptr;
    if (lab) for (size_t p = 0; p < N; p++) if (lab[p]) h[p] = (h[p] ^ (0x9E3779B97F4A7C15ull * lab[p])) * 1099511628211ull;
    uint64_t unmul = 1099511628211ull;
    for (int i = 0; i < 6; i++) unmul *= 2 - 1099511628211ull * unmul;
    auto byPlain = [&](std::vector<std::pair<uint32_t, uint64_t>>& v) {
      if (!lab) { std::sort(v.begin(), v.end(), std::greater<>()); return; }
      std::unordered_map<uint64_t, std::pair<uint64_t, uint16_t>> was;
      for (const auto& e : v) was[e.second] = {e.second, 0};
      for (size_t p = 0; p < N; p++) {
        if (!lab[p]) continue;
        auto it = was.find(h[p]);
        if (it != was.end()) it->second = {(h[p] * unmul) ^ (0x9E3779B97F4A7C15ull * lab[p]), lab[p]};
      }
      std::sort(v.begin(), v.end(), [&](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first > b.first;
        const auto& x = was[a.second];
        const auto& y = was[b.second];
        return x.first != y.first ? x.first > y.first : x.second > y.second;
      });
    };
    std::vector<std::pair<uint32_t, uint64_t>> big;
    {
      std::unordered_map<uint64_t, uint32_t> count;
      count.reserve(1 << 16);
      for (uint64_t v : h) count[v]++;
      const uint32_t min = (std::max)(64u, static_cast<uint32_t>(N / 2000));  // 0.05% of the texture
      for (const auto& [k, n] : count) if (n >= min) big.push_back({n, k});
    }  // Freed here, since a noisy 4K texture gives millions of entries.
    byPlain(big);
    if (big.size() > 2000) big.resize(2000);
    std::vector<size_t> rep;  // One texel per region, which has the region's exact color in every color.
    {
      std::unordered_map<uint64_t, uint16_t> id;
      for (size_t i = 0; i < big.size(); i++) {
        id[big[i].second] = static_cast<uint16_t>(i);
        m->share.push_back(static_cast<float>(big[i].first) / N);
      }
      m->regions = m->major = static_cast<int>(big.size());
      m->owner.assign(N, 0xFFFF);
      rep.assign(static_cast<size_t>(m->regions), SIZE_MAX);
      for (size_t p = 0; p < N; p++) {
        auto it = id.find(h[p]);
        if (it == id.end()) continue;
        m->owner[p] = it->second;
        if (rep[it->second] == SIZE_MAX) rep[it->second] = p;
      }
    }
    // Texels in no region are shading painted into a part (every texel a slightly different color) and thin lines too
    // small to count. Shading joins the region next to it, ring by ring outward, when it's near that region's color in
    // the first color. It stays only if it's near it, lit and shadow, in every color (shading changes with the region,
    // fabric or line art beside it doesn't). What's left in pieces of 64 texels or more becomes small regions of their
    // own, numbered after the others so their numbers and saves stay.
    const int W = m->w, H = m->h, T2 = 70 * 70;
    auto near4 = [&](size_t p, auto&& fn) {
      const int x = static_cast<int>(p % W), y = static_cast<int>(p / W);
      if (x > 0) fn(p - 1);
      if (x + 1 < W) fn(p + 1);
      if (y > 0) fn(p - W);
      if (y + 1 < H) fn(p + W);
    };
    // One texel of each piece that may become a small region (a piece has the same colors all over).
    std::unordered_map<uint64_t, size_t> piece_rep;
    {
      std::unordered_map<uint64_t, uint32_t> left;
      for (size_t p = 0; p < N; p++) if (m->owner[p] == 0xFFFF) left[h[p]]++;
      for (size_t p = 0; p < N; p++)
        if (m->owner[p] == 0xFFFF && left[h[p]] >= 64) piece_rep.emplace(h[p], p);
    }
    std::vector<uint16_t> cand;
    std::vector<uint8_t> keep;
    if (b0.w == W && b0.h == H && m->regions > 0) {
      std::vector<uint32_t> lit0(static_cast<size_t>(m->regions));
      for (int r = 0; r < m->regions; r++) lit0[r] = rgbAt(b0, rep[r]);
      cand = m->owner;
      std::vector<uint8_t> queued(N, 0);
      std::vector<size_t> ring, next;
      for (size_t p = 0; p < N; p++)
        if (cand[p] != 0xFFFF)
          near4(p, [&](size_t q) { if (cand[q] == 0xFFFF && !queued[q]) { queued[q] = 1; ring.push_back(q); } });
      std::vector<std::pair<size_t, uint16_t>> got;
      while (!ring.empty()) {
        got.clear();
        for (size_t p : ring) {
          const uint32_t c = rgbAt(b0, p);
          int best = T2 + 1;
          uint16_t pick = 0xFFFF;
          near4(p, [&](size_t q) {
            if (cand[q] == 0xFFFF || (lab && lab[q] != lab[p])) return;
            const int d = dist2(c, lit0[cand[q]]);
            if (d < best) { best = d; pick = cand[q]; }
          });
          if (pick != 0xFFFF) got.push_back({p, pick}); else queued[p] = 0;  // Another side may reach it later.
        }
        for (const auto& [p, r] : got) cand[p] = r;
        next.clear();
        for (const auto& [p, r] : got)
          near4(p, [&](size_t q) { if (cand[q] == 0xFFFF && !queued[q]) { queued[q] = 1; next.push_back(q); } });
        ring.swap(next);
      }
      keep.assign(N, 0);
      for (size_t p = 0; p < N; p++) keep[p] = m->owner[p] == 0xFFFF && cand[p] != 0xFFFF;
    }
    b0 = Image{};
    // For every color, check the grown texels (lit and shadow) and read each region's and piece's lit color. For the
    // texels in no region, find which neighbour (right, below) stays close to them in every color (strokes).
    std::vector<size_t> loose;
    for (size_t p = 0; p < N; p++) if (m->owner[p] == 0xFFFF) loose.push_back(p);
    std::vector<uint8_t> close_to(loose.size(), 0);  // Bit 0 is the right neighbour, bit 1 the one below.
    for (size_t i = 0; i < loose.size(); i++) {
      const size_t p = loose[i];
      if (static_cast<int>(p % W) + 1 < W && m->owner[p + 1] == 0xFFFF && (!lab || lab[p] == lab[p + 1])) close_to[i] |= 1;
      if (p + W < N && m->owner[p + W] == 0xFFFF && (!lab || lab[p] == lab[p + W])) close_to[i] |= 2;
    }
    constexpr int kNear2 = 20 * 20;
    std::vector<std::vector<uint32_t>> lit(static_cast<size_t>(m->regions));
    std::unordered_map<uint64_t, std::vector<uint32_t>> piece_lit;
    for (const auto& [fb, fs] : pairs) {
      Image ib, is;
      if (!decodePng(fb, ib) || ib.w != W || ib.h != H) continue;
      const bool sss = decodePng(fs, is) && is.w == W && is.h == H;
      for (int r = 0; r < m->regions; r++) lit[r].push_back(rgbAt(ib, rep[r]));
      for (const auto& [k, p] : piece_rep) piece_lit[k].push_back(rgbAt(ib, p));
      for (size_t i = 0; i < loose.size(); i++) {
        if (!close_to[i]) continue;
        const size_t p = loose[i];
        if ((close_to[i] & 1) && (dist2(rgbAt(ib, p), rgbAt(ib, p + 1)) > kNear2 || (sss && dist2(rgbAt(is, p), rgbAt(is, p + 1)) > kNear2))) close_to[i] &= ~1;
        if ((close_to[i] & 2) && (dist2(rgbAt(ib, p), rgbAt(ib, p + W)) > kNear2 || (sss && dist2(rgbAt(is, p), rgbAt(is, p + W)) > kNear2))) close_to[i] &= ~2;
      }
      if (keep.empty()) continue;
      for (size_t p = 0; p < N; p++) {
        if (!keep[p]) continue;
        const size_t q = rep[cand[p]];
        if (dist2(rgbAt(ib, p), rgbAt(ib, q)) > T2 || (sss && dist2(rgbAt(is, p), rgbAt(is, q)) > T2)) keep[p] = 0;
      }
    }
    for (size_t p = 0; p < keep.size(); p++) if (keep[p]) m->owner[p] = cand[p];
    std::vector<uint16_t>().swap(cand);
    std::vector<uint8_t>().swap(keep);
    {  // The small regions are the pieces still in no region.
      std::unordered_map<uint64_t, uint32_t> left;
      for (size_t p = 0; p < N; p++) if (m->owner[p] == 0xFFFF && piece_rep.count(h[p])) left[h[p]]++;
      std::vector<std::pair<uint32_t, uint64_t>> pieces;
      for (const auto& [k, n] : left) if (n >= 64) pieces.push_back({n, k});
      byPlain(pieces);
      if (pieces.size() > static_cast<size_t>(2000 - m->regions)) pieces.resize(static_cast<size_t>(2000 - m->regions));
      std::unordered_map<uint64_t, uint16_t> sid;
      for (size_t i = 0; i < pieces.size(); i++) {
        sid[pieces[i].second] = static_cast<uint16_t>(m->regions + i);
        m->share.push_back(static_cast<float>(pieces[i].first) / N);
        lit.push_back(piece_lit[pieces[i].second]);
      }
      if (!sid.empty())
        for (size_t p = 0; p < N; p++) {
          if (m->owner[p] != 0xFFFF) continue;
          auto it = sid.find(h[p]);
          if (it != sid.end()) m->owner[p] = it->second;
        }
      m->regions += static_cast<int>(pieces.size());
    }
    m->pieces = m->regions;
    {  // Strokes are what's left in no region, joined where neighbours stay close in every color, 64 texels or more
      std::vector<int32_t> at(N, -1);  // texel -> its index in loose (still in no region)
      for (size_t i = 0; i < loose.size(); i++) if (m->owner[loose[i]] == 0xFFFF) at[loose[i]] = static_cast<int32_t>(i);
      std::vector<int32_t> up(loose.size());
      for (size_t i = 0; i < up.size(); i++) up[i] = static_cast<int32_t>(i);
      auto top = [&](int32_t x) { while (up[x] != x) { up[x] = up[up[x]]; x = up[x]; } return x; };
      for (size_t i = 0; i < loose.size(); i++) {
        if (at[loose[i]] < 0) continue;
        const size_t p = loose[i];
        for (const auto& [bit, q] : {std::pair<int, size_t>{1, p + 1}, std::pair<int, size_t>{2, p + W}}) {
          if (!(close_to[i] & bit) || q >= N || at[q] < 0) continue;
          const int32_t a = top(static_cast<int32_t>(i)), b = top(at[q]);
          if (a != b) up[(std::max)(a, b)] = (std::min)(a, b);  // The lower index leads, so it's the same on every run.
        }
      }
      std::unordered_map<int32_t, uint32_t> size;
      for (size_t i = 0; i < loose.size(); i++) if (at[loose[i]] >= 0) size[top(static_cast<int32_t>(i))]++;
      std::vector<std::pair<uint32_t, int32_t>> strokes;  // (texels, -lead), so biggest first, then by place
      for (const auto& [lead, n] : size) if (n >= 64) strokes.push_back({n, -lead});
      std::sort(strokes.begin(), strokes.end(), std::greater<>());
      if (strokes.size() > static_cast<size_t>(2000 - m->regions)) strokes.resize(static_cast<size_t>(2000 - m->regions));
      std::unordered_map<int32_t, uint16_t> sid;
      std::vector<size_t> srep;
      for (size_t i = 0; i < strokes.size(); i++) {
        sid[-strokes[i].second] = static_cast<uint16_t>(m->regions + i);
        m->share.push_back(static_cast<float>(strokes[i].first) / N);
        srep.push_back(loose[static_cast<size_t>(-strokes[i].second)]);  // Its lead texel, the first one in it.
      }
      if (!sid.empty()) {
        for (size_t i = 0; i < loose.size(); i++) {
          if (at[loose[i]] < 0) continue;
          auto it = sid.find(top(static_cast<int32_t>(i)));
          if (it != sid.end()) m->owner[loose[i]] = it->second;
        }
        const size_t first = lit.size();
        lit.resize(first + srep.size());
        for (const auto& [fb, fs] : pairs) {  // Their colors take one more look at each color's lit texture.
          Image ib;
          if (!decodePng(fb, ib) || ib.w != W || ib.h != H) continue;
          for (size_t i = 0; i < srep.size(); i++) lit[first + i].push_back(rgbAt(ib, srep[i]));
        }
        for (size_t i = first; i < lit.size(); i++) if (lit[i].size() != (lit.empty() ? 0 : lit.front().size())) lit[i].assign(lit.front().size(), 0);
        m->regions += static_cast<int>(srep.size());
      }
    }
    findParts(*m, lit);
    if (lab) {
      m->piece.assign(static_cast<size_t>(m->regions), 0);
      for (size_t p = 0; p < N; p++) if (m->owner[p] != 0xFFFF) m->piece[m->owner[p]] = lab[p];
      m->piece_names = pl->names;
    }
    return m;
  }

  // Reads a map file (MAP3, the colors' list then the map) whole and checks it, or returns nothing. The list comes
  // back as the map's prefixes. With want_* set, only a map of that size and big-region count is accepted (the rest
  // isn't read).
  std::shared_ptr<CharMap> readMapFile(const std::filesystem::path& file, int want_w = 0, int want_h = 0, int want_major = -1) {
    std::ifstream f(file, std::ios::binary);
    auto rd = [&](void* d, size_t n) { return static_cast<bool>(f.read(static_cast<char*>(d), static_cast<std::streamsize>(n))); };
    uint32_t magic = 0, siglen = 0;
    if (f && rd(&magic, 4) && magic == 0x3350414D /* "MAP3" */ && rd(&siglen, 4) && siglen < 1 << 16) {
      std::string s2(siglen, '\0');
      auto m = std::make_shared<CharMap>();
      uint32_t ng = 0;
      if (rd(s2.data(), siglen) && rd(&m->w, 4) && rd(&m->h, 4) && rd(&m->regions, 4) && rd(&m->major, 4) && rd(&m->pieces, 4) && m->w > 0 && m->h > 0 &&
          m->w <= 8192 && m->h <= 8192 && m->regions >= 0 && m->regions <= 2000 && m->major >= 0 && m->major <= m->pieces && m->pieces <= m->regions &&
          (!want_w || (m->w == want_w && m->h == want_h)) && (want_major < 0 || m->major == want_major)) {
        m->share.resize(static_cast<size_t>(m->regions));
        m->owner.resize(static_cast<size_t>(m->w) * m->h);
        bool ok = rd(m->share.data(), m->share.size() * 4) && rd(m->owner.data(), m->owner.size() * 2) && rd(&ng, 4) && ng <= 2000;
        for (uint32_t g = 0; ok && g < ng; g++) {
          GroupView gv;
          uint32_t nr = 0;
          uint8_t flags = 0;
          ok = rd(&nr, 4) && nr <= 2000;
          if (ok) { gv.regions.resize(nr); ok = rd(gv.regions.data(), nr * sizeof(int)) && rd(&gv.share, 4) && rd(&flags, 1); }
          gv.line = flags & 1; gv.skin = flags & 2; gv.neutral = flags & 4;
          if (ok) m->groups.push_back(std::move(gv));
        }
        // A bad file is never trusted and gets rebuilt, so every region number has to be within the map.
        for (uint16_t o : m->owner) ok = ok && (o == 0xFFFF || o < m->regions);
        for (float sh : m->share) ok = ok && std::isfinite(sh) && sh >= 0.0f && sh <= 1.0f;
        for (const GroupView& gv : m->groups) {
          ok = ok && !gv.regions.empty() && std::isfinite(gv.share);
          for (int r : gv.regions) ok = ok && r >= 0 && r < m->regions;
        }
        if (ok) {
          std::stringstream ss(s2);
          for (std::string c; std::getline(ss, c, ';');) m->prefixes.push_back(c);
          uint32_t pmagic = 0, slen = 0, names = 0, count = 0;
          if (rd(&pmagic, 4) && pmagic == 0x31534350 && rd(&slen, 4) && slen < 256) {
            std::string st(slen, '\0');
            std::vector<std::string> nm;
            std::vector<uint16_t> pc;
            bool pok = rd(st.data(), slen) && rd(&names, 4) && names <= 4096;
            for (uint32_t i = 0; pok && i < names; i++) {
              uint16_t n = 0;
              pok = rd(&n, 2) && n < 256;
              if (pok) { nm.emplace_back(n, '\0'); pok = rd(nm.back().data(), n); }
            }
            pok = pok && rd(&count, 4) && (count == 0 || count == static_cast<uint32_t>(m->regions));
            if (pok && count) { pc.resize(count); pok = rd(pc.data(), static_cast<size_t>(count) * 2); }
            for (uint16_t v : pc) pok = pok && v < names;
            if (pok) { m->piece_stamp = st; m->piece = std::move(pc); if (count) m->piece_names = std::move(nm); }
          }
          return m;
        }
      }
    }
    return nullptr;
  }
  bool writeMapFile(const std::filesystem::path& file, const CharMap& m) {  // Written beside it, then renamed, so it's whole or not there at all.
    std::string sig;
    for (const auto& p : m.prefixes) sig += p + ";";
    static std::atomic<int> n{0};
    std::filesystem::path tmp = file;
    tmp += "." + std::to_string(GetCurrentThreadId()) + "_" + std::to_string(n++);
    bool ok;
    {
      std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
      auto wr = [&](const void* d, size_t n) { f.write(static_cast<const char*>(d), static_cast<std::streamsize>(n)); };
      const uint32_t magic = 0x3350414D, siglen = static_cast<uint32_t>(sig.size()), ng = static_cast<uint32_t>(m.groups.size());
      wr(&magic, 4); wr(&siglen, 4); wr(sig.data(), sig.size());
      wr(&m.w, 4); wr(&m.h, 4); wr(&m.regions, 4); wr(&m.major, 4); wr(&m.pieces, 4);
      wr(m.share.data(), m.share.size() * 4); wr(m.owner.data(), m.owner.size() * 2); wr(&ng, 4);
      for (const GroupView& gv : m.groups) {
        const uint32_t nr = static_cast<uint32_t>(gv.regions.size());
        const uint8_t flags = (gv.line ? 1 : 0) | (gv.skin ? 2 : 0) | (gv.neutral ? 4 : 0);
        wr(&nr, 4); wr(gv.regions.data(), nr * sizeof(int)); wr(&gv.share, 4); wr(&flags, 1);
      }
      if (!m.piece_stamp.empty()) {
        const bool has = !m.piece.empty() && m.piece.size() == static_cast<size_t>(m.regions);
        const uint32_t pmagic = 0x31534350, slen = static_cast<uint32_t>(m.piece_stamp.size()), names = has ? static_cast<uint32_t>(m.piece_names.size()) : 0,
                       count = has ? static_cast<uint32_t>(m.piece.size()) : 0;
        wr(&pmagic, 4); wr(&slen, 4); wr(m.piece_stamp.data(), slen); wr(&names, 4);
        for (uint32_t i = 0; i < names; i++) {
          const uint16_t n = static_cast<uint16_t>((std::min)(m.piece_names[i].size(), static_cast<size_t>(255)));
          wr(&n, 2); wr(m.piece_names[i].data(), n);
        }
        wr(&count, 4);
        if (count) wr(m.piece.data(), static_cast<size_t>(count) * 2);
      }
      f.flush();
      ok = f.good();
    }
    std::error_code ec;
    if (ok) std::filesystem::rename(tmp, file, ec);
    if (!ok || ec) { std::filesystem::remove(tmp, ec); return false; }
    return true;
  }
  void archiveMap(const std::filesystem::path& dir, const std::string& kind, const CharMap& m);
  // The colors read for a character's part in training (colors_<kind>.txt, written when the reading is done). Only a
  // complete set may stand in for reading them again. whole means every color listed is there with both textures.
  std::vector<std::string> cachedPrefixesIn(const std::filesystem::path& dir, const std::string& kind, bool* whole = nullptr) {
    std::vector<std::string> out;
    std::ifstream f(dir / ("colors_" + kind + ".txt"));
    if (whole) *whole = static_cast<bool>(f);
    std::string line;
    std::error_code ec;
    while (std::getline(f, line)) {
      const bool name_ok = line.size() >= 7 && line.compare(0, 5, "Color") == 0 && std::isdigit(static_cast<unsigned char>(line[5])) &&
                           std::isdigit(static_cast<unsigned char>(line[6])) &&
                           std::all_of(line.begin(), line.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
      if (name_ok && std::filesystem::exists(dir / (line + "_BaseMap.png"), ec)) out.push_back(line);
      if (whole && (!name_ok || !std::filesystem::exists(dir / (line + "_BaseMap.png"), ec) || !std::filesystem::exists(dir / (line + "_SssMap.png"), ec))) *whole = false;
    }
    return out;
  }
  std::vector<std::string> cachedPrefixes(const std::string& chr, const std::string& kind) { return cachedPrefixesIn(g_dir / "cache" / chr, kind); }
  // The same, kept while colors_<KIND>.txt is unchanged. Runs on the game thread, where the editor asks every frame.
  const std::vector<std::string>& cachedPrefixesNow(const std::string& chr, const std::string& kind) {
    static std::map<std::string, std::pair<std::filesystem::file_time_type, std::vector<std::string>>> memo;
    std::error_code ec;
    const auto when = std::filesystem::last_write_time(g_dir / "cache" / chr / ("colors_" + kind + ".txt"), ec);
    auto& m = memo[chr + "/" + kind];
    if (ec || m.first != when || m.second.empty()) m = {ec ? std::filesystem::file_time_type{} : when, cachedPrefixes(chr, kind)};
    return m.second;
  }

  struct RegionFix { uint32_t at = 0; uint16_t orig = 0xFFFF, now = 0xFFFF; };
  static_assert(sizeof(RegionFix) == 8);
  constexpr uint16_t kHeldOut = 0xFFFE;
  constexpr uint32_t kFixMagic = 0x31584652;
  constexpr size_t kFixMax = 3000000;
  std::mutex g_fix_m;
  std::set<std::string> g_fix_changed;
  std::set<std::string> g_fix_stale_said;
  std::string g_fix_note;
  uint64_t fixStamp(const CharMap& m) {
    uint64_t h = 1469598103934665603ull;
    for (uint64_t v : {static_cast<uint64_t>(m.w), static_cast<uint64_t>(m.h), static_cast<uint64_t>(m.regions), static_cast<uint64_t>(m.major), static_cast<uint64_t>(m.pieces)})
      h = (h ^ v) * 1099511628211ull;
    for (float sh : m.share) h = (h ^ static_cast<uint64_t>(std::llround(sh * 1e7))) * 1099511628211ull;
    return h;
  }
  std::filesystem::path fixesFile(const std::string& chr, const std::string& kind, const std::string& own) {
    return mod_projects::colors(g_dir) / chr / ("regions_" + kind + (own.empty() ? std::string() : "_" + own) + ".bin");
  }
  bool readFixes(const std::filesystem::path& file, const CharMap& m, std::vector<RegionFix>& out) {
    out.clear();
    std::ifstream f(file, std::ios::binary);
    uint32_t magic = 0, n = 0;
    uint64_t stamp = 0;
    if (!f || !f.read(reinterpret_cast<char*>(&magic), 4) || magic != kFixMagic || !f.read(reinterpret_cast<char*>(&stamp), 8) || stamp != fixStamp(m) ||
        !f.read(reinterpret_cast<char*>(&n), 4) || n > kFixMax)
      return false;
    out.resize(n);
    if (n && !f.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(n * sizeof(RegionFix)))) { out.clear(); return false; }
    return true;
  }
  bool writeFixes(const std::filesystem::path& file, const CharMap& m, const std::vector<RegionFix>& fx) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::filesystem::path tmp = file;
    tmp += ".new";
    bool ok;
    {
      std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
      const uint32_t n = static_cast<uint32_t>(fx.size());
      const uint64_t stamp = fixStamp(m);
      f.write(reinterpret_cast<const char*>(&kFixMagic), 4);
      f.write(reinterpret_cast<const char*>(&stamp), 8);
      f.write(reinterpret_cast<const char*>(&n), 4);
      if (n) f.write(reinterpret_cast<const char*>(fx.data()), static_cast<std::streamsize>(n * sizeof(RegionFix)));
      f.flush();
      ok = f.good();
    }
    if (ok) { std::filesystem::rename(tmp, file, ec); ok = !ec; }
    if (!ok) std::filesystem::remove(tmp, ec);
    return ok;
  }
  void putFixes(CharMap& m, const std::vector<RegionFix>& fx) {
    const size_t N = m.owner.size();
    for (const RegionFix& x : fx) {
      if (x.at >= N || m.owner[x.at] != x.orig || (x.now != kHeldOut && x.now >= m.regions)) continue;
      m.owner[x.at] = x.now == kHeldOut ? static_cast<uint16_t>(0xFFFF) : x.now;
      if (x.now == kHeldOut) m.held.push_back(x.at);
    }
    std::sort(m.held.begin(), m.held.end());
  }
  std::filesystem::path carriedFile(const std::filesystem::path& file) { std::filesystem::path p = file; p += ".carried"; return p; }
  bool carryFixes(const std::filesystem::path& dir, const std::string& kind, const std::filesystem::path& file, const CharMap& m, std::vector<RegionFix>& out, bool& kept) {
    out.clear();
    kept = false;
    std::vector<RegionFix> old;
    uint64_t stamp = 0;
    {
      std::ifstream f(file, std::ios::binary);
      uint32_t magic = 0, n = 0;
      if (!f || !f.read(reinterpret_cast<char*>(&magic), 4) || magic != kFixMagic || !f.read(reinterpret_cast<char*>(&stamp), 8) || stamp == fixStamp(m) ||
          !f.read(reinterpret_cast<char*>(&n), 4) || n == 0 || n > kFixMax)
        return false;
      old.resize(n);
      if (!f.read(reinterpret_cast<char*>(old.data()), static_cast<std::streamsize>(n * sizeof(RegionFix)))) return false;
    }
    std::error_code ec;
    const std::string pre = "map_" + kind + "_";
    const uint64_t now_stamp = fixStamp(m);
    std::shared_ptr<CharMap> om;
    for (const auto& e : std::filesystem::directory_iterator(dir / "maps_old", ec)) {
      if (kept && om) break;
      const std::string nm = e.path().filename().string();
      if (nm.size() <= pre.size() + 4 || nm.rfind(pre, 0) != 0 || nm.compare(nm.size() - 4, 4, ".bin") != 0 ||
          !std::all_of(nm.begin() + static_cast<std::ptrdiff_t>(pre.size()), nm.end() - 4, [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
        continue;
      auto c = readMapFile(e.path(), m.w, m.h);
      if (!c || c->owner.size() != m.owner.size()) continue;
      const uint64_t s = fixStamp(*c);
      if (s == now_stamp) kept = true;
      if (s == stamp && !om) om = c;
    }
    if (!kept || !om) return false;
    std::set<uint16_t> want;
    for (const RegionFix& x : old) if (x.now != kHeldOut) want.insert(x.now);
    std::map<uint16_t, std::map<uint16_t, uint32_t>> votes;
    for (size_t i = 0; i < m.owner.size(); i++) {
      const uint16_t o = om->owner[i];
      if (m.owner[i] != 0xFFFF && want.count(o)) votes[o][m.owner[i]]++;
    }
    std::map<uint16_t, uint16_t> to;
    for (const auto& [o, c] : votes) {
      uint16_t best = 0xFFFF;
      uint32_t most = 0, all = 0;
      for (const auto& [r, k] : c) { all += k; if (k > most) { most = k; best = r; } }
      if (best != 0xFFFF && most * 2 >= all) to[o] = best;
    }
    if (to.size() * 2 < want.size()) return false;
    for (const RegionFix& x : old) {
      if (x.at >= m.owner.size()) continue;
      const uint16_t orig = m.owner[x.at];
      uint16_t now = kHeldOut;
      if (x.now != kHeldOut) {
        const auto t = to.find(x.now);
        if (t == to.end()) continue;
        now = t->second;
      } else if (orig == 0xFFFF) {
        continue;
      }
      if (now == orig || (now != kHeldOut && now >= m.regions)) continue;
      out.push_back({x.at, orig, now});
    }
    return true;
  }
  void withFixes(const std::filesystem::path& dir, const std::string& kind, const std::string& own, CharMap& m, bool may_carry = true) {
    try {
      const std::string chr = dir.filename().string();
      std::vector<RegionFix> fx;
      const bool main_ok = readFixes(fixesFile(chr, kind, own), m, fx);
      bool got = main_ok && !fx.empty();
      if (got) putFixes(m, fx);
      bool carried = false;
      if (!main_ok) {
        const std::filesystem::path file = fixesFile(chr, kind, own), side = carriedFile(file);
        std::vector<RegionFix> moved;
        if (readFixes(side, m, moved)) {
          carried = true;
          if (!moved.empty()) { putFixes(m, moved); got = true; }
        } else {
          bool kept = false;
          size_t had = 0;
          {
            std::ifstream f(file, std::ios::binary);
            uint32_t magic = 0, n = 0;
            uint64_t s = 0;
            if (f && f.read(reinterpret_cast<char*>(&magic), 4) && f.read(reinterpret_cast<char*>(&s), 8) && f.read(reinterpret_cast<char*>(&n), 4)) had = n;
          }
          if (may_carry && carryFixes(dir, kind, file, m, moved, kept) && writeFixes(side, m, moved)) {
            carried = true;
            if (!moved.empty()) { putFixes(m, moved); got = true; }
            COMBO_LOG("color editor: " + chr + "/" + kind + ": " + std::to_string(moved.size()) + " of " + std::to_string(had) + " region moves carried onto the new map of its regions, kept in " +
                      side.filename().string() + " (" + file.filename().string() + " itself is left as it was)");
            if (moved.size() < had) {
              std::lock_guard<std::mutex> lk(g_fix_m);
              g_fix_note = std::to_string(moved.size()) + " of the " + std::to_string(had) + " region moves on " + chr + " " + kind +
                           " found a place on its new map of regions. The others are kept in " + file.filename().string() + ".";
            }
          }
        }
      }
      bool stale = false;
      if (!got && !carried) {
        std::ifstream f(fixesFile(chr, kind, own), std::ios::binary);
        uint32_t magic = 0;
        uint64_t stamp = 0;
        stale = f && f.read(reinterpret_cast<char*>(&magic), 4) && magic == kFixMagic && f.read(reinterpret_cast<char*>(&stamp), 8) && stamp != fixStamp(m);
      }
      const std::string key = chr + "/" + kind + "/" + (own.empty() ? std::string("P") : own);
      std::lock_guard<std::mutex> lk(g_fix_m);
      if (got) g_fix_changed.insert(key); else g_fix_changed.erase(key);
      if (stale && g_fix_stale_said.insert(key).second) {
        g_fix_note = "The region moves saved for " + chr + " " + kind + " were made on an earlier map of its regions, so they aren't applied (the file is kept).";
        COMBO_LOG("color editor: " + key + ": the saved region moves are for an earlier map of the regions, not applied (" + fixesFile(chr, kind, own).filename().string() + " kept)");
      }
    } catch (...) {
    }
  }
  // The map is saved next to the colors it came from (map_<kind>.bin), with the list of those colors, and built
  // again only if the list differs. Saves decoding every color's textures each session.
  // own picks a slot's own map (own/map_<prefix>.bin, made again when the slot's textures are newer than it).
  std::shared_ptr<CharMap> mapFor(std::filesystem::path dir, std::string kind, std::vector<std::string> prefixes, std::string own = {}) {
    const auto file = own.empty() ? dir / ("map_" + kind + ".bin") : dir / "own" / ("map_" + own + ".bin");
    const std::string want = pieceStamp(dir.filename().string(), kind);
    auto old = readMapFile(file);
    const std::string have = old ? old->piece_stamp : std::string();
    const bool pieces_fresh = have == want || (have.empty() && want == "pieces none");
    std::error_code ec;
    bool fresh = own.empty() || (old && std::filesystem::last_write_time(file, ec) >= std::filesystem::last_write_time(dir / (own + "_BaseMap.png"), ec) &&
                                 std::filesystem::last_write_time(file, ec) >= std::filesystem::last_write_time(dir / (own + "_SssMap.png"), ec) && !ec);
    if (fresh && !own.empty())
      for (const std::string& c : prefixes)
        for (const char* m : {"_BaseMap.png", "_SssMap.png"}) {
          std::error_code pe;
          const auto pin = dir / "pinned" / (c + m);
          if (c != own && std::filesystem::exists(pin, pe) && std::filesystem::last_write_time(pin, pe) > std::filesystem::last_write_time(file, pe) && !pe) fresh = false;
        }
    if (old && old->prefixes == prefixes && fresh && pieces_fresh) { archiveMap(dir, kind, *old); return old; }  // Kept too, so a save made on it can move onto another.
    auto m = buildMap(dir, prefixes, own, want == "pieces none" ? nullptr : &kind);
    if (m) { m->prefixes = prefixes; m->piece_stamp = want; }
    bool whole = false;
    const bool all = cachedPrefixesIn(dir, kind, &whole) == prefixes && whole;  // A map of only some of the colors never replaces the file.
    if (m && m->regions > 0 && all) {
      if (old) archiveMap(dir, kind, *old);  // Keep the map it replaces, so saves made on it can still be moved.
      else if (!m->piece.empty()) {
        auto plain = buildMap(dir, prefixes, own);
        if (plain && plain->regions > 0) { plain->prefixes = prefixes; archiveMap(dir, kind, *plain); }
      }
      std::filesystem::create_directories(file.parent_path(), ec);
      if (writeMapFile(file, *m)) {
        if (!m->piece.empty()) {
          std::string l;
          for (size_t i = 1; i < m->piece_names.size(); i++) l += " " + m->piece_names[i];
          COMBO_LOG("color editor: " + dir.filename().string() + "/" + kind + ": regions cut by model piece (" + std::to_string(m->regions) + " regions, " + std::to_string(m->major) + " big):" + l);
        }
      }
      archiveMap(dir, kind, *m);
    }
    return m;
  }

  // ---- the worn color, ready to edit (worker) ----------------------------------------
  struct Worn {
    Image base, sss;
    std::vector<uint16_t> owner;         // The map's owners, plus edge pixels next to a region in its color
    std::vector<uint32_t> lit, shadow;   // The worn color's own, per region
    std::vector<uint32_t> texels;
  };
  void wornColors(Worn& w, const CharMap& map) {
    const int R = map.regions;
    const size_t N = map.owner.size();
    std::vector<std::unordered_map<uint32_t, uint32_t>> lc(R), sc(R);
    for (size_t p = 0; p < N; p += 3) {
      const uint16_t r = map.owner[p];
      if (r == 0xFFFF) continue;
      lc[r][rgbAt(w.base, p)]++;
      sc[r][rgbAt(w.sss, p)]++;
    }
    auto mode = [](const std::unordered_map<uint32_t, uint32_t>& m) {
      uint32_t best = 0, n = 0;
      for (const auto& [k, v] : m) if (v > n) { n = v; best = k; }
      return best;
    };
    w.lit.resize(R); w.shadow.resize(R);
    for (int r = 0; r < R; r++) { w.lit[r] = mode(lc[r]); w.shadow[r] = mode(sc[r]); }
  }
  void growEdges(Worn& w, const CharMap& map) {
    w.owner = map.owner;
    const int W = map.w, H = map.h;
    std::vector<uint8_t> held;
    if (!map.held.empty()) {
      held.assign(w.owner.size(), 0);
      for (uint32_t p : map.held) if (p < held.size()) held[p] = 1;
    }
    for (int pass = 0; pass < 3; pass++) {
      std::vector<uint16_t> next = w.owner;
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
          const size_t p = static_cast<size_t>(y) * W + x;
          if (w.owner[p] != 0xFFFF || (!held.empty() && held[p])) continue;
          const uint32_t c = rgbAt(w.base, p);
          int best = 70 * 70 + 1;
          for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
            const int nx = x + dx, ny = y + dy;
            if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
            const uint16_t r = w.owner[static_cast<size_t>(ny) * W + nx];
            if (r == 0xFFFF) continue;
            const int d = dist2(c, w.lit[r]);
            if (d < best) { best = d; next[p] = r; }
          }
        }
      w.owner.swap(next);
    }
    w.texels.assign(static_cast<size_t>((std::max)(0, map.regions)), 0);
    for (uint16_t r : w.owner) if (r < w.texels.size()) w.texels[r]++;
  }
  std::shared_ptr<Worn> prepareWorn(std::shared_ptr<CharMap> map, std::filesystem::path base, std::filesystem::path sss) {
    auto w = std::make_shared<Worn>();
    if (!decodePng(base, w->base) || !decodePng(sss, w->sss)) return nullptr;
    if (w->base.w != map->w || w->base.h != map->h || w->sss.w != map->w || w->sss.h != map->h) return nullptr;
    wornColors(*w, *map);
    growEdges(*w, *map);
    return w;
  }

  std::shared_ptr<Worn> reownWorn(std::shared_ptr<Worn> old, std::shared_ptr<CharMap> map) {
    if (!old || !map || old->base.w != map->w || old->base.h != map->h || old->sss.w != map->w || old->sss.h != map->h) return nullptr;
    auto w = std::make_shared<Worn>();
    w->base = old->base;
    w->sss = old->sss;
    wornColors(*w, *map);
    growEdges(*w, *map);
    return w;
  }
