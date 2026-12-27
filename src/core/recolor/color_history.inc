  // Whole-color undo files are STPL palettes, kept out of the active saves.
  // Project and costume are part of the scope. Normal exports never include history.
  std::string previousTag(const Target& t, int project) {
    const auto key = effect_reset::localScope(t.chr + "/" + t.color);
    return key.empty() || project<0 ? std::string{} : "_" + (project ? "project-"+std::to_string(project) : std::string("local")) + "_" + key + "_previous.stpl";
  }
  std::string previousColorFile(const Target& t, int project) {
    const auto tag = previousTag(t,project);
    if (tag.empty()) return {};
    std::string latest;
    std::filesystem::file_time_type stamp{};
    const auto dir=paletteDir(t.chr)/".trash";
    if (!color_files::folder(dir)) return {};
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(dir,ec)) {
      const auto name=narrow(e.path().filename().wstring());
      if (!name.ends_with(tag) || !color_files::plain(name) || !color_files::regular(e.path())) continue;
      const auto written=std::filesystem::last_write_time(e.path(),ec);
      if (ec) continue;
      if (latest.empty() || written>stamp || (written==stamp && name>latest)) { latest=name; stamp=written; }
    }
    return latest;
  }
  std::string g_last_color_slot, g_last_color_file;
  int g_last_color_project=-1;
  void listPreviousColor(const Target& t) {
    g_last_color_slot=t.chr+"/"+t.color;
    g_last_color_project=mod_projects::current.load();
    g_last_color_file=previousColorFile(t,g_last_color_project);
  }
  bool replaceSavedColor(const Target& to, const color_files::Items& next, std::string& error) {
    namespace cf=color_files;
    namespace fs=std::filesystem;
    const int project=mod_projects::current.load();
    const auto tag=previousTag(to,project);
    if (tag.empty()) { error="Choose a fighter and color first."; return false; }
    const auto dir=savedDir(to.chr);
    cf::Items before;
    if (!cf::readSlot(dir,to.color,before)) { error="Could not read all the current files. Nothing changed."; return false; }
    if (next.empty() && before.empty()) { error="There are no saved edits for this color."; return false; }
    fs::path backup;
    if (cf::hasEdits(before)) {
      const auto trash=paletteDir(to.chr)/".trash";
      std::error_code ec;
      fs::create_directories(trash,ec);
      error="Could not verify a backup. Your current color was kept.";
      if (ec || !cf::folder(trash)) return false;
      static std::atomic<uint64_t> sequence{0};
      const auto serial=std::to_string(10000000000ULL + ++sequence);
      backup=trash/(nowStamp()+"_"+std::to_string(GetTickCount64())+"_"+std::to_string(GetCurrentProcessId())+"_"+serial+tag);
      auto raw=cf::serialize(to.chr,to.color,paletteMeta(slotLabel(to.color)+" before replacement","",""),before);
      if (!cf::writeNew(backup,raw)) return false;
      cf::Items check;
      cf::Blocks blocks;
      std::string why;
      if (!cf::parse(backup,to.chr,blocks,check,why) || check.size()!=before.size() ||
          cf::serialize(to.chr,to.color,"",check)!=cf::serialize(to.chr,to.color,"",before)) {
        fs::remove(backup,ec);
        return false;
      }
    }
    cf::Replace change;
    if (project!=mod_projects::current.load() || dir!=savedDir(to.chr) || !change.install(dir,to.color,before,next,error)) {
      if (!backup.empty() && (!change.owns_temp || change.recovered || change.steps.empty())) {
        std::error_code ec;
        fs::remove(backup,ec);
      }
      if (error.empty()) error="Project changed. No replacement made.";
      return false;
    }
    listPreviousColor(to);
    return true;
  }
