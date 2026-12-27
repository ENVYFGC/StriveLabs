// Adapters keep all existing editor restrictions. Library entries are opaque
// loader identifiers, never paths obtained by cutting up a user-entered name.
namespace file_ui {
std::string color_owner(const recolor_test::View& v) {
  return std::to_string(v.project_id)+"|"+v.effect_slot+"|"+v.color_key+"|"+std::to_string(v.part);
}
void open_color(const recolor_test::View& v,Kind kind,int row=-1) {
  if(browser.opened() || v.exporting || v.effect_slot.empty())return;
  auto& b=browser;
  if(kind==Kind::SlotFx) {
    const auto home=recolor_test::exportsDir();
    b.open(kind,home,home,v.effect_slot+"   /   SLFX   /   Training only",color_owner(v));
  } else if(kind==Kind::Recolor) {
    b.begin(kind,v.effect_slot+"   /   STPL",color_owner(v));
    b.empty_hint="No exported recolors for this character. Use Export recolor to make one.";
    b.descending=true;b.refresh_catalog=true;
  } else {
    const bool pic=kind==Kind::Picture;
    if(pic && (row<0 || row>=static_cast<int>(v.material_colors.size()) || !v.material_colors[row].picture))return;
    const auto description=pic?v.material_colors[row].label:v.effect_slot+"   /   Images and exported colors";
    b.open(kind,recolor_test::exportsDir(),recolor_test::textureDir(),description,color_owner(v));
    b.row=row;
  }
}
std::string draw_color(const recolor_test::View& v) {
  auto& b=browser;
  if(!b.colors())return {};
  const int row=b.row;
  const bool valid=!v.confirm_close && !v.exporting && v.offer_recovery.empty() && b.context==color_owner(v) &&
    (b.kind!=Kind::Picture || (row>=0 && row<static_cast<int>(v.material_colors.size()) &&
      v.material_colors[row].picture && v.material_colors[row].label==b.subtitle));
  if(valid && b.kind==Kind::Recolor) {
    if(b.refresh_catalog){recolor_test::listRecolors();b.refresh_catalog=false;}
    // The game thread publishes the catalog on a later frame.
    const auto prefix=v.effect_slot.substr(0,v.effect_slot.find('/'))+"_Color";
    auto ok=[&](const std::string& name){
      return name.starts_with(prefix) && name.ends_with(".stpl") && name.find_first_of("/\\")==std::string::npos;
    };
    size_t i=0;bool changed=false;
    for(const auto& name:v.recolor_files)if(ok(name)){
      if(i>=b.items.size() || b.items[i].token!=name){changed=true;break;}++i;
    }
    if(changed || i!=b.items.size()) {
      std::vector<Entry> entries;
      for(const auto& name:v.recolor_files)if(ok(name)){
        const auto path=wide(name,CP_ACP);
        entries.push_back({path,tb_narrow(path),Type::Recolor,0,0,name});
      }
      b.replace_catalog(std::move(entries));
    }
  }
  const auto picked=file_ui::draw(valid);
  if(picked.kind==Kind::Picture && picked.files.size()==1)recolor_test::setMaterialPicture(row,picked.files[0]);
  if(picked.kind==Kind::SlotFx && picked.files.size()==1)
    recolor_test::deadSpike(v,recolor_test::SpikeAction::Preview,picked.files.front());
  if(picked.kind==Kind::Textures && !picked.files.empty())recolor_test::importTextureFiles(picked.files);
  return picked.kind==Kind::Recolor?picked.token:std::string{};
}

std::string script_owner(Kind kind,int side,const box_editor::SideView& s) {
  return std::to_string(mod_projects::current.load())+"|"+std::to_string(side)+"|"+s.chr+"|"+(kind==Kind::Move?s.selected:"");
}
void open_script(Kind kind,int side,const box_editor::SideView& s,const std::string& dir={}) {
  auto& b=browser;
  if(b.opened())return;
  b.begin(kind,kind==Kind::Edits?"Edits   /   Active workspace":kind==Kind::Move?dir+"   /   "+s.selected:s.chr+"   /   Fighter and object scripts",
          script_owner(kind,side,s));
  b.home=wide(dir);
  b.refresh_catalog=true;
}
void draw_script(int side,const box_editor::SideView& s) {
  auto& b=browser;
  if(!b.scripts())return;
  const bool valid=b.context==script_owner(b.kind,side,s) && s.present;
  if(valid && b.refresh_catalog) {
    std::vector<Entry> entries;
    if(b.kind==Kind::Edits) {
      b.empty_hint="No saved edits in this workspace yet. Use Save edits to make one.";
      for(const auto& name:box_editor::savedEdits()) {
        const auto path=wide(name+".txt",CP_ACP);
        entries.push_back({path,tb_narrow(path),Type::Text,0,0,name});
      }
    } else {
      auto add=[&](const std::string& dir,bool object) {
        std::set<std::string> used;
        for(const auto& [file,state]:box_editor::moveFiles(dir)) {
          if(b.kind==Kind::Move && state!=s.selected)continue;
          if(!used.insert(file).second)continue;
          const auto name=wide(file+".bbs",CP_ACP);
          const Path id=object ? Path(L"objects")/name : Path(name);
          entries.push_back({id,tb_narrow(name),object?Type::Object:Type::Fighter,0,0,file});
        }
      };
      if(b.kind==Kind::Move) {
        const auto dir=tb_narrow(b.home.wstring());
        b.empty_hint="No .bbs file containing "+s.selected+" in StriveLabs_scripts/"+dir+"/. Use Save as text to make one.";
        add(dir,dir.ends_with("/objects"));
      } else {
        b.empty_hint="No .bbs scripts found in StriveLabs_scripts/"+s.chr+"/ or its objects folder.";
        add(s.chr,false);add(s.chr+"/objects",true);
      }
    }
    b.replace_catalog(std::move(entries));
  }
  const auto picked=file_ui::draw(valid);
  if(picked.kind==Kind::Edits)box_editor::loadEdits(picked.token);
  if(picked.kind==Kind::Whole)box_editor::loadWholeFile(side,picked.object?box_editor::kObjectPrefix:"",picked.token);
  if(picked.kind==Kind::Move)box_editor::loadMoveFile(side,s.selected,picked.token);
}
} // file_ui
