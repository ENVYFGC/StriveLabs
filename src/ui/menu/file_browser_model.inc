// Files are enumerated on demand. No native dialog, shell launch, recursive
// scan, change of working directory, or file opening while merely browsing.
std::string tb_narrow(const std::wstring& w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8,0,w.data(),static_cast<int>(w.size()),nullptr,0,nullptr,nullptr);
  std::string out(static_cast<size_t>(n),'\0');
  if (n) WideCharToMultiByte(CP_UTF8,0,w.data(),static_cast<int>(w.size()),out.data(),n,nullptr,nullptr);
  return out;
}

namespace file_ui {
using Path = std::filesystem::path;
enum class Kind { None, Recording, Profile, Mix, Font, Textures, Picture, SlotFx, Recolor, Edits, Whole, Move };
enum class Order { Name, Modified, Size };
enum class Type { Folder, Text, Font, Image, Material, Effects, Fighter, Object, Recolor };
struct Entry {
  Path path;
  std::string label;
  Type type = Type::Text;
  unsigned long long size = 0, modified = 0;
  std::string token; // original identifier in the editor, independent of the label
  bool folder() const { return type==Type::Folder; }
};
struct Pick {
  Kind kind = Kind::None;
  std::vector<std::wstring> files;
  std::string token;
  bool object = false;
};
std::wstring wide(const std::string& s, UINT cp = CP_UTF8) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(cp,0,s.data(),static_cast<int>(s.size()),nullptr,0);
  std::wstring w(static_cast<size_t>(n),L'\0');
  if (n) MultiByteToWideChar(cp,0,s.data(),static_cast<int>(s.size()),w.data(),n);
  return w;
}
bool same(const Path& a, const Path& b) {
  return _wcsicmp(a.c_str(),b.c_str())==0;
}
bool isImage(const wchar_t* ext) {
  return !_wcsicmp(ext,L".png") || !_wcsicmp(ext,L".bmp") || !_wcsicmp(ext,L".tif") || !_wcsicmp(ext,L".tiff");
}
bool accepts(Kind kind, const Path& path, Type& type) {
  const auto ext = path.extension().wstring();
  if (kind==Kind::Recording || kind==Kind::Mix) { type=Type::Text; return !_wcsicmp(ext.c_str(),L".txt"); }
  if (kind==Kind::Profile) { type=Type::Text; return !_wcsicmp(ext.c_str(),L".slrec"); }
  if (kind==Kind::SlotFx) { type=Type::Effects; return !_wcsicmp(ext.c_str(),L".slfx"); }
  if (kind==Kind::Font) { type=Type::Font; return !_wcsicmp(ext.c_str(),L".ttf") || !_wcsicmp(ext.c_str(),L".otf"); }
  if (kind!=Kind::Textures && kind!=Kind::Picture) return false;
  if (isImage(ext.c_str())) { type=Type::Image; return true; }
  if (kind!=Kind::Textures || _wcsicmp(ext.c_str(),L".txt")) return false;
  const auto name = path.filename().wstring();
  if (!_wcsicmp(name.c_str(),L"effects.txt")) { type=Type::Effects; return true; }
  constexpr wchar_t suffix[] = L"_material_colors.txt";
  constexpr size_t len = std::size(suffix)-1;
  if (name.size()>len && !_wcsicmp(name.c_str()+name.size()-len,suffix)) { type=Type::Material; return true; }
  return false;
}
const char* title(Kind kind) {
  switch(kind) {
    case Kind::Recording: return "Choose a recording";
    case Kind::Profile: return "Open a recording profile";
    case Kind::Mix: return "Open mix TXT";
    case Kind::Font: return "Choose an overlay font";
    case Kind::Textures: return "Import textures";
    case Kind::Picture: return "Choose an effect picture";
    case Kind::SlotFx: return "Try a Dead Spike profile";
    case Kind::Recolor: return "Import a recolor";
    case Kind::Edits: return "Load saved edits";
    case Kind::Whole: return "Load a whole script";
    case Kind::Move: return "Load a move from file";
    default: return "Choose a file";
  }
}
const char* action(Kind kind) {
  switch(kind) {
    case Kind::Recording: return "Choose file";
    case Kind::Profile: case Kind::Mix: return "Preview";
    case Kind::SlotFx: return "Try in Training";
    case Kind::Font: return "Use font";
    case Kind::Textures: return "Import";
    case Kind::Picture: return "Use picture";
    case Kind::Recolor: return "Review";
    default: return "Load";
  }
}
const char* location(Kind kind) {
  switch(kind) {
    case Kind::Recording: return "Recordings";
    case Kind::Profile: return "Profiles";
    case Kind::Mix: return "Recordings";
    case Kind::Font: return "Fonts";
    default: return "Exports";
  }
}
struct FolderRead {
  HANDLE handle = INVALID_HANDLE_VALUE;
  WIN32_FIND_DATAW next{};
  FolderRead() = default;
  FolderRead(const FolderRead&)=delete;
  FolderRead& operator=(const FolderRead&)=delete;
  ~FolderRead(){close();}
  bool busy() const { return handle!=INVALID_HANDLE_VALUE; }
  void close(){ if(busy()){FindClose(handle);handle=INVALID_HANDLE_VALUE;} }
};
struct PathLess {
  bool operator()(const Path& a,const Path& b) const {return _wcsicmp(a.c_str(),b.c_str()) < 0;}
};
struct Browser {
  Kind kind = Kind::None;
  Order order = Order::Name;
  bool descending=false, from_menu=false, requested=false, editing=false, focus_path=false;
  bool reset_scroll=false, reveal=false, review=false, refresh_catalog=false;
  int filter=0, cursor=-1, anchor=-1, history_at=-1, last_frame=-1;
  int row=-1;
  Path home, start, dir, last_click;
  std::string context, subtitle, error, empty_hint;
  ImVec2 display{}, units{}, center{};
  float scale=0;
  char search[256]{};
  std::vector<char> address;
  std::vector<Path> history;
  std::set<Path,PathLess> picked;
  std::vector<Entry> items, reviewing;
  std::vector<int> shown;
  int listed_files=0;
  FolderRead read;
  bool catalog() const { return kind>=Kind::Recolor; }
  bool many() const { return kind==Kind::Textures; }
  bool colors() const { return kind==Kind::Textures || kind==Kind::Picture || kind==Kind::Recolor || kind==Kind::SlotFx; }
  bool scripts() const { return kind==Kind::Whole || kind==Kind::Edits || kind==Kind::Move; }
  bool in_menu() const {return kind==Kind::Recording || kind==Kind::Font;}
  bool in_profile() const {return kind==Kind::Mix || kind==Kind::Profile;}
  bool opened() const {return kind!=Kind::None;}
  const std::vector<Entry>& entries() const { return review ? reviewing : items; }
  const Entry& entry(int i) const {return entries()[shown[i]];}
  bool valid(int i) const {return i>=0 && i<static_cast<int>(shown.size());}
  bool on_folder() const {return valid(cursor) && entry(cursor).folder();}
  void clear() {
    const bool back_to_profiles=in_profile();
    read.close();
    kind=Kind::None;
    scale=0;
    requested=editing=focus_path=review=refresh_catalog=from_menu=false;
    descending=false;order=Order::Name;
    history_at=cursor=anchor=row=-1;filter=listed_files=0;
    search[0]=0;
    error.clear();subtitle.clear();context.clear();empty_hint.clear();
    home.clear();start.clear();dir.clear();last_click.clear();history.clear();address.clear();picked.clear();
    items.clear();reviewing.clear();shown.clear();
    reset_scroll=true;reveal=false;
    if(!back_to_profiles)ModMenu::instance().setFileWindowOpen(false);
  }
  void begin(Kind k, std::string info, std::string owner={}) {
    if(opened())clear();
    kind=k;subtitle=std::move(info);context=std::move(owner);
    requested=true;
    ModMenu::instance().setFileWindowOpen(true);
  }
  void rebuild(bool reset=true) {
    last_click.clear();
    const auto needle = wide(search);
    const auto& all = entries();
    shown.clear();listed_files=0;
    for(int i=0; i<static_cast<int>(all.size()); ++i) {
      const auto& e=all[i];
      if(!review && !e.folder() && filter) {
        if (many() && (filter==1 ? e.type!=Type::Image : e.type==Type::Image)) continue;
        if (kind==Kind::Whole && (filter==1 ? e.type!=Type::Fighter : e.type!=Type::Object)) continue;
      }
      if (!needle.empty()) {
        const auto name=review || (!catalog() && dir.empty()) ? e.path : e.path.filename();
        if(FindStringOrdinal(FIND_FROMSTART,name.c_str(),-1,needle.c_str(),-1,TRUE)<0)continue;
      }
      shown.push_back(i);
      if (!e.folder()) ++listed_files;
    }
    std::sort(shown.begin(),shown.end(),[&](int i,int j) {
      const auto& a=all[i]; const auto& b=all[j];
      if(a.folder()!=b.folder()) return a.folder();
      if(order==Order::Modified && a.modified!=b.modified)
        return descending ? a.modified>b.modified : a.modified<b.modified;
      if(order==Order::Size && a.size!=b.size)
        return descending ? a.size>b.size : a.size<b.size;
      int cmp=0;
      if(catalog())cmp=_wcsicmp(a.path.filename().c_str(),b.path.filename().c_str());
      if(!cmp)cmp=_wcsicmp(a.path.c_str(),b.path.c_str());
      return descending ? cmp>0 : cmp<0;
    });
    cursor=anchor=-1;
    if (!many() && !picked.empty()) {
      for(int i=0;i<static_cast<int>(shown.size());++i) if(picked.count(entry(i).path)) {cursor=i;break;}
      if(cursor<0) picked.clear();
    }
    if(reset)reset_scroll=true;
  }
  void sort(Order by) {
    descending=order==by ? !descending : by!=Order::Name;
    order=by;rebuild();
  }
  void finish_folder() {
    read.close();
    rebuild();
  }
  void step() {
    if (!read.busy()) return;
    // Bound work per frame. WIN32_FIND_DATA already has size and time, so
    // scrolling doesn't open files or query the disk for individual rows.
    const auto then=GetTickCount64();
    for(int j=0;j<384;++j) {
      const auto& f=read.next;
      if (f.cFileName[0]!=L'.' && !(f.dwFileAttributes & (FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_HIDDEN))) {
        const Path name=f.cFileName;
        Type type=Type::Folder;
        if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || accepts(kind,name,type)) {
          auto pair64=[](DWORD high,DWORD low){return (static_cast<unsigned long long>(high)<<32)|low;};
          items.push_back({dir/name,tb_narrow(name.wstring()),type,pair64(f.nFileSizeHigh,f.nFileSizeLow),
                           pair64(f.ftLastWriteTime.dwHighDateTime,f.ftLastWriteTime.dwLowDateTime)});
        }
      }
      if (!FindNextFileW(read.handle,&read.next)) {
        if (GetLastError()!=ERROR_NO_MORE_FILES) error="The folder changed while it was being read. Refresh to try again.";
        finish_folder();return;
      }
      if ((j&31)==31 && GetTickCount64()-then>2) break;
    }
  }
  void navigate(Path target, bool push=true, bool reload=false) {
    read.close();
    review=editing=focus_path=false;
    if(!target.empty()) {
      target=target.lexically_normal().make_preferred();
      if (!target.has_filename() && target!=target.root_path()) target=target.parent_path();
    }
    dir=target;
    if (push && (history_at<0 || !same(history[history_at],dir))) {
      history.resize(history_at+1);
      if (history.size()>=64) history.erase(history.begin());
      history.push_back(dir);history_at=static_cast<int>(history.size())-1;
    }
    if (!reload) search[0]=0;
    last_click.clear();
    if (!many() && !reload) picked.clear();
    cursor=anchor=-1;listed_files=0;error.clear();items.clear();shown.clear();reset_scroll=true;
    if(dir.empty()) {
      const DWORD drives=GetLogicalDrives();
      for(int i=0;i<26;++i) if(drives & (1u<<i)) {
        const auto drive=std::wstring(1,static_cast<wchar_t>(L'A'+i))+L":\\";
        items.push_back({drive,tb_narrow(drive),Type::Folder});
      }
      rebuild();return;
    }
    read.handle=FindFirstFileExW((dir/L"*").c_str(),FindExInfoBasic,&read.next,FindExSearchNameMatch,nullptr,0);
    if (!read.busy()) {
      const auto code=GetLastError();
      if(code!=ERROR_FILE_NOT_FOUND)
        error=code==ERROR_ACCESS_DENIED ? "Access denied. Choose another folder." : "Folder unavailable. Go back or choose another location.";
      rebuild();
    } else step();
  }
  void open(Kind k, const Path& root, const Path& preferred, std::string info, std::string owner={}) {
    begin(k,std::move(info),std::move(owner));
    std::error_code ec;
    home=root;
    start=!preferred.empty() && std::filesystem::is_directory(preferred,ec) ? preferred : home;
    if (!std::filesystem::is_directory(start,ec)) start.clear();
    if (k==Kind::Textures || k==Kind::Picture || k==Kind::SlotFx) {order=Order::Modified;descending=true;}
    navigate(start);
  }
  void history_move(int delta) {
    const int dest=history_at+delta;
    if(dest>=0 && dest<static_cast<int>(history.size())){history_at=dest;navigate(history[dest],false);}
  }
  void up(){if(!dir.empty())navigate(dir==dir.root_path()?Path{}:dir.parent_path());}
  void edit_path(){
    auto utf=tb_narrow(dir.wstring());
    address.assign(4*32768+1,0);
    if(utf.size()<address.size())std::copy(utf.begin(),utf.end(),address.begin());
    editing=focus_path=true;
  }
  void go() {
    if(!editing || address.empty())return;
    std::wstring s=wide(address.data());
    if(s.size()>=2 && s.front()==L'"' && s.back()==L'"')s=s.substr(1,s.size()-2);
    if(s.size()==2 && s[1]==L':')s+=L'\\';
    Path p=s;
    if(!p.is_absolute() && !dir.empty() && !p.has_root_name())p=dir/p;
    if(s.empty() || !p.is_absolute() || p.native().find_first_of(L"*?\"<>|")!=std::wstring::npos ||
       p.native().find(L':',2)!=std::wstring::npos || p.native().rfind(L"\\\\.",0)==0) {
      error="Enter a folder path, for example D:\\Recordings.";return;
    }
    navigate(p);
  }
  void select(int at,bool range=false,bool ctrl=false) {
    if(!valid(at))return;
    error.clear();cursor=at;
    const auto& e=entry(at);
    if(!many())picked.clear();
    if(e.folder()) {anchor=-1;return;}
    if(many() && range && valid(anchor)) {
      for(int i=std::min(at,anchor);i<=std::max(at,anchor);++i)if(!entry(i).folder())picked.insert(entry(i).path);
    } else {
      if(many() && picked.count(e.path) && (ctrl || !range))picked.erase(e.path);
      else picked.insert(e.path);
      anchor=at;
    }
  }
  void select_shown() {
    if(!many())return;
    for(int i:shown)if(!entries()[i].folder())picked.insert(entries()[i].path);
    cursor=anchor=-1;
  }
  void toggle_review() {
    if(!many() || read.busy())return;
    review=!review;reviewing.clear();search[0]=0;error.clear();
    if(review)for(const auto& file:picked) {
        Type t{};
        if(accepts(kind,file,t))reviewing.push_back({file,tb_narrow(file.filename().wstring()),t});
    }
    rebuild();
  }
  void replace_catalog(std::vector<Entry> list) {
    items=std::move(list);refresh_catalog=false;error.clear();rebuild();
  }
  bool confirm(Pick& result) {
    if(read.busy() || editing)return false;
    if(on_folder()){navigate(entry(cursor).path);return false;}
    if(picked.empty() || (!many() && picked.size()!=1))return false;
    if(catalog()) {
      if(!valid(cursor) || !picked.count(entry(cursor).path))return false;
      result.token=entry(cursor).token;
      result.object=entry(cursor).type==Type::Object;
    } else {
      for(const auto& path:picked){
        Type t{};std::error_code ec;
        if(!accepts(kind,path,t) || !std::filesystem::is_regular_file(path,ec)){
          if(many()) {
            if(!review)toggle_review();
            else {search[0]=0;rebuild();}
            for(int i=0;i<static_cast<int>(shown.size());++i)if(same(entry(i).path,path)){
              cursor=i;reveal=true;break;
            }
            error="File unavailable. Uncheck the highlighted file to continue.";
          } else {
            error="File unavailable. Refresh and choose another file.";
          }
          result={};return false;
        }
        result.files.push_back(path.wstring());
      }
    }
    result.kind=kind;return true;
  }
};
Browser browser;
} // file_ui
