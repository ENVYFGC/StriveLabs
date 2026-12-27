// Editable, weighted TXT files. Each branch is numpad notation relative to
// the side that recorded it. Streaming uses the chosen player side. When
// bringing a shared drill back into five slots, restore its source slots and
// their original sides. Comments never supply a file or an executable input.
namespace mix_files {
using namespace notation;
using profiles::fail;

bool containsMix(const std::vector<Node>& nodes) {
  for(const auto& n:nodes)
    if(n.op==Op::Mix || (!n.children.empty() && containsMix(n.children)))return true;
  return false;
}
uint16_t flip(uint16_t bits) {
  return static_cast<uint16_t>((bits&~(IF_Right|IF_Left)) |
      ((bits&IF_Right)?IF_Left:0) | ((bits&IF_Left)?IF_Right:0));
}

struct Source { int index=-1,side=kDirRight; };
// Only comments in a tagged StriveLabs export carry a slot identity. An
// untagged mix is assigned in file order, using the chosen player side.
bool readSources(const std::string& text,const Node& mix,int32_t side,
                 std::array<Source,kSlotCount>& sources, std::wstring& error) {
  std::istringstream lines(text);
  std::string line;
  size_t pos=0;
  uint32_t row=0;
  bool tagged=false;
  Source hint;
  while(pos<mix.children.size() && std::getline(lines,line)) {
    ++row;
    if(!line.empty() && line.back()=='\r')line.pop_back();
    if(row<mix.line && line=="# StriveLabs mix 1"){tagged=true;continue;}
    if(tagged && row>mix.line) {
      auto start=line.find_first_not_of(" \t");
      if(start!=std::string::npos && line.compare(start,7,"# Slot ")==0) {
        std::istringstream fields(line.substr(start+7));
        std::string numberText,dir;
        uint32_t slot=0;
        if(!(fields>>numberText>>dir) || !number(numberText,slot) || slot==0 || slot>kSlotCount ||
           (dir!="P1" && dir!="P2") || hint.index>=0)
          return fail(error,L"Check the slot comment above option "+std::to_wstring(pos+1)+L".");
        hint={static_cast<int>(slot)-1,dir=="P1"?kDirRight:kDirLeft};
      }
    }
    if(row==mix.children[pos].line) {
      sources[pos]=hint.index<0 ? Source{static_cast<int>(pos),side} : hint;
      hint={};
      ++pos;
    }
  }
  return pos==mix.children.size() || fail(error,L"The slot list is incomplete.");
}
bool split(const std::string& text,int32_t side,SlotBank& bank,MixWeights& weights,
           std::wstring& error,const ParseResult& parsed) {
  if(!parsed.ok())return fail(error,parsed.error);
  if(!parsed.mix)return fail(error,L"This TXT contains one recording. Use Load into slot on the Recordings page.");
  if(parsed.shortest<5 || parsed.longest>kMaxFrames)
    return fail(error,L"One or more options fall outside the 5 to 2400 frame slot limit.");
  const auto& plan=*parsed.mix;
  const Node* mix=nullptr;
  for(const auto& n:plan.body) {
    if(containsMix(n.children) || (n.op==Op::Mix && mix))
      return fail(error,L"This mix makes multiple choices. Choose Play mix to play the full tree.");
    if(n.op==Op::Mix)mix=&n;
  }
  if(!mix || !mix->total || mix->children.size()>kSlotCount)
    return fail(error,L"Slots can hold a single choice of up to five options. Choose Play mix for a larger tree.");
  std::array<Source,kSlotCount> sources{};
  if(!readSources(text,*mix,side,sources,error))return false;
  SlotBank result{};
  MixWeights odds{};
  for(auto& slot:result)slot.max_time=kEmptyMaxTime;
  std::array<bool,kSlotCount> taken{};
  std::vector<uint16_t> frames;
  frames.reserve(parsed.longest);
  for(size_t i=0;i<mix->children.size();i++){
    const auto& option=mix->children[i];
    const auto source=sources[i];
    if(taken[source.index])return fail(error,L"Two options target the same slot. Check the slot comments in the TXT.");
    taken[source.index]=true;
    if(!option.count)continue;
    frames.clear();
    Player p{frames,generator(),plan.segment_release};
    p.play(plan.body,&option);
    p.finish();
    if(frames.size()<5 || frames.size()>kMaxFrames)
      return fail(error,L"A mix option falls outside the 5 to 2400 frame slot limit.");
    auto& slot=result[source.index];
    slot.direction=source.side;
    slot.max_time=static_cast<int32_t>(frames.size());
    for(size_t f=0;f<frames.size();++f)
      slot.flags[f]=source.side==side?frames[f]:flip(frames[f]);
    odds[source.index]=option.count;
  }
  bank=result;
  weights=odds;
  return true;
}
} // mix_files

bool readMixSlots(const std::filesystem::path& file, int32_t side, SlotBank& bank,
                  MixWeights& weights, std::wstring& error, ParseResult* playback) {
  if(playback)*playback={};
  if(profiles::upper(file.extension().wstring())!=L".TXT")
    return profiles::fail(error,L"Choose a .txt mix.");
  std::string text;
  if(!readRecordingText(file,text,error))return false;
  auto parsed=parseText(text,side,Destination::Stream);
  const bool split=mix_files::split(text,side,bank,weights,error,parsed);
  // A multi-stage tree can stream even when it cannot be split. Keep the
  // very same parsed program for Preview > Play mix, with no second disk read.
  if(playback && parsed.ok() && parsed.mix)*playback=std::move(parsed);
  return split;
}

ParseResult mixFromSlots(const SlotBank& bank, const MixWeights& weights, int32_t side) {
  using namespace notation;
  ParseResult out;
  if (side != kDirRight && side != kDirLeft) { out.error=L"Choose P1 or P2.";return out; }
  if (!profiles::validate(bank,true,out.error))return out;
  // Use exactly the same sampler as a TXT mix. Do not serialize the takes,
  // re-read a previously selected file or borrow any memory from the game.
  auto plan = std::make_shared<MixProgram>();
  auto& mix = plan->body.emplace_back(Op::Mix,0);
  mix.children.reserve(kSlotCount);
  bool varied=false;
  for(int i=0;i<kSlotCount;++i) {
    const auto& slot=bank[i];
    if(!weights[i] || slot.max_time<=4)continue;
    auto& branch=mix.children.emplace_back(Op::Option,0);
    branch.count=weights[i];
    mix.total+=branch.count;
    const auto length=static_cast<size_t>(slot.max_time);
    branch.children.reserve(length);
    for(size_t f=0;f<length;++f) {
      uint16_t bits=slot.flags[slot.start_time+f]&IF_Any;
      if(slot.direction!=side)bits=mix_files::flip(bits);
      branch.children.emplace_back(Op::Input,0).tap=bits;
    }
    const auto& first=mix.children.front().children;
    if(!varied && mix.children.size()>1)
      varied=length!=first.size() || !std::equal(first.begin(),first.end(),branch.children.begin(),
        [](const Node& a,const Node& b){return a.tap==b.tap;});
    if(!out.shortest || length<out.shortest)out.shortest=length;
    out.longest=std::max(out.longest,length);
  }
  if(mix.children.size()<2) {out.error=L"Give at least two recorded slots a weight above zero to play a mix.";return out;}
  if(!varied) {out.error=L"All active slots have identical inputs and timing. Record a different option first.";return out;}
  out.frames.reserve(out.longest);
  sample(*plan,out.frames,generator());
  out.mix=std::move(plan);
  return out;
}

bool saveMix(const std::filesystem::path& folder, const std::wstring& name,
             const SlotBank& bank, const MixWeights& weights, std::filesystem::path& saved,
             bool& extended_symbols, std::wstring& error) {
  using profiles::fail;
  saved.clear();
  extended_symbols=false;
  if(!profiles::validate(bank,true,error))return false;
  std::ostringstream body;
  body.imbue(std::locale::classic());
  MixWeights used{};
  bool any=false;
  for(int i=0;i<kSlotCount;++i){
    const auto& slot=bank[i];
    if(!weights[i] || slot.max_time<=4)continue;
    used[i]=weights[i];
    any=true;
    const auto* playable=slot.flags+slot.start_time;
    for(int f=0;f<slot.max_time;++f) {
      if(playable[f]&(IF_Dash|IF_RC|IF_FD))extended_symbols=true;
    }
    body<<"  # Slot "<<i+1<<" "<<(slot.direction==kDirRight?"P1":"P2")<<"   "<<slot.max_time<<" frames\n"
        <<"  option "<<weights[i]<<"\n";
    std::istringstream sequence(framesToNotation(playable,slot.max_time,slot.direction,true));
    std::string line;
    while(std::getline(sequence,line))if(!line.empty())body<<"    "<<line<<"\n";
  }
  if(!any)return fail(error,L"Give at least one recorded slot a weight above zero.");
  std::string text="configs\\gg.json\n# StriveLabs mix 1\n# Edit the numbers after option to change the relative chances.\n";
  if(extended_symbols)text+="# Uses StriveLabs button names. Other readers need matching Dash, RC or FD symbols.\n";
  text+="startmix\n"+body.str()+"endmix\n";

  // Refuse a lossy export, e.g. a recorded word that has opposite directions
  // pressed simultaneously. Check every selected route, including rare ones.
  SlotBank check{};
  MixWeights odds{};
  if(!mix_files::split(text,kDirRight,check,odds,error,parseText(text,kDirRight)))return false;
  for(int i=0;i<kSlotCount;++i) {
    const auto& s=bank[i];
    const auto& r=check[i];
    if(odds[i]!=used[i])return fail(error,L"Could not verify the option weights. Nothing saved.");
    if(!used[i])continue;
    if(s.direction!=r.direction || s.max_time!=r.max_time ||
       !std::equal(r.flags,r.flags+r.max_time,s.flags+s.start_time,
                   [](uint16_t a,uint16_t b){return a==(b&IF_Any);}))
      return fail(error,L"Slot "+std::to_wstring(i+1)+L" cannot be represented exactly in TXT. Use All five slots to save a profile.");
  }
  return profiles::saveFile(folder,name,L".txt",text,saved,error);
}
