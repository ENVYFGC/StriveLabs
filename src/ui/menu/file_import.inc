// The game thread asks the overlay for a file. Only an explicit choice comes
// back here. Keep the destination and the selected path under the same lock.
std::mutex g_browse_mutex;
std::filesystem::path g_browse_pick;
bool g_browse_font = false;
std::atomic<int> g_file_window_want{0};
std::atomic<bool> g_file_window_open{false};
std::string g_font_status;
ULONGLONG g_font_status_until = 0;

std::filesystem::path fontsDir() { return Settings::WORKING_DIRECTORY / "StriveLabs_fonts"; }
std::string utf8(const std::wstring& w);

void startBrowse(bool font = false) {
  if (!BindWatcherI::desktopInputEnabled() || g_file_window_open) return;
  if (imgui_overlay::running()) g_file_window_want = font ? 2 : 1;
  else if (!font) g_rec_status = L"Browse needs the overlay. Left and Right still cycle recordings.";
}

bool matchingFile(const std::filesystem::path& a, const std::filesystem::path& b) {
  std::error_code ec;
  if (std::filesystem::equivalent(a,b,ec)) return true;
  ec.clear();
  const auto size = std::filesystem::file_size(a,ec);
  if (ec || size > 32u*1024*1024 || std::filesystem::file_size(b,ec) != size || ec) return false;
  std::ifstream left(a,std::ios::binary), right(b,std::ios::binary);
  if (!left || !right) return false;
  char x[8192], y[8192];
  for (uintmax_t pos = 0; pos < size; pos += sizeof(x)) {
    const auto n = static_cast<std::streamsize>(std::min<uintmax_t>(size-pos,sizeof(x)));
    if (!left.read(x,n) || !right.read(y,n) || memcmp(x,y,static_cast<size_t>(n))) return false;
  }
  return true;
}

// Never overwrite a user's recording or bundled font, or switch to a
// different file just because it has the requested name. Reuse equal copies.
std::filesystem::path keepPickedFile(const std::filesystem::path& source, const std::filesystem::path& dir) {
  namespace fs = std::filesystem;
  std::error_code ec;
  if (!fs::is_regular_file(source,ec)) return {};
  fs::create_directories(dir,ec);
  if (ec) return {};
  if (fs::equivalent(source.parent_path(),dir,ec)) return source;
  const auto stem = source.stem().wstring(), ext = source.extension().wstring();
  for (int n=1; n<=999; ++n) {
    const fs::path target = dir / (n==1 ? source.filename().wstring() : stem+L" ("+std::to_wstring(n)+L")"+ext);
    if (fs::exists(target,ec)) {
      if (fs::is_regular_file(target,ec) && matchingFile(source,target)) return target;
      continue;
    }
    if (ec) return {};
    if (fs::copy_file(source,target,fs::copy_options::none,ec)) return target;
    if (ec != std::errc::file_exists) return {};
  }
  return {};
}

void applyBrowsePick() {
  std::filesystem::path pick;
  bool font = false;
  {
    std::lock_guard<std::mutex> lock(g_browse_mutex);
    pick.swap(g_browse_pick);
    font = g_browse_font;
  }
  if (pick.empty()) return;
  const auto ext = pick.extension().wstring();
  if (font) {
    g_font_status_until = GetTickCount64()+6500;
    std::ifstream in(pick,std::ios::binary);
    char magic[4]{};
    if ((_wcsicmp(ext.c_str(),L".ttf") && _wcsicmp(ext.c_str(),L".otf")) || !in.read(magic,4) ||
        (memcmp(magic,"OTTO",4) && memcmp(magic,"\0\1\0\0",4) && memcmp(magic,"true",4))) {
      g_font_status = "That file is not a supported TTF or OTF. Your previous font is still selected.";
      return;
    }
    const auto target = keepPickedFile(pick,fontsDir());
    if (target.empty()) {
      g_font_status = "Could not copy the font into StriveLabs_fonts. Your previous font is still selected.";
      return;
    }
    const auto name = utf8(target.filename().wstring());
    Settings::setOverlayFont(name);
    Settings::saveConfig();
    g_font_status = "Overlay font   " + name;
    return;
  }
  if (_wcsicmp(ext.c_str(),L".txt")) { g_rec_status = L"Choose a .txt recording."; return; }
  const auto target = keepPickedFile(pick,Settings::recordingsDir());
  if (target.empty()) { g_rec_status = L"Could not copy " + pick.filename().wstring(); return; }
  refreshRecordingFiles();
  for (size_t i=0; i<g_rec_files.size(); ++i) {
    if (_wcsicmp(g_rec_files[i].filename().c_str(),target.filename().c_str())==0) {
      g_rec_file_idx = i;
      g_rec_status = L"Picked " + target.filename().wstring();
      return;
    }
  }
  g_rec_status = L"Recording is no longer available. Refresh the folder and try again.";
}
