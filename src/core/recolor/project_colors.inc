// Called on the Training thread. Never change the save root under a worker.
std::string prepareColors(bool switching) {
  using namespace recolor_test;
  if(g_bake || !g_bake_queue.empty() || g_export || g_encoding || g_mapping || g_reading || g_scan_on ||
     g_pic_job.valid() || g_map_job.valid() || g_worn_job.valid() || g_tex_job.valid() ||
     (g_pic_clean.valid() && g_pic_clean.wait_for(std::chrono::seconds(0))!=std::future_status::ready))
    return "Wait for color processing to finish, then try again.";
  if(switching && (g_open || !g_offer_recovery.empty())) return "Finish and close the Color editor before switching projects.";
  { std::lock_guard<std::mutex> lk(g_m); if(!g_reqs.empty()) return "A color change is pending. Try again."; }
  if(!g_unsaved.empty() || !g_unsaved_slots.empty() || g_cap_unsaved || !g_cap_restore.empty()) {
    if(switching) return "Save or discard your colors in the Color editor before switching.";
    finishStrokes();
    saveAllNow();
    if(g_save_failed) return "Colors could not be saved. Project switch stopped.";
  }
  return {};
}
void switchColors(int id) {
  using namespace recolor_test;
  stopComparison();
  endEmitterSample();
  if(asw_engine::get()==g_fight) for(auto& t:g_targets) restoreVecs(partKey(t));
  capRestore();
  fxRestore();
  g_cap_saved.clear(); g_cap_slot.clear(); g_cap_checkpoint.clear(); g_cap_checkpoint_slot.clear(); g_cap_staged.clear(); g_cap_staged_base.clear(); g_fx_unread.clear(); g_cap_unread.clear(); g_cap_touched=false;
  g_fx_saved.clear(); g_fx_checkpoint.clear(); g_fx_for.clear(); g_vec_saved.clear(); g_vecs_for.clear(); g_vecs.clear();
  g_vec_unsaved=false; g_fx_unsaved=false;
  g_edits.clear(); g_edits_loaded.clear(); g_paint.clear(); g_names.clear(); g_maps.clear(); g_map_failed.clear();
  g_worn_key.clear(); g_worn.reset(); g_undo.clear(); g_redo.clear(); g_fix_hist.clear(); g_snap_kind=-1;
  g_refresh_wait.clear(); g_hold.clear(); g_slots_cache.clear(); g_recovery_offered.clear();
  g_paint_restore.clear(); g_edit_restore.clear(); g_fx_restore.clear(); g_cap_restore.clear();
  g_auto_done=false; g_auto_queue.clear(); g_auto_paused.clear(); g_view_dirty=true;
  mod_projects::current.store(id);
  g_project_refresh=!g_targets.empty();
}

// Training thread, after prepareColors(false). Stage every slot in memory before
// changing the caller's list. A partially built recolor must never reach the pak.
std::string collectColors(const std::string& chr, std::vector<bake::PakFile>& out) {
  using namespace recolor_test;
  const int id = current.load();
  if (id <= 0) return "Open a project before exporting its colors.";
  if (chr.size() != 3 || chr.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") != std::string::npos)
    return "Choose a fighter before exporting colors.";
  const auto rootDir = colorsPath(id);
  std::string at = chr + " colors";
  try {
    if (!directory(home(id)) || !directory(rootDir.parent_path()) || !directory(rootDir))
      return "The project color directory is unavailable.";
    std::vector<bake::PakFile> pending;
    std::map<std::string,size_t> destinations;
    auto lowerName = [](std::string s) {
      for (char& c : s) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
      return s;
    };
    for (const auto& f : out) destinations.emplace(lowerName(f.name),size_t(-1));
    for (const auto& fighter : fs::directory_iterator(rootDir)) {
      const auto code = fighter.path().filename().string();
      if (code != chr && code.rfind(chr + "_", 0) != 0) continue;
      if (!directory(fighter.path()) || (code != chr && (code.size()!=7 || code[4]!='C' || code.find_first_not_of("0123456789",5)!=std::string::npos)))
        return "Unsupported project color folder " + code + ".";
      struct Slot {
        ProjectParts parts;
        size_t palette = 0, captured = 0;
      };
      std::map<std::string,Slot> slots;
      for (const auto& file : fs::directory_iterator(fighter.path())) {
        const auto path = file.path();
        const std::string name = path.filename().string();
        at = code + "/" + name;
        // Ignore editor backups and autosave files, never a saved slot.
        if (path.extension() != ".txt" && path.extension() != ".slpn") continue;
        if (!file.is_regular_file() || file.is_symlink() || name.size()<13 || name.rfind("Color",0)!=0 ||
            name[7]!='_' || name.find_first_not_of("0123456789",5)!=7)
          return "Unsupported project color file " + at + ".";
        const auto color = name.substr(0,7);
        auto& slot = slots[color];
        if (path.extension()==".slpn") {
          if (name.size()<=19 || name.compare(name.size()-11,11,"_paint.slpn")!=0)
            return "Unsupported paint file " + at + ".";
          const auto kind = name.substr(8,name.size()-19);
          auto bytes = std::make_shared<bake::Bytes>(readBytes(path));
          if (bytes->empty()) return "Cannot read saved paint in " + at + ".";
          slot.parts[kind].paint = bytes;
          continue;
        }
        const auto kind = name.substr(8,name.size()-12);
        if (kind.empty()) return "Missing part name in " + at + ".";
        const bool fx = kind=="effects", cap = kind=="captured";
        std::ifstream input(path);
        if (!input) return "Cannot read " + at + ".";
        std::set<std::string> seen;
        std::string line;
        ProjectPart part;
        if (!fx && !cap && (!std::getline(input,part.stamp) || (part.stamp!="none" && part.stamp.rfind("edits regions ",0)!=0)))
          return "Unknown region map in " + at + ".";
        while (std::getline(input,line)) {
          if (line.empty()) continue;
          if (!fx && !cap) {
            if (line.rfind("colors ",0)==0 || line.rfind("vecm ",0)==0) continue;
            if (line.rfind("minors ",0)==0) { part.minors = line; continue; }
            if (line.rfind("blobs ",0)==0) { part.blobs = line; continue; }
            if (line.rfind("vec ",0)!=0) {
              int r=-1;
              recolor_test::Edit edit;
              std::istringstream in(line);
              std::string extra;
              if (!(in>>r>>edit.has_lit>>edit.lit>>edit.has_shadow>>edit.shadow>>edit.derive) || (in>>extra) ||
                  r<0 || (!edit.has_lit && !edit.has_shadow) || !part.regions.emplace(r,edit).second)
                return "Invalid or duplicate saved region in " + at + ".";
              continue;
            }
            if (poweredKind(kind)) return "Powered material parameters cannot be exported from " + at + ".";
          }
          const auto first=line.find('\t'), tab=cap && first!=std::string::npos ? line.find('\t',first+1) : first;
          if (tab==std::string::npos || first <= (fx || cap ? 0u : 4u) || !seen.insert(line.substr(0,tab)).second)
            return "Invalid or duplicate saved color in " + at + ".";
          if (cap) {
            const auto key=line.substr(first+1,tab-first-1);
            if (line.rfind("/Game/",0)!=0 || line.find("..")!=std::string::npos || key.empty() ||
                (key.front()=='@' ? key.size()==1 : key.size()>9 || key.find_first_not_of("0123456789")!=std::string::npos))
              return "Unsupported captured color in " + at + ".";
          }
          std::istringstream values(line.substr(tab+1));
          float v;
          for (int i=0; i<(fx || cap ? 3 : 4); ++i)
            if (!(values>>v) || !std::isfinite(v)) return "Invalid saved color in " + at + ".";
          std::string extra;
          if (values>>extra) return "Unsupported color record in " + at + ".";
        }
        if (input.bad() || !input.eof()) return "Incomplete color file " + at + ".";
        if (fx) slot.palette=seen.size();
        else if (cap) slot.captured=seen.size();
        else if (!seen.empty() || !part.regions.empty()) {
          auto& dest=slot.parts[kind];
          part.paint=dest.paint;
          dest=std::move(part);
        }
      }
      for (const auto& [color, slot] : slots) {
        if (slot.parts.empty() && !slot.palette && !slot.captured) continue;
        at=code + " " + color;
        if (!pak_mount::found()) return "Game files are unavailable for " + at + ".";
        std::string why;
        auto job=bakeFromFiles(code,color,why,{},nullptr,&slot.parts);
        if (!job) return at + " — " + (why.empty() ? "Cannot read the saved colors." : why);
        if (!job->notes.empty()) return at + " — " + job->notes.front();
        if (job->fx.size()+job->fx_own.size()!=slot.palette || job->mods.size()+job->vecs.size()<slot.captured)
          return at + " has unmapped saved effects.";
        std::vector<bake::PakFile> files;
        if (!buildBake(job.get(),&files)) return at + " — " + job->error;
        for (auto& f : files) {
          const auto [it,fresh] = destinations.emplace(lowerName(f.name),pending.size());
          if (!fresh) {
            if (it->second>=pending.size() || pending[it->second].data!=f.data)
              return at + " conflicts with another edit to " + f.name + ".";
            continue;
          }
          pending.push_back(std::move(f));
        }
      }
    }
    if (current.load()!=id) return "The active project changed during color export.";
    out.reserve(out.size()+pending.size());
    for (auto& file : pending) out.push_back(std::move(file));
  } catch (const std::exception& e) {
    return at + " could not be exported. " + e.what();
  } catch (...) {
    return at + " could not be exported.";
  }
  return {};
}
