namespace {
  bool sameFile(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code ec;
    if (std::filesystem::file_size(a, ec) != std::filesystem::file_size(b, ec) || ec) return false;
    std::ifstream x(a, std::ios::binary), y(b, std::ios::binary);
    return x && y && std::equal(std::istreambuf_iterator<char>(x), std::istreambuf_iterator<char>(), std::istreambuf_iterator<char>(y), std::istreambuf_iterator<char>());
  }
  // Moves what's in from into to, folder by folder. Returns how many entries were left behind (in use, or a
  // different file already there); from is removed when nothing is.
  int mergeInto(const std::filesystem::path& from, const std::filesystem::path& to, int& moved) {
    int left = 0;
    std::error_code ec;
    if (std::filesystem::equivalent(from, to, ec)) return 1;  // (one folder by two names: nothing to move)
    std::filesystem::create_directories(to, ec);
    for (const auto& e : listDir(from)) {
      std::error_code mec;
      const auto dst = to / e.path().filename();
      const auto type = e.symlink_status(mec).type();
      if (type != std::filesystem::file_type::directory && type != std::filesystem::file_type::regular) { left++; continue; }  // Links and junctions stay as they are
      if (std::filesystem::exists(dst, mec)) {
        if (std::filesystem::equivalent(e.path(), dst, mec) || mec) { left++; continue; }  // (the same file by two names is never "a copy")
        if (e.is_directory(mec) && std::filesystem::is_directory(dst, mec)) left += mergeInto(e.path(), dst, moved);
        else if (!e.is_directory(mec) && sameFile(e.path(), dst)) { std::filesystem::remove(e.path(), mec); left += mec ? 1 : 0; }
        else left++;
        continue;
      }
      std::filesystem::rename(e.path(), dst, mec);
      if (mec) left++; else moved++;
    }
    if (!left) std::filesystem::remove(from, ec);  // (only removes it if it's empty; a skipped non-ASCII name keeps it)
    return left;
  }

  // ---- Mesh mods. The four files above are made from the game's own meshes. When a fighter wears a mesh from a mod
  // pak, the files are made again from the mod's mesh (only its entries change) into cache/<CHR>/mods/<hash>/, and read
  // from there. The parts a modded mesh's slots wear come from the materials the game put on them, so a mod's own
  // slot names work; the shipped table's names only fill in a slot whose material wears no part.
  struct MeshModSlot { int index = 0; std::string material; std::vector<std::string> kinds; };
  struct MeshModPkg {
    std::string pkg, file, pak, skin;
    std::vector<uint8_t> ua, ue;
    std::vector<MeshModSlot> slots;
  };
  struct MeshModBuilt {
    std::filesystem::path uv, atlas, pick, slots;
    std::set<std::string> decoded;
    std::vector<std::string> log;
    long long ms = 0;
    bool reused = false;
  };
  struct MeshModState {
    std::map<std::string, bool> modded;
    std::map<std::string, std::shared_ptr<MeshModPkg>> pkgs;
    std::set<std::string> decoded;
    std::string sig, job_sig;
    std::future<MeshModBuilt> job;
    std::filesystem::path uv, atlas, pick, slots;
    Clock::time_point checked;
    size_t told = 0;
  };
  std::map<std::string, MeshModState> g_mesh_mods;

  std::filesystem::path meshFile(const std::string& chr, MeshFile which) {
    auto it = g_mesh_mods.find(chr);
    if (it != g_mesh_mods.end()) {
      const MeshModState& s = it->second;
      const std::filesystem::path& p = which == kMeshUv ? s.uv : which == kMeshAtlas ? s.atlas : which == kMeshPick ? s.pick : s.slots;
      if (!p.empty()) return p;
    }
    switch (which) {
      case kMeshUv: return g_dir / "cache" / chr / "uv.bin";
      case kMeshAtlas: return g_dir / "atlas" / (chr + ".bin");
      case kMeshPick: return pickFile(chr);
      default: return g_dir / "atlas" / (chr + "_slots.txt");
    }
  }
  bool wearsModdedMesh(const Target& t) {
    auto it = g_mesh_mods.find(t.chr);
    if (it == g_mesh_mods.end() || it->second.atlas.empty() || it->second.decoded.empty()) return false;
    for (UObject* c : liveComps(t))
      if (UObject* m = meshOf(shownComp(c)); m && it->second.decoded.count(packageOf(m))) return true;
    return false;
  }
  uint64_t fnv(uint64_t h, const void* d, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(d);
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
  }
  uint64_t fnv(uint64_t h, const std::string& s) { const uint64_t n = s.size(); h = fnv(h, &n, 8); return fnv(h, s.data(), s.size()); }
  std::string hex16(uint64_t h) { char b[17]; std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(h)); return b; }
  bool writeWhole(const std::filesystem::path& f, const std::string& data) {
    std::error_code ec;
    std::filesystem::create_directories(f.parent_path(), ec);
    std::filesystem::path tmp = f;
    tmp += ".tmp";
    {
      std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
      o.write(data.data(), static_cast<std::streamsize>(data.size()));
      o.flush();
      o.close();
      if (o.fail()) { std::filesystem::remove(tmp, ec); return false; }
    }
    std::filesystem::rename(tmp, f, ec);
    return !ec;
  }
  std::string fileText(const std::filesystem::path& f) {
    const std::vector<uint8_t> b = readBytes(f);
    return std::string(b.begin(), b.end());
  }
  MeshModBuilt buildMeshMod(std::string chr, std::filesystem::path dir_root, std::array<std::filesystem::path, 4> shipped, std::vector<std::shared_ptr<MeshModPkg>> pkgs) {
    const auto t0 = Clock::now();
    MeshModBuilt out;
    std::array<std::string, 4> ship;
    for (int i = 0; i < 4; i++) ship[static_cast<size_t>(i)] = fileText(shipped[static_cast<size_t>(i)]);
    uint64_t hm = 1469598103934665603ull, hk = hm;
    hm = fnv(hm, std::string("mesh mods 1"));
    for (const std::string& s : ship) hm = fnv(hm, s);
    for (const auto& p : pkgs) {
      hm = fnv(hm, p->pkg);
      hm = fnv(hm, p->ua.data(), p->ua.size());
      hm = fnv(hm, p->ue.data(), p->ue.size());
      hk = fnv(hk, p->pkg);
      for (const MeshModSlot& s : p->slots) {
        hk = fnv(hk, std::to_string(s.index));
        for (const std::string& k : s.kinds) hk = fnv(hk, k);
      }
    }
    const std::filesystem::path dir = dir_root / hex16(hm);
    out.uv = dir / "uv.bin";
    out.atlas = dir / "atlas.bin";
    out.pick = dir / ("pick_" + hex16(hk) + ".bin");
    out.slots = dir / ("slots_" + hex16(hk) + ".txt");
    const std::filesystem::path decoded_file = dir / "decoded.txt";
    std::error_code ec;
    if (std::filesystem::exists(out.uv, ec) && std::filesystem::exists(out.atlas, ec) && std::filesystem::exists(out.pick, ec) && std::filesystem::exists(out.slots, ec) &&
        std::filesystem::exists(decoded_file, ec)) {
      std::istringstream in(fileText(decoded_file));
      std::string line;
      while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        for (const auto& p : pkgs) if (p->pkg == line) out.decoded.insert(line);
      }
      out.reused = true;
      out.ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
      return out;
    }
    std::vector<mesh_data::Entry> ship_uv, ship_atlas, ship_pick;
    mesh_data::entries(mesh_data::Kind::Uv, ship[0], ship_uv);
    mesh_data::entries(mesh_data::Kind::Atlas, ship[1], ship_atlas);
    mesh_data::entries(mesh_data::Kind::Pick, ship[2], ship_pick);
    std::vector<std::string> ship_rows;
    {
      std::istringstream in(ship[3]);
      std::string line;
      while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) ship_rows.push_back(line);
      }
    }
    std::vector<mesh_data::Entry> own_uv, own_atlas, own_pick;
    std::vector<std::string> drop_uv, drop_atlas, drop_pick, drop_rows, rows;
    for (const auto& p : pkgs) {
      mesh_read::Mesh m;
      std::string err;
      if (!mesh_read::read(p->ua.data(), p->ua.size(), p->ue.data(), p->ue.size(), m, err)) {
        out.log.push_back(p->pkg + " (" + p->pak + ") can't be read: " + err + "; the game's own files are used for it");
        continue;
      }
      out.decoded.insert(p->pkg);
      const std::string file_l = lowered(p->file), mesh_l = lowered(m.name);
      std::string uv_name = m.name;
      for (const auto& e : ship_uv) if (lowered(e.name) == mesh_l) uv_name = e.name;
      if (file_l != mesh_l) {
        if (p->skin.empty()) { drop_uv.push_back(file_l); drop_atlas.push_back(file_l); drop_rows.push_back(file_l); }
        drop_pick.push_back(file_l + p->skin);
      }
      const std::string pick_name = lowered(m.name) + p->skin;
      std::vector<std::pair<std::string, std::string>> ship_kinds;
      for (const auto& e : ship_pick) if (e.name == pick_name) ship_kinds = mesh_data::pickSlotKinds(e.bytes);
      std::map<std::string, std::vector<std::string>> kinds;
      int by_material = 0, by_name = 0, none = 0;
      for (size_t i = 0; i < m.slots.size(); i++) {
        const std::string& sn = m.slots[i].slot;
        const std::string& mn = m.slots[i].material;
        auto named = [&](const std::string& x) { return x == sn || x == mn; };
        std::vector<std::string> ks;
        std::string from = "none";
        for (const MeshModSlot& s : p->slots)
          if (s.index == static_cast<int>(i))
            for (const std::string& k : s.kinds) if (std::find(ks.begin(), ks.end(), k) == ks.end()) ks.push_back(k);
        if (!ks.empty()) { from = "its material"; by_material++; }
        else {
          for (const auto& [s, k] : ship_kinds) if (named(s) && std::find(ks.begin(), ks.end(), k) == ks.end()) ks.push_back(k);
          if (p->skin.empty())
            for (const std::string& r : ship_rows) {
              const size_t a = r.find('\t'), b = a == std::string::npos ? a : r.find('\t', a + 1);
              if (b == std::string::npos || r.compare(a + 1, b - a - 1, mesh_l) != 0 || !named(r.substr(b + 1))) continue;
              const std::string k = r.substr(0, a);
              if (std::find(ks.begin(), ks.end(), k) == ks.end()) ks.push_back(k);
            }
          if (!ks.empty()) { from = "the shipped table's slot name"; by_name++; } else none++;
        }
        std::string mat;
        for (const MeshModSlot& s : p->slots) if (s.index == static_cast<int>(i)) { mat = s.material; break; }
        std::string kl;
        for (const std::string& k : ks) kl += (kl.empty() ? "" : ", ") + k;
        out.log.push_back(p->pkg + " slot " + std::to_string(i) + " " + sn + ": material " + (mat.empty() ? std::string("not seen") : mat) + ", part " +
                          (kl.empty() ? std::string("none") : kl + " (from " + from + ")"));
        auto& dst = kinds[mn];
        for (const std::string& k : ks) if (std::find(dst.begin(), dst.end(), k) == dst.end()) dst.push_back(k);
        if (p->skin.empty())
          for (const std::string& k : ks) {
            rows.push_back(k + "\t" + mesh_l + "\t" + mn);
            if (sn != mn) rows.push_back(k + "\t" + mesh_l + "\t" + sn);
          }
      }
      if (p->skin.empty()) {
        own_uv.push_back({uv_name, mesh_data::uvMesh(m, uv_name)});
        own_atlas.push_back({m.name, mesh_data::atlasMesh(m)});
        drop_rows.push_back(mesh_l);
      }
      std::string pe, perr;
      if (mesh_data::pickMesh(m, pick_name, [&](const std::string& sn) { auto f = kinds.find(sn); return f == kinds.end() ? std::vector<std::string>() : f->second; }, pe, perr))
        own_pick.push_back({pick_name, pe});
      else
        drop_pick.push_back(pick_name);
      if (!perr.empty()) out.log.push_back(p->pkg + ": no pick data (" + perr + ")");
      out.log.push_back(p->pkg + " (" + p->pak + "): " + std::to_string(m.verts()) + " vertices, " + std::to_string(m.idx.size() / 3) + " triangles, " +
                        std::to_string(m.bones.size()) + " bones, " + std::to_string(m.slots.size()) + " slots: " + std::to_string(by_material) + " by material, " +
                        std::to_string(by_name) + " by name, " + std::to_string(none) + " with no part");
    }
    std::string table;
    for (const std::string& r : ship_rows) {
      const size_t a = r.find('\t'), b = a == std::string::npos ? a : r.find('\t', a + 1);
      if (b != std::string::npos && std::find(drop_rows.begin(), drop_rows.end(), r.substr(a + 1, b - a - 1)) != drop_rows.end()) continue;
      table += r + "\n";
    }
    for (const std::string& r : rows) table += r + "\n";
    std::string decoded_list;
    for (const std::string& d : out.decoded) decoded_list += d + "\n";
    std::filesystem::remove(decoded_file, ec);
    const bool ok = writeWhole(out.uv, mesh_data::merged(mesh_data::Kind::Uv, ship_uv, own_uv, drop_uv)) &&
                    writeWhole(out.atlas, mesh_data::merged(mesh_data::Kind::Atlas, ship_atlas, own_atlas, drop_atlas)) &&
                    writeWhole(out.pick, mesh_data::merged(mesh_data::Kind::Pick, ship_pick, own_pick, drop_pick)) && writeWhole(out.slots, table) &&
                    writeWhole(decoded_file, decoded_list);
    if (!ok) {
      out.log.push_back("couldn't write the files in " + narrow(dir.wstring()) + "; the game's own files are used");
      out.uv.clear(); out.atlas.clear(); out.pick.clear(); out.slots.clear();
      out.decoded.clear();
    }
    out.ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
    return out;
  }
  MeshModBuilt buildMeshModSafe(std::string chr, std::filesystem::path dir_root, std::array<std::filesystem::path, 4> shipped, std::vector<std::shared_ptr<MeshModPkg>> pkgs) {
    try {
      return buildMeshMod(std::move(chr), std::move(dir_root), std::move(shipped), std::move(pkgs));
    } catch (const std::exception& e) {
      MeshModBuilt out;
      out.log.push_back(std::string("the files couldn't be made (") + e.what() + "); the game's own files are used");
      return out;
    } catch (...) {
      MeshModBuilt out;
      out.log.push_back("the files couldn't be made; the game's own files are used");
      return out;
    }
  }
  void meshFilesChanged(const std::string& chr) {
    g_mesh_files_serial++;
    g_atlas.erase(chr);
    g_pick_data.erase(chr);
    g_slot_tables.erase(chr);
    g_places.clear();
    auto mine = [&](const std::string& key) {
      const std::string c = key.substr(0, key.find('/'));
      return c == chr || codeOf(c) == codeOf(chr);
    };
    for (auto* m : {&g_drawn_tried}) for (auto it = m->begin(); it != m->end();) it = mine(it->first) ? m->erase(it) : std::next(it);
    for (auto it = g_drawn.begin(); it != g_drawn.end();) it = mine(it->first) ? g_drawn.erase(it) : std::next(it);
    for (auto it = g_drawn_seen.begin(); it != g_drawn_seen.end();) it = mine(it->first) ? g_drawn_seen.erase(it) : std::next(it);
    g_view_dirty = true;
  }
  void meshModsTick() {
    std::map<std::string, std::vector<UObject*>> pawns;
    for (const Target& o : g_targets)
      if (o.pawn && std::find(pawns[o.chr].begin(), pawns[o.chr].end(), o.pawn) == pawns[o.chr].end()) pawns[o.chr].push_back(o.pawn);
    if (pawns.empty()) return;
    std::vector<UObject*> parts;
    bool parts_read = false;
    for (const auto& [chr, ps] : pawns) {
      MeshModState& st = g_mesh_mods[chr];
      if (st.job.valid()) {
        if (st.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
        MeshModBuilt b = st.job.get();
        for (const std::string& l : b.log) COMBO_LOG("color editor: mesh mod: " + l);
        st.sig = st.job_sig;
        if (!b.uv.empty()) {
          st.uv = b.uv; st.atlas = b.atlas; st.pick = b.pick; st.slots = b.slots;
          st.decoded = b.decoded;
          COMBO_LOG("color editor: mesh mod: " + chr + ": files " + (b.reused ? "reused" : "built") + " in " + std::to_string(b.ms) + " ms (" + narrow(b.uv.parent_path().wstring()) + ")");
        }
        meshFilesChanged(chr);
        continue;
      }
      if (Clock::now() - st.checked < std::chrono::milliseconds(500)) continue;
      st.checked = Clock::now();
      if (!parts_read) { parts = fighterParts(); parts_read = true; }
      std::map<std::string, std::vector<UObject*>> comps;
      for (UObject* c : parts) {
        if (!c || std::find(ps.begin(), ps.end(), c->GetOuterPrivate()) == ps.end()) continue;
        UObject* mesh = meshOf(c);
        const std::string pkg = mesh ? packageOf(mesh) : std::string();
        if (pkg.rfind("/Game/", 0) != 0) continue;
        comps[pkg].push_back(c);
      }
      for (const auto& [pkg, cs] : comps) {
        if (st.modded.count(pkg)) continue;
        std::string pak;
        bool mod = false;
        if (!pak_mount::winningPak(gameFile(pkg, ".uexp"), pak, mod)) continue;
        if (mod) {
          auto p = std::make_shared<MeshModPkg>();
          p->pkg = pkg;
          p->pak = pak;
          p->file = pkg.substr(pkg.rfind('/') + 1);
          if (const size_t e = pkg.find("/Common/Equip/Equip"); e != std::string::npos) p->skin = "_skin" + std::to_string(std::atoi(pkg.c_str() + e + 19));
          if (!pak_mount::readFile(gameFile(pkg, ".uasset"), p->ua) || !pak_mount::readFile(gameFile(pkg, ".uexp"), p->ue) || p->ua.empty() || p->ue.empty()) {
            COMBO_LOG("color editor: mesh mod: " + pkg + " is from " + pak + " but couldn't be read; the game's own files are used for it");
            mod = false;
          } else {
            st.pkgs[pkg] = p;
            COMBO_LOG("color editor: mesh mod: " + chr + " wears " + pkg + " from " + pak);
          }
        }
        st.modded[pkg] = mod;
      }
      if (st.pkgs.empty()) {
        if (st.modded.size() != st.told) {
          st.told = st.modded.size();
          COMBO_LOG("color editor: mesh mod: " + chr + ": all " + std::to_string(st.told) + " meshes are the game's own, shipped files used");
        }
        continue;
      }
      std::string sig;
      for (auto& [pkg, p] : st.pkgs) {
        auto ci = comps.find(pkg);
        if (ci != comps.end()) {
          p->slots.clear();
          for (UObject* c : ci->second) {
            UObject* pawn = c->GetOuterPrivate();
            for (int i = 0, n = numMaterials(c); i < n && i < 64; i++) {
              UObject* m = material(c, i);
              MeshModSlot s;
              s.index = i;
              s.material = m ? narrow(m->GetName()) : std::string();
              std::string n0, k0;
              if (m && !(outlineOnly(m) && !colorSource(m, n0, k0)))
                for (const Target& o : g_targets)
                  if (o.pawn == pawn && !o.look_p && !o.no_part && std::find(o.mids.begin(), o.mids.end(), m) != o.mids.end() &&
                      std::find(s.kinds.begin(), s.kinds.end(), o.kind) == s.kinds.end())
                    s.kinds.push_back(o.kind);
              auto same = std::find_if(p->slots.begin(), p->slots.end(), [&](const MeshModSlot& x) { return x.index == i; });
              if (same == p->slots.end()) p->slots.push_back(std::move(s));
              else for (const std::string& k : s.kinds) if (std::find(same->kinds.begin(), same->kinds.end(), k) == same->kinds.end()) same->kinds.push_back(k);
            }
          }
        }
        std::sort(p->slots.begin(), p->slots.end(), [](const MeshModSlot& a, const MeshModSlot& b) { return a.index < b.index; });
        sig += pkg + ":" + std::to_string(p->ue.size());
        for (const MeshModSlot& s : p->slots) {
          sig += "|" + std::to_string(s.index);
          for (const std::string& k : s.kinds) sig += "," + k;
        }
        sig += ";";
      }
      if (sig == st.sig) continue;
      std::vector<std::shared_ptr<MeshModPkg>> list;
      for (const auto& [pkg, p] : st.pkgs) list.push_back(p);
      st.job_sig = sig;
      st.job = std::async(std::launch::async, buildMeshModSafe, chr, g_dir / "cache" / chr / "mods",
                          std::array<std::filesystem::path, 4>{g_dir / "cache" / chr / "uv.bin", g_dir / "atlas" / (chr + ".bin"), pickFile(chr), g_dir / "atlas" / (chr + "_slots.txt")},
                          std::move(list));
    }
  }
}  // namespace
