  // Access to live edits is confined to the game thread. A normal edits file
  // overlays the current script. A project is always restored onto a clean slate.
  void projectTick(asw_entity* const ents[2],std::string& editorStatus) {
    namespace mp=mod_projects;
    static mp::Data active;
    static Snap workspace, saved;
    static decltype(g_hist) priorHistory;
    static decltype(g_file_watch) priorWatch;
    static int priorStep=0;
    static bool changed=false;
    mp::Command cmd;
    {
      std::lock_guard<std::mutex> guard(mp::lock);
      cmd=std::move(mp::pending); mp::pending={};
      if(cmd.op==mp::Op::None && !projectTouched) return;
    }
    std::string note;
    std::vector<mp::Meta> projects;
    bool refresh=false;
    int slots=-1;
    std::string exportFolder;
    try {
      if(projectTouched) {
        changed=active.meta.id && !sameSnap(saved,takeSnap());
        projectTouched=false;
      }
      if(cmd.op==mp::Op::Check){
        if(!active.meta.id || active.meta.id!=cmd.meta.id || !g_open || !pak_mount::found() ||
           !combo_trials::trainingMode() || combo_trials::stockFight())throw std::runtime_error("Open this project in offline Training.");
        const auto file=project_pack::newestBuild(mp::home(active.meta.id)/"builds",active.meta.id,cmd.fighter,cmd.boss);
        if(file.empty())note="No exported build for this fighter and script base.";
        else{
          const auto report=project_pack::checkMounted(file,pak_mount::readFile);
          note=file.stem().string()+"   "+report.summary();
        }
      }else if(cmd.op!=mp::Op::None && cmd.op!=mp::Op::Refresh) {
        const bool switching=cmd.op!=mp::Op::Save && cmd.op!=mp::Op::Build;
        if(!ents[0] || !ents[1] || !g_open) throw std::runtime_error("Open Projects in Training.");
        if(!g_pending.empty() || g_file_job.on || !g_file_queue.empty() || g_reload_at)
          throw std::runtime_error("A script is still loading. Try again when it finishes.");
        if(!switching && (!active.meta.id || active.meta.id!=cmd.meta.id)) throw std::runtime_error("Open a project first.");
        if(cmd.op==mp::Op::Close && !active.meta.id) throw std::runtime_error("No project is open.");
        if(cmd.op==mp::Op::New && (cmd.meta.id || !mp::valid(cmd.meta))) throw std::runtime_error("Enter a project name.");
        mp::Data dest;
        if(cmd.op==mp::Op::Open && (cmd.meta.id==active.meta.id || !mp::read(cmd.meta.id,dest)))
          throw std::runtime_error("Could not verify the project. Current work kept.");
        auto error=mp::prepareColors(switching);
        if(!error.empty()) throw std::runtime_error(error);
        if(active.meta.id && (!switching || !sameSnap(saved,takeSnap()))) {
          active=mp::commit(switching?active.meta:cmd.meta,active.revision,[&](const auto& p){
            return ioSave("project",p).rfind("Saved ",0)==0;
          });
          saved=takeSnap(); changed=false;
          note="Saved "+active.meta.name+"  /  revision "+std::to_string(active.revision);
        }
        if(cmd.op==mp::Op::Build)note=buildCombined(cmd,active,ents,exportFolder);
        if(cmd.op==mp::Op::New) {
          dest=mp::commit(cmd.meta,0,[](const auto& p){
            std::ofstream f(p); f<<"# StriveLabs project\n"; f.close(); return bool(f);
          });
        }
        if(switching) {
          if(dest.meta.id && (!mp::directory(mp::home(dest.meta.id)/"colors") || !mp::directory(mp::colorsPath(dest.meta.id))))
            throw std::runtime_error("Project color folder is missing or invalid.");
          auto before=takeSnap();
          auto rollback=[&]() {
            restoreSnap(Snap{},ents); g_edits.clear();
            restoreSnap(before,ents); ++g_code_gen;
          };
          frame_pause::cancel();
          pose_guide::stop();
          try {
            restoreSnap(Snap{},ents);
            g_edits.clear();
            if(dest.meta.id) {
              bool ok=false;
              auto load=ioLoad("project",ents,dest.file,&ok);
              if(!ok) throw std::runtime_error("Gameplay could not be fully loaded. Previous project restored.");
            } else restoreSnap(workspace,ents);
          } catch(...) {rollback();throw;}
          if(!active.meta.id) {
            workspace=std::move(before); priorHistory=std::move(g_hist);
            priorStep=g_hist_at; priorWatch=std::move(g_file_watch);
          }
          g_hist.clear(); g_hist_at=0; g_hist_dirty=false; g_undo.clear(); g_file_watch.clear();
          if(!dest.meta.id) {
            g_hist=std::move(priorHistory); g_hist_at=priorStep;
            g_file_watch=std::move(priorWatch); workspace={};
          }
          histStart();
          ++g_code_gen;
          mp::switchColors(dest.meta.id);
          active=dest; saved=takeSnap(); changed=false;
          note=active.meta.id?"Opened "+active.meta.name:"Returned to your regular edits.";
          editorStatus=note;
          { std::lock_guard<std::mutex> sl(g_sel_m);
            for(int i=0;i<2;i++) {g_sel_want[i].clear();g_inl_want[i].clear();} }
        }
      }
      if(cmd.op!=mp::Op::None) {
        projects=mp::list();refresh=true;
        std::set<std::string> names;
        if(active.meta.id) for(const auto& d:std::filesystem::directory_iterator(mp::colorsPath(active.meta.id))) {
          if(!d.is_directory() || d.is_symlink() || d.path().filename().string().starts_with(".")) continue;
          for(const auto& item:std::filesystem::directory_iterator(d.path())) {
            auto n=item.path().filename().string();
            if(n.size()>8 && n.starts_with("Color") && n[7]=='_') names.insert(d.path().filename().string()+"/"+n.substr(0,7));
          }
        }
        slots=int(names.size());
      }
    } catch(const std::filesystem::filesystem_error&) { note="Check the project folder and available disk space."; }
      catch(const std::exception& e) {note=e.what();}
      catch(...) {note="Project operation failed.";}
    if(!note.empty()) COMBO_LOG("mod projects: "+note);
    std::lock_guard<std::mutex> guard(mp::lock);
    auto& ui=mp::ui;
    if(refresh) ui.projects=std::move(projects);
    if(!note.empty()) ui.status=note;
    if(cmd.op==mp::Op::Build){ui.lastExport=exportFolder;ui.exportId=active.meta.id;ui.exportFighter=cmd.fighter;ui.exportBase=cmd.boss;}
    ui.active=active; ui.dirty=changed; ui.busy=mp::pending.op!=mp::Op::None;
    ui.moves=int(g_swaps.size()+g_rswaps.size()); ui.added=int(g_new_units.size());
    ui.lines=int(g_sedits.size()); ui.boxes=int(g_shapes.size()+g_edits.size());
    if(slots>=0) ui.slots=slots;
  }
