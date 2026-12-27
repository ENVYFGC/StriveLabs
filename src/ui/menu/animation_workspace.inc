    // Quick and Advanced both edit this one capture. Nothing is translated
    // between modes, including pending paths and the two history stacks.
    struct AnimationDrawing {
      int end=-1,start=-1,mode=0,count=0,limit=0,preview=0,last=-1;
      bool drawing=false,sent=false;
      float w=0,h=0,timer=0;
      animation_workspace::Stroke line;
      animation_workspace::PathResult result;
    };
    struct AnimationSession {
      AnimationDrawing path;
      bool followStrike=false,separateSmear=false,armKeys=true;
      int armAction=0,legAction=0;
      unsigned id=0;
      box_editor::pose::Plan base;
      animation_workspace::Draft edit;
      animation_workspace::Track before;
      bool rings=false,tracks=false;
      pose_guide::AxisDrag axis;
      int keyFrom=-1;
      int frame=-1,last=-1,joint=4,drag=-1,grab=-1,scope=1,exit=0;
      bool loop=false,ghost=true,reach=true,guide=true,live=true;
      float elapsed=0,miss=0;
      ImVec2 down;
      animation_workspace::Pose start{};
      pose_guide::V offset;
      std::string msg;
      char name[49]{};
    };
    static AnimationSession& animationSession(){
      static AnimationSession session;
      return session;
    }
    // Keep the primary buttons accessible at every scroll position. Reserve a
    // second row when the longest possible labels need it at this font size.
    static float actionBarHeight(float width) {
      const auto& style=ImGui::GetStyle();
      auto button=[&](const char* label){
        return ImGui::CalcTextSize(label).x + 2*style.FramePadding.x + style.ItemSpacing.x;
      };
      const float widest=(std::max)(button("Export machine pose"),button("Export body + weapon"));
      const float row=button("Apply pose")+widest+button("Undo applied")+button("Redo");
      return (row+1.f<=width?1.f:2.f)*ImGui::GetFrameHeightWithSpacing()+2.f;
    }
    // Switch from the scrolling controls to their sibling action bar. The
    // caller ends whichever child is open, including on an early return.
    static void beginActionBar(float height) {
      const auto pos=ImGui::GetWindowPos();
      const auto size=ImGui::GetWindowSize();
      ImGui::EndChild();
      const float gap=ImGui::GetStyle().ItemSpacing.y;
      const float y=pos.y+size.y+gap;
      ImGui::GetWindowDrawList()->AddLine({pos.x,y-gap*.5f},{pos.x+size.x,y-gap*.5f},ImGui::GetColorU32(ImGuiCol_Separator));
      ImGui::SetCursorScreenPos({pos.x,y});
      ImGui::BeginChild("be_actions",{size.x,(std::max)(1.f,height-gap)},false);
    }
    void animate(bool advanced,float actionHeight=0.f) {
      namespace aw=animation_workspace;
      namespace pg=pose_guide;
      namespace po=box_editor::pose;
      auto& e=animationSession();
      static aw::Key copied;
      static std::vector<aw::Saved> library;
      static int selected=-1;
      auto folder=mod_projects::root/"Pose library";
      const auto h=pg::history();
      const bool freeView=recolor_test::soloCamera();
      const pg::Camera view=freeView?pg::readView():pg::Camera{};
      auto projectSample=[&](const pg::Sample& original){
        return pg::forDisplay(original,view,h.restoredCamera.get());
      };
      if(h.id!=e.id) {e=AnimationSession{};e.id=h.id;}
      auto& edit=e.edit;auto& track=edit.track;
      const auto gold=editorInk({1.f,.81f,.33f,1}),mint=editorInk({.54f,.92f,.87f,1});
      auto play=[](){ModMenu::instance().click(MenuClick{MenuClick::Type::TlPlay});};
      auto next=[&](int action) {
        if(action==1) {pg::stop();return;}
        pg::start(side,mv.paused?s.state:std::string());
        if(mv.paused)play();
      };
      auto action=[&](int n) {
        if(track.keys.empty() && edit.past.empty() && edit.future.empty() && e.path.end<0) {next(n);return true;}
        e.exit=n;e.loop=false;return false;
      };
      auto title=[&](){
        if(auto label=label_of(h.move);label && !label->empty())return *label;
        auto name=h.move;
        if(name=="NmlAtk5CNear")return std::string("c.S");
        if(name=="NmlAtk5CFar")return std::string("f.S");
        if(!name.starts_with("NmlAtk"))return name;
        auto part=name.substr(6);
        bool air=part.starts_with("Air");
        if(air)part.erase(0,3);
        if(part.size()!=2 || part[0]<'1' || part[0]>'9' || part[1]<'A' || part[1]>'E')return name;
        std::string out=air?"j.":"";
        if(!air || part[0]!='5')out+=part[0];
        return out+"PKSHD"[part[1]-'A'];
      };
      ImGui::TextColored(mint,"P%d   %s",side+1,s.chr.c_str());
      if(!h.move.empty()){
        fitNext(title().c_str());
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(gold,"%s",title().c_str());
      ImGui::PopTextWrapPos();
      if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",h.move.c_str());
        fitNext("Change move");
        if(ImGui::SmallButton("Change move") && action(2))return;
      }
      fitNext("Back to boxes");
      if(ImGui::SmallButton("Back to boxes") && action(1))return;
      const bool onRight=f.o.x+f.w*.5f>io.DisplaySize.x*.5f;
      const char* movePanel=onRight?"Move panel left":"Move panel right";
      fitNext(movePanel);
      if(ImGui::SmallButton(movePanel)){posePanel.manual=true;posePanel.right=!onRight;posePanel.place=true;}
      if(po::replayingWeapon()){
        ImGui::TextColored(mint,"Weapon replay active");
        fitNext("Stop weapon replay");
        if(ImGui::SmallButton("Stop weapon replay"))po::stopWeapon();
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Restore the original weapon clips. Body edits remain applied.");
      }
      if(e.exit) {
        ImGui::TextWrapped("Discard this draft and its edit history? Saved poses and exports stay on disk.");
        if(ImGui::Button("Discard and continue")) {next(e.exit);return;}
        ImGui::SameLine();if(ImGui::Button("Keep editing"))e.exit=0;
        return;
      }
      ImGui::Separator();
      if(h.move.empty() || h.move!=s.selected || h.fighter!=s.move_owner) {
        ImGui::TextWrapped("Perform an attack to capture it. The fight pauses on the first active frame when timing is known.");
        if(mv.paused && ImGui::Button("Resume capture"))play();
        return;
      }
      const bool pendingReplay=s.playback==box_editor::SideView::Playback::Unconfirmed;
      if(!mv.paused && h.waiting && h.last<0 && s.state==h.move && s.sel_frames.now>=int(h.frames.size()))
        ImGui::TextWrapped("This frame falls outside the 360-frame capture window. Try an earlier section or a different move.");
      if(pendingReplay)ImGui::TextWrapped("Live replay unconfirmed. To check the script edit, save the project, export a pak and install it before restarting Training.");
      if(s.playback==box_editor::SideView::Playback::Preparing)ImGui::TextDisabled("Preparing edit...");
      if(!mv.paused) {
        if(!v.status.empty())ImGui::TextWrapped("%s",v.status.c_str());
        e.path={};e.loop=false;
        if(h.waiting && h.target>=0) {
          if(pendingReplay) ImGui::TextWrapped("Cancel the pause if the edited move does not play.");
          else ImGui::Text("Repeat the move to pause on F%d.",h.target+1);
          if(ImGui::Button("Cancel pause"))pg::cancelWait();
        } else if(ImGui::Button("Pause fight"))play();
        return;
      }
      const auto notice=pg::replayMessage(h);
      if(!notice.empty())
        ImGui::TextWrapped("%s Check your stance or try another sprite before saving.",notice.c_str());
      if(ImGui::SmallButton("Resume")) {e.path={};e.loop=false;play();return;}
      fitNext("Step 1 frame");ImGui::BeginDisabled(h.detached || e.path.end>=0);
      if(ImGui::SmallButton("Step 1 frame")) {e.loop=false;ModMenu::instance().click(MenuClick{MenuClick::Type::TlStep});}
      ImGui::EndDisabled();
      const bool machine=h.fighter=="BED";
      const auto shortcut=[&](int key){
        return e.path.end<0 && e.drag<0 && e.axis.axis<0 && e.keyFrom<0 && !ImGui::IsMouseDown(0) &&
               !ImGui::IsAnyItemActive() && editor_keys::pressed(key);
      };
      const bool machineReady=!machine || (v.side[1-side].present && !v.side[1-side].move_owner.empty() && v.side[1-side].move_owner!="BED");
      if(machineReady && shortcut(binds::ANIM_LIVE))e.live=!e.live;
      if(shortcut(binds::ANIM_GUIDES))e.guide=!e.guide;
      if(advanced && shortcut(binds::ANIM_TRACKS))e.tracks=!e.tracks;
      if(advanced && shortcut(binds::ANIM_GHOST))e.ghost=!e.ghost;
      if(advanced && shortcut(binds::ANIM_RINGS)){e.rings=!e.rings;if(e.rings)e.guide=true;}
      if(advanced || freeView) {
        fitNext(freeView?"Exit camera":"Free camera");
        ImGui::BeginDisabled(e.path.end>=0 || recolor_test::isOpen());
        if(ImGui::SmallButton(freeView?"Exit camera":"Free camera"))pg::requestView=true;
        ImGui::EndDisabled();
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Drag empty space to orbit, right drag to pan, wheel to zoom.");
      }
      if(advanced){
        fitNext("Tracks");ImGui::Checkbox("Tracks",&e.tracks);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Show hitbox and hurtbox counts. Drag a gold key to another captured pose.");
      } else {
        fitNext("Live    ");
        ImGui::BeginDisabled(!machineReady);
        ImGui::Checkbox("Live",&e.live);
        ImGui::EndDisabled();
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Preview this pose on the paused fighter.");
        if(e.loop){
          fitNext("Stop loop");
          if(ImGui::SmallButton("Stop loop"))e.loop=false;
        }
      }
      const bool tracks=advanced && e.tracks;
      const bool rings=advanced && e.rings;
      const auto& cells=s.sel_frames.cells;
      ex_rotations(!track.keys.empty() || e.path.end>=0);
      if(h.last<0 || h.unavailable || cells.empty() || s.sel_frames.total<1) {
        e.path={};
        if(h.unavailable && h.fighter=="BED")
          ImGui::TextWrapped("No machine arm rig on this frame. Capture the attack with the machine visible.");
        else if(h.unavailable && h.fighter=="ZAT")
          ImGui::TextWrapped("No verified body on this frame. Try a frame with Zato visible.");
        else if(h.unavailable)
          ImGui::TextWrapped("No visible body on this frame. Step forward or try a different frame on replay.");
        else ImGui::TextWrapped("Waiting for a sprite. Step forward or replay the move.");
        if(h.unavailable && s.sel_frames.now>0){
          const int prior=pg::capturedIn(h,s.sel_frames.cells,0,int(s.sel_frames.cells.size()),s.sel_frames.now-1,s.sel_frames.now);
          if(prior>=0){
            const std::string choice="Catch F"+std::to_string(prior+1)+" on next play";
            if(ImGui::SmallButton(choice.c_str())){pg::catchAt(prior);play();}
          }
        }
        return;
      }
      int total=(std::min)(360,s.sel_frames.total);
      if(e.last<0 || e.base.before!=s.sel_code || e.base.state!=s.selected ||
         e.base.fighter!=s.move_owner || e.base.version!=s.move_version) {
        auto base=po::inspectAnimation(s);
        if(!base.error.empty()){
          if(!po::ex::controls(s).empty()){
            ImGui::TextWrapped("Use the EX controls above to edit this script. Command timing stays the same.");
            project_menu(true);
          }else ImGui::TextWrapped("%s",base.error.c_str());
          return;
        }
        if(!aw::keepCursor(e.base,base,e.frame,total)) e.last=-1;
        e.base=std::move(base);edit={};e.path={};e.drag=-1;e.axis={};e.keyFrom=-1;e.loop=false;e.msg.clear();
      }
      if(e.last!=h.last) {e.axis={};e.keyFrom=-1;e.last=h.last;e.frame=h.last;e.drag=-1;e.loop=false;}
      const int visible=int(e.base.original.size());
      if(!machineReady)
        ImGui::TextWrapped("Choose a different opponent for live preview. You can still export the machine pose.");
      if(visible<2 || visible>int(cells.size()) || (!e.base.opening && visible!=int(cells.size())))return;
      if(e.base.sharedStart>0 && e.base.sharedStart<visible)
        ImGui::TextWrapped(e.base.splitAttack?"Showing the standard attack. Both paths share recovery from F%d.":"Both startups use the attack from F%d. Earlier poses are read-only.",cells[e.base.sharedStart].first+1);
      if(e.base.opening) {
        total=(std::min)(total,cells[visible-1].first+cells[visible-1].dur);
        if(total<1)return;
        if(e.frame>=total)e.frame=total-1;
        ImGui::TextWrapped(machine?"Machine opening through F%d.":
          e.base.keysOnly?"Animation keys through F%d. Edits stop before the move branches.":
          e.base.branchScript?"First route through F%d. The next sprite resets the pose.":
          e.base.checkedTail?"Opening through F%d. The next sprite resets the pose.":
          "Upper body through F%d. The next sprite resets the pose.",cells[visible-1].first);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("The next pose resets before the timing changes. Effects and hitboxes stay unchanged.");
      }
      if(e.frame<0 || e.frame>=total)return;
      auto cellAt=[&](int frame){
        for(int i=0;i<visible;++i)
          if(frame>=cells[i].first && frame<cells[i].first+cells[i].dur)return i;
        return -1;
      };
      int first=-1,last=-1;
      for(int i=0;i<total;++i) if(h.frames[i]){if(first<0)first=i;last=i;}
      if(first<0){
        if(e.base.opening && ImGui::Button("Capture opening next play")){pg::catchAt(0);play();}
        return;
      }

      if(shortcut(binds::ANIM_LOOP) && (e.loop || (advanced && first!=last))){
        e.loop=!e.loop;e.elapsed=0;if(e.loop)e.frame=first;
      }
      if(e.loop && !ImGui::IsMouseDown(0)) {
        e.elapsed+=io.DeltaTime*15.f;
        if(e.elapsed>=1) {
          e.elapsed=std::fmod(e.elapsed,1.f);
          int k=e.frame;do {k=k>=last?first:k+1;}while(!h.frames[k]);e.frame=k;
        }
      }
      ImGui::Separator();
      auto* bar=ImGui::GetWindowDrawList();
      ImVec2 origin=ImGui::GetCursorScreenPos();
      const float labelWidth=tracks?68*S:0.f;
      const float barHeight=(tracks?84.f:48.f)*S;
      const float full=ImGui::GetContentRegionAvail().x,w=full-labelWidth,dx=w/total;
      if(w<1)return;
      ImGui::InvisibleButton("##keys",ImVec2(full,barHeight));
      if(tracks){
        const char* lanes[]={"Pose","Keys","Hit","Hurt"};
        for(int r=0;r<4;r++)
          bar->AddText({origin.x,origin.y+(5.f+20.f*r)*S},ImGui::ColorConvertFloat4ToU32(editorInk({.78f,.835f,.87f,1.f})),lanes[r]);
        origin.x+=labelWidth;
      }
      const int pointerFrame=aw::scrub(io.MousePos.x-origin.x,io.MousePos.y-origin.y,w,barHeight,total);
      const int pointerCell=pointerFrame>=0?cellAt(pointerFrame):-1;
      if(e.path.end<0 && pointerCell>=0 && (ImGui::IsItemHovered() || ImGui::IsItemActive())) {
        const auto& at=cells[pointerCell];
        if(ImGui::IsItemHovered()){
          const char* phases[]={"Startup","Active","Attack without hitbox","Recovery","Can act"};
          const char* phase=at.phase>=0 && at.phase<5?phases[at.phase]:"Pose";
          ImGui::BeginTooltip();
          ImGui::Text("F%d   %s   /   Pose F%d-%d",pointerFrame+1,phase,at.first+1,at.first+at.dur);
          if(at.hits>=0 && at.hurts>=0)ImGui::Text("Hitboxes %d    Hurtboxes %d",at.hits,at.hurts);
          else ImGui::TextDisabled("Box data unavailable");
          ImGui::TextDisabled("%s",advanced && track.keys.count(pointerCell)?"Drag the gold key to move this pose edit":
            h.frames[pointerFrame]?"Drag to scrub":"Select to pause on the next play");
          ImGui::EndTooltip();
        }
        if(ImGui::IsItemActivated()){
          e.keyFrom=-1;
          const float mid=origin.x+dx*(at.first+at.dur*.5f);
          if(advanced && track.keys.count(pointerCell) && std::abs(io.MousePos.x-mid)<9*S &&
             std::abs(io.MousePos.y-origin.y-35*S)<9*S)e.keyFrom=pointerCell;
        }
        if(ImGui::IsItemActive()){e.loop=false;if(e.keyFrom<0)e.frame=pointerFrame;}
      }
      if(!advanced)e.keyFrom=-1;
      if(e.keyFrom>=0 && !ImGui::IsMouseDown(0)){
        if(ImGui::IsMouseReleased(0) && pointerCell>=0 && e.path.end<0){
          if(pointerCell==e.keyFrom)e.frame=pointerFrame;
          else if(!h.frames[pointerFrame] || !pg::sameCell(cells[pointerCell].sprite,h.frames[pointerFrame]->sprite))
            e.msg="Capture the destination frame before moving a key.";
          else {
            auto old=track;
            e.msg=aw::moveKey(e.base,track,e.keyFrom,pointerCell);
            if(e.msg.empty()){edit.save(old);e.frame=pointerFrame;}
          }
        }
        e.keyFrom=-1;
      }
      for(int i=0;i<visible && cells[i].first<total;++i) {
        auto& c=cells[i];
        float x=origin.x+c.first*dx,r=x+(std::min)(c.dur,total-c.first)*dx;
        auto color=c.phase==1?IM_COL32(192,82,63,230):c.phase==0?IM_COL32(43,140,121,230):c.phase==2?IM_COL32(171,126,49,225):IM_COL32(69,90,116,230);
        bar->AddRectFilled({x,origin.y+5*S},{(std::max)(x+.5f,r-1),origin.y+23*S},color);
        if(r-x>34*S)bar->AddText({x+4*S,origin.y+5*S},IM_COL32_WHITE,std::to_string(c.first+1).c_str());
        if(tracks){
          for(int n=0;n<2;n++){
            int count=n?c.hurts:c.hits;
            float y=origin.y+(45+20*n)*S;
            auto fill=count<0?IM_COL32(95,91,84,175):!count?IM_COL32(57,62,71,135):
              n?IM_COL32(40,119,94,230):IM_COL32(173,71,62,238);
            bar->AddRectFilled({x,y},{(std::max)(x+.5f,r-1),y+17*S},fill);
            if(r-x>22*S && count)bar->AddText({x+4*S,y},IM_COL32_WHITE,count<0?"?":std::to_string(count).c_str());
          }
        }
        bool drop=e.keyFrom>=0 && pointerCell==i && e.keyFrom!=i;
        if(track.keys.count(i) || drop) {
          float c0=(x+r)*.5f,y=origin.y+35*S,a=5*S;
          bar->AddQuadFilled({c0-a,y},{c0,y-a},{c0+a,y},{c0,y+a},drop?IM_COL32(255,255,255,174):IM_COL32(255,211,92,255));
        }
      }
      for(int i=0;i<total;++i) if(h.frames[i] || i==e.frame) {
        float x=origin.x+dx*(i+.5f);
        if(h.frames[i])bar->AddLine({x-dx*.45f,origin.y+25*S},{x+dx*.45f,origin.y+25*S},IM_COL32(142,238,230,240),2*S);
        if(i==e.frame)bar->AddLine({x,origin.y},{x,origin.y+barHeight-2*S},IM_COL32(252,233,176,250),2*S);
      }
      int idx=cellAt(e.frame);if(idx<0)return;
      ImGui::BeginDisabled(e.path.end>=0);
      if(ImGui::SmallButton("<") || shortcut(binds::ANIM_BACK)){e.frame=(std::max)(0,e.frame-1);e.loop=false;}
      ImGui::SameLine();
      if(ImGui::SmallButton(">") || shortcut(binds::ANIM_FORWARD)){e.frame=(std::min)(total-1,e.frame+1);e.loop=false;}
      ImGui::EndDisabled();
      idx=cellAt(e.frame);if(idx<0)return;
      auto& cell=cells[idx];
      fitNext("Frame 000    Pose F000-000");
      ImGui::Text("Frame %d    Pose F%d-%d",e.frame+1,cell.first+1,cell.first+cell.dur);
      if(ImGui::IsItemHovered())ImGui::SetTooltip("%s   /   One edit changes this whole pose.",cell.sprite.c_str());
      if(e.path.end<0){
        if(e.frame!=h.last && h.last>=0 && h.last<total){
          fitNext("Back to F000");
          if(ImGui::SmallButton(("Back to F"+std::to_string(h.last+1)).c_str())){e.frame=h.last;e.loop=false;return keepPoseScroll();}
        }
        const auto pauseLabel=frame_pause::label(e.frame);
        if(ImGui::SmallButton(pauseLabel.c_str()) || shortcut(binds::ANIM_PAUSE_TARGET)) {pg::catchAt(e.frame);play();return;}
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Resumes Training. Repeat the move to catch this frame.");
      }
      bool hasDraft=!track.keys.empty();
      bool compare=false;
      if(e.path.end<0){
        fitNext("Hold to compare");
        ImGui::BeginDisabled(!hasDraft);
        ImGui::SmallButton("Hold to compare");compare=ImGui::IsItemActive();
        ImGui::EndDisabled();
      }
      // The first running sample can still show the previous sprite.
      // Within this exact held cel, anchor to the settled fighter. Never
      // substitute another occurrence of a reused sprite or an unseen frame.
      const bool sameHold=h.last>=cell.first && h.last<cell.first+cell.dur &&
        h.last>=0 && h.last<int(h.frames.size()) && h.frames[h.last] && pg::sameCell(cell.sprite,h.frames[h.last]->sprite) &&
        h.frames[e.frame] && pg::sameCell(cell.sprite,h.frames[e.frame]->sprite) &&
        !h.detached && !h.waiting && !h.unavailable && s.state==h.move && !e.loop;
      const auto snap=h.frames[sameHold?h.last:e.frame];
      const bool captured=snap && pg::sameCell(cell.sprite,snap->sprite);
      const bool editableCell=idx>=e.base.sharedStart || (e.base.splitAttack && idx+1<e.base.sharedStart);
      const bool canKey=captured && editableCell && idx+1<visible && !e.loop && !compare;
      if(e.path.end>=0)ImGui::TextDisabled("Right-click to cancel the path.");
      else if(!captured)ImGui::TextWrapped("Use Pause next play, then repeat the move to edit this frame.");
      else if(idx+1==visible)ImGui::TextDisabled("This pose resets the move. Pick an earlier frame.");
      else if(compare)ImGui::TextColored(mint,"Current move without draft keys");
      else if(e.frame!=h.last && sameHold)ImGui::TextDisabled("Same pose as paused F%d. Edits affect F%d-%d.",h.last+1,cell.first+1,cell.first+cell.dur);
      else if(e.frame!=h.last || e.loop)ImGui::TextDisabled("Guide preview. Fighter paused at F%d.",h.last+1);
      else if(!hasDraft && pendingReplay)ImGui::TextColored(gold,"Applied to script");
      else if(!hasDraft && s.playback==box_editor::SideView::Playback::Ready && notice.empty())
        ImGui::TextColored(mint,"Ready to replay");
      else if(!hasDraft && e.base.original[idx]==po::Pose{})ImGui::TextWrapped(e.reach?"Drag a wrist or ankle ring. Drag a dot to rotate.":"Drag a dot to rotate the joint.");
      else if(hasDraft)ImGui::TextColored(gold,"Draft   /   %d %s edited",int(track.keys.size()),track.keys.size()==1?"pose":"poses");
      else ImGui::TextDisabled("Current pose. Drag a joint to edit it.");
      std::vector<aw::Pose> rows;
      if(!aw::evaluate(e.base,track,rows))return;
      auto& path=e.path;
      if(path.end>=0) {
        auto cancel=[&](const char* msg){e.frame=path.start;path={};e.msg=msg;};
        const int begin=cellAt(path.start);
        if(begin<0 || !h.frames[path.start] || h.detached || h.waiting || s.state!=h.move || path.w!=io.DisplaySize.x ||
           path.h!=io.DisplaySize.y || !mv.paused) {
          cancel("Path stopped. Pause on the move again.");return;
        }
        const int end=path.end;
        poseOwnsMouse=true;
        const auto anchor=projectSample(*h.frames[path.start]);
        const int point=aw::pathPoint(end,anchor);
        const auto from=aw::pixel(anchor,rows[begin],point,path.w,path.h);
        auto* pen=ImGui::GetBackgroundDrawList();
        const auto ink=IM_COL32(255,212,100,255),dark=IM_COL32(8,15,22,220),green=IM_COL32(128,245,225,255);
        auto xy=[](pg::V v){return ImVec2(v.x,v.y);};
        auto line=[&](pg::V a,pg::V b,ImU32 c) {
          pen->AddLine(xy(a),xy(b),dark,4*S);pen->AddLine(xy(a),xy(b),c,2*S);
        };
        auto label=[&](pg::V a,int f,ImU32 color) {
          pen->AddCircleFilled(xy(a),6*S,dark);pen->AddCircleFilled(xy(a),4*S,color);
          auto str="F"+std::to_string(f+1);
          pen->AddText({a.x+8*S+1,a.y-18*S+1},dark,str.c_str());
          pen->AddText({a.x+8*S,a.y-18*S},color,str.c_str());
        };
        if(path.mode==0) {
          ImGui::TextColored(gold,"%s path from F%d",end>=12?"Ankle":point==end?"Wrist":"Fist",path.start+1);
          ImGui::SetNextItemWidth(155*S);
          ImGui::SliderInt("Following poses",&path.count,1,path.limit,"%d",ImGuiSliderFlags_AlwaysClamp);
          path.count=std::clamp(path.count,1,path.limit);
        }
        const int finish=begin+path.count,goal=cells[finish].first;
        const auto at=[&](int i) {return i==begin?path.start:cells[i].first;};
        auto& stroke=path.line;
        auto& result=path.result;
        int preview=begin;
        if(path.mode==0) {
          ImGui::TextWrapped("Drag from the gold dot to F%d. Training steps forward to collect missing poses.",goal+1);
          if(!path.drawing && ImGui::IsMouseClicked(0) && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)
              && std::hypot(io.MousePos.x-from.x,io.MousePos.y-from.y)<24*S) {
            path.drawing=true;stroke={};stroke.add(from);
          }
          if(path.drawing) {
            if(ImGui::IsMousePosValid() && io.MousePos.x>=0 && io.MousePos.y>=0 &&
               io.MousePos.x<path.w && io.MousePos.y<path.h)
              stroke.add({io.MousePos.x,io.MousePos.y,0},ImGui::IsMouseDown(0)?1.5f*S:.01f);
            if(!ImGui::IsMouseDown(0)) {
              path.drawing=false;
              if(stroke.length()>6*S) {path.mode=1;path.last=-1;path.timer=0;}
              else stroke={};
            }
          }
        } else if(path.mode==1) {
          ImGui::Text("Collecting poses   F%d / F%d",h.last+1,goal+1);
          if(path.last!=h.last) {
            if(path.last>h.last){cancel("The move restarted. No keys added.");return;}
            path.timer=0;path.last=h.last;path.sent=false;
          }
          path.timer+=io.DeltaTime;
          if(path.timer>2.f) {cancel("Capture stalled. No keys added.");return;}
          if(path.timer>.12f && h.last<goal && !path.sent) {
            ModMenu::instance().click(MenuClick{MenuClick::Type::TlStep});path.sent=true;
          }
          if(path.timer>.16f && h.last>=goal) {
            std::vector<aw::PathRow> samples;
            std::vector<pg::Sample> views;views.reserve(finish-begin+1);
            for(int i=begin;i<=finish;i++) {
              int f=at(i);
              auto* q=h.frames[f].get();
              if(!q || !pg::sameCell(cells[i].sprite,q->sprite)) {
                cancel("Missing a sprite. Shorten the path or recapture.");return;
              }
              views.push_back(projectSample(*q));samples.push_back({i,f,&views.back()});
            }
            result=aw::trace(e.base,track,stroke,samples,end,path.w,path.h);
            if(!result.error.empty()) {auto err=result.error;cancel(err.c_str());return;}
            path.mode=2;path.preview=path.count;
          }
        } else {
          ImGui::TextColored(mint,"%d new poses   F%d to F%d",path.count,path.start+1,goal+1);
          ImGui::SetNextItemWidth(155*S);
          ImGui::SliderInt("Preview pose",&path.preview,0,path.count,"%d",ImGuiSliderFlags_AlwaysClamp);
          path.preview=std::clamp(path.preview,0,path.count);
          preview=begin+path.preview;
          ImGui::SameLine();ImGui::Text("F%d",at(preview)+1);
          if(result.worst>8*S)
            ImGui::TextColored(gold,"Closest reach at F%d is %.0f px away.",result.worstFrame+1,result.worst);
          else ImGui::Text("Largest guide error   %.1f px",result.worst);
          ImGui::TextWrapped("Gold shows your stroke. Mint shows reachable poses. The fighter stays on F%d.",h.last+1);
          if(ImGui::Button("Keep keys")) {
            auto old=track;track=std::move(result.keys);edit.save(old);
            e.frame=at(preview);path={};e.msg="Path added to draft. Undo draft removes the stroke.";return;
          }
          ImGui::SameLine();
          if(ImGui::Button("Redraw")){path.mode=0;path.line={};path.result={};return;}
          ImGui::SameLine();
        }
        if(ImGui::Button("Cancel path") || ImGui::IsMouseClicked(1)) {cancel("Path cancelled. Draft unchanged.");return;}
        for(int i=begin;i<=finish;i++) {
          float x=origin.x+dx*(at(i)+.5f);
          bar->AddLine({x,origin.y+28*S},{x,origin.y+43*S},i==preview?green:ink,2*S);
        }
        for(size_t i=1;i<stroke.points.size();i++)line(stroke.points[i-1],stroke.points[i],ink);
        if(path.mode!=1 && h.frames[at(preview)]) {
          if(path.mode==2 && !aw::evaluate(e.base,result.keys,rows)){cancel("Path changed.");return;}
          auto model=projectSample(*h.frames[at(preview)]);
          auto joints=pg::rotate(model,rows[preview]);
          auto project=[&](int j){auto p=model.project(joints[j].p);return pg::V{p.x*path.w,p.y*path.h,0};};
          for(int j=0;j<pg::points;j++) {
            int k=pg::parent[j];
            if(k>=0 && joints[k].ok && joints[j].ok && pg::childOf(j,end-4))
              line(project(k),project(j),green);
          }
        }
        pen->AddCircle(xy(from),10*S,dark,24,5*S);
        pen->AddCircle(xy(from),10*S,ink,24,2*S);
        if(stroke.points.empty())label(from,path.start,ink);
        else for(int i=begin;i<=finish;i++) {
          auto p=stroke.at(float(at(i)-path.start)/(goal-path.start));
          if(path.mode!=2)label(p,at(i),ink);
          else {
            auto hit=result.hits[i-begin];
            if((p-hit).length()>8*S)line(p,hit,IM_COL32(255,138,95,255));
            label(hit,at(i),green);
          }
        }
        const int here=cellAt(h.last);
        if(here>=0 && h.frames[h.last]) {
          const auto& orig=h.frames[h.last]->applied;
          const bool show=machineReady && e.live && path.mode!=1 && at(preview)==h.last;
          auto status=po::onFrame(show?h.id:0,h.last,orig,show?rows[here]:orig);
          if(path.mode==2 && at(preview)==h.last && status<0)ImGui::TextDisabled("Guide only. Clip unavailable.");
        }
        return;
      }
      auto values=rows[idx];
      const char* names[]={"Head","Chest","Left shoulder","Right shoulder","Left upper arm","Right upper arm",
        "Left hand","Right hand","Left thigh","Right thigh","Left knee","Right knee","Left foot","Right foot",
        po::ex::forearmName(h.fighter,false),po::ex::forearmName(h.fighter,true)};
      static_assert(std::size(names)==po::count);
      const int jointCount=po::allowsLegs(e.base)?po::count:8;
      const int firstJoint=h.fighter=="BED"?2:0;
      const int available=((1<<jointCount)-1)&~((1<<firstJoint)-1);
      if(e.joint<firstJoint || e.joint>=jointCount){e.joint=4;e.drag=-1;}
      auto commit=[&](int mask,const aw::Pose& pose){
        if(mask&~available){e.msg=firstJoint?"Select machine arms or legs only.":"This opening accepts upper body poses only.";return;}
        auto old=track;track.set(idx,mask,pose);edit.save(old);e.msg.clear();
      };
      bool nearHalfTurn=false;
      if(!captured && (e.drag>=0 || e.axis.axis>=0)){edit.save(e.before);e.drag=-1;e.axis={};}
      if(captured) {
        auto sample=projectSample(*snap);
        if(!compare)po::blendTarget(sample,cells,rows,0,&e.base.bodySamples);
        auto a=pg::rotate(sample,compare?e.base.original[idx]:values,&nearHalfTurn);
        auto screen=[&](pg::V p){auto u=sample.project(p);return ImVec2(u.x*io.DisplaySize.x,u.y*io.DisplaySize.y);};
        auto pos=[&](int j){return screen(a[j].p);};
        auto handle=[&](int j){auto p=a[j].p;return screen(p+(pg::tip(a,j,sample.scale)-p)*(j==0?.24f:.51f));};
        auto* dl=ImGui::GetBackgroundDrawList();
        int hover=-1,endpoint=-1;
        auto dist=[&](ImVec2 p){return std::hypot(io.MousePos.x-p.x,io.MousePos.y-p.y);};
        auto visible=[&](int j){return j>=firstJoint && j<jointCount && a[j].ok &&
          (j==0 || a[pg::ends[j]].ok || j==6 || j==7 || (machine && (j==12 || j==13)));};
        // A drag belongs to the control under the initial press through release.
        // The camera must never consume the same press as a joint or path.
        bool onAxis=false;
        if(e.axis.axis>=0 && (!canKey || !e.guide || !rings || !ImGui::IsMouseDown(0) ||
            e.axis.cell!=idx || e.axis.joint!=e.joint)){
          edit.save(e.before);e.axis={};
        }
        if(e.guide && canKey && rings && a[e.joint].ok && e.drag<0){
          const int j=e.joint;
          const pg::V mouse{io.MousePos.x,io.MousePos.y,0};
          const ImU32 colors[]={IM_COL32(111,231,136,255),IM_COL32(103,177,255,255),IM_COL32(255,106,100,255)};
          const char* letters[]={"Y","Z","X"};
          pg::Ring rings[3];
          int hot=-1,node=-1;
          float closest=8.f*S;
          bool overUI=ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) || ImGui::IsAnyItemActive();
          for(int k=0;k<3;k++){
            rings[k]=pg::makeRing(sample,values,j,k,io.DisplaySize.x,io.DisplaySize.y,(53.f+7*k)*S);
            if(overUI || e.axis.axis>=0)continue;
            int pick=rings[k].pick(mouse,closest);
            if(pick>=0){hot=k;node=pick;}
          }
          if(hot>=0 && ImGui::IsMouseClicked(0) && e.axis.begin(rings[hot],node,j,hot,idx,mouse,values[j][hot])){
            e.before=track;e.start=values;e.msg.clear();
          }
          if(e.axis.axis>=0){
            hot=e.axis.axis;
            if(ImGui::IsMousePosValid()){
              values=e.start;
              values[j][hot]=e.axis.value(mouse,S);
              track=e.before;
              if(values!=e.start)track.set(idx,1<<j,values);
              a=pg::rotate(sample,values,&nearHalfTurn);
            }
          }
          if(hot>=0){
            onAxis=true;
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("%s    Local %s    %d deg",names[j],letters[hot],values[j][hot]);
          }
          for(int k=0;k<3;k++)if(rings[k].valid){
            ImVec2 pts[pg::Ring::count];
            int extreme=0;
            for(int n=0;n<pg::Ring::count;n++){
              auto p=rings[k][n];pts[n]={p.x,p.y};
              if(p.x*.65f-p.y>pts[extreme].x*.65f-pts[extreme].y)extreme=n;
            }
            dl->AddPolyline(pts,pg::Ring::count,IM_COL32(7,9,16,185),ImDrawFlags_Closed,5*S);
            dl->AddPolyline(pts,pg::Ring::count,colors[k],ImDrawFlags_Closed,(k==hot?3.8f:1.75f)*S);
            // Use different points on each ring so edge-on labels don't stack.
            int mark=(extreme+pg::Ring::count*k/3)%pg::Ring::count;
            auto l=pts[mark];auto size=ImGui::CalcTextSize(letters[k]);
            dl->AddCircleFilled(l,9*S,IM_COL32(7,9,16,240),20);
            dl->AddText({l.x-size.x*.5f,l.y-size.y*.5f},colors[k],letters[k]);
          }
          if(hot>=0){
            auto center=e.axis.axis>=0?e.axis.start:rings[hot][node];
            auto dir=e.axis.axis>=0?e.axis.direction:rings[hot].tangent(node);
            auto left=center-dir*(22*S),right=center+dir*(22*S);
            dl->AddLine({left.x,left.y},{right.x,right.y},IM_COL32_WHITE,2.5f*S);
          }
        }
        if(!onAxis && e.guide && canKey && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) && !ImGui::IsAnyItemActive()) {
          float best=15*S;
          for(int j=0;j<po::count;++j) if(visible(j) && dist(handle(j))<best) {
            best=dist(handle(j));hover=j;
          }
          if(e.reach) for(int j:{6,7,12,13}) if(j<jointCount && a[j].ok && a[j-2].ok && a[j-4].ok && dist(pos(j))<best) {
            best=dist(pos(j));hover=j-2;endpoint=j;
          }
          if(hover>=0 && e.drag<0) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("%s",endpoint>=0?(endpoint>=12?"Drag ankle":"Drag wrist"):names[hover]);
            if(ImGui::IsMouseClicked(0)) {
              e.drag=e.joint=hover;e.grab=endpoint;e.down=io.MousePos;e.start=values;e.before=track;
              if(endpoint>=0) {auto v=pos(endpoint);e.offset={v.x-e.down.x,v.y-e.down.y,0};}
              e.msg.clear();
            }
          }
        }
        if(e.drag>=0) {
          if(!ImGui::IsMouseDown(0) || !canKey) {edit.save(e.before);e.drag=-1;}
          else if(io.MousePos.x>=0 && io.MousePos.y>=0) {
            float x=io.MousePos.x-e.down.x,y=io.MousePos.y-e.down.y;
            if(x*x+y*y>4*S*S || track!=e.before) {
              if(e.grab>=0) {
                pg::V target{io.MousePos.x+e.offset.x,io.MousePos.y+e.offset.y,0};
                auto result=aw::reach(sample,e.start,e.grab,target,io.DisplaySize.x,io.DisplaySize.y);
                if(result.ok) {
                  values=result.pose;e.miss=result.error;
                  track.set(idx,aw::chain(e.grab),values);
                  if(result.error>8*S)dl->AddCircle({target.x,target.y},5*S,IM_COL32(255,225,150,230),16,2*S);
                }
              } else {
                int j=e.drag;
                auto old=pg::rotate(sample,e.start);auto tip=pg::tip(old,j,sample.scale);
                auto p=screen(tip);float movement=0;int axis=0;
                for(int k=0;k<3;++k) {
                  // Probe the actual composed pose, including facing and any
                  // earlier rotation, before choosing a drag direction.
                  auto trial=e.start;
                  trial[j][k]+=2;
                  auto u=screen(pg::tip(pg::rotate(sample,trial),j,sample.scale));
                  float amount=(u.x-p.x)*x+(u.y-p.y)*y;
                  if(std::fabs(amount)>std::fabs(movement)){movement=amount;axis=k;}
                }
                values=e.start;
                values[j][axis]=std::clamp(values[j][axis]+int(std::round(std::copysign(std::hypot(x,y)/(2*S),movement))),-90,90);
                track.set(idx,1<<j,values);
              }
              a=pg::rotate(sample,values,&nearHalfTurn);
            }
          }
        }
        if(e.drag>=0 || e.axis.axis>=0)poseOwnsMouse=true;
        const int picked=hover>=0 && e.drag<0?hover:e.joint;
        const auto amber=IM_COL32(255,209,83,255),aqua=IM_COL32(145,238,228,239);
        if(e.guide && !compare) {
        if(advanced && e.ghost) {
          auto base=pg::rotate(sample,e.base.original[idx]);
          for(int j=0;j<pg::points;++j) {
            int k=pg::parent[j];if(k<0 || !base[j].ok || !base[k].ok)continue;
            if(sample.project(base[k].p).z<0 || sample.project(base[j].p).z<0)continue;
            dl->AddLine(screen(base[k].p),screen(base[j].p),IM_COL32(250,250,251,150),2*S);
          }
        }
        for(int j=0;j<pg::points;++j) {
          int k=pg::parent[j];if(k<0 || !a[j].ok || !a[k].ok ||
            sample.project(a[j].p).z<0 || sample.project(a[k].p).z<0)continue;
          dl->AddLine(pos(k),pos(j),IM_COL32(6,15,22,190),4*S);
          dl->AddLine(pos(k),pos(j),pg::childOf(j,picked)?amber:aqua,1.8f*S);
        }
        if(canKey) {
          for(int j=firstJoint;j<jointCount;++j) if(visible(j)) {
            auto c=handle(j);
            if(j==picked)dl->AddLine(pos(j),screen(pg::tip(a,j,sample.scale)),amber,2.6f*S);
            dl->AddCircleFilled(c,(j==picked?7.f:5.f)*S,IM_COL32(8,18,26,238));
            dl->AddCircleFilled(c,(j==picked?5.f:3.f)*S,j==picked?amber:aqua);
          }
          if(e.reach)for(int j:{6,7,12,13})if(j<jointCount && a[j].ok && a[j-2].ok && a[j-4].ok) {
            dl->AddCircle(pos(j),9*S,IM_COL32(6,16,25,220),24,5*S);
            dl->AddCircle(pos(j),9*S,(endpoint==j || (e.drag>=0 && j==e.grab))?amber:aqua,24,2*S);
          }
        }
        }
      }

      auto jointPicker=[&](){
        ImGui::Separator();
        ImGui::SetNextItemWidth((std::min)(182*S,ImGui::GetContentRegionAvail().x*.52f));
        pose_joint_picker("##joint",e.joint,names,firstJoint,jointCount);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Selected joint. You can also select it on the fighter.");
      };
      auto jointAngles=[&](){
        ImGui::BeginDisabled(!canKey);
        for(int k=0;k<3;++k) {
          const char* axis[]={"Local Y","Local Z","Local X"};
          ImGui::SetNextItemWidth((std::max)(80.f,ImGui::GetContentRegionAvail().x-90*S));
          bool moved=ImGui::SliderInt(axis[k],&values[e.joint][k],-90,90,"%d deg",ImGuiSliderFlags_AlwaysClamp);
          if(ImGui::IsItemActivated())e.before=track;
          if(moved){track.set(idx,1<<e.joint,values);e.msg.clear();}
          if(ImGui::IsItemDeactivatedAfterEdit())edit.save(e.before);
        }
        ImGui::EndDisabled();
      };
      if(!advanced){
        jointPicker();
        fitNext("Reset joint");
        ImGui::BeginDisabled(!canKey || values[e.joint]==po::Angles{});
        if(ImGui::SmallButton("Reset joint")){
          auto reset=values;reset[e.joint]={};commit(1<<e.joint,reset);
          ImGui::EndDisabled();return keepPoseScroll();
        }
        ImGui::EndDisabled();
        jointAngles();
      }

      if(!track.keys.empty() && po::replayingWeapon())po::stopWeapon();
      if(captured && snap->blend.weight>0)
        ImGui::TextDisabled("Blends %.1f%% into %s. Check on replay.",snap->blend.weight*.1,snap->blend.next.c_str());
      const bool live=machineReady && e.live && captured && sameHold;
      // Apply updates the script immediately. The frozen fighter still
      // has the rotations from the last actual evaluation until playback.
      const auto& basePose=captured?snap->applied:e.base.original[idx];
      const auto& wanted=compare?e.base.original[idx]:values;
      const auto stateNow=po::onFrame(live?h.id:0,live?h.last:e.frame,basePose,live?wanted:basePose);
      auto plan=e.base;bool upper=false,legs=false;
      auto error=aw::compile(plan,track,upper,legs);
      if(machine && !po::allowsLegs(plan))error="The other machine sprites could not be checked.";
      else if(legs && !po::allowsLegs(plan))error="Use upper body keys only for this opening.";
      if(live && wanted!=basePose && stateNow==-2)ImGui::TextWrapped("%s",pg::stillWarning(h.fighter,wanted));
      else if(live && wanted!=basePose && stateNow<0)ImGui::TextWrapped("%s",machine?
        "Guide only. The paused machine pose could not be verified. Try another frame or export it.":
        "Guide only. Replay after applying to see the fighter.");
      else if(!e.live && !track.keys.empty() && !compare){
        ImGui::TextWrapped("Preview off. Your draft is still on the guide.");
      }
      else if(live && wanted!=basePose && stateNow==0)ImGui::TextDisabled("Checking the paused pose...");
      std::vector<int> strikeRows;
      if(!plan.opening && error.empty())for(const auto& item:track.keys) {
        int at=item.first;
        if(at>=0 && at<visible && cells[at].phase==1 &&
           rows[at]!=e.base.original[at])strikeRows.push_back(at);
      }
      if((legs || machine) && po::allowsLegs(plan) && error.empty()){
        std::vector<bool> duplicate;
        std::vector<po::Pose> segment;
        error=po::preview(plan,segment);
        if(error.empty())error=po::checkLegSamples(plan,segment,duplicate);

      }
      if(!error.empty() && (legs || machine) && !e.loop){
        aw::Track matched;
        if(aw::repeatLegKey(e.base,track,matched)){
          if(ImGui::SmallButton("Match repeated sprites")){
            auto previous=track;track=std::move(matched);edit.save(previous);
            e.msg="Matched repeated poses. Undo draft restores your original key.";return keepPoseScroll();
          }
          if(ImGui::IsItemHovered())ImGui::SetTooltip("Include each use of this pose. The poses between repeats stay unchanged.");
        }
      }
      auto range=[&](){
        if(track.keys.empty())return std::string("Apply pose");
        const auto& left=cells[track.keys.begin()->first];
        const auto& right=cells[track.keys.rbegin()->first];
        const auto a=left.first+1,b=right.first+right.dur;
        return "F"+std::to_string(a)+(b==a?"":"-"+std::to_string(b));
      };
      if(!track.keys.empty()){
        const int start=track.keys.begin()->first,end=track.keys.rbegin()->first;
        ImGui::Text("Apply to %s",range().c_str());
        if(!advanced && ImGui::TreeNode("Range and shape")){
          auto simple=aw::simpleRange(e.base,track);
          bool changed=false;
          if(simple.first<0){
            ImGui::TextWrapped("These poses have individual keys. Edit the selected pose here or use Advanced to retime the keys.");
          }else{
            auto choose=[&](const char* label,int current,int low,int high){
              auto name=[&](int i){
                const auto& c=cells[i];
                return "F"+std::to_string(c.first+1)+"-"+std::to_string(c.first+c.dur)+"   "+c.sprite;
              };
              ImGui::SetNextItemWidth((std::max)(88.f,ImGui::GetContentRegionAvail().x-90*S));
              if(ImGui::BeginCombo(label,name(current).c_str())){
                for(int i=low;i<=high;++i){
                  if(ImGui::Selectable(name(i).c_str(),i==current) && i!=current){current=i;changed=true;}
                  if(i==current)ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
              }
              return current;
            };
            const bool beforeJoin=start<e.base.sharedStart;
            const int from=choose("From",start,beforeJoin?0:e.base.sharedStart,end);
            const int through=choose("Through",end,from,beforeJoin?e.base.sharedStart-2:visible-2);
            const char* shapes[]={"Hold","Build up","Fade out"};
            int shape=simple.shape;
            ImGui::SetNextItemWidth((std::max)(88.f,ImGui::GetContentRegionAvail().x-90*S));
            ImGui::BeginDisabled(through==from);
            if(ImGui::Combo("Shape",&shape,shapes,3))changed=true;
            ImGui::EndDisabled();
            if(through==from && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
              ImGui::SetTooltip("Extend the pose over two or more sprites to shape it.");
            if(changed){
              e.msg=aw::reshapeRange(e.base,edit,from,through,static_cast<po::Mode>(shape));
              if(e.msg.empty())e.loop=false;
            }
          }
          ImGui::TreePop();
          if(changed)return keepPoseScroll();
        }
        auto extend=[&](int dest){
          const auto simple=advanced?aw::SimpleRange{}:aw::simpleRange(e.base,track);
          if(simple.first>=0 && simple.shape!=po::Hold)
            e.msg=aw::reshapeRange(e.base,edit,(std::min)(dest,start),(std::max)(dest,end),simple.shape);
          else e.msg=aw::extendRange(e.base,edit,dest);
          if(e.msg.empty()){e.loop=false;e.msg="Extended to "+range()+". Undo draft restores the previous range.";}
        };
        fitNext("Extend one sprite");
        ImGui::BeginDisabled(e.loop || end+2>=visible);
        if(ImGui::SmallButton("Extend one sprite") || (!e.loop && end+2<visible && shortcut(binds::ANIM_EXTEND))){extend(end+1);ImGui::EndDisabled();return keepPoseScroll();}
        ImGui::EndDisabled();
        fitNext("Extend to here");
        ImGui::BeginDisabled(e.loop || (idx>=start && idx<=end) || idx+1>=visible);
        if(ImGui::SmallButton("Extend to here") || (!e.loop && (idx<start || idx>end) && idx+1<visible && shortcut(binds::ANIM_EXTEND_HERE))){extend(idx);ImGui::EndDisabled();return keepPoseScroll();}
        ImGui::EndDisabled();
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
          ImGui::SetTooltip("Select a pose outside the range to hold the nearest end key through it. The last pose resets the move.");
      }
      // Hand choices are attached to a sprite, so a move can change hands.
      bool posed=false;
      for(const auto& value:e.base.original)for(int k=1;k<8;k++)posed|=value[k]!=po::Angles{};
      const bool fixedKeys=!machine && upper && (plan.keysOnly || po::changesForearm(plan));
      if(advanced && !machine && !fixedKeys && !plan.opening && (posed || !track.keys.empty())){
        int limb=po::smearMode(h.id);
        ImGui::SetNextItemWidth(128*S);
        if(ImGui::Combo("Smear follows",&limb,"Auto\0Left arm\0Right arm\0Left leg\0Right leg\0"))po::smearMode(h.id,limb);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Choose a nearby limb for this capture if Auto is unsure. Shared effects need their own copy. Unmatched effects stay unchanged.");
      }

      if(advanced && !machine && !fixedKeys && !plan.opening && (upper || posed)){
        int grip=po::gripMode(h.id,cell.sprite);
        auto parts=po::weaponParts(h.id,cell.sprite);
        auto control=[&](const std::string& key,const char* label,int mode){
          ImGui::PushID(key.c_str());
          ImGui::SetNextItemWidth(170*S);
          if(ImGui::Combo(label,&mode,"Auto\0Left\0Right\0Independent\0Both (left fixed)\0Both (right fixed)\0"))
            po::gripMode(h.id,key,mode);
          if(ImGui::IsItemHovered())ImGui::SetTooltip("For this sprite only. Independent keeps the original motion.\nFor a cue or staff, fix the rear hand and aim through the other.");
          if(mode==4 || mode==5)ImGui::TextWrapped("The %s hand holds the grip. The other hand slides along the shaft.",mode==4?"left":"right");
          ImGui::PopID();
        };
        if(parts.size()<2){
          control(cell.sprite,"Weapon hand",grip);
          int hint=po::gripMode(h.id,"|fallback");
          ImGui::SetNextItemWidth(128*S);
          if(ImGui::Combo("Unclear grips",&hint,"Ask\0Left\0Right\0"))po::gripMode(h.id,"|fallback",hint);
          if(ImGui::IsItemHovered())ImGui::SetTooltip("This capture only. Used when Auto cannot pick a hand for a single weapon. Explicit choices win.");
        }
        else {
          if(ImGui::TreeNode("Weapon parts")){
            bool off=grip==3;
            if(ImGui::Checkbox("Keep original motion for all",&off))
              po::gripMode(h.id,cell.sprite,off?3:0);
            ImGui::BeginDisabled(off);
            for(const auto& part:parts){
              const auto key=cell.sprite+"|"+part;
              ImGui::TextWrapped("%s",part.c_str());
              control(key,"Hand",po::gripMode(h.id,key));
            }
            ImGui::EndDisabled();
            ImGui::TreePop();
          }
        }
        const int status=live?po::gripStatus():0;
        if(status==1 || status==2 || status==4 || status==5)
          ImGui::TextDisabled("Following %s hand%s",status==1||status==4?"left":"right",status>3?" while paused":"");
        else if(status==6 || status==7)ImGui::TextDisabled("Following both hands%s",status==7?" while paused":"");
        else if(status==-2)ImGui::TextWrapped("Grip unclear. Choose a hand or Independent.");
        else if(status==-1)ImGui::TextDisabled("No supported weapon track.");
        else if(status==-3)ImGui::TextDisabled("Weapon clip unavailable for live preview.");
        const bool applied=track.keys.empty() && posed;
        if(!po::replayingWeapon() && applied && !e.loop){
          if(ImGui::Button("Preview on replay")){po::exportMotion(side,plan,h.id,true,true);e.msg.clear();}
          if(ImGui::IsItemHovered())ImGui::SetTooltip("Temporarily follow the applied pose through the move in Training. Shared weapon clips also change. Stop or close Animation to restore them.");
        }
        if(applied && !e.loop){
          fitNext("Export with weapon");
          if(ImGui::Button("Export with weapon")){po::exportMotion(side,plan,h.id,true);e.msg.clear();}
          if(ImGui::IsItemHovered())ImGui::SetTooltip("Save the applied pose and weapon to Projects. Shared clips affect other moves.");
        }
      }
      if(!v.status.empty())ImGui::TextWrapped("%s",v.status.c_str());
      const bool hasKeys=!track.keys.empty();
      if(const auto* advice=hasKeys && upper && error.empty()?po::armKeyAdvice(plan):nullptr){
        ImGui::TextWrapped("%s",advice);
        if(po::allowsLegs(plan)){
          if(fixedKeys)plan.armAnimation=true;
          else {
            ImGui::Checkbox("Use animation keys",&e.armKeys);
            plan.armAnimation=e.armKeys;
          }
          if(plan.armAnimation)error=po::armKeyError(plan);
        }
      }
      if(hasKeys && decoyScriptChoice(plan,h,!e.loop && !compare && e.drag<0 && e.keyFrom<0 &&
         e.path.end<0 && e.frame==h.last && track.keys.size()==1 && track.keys.count(0),error,[&](){
        auto previous=track;
        e.msg=aw::moveKey(e.base,track,0,1);
        if(e.msg.empty()){
          edit.save(previous);e.frame=3;
          e.msg="Moved the script draft to F4-6. Undo draft restores F1-3.";
        }
      }))return keepPoseScroll();
      if(plan.armAnimation && !error.empty() && !e.loop){
        auto base=e.base;base.armAnimation=true;
        aw::Track matched;
        if(aw::repeatLegKey(base,track,matched) && ImGui::SmallButton("Match repeated sprites")){
          auto previous=track;track=std::move(matched);edit.save(previous);
          e.msg="Matched the repeated arm pose. Undo draft restores the single key.";return keepPoseScroll();
        }
      }
      if(advanced && hasKeys && !plan.armAnimation && !machine && !plan.opening && (upper || (legs && posed))){
        ImGui::SetNextItemWidth((std::min)(245*S,ImGui::GetContentRegionAvail().x-64*S));
        if(legs)ImGui::Combo("Output",&e.legAction,"Body only\0Body and weapon\0");
        else ImGui::Combo("Output",&e.armAction,"Apply in Training\0Apply and replay weapon\0Export with weapon\0");
      }
      auto output=[&](){return plan.armAnimation?aw::Output{}:aw::destination(machine,plan.opening,upper,legs,posed,e.armAction,e.legAction,
                                              !strikeRows.empty(),e.followStrike,e.separateSmear);};
      if(advanced && !plan.armAnimation && !machine && !output().weapon && !strikeRows.empty()){
        ImGui::Checkbox("Move strike hitbox",&e.followStrike);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Move the nearest strike on keyed active sprites. Size and hurtboxes stay unchanged. Shared sprites or unclear matches stop the edit.");
        if(legs && e.followStrike)ImGui::TextWrapped("Include gameplay edits alongside the leg animation in Projects.");
      }
      if(advanced && !plan.armAnimation && !machine && !plan.opening && (upper!=legs) && !output().weapon && !output().replay && !output().strike){
        ImGui::Checkbox("Copy shared streak",&e.separateSmear);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Give this move its own copy of a matched shared effect. Undo removes the link and the copy.");
        if(legs && e.separateSmear)ImGui::TextWrapped("Include gameplay edits and the leg file in Projects. Undo leaves saved files on disk.");
      }
      auto chosenOutput=output();
      plan.separateSmear=chosenOutput.copy;
      // Hide the tool controls, never their effects. Keep non-default output
      // choices visible so applying from Quick never silently edits a hitbox.
      if(!advanced && hasKeys){
        if(chosenOutput.strike)ImGui::TextWrapped("Move strike hitbox is on. Change it in Advanced.");
        if(chosenOutput.copy)ImGui::TextWrapped("Copy shared streak is on. Change it in Advanced.");
        if(chosenOutput.weapon || chosenOutput.replay)
          ImGui::TextWrapped("Weapon output is on. Change it in Advanced.");
      }
      const bool armOnly=plan.armAnimation && !legs;
      const bool canTryLeg=machine?machineReady:armOnly || (legs && !upper && !chosenOutput.weapon);
      if(hasKeys && error.empty() && upper && !legs){
        int impact=po::impactHold(plan,h);
        if(impact>0){
          error="This hit shares the preceding upper body pose. Hold the same pose across both sprites.";
          if(!e.loop && track.keys.size()==1 && po::canIncludeHit(plan,impact) &&
             ImGui::SmallButton("Include hit sprite")){
            e.msg=aw::extendRange(e.base,edit,impact-1);
            if(e.msg.empty())e.msg="Included the preceding hit sprite. Undo draft restores the single key.";
            return keepPoseScroll();
          }
        }
      }
      if(hasKeys && !error.empty())ImGui::TextWrapped("%s",error.c_str());
      if(hasKeys && error.empty()){
        if(chosenOutput.weapon)ImGui::TextWrapped("Export saves body and weapon tracks. Build in Projects, install and restart.");
        else if(armOnly)ImGui::TextWrapped("Apply pose previews the upper body on replay. Export pose saves animation keys for Projects. Shared clips affect other moves.");
        else if(machine && machineReady)ImGui::TextWrapped("Apply pose resumes Training. Repeat the attack to preview the arms and legs. Export machine pose saves the animation.");
        else if(canTryLeg)ImGui::TextWrapped("Apply pose resumes Training. Repeat the move to preview it. Export legs saves it for your pak.");
        else if(machine || legs)ImGui::TextWrapped("This pose requires an export. Build it in Projects and restart after installing.");
        else if(chosenOutput.replay)ImGui::TextWrapped("Apply pose and repeat the move in Training. Stop weapon replay restores shared weapon clips.");
        else ImGui::TextWrapped("Apply pose, resume and repeat the move. Save project keeps applied edits.");
      }
      if(nearHalfTurn)ImGui::TextWrapped("%s",pg::halfTurnNote);
      if(!machine && legs){
        if((upper || posed) && !chosenOutput.weapon)ImGui::TextDisabled("Weapon keeps its original motion.");
        if(upper)ImGui::TextWrapped("Body export keeps arm and leg poses together. Other script changes to this move can conflict.");
      }
      project_menu(true);
      if(advanced && !machine && legs && upper) {
        auto isolate=[&](int keep){
          auto prev=track;
          for(auto it=track.keys.begin();it!=track.keys.end();){
            it->second.mask&=keep;
            if(!it->second.mask)it=track.keys.erase(it);
            else ++it;
          }
          edit.save(prev);
          e.msg="Draft split. Undo draft restores both halves.";
        };
        if(ImGui::SmallButton("Keep upper only")){isolate(pg::upperMask);return keepPoseScroll();}
        ImGui::SameLine();
        if(ImGui::SmallButton("Keep legs only")){isolate(pg::legMask);return keepPoseScroll();}
      }
      if(advanced){
        jointPicker();
        fitNext("Rotate");
        if(ImGui::Checkbox("Rotate",&e.rings) && e.rings)e.guide=true;
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Drag one ring along its white guide. X red, Y green, Z blue. Each axis belongs to the joint.");
        const int dest=aw::pathEnd(e.joint);
        int limit=0;
        if(dest>=0 && canKey && !h.detached && !h.waiting && snap->joints[dest].ok &&
           snap->joints[dest-2].ok && snap->joints[dest-4].ok) {
          for(int i=idx+1;i+1<visible && i<=idx+24;++i) {
            if(cells[i].first>=total || cells[i].first-e.frame>120)break;
            auto k=track.keys.find(i);
            if(k!=track.keys.end() && (k->second.mask&aw::limb(dest)))break;
            ++limit;
          }
        }
        fitNext("Draw path");ImGui::BeginDisabled(!limit);
        if(ImGui::Button("Draw path") && limit) {
          path={};path.start=e.frame;path.end=dest;path.limit=limit;path.count=(std::min)(limit,3);
          path.w=io.DisplaySize.x;path.h=io.DisplaySize.y;e.loop=false;e.msg.clear();
        }
        ImGui::EndDisabled();
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
          ImGui::SetTooltip("%s",limit?"Trace the selected fist or ankle over later poses.":"Select an arm or leg with room before its next key or release.");
        if(e.drag>=0 && e.grab>=0 && e.miss>8*S) ImGui::TextDisabled("Target outside current reach");
        if(e.rings && canKey)ImGui::Text("Local   X %d    Y %d    Z %d deg",values[e.joint][2],values[e.joint][0],values[e.joint][1]);
      }
      if(advanced && ImGui::CollapsingHeader("Joint angles"))jointAngles();
      const auto keyMask=[&](){
        return e.scope==2?available:e.scope==1?(aw::limb(e.joint)&available):1<<e.joint;
      };
      if(advanced && canKey && shortcut(binds::ANIM_KEY))commit(keyMask(),values);
      if(advanced && ImGui::CollapsingHeader("Keyframes and saved poses")){
        ImGui::BeginDisabled(!canKey);
      const char* scopes[]={"Joint","Limb",po::allowsLegs(e.base)?"All joints":"Upper body"};
      ImGui::SetNextItemWidth(113*S);
      ImGui::Combo("##scope",&e.scope,scopes,3);
      if(ImGui::IsItemHovered())ImGui::SetTooltip("Choose which joint adjustments to key, copy or save.");
      const int mask=keyMask();
      fitNext("Set key");
      if(ImGui::Button("Set key"))commit(mask,values);
      fitNext("Remove key");
      const auto found=track.keys.find(idx);
      ImGui::BeginDisabled(found==track.keys.end() || !(found->second.mask&mask));
      if(ImGui::Button("Remove key")){auto old=track;track.erase(idx,mask);edit.save(old);}
      ImGui::EndDisabled();
      fitNext("Reset angles");
      if(ImGui::Button("Reset angles")) {
        auto p=values;for(int j=0;j<po::count;++j)if(mask&(1<<j))p[j]={};
        commit(mask,p);
      }
      if(ImGui::Button("Copy")) {copied={values,mask};e.msg=std::string("Copied adjustments from ")+cell.sprite;}
      ImGui::SameLine();ImGui::BeginDisabled(!copied.mask || (copied.mask & ~available));
      if(ImGui::Button("Paste"))commit(copied.mask,copied.values);
      ImGui::EndDisabled();ImGui::SameLine();
      if(ImGui::Button("Pose library")) {
        library=aw::read(folder);selected=-1;
        ImGui::OpenPopup("Saved poses");
      }
      if(ImGui::BeginPopup("Saved poses")) {
        ImGui::TextDisabled("Save %s adjustments",scopes[e.scope]);
        ImGui::SetNextItemWidth(216*S);
        ImGui::InputTextWithHint("##name","Name",e.name,sizeof(e.name));
        ImGui::SameLine();
        const bool duplicate=std::any_of(library.begin(),library.end(),[&](auto& a){return a.name==e.name;});
        ImGui::BeginDisabled(!aw::nameOK(e.name) || duplicate);
        if(ImGui::Button("Save")) {
          if(aw::write(folder,{e.name,{values,mask}})) {
            e.msg="Saved "+std::string(e.name);e.name[0]=0;
            library=aw::read(folder);selected=-1;
          } else e.msg="Could not write to the pose library.";
        }
        ImGui::EndDisabled();
        if(duplicate)ImGui::TextDisabled("Choose a new name.");
        if(library.empty()) ImGui::TextDisabled("Saved poses will appear here.");
        else {
          ImGui::Separator();
          ImGui::BeginChild("##poses",ImVec2(305*S,150*S),false);
          for(int i=0;i<int(library.size());++i) {
            ImGui::PushID(i);
            if(ImGui::Selectable(library[i].name.c_str(),i==selected,ImGuiSelectableFlags_DontClosePopups))selected=i;
            if(ImGui::IsItemHovered()) {
              ImGui::BeginTooltip();
              for(int j=0;j<po::count;++j)if(library[i].data.mask&(1<<j)) ImGui::TextUnformatted(names[j]);
              ImGui::EndTooltip();
            }
            ImGui::PopID();
          }
          ImGui::EndChild();
          ImGui::BeginDisabled(selected<0 || selected>=int(library.size()) || (library[selected].data.mask & ~available));
          if(ImGui::Button("Key saved joints") && selected>=0 && selected<int(library.size())) {
            auto& item=library[selected].data;
            commit(item.mask,item.values);ImGui::CloseCurrentPopup();
          }
          ImGui::EndDisabled();
        }
        if(!e.msg.empty())ImGui::TextWrapped("%s",e.msg.c_str());
        ImGui::EndPopup();
      }
        ImGui::EndDisabled();
      const char* shapes[]={"Linear","Smooth","Hold"};
      ImGui::SetNextItemWidth(108*S);
      auto oldCurve=track.curve;
      if(ImGui::Combo("Between keys",&track.curve,shapes,3)){
        auto old=track;old.curve=oldCurve;edit.save(old);
      }
        if(!track.keys.empty() && ImGui::SmallButton("Clear draft")){
          auto old=track;track.keys.clear();edit.save(old);e.msg.clear();
        }
      }
      if(!advanced && !track.keys.empty()){
        fitNext("Clear draft");
        if(ImGui::SmallButton("Clear draft")){
          auto old=track;track.keys.clear();edit.save(old);e.msg.clear();
        }
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Clear all draft keys. Undo draft restores them.");
      }
      if(ImGui::CollapsingHeader("Preview options")){
        if(advanced){
          ImGui::BeginDisabled(!machineReady);ImGui::Checkbox("Show on fighter",&e.live);ImGui::EndDisabled();
          if(!machine && ImGui::IsItemHovered())ImGui::SetTooltip("Preview the selected pose while the fight is paused. Shared clips affect both fighters.");
        }
        ImGui::Checkbox("Show joints",&e.guide);
        if(advanced){fitNext("Ghost pose      ");ImGui::Checkbox("Ghost pose",&e.ghost);}
        ImGui::Checkbox("Wrist and ankle rings",&e.reach);
        if(advanced){
          ImGui::BeginDisabled(first==last || e.path.end>=0);
          if(ImGui::SmallButton(e.loop?"Stop loop":"Loop guide")) {e.loop=!e.loop;e.elapsed=0;if(e.loop)e.frame=first;}
          ImGui::EndDisabled();
          if(ImGui::IsItemHovered()) ImGui::SetTooltip("Play captured guides at quarter speed. The game stays paused.");
        }
      }
      if(!e.msg.empty())ImGui::TextWrapped("%s",e.msg.c_str());

      // The same validated plan and preview/export guards serve both modes.
      if(actionHeight>0.f)beginActionBar(actionHeight);
      const std::string primary=machine?"Export machine pose":chosenOutput.weapon?(legs?"Export body + weapon":"Export with weapon"):
        legs?(upper?"Export body":"Export legs"):armOnly?"Export pose":"Apply pose";
      if(hasKeys){
        ImGui::BeginDisabled(e.loop || !error.empty());
        const bool applyKey=shortcut(binds::ANIM_APPLY) && !e.loop && error.empty();
        const bool separatePreview=legs || machine || chosenOutput.weapon || armOnly;
        if(separatePreview){
          ImGui::BeginDisabled(!canTryLeg);
          if(ImGui::Button("Apply pose") || (canTryLeg && applyKey)){
            auto trial=plan;trial.separateSmear=false;
            int frame=(idx<plan.draft.first || idx>=plan.draft.stop)?cells[plan.draft.first].first:e.frame;
            e.live=false;po::tryLeg(side,std::move(trial),frame);e.msg.clear();
          }
          ImGui::EndDisabled();
          if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)){
            if(!error.empty()) ImGui::SetTooltip("%s",error.c_str());
            else if(machine) ImGui::SetTooltip("%s",machineReady?"Preview the machine on replay. Undo restores both limbs.":"Choose a different opponent to preview the machine.");
            else if(legs && upper) ImGui::SetTooltip("Use Export body to save the arms and legs together.");
            else if(armOnly) ImGui::SetTooltip("Temporary animation preview. Use Export pose to save it for Projects.");
            else if(canTryLeg) ImGui::SetTooltip("Temporary preview of one leg clip. Use the export button for extra hitbox or streak edits.");
            else ImGui::SetTooltip("This output needs an export. Choose Apply in Training for a live upper-body edit.");
          }
          fitNext(primary.c_str());
        }
        ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32_WHITE);
        ImGui::PushStyleColor(ImGuiCol_Button,ImVec4(.10f,.36f,.32f,1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(.14f,.47f,.41f,1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,ImVec4(.09f,.29f,.25f,1));
        // An export can be the primary button. The Apply shortcut must
        // never trigger it, including when Apply is disabled for a mixed pose.
        if(ImGui::Button(primary.c_str()) || (!separatePreview && applyKey)) {
          if(chosenOutput.weapon)po::exportMotion(side,plan,h.id,false);
          else {
            if(chosenOutput.strike){plan.strikeCapture=h.id;plan.strikeSprites=std::move(strikeRows);}
            if(chosenOutput.replay)plan.replayCapture=h.id;
            po::apply(side,std::move(plan));
          }
          e.msg.clear();
        }
        ImGui::PopStyleColor(4);
        ImGui::EndDisabled();
      }
      hasDraft=!track.keys.empty();
      const bool draftUndo=hasDraft || !edit.past.empty();
      const char* undoLabel=draftUndo?"Undo draft":"Undo applied";
      if(hasKeys)fitNext(undoLabel);
      ImGui::BeginDisabled(draftUndo?edit.past.empty():!v.can_undo);
      if(ImGui::Button(undoLabel) || (draftUndo && !edit.past.empty() && shortcut(binds::ANIM_UNDO))){
        if(draftUndo)edit.undo();else box_editor::undo();
        e.msg.clear();
      }
      if(!draftUndo && v.history_at>0 && v.history_at<=int(v.history.size()) && ImGui::IsItemHovered())
        ImGui::SetTooltip("%s",v.history[v.history_at-1].c_str());
      ImGui::EndDisabled();
      if(!edit.future.empty() || (!draftUndo && v.can_redo)){
        fitNext("Redo");
        if(ImGui::Button("Redo") || (!edit.future.empty() && shortcut(binds::ANIM_REDO))){
          if(!edit.future.empty())edit.undo(true);else box_editor::redo();
          e.msg.clear();
        }
      }
      if(!machine && !plan.opening && !hasKeys && plan.error.empty() && plan.state.rfind("NmlAtk",0)==0){
        fitNext("Align smear");
        if(ImGui::Button("Align smear"))po::apply(side,plan,true);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("Realign a supported streak after replaying an applied punch.");
      }
    }
