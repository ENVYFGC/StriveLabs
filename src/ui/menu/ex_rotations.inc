    // The stored indices stay stable for legacy poses. Arrange the dropdown
    // by anatomy so both elbows are next to the upper arms.
    static void pose_joint_picker(const char* label,int& joint,const char* const* names,int first,int count){
      constexpr int order[]={0,1,2,3,4,5,14,15,6,7,8,9,10,11,12,13};
      static_assert(std::size(order)==pose_guide::controls);
      int indices[pose_guide::controls]{};
      const char* items[pose_guide::controls]{};
      int n=0,selection=0;
      for(int j:order)if(j>=first && j<count){
        if(j==joint)selection=n;
        indices[n]=j;items[n++]=names[j];
      }
      if(n>0 && ImGui::Combo(label,&selection,items,n,n))joint=indices[selection];
      if(n>0 && ImGui::IsItemHovered())
        ImGui::SetTooltip("Pose joints use animation keys. Find scripted bone commands in the Moves list under EX channels.");
    }

    // Both animation modes and the separate script window use these controls.
    // The active script owns the channel names. Bone names are optional.
    void ex_rotations(bool hasPoseDraft=false) {
      namespace ex=box_editor::pose::ex;
      if(side<0 || side>1)return;
      const auto keys=ex::controls(s);
      if(keys.empty())return;
      ImGui::PushID(side);
      ImGui::PushID(s.move_owner.c_str());
      ImGui::PushID(s.selected.c_str());
      const auto& first=keys.front();
      const bool single=keys.size()==1;
      const bool namedRotation=single && first.op==ex::rotationOp && first.channel;
      const std::string title=single?"EX "+std::string(ex::property(first.op))+"   "+first.track:
                                      "EX channels   "+std::to_string(keys.size())+" commands";
      auto same=[&](const char* next){
        const float need=ImGui::CalcTextSize(next,nullptr,true).x+2*ImGui::GetStyle().FramePadding.x;
        if(ImGui::GetCursorScreenPos().x+ImGui::GetContentRegionAvail().x>=ImGui::GetItemRectMax().x+ImGui::GetStyle().ItemSpacing.x+need)
          ImGui::SameLine();
      };
      if(ImGui::TreeNodeEx("ex_channels",namedRotation?ImGuiTreeNodeFlags_DefaultOpen:ImGuiTreeNodeFlags_None,"%s",title.c_str())){
        struct Editor {
          std::string fighter,state;
          int version=-1,project=-1,selected=0;
          box_editor::ops::Bytes before;
          ex::Values value{};
        };
        static Editor saved[2];
        auto& e=saved[side];
        const int project=mod_projects::current.load();
        if(e.fighter!=s.move_owner || e.state!=s.selected || e.version!=s.move_version || e.project!=project ||
           e.before!=s.sel_code || e.selected<0 || e.selected>=int(keys.size())){
          const int last=e.fighter==s.move_owner && e.state==s.selected && e.project==project &&
            e.version==s.move_version && e.selected>=0 && e.selected<int(keys.size()) ? e.selected : 0;
          e={s.move_owner,s.selected,s.move_version,project,last,s.sel_code,keys[last].value};
        }
        if(!single){
          // Pick the channel first, then the specific command within it.
          // Some routines contain more than 80 commands on a handful of tracks.
          std::vector<int> groups;
          std::set<std::pair<int,std::string_view>> seen;
          for(int i=0;i<int(keys.size());++i)
            if(seen.emplace(keys[i].op,keys[i].track).second)groups.push_back(i);
          auto choose=[&](int i){e.selected=i;e.value=keys[i].value;};
          auto label=[&](int i){return keys[i].track+"   "+ex::property(keys[i].op);};
          auto repeat=[&](int i){return keys[i].op==keys[e.selected].op && keys[i].track==keys[e.selected].track;};
          auto line=[&](int i){return (keys[i].sprite.empty()?std::string("Setup"):keys[i].sprite)+"   +"+std::to_string(keys[i].at);};
          const bool dirty=e.value!=keys[e.selected].value;
          ImGui::BeginDisabled(dirty);
          if(groups.size()>1){
            ImGui::SetNextItemWidth(-1);
            if(ImGui::BeginCombo("##ex_track",label(e.selected).c_str())){
              for(int i:groups){
                const bool active=repeat(i);
                if(ImGui::Selectable(label(i).c_str(),active) && !active)choose(i);
                if(active)ImGui::SetItemDefaultFocus();
              }
              ImGui::EndCombo();
            }
          }
          int count=0;
          for(int i=0;i<int(keys.size());++i)if(repeat(i))++count;
          if(count>1){
            ImGui::SetNextItemWidth(-1);
            if(ImGui::BeginCombo("##ex_command",line(e.selected).c_str())){
              for(int i=0;i<int(keys.size());++i)if(repeat(i)){
                ImGui::PushID(i);
                if(ImGui::Selectable(line(i).c_str(),e.selected==i))choose(i);
                if(i==e.selected)ImGui::SetItemDefaultFocus();
                ImGui::PopID();
              }
              ImGui::EndCombo();
            }
          }
          ImGui::EndDisabled();
          if(dirty)ImGui::TextWrapped("Apply or discard before switching commands.");
        }
        const auto& key=keys[e.selected];
        const bool rotation=key.op==ex::rotationOp,scale=key.op==ex::scaleOp;
        ImGui::PushID(int(key.at));
        ImGui::TextWrapped("%s  /  %s",key.name().c_str(),ex::property(key.op));
        if(key.channel)ImGui::TextWrapped("Default body   %s",key.channel->bone.data());
        else ImGui::TextWrapped("The target bone is unknown. This edits the named script channel only.");
        ImGui::TextWrapped("%s   +%zu   %d frames",key.sprite.empty()?"Setup":key.sprite.c_str(),key.at,key.time);
        const bool writable=ex::editableUnit(s.sel_code);
        if(!writable)ImGui::TextWrapped("This pre/post callback is read-only. It cannot be exported as a separate routine.");
        else if(s.sel_kind==1)ImGui::TextWrapped("Routine edits can affect every move that calls this routine.");
        if(hasPoseDraft)ImGui::TextWrapped("Apply or clear your pose draft before editing the script.");
        if(scale)ImGui::TextWrapped("1.000 is normal size. A zero axis can hide parts.");
        if(key.op==ex::positionOp)ImGui::TextWrapped("Offsets use the script's original integer units.");
        ImGui::BeginDisabled(hasPoseDraft || !writable);
        constexpr const char* axes[]={"X##ex","Y##ex","Z##ex"};
        constexpr const char* local[]={"Local Y##ex","Local Z##ex","Local X##ex"};
        const auto* labels=rotation && key.channel?local:axes;
        const float right=ImGui::CalcTextSize(labels[0],nullptr,true).x+ImGui::GetStyle().ItemInnerSpacing.x;
        for(int i=0;i<3;++i){
          ImGui::SetNextItemWidth((std::max)(56*S,(std::min)(218*S,ImGui::GetContentRegionAvail().x-right)));
          if(rotation || scale){
            float amount=e.value[i]*.001f;
            const float lo=rotation?-360.f:0.f,hi=rotation?360.f:3.f;
            if(ImGui::DragFloat(labels[i],&amount,rotation?.1f:.005f,lo,hi,rotation?"%.3f deg":"%.3f x",ImGuiSliderFlags_AlwaysClamp) &&
               std::isfinite(amount))
              e.value[i]=int(std::lround(std::clamp(amount,lo,hi)*1000.f));
          }else ImGui::DragInt(labels[i],&e.value[i],10.f,-150000,150000,"%d",ImGuiSliderFlags_AlwaysClamp);
        }
        const char* submit=rotation?"Apply EX rotation":scale?"Apply EX scale":"Apply EX position";
        ImGui::BeginDisabled(e.value==key.value);
        if(ImGui::Button(submit))ex::apply(side,s,key,e.value);
        same("Discard");
        if(ImGui::SmallButton("Discard"))e.value=key.value;
        ImGui::EndDisabled();
        if(ImGui::SmallButton(rotation?"Zero angles":scale?"Normal size":"Zero offsets"))
          e.value=scale?ex::Values{1000,1000,1000}:ex::Values{};
        same("Undo applied");
        ImGui::BeginDisabled(!v.can_undo);
        if(ImGui::SmallButton("Undo applied##ex"))box_editor::undo();
        ImGui::EndDisabled();
        same("Redo");
        ImGui::BeginDisabled(v.history_at>=int(v.history.size()));
        if(ImGui::SmallButton("Redo##ex"))box_editor::redo();
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if(!v.status.empty())ImGui::TextWrapped("%s",v.status.c_str());
        ImGui::PopID();
        ImGui::TreePop();
      }
      ImGui::PopID();
      ImGui::PopID();
      ImGui::PopID();
    }
