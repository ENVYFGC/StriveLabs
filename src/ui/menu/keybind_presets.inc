// Game-thread storage. StriveLabs.txt remains the live configuration, including
// for earlier versions. Keep all named copies in a separate, versioned file.
// A profile name is display text only and is never used as a filesystem path.
struct KeyPresets {
  using Map = binds::Mapping;
  using Type = MenuClick::Type;
  struct Slot { unsigned id; std::string name; Map map; binds::Shortcut jump{}; };
  static constexpr size_t max_slots = binds::PRESET_LIMIT;
  static constexpr const char* legacyHeader = "StriveLabs keybind presets 1";
  static constexpr const char* header = "StriveLabs keybind presets 2";
  const std::filesystem::path path = Settings::WORKING_DIRECTORY / "StriveLabs_keybinds.txt";
  std::vector<Slot> slots;
  size_t active = 0;
  unsigned revision = 1;
  std::optional<Map> undo;
  std::string source, error;
  bool blocked = false;

  static std::string trim(std::string name) {
    const auto first = name.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    return name.substr(first, name.find_last_not_of(' ') - first + 1);
  }
  static bool validName(const std::string& s) {
    return !s.empty() && s.size() <= 48 && s == trim(s) &&
      std::none_of(s.begin(), s.end(), [](unsigned char ch) { return ch < 32 || ch == 127; }) &&
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0) > 0;
  }
  static bool sameName(const std::string& a, const std::string& b) {
    wchar_t x[50]{}, y[50]{};
    MultiByteToWideChar(CP_UTF8, 0, a.c_str(), -1, x, 50);
    MultiByteToWideChar(CP_UTF8, 0, b.c_str(), -1, y, 50);
    return CompareStringOrdinal(x, -1, y, -1, TRUE) == CSTR_EQUAL;
  }
  bool duplicate(const std::string& name, int ignore = -1) const {
    for (int i = 0; i < static_cast<int>(slots.size()); ++i)
      if (i != ignore && sameName(slots[i].name, name)) return true;
    return false;
  }
  unsigned nextId() const {
    unsigned id = 1;
    while (std::any_of(slots.begin(), slots.end(), [&](const auto& slot) { return slot.id == id; })) ++id;
    return id;
  }
  static bool numeral(std::string_view s, unsigned& x) {
    if (s.empty()) return false;
    const auto end = s.data() + s.size();
    const auto p = std::from_chars(s.data(), end, x);
    return p.ec == std::errc{} && p.ptr == end;
  }
  using Pair = binds::Shortcut;
  using Cycle = std::array<Pair,binds::SWITCH_COUNT>;
  Cycle navigation{};
  unsigned last_used = 0;
  static constexpr const char* navFields[] = {"next","previous","last"};
  static constexpr int recovery = BindWatcherI::KEY_CTRL | BindWatcherI::KEY_SHIFT | VK_F5;
  static constexpr int withMods = BindWatcherI::KEY_CTRL | BindWatcherI::KEY_ALT;
  static constexpr int suggested[] = {withMods | VK_NEXT, withMods | VK_PRIOR, withMods | VK_HOME};
  static_assert(std::size(suggested)==binds::SWITCH_COUNT && std::size(navFields)==binds::SWITCH_COUNT);

  static void writePair(std::ostream& out,const char* field,Pair v) {
    out << field << '=' << v.key << ' ' << v.pad << '\n';
  }
  static bool readPair(std::istream& in,const char* field,Pair& out) {
    std::string text;
    if (!std::getline(in,text) || !text.starts_with(std::string(field)+"="))return false;
    const auto at=text.find(' '), start=std::strlen(field)+1;
    unsigned key=0,pad=0;
    if(at==std::string::npos || at<=start ||
       !numeral(std::string_view(text).substr(start,at-start),key) ||
       !numeral(std::string_view(text).substr(at+1),pad) ||
       key>0x7ff || pad>0xffff || (key && !(key&0xff)) || key==recovery)return false;
    out={static_cast<int>(key),static_cast<unsigned short>(pad)};
    return true;
  }
  static bool clashes(Pair p,Pair q) {
    return (p.key && p.key==q.key) || (p.pad && p.pad==q.pad);
  }
  static int usedIn(Pair p,const Map& m) {
    for(int i=0;i<binds::COUNT;++i)
      if(clashes(p,{m.keys[i],m.pads[i]}))return i;
    return -1;
  }
  std::string occupied(Pair p,int skip=-1) const {
    if(p.key==recovery)return "Ctrl+Shift+F5 is reserved for menu recovery.";
    for(int i=0;i<binds::SWITCH_COUNT;++i)
      if(skip!=binds::PRESET_NEXT+i && clashes(p,navigation[i]))
        return std::string("Already used by ")+utf8(binds::LABELS[binds::PRESET_NEXT+i])+".";
    for(size_t i=0;i<slots.size();++i)
      if(!(skip==binds::PRESET_DIRECT && i==active) && clashes(p,slots[i].jump))
        return "Already switches to "+slots[i].name+".";
    return {};
  }
  std::string normalConflict(Pair p) const {
    for(const auto& slot:slots){
      const int id=usedIn(p,slot.map);
      if(id>=0)return "Already used by "+utf8(binds::LABELS[id])+" in "+slot.name+".";
    }
    return {};
  }
  // An unassigned default can be reused. If the user later restores that
  // default, show the exact conflict before changing any action in the group.
  bool canRestore(const Map& next) {
    for (int i = 0; i < binds::COUNT; ++i) {
      if (!blocked) {
        auto conflict = occupied({next.keys[i], next.pads[i]});
        if (!conflict.empty()) {
          error = utf8(binds::LABELS[i]) + " could not be restored. " + conflict;
          imgui_overlay::note(error);
          return false;
        }
      }
    }
    return true;
  }
  void publish() const {
    binds::SwitchMap map;
    if(!blocked){
      map.active=static_cast<unsigned>(active);
      map.cycle=navigation;
      for(size_t i=0;i<slots.size();++i)map.direct[i]=slots[i].jump;
    }
    binds::setSwitches(map);
  }
  void configure() {
    if(!blocked && (source.empty() || source.starts_with(legacyHeader))) {
      for(int i=0;i<binds::SWITCH_COUNT;++i) {
        Pair p{suggested[i],0};
        if(normalConflict(p).empty())navigation[i]=p;
      }
    }
    if(!blocked){
      // Respect manually edited active settings. Disable the conflicting
      // switch, leaving the ordinary action and all other shortcuts alone.
      auto check=[&](Pair& p){
        if(p.key && !normalConflict({p.key,0}).empty()){p.key=0;error="An existing key took priority over a preset shortcut.";}
        if(p.pad && !normalConflict({0,p.pad}).empty()){p.pad=0;error="An existing button took priority over a preset shortcut.";}
      };
      for(auto& p:navigation)check(p);
      for(auto& s:slots)check(s.jump);
    }
    publish();
  }
  bool assign(int id,binds::Device device,int code) {
    if(id>=binds::GAME_BASE || slots.empty())return true;
    if(blocked && !binds::isSwitch(id))return true;
    if(blocked)return false;
    error.clear();
    Pair p;
    if(device==binds::Device::Keyboard)p.key=code;
    else p.pad=static_cast<unsigned short>(code);
    if(code){
      error=occupied(p,id);
      if(!error.empty())return false;
      if(!binds::isSwitch(id)){
        const auto m=binds::currentMapping();
        for(int i=0;i<binds::COUNT;++i){
          if(i==id || !clashes(p,{m.keys[i],m.pads[i]}))continue;
          if(i>=binds::LEGACY_COUNT || id>=binds::LEGACY_COUNT) {
            error="Already used by "+utf8(binds::LABELS[i])+". Clear that binding first.";
            return false;
          }
        }
        return true;
      }
      error=normalConflict(p);
      if(!error.empty())return false;
    }
    if(!binds::isSwitch(id))return true;
    auto nav=navigation;
    auto next=slots;
    auto& to=id==binds::PRESET_DIRECT ? next[active].jump : nav[id-binds::PRESET_NEXT];
    if(device==binds::Device::Keyboard)to.key=p.key;
    else to.pad=p.pad;
    if(!write(next,&nav))return false;
    slots.swap(next);
    navigation=nav;
    ++revision;
    publish();
    return true;
  }
  // A shortcut uses the same validated activation path as the selector.
  void shortcut(int request,bool hardPaused) {
    if(blocked || slots.empty() || binds::capturing>=0 || request<0)return;
    // A physical shortcut has no stale UI snapshot. Incorporate any capture
    // that just finished before passing the current revision to perform().
    edited();
    size_t target=active;
    if(request==0)target=(active+1)%slots.size();
    else if(request==binds::PRESET_PREVIOUS-binds::PRESET_NEXT)target=(active+slots.size()-1)%slots.size();
    else if(request==binds::PRESET_LAST-binds::PRESET_NEXT){
      for(size_t i=0;i<slots.size();++i)if(slots[i].id==last_used)target=i;
      if(target==active && slots.size()==2)target=1-active;
    }else target=static_cast<size_t>(request-binds::SWITCH_COUNT);
    if(target>=slots.size())return;
    if(target==active){
      if(request==binds::PRESET_LAST-binds::PRESET_NEXT && slots.size()>2)
        imgui_overlay::note("Switch presets once to use Last used.");
      else imgui_overlay::note("Preset   "+slots[active].name);
      return;
    }
    const auto& m=slots[target].map;
    if(hardPaused && !m.keys[binds::PAUSE] && !m.pads[binds::PAUSE]){
      imgui_overlay::note("Resume first. This preset has no Pause binding.");
      return;
    }
    perform(Type::PresetUse,static_cast<int>(target),0,revision);
    imgui_overlay::note(active==target?"Preset   "+slots[active].name:
                        !error.empty()?error:"Current buttons kept. Try switching again.");
  }
  bool backupLegacy() {
    if(!source.starts_with(legacyHeader))return true;
    for(int i=0;i<100;++i) {
      auto bak=path;
      bak+=i?".v1."+std::to_string(i)+".bak":std::string(".v1.bak");
      std::error_code ec;
      if(!std::filesystem::exists(bak,ec) &&
         !std::filesystem::copy_file(path,bak,std::filesystem::copy_options::none,ec))return false;
      if(ec || std::filesystem::file_size(bak,ec)!=source.size())continue;
      std::ifstream f(bak,std::ios::binary);
      std::string data(source.size(),'\0');
      if(f.read(data.data(),static_cast<std::streamsize>(data.size())) && data==source)return true;
    }
    return false;
  }


  // Read by action name so an enum reordering never reassigns a button.
  // Reject truncated, malformed and unknown versions without rewriting the file.
  static bool readMap(std::istream& stream, Map& m, bool legacy) {
    std::map<std::string, unsigned> fields;
    std::string line;
    bool ended = false;
    while (std::getline(stream, line)) {
      if (line == "end") { ended = true; break; }
      const auto eq = line.find('=');
      unsigned n = 0;
      if (eq == std::string::npos || !numeral(std::string_view(line).substr(eq + 1), n) ||
          !fields.emplace(line.substr(0, eq), n).second) return false;
    }
    if (!ended) return false;
    auto field = [&](const std::string& name, unsigned highest, auto& value) {
      const auto it = fields.find(name);
      if (it == fields.end() || it->second > highest) return false;
      value = static_cast<std::remove_reference_t<decltype(value)>>(it->second);
      fields.erase(it);
      return true;
    };
    if (!field("takeover_use_mod_binds", 1, m.custom)) return false;
    for (int i = 0; i < (legacy ? binds::LEGACY_COUNT : binds::COUNT); ++i)
      if (!field(std::string("bind_") + binds::NAMES[i], 0x7ff, m.keys[i]) ||
          !field(std::string("pad_") + binds::NAMES[i], 0xffff, m.pads[i])) return false;
    for (int i = 0; i < binds::G_COUNT; ++i)
      if (!field(std::string("gbind_") + binds::G_NAMES[i], 0xff, m.game_keys[i]) ||
          !field(std::string("gpad_") + binds::G_NAMES[i], 0xffff, m.game_pads[i])) return false;
    return fields.empty();
  }
  bool decode(std::string data) {
    if (data.empty()) return true; // no bank yet
    for (size_t i = 0; i < data.size(); ++i)
      if (data[i] == '\r' && (i + 1 == data.size() || data[i + 1] != '\n')) return false;
    data.erase(std::remove(data.begin(), data.end(), '\r'), data.end());
    std::istringstream in(data);
    std::string line;
    if (!std::getline(in, line) || (line != header && line != legacyHeader)) return false;
    const bool legacy=line==legacyHeader;
    std::set<int> usedKeys,usedPads;
    auto shortcutLine=[&](const char* name,Pair& p){
      return readPair(in,name,p) && (!p.key || usedKeys.insert(p.key).second) && (!p.pad || usedPads.insert(p.pad).second);
    };
    if(!legacy)for(int i=0;i<binds::SWITCH_COUNT;++i)
      if(!shortcutLine(navFields[i],navigation[i]))return false;
    std::set<unsigned> ids;
    while (std::getline(in, line)) {
      if (!line.starts_with("preset=") || slots.size() >= max_slots) return false;
      const auto space = line.find(' ', 7);
      Slot s{};
      if (space == std::string::npos || !numeral(std::string_view(line).substr(7, space - 7), s.id) ||
          !s.id || !ids.insert(s.id).second) return false;
      s.name = line.substr(space + 1);
      if (!validName(s.name) || duplicate(s.name) || (!legacy && !shortcutLine("jump",s.jump)) || !readMap(in, s.map,legacy)) return false;
      slots.push_back(std::move(s));
    }
    return !slots.empty() && in.eof();
  }
  bool readSource(std::string& data) const {
    data.clear();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return !ec;
    const auto n = std::filesystem::file_size(path, ec);
    if (ec || n == 0 || n > 512 * 1024) return false;
    std::ifstream f(path, std::ios::binary);
    data.resize(static_cast<size_t>(n));
    return f.read(data.data(), static_cast<std::streamsize>(n)) && f.peek() == EOF;
  }
  void load() {
    loadSlots();
    configure();
  }
  void loadSlots() {
    if (!readSource(source) || !decode(source)) {
      blocked = true;
      error = "Cannot read StriveLabs_keybinds.txt. Your current buttons are still active.";
      slots.clear();
    }
    const auto current = binds::currentMapping();
    if (!blocked) {
      for (size_t i = 0; i < slots.size(); ++i) {
        if (slots[i].id != Settings::active_preset) continue;
        // The active settings may have been edited outside the preset manager.
        active = i;
        slots[i].map = current;
        return;
      }
      for (size_t i = 0; i < slots.size(); ++i) {
        if (slots[i].map != current) continue;
        active = i;
        Settings::active_preset = slots[i].id;
        return;
      }
    }
    std::string name = "My controls";
    for (int n = 2; duplicate(name); ++n) name = "My controls " + std::to_string(n);
    if (slots.size() >= max_slots) {
      blocked = true;
      error = "Preset list is full. Current bindings kept outside the file.";
      slots.clear();
    }
    active = slots.size();
    slots.push_back({nextId(), name, current});
  }
  bool write(const std::vector<Slot>& proposed,const Cycle* nav=nullptr) {
    if (blocked) return false;
    std::string now;
    if (!readSource(now) || now != source) {
      error = "Preset file changed outside StriveLabs. Reopen the game before switching.";
      return false;
    }
    std::ostringstream out;
    out << header << "\n";
    for(int i=0;i<binds::SWITCH_COUNT;++i)writePair(out,navFields[i],(nav?*nav:navigation)[i]);
    for (const auto& slot : proposed) {
      out << "preset=" << slot.id << " " << slot.name << "\n";
      writePair(out,"jump",slot.jump);
      binds::save(out, slot.map);
      out << "end\n";
    }
    std::string bytes = out.str();
    if (bytes == source) return true;
    if (!backupLegacy()) {
      error="Could not back up the existing preset file. No changes made.";
      return false;
    }
    auto tmp = path;
    tmp += L".new";
    // Two copies of the game may share a folder. Only replace a file whose
    // bytes still match the version that this process loaded.
    error = "Could not save StriveLabs_keybinds.txt. Current buttons kept.";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
              written == bytes.size() && FlushFileBuffers(h);
    CloseHandle(h);
    std::error_code ec;
    if (ok && readSource(now) && now == source) {
      std::filesystem::rename(tmp, path, ec);
      if (!ec) { source = std::move(bytes); error.clear(); return true; }
    }
    std::filesystem::remove(tmp, ec);
    return false;
  }
  void edited() {
    if (blocked || slots.empty()) return;
    const Map current = binds::currentMapping();
    if (slots[active].map == current) return;
    slots[active].map = current;
    undo.reset();
    ++revision;
    error.clear();
    if (!source.empty()) write(slots);
  }
  bool activate(size_t index) {
    if (!Settings::saveConfig(&slots[index].map, slots[index].id)) {
      error = "Could not save StriveLabs.txt. The current preset is still active.";
      return false;
    }
    last_used=slots[active].id;
    active = index;
    publish();
    undo.reset();
    ++revision;
    return true;
  }
  int swapMask() const {
    const auto& m = slots[active].map;
    const auto different = [](const auto& a) {
      return a[binds::TRAINING_RECORD] != a[binds::PAUSE] || a[binds::TRAINING_PLAYBACK] != a[binds::ADVANCE];
    };
    return (different(m.keys) ? 1 : 0) | (different(m.pads) ? 2 : 0);
  }
  void perform(Type action, int index, int option, unsigned expected, std::string name = {}) {
    if (blocked || slots.empty() || binds::capturing >= 0) return;
    edited();
    if (revision != expected || index < 0 || static_cast<size_t>(index) >= slots.size()) return;
    const auto at = static_cast<size_t>(index);
    error.clear();
    if (action == Type::PresetUse) {
      if (at != active && write(slots)) activate(at);
      return;
    }
    if (action == Type::PresetDelete) {
      if (at == active) { error = "Switch presets before deleting the active one."; return; }
      auto copy = slots;
      copy.erase(copy.begin() + index);
      if (!write(copy)) return;
      slots.swap(copy);
      if(last_used==copy[at].id)last_used=0;
      if (at < active) --active;
      publish();
      ++revision;
      return;
    }
    if (at != active) return;
    if (action == Type::PresetClear || action == Type::PresetDefaults || action == Type::PresetUndo) {
      if (action == Type::PresetUndo && !undo) return;
      const auto before = slots[active].map;
      const Map next = action == Type::PresetUndo ? *undo : action == Type::PresetDefaults ? binds::defaultMapping() : Map{};
      if (before == next || !canRestore(next)) return;
      if (!source.empty() && !write(slots)) return;
      if (!Settings::saveConfig(&next, source.empty() ? 0 : slots[active].id)) {
        error = "Could not save StriveLabs.txt. Buttons are unchanged.";
        return;
      }
      if (action == Type::PresetUndo) undo.reset(); else undo = before;
      slots[active].map = next;
      ++revision;
      if (!source.empty()) write(slots);
      return;
    }
    if (action != Type::PresetNew && action != Type::PresetRename) return;
    name = trim(name);
    if (!validName(name)) { error = "Enter a valid preset name."; return; }
    if (duplicate(name, action == Type::PresetRename ? index : -1)) { error = "That preset name is already in use."; return; }
    auto copy = slots;
    if (action == Type::PresetRename) copy[active].name = name;
    else {
      if (copy.size() >= max_slots) { error = "Delete an unused preset to make room."; return; }
      if (option < 0 || option > 4 || (option > 0 && option < 4 && !(swapMask() & option))) {
        error = "Set Record, Play, Pause or Advance Frame on this device first.";
        return;
      }
      Map m = option == 4 ? binds::defaultMapping() : copy[active].map;
      if (option == 4 && !canRestore(m)) return;
      auto exchange = [](auto& a) {
        std::swap(a[binds::TRAINING_RECORD], a[binds::PAUSE]);
        std::swap(a[binds::TRAINING_PLAYBACK], a[binds::ADVANCE]);
      };
      if (option & 1) exchange(m.keys);
      if (option & 2) exchange(m.pads);
      copy.push_back({nextId(), name, m});
    }
    if (!write(copy)) return;
    slots.swap(copy);
    ++revision;
    if (action == Type::PresetNew) activate(slots.size() - 1);
    else if (!Settings::active_preset && !Settings::saveConfig(&slots[active].map, slots[active].id))
      error = "Preset renamed. Could not update StriveLabs.txt.";
  }
  void cycle(bool forward) {
    if (slots.size() < 2) return;
    const auto at = (active + (forward ? 1 : slots.size() - 1)) % slots.size();
    perform(Type::PresetUse, static_cast<int>(at), 0, revision);
  }
  void present(KeyPresetView& out) const {
    out.active = static_cast<int>(active);
    out.revision = revision;
    out.can_undo = undo.has_value();
    out.recovery = binds::menuUnassigned();
    out.blocked = blocked;
    out.notice = error;
    out.swappable = swapMask();
    for (const auto& slot : slots) {
      out.names.push_back(slot.name);
      std::string jump;
      if(slot.jump.key)jump=utf8(binds::keyName(slot.jump.key));
      if(slot.jump.pad)jump+=(jump.empty()?"":"   /   ")+utf8(binds::padName(slot.jump.pad));
      out.jumps.push_back(std::move(jump));
    }
    size_t i = 0;
    for (int a : {binds::TRAINING_RECORD, binds::TRAINING_PLAYBACK, binds::PAUSE, binds::ADVANCE}) {
      out.keys[i] = utf8(binds::keyName(binds::key[a]));
      out.pads[i++] = utf8(binds::padName(binds::pad[a]));
    }
  }
};
KeyPresets key_presets;
