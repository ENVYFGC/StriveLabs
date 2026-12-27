  bool bakeLocalFiles(const BakeJob& j, const std::vector<bake::PakFile>& files, std::string& err) {
    if (!bakeCode(j.chr) || !bakeColor(j.color) || j.chr.find("_E") != std::string::npos ||
        j.slot_dir != narrow(materialDir(j.chr, j.color)) || j.slot_dir.rfind("/Game/Chara/", 0) != 0) {
      err = "The selected fighter and color could not be verified.";
      return false;
    }
    const std::string prefix = "RED/Content/" + j.slot_dir.substr(6) + "/";
    for (const auto& f : files) {
      if (f.name.rfind(prefix, 0) != 0 || f.name.size() <= prefix.size() || f.name.find_first_of("\\:") != std::string::npos ||
          f.name.find('\0') != std::string::npos || f.name.find("//") != std::string::npos || f.name.find("/.") != std::string::npos ||
          f.name.find("./") != std::string::npos || f.name.find(" /") != std::string::npos) {
        err = "A file fell outside " + slotLabel(j.color) + ". No new bake was written.";
        return false;
      }
      if (!j.allow_shared) {
        for (const auto& m : j.mics)
          if (!m.in_all.empty() && (f.name == pakName(m.path, ".uasset") || f.name == pakName(m.path, ".uexp"))) {
            err = "A material is already in a shared bake. No new bake was written.";
            return false;
          }
      }
    }
    return true;
  }
  struct BakePublication {
    struct File {
      std::filesystem::path temp, final_path;
      bool published = false;
    };
    std::vector<File> files;
    std::vector<std::filesystem::path> dirs;
    bool committed = false;
    ~BakePublication() {
      std::error_code ec;
      for (auto it = files.rbegin(); it != files.rend(); ++it) {
        if (it->published && !committed) std::filesystem::remove(it->final_path, ec);
        if (!it->published) std::filesystem::remove(it->temp, ec);
      }
      for (const auto& dir : dirs) std::filesystem::remove(dir, ec);
    }
    bool stage(const std::filesystem::path& pak, const std::string& key, const std::wstring& sig,
               const std::vector<bake::PakFile>& data, const std::string& manifest, std::string& err) {
      std::error_code ec;
      std::string id;
      int order = 0;
      if (!bakeRootOK() || !managedBakeName(pak, id, order) || id != key) { err = "Could not verify the bake destination."; return false; }
      if (std::filesystem::exists(std::filesystem::path(pak).replace_extension(".unbake"),ec) || ec) {
        err = "This revision is pending removal. No files were replaced."; return false;
      }
      const auto dir = std::filesystem::path(pak).replace_extension(".pending");
      if (!std::filesystem::create_directory(dir, ec)) { err = "The bake destination is busy. Try again."; return false; }
      dirs.push_back(dir);
      const auto start = files.size();
      for (const wchar_t* ext : {L".txt", L".sig", L".pak"}) {
        const auto dest = std::filesystem::path(pak).replace_extension(ext);
        if (std::filesystem::exists(dest, ec) || ec) { err = "Another bake already uses this filename. No files were replaced."; return false; }
        files.push_back({dir / dest.filename(), dest});
      }
      const auto tmp = files[start + 2].temp.wstring();
      std::string why;
      if (!bake::writePak(tmp, data, why) || !bake::checkPak(tmp, data, why)) { err = "Could not verify the new pak. " + why; return false; }
      if (!std::filesystem::copy_file(sig, files[start + 1].temp, std::filesystem::copy_options::none, ec)) {
        err = "The game signature could not be copied."; return false;
      }
      std::ofstream meta(files[start].temp, std::ios::binary);
      meta << manifest;
      meta.close();
      if (!meta) { err = "Could not save the bake's file list."; return false; }
      return true;
    }
    bool commit(std::string& why) {
      for (auto& f : files) {
        // MoveFileW refuses to replace an existing destination.
        if (!MoveFileW(f.temp.c_str(), f.final_path.c_str())) {
          why = "Could not put all the bake files in place. Check that the folder is writable.";
          return false;
        }
        f.published = true;
      }
      committed = true;
      return true;
    }
  };
  // Describe the actual destinations, not just the color that provided the edits.
  std::string bakeSummary(const BakeJob& j) {
    std::string targets;
    auto add=[&](const std::string& dest) { targets+=(targets.empty()?"":", ")+dest; };
    if (j.wrote1) add(j.chr+" / "+slotLabel(j.color));
    if (j.wrote2) add(j.equip_label+" / All colors");
    for (const auto& [scope,s] : j.shared) if (s.wrote)
      add(scope=="Shared" ? "Multiple fighters" : scope+" / All colors");
    if (targets.empty()) return "No new bake.";
    if (!j.wrote1) return "Baked "+targets+". No separate "+slotLabel(j.color)+" bake was written.";
    return "Baked "+targets+".";
  }
  bool publishBake(BakeJob* j, std::map<std::string, std::vector<bake::PakFile>>& out) {
    auto& files = out[""];
    auto& files2 = out[kEquipDest];
    if (!bakeLocalFiles(*j, files, j->error)) return false;
    if (!j->allow_shared) {
      if (!j->shared.empty() || !j->pak2.empty() || !j->only.empty() ||
          std::any_of(out.begin(), out.end(), [](const auto& e) { return !e.first.empty() && !e.second.empty(); })) {
        j->error = "This request included shared files. No new bake was written.";
        return false;
      }
    }
    const std::string me = bake::shareOwner(j->chr, j->color, j->only);
    std::map<std::string, std::vector<bake::PakFile>> share_files;
    for (auto& [scope, s] : j->shared) {
      if (!s.prev.empty()) {
        std::vector<bake::PakFile> was;
        std::string why;
        if (!bake::readPak(s.prev.wstring(), was, why)) {
          j->error = "Could not read the previous shared bake. " + why;
          return false;
        }
        bake::shareLast(s.prev_manifest, std::move(was), me, s.last);
      }
      std::vector<bake::PakFile> fl;
      if (!bake::shareNext(me, out[scope], s.back, s.last, s.done, s.moved, fl, s.manifest)) continue;
      // Other colors can contribute copies from an older writer. Fix only the
      // new in-memory output. Never write into the source pak or its manifest.
      if (!s.last.carried.empty()) {
        std::map<std::string, bake::Bytes*> copies;
        for (auto& f : fl) if (f.name.find("/SL_baked/") != std::string::npos) copies.emplace(f.name, &f.data);
        const bake::Bytes empty;
        for (const auto& [name, a] : copies) {
          const auto stem = name.substr(0, name.rfind('.'));
          if (!name.ends_with(".uasset")) {
            if (copies.count(stem + ".uasset")) continue;
            j->error = "Missing .uasset for " + name + ". No new bake was written.";
            return false;
          }
          auto e = copies.find(stem + ".uexp");
          auto b = copies.find(stem + ".ubulk");
          std::string why;
          if (e == copies.end() || !bake::refreshTextureOffsets(*a, *e->second, why, b == copies.end() ? &empty : b->second) ||
              !bake::verifyPackage(*a, *e->second, why)) {
            j->error = "Could not verify " + name + ". " + (e == copies.end() ? "Missing .uexp." : why) + " No new bake was written.";
            return false;
          }
        }
      }
      share_files[scope] = std::move(fl);
    }
    if (files.empty() && files2.empty() && share_files.empty()) {
      j->error = j->skipped_shared ? "No files for this color. Shared edits stayed in Training." : "No changes could be baked.";
      return false;
    }
    const std::string build = gameBuild();
    auto header = [&](const std::string& code, const std::string& col) {
      return "# StriveLabs bake: " + code + " " + col + "\n" + (build.empty() ? "" : "game\t" + build + "\n");
    };
    auto manifest = [&](bool equip) {
      std::string m = equip ? header(j->equip_chr, "Color01") : header(j->chr, j->color);
      for (const auto& d : (equip ? j->done2 : j->done)) m += "baked\t" + d + "\n";
      for (const auto& [from, to] : (equip ? j->moved2 : j->moved)) m += "moved\t" + from + "\t" + to + "\n";
      if (!equip || files.empty()) for (const auto& n : j->notes) m += "not baked\t" + n + "\n";
      return m;
    };
    BakePublication pending;
    if (!files2.empty() && !pending.stage(j->pak2, j->equip_chr + "_Color01", j->sig, files2, manifest(true), j->error)) return false;
    for (auto& [scope, fl] : share_files) {
      const auto& s = j->shared.at(scope);
      std::string m = header(scope, kAllColors);
      for (const auto& l : s.manifest) m += l + "\n";
      if (!pending.stage(s.pak, scope + "_" + kAllColors, j->sig, fl, m, j->error)) return false;
    }
    if (!files.empty() && !pending.stage(j->pak, j->chr + "_" + j->color, j->sig, files, manifest(false), j->error)) return false;
    if (!pending.commit(j->error)) return false;
    j->wrote1 = !files.empty();
    j->wrote2 = !files2.empty();
    for (const auto& [scope, fl] : share_files) j->shared.at(scope).wrote = true;
    return true;
  }
