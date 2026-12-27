    void project_menu(bool poseMode=false) {
      namespace mp=mod_projects;
      const auto pv=mp::view();
      const auto& a=pv.active;
      const bool active=a.meta.id>0;
      if(!poseMode)fitNext("Projects...");
      if(ImGui::SmallButton("Projects...")) {
        mp::send(mp::Op::Refresh);
        ImGui::OpenPopup("##mod_projects");
      }
      if(poseMode && !active)
        ImGui::TextWrapped("No project open. For a project pak, open or create a project before editing.");
      if(active) {
        fitNext("Save project");
        if(ImGui::SmallButton("Save project")) mp::send(mp::Op::Save,a.meta);
        if(poseMode && ImGui::IsItemHovered())ImGui::SetTooltip("Saves applied script changes. For a temporary animation preview, use its Export button first.");
        showProjectName(a.meta.name,pv.dirty,pv.status);
      }
      if(!ImGui::BeginPopup("##mod_projects")) return;
      ImGui::PushID("workspace");
      const float width=420*S;
      ImGui::Dummy(ImVec2(width,0));
      ImGui::BeginDisabled(pv.busy);
      if(active) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+width);
        ImGui::Text("%s%s",a.meta.name.c_str(),pv.dirty?"  *":"");
        ImGui::TextDisabled("Revision %d    %s    %s",a.revision,a.meta.version.c_str(),a.meta.author.c_str());
        if(!a.meta.description.empty()) ImGui::TextWrapped("%s",a.meta.description.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Text("%d moves / routines    %d new    %d line edits",pv.moves,pv.added,pv.lines);
        ImGui::Text("%d box edits    %d saved color slots",pv.boxes,pv.slots);
        if(ImGui::Button("Save project")) mp::send(mp::Op::Save,a.meta);
        ImGui::SameLine();
        if(ImGui::Button("Save and close project")) mp::send(mp::Op::Close);
        ImGui::Separator();
        ImGui::Text("Build one pak   /   %s",s.chr.c_str());
        ImGui::TextDisabled("Applied gameplay, boxes and saved colors for this fighter");
        static int boss=0;
        static std::string scope;
        static std::vector<std::string> versions;
        static std::set<std::string> chosen;
        std::string selectedScope=std::to_string(a.meta.id)+"/"+s.chr;
        if(ImGui::IsWindowAppearing() || scope!=selectedScope) {
          scope=selectedScope;chosen.clear();versions.clear();boss=0;
          try {
            versions=project_pack::choices(mp::home(a.meta.id)/"scripts"/"export"/s.chr/"legs",s.chr);
            std::set<std::string> seen;
            for(const auto& f:versions)if(seen.insert(project_pack::legId(f)).second)chosen.insert(f);
          }catch(...){versions={"!"};}
        }
        if(s.chr=="SOL"){
          ImGui::SetNextItemWidth(238*S);
          ImGui::Combo("Script base",&boss,"Standard\0Arcade boss\0Arcade EX boss\0\0");
          if(boss)ImGui::TextWrapped("Uses Sol's installed boss scripts. A move edit replaces that entire boss state. Offline only.");
        }
        const bool broken=!versions.empty() && versions.front()=="!";
        if(broken)ImGui::TextWrapped("The project animation folder could not be read.");
        else if(!versions.empty()) {
          ImGui::Text("Animations included   %d",int(chosen.size()));
          ImGui::TextDisabled("Newest version of each clip is selected by default.");
          if(chosen.empty())ImGui::TextWrapped("This build will skip all exported animations and their attached effects.");
          if(ImGui::BeginChild("##legVersions",ImVec2(410*S,(std::min)(4,int(versions.size()))*ImGui::GetFrameHeightWithSpacing()+5*S),true)){
            for(auto& f:versions){
              bool include=chosen.count(f)!=0;
              const auto clip=project_pack::legId(f);
              const auto revision=f.substr(clip.size()+6,f.size()-clip.size()-12);
              const auto label=clip+"   /   version "+revision+"##"+f;
              if(ImGui::Checkbox(label.c_str(),&include)){
                for(auto& other:versions)if(project_pack::legId(f)==project_pack::legId(other))chosen.erase(other);
                if(include)chosen.insert(f);
              }
              if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",f.c_str());
            }
          }
          ImGui::EndChild();
        }
        else ImGui::TextWrapped("No animation files for this fighter yet. For a temporary pose, export the animation before building. Applied script edits are included separately.");
        ImGui::BeginDisabled(broken || s.object>=0);
        if(ImGui::Button("Save and export pak"))mp::build(a.meta,side,s.chr,boss,{chosen.begin(),chosen.end()});
        ImGui::EndDisabled();
        if(pv.matchingExport(a.meta.id,s.chr,boss)) {
          ImGui::SameLine();
          if(ImGui::SmallButton("Copy folder"))ImGui::SetClipboardText(pv.lastExport.c_str());
        }
        if(ImGui::SmallButton("Check installed build"))mp::checkBuild(a.meta,s.chr,boss);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Compare this fighter's latest export for the selected script base with what Strive loaded. Unsaved edits are ignored.");
      } else {
        ImGui::TextUnformatted("Mod projects");
        ImGui::TextWrapped("New projects start empty. Close the project to return to your regular edits in this session.");
      }
      static char name[81]={},author[81]={},version[33]={},description[241]={};
      static bool creating=false;
      if(ImGui::IsWindowAppearing()) creating=false;
      ImGui::Separator();
      if(!creating && ImGui::Button("New project...")) {
        creating=true;
        int n=1;
        do { snprintf(name,sizeof name,"Untitled %d",n++); }
        while(std::any_of(pv.projects.begin(),pv.projects.end(),[](const auto& m){return m.name==name;}));
        author[0]=description[0]=0; snprintf(version,sizeof version,"1.0");
      }
      if(creating) {
        ImGui::PushItemWidth(width-95*S);
        ImGui::InputText("Name",name,sizeof name,ImGuiInputTextFlags_AutoSelectAll);
        ImGui::InputText("Author",author,sizeof author);
        ImGui::InputText("Version",version,sizeof version);
        ImGui::InputText("Description",description,sizeof description);
        ImGui::PopItemWidth();
        if(ImGui::Button("Create and open")) {mp::send(mp::Op::New,{0,name,author,version,description});creating=false;}
        ImGui::SameLine();
        if(ImGui::Button("Cancel")) creating=false;
      } else if(!pv.projects.empty()) {
        ImGui::TextDisabled("Open project");
        if(ImGui::BeginChild("##list",ImVec2(width,(std::min)(6,int(pv.projects.size()))*ImGui::GetFrameHeightWithSpacing()+4*S),true)) {
          for(const auto& m:pv.projects) {
            ImGui::PushID(m.id);
            const bool mine=m.id==a.meta.id;
            if(ImGui::Selectable(m.name.c_str(),mine,ImGuiSelectableFlags_DontClosePopups) && !mine) mp::send(mp::Op::Open,m);
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s   %s\n%s",m.name.c_str(),m.version.c_str(),m.author.c_str(),m.description.c_str());
            ImGui::PopID();
          }
        }
        ImGui::EndChild();
      }
      ImGui::EndDisabled();
      ImGui::Separator();
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+width);
      ImGui::TextDisabled("Switching saves gameplay changes and starts a fresh Undo history. Close the Color editor before switching.");
      if(pv.busy) ImGui::TextDisabled("Working...");
      else if(!pv.status.empty()) ImGui::TextWrapped("%s",pv.status.c_str());
      ImGui::PopTextWrapPos();
      ImGui::PopID();
      ImGui::EndPopup();
    }
