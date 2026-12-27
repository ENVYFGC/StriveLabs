// StriveLabs recording notation. The file describes inputs only. A .json
// heading is a compatibility hint, never an instruction to read another file.
// Syntax reference: https://github.com/nirgoren/Eddienput#mixups
//
// Compile once, check every alternative, then sample a single path without
// constructing the Cartesian product. No file I/O or parsing on round start.
namespace notation {
constexpr size_t max_bytes = 2*1024*1024;
constexpr uint32_t max_stream = 60*60*60; // one hour of expanded inputs at 60 fps
constexpr uint32_t max_nodes = 262144, max_steps = 2'000'000, max_depth = 32;
enum class Op { Input, Wait, Loop, Mix, Option };
struct Node {
  Op op;
  uint32_t line, count=1;
  uint16_t clear=0, down=0, tap=0;
  uint64_t total=0;
  std::vector<Node> children;
  Node(Op what,uint32_t where): op(what),line(where) {}
};
struct Line {
  uint32_t number;
  std::string word, rest;
};
bool number(const std::string& s,uint32_t& out) {
  if(s.empty())return false;
  const char* end=s.data()+s.size();
  auto r=std::from_chars(s.data(),end,out);
  return r.ec==std::errc{} && r.ptr==end;
}
std::string motion(const std::string& symbol) {
  const auto key=lower(symbol);
  if(key=="qcf"||key=="*236")return "236";
  if(key=="qcb"||key=="*214")return "214";
  if(key=="dp" ||key=="*623")return "623";
  if(key=="hcf"||key=="*426")return "41236";
  if(key=="hcb"||key=="*624")return "63214";
  if(key=="*6246")return "632146";
  if(key=="*421")return "421";
  if(key=="*236236")return "236236";
  if(key=="*214214")return "214214";
  return {};
}
} // notation

struct MixProgram {
  std::vector<notation::Node> body;
  bool segment_release=false;
};

namespace notation {
struct Parser {
  std::vector<Line> lines;
  size_t pos=0;
  uint32_t nodes=0;
  int32_t side;
  bool json=false, mix=false, timing_cues=false, exact_frames=false;
  std::wstring error;

  explicit Parser(int32_t s): side(s) {}
  bool fail(uint32_t line,const std::wstring& why) {
    if(error.empty())error=L"Line "+std::to_wstring(line)+L"   "+why;
    return false;
  }
  bool read(const std::string& text) {
    if(text.size()>max_bytes){error=L"Recording file exceeds 2 MB.";return false;}
    if(side!=kDirRight && side!=kDirLeft){error=L"Choose P1 or P2 as the recording side.";return false;}
    std::istringstream input(text);
    std::string raw;
    uint32_t no=0;
    while(std::getline(input,raw)){
      if(++no==1 && raw.compare(0,3,"\xef\xbb\xbf")==0)raw.erase(0,3);
      if(lines.empty() && (raw=="# StriveLabs mix 1" || raw=="# StriveLabs mix 1\r"))
        exact_frames=true;
      auto line=stripComment(raw);
      if(line.empty())continue;
      if(line.find('\0')!=std::string::npos)return fail(no,L"This is not a text recording.");
      auto key=lower(line);
      if(lines.empty() && !json && key.ends_with(".json")){json=true;continue;}
      const auto end=key.find_first_of(" \t");
      auto word=key.substr(0,end);
      mix|=word=="startmix";
      if(lines.size()>=max_nodes)return fail(no,L"Too many lines in this recording.");
      lines.push_back({no,std::move(word),std::move(line)});
    }
    return true;
  }
  bool add(std::vector<Node>& dst,Node&& item) {
    if(++nodes>max_nodes)return fail(item.line,L"Too many instructions in this recording.");
    dst.push_back(std::move(item));return true;
  }
  bool symbol(Node& frame,const std::string& s,char op) {
    uint16_t bits=0;bool dir=false;
    if(!symbolBits(s,side,bits,dir)) {
      const auto key=lower(s);
      if((json || mix) && (key=="select" || key=="start" || key=="beep" || key=="beep1" || key=="beep2" || key=="beep3")) {
        timing_cues=true;return true;
      }
      std::wstring name;
      for(unsigned char c:s){if(name.size()==25)break;name+=c>=32 && c<127 ? wchar_t(c) : L'?';}
      return fail(frame.line,L"Unknown recording input '"+name+L"'.");
    }
    // Direction is a single pad state. Held buttons span lines, mix choices
    // and iterations. A tap on the same frame survives later hold commands.
    const uint16_t affected=dir?uint16_t(15):bits;
    if(op || mix || json || (dir && !bits)){
      frame.clear|=affected;
      frame.down&=~affected;
      frame.tap&=~affected;
    }
    if(op=='[')frame.down|=bits;
    else if(op!=']')frame.tap|=bits;
    return true;
  }
  bool token(std::vector<Node>& dst,std::string s,uint32_t line) {
    if(s.size()>4096)return fail(line,L"Input token is too long.");
    if(s[0]=='w'||s[0]=='W'){
      Node n(Op::Wait,line);
      if(s.size()>1 && !number(s.substr(1),n.count))return fail(line,L"Use W followed by a frame count.");
      if(!n.count)return true;
      return add(dst,std::move(n));
    }
    const size_t plus=s.find('+');
    const auto macro=motion(s.substr(0,plus));
    if(!macro.empty()) {
      for(size_t i=0;i+1<macro.size();i++){
        Node n(Op::Input,line);
        if(!symbol(n,macro.substr(i,1),0) || !add(dst,std::move(n)))return false;
      }
      s=macro.back()+(plus==std::string::npos ? std::string{} : s.substr(plus));
    }
    Node n(Op::Input,line);
    size_t i=0;
    while(i<s.size()) {
      char op=0;
      if(s[i]=='[' || s[i]==']')op=s[i++];
      while(true){
        const auto end=s.find_first_of("+[]",i);
        if(end==i || i==s.size())return fail(line,L"Missing input in a chord.");
        if(!symbol(n,s.substr(i,end-i),op))return false;
        i=end==std::string::npos?s.size():end;
        if(!op)break;
        if(i>=s.size())return fail(line,L"Unclosed hold or release.");
        if(s[i]==(op=='['?']':'[')){++i;break;}
        if(s[i++]!='+')return fail(line,L"Mismatched hold or release brackets.");
      }
      if(i==s.size())break;
      if(s[i++]!='+' || i==s.size())return fail(line,L"Use + between inputs on the same frame.");
    }
    return add(dst,std::move(n));
  }
  static std::string arg(const Line& line) {
    return stripComment(line.rest.substr(line.word.size()));
  }
  bool block(std::vector<Node>& dst,uint32_t depth) {
    while(pos<lines.size()){
      const auto& l=lines[pos];const auto& key=l.word;
      if(key=="endloop"||key=="option"||key=="endmix")break;
      ++pos;
      if(key=="loop" || key=="startloop"){
        if(depth>=max_depth)return fail(l.number,L"Loops and mixes are nested too deeply.");
        Node loop(Op::Loop,l.number);
        if(!number(arg(l),loop.count) || !loop.count)return fail(l.number,L"Loop needs a positive whole number.");
        if(!block(loop.children,depth+1))return false;
        if(pos==lines.size() || lines[pos].word!="endloop")return fail(l.number,L"Close this loop with endloop before leaving its block.");
        if(!arg(lines[pos]).empty())return fail(lines[pos].number,L"endloop takes no arguments.");
        ++pos;
        if(loop.children.empty())return fail(l.number,L"Loop has no inputs.");
        if(!add(dst,std::move(loop)))return false;
      } else if(key=="startmix") {
        if(depth>=max_depth)return fail(l.number,L"Loops and mixes are nested too deeply.");
        if(!arg(l).empty())return fail(l.number,L"startmix takes no arguments.");
        Node choice(Op::Mix,l.number);
        while(pos<lines.size() && lines[pos].word=="option"){
          const auto& option=lines[pos++];
          Node branch(Op::Option,option.number);const auto weight=arg(option);
          if(!weight.empty() && !number(weight,branch.count))return fail(option.number,L"Option weight must be a non-negative whole number.");
          if(!block(branch.children,depth+1))return false;
          if(branch.children.empty())return fail(option.number,L"Option has no inputs. Use W1 for a one-frame wait.");
          choice.total+=branch.count;
          if(!add(choice.children,std::move(branch)))return false;
        }
        if(choice.children.empty())return fail(l.number,L"Put an option line after startmix.");
        if(pos==lines.size() || lines[pos].word!="endmix")return fail(l.number,L"Close this mix with endmix before leaving its block.");
        if(!arg(lines[pos]).empty())return fail(lines[pos].number,L"endmix takes no arguments.");
        ++pos;
        if(!add(dst,std::move(choice)))return false;
      } else {
        std::istringstream tokens(l.rest);
        std::string word;
        while(tokens>>word)if(!token(dst,word,l.number))return false;
      }
    }
    if(!depth && pos!=lines.size())return fail(lines[pos].number,L"Unexpected option, endmix or endloop.");
    return true;
  }
};

// A source with a configuration header and a mix uses Eddienput's extra
// release frame at the end of each contiguous playback segment. Adjacent
// plain blocks, even across a loop boundary, count as a single segment.
// Headerless StriveLabs recordings keep their explicit frame counts.
struct Span {
  uint64_t low=0,high=0,work=0;
  bool starts=false,ends=false;
};
bool measure(const std::vector<Node>& list,bool release,Span& range,Parser& parser) {
  for(const auto& node:list){
    Span here;
    if(node.op==Op::Mix){
      bool first=true;
      for(const auto& option:node.children) {
        Span branch;
        if(!measure(option.children,release,branch,parser))return false;
        if(!option.count)continue;
        if(first || branch.low<here.low)here.low=branch.low;
        here.high=std::max(here.high,branch.high);
        here.work=std::max(here.work,branch.work);
        first=false;
      }
      here.work+=node.children.size()+1;
    } else if(node.op==Op::Loop){
      if(!measure(node.children,release,here,parser))return false;
      const uint64_t merge=release && here.starts && here.ends ? node.count-1 : 0;
      here.low=here.low*node.count-merge;here.high=here.high*node.count-merge;
      here.work=1+here.work*node.count;
    } else {
      here.low=here.high=uint64_t(node.count)+(release?1u:0u);
      here.starts=here.ends=true;here.work=1;
    }
    const uint64_t overlap=release && range.ends && here.starts ? 1:0;
    if(!range.work)range.starts=here.starts;
    range.ends=here.ends;
    range.work+=here.work;
    range.low+=here.low-overlap;range.high+=here.high-overlap;
    if(range.work>max_steps)return parser.fail(node.line,L"Too many expanded loop or mix instructions.");
    if(range.high>max_stream)return parser.fail(node.line,L"Recording exceeds one hour. Reduce loop or wait counts.");
  }
  return true;
}

struct Player {
  std::vector<uint16_t>& frames;
  std::mt19937_64& rng;
  bool release;
  uint16_t held=0;
  bool pending=false;
  void finish() {
    if(pending && release)frames.push_back(held);
    pending=false;
  }
  void play(const std::vector<Node>& list,const Node* forced_option=nullptr) {
    for(const auto& n:list) {
      if(n.op==Op::Input){
        held=static_cast<uint16_t>((held&~n.clear)|n.down);
        frames.push_back(held|n.tap);pending=true;
      } else if(n.op==Op::Wait) {
        frames.insert(frames.end(),n.count,held);pending=true;
      } else if(n.op==Op::Loop) {
        for(uint32_t i=0;i<n.count;++i)play(n.children);
      } else if(n.op==Op::Mix) {
        finish();
        if(!n.total)continue; // zero-weight group deliberately disabled
        // Splitting a single top-level mix back into game slots follows
        // each validated option once. Streaming always rolls independently.
        if(forced_option){play(forced_option->children);finish();continue;}
        auto roll=std::uniform_int_distribution<uint64_t>(0,n.total-1)(rng);
        for(const auto& branch:n.children){
          if(roll<branch.count){play(branch.children);break;}
          roll-=branch.count;
        }
        finish();
      }
    }
  }
};
std::mt19937_64& generator() {
  static thread_local std::mt19937_64 rng(static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
  return rng;
}
void sample(const MixProgram& p,std::vector<uint16_t>& out,std::mt19937_64& rng) {
  out.clear();
  Player player{out,rng,p.segment_release};
  player.play(p.body);
  player.finish();
}
} // notation

ParseResult parseText(const std::string& text,int32_t side,Destination into) {
  ParseResult r;
  auto plan=std::make_shared<MixProgram>();
  notation::Parser parser(side);
  if(!parser.read(text) || !parser.block(plan->body,0)){r.error=std::move(parser.error);return r;}
  // A StriveLabs export already spells out every recorded frame, including
  // the last one. Don't grow a 2400-frame slot to 2401 frames on re-import.
  plan->segment_release=parser.json && parser.mix && !parser.exact_frames;
  notation::Span lengths;
  if(!notation::measure(plan->body,plan->segment_release,lengths,parser)){r.error=std::move(parser.error);return r;}
  r.shortest=static_cast<size_t>(lengths.low);
  r.longest=static_cast<size_t>(lengths.high);
  r.timing_cues=parser.timing_cues;
  if(!r.shortest)r.error=L"No playable inputs in every route. Check the option weights.";
  else if(into==Destination::Slot) {
    const auto playback=parser.mix?L"Use Play mix in Mixtree recordings.":L"Use Stream to dummy.";
    if(r.shortest<=4)r.error=std::wstring(L"A slot needs at least 5 frames in every route. ")+playback;
    else if(r.longest>kMaxFrames)r.error=L"Longest route is "+std::to_wstring(r.longest)+L" frames. Slots hold 2400. "+playback;
  }
  if(!r.ok())return r;
  r.frames.reserve(r.longest);
  notation::sample(*plan,r.frames,notation::generator());
  if(parser.mix)r.mix=std::move(plan);
  return r;
}

static bool readRecordingText(const std::filesystem::path& path,std::string& text,std::wstring& error) {
  std::ifstream file(path,std::ios::binary|std::ios::ate);
  if(!file){error=L"Could not open the recording.";return false;}
  const std::streamoff n=file.tellg();
  if(n<0 || n>static_cast<std::streamoff>(notation::max_bytes)){error=L"Cannot read this recording. File limit is 2 MB.";return false;}
  text.resize(static_cast<size_t>(n));
  file.seekg(0);
  if(!file.read(text.data(),static_cast<std::streamsize>(text.size()))){error=L"Could not finish reading the recording.";return false;}
  return true;
}
ParseResult parseFile(const std::filesystem::path& path,int32_t side,Destination into) {
  ParseResult result;
  std::string text;
  if(!readRecordingText(path,text,result.error))return result;
  return parseText(text,side,into);
}
