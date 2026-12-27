// Five-slot recording profiles, version 1. Text with run lengths. Only inputs
// and timing travel between players. Validate the entire file before commit.
namespace profiles {
constexpr size_t max_bytes=256*1024;
constexpr int32_t max_lead=static_cast<int32_t>(kFlagBuffer-kMaxFrames);

bool fail(std::wstring& error, const std::wstring& message) {
  error=message;
  return false;
}
bool validLengths(int32_t length,int32_t start) {
  return length>=5 && length<=static_cast<int32_t>(kMaxFrames) && start>=0 && start<=max_lead;
}
bool validate(const SlotBank& bank, bool require_inputs, std::wstring& error) {
  bool any=false;
  for (int i=0;i<kSlotCount;i++) {
    const auto& s=bank[i];
    if (s.max_time>=kEmptyMaxTime && s.max_time<=4) continue;
    if (!validLengths(s.max_time,s.start_time) || (s.direction!=kDirRight && s.direction!=kDirLeft))
      return fail(error,L"Slot "+std::to_wstring(i+1)+L" has an unsupported length, lead-in or side. No changes made.");
    any=true;
  }
  if (!any && require_inputs) return fail(error,L"All five slots are empty. Record a drill first.");
  return true;
}
std::wstring upper(std::wstring s) {
  for (auto& c:s) c=static_cast<wchar_t>(std::towupper(c));
  return s;
}
std::wstring fileName(std::wstring name,const std::wstring& extension) {
  const auto first=name.find_first_not_of(L' ');
  if(first==std::wstring::npos)return {};
  name=name.substr(first,name.find_last_not_of(L' ')-first+1);
  if(upper(name).ends_with(upper(extension)))name.resize(name.size()-extension.size());
  if(name.empty() || name.size()>80 || name.front()==L'.' || name.back()==L'.' || name.back()==L' ')return {};
  for(wchar_t c:name)if(c<32 || std::wstring_view(L"<>:\"/\\|?*").find(c)!=std::wstring_view::npos)return {};
  auto base=upper(name.substr(0,name.find(L'.')));
  while(!base.empty() && base.back()==L' ')base.pop_back();
  if(base==L"CON" || base==L"PRN" || base==L"AUX" || base==L"NUL" || base==L"CONIN$" || base==L"CONOUT$")return {};
  if(base.size()==4 && (base.starts_with(L"COM") || base.starts_with(L"LPT")) &&
     std::wstring_view(L"0123456789\u00b9\u00b2\u00b3").find(base[3])!=std::wstring_view::npos)return {};
  return name+extension;
}

// Files store a direction, playable length, lead-in and exactly that many
// relevant words. Runs cannot extend past the requested slot.
std::string encode(const SlotBank& bank) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out<<"StriveLabs Recordings 1\n";
  for(int i=0;i<kSlotCount;i++){
    const auto& slot=bank[i];
    out<<"Slot "<<i+1<<" ";
    if(slot.max_time<=4){out<<"empty\n";continue;}
    out<<(slot.direction==kDirRight?"P1 ":"P2 ")<<slot.max_time<<" "<<slot.start_time<<"\n";
    const int end=slot.max_time+slot.start_time;
    for(int f=0;f<end;){
      const auto bits=slot.flags[f]&IF_Any;
      int next=f+1;
      while(next<end && (slot.flags[next]&IF_Any)==bits)++next;
      out<<next-f<<" "<<bits<<"\n";
      f=next;
    }
    out<<"End\n";
  }
  return out.str();
}
bool decode(const std::string& text, SlotBank& bank, std::wstring& error) {
  std::istringstream in(text);
  in.imbue(std::locale::classic());
  std::string word;
  auto match=[&](const char* expected){return (in>>word) && word==expected;};
  auto readNum=[&](uint32_t& n){return (in>>word) && notation::number(word,n);};
  if(!match("StriveLabs") || !match("Recordings") || !match("1"))
    return fail(error,L"Unsupported profile. Choose a StriveLabs .slrec file.");
  SlotBank result{};
  for(int i=0;i<kSlotCount;++i) {
    auto bad=[&](){return fail(error,L"Invalid or incomplete profile at slot "+std::to_wstring(i+1)+L". No slots changed.");};
    uint32_t index=0,length=0,start=0;
    if(!match("Slot") || !readNum(index) || index!=static_cast<uint32_t>(i+1) || !(in>>word))return bad();
    auto& slot=result[i];
    if(word=="empty"){slot.max_time=kEmptyMaxTime;continue;}
    if(word!="P1" && word!="P2")return bad();
    slot.direction=word=="P1"?kDirRight:kDirLeft;
    if(!readNum(length) || !readNum(start) || length<5 || length>kMaxFrames || start>uint32_t(max_lead))return bad();
    slot.max_time=static_cast<int32_t>(length);
    slot.start_time=static_cast<int32_t>(start);
    const uint32_t end=length+start;
    for(uint32_t f=0;f<end;){
      uint32_t run=0,bits=0;
      if(!readNum(run) || run==0 || run>end-f || !readNum(bits) || (bits & ~uint32_t(IF_Any)))return bad();
      std::fill_n(slot.flags+f,run,static_cast<uint16_t>(bits));
      f+=run;
    }
    if(!match("End"))return bad();
  }
  if(in>>word)return fail(error,L"Unexpected data after slot 5. No slots changed.");
  if(!validate(result,true,error))return false;
  bank=result;
  return true;
}
bool matches(const MemorySlot* slots,const SlotBank& bank) {
  return slots && std::memcmp(slots,bank.data(),kSlotCount*sizeof(MemorySlot))==0;
}
void publish(MemorySlot* slots,const SlotBank& bank) {
  for(int i=0;i<kSlotCount;i++){
    auto& dst=slots[i];
    const auto& src=bank[i];
    if(!std::memcmp(&dst,&src,sizeof(src)))continue;
    // As in writeSlot, publish the completed length last. Character identity
    // and padding stay local, even when replacing an empty slot.
    dst.max_time=kEmptyMaxTime;
    dst.direction=src.direction;
    dst.start_time=src.start_time;
    std::memcpy(dst.flags,src.flags,sizeof(src.flags));
    dst.max_time=src.max_time;
  }
}
bool saveFile(const std::filesystem::path& folder, const std::wstring& name,
              const std::wstring& extension, const std::string& bytes,
              std::filesystem::path& saved, std::wstring& error) {
  const auto leaf=fileName(name,extension);
  if(leaf.empty())return fail(error,L"Choose a filename up to 80 characters, without a path or reserved symbols.");
  const auto path=folder/leaf;
  std::error_code ec;
  std::filesystem::create_directories(folder,ec);
  if(ec)return fail(error,L"Could not create the destination folder.");
  // Exclusive creation, including if two saves race for the same filename.
  FILE* out=nullptr;
#ifdef _WIN32
  _wfopen_s(&out,path.c_str(),L"wbx");
#else
  out=std::fopen(path.c_str(),"wbx");
#endif
  if(!out) {
    if(std::filesystem::exists(path,ec))return fail(error,L"That name already exists. Choose another name to keep both files.");
    return fail(error,L"Could not create the recording. Check the name and folder permissions.");
  }
  const bool written=std::fwrite(bytes.data(),1,bytes.size(),out)==bytes.size();
  if(std::fclose(out)!=0 || !written) {
    std::filesystem::remove(path,ec);
    return fail(error,L"The recording could not be saved completely.");
  }
  saved=path;
  return true;
}
} // profiles

bool snapshotSlots(SlotBank& out,std::wstring& error) {
  const auto* slots=findSlots();
  if(!slots)return profiles::fail(error,L"Training slots are unavailable. No changes made.");
  std::copy_n(slots,kSlotCount,out.begin());
  return profiles::validate(out,false,error);
}

bool saveProfile(const std::filesystem::path& folder, const std::wstring& name,
                 const SlotBank& bank, std::filesystem::path& saved, std::wstring& error) {
  using namespace profiles;
  saved.clear();
  if(!validate(bank,true,error))return false;
  return saveFile(folder,name,L".slrec",encode(bank),saved,error);
}

bool readProfile(const std::filesystem::path& file, SlotBank& bank, std::wstring& error) {
  using namespace profiles;
  std::error_code ec;
  if(upper(file.extension().wstring())!=L".SLREC" || !std::filesystem::is_regular_file(file,ec))
    return fail(error,L"Choose a .slrec profile file.");
  std::ifstream input(file,std::ios::binary|std::ios::ate);
  if(!input)return fail(error,L"Could not open the profile.");
  const std::streamoff n=input.tellg();
  if(n<=0 || n>static_cast<std::streamoff>(max_bytes))return fail(error,L"Profile is empty or exceeds 256 KB.");
  std::string data(static_cast<size_t>(n),'\0');
  input.seekg(0);
  if(!input.read(data.data(),n))return fail(error,L"Could not read the entire profile.");
  return decode(data,bank,error);
}

bool ProfileEdit::commit(const SlotBank& expected,const SlotBank& incoming,bool keep_blanks,std::wstring& error,bool* changed) {
  using namespace profiles;
  if(changed)*changed=false;
  if(!validate(expected,false,error) || !validate(incoming,true,error))return false;
  SlotBank next=expected;
  for(int i=0;i<kSlotCount;++i){
    const auto& src=incoming[i];
    auto& dst=next[i];
    if(src.max_time<=4 && (keep_blanks || dst.max_time<=4))continue;
    dst.max_time=src.max_time<=4 ? kEmptyMaxTime : src.max_time;
    dst.direction=src.max_time<=4 ? kDirRight : src.direction;
    dst.start_time=src.max_time<=4 ? 0 : src.start_time;
    const int end=dst.max_time<=4 ? 0 : dst.start_time+dst.max_time;
    for(int f=0;f<end;f++)dst.flags[f]=src.flags[f]&IF_Any;
    std::fill(dst.flags+end,dst.flags+kFlagBuffer,uint16_t{});
  }
  auto* live=findSlots();
  if(!matches(live,expected))return fail(error,L"Training slots changed. Review the profile again before loading.");
  if(matches(live,next))return true;
  prior_=expected;
  applied_=next;
  owner_=live;
  publish(live,next);
  if(changed)*changed=true;
  return true;
}
bool ProfileEdit::canUndo() const {
  return owner_ && owner_==findSlots() && profiles::matches(owner_,applied_);
}
bool ProfileEdit::undo(std::wstring& error) {
  if(!canUndo())return profiles::fail(error,L"The slots changed since the last load. New recordings were left alone.");
  profiles::publish(owner_,prior_);
  forget();
  return true;
}
