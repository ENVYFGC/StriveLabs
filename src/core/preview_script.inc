  bool verOf(const std::string& name, const std::string& base, std::string& ver) {
    if (name == base || name == base + kNexusSuffix) { ver.clear(); return true; }
    if (name.size() != base.size() + 4 || name.compare(0, base.size(), base) != 0 || name[base.size()] != '_') return false;
    for (size_t k = base.size() + 1; k < name.size(); k++) if (name[k] < '0' || name[k] > '9') return false;
    ver = name.substr(base.size() + 1);
    return true;
  }

  // Only compare identity on the game thread. Never retain a UObject from the
  // enumeration, or read through an address cached from an earlier fighter.
  using ScriptObjects = std::vector<RC::Unreal::UObject*>;
  enum class ScriptOwner { Unknown, Standard, Nexus };
  struct PreviewScript {
    const void* fighter = nullptr;
    const void* holder = nullptr;
    const uint8_t* data = nullptr;
    unsigned load = 0;
    std::string chr;
    ScriptOwner owner = ScriptOwner::Unknown;
  };
  PreviewScript g_previewScripts[2];

  ScriptOwner scriptOwner(const std::string& chr, const uint8_t* file, const ScriptObjects& objects) {
    const std::string base = "BBS_" + chr;
    ScriptOwner result = ScriptOwner::Unknown;
    for (auto* obj : objects) {
      if (!obj) continue;
      const std::string name = narrowName(obj->GetName());
      std::string version;
      if (!verOf(name, base, version)) continue;
      const auto* b = reinterpret_cast<const uint8_t*>(obj);
      if (!readable(b + 0x28, 0xA0 - 0x28)) continue;
      for (size_t off = 0x28; off + 8 <= 0xA0; off += 8) {
        if (*reinterpret_cast<const uint8_t* const*>(b + off) != file) continue;
        // As with the direct test, any matching Stylish asset takes precedence.
        if (name != base && version.empty()) return ScriptOwner::Nexus;
        result = ScriptOwner::Standard;
        break;
      }
    }
    return result;
  }

  // Apply, save and export still check the live objects directly.
  bool onNexus(asw_entity* e) {
    const uint8_t* file = fileOf(e);
    const std::string chr = sideChr(e);
    if (!file || chr.empty()) return false;
    ScriptObjects objects;
    RC::Unreal::UObjectGlobals::FindAllOf(STR("REDBBSData"), objects);
    return scriptOwner(chr, file, objects) == ScriptOwner::Nexus;
  }

  // File ownership is stable for a loaded script. Seed the two independent
  // preview slots from the enumeration already needed for object scripts.
  // Missing metadata is never evidence for a standard script. Retry it.
  bool previewNexus(int side, asw_entity* e, const ScriptObjects* loaded = nullptr) {
    if (side < 0 || side >= 2) return true;
    auto& last = g_previewScripts[side];
    const auto* file = fileOf(e);
    const auto chr = sideChr(e);
    if (!file || chr.empty()) {
      last = {};
      return false;
    }
    const auto load = combo_trials::loadNumber();
    if (!loaded && last.owner != ScriptOwner::Unknown && last.load == load &&
        last.fighter == e && last.holder == e->bbs_file && last.data == file && last.chr == chr)
      return last.owner == ScriptOwner::Nexus;

    ScriptObjects objects;
    if (!loaded) {
      RC::Unreal::UObjectGlobals::FindAllOf(STR("REDBBSData"), objects);
      loaded = &objects;
    }
    const auto owner = scriptOwner(chr, file, *loaded);
    last = {e, e->bbs_file, file, load, chr, owner};
    return owner == ScriptOwner::Nexus;
  }
