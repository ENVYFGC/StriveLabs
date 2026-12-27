  // Copy, palette load, import and whole-color reset use the same path.
  // Operations run under g_files_m. Only the reviewed destination slot moves.
  namespace color_files {
    namespace fs = std::filesystem;
    using Bytes = std::vector<uint8_t>;
    using Items = std::map<std::string, Bytes>;
    using Blocks = std::map<std::string,std::vector<std::string>>;
    bool plain(const std::string& name) {
      return !name.empty() && name.size() < 224 && name.front() != '.' && name.find("..") == std::string::npos &&
        name.find_first_of("\\/:*?\"<>|") == std::string::npos && name.back() != ' ' && name.back() != '.' &&
        std::none_of(name.begin(),name.end(),[](unsigned char c) { return c < 32 || c == 127; });
    }
    bool valid(const std::string& suffix) {
      return plain(suffix) && ((suffix.size()>4 && suffix.ends_with(".txt")) || (suffix.size()>11 && suffix.ends_with("_paint.slpn")));
    }
    bool folder(const fs::path& p) {
      const auto a = GetFileAttributesW(p.c_str());
      return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
    }
    bool regular(const fs::path& p) {
      const auto a = GetFileAttributesW(p.c_str());
      return a != INVALID_FILE_ATTRIBUTES && !(a & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
    }
    bool read(const fs::path& p, Bytes& bytes) {
      std::error_code ec;
      if (!regular(p)) return false;
      auto size = fs::file_size(p,ec);
      if (ec || size > (std::numeric_limits<size_t>::max)() || size > static_cast<uintmax_t>((std::numeric_limits<std::streamsize>::max)())) return false;
      std::ifstream f(p,std::ios::binary);
      if (!f) return false;
      bytes.resize(static_cast<size_t>(size));
      if (size && !f.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(size))) return false;
      return f.peek()==std::char_traits<char>::eof() && !f.bad();
    }
    bool hasEdits(const Items& items) {
      return std::any_of(items.begin(),items.end(),[](const auto& item) {
        return !item.first.starts_with("names_") && !item.second.empty();
      });
    }
    using Selection = std::set<std::string>;
    bool readSlot(const fs::path& dir, const std::string& color, Items& out, const Selection* only=nullptr) {
      out.clear();
      if (color.size()!=7 || !color.starts_with("Color") || color.find_first_not_of("0123456789",5)!=std::string::npos) return false;
      std::error_code ec;
      if (!fs::exists(dir,ec)) return !ec;
      if (ec || !folder(dir)) return false;
      if (only) {
        for (const auto& suffix : *only) {
          if (!valid(suffix) || suffix.starts_with("names_")) return false;
          const auto path=dir/(color+"_"+suffix);
          if (fs::exists(path,ec) && !read(path,out[suffix])) return false;
          if (ec) return false;
        }
        return true;
      }
      fs::directory_iterator it(dir,ec), end;
      for (; !ec && it!=end; it.increment(ec)) {
        const auto& path=it->path();
        const auto name=narrow(path.filename().wstring());
        if (!name.starts_with(color+"_") || (!name.ends_with(".txt") && !name.ends_with(".slpn"))) continue;
        const auto suffix=name.substr(color.size()+1);
        if (!valid(suffix) || suffix.starts_with("names_") || !read(path,out[suffix])) return false;
      }
      return !ec;
    }
    bool writeNew(const fs::path& path, const Bytes& bytes) {
      HANDLE f=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
      if (f==INVALID_HANDLE_VALUE) return false;
      bool ok=true;
      for (size_t pos=0;pos<bytes.size();) {
        DWORD n=0;
        const auto count=static_cast<DWORD>((std::min)(bytes.size()-pos,size_t(1<<20)));
        if (!WriteFile(f,bytes.data()+pos,count,&n,nullptr) || n!=count) { ok=false; break; }
        pos+=n;
      }
      ok=ok && FlushFileBuffers(f);
      CloseHandle(f);
      Bytes check;
      if (ok && read(path,check) && check==bytes) return true;
      std::error_code ec;
      fs::remove(path,ec);
      return false;
    }
    Bytes serialize(const std::string& chr,const std::string& color,const std::string& meta,const Items& items) {
      std::ostringstream out;
      out<<"STPL 2\ncharacter\t"<<chr<<"\nfrom\t"<<color<<"\n"<<meta;
      for (const auto& [name,bytes] : items) {
        out<<"file\t"<<name<<"\n";
        if (name.ends_with("_paint.slpn")) {
          const auto encoded=base64(bytes);
          for (size_t i=0;i<encoded.size();i+=96) out<<"|"<<encoded.substr(i,96)<<"\n";
        } else {
          std::istringstream in(std::string(bytes.begin(),bytes.end()));
          std::string line;
          while (std::getline(in,line)) {
            if (!line.empty() && line.back()=='\r') line.pop_back();
            out<<"|"<<line<<"\n";
          }
        }
        out<<"end\n";
      }
      const auto text=out.str();
      return Bytes(text.begin(),text.end());
    }
    bool parse(const fs::path& path, const std::string& character, Blocks& blocks, Items& files, std::string& error) {
      error="The recolor file is incomplete or invalid. Nothing changed.";
      if (!regular(path)) return false;
      std::ifstream in(path,std::ios::binary);
      std::string line;
      auto next=[&]() {
        if (!std::getline(in,line)) return false;
        if (!line.empty() && line.back()=='\r') line.pop_back();
        return true;
      };
      if (!next() || (line!="STPL 1" && line!="STPL 2")) return false;
      const bool marked=line=="STPL 2";
      std::string cur,chr;
      std::set<std::string> seen;
      blocks.clear();
      files.clear();
      while (next()) {
        if (line.find('\0') != std::string::npos) return false;
        if (cur.empty()) {
          if (line.starts_with("character\t")) {
            if (!chr.empty()) return false;
            chr=line.substr(10);
          } else if (line.starts_with("file\t")) {
            cur=line.substr(5);
            if (!plain(cur) || (!valid(cur) && !cur.ends_with("_look.slkl"))) return false;
            std::string lowered=cur;
            for (char& c:lowered) c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (!seen.insert(lowered).second) return false;
            blocks.try_emplace(cur);
          } else if (line=="end" || line.starts_with("|")) return false;
        } else if (line=="end") cur.clear();
        else if (!marked) blocks[cur].push_back(line);
        else if (line.starts_with("|")) blocks[cur].push_back(line.substr(1));
        else return false;
      }
      if (in.bad() || !in.eof() || !cur.empty()) return false;
      if (chr!=character) { error="This recolor belongs to a different fighter or costume."; return false; }
      bool hasContent=false;
      for (const auto& [name,lines] : blocks) {
        if (name.ends_with("_look.slkl")) continue;
        const bool names=name.starts_with("names_");
        if (names && !name.ends_with(".txt")) return false;
        auto& data=files[name];
        if (name.ends_with("_paint.slpn")) {
          std::string encoded;
          for (const auto& l : lines) encoded+=l;
          data=unbase64(encoded);
          if (data.size()<20 || base64(data)!=encoded) return false;
          uint32_t w=0,h=0;
          std::memcpy(&w,data.data()+8,4);
          std::memcpy(&h,data.data()+12,4);
          paint::Canvas canvas;
          if (!canvas.load(data,static_cast<int>(w),static_cast<int>(h))) { error="The paint in this recolor is damaged. Nothing changed."; return false; }
        } else {
          for (const auto& l : lines) {
            data.insert(data.end(),l.begin(),l.end());
            data.push_back('\r');
            data.push_back('\n');
          }
          if (name=="effects.txt" || name=="captured.txt") {
            effect_reset::Colors rows;
            std::istringstream in(std::string(data.begin(),data.end()));
            if (!effect_reset::parseRows(in,name=="captured.txt",rows) || (rows.empty() && !data.empty())) {
              error="An effect in this recolor could not be read. Nothing changed.";
              return false;
            }
          }
        }
        if (!names && !data.empty()) hasContent=true;
      }
      if (!hasContent) { error="There is no saved recolor in this file."; return false; }
      error.clear();
      return true;
    }
    // Move originals aside only after the incoming set and the backup are
    // verified. On any failed move unwind in reverse. Never delete a collision.
    struct Replace {
      struct Step { fs::path from, to; bool moved=false; };
      fs::path temp;
      std::vector<Step> steps;
      std::vector<fs::path> new_files, old_files;
      bool owns_temp=false, complete=false, recovered=false;
      bool rollback() {
        bool ok=true;
        for (auto it=steps.rbegin();it!=steps.rend();++it) if (it->moved) {
          if (MoveFileW(it->to.c_str(),it->from.c_str())) it->moved=false;
          else ok=false;
        }
        recovered=ok;
        return ok;
      }
      ~Replace() {
        if (!owns_temp || (!complete && !recovered && !rollback())) return;
        std::error_code ec;
        for (const auto& p : (complete?old_files:new_files)) fs::remove(p,ec);
        fs::remove(temp,ec);
      }
      bool install(const fs::path& dir,const std::string& color,const Items& before,const Items& incoming,std::string& error,
                   const Selection* only=nullptr) {
        error="Could not prepare this color. Nothing was replaced.";
        std::error_code ec;
        fs::create_directories(dir,ec);
        if (ec || !folder(dir)) return false;
        Items current;
        if (!readSlot(dir,color,current,only) || current!=before) { error="This color changed or could not be read. Try again."; return false; }
        temp=dir/("."+color+".pending");
        if (!fs::create_directory(temp,ec)) { error="An unfinished change is using this color. Its files were left in place."; return false; }
        owns_temp=true;
        for (const auto& [suffix,unused] : before) {
          auto p=dir/(color+"_"+suffix), hold=temp/("old_"+suffix);
          old_files.push_back(hold);
          steps.push_back({p,hold});
        }
        Items expected;
        for (const auto& [suffix,bytes] : incoming) {
          if (!valid(suffix) || (only && !only->count(suffix))) return false;
          const bool names=suffix.starts_with("names_");
          const auto dest=dir/(names?suffix:color+"_"+suffix);
          if (names && fs::exists(dest,ec)) continue; // keep any local region names
          if (ec) return false;
          const auto staged=temp/("new_"+suffix);
          if (!writeNew(staged,bytes)) return false;
          new_files.push_back(staged);
          steps.push_back({staged,dest});
          if (!names) expected.emplace(suffix,bytes);
        }
        auto fail=[&]() {
          error=rollback() ? "Could not finish. Your previous color was kept." :
              "Could not roll back every file. Backup and pending files were kept for recovery.";
          return false;
        };
        for (auto& step : steps) {
          if (!MoveFileW(step.from.c_str(),step.to.c_str())) return fail();
          step.moved=true;
        }
        if (!readSlot(dir,color,current,only) || current!=expected) return fail();
        complete=true;
        error.clear();
        return true;
      }
    };
  }
