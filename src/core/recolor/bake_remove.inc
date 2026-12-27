  // Keep the running session intact. An unbake requests removal of one
  // revision at next startup, without mounting replacement game files.
  std::filesystem::path unbakeMarker(const std::filesystem::path& pak) {
    return std::filesystem::path(pak).replace_extension(".unbake");
  }
  std::string unbakeEntry(const std::filesystem::path& pak) {
    return "StriveLabs remove on restart\n" + pak.filename().string() + "\n";
  }
  bool pendingUnbake(const std::filesystem::path& pak) {
    if (pak.empty() || !bakeRootOK() || !bakeFileOK(unbakeMarker(pak))) return false;
    const auto entry = unbakeEntry(pak);
    std::error_code ec;
    if (std::filesystem::file_size(unbakeMarker(pak), ec) != entry.size() || ec) return false;
    std::ifstream f(unbakeMarker(pak), std::ios::binary);
    std::string got(entry.size(), '\0');
    return f.read(got.data(), got.size()) && got == entry;
  }
  bool unbakeSlot(const std::string& chr, const std::string& color, int expected, bool undo, std::string& err) {
    if (!bakeRootOK() || !bakeCode(chr) || (color != kAllColors && !bakeColor(color))) { err = "Unknown bake."; return false; }
    const auto pak = latestPak(chr + "_" + color);
    int order = 0;
    std::string key;
    if (!managedBake(pak,key,order) || key!=chr+"_"+color || order!=expected) {
      err = "The bake changed. Select it again."; return false;
    }
    const auto file = unbakeMarker(pak);
    std::error_code ec;
    if (undo) {
      if (!pendingUnbake(pak) || !std::filesystem::remove(file, ec)) { err = "Could not cancel this removal. Check the baked list."; return false; }
      return true;
    }
    if (unbaked(std::filesystem::path(pak).replace_extension(".txt")) || pendingUnbake(pak)) { err = "Already marked for removal."; return false; }
    const auto entry = unbakeEntry(pak);
    HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) { err = "The removal could not be scheduled. Check that the folder is writable."; return false; }
    DWORD n = 0;
    const bool written = WriteFile(f, entry.data(), static_cast<DWORD>(entry.size()), &n, nullptr) && n == entry.size() && FlushFileBuffers(f);
    CloseHandle(f);
    if (!written || !pendingUnbake(pak)) {
      std::filesystem::remove(file, ec);
      err = "The removal could not be verified."; return false;
    }
    return true;
  }
  bool unbaked(const std::filesystem::path& manifest) {
    for (const std::string& l : readLines(manifest)) if (l == "unbake") return true; // earlier versions
    return false;
  }
  bool removeManagedRevision(const std::filesystem::path& pak) {
    std::string key;
    int order = 0;
    if (!managedBake(pak,key,order)) return false;
    const bool pending = pendingUnbake(pak);
    std::error_code ec;
    if (!std::filesystem::remove(pak, ec)) return false;
    for (const char* ext : {".sig", ".txt"}) {
      const auto p = std::filesystem::path(pak).replace_extension(ext);
      if (bakeFileOK(p)) std::filesystem::remove(p, ec);
    }
    if (pending) std::filesystem::remove(unbakeMarker(pak), ec);
    return true;
  }
