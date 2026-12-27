// Script & boxes (see box_editor.h). Everything is read on the game thread in a training fight, into a view the UI
// draws. The fighters' boxes and scripts are the game's own loaded data (COL_<CHR> and BBS_<CHR>: the entity's box
// pointer and script pointers point into them); edits are written straight into them.
#include "box_editor.h"
#include "editor_view.h"
#include "move_transfer.h"
#include "move_pose.h"
#include "pose_smear.h"
#include "pose_follow.h"
#include "leg_bake.h"
#include "weapon_pose.h"
#include "machine_pose.h"
#include "pose_guide.h"
#include "mod_projects.h"
#include "sol_rules.h"
#include "frame_pause.h"
#include "timeline.h"

#include <polyhook2/Detour/x64Detour.hpp>
#include "arcsys.h"
#include "bbscript.h"
#include "combo_log.h"
#include "combo_trials.h"
#include "imgui_overlay.h"
#include "bake_core.h"
#include "pak_mount.h"
#include "perf_log.h"
#include "script_pak.h"
#include "sigscan.h"

#include <Unreal/UObject.hpp>
#include <Unreal/UnrealInitializer.hpp>
#include <sstream>
#include <Unreal/UAssetRegistry.hpp>
#include <Unreal/UAssetRegistryHelpers.hpp>
#include <Unreal/CoreUObject/UObject/Class.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/FMemory.hpp>

#include <Windows.h>
#include <psapi.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <sstream>
#include <tuple>
#include <unordered_map>
#include "offsets.h"

namespace bbscript { extern short* instruction_sizes; }
std::string battleVersionName(int index);

namespace box_editor { namespace {
  static void readLegSource(unsigned id,const std::string& fighter,pose_guide::Sample& sample);
} }
#include "pose_capture.inc"
namespace box_editor {
namespace {
  std::filesystem::path g_dir;  // ue4ss/StriveLabs_scripts
  editor_view::Store<View> g_view;
  std::atomic<bool> g_open{false};
  std::atomic<unsigned long long> g_ticked{0};  // when a training fight last ran it (it only counts as open then)
  std::atomic<int> g_export_state{-1}, g_export_boxes{-1};  // a side to export, from the UI
  std::atomic<int> g_export_pak{-1};
  std::mutex g_export_m;
  std::string g_export_name[2];
  const char* const kWholeFighter = "<whole fighter file>";
  const char* const kWholeCommon = "<whole CMNEF file>";
  const char* const kWholeObjects = "<whole object file>";

  // ---- the instruction database (BBScriptDX's GGSTRonRemake.ron and idNameWithDescription.json) ----
  using ops::Arg;
  using ops::ArgDef;
  using ops::Instr;
  using ops::Db;
  using ops::trim;
  using ops::quoted;
  Db g_db;
  std::shared_mutex g_db_m;
  std::atomic<bool> g_db_reload{false};
  bool readRon(const std::filesystem::path& file) { return ops::readRon(file, g_db); }
  ops::Ctx ctx() { return ops::Ctx{bbscript::instruction_sizes, static_cast<int>(bbscript::opcode::MAX), &g_db}; }
  std::string unescape(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
      if (s[i] != '\\' || i + 1 >= s.size()) { out += s[i]; continue; }
      const char c = s[++i];
      if (c == 'n') out += '\n';
      else if (c == 't') out += ' ';
      else if (c == 'u' && i + 4 < s.size()) { const int u = std::strtol(s.substr(i + 1, 4).c_str(), nullptr, 16); i += 4; out += u < 128 ? static_cast<char>(u) : '?'; }
      else out += c;
    }
    return out;
  }
  void readDescs(const std::filesystem::path& file) {  // {"712": {"name": ..., "desc": "..."}}, one key per line
    std::ifstream f(file);
    std::string line;
    int id = -1;
    while (std::getline(f, line)) {
      const std::string t = trim(line);
      if (t.size() > 3 && t[0] == '"' && t.back() == '{' && std::isdigit(static_cast<unsigned char>(t[1]))) id = std::atoi(t.c_str() + 1);
      else if (id >= 0 && t.rfind("\"desc\":", 0) == 0) {
        const size_t a = t.find('"', 7), b = t.rfind('"');
        if (a != std::string::npos && b > a) { auto it = g_db.instr.find(id); if (it != g_db.instr.end()) it->second.desc = unescape(t.substr(a + 1, b - a - 1)); }
      }
    }
  }

  // ---- reading the game ----
  bool readable(const void* p, size_t n) {  // (across as many memory regions as the range covers)
    if (!p) return false;
    const uint8_t* at = static_cast<const uint8_t*>(p);
    const uint8_t* const end = at + n;
    do {
      MEMORY_BASIC_INFORMATION mbi{};
      if (!VirtualQuery(at, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
      if ((mbi.Protect & 0xFF) == PAGE_NOACCESS || (mbi.Protect & PAGE_GUARD)) return false;
      at = static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
    } while (at < end);
    return true;
  }
  int32_t i32(const uint8_t* p) { int32_t v; std::memcpy(&v, p, 4); return v; }
  constexpr size_t kMaxCode = 1u << 20;
  const char* const kTooLong = "This script is longer than 1 MB (the most the editor reads or writes for one move or routine): only its first 1 MB is shown, and it can't be changed here.";
  std::string cstr(const uint8_t* p, size_t n) { size_t k = 0; while (k < n && p[k]) k++; return std::string(reinterpret_cast<const char*>(p), k); }
  bool isBegin(int op, const Instr* d) {
    if (d) return d->block == 1;
    for (const auto& pr : bbscript::BeginEndPairs) if (op == pr[0]) return true;
    return false;
  }
  bool isEnd(int op, const Instr* d) {
    if (d) return d->block == -1;
    for (const auto& pr : bbscript::BeginEndPairs) if (op == pr[1]) return true;
    return false;
  }
  bool labelOp(int op) { return op == 11 || op == 12 || op == 13 || op == 14 || op == 24 || op == 25 || op == 31 || op == 35; }
  

  // Names and tooltips for the numbers (StriveLabs_scripts/db/labels.json): "<instruction or routine>": [names...]
  // and "<...> tips": [tooltips...], one per argument in order
  std::map<std::string, std::vector<std::string>> g_labels;
  void readLabels(const std::filesystem::path& file) {
    g_labels.clear();
    std::ifstream f(file, std::ios::binary);
    if (!f) return;
    const std::string t((std::istreambuf_iterator<char>(f)), {});
    size_t i = 0;
    auto str = [&](std::string& out) {  // a JSON string at i (after its quote)
      out.clear();
      for (; i < t.size() && t[i] != '"'; i++) {
        if (t[i] == '\\' && i + 1 < t.size()) { i++; out += t[i] == 'n' ? '\n' : t[i]; }
        else out += t[i];
      }
      i++;
    };
    while (i < t.size()) {
      if (t[i] != '"') { i++; continue; }
      i++;
      std::string key;
      str(key);
      while (i < t.size() && (t[i] == ' ' || t[i] == ':' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) i++;
      if (i < t.size() && t[i] == '"') { std::string skip; i++; str(skip); continue; }  // ("_about")
      if (i >= t.size() || t[i] != '[') continue;
      std::vector<std::string> list;
      for (i++; i < t.size() && t[i] != ']'; i++)
        if (t[i] == '"') { i++; std::string s; str(s); list.push_back(s); i--; }
      g_labels[key] = std::move(list);
    }
  }
  std::string labelOf(const std::string& key, size_t k, bool tip) {
    auto it = g_labels.find(tip ? key + " tips" : key);
    return it != g_labels.end() && k < it->second.size() ? it->second[k] : std::string();
  }

  std::string argsOf(const uint8_t* p, int size, const Instr* d) { return ops::argsOf(g_db, p, size, d); }
  std::string chrOf(const std::string& sprite) {  // "sol100_02" -> "SOL"
    std::string c;
    for (char ch : sprite) { if (!std::isalpha(static_cast<unsigned char>(ch)) || c.size() >= 3) break; c += static_cast<char>(std::toupper(static_cast<unsigned char>(ch))); }
    return c;
  }
  struct Cache { const char* first = nullptr; const void* entity = nullptr; std::string chr; std::vector<InstrView> script; std::string state, note; };
  Cache g_cache[2];
  void readScriptAt(const uint8_t* p, Cache& c);
  void readScript(asw_entity* e, Cache& c) {
    c.first = e->first_script_cmd;
    readScriptAt(reinterpret_cast<const uint8_t*>(c.first), c);
  }
  // Every move in the fighter's script file: its table (a count, then a 32-byte name and an offset each), the offsets
  // counted from the code after it
  struct States {
    const uint8_t* buf = nullptr;
    std::vector<std::string> names; std::vector<const uint8_t*> starts;
    std::vector<std::string> routines; std::vector<const uint8_t*> rstarts;  // beginSubroutine blocks, by walking the code
    const uint8_t* code = nullptr;
    std::shared_ptr<const ExDirectory> ex_scripts;
  };
  States g_states[2];
  template <class F> void walkCode(const uint8_t* p, F&& f) {
    // the routines: the code walked line by line from its start (the game's own instruction sizes), every
    // beginSubroutine (8, or 15 with arguments) kept; the walk stops at the first line it can't size
    if (!p || !bbscript::instruction_sizes) return;
    const uint8_t* region_end = nullptr;  // (memory checked once per region, not per line)
    bool inside = false;                  // in a state or routine (at the top level only those begin)
    for (int n = 0; n < 2000000; n++) {
      if (!region_end || p + 4 > region_end) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || (mbi.Protect & 0xFF) == PAGE_NOACCESS || (mbi.Protect & PAGE_GUARD)) break;
        region_end = static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
      }
      const int op = i32(p);
      if (op < 0 || op >= static_cast<int>(bbscript::opcode::MAX)) break;
      const bool begins = op == 0 || op == 8 || op == 15 || op == 77 || op == 78;
      const bool ends = op == 1 || op == 16;
      if (!inside && !begins && !ends) break;
      const int size = bbscript::instruction_sizes[op];
      if (size < 4 || size % 4 || p + size > region_end) break;
      if (!f(p, op, size)) break;
      if (begins) inside = true;
      if (ends) inside = false;
      p += size;
    }
  }
  void readStatesAt(const uint8_t* buf, States& st, bool fighter = false) {
    st = States{};
    if (!readable(buf, 4)) return;
    const uint32_t count = *reinterpret_cast<const uint32_t*>(buf);
    if (count == 0 || count > 8000 || !readable(buf, 4 + static_cast<size_t>(count) * 36)) return;
    const uint8_t* code = buf + 4 + static_cast<size_t>(count) * 36;
    st.buf = buf;
    st.code = code;
    for (uint32_t k = 0; k < count; k++) {
      st.names.push_back(cstr(buf + 4 + k * 36, 32));
      st.starts.push_back(code + *reinterpret_cast<const uint32_t*>(buf + 4 + k * 36 + 32));
    }
    pose::ex::Index ex;
    walkCode(code, [&](const uint8_t* p, int op, int size) {
      if (fighter) ex.observe(p,op,size);
      if ((op == 8 || op == 15 || op == 77 || op == 78) && size >= 36) { st.routines.push_back(cstr(p + 4, 32) + (op == 77 ? " (pre)" : op == 78 ? " (post)" : "")); st.rstarts.push_back(p); }
      return true;
    });
    if (fighter) st.ex_scripts=std::make_shared<const ExDirectory>(std::move(ex.files));
  }
  const uint8_t* fileOf(const asw_entity* e) {
    return e && e->bbs_file && readable(e->bbs_file, 8) ? *reinterpret_cast<const uint8_t* const*>(e->bbs_file) : nullptr;
  }
  void readStates(asw_entity* e, States& st) {
    st = States{};
    if (!e->bbs_file || !readable(e->bbs_file, 8)) return;
    readStatesAt(*reinterpret_cast<const uint8_t* const*>(e->bbs_file), st, true);
    if(st.names.size()==225 && std::find(st.names.begin(),st.names.end(),"Gviper")!=st.names.end() &&
       readable(st.buf,11240-52) && i32(st.buf+8192-52)==4 && i32(st.buf+11228-52)==4){
      auto value=[&](size_t p){return std::to_string(i32(st.buf+p-52+4))+"/"+std::to_string(i32(st.buf+p-52+8));};
      static std::string previous;
      auto message="Sol boss 225 states incl Gviper, RoundInit "+value(8192)+", CPUEstimate "+value(11228);
      if(message!=previous){previous=message;COMBO_LOG(message);}
    }
  }
  struct Sel { std::string name; const uint8_t* start = nullptr; Cache c; std::vector<uint8_t> code; const uint8_t* code_at = nullptr; unsigned long long gen = 0; ULONGLONG read = 0; };
  Sel g_sel_cache[2];
  unsigned long long g_code_gen = 0;
  std::mutex g_sel_m;
  std::string g_sel_want[2];  // the move the UI opened, per side (under g_sel_m)
  std::vector<std::string> g_inl_want[2];
  void readScriptAt(const uint8_t* p, Cache& c) {
    c.script.clear();
    c.state.clear();
    c.note.clear();
    if (!bbscript::scriptReaderAvailable() || !bbscript::instruction_sizes) { c.note = "The game's script reader wasn't found (a newer game version?)."; return; }
    if (!readable(p, 36)) { c.note = "No script."; return; }
    if (i32(p) == 0 || ((i32(p) == 8 || i32(p) == 15 || i32(p) == 77 || i32(p) == 78) && bbscript::instruction_sizes[i32(p)] >= 36)) c.state = cstr(p + 4, 32);  // beginState's (or a routine's) name
    int depth = 0;
    for (int at = 0;;) {
      if (static_cast<size_t>(at) >= kMaxCode) { c.note = kTooLong; break; }
      const uint8_t* q = p + at;
      if (!readable(q, 4)) { c.note = "The script couldn't be read past byte " + std::to_string(at) + "."; break; }
      const int op = i32(q);
      if (op < 0 || op >= static_cast<int>(bbscript::opcode::MAX)) { c.note = "Unknown instruction " + std::to_string(op) + " at byte " + std::to_string(at) + "."; break; }
      const int size = bbscript::instruction_sizes[op];
      if (size < 4 || size % 4 || !readable(q, static_cast<size_t>(size))) { c.note = "Bad instruction size at byte " + std::to_string(at) + "."; break; }
      auto dit = g_db.instr.find(op);
      const Instr* d = dit == g_db.instr.end() ? nullptr : &dit->second;
      if (isEnd(op, d) && depth > 0) depth--;
      InstrView iv;
      iv.offset = at;
      iv.op = op;
      iv.depth = op == 1 ? 0 : depth;
      iv.name = d && !d->name.empty() ? d->name : "Unknown" + std::to_string(op);
      iv.args = argsOf(q, size, d);
      if (d) iv.desc = d->desc;
      if (op == 2 && size >= 40) { iv.sprite = cstr(q + 4, 32); iv.sprite_time = i32(q + 36); }  // sprite: name, frames
      if ((op == 17 || op == 75 || op == 11 || op == 12 || op == 13 || op == 14 || op == 24 || op == 25 || op == 31) && size >= 36)
        iv.call = cstr(q + 4, 32);  // callSubroutine(WithArgs): the routine; labels and gotos: the label
      if (d) {  // its numbers: where each is, and what it's called
        const std::string key = !iv.call.empty() && g_labels.count(iv.call) ? iv.call : iv.name;
        int fat = 4;
        for (size_t k = 0; k < d->args.size(); k++) {
          const ArgDef& a = d->args[k];
          const int need = a.kind == Arg::String32 ? 32 : a.kind == Arg::String16 ? 16 : a.kind == Arg::Value ? 8 : 4;
          if (fat + need > size) break;
          InstrView::ArgView av;
          if (a.kind == Arg::Number) { av.kind = 0; av.field = fat; av.value = i32(q + fat); av.editable = true; }
          else if (a.kind == Arg::Value) {
            av.kind = 1; av.field = fat + 4; av.value = i32(q + fat + 4); av.editable = true; av.tag = i32(q + fat);
            if (av.tag == 2) if (auto it = g_db.vars.find(av.value); it != g_db.vars.end()) av.value_name = it->second;
          }
          else if (a.kind == Arg::Enum) {
            av.kind = 2; av.field = fat; av.value = i32(q + fat); av.editable = true;
            auto m = g_db.enums.find(a.enum_name);
            if (m != g_db.enums.end()) if (auto it = m->second.find(av.value); it != m->second.end()) av.value_name = it->second;
          }
          if (a.kind == Arg::Number || a.kind == Arg::Value || a.kind == Arg::Enum) {
            av.label = labelOf(key, k, false);
            av.tip = labelOf(key, k, true);
            if (av.label.empty()) av.label = "value " + std::to_string(k + 1);
            if (iv.op == 2 && fat == 36) av.label = "frames";
            iv.argv.push_back(std::move(av));
          } else {
            av.kind = 3; av.field = fat; av.size = need; av.text = cstr(q + fat, static_cast<size_t>(need));
            av.editable = true;
            av.label = op == 2 ? std::string("sprite") : op == 17 || op == 75 ? std::string("routine") : labelOf(d->name, k, false);
            av.tip = labelOf(d->name, k, true);
            if (av.label.empty()) av.label = "name";
            iv.argv.push_back(std::move(av));
          }
          fat += need;
        }
      }
      c.script.push_back(std::move(iv));
      if (isBegin(op, d)) depth++;
      if (op == 1 || op == 16) break;  // endState, endSubroutine
      at += size;
    }
    if(c.note.empty())alignEventFrames(c.script);
  }
  void writeFile(const std::filesystem::path& f, const std::string& text, std::string& status) {
    std::error_code ec;
    std::filesystem::create_directories(f.parent_path(), ec);
    std::ofstream o(f, std::ios::binary | std::ios::trunc);
    o << text;
    o.flush();
    std::filesystem::path rel = f.lexically_relative(g_dir.parent_path());
    status = o.good() ? "Saved " + rel.string() : "Couldn't write " + rel.string();
    COMBO_LOG("script & boxes: " + status);
  }
  bool keepOld(const std::filesystem::path& f, const std::string& text, std::string& kept) {
    kept.clear();
    std::error_code ec;
    const bool there = std::filesystem::exists(f, ec);
    if (ec) return false;
    if (!there) return true;
    {
      std::ifstream in(f, std::ios::binary);
      const std::string was((std::istreambuf_iterator<char>(in)), {});
      if (in && was == text) return true;
    }
    for (int n = 1; n < 1000; n++) {
      std::filesystem::path o = f;
      o += n == 1 ? std::string(".old") : ".old" + std::to_string(n);
      const bool taken = std::filesystem::exists(o, ec);
      if (ec) return false;
      if (taken) continue;
      std::filesystem::copy_file(f, o, std::filesystem::copy_options::none, ec);
      if (ec) return false;
      kept = o.filename().string();
      return true;
    }
    return false;
  }
  std::string num(float v) {  // whole numbers as such (BBScriptDX's COL JSON has them as integers)
    char b[32];
    if (v == static_cast<float>(static_cast<int>(v))) snprintf(b, sizeof(b), "%d", static_cast<int>(v));
    else snprintf(b, sizeof(b), "%g", v);
    return b;
  }
  std::string jsonStr(const std::string& s) {
    std::string o = "\"";
    for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; }
    return o + "\"";
  }

  // ---- box edits: the game thread writes them; the UI only asks ----
  struct Key {
    std::string chr, sprite;
    int index = 0;  // into the sprite's boxes
    bool operator<(const Key& o) const { return std::tie(chr, sprite, index) < std::tie(o.chr, o.sprite, o.index); }
  };
  struct Edit {
    BoxView orig, now;
    std::string label;        // "Hurt 2"
    std::vector<hitbox*> at;  // this fight's copies of it (one per loaded file: both sides', in a mirror)
  };
  // (kept when put back to the game's values too, so an undo still finds it). Sprites that share the same box records
  // share one Edit
  std::map<Key, std::shared_ptr<Edit>> g_edits;
  struct UndoStep { Key k; BoxView was; int group = 0; };  // (one Ctrl+Z takes back a whole group: a copy to many sprites)
  std::vector<UndoStep> g_undo;
  int g_group = 0;
  void remember(const Key& k, const BoxView& was, int group) {
    g_undo.push_back({k, was, group});
    if (g_undo.size() > 400) g_undo.erase(g_undo.begin(), g_undo.begin() + 100);
  }
  struct Req {
    enum T { Set, Reset, ResetSprite, ResetAll, Undo, Copy, Redo, Goto, Add, Remove, Kind } t = Set;
    int side = -1, index = -1, fields = 0;
    std::string chr, sprite, move;
    BoxView b;
    bool undo_point = false, join = false;
    std::vector<std::string> to;  // Copy: the sprites
  };
  std::mutex g_req_m;  // guards g_reqs
  std::vector<Req> g_reqs;
  std::atomic<bool> g_keep{true};
  std::atomic<int> g_hl_side{-1}, g_hl_index{-1};
  std::atomic<const void*> g_ent[2] = {};   // the entity each side shows (the fighter, or one of its objects)
  std::atomic<const void*> g_show[2] = {};  // the object asked for, nullptr the fighter
  void ask(Req r) { std::lock_guard<std::mutex> lk(g_req_m); g_reqs.push_back(std::move(r)); }
  bool writable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!readable(p, n)) return false;
    for (const void* at : {p, static_cast<const void*>(static_cast<const uint8_t*>(p) + (n ? n - 1 : 0))}) {  // (its start and its end)
      if (!VirtualQuery(at, &mbi, sizeof(mbi))) return false;
      const DWORD pr = mbi.Protect & 0xFF;
      if (pr != PAGE_READWRITE && pr != PAGE_WRITECOPY && pr != PAGE_EXECUTE_READWRITE && pr != PAGE_EXECUTE_WRITECOPY) return false;
    }
    return true;
  }
  bool same(const hitbox& h, const BoxView& b) { return h.x == b.x && h.y == b.y && h.w == b.w && h.h == b.h; }
  bool sameBox(const BoxView& a, const BoxView& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }
  void put(hitbox* p, const BoxView& b) { p->x = b.x; p->y = b.y; p->w = b.w; p->h = b.h; }
  // An edit moves to b, written wherever this fight's files still hold its last value (a copy that holds anything
  // else isn't it any more)
  void apply(Edit& ed, const BoxView& b) {
    for (hitbox* p : ed.at) if (writable(p, sizeof(hitbox)) && static_cast<int>(p->type) == ed.orig.kind && same(*p, ed.now)) put(p, b);
    ed.now.x = b.x; ed.now.y = b.y; ed.now.w = b.w; ed.now.h = b.h;
  }
  const char* shortName(int kind) { return kind == 0 ? "Hurt" : kind == 1 ? "Hit" : kind == 5 ? "Push" : kind == 18 ? "Combo hit" : kindName(kind); }
  int boxCount(const asw_entity* e) {  // the sprite's boxes, -1 unless every one of them can be read
    int total = 0;
    for (int k = 0; k < 19; k++) { const int n = e->box_counts[k]; if (n < 0 || n > 256) return -1; total += n; }
    return e->hitboxes && total <= 512 && readable(e->hitboxes, static_cast<size_t>(total) * sizeof(hitbox)) ? total : -1;
  }
  // ---- the fighter's whole COL file, for sprites not on screen: an FPAC (a table of 32-byte names, then the
  // entries), each entry a JONB as the game's own reader takes it (names; a byte = box kinds + 3; three counts: 0x34
  // records, 0x50 editor blocks, 0x134 records; the box counts by kind; those records; then the boxes in kind order.
  // 19 kinds since 5.00, 18 before; checked against every entry of SOL's file and its 4.09 file) ----
  struct ColSprite { hitbox* boxes = nullptr; int counts[19] = {}; const uint8_t* rec = nullptr; uint32_t rec_size = 0, counts_at = 0; };
  struct Col { const uint8_t* base = nullptr; size_t size = 0; std::map<std::string, ColSprite> sprites; BodySamples bodySamples; };
  std::vector<Col> g_cols;  // (dropped with a new fight: the files are loaded again)
  uint32_t u32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
  uint16_t u16(const uint8_t* p) { uint16_t v; std::memcpy(&v, p, 2); return v; }
  std::string g_col_why;  // why the last file read failed, for the log
  // One file, strictly: every entry's JONB must be exactly the size its table row says (true of every entry of
  // SOL's file). An entry that doesn't parse is left out, never guessed at.
  bool readCol(const uint8_t* base, Col& c) {
    if (!readable(base, 0x20)) { g_col_why = "header not readable"; return false; }
    const uint32_t ds = u32(base + 4), total = u32(base + 8), count = u32(base + 12), name_len = u32(base + 20);
    if ((name_len != 32 && name_len != 64) || count == 0 || count > 20000 || ds != 0x20 + count * (name_len + 16) || total < ds || total > (64u << 20)) {
      char b[160];
      snprintf(b, sizeof(b), "header says data at 0x%X, %u bytes, %u entries, names of %u", ds, total, count, name_len);
      g_col_why = b;
      return false;
    }
    if (!readable(base, total)) { g_col_why = "its " + std::to_string(total) + " bytes aren't all readable"; return false; }
    c.base = base;
    c.size = total;
    int bad = 0;
    bool unique = true;
    for (uint32_t i = 0; i < count; i++) {
      const uint8_t* ent = base + 0x20 + static_cast<size_t>(i) * (name_len + 16);  // (a row: the name, then 16 bytes)
      const uint32_t off = u32(ent + name_len + 4), size = u32(ent + name_len + 8);
      if (static_cast<uint64_t>(ds) + off + size > total || size < 6 + 7 + 2) { bad++; continue; }
      const uint8_t* j = base + ds + off;
      if (std::memcmp(j, "JONB", 4) != 0) { bad++; continue; }
      size_t p = 6 + static_cast<size_t>(u16(j + 4)) * 32;  // (the names)
      if (p + 7 > size) { bad++; continue; }
      const int kinds = static_cast<int>(j[p]) - 3;
      if (kinds < 1 || kinds > 19 || p + 7 + static_cast<size_t>(kinds) * 2 > size) { bad++; continue; }
      const size_t recs = static_cast<size_t>(u16(j + p + 1)) * 0x34 + static_cast<size_t>(u16(j + p + 3)) * 0x50 + static_cast<size_t>(u16(j + p + 5)) * 0x134;
      const uint8_t* layers = j + p + 7;
      p += 7 + static_cast<size_t>(kinds) * 2 + recs;
      ColSprite s;
      size_t n = 0;
      for (int k = 0; k < kinds; k++) { const int m = u16(layers + k * 2); s.counts[k] = m; n += static_cast<size_t>(m); }
      if (p + n * 20 != size) { bad++; continue; }
      s.boxes = reinterpret_cast<hitbox*>(const_cast<uint8_t*>(j + p));
      s.rec = j;
      s.rec_size = size;
      s.counts_at = static_cast<uint32_t>(layers - j);
      auto name = cstr(ent, static_cast<int>(name_len));
      if (!c.sprites.insert_or_assign(name, s).second) unique = false;
    }
    // Read only records that passed every size and count check above.
    // Save the small set of exceptions once, without retaining new pointers
    // into a match or changing any collision label.
    if (unique) {
      c.bodySamples.loaded = true;
      for (const auto& [label, sprite] : c.sprites) {
        auto key = BodySamples::target(label, sprite.rec, sprite.rec_size);
        if (!key.empty() && c.sprites.count(key)) c.bodySamples.aliases.emplace(label, key);
      }
    }
    if (c.sprites.empty()) { g_col_why = "none of its " + std::to_string(count) + " entries could be read"; return false; }
    if (bad) COMBO_LOG("script & boxes: " + std::to_string(bad) + " of " + std::to_string(count) + " box file entries couldn't be read (left out)");
    return true;
  }
  std::string narrowName(const RC::StringType& w) { std::string o; for (auto ch : w) o += ch < 0x80 ? static_cast<char>(ch) : '?'; return o; }
  // The loaded COL files, as the game keeps them: each REDCollisionData object holds its file as a byte array at +0x78
  // (data pointer, then the count). Checked on COL_SOL: the array is the file's size, and Sol's box pointer sits at the
  // same offset as in the file. One walk of every object, only on a copy.
  bool holdsBoxes(const Col& c, const uint8_t* q) {  // one of its sprites is exactly the boxes on screen
    for (const auto& kv : c.sprites) if (reinterpret_cast<const uint8_t*>(kv.second.boxes) == q) return true;
    return false;
  }
  std::string hexOf(const uint8_t* p, int n) {
    std::string s;
    char h[8];
    if (!p || !readable(p, static_cast<size_t>(n))) return " (not readable)";
    for (int k = 0; k < n; k++) { snprintf(h, sizeof(h), "%s%02X", k % 16 ? "" : " ", p[k]); s += h; }
    return s;
  }
  bool colFromObjects(const uint8_t* q, Col& out, std::string& why) {
    std::vector<RC::Unreal::UObject*> objs;
    RC::Unreal::UObjectGlobals::FindAllOf(STR("REDCollisionData"), objs);
    std::string list;
    const uint8_t* holder = nullptr;
    for (RC::Unreal::UObject* o : objs) {
      const uint8_t* b = reinterpret_cast<const uint8_t*>(o);
      if (!o || !readable(b + 0x78, 12)) continue;
      const uint8_t* data;
      int32_t num;
      std::memcpy(&data, b + 0x78, 8);
      std::memcpy(&num, b + 0x80, 4);
      char at[64];
      snprintf(at, sizeof(at), "@%p(%d)", static_cast<const void*>(data), num);
      if (list.size() < 600) list += (list.empty() ? "" : ", ") + narrowName(o->GetName()) + at;
      if (!data || num <= 0x20 || q < data || q >= data + num) continue;
      holder = data;
      Col c;
      g_col_why.clear();
      const bool ok = readCol(data, c);
      if (ok && c.size <= static_cast<size_t>(num) && holdsBoxes(c, q)) { out = std::move(c); return true; }
      why = narrowName(o->GetName()) + " holds the boxes, but " +
            (!ok ? g_col_why
                 : c.size > static_cast<size_t>(num) ? "its header says " + std::to_string(c.size) + " bytes and it holds " + std::to_string(num)
                                                     : std::string("no sprite in it has these boxes"));
    }
    if (!holder) why = std::to_string(objs.size()) + " box file objects, none holding the boxes";
    why += " [" + list + "]";
    if (holder) why += "; its first bytes:" + hexOf(holder, 0x20 + 48 * 2);
    return false;
  }
  std::vector<const void*> g_col_failed;  // box pointers whose file wasn't found: logged once, not tried again this fight
  std::string g_col_tried[2];  // the move (and fighter) the strip last looked the box file up for, per side
  // The COL file a fighter's boxes are in. From the game's own objects first; else back from the box pointer to the
  // file's start, from its allocation's base (4 MB at most). Only on a copy, never per frame.
  const uint8_t* gameBoxes(const uint8_t* q);
  const Col* colOf(const asw_entity* e) {
    const uint8_t* q = gameBoxes(reinterpret_cast<const uint8_t*>(e->hitboxes));
    if (!q || !readable(q, 4)) return nullptr;
    for (const Col& c : g_cols) if (q >= c.base && q < c.base + c.size && readable(c.base, c.size) && std::memcmp(c.base, "FPAC", 4) == 0) return &c;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(q, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return nullptr;
    if (std::find(g_col_failed.begin(), g_col_failed.end(), q) != g_col_failed.end()) return nullptr;  // (failed already this fight: no second walk)
    std::string obj_why;
    {
      Col c;
      if (colFromObjects(q, c, obj_why)) { g_cols.push_back(std::move(c)); return &g_cols.back(); }
    }
    const uint8_t* lo = static_cast<const uint8_t*>(mbi.AllocationBase);
    if (q - lo > (4 << 20)) lo = q - (4 << 20);
    int headers = 0;
    std::string scan_why = "no file header (FPAC) from the allocation's base up to the boxes";
    const uint8_t* first = nullptr;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(reinterpret_cast<uintptr_t>(q) & ~uintptr_t(3));
    while (p >= lo) {  // region by region (4 aligned bytes never cross a page, so one check covers the region)
      MEMORY_BASIC_INFORMATION r{};
      if (!VirtualQuery(p, &r, sizeof(r))) break;
      const uint8_t* rbase = static_cast<const uint8_t*>(r.BaseAddress);
      const bool can = r.State == MEM_COMMIT && (r.Protect & 0xFF) != PAGE_NOACCESS && !(r.Protect & PAGE_GUARD);
      const uint8_t* stop = rbase > lo ? rbase : lo;
      if (can)
        for (; p >= stop; p -= 4) {
          if (std::memcmp(p, "FPAC", 4) != 0) continue;
          headers++;
          Col c;
          g_col_why.clear();
          const bool ok = readCol(p, c);
          if (ok && q < c.base + c.size && holdsBoxes(c, q)) { g_cols.push_back(std::move(c)); return &g_cols.back(); }
          if (!first) {  // (the reason is the nearest header's, the one dumped below)
            first = p;
            scan_why = !ok ? "the nearest header: " + g_col_why : q >= c.base + c.size ? "the nearest header's file ends before the boxes" : "no sprite in the nearest header's file has these boxes";
          }
        }
      if (rbase <= lo) break;
      p = reinterpret_cast<const uint8_t*>((reinterpret_cast<uintptr_t>(rbase) - 4) & ~uintptr_t(3));
    }
    {  // Why, once, with what memory looks like there (and no second try this fight)
      if (g_col_failed.size() < 256) g_col_failed.push_back(q);
      char b[200];
      snprintf(b, sizeof(b), "script & boxes: box file not found for boxes at %p (region %p + 0x%zX, allocation %p, protect 0x%lX). ", static_cast<const void*>(q), mbi.BaseAddress,
               static_cast<size_t>(mbi.RegionSize), mbi.AllocationBase, mbi.Protect);
      std::string line = std::string(b) + "Objects: " + obj_why + ". Scan: " + std::to_string(headers) + " headers, " + scan_why;
      if (first) line += "; nearest header and its first two entries:" + hexOf(first, 0x20 + 48 * 2);
      COMBO_LOG(line);
    }
    return nullptr;
  }
  // A move's frames, from its script (see box_editor.h FramesView). col gives each sprite's boxes, if found. The rules
  // match Dustloop's frame data for all of Sol's normals (startup,
  // active, recovery): the instructions after a sprite line run on its first frame; hit(234) turns the attack on from
  // that sprite, recoveryState(235), attackOff(1915), attackEndDelay(2173) or a *AttackEnd* call off; a *Nandemo* call
  // is where the fighter can act again; gotoLabel is followed to its label, conditional gotos aren't taken.
  FramesView buildFrames(const std::vector<InstrView>& sc, const Col* col) {
    FramesView f;
    std::map<std::string, size_t> labels;  // top-level beginLabel lines, by name
    for (size_t i = 0; i < sc.size(); i++) if (sc[i].depth == 1 && sc[i].op == 11) labels.emplace(sc[i].call, i);
    std::vector<std::string> passed;       // labels already passed (a jump back to one is a loop)
    bool on = false;
    int act_from = -1;  // the cell the fighter can act again from
    size_t i = 0;
    for (int guard = 0; i < sc.size() && guard < 20000; guard++) {
      const InstrView& in = sc[i];
      if (in.depth != 1) { i++; continue; }  // (blocks: upon, if, runOnObject... run on events, not on the strip)
      if (in.op == 1) break;                 // endState
      if (in.op == 12) {                     // gotoLabel: followed
        if (std::find(passed.begin(), passed.end(), in.call) != passed.end()) { f.linear = false; if (f.note.empty()) f.note = "loops back to " + in.call; break; }
        auto t = labels.find(in.call);
        if (t == labels.end()) { f.linear = false; if (f.note.empty()) f.note = "goes to " + in.call + ", not found"; break; }
        passed.push_back(in.call);
        i = t->second + 1;
        continue;
      }
      switch (in.op) {
        case 11: passed.push_back(in.call); break;  // beginLabel: passed through
        case 13: case 14: case 24: case 25: case 31:  // a conditional goto: not taken
          f.linear = false;
          if (f.note.empty()) f.note = "branches at " + in.name + " " + in.call + " (shown not taken)";
          break;
        case 26:
          f.linear = false;
          if (f.note.empty()) f.note = "setSpriteTime changes a sprite's frames as it plays";
          break;
        case 2: {
          CellView c;
          c.sprite = in.sprite;
          c.line = static_cast<int>(i);
          c.first = f.total;
          c.dur = in.sprite_time;
          c.phase = on ? 1 : 0;  // (settled below)
          if (col) {
            auto it = col->sprites.find(c.sprite);
            if (it != col->sprites.end()) { c.hurts = it->second.counts[0]; c.hits = it->second.counts[1] + it->second.counts[18]; }
          }
          const bool held = c.dur <= 0 || c.dur >= 1000;  // held until something happens
          if (held) { c.held = true; c.dur = 1; }
          f.total += c.dur;
          f.cells.push_back(std::move(c));
          if (held) { f.linear = false; if (f.note.empty()) f.note = "the sprite " + in.sprite + " is held until an event"; i = sc.size(); continue; }
          break;
        }
        case 234:  // hit: on from the sprite this follows
          on = true;
          if (!f.cells.empty()) f.cells.back().phase = 1;
          break;
        case 235: case 1915: case 2173:  // recoveryState, attackOff, attackEndDelay: off from this sprite
          on = false;
          if (!f.cells.empty()) f.cells.back().phase = 0;
          break;
        default:
          if (in.op == 17 || in.op == 75) {
            if (in.call.find("AttackEnd") != std::string::npos) { on = false; if (!f.cells.empty()) f.cells.back().phase = 0; }
            if (in.call.find("Nandemo") != std::string::npos && act_from < 0) act_from = f.cells.empty() ? 0 : static_cast<int>(f.cells.size()) - 1;
          }
      }
      i++;
    }
    int last_hit = -1;  // the last sprite in an attack window with hit boxes (no-hitbox sprites after it are recovery)
    for (size_t k = 0; k < f.cells.size(); k++) if (f.cells[k].phase == 1 && f.cells[k].hits != 0) last_hit = static_cast<int>(k);
    bool seen = false;
    for (size_t k = 0; k < f.cells.size(); k++) {
      CellView& c = f.cells[k];
      if (c.phase == 1 && (c.hits != 0 || static_cast<int>(k) < last_hit)) { seen = true; c.phase = c.hits == 0 ? 2 : 1; }
      else c.phase = seen ? 3 : 0;
      if (act_from >= 0 && static_cast<int>(k) >= act_from && c.phase != 1 && c.phase != 2) c.phase = 4;
    }
    // its frame data: startup, active, recovery, the attack levels, on block / on hit. On block matches Dustloop on
    // Sol's ground normals: blockstun / hitstun from the level (Dustloop's table),
    // minus active - 1 + recovery; on hit isn't the table's when the move has an attack angle (it launches)
    {
      static const int kBlock[5] = {9, 11, 13, 16, 18}, kHit[5] = {12, 14, 16, 19, 21};
      int first_active = -1, last_active_end = -1, can_act = -1;
      for (size_t k = 0; k < f.cells.size(); k++) {
        const CellView& c = f.cells[k];
        if (c.phase == 1) { if (first_active < 0) first_active = c.first; last_active_end = c.first + c.dur; f.last_active = static_cast<int>(k); }
        if (c.phase == 4 && can_act < 0) can_act = c.first;
      }
      if (first_active >= 0) {
        f.startup = first_active + 1;
        f.active = last_active_end - first_active;
        f.recovery = (can_act >= 0 ? can_act : f.total) - last_active_end;
        for (size_t k = 0; k < f.cells.size(); k++) {
          const CellView& c = f.cells[k];
          if (c.first + c.dur <= first_active && c.phase == 0) f.last_startup = static_cast<int>(k);
          if (c.first >= last_active_end && c.phase == 3 && (can_act < 0 || c.first < can_act)) f.last_recovery = static_cast<int>(k);
        }
      }
      for (size_t k = 0; k < sc.size(); k++) {
        const InstrView& in = sc[k];
        if ((in.op == 17 || in.op == 75) && in.call.size() == 10 && in.call.rfind("cmn_AtkLv", 0) == 0 && in.call[9] >= '0' && in.call[9] <= '4') {
          std::string event;  // (the nearest upon block around it: IMMEDIATE is the move's own setup)
          for (int d = in.depth - 1, j = static_cast<int>(k) - 1; d >= 1 && j >= 0; j--) {
            if (sc[static_cast<size_t>(j)].depth != d) continue;
            if (sc[static_cast<size_t>(j)].op == 21) {
              std::string a = sc[static_cast<size_t>(j)].args;
              if (a.size() > 2 && a.front() == '(' && a.back() == ')') a = a.substr(1, a.size() - 2);
              event = a == "IMMEDIATE" ? std::string() : a;
              break;
            }
            d--;
          }
          f.levels.push_back({static_cast<int>(k), in.call[9] - '0', event});
        }
        if (in.name == "atkAngle") f.launches = true;
      }
      int hits = 0;  // (hit lines on the strip: a move of several hits isn't one number; the frame bar has it)
      for (const InstrView& in : sc) if (in.op == 234) hits++;  // (in blocks too: a hit that only happens sometimes still makes it several)
      f.multi = hits > 1;  // (a level for an event, like a clean hit, isn't another hit)
      if (f.recovery < 0) f.recovery = -1;
      if (f.active > 0 && f.recovery >= 0 && !f.levels.empty() && !f.multi && f.note.empty()) {  // (a strip that stops at a loop or jump, like falling until landing: its recovery isn't known)
        f.has_adv = true;
        const int lv = f.levels.front().level;
        f.on_block = kBlock[lv] - (f.active - 1 + f.recovery);
        f.on_hit = kHit[lv] - (f.active - 1 + f.recovery);
      }
    }
    return f;
  }
  std::string framesText(const FramesView& f, const std::string& state) {
    static const char* const ph[] = {"startup", "active", "attack on, no hitbox", "recovery", "can act"};
    std::string t = state + ": " + std::to_string(f.total) + " frames" + (f.linear ? "" : " (then " + f.note + ")") + "\n";
    for (const CellView& c : f.cells) {
      char b[200];
      snprintf(b, sizeof(b), "f%d-%d  %-14s %2d frames  %-20s hurt %d hit %d%s\n", c.first + 1, c.first + c.dur, c.sprite.c_str(), c.dur, ph[c.phase], c.hurts, c.hits, c.held ? "  (held)" : "");
      t += b;
    }
    return t;
  }
  // The edit for a box (made the first time), with this copy of it known
  Edit& editFor(const Key& k, hitbox* p, int kind, int nth) {
    auto it = g_edits.find(k);
    if (it == g_edits.end()) {
      std::shared_ptr<Edit> shared;
      for (const auto& kv : g_edits)  // another sprite with the same box records: it's that edit
        if (std::find(kv.second->at.begin(), kv.second->at.end(), p) != kv.second->at.end()) { shared = kv.second; break; }
      if (!shared) {
        shared = std::make_shared<Edit>();
        shared->orig = {kind, p->x, p->y, p->w, p->h};
        shared->now = shared->orig;
        shared->label = std::string(shortName(kind)) + " " + std::to_string(nth + 1);
      }
      it = g_edits.emplace(k, std::move(shared)).first;
    }
    Edit& ed = *it->second;
    if (std::find(ed.at.begin(), ed.at.end(), p) == ed.at.end()) {
      if (same(*p, ed.now)) ed.at.push_back(p);
      else if (same(*p, ed.orig) && writable(p, sizeof(hitbox))) { put(p, ed.now); ed.at.push_back(p); }  // (a new fight's copy: the edit goes back on, as sync does)
    }
    return ed;
  }
  // The sprite on screen: copies of its edited boxes not known yet are picked up, and a copy still holding the game's
  // values (a new fight's file, or the other side's in a mirror) gets the edit
  void sync(asw_entity* e, const std::string& chr, const std::string& sprite, int total) {
    for (auto it = g_edits.lower_bound(Key{chr, sprite, -1}); it != g_edits.end() && it->first.chr == chr && it->first.sprite == sprite; ++it) {
      Edit& ed = *it->second;
      if (it->first.index >= total) continue;
      hitbox* p = &e->hitboxes[it->first.index];
      if (static_cast<int>(p->type) != ed.orig.kind) continue;
      const bool known = std::find(ed.at.begin(), ed.at.end(), p) != ed.at.end();
      if (same(*p, ed.now)) { if (!known) ed.at.push_back(p); }
      else if (same(*p, ed.orig) && writable(p, sizeof(hitbox))) { put(p, ed.now); if (!known) ed.at.push_back(p); }  // (also a rematch loaded at the same address)
    }
  }

  // ---- script edits: the game thread writes them into the loaded script, as with boxes ----
  struct SKey {
    std::string chr, state;
    int offset = 0, field = 0;  // the line's offset in the state, the bytes' place in the line
    bool copy = false;
    bool operator<(const SKey& o) const { return std::tie(chr, state, offset, field, copy) < std::tie(o.chr, o.state, o.offset, o.field, o.copy); }
  };
  struct SEdit {
    int op = 0, field = 0;
    std::vector<uint8_t> sig;  // (a sprite line: its sprite's name, checked before any write, so only that line is ever written)
    std::vector<uint8_t> orig, now;
    std::vector<uint8_t*> at;
    std::vector<uint8_t> sig_alt;
  };
  bool sameLine(const uint8_t* p, const SEdit& ed) {  // the line at p still the one edited (p: the edited bytes)
    const uint8_t* line = p - ed.field;
    if (!readable(line, 4)) return false;
    const bool replaced = ed.field == 0 && ed.now.size() >= 4 && i32(line) == i32(ed.now.data());  // (a replaced line: ours, or the game's)
    if (i32(line) != ed.op && !replaced) return false;
    if (ed.sig.empty()) return true;
    if (!readable(line + 4, ed.sig.size())) return false;
    return std::memcmp(line + 4, ed.sig.data(), ed.sig.size()) == 0 ||
           (ed.sig_alt.size() == ed.sig.size() && std::memcmp(line + 4, ed.sig_alt.data(), ed.sig_alt.size()) == 0);
  }
  std::map<SKey, SEdit> g_sedits;
  void linkSigs() {
    for (auto& [k, ed] : g_sedits) {
      ed.sig_alt.clear();
      if (ed.sig.empty() || k.field == 4) continue;
      auto n = g_sedits.find(SKey{k.chr, k.state, k.offset, 4, k.copy});
      if (n != g_sedits.end() && n->second.now.size() == ed.sig.size()) ed.sig_alt = n->second.now;
    }
  }
  struct SReq { enum T { Frames, Level, Reset, Arg, Version, Replace, ResetLine, Name, Insert, Copy, Remove, Tag, Paste, File, Transfer, PoseEdit, AuthorState, ExRotation } t = Frames; int side = -1; std::string state; int offset = 0, value = 0, field = 0; std::string folder, text; transfer::Plan plan; pose::Plan posePlan; pose::ex::Request exRotation; };
  std::mutex g_sreq_m;
  std::vector<SReq> g_sreqs;
  void sask(SReq r) { std::lock_guard<std::mutex> lk(g_sreq_m); g_sreqs.push_back(std::move(r)); }
  std::string sideChr(asw_entity* e) {
    if(!e)return {};
    const char* sn=e->get_sprite_name();
    const std::string sprite(sn,strnlen(sn,32));
    if(sprite!="null")return chrOf(sprite);
    // A hidden sprite (e.g. Faust's Scarecrow) has no character prefix.
    // Only the two current Training fighters have a verified slot. Never
    // assign a projectile or an old entity to the previous sprite's owner.
    if(!combo_trials::trainingMode())return {};
    const auto* engine=asw_engine::get();
    if(!engine)return {};
    for(int i=0;i<2;++i)if(engine->players[i].entity==e){
      const int id=i==combo_trials::localSide()?combo_trials::playerChara():combo_trials::opponentChara();
      return combo_trials::charaCode(id);
    }
    return {};
  }
  static_assert(sizeof(hitbox) == 20, "a box record is 20 bytes");
  constexpr int kOldBoxesVersion = 35;
  constexpr const wchar_t* kOldBoxesFolder = L"409";
  using ReadBoxes_t = char (*)(void*, const uint8_t*);
  ReadBoxes_t orig_ReadBoxes = nullptr;
  constexpr size_t kOldPad = 160;
  constexpr size_t kOldCopies = 8;
  struct OldCopy { std::vector<uint8_t> src, rec, clean; };
  struct OldRec { const OldCopy* copy = nullptr; size_t head = 0, boxes_at = 0; const uint8_t* game_boxes = nullptr; };
  std::unordered_map<const uint8_t*, OldRec> g_old_map;
  std::shared_mutex g_old_m;
  std::atomic<bool> g_old_want{false}, g_old_live{false};
  std::map<std::string, std::deque<OldCopy>> g_old_recs;
  std::map<std::string, std::map<std::string, std::vector<uint8_t>>> g_old_hurt;
  const uint8_t* g_old_base[2] = {};
  int g_old_tries[2] = {};
  ULONGLONG g_old_tried = 0;
  bool sameRecord(const uint8_t* rec, const OldRec& o) {
    const std::vector<uint8_t>& s = o.copy->src;
    return std::memcmp(rec, s.data(), o.head + 7) == 0 && std::memcmp(rec, s.data(), o.boxes_at) == 0 && std::memcmp(rec, s.data(), s.size()) == 0;
  }
  using ShapeKey = std::pair<std::string, std::string>;
  struct ShapeCopy { ShapeKey key; std::vector<uint8_t> head, rec; const uint8_t* game_rec = nullptr; const uint8_t* game_boxes = nullptr; size_t boxes_at = 0; int counts[19] = {}, game_counts[19] = {}; bool live = false; };
  std::map<ShapeKey, std::vector<hitbox>> g_shapes;
  std::deque<ShapeCopy> g_shape_copies;
  std::unordered_map<const uint8_t*, ShapeCopy*> g_shape_map;
  std::unordered_map<const uint8_t*, std::vector<std::pair<const uint8_t*, ShapeCopy*>>> g_move_map;
  constexpr char kMoveSep = '|';
  std::string moveShapeName(const std::string& sprite, const std::string& state) { return sprite + kMoveSep + state; }
  bool isMoveShape(const ShapeKey& k) { return k.second.find(kMoveSep) != std::string::npos; }
  std::string shapeSprite(const ShapeKey& k) { return k.second.substr(0, k.second.find(kMoveSep)); }
  std::string shapeState(const ShapeKey& k) { const size_t p = k.second.find(kMoveSep); return p == std::string::npos ? std::string() : k.second.substr(p + 1); }
  const uint8_t* moveStartOfKey(int side, const std::string& chr, const std::string& key);
  const uint8_t* stateOfReader(void* self) {
    asw_engine* engine = asw_engine::get();
    if (!engine || !self) return nullptr;
    const asw_entity* e = reinterpret_cast<const asw_entity*>(reinterpret_cast<const uint8_t*>(self) - 0x60);
    const int n = (std::min)(engine->entity_count, 107);
    for (int k = 0; k < n; k++)
      if (engine->entities[k] == e) return reinterpret_cast<const uint8_t*>(e->first_script_cmd);
    return nullptr;
  }
  std::atomic<bool> g_shape_live{false};
  bool g_shapes_dirty = false, g_shape_full = false;
  size_t g_shape_cols = 0;
  bool sameShape(const std::vector<hitbox>& a, const std::vector<hitbox>& b) { return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(hitbox)) == 0); }
  hitbox* shapeBoxes(ShapeCopy& c) { return reinterpret_cast<hitbox*>(c.rec.data() + c.boxes_at); }
  ShapeCopy* shapeCopyAt(const uint8_t* q) {
    for (ShapeCopy& c : g_shape_copies) if (q >= c.rec.data() && q < c.rec.data() + c.rec.size()) return &c;
    return nullptr;
  }
  char hook_ReadBoxes(void* self, const uint8_t* rec) {
    if (rec && g_shape_live.load(std::memory_order_relaxed) && combo_trials::trainingMode()) {
      std::shared_lock<std::shared_mutex> lk(g_old_m);
      if (!g_move_map.empty()) {
        const auto mv = g_move_map.find(rec);
        if (mv != g_move_map.end())
          if (const uint8_t* now = stateOfReader(self))
            for (const auto& [start, copy] : mv->second)
              if (start == now && std::memcmp(rec, copy->head.data(), copy->head.size()) == 0) return orig_ReadBoxes(self, copy->rec.data());
      }
      const auto it = g_shape_map.find(rec);
      if (it != g_shape_map.end() && std::memcmp(rec, it->second->head.data(), it->second->head.size()) == 0) return orig_ReadBoxes(self, it->second->rec.data());
    }
    if (rec && g_old_live.load(std::memory_order_relaxed) && combo_trials::trainingMode()) {
      std::shared_lock<std::shared_mutex> lk(g_old_m);
      const auto it = g_old_map.find(rec);
      if (it != g_old_map.end() && sameRecord(rec, it->second)) rec = it->second.copy->rec.data();
    }
    return orig_ReadBoxes(self, rec);
  }
  const uint8_t* gameBoxes(const uint8_t* q) {
    if (!q) return q;
    if (const ShapeCopy* c = shapeCopyAt(q)) return c->game_boxes;
    if (g_old_map.empty()) return q;
    for (const auto& kv : g_old_map) {
      const uint8_t* a = kv.second.copy->rec.data();
      if (q >= a && q < a + kv.second.copy->rec.size()) return kv.second.game_boxes;
    }
    return q;
  }
  bool hitOrBlockSprite(const std::string& chr, const std::string& n) {
    if (chr.size() != 3 || n.size() < 7 || n[6] != '_') return false;
    for (int k = 0; k < 3; k++) if (n[k] != static_cast<char>(std::tolower(static_cast<unsigned char>(chr[k])))) return false;
    for (int k = 3; k < 6; k++) if (n[k] < '0' || n[k] > '9') return false;
    const int group = (n[3] - '0') * 100 + (n[4] - '0') * 10 + (n[5] - '0');
    return group >= 40 && group <= 99;
  }
  const std::map<std::string, std::vector<uint8_t>>& oldHurt(const std::string& chr) {
    const auto it = g_old_hurt.find(chr);
    if (it != g_old_hurt.end()) return it->second;
    std::map<std::string, std::vector<uint8_t>>& out = g_old_hurt[chr];
    const ULONGLONG t0 = GetTickCount64();
    const std::wstring w(chr.begin(), chr.end());
    std::vector<uint8_t> b;
    if (!pak_mount::readFile(L"../../../RED/Content/Chara/" + w + L"/Common/Data/" + kOldBoxesFolder + L"/COL_" + w + L"_" + kOldBoxesFolder + L".uexp", b)) {
      COMBO_LOG("old hurtboxes: " + chr + " has no 4.09 box file, its hurtboxes stay as they are");
      return out;
    }
    size_t at = b.size();
    for (size_t i = 0; i + 0x20 <= b.size() && i < 0x400; i++) if (std::memcmp(b.data() + i, "FPAC", 4) == 0) { at = i; break; }
    Col c;
    g_col_why.clear();
    if (at >= b.size() || u32(b.data() + at + 8) > b.size() - at || !readCol(b.data() + at, c)) {
      COMBO_LOG("old hurtboxes: " + chr + "'s 4.09 box file couldn't be read (" + g_col_why + ")");
      return out;
    }
    for (const auto& kv : c.sprites) {
      if (!hitOrBlockSprite(chr, kv.first)) continue;
      const uint8_t* from = reinterpret_cast<const uint8_t*>(kv.second.boxes);
      out[kv.first].assign(from, from + static_cast<size_t>(kv.second.counts[0]) * sizeof(hitbox));
    }
    COMBO_LOG("old hurtboxes: " + chr + "'s 4.09 box file read, " + std::to_string(out.size()) + " hit and block sprites (" + std::to_string(GetTickCount64() - t0) + " ms)");
    return out;
  }
  int addOldBoxes(const std::string& chr, const Col& col) {
    const std::map<std::string, std::vector<uint8_t>>& old = oldHurt(chr);
    int n = 0;
    for (const auto& kv : col.sprites) {
      const ColSprite& s = kv.second;
      const auto o = old.find(kv.first);
      if (o == old.end() || !s.rec || !s.boxes) continue;
      const uint8_t* cur = reinterpret_cast<const uint8_t*>(s.boxes);
      const size_t cur_bytes = static_cast<size_t>(s.counts[0]) * sizeof(hitbox), boxes_at = static_cast<size_t>(cur - s.rec);
      if (s.counts_at < 13 || boxes_at + cur_bytes > s.rec_size || o->second.size() / sizeof(hitbox) > 0xFFFF) continue;
      if (cur_bytes == o->second.size() && std::memcmp(cur, o->second.data(), cur_bytes) == 0) continue;
      std::deque<OldCopy>& copies = g_old_recs[kv.first];
      const OldCopy* copy = nullptr;
      for (const OldCopy& c : copies) if (c.src.size() == s.rec_size && std::memcmp(c.src.data(), s.rec, s.rec_size) == 0) { copy = &c; break; }
      if (!copy) {
        if (copies.size() >= kOldCopies) continue;
        copies.emplace_back();
        OldCopy& c = copies.back();
        c.src.assign(s.rec, s.rec + s.rec_size);
        c.rec.assign(s.rec, s.rec + boxes_at);
        c.rec.insert(c.rec.end(), o->second.begin(), o->second.end());
        c.rec.insert(c.rec.end(), cur + cur_bytes, s.rec + s.rec_size);
        const uint16_t count = static_cast<uint16_t>(o->second.size() / sizeof(hitbox));
        std::memcpy(c.rec.data() + s.counts_at, &count, 2);
        c.rec.insert(c.rec.end(), kOldPad, 0);
        c.clean = c.rec;
        copy = &c;
      }
      g_old_map[s.rec] = OldRec{copy, static_cast<size_t>(s.counts_at - 7), boxes_at, cur};
      n++;
    }
    return n;
  }
  void oldBoxesOff() {
    g_old_live = false;
    std::unique_lock<std::shared_mutex> lk(g_old_m);
    g_old_map.clear();
    for (auto& kv : g_old_recs)
      for (OldCopy& c : kv.second)
        if (c.rec.size() == c.clean.size() && std::memcmp(c.rec.data(), c.clean.data(), c.rec.size()) != 0) std::memcpy(c.rec.data(), c.clean.data(), c.rec.size());
    g_old_base[0] = g_old_base[1] = nullptr;
    g_old_tries[0] = g_old_tries[1] = 0;
  }
  void oldBoxesTick(asw_entity* const ents[2], bool fresh) {
    if (fresh) oldBoxesOff();
    const int bv = combo_trials::battleVersion();
    const bool want = orig_ReadBoxes && g_old_want.load(std::memory_order_relaxed) && !(bv > 0 && bv <= kOldBoxesVersion);
    if (!want) { g_old_live = false; return; }
    if ((!g_old_base[0] || !g_old_base[1]) && GetTickCount64() - g_old_tried >= 250) {
      g_old_tried = GetTickCount64();
      for (int i = 0; i < 2; i++) {
        if (g_old_base[i] || !ents[i]) continue;
        const std::string chr = sideChr(ents[i]);
        if (chr.size() != 3 || g_old_tries[i] >= 40) continue;
        const Col* col = colOf(ents[i]);
        if (!col) { g_old_tries[i]++; continue; }
        const ULONGLONG t0 = GetTickCount64();
        oldHurt(chr);
        int n = 0;
        {
          std::unique_lock<std::shared_mutex> lk(g_old_m);
          n = addOldBoxes(chr, *col);
        }
        g_old_base[i] = col->base;
        COMBO_LOG("old hurtboxes: " + chr + " (side " + std::to_string(i + 1) + "): " + std::to_string(n) + " hit and block sprites on 4.09 hurtboxes (" + std::to_string(GetTickCount64() - t0) + " ms)");
      }
    }
    g_old_live = !g_old_map.empty();
  }
  int shapeKinds(const ColSprite& s) { return s.counts_at >= 7 ? static_cast<int>(s.rec[s.counts_at - 7]) - 3 : 0; }
  void setEntityBoxes(asw_entity* e, hitbox* boxes, const int* counts) {
    e->hitboxes = boxes;
    std::memcpy(&e->box_counts[0], counts, 19 * sizeof(int));
  }
  void shapesOff(asw_engine* engine) {
    g_shape_live = false;
    {
      std::unique_lock<std::shared_mutex> lk(g_old_m);
      g_shape_map.clear();
      g_move_map.clear();
    }
    for (ShapeCopy& c : g_shape_copies) c.live = false;
    const int n = engine ? (std::min)(engine->entity_count, 107) : 0;
    for (int k = 0; k < n; k++) {
      asw_entity* e = engine->entities[k];
      if (!e) continue;
      const ShapeCopy* c = shapeCopyAt(reinterpret_cast<const uint8_t*>(e->hitboxes));
      if (!c) continue;
      if (readable(c->game_rec, c->head.size()) && std::memcmp(c->game_rec, c->head.data(), c->head.size()) == 0) setEntityBoxes(e, reinterpret_cast<hitbox*>(const_cast<uint8_t*>(c->game_boxes)), c->game_counts);
    }
  }
  void shapesFresh() {
    g_shape_live = false;
    {
      std::unique_lock<std::shared_mutex> lk(g_old_m);
      g_shape_map.clear();
      g_move_map.clear();
    }
    for (ShapeCopy& c : g_shape_copies) c.live = false;
    g_shape_cols = 0;
    g_shapes_dirty = !g_shapes.empty();
  }
  void shapesRepoint(asw_engine* engine) {
    const int n = engine ? (std::min)(engine->entity_count, 107) : 0;
    for (int k = 0; k < n; k++) {
      asw_entity* e = engine->entities[k];
      if (!e) continue;
      const uint8_t* q = reinterpret_cast<const uint8_t*>(e->hitboxes);
      const ShapeCopy* in = shapeCopyAt(q);
      const uint8_t* game_boxes = in ? in->game_boxes : q;
      ShapeCopy* to = nullptr;
      for (const auto& mv : g_move_map) {
        for (const auto& [start, copy] : mv.second)
          if (copy->game_boxes == game_boxes && start == reinterpret_cast<const uint8_t*>(e->first_script_cmd)) { to = copy; break; }
        if (to) break;
      }
      if (!to) for (const auto& kv : g_shape_map) if (kv.second->game_boxes == game_boxes) { to = kv.second; break; }
      if (in && in->live && in == to) continue;
      if (to) {
        bool own = in != nullptr;
        if (!own) { own = true; for (int j = 0; j < 19; j++) own = own && e->box_counts[j] == to->game_counts[j]; }
        if (own) setEntityBoxes(e, shapeBoxes(*to), to->counts);
      } else if (in && readable(in->game_rec, in->head.size()) && std::memcmp(in->game_rec, in->head.data(), in->head.size()) == 0) {
        setEntityBoxes(e, reinterpret_cast<hitbox*>(const_cast<uint8_t*>(in->game_boxes)), in->game_counts);
      }
    }
  }
  void shapesSync(asw_engine* engine, asw_entity* const ents[2]) {
    g_shapes_dirty = false;
    g_shape_cols = g_cols.size();
    std::unordered_map<const uint8_t*, ShapeCopy*> map;
    std::unordered_map<const uint8_t*, std::vector<std::pair<const uint8_t*, ShapeCopy*>>> move_map;
    for (ShapeCopy& c : g_shape_copies) c.live = false;
    for (const auto& [key, boxes] : g_shapes) {
      const bool for_move = isMoveShape(key);
      const std::string key_sprite = shapeSprite(key), key_state = shapeState(key);
      std::vector<const uint8_t*> starts;
      if (for_move)
        for (int i = 0; i < 2; i++)
          if (ents[i] && sideChr(ents[i]) == key.first)
            if (const uint8_t* st = moveStartOfKey(i, key.first, key_state); st && std::find(starts.begin(), starts.end(), st) == starts.end()) starts.push_back(st);
      auto place = [&](const uint8_t* rec, ShapeCopy* c) {
        if (!for_move) { map[rec] = c; return; }
        for (const uint8_t* st : starts) move_map[rec].push_back({st, c});
      };
      if (for_move && starts.empty()) continue;
      for (const Col& col : g_cols) {
        const auto sp = col.sprites.find(key_sprite);
        if (sp == col.sprites.end()) continue;
        const ColSprite& s = sp->second;
        if (!s.rec || !s.boxes || (!for_move && map.count(s.rec)) || !readable(s.rec, s.rec_size)) continue;
        const int kinds = shapeKinds(s);
        const size_t boxes_at = static_cast<size_t>(reinterpret_cast<const uint8_t*>(s.boxes) - s.rec);
        if (kinds < 1 || kinds > 19 || boxes_at > s.rec_size) continue;
        bool fits = boxes.size() <= 256;
        for (const hitbox& b : boxes) fits = fits && static_cast<int>(b.type) >= 0 && static_cast<int>(b.type) < kinds;
        if (!fits) continue;
        ShapeCopy* same_copy = nullptr;
        for (ShapeCopy& old : g_shape_copies) {
          if (old.game_rec != s.rec || old.key != key || old.boxes_at != boxes_at || old.rec.size() != boxes_at + boxes.size() * sizeof(hitbox) + kOldPad) continue;
          if (std::memcmp(old.head.data(), s.rec, boxes_at) != 0 || (!boxes.empty() && std::memcmp(old.rec.data() + boxes_at, boxes.data(), boxes.size() * sizeof(hitbox)) != 0)) continue;
          same_copy = &old;
          break;
        }
        if (same_copy) { same_copy->live = true; place(s.rec, same_copy); continue; }
        if (g_shape_copies.size() >= 4096) {
          static bool said = false;
          if (!said) { said = true; COMBO_LOG("script & boxes: too many box layouts were made this session; added, removed and retyped boxes stop going on until the game is restarted"); }
          g_shape_full = true;
          continue;
        }
        g_shape_copies.emplace_back();
        ShapeCopy& c = g_shape_copies.back();
        c.key = key;
        c.game_rec = s.rec;
        c.game_boxes = reinterpret_cast<const uint8_t*>(s.boxes);
        c.boxes_at = boxes_at;
        c.head.assign(s.rec, s.rec + boxes_at);
        c.rec = c.head;
        for (int k = 0; k < 19; k++) c.game_counts[k] = s.counts[k];
        for (const hitbox& b : boxes) c.counts[static_cast<int>(b.type)]++;
        for (int k = 0; k < kinds; k++) {
          const uint16_t m = static_cast<uint16_t>(c.counts[k]);
          std::memcpy(c.rec.data() + s.counts_at + static_cast<size_t>(k) * 2, &m, 2);
        }
        const uint8_t* from = reinterpret_cast<const uint8_t*>(boxes.data());
        c.rec.insert(c.rec.end(), from, from + boxes.size() * sizeof(hitbox));
        c.rec.insert(c.rec.end(), kOldPad, 0);
        c.live = true;
        place(s.rec, &c);
      }
    }
    {
      std::unique_lock<std::shared_mutex> lk(g_old_m);
      g_shape_map = map;
      g_move_map = move_map;
    }
    g_shape_live = !map.empty() || !move_map.empty();
    shapesRepoint(engine);
  }
  void shapesTick(asw_engine* engine, asw_entity* const ents[2], bool fresh) {
    if (fresh) shapesFresh();
    if (!orig_ReadBoxes || (g_shapes.empty() && !g_shapes_dirty && g_shape_map.empty())) return;
    static ULONGLONG looked = 0;
    if (g_shapes_dirty || GetTickCount64() - looked >= 500) {
      looked = GetTickCount64();
      for (int i = 0; i < 2; i++) if (ents[i]) colOf(ents[i]);
    }
    static unsigned long long synced_gen = 0;
    bool moves = false;
    for (const auto& kv : g_shapes) moves = moves || isMoveShape(kv.first);
    if (g_shapes_dirty || g_cols.size() != g_shape_cols || (moves && synced_gen != g_code_gen)) { synced_gen = g_code_gen; shapesSync(engine, ents); }
    else if (!g_shape_copies.empty()) shapesRepoint(engine);
  }
  const uint8_t* liveStartIn(const uint8_t* file, const std::string& name);
  bool newUnit(const std::string& chr, const std::string& state);
  bool newRoutine(const std::string& chr, const std::string& state);
  const uint8_t* newCode(const std::string& chr, const std::string& state);
  bool newHeld(const std::string& chr, const std::string& state);
  const uint8_t* stateStart(const States& st, const std::string& name) {
    for (size_t k = 0; k < st.names.size(); k++) if (st.names[k] == name) return st.starts[k];
    for (size_t k = 0; k < st.routines.size(); k++) if (st.routines[k] == name) return st.rstarts[k];
    return liveStartIn(st.buf, name);
  }
  bool isObj(const std::string& n) { return n.rfind(kObjectPrefix, 0) == 0; }
  bool isShared(const std::string& n) { return n.rfind(kSharedPrefix, 0) == 0; }
  std::string sharedName(const std::string& n) { return isShared(n) ? n.substr(sizeof(kSharedPrefix) - 1) : n; }
  const uint8_t* sharedStart(const std::string& name);
  std::string objName(const std::string& n) { return isObj(n) ? n.substr(sizeof(kObjectPrefix) - 1) : n; }
  bool isCmnObj(const std::string& n) { return n.rfind(kCommonObjPrefix, 0) == 0; }
  struct URef { std::string chr, state; };
  URef unitOf(const std::string& chr, const std::string& key) {
    return isCmnObj(key) ? URef{"CMN", std::string(kObjectPrefix) + key.substr(sizeof(kCommonObjPrefix) - 1)} : URef{chr, key};
  }
  struct EfFiles { std::vector<States> files; std::vector<const uint8_t*> seen; std::vector<const void*> holders, table_holders; int tries = 0; ULONGLONG last = 0; std::string ver; bool ver_known = false, ver_tried = false; };
  bool inFightChr(const std::string& chr, asw_entity* const ents[2]);
  std::map<std::string, EfFiles> g_ef;
  bool g_ef_added = false;
  bool quickScript(const uint8_t* p) {
    if (!p || !readable(p, 4)) return false;
    const uint32_t count = u32(p);
    if (count == 0 || count > 8000 || !readable(p, 4 + static_cast<size_t>(count) * 36)) return false;
    if (p[4] < 0x21 || p[4] > 0x7E) return false;
    const uint8_t* s = p + 4 + static_cast<size_t>(count) * 36 + u32(p + 4 + 32);
    return readable(s, 36) && i32(s) == 0;
  }
  bool scriptFileAt(const uint8_t* buf) {
    if (!quickScript(buf)) return false;
    const uint32_t count = u32(buf);
    const uint8_t* code = buf + 4 + static_cast<size_t>(count) * 36;
    uint32_t named = 0;
    for (uint32_t k = 0; k < count; k++) {
      const uint8_t* nm = buf + 4 + static_cast<size_t>(k) * 36;
      if (!nm[0]) return false;
      for (int j = 0; j < 32 && nm[j]; j++) if (nm[j] < 0x20 || nm[j] > 0x7E) return false;
      const uint8_t* s = code + u32(nm + 32);
      if (!readable(s, 36) || i32(s) != 0) return false;
      if (cstr(s + 4, 32) == cstr(nm, 32)) named++;
    }
    return named * 2 >= count;
  }
  std::map<std::string, std::vector<uint8_t>> g_ef_table;
  constexpr char kNexusSuffix[] = "_STYLISH";
  std::string efName(const std::string& chr, const std::string& ver) { return "BBS_" + chr + "EF" + (ver.empty() ? std::string() : "_" + ver); }
  #include "preview_script.inc"
  ptrdiff_t efVersion(const std::string& chr, asw_entity* const ents[2], const std::vector<RC::Unreal::UObject*>& objs, EfFiles& ef) {
    const std::string own = "BBS_" + chr;
    std::string v;
    ef.ver_tried = true;
    const uint8_t* files[2] = {};
    for (int i = 0; i < 2; i++) if (ents[i] && sideChr(ents[i]) == chr) files[i] = fileOf(ents[i]);
    if (!files[0] && !files[1]) return -1;
    ptrdiff_t nexus_off = -1;
    for (RC::Unreal::UObject* o : objs) {
      if (!o) continue;
      const std::string name = narrowName(o->GetName());
      if (!verOf(name, own, v)) continue;
      const uint8_t* b = reinterpret_cast<const uint8_t*>(o);
      if (!readable(b + 0x28, 0xA0 - 0x28)) continue;
      for (size_t off = 0x28; off + 8 <= 0xA0; off += 8) {
        const uint8_t* p = *reinterpret_cast<const uint8_t* const*>(b + off);
        if (!p || (p != files[0] && p != files[1])) continue;
        if (name != own && v.empty()) {
          if (nexus_off < 0) nexus_off = static_cast<ptrdiff_t>(off);
          break;
        }
        ef.ver = v;
        ef.ver_known = true;
        return static_cast<ptrdiff_t>(off);
      }
    }
    if (nexus_off >= 0) {
      ef.ver.clear();
      ef.ver_known = true;
    }
    return nexus_off;
  }
  std::string scriptObjectNames(const std::vector<RC::Unreal::UObject*>& objs) {
    std::string list;
    for (RC::Unreal::UObject* o : objs) {
      if (!o || list.size() > 400) continue;
      list += (list.empty() ? "" : ", ") + narrowName(o->GetName());
    }
    return list;
  }
  const std::vector<uint8_t>& efTable(const std::string& chr, const std::string& ver, bool nexus) {
    const std::string name = efName(chr, ver) + (nexus ? kNexusSuffix : "");
    auto it = g_ef_table.find(name);
    if (it != g_ef_table.end()) return it->second;
    std::vector<uint8_t> b, t;
    const std::wstring w(chr.begin(), chr.end()), wn(name.begin(), name.end()), wv(ver.begin(), ver.end());
    if (pak_mount::readFile(L"../../../RED/Content/Chara/" + w + L"/Common/Data/" + (wv.empty() ? std::wstring() : wv + L"/") + wn + L".uexp", b) && b.size() > 0x38) {
      const uint32_t count = u32(b.data() + 0x34);
      const size_t n = 4 + static_cast<size_t>(count) * 36;
      if (count > 0 && count <= 8000 && 0x34 + n <= b.size()) t.assign(b.begin() + 0x34, b.begin() + 0x34 + static_cast<ptrdiff_t>(n));
    }
    COMBO_LOG("script & boxes: " + name + "'s move table " + (t.empty() ? std::string("couldn't be read from the game's files") : "read (" + std::to_string(t.size()) + " bytes)"));
    return g_ef_table[name] = std::move(t);
  }
  bool addEf(const std::string& chr, const uint8_t* buf, asw_entity* const ents[2], const std::string& how, bool named) {
    if (!buf || chr.empty()) return false;
    EfFiles& ef = g_ef[chr];
    if (std::find(ef.seen.begin(), ef.seen.end(), buf) != ef.seen.end()) return false;
    if (ef.seen.size() < 4096) ef.seen.push_back(buf);
    for (int i = 0; i < 2; i++) if (fileOf(ents[i]) == buf) return false;
    if (!scriptFileAt(buf)) return false;
    if (!ef.ver_known && !ef.ver_tried) {
      std::vector<RC::Unreal::UObject*> objs;
      RC::Unreal::UObjectGlobals::FindAllOf(STR("REDBBSData"), objs);
      efVersion(chr, ents, objs, ef);
    }
    const std::vector<uint8_t>* tables[2] = {&efTable(chr, ef.ver, false), ef.ver.empty() ? &efTable(chr, ef.ver, true) : nullptr};
    bool match = false;
    for (const std::vector<uint8_t>* t : tables)
      if (t && !t->empty()) match = match || (readable(buf, t->size()) && std::memcmp(buf, t->data(), t->size()) == 0);
    if (!match && !(named && tables[0]->empty())) return false;
    States st;
    readStatesAt(buf, st);
    if (st.names.empty()) return false;
    char at[32];
    snprintf(at, sizeof(at), "%p", static_cast<const void*>(buf));
    COMBO_LOG("script & boxes: " + chr + "'s object script file at " + at + " (" + std::to_string(st.names.size()) + " states, " + std::to_string(st.routines.size()) + " routines), from " + how +
              (ef.ver.empty() ? std::string() : ", battle version file " + ef.ver));
    ef.files.push_back(std::move(st));
    g_ef_added = true;
    return true;
  }
  void findEf(const std::string& chr, asw_entity* const ents[2], ScriptObjects& objs) {
    EfFiles& ef = g_ef[chr];
    ef.tries++;
    ef.last = GetTickCount64();
    if (objs.empty()) RC::Unreal::UObjectGlobals::FindAllOf(STR("REDBBSData"), objs);
    for (int i = 0; i < 2; ++i)
      if (ents[i] && sideChr(ents[i]) == chr) previewNexus(i, ents[i], &objs);
    const ptrdiff_t holder = efVersion(chr, ents, objs, ef);
    const std::string efn = efName(chr, ef.ver);
    const std::string efn_nexus = ef.ver.empty() ? efn + kNexusSuffix : std::string();
    const auto efNamed = [&](RC::Unreal::UObject* o) {
      if (!o) return false;
      const std::string n = narrowName(o->GetName());
      return n == efn || (!efn_nexus.empty() && n == efn_nexus);
    };
    int named = 0;
    const size_t before = ef.files.size();
    for (RC::Unreal::UObject* o : objs) {
      if (!efNamed(o)) continue;
      named++;
      const uint8_t* b = reinterpret_cast<const uint8_t*>(o);
      if (holder >= 0 && readable(b + holder, 8)) {
        char how[48];
        snprintf(how, sizeof(how), "its object (+0x%X, as the fighter's)", static_cast<unsigned>(holder));
        if (addEf(chr, *reinterpret_cast<const uint8_t* const*>(b + holder), ents, how, true)) continue;
      }
      for (size_t off = 0x28; off + 8 <= 0x400; off += 8) {
        if (!readable(b + off, 8)) break;
        const uint8_t* p = *reinterpret_cast<const uint8_t* const*>(b + off);
        char how[48];
        snprintf(how, sizeof(how), "its object (+0x%X)", static_cast<unsigned>(off));
        if (quickScript(p)) { addEf(chr, p, ents, how, false); continue; }
        if (p && readable(p, 8)) {
          const uint8_t* q = *reinterpret_cast<const uint8_t* const*>(p);
          if (quickScript(q)) addEf(chr, q, ents, std::string(how) + " through a pointer", false);
        }
      }
    }
    for (RC::Unreal::UObject* o : objs) {
      if (ef.files.empty() || !efNamed(o)) continue;
      const uint8_t* b = reinterpret_cast<const uint8_t*>(o);
      for (size_t off = 0x28; off + 8 <= 0x400 && readable(b + off, 8); off += 8) {
        const uint8_t* p = *reinterpret_cast<const uint8_t* const*>(b + off);
        for (const States& f : ef.files)
          if (p && p == f.buf && std::find(ef.table_holders.begin(), ef.table_holders.end(), b + off) == ef.table_holders.end() && ef.table_holders.size() < 16) ef.table_holders.push_back(b + off);
      }
    }
    if (ef.files.size() == before && (ef.tries <= 3 || ef.tries % 10 == 0)) {
      char h[48];
      if (holder >= 0) snprintf(h, sizeof(h), "at +0x%X of its object", static_cast<unsigned>(holder));
      else snprintf(h, sizeof(h), "not in its object");
      COMBO_LOG("script & boxes: " + chr + "'s object script file not found (try " + std::to_string(ef.tries) + ": " + std::to_string(objs.size()) + " script objects, " + std::to_string(named) + " called " + efn + (efn_nexus.empty() ? std::string() : " or " + efn_nexus) +
                ", the fighter's file " + h + ") [" + scriptObjectNames(objs) + "]");
    }
  }
  void wantEf(const std::string& chr, asw_entity* const ents[2], ScriptObjects* batch = nullptr) {
    if (chr.empty() || chr == "CMN" || !inFightChr(chr, ents)) return;
    EfFiles& ef = g_ef[chr];
    if (!ef.files.empty() || (ef.tries && GetTickCount64() - ef.last < (ef.tries < 10 ? 1500u : 10000u))) return;
    ScriptObjects local;
    findEf(chr, ents, batch ? *batch : local);
  }
  const uint8_t* efStart(const std::string& chr, const std::string& name) {
    auto it = g_ef.find(chr);
    if (it == g_ef.end()) return nullptr;
    for (const States& f : it->second.files) if (const uint8_t* p = stateStart(f, name)) return p;
    return nullptr;
  }
  void efStartsAgain() {
    for (auto& [c, ef] : g_ef)
      for (States& f : ef.files) {
        if (!f.buf || !f.code || f.starts.size() != f.names.size() || !readable(f.buf, 4 + f.names.size() * 36) || u32(f.buf) != f.names.size()) continue;
        for (size_t k = 0; k < f.names.size(); k++) f.starts[k] = f.code + u32(f.buf + 4 + k * 36 + 32);
      }
  }
  const uint8_t* moveStart(int side, const std::string& chr, const std::string& name);
  std::vector<const uint8_t*> copyStarts(const std::string& chr, const std::string& name);
  bool copyOff(const std::string& chr, const std::string& name);
  // An edit onto every loaded copy of the character's script (both sides' in a mirror: one file, or two), only where
  // the line is still the one edited and holds the game's value or ours
  bool inFight(const std::string& chr, asw_entity* const ents[2]) {
    if (chr == "CMN") return ents[0] || ents[1];
    for (int i = 0; i < 2; i++) if (ents[i] && sideChr(ents[i]) == chr) return true;
    return false;
  }
  bool inFightChr(const std::string& chr, asw_entity* const ents[2]) { return inFight(chr, ents); }
  bool swapHasCode(const std::string& chr, const std::string& state);
  bool swapCopyAt(const std::string& chr, const std::string& state, const States& f, const uint8_t* s);
  void applySEdit(const SKey& k, SEdit& ed, asw_entity* const ents[2]) {
    std::vector<uint8_t*> lines;
    const std::vector<const uint8_t*> copies = isShared(k.state) ? std::vector<const uint8_t*>() : copyStarts(k.chr, k.state);
    const bool swapped = swapHasCode(k.chr, k.state);
    const auto layout = [&](const States& f, const uint8_t* s) { return swapCopyAt(k.chr, k.state, f, s) == k.copy; };
    if (!copies.empty()) {
      if (inFight(k.chr, ents)) for (const uint8_t* s : copies) lines.push_back(const_cast<uint8_t*>(s) + k.offset);
    } else if (copyOff(k.chr, k.state) && (!swapped || k.copy)) {
    } else if (isObj(k.state)) {
      auto it = inFight(k.chr, ents) ? g_ef.find(k.chr) : g_ef.end();
      if (it != g_ef.end())
        for (const States& f : it->second.files)
          if (const uint8_t* s = stateStart(f, objName(k.state)); s && layout(f, s)) lines.push_back(const_cast<uint8_t*>(s) + k.offset);
    } else
      for (int i = 0; i < 2; i++) {
        if (!ents[i] || sideChr(ents[i]) != k.chr) continue;
        if (const uint8_t* s = stateStart(g_states[i], k.state); s && layout(g_states[i], s)) lines.push_back(const_cast<uint8_t*>(s) + k.offset);
      }
    for (uint8_t* line : lines) {
      uint8_t* p = line + k.field;
      if (!writable(line, 4) || !writable(p, ed.now.size()) || !sameLine(p, ed)) continue;
      if (std::memcmp(p, ed.orig.data(), ed.orig.size()) != 0 && std::memcmp(p, ed.now.data(), ed.now.size()) != 0) continue;
      std::memcpy(p, ed.now.data(), ed.now.size());
      if (std::find(ed.at.begin(), ed.at.end(), p) == ed.at.end()) ed.at.push_back(p);
    }
  }
  void putBackSEdit(SEdit& ed) {
    for (uint8_t* p : ed.at)
      if (writable(p, ed.now.size()) && sameLine(p, ed) && std::memcmp(p, ed.now.data(), ed.now.size()) == 0) std::memcpy(p, ed.orig.data(), ed.orig.size());
    ed.at.clear();
  }

  // ---- .bbs text back into script bytes: one instruction per line, "name: arg, arg", as argsOf writes them ----
  bool routineFormed(const std::vector<uint8_t>& c, std::string& err) { return ops::formed(ctx(), c, err); }
  bool codeWalks(const std::vector<uint8_t>& c) { return ops::walks(ctx(), c); }
  bool assemble(const std::string& text, const std::string& want, bool routine, std::vector<uint8_t>& out, std::string& err, std::vector<int>* lines = nullptr) {
    return ops::assemble(ctx(), text, want, routine, out, err, lines);
  }
  std::string shapeNote(const std::vector<uint8_t>& before, const std::vector<uint8_t>& after, const std::vector<int>* lines = nullptr) {
    const std::string w = ops::warning(ctx(), before, after, lines);
    return w.empty() ? std::string() : " " + w;
  }
  std::vector<std::string> moveFileNames(const std::filesystem::path& f) {
    std::vector<std::string> out;
    std::ifstream in(f);
    std::string l;
    static const std::pair<const char*, const char*> kKeys[] = {{"beginState", ""}, {"beginSubroutine", ""}, {"preSubroutineBegin", " (pre)"}, {"postSubroutineBegin", " (post)"}};
    while (std::getline(in, l)) {
      l = trim(l);
      const size_t colon = l.find(':');
      if (colon == std::string::npos) continue;
      const std::string head = trim(l.substr(0, colon));
      const char* suffix = nullptr;
      for (const auto& [k, suf] : kKeys) if (head == k) suffix = suf;
      if (!suffix) continue;
      const size_t a = l.find("s32'", colon);
      const size_t b = a == std::string::npos ? a : l.find('\'', a + 4);
      if (b == std::string::npos || b == a + 4) continue;
      const std::string n = l.substr(a + 4, b - a - 4) + suffix;
      if (std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
    }
    return out;
  }
  const std::vector<uint8_t>* g_ready_code = nullptr;
  std::string g_smsg;  // (a script request's result, shown on the window's status line)
  bool g_sclear = false;
  // ---- other battle versions of a move ----
  struct VerFile { std::string folder; std::vector<uint8_t> payload; };  // a version's script file (from its states table on)
  std::map<std::string, std::vector<VerFile>> g_ver_files;  // by character, read once per session when a move's versions are asked for
  std::string verLabel(const std::string& f) { return f.size() == 3 ? f.substr(0, 1) + "." + f.substr(1) : f; }  // "306" -> "3.06"
  const std::vector<VerFile>& verFiles(const std::string& chr, const std::string& base) {
    auto it = g_ver_files.find(base);
    if (it != g_ver_files.end()) return it->second;
    std::vector<VerFile> out;
    const ULONGLONG t0 = GetTickCount64();
    const std::wstring wchr(chr.begin(), chr.end());
    const std::wstring dir = L"../../../RED/Content/Chara/" + wchr + L"/Common/Data";
    std::vector<std::wstring> folders;
    pak_mount::listDirs(dir, folders);
    std::vector<std::string> names;
    for (const std::wstring& f : folders) {
      std::string n;
      for (wchar_t c : f.substr(f.find_last_of(L"/\\") + 1)) n += static_cast<char>(c);
      if (n.size() == 3 && std::all_of(n.begin(), n.end(), [](char c) { return c >= '0' && c <= '9'; })) names.push_back(n);
    }
    std::sort(names.begin(), names.end());
    for (const std::string& n : names) {
      std::vector<uint8_t> b;
      const std::wstring wn(n.begin(), n.end());
      if (!pak_mount::readFile(dir + L"/" + wn + L"/" + std::wstring(base.begin(), base.end()) + L"_" + wn + L".uexp", b) || b.size() < 0x40) continue;
      out.push_back({n, std::vector<uint8_t>(b.begin() + 0x34, b.end())});  // (the script starts 0x34 into the cooked file)
    }
    COMBO_LOG("script & boxes: " + base + ": " + std::to_string(out.size()) + " battle versions read (" + std::to_string(GetTickCount64() - t0) + " ms)");
    return g_ver_files[base] = std::move(out);
  }
  const std::vector<VerFile>& versionFiles(const std::string& chr) { return verFiles(chr, "BBS_" + chr); }
  // A state's lines in a script file (its table, then code): the bytes from beginState to endState, or empty
  std::vector<uint8_t> stateBytes(const std::vector<uint8_t>& f, const std::string& name) {
    if (f.size() < 4 || !bbscript::instruction_sizes) return {};
    const uint32_t count = *reinterpret_cast<const uint32_t*>(f.data());
    if (count == 0 || count > 8000 || 4 + static_cast<size_t>(count) * 36 > f.size()) return {};
    const size_t code = 4 + static_cast<size_t>(count) * 36;
    for (uint32_t k = 0; k < count; k++) {
      if (cstr(f.data() + 4 + k * 36, 32) != name) continue;
      size_t p = code + *reinterpret_cast<const uint32_t*>(f.data() + 4 + k * 36 + 32);
      const size_t from = p;
      while (p + 4 <= f.size() && p - from < kMaxCode) {
        const int op = *reinterpret_cast<const int32_t*>(f.data() + p);
        if (op < 0 || op >= static_cast<int>(bbscript::opcode::MAX)) return {};
        const int size = bbscript::instruction_sizes[op];
        if (size < 4 || p + size > f.size()) return {};
        p += size;
        if (op == 1) return std::vector<uint8_t>(f.begin() + from, f.begin() + p);
      }
      return {};
    }
    return {};
  }
  // A move loaded from another version: its lines in memory of ours, the state table entry pointed there
  struct Swap {
    std::string folder;
    std::vector<uint8_t> code;
    struct At { uint32_t* entry; uint32_t orig, ours; uint64_t ptr = 0; };  // (ptr: a copy entry's +8 pointer, checked before putting back)
    std::vector<At> at;
    std::string no;
    std::vector<char> added;
    int ver = -1;
    bool held = false;
    bool near_wait = false;
    std::vector<uint8_t> view;
  };
  std::map<std::pair<std::string, std::string>, Swap> g_swaps;  // (chr, state)
  bool swapHasCode(const std::string& chr, const std::string& state) {
    const auto it = g_swaps.find({chr, state});
    return it != g_swaps.end() && !it->second.code.empty();
  }
  bool swapCopyAt(const std::string& chr, const std::string& state, const States& f, const uint8_t* s) {
    const auto it = g_swaps.find({chr, state});
    if (it == g_swaps.end() || it->second.code.empty() || !f.buf || !f.code || !s) return false;
    for (const auto& a : it->second.at) {
      const uint8_t* e = reinterpret_cast<const uint8_t*>(a.entry);
      if (a.ptr == 0 && e > f.buf && e < f.code && f.code + a.ours == s) return true;
    }
    return false;
  }
  bool startOnCopy(int side, const std::string& chr, const std::string& state, const uint8_t* start) {
    if (const auto w = g_swaps.find({chr, state}); start && w != g_swaps.end() && !w->second.view.empty() && w->second.view.data() == start) return true;
    if (isObj(state)) {
      const auto it = g_ef.find(chr);
      if (it != g_ef.end())
        for (const States& f : it->second.files) if (swapCopyAt(chr, state, f, start)) return true;
      return false;
    }
    return side >= 0 && side < 2 && swapCopyAt(chr, state, g_states[side], start);
  }
  int copyVer(const std::string& chr);
  std::string verWords(int v);
  bool copyHeld(const std::string& chr, const std::string& name, Swap& sw);
  std::string g_swap_no;
  std::map<const uint8_t*, std::vector<std::pair<uint8_t*, size_t>>> g_swap_mem;  // our blocks, by the script they're near (kept: a fighter may still run one)
  bool oursAt(const uint8_t* file, const uint8_t* p) {
    const auto mem = g_swap_mem.find(file);
    if (mem == g_swap_mem.end()) return false;
    for (const auto& [b, n] : mem->second) if (p >= b && p < b + n + 64) return true;
    return false;
  }
  struct NearArena { uint8_t* p; size_t size, used, committed; bool kept = false; };
  struct NearFound { uint8_t* p = nullptr; size_t size = 0; uintptr_t at = 0; bool failed = false; double ms = 0; };
  struct NearSearch { const uint8_t* code = nullptr; uintptr_t at = 0; size_t want = 0; bool going = false, failed = false, no_commit = false, said = false, none = false; double spent = 0, waited = 0; int steps = 0; std::future<NearFound> job; };
  std::vector<NearArena> g_near_arenas;
  std::map<const uint8_t*, NearSearch> g_near_search;
  std::vector<std::future<NearFound>> g_near_orphans;
  bool g_no_room = false;
  constexpr uintptr_t kNearGran = 0x10000;
  constexpr size_t kNearArena = 0x100000;
  constexpr uintptr_t kNearFrom = 0x1000000, kNearReach = 0x70000000, kNearFar = 0xF0000000;
  constexpr uintptr_t kKeptLowStep = 0x10000000, kKeptLow = 0x100000000, kKeptStep = 0x40000000, kKeptLast = 0x800000000;
  constexpr size_t kKeptLowSize = 0x1000000, kKeptSize = 0x4000000, kKeptLeast = 0x100000;
  const char* const kNoRoomNote = "No memory near the script in this fight: loaded moves are the game's own. Reload the fight.";
  const char* const kEfWait = "This fighter's object script hasn't been found in memory yet. It is looked for every few seconds, and putting one of its objects out (a projectile...) finds it at once; then this goes on by itself.";
  bool keepNearIn(uintptr_t from, uintptr_t to, size_t most) {
    uintptr_t best = 0, at = from;
    size_t best_size = 0;
    for (int n = 0; n < 8192 && at < to && best_size < most; n++) {
      MEMORY_BASIC_INFORMATION mbi{};
      if (!VirtualQuery(reinterpret_cast<void*>(at), &mbi, sizeof(mbi))) break;
      const uintptr_t re = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
      if (mbi.State == MEM_FREE) {
        const uintptr_t end = (std::min)(re, to);
        const size_t room = end > at ? (end - at) / kNearGran * kNearGran : 0;
        if (room > best_size) { best = at; best_size = (std::min)(room, most); }
      }
      at = re > at ? (re + kNearGran - 1) / kNearGran * kNearGran : at + kNearGran;
    }
    if (best_size < kKeptLeast) return false;
    void* p = VirtualAlloc(reinterpret_cast<void*>(best), best_size, MEM_RESERVE, PAGE_READWRITE);
    if (!p) return false;
    g_near_arenas.push_back({static_cast<uint8_t*>(p), best_size, 0, 0, true});
    return true;
  }
  void keepNearRoom() {
    int low = 0, high = 0;
    for (uintptr_t w = kKeptLowStep; w < kKeptLow; w += kKeptLowStep) low += keepNearIn(w, w + kKeptLowStep, kKeptLowSize);
    for (uintptr_t slot = kKeptLow; slot <= kKeptLast; slot += kKeptStep) high += keepNearIn(slot, slot + kKeptStep / 2, kKeptSize);
    size_t total = 0;
    for (const NearArena& a : g_near_arenas) total += a.size;
    uintptr_t bare = 0, bare_to = 0;
    for (uintptr_t x = 0; x < kKeptLast - 2 * kKeptStep; x += kNearFrom) {
      bool ok = false;
      for (const NearArena& a : g_near_arenas) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(a.p);
        if (p >= x + kNearFrom && p + a.size <= x + kNearFar) { ok = true; break; }
      }
      if (!ok) { bare += kNearFrom; bare_to = x + kNearFrom; }
    }
    COMBO_LOG("script & boxes: room kept for loaded moves: " + std::to_string(low) + " blocks below 4 GB, " + std::to_string(high) + " above, " + std::to_string(total >> 20) +
              " MB of address space; scripts with none in reach: " +
              (bare ? std::to_string(bare >> 20) + " MB of the first 30 GB, the last ending at " + std::to_string(bare_to >> 20) + " MB" : std::string("none in the first 30 GB")));
  }
  double nearMs() {
    static const double per = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1000.0 / static_cast<double>(f.QuadPart); }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) * per;
  }
  bool stepNear(NearSearch& s, double budget) {
    const double t0 = nearMs();
    const uintptr_t base = reinterpret_cast<uintptr_t>(s.code), end = base + kNearReach;
    if (!s.at) s.at = (base + kNearFrom + kNearGran - 1) / kNearGran * kNearGran;
    bool done = false;
    for (int n = 1; !done; n++) {
      MEMORY_BASIC_INFORMATION mbi{};
      if (s.at + s.want >= end || !VirtualQuery(reinterpret_cast<void*>(s.at), &mbi, sizeof(mbi))) { s.failed = true; done = true; break; }
      const uintptr_t re = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
      if (mbi.State == MEM_FREE && re >= s.at + s.want) {
        const size_t room = (std::min<uintptr_t>)(re, end) - s.at;
        size_t take = (std::max)(s.want, (std::min)(kNearArena, room / kNearGran * kNearGran));
        void* p = VirtualAlloc(reinterpret_cast<void*>(s.at), take, MEM_RESERVE, PAGE_READWRITE);
        if (!p && take != s.want) { take = s.want; p = VirtualAlloc(reinterpret_cast<void*>(s.at), take, MEM_RESERVE, PAGE_READWRITE); }
        if (p) {
          g_near_arenas.push_back({static_cast<uint8_t*>(p), take, 0, 0});
          s.at += take;
          done = true;
          break;
        }
        s.at += kNearGran;
      } else s.at = re > s.at ? (re + kNearGran - 1) / kNearGran * kNearGran : s.at + kNearGran;
      if ((n & 15) == 0 && nearMs() - t0 > budget) break;
    }
    s.spent += nearMs() - t0;
    s.steps++;
    if (!done) return false;
    s.going = false;
    char line[200];
    if (s.failed) snprintf(line, sizeof line, "script & boxes: no free memory within %llu MB above the script (%.1f ms over %d ticks)", static_cast<unsigned long long>(kNearReach >> 20), s.spent, s.steps);
    else snprintf(line, sizeof line, "script & boxes: room for loaded moves %llu MB above the script (%.1f ms over %d ticks)", static_cast<unsigned long long>((reinterpret_cast<uintptr_t>(g_near_arenas.back().p) - base) >> 20), s.spent, s.steps);
    COMBO_LOG(std::string(line));
    return true;
  }
  NearFound nearWorker(uintptr_t base, uintptr_t at, size_t want) {
    NearFound r;
    const double t0 = nearMs();
    const uintptr_t end = base + kNearReach;
    for (;;) {
      MEMORY_BASIC_INFORMATION mbi{};
      if (at + want >= end || !VirtualQuery(reinterpret_cast<void*>(at), &mbi, sizeof(mbi))) { r.failed = true; break; }
      const uintptr_t re = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
      if (mbi.State == MEM_FREE && re >= at + want) {
        const size_t room = (std::min<uintptr_t>)(re, end) - at;
        size_t take = (std::max)(want, (std::min)(kNearArena, room / kNearGran * kNearGran));
        void* p = VirtualAlloc(reinterpret_cast<void*>(at), take, MEM_RESERVE, PAGE_READWRITE);
        if (!p && take != want) { take = want; p = VirtualAlloc(reinterpret_cast<void*>(at), take, MEM_RESERVE, PAGE_READWRITE); }
        if (p) {
          r.p = static_cast<uint8_t*>(p);
          r.size = take;
          at += take;
          break;
        }
        at += kNearGran;
      } else at = re > at ? (re + kNearGran - 1) / kNearGran * kNearGran : at + kNearGran;
    }
    r.at = at;
    r.ms = nearMs() - t0;
    return r;
  }
  void startNear(NearSearch& s) {
    if (!s.at) s.at = (reinterpret_cast<uintptr_t>(s.code) + kNearFrom + kNearGran - 1) / kNearGran * kNearGran;
    try {
      s.job = std::async(std::launch::async, nearWorker, reinterpret_cast<uintptr_t>(s.code), s.at, s.want);
    } catch (...) {
      s.job = std::future<NearFound>();
      COMBO_LOG("script & boxes: the search for memory near the script couldn't start in the background: it runs on the game thread");
    }
  }
  void keepFound(const NearFound& f) {
    if (f.p) g_near_arenas.push_back({f.p, f.size, 0, 0});
  }
  uint8_t* takeNear(const uint8_t* buf, const uint8_t* code, size_t size, bool now) {
    size = (size + 15) & ~static_cast<size_t>(15);
    const size_t want = (size + kNearGran - 1) / kNearGran * kNearGran;
    const uint8_t* const lo = code + kNearFrom;
    for (int pass = 0; pass < 3; pass++) {
      NearSearch& s = g_near_search[buf];
      if (s.no_commit) break;
      const uint8_t* const hi = code + (s.failed ? kNearFar : kNearReach);
      for (NearArena& a : g_near_arenas) {
        if (a.p < lo || a.p + a.size > hi || a.size - a.used < size) continue;
        const size_t need = (std::min)(a.size, (a.used + size + kNearGran - 1) / kNearGran * kNearGran);
        if (need > a.committed) {
          if (!VirtualAlloc(a.p + a.committed, need - a.committed, MEM_COMMIT, PAGE_READWRITE)) {
            s.no_commit = true;
            g_no_room = true;
            COMBO_LOG("script & boxes: the system gave no memory for loaded moves: they stay the game's own until the fight is reloaded");
            return nullptr;
          }
          a.committed = need;
        }
        uint8_t* p = a.p + a.used;
        a.used += size;
        if ((a.kept || s.failed) && !s.said) {
          s.said = true;
          COMBO_LOG(std::string("script & boxes: loaded moves go in the room ") + (a.kept ? "kept at start, " : "found earlier, ") + std::to_string(static_cast<unsigned long long>(a.p - code) >> 20) + " MB above the script");
        }
        if (s.none) {
          s.none = false;
          g_no_room = false;
          for (const auto& [other, o] : g_near_search) if (o.none || o.no_commit) g_no_room = true;
        }
        return p;
      }
      if (s.failed && !s.none) {
        s.none = true;
        g_no_room = true;
        COMBO_LOG("script & boxes: no room within " + std::to_string(static_cast<unsigned long long>(kNearFar >> 20)) + " MB above the script either: loaded moves stay the game's own until the fight is reloaded");
      }
      if (pass == 2 || s.failed) break;
      const bool start = !s.going;
      if (start) {
        const uintptr_t at = s.at;
        if (s.job.valid()) g_near_orphans.push_back(std::move(s.job));
        s = NearSearch{};
        s.at = at;
        s.code = code;
        s.want = want;
        s.going = true;
        startNear(s);
      } else if (want > s.want && !s.job.valid()) s.want = want;
      if (s.job.valid()) break;
      if (!start && !now) break;
      const double budget = now ? 1500.0 - s.waited : 3.0;
      if (budget <= 0) break;
      const double before = s.spent;
      const bool ended = stepNear(s, budget);
      if (now) s.waited += s.spent - before;
      if (!ended) break;
    }
    return nullptr;
  }
  bool stepNearSearches() {
    for (auto it = g_near_orphans.begin(); it != g_near_orphans.end();) {
      if (it->wait_for(std::chrono::seconds(0)) != std::future_status::ready) { ++it; continue; }
      try { keepFound(it->get()); } catch (...) {}
      it = g_near_orphans.erase(it);
    }
    bool ended = false;
    double left = 3.0;
    for (auto& [buf, s] : g_near_search) {
      if (s.going && s.job.valid()) {
        if (s.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
        NearFound f;
        try { f = s.job.get(); } catch (...) { f = NearFound{}; f.failed = true; }
        if (f.at) s.at = f.at;
        s.spent += f.ms;
        s.steps++;
        keepFound(f);
        if (!f.p) s.failed = true;
        s.going = false;
        const uintptr_t base = reinterpret_cast<uintptr_t>(s.code);
        char line[200];
        if (s.failed) snprintf(line, sizeof line, "script & boxes: no free memory within %llu MB above the script (%.1f ms in the background)", static_cast<unsigned long long>(kNearReach >> 20), s.spent);
        else snprintf(line, sizeof line, "script & boxes: room for loaded moves %llu MB above the script (%.1f ms in the background)", static_cast<unsigned long long>((reinterpret_cast<uintptr_t>(f.p) - base) >> 20), s.spent);
        COMBO_LOG(std::string(line));
        ended = true;
        continue;
      }
      if (!s.going || left <= 0) continue;
      const double before = s.spent;
      if (stepNear(s, left)) ended = true;
      left -= s.spent - before;
    }
    return ended;
  }
  bool nearGoing() {
    for (const auto& [buf, s] : g_near_search)
      if (s.going) return true;
    return false;
  }
  const uint8_t* waitingCopy(const std::string& chr, const std::string& state) {
    if (isShared(state) || !nearGoing()) return nullptr;
    const auto it = g_swaps.find({chr, state});
    if (it == g_swaps.end()) return nullptr;
    Swap& sw = it->second;
    if (!sw.near_wait || sw.held || !sw.at.empty() || sw.code.size() < 40) return nullptr;
    if (sw.view.size() != sw.code.size()) sw.view = sw.code;
    else std::memcpy(sw.view.data(), sw.code.data(), sw.code.size());
    for (const auto& [k, ed] : g_sedits) {
      if (k.chr != chr || k.state != state || !k.copy || k.offset < 0 || k.field != ed.field || ed.field < 0 || ed.orig.empty() || ed.orig.size() != ed.now.size()) continue;
      const size_t line = static_cast<size_t>(k.offset), at = line + static_cast<size_t>(k.field);
      if (line + 4 > sw.view.size() || at + ed.now.size() > sw.view.size() || line + 4 + ed.sig.size() > sw.view.size() || line + 4 + ed.sig_alt.size() > sw.view.size()) continue;
      uint8_t* p = sw.view.data() + at;
      if (!sameLine(p, ed)) continue;
      if (std::memcmp(p, ed.orig.data(), ed.orig.size()) != 0 && std::memcmp(p, ed.now.data(), ed.now.size()) != 0) continue;
      std::memcpy(p, ed.now.data(), ed.now.size());
    }
    return sw.view.data();
  }
  // The game's own copies of a script file's move list (it starts moves from these, not from the file's table: a
  // version swap writes them too). Found by reading its writable memory through ReadProcessMemory (a page freed
  // meanwhile is a failed read, not a crash).
  struct TableCopy { uintptr_t base; size_t size; uint64_t ptr; };  // a run of the game's copy of the list: 24-byte entries, `ptr` 8 bytes after each start
  std::map<const uint8_t*, std::vector<TableCopy>> g_table_copies;  // (by script file, once its search is in)
  std::map<const uint8_t*, std::future<std::vector<TableCopy>>> g_table_scans;  // (by script file, while searching)
  std::vector<std::future<std::vector<TableCopy>>> g_scan_orphans;  // (searches no longer wanted: let finish, never waited on)
  struct ScanJob {
    std::vector<std::pair<uint32_t, int>> offs;  // (start, state), sorted; starts under 64 left out
    uint32_t count = 0;
    uintptr_t table = 0, other = 0;               // (both sides' own files: never a copy)
    std::vector<std::pair<uintptr_t, size_t>> own;  // the mod's own memory holding tables (the versions read from the paks)
    uintptr_t exe_lo = 0, exe_hi = 0;
    std::string what;
  };
  uintptr_t exeEnd() {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const uint8_t*>(dos) + dos->e_lfanew);
    return reinterpret_cast<uintptr_t>(dos) + nt->OptionalHeader.SizeOfImage;
  }
  // (worker) every run of memory shaped like the game's copy of the move list
  std::vector<TableCopy> scanWorker(ScanJob job) {
    std::vector<TableCopy> found;
    const ULONGLONG t0 = GetTickCount64();
    std::string list;
    unsigned long long taken = 0, left = 0;
    const double ws0 = perf::workingSetMb();
    try {
      std::vector<uint8_t> buf(1 << 20);
      std::vector<PSAPI_WORKING_SET_EX_INFORMATION> ws(buf.size() / 4096);
      auto own = [&](uintptr_t a, size_t n) {
        auto hit = [&](uintptr_t d, size_t m) { return a < d + m && d < a + n; };
        if (hit(reinterpret_cast<uintptr_t>(buf.data()), buf.size()) || hit(reinterpret_cast<uintptr_t>(job.offs.data()), job.offs.capacity() * sizeof(job.offs[0]))) return true;
        return false;  // (the script files and the versions read can't have the entry shape: never skipped for them)
      };
      if (job.offs.empty()) return found;
      const uint32_t lo = job.offs.front().first, hi = job.offs.back().first;
      auto idx = [&](uint32_t v) { auto it = std::lower_bound(job.offs.begin(), job.offs.end(), std::make_pair(v, -1)); return it != job.offs.end() && it->first == v ? it->second : -1; };
      int unique_starts = 0;
      for (size_t k = 0; k < job.offs.size(); k++) if (k == 0 || job.offs[k].first != job.offs[k - 1].first) unique_starts++;
      const int need = unique_starts * 9 / 10;
      if (unique_starts < 32) return found;  // (too few starts to tell a list from chance)
      const size_t step = buf.size() - (std::min)((static_cast<size_t>(job.count) * 24 + 16 + 4095) / 4096 * 4096, buf.size() / 2);
      MEMORY_BASIC_INFORMATION mbi{};
      for (uintptr_t a = 0x10000; a < 0x7FFFFFFF0000ull && VirtualQuery(reinterpret_cast<void*>(a), &mbi, sizeof(mbi)); a = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize) {
        if (mbi.State != MEM_COMMIT || mbi.Type != MEM_PRIVATE || (mbi.Protect & (PAGE_GUARD | PAGE_NOCACHE | PAGE_WRITECOMBINE)) || !(mbi.Protect & PAGE_READWRITE)) continue;
        const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress), end = base + mbi.RegionSize;
        for (uintptr_t at = base; at < end; at = at + buf.size() >= end ? end : at + step) {
          const size_t n = static_cast<size_t>((std::min)(static_cast<uintptr_t>(buf.size()), end - at));
          if (own(at, n)) continue;
          const size_t pages = (n + 4095) / 4096;
          for (size_t i = 0; i < pages; i++) { ws[i].VirtualAddress = reinterpret_cast<void*>(at + i * 4096); ws[i].VirtualAttributes.Flags = 0; }
          if (!QueryWorkingSetEx(GetCurrentProcess(), ws.data(), static_cast<DWORD>(pages * sizeof(ws[0])))) { left += n; continue; }
          SIZE_T got = 0;
          for (size_t i = 0; i < pages;) {
            size_t j = i;
            const bool in_ram = ws[i].VirtualAttributes.Valid != 0;
            while (j < pages && (ws[j].VirtualAttributes.Valid != 0) == in_ram) j++;
            const size_t from = i * 4096, len = (std::min)(j * 4096, n) - from;
            SIZE_T g = 0;
            if (in_ram && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(at + from), buf.data() + from, len, &g) && g == len) { got = n; taken += len; }
            else { std::memset(buf.data() + from, 0, len); if (!in_ram) left += len; }
            i = j;
          }
          if (!got) continue;
          // starts with a pointer into the exe 8 bytes after them (the entry shape), in the order they lie
          std::vector<std::pair<size_t, int>> hits;
          for (size_t k = 0; k + 16 <= got; k += 8) {
            const uint32_t v = *reinterpret_cast<const uint32_t*>(buf.data() + k);
            if (v < lo || v > hi) continue;
            const uint64_t q = *reinterpret_cast<const uint64_t*>(buf.data() + k + 8);
            if (q < job.exe_lo || q >= job.exe_hi) continue;
            const int st = idx(v);
            if (st >= 0) hits.push_back({k, st});
          }
          if (static_cast<int>(hits.size()) < need) continue;
          // runs of 24-byte steps sharing one pointer: each is a copy if it holds about every start
          std::sort(hits.begin(), hits.end());
          for (size_t h = 0; h < hits.size();) {
            const uint64_t ptr = *reinterpret_cast<const uint64_t*>(buf.data() + hits[h].first + 8);
            std::vector<char> seen(job.count, 0);
            int distinct = 0;
            size_t e = h, last = hits[h].first;
            for (size_t g = h; g < hits.size(); g++) {
              if ((hits[g].first - hits[h].first) % 24 != 0) continue;
              if (hits[g].first - last > 24 * 8) break;  // (a gap: the run is over)
              if (*reinterpret_cast<const uint64_t*>(buf.data() + hits[g].first + 8) != ptr) continue;
              if (!seen[hits[g].second]) { seen[hits[g].second] = 1; distinct++; }
              last = hits[g].first;
              e = g;
            }
            if (distinct >= need) {
              const uintptr_t from = at + hits[h].first;
              const size_t size = last + 16 - hits[h].first;
              bool again = false;
              for (TableCopy& f : found)
                if (f.ptr == ptr && from < f.base + f.size && f.base < from + size) {
                  const uintptr_t to = (std::max)(f.base + f.size, from + size);
                  f.base = (std::min)(f.base, from);
                  f.size = to - f.base;
                  again = true;
                }
              if (!again) {
                found.push_back({from, size, ptr});  // (to the last entry's pointer)
                char line[120];
                snprintf(line, sizeof line, " [%p, %llu bytes: %d starts]", reinterpret_cast<void*>(from), static_cast<unsigned long long>(size), distinct);
                list += line;
              }
              h = e + 1;
            } else h++;
          }
        }
      }
    } catch (...) { list += " (search failed)"; }
    COMBO_LOG("script & boxes: " + job.what + ": the game's copies of the move list (" + std::to_string(GetTickCount64() - t0) + " ms, in the background; " + std::to_string(taken >> 20) + " MB read, " +
              std::to_string(left >> 20) + " MB not in RAM left alone, working set " + std::to_string(static_cast<long long>(ws0)) + " -> " +
              std::to_string(static_cast<long long>(perf::workingSetMb())) + " MB):" + (list.empty() ? std::string(" none") : list));
    return found;
  }
  // How many of the table's starts (offset >= 64) a copy holds in its entry shape, each counted once
  int startsIn(const uint8_t* table, const uint8_t* p, size_t n, uint64_t ptr) {
    const uint32_t count = *reinterpret_cast<const uint32_t*>(table);
    std::map<const uint32_t*, uint32_t> was;
    for (const auto& [key, sw] : g_swaps)
      for (const auto& a : sw.at) if (a.ptr == 0) was[a.entry] = a.orig;
    std::vector<uint32_t> offs;
    std::map<uint32_t, uint32_t> ours;
    for (uint32_t k = 0; k < count; k++) {
      const uint32_t* e = reinterpret_cast<const uint32_t*>(table + 4 + k * 36 + 32);
      auto w = was.find(e);
      const uint32_t o = w != was.end() ? w->second : *e;
      if (o < 64) continue;
      offs.push_back(o);
      if (*e != o) ours[*e] = o;
    }
    std::sort(offs.begin(), offs.end());
    offs.erase(std::unique(offs.begin(), offs.end()), offs.end());
    std::vector<char> seen(offs.size());
    int no = 0;
    for (size_t q = 0; q + 16 <= n; q += 24) {
      uint32_t v = *reinterpret_cast<const uint32_t*>(p + q);
      if (*reinterpret_cast<const uint64_t*>(p + q + 8) != ptr) continue;
      auto mine = ours.find(v);
      if (mine != ours.end()) v = mine->second;
      auto it = std::lower_bound(offs.begin(), offs.end(), v);
      if (it != offs.end() && *it == v && !seen[it - offs.begin()]) { seen[it - offs.begin()] = 1; no++; }
    }
    return static_cast<int>(offs.empty() ? 0 : no * static_cast<int64_t>(count) / static_cast<int64_t>(offs.size()));
  }
  void startScan(const States& st, const uint8_t* other, const std::string& chr) {  // (game thread: what the search needs, copied)
    if (g_table_copies.count(st.buf) || g_table_scans.count(st.buf)) return;
    ScanJob job;
    job.count = *reinterpret_cast<const uint32_t*>(st.buf);
    std::map<const uint32_t*, uint32_t> was;
    for (const auto& [key, sw] : g_swaps)
      for (const auto& a : sw.at) if (a.ptr == 0) was[a.entry] = a.orig;
    for (uint32_t k = 0; k < job.count; k++) {
      const uint32_t* e = reinterpret_cast<const uint32_t*>(st.buf + 4 + k * 36 + 32);
      const auto w = was.find(e);
      const uint32_t o = w != was.end() ? w->second : *e;
      if (o >= 64) job.offs.push_back({o, static_cast<int>(k)});
    }
    std::sort(job.offs.begin(), job.offs.end());
    job.table = reinterpret_cast<uintptr_t>(st.buf);
    job.other = reinterpret_cast<uintptr_t>(other);
    for (const auto& [c, files] : g_ver_files)
      for (const VerFile& f : files) job.own.push_back({reinterpret_cast<uintptr_t>(f.payload.data()), f.payload.size()});
    job.exe_lo = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    job.exe_hi = exeEnd();
    job.what = chr;
    try { g_table_scans[st.buf] = std::async(std::launch::async, scanWorker, std::move(job)); }
    catch (...) { COMBO_LOG("script & boxes: the move list search couldn't start"); }
  }
  // A swapped state's start, in every copy of the list now known: where a copy holds `orig` in its entry shape
  void patchCopies(const uint8_t* buf, Swap& sw, uint32_t orig, uint32_t ours, const std::string& state) {
    auto cp = g_table_copies.find(buf);
    if (cp == g_table_copies.end()) return;
    const uint32_t count = *reinterpret_cast<const uint32_t*>(buf);
    int sharing = 0;  // (another move starting at the same place: its copy entry looks the same, so none is written)
    std::map<const uint32_t*, uint32_t> was;  // (swapped table entries: their original starts)
    for (const auto& [key, other] : g_swaps)
      for (const auto& a : other.at) if (a.ptr == 0) was[a.entry] = a.orig;
    for (uint32_t k = 0; k < count; k++) {  // (each entry's original start: a swapped one holds ours, its record the game's)
      const uint32_t* e = reinterpret_cast<const uint32_t*>(buf + 4 + k * 36 + 32);
      auto w = was.find(e);
      if ((w != was.end() ? w->second : *e) == orig) sharing++;
    }
    if (sharing > 1) { COMBO_LOG("script & boxes: " + state + " starts where another move does: only its table entry is changed"); return; }
    for (const TableCopy& tc : cp->second) {
      std::vector<uint8_t> tmp(tc.size);
      SIZE_T got = 0;
      if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(tc.base), tmp.data(), tc.size, &got)) continue;
      if (startsIn(buf, tmp.data(), got, tc.ptr) < static_cast<int>(count) * 9 / 10) {  // (not the list any more: never written)
        COMBO_LOG("script & boxes: a copy of the move list isn't there any more: left alone");
        continue;
      }
      for (size_t q = 0; q + 16 <= got; q += 24) {
        if (*reinterpret_cast<const uint32_t*>(tmp.data() + q) != orig || *reinterpret_cast<const uint64_t*>(tmp.data() + q + 8) != tc.ptr) continue;
        uint32_t* c = reinterpret_cast<uint32_t*>(tc.base + q);
        bool known = false;
        for (const auto& a : sw.at) if (a.entry == c) known = true;
        if (known || !writable(c, 4) || *c != orig) continue;
        sw.at.push_back({c, orig, ours, tc.ptr});
        *c = ours;
        COMBO_LOG("script & boxes: " + state + ": the game's copy of the move list points at it too");
      }
    }
  }
  bool swapIn(const States& st, const std::string& name, const std::string& state, Swap& sw, bool now, const uint8_t* other, const std::string& what) {
    if (!st.buf) return false;
    const uint32_t count = *reinterpret_cast<const uint32_t*>(st.buf);
    const uint8_t* code = st.buf + 4 + static_cast<size_t>(count) * 36;
    for (uint32_t k = 0; k < count && k < st.names.size(); k++) {
      if (st.names[k] != name) continue;
      uint32_t* entry = reinterpret_cast<uint32_t*>(const_cast<uint8_t*>(st.buf) + 4 + k * 36 + 32);
      if (!writable(entry, 4)) { sw.no = "its entry in the script's state table can't be written."; return true; }
      bool known = false;
      for (const auto& a : sw.at) if (a.entry == entry) known = true;
      if (known) return true;  // (both sides on one file: once)
      auto& mem = g_swap_mem[st.buf];
      {  // (a table still pointing into one of our blocks isn't the game's: never recorded as its original)
        const uint8_t* now_at = code + *entry;
        bool ours_now = false;
        for (auto& [p, n] : mem) if (now_at >= p && now_at < p + n) ours_now = true;
        if (ours_now) {
          COMBO_LOG("script & boxes: " + state + " still points at a loaded copy: not changed (reload the fight)");
          sw.no = "the script still points at a copy loaded earlier. Reload the fight.";
          return true;
        }
      }
      uint8_t* block = nullptr;
      for (auto& [p, n] : mem) if (n >= sw.code.size() && std::memcmp(p, sw.code.data(), sw.code.size()) == 0) block = p;  // (this one's, from before)
      if (!block) {
        block = takeNear(st.buf, code, sw.code.size() + 64, now);  // (padded: nothing reads past the end into another block)
        if (!block) {
          sw.no = g_no_room ? kNoRoomNote : "memory near the script is still being looked for.";
          if (const auto ns = g_near_search.find(st.buf); ns != g_near_search.end() && ns->second.going) sw.near_wait = true;
          return true;
        }
        std::memcpy(block, sw.code.data(), sw.code.size());
        mem.push_back({block, sw.code.size()});
      }
      const uint32_t orig = *entry, ours = static_cast<uint32_t>(block - code);
      sw.at.push_back({entry, orig, ours});
      *entry = ours;
      sw.no.clear();
      if (orig < 64) {  // (a move at the very start of the file: its start is too common a number to look for)
        COMBO_LOG("script & boxes: " + state + " starts at the very start of the file: only its table entry is changed");
        return true;
      }
      if (g_table_copies.count(st.buf)) patchCopies(st.buf, sw, orig, ours, state);  // (else once the background search is in)
      else startScan(st, other, what);
      return true;
    }
    return false;
  }
  void applySwap(const std::string& chr, const std::string& state, Swap& sw, asw_entity* const ents[2], bool now = false) {
    sw.near_wait = false;
    if (sw.at.empty() && inFight(chr, ents) && copyHeld(chr, state, sw)) return;
    if (isObj(state)) {
      if (!inFight(chr, ents)) return;
      auto it = g_ef.find(chr);
      if (it == g_ef.end() || it->second.files.empty()) { if (sw.at.empty()) sw.no = kEfWait; return; }
      const size_t before = sw.at.size();
      bool named = false;
      for (const States& f : it->second.files) named = swapIn(f, objName(state), state, sw, now, nullptr, chr + "'s object script") || named;
      if (!named && sw.at.empty()) sw.no = "no state called " + objName(state) + " in " + chr + "'s object script.";
      if (sw.at.size() != before) efStartsAgain();
      return;
    }
    for (int i = 0; i < 2; i++) {
      if (!ents[i] || sideChr(ents[i]) != chr) continue;
      swapIn(g_states[i], state, state, sw, now, g_states[1 - i].buf != g_states[i].buf ? g_states[1 - i].buf : nullptr, chr);
    }
  }
  // (game thread, each tick) a background search that's in: its copies kept, and every swap on that file written into them
  void pollScans(asw_entity* const ents[2]) {
    for (auto it = g_scan_orphans.begin(); it != g_scan_orphans.end();)
      it = it->wait_for(std::chrono::seconds(0)) == std::future_status::ready ? g_scan_orphans.erase(it) : std::next(it);
    for (auto it = g_table_scans.begin(); it != g_table_scans.end();) {
      if (it->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { ++it; continue; }
      const uint8_t* buf = it->first;
      std::vector<TableCopy> copies;
      try { copies = it->second.get(); } catch (...) {}
      it = g_table_scans.erase(it);
      bool loaded = false;  // (the fighters' scripts now: g_states may be cleared for a moment by a version or reset)
      for (int i = 0; i < 2; i++)
        if (ents[i] && ents[i]->bbs_file && readable(ents[i]->bbs_file, 8) && *reinterpret_cast<const uint8_t* const*>(ents[i]->bbs_file) == buf) loaded = true;
      for (const auto& [c, ef] : g_ef)
        for (const States& f : ef.files) if (f.buf == buf && inFight(c, ents)) loaded = true;
      if (!loaded) continue;  // (that file isn't loaded any more)
      if (copies.empty()) continue;  // (none found: the next swap searches again)
      g_table_copies[buf] = std::move(copies);
      const uint32_t count = *reinterpret_cast<const uint32_t*>(buf);
      const uint8_t* table_end = buf + 4 + static_cast<size_t>(count) * 36;
      for (auto& [key, sw] : g_swaps) {
        const std::vector<Swap::At> entries = sw.at;  // (the table entries on this file: their copies now)
        for (const auto& a : entries)
          if (reinterpret_cast<const uint8_t*>(a.entry) >= buf && reinterpret_cast<const uint8_t*>(a.entry) < table_end && a.orig >= 64)
            patchCopies(buf, sw, a.orig, a.ours, key.second);
      }
    }
  }
  void dropScans() {  // (a new fight's files, or out of training: searches still running aren't waited on)
    for (auto& [b, f] : g_table_scans) g_scan_orphans.push_back(std::move(f));
    g_table_scans.clear();
    g_table_copies.clear();
  }
  void putBackSwap(Swap& sw) {
    bool back = false;
    for (const auto& a : sw.at) {
      if (a.ptr && !(readable(reinterpret_cast<const uint8_t*>(a.entry) + 8, 8) && *reinterpret_cast<const uint64_t*>(reinterpret_cast<const uint8_t*>(a.entry) + 8) == a.ptr)) continue;  // (not the list any more)
      if (writable(a.entry, 4) && *a.entry == a.ours) { *a.entry = a.orig; back = true; }
    }
    sw.at.clear();
    if (back && !g_ef.empty()) efStartsAgain();
  }

  bool replaceable(int op, bool as_new) {
    if (op < 0 || op >= static_cast<int>(bbscript::opcode::MAX) || !bbscript::instruction_sizes || op == 2) return false;
    auto it = g_db.instr.find(op);
    if (it == g_db.instr.end() || it->second.block != 0) return false;
    const std::string& n = it->second.name;
    for (const char* p : {"if", "else", "end", "begin", "upon", "label", "goto", "jumpTo", "callSubroutine"}) if (n.rfind(p, 0) == 0) return false;
    if (as_new) for (const ArgDef& a : it->second.args) if (a.kind == Arg::String16 || a.kind == Arg::String32) return false;
    return true;
  }
  struct Pending {
    SReq req;
    std::string head;
    bool line = false, on_copy = false, had = false, fresh = true;
    Swap was;
    std::vector<std::pair<SKey, SEdit>> dropped;
    std::vector<uint8_t> code;
    std::vector<SKey> after;
    int more = 0;
  };
  std::map<std::pair<std::string, std::string>, Pending> g_pending;
  struct PutReq { const SReq* req = nullptr; std::string head; bool line = false, on_copy = false; };
  bool putSwap(int side, const std::string& chr, const std::string& state, Swap sw, asw_entity* const ents[2], const std::string& from, const PutReq& pr = PutReq{}) {
    std::vector<std::pair<SKey, SEdit>> dropped;
    for (auto it = g_sedits.begin(); it != g_sedits.end();) {
      if (it->first.chr == chr && it->first.state == state) { putBackSEdit(it->second); dropped.push_back(*it); it = g_sedits.erase(it); }
      else ++it;
    }
    Swap was;
    bool had = false;
    auto old = g_swaps.find({chr, state});
    if (old != g_swaps.end()) { putBackSwap(old->second); was = std::move(old->second); had = true; g_swaps.erase(old); }
    const auto pend = g_pending.find({chr, state});
    bool pend_now = false;
    for (int i = 0; i < 2; i++)  // (read again if an earlier request in this batch cleared them)
      if (ents[i] && !g_states[i].buf) readStates(ents[i], g_states[i]);
    bool ok = true;
    if (!sw.folder.empty()) {
      auto& at = g_swaps[{chr, state}] = std::move(sw);
      applySwap(chr, state, at, ents, true);
      g_swap_no = at.no;
      COMBO_LOG("script & boxes: " + chr + " " + state + ": loaded from " + from + " (" + std::to_string(at.code.size()) + " bytes, " + std::to_string(at.at.size()) + " table entries pointed at it)");
      const bool no_ef = isObj(state) && at.at.empty() && (g_ef.find(chr) == g_ef.end() || g_ef[chr].files.empty());
      const bool waiting = at.at.empty() && (nearGoing() || no_ef);
      if (waiting) COMBO_LOG("script & boxes: " + chr + " " + state + (no_ef ? ": goes on once the object script is found (one of its objects out)" : ": goes on once memory near the script is found"));
      ok = !at.at.empty() || waiting;
      if (waiting && !no_ef && at.near_wait && (pr.req || pend != g_pending.end())) {
        pend_now = true;
        if (pend != g_pending.end()) {
          pend->second.code = at.code;
          pend->second.more++;
          pend->second.fresh = true;
        } else {
          Pending& p = g_pending[{chr, state}];
          p.req = *pr.req;
          p.head = pr.head;
          p.line = pr.line;
          p.on_copy = pr.on_copy;
          p.had = had;
          p.was = std::move(was);
          p.dropped = dropped;
          p.code = at.code;
        }
      }
      if (!ok) {
        g_swaps.erase({chr, state});
        if (had) {
          auto& back = g_swaps[{chr, state}] = std::move(was);
          applySwap(chr, state, back, ents, true);
          const bool kept = back.at.empty() && back.held;
          const bool again = !back.at.empty() || kept;
          if (!again) g_swaps.erase({chr, state});
          if (kept)
            for (auto& [dk, ded] : dropped) {
              ded.at.clear();
              auto in = g_sedits.emplace(dk, std::move(ded)).first;
              applySEdit(in->first, in->second, ents);
            }
          COMBO_LOG("script & boxes: " + chr + " " + state + (kept ? ": the copy loaded before is kept with its value edits (it isn't on in this fight)"
                                                                     : again ? ": the script loaded before is back in place" : ": the script loaded before couldn't be put back, the move is the game's own"));
        }
      }
    } else COMBO_LOG("script & boxes: " + chr + " " + state + ": back to today's version");
    if (!pend_now) g_pending.erase({chr, state});
    g_sel_cache[side] = Sel{};
    g_states[0] = States{};  // (the moves' starts read again: the table points elsewhere now)
    g_states[1] = States{};
    return ok;
  }
  std::vector<uint8_t> unitBytes(const uint8_t* p) {
    std::vector<uint8_t> out;
    if (!bbscript::instruction_sizes || !readable(p, 4)) return out;
    const int end_op = i32(p) == 0 ? 1 : 16;
    while (out.size() < kMaxCode && readable(p, 4)) {
      const int op = i32(p);
      if (op < 0 || op >= static_cast<int>(bbscript::opcode::MAX)) return {};
      const int size = bbscript::instruction_sizes[op];
      if (size < 4 || !readable(p, static_cast<size_t>(size))) return {};
      out.insert(out.end(), p, p + size);
      p += size;
      if (op == end_op) return out;
    }
    return {};
  }
  bool unitBytesLong(const uint8_t* p) {
    if (!bbscript::instruction_sizes) return false;
    size_t n = 0;
    while (n < kMaxCode && readable(p + n, 4)) {
      const int op = i32(p + n);
      if (op < 0 || op >= static_cast<int>(bbscript::opcode::MAX) || bbscript::instruction_sizes[op] < 4) return false;
      if (op == 1 || op == 16) return false;
      n += static_cast<size_t>(bbscript::instruction_sizes[op]);
    }
    return n >= kMaxCode;
  }
  bool lineStartAt(const uint8_t* start, int offset) {
    if (!start || offset < 0 || !bbscript::instruction_sizes) return false;
    const uint8_t* want = start + offset;
    const uint8_t* p = start;
    while (p <= want && static_cast<size_t>(p - start) < kMaxCode && readable(p, 4)) {
      if (p == want) return true;
      const int op = i32(p);
      if (op < 0 || op >= static_cast<int>(bbscript::opcode::MAX) || op == 1 || op == 16) return false;
      const int size = bbscript::instruction_sizes[op];
      if (size < 4) return false;
      p += size;
    }
    return false;
  }

  constexpr size_t kCommonScript = 0x8A8;
  using RKey = std::pair<std::string, std::string>;
  struct RPlace { const uint8_t* holder = nullptr; const uint8_t* file = nullptr; const uint8_t* table = nullptr; const uint8_t* arr = nullptr; const uint8_t* code = nullptr; int n = 0; };
  struct RSwap {
    Swap sw;
    std::vector<RPlace> places;
    int tries = 0;
    bool dead = false;
    std::string note;
  };
  std::map<RKey, RSwap> g_rswaps;
  std::map<std::string, RSwap> g_risc_rswaps;
  const uint8_t* g_risc_file = nullptr;
  std::map<std::string, std::vector<uint8_t>> g_common_ver;
  std::vector<uint8_t> routineBytes(const std::vector<uint8_t>& f, const std::string& name) {
    if (f.size() < 4 || !bbscript::instruction_sizes) return {};
    int want_op = 15;
    const std::string base = ops::baseName(name, want_op);
    const uint32_t count = u32(f.data());
    if (count == 0 || count > 8000 || 4 + static_cast<size_t>(count) * 36 > f.size()) return {};
    size_t p = 4 + static_cast<size_t>(count) * 36, from = 0;
    bool in = false;
    for (int n = 0; n < 4000000 && p + 4 <= f.size(); n++) {
      const int op = i32(f.data() + p);
      if (op < 0 || op >= static_cast<int>(bbscript::opcode::MAX)) return {};
      const int size = bbscript::instruction_sizes[op];
      if (size < 4 || size % 4 || p + static_cast<size_t>(size) > f.size()) return {};
      if (in && (op == 0 || op == 1 || ops::unitBegin(op))) return {};
      if (!in && op == want_op && size >= 36 && cstr(f.data() + p + 4, 32) == base) { in = true; from = p; }
      p += static_cast<size_t>(size);
      if (in && op == 16) return std::vector<uint8_t>(f.begin() + from, f.begin() + p);
    }
    return {};
  }
  const std::vector<uint8_t>& commonVersion(const std::string& folder) {
    const auto it = g_common_ver.find(folder);
    if (it != g_common_ver.end()) return it->second;
    std::vector<uint8_t> b;
    const std::wstring wn(folder.begin(), folder.end());
    if (!pak_mount::readFile(L"../../../RED/Content/Chara/CMN/Common/Data/" + wn + L"/BBS_CMNEF_" + wn + L".uexp", b) || b.size() < 0x40) b.clear();
    else b.erase(b.begin(), b.begin() + 0x34);
    return g_common_ver[folder] = std::move(b);
  }
  const std::vector<uint8_t>* versionPayload(const std::string& file, const std::string& name, const std::string& folder) {
    if (file == "CMN") { const std::vector<uint8_t>& f = commonVersion(folder); return f.empty() ? nullptr : &f; }
    for (const VerFile& v : verFiles(file, "BBS_" + file + (isObj(name) ? "EF" : ""))) if (v.folder == folder) return &v.payload;
    return nullptr;
  }
  std::string loadRoutine(const std::string& file, const std::string& name, const std::string& folder, std::vector<uint8_t>& code) {
    if (folder.size() != 3 || !std::all_of(folder.begin(), folder.end(), [](char c) { return c >= '0' && c <= '9'; })) return "no version " + folder;
    const std::string plain = objName(name);
    if (plain.empty() || plain.size() > 40) return "no routine of that name";
    const std::vector<uint8_t>* f = versionPayload(file, name, folder);
    if (!f) return "version " + verLabel(folder) + " of the script couldn't be read";
    code = routineBytes(*f, plain);
    if (code.empty()) return "version " + verLabel(folder) + " has no routine " + plain + " that fits today's instructions";
    return {};
  }
  struct CommonNow { const uint8_t* file = nullptr; const uint8_t* code = nullptr; const uint8_t* table = nullptr; const uint8_t* arr = nullptr; int n = 0; };
  bool holderNow(const uint8_t* holder, CommonNow& c, std::string& why) {
    if (!holder || !readable(holder, 0x38)) { why = "the script isn't there"; return false; }
    c.file = *reinterpret_cast<const uint8_t* const*>(holder);
    c.code = *reinterpret_cast<const uint8_t* const*>(holder + 8);
    c.table = *reinterpret_cast<const uint8_t* const*>(holder + 0x30);
    if (!quickScript(c.file)) { why = "the script isn't loaded"; return false; }
    if (c.code != c.file + 4 + static_cast<size_t>(u32(c.file)) * 36) { why = "the script isn't laid out as expected"; return false; }
    if (!c.table || !readable(c.table, 0x18)) { why = "the script's routine table isn't there"; return false; }
    c.arr = *reinterpret_cast<const uint8_t* const*>(c.table + 8);
    c.n = i32(c.table + 0x10);
    if (c.n <= 0 || c.n > 20000 || !c.arr || !readable(c.arr, static_cast<size_t>(c.n) * 24)) { why = "the script's routine table isn't laid out as expected"; return false; }
    return true;
  }
  bool commonNow(const asw_engine* engine, CommonNow& c, std::string& why) {
    if (!engine) { why = "no fight"; return false; }
    if (!holderNow(reinterpret_cast<const uint8_t*>(engine) + kCommonScript, c, why)) { why = "the common script: " + why; return false; }
    return true;
  }
  void wantCommonEf(const asw_engine* engine) {
    CommonNow c;
    std::string why;
    if (!commonNow(engine, c, why) || !c.file) return;
    EfFiles& ef = g_ef["CMN"];
    if (!ef.files.empty() && ef.files.front().buf == c.file) return;
    States st;
    readStatesAt(c.file, st);
    if (st.names.empty()) return;
    if (!ef.files.empty()) {
      for (auto& [k, sw] : g_swaps) if (k.first == "CMN") putBackSwap(sw);
      for (auto& [k, ed] : g_sedits) if (k.chr == "CMN") putBackSEdit(ed);
    }
    char at[32];
    snprintf(at, sizeof(at), "%p", static_cast<const void*>(c.file));
    COMBO_LOG("script & boxes: the common script at " + std::string(at) + " has " + std::to_string(st.names.size()) + " shared object states");
    ef.files.clear();
    ef.files.push_back(std::move(st));
    g_ef_added = true;
  }
  bool placeLive(const RPlace& p, const Swap::At& a) {
    if (!p.table || !p.arr || p.n <= 0 || !readable(p.table, 0x18)) return false;
    if (*reinterpret_cast<const uint8_t* const*>(p.table + 8) != p.arr || i32(p.table + 0x10) != p.n) return false;
    const uint8_t* e = reinterpret_cast<const uint8_t*>(a.entry);
    return e >= p.arr && e + 4 <= p.arr + static_cast<size_t>(p.n) * 24 && readable(e, 4);
  }
  bool rswapLive(const RSwap& r) {
    for (size_t i = 0; i < r.sw.at.size() && i < r.places.size(); i++)
      if (placeLive(r.places[i], r.sw.at[i]) && *r.sw.at[i].entry == r.sw.at[i].ours) return true;
    return false;
  }
  struct SharedCache { const uint8_t* file = nullptr; const uint8_t* table = nullptr; const uint8_t* arr = nullptr; int n = 0; std::map<std::string, const uint8_t*> starts; };
  SharedCache g_shared;
  const std::map<std::string, const uint8_t*>& sharedRoutines(const asw_engine* engine) {
    static const std::map<std::string, const uint8_t*> none;
    CommonNow c;
    std::string why;
    if (!commonNow(engine, c, why)) return none;
    if (g_shared.file != c.file || g_shared.table != c.table || g_shared.arr != c.arr || g_shared.n != c.n) {
      g_shared.file = c.file;
      g_shared.table = c.table;
      g_shared.arr = c.arr;
      g_shared.n = c.n;
      g_shared.starts.clear();
      walkCode(c.code, [&](const uint8_t* q, int op, int size) {
        if (op == 15 && size >= 36) g_shared.starts.emplace(cstr(q + 4, 32), q);
        return true;
      });
      COMBO_LOG("script & boxes: the common script has " + std::to_string(g_shared.starts.size()) + " shared routines");
    }
    return g_shared.starts;
  }
  std::vector<const uint8_t*> loadedStarts(const RSwap& r) {
    std::vector<const uint8_t*> out;
    for (size_t i = 0; i < r.sw.at.size() && i < r.places.size(); i++) {
      const Swap::At& a = r.sw.at[i];
      if (!placeLive(r.places[i], a) || *a.entry != a.ours || !r.places[i].code) continue;
      const uint8_t* p = r.places[i].code + a.ours;
      if (readable(p - 36, 40) && !ops::unitBegin(i32(p)) && ops::unitBegin(i32(p - 36))) p -= 36;
      if (readable(p, 40) && ops::unitBegin(i32(p)) && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
    }
    return out;
  }
  const uint8_t* loadedRoutineStart(const RSwap& r) {
    const std::vector<const uint8_t*> s = loadedStarts(r);
    return s.empty() ? nullptr : s.front();
  }
  const uint8_t* sharedStart(const std::string& name) {
    const asw_engine* engine = asw_engine::get();
    const auto& all = sharedRoutines(engine);
    const auto it = all.find(name);
    if (it == all.end()) return nullptr;
    if (const auto r = g_rswaps.find({"CMN", name}); r != g_rswaps.end())
      if (const uint8_t* p = loadedRoutineStart(r->second)) return p;
    if (const auto r = g_risc_rswaps.find(name); r != g_risc_rswaps.end())
      if (const uint8_t* p = loadedRoutineStart(r->second)) return p;
    return it->second;
  }
  bool efFile(const std::string& chr, const uint8_t* file) {
    const auto it = g_ef.find(chr);
    if (it == g_ef.end()) return false;
    for (const States& f : it->second.files) if (f.buf == file) return true;
    return false;
  }
  std::vector<const uint8_t*> routineHolders(const RKey& k, asw_entity* const ents[2], const asw_engine* engine) {
    std::vector<const uint8_t*> out;
    auto add = [&](const void* h) {
      const uint8_t* p = static_cast<const uint8_t*>(h);
      if (p && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
    };
    if (k.first == "CMN") {
      if (engine) add(reinterpret_cast<const uint8_t*>(engine) + kCommonScript);
      return out;
    }
    if (isObj(k.second)) {
      const auto it = g_ef.find(k.first);
      if (it == g_ef.end() || !inFight(k.first, ents)) return out;
      for (const void* h : it->second.table_holders) add(h);
      for (const void* h : it->second.holders) add(h);
      return out;
    }
    for (int i = 0; i < 2; i++) if (ents[i] && sideChr(ents[i]) == k.first) add(ents[i]->bbs_file);
    return out;
  }
  std::map<std::pair<const uint8_t*, uint32_t>, size_t> g_code_len;
  struct Stuck { RPlace place; Swap::At at; };
  std::vector<Stuck> g_stuck;
  bool repoint(RPlace& p, Swap::At& a) {
    CommonNow c;
    std::string why;
    if (!p.holder || !holderNow(p.holder, c, why) || c.file != p.file) return false;
    std::vector<int> hits;
    for (int j = 0; j < c.n && hits.size() < 2; j++)
      if (u32(c.arr + static_cast<size_t>(j) * 24 + 0x10) == a.ours) hits.push_back(j);
    if (hits.size() != 1) return false;
    p.table = c.table;
    p.arr = c.arr;
    p.n = c.n;
    p.code = c.code;
    a.entry = reinterpret_cast<uint32_t*>(const_cast<uint8_t*>(c.arr) + static_cast<size_t>(hits[0]) * 24 + 0x10);
    return true;
  }
  void retryStuck() {
    for (auto it = g_stuck.begin(); it != g_stuck.end();) {
      const bool live = placeLive(it->place, it->at) && *it->at.entry == it->at.ours;
      if (live && !writable(it->at.entry, 4)) { ++it; continue; }
      if (live) *it->at.entry = it->at.orig;
      it = g_stuck.erase(it);
    }
  }
  std::vector<uint32_t> oursOn(const uint8_t* arr) {
    std::vector<uint32_t> out;
    auto add = [&](const RSwap& r) {
      for (size_t i = 0; i < r.sw.at.size() && i < r.places.size(); i++)
        if (r.places[i].arr == arr) out.push_back(r.sw.at[i].ours);
    };
    for (const auto& kv : g_rswaps) add(kv.second);
    for (const auto& kv : g_risc_rswaps) add(kv.second);
    return out;
  }
  std::string tableMismatch(const CommonNow& c) {
    const std::pair<const uint8_t*, uint32_t> key{c.file, u32(c.file)};
    auto len = g_code_len.find(key);
    if (len == g_code_len.end()) {
      size_t n = 0;
      walkCode(c.code, [&](const uint8_t* q, int, int size) { n = static_cast<size_t>(q - c.code) + static_cast<size_t>(size); return true; });
      len = g_code_len.emplace(key, n).first;
    }
    const std::vector<uint32_t> ours = oursOn(c.arr);
    for (int j = 0; j < c.n; j++) {
      const uint32_t v = u32(c.arr + static_cast<size_t>(j) * 24 + 0x10);
      if (std::find(ours.begin(), ours.end(), v) != ours.end() || oursAt(c.file, c.code + v)) continue;
      const bool at = v + 4 <= len->second && ops::unitBegin(i32(c.code + v));
      const bool after = v >= 36 && v - 36 + 4 <= len->second && ops::unitBegin(i32(c.code + v - 36));
      if (at || after) continue;
      return std::to_string(c.n) + " entries; entry " + std::to_string(j) + " holds " + std::to_string(v) + ", which isn't the start of a routine in its " + std::to_string(len->second) + " bytes of code";
    }
    return {};
  }
  bool applyRSwap(const RKey& k, RSwap& r, asw_entity* const ents[2], const asw_engine* engine, std::string& why) {
    Swap& sw = r.sw;
    int base_op = 15;
    const std::string base = ops::baseName(objName(k.second), base_op);
    const std::string who = k.first == "CMN" ? std::string("the common script") : k.first + (isObj(k.second) ? "'s object script" : "'s script");
    bool any = false, waiting = false;
    std::string bad;
    for (const uint8_t* h : routineHolders(k, ents, engine)) {
      CommonNow c;
      std::string no;
      if (!holderNow(h, c, no)) { if (bad.empty()) bad = who + ": " + no; continue; }
      if (isObj(k.second) && !efFile(k.first, c.file)) continue;
      bool have = false;
      for (size_t i = 0; i < sw.at.size() && i < r.places.size(); i++)
        if (r.places[i].arr == c.arr && placeLive(r.places[i], sw.at[i]) && *sw.at[i].entry == sw.at[i].ours) have = true;
      if (have) { any = true; continue; }
      const uint8_t* start = nullptr;
      walkCode(c.code, [&](const uint8_t* q, int op, int size) {
        if (op == base_op && size >= 36 && cstr(q + 4, 32) == base) { start = q; return false; }
        return true;
      });
      if (!start) { bad = who + " has no routine " + base; continue; }
      const uint64_t off0 = static_cast<uint64_t>(start - c.code);
      int at0 = -1, at1 = -1, n0 = 0, n1 = 0;
      for (int j = 0; j < c.n; j++) {
        const uint32_t v = u32(c.arr + static_cast<size_t>(j) * 24 + 0x10);
        if (v == off0) { at0 = j; n0++; }
        if (v == off0 + 36) { at1 = j; n1++; }
      }
      const int skip = (n0 == 1 && n1 == 0) ? 0 : (n1 == 1 && n0 == 0) ? 36 : -1;
      if (skip < 0) { bad = who + "'s routine table has " + std::to_string(n0 + n1) + " entries for " + base + ", not one, so the game's entry for it isn't known"; continue; }
      if (std::string tb = k.first == "CMN" ? std::string() : tableMismatch(c); !tb.empty()) {
        bad = who + "'s routine table doesn't match its script (" + tb + "), so nothing was changed";
        COMBO_LOG("script & boxes: routine " + base + ": " + bad);
        continue;
      }
      const int index = skip ? at1 : at0;
      uint32_t* entry = reinterpret_cast<uint32_t*>(const_cast<uint8_t*>(c.arr) + static_cast<size_t>(index) * 24 + 0x10);
      if (!writable(entry, 4)) { bad = who + "'s routine table can't be written"; continue; }
      bool known = false;
      for (const auto& a : sw.at) if (a.entry == entry) known = true;
      if (known) { any = true; continue; }
      auto& mem = g_swap_mem[c.file];
      uint8_t* block = nullptr;
      for (auto& [bp, bn] : mem) if (bn >= sw.code.size() && std::memcmp(bp, sw.code.data(), sw.code.size()) == 0) block = bp;
      if (!block) {
        block = takeNear(c.file, c.code, sw.code.size() + 64, false);
        if (!block) { waiting = true; continue; }
        std::memcpy(block, sw.code.data(), sw.code.size());
        mem.push_back({block, sw.code.size()});
      }
      const uint64_t ours = static_cast<uint64_t>(block - c.code) + static_cast<uint64_t>(skip);
      if (block < c.code || ours > 0xFFFFFFFFull) { bad = "the loaded copy is out of the table's reach"; continue; }
      Swap::At a;
      a.entry = entry;
      a.orig = *entry;
      a.ours = static_cast<uint32_t>(ours);
      a.ptr = 0;
      sw.at.push_back(a);
      r.places.push_back({h, c.file, c.table, c.arr, c.code, c.n});
      *entry = a.ours;
      any = true;
      COMBO_LOG("script & boxes: routine " + base + " of " + who + ": " + (r.note.empty() ? "loaded from version " + verLabel(sw.folder) : r.note) + " (" + std::to_string(sw.code.size()) +
                " bytes, routine table entry " + std::to_string(index) + " of " + std::to_string(c.n) + ", start " + (skip ? "after" : "at") + " its first line)");
    }
    if (any) return true;
    why = waiting && g_no_room ? std::string(kNoRoomNote) : waiting ? std::string() : bad;
    return false;
  }
  void putBackRoutine(RSwap& r) {
    for (size_t i = 0; i < r.sw.at.size() && i < r.places.size(); i++) {
      Swap::At& a = r.sw.at[i];
      if (!placeLive(r.places[i], a)) repoint(r.places[i], a);
      if (!placeLive(r.places[i], a) || *a.entry != a.ours) continue;
      if (writable(a.entry, 4)) { *a.entry = a.orig; continue; }
      g_stuck.push_back({r.places[i], a});
      COMBO_LOG("script & boxes: a routine table entry can't be written right now: its put-back is kept and tried again");
    }
    r.sw.at.clear();
    r.places.clear();
    r.tries = 0;
    r.dead = false;
  }
  void putBackRiscRoutines() {
    bool any = false;
    for (auto& kv : g_risc_rswaps) {
      if (!kv.second.sw.at.empty()) any = true;
      putBackRoutine(kv.second);
    }
    g_risc_rswaps.clear();
    g_risc_file = nullptr;
    if (any) COMBO_LOG("battle rules: RISC gain values in the shared routines back to today's");
  }
  void putBackRoutines() {
    retryStuck();
    putBackRiscRoutines();
    for (auto& kv : g_rswaps) putBackRoutine(kv.second);
  }
  void syncRoutines(const asw_engine* engine, asw_entity* const ents[2]) {
    retryStuck();
    if (g_rswaps.empty()) return;
    const bool fight = ents[0] && ents[1];
    for (auto& [name, r] : g_risc_rswaps)
      if (!r.sw.at.empty() && g_rswaps.count({"CMN", name})) {
        putBackRoutine(r);
        COMBO_LOG("battle rules: shared routine " + name + " is set by the edits file: the 4.06 RISC values come off it");
      }
    for (auto& [k, r] : g_rswaps) {
      for (size_t i = 0; i < r.sw.at.size();) {
        if (i < r.places.size() && !placeLive(r.places[i], r.sw.at[i]) && repoint(r.places[i], r.sw.at[i]))
          COMBO_LOG("script & boxes: routine " + objName(k.second) + " (" + k.first + "): its routine table moved, the copy is followed there");
        if (i < r.places.size() && placeLive(r.places[i], r.sw.at[i]) && *r.sw.at[i].entry == r.sw.at[i].ours) { i++; continue; }
        r.sw.at.erase(r.sw.at.begin() + static_cast<ptrdiff_t>(i));
        if (i < r.places.size()) r.places.erase(r.places.begin() + static_cast<ptrdiff_t>(i));
        COMBO_LOG("script & boxes: routine " + objName(k.second) + " (" + k.first + "): its script was loaded again, putting the copy on again");
      }
      if (r.dead || r.sw.code.empty() || !engine || !fight) continue;
      if (routineHolders(k, ents, engine).empty()) continue;
      if (r.sw.at.empty() && copyHeld(k.first, k.second, r.sw)) continue;
      std::string why;
      if (applyRSwap(k, r, ents, engine, why)) { r.tries = 0; continue; }
      if (why.empty() && ++r.tries < 120) continue;
      r.dead = true;
      r.sw.no = why.empty() ? std::string("no memory near the script was found") : why;
      COMBO_LOG("script & boxes: routine " + objName(k.second) + " (" + k.first + "): " + r.sw.no + ": it stays the game's own until the fight is reloaded");
    }
  }
  std::string unitState(const RKey& k) { return k.first == "CMN" ? kSharedPrefix + k.second : k.second; }
  int putRSwap(const RKey& k, std::vector<uint8_t> code, const std::string& folder, const std::string& note, asw_entity* const ents[2], std::string& why, std::vector<char> added = {}) {
    const std::string chr = k.first, state = unitState(k);
    std::vector<std::pair<SKey, SEdit>> dropped;
    for (auto it = g_sedits.begin(); it != g_sedits.end();) {
      if (it->first.chr == chr && it->first.state == state) { putBackSEdit(it->second); dropped.push_back(*it); it = g_sedits.erase(it); }
      else ++it;
    }
    const asw_engine* engine = asw_engine::get();
    RSwap was;
    bool had = false;
    if (auto old = g_rswaps.find(k); old != g_rswaps.end()) { putBackRoutine(old->second); was = old->second; had = true; }
    RSwap n;
    n.sw.code = std::move(code);
    n.sw.folder = folder;
    n.sw.added = std::move(added);
    n.sw.ver = copyVer(k.first);
    n.note = note;
    g_rswaps[k] = std::move(n);
    syncRoutines(engine, ents);
    g_sel_cache[0] = Sel{};
    g_sel_cache[1] = Sel{};
    RSwap& now = g_rswaps[k];
    if (now.dead) {
      why = now.sw.no;
      g_rswaps.erase(k);
      if (had) {
        g_rswaps[k] = std::move(was);
        syncRoutines(engine, ents);
        if (const RSwap& back = g_rswaps[k]; back.sw.held && back.sw.at.empty())
          for (auto& [dk, ded] : dropped) {
            ded.at.clear();
            auto in = g_sedits.emplace(dk, std::move(ded)).first;
            applySEdit(in->first, in->second, ents);
          }
      }
      return -1;
    }
    return now.sw.at.empty() ? 0 : 1;
  }
  const uint8_t* moveStartOfKey(int side, const std::string& chr, const std::string& key) {
    const URef u = unitOf(chr, key);
    if (newUnit(u.chr, u.state)) return isObj(u.state) ? efStart(u.chr, objName(u.state)) : side >= 0 && side < 2 ? stateStart(g_states[side], u.state) : nullptr;
    return moveStart(side, u.chr, u.state);
  }
  const uint8_t* moveStart(int side, const std::string& chr, const std::string& name) {
    if (isShared(name)) return sharedStart(sharedName(name));
    if (const uint8_t* fresh = newCode(chr, name)) return fresh;
    if (const auto r = g_rswaps.find({chr, name}); r != g_rswaps.end())
      if (const uint8_t* p = loadedRoutineStart(r->second)) return p;
    if (const uint8_t* w = waitingCopy(chr, name)) return w;
    if (isObj(name)) return efStart(chr, objName(name));
    return side >= 0 && side < 2 ? stateStart(g_states[side], name) : nullptr;
  }
  bool copyOff(const std::string& chr, const std::string& name) {
    if (const auto r = g_rswaps.find(isShared(name) ? RKey{"CMN", sharedName(name)} : RKey{chr, name}); r != g_rswaps.end() && !r->second.sw.code.empty())
      return loadedStarts(r->second).empty();
    if (const auto sw = g_swaps.find({chr, name}); sw != g_swaps.end() && !sw->second.code.empty()) return sw->second.at.empty();
    return false;
  }
  std::vector<const uint8_t*> copyStarts(const std::string& chr, const std::string& name) {
    const auto r = g_rswaps.find(isShared(name) ? RKey{"CMN", sharedName(name)} : RKey{chr, name});
    return r == g_rswaps.end() ? std::vector<const uint8_t*>() : loadedStarts(r->second);
  }

  enum { kMove = 0, kRoutine = 1, kObjState = 2, kObjRoutine = 3, kShared = 4 };
  bool routineKind(int kind) { return kind == kRoutine || kind == kObjRoutine || kind == kShared; }
  int unitKind(int side, const std::string& chr, const std::string& state) {
    if (isShared(state)) return kShared;
    if (newUnit(chr, state)) return isObj(state) ? (newRoutine(chr, state) ? kObjRoutine : kObjState) : (newRoutine(chr, state) ? kRoutine : kMove);
    if (isObj(state)) {
      const auto it = g_ef.find(chr);
      if (it != g_ef.end()) {
        for (const States& f : it->second.files) if (std::find(f.names.begin(), f.names.end(), objName(state)) != f.names.end()) return kObjState;
        for (const States& f : it->second.files) if (std::find(f.routines.begin(), f.routines.end(), objName(state)) != f.routines.end()) return kObjRoutine;
      }
      return kObjState;
    }
    if (side < 0 || side > 1) return kMove;
    const States& st = g_states[side];
    if (std::find(st.names.begin(), st.names.end(), state) != st.names.end()) return kMove;
    if (std::find(st.routines.begin(), st.routines.end(), state) != st.routines.end()) return kRoutine;
    return kMove;
  }
  RKey rkeyOf(const std::string& chr, const std::string& state) { return isShared(state) ? RKey{"CMN", sharedName(state)} : RKey{chr, state}; }
  const char* kindWord(int kind) { return kind == kRoutine ? "routine" : kind == kObjState ? "object state" : kind == kObjRoutine ? "object routine" : kind == kShared ? "shared routine" : "move"; }
  std::filesystem::path unitDir(const std::string& chr, const std::string& state) { return isShared(state) ? g_dir / "CMN" : isObj(state) ? g_dir / chr / "objects" : g_dir / chr; }
  std::string roundNote(int kind, const std::string& state) {
    return kind == kRoutine && state == "RoundInit" ? " RoundInit runs when a round starts, so this shows from the next round start or training reset." : std::string();
  }
  std::vector<const uint8_t*> codesFor(int side, const std::string& chr, const std::string& state) {
    std::vector<const uint8_t*> out;
    if (isShared(state)) {
      CommonNow c;
      std::string why;
      if (commonNow(asw_engine::get(), c, why)) out.push_back(c.code);
    } else if (isObj(state)) {
      if (auto it = g_ef.find(chr); it != g_ef.end()) for (const States& f : it->second.files) out.push_back(f.code);
    } else if (side >= 0 && side < 2 && g_states[side].code) out.push_back(g_states[side].code);
    return out;
  }
  bool knownName(int side, const std::string& chr, const std::string& state, int op, int field, int need, const std::string& name, asw_entity* const ents[2], std::string& why) {
    const bool obj = isObj(state);
    if (op == 2 && !obj && !isShared(state)) {
      const Col* col = ents[side] ? colOf(ents[side]) : nullptr;
      if (col && col->sprites.count(name)) return true;
    }
    const std::vector<const uint8_t*> codes = codesFor(side, chr, state);
    const bool call = (op == 17 || op == 75) && field == 4;
    const bool go = ops::gotoOp(op) && field == ops::labelAt(op);
    if (call) {
      if (sharedRoutines(asw_engine::get()).count(name)) return true;
      if (!isShared(state) && chr != "CMN" && side >= 0 && side < 2)
        for (const std::string& r : g_states[side].routines) { int o = 0; if (ops::baseName(r, o) == name) return true; }
      if (obj) if (auto it = g_ef.find(chr); it != g_ef.end()) for (const States& f : it->second.files) for (const std::string& r : f.routines) { int o = 0; if (ops::baseName(r, o) == name) return true; }
    }
    if (!go && op != 2 && newUnit(chr, name) && newRoutine(chr, name) == call) return true;
    if (!go && op != 2 && newUnit(chr, std::string(kObjectPrefix) + name) && newRoutine(chr, std::string(kObjectPrefix) + name) == call) return true;
    if (!go && !call && op != 2) {
      if (chr != "CMN" && side >= 0 && side < 2 && std::find(g_states[side].names.begin(), g_states[side].names.end(), name) != g_states[side].names.end()) return true;
      if (auto it = g_ef.find(chr); it != g_ef.end())
        for (const States& f : it->second.files)
          if (std::find(f.names.begin(), f.names.end(), name) != f.names.end()) return true;
    }
    for (const uint8_t* code : codes) {
      bool hit = false;
      walkCode(code, [&](const uint8_t* p, int o, int size) {
        if (go ? (o == 11 && size >= 36 && cstr(p + 4, 32) == name) : (o == op && field + need <= size && cstr(p + field, static_cast<size_t>(need)) == name)) hit = true;
        return !hit;
      });
      if (hit) return true;
    }
    const std::string where = isShared(state) ? std::string("the common script") : chr + (obj ? "'s object script" : "'s script");
    if (go) why = "No label called " + name + " in " + where + ": a goto can only go to a label.";
    else if (call) why = "No routine called " + name + " in " + where + " or the common script.";
    else if (op == 2) why = "No sprite called " + name + " in " + chr + "'s box file or script.";
    else why = "Nothing in " + where + " is called " + name + ".";
    return false;
  }
  std::string firstName(int side, const std::string& chr, const std::string& state, int op, int field, int need) {
    std::string out;
    for (const uint8_t* code : codesFor(side, chr, state)) {
      walkCode(code, [&](const uint8_t* p, int o, int size) {
        if (o == op && field + need <= size) out = cstr(p + field, static_cast<size_t>(need));
        return out.empty();
      });
      if (!out.empty()) return out;
    }
    if ((op == 17 || op == 75) && field == 4) {
      if (!isShared(state) && side >= 0 && side < 2 && !g_states[side].routines.empty()) { int o = 0; return ops::baseName(g_states[side].routines.front(), o); }
      const auto& sh = sharedRoutines(asw_engine::get());
      if (!sh.empty()) return sh.begin()->first;
    }
    return out;
  }

  std::string reqWords(const SReq& r) {
    static const char* const kNames[] = {"frames", "level", "reset", "value", "load", "replace", "reset line", "name", "insert", "copy", "remove", "value kind", "paste"};
    const int t = static_cast<int>(r.t);
    std::string w = std::string(t >= 0 && t < 13 ? kNames[t] : "request") + " +" + std::to_string(r.offset);
    if (r.t == SReq::Insert || r.t == SReq::Replace || r.t == SReq::Arg || r.t == SReq::Tag || r.t == SReq::Frames || r.t == SReq::Level) w += " value " + std::to_string(r.value);
    if (r.t == SReq::Arg || r.t == SReq::Tag || r.t == SReq::Name) w += " field " + std::to_string(r.field);
    if (!r.folder.empty()) w += " from " + r.folder;
    if (!r.text.empty()) {
      std::string t2 = r.text.substr(0, 400);
      for (char& ch : t2) if (ch == '\n' || ch == '\r') ch = '|';
      w += " text '" + t2 + "'" + (r.text.size() > 400 ? "..." : "");
    }
    return w;
  }
  void refuse(const SReq& r, const std::string& chr, const std::string& why) {
    g_smsg = why;
    COMBO_LOG("script & boxes: refused " + chr + " " + r.state + " (" + reqWords(r) + "): " + why);
  }
  struct UnitCode { int kind = 0; const uint8_t* start = nullptr; std::vector<uint8_t> code; std::vector<std::pair<SKey, SEdit>> kept; bool on_copy = false; };
  bool unitNow(int side, const std::string& chr, const std::string& state, UnitCode& u, std::string& why) {
    u.kind = unitKind(side, chr, state);
    u.start = moveStart(side, chr, state);
    if (!u.start) {
      why = isShared(state) ? "The common script isn't loaded, so " + sharedName(state) + " can't be read."
                            : isObj(state) && (g_ef.find(chr) == g_ef.end() || g_ef[chr].files.empty()) ? std::string(kEfWait)
                                                                                                      : "No " + std::string(kindWord(u.kind)) + " called " + objName(state) + " in the loaded script.";
      return false;
    }
    u.code = unitBytes(u.start);
    if (u.code.size() < 40) { why = unitBytesLong(u.start) ? std::string(kTooLong) : std::string("This script couldn't be read (it doesn't walk to its last line)."); return false; }
    const bool on_copy = startOnCopy(side, chr, state, u.start);
    u.on_copy = on_copy;
    for (const auto& [k, ed] : g_sedits) {
      if (k.chr != chr || k.state != state) continue;
      if (!routineKind(u.kind) && k.copy != on_copy) continue;
      u.kept.push_back({k, ed});
      const size_t at = static_cast<size_t>(k.offset) + static_cast<size_t>(k.field);
      if (k.offset < 0 || k.field < 0 || ed.orig.size() != ed.now.size() || at + ed.now.size() > u.code.size()) continue;
      if (std::memcmp(u.code.data() + at, ed.now.data(), ed.now.size()) == 0) std::memcpy(u.code.data() + at, ed.orig.data(), ed.orig.size());
    }
    return true;
  }
  struct LastPaste { std::string chr, state; size_t from = 0, to = 0; int id = 0; };
  LastPaste g_last_paste;
  int g_paste_ids = 0;
  std::vector<uint8_t> todayBytes(int side, const std::string& chr, const std::string& state, int kind);
  std::vector<char> flagsNow(int side, const std::string& chr, const std::string& state, int kind, const std::vector<uint8_t>& code) {
    const Swap* cur = nullptr;
    if (routineKind(kind)) { if (const auto r = g_rswaps.find(rkeyOf(chr, state)); r != g_rswaps.end()) cur = &r->second.sw; }
    else if (const auto sw = g_swaps.find({chr, state}); sw != g_swaps.end()) cur = &sw->second;
    const size_t n = ops::lineStarts(ctx(), code).size();
    if (!cur) return std::vector<char>(n, 0);
    if (cur->added.size() == n) return cur->added;
    const std::vector<uint8_t> today = todayBytes(side, chr, state, kind);
    std::vector<char> f = today.empty() ? std::vector<char>() : ops::addedLines(ctx(), today, code);
    if (f.size() != n) f.assign(n, 0);
    return f;
  }
  struct MarkCache { std::string key; std::vector<uint8_t> code; std::vector<char> marks; };
  struct InlCache { const uint8_t* start = nullptr; std::vector<uint8_t> code; Cache c; MarkCache marks; unsigned long long gen = 0; ULONGLONG read = 0; };
  std::map<std::string, InlCache> g_inl_cache[2];
  void unitMarks(MarkCache& mc, int side, const std::string& chr, const std::string& name, const std::vector<uint8_t>& code, const std::vector<InstrView>& script, std::vector<char>& added, int& paste_id) {
    const std::string mk = chr + "/" + name;
    if (name.empty() || code.empty()) { mc.key.clear(); mc.marks.clear(); }
    else if (mc.key != mk || mc.code != code) {
      mc.key = mk;
      mc.code = code;
      const std::vector<uint8_t> today = todayBytes(side, chr, name, unitKind(side, chr, name));
      mc.marks = today.empty() ? std::vector<char>() : ops::addedLines(ctx(), today, code);
    }
    const std::vector<size_t> starts = code.empty() ? std::vector<size_t>() : ops::lineStarts(ctx(), code);
    const std::vector<char>* use = &mc.marks;
    if (!name.empty() && !code.empty()) {
      const Swap* own = nullptr;
      if (const auto r = g_rswaps.find(rkeyOf(chr, name)); r != g_rswaps.end()) own = &r->second.sw;
      else if (const auto sw = g_swaps.find({chr, name}); sw != g_swaps.end()) own = &sw->second;
      if (own && !own->added.empty() && own->added.size() == starts.size()) use = &own->added;
    }
    const bool last = g_last_paste.chr == chr && g_last_paste.state == name && g_last_paste.id;
    added.assign(script.size(), 0);
    for (size_t k = 0; k < script.size(); k++) {
      const size_t off = static_cast<size_t>(script[k].offset);
      if (!use->empty()) {
        const auto it = std::lower_bound(starts.begin(), starts.end(), off);
        if (it != starts.end() && *it == off && static_cast<size_t>(it - starts.begin()) < use->size() && (*use)[static_cast<size_t>(it - starts.begin())]) added[k] = 1;
      }
      if (last && off >= g_last_paste.from && off < g_last_paste.to) added[k] = 2;
    }
    if (last) paste_id = g_last_paste.id;
  }
  void commitNew(const SReq& r, const std::string& chr, std::vector<uint8_t> out, const std::string& done, bool by_hand = true);
  void commitUnit(const SReq& r, const std::string& chr, UnitCode& u, std::vector<uint8_t> out, std::string done, const std::vector<ops::Splice>& sp, asw_entity* const ents[2]) {
    done += shapeNote(u.code, out);
    if (newUnit(chr, r.state)) {
      commitNew(r, chr, std::move(out), done);
      if ((r.t == SReq::Insert || r.t == SReq::Copy || r.t == SReq::Paste) && sp.size() == 1 && sp[0].cut == 0 && !sp[0].add.empty() && g_smsg == done)
        g_last_paste = LastPaste{chr, r.state, sp[0].at, sp[0].at + sp[0].add.size(), ++g_paste_ids};
      return;
    }
    bool ok = true;
    std::string wait;
    bool on_risc = false;
    if (isShared(r.state) && !g_rswaps.count(rkeyOf(chr, r.state)))
      if (const auto f = g_risc_rswaps.find(sharedName(r.state)); f != g_risc_rswaps.end()) on_risc = !f->second.sw.at.empty();
    std::vector<char> added = ops::carryFlags(ctx(), u.code, flagsNow(r.side, chr, r.state, u.kind, u.code), sp, out);
    std::string replaced;
    std::vector<std::pair<SKey, SEdit>> other;
    std::vector<uint8_t> other_code;
    bool old_held = false;
    int old_ver = -1, lost = 0;
    const auto keepOther = [&]() {
      const auto cur = g_swaps.find({chr, r.state});
      const bool copy_there = cur != g_swaps.end() && !cur->second.code.empty() && cur->second.code == other_code;
      for (auto& [k, ed] : other) {
        if (k.copy && !copy_there) { lost++; continue; }
        ed.at.clear();
        const auto in = g_sedits.emplace(k, std::move(ed));
        if (in.second) applySEdit(k, in.first->second, ents);
        else if (ok) lost++;
      }
      other.clear();
      if (lost) COMBO_LOG("script & boxes: " + chr + " " + r.state + ": " + std::to_string(lost) + " value edit(s) made on the earlier copy's lines couldn't be kept");
    };
    if (!routineKind(u.kind)) {
      for (const auto& [k, ed] : g_sedits)
        if (k.chr == chr && k.state == r.state && k.copy != u.on_copy) other.push_back({k, ed});
      Swap sw;
      sw.code = std::move(out);
      sw.added = std::move(added);
      sw.ver = copyVer(chr);
      auto old = g_swaps.find({chr, r.state});
      if (old != g_swaps.end()) {
        other_code = old->second.code;
        old_held = old->second.held;
        old_ver = old->second.ver;
      }
      const std::string was = old != g_swaps.end() ? old->second.folder : std::string();
      sw.folder = "edit:" + (was.rfind("file:", 0) == 0 || was.rfind("edit:", 0) == 0 ? was.substr(5) : std::string());
      const bool had = old != g_swaps.end();
      PutReq pr;
      pr.req = &r;
      pr.head = "Couldn't apply the change: ";
      pr.line = true;
      pr.on_copy = u.on_copy;
      ok = putSwap(r.side, chr, r.state, std::move(sw), ents, "a line edit", pr);
      if(ok && r.t==SReq::PoseEdit && r.value==0 && !isObj(r.state) && r.posePlan.state==r.state){
        const auto& plan=r.posePlan;
        std::vector<pose::Pose> rows;
        if(pose::preview(plan,rows).empty()){
          int frame=1,reported=0;
          for(int i=0;i<plan.draft.stop;++i){
            int start=frame;frame+=plan.duration[i];
            if(i<plan.draft.first || rows[i-plan.draft.first]==plan.original[i])continue;
            if(++reported>24)continue;
            COMBO_LOG("pose applied: "+chr+" "+r.state+" F"+std::to_string(start)+"-"+std::to_string(frame-1)+
              " "+ops::cstr(plan.before.data()+plan.sprites[i]+4,32)+" Y/Z/X "+
              pose::describeAngles(plan.original[i])+" -> "+pose::describeAngles(rows[i-plan.draft.first]));
          }
          if(reported>24)COMBO_LOG("pose applied: "+std::to_string(reported-24)+" further sprites");
        }
      }
      if (!ok) {
        refuse(r, chr, "Couldn't apply the change: " + (g_swap_no.empty() ? std::string("see combo_log.txt.") : g_swap_no));
        if (had && !g_swaps.count({chr, r.state})) {
          if (!u.kept.empty()) {
            g_smsg += " The move is back to the game's own lines, and its " + std::to_string(u.kept.size()) + " value edit(s) went with the copy.";
            COMBO_LOG("script & boxes: " + chr + " " + r.state + ": " + std::to_string(u.kept.size()) + " value edit(s) dropped with the copy that couldn't be put back");
          }
          keepOther();
          if (lost) g_smsg += " " + std::to_string(lost) + (lost == 1 ? " value edit" : " value edits") + " made on the earlier copy's lines couldn't be kept.";
          return;
        }
      } else if (const auto now = g_swaps.find({chr, r.state}); now != g_swaps.end() && now->second.at.empty())
        wait = isObj(r.state) && (g_ef.find(chr) == g_ef.end() || g_ef[chr].files.empty()) ? std::string(" ") + kEfWait : " It goes on once memory near the script is found.";
    } else {
      const RKey k = rkeyOf(chr, r.state);
      const auto old = g_rswaps.find(k);
      if (old != g_rswaps.end() && old->second.sw.held && old->second.sw.at.empty()) replaced = " It replaces your copy changed on " + verWords(old->second.sw.ver) + ", which isn't on in this fight.";
      const std::string was = old != g_rswaps.end() ? old->second.sw.folder : std::string();
      std::string why;
      const int placed = putRSwap(k, std::move(out), "edit:" + (was.rfind("file:", 0) == 0 || was.rfind("edit:", 0) == 0 ? was.substr(5) : std::string()), "changed in the editor", ents, why, std::move(added));
      ok = placed >= 0;
      if (!ok) refuse(r, chr, "Couldn't apply the change: " + why);
      if (placed == 0) wait = u.kind == kObjRoutine && g_ef[chr].files.empty() ? std::string(" ") + kEfWait : " It goes on once memory near the script is found.";
    }
    if (ok) g_smsg = done + wait + roundNote(u.kind, r.state) + replaced;
    if (ok && on_risc) {
      g_smsg += " It was built on the 4.06 RISC values that were on this routine, and it keeps them.";
      COMBO_LOG("script & boxes: " + sharedName(r.state) + " was edited while the 4.06 RISC values were on it: the edit keeps those values");
    }
    if (ok && (r.t == SReq::Insert || r.t == SReq::Copy || r.t == SReq::Paste) && sp.size() == 1 && sp[0].cut == 0 && !sp[0].add.empty())
      g_last_paste = LastPaste{chr, r.state, sp[0].at, sp[0].at + sp[0].add.size(), ++g_paste_ids};
    for (int i = 0; i < 2; i++)
      if (ents[i] && !g_states[i].buf) readStates(ents[i], g_states[i]);
    for (auto& [k, ed] : u.kept) {
      SKey nk = k;
      if (ok) {
        const long long m = ops::movedTo(sp, static_cast<size_t>(k.offset));
        if (m < 0) continue;
        nk.offset = static_cast<int>(m);
        if (!routineKind(u.kind)) nk.copy = true;
      }
      ed.at.clear();
      auto it = g_sedits.emplace(nk, std::move(ed)).first;
      applySEdit(nk, it->second, ents);
    }
    if (!routineKind(u.kind)) {
      keepOther();
      if (ok && old_held)
        g_smsg += " It replaces your copy changed on " + verWords(old_ver) + ", which isn't on in this fight" +
                  (lost ? ", and its " + std::to_string(lost) + (lost == 1 ? " value edit went" : " value edits went") + " with it." : std::string("."));
      else if (lost)
        g_smsg += " " + std::to_string(lost) + (lost == 1 ? " value edit" : " value edits") + " made on the earlier copy's lines couldn't be kept.";
    }
    g_sel_cache[r.side] = Sel{};
  }
  std::vector<uint8_t> todayBytes(int side, const std::string& chr, const std::string& state, int kind);
  // Check the whole fighter script as well as active swaps. An effect object
  // shared by two moves must not change when editing just one of them.
  bool sharedVisual(int side,const std::string& chr,const std::string& owner,const std::string& target) {
    const auto c=ctx();
    const auto creates=[&](const uint8_t* ptr,int op,int size) {
      return size>=36 && std::strncmp(reinterpret_cast<const char*>(ptr+4),target.c_str(),32)==0 &&
             ops::nameOf(c,op).rfind("createObject",0)==0;
    };
    auto usedElsewhere=[&](const States& states,bool fighter) {
      bool other=true,found=false;
      walkCode(states.code,[&](const uint8_t* ptr,int op,int size) {
        if(op==0 || op==8 || op==15 || op==77 || op==78)
          other=!fighter || op!=0 || size<36 || cstr(ptr+4,32)!=owner;
        if(other && creates(ptr,op,size)) found=true;
        return !found;
      });
      return found;
    };
    if(usedElsewhere(g_states[side],true)) return true;
    auto ef=g_ef.find(chr);
    if(ef==g_ef.end() || ef->second.files.empty() || usedElsewhere(ef->second.files.front(),false)) return true;
    for(const auto& [key,sw]:g_swaps) if(key.first==chr && key.second!=owner)
      for(auto at:ops::lineStarts(c,sw.code)) {
        const auto ptr=sw.code.data()+at;int op=ops::rd(ptr);
        if(creates(ptr,op,ops::sizeOf(c,op))) return true;
      }
    return false;
  }

  // One reversible edit in the Training animation only. Never retain the
  // address of the clip or its data between frames. Re-resolve for undo.
  // File lookup ignores case. Runtime object paths can use a different
  // spelling. Accept the package's own name only for the exact same asset.
  std::string animationCase(const bake::Package& package,const std::string& expected) {
    auto lower=[](char c){return c>='A' && c<='Z'?char(c+32):c;};
    for(const auto& name:package.names)
      if(name.s.size()==expected.size() && std::equal(name.s.begin(),name.s.end(),expected.begin(),
          [&](char a,char b){return lower(a)==lower(b);}))return name.s;
    return expected;
  }
  struct TrainingLeg {
    unsigned capture=0;
    int side=-1;
    pose::Plan previewPlan;
    std::map<std::string,std::vector<weapon_pose::BorrowedKey>> borrowed;
    std::string borrowedSprite;
    std::wstring path;
    bake::Bytes before,after;
    std::vector<size_t> keys;
    bake::Bytes trackMap;
    int frame=-1,project=0;
    uint8_t* find(const bake::Bytes& reference,bool log=true) const {
      using namespace RC::Unreal;
      auto* clip=UObjectGlobals::StaticFindObject<UObject*>(nullptr,nullptr,path.c_str());
      if(!clip || !clip->GetClassPrivate() || narrowName(clip->GetClassPrivate()->GetName())!="AnimSequence") {
        if(log)COMBO_LOG("training leg: animation not loaded "+narrowName(path));
        return nullptr;
      }
      const int bytes=clip->GetClassPrivate()->GetPropertiesSize();
      auto* base=reinterpret_cast<const uint8_t*>(clip);
      if(bytes<64 || bytes>16384 || !readable(base,bytes)) return nullptr;
      // The cooked compression tables and key stream are a single byte
      // array. Confirm its length and entire contents, including timing.
      uint8_t* match=nullptr;
      // UE4.25 FCompressedAnimSequence starts with the track map and
      // curve names. TMaybeMappedArray has two extra allocator fields.
      // Accept heap data only. Do not edit a memory mapped asset.
      struct MapArray {const uint8_t* data; int num,capacity;};
      struct Buffer { uint8_t* data; void* handle; void* region; int num,capacity; };
      static_assert(sizeof(MapArray)==16 && sizeof(Buffer)==32);
      for(int at=40;at<=bytes-64;at+=8) {
        MapArray map{};Buffer buf{};
        std::memcpy(&map,base+at,sizeof(map));
        std::memcpy(&buf,base+at+32,sizeof(buf));
        if(buf.num<=0 || buf.num>buf.capacity || buf.capacity>128*1024*1024 ||
           size_t(buf.num)!=reference.size() || buf.handle || buf.region ||
           map.num<=0 || map.num>map.capacity || size_t(map.num)*4!=trackMap.size() ||
           !readable(map.data,trackMap.size()) || std::memcmp(map.data,trackMap.data(),trackMap.size())) continue;
        uint8_t* data=buf.data;
        MEMORY_BASIC_INFORMATION region{};
        if(!data || !VirtualQuery(data,&region,sizeof(region)) || region.Type!=MEM_PRIVATE ||
           region.Protect!=PAGE_READWRITE || region.State!=MEM_COMMIT ||
           uintptr_t(data)-uintptr_t(region.BaseAddress)+reference.size()>region.RegionSize ||
           !writable(data,reference.size()) || std::memcmp(data,reference.data(),reference.size()))continue;
        if(match && match!=data)return nullptr;
        match=data;
      }
      if(log) COMBO_LOG("training leg: "+narrowName(clip->GetName())+" stream="+
        std::to_string(reference.size())+" matched="+std::to_string(bool(match)));
      return match;
    }
    void write(uint8_t* data,const bake::Bytes& source) const {
      for(auto at:keys) std::memcpy(data+at,source.data()+at,12);
    }
  };
  TrainingLeg legTrial;
  using MachinePreview=machine_pose::Preview<TrainingLeg>;
  MachinePreview machineTrial;
  bool readAnimationFiles(const std::string& name,bake::Bytes& a,bake::Bytes& b){
    auto w=L"../../../"+std::wstring(name.begin(),name.end());
    return pak_mount::readFile(w+L".uasset",a) && pak_mount::readFile(w+L".uexp",b);
  }
  struct PausedMachine {
    MachinePreview preview;
    std::array<machine_pose::Source,2> assets;
    bool put(const std::string& sprite,const pose_guide::Sample& base,const pose::Pose& target){
      if(!preview.release())return false;
      preview={};
      std::string clip;int time=0;
      if(!pak_mount::found() || !weapon_pose::parseSprite(pose::bodySprite(sprite),"bed",clip,time))return false;
      std::array<std::vector<leg_bake::Edit>,2> parts;
      static_assert(pose::count<=std::size(weapon_pose::machineBones));
      for(int i=0;i<pose::count;++i)if(target[i]!=base.applied[i]){
        const auto& bone=weapon_pose::machineBones[i];
        if(bone.slot<0 || !base.joints[i].ok || base.applied[i]!=pose::Angles{})return false;
        parts[bone.slot].push_back({bone.name,time,target[i]});
      }
      for(int part=0;part<2;++part)if(!parts[part].empty()){
        auto& src=assets[part];
        if((src.slot!=part || src.stem!=clip) && !src.load(clip,part,readAnimationFiles,animationCase).empty())return false;
        if(!preview.add(src,parts[part],true).empty())return false;
      }
      return preview.show(time/5) && preview.active>=0;
    }
    static bool matches(const pose_guide::Sample& base,const pose_guide::Sample& now,const pose::Pose& target){
      namespace pg=pose_guide;
      const auto goal=pg::rotate(base,target);
      if(pg::unchangedControls(base,now,target))return false;
      for(int j=0;j<pose::count;++j)if(base.applied[j]!=target[j]){
        const auto& actual=now.joints[j];
        pg::V q;float w;
        if(!goal[j].ok || !actual.ok || goal[j].reflected!=actual.reflected ||
           !pg::gripTurn(actual,goal[j],q,w) || !q.finite() || q.length()>.0175f)return false;
      }
      return true;
    }
  };
  std::atomic<bool> legActive{false},legUndo{false};
  std::atomic<unsigned> legSave{0};
  // UI publishes a single desired pose. The Training thread owns every
  // animation buffer and applies only changes since the last painted pose.
  struct StillRequest {
    unsigned capture=0;
    int frame=-1;
    pose::Pose playing{},wanted{};
    ULONGLONG time=0;
  };
  std::mutex stillMutex;
  StillRequest desiredStill;
  // Hold only a verified frame from this exact paused actor. Applying or
  // undoing changes replaces the script table entry while the running
  // instruction still points at the previous code until the next playback.
  struct FrozenCell {
    const void *actor=nullptr,*first=nullptr,*next=nullptr;
    std::string owner,state,sprite;
    int frame=-1,start=-1,dur=0,elapsed=-1;
  };
  FrozenCell frozenCell[2];
  std::atomic<int> stillState{0}; // 0 inactive, 1 matching clip, -1 guide only, -2 unchanged body
  struct StillPose {
    unsigned capture=0;
    int frame=-1,project=-1,key=-1,pairedKey=-1;
    bool paired=false;
    std::string sprite;
    bake::Bytes source;
    std::vector<std::string> bones;
    TrainingLeg clip;
    std::unique_ptr<PausedMachine> machine;
    pose::Pose last{},playing{};
    ULONGLONG checkAt=0;
    bool read(const std::string& fighter,const std::string& capturedSprite,std::vector<int>* parents=nullptr) {
      auto spriteName=pose::bodySprite(capturedSprite);
      if(fighter.size()!=3 || fighter.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos)return false;
      auto sep=spriteName.rfind('_');
      auto lower=fighter;
      for(auto& c:lower)if(c>='A' && c<='Z')c+='a'-'A';
      if(spriteName.rfind(lower,0)!=0 || sep==std::string::npos || sep<4 || sep>24 ||
         spriteName.size()<=sep+1 || spriteName.size()>sep+4 ||
         spriteName.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos ||
         spriteName.find_first_not_of("0123456789",sep+1)!=std::string::npos)return false;
      key=0;
      for(size_t i=sep+1;i<spriteName.size();++i)key=key*10+spriteName[i]-'0';
      const auto name=spriteName.substr(0,sep)+"_body01";
      const auto root=std::string("Chara/")+fighter+"/Costume01/";
      const auto asset=root+"Animation/Default/body/"+name;

      auto pair=[](const std::string& path,bake::Bytes& a,bake::Bytes& b) {
        auto w=L"../../../RED/Content/"+std::wstring(path.begin(),path.end());
        return pak_mount::readFile(w+L".uasset",a) && pak_mount::readFile(w+L".uexp",b);
      };
      bake::Bytes a,b;std::string err;
      bake::Package sk,anim;
      bool loaded=pak_mount::found() && (pair(root+"Mesh/"+lower+"_body_Skeleton",a,b) ||
        pair(root+"Mesh/"+lower+"/"+lower+"_body_Skeleton",a,b)) &&
        sk.parse(a,b,err) && leg_bake::skeleton(sk,bones,parents) && pair(asset,a,source) &&
        anim.parse(a,source,err) && anim.nameIndex(lower+"_body_Skeleton",false)>=0;
      if(!loaded)return false;
      const auto full=animationCase(anim,"/Game/"+asset)+"."+name;
      clip.path.assign(full.begin(),full.end());
      return true;
    }
    void restore() {
      if(machine && !machine->preview.release())COMBO_LOG("paused machine: clip changed, skipped");
      if(!clip.keys.empty()) {
        auto* p=clip.find(clip.after,false);
        if(p)clip.write(p,clip.before);
        COMBO_LOG("paused pose: "+sprite+(p && !std::memcmp(p,clip.before.data(),clip.before.size())?" restored":" clip changed, skipped"));
      }
      *this=StillPose{};
    }
    // Blended sprite variants can evaluate only part of a rotation.
    // Correct a single temporary key from the measured local residual.
    // Never transfer the correction into the draft or into the export.
    int settling=0,corrections=0;
    float lastResidual=10.f;
    bool verifyStill(const pose_guide::Sample& base,const pose_guide::Sample& actual){
      namespace pg=pose_guide;
      if(!settling || --settling>0)return true;
      const auto guide=pg::rotate(base,last);
      if(base.shadowBody || paired){
        if(base.shadowBody && !actual.shadowBody)return false;
        for(int j=0;j<pose::count;j++)if(last[j]!=playing[j]){
          const auto& now=actual.joints[j];
          pg::V q;float w;
          if(!guide[j].ok || !now.ok || now.reflected!=guide[j].reflected ||
             (now.p-guide[j].p).length()>.25f*base.scale ||
             !pg::gripTurn(now,guide[j],q,w) || !q.finite() || q.length()>.012f)return false;
        }
        return true;
      }
      int joint=-1;float error=0;
      for(int j=0;j<pose::count;j++)if(last[j]!=playing[j]){
        if(!guide[j].ok || !actual.joints[j].ok)return false;
        if(joint>=0)return false;
        joint=j;
      }
      if(joint<0 || clip.keys.size()!=1 || playing[joint]!=pose::Angles{})return false;
      const auto& now=actual.joints[joint];
      const auto& want=guide[joint];
      if(now.reflected!=want.reflected || (now.p-want.p).length()>.1f)return false;
      pg::V q;float w;
      if(!pg::gripTurn(now,want,q,w))return false;
      if(w<0){w=-w;q=q*-1.f;}
      error=q.length();
      if(!std::isfinite(error))return false;
      // An apparently small angular error is visible at the end of a
      // long forearm. Refine a blended still before declaring it settled.
      const float tolerance=(!pg::isLeg(joint) && base.blend.weight) ? .0003f : .003f;
      if(error<tolerance)return true;
      if(error>.45f || ++corrections>10 || error>=lastResidual*.97f)return false;
      lastResidual=error;
      // The animation system attenuates a temporary source key by the
      // other sprite's weight. Compensate only for measured upper-body
      // residuals. Keep each iteration and the total correction bounded.
      if(!pg::isLeg(joint) && base.blend.weight>0 && base.blend.weight<1000){
        const float fraction=1.f-base.blend.fraction();
        const float gain=std::clamp(.87f/fraction,1.f,2.7f);
        const float step=(std::min)(.26f,std::asin(error)*gain);
        q=q*(std::sin(step)/error);
        w=std::cos(step);
      }
      // Re-express the measured world-space rotation in the key's local
      // frame using the same axis convention and handedness as rotate().
      const auto at=clip.keys[0];
      if(at>clip.after.size() || clip.after.size()-at<12)return false;
      pg::V prev{},rest{};
      std::memcpy(&prev,clip.after.data()+at,12);std::memcpy(&rest,clip.before.data()+at,12);
      const leg_bake::Q local{-q.dot(now.spin(2)),-q.dot(now.spin(0)),q.dot(now.spin(1)),w};
      auto corrected=weapon_pose::unit(leg_bake::mul(weapon_pose::quat(prev),local));
      auto diff=leg_bake::mul(weapon_pose::inv(weapon_pose::quat(rest)),corrected);
      pg::V next=weapon_pose::xyz(corrected);
      if(!next.finite() || next.dot(next)>1.00001f || std::fabs(diff.w)<.7071)return false;
      auto* ptr=clip.find(clip.after,false);
      if(!ptr)return false;
      std::memcpy(clip.after.data()+at,&next,12);clip.write(ptr,clip.after);
      if(std::memcmp(ptr,clip.after.data(),clip.after.size())){
        clip.write(ptr,clip.before);return false;
      }
      settling=2;return true;
    }

    bool put(const pose::Pose& target) {
      std::vector<leg_bake::Edit> edits;
      for(int i=0;i<pose::count;++i) if(target[i]!=playing[i])
        edits.push_back({"G_"+std::string(pose::bones[i]),key*5,target[i],playing[i]});
      // Interpolating two rotations with the same local change produces
      // the change after interpolation. Both samples must be in this one
      // verified stream. Clip restoration covers the union of their keys.
      const auto current=edits.size();
      if(pairedKey>=0 && pairedKey!=key){
        for(int i=0;i<pose::count;++i)if(!pose_guide::isLeg(i) && target[i]!=playing[i])
          edits.push_back({"G_"+std::string(pose::bones[i]),pairedKey*5,target[i],playing[i]});
      }
      paired=edits.size()>current;
      auto result=source;
      leg_bake::Stream stream;
      auto error=leg_bake::apply(result,bones,edits,&stream,true,paired);
      if(paired && !error.empty()){
        edits.resize(current);paired=false;
        result=source;stream={};
        error=leg_bake::apply(result,bones,edits,&stream,true);
      }
      if(!error.empty() || stream.keys.empty() || stream.first>=stream.end || stream.end>result.size()){
        if(stillState.load()!=-1)COMBO_LOG("paused pose: "+sprite+" "+error);
        return false;
      }
      bool initial=clip.before.empty();
      if(initial) {
        int n=leg_bake::read(source,source.size()-20);
        if(n<4 || n>32768 || !stream.map || stream.map+size_t(n)+12>stream.first)return false;
        clip.trackMap.assign(source.begin()+stream.map,source.begin()+stream.map+n);
        clip.before.assign(source.begin()+stream.first,source.begin()+stream.end);
        clip.after=clip.before;
      }
      std::vector<size_t> keys;
      auto changed=clip.before;
      for(auto at:stream.keys) {
        if(at<stream.first || at+12>stream.end)return false;
        keys.push_back(at-stream.first);
        std::memcpy(changed.data()+keys.back(),result.data()+at,12);
      }
      if(changed.size()!=stream.end-stream.first || std::memcmp(changed.data(),result.data()+stream.first,changed.size()))return false;
      auto* p=clip.find(clip.after,initial);
      if(!p){if(initial)source.clear();return false;}
      // Only previously or currently selected rotation keys are touched.
      clip.write(p,clip.before);
      clip.keys.swap(keys);clip.after.swap(changed);
      clip.write(p,clip.after);
      if(std::memcmp(p,clip.after.data(),clip.after.size())) {clip.write(p,clip.before);return false;}
      if(initial)COMBO_LOG("paused pose: "+sprite+" F"+std::to_string(frame+1)+" active");
      last=target;corrections=0;lastResidual=10.f;
      settling=0;
      return true;
    }
  } still;
  // Express a mounted local key in the captured joint's parent basis.
  // A uniform sign reversal cancels between parent and child.
  static pose_guide::V legAxis(weapon_pose::Q key,int mirror,int i){
    return pose_guide::keyAxis(key,mirror,i);
  }
  constexpr int anyLegMirror=-2;
  // Accept a baked leg key only when blending both mounted keys reproduces
  // this joint's observed local orientation. Camera motion has no effect.
  static bool fitLegSource(const pose_guide::Joint& joint,const pose_guide::Joint& basis,
      weapon_pose::Q a,weapon_pose::Q b,double weight,pose_guide::Joint& out,int requiredMirror=anyLegMirror,
      pose_guide::LegPair* keys=nullptr,unsigned* orientations=nullptr){
    namespace pg=pose_guide;
    if(!joint.ok || !basis.ok || joint.reflected!=basis.reflected || weight<=0 || weight>=1000)return false;
    const double x=1.-weight*.001,y=weight*.001*(a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w<0?-1.:1.);
    const auto q=weapon_pose::unit({x*a.x+y*b.x,x*a.y+y*b.y,x*a.z+y*b.z,x*a.w+y*b.w});
    pg::Joint found{};
    // A declared script weight can use any unambiguous orientation. For an
    // inferred weight every measured joint must support the same reflection.
    const float tolerance=requiredMirror==anyLegMirror ? .001f : .00008f;
    bool ambiguous=false;
    unsigned matches=0;
    int chosen=anyLegMirror;
    for(int mirror=-1;mirror<3;mirror++){
      if(requiredMirror!=anyLegMirror && requiredMirror!=mirror)continue;
      bool match=true;
      pg::Joint source{};
      for(int i=0;i<3;i++){
        auto v=legAxis(q,mirror,i);
        const auto predicted=basis.axis[0]*v.x+basis.axis[1]*v.y+basis.axis[2]*v.z;
        source.axis[i]=legAxis(a,mirror,i);
        if(!source.axis[i].finite() || !predicted.finite() || !joint.axis[i].finite() ||
           (predicted-joint.axis[i]).length()>tolerance){match=false;break;}
      }
      if(!match)continue;
      matches|=1u<<(mirror+1);chosen=mirror;
      if(found.ok)for(int i=0;i<3;i++)
        if((source.axis[i]-found.axis[i]).length()>tolerance)ambiguous=true;
      found=source;found.ok=true;found.reflected=joint.reflected;
    }
    if(orientations)*orientations=matches;
    if(!found.ok || ambiguous)return false;
    if(keys && !(matches&(matches-1)))*keys={a,b,chosen};
    out=found;return true;
  }
  using LegKeys=std::array<weapon_pose::Q,6>;
  // For normalized quaternion interpolation the distances from the measured
  // rotation matrix to the two endpoint matrices are proportional to t and
  // 1-t. Fit one weight across both legs. Confirm every local rotation before
  // changing the guide. Stationary or ambiguous captures keep the old path.
  static void inferLegBlend(pose_guide::Sample& sample,const LegKeys& from,const LegKeys& to){
    namespace pg=pose_guide;
    // Squared distances between rotation matrices. Require at least two
    // changing joints and enough total motion to resolve a thousandth.
    constexpr float minJointSpan=.01f*.01f,minCombinedSpan=.04f*.04f;
    int accepted=0;
    float measured=0;
    std::array<pg::Joint,6> verified{};
    std::array<pg::LegPair,6> pairs{};
    for(int mirror=-1;mirror<3;mirror++){
      float numerator=0,denominator=0;
      int moving=0;
      for(int j=8;j<pg::legEnd;j++){
        const auto& joint=sample.joints[j];
        const auto& parent=sample.joints[pg::parent[j]];
        if(!joint.ok || !parent.ok || joint.reflected!=parent.reflected)return;
        float da=0,db=0,span=0;
        for(int k=0;k<3;k++){
          const auto v=joint.axis[k];
          const pg::V observed{v.dot(parent.axis[0]),v.dot(parent.axis[1]),v.dot(parent.axis[2])};
          const auto a=legAxis(from[j-8],mirror,k),b=legAxis(to[j-8],mirror,k);
          if(!observed.finite() || !a.finite() || !b.finite())return;
          da+=(a-observed).dot(a-observed);db+=(b-observed).dot(b-observed);
          span+=(a-b).dot(a-b);
        }
        if(span<minJointSpan)continue;
        ++moving;
        const float left=std::sqrt(da),total=left+std::sqrt(db);
        numerator+=left*total;denominator+=total*total;
      }
      if(moving<2 || denominator<minCombinedSpan || !std::isfinite(denominator))continue;
      // Check the unrounded fit against all six rotations. Rounding first
      // can reject a moving pose by more than the orientation tolerance.
      const float fraction=numerator/denominator;
      if(!(fraction>0.f && fraction<1.f))continue;
      const int weight=int(std::lround(1000.f*fraction));
      if(weight<=0 || weight>=1000)continue;
      std::array<pg::Joint,6> source{};
      std::array<pg::LegPair,6> keys{};
      int j=8;
      for(;j<pg::legEnd;j++)
        if(!fitLegSource(sample.joints[j],sample.joints[pg::parent[j]],from[j-8],
                         to[j-8],1000.*fraction,source[j-8],mirror,&keys[j-8]))break;
      if(j<pg::legEnd)continue;
      if(accepted)return;
      accepted=weight;measured=fraction;verified=source;pairs=keys;
    }
    if(accepted){
      sample.blend.weight=accepted;
      sample.blend.measured=measured;
      sample.blend.source=verified;
      sample.blend.keys=pairs;
    }
  }
  static void declaredLegBlend(pose_guide::Sample& sample,const LegKeys& from,const LegKeys& to){
    namespace pg=pose_guide;
    // A knee rotating around a single axis can match two reflections.
    // Use the other five joints only if all six agree on a unique basis.
    unsigned common=15;
    for(int j=8;j<pg::legEnd;++j){
      unsigned candidates=0;
      fitLegSource(sample.joints[j],sample.joints[pg::parent[j]],from[j-8],to[j-8],
        sample.blend.weight,sample.blend.source[j-8],anyLegMirror,&sample.blend.keys[j-8],&candidates);
      common&=candidates;
    }
    if(!common || (common&(common-1)))return;
    int mirror=-1;
    while(common>1){common>>=1;++mirror;}
    for(int i=0;i<6;i++){
      auto& source=sample.blend.source[i];
      // Opposite angles can interpolate to identity. The endpoint then
      // has no individual solution, but the chain can still determine it.
      for(int k=0;k<3;k++)source.axis[k]=legAxis(from[i],mirror,k);
      source.reflected=sample.joints[i+8].reflected;
      source.ok=true;
      sample.blend.keys[i]={from[i],to[i],mirror};
    }
  }
  static void readLegSource(unsigned id,const std::string& fighter,pose_guide::Sample& sample){
    namespace pg=pose_guide;
    if(!id || sample.shadowBody || sample.provisional ||
       fighter=="BED" || pose::testingLeg() || sample.sprite.empty() || sample.blend.next.empty())return;
    // Game thread only. Keep no package data or pointers after the read.
    struct Entry {
      unsigned id=0;
      std::string fighter,sprite,next;
      LegKeys from{},to{};
      bool ready=false;
    };
    static Entry last{};
    if(last.id!=id || last.fighter!=fighter || last.sprite!=sample.sprite || last.next!=sample.blend.next){
      last={id,fighter,sample.sprite,sample.blend.next};
      auto read=[&](const std::string& sprite,LegKeys& keys){
        StillPose src;
        std::vector<int> parent;
        if(!src.read(fighter,sprite,&parent) || parent.size()!=src.bones.size())return false;
        weapon_pose::Layout layout;
        const int t=src.key*5;
        if(!layout.parse(src.source,int(src.bones.size())) || t<0 || t>=layout.endFrame)return false;
        for(int j=8;j<pg::legEnd;++j){
          auto it=std::find(src.bones.begin(),src.bones.end(),"G_"+std::string(pose::bones[j]));
          if(it==src.bones.end())return false;
          const int n=int(it-src.bones.begin()),p=parent[n];
          if(p<0 || p>=int(parent.size()) || src.bones[p]!=(j<10?"G_pelvis":"G_"+std::string(pose::bones[pg::parent[j]])))return false;
          weapon_pose::Channel rot;
          if(!layout.channel(src.source,n,1,rot) || rot.values.empty())return false;
          const auto v=rot.sample(t,true);
          if(!v.finite() || v.dot(v)>1.00001f)return false;
          keys[j-8]=weapon_pose::quat(v);
        }
        return true;
      };
      last.ready=read(sample.sprite,last.from) && read(sample.blend.next,last.to);
    }
    if(!last.ready)return;
    if(!sample.blend.weight){
      inferLegBlend(sample,last.from,last.to);
      return;
    }
    declaredLegBlend(sample,last.from,last.to);
  }
  int stillLimb=0;
  void findStreak(int side,const SideView& view,const pose_guide::Sample& sample) {
    namespace pf=pose::follow;
    auto p=pose::inspect(view,sample.frame);
    if(!p.error.empty())return;
    auto c=ctx();
    const auto candidates=pf::spawns(c,p);
    if(candidates.size()>8)return;
    // During Hold fight the live effect identifies its own phase.
    // Permanent edits still require the strict script and timing checks.
    std::vector<std::string> names;
    auto links=[&](const ops::Bytes& bytes,bool player) {
      int cell=-1;
      for(auto off:ops::lineStarts(c,bytes)) {
        if(off+4>bytes.size())break;
        const auto* ptr=bytes.data()+off;
        int op=ops::rd(ptr);
        if(player && op==2 && ++cell>p.draft.first)break;
        if(ops::sizeOf(c,op)!=36 || off+36>bytes.size())continue;
        auto instruction=ops::nameOf(c,op);
        if(instruction!="linkParticle" && instruction!="linkParticleWithArg2")continue;
        auto n=ops::cstr(ptr+4,32);
        if(n.empty() || std::find(names.begin(),names.end(),n)!=names.end())continue;
        names.push_back(n);
        if(names.size()>64)break;
      }
    };
    links(p.before,true);
    for(const auto& spawn:candidates) {
      if(spawn.index>p.draft.first)continue;
      UnitCode obj;std::string why;
      if(!unitNow(side,view.move_owner,"obj:"+spawn.name,obj,why) || obj.kind!=kObjState)continue;
      links(obj.code,false);
    }
    if(!names.empty() && names.size()<=64)pf::bindStreak(sample,view.move_owner,names,stillLimb);
  }
  void clearStill() {
    pose::follow::releaseStreak();
    if(still.capture)still.restore();
    stillState=0;
  }
  void driveStill(const View& v,asw_entity* const ents[2]) {
    StillRequest req;
    {std::lock_guard<std::mutex> guard(stillMutex);req=desiredStill;}
    auto& timeline=Timeline::instance();
    if(!req.capture || req.playing==req.wanted || legActive || !g_open || !timeline.isPaused() ||
       timeline.canAdvanceFrame() || GetTickCount64()-req.time>300 || pose_guide::active()<0) {clearStill();return;}
    const auto h=pose_guide::history();
    int i=h.side;
    if(h.id!=req.capture || i<0 || i>=2 || h.waiting || h.detached || h.unavailable || !ents[i] ||
       previewNexus(i, ents[i]) || h.last!=req.frame || h.last<0 || h.last>=int(h.frames.size()) || !h.frames[h.last] || h.frames[h.last]->applied!=req.playing) {clearStill();return;}
    const auto& s=v.side[i];
    if(!s.present || s.object>=0 || s.state!=h.move || s.selected!=s.state || s.move_owner!=h.fighter ||
       s.sel_frames.now!=req.frame || s.sprite!=h.frames[h.last]->sprite) {clearStill();return;}
    if(h.fighter=="BED"){
      const auto& base=*h.frames[h.last];
      const auto& other=v.side[1-i];
      if(!combo_trials::trainingMode() || combo_trials::stockFight() || s.chr!="BED" ||
         !ents[1-i] || !other.present || other.move_owner.empty() || other.move_owner=="BED" || base.provisional){
        clearStill();stillState=-1;return;
      }
      if(!still.machine || still.capture!=req.capture || still.frame!=req.frame ||
         still.project!=mod_projects::current.load() || still.sprite!=s.sprite || still.playing!=req.playing){
        clearStill();still.capture=req.capture;still.frame=req.frame;still.sprite=s.sprite;
        still.project=mod_projects::current.load();still.playing=still.last=req.playing;
        still.machine=std::make_unique<PausedMachine>();
      }
      if(still.last!=req.wanted){
        still.last=req.wanted;
        if(!still.machine->put(s.sel_frames.bodySamples.resolve(s.sprite),base,req.wanted)){
          stillState=-1;return;
        }
        still.checkAt=GetTickCount64()+200;
        stillState=1;
      }else if(stillState>0 && still.checkAt && GetTickCount64()>=still.checkAt){
        still.checkAt=0;
        pose_guide::Sample measured;
        if(!pose_guide::measure(i,h.fighter,measured) || !PausedMachine::matches(base,measured,req.wanted)){
          if(!still.machine->preview.release())COMBO_LOG("paused machine: clip changed, skipped");
          stillState=-1;
        }
      }
      return;
    }
    const int limb=pose::smearMode(req.capture);
    if(limb!=stillLimb || still.capture!=req.capture || still.frame!=req.frame || still.project!=mod_projects::current.load() || still.sprite!=s.sprite || still.playing!=req.playing) {
      clearStill();still.capture=req.capture;still.frame=req.frame;still.sprite=s.sprite;still.project=mod_projects::current.load();
      still.playing=still.last=req.playing;
      stillLimb=limb;findStreak(i,s,*h.frames[h.last]);
      const auto& blend=h.frames[h.last]->blend;
      const auto& keys=s.sel_frames.bodySamples;
      auto body=keys.resolve(s.sprite);
      if(blend.weight>0 && blend.weight<1000)still.pairedKey=pose::pairedSample(body,keys.resolve(blend.next));
      if(!keys.loaded && h.fighter=="RAM" && h.move=="NmlAtk6D" && body=="ram213_01" && !blend.weight)
        body=pose::bodySample(pose::inspectAnimation(s),std::move(body));
      if(!still.read(h.fighter,body)) {still.last=req.wanted;still.source.clear();stillState=-1;return;}
    }
    if(still.last==req.wanted) {
      if(stillState>0 && still.settling){
        pose_guide::Sample measured;
        if(!pose_guide::measure(i,h.fighter,measured) || !still.verifyStill(*h.frames[h.last],measured)){
          if(auto* ptr=still.clip.find(still.clip.after,false))still.clip.write(ptr,still.clip.before);
          still.clip.keys.clear();still.clip.after=still.clip.before;
          still.source.clear();still.settling=0;stillState=-1;
          pose::follow::releaseStreak();
          COMBO_LOG("paused pose: "+s.sprite+" blend not verified, guide only");return;
        }
      }
      if(stillState>0 && still.checkAt && GetTickCount64()>=still.checkAt) {
        still.checkAt=0;
        pose_guide::Sample actual;
        const auto& base=*h.frames[h.last];
        if(pose_guide::measure(i,h.fighter,actual)){
          pose_guide::tracePose("guide",base,pose_guide::rotate(base,req.wanted),h.last);
          pose_guide::tracePose("live",actual,actual.joints,h.last);
          // Resolving the named clip is insufficient if the actor is still
          // displaying another sample. Leave the requested key untouched.
          if(!base.shadowBody && !base.blend.weight && !still.paired &&
             pose_guide::unchangedControls(base,actual,req.wanted)) {
            if(auto* ptr=still.clip.find(still.clip.after,false)){
              still.clip.write(ptr,still.clip.before);
              still.clip.keys.clear();still.clip.after=still.clip.before;
            }
            pose::follow::releaseStreak();
            stillState=-2;
            COMBO_LOG("paused pose: "+s.sprite+" unchanged joint, guide only");
            return;
          }
        }
      }
      if(stillState>0)stillState=pose::follow::moveStreak(*h.frames[h.last],i,h.fighter,false)?2:1;
      return;
    }
    if(still.source.empty() || !still.put(req.wanted)) {
      if(!still.clip.keys.empty()) {
        if(auto* p=still.clip.find(still.clip.after,false))still.clip.write(p,still.clip.before);
        still.clip.keys.clear();still.clip.after=still.clip.before;
      }
      pose::follow::releaseStreak();
      if(stillState.load()!=-1)COMBO_LOG("paused pose: "+s.sprite+" F"+std::to_string(req.frame+1)+" guide only, clip edit failed");
      still.last=req.wanted;stillState=-1;return;
    }
    still.checkAt=GetTickCount64()+200;
    const auto& frozen=*h.frames[h.last];
    // Scripted arm angles are applied after blending. Verify the temporary
    // paused approximation separately from the unchanged exported values.
    if(frozen.shadowBody || still.paired || (frozen.blend.weight && std::equal(req.playing.begin()+8,req.playing.end(),req.wanted.begin()+8)))
      still.settling=2;
    stillState=pose::follow::moveStreak(*h.frames[h.last],i,h.fighter,true)?2:1;
  }


  // A single published control belongs to this capture and sprite only.
  // Both preview and export use the same local grip delta.
  namespace wp=weapon_pose;
  std::mutex handMutex;
  unsigned handCapture=0;
  std::map<std::string,int> handOverrides;
  std::atomic<int> handStatus{0}; // 1/2 left/right, 3 independent, negative means unavailable
  int handMode(unsigned id,const std::string& sprite){
    std::lock_guard<std::mutex> lock(handMutex);
    auto it=handOverrides.find(sprite);
    return id==handCapture && it!=handOverrides.end()?it->second:0;
  }
  bool readWeaponPair(const std::string& path,bake::Bytes& a,bake::Bytes& b){
    auto w=L"../../../RED/Content/"+std::wstring(path.begin(),path.end());
    return pak_mount::readFile(w+L".uasset",a) && pak_mount::readFile(w+L".uexp",b);
  }
  // Paths are constrained to known animation families for both loading and
  // project import. File presence alone doesn't mean a prop is held.
  struct Family {const char* folder;const char* suffix;const char* rig;};
  constexpr Family weaponFamilies[]={
    {"weapon","weapon","weapon"},{"weaponsp","weaponsp","weaponsp"},
    {"spweapon","spweapon","spweapon"},{"spweaponswing","spweaponswing","spweaponswing"},
    {"spweaponslide","spweaponslide","spweaponslide"},{"spweapongimmick","spweapongimmick","spweapongimmick"},
    {"weapon_L","weapon_L","weapon_l"},{"weapon_R","weapon_R","weapon_r"},
    {"weaponL","weaponl","weapon_l"},{"weaponR","weaponr","weapon_r"}
  };
  std::string foldedWeapon(std::string s){
    for(auto& x:s)if(x>='A' && x<='Z')x+='a'-'A';
    return s;
  }
  struct WeaponData {
    wp::Clip asset;
    std::string path,part;
    struct Branch {int id;std::string name;bool automatic;};
    std::vector<Branch> branches;
    bool load(const std::string& who,const std::string& stem,const Family& f){
      if(who.size()!=3 || who.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos)return false;
      auto lower=foldedWeapon(who);
      const auto root="Chara/"+who+"/Costume01/";
      bake::Package sk;bake::Bytes a,b;std::string why;
      auto& seq=asset.package;part=f.suffix;
      path=root+"Animation/Default/"+f.folder+"/"+stem+"_"+part+"01";
      auto skName=lower+"_"+f.rig+"_Skeleton";
      if(!readWeaponPair(path,a,b) || !seq.parse(a,b,why))return false;
      auto linked=[&](const std::string& name){
        const auto folded=foldedWeapon(name);
        return std::any_of(seq.names.begin(),seq.names.end(),[&](const auto& n){return foldedWeapon(n.s)==folded;});
      };
      if(!linked(skName) && part=="weapon")skName=lower+"_weaponSingle_Skeleton";
      if(!linked(skName) || !readWeaponPair(root+"Mesh/"+skName,a,b) || !sk.parse(a,b,why) ||
         !readWeaponPair(root+"Animation/Default/body/"+stem+"_body01",a,asset.sourceBody))return false;
      std::vector<std::string> names;std::vector<int> parents;
      if(!leg_bake::skeleton(sk,names,&parents))return false;
      const bool single=std::count(parents.begin(),parents.end(),0)==1;
      for(size_t i=1;i<parents.size();++i)if(parents[i]==0 && !names[i].empty()){
        auto name=foldedWeapon(names[i]);
        auto has=[&](const char* v){return name.find(v)!=std::string::npos;};
        if(has("saya") || has("minion") || has("outline") || has("toge") || has("chain"))continue;
        bool gripped=has("grip") || has("_sword_") || has("weapon_cons");
        bool manual=has("weapon_controller") || has("weapon_attach") || has("oke_base") ||
                    has("wep_root_") || name=="g_arm1_" || name=="g_arm2_";
        if(!single && !gripped && !manual)continue;
        if(!asset.prepare(int(names.size()),int(i)))continue;
        branches.push_back({int(i),names[i],single||gripped});
      }
      if(branches.empty() || branches.size()>8 || !asset.prepare(int(names.size()),branches.front().id))return false;
      path=animationCase(seq,"/Game/"+path).substr(6);
      return true;
    }
    std::string label(const Branch& b)const{return part+" / "+b.name;}
    bool choose(int id){
      if(asset.branch==id)return true;
      if(!asset.track.readFrom(asset.weapon,asset.package.uexp,id))return false;
      asset.branch=id;return true;
    }
    using Edits=std::map<int,std::map<int,wp::Transform>>;
    Edits edits;
    // Plan every part in a scratch copy. A held key may be changed only
    // if its users agree. Check every sprite against the plan, including
    // those outside the edit, for spill into a neighbouring sample.
    template<class Buffer> bool planReplay(Buffer& out)const{
      if(edits.empty())return false;
      const auto& b=asset.package.uexp;
      const auto& l=asset.weapon;
      if(l.first>=l.end || l.end>b.size() || l.n<=0 || l.map+4*l.n>l.first)return false;
      auto scratch=b;
      wp::ReplayKeys staged;
      Buffer clip{};
      const auto full="/Game/"+path+"."+path.substr(path.rfind('/')+1);
      clip.path.assign(full.begin(),full.end());
      clip.trackMap.assign(b.begin()+l.map,b.begin()+l.map+4*l.n);
      for(const auto& [id,changes]:edits){
        wp::Track original;
        if(changes.empty() || !original.readFrom(l,b,id))return false;
        for(const auto& [t,x]:changes){
          if(t<0 || t>=l.endFrame || t%5 || !wp::valid(x))return false;
          auto value=x*original.at(t);
          if(!wp::valid(value))return false;
          for(int kind=0;kind<2;++kind){
            const auto& c=kind?original.rot:original.pos;
            auto v=kind?wp::xyz(value.r):value.p;
            if(kind && x.r.x==0 && x.r.y==0 && x.r.z==0)v=c.sample(t,true);
            if(!staged.stage(c,t,v,l.data,l.end,scratch))return false;
          }
        }
      }
      if(!staged.changed(b,scratch,l.first,clip.keys))return false;
      for(const auto& [id,changes]:edits){
        wp::Track original,now;
        if(!original.readFrom(l,b,id) || !now.readFrom(l,scratch,id))return false;
        for(int t=0;t<l.frames && t<=l.endFrame;t+=5){
          auto expected=original.at(t);
          if(auto it=changes.find(t);it!=changes.end())expected=it->second*expected;
          else {
            for(int kind=0;kind<2;kind++){
              auto a=(kind?original.rot:original.pos).sample(t,kind!=0);
              auto b=(kind?now.rot:now.pos).sample(t,kind!=0);
              if(std::memcmp(&a,&b,12))return false;
            }
          }
          if(!wp::serializedNear(now.at(t),expected))return false;
        }
      }
      clip.before.assign(b.begin()+l.first,b.begin()+l.end);
      clip.after.assign(scratch.begin()+l.first,scratch.begin()+l.end);
      if(clip.before==clip.after)return false;
      out=std::move(clip);return true;
    }


    bool build(bake::Bytes& a,bake::Bytes& b,std::string& why){
      if(edits.empty())return false;
      const auto original=asset.package.uexp;
      auto prior=asset.weapon;
      for(auto& [id,changes]:edits){
        if(!choose(id) || !asset.cook(changes,a,b,why))return false;
        bake::Package next;
        if(!next.parse(a,b,why))return false;
        asset.package=std::move(next);
        if(!asset.prepare(asset.bones,id))return false;
      }
      // Verify raw channels of every unaffected bone (including scale).
      // Decorations may have valid curves that do not follow the fighter's
      // five-sample grid, so validate their bytes rather than resampling them.
      const auto& fresh=asset.weapon;
      if(fresh.ids!=prior.ids || fresh.scales!=prior.scales || fresh.frames!=prior.frames){
        why="Weapon layout changed.";return false;
      }
      for(auto [bone,index]:prior.ids){
        auto it=edits.find(bone);
        for(int part=it==edits.end()?0:2;part<(prior.scales?3:2);part++){
          size_t offset=part==2?16*prior.n+8*index:16*index+8*part;
          int oldOff=wp::read(original,prior.first+offset),newOff=wp::read(b,fresh.first+offset);
          int count=wp::read(original,prior.first+offset+4);
          if(oldOff<0 || newOff<0 || count<1 || count>prior.frames ||
             count!=wp::read(b,fresh.first+offset+4)){why="Channel table changed.";return false;}
          const size_t size=size_t(count)*(12+(count>1?prior.step:0));
          if(prior.data+oldOff+size>prior.end || fresh.data+newOff+size>fresh.end ||
             std::memcmp(original.data()+prior.data+oldOff,b.data()+fresh.data+newOff,size)){
            why="An unrelated channel changed.";return false;
          }
        }
        if(it==edits.end())continue;
        wp::Track old,now;
        if(!old.readFrom(prior,original,bone) || !now.readFrom(fresh,b,bone)){why="Cannot reread the grip.";return false;}
        for(int t=0;t<prior.frames && t<=prior.endFrame;t+=5){
          auto expected=old.at(t);
          if(auto e=it->second.find(t);e!=it->second.end())expected=e->second*expected;
          if(!wp::serializedNear(now.at(t),expected)){why="Combined grip verification failed.";return false;}
        }
      }

      return true;
    }
  };
  // Record choices only under this editor capture. No asset data crosses threads.
  std::map<std::string,std::vector<std::string>> partList;
  unsigned partCapture=0;
  struct WeaponSet {
    std::vector<WeaponData> items;
    wp::BodyRig rig;
    bool tried=false,ready=false;
    // At a sprite transition the sampled mesh can still show the previous
    // pose. Bind at the authored time on the same body clip as the weapon.
    bool neutralAt(const std::string& who,int t,const pose_guide::Sample* captured,pose_guide::Sample& out){
      if(!tried){
        tried=true;
        auto lower=foldedWeapon(who);
        auto mesh="Chara/"+who+"/Costume01/Mesh/";
        for(auto path:{mesh+lower+"_body_Skeleton",mesh+lower+"/"+lower+"_body_Skeleton"}){
          bake::Package sk;bake::Bytes a,b;std::string why;
          if(readWeaponPair(path,a,b) && sk.parse(a,b,why) && rig.load(sk)){ready=true;break;}
        }
      }
      if(ready && !items.empty() && rig.sample(items.front().asset,t,out))return true;
      if(!captured || !captured->hasRoot)return false;
      out=*captured;out.joints=pose_guide::rotate(*captured,{});out.applied={};return true;
    }
    bool load(const std::string& who,const std::string& stem){
      items.clear();tried=ready=false;rig={};
      for(auto& f:weaponFamilies){
        WeaponData data;
        if(data.load(who,stem,f))items.push_back(std::move(data));
      }
      return !items.empty();
    }
    struct Pick {int member,bone;wp::Binding link;};
    std::vector<Pick> bind(const pose_guide::Sample& s,int t,int mode,unsigned id){
      std::vector<Pick> matches;
      std::vector<std::string> labels;
      for(auto& file:items)for(auto& branch:file.branches)labels.push_back(file.label(branch));
      std::lock_guard<std::mutex> lock(handMutex);
      if(partCapture!=id){partCapture=id;partList.clear();}
      partList[s.sprite]=labels;
      if(mode==wp::Independent)return matches;
      int index=-1;
      for(auto& file:items){
        ++index;
        for(auto& branch:file.branches){
          int choice=mode;
          if(labels.size()>1){
            const auto key=s.sprite+"|"+file.label(branch);
            auto m=handOverrides.find(key);
            bool explicitPart=handCapture==id && m!=handOverrides.end();
            choice=explicitPart?m->second:wp::Automatic;
            // Optional alternatives and floating controllers are opt-in.
            if(choice==wp::Automatic && (!branch.automatic ||
                (index>0 && items.front().part=="weapon")))continue;
          }
          if(choice==wp::Independent || (choice==wp::Automatic && !branch.automatic))continue;
          wp::Binding link;
          if(!file.choose(branch.id)){if(choice!=wp::Automatic)return {};continue;}
          if(!file.asset.bind(s,t,choice,link)){
            if(choice!=wp::Automatic)return {};
            const auto hint=handOverrides.find("|fallback");
            if(labels.size()!=1 || handCapture!=id || hint==handOverrides.end() ||
               (hint->second!=1 && hint->second!=2) || !file.asset.bind(s,t,hint->second,link))continue;
          }
          matches.push_back({index,branch.id,link});
        }
      }
      return matches;
    }
  };

  std::atomic<unsigned> gripRevision{0};
  // Resolve the entire set on the game thread before changing a single
  // channel. Never retain a native pointer across ticks or asset reloads.
  template<class Buffer> bool startReplayBuffers(std::vector<Buffer>& clips){
    if(clips.empty())return false;
    std::vector<uint8_t*> ptrs;
    for(auto& clip:clips){
      auto* ptr=clip.find(clip.before,false);
      if(!ptr || std::find(ptrs.begin(),ptrs.end(),ptr)!=ptrs.end())return false;
      ptrs.push_back(ptr);
    }
    for(size_t i=0;i<clips.size();++i){
      auto& clip=clips[i];clip.write(ptrs[i],clip.after);
      if(std::memcmp(ptrs[i],clip.after.data(),clip.after.size())){
        for(size_t j=0;j<=i;j++)clips[j].write(ptrs[j],clips[j].before);
        return false;
      }
    }
    return true;
  }

  struct GripPreview {
    WeaponSet data;
    std::vector<WeaponSet::Pick> links;
    struct Target {int member;TrainingLeg clip;bool written=false;};
    std::vector<Target> targets;
    std::string sprite;
    unsigned capture=0,revision=0;
    int project=0,time=0,mode=0;
    bool written=false,borrowed=false,ready=false;
    pose_guide::Sample neutral;
    pose::Pose target{};
    void release(){
      bool restored=true;
      for(auto& item:targets)if(item.written){
        auto& clip=item.clip;
        auto* ptr=clip.find(clip.after,false);
        if(ptr)clip.write(ptr,clip.before);else restored=false;
        item.written=false;
      }
      if(written)COMBO_LOG("weapon follow: "+sprite+(restored?" original restored":" clip changed or unloaded"));
      written=false;target={};handStatus=0;
    }
    void reset(){release();*this=GripPreview{};}
    bool bind(const std::string& who,const pose_guide::Sample& s,unsigned id,int choice){
      reset();sprite=s.sprite;capture=id;project=mod_projects::current.load();mode=choice;
      revision=gripRevision.load();
      std::string stem;
      if(!wp::parseSprite(sprite,foldedWeapon(who),stem,time) || !data.load(who,stem)){handStatus=-1;return false;}
      if(!data.neutralAt(who,time,&s,neutral)){handStatus=-2;return false;}
      neutral.sprite=sprite;
      links=data.bind(neutral,time,choice,id);
      if(links.empty()){handStatus=-2;return false;}
      for(const auto& link:links){
        auto& file=data.items[link.member];
        if(!file.choose(link.bone)){handStatus=-2;return false;}
        auto& asset=file.asset;
        if(!asset.track.isolated(time,asset.weapon.endFrame))borrowed=true;
        if(!targets.empty() && targets.back().member==link.member)continue;
        const auto& b=asset.package.uexp;const auto& l=asset.weapon;
        const auto full="/Game/"+file.path+"."+file.path.substr(file.path.rfind('/')+1);
        Target item{};item.member=link.member;auto& clip=item.clip;
        clip.path.assign(full.begin(),full.end());
        clip.trackMap.assign(b.begin()+l.map,b.begin()+l.map+4*l.n);
        clip.before.assign(b.begin()+l.first,b.begin()+l.end);
        targets.push_back(std::move(item));
      }
      ready=true;return true;
    }
    void show(const pose::Pose& wanted){
      if(!ready || (written && wanted==target))return;
      struct Draft {bake::Bytes result;std::vector<size_t> keys;uint8_t* ptr=nullptr;};
      std::vector<Draft> updates(targets.size());
      auto posed=pose_guide::rotate(neutral,wanted);
      int hands=0;
      for(size_t j=0;j<targets.size();++j){
        auto& item=targets[j];auto& clip=item.clip;
        auto& file=data.items[item.member];auto& edit=updates[j];
        edit.result=clip.before;
        for(auto& part:links)if(part.member==item.member){
          wp::Transform x;
          if(!part.link.delta(posed,x)){release();handStatus=-2;return;}
          bool moved=!wp::same(x,{});
          if(moved)hands|=part.link.guided?3:(1<<part.link.hand);
          bake::Bytes changed;std::vector<size_t> keys;
          if(!file.choose(part.bone) || !file.asset.preview(time,x,changed,keys)){release();handStatus=-1;return;}
          for(auto k:keys){
            if(k+12>edit.result.size() || std::find(edit.keys.begin(),edit.keys.end(),k)!=edit.keys.end()){
              release();handStatus=-1;return;
            }
            edit.keys.push_back(k);
            if(moved)std::memcpy(edit.result.data()+k,changed.data()+k,12);
          }
        }
        if(!item.written && edit.result==clip.before)continue;
        edit.ptr=clip.find(item.written?clip.after:clip.before,false);
        if(!edit.ptr){release();ready=false;handStatus=-3;return;}
      }
      if(!hands){release();handStatus=3;return;}
      // All buffers must be checked before writing even the first part.
      for(size_t j=0;j<targets.size();++j){
        auto& item=targets[j];auto& edit=updates[j];if(!edit.ptr)continue;
        auto& clip=item.clip;clip.keys=std::move(edit.keys);
        clip.write(edit.ptr,edit.result);
        if(std::memcmp(edit.ptr,edit.result.data(),edit.result.size())){
          clip.write(edit.ptr,clip.before);item.written=false;
          release();ready=false;handStatus=-3;return;
        }
        clip.after.swap(edit.result);item.written=clip.after!=clip.before;
      }
      if(!written)COMBO_LOG("weapon follow: "+sprite+" following "+(hands==3?"both hands":hands==1?"left hand":"right hand")+(borrowed?" (paused only)":""));
      written=true;target=wanted;handStatus=hands==3?(borrowed?7:6):hands+(borrowed?3:0);
    }
  } grip;

  std::atomic<bool> replayRunning{false},stopReplay{false};
  struct WeaponReplay {
    std::vector<TrainingLeg> clips;
    unsigned revision=0;
    int project=0,side=-1;
    std::string fighter,state;
    ops::Bytes code;
    void reset(){
      if(replayRunning.exchange(false)){
        bool restored=true;
        for(auto& clip:clips){
          if(auto* p=clip.find(clip.after,false))clip.write(p,clip.before);
          else restored=false;
        }
        COMBO_LOG(std::string("weapon replay: ")+(restored?"restored":"changed or unloaded clip skipped"));
      }
      *this=WeaponReplay{};
    }
    bool drive(const View& v,asw_entity* const ents[2]){
      if(side<0)return false;
      const auto& s=v.side[side];
      const auto& other=v.side[1-side];
      if(!g_open || !combo_trials::trainingMode() || combo_trials::stockFight() ||
         pose_guide::active()!=side || legActive || !ents[side] || previewNexus(side, ents[side]) ||
         !s.present || !other.present || other.chr.empty() || other.chr==fighter || s.chr!=fighter ||
         s.object>=0 || s.selected!=state || s.move_owner!=fighter || s.sel_code!=code ||
         revision!=gripRevision.load() || project!=mod_projects::current.load()){
        if(!replayRunning)g_smsg="Select the applied move in Training against a different fighter.";
        reset();return false;
      }
      if(replayRunning)return true;
      if(!startReplayBuffers(clips)){
        g_smsg="Cannot preview every weapon clip live. Use Export with weapon.";
        reset();return false;
      }
      replayRunning=true;
      if(g_smsg=="Checking weapon clips...")g_smsg.clear();
      // Playback starts one tick after Apply. Keep the result visible,
      // especially if the effect was left untouched.
      if(g_smsg.empty() && v.status.find("Smear ")!=std::string::npos &&
         v.status.find("Weapon replay active.")==std::string::npos)
        g_smsg=v.status;
      if(!g_smsg.empty())g_smsg+=" ";
      g_smsg+="Weapon replay active. Shared clips also change until stopped.";
      COMBO_LOG("weapon replay: started "+state+" clips="+std::to_string(clips.size()));
      return true;
    }
  } weaponReplay;

  void driveGrip(const View& v,asw_entity* const ents[2]){
    int i=pose_guide::active();
    if(i<0 || i>1 || !ents[i] || legActive || !combo_trials::trainingMode() || combo_trials::stockFight()){
      grip.reset();return;
    }
    const auto& s=v.side[i];
    if(!s.present || s.object>=0 || s.state!=s.selected || s.sel_frames.now<0 || s.move_owner.empty() || s.move_owner=="BED" ||
       s.move_owner==v.side[1-i].chr || previewNexus(i, ents[i])){grip.release();return;}
    const auto h=pose_guide::history();
    if(h.side!=i || h.fighter!=s.move_owner || h.move!=s.state || h.last!=s.sel_frames.now ||
       h.last<0 || h.last>=int(h.frames.size()) || !h.frames[h.last] || h.frames[h.last]->sprite!=s.sprite ||
       h.detached || h.unavailable){grip.release();return;}
    const auto& sample=*h.frames[h.last];
    {
      std::lock_guard<std::mutex> guard(stillMutex);
      if(desiredStill.capture!=h.id || desiredStill.frame!=h.last || GetTickCount64()-desiredStill.time>300){
        grip.release();return;
      }
    }
    // Still previews are temporary. Playback is owned exclusively by
    // WeaponReplay and must never inherit the last paused grip.
    if(!Timeline::instance().isPaused() || Timeline::instance().canAdvanceFrame()){
      grip.release();return;
    }
    const auto& wanted=(still.capture==h.id && still.frame==h.last && stillState>0)?still.last:sample.applied;
    if(wanted==pose::Pose{}){grip.release();return;}
    int mode=handMode(h.id,s.sprite);
    if(mode==wp::Independent){grip.reset();handStatus=3;return;}
    const bool held=Timeline::instance().isPaused() && !Timeline::instance().canAdvanceFrame();
    if(grip.capture!=h.id || grip.project!=mod_projects::current.load() || grip.sprite!=s.sprite || grip.mode!=mode || grip.revision!=gripRevision.load()){
      grip.reset();
      if(!held)return;
      if(!grip.bind(h.fighter,sample,h.id,mode)){COMBO_LOG("weapon follow: "+s.sprite+" no verified grip");return;}
    }
    if(grip.borrowed && !held){grip.release();return;}
    grip.show(wanted);
  }


  bool finishLegTrial(bool user=false) {
    if(!legActive.load())return false;
    const bool machine=legTrial.previewPlan.fighter=="BED";
    bool restored=false;
    if(machine){
      restored=machineTrial.release();
      machineTrial={};
    }else{
      auto* data=legTrial.find(legTrial.after);
      if(data)legTrial.write(data,legTrial.before);
      restored=data && !std::memcmp(data,legTrial.before.data(),legTrial.before.size());
    }
    COMBO_LOG(std::string("training leg: ")+(restored?"original restored":"clip gone or changed, no write"));
    if(restored)pose_guide::invalidateLegReplay(legTrial.capture);
    if(user) {
      g_smsg=restored?(machine?"Original machine pose restored.":legTrial.previewPlan.armAnimation?"Original upper body animation restored.":"Original leg animation restored."):"Clip changed or unloaded. No further edit made.";
      if(restored && pose_guide::active()>=0 && Timeline::instance().isPaused()) {
        pose_guide::catchAt(legTrial.frame);
        Timeline::instance().setPaused(false);
      }
    }
    legTrial={};legActive=false;return restored;
  }
  // A borrowed rotation must be gone before advancing to the next
  // fighting-game tick. Never resize or replace a live animation buffer.
  bool releaseBorrowed(){
    if(!machineTrial.stem.empty())return machineTrial.release();
    if(legTrial.borrowed.empty() || legTrial.keys.empty())return true;
    auto* ptr=legTrial.find(legTrial.after,false);
    if(!ptr)return false;
    legTrial.write(ptr,legTrial.before);
    if(std::memcmp(ptr,legTrial.before.data(),legTrial.before.size()))return false;
    for(auto at:legTrial.keys)std::memcpy(legTrial.after.data()+at,legTrial.before.data()+at,12);
    legTrial.keys.clear();legTrial.borrowedSprite.clear();
    return true;
  }
  void driveBorrowed(const View& v,asw_entity* const ents[2]){
    const bool machine=!machineTrial.stem.empty();
    if(!legActive || (!machine && legTrial.borrowed.empty()))return;
    const int i=legTrial.side;
    auto stop=[machine](){
      const bool arm=legTrial.previewPlan.armAnimation;
      finishLegTrial();
      g_smsg=machine?"Machine preview ended. Capture the move again or use Export machine pose.":
        arm?"Shared preview ended. Use Export pose for an isolated animation.":
        "Shared preview ended. Use Export legs for an isolated animation.";
    };
    if(i<0 || i>1 || !g_open || !combo_trials::trainingMode() || combo_trials::stockFight() ||
       pose_guide::active()!=i || !ents[i] || previewNexus(i, ents[i]) || !ents[1-i]){stop();return;}
    const auto& s=v.side[i];const auto& other=v.side[1-i];
    const auto& p=legTrial.previewPlan;
    if(!s.present || !other.present || other.move_owner.empty() || other.move_owner==p.fighter ||
       s.chr!=p.fighter || s.move_owner!=p.fighter || s.object>=0 ||
       !pose_guide::sameCapture(legTrial.capture)){stop();return;}
    const std::string name=(s.state==p.state && s.selected==p.state && s.sel_code==p.before)?
      pose::sampleId(pose::bodySample(p,s.sprite)):std::string();
    if(machine){
      std::string stem;int t=0;
      const bool selected=wp::parseSprite(name,"bed",stem,t) && stem==machineTrial.stem;
      if(!machineTrial.show(selected?t/5:-1))stop();
      return;
    }
    if(!legTrial.keys.empty() && legTrial.borrowedSprite==name)return;
    if(!releaseBorrowed()){stop();return;}
    auto it=legTrial.borrowed.find(name);
    if(it==legTrial.borrowed.end())return;
    auto* ptr=legTrial.find(legTrial.before,false);
    if(!ptr){stop();return;}
    for(auto& key:it->second){
      legTrial.keys.push_back(key.offset);
      std::memcpy(legTrial.after.data()+key.offset,key.value.data(),12);
    }
    legTrial.write(ptr,legTrial.after);
    if(std::memcmp(ptr,legTrial.after.data(),legTrial.after.size())){
      legTrial.write(ptr,legTrial.before);stop();return;
    }
    legTrial.borrowedSprite=name;
  }

  std::string previewMachine(const SReq& r,MachinePreview&& next) {
    const auto h=pose_guide::history();
    auto& clock=Timeline::instance();
    const int f=r.value-2;
    if(legActive || !clock.isPaused() || clock.canAdvanceFrame() || !combo_trials::trainingMode() ||
       combo_trials::stockFight() || !g_open || !h.id || h.waiting || h.detached || h.unavailable ||
       h.side!=r.side || h.fighter!="BED" || h.move!=r.state || h.last<0 || h.last>=int(h.frames.size()) ||
       !h.frames[h.last] || h.frames[h.last]->provisional || f<0 || f>=int(h.frames.size()))
      return "Pause the machine on this attack before applying.";
    if(!next.ready())return "The loaded machine clips do not match. Use Export machine pose.";
    legTrial={};legTrial.capture=h.id;legTrial.side=r.side;
    legTrial.project=mod_projects::current.load();
    legTrial.previewPlan=r.posePlan;legTrial.frame=f;
    machineTrial=std::move(next);
    pose_guide::rememberClip(h.id,f,legTrial.previewPlan);
    legActive=true;
    pose_guide::catchAt(f);clock.setPaused(false);
    return "Machine preview active. Repeat the attack.";
  }

  std::string previewLeg(const SReq& r,const std::string& clip,const std::string& asset,
                         const bake::Bytes& original,const bake::Bytes& edited,const leg_bake::Stream& stream,
                         const wp::BorrowedFrames& borrowed={}) {
    const auto h=pose_guide::history();
    auto& clock=Timeline::instance();
    if(legActive || !clock.isPaused() || h.side!=r.side || h.fighter!=r.posePlan.fighter ||
       h.move!=r.state || h.last<0 || combo_trials::stockFight() || !g_open)
      return "Pause the attack in Training before previewing the animation.";
    if((stream.keys.empty()==borrowed.empty()) || original.size()!=edited.size() || stream.first>=stream.end || stream.end>original.size())
      return "Couldn't verify the animation keys.";
    TrainingLeg next;
    auto full="/Game/"+asset.substr(std::string("RED/Content/").size())+"."+clip+"_body01";
    next.path.assign(full.begin(),full.end());
    const int mapBytes=leg_bake::read(original,original.size()-20);
    if(mapBytes<=0 || mapBytes>32768 || !stream.map || stream.map+size_t(mapBytes)+12>stream.first)return "Invalid track map.";
    next.trackMap.assign(original.begin()+stream.map,original.begin()+stream.map+mapBytes);
    next.before.assign(original.begin()+stream.first,original.begin()+stream.end);
    next.after.assign(edited.begin()+stream.first,edited.begin()+stream.end);
    auto check=next.before;
    for(auto key:stream.keys) {
      if(key<stream.first || key+12>stream.end)return "Unexpected animation key.";
      next.keys.push_back(key-stream.first);
      std::memcpy(check.data()+key-stream.first,edited.data()+key,12);
    }
    if(check!=next.after || (borrowed.empty() && next.after==next.before))return "No verified change to the animation.";
    for(auto& [sample,keys]:borrowed){
      if(keys.empty())return "No verified key on this sprite.";
      for(auto& key:keys)if(key.offset>next.before.size() || next.before.size()-key.offset<12)
        return "Unexpected animation key.";
      next.borrowed.emplace(pose::sampleId(clip+"_"+std::to_string(sample)),keys);
    }
    next.project=mod_projects::current.load();
    next.capture=h.id;next.side=r.side;next.previewPlan=r.posePlan;
    next.frame=r.value-2;
    if(next.frame<0 || next.frame>=int(h.frames.size()))return "Invalid frame.";
    auto* data=next.find(next.before);
    if(!data)return "Loaded clip doesn't match this export. Fighter unchanged.";
    legTrial=std::move(next);
    legTrial.write(data,legTrial.after);
    if(std::memcmp(data,legTrial.after.data(),legTrial.after.size())) {
      legTrial.write(data,legTrial.before); legTrial={};return "Couldn't verify the applied pose.";
    }
    pose_guide::rememberClip(h.id,legTrial.frame,legTrial.previewPlan);
    legActive=true;
    COMBO_LOG("training leg: applied "+clip+" keys="+std::to_string(legTrial.keys.size())+
      " isolated sprites="+std::to_string(legTrial.borrowed.size())+
      " target F"+std::to_string(legTrial.frame+1));
    pose_guide::catchAt(legTrial.frame);
    clock.setPaused(false);
    return r.posePlan.armAnimation?"Upper body preview active. Repeat the attack.":"Leg preview active. Repeat the attack.";
  }


  // Lower-body rotations are absent from the stock pose graph. Export a
  // separate animation overlay. Never commit an effect-only change live.
  // The same captured, unedited wrists drive the frozen preview and the package.
  // Repeated sprite names share one animation sample even across state commands.
  std::string bakeWeapon(const SReq& r,const std::string& chr,const std::vector<pose::Pose>& rows,
                         std::vector<bake::PakFile>& files,std::string& firstClip,int& count,std::vector<WeaponData>* previewParts=nullptr) {
    const auto& plan=r.posePlan;
    auto history=pose_guide::history();
    if(!plan.weaponCapture || history.id!=plan.weaponCapture || history.fighter!=chr ||
       history.move!=r.state || history.side!=r.side)return "Move changed. Capture the motion again.";
    auto lower=chr;for(auto& c:lower)if(c>='A'&&c<='Z')c+='a'-'A';
    struct Item {std::string sprite;int frame;pose::Pose value;int mode;};
    std::map<std::string,std::map<int,Item>> clips;
    int frame=0;
    for(int i=0;i<int(plan.sprites.size());++i){
      auto off=plan.sprites[i];
      if(off+40>plan.before.size() || i>=int(plan.duration.size()))return "Invalid sprite.";
      std::string sprite=ops::cstr(plan.before.data()+off+4,32),stem;
      int t=0;int j=i-plan.draft.first;
      auto v=j>=0 && j<int(rows.size())?rows[j]:plan.original[i];
      v[0]={};for(int k=8;k<pose::count;k++)v[k]={};
      int mode=handMode(history.id,sprite);
      if(mode==wp::Independent)v={};
      if(v!=pose::Pose{})for(const auto& other:plan.alternateSprites)
        if(pose::sampleId(other)==pose::sampleId(sprite))return sprite+" shares its weapon with the alternate startup.";
      if(wp::parseSprite(sprite,lower,stem,t)){
        auto [it,fresh]=clips[stem].emplace(t,Item{sprite,frame,v,mode});
        if(!fresh && (it->second.value!=v || it->second.mode!=mode))
          return sprite+" repeats. Use one arm pose and grip for both occurrences.";
      }else if(v!=pose::Pose{})return "No weapon clip for "+sprite+". Choose Independent for this pose.";
      frame+=plan.duration[i];
    }
    count=0;
    for(auto& [stem,items]:clips){
      if(std::none_of(items.begin(),items.end(),[](auto& it){return it.second.value!=pose::Pose{};}))continue;
      WeaponSet data;
      if(!data.load(chr,stem))return stem+" has no editable weapon track. Use the regular pose action.";

      for(auto& [t,item]:items){
        if(item.value==pose::Pose{})continue;
        std::shared_ptr<const pose_guide::Sample> sample;
        auto use=[&](const auto& f){if(f && f->sprite==item.sprite && f->hasRoot)sample=f;};
        if(item.frame>=0 && item.frame<int(history.frames.size()))use(history.frames[item.frame]);
        if(!sample)for(const auto& f:history.frames)if(!sample)use(f);
        if(!sample)for(const auto& f:history.reference)if(!sample)use(f);
        pose_guide::Sample neutral;
        if(!data.neutralAt(chr,t,sample.get(),neutral))
          return "Missing wrist data for "+item.sprite+". Play the move with Animation open.";
        neutral.sprite=item.sprite;
        auto links=data.bind(neutral,t,item.mode,history.id);
        if(links.empty())return item.sprite+" needs a grip. Select Left, Right or Independent on that pose.";
        auto posed=pose_guide::rotate(neutral,item.value);
        bool moved=false;
        for(auto& part:links){
          wp::Transform change;
          if(!part.link.delta(posed,change))return "Cannot verify the wrist for "+item.sprite;
          if(wp::same(change,{}))continue;
          data.items[part.member].edits[part.bone][t]=change;moved=true;
        }
        if(moved)++count;
      }
      for(auto& part:data.items){
        if(part.edits.empty())continue;
        if(previewParts){previewParts->push_back(std::move(part));continue;}
        bake::Bytes a,b;std::string why;
        if(!part.build(a,b,why))return stem+" "+part.part+" failed verification. "+why;
        auto path="RED/Content/"+part.path;
        files.push_back({path+".uasset",std::move(a)});
        files.push_back({path+".uexp",std::move(b)});
        if(firstClip.empty())firstClip=stem;
      }
    }
    if(!count)return "The chosen grip did not move. Check its hand or use the regular pose action.";
    return {};
  }


  bool customKeysSeparate(const std::string& chr,const pose::BranchUse& branch);
  std::string exportLegPose(const SReq& r,const std::string& chr,asw_entity* const ents[2],
                            const std::string& effect,const ops::Bytes& visual,const std::string& note) {
    const auto& p=r.posePlan;
    if(!pak_mount::found() || !ents[r.side] || onNexus(ents[r.side]) || chr.size()!=3 ||
       chr.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos)
      return "Animation export needs a standard Training fighter.";
    std::vector<pose::Pose> rows;
    std::string err;
    ops::Bytes upper;
    const bool mechanical=chr=="BED";
    if(p.keysOnly || p.branchScript){
      const auto* col=colOf(ents[r.side]);
      if(mechanical || !col || !col->bodySamples.loaded || col->bodySamples.aliases!=p.bodySamples.aliases ||
         !pose::branchLayout(ctx(),p) || !effect.empty() || !visual.empty() ||
         (!p.armAnimation && pose::changesUpper(p)))
        return "The branch or its animation keys changed. Capture the opening again.";
      if(auto why=pose::validatePose(p);!why.empty())return why;
    }
    if(p.armAnimation){
      if(chr!=p.fighter || (!effect.empty() || !visual.empty()) ||
         (r.value!=0 && (r.value<2 || r.value>=362 || pose::legs(p))))
        return "Use Export body for a combined arm and leg animation.";
      if(auto why=pose::armKeyError(p);!why.empty())return why;
      auto lines=ops::lineStarts(ctx(),p.before);
      for(int i=p.draft.first;i<p.draft.stop;++i)
        if(!std::binary_search(lines.begin(),lines.end(),p.sprites[i]))
          return "The arm track changed. Capture the move again.";
    }
    if(mechanical && ((r.value!=0 && (r.value<2 || r.value>=362)) || p.weaponCapture ||
       p.armAnimation || !pose::allowsLegs(p) || !p.strikeSprites.empty() || p.replayCapture ||
       p.separateSmear || !effect.empty() || !visual.empty()))
      return "Use machine arm and leg keys on a verified animation.";
    if(mechanical && r.value>=2 && (!ents[1-r.side] || sideChr(ents[1-r.side]).empty() ||
       sideChr(ents[1-r.side])==chr))
      return "Choose a different opponent to preview Bedman? or use Export machine pose.";
    if(mechanical)if(auto error=pose::validatePose(p);!error.empty())return error;
    if(p.savedMotion && p.weaponCapture){
      if(p.original.size()<2 || p.original.back()!=pose::Pose{})return "No release pose at the end of the move.";
      rows.assign(p.original.begin(),p.original.end()-1);upper=p.before;
    }else{
      err=pose::preview(p,rows);
      if(!err.empty()) return err;
      if(!mechanical && !p.armAnimation)if(auto why=pose::upperOverlay(ctx(),p,rows,upper);!why.empty())return why;
    }
    if(!upper.empty() && r.value>=2)return "Export the complete animation to test both halves together.";
    const auto readPair=readAnimationFiles;
    std::string lower=chr;
    for(auto& ch:lower) if(ch>='A' && ch<='Z') ch+='a'-'A';
    const std::string root="RED/Content/Chara/"+chr+"/", cost=root+"Costume01/";
    std::vector<bool> duplicate;
    if(auto why=pose::checkLegSamples(p,rows,duplicate);!why.empty())return why;
    std::map<std::string,std::vector<leg_bake::Edit>> tracks;
    for(size_t i=0;i<rows.size();++i) {
      const int idx=p.draft.first+int(i);
      if(idx<0 || idx>=int(p.sprites.size()) || p.sprites[idx]+40>p.before.size()) return "Stale pose range.";
      const std::string sprite=pose::bodySprite(pose::bodySample(p,ops::cstr(p.before.data()+p.sprites[idx]+4,32)));
      for(int j=0;j<pose::count;++j) if(rows[i][j]!=p.original[idx][j]) {
        if(duplicate[i] || (!mechanical && !p.armAnimation && !pose_guide::isLeg(j)))continue;
        if(mechanical && (j<2 || p.original[idx][j]!=pose::Angles{}))
          return "Use an unedited arm or leg on the machine.";
        auto sep=sprite.rfind('_');
        if(sprite.rfind(lower,0)!=0 || sep==std::string::npos || sep<4 || sep>24 ||
           sprite.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos ||
           sprite.size()<=sep+1 || sprite.size()>sep+4 || sprite.find_first_not_of("0123456789",sep+1)!=std::string::npos)
          return "Unsupported animation name "+sprite;
        int frame=0;for(size_t k=sep+1;k<sprite.size();++k) frame=10*frame+(sprite[k]-'0');
        const std::string bone=mechanical?wp::machineBones[j].name:"G_"+std::string(pose::bones[j]);
        tracks[sprite.substr(0,sep)].push_back({bone,frame*5,rows[i][j]});
      }
    }
    if(r.value>=2 && tracks.size()!=1)return "Try one animation clip at a time.";
    if((tracks.empty() && !p.weaponCapture) || tracks.size()>16) return "Select a shorter range with animation edits.";
    // Check only on Apply or Export. The draw loop never scans scripts.
    pose::SampleUse use;
    use.bodySamples=&p.bodySamples;
    use.owner=p.state;
    for(const auto& [clip,edits]:tracks)for(const auto& e:edits)
      use.targets.insert(pose::sampleId(clip+"_"+std::to_string(e.frame/5)));
    if(p.keysOnly || p.branchScript){
      pose::BranchUse branch{use};
      const auto& script=g_states[r.side];
      walkCode(script.code,[&](const uint8_t* q,int op,int size){return branch.visit(q,op,size);});
      if(!branch.other.empty())return "This key also plays in "+branch.other+". Select another sprite.";
      if(!branch.complete(script.names.size()))return "Could not check every branch. Capture the original move again.";
      for(const auto& [k,sw]:g_swaps)
        if(k.first==chr && k.second!=r.state && !branch.separate(ctx(),sw.code))
          return "An edited move may share this key. Select another sprite.";
      for(const auto& [k,rs]:g_rswaps)
        if(k.first==chr && !branch.separate(ctx(),rs.sw.code))
          return "An edited routine may share this key. Select another sprite.";
      if(!customKeysSeparate(chr,branch))
        return "A custom move may share this key. Select another sprite.";
    }else if(!use.targets.empty())walkCode(g_states[r.side].code,[&](const uint8_t* q,int op,int size){
      return use.visit(q,op,size);
    });
    const auto notice=use.note();
    auto withNotice=[&](std::string result){
      if(result.starts_with("Leg preview active.") || result.starts_with("Upper body preview active.") ||
         result.starts_with("Machine preview active."))result+=notice;
      return result;
    };
    bake::Bytes a,b;
    bake::Package sk;
    std::vector<std::string> names;
    if(!mechanical && (!(readPair(cost+"Mesh/"+lower+"_body_Skeleton",a,b) ||
        readPair(cost+"Mesh/"+lower+"/"+lower+"_body_Skeleton",a,b)) || !sk.parse(a,b,err) ||
       !leg_bake::skeleton(sk,names))) return "Couldn't verify the body skeleton. "+err;
    std::vector<bake::PakFile> files;
    int handCount=0;std::string firstClip;
    if(p.weaponCapture){
      auto error=bakeWeapon(r,chr,rows,files,firstClip,handCount);
      if(!error.empty())return error;
    }
    if(!upper.empty()){
      const auto path=root+"Common/Data/BBS_"+chr;
      if(!readPair(path,a,b) || b.size()<60 || !bbscript::instruction_sizes)return "Could not read the fighter script.";
      auto current=stateBytes(ops::Bytes(b.begin()+52,b.end()-4),r.state);
      if((!p.weaponCapture && current!=p.before) || !pose::upperOnly(ctx(),current,upper))
        return "The move includes other script changes. Use the original move with only pose edits.";
      script_pak::Result result;
      if(!script_pak::rebuild(b,a,bbscript::instruction_sizes,static_cast<int>(bbscript::opcode::MAX),
          {{0,r.state,upper}},{},result,err) || result.blocks!=1 || !result.left_out.empty() ||
          result.uexp.size()<60 || stateBytes(ops::Bytes(result.uexp.begin()+52,result.uexp.end()-4),r.state)!=upper)
        return "Could not verify the upper body script. "+err;
      files.push_back({path+".uasset",std::move(result.uasset)});
      files.push_back({path+".uexp",std::move(result.uexp)});
    }
    for(auto& [clip,edits]:tracks) {
      if(mechanical){
        // These limbs are two independent meshes. Do not edit the
        // companion character's humanoid body or emit BBScript rotations.
        MachinePreview pending;
        for(int part=0;part<2;++part){
          std::vector<leg_bake::Edit> keys;
          for(auto& e:edits){
            const int slot=wp::machineSlot(e.bone);
            if(slot<0)return "Unsupported machine joint.";
            if(slot==part)keys.push_back(e);
          }
          if(keys.empty())continue;
          machine_pose::Source src;
          if(auto why=src.load(clip,part,readPair,animationCase);!why.empty())return why;
          if(r.value>=2){
            if(auto why=pending.add(src,keys);!why.empty())return why;
            continue;
          }
          a=src.anim.uasset;b=src.anim.uexp;
          if(auto why=wp::isolateLegKeys(src.anim,src.bones,keys,a,b,false);!why.empty())return clip+" "+why;
          if(auto why=leg_bake::apply(b,src.bones,keys);!why.empty())return clip+" "+why;
          bake::Package verify;
          if(!verify.parse(a,b,err) || verify.nameIndex(src.skeleton,false)<0)return "Could not verify "+src.asset+". "+err;
          files.push_back({src.asset+".uasset",std::move(a)});
          files.push_back({src.asset+".uexp",std::move(b)});
        }
        if(r.value>=2)return withNotice(previewMachine(r,std::move(pending)));
        continue;
      }
      auto path=cost+"Animation/Default/body/"+clip+"_body01";
      if(!readPair(path,a,b)) return "Body animation unavailable for "+clip;
      bake::Package anim;
      if(!anim.parse(a,b,err) || anim.nameIndex(lower+"_body_Skeleton",false)<0)
        return "Can't verify the animation skeleton for "+clip+". "+err;
      leg_bake::Stream stream;
      const std::string prefix="RED/Content/";
      if(path.rfind(prefix,0)==0)
        path=prefix+animationCase(anim,"/Game/"+path.substr(prefix.size())).substr(6);
      bool shared=false;
      if(auto why=wp::isolateLegKeys(anim,names,edits,a,b,r.value>=2,&shared);!why.empty()){
        if(!shared || r.value<2)return clip+" "+why;
        if(p.keysOnly || p.branchScript)return "The live key is shared. Export the pose to isolate it in the package.";
        const bool summon=chr=="JKO" && p.state=="SummonGhostA" && clip=="jko400";
        const bool forearms=p.armAnimation && std::all_of(edits.begin(),edits.end(),[](const auto& edit){
          return edit.bone=="G_lowarm_L" || edit.bone=="G_lowarm_R";
        });
        if(p.armAnimation && !forearms && ((!summon && chr!="COS") || pose::legs(p)))return "Shared key. Use Export pose to isolate it.";
        if(!ents[1-r.side] || sideChr(ents[1-r.side]).empty() || sideChr(ents[1-r.side])==chr)
          return p.armAnimation?"Shared key. Choose a different opponent for preview or use Export pose.":
            "Shared key. Choose a different opponent for preview or use Export legs.";
        wp::BorrowedFrames borrowed;
        const auto scope=!p.armAnimation?wp::BorrowScope::Legs:
          forearms?wp::BorrowScope::Forearm:summon?wp::BorrowScope::SummonArm:wp::BorrowScope::ChaosArm;
        if(auto err=wp::planBorrowed(anim,names,edits,stream,borrowed,scope);!err.empty())return clip+" "+err;
        return withNotice(previewLeg(r,clip,path,b,b,stream,borrowed));
      }
      auto original=r.value>=2?b:bake::Bytes{};
      if(auto error=leg_bake::apply(b,names,edits,&stream);!error.empty()) return clip+" "+error;
      if(r.value>=2)return withNotice(previewLeg(r,clip,path,original,b,stream));
      files.push_back({path+".uasset",std::move(a)});
      files.push_back({path+".uexp",std::move(b)});
    }
    if(!visual.empty()) {
      const auto path=root+"Common/Data/BBS_"+chr+"EF";
      script_pak::Result result;
      if(!readPair(path,a,b) || b.size()<60 || !bbscript::instruction_sizes ||
         !script_pak::rebuild(b,a,bbscript::instruction_sizes,static_cast<int>(bbscript::opcode::MAX),
                              {{0,effect,visual}},{},result,err) || !result.left_out.empty() || result.blocks!=1 ||
         result.uexp.size()<60 || stateBytes(ops::Bytes(result.uexp.begin()+52,result.uexp.end()-4),effect)!=visual)
        return "Couldn't package the matched streak. "+err;
      files.push_back({path+".uasset",std::move(result.uasset)});
      files.push_back({path+".uexp",std::move(result.uexp)});
    }
    // Every export is standalone. Keep earlier drafts and game files intact.
    const auto dir=mod_projects::scripts(g_dir)/"export"/chr/"legs";
    std::error_code ec;
    std::filesystem::create_directories(dir,ec);
    if(ec) return "Can't create the animation export folder.";
    const auto stem=(tracks.empty()?firstClip:tracks.begin()->first)+"_legs_";
    for(int version=1;version<=999;++version) {
      auto dest=dir/(stem+std::to_string(version)+"_P.pak");
      auto loose=dest; loose.replace_extension();
      if(std::filesystem::exists(dest,ec) || std::filesystem::exists(loose,ec)) continue;
      auto temp=dest; temp+=L".writing";
      if(ec || std::filesystem::exists(temp,ec)) continue;
      if(!bake::writePak(temp.wstring(),files,err) || !bake::checkPak(temp.wstring(),files,err))
        return "Animation export failed. "+err;
      std::filesystem::rename(temp,dest,ec);
      if(ec) return "Couldn't finish the animation export.";
      // Keep the cooked asset pair available to the user's own mod project.
      bool ready=std::filesystem::create_directory(loose,ec);
      for(const auto& f:files) {
        if(!ready) break;
        auto asset=loose/std::filesystem::path(f.name);
        std::filesystem::create_directories(asset.parent_path(),ec);
        if(ec) {ready=false;break;}
        std::ofstream stream(asset,std::ios::binary);
        stream.write(reinterpret_cast<const char*>(f.data.data()),std::streamsize(f.data.size()));
        stream.close();
        ready=bool(stream);
      }
      if(!ready) return "Saved "+dest.filename().string()+". Loose asset copy incomplete.";
      const std::string next=mod_projects::current.load()>0 ?
        " Check Animations included in Projects, then choose Save and export pak." :
        " Standalone pak in StriveLabs_scripts/export. No project was open.";
      if(handCount){
        auto msg=std::to_string(handCount)+" weapon poses saved with the body. "+dest.filename().string();
        if(!note.empty())msg+=" "+note;
        COMBO_LOG("animation export: "+dest.string()+" "+msg);
        return msg+next+" Restart after installation."+notice;
      }
      COMBO_LOG("leg export: "+dest.string()+" "+note);
      if(p.armAnimation)
        return "Saved export/"+chr+"/legs/"+dest.filename().string()+". "+
          (pose::legs(p)?"Upper body and legs included.":"Upper body animation included.")+next+" Restart after installation."+notice;
      return "Saved export/"+chr+"/legs/"+dest.filename().string()+". "+(upper.empty()?"":"Upper body and legs included. ")+note+" Export only. Live playback unchanged."+next+notice;
    }
    return "No free animation export filename.";
  }


  bool forkStreak(const SReq&,const std::string&,UnitCode&,const ops::Change&,ops::Bytes,
                   const std::string&,ops::Bytes,asw_entity* const[2]);
  bool usedByCustomState(const std::string& chr,const std::string& target);
  bool followPose(const SReq& r,const std::string& chr,UnitCode& u,const ops::Change& ch,
                  const ops::Bytes& out,asw_entity* const ents[2]) {
    namespace pf=pose::follow;
    const auto& p=r.posePlan;
    const bool align=r.value==1;
    const auto c=ctx();
    const auto history=pose_guide::history();
    const bool captured=history.side==r.side && history.move==r.state && history.fighter==chr;
    const bool package=r.value==-1 && p.weaponCapture;
    const bool saved=package && p.savedMotion;
    const bool legs=package || (!align && pose::legs(p));
    auto done=[&](const std::string& msg) {
      if(legs) {g_smsg=exportLegPose(r,chr,ents,{},{},msg);return true;}
      if(!align) {
        commitUnit(r,chr,u,out,ch.done,ch.sp,ents);
        auto it=g_swaps.find({chr,r.state});
        if(it==g_swaps.end() || it->second.code!=out) return false;
        if(!msg.empty()) g_smsg+=" "+msg;
      } else g_smsg=msg;
      return true;
    };
    auto skip=[&](const std::string& msg){
      COMBO_LOG("pose follow: "+chr+" "+p.state+" "+msg);
      done(msg);
      return true;
    };
    if(p.opening)return skip("Opening applied. Later frames, effects and boxes unchanged.");
    std::vector<pose::Pose> values=p.original;
    if(!align && !saved) {
      std::vector<pose::Pose> draft;
      if(!pose::preview(p,draft).empty()) return false;
      std::copy(draft.begin(),draft.end(),values.begin()+p.draft.first);
    }
    if(!align && !package) {
      bool relevant=false;
      for(size_t i=0;i<values.size();++i) for(int j=1;j<pose::count;++j)
        if(values[i][j]!=p.original[i][j]) relevant=true;
      if(!relevant) return false;
    }
    const auto spawns=pf::spawns(c,p);
    if(spawns.size()>8) return skip("Smear unchanged. Too many visual objects.");
    SReq fx;
    fx.t=SReq::PoseEdit; fx.side=r.side;
    UnitCode effect;
    ops::Bytes base;
    std::vector<pf::Phase> strip;
    pf::Spawn spawn;
    bool ambiguous=false;
    for(const auto& item:spawns) {
      const std::string state="obj:"+item.name;
      UnitCode candidate;
      std::string why;
      if(!unitNow(r.side,chr,state,candidate,why) || candidate.kind!=kObjState) continue;
      auto src=todayBytes(r.side,chr,state,candidate.kind);
      if(newUnit(chr,state)){
        const auto source=pf::privateSource(item.name);
        if(source.empty())continue;
        src=todayBytes(r.side,chr,"obj:"+source,candidate.kind);
        if(!pf::renameEffect(source,item.name,src))continue;
      }
      auto seq=pf::phases(c,p,item,src);
      if(seq.empty()) continue;
      // Distinct attacks can each launch a separate strip. For the new
      // patterns, consider only objects touched by this edit. Retain the
      // ambiguity guard if two qualifying objects would need to change.
      if(seq.front().anchored && std::none_of(seq.begin(),seq.end(),[&](const auto& phase){
          int k=phase.index;
          return (align || package)?values[k]!=pose::Pose{}:values[k]!=p.original[k];
      }))continue;
      if(!strip.empty()){
        const int rank=pf::priority(seq.front()),best=pf::priority(strip.front());
        if(rank==best){ambiguous=true;continue;}
        if(rank>best)continue;
        ambiguous=false;
      }
      fx.state=state;spawn=item;effect=std::move(candidate);base=std::move(src);strip=std::move(seq);
    }
    if(ambiguous)return skip("Smear unchanged. Multiple matching effects.");
    if(strip.empty()) {
      if(legs || align || !spawns.empty()) return skip("Smear unchanged. No matching particle strip.");
      return false;
    }
    const bool local=newUnit(chr,fx.state);
    if(!effect.kept.empty() || (local && (legs || pf::privateSource(spawn.name).empty())) ||
       (((legs && !package) || !effect.on_copy) && g_swaps.count({chr,fx.state})))
      return skip("Smear unchanged. Protected effect edits.");
    const bool shared=sharedVisual(r.side,chr,r.state,spawn.name) || usedByCustomState(chr,spawn.name);
    bool legOnly=legs && !package;
    if(legOnly)for(size_t i=0;i<values.size();++i)for(int k=0;k<8;++k)
      if(values[i][k]!=p.original[i][k])legOnly=false;
    if(shared && (local || !p.separateSmear || (legs && !legOnly) || align || p.replayCapture || !p.strikeSprites.empty() ||
       effect.code!=base || g_swaps.count({chr,fx.state}) || r.value!=0))
      return skip("Smear unchanged. "+spawn.name+(legOnly?" is shared. Enable Copy shared streak on a leg-only draft.":legs?" is shared. This export keeps other moves intact.":
                  " is shared. Choose Apply in Training and Copy shared streak."));
    auto flags=flagsNow(r.side,chr,fx.state,effect.kind,effect.code);
    // A new object stores the full state instead of per-line flags. read()
    // must reproduce it byte for byte, including every untouched opcode.
    if(local)flags.assign(ops::lineStarts(c,effect.code).size(),1);
    std::vector<pf::Transform> old;
    if(!pf::read(c,base,effect.code,strip,flags,old)) {
      if(!legs && pose::hasPunchSmear(p)) return false; // previous build verifies its own exact bytes
      return skip("Smear unchanged. Protected effect edits.");
    }
    if(!legs && !captured && pose::hasPunchSmear(p) && effect.code==base) return false;
    auto next=old;
    int arm=-1;bool usedPrevious=false;
    for(size_t i=0;i<strip.size();++i) {
      const auto& phase=strip[i];
      const int j=phase.index;
      const auto& target=values[j];
      if(!align && !package && target==p.original[j]) continue;
      if(target==pose::Pose{}) {next[i]={};continue;}
      std::shared_ptr<const pose_guide::Sample> sample;
      int first=0;
      for(int k=0;k<j;++k) first+=p.duration[k];
      if(phase.timed && !phase.anchored && captured && first+phase.offset<int(history.frames.size())){
        auto preferred=history.frames[first+phase.offset];
        if(preferred && preferred->sprite==ops::cstr(p.before.data()+p.sprites[j]+4,32))sample=preferred;
      }
      // For a held sprite prefer the settled measurement over its first
      // sample, which can still be showing the previous sprite.
      if(!sample && captured) for(int k=(std::min)(first+p.duration[j],int(history.frames.size()))-1;k>=first;--k) {
        auto cur=history.frames[k];
        if(cur && cur->sprite==ops::cstr(p.before.data()+p.sprites[j]+4,32)) {sample=cur;break;}
      }
      pf::Bounds bounds;
      if(!pf::limbMesh(chr,phase.particle,bounds,phase.timed))
        return skip("Smear unchanged. Could not isolate a limb on "+phase.particle+".");
      if(!sample) {
        if(!phase.timed && i && target==values[strip[i-1].index] && next[i-1]!=pf::Transform{}) {
          next[i]=next[i-1];usedPrevious=true;continue;
        }
        return skip("Smear unchanged. Capture F"+std::to_string(first+1)+" and use Align smear.");
      }
      if(phase.raise){
        if(!std::isfinite(sample->units) || sample->units<1)return skip("Smear unchanged. Unknown effect scale.");
        bounds.center.z+=float(phase.raise)/sample->units;
      }
      const int choice=pf::sweepChoice(bounds,p.original[j],target,captured?pose::smearMode(history.id):0);
      auto m=pf::match(*sample,bounds,choice);
      if(m.arm<0 && phase.timed && !phase.anchored && captured){
        // The first rendered skeleton can still be the startup pose.
        // Retry only within this exact held sprite and capture.
        const int last=(std::min)(first+p.duration[j],int(history.frames.size()))-1;
        for(int k=last;k>first+phase.offset;--k){
          auto cur=history.frames[k];
          if(!cur || cur->sprite!=sample->sprite)continue;
          auto retry=pf::match(*cur,bounds,choice);
          if(retry.arm>=0){m=retry;sample=cur;break;}
        }
      }
      auto coords=[](float x,float y){return std::to_string(std::lround(x))+","+std::to_string(std::lround(y));};
      COMBO_LOG("pose follow: "+phase.particle+" "+bounds.tag+" center "+coords(bounds.center.x,bounds.center.z)+
                " limb distances L,R "+coords(m.left,m.right)+" arm "+std::to_string(m.arm)+
                " shoulder "+coords(m.shoulder.x,m.shoulder.y)+" hand "+coords(m.hand.x,m.hand.y));
      if(m.arm<0 || (arm>=0 && arm!=m.arm)) return skip("Smear unchanged. No clear limb match.");
      arm=m.arm;
      const auto& prev=p.original[j];
      if(!align && !package && (arm>=8 ?
        target[arm]==prev[arm] && target[arm+2]==prev[arm+2] && target[arm+4]==prev[arm+4] :
        target[1]==prev[1] && target[arm-2]==prev[arm-2] && target[arm]==prev[arm] && target[arm+2]==prev[arm+2])) continue;
      if(!pf::project(*sample,arm,target,next[i])) return skip("Smear unchanged. Unusable limb projection.");
      // Apply the rotation about the authored object origin. The
      // existing script already adds the original vertical offset.
      if(phase.raise){
        const double theta=next[i].a/57295.779513;
        next[i].x-=int(std::lround(phase.raise*std::sin(theta)));
        next[i].y+=int(std::lround(phase.raise*(std::cos(theta)-1)));
      }
      COMBO_LOG("pose follow: "+phase.particle+" XY "+coords(float(next[i].x),float(next[i].y))+" angle "+std::to_string(next[i].a));
    }
    auto edit=pf::replace(c,strip,old,next);
    if(!edit.err.empty()) return skip(edit.err);
    if(package && edit.sp.empty() && effect.code!=base){
      g_smsg=exportLegPose(r,chr,ents,spawn.name,effect.code,"Included the applied smear.");
      return true;
    }
    if(edit.sp.empty()) return skip(arm<0?"Smear unchanged.":"No change needed for the matched limb.");
    auto after=ops::applied(effect.code,edit.sp);
    if(after.empty() || after.size()>kMaxCode || !codeWalks(after)) return skip("Smear unchanged. Invalid effect script.");
    if(shared){
      if(!forkStreak(r,chr,u,legOnly?ops::Change{}:ch,legOnly?u.code:out,spawn.name,std::move(after),ents))
        g_smsg="Draft kept. Could not isolate "+spawn.name+" safely.";
      return true;
    }
    if(legs) {
      g_smsg=exportLegPose(r,chr,ents,spawn.name,after,usedPrevious?"Included the smear with the previous angle.":"Included the matched smear.");
      return true;
    }
    if(!done({})) return true;
    auto prefix=align?std::string():g_smsg+" ";
    const bool reset=std::all_of(next.begin(),next.end(),[](auto t){return t==pf::Transform{};});
    std::string msg=reset?"Restored original smear.":arm==4?"Smear follows left arm.":arm==5?"Smear follows right arm.":
      arm==8?"Smear follows left leg.":arm==9?"Smear follows right leg.":"Updated smear.";
    if(usedPrevious) msg+=" Held through uncaptured frames.";
    commitUnit(fx,chr,effect,std::move(after),msg,edit.sp,ents);
    g_smsg=prefix+g_smsg;
    COMBO_LOG("pose follow: "+g_smsg);
    return true;
  }

  std::string armReplay(const SReq& r,const std::string& chr,bool* prepared=nullptr){
    if(prepared)*prepared=false;
    const auto& p=r.posePlan;
    if(!p.savedMotion || !p.weaponCapture || p.original.size()<2 || p.original.back()!=pose::Pose{} ||
       p.original.size()!=p.sprites.size() || p.draft.first!=0 || legActive || !g_open ||
       r.side<0 || r.side>1 || !combo_trials::trainingMode() || combo_trials::stockFight())
      return "Apply the pose first, then preview in Training.";
    weaponReplay.reset();grip.reset();
    WeaponReplay next;
    next.side=r.side;next.fighter=chr;next.state=r.state;next.code=p.before;
    next.revision=gripRevision.load();next.project=mod_projects::current.load();
    std::vector<WeaponData> parts;
    std::vector<pose::Pose> rows(p.original.begin(),p.original.end()-1);
    std::vector<bake::PakFile> unused;std::string first;int count=0;
    auto why=bakeWeapon(r,chr,rows,unused,first,count,&parts);
    if(!why.empty())return why;
    for(const auto& part:parts){
      TrainingLeg clip;
      if(!part.planReplay(clip))return "This motion needs new weapon keys. Use Export with weapon.";
      next.clips.push_back(std::move(clip));
    }
    weaponReplay=std::move(next);
    if(prepared)*prepared=true;
    return "Checking weapon clips...";
  }

  bool liveTauntSetup(const ops::Ctx& c,const std::string& chr,int side);
  void lineEdit(const SReq& r, const std::string& chr, asw_entity* const ents[2]) {
    auto fail = [&](const std::string& why) { refuse(r, chr, why); };
    UnitCode u;
    std::string why;
    if (!unitNow(r.side, chr, r.state, u, why)) { fail(why); return; }
    const ops::Ctx c = ctx();
    const size_t off = r.offset < 0 ? ops::npos : static_cast<size_t>(r.offset);
    const ops::Known known = [&](int op, int field, int need) { return firstName(r.side, chr, r.state, op, field, need); };
    ops::Change ch;
    if (r.t == SReq::Insert) ch = ops::insertLine(c, u.code, off, r.value, known);
    else if (r.t == SReq::Copy) ch = ops::copyLine(c, u.code, off);
    else if (r.t == SReq::Remove) ch = ops::removeLine(c, u.code, off);
    else if (r.t == SReq::Replace) ch = ops::replaceLine(c, u.code, off, r.value, known);
    else if (r.t == SReq::Name) ch = ops::renameLabel(c, u.code, off, r.text);
    else if (r.t == SReq::Paste) {
      if(r.value==1 && (u.kind!=kMove || u.code!=r.posePlan.before || off>u.code.size() ||
          u.code.size()-off<40 || ops::rd(u.code.data()+off)!=2)){
        fail("Move changed. Select the sprite again.");return;
      }
      ch=ops::pasteLines(c,u.code,off,r.text);
      if(r.value==1 && ch.err.empty() && !ch.sp.empty()){
        auto& add=ch.sp[0].add;
        const auto at=ch.sp[0].at;
        if(add.empty() || at>u.code.size() || (u.code.size()-at>=4 && (ops::rd(u.code.data()+at)==27 ||
           (u.code.size()-at>=add.size() && std::equal(add.begin(),add.end(),u.code.begin()+at))))){
          fail("This sprite already starts with a jump or the same link.");return;
        }
        ch.done="Linked "+r.state+" to "+r.posePlan.state+". Undo removes the link.";
      }
    }
    else if (r.t == SReq::ExRotation) {
      if((u.kind!=kMove && u.kind!=kRoutine) || u.kind!=r.value || !g_open || !combo_trials::trainingMode() || combo_trials::stockFight() ||
         onNexus(ents[r.side]) || r.field!=mod_projects::current.load()){
        fail("The project or Training session changed. Reopen EX channels.");return;
      }
      // unitNow temporarily strips individual value edits into u.kept. Build
      // the replacement line from live bytes so that any manual timing fields
      // survive the splice. commitUnit reapplies edits to all other lines.
      const auto live=unitBytes(u.start);
      if(live.size()!=u.code.size() || live.size()<40 || (ops::rd(live.data())==0)!=(u.kind==kMove)){
        fail("The script changed. Reopen EX channels.");return;
      }
      ch=pose::ex::edit(c,r.exRotation,chr,r.state,copyVer(chr),live);
    }
    else if (r.t == SReq::PoseEdit) {
      const auto& p=r.posePlan;
      if (u.kind!=kMove || p.fighter!=chr || p.state!=r.state || p.version!=copyVer(chr) ||
          p.before.size()!=u.code.size() || p.before!=unitBytes(u.start)) {
        fail("Move changed. Reopen Pose."); return;
      }
      if(pose::usesTauntSetup(p) && !p.armAnimation && !pose::legs(p) && !liveTauntSetup(c,chr,r.side)){
        fail("The shared taunt setup changed. Restore the original routine before editing this opening.");return;
      }
      if(p.armAnimation){
        if(r.value>=2)clearStill();
        g_smsg=exportLegPose(r,chr,ents,{},{},r.value==0?"Upper body animation included.":"");
        COMBO_LOG("arm animation: "+g_smsg);return;
      }
      if(p.opening && chr!="BED"){
        const bool lower=pose::legs(p);
        if(!p.strikeSprites.empty() || p.weaponCapture || p.separateSmear || (r.value!=0 && !(lower && r.value>=2)) ||
           (lower && (!p.checkedTail || pose::changesUpper(p)))){
          fail("Use upper body or verified leg keys separately for this opening.");return;
        }
        if(lower){
          if(r.value>=2)clearStill();
          g_smsg=exportLegPose(r,chr,ents,{},{},{});COMBO_LOG("opening leg: "+g_smsg);return;
        }
      }
      if(chr=="BED"){
        if(r.value>=2)clearStill();
        g_smsg=exportLegPose(r,chr,ents,{},{},"Machine animation. Add it in Projects and restart after installing.");
        COMBO_LOG("machine animation: "+g_smsg);return;
      }
      if(r.value==-2){g_smsg=armReplay(r,chr);COMBO_LOG("weapon replay: "+g_smsg);return;}
      if(r.value==-1 && p.weaponCapture){
        if(!followPose(r,chr,u,ch,{},ents))g_smsg=exportLegPose(r,chr,ents,{},{},"Smear unchanged.");
        COMBO_LOG("animation request: "+g_smsg);return;
      }
      if(r.value>=2) { clearStill();g_smsg=exportLegPose(r,chr,ents,{},{},{}); COMBO_LOG("training leg: "+g_smsg);return; }
      if (r.value!=1) ch=pose::edit(c,p);
    }
    else if (r.t == SReq::Transfer) {
      const auto& p = r.plan;
      const bool whole = p.mask == transfer::Entire;
      if (u.kind != kMove || p.fighter != chr || p.state != r.state || p.version != copyVer(chr) ||
          p.before.size() != u.code.size() || p.before != unitBytes(u.start)) {
        fail("Move changed since preview. Open Paste move again."); return;
      }
      if (p.after.size() < 40 || p.after.size() > kMaxCode || !codeWalks(p.after) ||
          std::memcmp(p.after.data(),p.before.data(),36) || i32(p.after.data()) != 0 ||
          cstr(p.after.data()+4,32) != r.state || i32(p.after.data()+p.after.size()-4) != 1 ||
          (!whole && p.before.size()!=p.after.size())) { fail("Invalid move copy."); return; }
      if (whole) {
        const auto warn = shapeNote(p.before,p.after);
        if (!warn.empty()) { fail("Can't paste this move."+warn); return; }
        ch.sp.push_back({36,p.before.size()-40,ops::Bytes(p.after.begin()+36,p.after.end()-4)});
      } else {
        // Keep unrelated per-line edits. Commit the live version of each
        // changed instruction so its other fields keep their current values.
        const auto lines = ops::lineStarts(c,p.before);
        for (size_t i=1;i<lines.size();++i) {
          const size_t at=lines[i], end=i+1<lines.size()?lines[i+1]:p.before.size();
          if (std::equal(p.before.begin()+at,p.before.begin()+end,p.after.begin()+at)) continue;
          if (ops::rd(p.before.data()+at)!=ops::rd(p.after.data()+at)) { fail("Unexpected instruction change."); return; }
          ch.sp.push_back({at,end-at,ops::Bytes(p.after.begin()+at,p.after.begin()+end)});
        }
      }
      ch.done = std::string(whole ? "Replaced script" : "Applied move values") + " from " + p.source + " to " + r.state + ".";
    }
    else return;
    if (!ch.err.empty()) { fail(ch.err); return; }
    if (ch.sp.empty() && !(r.t==SReq::PoseEdit && r.value==1)) return;
    if (off + 36 <= u.code.size() && ops::rd(u.code.data() + off) == 11 && (r.t == SReq::Name || r.t == SReq::Remove || r.t == SReq::Replace)) {
      const std::string label = cstr(u.code.data() + off + 4, 32);
      int in_file = 0, here = 0;
      for (const uint8_t* code : codesFor(r.side, chr, r.state))
        walkCode(code, [&](const uint8_t* p, int op, int size) {
          if (ops::gotoOp(op) && size >= ops::labelAt(op) + 32 && cstr(p + ops::labelAt(op), 32) == label) in_file++;
          return true;
        });
      for (const auto& g : ops::gotosIn(c, todayBytes(r.side, chr, r.state, u.kind))) if (g.second == label) here++;
      if (in_file > here)
        ch.done += " " + std::to_string(in_file - here) + (in_file - here == 1 ? " line" : " lines") + " elsewhere in the script also go to a label called " + label + " and aren't changed with it.";
    }
    std::vector<uint8_t> out = ops::applied(u.code, ch.sp);
    if (out.size() < 8 || out.size() > kMaxCode) { fail("Not changed: the result would be " + std::string(out.size() < 8 ? "empty" : "bigger than 1 MB, the most the editor reads or writes for one move or routine") + "."); return; }
    COMBO_LOG("script & boxes: " + chr + " " + r.state + ": " + ch.done + " (" + std::to_string(u.code.size()) + " -> " + std::to_string(out.size()) + " bytes)");
    // Both commits belong to this request's single Undo snapshot. Check the
    // effect before changing either unit and protect manual effect scripts.
    if (r.t==SReq::PoseEdit && followPose(r,chr,u,ch,out,ents)) return;
    if (r.t==SReq::PoseEdit && r.value!=1 && pose::legs(r.posePlan)) {
      fail("Leg export unavailable. Pose unchanged.");return;
    }
    if (r.t==SReq::PoseEdit && pose::hasPunchSmear(r.posePlan)) {
      const bool align=r.value==1;
      pose::smear::Pair prior{},target{};
      const bool supported=pose::smear::angles(c,r.posePlan,align,prior,target);
      if (align || !supported || prior!=target) {
        SReq fx;
        fx.t=SReq::PoseEdit; fx.side=r.side; fx.state=pose::smear::object;
        UnitCode effect;
        ops::Change sync;
        ops::Bytes after;
        if (!supported) sync.err="5P smear unchanged. Check the punch sprites and timing.";
        else if (!unitNow(r.side,chr,fx.state,effect,why) || effect.kind!=kObjState)
          sync.err="Play 5P once, then use Align smear.";
        else if (!effect.kept.empty() || newUnit(chr,fx.state) ||
                 (!effect.on_copy && g_swaps.count({chr,fx.state})))
          sync.err="5P smear unchanged. An existing effect edit is protected.";
        else {
          sync=pose::smear::edit(c,todayBytes(r.side,chr,fx.state,effect.kind),effect.code,prior,target);
          if (!sync.sp.empty()) {
            after=ops::applied(effect.code,sync.sp);
            if (after.empty() || after.size()>kMaxCode || !codeWalks(after))
              sync.err="5P smear unchanged. The effect could not be validated.";
          }
        }
        if (!align) {
          commitUnit(r,chr,u,out,ch.done,ch.sp,ents);
          auto it=g_swaps.find({chr,r.state});
          if(it==g_swaps.end() || it->second.code!=out) return;
        }
        const std::string prefix=align?std::string():g_smsg+" ";
        if (!sync.err.empty() || sync.sp.empty()) g_smsg=prefix+(sync.err.empty()?sync.done:sync.err);
        else {
          commitUnit(fx,chr,effect,std::move(after),sync.done,sync.sp,ents);
          g_smsg=prefix+g_smsg;
        }
        COMBO_LOG("script & boxes: 5P smear: "+g_smsg);
        return;
      }
    }
    commitUnit(r, chr, u, std::move(out), ch.done, ch.sp, ents);
  }
  void patchUnit(const SReq& r, const std::string& chr, int at, const std::vector<uint8_t>& bytes, const std::string& done, asw_entity* const ents[2]) {
    UnitCode u;
    std::string why;
    if (!unitNow(r.side, chr, r.state, u, why)) { refuse(r, chr, why); return; }
    if (at < 0 || static_cast<size_t>(at) + bytes.size() > u.code.size()) { refuse(r, chr, ops::kGone); return; }
    std::vector<uint8_t> out = u.code;
    std::memcpy(out.data() + at, bytes.data(), bytes.size());
    if (out == u.code) return;
    if (routineKind(u.kind)) {
      const auto rs = g_rswaps.find(rkeyOf(chr, r.state));
      if (rs != g_rswaps.end() && rs->second.sw.code.size() == out.size()) {
        const std::vector<const uint8_t*> live = loadedStarts(rs->second);
        bool wrote = !live.empty();
        for (const uint8_t* c0 : live)
          if (!writable(c0 + at, bytes.size())) wrote = false;
        if (wrote) {
          for (const uint8_t* c0 : live) std::memcpy(const_cast<uint8_t*>(c0) + at, bytes.data(), bytes.size());
          std::memcpy(rs->second.sw.code.data() + at, bytes.data(), bytes.size());
          const std::string was = rs->second.sw.folder;
          rs->second.sw.folder = "edit:" + (was.rfind("file:", 0) == 0 || was.rfind("edit:", 0) == 0 ? was.substr(5) : std::string());
          rs->second.sw.ver = copyVer(rs->first.first);
          rs->second.note = "changed in the editor";
          g_sel_cache[0] = Sel{};
          g_sel_cache[1] = Sel{};
          g_smsg = done + shapeNote(u.code, out) + roundNote(u.kind, r.state);
          return;
        }
      }
    }
    ops::Splice s;
    s.at = static_cast<size_t>(at);
    s.cut = bytes.size();
    s.add = bytes;
    commitUnit(r, chr, u, std::move(out), done, {s}, ents);
  }
  std::vector<uint8_t> todayBytes(int side, const std::string& chr, const std::string& state, int kind) {
    if (routineKind(kind)) {
      const uint8_t* p = nullptr;
      if (kind == kShared) { const auto& all = sharedRoutines(asw_engine::get()); const auto it = all.find(sharedName(state)); if (it != all.end()) p = it->second; }
      else if (kind == kObjRoutine) p = efStart(chr, objName(state));
      else if (side >= 0 && side < 2) p = stateStart(g_states[side], state);
      return p ? unitBytes(p) : std::vector<uint8_t>();
    }
    const States* st = nullptr;
    if (kind == kObjState) { if (auto it = g_ef.find(chr); it != g_ef.end() && !it->second.files.empty()) st = &it->second.files.front(); }
    else if (side >= 0 && side < 2) st = &g_states[side];
    if (!st || !st->buf || !bbscript::instruction_sizes) return {};
    const std::string name = objName(state);
    const uint32_t count = *reinterpret_cast<const uint32_t*>(st->buf);
    const uint8_t* code = st->buf + 4 + static_cast<size_t>(count) * 36;
    for (uint32_t k = 0; k < count && k < st->names.size(); k++) {
      if (st->names[k] != name) continue;
      const uint32_t* e = reinterpret_cast<const uint32_t*>(st->buf + 4 + k * 36 + 32);
      uint32_t off = *e;
      if (auto sw = g_swaps.find({chr, state}); sw != g_swaps.end()) for (const auto& a : sw->second.at) if (a.entry == e) off = a.orig;
      return unitBytes(code + off);
    }
    return {};
  }
  const std::vector<VerFile>& filesOfKind(const std::string& chr, int kind) {
    if (kind == kShared) return verFiles("CMN", "BBS_CMNEF");
    if (kind == kObjState || kind == kObjRoutine) return verFiles(chr, "BBS_" + chr + "EF");
    return versionFiles(chr);
  }
  std::vector<SideView::VersionView> versionsOf(int side, const std::string& chr, const std::string& state, int kind) {
    std::vector<SideView::VersionView> out;
    const std::vector<VerFile>& files = filesOfKind(chr, kind);
    const std::vector<uint8_t> today = todayBytes(side, chr, state, kind);
    const std::string name = objName(sharedName(state));
    std::vector<uint8_t> prev;
    for (const VerFile& f : files) {
      std::vector<uint8_t> b = routineKind(kind) ? routineBytes(f.payload, name) : stateBytes(f.payload, name);
      if (b.empty()) { prev.clear(); continue; }
      if (!out.empty() && b == prev) { out.back().label = out.back().label.substr(0, out.back().label.find('-')) + "-" + verLabel(f.folder); out.back().now = b == today; continue; }
      out.push_back({verLabel(f.folder), f.folder, b == today});
      prev = std::move(b);
    }
    return out;
  }
  int g_file_extra = 0;
  std::vector<std::pair<std::string, std::string>> fileBlocks(const std::string& text);
  bool unitExists(int side, const std::string& chr, const std::string& key);
  bool takeNew(const std::string& chr, const std::string& key, const std::string& text, const std::string& stem, std::string& err);
  void versionRequestBody(const SReq& r, const std::string& chr, int kind, asw_entity* const ents[2]) {
    const std::string name = objName(sharedName(r.state));
    const bool routine = routineKind(kind);
    const bool file = r.folder.rfind("file:", 0) == 0;
    const std::string stem = file ? r.folder.substr(5) : std::string();
    if (r.folder.empty() && newUnit(chr, r.state)) { g_smsg = name + " is new: there is no game's own to go back to. Load its file again to get the file's lines back."; return; }
    if (r.folder.empty()) {
      if (routine) {
        for (auto it = g_sedits.begin(); it != g_sedits.end();) {
          if (it->first.chr == chr && it->first.state == r.state) { putBackSEdit(it->second); it = g_sedits.erase(it); }
          else ++it;
        }
        if (auto old = g_rswaps.find(rkeyOf(chr, r.state)); old != g_rswaps.end()) { putBackRoutine(old->second); g_rswaps.erase(old); }
        g_sel_cache[0] = Sel{};
        g_sel_cache[1] = Sel{};
        g_smsg = name + ": the game's own " + kindWord(kind) + " is back." + roundNote(kind, r.state);
      } else putSwap(r.side, chr, r.state, Swap{}, ents, "today's version");
      return;
    }
    std::vector<uint8_t> code;
    std::vector<int> file_lines;
    std::string err;
    if (file && g_ready_code) code = *g_ready_code;
    else if (file) {
      const std::filesystem::path f = unitDir(chr, r.state) / (stem + ".bbs");
      std::ifstream in(f, std::ios::binary);
      std::stringstream ss;
      ss << in.rdbuf();
      const std::string text = ss.str();
      if (!in) err = "couldn't read " + stem + ".bbs";
      else if (assemble(text, name, routine, code, err, &file_lines) && !routine && cstr(code.data() + 4, 32) != name) err = "the file is " + cstr(code.data() + 4, 32) + ", not " + name;
      const auto ef = g_ef.find(chr);
      const bool script_known = isObj(r.state) ? ef != g_ef.end() && !ef->second.files.empty() : r.side >= 0 && r.side < 2 && g_states[r.side].buf && !g_states[r.side].names.empty();
      if (err.empty() && !isShared(r.state) && chr != "CMN" && script_known)
        for (const auto& [bn, bt] : fileBlocks(text)) {
          const std::string key = (isObj(r.state) ? std::string(kObjectPrefix) : std::string()) + bn;
          std::string no;
          if (bn.empty() || key == r.state || unitExists(r.side, chr, key) || newHeld(chr, key)) continue;
          if (takeNew(chr, key, bt, stem, no)) g_file_extra++;
        }
    } else {
      for (const VerFile& f : filesOfKind(chr, kind)) if (f.folder == r.folder) code = routine ? routineBytes(f.payload, name) : stateBytes(f.payload, name);
      if (code.empty()) err = "version " + verLabel(r.folder) + " has no " + kindWord(kind) + " " + name + " (or its script couldn't be read)";
    }
    if (!err.empty()) {
      refuse(r, chr, (file ? stem + ".bbs: " : std::string()) + err);
      return;
    }
    const std::string warn = shapeNote(todayBytes(r.side, chr, r.state, kind), code, file && !file_lines.empty() ? &file_lines : nullptr);
    const std::string from = file ? stem + ".bbs" : "version " + verLabel(r.folder);
    if (newUnit(chr, r.state)) {
      if (cstr(code.data() + 4, 32) != name) { refuse(r, chr, from + ": the block there is " + cstr(code.data() + 4, 32) + ", not " + name + "."); return; }
      commitNew(r, chr, std::move(code), "Loaded " + from + " as " + name + ".", false);
      return;
    }
    if (!routine) {
      Swap sw;
      sw.folder = r.folder;
      sw.code = std::move(code);
      sw.ver = copyVer(chr);
      PutReq pr;
      pr.req = &r;
      pr.head = from + ": " + name + " couldn't be put on: ";
      const bool ok = putSwap(r.side, chr, r.state, std::move(sw), ents, from, pr);
      const auto now_sw = g_swaps.find({chr, r.state});
      const bool on = now_sw != g_swaps.end() && !now_sw->second.at.empty();
      if (!ok) refuse(r, chr, from + ": " + name + " couldn't be put on: " + (g_swap_no.empty() ? std::string("see combo_log.txt.") : g_swap_no));
      else if (kind == kObjState && on) g_smsg = "Loaded " + from + " as the object state " + name + ". Objects already out keep the old code: the next one put out runs it." + warn;
      else if (kind == kObjState && (g_ef.find(chr) == g_ef.end() || g_ef[chr].files.empty())) g_smsg = "Loaded " + from + " as the object state " + name + ". " + kEfWait + warn;
      else if (!on) g_smsg = "Loaded " + from + " as " + name + ". It goes on once memory near the script is found." + warn;
      else g_smsg = "Loaded " + from + " as " + name + "." + warn;
      return;
    }
    std::string why;
    const int placed = putRSwap(rkeyOf(chr, r.state), std::move(code), r.folder, "loaded from " + from, ents, why);
    if (placed < 0) refuse(r, chr, from + ": " + name + " couldn't be put on: " + why);
    else {
      std::string wait;
      if (placed == 0) wait = kind == kObjRoutine && (g_ef.find(chr) == g_ef.end() || g_ef[chr].files.empty()) ? std::string(" ") + kEfWait
                              : kind == kShared && !(ents[0] && ents[1]) ? std::string(" It goes on when a fight is loaded.")
                                                                         : std::string(" It goes on once memory near the script is found.");
      g_smsg = "Loaded " + from + " as the " + kindWord(kind) + " " + name + "." + wait + roundNote(kind, r.state) + warn;
    }
  }
  void versionRequest(const SReq& r, const std::string& chr, int kind, asw_entity* const ents[2]) {
    g_file_extra = 0;
    versionRequestBody(r, chr, kind, ents);
    if (!g_file_extra) return;
    const std::string more = std::to_string(g_file_extra) + (g_file_extra == 1 ? " new block" : " new blocks") + " from the file " + (g_file_extra == 1 ? "was" : "were") + " added" + (g_smsg.rfind("Loaded", 0) == 0 ? " too" : "") + " (the \"new\" count says whether " + (g_file_extra == 1 ? "it is" : "they are") + " in the running game).";
    g_smsg += " " + more;
    COMBO_LOG("script & boxes: " + chr + " " + r.state + ": " + more);
    g_file_extra = 0;
  }
  struct NewUnit { std::string stem; std::vector<uint8_t> code; bool routine = false; bool edited = false; };
  std::map<std::pair<std::string, std::string>, NewUnit> g_new_units;
  // A cached routine can still be present in memory after its table was
  // repointed. Verify the entry the game resolves and reject pre/post hooks.
  bool liveTauntSetup(const ops::Ctx& c,const std::string& chr,int side){
    const auto& routines=g_states[side].routines;
    for(const auto* suffix:{""," (pre)"," (post)"}){
      const auto name=std::string(pose::tauntSetup)+suffix;
      if(std::find(routines.begin(),routines.end(),name)!=routines.end() ||
         g_rswaps.count({chr,name}) || g_rswaps.count({"CMN",name}) ||
         g_new_units.count({chr,name}) || g_new_units.count({"CMN",name}) ||
         g_risc_rswaps.count(name))return false;
    }
    CommonNow common;
    std::string reason;
    if(!commonNow(asw_engine::get(),common,reason))return false;
    const auto* setup=sharedStart(pose::tauntSetup);
    if(!setup || !pose::safeTauntSetup(c,unitBytes(setup)))return false;
    int definitions=0;
    bool active=false;
    walkCode(common.code,[&](const uint8_t* q,int op,int size){
      if((op==15 || op==77 || op==78 || op==8) && size>=36 && cstr(q+4,32)==pose::tauntSetup){
        ++definitions;
        if(op==15 && q==setup)active=true;
      }
      return true;
    });
    if(!active || definitions!=1)return false;
    const auto offset=static_cast<uint64_t>(setup-common.code);
    int entries=0;
    for(int j=0;j<common.n;++j){
      const auto value=u32(common.arr+static_cast<size_t>(j)*24+0x10);
      if(value==offset || value==offset+36)++entries;
    }
    return entries==1;
  }
  bool customKeysSeparate(const std::string& chr,const pose::BranchUse& branch){
    for(const auto& [key,unit]:g_new_units)
      if(key.first==chr && !branch.separate(ctx(),unit.code))return false;
    return true;
  }
  bool gameHas(const std::string& chr, const std::string& key) {
    const std::string name = objName(key);
    const auto in = [&](const States& f) { return std::find(f.names.begin(), f.names.end(), name) != f.names.end() || std::find(f.routines.begin(), f.routines.end(), name) != f.routines.end(); };
    if (isObj(key)) {
      const auto it = g_ef.find(chr);
      if (it == g_ef.end()) return false;
      for (const States& f : it->second.files) if (in(f)) return true;
      return false;
    }
    asw_engine* engine = asw_engine::get();
    for (int i = 0; i < 2; i++) {
      asw_entity* e = engine ? engine->players[i].entity : nullptr;
      if (e && sideChr(e) == chr && in(g_states[i])) return true;
    }
    return false;
  }
  bool newHeld(const std::string& chr, const std::string& state) { return g_new_units.count({chr, state}) != 0; }
  bool newUnit(const std::string& chr, const std::string& state) { return g_new_units.count({chr, state}) != 0 && !gameHas(chr, state); }
  bool newRoutine(const std::string& chr, const std::string& state) {
    const auto it = g_new_units.find({chr, state});
    return it != g_new_units.end() && it->second.routine;
  }
  const uint8_t* newCode(const std::string& chr, const std::string& state) {
    const auto it = g_new_units.find({chr, state});
    return it != g_new_units.end() && it->second.code.size() >= 40 && !gameHas(chr, state) ? it->second.code.data() : nullptr;
  }
  struct LiveAdd { std::string chr, key; const uint8_t* holder = nullptr; const uint8_t* file = nullptr; size_t slot = 0; uint32_t hash = 0, ours = 0; const uint8_t* block = nullptr; bool said = false; };
  std::vector<LiveAdd> g_live;
  std::map<std::pair<std::string, std::string>, std::string> g_live_note;
  std::map<std::pair<std::string, std::string>, ULONGLONG> g_live_wait;
  std::set<const uint8_t*> g_live_rescan;
  ULONGLONG g_live_tried = 0;
  bool liveBlockOf(const std::string& chr, const std::string& key, const uint8_t* p) {
    if (!p || !newUnit(chr, key)) return false;
    for (const LiveAdd& r : g_live) if (r.chr == chr && r.key == key && r.block == p) return true;
    return false;
  }
  const uint8_t* liveStartIn(const uint8_t* file, const std::string& name) {
    if (!file) return nullptr;
    for (const LiveAdd& r : g_live) if (r.file == file && objName(r.key) == name) return r.block;
    return nullptr;
  }
  std::map<const uint8_t*, std::map<uint32_t, std::vector<uint32_t>>> g_live_starts;
  constexpr size_t kStateList = 0x20, kRoutineList = 0x30;
  uint32_t nameHash(const std::string& s) {
    uint32_t h = 0;
    for (const char ch : s) h = h * 137u + static_cast<uint32_t>(static_cast<int>(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch));
    return h;
  }
  uint32_t rowHash(const uint8_t* p) {
    std::string s;
    for (size_t k = 0; k < 64 && p[k] && p[k] != '\r' && p[k] != '\n'; k++) s += static_cast<char>(p[k]);
    return nameHash(s);
  }
  struct LiveTable { const uint8_t* file = nullptr; const uint8_t* code = nullptr; uint8_t* table = nullptr; uint8_t* arr = nullptr; int n = 0, cap = 0; uint64_t vt = 0; int skip = 0; };
  uint64_t u64(const uint8_t* p) { uint64_t v; std::memcpy(&v, p, 8); return v; }
  bool liveShape(const uint8_t* holder, size_t slot, LiveTable& t, std::string& why) {
    if (!holder || !readable(holder, 0x58)) { why = "the script isn't there"; return false; }
    t.file = *reinterpret_cast<const uint8_t* const*>(holder);
    t.code = *reinterpret_cast<const uint8_t* const*>(holder + 8);
    if (!quickScript(t.file)) { why = "the script isn't loaded"; return false; }
    if (t.code != t.file + 4 + static_cast<size_t>(u32(t.file)) * 36) { why = "the script isn't laid out as expected"; return false; }
    t.table = *reinterpret_cast<uint8_t* const*>(holder + slot);
    if (!t.table || !writable(t.table, 0x18)) { why = "the game's list isn't there"; return false; }
    t.arr = *reinterpret_cast<uint8_t* const*>(t.table + 8);
    t.n = i32(t.table + 0x10);
    t.cap = i32(t.table + 0x14);
    if (t.n < 1 || t.cap < t.n || t.cap > 100000 || !t.arr || !writable(t.arr, static_cast<size_t>(t.cap) * 24)) { why = "the game's list isn't laid out as expected"; return false; }
    t.vt = u64(t.arr);
    const uintptr_t exe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (t.vt < exe || t.vt >= exeEnd()) { why = "the game's list entries aren't the kind expected"; return false; }
    uint32_t last = 0;
    for (int j = 0; j < t.n; j++) {
      const uint8_t* e = t.arr + static_cast<size_t>(j) * 24;
      const uint32_t h = u32(e + 8);
      if (u64(e) != t.vt || h < last) { why = "the game's list isn't in the order expected"; return false; }
      last = h;
    }
    return true;
  }
  int liveFind(const LiveTable& t, uint32_t hash, uint32_t offset, bool any) {
    int lo = 0, hi = t.n;
    while (lo < hi) {
      const int mid = (lo + hi) / 2;
      if (u32(t.arr + static_cast<size_t>(mid) * 24 + 8) < hash) lo = mid + 1; else hi = mid;
    }
    for (int j = lo; j < t.n && u32(t.arr + static_cast<size_t>(j) * 24 + 8) == hash; j++)
      if (any || u32(t.arr + static_cast<size_t>(j) * 24 + 0x10) == offset) return j;
    return -1;
  }
  bool liveTable(const uint8_t* holder, size_t slot, LiveTable& t, std::string& why) {
    if (!liveShape(holder, slot, t, why)) return false;
    int ours = 0;
    for (int j = 0; j < t.n; j++) if (oursAt(t.file, t.code + u32(t.arr + static_cast<size_t>(j) * 24 + 0x10))) ours++;
    if (slot == kStateList) {
      const uint32_t count = u32(t.file);
      if (static_cast<uint32_t>(t.n) < count || static_cast<uint32_t>(t.n) > count + static_cast<uint32_t>(ours)) { why = "the game's move list has " + std::to_string(t.n) + " entries for a script of " + std::to_string(count) + " states"; return false; }
      for (uint32_t k = 0; k < count; k++) {
        const uint8_t* row = t.file + 4 + static_cast<size_t>(k) * 36;
        const std::string name = cstr(row, 32);
        const uint32_t h = rowHash(row);
        bool found = liveFind(t, h, u32(row + 32), false) >= 0;
        if (!found) {
          const int j = liveFind(t, h, 0, true);
          found = j >= 0 && (oursAt(t.file, t.code + u32(row + 32)) || oursAt(t.file, t.code + u32(t.arr + static_cast<size_t>(j) * 24 + 0x10)));
        }
        if (!found) { why = "the game's move list has no entry that fits " + name; return false; }
      }
      return true;
    }
    const bool walked = g_live_starts.count(t.file) != 0;
    std::map<uint32_t, std::vector<uint32_t>>& starts = g_live_starts[t.file];
    if (!walked)
      walkCode(t.code, [&](const uint8_t* q, int op, int size) {
        if (op == 15 && size >= 36) starts[nameHash(cstr(q + 4, 32))].push_back(static_cast<uint32_t>(q - t.code));
        return true;
      });
    int at = 0, after = 0;
    for (int j = 0; j < t.n; j++) {
      const uint8_t* e = t.arr + static_cast<size_t>(j) * 24;
      const uint32_t v = u32(e + 0x10);
      if (oursAt(t.file, t.code + v)) continue;
      const auto s = starts.find(u32(e + 8));
      if (s == starts.end()) { why = "the game's routine list has an entry that fits no routine of the script"; return false; }
      if (std::find(s->second.begin(), s->second.end(), v) != s->second.end()) at++;
      else if (v >= 36 && std::find(s->second.begin(), s->second.end(), v - 36) != s->second.end()) after++;
      else { why = "the game's routine list has an entry that doesn't point at its routine"; return false; }
    }
    if (at && after) { why = "the game's routine list points at its routines in two ways"; return false; }
    if (!at && !after) { why = "the game's routine list has no entry of the game's own left to go by"; return false; }
    t.skip = after ? 36 : 0;
    return true;
  }
  void liveMoved(const uint8_t* file, const uint8_t* old, int n, uint8_t* neu, int pos, int by) {
    const uint8_t* const end = old + static_cast<size_t>(n) * 24;
    auto fix = [&](uint32_t*& entry) {
      const uint8_t* p = reinterpret_cast<const uint8_t*>(entry);
      if (p < old || p >= end) return;
      const size_t idx = static_cast<size_t>(p - old) / 24, rem = static_cast<size_t>(p - old) % 24;
      const size_t now = by > 0 ? idx + (idx >= static_cast<size_t>(pos) ? 1 : 0) : idx - (idx > static_cast<size_t>(pos) ? 1 : 0);
      entry = reinterpret_cast<uint32_t*>(neu + now * 24 + rem);
    };
    for (auto& [k, sw] : g_swaps) for (auto& a : sw.at) fix(a.entry);
    auto routines = [&](RSwap& r) {
      for (auto& a : r.sw.at) fix(a.entry);
      for (RPlace& p : r.places) if (p.arr == old) { p.arr = neu; p.n = n + by; }
    };
    for (auto& [k, r] : g_rswaps) routines(r);
    for (auto& [k, r] : g_risc_rswaps) routines(r);
    for (Stuck& s : g_stuck) {
      fix(s.at.entry);
      if (s.place.arr == old) { s.place.arr = neu; s.place.n = n + by; }
    }
    const uintptr_t lo = reinterpret_cast<uintptr_t>(old), hi = reinterpret_cast<uintptr_t>(end);
    for (auto& [buf, copies] : g_table_copies)
      for (TableCopy& tc : copies)
        if (tc.base < hi && lo < tc.base + tc.size) {
          tc.base = reinterpret_cast<uintptr_t>(neu) + 0x10;
          tc.size = n + by > 1 ? static_cast<size_t>(n + by - 1) * 24 + 16 - 0x10 : 0;
        }
    if (neu == old) return;
    if (const auto it = g_table_scans.find(file); it != g_table_scans.end()) {
      g_scan_orphans.push_back(std::move(it->second));
      g_table_scans.erase(it);
      g_live_rescan.insert(file);
    }
  }
  bool liveInsert(LiveTable& t, uint32_t hash, uint32_t offset, std::string& why) {
    int pos = 0;
    while (pos < t.n && u32(t.arr + static_cast<size_t>(pos) * 24 + 8) < hash) pos++;
    uint8_t entry[24] = {};
    std::memcpy(entry, &t.vt, 8);
    std::memcpy(entry + 8, &hash, 4);
    std::memcpy(entry + 0x10, &offset, 4);
    if (t.n < t.cap) {
      std::memmove(t.arr + static_cast<size_t>(pos + 1) * 24, t.arr + static_cast<size_t>(pos) * 24, static_cast<size_t>(t.n - pos) * 24);
      std::memcpy(t.arr + static_cast<size_t>(pos) * 24, entry, 24);
      const int n = t.n + 1;
      std::memcpy(t.table + 0x10, &n, 4);
      liveMoved(t.file, t.arr, t.n, t.arr, pos, 1);
      t.n = n;
      return true;
    }
    if (!RC::Unreal::GMalloc || !*RC::Unreal::GMalloc) { why = "the game's allocator wasn't found"; return false; }
    const int cap = t.n + 32;
    uint8_t* neu = static_cast<uint8_t*>((*RC::Unreal::GMalloc)->Malloc(static_cast<size_t>(cap) * 24));
    if (!neu) { why = "the game gave no memory for a longer list"; return false; }
    std::memset(neu, 0, static_cast<size_t>(cap) * 24);
    for (int j = 0; j < cap; j++) std::memcpy(neu + static_cast<size_t>(j) * 24, &t.vt, 8);
    std::memcpy(neu, t.arr, static_cast<size_t>(pos) * 24);
    std::memcpy(neu + static_cast<size_t>(pos) * 24, entry, 24);
    std::memcpy(neu + static_cast<size_t>(pos + 1) * 24, t.arr + static_cast<size_t>(pos) * 24, static_cast<size_t>(t.n - pos) * 24);
    uint8_t* old = t.arr;
    const int n = t.n + 1;
    std::memcpy(t.table + 8, &neu, 8);
    std::memcpy(t.table + 0x14, &cap, 4);
    std::memcpy(t.table + 0x10, &n, 4);
    liveMoved(t.file, old, t.n, neu, pos, 1);
    (*RC::Unreal::GMalloc)->Free(old);
    t.arr = neu;
    t.cap = cap;
    t.n = n;
    return true;
  }
  bool liveRemove(const LiveAdd& r, std::string& why) {
    LiveTable t;
    if (!liveShape(r.holder, r.slot, t, why) || t.file != r.file) return true;
    if (liveFind(t, r.hash, r.ours, false) < 0) return true;
    if (!liveTable(r.holder, r.slot, t, why)) return false;
    const int pos = liveFind(t, r.hash, r.ours, false);
    if (pos < 0 || t.n < 2) { why = "it is the list's only entry"; return false; }
    std::memmove(t.arr + static_cast<size_t>(pos) * 24, t.arr + static_cast<size_t>(pos + 1) * 24, static_cast<size_t>(t.n - pos - 1) * 24);
    uint8_t* last = t.arr + static_cast<size_t>(t.n - 1) * 24;
    std::memset(last, 0, 24);
    std::memcpy(last, &t.vt, 8);
    const int n = t.n - 1;
    std::memcpy(t.table + 0x10, &n, 4);
    liveMoved(t.file, t.arr, t.n, t.arr, pos, -1);
    COMBO_LOG("script & boxes: " + r.chr + " " + r.key + ": taken out of the game's list again (" + std::to_string(n) + " entries left)");
    return true;
  }
  void liveOff() {
    for (const LiveAdd& r : g_live) {
      std::string why;
      if (!liveRemove(r, why)) COMBO_LOG("script & boxes: " + r.chr + " " + r.key + ": couldn't be taken out of the game's list (" + why + "): its entry stays until the script is loaded again");
    }
    g_live.clear();
    g_live_note.clear();
    g_live_wait.clear();
    g_live_rescan.clear();
    g_live_starts.clear();
  }
  int liveEnsure(const std::string& chr, const std::string& key, const NewUnit& nu, const uint8_t* holder, std::string& why) {
    const size_t slot = nu.routine ? kRoutineList : kStateList;
    const std::string name = objName(key);
    const uint32_t hash = nameHash(name);
    auto rec = std::find_if(g_live.begin(), g_live.end(), [&](const LiveAdd& r) { return r.chr == chr && r.key == key && r.holder == holder && r.slot == slot; });
    if (rec != g_live.end()) {
      LiveTable q;
      std::string no;
      if (liveShape(holder, slot, q, no) && q.file == rec->file && liveFind(q, hash, rec->ours, false) >= 0 && readable(rec->block, nu.code.size()) &&
          std::memcmp(rec->block, nu.code.data(), nu.code.size()) == 0) return 1;
    }
    for (const char c : name) if (c < 0x21 || c > 0x7E) { why = "its name has a character the game's list can't take"; return 0; }
    if (nu.code.size() < 40 || i32(nu.code.data()) != (nu.routine ? 15 : 0) || cstr(nu.code.data() + 4, 32) != name) { why = "its code doesn't start with its own name"; return 0; }
    LiveTable t;
    if (!liveShape(holder, slot, t, why)) return 0;
    auto& mem = g_swap_mem[t.file];
    uint8_t* block = nullptr;
    for (auto& [p, n] : mem) if (n == nu.code.size() && std::memcmp(p, nu.code.data(), n) == 0) block = p;
    if (!block) {
      block = takeNear(t.file, t.code, nu.code.size() + 64, false);
      if (!block) {
        const auto ns = g_near_search.find(t.file);
        if (ns != g_near_search.end() && (ns->second.none || ns->second.no_commit)) { why = kNoRoomNote; return 0; }
        return 2;
      }
      std::memcpy(block, nu.code.data(), nu.code.size());
      mem.push_back({block, nu.code.size()});
    }
    if (!liveTable(holder, slot, t, why)) return 0;
    const int have = liveFind(t, hash, 0, true);
    if (have >= 0) {
      const uint32_t v = u32(t.arr + static_cast<size_t>(have) * 24 + 0x10);
      const uint8_t* at = t.code + v - (nu.routine ? t.skip : 0);
      const bool mine = (rec != g_live.end() && v == rec->ours) || (oursAt(t.file, at) && readable(at, 36) && i32(at) == (nu.routine ? 15 : 0) && cstr(at + 4, 32) == name);
      if (!mine) { why = "the game's list already has an entry under that name"; return 0; }
    }
    const uint64_t ours = static_cast<uint64_t>(block - t.code) + static_cast<uint64_t>(nu.routine ? t.skip : 0);
    if (block < t.code || ours > 0xFFFFFFFFull) { why = "its copy is out of the list's reach"; return 0; }
    const int before = t.n;
    const bool same = have >= 0 && u32(t.arr + static_cast<size_t>(have) * 24 + 0x10) == static_cast<uint32_t>(ours);
    if (have >= 0) {
      const uint32_t v = static_cast<uint32_t>(ours);
      std::memcpy(t.arr + static_cast<size_t>(have) * 24 + 0x10, &v, 4);
    } else if (!liveInsert(t, hash, static_cast<uint32_t>(ours), why)) return 0;
    if (rec != g_live.end()) g_live.erase(rec);
    g_live.push_back({chr, key, holder, t.file, slot, hash, static_cast<uint32_t>(ours), block});
    if (same) return 1;
    char at[32];
    snprintf(at, sizeof(at), "%p", static_cast<const void*>(holder));
    COMBO_LOG("script & boxes: " + chr + " " + key + ": " + (have >= 0 ? "its entry in the game's list points at the new code" : "added to the game's list") + " (" + std::string(nu.routine ? "routine" : "state") + ", " +
              std::to_string(nu.code.size()) + " bytes, list " + std::to_string(before) + " -> " + std::to_string(t.n) + " of " + std::to_string(t.cap) + ", script holder " + at + ")");
    return 1;
  }
  void liveSync(const asw_engine* engine, asw_entity* const ents[2]) {
    if (g_new_units.empty() && g_live.empty() && g_live_rescan.empty()) return;
    if (GetTickCount64() - g_live_tried < 250) return;
    g_live_tried = GetTickCount64();
    for (size_t i = g_live.size(); i-- > 0;) {
      const auto unit = g_new_units.find({g_live[i].chr, g_live[i].key});
      if (unit != g_new_units.end() && g_live[i].slot == (unit->second.routine ? kRoutineList : kStateList) && !gameHas(g_live[i].chr, g_live[i].key)) continue;
      std::string why;
      if (liveRemove(g_live[i], why)) { g_live.erase(g_live.begin() + static_cast<ptrdiff_t>(i)); continue; }
      if (!g_live[i].said) {
        g_live[i].said = true;
        COMBO_LOG("script & boxes: " + g_live[i].chr + " " + g_live[i].key + ": can't be taken out of the game's list yet (" + why + "): tried again");
      }
    }
    for (auto it = g_live_note.begin(); it != g_live_note.end();) it = g_new_units.count(it->first) ? std::next(it) : g_live_note.erase(it);
    for (auto it = g_live_wait.begin(); it != g_live_wait.end();) it = g_new_units.count(it->first) ? std::next(it) : g_live_wait.erase(it);
    for (auto it = g_live_rescan.begin(); it != g_live_rescan.end();) {
      const uint8_t* file = *it;
      if (g_table_copies.count(file) || g_table_scans.count(file)) { it = g_live_rescan.erase(it); continue; }
      bool started = false;
      for (int i = 0; i < 2 && !started; i++)
        if (ents[i] && g_states[i].buf == file) {
          startScan(g_states[i], g_states[1 - i].buf != file ? g_states[1 - i].buf : nullptr, sideChr(ents[i]));
          started = true;
        }
      for (const auto& [c, ef] : g_ef)
        for (const States& f : ef.files)
          if (!started && f.buf == file) {
            startScan(f, nullptr, c + "'s object script");
            started = true;
          }
      it = started ? g_live_rescan.erase(it) : std::next(it);
    }
    if (!engine || !ents[0] || !ents[1]) return;
    for (const auto& [k, nu] : g_new_units) {
      if (isShared(k.second)) continue;
      std::string note;
      bool unread = false;
      if (!isObj(k.second))
        for (int i = 0; i < 2; i++) if (sideChr(ents[i]) == k.first && (!g_states[i].buf || g_states[i].names.empty())) unread = true;
      if (unread) continue;
      if (!inFight(k.first, ents)) note = "its fighter isn't in this fight";
      else if (gameHas(k.first, k.second)) note = "the game's own script has one of that name in this fight, so it is left alone";
      else {
        if (const auto w = g_live_wait.find(k); w != g_live_wait.end() && GetTickCount64() < w->second) continue;
        std::vector<const uint8_t*> holders;
        if (isObj(k.second)) {
          wantEf(k.first, ents);
          for (const uint8_t* h : routineHolders(k, ents, engine)) {
            const uint8_t* f = readable(h, 0x10) ? *reinterpret_cast<const uint8_t* const*>(h) : nullptr;
            if (efFile(k.first, f) && *reinterpret_cast<const uint8_t* const*>(h + 8) == f + 4 + static_cast<size_t>(u32(f)) * 36) holders.push_back(h);
          }
        } else {
          for (int i = 0; i < 2; i++)
            if (ents[i] && sideChr(ents[i]) == k.first && ents[i]->bbs_file && std::find(holders.begin(), holders.end(), reinterpret_cast<const uint8_t*>(ents[i]->bbs_file)) == holders.end())
              holders.push_back(reinterpret_cast<const uint8_t*>(ents[i]->bbs_file));
        }
        int on = 0, waiting = 0;
        std::string bad;
        for (const uint8_t* h : holders) {
          std::string why;
          const int res = liveEnsure(k.first, k.second, nu, h, why);
          if (res == 1) on++;
          else if (res == 2) waiting++;
          else if (bad.empty()) bad = why;
        }
        if (on && bad.empty() && !waiting) note = "in the game";
        else if (on) note = "in the game for " + std::to_string(on) + " of its script's " + std::to_string(holders.size()) + " copies" + (bad.empty() ? std::string() : " (" + bad + ")");
        else if (waiting) note = "waiting for memory near the script";
        else if (holders.empty() && isObj(k.second)) note = "waiting for the object script to be found (put one of its objects out)";
        else note = "not in the game: " + (bad.empty() ? std::string("its script wasn't found") : bad);
        if (!bad.empty()) g_live_wait[k] = GetTickCount64() + 3000;
        else g_live_wait.erase(k);
      }
      std::string& said = g_live_note[k];
      if (said != note) {
        said = note;
        COMBO_LOG("script & boxes: " + k.first + " " + k.second + " (new): " + note);
      }
    }
  }
  void commitNew(const SReq& r, const std::string& chr, std::vector<uint8_t> out, const std::string& done, bool by_hand) {
    const auto it = g_new_units.find({chr, r.state});
    if (it == g_new_units.end()) return;
    NewUnit& nu = it->second;
    const std::string name = objName(r.state);
    if (out.size() < 40 || i32(out.data()) != (nu.routine ? 15 : 0) || cstr(out.data() + 4, 32) != name) {
      refuse(r, chr, "Not changed: " + name + " is new, and the game finds it by the name on its first line, so that line stays as it is.");
      return;
    }
    if (out == nu.code) { g_smsg = done; if (!by_hand) nu.edited = false; return; }
    nu.edited = by_hand;
    g_code_gen++;
    std::vector<uint8_t*> blocks;
    bool live = false, wrote = out.size() == nu.code.size();
    for (const LiveAdd& rec : g_live) {
      if (rec.chr != chr || rec.key != r.state) continue;
      live = true;
      uint8_t* b = const_cast<uint8_t*>(rec.block);
      if (!writable(b, nu.code.size()) || std::memcmp(b, nu.code.data(), nu.code.size()) != 0) wrote = false;
      else if (std::find(blocks.begin(), blocks.end(), b) == blocks.end()) blocks.push_back(b);
    }
    wrote = wrote && live;
    if (wrote) for (uint8_t* b : blocks) std::memcpy(b, out.data(), out.size());
    const size_t before = nu.code.size();
    nu.code = std::move(out);
    g_live_wait.erase({chr, r.state});
    g_live_tried = 0;
    g_sel_cache[0] = Sel{};
    g_sel_cache[1] = Sel{};
    g_smsg = done + (live ? std::string() : " It isn't in the running game yet: the \"new\" count says why.");
    COMBO_LOG("script & boxes: " + chr + " " + r.state + " (new): changed in the editor (" + std::to_string(before) + " -> " + std::to_string(nu.code.size()) + " bytes, " +
              (wrote ? "written where it is" : live ? "put in a new place" : "not in the game yet") + ")");
  }
  std::vector<std::pair<std::string, std::string>> fileBlocks(const std::string& text) {
    std::vector<std::pair<std::string, std::string>> out;
    static const std::pair<const char*, const char*> kKeys[] = {{"beginState", ""}, {"beginSubroutine", ""}, {"preSubroutineBegin", " (pre)"}, {"postSubroutineBegin", " (post)"}};
    size_t pos = text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF ? 3 : 0;
    while (pos < text.size()) {
      size_t eol = text.find('\n', pos);
      if (eol == std::string::npos) eol = text.size();
      const std::string l = trim(text.substr(pos, eol - pos));
      const size_t colon = l.find(':');
      const char* suffix = nullptr;
      if (colon != std::string::npos) {
        const std::string head = trim(l.substr(0, colon));
        for (const auto& [k, suf] : kKeys) if (head == k) suffix = suf;
      }
      if (suffix) {
        const size_t a = l.find("s32'", colon);
        const size_t b = a == std::string::npos ? a : l.find('\'', a + 4);
        out.push_back({b == std::string::npos || b == a + 4 ? std::string() : l.substr(a + 4, b - a - 4) + suffix, std::string()});
      }
      if (!out.empty()) out.back().second.append(text, pos, (std::min)(eol + 1, text.size()) - pos);
      pos = eol + 1;
    }
    return out;
  }
  struct FileItem { std::string key; int kind = 0; std::vector<uint8_t> code; bool back = false; };
  struct FileJob { bool on = false, reload = false; int side = -1; std::string chr, prefix, stem; std::vector<FileItem> items; size_t at = 0; int loaded = 0, same = 0, fresh = 0, failed = 0, kept = 0, other = 0; std::string first_fail; };
  FileJob g_file_job;
  struct FileWatch { std::string chr, prefix, stem; std::set<std::string> put; };
  std::vector<FileWatch> g_file_watch;
  std::vector<SReq> g_file_queue;
  bool g_file_reload = false;
  std::string g_reload_chr, g_reload_want;
  bool watchHolds(const FileWatch& w, const std::string& chr, const std::string& key) {
    return w.chr == chr && key.rfind(w.prefix, 0) == 0 && isObj(key) == isObj(w.prefix + "x") && isShared(key) == isShared(w.prefix + "x");
  }
  FileWatch* watchOf(const std::string& chr, const std::string& prefix, const std::string& stem) {
    for (FileWatch& w : g_file_watch)
      if (w.chr == chr && w.prefix == prefix && w.stem == stem) return &w;
    return nullptr;
  }
  bool unitExists(int side, const std::string& chr, const std::string& key) {
    if (isShared(key)) return sharedRoutines(asw_engine::get()).count(sharedName(key)) != 0;
    const std::string name = objName(key);
    if (isObj(key)) {
      const auto it = g_ef.find(chr);
      if (it == g_ef.end()) return false;
      for (const States& f : it->second.files)
        if (std::find(f.names.begin(), f.names.end(), name) != f.names.end() || std::find(f.routines.begin(), f.routines.end(), name) != f.routines.end()) return true;
      return false;
    }
    if (side < 0 || side > 1) return false;
    const States& st = g_states[side];
    return std::find(st.names.begin(), st.names.end(), name) != st.names.end() || std::find(st.routines.begin(), st.routines.end(), name) != st.routines.end();
  }
  void fileJobDone(const std::string& lead) {
    FileJob& j = g_file_job;
    g_smsg = lead + j.stem + ".bbs: " + std::to_string(j.loaded) + " changed, " + std::to_string(j.same) + " the same as what is on" +
             (j.fresh ? ", " + std::to_string(j.fresh) + " new (not in the game's file: the \"new\" count says for each one whether it is in the running game; they also go into the pak that \"Make mod pak\" writes)" : std::string()) +
             (j.failed ? ", " + std::to_string(j.failed) + " not loaded (" + j.first_fail + ")" : std::string()) +
             (j.kept ? ", " + std::to_string(j.kept) + " changed in the editor and kept as they are" : std::string()) +
             (j.other ? ", " + std::to_string(j.other) + " put back or loaded from somewhere else since, left as they are (load the file again to take them)" : std::string()) + ".";
    COMBO_LOG("script & boxes: " + g_smsg);
    if (j.reload) imgui_overlay::note(g_smsg);
    j = FileJob{};
  }
  void versionRequest(const SReq& r, const std::string& chr, int kind, asw_entity* const ents[2]);
  bool takeNew(const std::string& chr, const std::string& key, const std::string& text, const std::string& stem, std::string& err) {
    const std::string name = objName(key);
    const bool routine = trim(text).rfind("beginState", 0) != 0;
    if (isShared(key) || name.find(" (") != std::string::npos || name.size() > 31) { err = name + ": the game has no such " + std::string(routine ? "routine" : "state") + " and it can't be added as new"; return false; }
    std::vector<uint8_t> code;
    if (!assemble(text, name, routine, code, err) || code.size() < 40) { err = name + ": " + (err.empty() ? std::string("couldn't be read") : err); return false; }
    g_new_units[{chr, key}] = NewUnit{stem, std::move(code), routine};
    g_code_gen++;
    g_sel_cache[0] = Sel{};
    g_sel_cache[1] = Sel{};
    return true;
  }
  void wholeFile(const SReq& r, const std::string& chr, asw_entity* const ents[2]) {
    const std::string prefix = r.state, stem = r.folder;
    if (g_file_job.on) { g_smsg = "Still loading " + g_file_job.stem + ".bbs: wait for it to finish."; return; }
    if (isObj(prefix + "x")) {
      const auto ef = g_ef.find(chr);
      if (ef == g_ef.end() || ef->second.files.empty()) { g_smsg = chr + "'s object script hasn't been found in the game yet, so nothing was loaded. " + kEfWait; return; }
    }
    const std::filesystem::path f = unitDir(chr, prefix + "x") / (stem + ".bbs");
    std::ifstream in(f, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    if (!in) { g_smsg = "Couldn't read " + stem + ".bbs."; return; }
    const std::vector<std::pair<std::string, std::string>> blocks = fileBlocks(ss.str());
    if (blocks.empty()) { g_smsg = stem + ".bbs holds no state or routine."; return; }
    if (!g_file_reload) {
      g_file_watch.erase(std::remove_if(g_file_watch.begin(), g_file_watch.end(), [&](const FileWatch& w) { return w.chr == chr && w.prefix == prefix && w.stem == stem; }), g_file_watch.end());
      g_file_watch.push_back(FileWatch{chr, prefix, stem, {}});
    }
    FileWatch* watch = watchOf(chr, prefix, stem);
    for (auto it = g_new_units.begin(); it != g_new_units.end();) {
      const bool same_place = it->first.first == chr && it->second.stem == stem && isObj(it->first.second) == isObj(prefix + "x") && isShared(it->first.second) == isShared(prefix + "x");
      it = same_place && !(g_file_reload && it->second.edited) ? g_new_units.erase(it) : std::next(it);
    }
    g_last_paste = LastPaste{};
    FileJob& j = g_file_job;
    j = FileJob{};
    j.side = r.side;
    j.chr = chr;
    j.prefix = prefix;
    j.stem = stem;
    j.reload = g_file_reload;
    std::vector<std::string> seen;
    auto fail = [&](const std::string& why) { j.failed++; if (j.first_fail.empty()) j.first_fail = why; };
    for (const auto& [name, text] : blocks) {
      if (name.empty()) { fail("a block without a name"); continue; }
      if (std::find(seen.begin(), seen.end(), name) != seen.end()) { fail(name + " is in the file twice"); continue; }
      seen.push_back(name);
      const std::string key = prefix + name;
      std::vector<uint8_t> code;
      std::string err;
      if (!unitExists(r.side, chr, key)) {
        if (const auto held = g_new_units.find({chr, key}); j.reload && held != g_new_units.end() && held->second.edited) { j.kept++; continue; }
        if (takeNew(chr, key, text, stem, err)) j.fresh++;
        else fail(err);
        continue;
      }
      const int kind = unitKind(r.side, chr, key);
      const std::vector<uint8_t> today = todayBytes(r.side, chr, key, kind);
      if (today.empty()) { fail(name + ": the game's own couldn't be read"); continue; }
      if (!assemble(text, name, routineKind(kind), code, err)) { fail(name + ": " + err); continue; }
      if (j.reload && !(chr == g_reload_chr && key == g_reload_want)) {
        bool touched = std::any_of(g_sedits.begin(), g_sedits.end(), [&](const auto& kv) { return kv.first.chr == chr && kv.first.state == key; });
        if (const auto sw = g_swaps.find({chr, key}); sw != g_swaps.end() && sw->second.folder.rfind("edit:", 0) == 0) touched = true;
        if (const auto rs = g_rswaps.find(rkeyOf(chr, key)); rs != g_rswaps.end() && rs->second.sw.folder.rfind("edit:", 0) == 0) touched = true;
        if (touched) { j.kept++; continue; }
      }
      const std::string* folder = nullptr;
      if (routineKind(kind)) { const auto rs = g_rswaps.find(rkeyOf(chr, key)); if (rs != g_rswaps.end()) folder = &rs->second.sw.folder; }
      else { const auto sw = g_swaps.find({chr, key}); if (sw != g_swaps.end()) folder = &sw->second.folder; }
      const bool from_here = folder && (*folder == "file:" + stem || *folder == "edit:" + stem);
      if (j.reload && (folder ? !from_here : watch && watch->put.count(key) > 0)) { j.other++; continue; }
      const std::vector<uint8_t>* on = nullptr;
      if (routineKind(kind)) { const auto rs = g_rswaps.find(rkeyOf(chr, key)); if (rs != g_rswaps.end()) on = &rs->second.sw.code; }
      else { const auto sw = g_swaps.find({chr, key}); if (sw != g_swaps.end()) on = &sw->second.code; }
      if (on ? *on == code : code == today) { if (from_here && watch) watch->put.insert(key); j.same++; continue; }
      FileItem item;
      item.key = key;
      item.kind = kind;
      item.back = code == today;
      item.code = std::move(code);
      j.items.push_back(std::move(item));
    }
    if (j.items.empty()) { fileJobDone(j.reload ? "Reloaded " : "Loaded "); return; }
    j.on = true;
    g_smsg = "Loading " + stem + ".bbs: " + std::to_string(j.items.size()) + " changed blocks to put on...";
  }
  void histMark(const std::string& text, const std::string& key);
  bool fileJobStep(asw_entity* const ents[2]) {
    FileJob& j = g_file_job;
    if (!j.on) return false;
    if (j.side < 0 || j.side > 1 || !ents[j.side] || sideChr(ents[j.side]) != j.chr) {
      j.failed += static_cast<int>(j.items.size() - j.at);
      if (j.first_fail.empty()) j.first_fail = "the fighter changed before the rest was put on";
      fileJobDone("Stopped ");
      return true;
    }
    const ULONGLONG t0 = GetTickCount64();
    for (int n = 0; j.at < j.items.size() && n < 4 && GetTickCount64() - t0 < 6; n++, j.at++) {
      FileItem& item = j.items[j.at];
      for (int i = 0; i < 2; i++)
        if (ents[i] && !g_states[i].buf) readStates(ents[i], g_states[i]);
      SReq one;
      one.t = SReq::Version;
      one.side = j.side;
      one.state = item.key;
      one.folder = item.back ? std::string() : "file:" + j.stem;
      g_smsg.clear();
      g_ready_code = item.back ? nullptr : &item.code;
      versionRequest(one, j.chr, item.kind, ents);
      g_ready_code = nullptr;
      if (item.back || g_smsg.rfind("Loaded", 0) == 0) {
        j.loaded++;
        if (FileWatch* w = watchOf(j.chr, j.prefix, j.stem)) {
          if (item.back) w->put.erase(item.key);
          else w->put.insert(item.key);
        }
      }
      else { j.failed++; if (j.first_fail.empty()) j.first_fail = g_smsg.empty() ? objName(sharedName(item.key)) + " couldn't be put on" : g_smsg; }
    }
    if (j.at >= j.items.size()) { const bool again = j.reload; fileJobDone(again ? "Reloaded " : "Loaded "); histMark(again ? "Reloaded file" : "Loaded file", std::string()); }
    else g_smsg = "Loading " + j.stem + ".bbs: " + std::to_string(j.at) + " of " + std::to_string(j.items.size()) + " changed blocks put on...";
    return true;
  }
  // Stage all requested collision changes before a single script/history
  // request. A rejected pose or cancelled leg export never touches a box.
  using StrikeShapes=std::map<ShapeKey,std::vector<hitbox>>;
  std::string prepareStrikes(const SReq& r,const std::string& chr,asw_entity* actor,StrikeShapes& staged) {
    const auto& p=r.posePlan;
    const auto h=pose_guide::history();
    if(!actor || !orig_ReadBoxes || g_shape_full || !Timeline::instance().isPaused() ||
        !combo_trials::trainingMode() || combo_trials::stockFight() || onNexus(actor) ||
        !h.id || h.id!=p.strikeCapture || h.fighter!=chr || h.side!=r.side || h.move!=r.state ||
        h.detached || h.waiting || h.unavailable || !pose::inBounds(p))
      return "Pause the captured move in Training first.";
    auto* col=colOf(actor);
    if(!col)return "No collision file for the fighter.";
    std::vector<pose::Pose> values;
    auto err=pose::preview(p,values);
    if(!err.empty())return err;
    std::map<std::string,int> uses;
    for(auto at:p.sprites) {
      if(at>p.before.size() || p.before.size()-at<40 || ops::rd(p.before.data()+at)!=2)
        return "Sprite order changed.";
      ++uses[cstr(p.before.data()+at+4,32)];
    }
    for(int j:p.strikeSprites) {
      if(j<p.draft.first || j>=p.draft.stop)return "Active sprite changed.";
      const auto name=cstr(p.before.data()+p.sprites[j]+4,32);
      if(name.empty() || name.find(kMoveSep)!=std::string::npos || uses[name]!=1)
        return "Repeated or unnamed sprite. Use manual boxes.";
      auto sp=col->sprites.find(name);
      if(sp==col->sprites.end())return "Missing boxes for "+name+".";
      const auto& src=sp->second;
      if(!src.rec || !src.boxes || g_old_map.count(src.rec) || !readable(src.rec,src.rec_size))
        return "No current collision entry for "+name+".";
      for(const auto& [other,record]:col->sprites)if(other!=name && record.rec==src.rec)
        return "Shared collision record for "+name+".";
      for(const auto& item:g_shapes)if(item.first.first==chr && shapeSprite(item.first)==name)
        return "Existing box layout on "+name+". Reset it first or keep your manual boxes.";
      for(const auto& [key,ed]:g_edits)if(key.chr==chr && key.sprite==name && !sameBox(ed->orig,ed->now))
        return "Existing box edits on "+name+". Reset them first or keep your manual boxes.";
      size_t count=0;
      for(int n:src.counts)count+=size_t(n);
      if(!count || count>256 || !readable(src.boxes,count*sizeof(hitbox)))
        return "Unsupported collision layout on "+name+".";
      int first=0;
      for(int k=0;k<j;k++) first+=p.duration[k];
      const pose_guide::Sample* sample=nullptr;
      for(int k=first;k>=0 && k<first+p.duration[j] && k<int(h.frames.size());k++) {
        const auto& f=h.frames[k];
        if(f && f->frame==k && f->sprite==name){sample=f.get();break;}
      }
      if(!sample)return "Capture "+name+" first.";
      auto motion=pose_guide::strikeMotion(*sample,p.original[j],values[j-p.draft.first]);
      if(!motion.ok)return "Use one arm or leg on "+name+".";
      std::vector<hitbox> boxes(count);
      std::memcpy(boxes.data(),src.boxes,count*sizeof(hitbox));
      int moved=pose_guide::shiftStrike(motion,boxes);
      if(moved<0)return "No single nearby strike to shift on "+name+".";
      staged.emplace(ShapeKey{chr,name},std::move(boxes));
    }
    // A sprite-wide COL entry is safe only when the sprite belongs
    // exclusively to this move. Never rename an animation for export.
    auto inUse=[&](const uint8_t* ptr,int op,int size) {
      return op==2 && size>=36 && staged.count(ShapeKey{chr,cstr(ptr+4,32)});
    };
    bool shared=false;
    auto scan=[&](const States& states,bool player){
      bool other=true;
      walkCode(states.code,[&](const uint8_t* ptr,int op,int size) {
        if(op==0 || op==8 || op==15 || op==77 || op==78)
          other=!player || op!=0 || size<36 || cstr(ptr+4,32)!=r.state;
        if(other && inUse(ptr,op,size))shared=true;
        return !shared;
      });
    };
    scan(g_states[r.side],true);
    const auto ef=g_ef.find(chr);
    if(ef==g_ef.end() || ef->second.files.empty())return "Play the attack once to load the object script.";
    for(const auto& file:ef->second.files)scan(file,false);
    auto custom=[&](const ops::Bytes& bytes){
      for(auto at:ops::lineStarts(ctx(),bytes))if(at+36<=bytes.size() && inUse(bytes.data()+at,ops::rd(bytes.data()+at),36))shared=true;
    };
    for(const auto& [key,sw]:g_swaps)if(key.first==chr && key.second!=r.state)custom(sw.code);
    for(const auto& [key,rs]:g_rswaps)if(key.first==chr)custom(rs.sw.code);
    for(const auto& [key,nu]:g_new_units)if(key.first==chr)custom(nu.code);
    if(shared)return "Another move or routine uses this sprite. Use manual boxes.";
    return {};
  }
  void applyStrikePose(const SReq& r,const std::string& chr,asw_entity* const ents[2]) {
    StrikeShapes staged;
    auto error=prepareStrikes(r,chr,ents[r.side],staged);
    if(!error.empty()) {
      g_smsg="Nothing applied. "+error+" Uncheck Move strike hitbox to apply only the pose.";
      COMBO_LOG("strike follow: "+g_smsg);return;
    }
    const auto& p=r.posePlan;
    const bool leg=pose::legs(p);
    ops::Bytes expected;
    if(!leg) {
      const auto change=pose::edit(ctx(),p);
      if(!change.err.empty() || change.sp.empty()){g_smsg="Nothing applied. "+change.err;return;}
      expected=ops::applied(p.before,change.sp);
      if(expected.empty() || expected==p.before){g_smsg="Nothing applied. Pose unchanged.";return;}
    }
    lineEdit(r,chr,ents);
    if(leg) {
      if(!g_smsg.starts_with("Saved export/"))return;
    } else {
      auto it=g_swaps.find({chr,r.state});
      if(it==g_swaps.end() || it->second.code!=expected)return;
    }
    for(const auto& [key,boxes]:staged)for(const auto& b:boxes)if(int(b.type)==1)
      COMBO_LOG("strike follow: "+key.second+" "+num(b.x)+","+num(b.y)+" "+num(b.w)+"x"+num(b.h));
    auto count=staged.size();
    g_shapes.merge(staged);
    g_shapes_dirty=true;
    g_smsg+=" Moved "+std::to_string(count)+" strike hitbox"+(count==1?".":"es.");
    if(leg)g_smsg+=" Export project gameplay to include the boxes.";
  }
  bool linkReady(const std::string& chr,const std::string& key) {
    auto found=g_new_units.find({chr,key});
    if(found==g_new_units.end() || found->second.routine || isShared(key) || isCmnObj(key) || gameHas(chr,key))return false;
    const auto note=g_live_note.find({chr,key});
    return note!=g_live_note.end() && note->second=="in the game" &&
      std::any_of(g_live.begin(),g_live.end(),[&](const auto& live){return live.chr==chr && live.key==key && live.slot==kStateList;});
  }
  bool usedByCustomState(const std::string& chr,const std::string& target){
    const auto c=ctx();
    for(auto& [key,nu]:g_new_units)if(key.first==chr)
      for(auto at:ops::lineStarts(c,nu.code)){
        auto ptr=nu.code.data()+at;const int op=ops::rd(ptr);
        if(at+36<=nu.code.size() && ops::sizeOf(c,op)>=36 && ops::nameOf(c,op).rfind("createObject",0)==0 &&
           ops::cstr(ptr+4,32)==target)return true;
      }
    return false;
  }
  bool forkStreak(const SReq& r,const std::string& chr,UnitCode& u,const ops::Change& ch,ops::Bytes body,
                   const std::string& source,ops::Bytes effect,asw_entity* const ents[2]){
    namespace pf=pose::follow;
    if(!g_open || !combo_trials::trainingMode() || combo_trials::stockFight() || g_file_job.on ||
       !g_pending.empty() || source.size()>26 || !project_pack::stateName(source) ||
       !pf::privateSource(source).empty() || u.kind!=kMove || newHeld(chr,r.state) ||
       effect.size()>kMaxCode || !codeWalks(effect) || body.empty() || !codeWalks(body))return false;
    std::string key,name;
    for(int id=1;id<=9;++id){
      auto token="SLF"+std::to_string(id)+"_"+source;
      auto object="obj:"+token;
      if(gameHas(chr,object) || newHeld(chr,object) || g_swaps.count({chr,object}) ||
         sharedVisual(r.side,chr,r.state,token) || usedByCustomState(chr,token))continue;
      key=object;name=token;break;
    }
    if(key.empty() || !pf::redirectEffect(ctx(),source,name,body) || !pf::renameEffect(source,name,effect) ||
       !codeWalks(body) || !codeWalks(effect))return false;
    // Leg rotations are baked, so the live script needs only the private
    // effect reference. Validate the fork before writing the leg package.
    std::string savedLeg;
    if(pose::legs(r.posePlan)){
      savedLeg=exportLegPose(r,chr,ents,{},{},"Leg animation only.");
      if(!savedLeg.starts_with("Saved export/")){
        g_smsg=savedLeg+" No effect link applied.";
        return true;
      }
    }
    // Both changes live in the editor's single request/undo snapshot.
    auto inserted=g_new_units.emplace(std::make_pair(chr,key),NewUnit{name,std::move(effect),false,true});
    if(!inserted.second)return false;
    commitUnit(r,chr,u,body,ch.done,ch.sp,ents);
    auto it=g_swaps.find({chr,r.state});
    if(it==g_swaps.end() || it->second.code!=body){
      g_new_units.erase(inserted.first);
      if(savedLeg.empty())return false;
      g_smsg=savedLeg+" Could not link the effect. Original streak kept.";return true;
    }
    g_live_wait.erase({chr,key});g_live_tried=0;++g_code_gen;
    g_sel_cache[0]=Sel{};g_sel_cache[1]=Sel{};
    if(!savedLeg.empty()){
      const auto end=savedLeg.find(".pak.");
      g_smsg=savedLeg.substr(0,end==std::string::npos?savedLeg.size():end+5)+
        " Build with gameplay edits and the leg file in Projects. Restart to see both.";
    }
    g_smsg+=" Copied "+source+" as "+name+" for this move.";
    COMBO_LOG("private streak: "+chr+" "+r.state+" "+g_smsg);
    return true;
  }
  void authorState(const SReq& r,const std::string& chr,asw_entity* const ents[2]) {
    if(!g_open || !combo_trials::trainingMode() || combo_trials::stockFight() || !ents[r.side] ||
       r.folder!=chr || chr.size()!=3 || r.field!=mod_projects::current.load()) {
      g_smsg="The fighter or project changed. Open New state again.";return;
    }
    const auto name=objName(r.state);
    if(!project_pack::stateName(name) || isShared(r.state) || isCmnObj(r.state)) {
      g_smsg="Use 1 to 31 letters, digits or underscores for the state name.";return;
    }
    if(g_file_job.on || !g_pending.empty()){g_smsg="Finish the pending script edits first.";return;}
    if(isObj(r.state)) {
      wantEf(chr,ents);
      if(!g_ef.count(chr) || g_ef.at(chr).files.empty()){g_smsg="Wait for the object script to load.";return;}
    }
    if(gameHas(chr,r.state) || newHeld(chr,r.state) || g_swaps.count({chr,r.state})){
      g_smsg="That state or routine already exists. Choose a new name.";return;
    }
    ops::Bytes body;std::string why;
    if(r.value==1){
      UnitCode source;
      if(isObj(r.text)!=isObj(r.state) || !unitNow(r.side,chr,r.text,source,why) ||
         (source.kind!=kMove && source.kind!=kObjState) || source.code.size()<40 || i32(source.code.data())!=0) {
        g_smsg="Select a fighter or object state to copy.";return;
      }
      body=source.code;
      std::memset(body.data()+4,0,32);
      std::memcpy(body.data()+4,name.data(),name.size());
    }else{
      if(trim(r.text).empty()){g_smsg="Enter the lines that go inside the new state.";return;}
      auto src="beginState: s32'"+name+"'\n"+r.text+"\nendState: \n";
      if(!assemble(src,name,false,body,why)){g_smsg="New state failed. "+why;return;}
    }
    if(body.size()<40 || body.size()>kMaxCode || !codeWalks(body) || i32(body.data())!=0 ||
       cstr(body.data()+4,32)!=name || i32(body.data()+body.size()-4)!=1){
      g_smsg="The state did not assemble as one complete block.";return;
    }
    auto starts=ops::lineStarts(ctx(),body);
    for(auto at:starts)if(at && at+4<body.size()){
      int op=i32(body.data()+at);
      if(op==0 || op==1 || op==8 || op==15 || op==16 || op==77 || op==78){
        g_smsg="Enter only the body of one state.";return;
      }
    }
    g_new_units.emplace(std::make_pair(chr,r.state),NewUnit{name,std::move(body),false,true});
    g_live_wait.erase({chr,r.state});g_live_tried=0;++g_code_gen;
    g_sel_cache[0]=Sel{};g_sel_cache[1]=Sel{};
    selectState(r.side,r.state);
    g_smsg="Created "+r.state+". Select a sprite in another fighter move and choose Link new state.";
    COMBO_LOG("new state: "+chr+" "+r.state+" "+std::to_string(g_new_units.at({chr,r.state}).code.size())+" bytes");
  }
  // Resolve the entire requested range before committing the script. If
  // a grip or a channel is missing, keep the draft editable in the panel.
  void applyWithReplay(const SReq& r,const std::string& chr,asw_entity* const ents[2]){
    auto refusePreview=[](const std::string& why){
      g_smsg="Draft kept. "+why;COMBO_LOG("weapon preview: "+g_smsg);
    };
    const auto& p=r.posePlan;
    if(p.opening || p.weaponCapture || pose::legs(p) || !ents[1-r.side] ||
       sideChr(ents[1-r.side])==chr || onNexus(ents[r.side]) || pose_guide::active()!=r.side){
      refusePreview("Use an upper body draft in Training against another fighter.");return;
    }
    const auto change=pose::edit(ctx(),p);
    if(!change.err.empty() || change.sp.empty()){refusePreview(change.err.empty()?"Pose unchanged.":change.err);return;}
    auto expected=ops::applied(p.before,change.sp);
    if(expected.empty() || expected==p.before || !codeWalks(expected)){refusePreview("No valid pose change.");return;}
    std::vector<pose::Pose> rows;
    auto err=pose::preview(p,rows);
    if(!err.empty() || p.draft.first<0 || size_t(p.draft.first)+rows.size()>=p.original.size()){
      refusePreview("Choose a range with a release sprite.");return;
    }
    auto replay=r;
    auto& q=replay.posePlan;
    std::copy(rows.begin(),rows.end(),q.original.begin()+p.draft.first);
    q.draft.first=0;q.draft.stop=int(q.original.size())-1;
    q.savedMotion=true;q.weaponCapture=p.replayCapture;q.replayCapture=0;
    bool prepared=false;
    const auto status=armReplay(replay,chr,&prepared);
    if(!prepared || weaponReplay.side!=r.side || weaponReplay.clips.empty() || weaponReplay.code!=p.before ||
       weaponReplay.state!=r.state || replayRunning){
      refusePreview(status);return;
    }
    for(auto& clip:weaponReplay.clips)if(!clip.find(clip.before,false)){
      weaponReplay.reset();refusePreview("Weapon unavailable. Use Export with weapon.");return;
    }
    weaponReplay.code=expected;
    if(!p.strikeSprites.empty())applyStrikePose(r,chr,ents);else lineEdit(r,chr,ents);
    auto result=g_swaps.find({chr,r.state});
    if(result==g_swaps.end() || result->second.code!=expected){
      weaponReplay.reset();return;
    }
    COMBO_LOG("weapon preview: prepared "+r.state);
  }
  void handleUnit(const SReq& r, const std::string& chr, asw_entity* const ents[2]) {
    if (r.side < 0 || r.side > 1 || !ents[r.side]) return;
    if (!bbscript::scriptReaderAvailable() || !bbscript::instruction_sizes) return;
    for (int i = 0; i < 2; i++)
      if (ents[i] && !g_states[i].buf) readStates(ents[i], g_states[i]);
    if (r.t == SReq::AuthorState) { authorState(r,chr,ents);return; }
    if(r.t==SReq::Paste && r.value==1){
      const auto& target=r.posePlan.state;
      if(!g_open || !combo_trials::trainingMode() || combo_trials::stockFight() || onNexus(ents[r.side]) ||
          r.folder!=chr || r.field!=mod_projects::current.load() || !linkReady(chr,target) ||
          r.text.empty() || r.text!=author::link(r.state,target)){
        g_smsg="The target or fight changed. Reopen Link new state.";return;
      }
    }
    if (r.t == SReq::File) { wholeFile(r, chr, ents); return; }
    const int kind = unitKind(r.side, chr, r.state);
    if (g_last_paste.chr == chr && g_last_paste.state == r.state) g_last_paste = LastPaste{};
    if(r.t==SReq::PoseEdit && r.value==0 && r.posePlan.replayCapture){applyWithReplay(r,chr,ents);return;}
    if(r.t==SReq::PoseEdit && r.value==0 && !r.posePlan.strikeSprites.empty()) {applyStrikePose(r,chr,ents);return;}
    if (r.t == SReq::Insert || r.t == SReq::Copy || r.t == SReq::Remove || r.t == SReq::Paste || r.t == SReq::Transfer || r.t == SReq::PoseEdit || r.t == SReq::ExRotation) { lineEdit(r, chr, ents); return; }
    if (r.t == SReq::Version) { versionRequest(r, chr, kind, ents); return; }
    const bool fresh_unit = newUnit(chr, r.state);
    if (fresh_unit && (r.t == SReq::Reset || r.t == SReq::ResetLine)) { g_smsg = objName(r.state) + " is new: there is no game's own to go back to. Load its file again to get the file's lines back."; return; }
    if (r.t == SReq::Reset) {
      for (auto it = g_swaps.begin(); it != g_swaps.end();) {
        if (it->first.first == chr && it->first.second == r.state) { putBackSwap(it->second); it = g_swaps.erase(it); g_states[0] = States{}; g_states[1] = States{}; }
        else ++it;
      }
      bool routine_back = false;
      if (auto rs = g_rswaps.find(rkeyOf(chr, r.state)); rs != g_rswaps.end()) { putBackRoutine(rs->second); g_rswaps.erase(rs); routine_back = true; }
      for (auto it = g_sedits.begin(); it != g_sedits.end();) {
        if (it->first.chr == chr && it->first.state == r.state) { putBackSEdit(it->second); it = g_sedits.erase(it); }
        else ++it;
      }
      g_sel_cache[0] = Sel{};
      g_sel_cache[1] = Sel{};
      if (routine_back) g_smsg = objName(sharedName(r.state)) + ": the game's own " + kindWord(kind) + " is back." + roundNote(kind, r.state);
      else g_sclear = true;
      COMBO_LOG("script & boxes: " + chr + " " + r.state + ": script edits reset");
      return;
    }
    if (r.t == SReq::ResetLine) {
      bool any = false;
      const bool line_copy = startOnCopy(r.side, chr, r.state, moveStart(r.side, chr, r.state));
      for (auto it = g_sedits.lower_bound(SKey{chr, r.state, r.offset, 0});
           it != g_sedits.end() && it->first.chr == chr && it->first.state == r.state && it->first.offset == r.offset;) {
        if (it->first.copy != line_copy) { ++it; continue; }
        putBackSEdit(it->second);
        it = g_sedits.erase(it);
        any = true;
      }
      if (!any) return;
      g_sel_cache[r.side] = Sel{};
      COMBO_LOG("script & boxes: " + chr + " " + r.state + " +" + std::to_string(r.offset) + ": line reset");
      return;
    }
    const uint8_t* start = moveStart(r.side, chr, r.state);
    if (!start) {
      UnitCode u;
      std::string why;
      if (!unitNow(r.side, chr, r.state, u, why)) refuse(r, chr, why);
      return;
    }
    if (!lineStartAt(start, r.offset)) { refuse(r, chr, ops::kGone); return; }
    const uint8_t* line = start + r.offset;
    if (!readable(line, 4)) return;
    const int op = i32(line);
    if (op < 0 || op >= static_cast<int>(bbscript::opcode::MAX) || !bbscript::instruction_sizes) return;
    const int size = bbscript::instruction_sizes[op];
    if (size < 4 || !readable(line, static_cast<size_t>(size))) return;
    const bool shared = kind == kShared;
    const bool on_copy = startOnCopy(r.side, chr, r.state, start);
    if (r.t == SReq::Replace) {
      const SKey rk{chr, r.state, r.offset, 0, on_copy};
      auto rep = g_sedits.find(rk);
      const int was = rep != g_sedits.end() ? rep->second.op : op;
      const bool in_place = !shared && !fresh_unit && replaceable(was, false) && (r.value == was || (replaceable(r.value, true) && r.value >= 0 && r.value < static_cast<int>(bbscript::opcode::MAX) && bbscript::instruction_sizes[r.value] == size));
      if (!in_place) {
        if (r.value == op) return;
        if (rep != g_sedits.end()) { putBackSEdit(rep->second); g_sedits.erase(rep); }
        lineEdit(r, chr, ents);
        return;
      }
      for (auto it = g_sedits.lower_bound(SKey{chr, r.state, r.offset, 1});
           it != g_sedits.end() && it->first.chr == chr && it->first.state == r.state && it->first.offset == r.offset;) {
        if (it->first.copy != on_copy) { ++it; continue; }
        putBackSEdit(it->second);
        it = g_sedits.erase(it);
      }
      std::vector<uint8_t> orig;
      if (rep != g_sedits.end()) { putBackSEdit(rep->second); orig = rep->second.orig; g_sedits.erase(rep); }
      else orig.assign(line, line + size);
      if (r.value != was) {
        SEdit ed;
        ed.op = was;
        ed.field = 0;
        ed.orig = orig;
        ed.now.assign(static_cast<size_t>(size), 0);
        std::memcpy(ed.now.data(), &r.value, 4);
        auto it = g_sedits.emplace(rk, std::move(ed)).first;
        applySEdit(rk, it->second, ents);
      }
      g_sel_cache[r.side] = Sel{};
      g_smsg = std::string(r.value != was ? "Replaced " + ops::nameOf(ctx(), was) + " with " + ops::nameOf(ctx(), r.value) + "." : ops::nameOf(ctx(), was) + " is back.") + roundNote(kind, r.state);
      COMBO_LOG("script & boxes: " + chr + " " + r.state + " +" + std::to_string(r.offset) + ": " + ops::nameOf(ctx(), was) + (r.value != was ? " replaced by " + ops::nameOf(ctx(), r.value) : " put back"));
      return;
    }
    if (r.t != SReq::Arg && r.t != SReq::Name && r.t != SReq::Tag && size < 36) return;
    SKey k{chr, r.state, r.offset, 0, on_copy};
    std::vector<uint8_t> now;
    std::string done;
    bool loud = false;
    if (r.t == SReq::Arg) {
      const int at = ops::argAt(ctx(), op, r.field);
      if (at != 0 && at != 1) return;
      k.field = r.field;
      const int32_t v = op == 2 && r.field == 36 ? std::clamp(r.value, 1, 999) : r.value;
      now.resize(4);
      std::memcpy(now.data(), &v, 4);
      done = ops::nameOf(ctx(), op) + ": value set to " + std::to_string(v) + ".";
    } else if (r.t == SReq::Tag) {
      if (ops::argAt(ctx(), op, r.field - 4) != 2 || (r.value != 0 && r.value != 2)) return;
      k.field = r.field - 4;
      now.resize(4);
      std::memcpy(now.data(), &r.value, 4);
      done = ops::nameOf(ctx(), op) + (r.value == 2 ? ": that value reads a variable now." : ": that value is a plain number now.");
    } else if (r.t == SReq::Frames) {
      if (op != 2 || size < 40) return;
      k.field = 36;
      const int32_t f = std::clamp(r.value, 1, 999);
      now.resize(4);
      std::memcpy(now.data(), &f, 4);
      done = "Sprite frames set to " + std::to_string(f) + ".";
    } else if (r.t == SReq::Name) {
      if (ops::argAt(ctx(), op, r.field) != 3) return;
      int need = 0, fat = 4;
      if (const Instr* d = ops::def(ctx(), op))
        for (const ArgDef& a : d->args) {
          const int n = ops::argBytes(a.kind);
          if (fat + n > size) break;
          if (fat == r.field) need = n;
          fat += n;
        }
      if (!need) return;
      std::string odd;
      if (r.offset == 0 && ops::unitBegin(op))
        odd += " This changes only this line's text: the game finds moves and routines by the name in its own table, built when the file loads, so it keeps its name there.";
      if (r.text.empty()) odd += " The name is empty: the game may ignore this line, crash or freeze.";
      if (static_cast<int>(r.text.size()) >= need) {
        refuse(r, chr, "\"" + r.text + "\" is " + std::to_string(r.text.size()) + " letters long, and this name holds " + std::to_string(need - 1) + " at most, so it doesn't fit.");
        return;
      }
      for (char c : r.text)
        if (c <= ' ' || c > '~' || c == '\'' || c == '\\') { odd += " \"" + r.text + "\" has a space, accent, ' or \\, which no name in the game's files has: the game may ignore this line, crash or freeze."; break; }
      if (op == 11) {
        SReq rn = r;
        lineEdit(rn, chr, ents);
        if (!odd.empty() && g_smsg.rfind("Renamed", 0) == 0) g_smsg += odd;
        return;
      }
      auto prev = g_sedits.find(SKey{chr, r.state, r.offset, r.field, on_copy});
      const std::string game_name = prev != g_sedits.end() && prev->second.orig.size() == static_cast<size_t>(need) ? cstr(prev->second.orig.data(), static_cast<size_t>(need))
                                                                                                                  : cstr(line + r.field, static_cast<size_t>(need));
      std::string why, unknown;
      if (r.text != game_name && !knownName(r.side, chr, r.state, op, r.field, need, r.text, ents, why)) {
        bool here = false;
        if (ops::gotoOp(op)) { UnitCode u; std::string w2; if (unitNow(r.side, chr, r.state, u, w2)) for (const auto& l : ops::labelsIn(ctx(), u.code)) if (l.second == r.text) here = true; }
        if (!here) unknown = " " + why + " It is set anyway: the game may ignore this line, crash or freeze.";
      }
      k.field = r.field;
      now.assign(static_cast<size_t>(need), 0);
      std::memcpy(now.data(), r.text.data(), r.text.size());
      done = ops::nameOf(ctx(), op) + ": name set to " + r.text + "." + odd + unknown;
      loud = !odd.empty() || !unknown.empty();
    } else {
      if ((op != 17 && op != 75) || cstr(line + 4, 32).rfind("cmn_AtkLv", 0) != 0) return;
      k.field = 4;
      char name[32] = {};
      snprintf(name, sizeof(name), "cmn_AtkLv%d", std::clamp(r.value, 0, 4));
      now.assign(name, name + 32);
      done = std::string("Attack level set to ") + name + ".";
    }
    if (loud) COMBO_LOG("script & boxes: warned " + chr + " " + r.state + " (" + reqWords(r) + "): " + done);
    if (shared || fresh_unit) { patchUnit(r, chr, r.offset + k.field, now, done, ents); return; }
    if (k.field > 0) {
      auto rep = g_sedits.find(SKey{chr, r.state, r.offset, 0, on_copy});
      if (rep != g_sedits.end()) {
        SEdit& ed = rep->second;
        if (i32(line) != i32(ed.now.data()) || k.field + now.size() > ed.now.size()) return;
        putBackSEdit(ed);
        std::memcpy(ed.now.data() + k.field, now.data(), now.size());
        applySEdit(rep->first, ed, ents);
        g_sel_cache[r.side] = Sel{};
        if (loud || !roundNote(kind, r.state).empty()) g_smsg = done + roundNote(kind, r.state);
        COMBO_LOG("script & boxes: " + chr + " " + r.state + " +" + std::to_string(r.offset) + ": (replaced line) value at +" + std::to_string(r.field) + " = " + std::to_string(r.value));
        return;
      }
    }
    auto it = g_sedits.find(k);
    if (it == g_sedits.end()) {
      SEdit ed;
      ed.op = op;
      ed.field = k.field;
      if (op == 2 && k.field != 4) {
        auto named = g_sedits.find(SKey{chr, r.state, r.offset, 4, on_copy});
        if (named != g_sedits.end() && named->second.orig.size() == 32) ed.sig = named->second.orig;
        else ed.sig.assign(line + 4, line + 36);
      }
      ed.orig.assign(line + k.field, line + k.field + now.size());
      it = g_sedits.emplace(k, std::move(ed)).first;
    } else putBackSEdit(it->second);
    it->second.now = now;
    if (it->second.now == it->second.orig) g_sedits.erase(it);
    else applySEdit(k, it->second, ents);
    g_sel_cache[r.side] = Sel{};
    g_sclear = true;
    if (loud || !roundNote(kind, r.state).empty()) { g_sclear = false; g_smsg = done + roundNote(kind, r.state); }
    if (copyOff(chr, r.state)) {
      g_sclear = false;
      g_smsg = done + (swapHasCode(chr, r.state) && !on_copy ? " Your changed copy of this " + std::string(kindWord(kind)) + " isn't on, so this changes the game's own " + kindWord(kind) + ", not the copy."
                                                              : " Your changed copy of this " + std::string(kindWord(kind)) + " isn't on yet, so this goes on together with it.");
    }
    COMBO_LOG("script & boxes: " + chr + " " + r.state + " +" + std::to_string(r.offset) + ": " + done);
  }
  void handleS(const SReq& r, asw_entity* const ents[2]) {
    if (r.side < 0 || r.side > 1 || !ents[r.side]) return;
    if (!isCmnObj(r.state)) { handleUnit(r, sideChr(ents[r.side]), ents); return; }
    SReq u = r;
    u.state = unitOf(std::string(), r.state).state;
    handleUnit(u, "CMN", ents);
  }
  std::vector<std::string> g_today_live;
  std::vector<std::string> g_ver_said;
  std::string g_ver_note;
  std::map<std::string, int> g_files_live;
  int filesState(const std::string& chr) {
    if (!combo_trials::trainingOld()) return 1;
    if (chr == "CMN" || !combo_trials::fileNamesSeen()) return 0;
    const auto it = g_files_live.find(chr);
    if (it != g_files_live.end()) return it->second;
    return combo_trials::runsToday(chr) ? 1 : -1;
  }
  bool todayFiles(const std::string& chr) { return chr != "CMN" && combo_trials::trainingOld() && filesState(chr) == 1; }
  int copyVer(const std::string& chr) {
    if (!combo_trials::trainingOld()) return 0;
    const int f = filesState(chr);
    return f == 1 ? 0 : f == 0 ? combo_trials::battleVersion() : -1;
  }
  std::string verWords(int v) { return v > 0 ? battleVersionName(v) : std::string("the current version"); }
  bool copyHeld(const std::string& chr, const std::string& name, Swap& sw) {
    sw.held = false;
    if (sw.ver < 0 || (sw.folder.rfind("file:", 0) != 0 && sw.folder.rfind("edit:", 0) != 0)) return false;
    const int now = copyVer(chr);
    if (now < 0 || sw.ver == now || todayFiles(chr)) return false;
    sw.held = true;
    sw.no = "changed on " + verWords(sw.ver) + ", so it isn't put on " + verWords(now) + ".";
    const std::string key = chr + "/" + name;
    if (std::find(g_ver_said.begin(), g_ver_said.end(), key) == g_ver_said.end()) {
      g_ver_said.push_back(key);
      g_ver_note += (g_ver_note.empty() ? "" : " ") + objName(sharedName(name)) + ": " + sw.no;
      COMBO_LOG("script & boxes: " + chr + " " + name + ": " + sw.no + " The game's own stays in this fight, and the copy is kept.");
    }
    return true;
  }
  std::string g_old_script_note;
  std::vector<std::string> editedChars() {
    std::vector<std::string> out;
    const auto add = [&](const std::string& c) {
      if (c.size() == 3 && c != "CMN" && std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c);
    };
    for (const auto& kv : g_edits) add(kv.first.chr);
    for (const auto& kv : g_sedits) add(kv.first.chr);
    for (const auto& kv : g_swaps) add(kv.first.first);
    for (const auto& kv : g_rswaps) add(kv.first.first);
    return out;
  }
  void keepTodayTick(asw_entity* const ents[2]) {
    const std::vector<std::string> ed = editedChars();
    combo_trials::setEditedChars(ed);
    g_old_script_note.clear();
    if (!combo_trials::trainingOld() || !combo_trials::keepTodayOn()) return;
    for (int i = 0; i < 2; i++) {
      const std::string chr = sideChr(ents[i]);
      if (chr.empty() || std::find(ed.begin(), ed.end(), chr) == ed.end() || std::find(g_today_live.begin(), g_today_live.end(), chr) != g_today_live.end()) continue;
      g_old_script_note = chr + " runs on the old version's own script in this fight, so some edits don't fit. Reload the fight: with edits loaded it keeps today's script.";
      return;
    }
  }
  constexpr int kOpEndIf = 5, kOpIfOperation = 6, kOpTensionOnConnect = 1117, kOpRiscGain = 1122;
  const char* const kRiscRoutines[] = {"cmn_AtkLv1", "cmn_AtkLv2", "cmn_AtkLv3", "cmn_AtkLv4", "cmn_DustAttack", "cmnAtk_GB_TGG"};
  const char* const kRiscTable = "cmnAtk_GB_TGG";
  std::vector<size_t> linesOf(const std::vector<uint8_t>& c, int want) {
    std::vector<size_t> at;
    if (!bbscript::instruction_sizes) return at;
    for (size_t p = 0; p + 4 <= c.size();) {
      const int op = i32(c.data() + p);
      if (op < 0 || op >= static_cast<int>(bbscript::opcode::MAX)) break;
      const int size = bbscript::instruction_sizes[op];
      if (size < 4 || p + static_cast<size_t>(size) > c.size()) break;
      if (op == want && size >= 8) at.push_back(p);
      p += static_cast<size_t>(size);
    }
    return at;
  }
  std::vector<uint8_t> riscRoutine(const std::string& name, const std::vector<uint8_t>& now, const std::vector<uint8_t>& old) {
    std::vector<uint8_t> out;
    if (!bbscript::instruction_sizes) return out;
    if (name == kRiscTable) {
      out = old;
      int next = 0;
      int32_t at5 = 0;
      bool have5 = false;
      for (size_t p = 0; p + 4 <= out.size();) {
        const int op = i32(out.data() + p);
        if (op < 0 || op >= static_cast<int>(bbscript::opcode::MAX)) return {};
        const int size = bbscript::instruction_sizes[op];
        if (size < 4 || p + static_cast<size_t>(size) > out.size()) return {};
        if (op == kOpIfOperation && size >= 24) {
          const uint8_t* q = out.data() + p;
          const bool tension = i32(q + 4) == 12 && i32(q + 8) == 2 && i32(q + 12) == 330 && i32(q + 16) == 0;
          next = tension && i32(q + 20) == 5 ? 5 : tension && i32(q + 20) == 10 ? 10 : 0;
          if (next != 10) have5 = false;
        } else if (op == kOpTensionOnConnect && size >= 8) {
          if (next == 5) { at5 = i32(out.data() + p + 4); have5 = true; }
          else if (next == 10 && have5) std::memcpy(out.data() + p + 4, &at5, 4);
          else if (next == 10) return {};
          next = 0;
        } else if (op == kOpEndIf) {
          next = 0;
        }
        p += static_cast<size_t>(size);
        if (p == out.size()) return out;
      }
      return {};
    }
    const std::vector<size_t> a = linesOf(now, kOpRiscGain), b = linesOf(old, kOpRiscGain);
    if (a.empty() || a.size() != b.size()) return out;
    out = now;
    for (size_t i = 0; i < a.size(); i++) std::memcpy(out.data() + a[i] + 4, old.data() + b[i] + 4, 4);
    return out;
  }
  std::vector<uint8_t> liveRoutine(const CommonNow& c, const std::string& name) {
    const uint8_t* start = nullptr;
    const uint8_t* end = nullptr;
    walkCode(c.code, [&](const uint8_t* q, int op, int size) {
      if (!start) {
        if (op == 15 && size >= 36 && cstr(q + 4, 32) == name) start = q;
        return true;
      }
      if (op == 16) end = q + size;
      return op != 0 && op != 1 && op != 15 && op != 16;
    });
    if (!start || !end || end - start > 0x40000) return {};
    return std::vector<uint8_t>(start, end);
  }
  void syncRiscRoutines(const asw_engine* engine, asw_entity* const ents[2], bool want) {
    const bool fight = ents[0] && ents[1];
    if (!want) {
      if (!g_risc_rswaps.empty()) putBackRiscRoutines();
      return;
    }
    if (!engine || !fight) return;
    CommonNow c;
    std::string why;
    if (!commonNow(engine, c, why)) return;
    if (c.file != g_risc_file) {
      putBackRiscRoutines();
      g_risc_file = c.file;
    }
    for (const char* n : kRiscRoutines) {
      const std::string name = n;
      RSwap& r = g_risc_rswaps[name];
      if (g_rswaps.count({"CMN", name})) {
        if (!r.sw.at.empty()) putBackRoutine(r);
        continue;
      }
      if (!r.sw.at.empty()) {
        if (rswapLive(r)) continue;
        r = RSwap{};
      }
      if (r.dead) continue;
      if (r.sw.code.empty()) {
        std::vector<uint8_t> old;
        std::string bad = loadRoutine("CMN", name, "406", old);
        const std::vector<uint8_t> now = bad.empty() ? liveRoutine(c, name) : std::vector<uint8_t>();
        if (bad.empty() && now.empty()) bad = "today's common script has no routine of that name";
        if (bad.empty()) {
          r.sw.code = riscRoutine(name, now, old);
          if (r.sw.code.empty()) bad = "its RISC lines don't line up with 4.06's";
          else if (r.sw.code == now) bad = "it already has those values";
          else routineFormed(r.sw.code, bad);
        }
        if (!bad.empty()) {
          r.sw.code.clear();
          r.dead = true;
          COMBO_LOG("battle rules: the 4.06 RISC values aren't put on " + name + ": " + bad);
          continue;
        }
        r.sw.folder = "406";
        r.note = name == kRiscTable ? "the 4.06 routine with today's tension values" : "today's routine with the 4.06 RISC gain";
      }
      std::string no;
      if (applyRSwap({"CMN", name}, r, ents, engine, no)) continue;
      if (no.empty() && ++r.tries < 120) continue;
      r.dead = true;
      COMBO_LOG("battle rules: the 4.06 RISC values aren't put on " + name + ": " + (no.empty() ? std::string("no memory near the common script") : no));
    }
  }
  void syncScripts(asw_entity* const ents[2]);
  void syncScripts(asw_entity* const ents[2]) {  // (the edits onto a new fight's copies)
    if (g_sedits.empty() && g_swaps.empty()) return;
    for (int i = 0; i < 2; i++) {
      if (!ents[i]) continue;
      const uint8_t* buf = ents[i]->bbs_file && readable(ents[i]->bbs_file, 8) ? *reinterpret_cast<const uint8_t* const*>(ents[i]->bbs_file) : nullptr;
      if (g_states[i].buf != buf || g_states[i].names.empty()) readStates(ents[i], g_states[i]);
    }
    if (!g_swaps.empty()) {  // versions first (the table), then the starts read again, then the edits on what they point at
      for (auto& [k, sw] : g_swaps)
        if (isObj(k.second) && sw.at.empty() && inFight(k.first, ents)) wantEf(k.first, ents);
      for (auto& [k, sw] : g_swaps) applySwap(k.first, k.second, sw, ents);
      for (int i = 0; i < 2; i++) if (ents[i]) readStates(ents[i], g_states[i]);
    }
    for (auto& [k, ed] : g_sedits) {
      if (isObj(k.state)) {
        if (!inFight(k.chr, ents)) continue;
        wantEf(k.chr, ents);
      }
      applySEdit(k, ed, ents);
    }
  }
  // ---- saving and loading the edits ----
  std::mutex g_io_m;
  std::string g_io_save, g_io_load;  // (asked for by the UI, done on the game thread)
  ULONGLONG g_io_when = 0;           // (when: one left over from leaving training isn't done in the next)
  std::string hexOf(const std::vector<uint8_t>& b) {
    static const char* h = "0123456789abcdef";
    std::string s;
    for (uint8_t c : b) { s += h[c >> 4]; s += h[c & 15]; }
    return s;
  }
  std::vector<uint8_t> bytesOf(const std::string& s) {
    std::vector<uint8_t> b;
    auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (size_t i = 0; i + 1 < s.size(); i += 2) {
      const int a = v(s[i]), c = v(s[i + 1]);
      if (a < 0 || c < 0) return {};
      b.push_back(static_cast<uint8_t>(a * 16 + c));
    }
    return b;
  }
  std::string fnum(float f) { char b[32]; snprintf(b, sizeof b, "%.9g", f); return b; }
  std::filesystem::path editsDir() { return mod_projects::scripts(g_dir) / "edits"; }
  std::string ioSave(const std::string& name,const std::filesystem::path& output={}) {
    std::error_code ec;
    if(output.empty()) std::filesystem::create_directories(editsDir(), ec);
    const std::filesystem::path dst = output.empty()?editsDir() / (name + ".txt"):output;
    std::filesystem::path tmp = dst;
    tmp += ".new";
    std::ofstream f(tmp, std::ios::trunc);
    if (!f) return "Couldn't write " + name + ".txt";
    f << "# StriveLabs Script & boxes edits: box / script / version lines (written by the mod; a load checks each against the game)\n";
    int nb = 0, ns = 0, nv = 0;
    for (const auto& [k, boxes] : g_shapes) {
      f << "shape\t" << k.first << "\t" << k.second << "\t";
      for (size_t j = 0; j < boxes.size(); j++) f << (j ? ";" : "") << static_cast<int>(boxes[j].type) << " " << fnum(boxes[j].x) << " " << fnum(boxes[j].y) << " " << fnum(boxes[j].w) << " " << fnum(boxes[j].h);
      f << "\n";
      nb++;
    }
    for (const auto& [k, ed] : g_edits) {
      if (sameBox(ed->now, ed->orig) || g_shapes.count(ShapeKey{k.chr, k.sprite})) continue;
      f << "box\t" << k.chr << "\t" << k.sprite << "\t" << k.index << "\t" << ed->orig.kind << "\t" << fnum(ed->orig.x) << " " << fnum(ed->orig.y) << " "
        << fnum(ed->orig.w) << " " << fnum(ed->orig.h) << "\t" << fnum(ed->now.x) << " " << fnum(ed->now.y) << " " << fnum(ed->now.w) << " " << fnum(ed->now.h)
        << "\t" << ed->label << "\n";
      nb++;
    }
    for (const auto& [k, sw] : g_swaps) {
      if (sw.folder.rfind("file:", 0) == 0 || sw.folder.rfind("edit:", 0) == 0) f << "code\t" << k.first << "\t" << k.second << "\t" << sw.folder << "\t" << hexOf(sw.code) << "\t" << ops::flagsText(sw.added) << "\t" << sw.ver << "\n";  // (a file's move: its bytes)
      else f << "version\t" << k.first << "\t" << k.second << "\t" << sw.folder << "\n";
      nv++;
    }
    for (const auto& [k, nu] : g_new_units) {
      f << "new\t" << k.first << "\t" << k.second << "\t" << nu.stem << "\t" << hexOf(nu.code) << "\t" << (nu.routine ? 1 : 0) << "\t" << (nu.edited ? 1 : 0) << "\n";
      nv++;
    }
    int nr = 0;
    for (const auto& [k, r] : g_rswaps) {
      f << "routine\t" << k.first << "\t" << k.second << "\t" << r.sw.folder;
      if (r.sw.folder.rfind("file:", 0) == 0 || r.sw.folder.rfind("edit:", 0) == 0) f << "\t" << hexOf(r.sw.code) << "\t" << ops::flagsText(r.sw.added) << "\t" << r.sw.ver;
      f << "\n";
      nr++;
    }
    for (const auto& [k, ed] : g_sedits) {
      f << "script\t" << k.chr << "\t" << k.state << "\t" << k.offset << "\t" << k.field << "\t" << ed.op << "\t" << (ed.sig.empty() ? "-" : hexOf(ed.sig))
        << "\t" << hexOf(ed.orig) << "\t" << hexOf(ed.now) << "\t" << (k.copy ? 1 : 0) << "\n";
      ns++;
    }
    f.flush();
    if (!f.good()) return "Couldn't write " + name + ".txt";
    f.close();
    if (f.fail()) return "Couldn't write " + name + ".txt";
    std::filesystem::rename(tmp, dst, ec);
    if (ec) return "Couldn't write " + name + ".txt";
    const std::string msg = "Saved " + name + ": " + std::to_string(nb) + " boxes, " + std::to_string(ns) + " script lines, " + std::to_string(nv) + " versions" +
                            (nr ? ", " + std::to_string(nr) + (nr == 1 ? " shared routine" : " shared routines") : std::string());
    COMBO_LOG("script & boxes: " + msg);
    return msg;
  }
  std::string ioLoad(const std::string& name, asw_entity* const ents[2],const std::filesystem::path& source={},bool* ok=nullptr) {
    std::ifstream f(source.empty()?editsDir() / (name + ".txt"):source);
    if (!f) return "Couldn't read " + name + ".txt";
    int nb = 0, ns = 0, nv = 0, bad = 0, off = 0;
    std::vector<std::vector<std::string>> rows;
    std::string l;
    while (std::getline(f, l)) {
      if (!l.empty() && l.back() == '\r') l.pop_back();
      if (l.empty() || l[0] == '#') continue;
      std::vector<std::string> c;
      for (size_t a = 0;;) { const size_t b = l.find('\t', a); c.push_back(l.substr(a, b == std::string::npos ? std::string::npos : b - a)); if (b == std::string::npos) break; a = b + 1; }
      rows.push_back(std::move(c));
    }
    std::vector<std::string> chrs;
    std::vector<std::pair<std::string, std::string>> named;
    for (const std::vector<std::string>& c : rows) {
      if (c.size() < 3 || (c[0] != "box" && c[0] != "script" && c[0] != "version" && c[0] != "code" && c[0] != "shape" && c[0] != "new")) continue;
      chrs.push_back(c[1]);
      if (c[0] == "version" || c[0] == "code") named.push_back({c[1], c[2]});
    }
    g_file_job = FileJob{};
    for (auto it = g_new_units.begin(); it != g_new_units.end();) it = std::find(chrs.begin(), chrs.end(), it->first.first) != chrs.end() ? g_new_units.erase(it) : std::next(it);
    for (auto it = g_swaps.begin(); it != g_swaps.end();) {
      if (std::find(chrs.begin(), chrs.end(), it->first.first) == chrs.end() || std::find(named.begin(), named.end(), it->first) != named.end()) { ++it; continue; }
      for (auto e = g_sedits.begin(); e != g_sedits.end();) {
        if (e->first.chr == it->first.first && e->first.state == it->first.second) { putBackSEdit(e->second); e = g_sedits.erase(e); }
        else ++e;
      }
      putBackSwap(it->second);
      COMBO_LOG("script & boxes: " + it->first.first + " " + it->first.second + ": " + name + " doesn't name a version for it, back to the game's own");
      it = g_swaps.erase(it);
      off++;
    }
    for (const std::vector<std::string>& c : rows) {
      if (c[0] == "new" && c.size() >= 6) {
        NewUnit nu{c[3], bytesOf(c[4]), c[5] == "1", c.size() >= 7 && c[6] == "1"};
        if (isShared(c[2]) || c[2].find(" (") != std::string::npos || objName(c[2]).size() > 31 || nu.code.size() < 40 || i32(nu.code.data()) != (nu.routine ? 15 : 0) || cstr(nu.code.data() + 4, 32) != objName(c[2]) || !codeWalks(nu.code)) { bad++; continue; }
        g_new_units[{c[1], c[2]}] = std::move(nu);
        nv++;
        continue;
      }
      if (c[0] == "shape" && c.size() >= 4) {
        std::vector<hitbox> boxes;
        std::istringstream all(c[3]);
        std::string one;
        bool fine = true;
        while (fine && std::getline(all, one, ';')) {
          std::istringstream o(one);
          int kind = -1;
          hitbox b{};
          fine = static_cast<bool>(o >> kind >> b.x >> b.y >> b.w >> b.h) && editable(kind) && std::isfinite(b.x) && std::isfinite(b.y) && std::isfinite(b.w) && std::isfinite(b.h);
          b.type = static_cast<hitbox::box_type>(kind);
          if (fine) boxes.push_back(b);
        }
        if (!fine || boxes.size() > 256) { bad++; continue; }
        std::stable_sort(boxes.begin(), boxes.end(), [](const hitbox& a, const hitbox& b) { return static_cast<int>(a.type) < static_cast<int>(b.type); });
        for (auto it = g_edits.lower_bound(Key{c[1], c[2], -1}); it != g_edits.end() && it->first.chr == c[1] && it->first.sprite == c[2];) {
          apply(*it->second, it->second->orig);
          const Key k = it->first;
          g_undo.erase(std::remove_if(g_undo.begin(), g_undo.end(), [&](const UndoStep& u) { return !(u.k < k) && !(k < u.k); }), g_undo.end());
          it = g_edits.erase(it);
        }
        g_shapes[ShapeKey{c[1], c[2]}] = std::move(boxes);
        g_shapes_dirty = true;
        nb++;
        continue;
      }
      if (c[0] == "box" && c.size() >= 7) {
        if (g_shapes.count(ShapeKey{c[1], c[2]})) continue;
        auto ed = std::make_shared<Edit>();
        std::istringstream o(c[5]), n(c[6]);
        ed->orig.kind = ed->now.kind = std::atoi(c[4].c_str());
        if (!(o >> ed->orig.x >> ed->orig.y >> ed->orig.w >> ed->orig.h) || !(n >> ed->now.x >> ed->now.y >> ed->now.w >> ed->now.h)) { bad++; continue; }
        ed->label = c.size() > 7 ? c[7] : std::string();
        const Key k{c[1], c[2], std::atoi(c[3].c_str())};
        if (k.index < 0) { bad++; continue; }
        auto old = g_edits.find(k);
        if (old != g_edits.end()) {  // (the box's current edit put back first, its undo steps gone with it)
          apply(*old->second, old->second->orig);
          g_undo.erase(std::remove_if(g_undo.begin(), g_undo.end(), [&](const UndoStep& u) { return !(u.k < k) && !(k < u.k); }), g_undo.end());
        }
        g_edits[k] = ed;  // (goes on as the sprite shows, where it still holds the game's value)
        nb++;
      } else if ((c[0] == "version" && c.size() >= 4) || (c[0] == "code" && c.size() >= 5)) {
        Swap sw;
        sw.folder = c[3];
        if (c[0] == "code") {  // (a move from a file, saved as its bytes)
          sw.code = bytesOf(c[4]);
          if (c.size() >= 6) sw.added = ops::flagsOf(c[5]);
          if (c.size() >= 7) sw.ver = std::atoi(c[6].c_str());
          if (sw.code.size() < 40 || i32(sw.code.data()) != 0 || cstr(sw.code.data() + 4, 32) != objName(c[2]) || !codeWalks(sw.code)) sw.code.clear();
        } else {
          for (const VerFile& vf : verFiles(c[1], "BBS_" + c[1] + (isObj(c[2]) ? "EF" : ""))) if (vf.folder == c[3]) sw.code = stateBytes(vf.payload, objName(c[2]));
        }
        if (sw.code.empty()) { bad++; continue; }
        for (auto it = g_sedits.begin(); it != g_sedits.end();) {  // (the move's edits go, as in the UI: the file's own come after)
          if (it->first.chr == c[1] && it->first.state == c[2]) { putBackSEdit(it->second); it = g_sedits.erase(it); }
          else ++it;
        }
        auto old = g_swaps.find({c[1], c[2]});
        if (old != g_swaps.end()) putBackSwap(old->second);
        g_swaps[{c[1], c[2]}] = std::move(sw);
        nv++;
      } else if (c[0] == "script" && c.size() >= 9) {
        SEdit ed;
        ed.op = std::atoi(c[5].c_str());
        ed.field = std::atoi(c[4].c_str());
        if (c[6] != "-") { ed.sig = bytesOf(c[6]); if (ed.sig.empty()) { bad++; continue; } }
        ed.orig = bytesOf(c[7]);
        ed.now = bytesOf(c[8]);
        if (ed.orig.empty() || ed.orig.size() != ed.now.size()) { bad++; continue; }
        const SKey k{c[1], c[2], std::atoi(c[3].c_str()), ed.field, c.size() >= 10 ? c[9] == "1" : swapHasCode(c[1], c[2])};
        if (k.offset < 0 || ed.field < 0) { bad++; continue; }
        if (ed.field == 0) {  // (a replaced line: only a replace the UI allows, both instructions the saved size)
          const int to = ed.now.size() >= 4 ? i32(ed.now.data()) : -1;
          if (!replaceable(ed.op, false) || (to != ed.op && !replaceable(to, true)) || bbscript::instruction_sizes[ed.op] != static_cast<int>(ed.orig.size()) ||
              bbscript::instruction_sizes[to] != static_cast<int>(ed.now.size())) { bad++; continue; }
        }
        if (ed.field == 0)  // (a replaced line: the line's other edits go, as when replacing in the UI)
          for (auto it = g_sedits.lower_bound(SKey{k.chr, k.state, k.offset, 1}); it != g_sedits.end() && it->first.chr == k.chr && it->first.state == k.state && it->first.offset == k.offset;) {
            if (it->first.copy != k.copy) { ++it; continue; }
            putBackSEdit(it->second); it = g_sedits.erase(it);
          }
        auto old = g_sedits.find(k);
        if (old != g_sedits.end()) putBackSEdit(old->second);
        g_sedits[k] = std::move(ed);
        ns++;
      } else if (c[0] == "routine" && c.size() >= 4) {
      } else bad++;
    }
    int nr = 0;
    {
      std::vector<std::pair<std::string, std::string>> named_routines;
      for (const std::vector<std::string>& c : rows) if (c[0] == "routine" && c.size() >= 4) named_routines.push_back({c[1], c[2]});
      for (const auto& nr_key : named_routines) chrs.push_back(nr_key.first);
      for (auto it = g_rswaps.begin(); it != g_rswaps.end();) {
        if (std::find(named_routines.begin(), named_routines.end(), it->first) != named_routines.end() ||
            (it->first.first != "CMN" && std::find(chrs.begin(), chrs.end(), it->first.first) == chrs.end())) { ++it; continue; }
        putBackRoutine(it->second);
        COMBO_LOG("script & boxes: routine " + it->first.second + " (" + it->first.first + "): " + name + " doesn't name a version for it, back to the game's own");
        it = g_rswaps.erase(it);
      }
      for (const std::vector<std::string>& c : rows) {
        if (c[0] != "routine" || c.size() < 4) continue;
        RSwap r;
        r.sw.folder = c[3];
        std::string err;
        if (c[3].rfind("file:", 0) == 0 || c[3].rfind("edit:", 0) == 0) {
          int want_op = 15;
          const std::string base = ops::baseName(objName(c[2]), want_op);
          if (c.size() < 5) err = "its line in the edits file isn't complete";
          else {
            r.sw.code = bytesOf(c[4]);
            if (c.size() >= 6) r.sw.added = ops::flagsOf(c[5]);
            if (c.size() >= 7) r.sw.ver = std::atoi(c[6].c_str());
            r.note = c[3].rfind("file:", 0) == 0 ? "loaded from " + c[3].substr(5) + ".bbs (kept in the edits file)" : std::string("changed in the editor (kept in the edits file)");
            if (r.sw.code.size() < 40 || i32(r.sw.code.data()) != want_op || cstr(r.sw.code.data() + 4, 32) != base) err = "its bytes in the edits file aren't a routine called " + base;
            else if (!codeWalks(r.sw.code)) err = "its bytes in the edits file are cut off or damaged";
          }
        } else err = loadRoutine(c[1], c[2], c[3], r.sw.code);
        if (!err.empty()) { bad++; COMBO_LOG("script & boxes: routine " + c[2] + " (" + c[1] + "): " + err); continue; }
        auto old = g_rswaps.find({c[1], c[2]});
        if (old != g_rswaps.end()) {
          if (old->second.sw.folder == r.sw.folder && old->second.sw.code == r.sw.code) { old->second.dead = false; old->second.tries = 0; old->second.sw.ver = r.sw.ver; nr++; continue; }
          putBackRoutine(old->second);
        }
        g_rswaps[{c[1], c[2]}] = std::move(r);
        nr++;
      }
      syncRoutines(asw_engine::get(), ents);
    }
    g_states[0] = States{};  // (versions first, then the starts read again, then the lines: as after a new fight)
    g_states[1] = States{};
    for (int i = 0; i < 2; i++) if (ents[i]) readStates(ents[i], g_states[i]);
    linkSigs();
    syncScripts(ents);
    g_sel_cache[0] = Sel{};
    g_sel_cache[1] = Sel{};
    if(ok) *ok=!bad && f.eof() && !f.bad() && size_t(nb+ns+nv+nr)==rows.size();
    const std::string msg = "Loaded " + name + ": " + std::to_string(nb) + " boxes, " + std::to_string(ns) + " script lines, " + std::to_string(nv) + " versions" +
                            (nr ? ", " + std::to_string(nr) + (nr == 1 ? " shared routine" : " shared routines") : std::string()) +
                            (bad ? " (" + std::to_string(bad) + " lines not understood)" : std::string()) +
                            (off ? ", " + std::to_string(off) + " earlier " + (off == 1 ? "version" : "versions") + " taken off" : std::string()) +
                            ". Each goes on only where the game's value still matches.";
    COMBO_LOG("script & boxes: " + msg);
    return msg;
  }

  struct BoxVariant { std::string state, sprite, name; };
  uint32_t boxNameHash(const std::string& n) {
    uint32_t h = 0;
    for (const char ch : n) h = h * 137u + static_cast<uint32_t>(static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(ch))));
    return h;
  }
  std::string variantName(const std::string& sprite, const std::string& state) {
    uint32_t h = 2166136261u;
    for (const char ch : state) h = (h ^ static_cast<unsigned char>(ch)) * 16777619u;
    char tail[8];
    snprintf(tail, sizeof(tail), "_m%04x", static_cast<unsigned>(h & 0xFFFF));
    return sprite + tail;
  }
  bool exportBoxFile(const std::string& chr, std::vector<uint8_t>& U, std::vector<uint8_t>& A, int& changed, int& left, std::string& err, std::vector<BoxVariant>& variants,
                     const std::set<std::string>& skip) {
    std::set<uint32_t> hashes;
    struct Row { std::vector<uint8_t> name; uint32_t hash = 0; std::vector<uint8_t> E; };
    struct Source { std::vector<uint8_t> E; bool parsed = false; int kinds = 0; size_t counts_at = 0, boxes_at = 0; };
    std::vector<Row> rows;
    std::map<std::string, Source> sources;
    std::set<std::string> taken;
    bool any_move = false;
    for (const auto& kv : g_shapes) any_move = any_move || (kv.first.first == chr && isMoveShape(kv.first));
    const std::string rel = "Chara/" + chr + "/Common/Data/COL_" + chr;
    const std::wstring w = L"../../../RED/Content/" + std::wstring(rel.begin(), rel.end());
    std::vector<uint8_t> u, a;
    if (!pak_mount::readFile(w + L".uexp", u) || !pak_mount::readFile(w + L".uasset", a)) { err = "the game's box file couldn't be read"; return false; }
    if (u.size() < 0x38 + 0x20) { err = "the box file is too short"; return false; }
    const uint8_t* P = u.data() + 0x34;
    const size_t pn = u.size() - 0x38;
    const uint32_t ds = u32(P + 4), total = u32(P + 8), count = u32(P + 12), name_len = u32(P + 20);
    if (std::memcmp(P, "FPAC", 4) != 0 || (name_len != 32 && name_len != 64) || count == 0 || count > 20000 || ds != 0x20 + count * (name_len + 16) || ds > total || total != pn) { err = "the box file isn't laid out as expected"; return false; }
    std::vector<uint8_t> head(P, P + ds), data;
    for (uint32_t i = 0; i < count; i++) {
      uint8_t* ent = head.data() + 0x20 + static_cast<size_t>(i) * (name_len + 16);
      const uint32_t off = u32(ent + name_len + 4), size = u32(ent + name_len + 8);
      if (static_cast<uint64_t>(ds) + off + size > total) { err = "a box file entry runs past the file"; return false; }
      std::vector<uint8_t> E(P + ds + off, P + ds + off + size);
      const std::string name = cstr(ent, static_cast<int>(name_len));
      size_t p = size >= 6 ? 6 + static_cast<size_t>(u16(E.data() + 4)) * 32 : size;
      int kinds = 0;
      size_t counts_at = 0, boxes_at = 0, n = 0;
      bool parsed = size >= 15 && std::memcmp(E.data(), "JONB", 4) == 0 && p + 7 <= size;
      if (parsed) {
        kinds = static_cast<int>(E[p]) - 3;
        parsed = kinds >= 1 && kinds <= 19 && p + 7 + static_cast<size_t>(kinds) * 2 <= size;
      }
      if (parsed) {
        const size_t recs = static_cast<size_t>(u16(E.data() + p + 1)) * 0x34 + static_cast<size_t>(u16(E.data() + p + 3)) * 0x50 + static_cast<size_t>(u16(E.data() + p + 5)) * 0x134;
        counts_at = p + 7;
        boxes_at = counts_at + static_cast<size_t>(kinds) * 2 + recs;
        for (int k = 0; k < kinds; k++) n += u16(E.data() + counts_at + static_cast<size_t>(k) * 2);
        parsed = boxes_at + n * sizeof(hitbox) == size;
      }
      {
        std::string low = name;
        for (auto& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        taken.insert(low);
      }
      if (any_move) sources[name] = Source{E, parsed, kinds, counts_at, boxes_at};
      const auto sh = g_shapes.find(ShapeKey{chr, name});
      if (sh != g_shapes.end()) {
        bool fits = parsed;
        for (const hitbox& b : sh->second) fits = fits && static_cast<int>(b.type) >= 0 && static_cast<int>(b.type) < kinds;
        if (!fits) left++;
        else {
          int counts[19] = {};
          for (const hitbox& b : sh->second) counts[static_cast<int>(b.type)]++;
          E.resize(boxes_at);
          for (int k = 0; k < kinds; k++) { const uint16_t m = static_cast<uint16_t>(counts[k]); std::memcpy(E.data() + counts_at + static_cast<size_t>(k) * 2, &m, 2); }
          const uint8_t* from = reinterpret_cast<const uint8_t*>(sh->second.data());
          E.insert(E.end(), from, from + sh->second.size() * sizeof(hitbox));
          changed++;
        }
      } else {
        for (auto it = g_edits.lower_bound(Key{chr, name, -1}); it != g_edits.end() && it->first.chr == chr && it->first.sprite == name; ++it) {
          const Edit& ed = *it->second;
          if (sameBox(ed.now, ed.orig)) continue;
          if (!parsed || it->first.index < 0 || static_cast<size_t>(it->first.index) >= n) { left++; continue; }
          hitbox b;
          uint8_t* at = E.data() + boxes_at + static_cast<size_t>(it->first.index) * sizeof(hitbox);
          std::memcpy(&b, at, sizeof(hitbox));
          if (static_cast<int>(b.type) != ed.orig.kind || !same(b, ed.orig)) { left++; continue; }
          put(&b, ed.now);
          std::memcpy(at, &b, sizeof(hitbox));
          changed++;
        }
      }
      Row row;
      row.name.assign(ent, ent + name_len);
      row.hash = u32(ent + name_len + 12);
      hashes.insert(row.hash);
      row.E = std::move(E);
      rows.push_back(std::move(row));
    }
    for (const auto& [key, boxes] : g_shapes) {
      if (key.first != chr || !isMoveShape(key) || skip.count(key.second)) continue;
      const std::string sprite = shapeSprite(key), state = shapeState(key), vname = variantName(sprite, state);
      std::string vlow = vname;
      for (auto& ch : vlow) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      const auto src = sources.find(sprite);
      bool fits = src != sources.end() && src->second.parsed && vname.size() < name_len && vname.size() <= 31 && !taken.count(vlow) && !hashes.count(boxNameHash(vname)) && boxes.size() <= 256;
      for (const hitbox& b : boxes) fits = fits && static_cast<int>(b.type) >= 0 && static_cast<int>(b.type) < src->second.kinds;
      if (!fits) { left++; continue; }
      taken.insert(vlow);
      hashes.insert(boxNameHash(vname));
      int counts[19] = {};
      for (const hitbox& b : boxes) counts[static_cast<int>(b.type)]++;
      Row row;
      row.name.assign(name_len, 0);
      std::memcpy(row.name.data(), vname.data(), vname.size());
      row.hash = boxNameHash(vname);
      row.E.assign(src->second.E.begin(), src->second.E.begin() + static_cast<std::ptrdiff_t>(src->second.boxes_at));
      for (int k = 0; k < src->second.kinds; k++) { const uint16_t m = static_cast<uint16_t>(counts[k]); std::memcpy(row.E.data() + src->second.counts_at + static_cast<size_t>(k) * 2, &m, 2); }
      const uint8_t* from = reinterpret_cast<const uint8_t*>(boxes.data());
      row.E.insert(row.E.end(), from, from + boxes.size() * sizeof(hitbox));
      rows.push_back(std::move(row));
      variants.push_back({state, sprite, vname});
      changed++;
    }
    if (!changed) return true;
    std::stable_sort(rows.begin(), rows.end(), [](const Row& x, const Row& y) { return x.hash < y.hash; });
    const uint32_t new_count = static_cast<uint32_t>(rows.size()), new_ds = 0x20 + new_count * (name_len + 16);
    std::vector<uint8_t> out_head(P, P + 0x20);
    out_head.resize(new_ds, 0);
    for (uint32_t i = 0; i < new_count; i++) {
      uint8_t* ent = out_head.data() + 0x20 + static_cast<size_t>(i) * (name_len + 16);
      const uint32_t new_off = static_cast<uint32_t>(data.size()), new_size = static_cast<uint32_t>(rows[i].E.size());
      std::memcpy(ent, rows[i].name.data(), name_len);
      std::memcpy(ent + name_len, &i, 4);
      std::memcpy(ent + name_len + 4, &new_off, 4);
      std::memcpy(ent + name_len + 8, &new_size, 4);
      std::memcpy(ent + name_len + 12, &rows[i].hash, 4);
      data.insert(data.end(), rows[i].E.begin(), rows[i].E.end());
      while (data.size() % 4) data.push_back(0);
    }
    const uint32_t new_total = static_cast<uint32_t>(out_head.size() + data.size());
    std::memcpy(out_head.data() + 4, &new_ds, 4);
    std::memcpy(out_head.data() + 8, &new_total, 4);
    std::memcpy(out_head.data() + 12, &new_count, 4);
    out_head.insert(out_head.end(), data.begin(), data.end());
    return script_pak::wrapPayload(u, a, out_head, U, A, err);
  }
  // Decode the individual effect edits in a previous leg export. Never let a
  // whole BBS_EF file replace other edits made in this project.
  struct Combined {
    project_pack::Files files;
    std::vector<script_pak::Block> effects,poses;
    std::vector<std::string> log;
    std::vector<std::pair<std::string,std::string>> added;
    int boxes=0,boss=0;
  };
  void collectLegs(Combined& batch,const std::string& chr,const std::filesystem::path& dir,
                   const std::vector<std::string>& chosen) {
    using project_pack::fail;
    if(chosen.empty())return;
    auto options=project_pack::choices(dir,chr);
    const auto root="RED/Content/Chara/"+chr+"/";
    const auto anim=project_pack::folded(root+"Costume01/Animation/Default/Body/"+chr);
    const auto folder=project_pack::folded(root+"Costume01/Animation/Default/");
    const auto fighter=root+"Common/Data/BBS_"+chr,effect=fighter+"EF";
    for(const auto& name:chosen) {
      if(std::find(options.begin(),options.end(),name)==options.end())fail("Leg export changed. Reopen Projects.");
      const auto src=dir/name;
      project_pack::Files in,legs;
      std::string why;
      if(!bake::readPak(src.wstring(),in,why))fail("Could not read "+name+". "+why);
      bake::Bytes eu,ea,fu,fa;
      std::map<std::string,int> pairs;
      for(auto& f:in) {
        auto lower=project_pack::folded(f.name);
        if(f.data.empty())fail("Empty entry in "+name);
        if(f.name==effect+".uexp" && eu.empty()) eu=std::move(f.data);
        else if(f.name==effect+".uasset" && ea.empty()) ea=std::move(f.data);
        else if(f.name==fighter+".uexp" && fu.empty()) fu=std::move(f.data);
        else if(f.name==fighter+".uasset" && fa.empty()) fa=std::move(f.data);
        else {
          size_t weaponStart=0;
          for(const auto& family:weaponFamilies){
            const auto prefix=folder+project_pack::folded(std::string(family.folder)+"/"+chr);
            const auto suffix="_"+project_pack::folded(family.suffix)+"01.";
            if(lower.starts_with(prefix) && (lower.ends_with(suffix+"uexp") || lower.ends_with(suffix+"uasset"))){
              weaponStart=prefix.size()-3;break;
            }
          }
          if(chr=="BED")for(std::string part:{"warms","wlegs"}){
            auto prefix=folder+"bed_"+part+"/bed",suffix="_"+part+"01.";
            if(lower.starts_with(prefix) && (lower.ends_with(suffix+"uexp") || lower.ends_with(suffix+"uasset")))weaponStart=prefix.size()-3;
          }
          const bool weapon=weaponStart!=0;
          bool body=lower.starts_with(anim) && (lower.ends_with("_body01.uexp") || lower.ends_with("_body01.uasset"));
          if(!weapon && !body)fail("Unexpected asset in "+name);
          auto id=lower.substr(0,lower.rfind('.'));
          if(!project_pack::stateName(id.substr(weapon?weaponStart:anim.size()-3)))fail("Unexpected clip name.");
          auto& mask=pairs[id];int type=lower.ends_with(".uexp")?1:2;
          if(mask&type)fail("Duplicate asset in "+name);
          mask|=type;
          legs.push_back(std::move(f));
        }
      }
      if(pairs.empty() || std::any_of(pairs.begin(),pairs.end(),[](auto& p){return p.second!=3;}))fail("Incomplete leg export "+name);
      project_pack::combine(batch.files,std::move(legs));
      batch.log.push_back("Animation "+name);
      auto merge=[&](const std::string& asset,const bake::Bytes& u,const bake::Bytes& a,bool player){
        if(u.empty() && a.empty())return;
        auto base=L"../../../"+std::wstring(asset.begin(),asset.end());
        bake::Bytes source,header;
        if(!pak_mount::readFile(base+L".uexp",source) || !pak_mount::readFile(base+L".uasset",header) ||
           u.size()<60 || a.empty() || source.size()<60)fail("Cannot read the original script for "+name);
        ops::Bytes old(source.begin()+52,source.end()-4),now(u.begin()+52,u.end()-4);
        int count=i32(old.data());
        if(count<1 || count>8000 || count!=i32(now.data()) || 4+36*size_t(count)>old.size() || 4+36*size_t(count)>now.size())
          fail("Script table changed since "+name+". Export that kick again.");
        std::vector<script_pak::Block> changed;
        for(int i=0;i<count;++i){
          std::string state=cstr(old.data()+4+i*36,32);
          if(state!=cstr(now.data()+4+i*36,32))fail("Different script table in "+name);
          auto before=stateBytes(old,state),after=stateBytes(now,state);
          if(before==after)continue;
          if(before.empty() || after.empty() || !codeWalks(after))fail("Unreadable state "+state);
          if(player && !pose::upperOnly(ctx(),before,after))fail("Unexpected fighter script in "+name);
          changed.push_back({0,state,std::move(after)});
        }
        script_pak::Result rebuilt;
        if(changed.size()!=1 || !script_pak::rebuild(source,header,bbscript::instruction_sizes,
           static_cast<int>(bbscript::opcode::MAX),changed,{},rebuilt,why) ||
           rebuilt.uexp!=u || rebuilt.uasset!=a)fail("The script in "+name+" no longer matches the source. Export this animation again.");
        project_pack::addEffects(player?batch.poses:batch.effects,changed[0]);
        batch.log.push_back(std::string(player?"Upper body ":"Animation effect ")+changed[0].name);
      };
      merge(fighter,fu,fa,true);
      merge(effect,eu,ea,false);
    }
  }
  std::string exportScriptPak(int side, asw_entity* const ents[2],Combined* batch=nullptr) {
    if (side < 0 || side > 1 || !ents[side]) return "No fighter to export.";
    if (!pak_mount::found()) return "Can't export: the game's pak mount wasn't found (see combo_log.txt).";
    if (!bbscript::scriptReaderAvailable() || !bbscript::instruction_sizes) return "Can't export: the game's script reader wasn't found.";
    const std::string chr = sideChr(ents[side]);
    if (chr.empty()) return "No fighter to export.";
    struct File { std::string folder, base; std::vector<script_pak::Block> swaps; std::vector<script_pak::LineEdit> edits; };
    const std::string nexus = onNexus(ents[side]) ? kNexusSuffix : "";
    File files[3] = {{chr, "BBS_" + chr + nexus, {}, {}}, {chr, "BBS_" + chr + "EF" + nexus, {}, {}}, {"CMN", "BBS_CMNEF", {}, {}}};
    for (const auto& [k, sw] : g_swaps) {
      if (k.first == chr && !sw.code.empty()) files[isObj(k.second) ? 1 : 0].swaps.push_back({0, objName(k.second), sw.code});
      else if (k.first == "CMN" && chr != "CMN" && isObj(k.second) && !sw.code.empty()) files[2].swaps.push_back({0, objName(k.second), sw.code});
    }
    int other_layout = 0, no_copy = 0;
    for (const auto& [k, ed] : g_sedits) {
      const bool common_obj = k.chr == "CMN" && chr != "CMN" && isObj(k.state);
      if (k.chr != chr && !common_obj) continue;
      if (k.copy != swapHasCode(k.chr, k.state)) { (k.copy ? no_copy : other_layout)++; continue; }
      script_pak::LineEdit e;
      e.name = objName(k.state);
      e.offset = k.offset;
      e.field = k.field;
      e.op = ed.op;
      e.sig = ed.sig;
      e.sig_alt = ed.sig_alt;
      e.orig = ed.orig;
      e.now = ed.now;
      files[common_obj ? 2 : isObj(k.state) ? 1 : 0].edits.push_back(std::move(e));
    }
    for (const auto& [k, nu] : g_new_units) {
      if (k.first != chr || isShared(k.second)) continue;
      script_pak::Block b{nu.routine ? 15 : 0, objName(k.second), nu.code};
      b.add = true;
      files[isObj(k.second) ? 1 : 0].swaps.push_back(std::move(b));
    }
    int prepost = 0;
    for (const auto& [k, r] : g_rswaps) {
      if (r.sw.code.size() < 40 || (k.first != "CMN" && k.first != chr)) continue;
      int op = 15;
      const std::string base = ops::baseName(objName(k.second), op);
      if (op != 15) { prepost++; continue; }
      if (k.first == "CMN") files[2].swaps.push_back({op, base, r.sw.code});
      else files[isObj(k.second) ? 1 : 0].swaps.push_back({op, base, r.sw.code});
    }
    if(batch) {
      if(batch->boss && !batch->poses.empty())return "Use the same script base for the body animation and the project.";
      for(const auto& body:batch->poses){
        for(const auto& ln:files[0].edits)if(ln.name==body.name)return "A script edit overlaps the animation for "+body.name;
        for(const auto& sw:files[0].swaps)if(sw.name==body.name && (sw.add || sw.code!=body.code))
          return "A move edit overlaps the animation for "+body.name;
        project_pack::addEffects(files[0].swaps,body);
      }
      for(const auto& fx:batch->effects){
        for(const auto& ln:files[1].edits)if(ln.name==fx.name)return "An effect edit conflicts with "+fx.name;
        project_pack::addEffects(files[1].swaps,fx);
      }
      for(const auto& [id,nu]:g_new_units)if(id.first==chr && isShared(id.second))
        return "Shared additions are not supported in a fighter build.";
    }
    const std::filesystem::path out = mod_projects::scripts(g_dir) / "export" / chr;
    std::error_code ec;
    if(!batch)std::filesystem::create_directories(out, ec);
    std::vector<bake::PakFile> pak;
    std::vector<std::string> log;
    int moves = 0, lines = 0, routines = 0, left = 0;
    if (prepost) log.push_back(std::to_string(prepost) + " pre/post routines left out: the pak export only rebuilds moves and plain routines");
    if (other_layout) log.push_back(std::to_string(other_layout) + " value edits left out: they were made on the game's own lines of a move whose changed copy is exported");
    if (no_copy) log.push_back(std::to_string(no_copy) + " value edits left out: they were made on the lines of a changed copy that isn't loaded any more, and the game's own move is exported");
    int boxes = 0, boxes_left = 0;
    std::vector<uint8_t> bu, ba;
    std::vector<BoxVariant> variants;
    bool boxes_any = false, boxes_failed = false;
    {
      for (const auto& kv : g_shapes) boxes_any = boxes_any || kv.first.first == chr;
      for (const auto& kv : g_edits) boxes_any = boxes_any || (kv.first.chr == chr && !sameBox(kv.second->now, kv.second->orig));
      std::string berr;
      if (boxes_any && !exportBoxFile(chr, bu, ba, boxes, boxes_left, berr, variants, std::set<std::string>())) {
        log.push_back("COL_" + chr + ": " + berr + ", box changes left out");
        boxes = 0;
        boxes_left++;
        boxes_failed = true;
        variants.clear();
      }
    }
    std::set<std::string> renamed_ok;
    for (File& f : files) {
      const bool file_obj = &f == &files[1];
      bool wants_rename = false;
      for (const BoxVariant& bv : variants) wants_rename = wants_rename || (&f != &files[2] && isObj(bv.state) == file_obj);
      bool boss=batch && batch->boss && &f!=&files[2];
      if (!boss && f.swaps.empty() && f.edits.empty() && !wants_rename) continue;
      const int asked = static_cast<int>(f.swaps.size() + f.edits.size());
      const std::string rel = "Chara/" + f.folder + "/Common/Data/" + f.base;
      const std::wstring w = L"../../../RED/Content/" + std::wstring(rel.begin(), rel.end());
      std::vector<uint8_t> u, a;
      if (!pak_mount::readFile(w + L".uexp", u) || !pak_mount::readFile(w + L".uasset", a)) {
        if(batch)return "Cannot read "+f.base+".";
        log.push_back(f.base + ": the game's file couldn't be read, " + std::to_string(asked) + " changes left out");
        left += asked;
        continue;
      }
      script_pak::Result r;
      std::string err;
      if(boss) {
        bake::Bytes src;
        if(!pak_mount::readFile(w+L"_BOSS.uexp",src) || src.size()<60)
          return "Boss script unavailable for "+f.base;
        if(!file_obj) {
          if(auto why=sol_rules::adapt(src,batch->boss);!why.empty())return why;
        } else if(src.size()!=73716 || i32(src.data()+36)!=int(src.size()-56) ||
           i32(src.data()+40)!=int(src.size()-56) || ops::rd(src.data()+src.size()-4)!=int(0x9e2a83c1u))
          return "Boss object script version changed.";
        bake::Bytes payload(src.begin()+52,src.end()-4),wrapped,header;
        if(!script_pak::wrapPayload(u,a,payload,wrapped,header,err))return "Boss script failed. "+err;
        u.swap(wrapped);a.swap(header);
        log.push_back(f.base+(batch->boss==2?" Arcade EX":" Arcade boss"));
      }
      if (f.swaps.empty() && f.edits.empty()) { r.uexp = u; r.uasset = a; }
      else if (!script_pak::rebuild(u, a, bbscript::instruction_sizes, static_cast<int>(bbscript::opcode::MAX), f.swaps, f.edits, r, err)) {
        log.push_back(f.base + ": " + err + ", " + std::to_string(asked) + " changes left out");
        left += asked;
        if (!wants_rename) continue;
        r = script_pak::Result{};
        r.uexp = u;
        r.uasset = a;
      }
      for (const std::string& s : r.left_out) log.push_back(f.base + ": left out: " + s);
      left += static_cast<int>(r.left_out.size());
      for (const std::string& s : r.notes) log.push_back(f.base + ": " + s);
      if(batch)for(auto& block:f.swaps)if(block.add && block.kind==0) {
        if(r.uexp.size()<60 || stateBytes(ops::Bytes(r.uexp.begin()+52,r.uexp.end()-4),block.name)!=block.code)
          return "New state did not verify in the exported table. "+block.name;
        batch->added.emplace_back(f.base,block.name);
      }
      int renamed_here = 0;
      for (const BoxVariant& bv : variants) {
        if (&f == &files[2] || isObj(bv.state) != file_obj) continue;
        const int n = script_pak::renameSprites(r.uexp, bbscript::instruction_sizes, static_cast<int>(bbscript::opcode::MAX), objName(bv.state), bv.sprite, bv.name);
        if (n > 0) {
          renamed_here++;
          renamed_ok.insert(moveShapeName(bv.sprite, bv.state));
          log.push_back(f.base + ": " + objName(bv.state) + " shows " + bv.sprite + " as " + bv.name + " (its own boxes), " + std::to_string(n) + " sprite lines of its own (lines in routines it calls keep " + bv.sprite + ")");
        } else
          log.push_back(f.base + ": " + objName(bv.state) + "'s own boxes for " + bv.sprite + " left out: " + (n < 0 ? "the move wasn't found in the script file" : "the move doesn't name that sprite in its own lines"));
      }
      if (!boss && r.blocks + r.lines + renamed_here == 0) continue;
      (&f == &files[2] ? routines : moves) += r.blocks;
      lines += r.lines;
      log.push_back(f.base + ": " + std::to_string(r.blocks) + (&f == &files[2] ? " shared routines" : " moves and routines") + " replaced, " + std::to_string(r.lines) + " lines changed, " +
                    std::to_string(u.size()) + " -> " + std::to_string(r.uexp.size()) + " bytes");
      if(!batch){
      const std::filesystem::path loose = out / "RED" / "Content" / std::filesystem::path(rel).parent_path();
      std::filesystem::create_directories(loose, ec);
      for (const auto& [ext, data] : {std::pair<const char*, const std::vector<uint8_t>*>{".uexp", &r.uexp}, {".uasset", &r.uasset}}) {
        std::ofstream o(loose / (f.base + ext), std::ios::binary | std::ios::trunc);
        o.write(reinterpret_cast<const char*>(data->data()), static_cast<std::streamsize>(data->size()));
      }
      }
      pak.push_back({"RED/Content/" + rel + ".uasset", r.uasset});
      pak.push_back({"RED/Content/" + rel + ".uexp", r.uexp});
    }
    int moves_left = 0;
    {
      std::set<std::string> skip;
      for (const BoxVariant& bv : variants)
        if (!renamed_ok.count(moveShapeName(bv.sprite, bv.state))) skip.insert(moveShapeName(bv.sprite, bv.state));
      moves_left = static_cast<int>(skip.size());
      if (!skip.empty()) {
        std::string berr;
        std::vector<BoxVariant> again;
        boxes = 0;
        boxes_left = 0;
        bu.clear();
        ba.clear();
        if (!exportBoxFile(chr, bu, ba, boxes, boxes_left, berr, again, skip)) { log.push_back("COL_" + chr + ": " + berr + ", box changes left out"); boxes = 0; boxes_left++; boxes_failed = true; }
        log.push_back("COL_" + chr + ": " + std::to_string(moves_left) + " move-only box sets left out (see the lines above)");
      }
      if (boxes_left && !boxes_failed) log.push_back("COL_" + chr + ": " + std::to_string(boxes_left) + " box changes left out: the game's file doesn't hold the box they were made on");
      if (boxes && !bu.empty()) {
        const std::string rel = "Chara/" + chr + "/Common/Data/COL_" + chr;
        log.push_back("COL_" + chr + ": " + std::to_string(boxes) + " box changes, " + std::to_string(bu.size()) + " bytes");
        if(!batch){
      const std::filesystem::path loose = out / "RED" / "Content" / std::filesystem::path(rel).parent_path();
        std::filesystem::create_directories(loose, ec);
        for (const auto& [ext, data] : {std::pair<const char*, const std::vector<uint8_t>*>{".uexp", &bu}, {".uasset", &ba}}) {
          std::ofstream o(loose / ("COL_" + chr + ext), std::ios::binary | std::ios::trunc);
          o.write(reinterpret_cast<const char*>(data->data()), static_cast<std::streamsize>(data->size()));
        }
        }
      pak.push_back({"RED/Content/" + rel + ".uasset", ba});
        pak.push_back({"RED/Content/" + rel + ".uexp", bu});
      } else boxes = 0;
    }
    if(batch){
      if(prepost || other_layout || no_copy || left || boxes_left || boxes_failed || moves_left || (boxes_any && !boxes)) {
        for(auto& line:log)COMBO_LOG("project build: "+line);
        return "Build stopped. Some edits could not be included. "+(log.empty()?std::string("Check the boxes."):log.front());
      }
      batch->boxes=boxes;
      batch->log.insert(batch->log.end(),log.begin(),log.end());
      project_pack::combine(batch->files,std::move(pak));
      return {};
    }
    auto writeLog = [&]() {
      std::ofstream o(out / "export_log.txt", std::ios::trunc);
      for (const std::string& l : log) o << l << "\n";
    };
    if (pak.empty()) {
      writeLog();
      for (const std::string& l : log) COMBO_LOG("script & boxes: export pak: " + l);
      return left + boxes_left ? "Nothing exported: " + std::to_string(left + boxes_left) + " changes didn't fit the game's file (see StriveLabs_scripts/export/" + chr + "/export_log.txt)."
                  : "Nothing to export: " + chr + " has no script or box changes.";
    }
    const std::filesystem::path file = out / (chr + "_script_P.pak");
    std::string why;
    if (!bake::writePak(file.wstring(), pak, why) || !bake::checkPak(file.wstring(), pak, why)) {
      std::filesystem::remove(file, ec);
      COMBO_LOG("script & boxes: export pak: " + why);
      return "The pak couldn't be written: " + why;
    }
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::filesystem::path sig = std::filesystem::path(exe).parent_path().parent_path().parent_path() / "Content" / "Paks" / "pakchunk0-WindowsNoEditor.sig";
    std::filesystem::copy_file(sig, std::filesystem::path(file).replace_extension(".sig"), std::filesystem::copy_options::overwrite_existing, ec);
    const bool no_sig = static_cast<bool>(ec);
    if (no_sig) log.push_back("the game's .sig couldn't be copied: copy pakchunk0-WindowsNoEditor.sig next to the pak as " + chr + "_script_P.sig");
    writeLog();
    for (const std::string& l : log) COMBO_LOG("script & boxes: export pak: " + l);
    return "Exported " + chr + "_script_P.pak to " + out.string() + ": " + std::to_string(moves) + (moves == 1 ? " move or routine, " : " moves and routines, ") + std::to_string(lines) +
           (lines == 1 ? " line" : " lines") + (routines ? ", " + std::to_string(routines) + (routines == 1 ? " shared routine (changes every character)" : " shared routines (change every character)") : std::string()) +
           (left ? ". " + std::to_string(left) + " left out (see export_log.txt)" : std::string()) +
           (prepost ? ". " + std::to_string(prepost) + " pre/post routines aren't in it (the pak export doesn't rebuild those)" : std::string()) +
           (other_layout ? ". " + std::to_string(other_layout) + (other_layout == 1 ? " value edit isn't" : " value edits aren't") + " in it: made on the game's own lines of a move, while the pak has your changed copy of it" : std::string()) +
           (no_copy ? ". " + std::to_string(no_copy) + (no_copy == 1 ? " value edit isn't" : " value edits aren't") + " in it: made on a changed copy that isn't loaded any more, while the pak has the game's own move" : std::string()) +
           (no_sig ? ". The .sig wasn't copied (see export_log.txt)" : std::string()) +
           (boxes ? ". " + std::to_string(boxes) + (boxes == 1 ? " box change is" : " box changes are") + " in it" : std::string()) +
           (boxes_left ? ". " + std::to_string(boxes_left) + (boxes_left == 1 ? " box change was" : " box changes were") + " left out (see export_log.txt)" : std::string()) +
           (moves_left ? ". " + std::to_string(moves_left) + (moves_left == 1 ? " move-only box set was" : " move-only box sets were") + " left out (see export_log.txt)" : std::string()) + ".";
  }

  std::string buildCombined(const mod_projects::Command& cmd,const mod_projects::Data& project,
                            asw_entity* const ents[2],std::string& folder) {
    using project_pack::fail;
    const auto& chr=cmd.fighter;
    if(cmd.side<0 || cmd.side>1 || !ents[cmd.side] || sideChr(ents[cmd.side])!=chr ||
       !project.meta.id || project.meta.id!=mod_projects::current.load() || chr.size()!=3 ||
       chr.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos ||
       onNexus(ents[cmd.side]) || combo_trials::stockFight() || !combo_trials::trainingMode())
      fail("Open a standard fighter in offline Training.");
    if(!bbscript::instruction_sizes || !pak_mount::found())fail("Training data is not ready.");
    Combined batch;
    batch.boss=cmd.boss;
    if(batch.boss && (chr!="SOL" || batch.boss<1 || batch.boss>2))fail("Choose Sol for the Arcade script.");
    const auto root=mod_projects::home(project.meta.id);
    batch.log.push_back(project.meta.name+"    revision "+std::to_string(project.revision));
    batch.log.push_back("Fighter "+chr+"    includes shared edits used by other fighters");
    collectLegs(batch,chr,root/"scripts"/"export"/chr/"legs",cmd.legs);
    auto why=exportScriptPak(cmd.side,ents,&batch);
    if(!why.empty())fail(why);
    project_pack::Files colors;
    why=mod_projects::collectColors(chr,colors);
    if(!why.empty())fail(why);
    int colorCount=int(colors.size());
    project_pack::combine(batch.files,std::move(colors));
    auto stem=project_pack::buildPrefix(project.meta.id,chr,batch.boss)+std::to_string(project.revision);
    auto dst=root/"builds"/stem;
    batch.log.push_back("Color files "+std::to_string(colorCount));
    project_pack::publish(dst,stem,batch.files,batch.log);
    folder=dst.string();
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr,exe,MAX_PATH);
    const auto sig=std::filesystem::path(exe).parent_path().parent_path().parent_path()/"Content"/"Paks"/"pakchunk0-WindowsNoEditor.sig";
    std::error_code ec;
    std::filesystem::copy_file(sig,dst/(stem+"_P.sig"),ec);
    auto msg="Verified "+std::to_string(batch.files.size())+" files. ";
    if(batch.boxes)msg+=std::to_string(batch.boxes)+(batch.boxes==1?" box edit. ":" box edits. ");
    if(!batch.added.empty())msg+=std::to_string(batch.added.size())+(batch.added.size()==1?" new state. ":" new states. ");
    if(colorCount)msg+=std::to_string(colorCount)+" color files. ";
    msg+="Saved builds/"+stem+"/"+stem+"_P.pak";
    if(ec)msg+=". The companion .sig could not be copied.";
    COMBO_LOG("project build: "+msg);
    return msg;
  }
  bool sEdited(const std::string& chr, const std::string& state, int offset, bool copy) {
    for (auto it = g_sedits.lower_bound(SKey{chr, state, offset, 0}); it != g_sedits.end() && it->first.chr == chr && it->first.state == state && it->first.offset == offset; ++it)
      if (it->first.copy == copy) return true;
    return false;
  }

  std::string moveKeyOf(const SideView& s) {
    if (s.state.empty()) return {};
    if (s.object < 0) return std::find(s.states.begin(), s.states.end(), s.state) != s.states.end() ? s.state : std::string();
    return {};
  }
  void handle(const Req& r, asw_entity* const ents[2], View& v) {
    switch (r.t) {
      case Req::Set:
      case Req::Reset: {
        if (r.side < 0 || r.side > 1 || !ents[r.side]) return;
        const SideView& s = v.side[r.side];
        asw_entity* e = ents[r.side];
        if (s.sprite != r.sprite || r.index < 0 || r.index >= static_cast<int>(s.boxes.size())) return;  // (the sprite changed since)
        hitbox* p = &e->hitboxes[r.index];
        const int kind = static_cast<int>(p->type);
        if (!editable(kind) || kind != s.boxes[static_cast<size_t>(r.index)].kind) return;
        {
          const std::string cur_move = moveKeyOf(s);
          if (!r.move.empty() && (r.move != cur_move || !orig_ReadBoxes)) { v.status = "The move changed before that: pause first."; return; }
          auto sh = cur_move.empty() ? g_shapes.end() : g_shapes.find(ShapeKey{s.chr, moveShapeName(s.sprite, cur_move)});
          if (sh == g_shapes.end() && r.t == Req::Set && !r.move.empty()) {
            const int total = boxCount(e);
            if (total != static_cast<int>(s.boxes.size())) return;
            const Col* col = colOf(e);
            const ColSprite* fe = nullptr;
            if (col) {
              const uint8_t* game_boxes = gameBoxes(reinterpret_cast<const uint8_t*>(e->hitboxes));
              for (const auto& kv : col->sprites) if (reinterpret_cast<const uint8_t*>(kv.second.boxes) == game_boxes) { fe = &kv.second; break; }
              const auto named = col->sprites.find(s.sprite);
              if (fe && (named == col->sprites.end() || named->second.rec != fe->rec || g_old_map.count(fe->rec))) fe = nullptr;
            }
            if (!fe || g_shape_full) { v.status = "This sprite can't get its own boxes for this move right now (4.09 hurtboxes on, or its boxes don't match its file)."; return; }
            sh = g_shapes.emplace(ShapeKey{s.chr, moveShapeName(s.sprite, cur_move)}, std::vector<hitbox>(e->hitboxes, e->hitboxes + total)).first;
            g_shapes_dirty = true;
            COMBO_LOG("script & boxes: " + s.sprite + " has its own boxes in " + objName(cur_move) + " from here on");
          }
          if (sh == g_shapes.end()) sh = g_shapes.find(ShapeKey{s.chr, s.sprite});
          if (sh != g_shapes.end()) {
            if (r.t == Req::Reset) { v.status = "This sprite has added, removed or retyped boxes, or its own boxes for this move: Reset sprite puts all of it back."; return; }
            if (r.index >= static_cast<int>(sh->second.size()) || static_cast<int>(sh->second[static_cast<size_t>(r.index)].type) != kind) return;
            hitbox& b = sh->second[static_cast<size_t>(r.index)];
            b.x = r.b.x; b.y = r.b.y; b.w = r.b.w; b.h = r.b.h;
            for (ShapeCopy& c : g_shape_copies)
              if (c.live && c.key == sh->first && c.rec.size() >= c.boxes_at + sh->second.size() * sizeof(hitbox)) put(shapeBoxes(c) + r.index, r.b);
            return;
          }
        }
        if (shapeCopyAt(reinterpret_cast<const uint8_t*>(e->hitboxes))) return;
        const Key k{s.chr, s.sprite, r.index};
        if (r.t == Req::Reset && g_edits.find(k) == g_edits.end()) return;
        int nth = 0;
        for (int j = 0; j < r.index; j++) if (static_cast<int>(e->hitboxes[j].type) == kind) nth++;
        Edit& ed = editFor(k, p, kind, nth);
        const BoxView to = r.t == Req::Reset ? ed.orig : r.b;
        if (sameBox(to, ed.now)) return;
        if (r.undo_point || r.t == Req::Reset) remember(k, ed.now, ++g_group);  // (a drag is one step: one that outlives its sprite ends with it)
        apply(ed, to);
        return;
      }
      case Req::Copy: {
        if (r.side < 0 || r.side > 1 || !ents[r.side]) return;
        const SideView& s = v.side[r.side];
        asw_entity* e = ents[r.side];
        if (s.sprite != r.sprite) { v.status = "The sprite changed before the copy: pause first."; return; }
        if (r.index < 0 || r.index >= static_cast<int>(s.boxes.size())) return;
        const hitbox src = e->hitboxes[r.index];
        const int kind = static_cast<int>(src.type);
        if (!editable(kind)) return;
        int nth = 0;
        for (int j = 0; j < r.index; j++) if (static_cast<int>(e->hitboxes[j].type) == kind) nth++;
        const Col* col = colOf(e);
        if (!col) { v.status = "The fighter's box file wasn't found: nothing copied."; COMBO_LOG("script & boxes: " + v.status); return; }
        if (g_shapes.count(ShapeKey{s.chr, s.sprite}) || (!moveKeyOf(s).empty() && g_shapes.count(ShapeKey{s.chr, moveShapeName(s.sprite, moveKeyOf(s))}))) {
          v.status = "This sprite has added, removed or retyped boxes, or its own boxes for this move, so its boxes can't be copied to other frames.";
          COMBO_LOG("script & boxes: " + v.status);
          return;
        }
        {
          bool old_boxes = gameBoxes(reinterpret_cast<const uint8_t*>(e->hitboxes)) != reinterpret_cast<const uint8_t*>(e->hitboxes);
          if (g_old_live.load(std::memory_order_relaxed))
            for (const std::string& name : r.to) {
              const auto sp = col->sprites.find(name);
              if (name != s.sprite && sp != col->sprites.end() && g_old_map.count(sp->second.rec)) old_boxes = true;
            }
          if (old_boxes) {
            v.status = "Set Hurtboxes When Hit Or Blocking to Current to copy boxes of hit or block sprites: they use the Ver. 4.09 hurtboxes now, so nothing was copied.";
            COMBO_LOG("script & boxes: " + v.status);
            return;
          }
        }
        {  // The box numbers here are the file's: only if the sprite on screen is its file entry as it is
          const ColSprite* fe = nullptr;  // (found by where its boxes are, not by its name)
          for (const auto& kv : col->sprites) if (kv.second.boxes == e->hitboxes) { fe = &kv.second; break; }
          bool same_layout = fe != nullptr;
          for (int k = 0; same_layout && k < 19; k++) same_layout = fe->counts[k] == e->box_counts[k];
          if (!same_layout) {
            char d[160];
            snprintf(d, sizeof(d), " (%s: on screen %p hurt %d hit %d, in the file %s hurt %d hit %d)", s.sprite.c_str(), static_cast<const void*>(e->hitboxes), e->box_counts[0], e->box_counts[1],
                     fe ? "found" : "not found", fe ? fe->counts[0] : -1, fe ? fe->counts[1] : -1);
            v.status = "This sprite's boxes don't match its file right now: nothing copied.";
            COMBO_LOG("script & boxes: " + v.status + d);
            return;
          }
        }
        const Key src_key{s.chr, s.sprite, r.index};  // (joins only the step of the edit it spreads)
        const bool own = r.join && !g_undo.empty() && !(g_undo.back().k < src_key) && !(src_key < g_undo.back().k) && g_undo.back().group == g_group;
        const int group = own ? g_group : ++g_group;
        int done = 0, without = 0;
        for (const std::string& name : r.to) {
          if (name == s.sprite) continue;
          auto sp = col->sprites.find(name);
          if (sp == col->sprites.end() || sp->second.counts[kind] <= nth || g_shapes.count(ShapeKey{chrOf(name), name})) { without++; continue; }
          int idx = nth;
          for (int k = 0; k < kind; k++) idx += sp->second.counts[k];
          hitbox* p = sp->second.boxes + idx;
          if (!writable(p, sizeof(hitbox)) || static_cast<int>(p->type) != kind) { without++; continue; }
          const Key k{chrOf(name), name, idx};
          Edit& ed = editFor(k, p, kind, nth);
          BoxView to = ed.now;  // (its values as they are, edits included)
          if (r.fields & 1) to.x = src.x;
          if (r.fields & 2) to.y = src.y;
          if (r.fields & 4) to.w = src.w;
          if (r.fields & 8) to.h = src.h;
          done++;
          if (sameBox(to, ed.now)) continue;
          remember(k, ed.now, group);
          apply(ed, to);
        }
        v.status = "Copied " + std::string(shortName(kind)) + " " + std::to_string(nth + 1) + " to " + std::to_string(done) + (done == 1 ? " sprite" : " sprites") +
                   (without ? " (" + std::to_string(without) + " don't have that box)" : "") + ".";
        if (!r.join) COMBO_LOG("script & boxes: " + v.status);
        return;
      }
      case Req::Add:
      case Req::Remove:
      case Req::Kind: {
        if (r.side < 0 || r.side > 1 || !ents[r.side]) return;
        const SideView& s = v.side[r.side];
        asw_entity* e = ents[r.side];
        if (s.sprite != r.sprite) { v.status = "The sprite changed before that: pause first."; return; }
        if (!orig_ReadBoxes) { v.status = "The game's box reader wasn't found, so boxes can't be added, removed or retyped."; return; }
        const int total = boxCount(e);
        if (total < 0 || total != static_cast<int>(s.boxes.size())) return;
        if (r.t != Req::Add && (r.index < 0 || r.index >= total)) return;
        const Col* col = colOf(e);
        if (!col) { v.status = "The fighter's box file wasn't found: nothing changed."; COMBO_LOG("script & boxes: " + v.status); return; }
        const uint8_t* game_boxes = gameBoxes(reinterpret_cast<const uint8_t*>(e->hitboxes));
        const ColSprite* fe = nullptr;
        for (const auto& kv : col->sprites) if (reinterpret_cast<const uint8_t*>(kv.second.boxes) == game_boxes) { fe = &kv.second; break; }
        const auto named = col->sprites.find(s.sprite);
        if (!fe || named == col->sprites.end() || named->second.rec != fe->rec) { v.status = "This sprite's boxes don't match its file right now: nothing changed."; COMBO_LOG("script & boxes: " + v.status); return; }
        if (g_old_map.count(fe->rec)) { v.status = "Set Hurtboxes When Hit Or Blocking to Current first: this sprite uses the Ver. 4.09 hurtboxes now, so nothing changed."; return; }
        const int kinds = shapeKinds(*fe);
        const int kind = r.t == Req::Remove ? 0 : r.fields;
        if (r.t != Req::Remove && (kind < 0 || kind >= kinds || !editable(kind))) { v.status = "This sprite's entry has no room for that box type."; return; }
        const std::string cur_move = moveKeyOf(s);
        const bool to_move = !cur_move.empty() && (r.move == cur_move || g_shapes.count(ShapeKey{s.chr, moveShapeName(s.sprite, cur_move)}));
        if (!r.move.empty() && !to_move) { v.status = "The move changed before that: pause first."; return; }
        const ShapeKey key{s.chr, to_move ? moveShapeName(s.sprite, cur_move) : s.sprite};
        std::vector<hitbox> boxes;
        const auto had = g_shapes.find(key);
        if (had != g_shapes.end()) {
          const ShapeCopy* on = shapeCopyAt(reinterpret_cast<const uint8_t*>(e->hitboxes));
          if (!on || !on->live || on->key != key || static_cast<int>(had->second.size()) != total) {
            v.status = g_shape_full ? "Too many box layouts were made this session: restart the game to change this sprite's boxes again." : "This sprite's changed boxes aren't on it right now: nothing changed.";
            return;
          }
          boxes = had->second;
        } else boxes.assign(e->hitboxes, e->hitboxes + total);
        if (r.t == Req::Add) {
          if (boxes.size() >= 256) { v.status = "A sprite takes 256 boxes at most."; return; }
          hitbox nb{};
          const hitbox* like = nullptr;
          for (const hitbox& b : boxes) if (static_cast<int>(b.type) == kind) like = &b;
          if (r.index >= 0 && r.index < total) like = &boxes[static_cast<size_t>(r.index)];
          if (!like && !boxes.empty()) like = &boxes.front();
          if (like) { nb = *like; nb.x += 20; nb.y -= 20; }
          else { nb.x = -60; nb.y = -220; nb.w = 120; nb.h = 120; }
          nb.type = static_cast<hitbox::box_type>(kind);
          boxes.push_back(nb);
        } else if (r.t == Req::Remove) {
          boxes.erase(boxes.begin() + r.index);
        } else {
          if (static_cast<int>(boxes[static_cast<size_t>(r.index)].type) == kind) return;
          boxes[static_cast<size_t>(r.index)].type = static_cast<hitbox::box_type>(kind);
        }
        std::stable_sort(boxes.begin(), boxes.end(), [](const hitbox& a, const hitbox& b) { return static_cast<int>(a.type) < static_cast<int>(b.type); });
        for (auto it = g_edits.lower_bound(Key{s.chr, s.sprite, -1}); !to_move && it != g_edits.end() && it->first.chr == s.chr && it->first.sprite == s.sprite;) {
          apply(*it->second, it->second->orig);
          const Key k = it->first;
          g_undo.erase(std::remove_if(g_undo.begin(), g_undo.end(), [&](const UndoStep& u) { return !(u.k < k) && !(k < u.k); }), g_undo.end());
          it = g_edits.erase(it);
        }
        std::vector<hitbox> game(fe->boxes, fe->boxes + [&] { int m = 0; for (int k = 0; k < 19; k++) m += fe->counts[k]; return m; }());
        if (to_move)
          if (const auto all = g_shapes.find(ShapeKey{s.chr, s.sprite}); all != g_shapes.end()) game = all->second;
        if (sameShape(boxes, game)) g_shapes.erase(key);
        else g_shapes[key] = std::move(boxes);
        g_shapes_dirty = true;
        const std::string where = s.sprite + (to_move ? " in " + objName(cur_move) + " only" : std::string());
        v.status = r.t == Req::Add ? std::string("Added a ") + kindName(kind) + " box to " + where + "." : r.t == Req::Remove ? "Removed a box from " + where + "." : std::string("Box type set to ") + kindName(kind) + " on " + where + ".";
        COMBO_LOG("script & boxes: " + v.status);
        return;
      }
      case Req::ResetSprite:
      case Req::ResetAll:
        if(r.t==Req::ResetAll)finishLegTrial();
        if (r.t == Req::ResetSprite && !r.move.empty()) {
          if (g_shapes.erase(ShapeKey{r.chr, moveShapeName(r.sprite, r.move)})) g_shapes_dirty = true;
          return;
        }
        for (auto it = g_shapes.begin(); it != g_shapes.end();) {
          if (r.t == Req::ResetSprite && (it->first.first != r.chr || shapeSprite(it->first) != r.sprite)) { ++it; continue; }
          it = g_shapes.erase(it);
          g_shapes_dirty = true;
        }
        for (auto it = g_edits.begin(); it != g_edits.end();) {
          if (r.t == Req::ResetSprite && (it->first.chr != r.chr || it->first.sprite != r.sprite)) { ++it; continue; }
          apply(*it->second, it->second->orig);
          const Key k = it->first;
          g_undo.erase(std::remove_if(g_undo.begin(), g_undo.end(), [&](const UndoStep& u) { return !(u.k < k) && !(k < u.k); }), g_undo.end());
          it = g_edits.erase(it);
        }
        return;
      case Req::Undo:
      case Req::Redo:
      case Req::Goto:
        return;
    }
  }

  struct Snap {
    struct Box { BoxView orig, now; std::string label; };
    struct Code { std::string folder, note; std::vector<uint8_t> code; std::vector<char> added; int ver = -1; };
    std::map<Key, Box> boxes;
    std::map<ShapeKey, std::vector<hitbox>> shapes;
    std::map<std::pair<std::string, std::string>, NewUnit> news;
    std::map<SKey, SEdit> sedits;
    std::map<std::pair<std::string, std::string>, Code> swaps, routines;
  };
  struct HistStep { std::string text, key; ULONGLONG when = 0; Snap after; };
  std::vector<HistStep> g_hist;
  int g_hist_at = 0;
  bool projectTouched=false;
  bool g_hist_dirty = false;
  std::string g_hist_text, g_hist_key;
  Snap takeSnap() {
    Snap s;
    s.shapes = g_shapes;
    s.news = g_new_units;
    for (const auto& [k, ed] : g_edits)
      if (!sameBox(ed->now, ed->orig)) s.boxes[k] = {ed->orig, ed->now, ed->label};
    for (const auto& [k, ed] : g_sedits) {
      SEdit c = ed;
      c.at.clear();
      c.sig_alt.clear();
      s.sedits[k] = std::move(c);
    }
    for (const auto& [k, sw] : g_swaps) s.swaps[k] = {sw.folder, std::string(), sw.code, sw.added, sw.ver};
    for (const auto& [k, r] : g_rswaps) s.routines[k] = {r.sw.folder, r.note, r.sw.code, r.sw.added, r.sw.ver};
    return s;
  }
  bool sameCodes(const std::map<std::pair<std::string, std::string>, Snap::Code>& a, const std::map<std::pair<std::string, std::string>, Snap::Code>& b) {
    if (a.size() != b.size()) return false;
    for (auto x = a.begin(), y = b.begin(); x != a.end(); ++x, ++y)
      if (x->first != y->first || x->second.folder != y->second.folder || x->second.code != y->second.code) return false;
    return true;
  }
  bool sameSnap(const Snap& a, const Snap& b) {
    if (a.boxes.size() != b.boxes.size() || a.sedits.size() != b.sedits.size() || a.shapes.size() != b.shapes.size()) return false;
    for (auto x = a.shapes.begin(), y = b.shapes.begin(); x != a.shapes.end(); ++x, ++y)
      if (x->first != y->first || !sameShape(x->second, y->second)) return false;
    if (a.news.size() != b.news.size()) return false;
    for (auto x = a.news.begin(), y = b.news.begin(); x != a.news.end(); ++x, ++y)
      if (x->first != y->first || x->second.stem != y->second.stem || x->second.routine != y->second.routine || x->second.edited != y->second.edited || x->second.code != y->second.code) return false;
    for (auto x = a.boxes.begin(), y = b.boxes.begin(); x != a.boxes.end(); ++x, ++y)
      if (x->first < y->first || y->first < x->first || !sameBox(x->second.now, y->second.now)) return false;
    for (auto x = a.sedits.begin(), y = b.sedits.begin(); x != a.sedits.end(); ++x, ++y)
      if (x->first < y->first || y->first < x->first || x->second.op != y->second.op || x->second.orig != y->second.orig || x->second.now != y->second.now) return false;
    return sameCodes(a.swaps, b.swaps) && sameCodes(a.routines, b.routines);
  }
  void histStart() {
    if (!g_hist.empty()) return;
    g_hist.push_back({"Start", std::string(), 0, takeSnap()});
    g_hist_at = 0;
  }
  void histMark(const std::string& text, const std::string& key = std::string()) {
    g_hist_dirty = true;projectTouched=true;
    g_hist_text = text;
    g_hist_key = key;
  }
  void histRecord() {
    if (!g_hist_dirty) return;
    g_hist_dirty = false;
    histStart();
    Snap now = takeSnap();
    if (sameSnap(now, g_hist[static_cast<size_t>(g_hist_at)].after)) return;
    const ULONGLONG t = GetTickCount64();
    HistStep& cur = g_hist[static_cast<size_t>(g_hist_at)];
    if (g_hist_at > 0 && g_hist_at == static_cast<int>(g_hist.size()) - 1 && !g_hist_key.empty() && cur.key == g_hist_key && t - cur.when < 800) {
      cur.text = g_hist_text;
      cur.when = t;
      cur.after = std::move(now);
      return;
    }
    g_hist.resize(static_cast<size_t>(g_hist_at) + 1);
    g_hist.push_back({g_hist_text.empty() ? std::string("Change") : g_hist_text, g_hist_key, t, std::move(now)});
    COMBO_LOG("script & boxes: step " + std::to_string(g_hist.size() - 1) + ": " + g_hist.back().text);
    if (g_hist.size() > 60) {
      g_hist[0].after = std::move(g_hist[1].after);
      g_hist.erase(g_hist.begin() + 1);
    }
    g_hist_at = static_cast<int>(g_hist.size()) - 1;
  }
  void restoreSnap(const Snap& t, asw_entity* const ents[2]) {
    g_last_paste = LastPaste{};
    g_shapes = t.shapes;
    g_shapes_dirty = true;
    g_new_units = t.news;
    g_file_job = FileJob{};
    std::map<Edit*, BoxView> to;
    for (auto& [k, ed] : g_edits) {
      auto w = t.boxes.find(k);
      if (w != t.boxes.end()) to[ed.get()] = w->second.now;
      else to.emplace(ed.get(), ed->orig);
    }
    for (auto& [ed, b] : to) apply(*ed, b);
    for (const auto& [k, b] : t.boxes) {
      if (g_edits.count(k)) continue;
      auto ed = std::make_shared<Edit>();
      ed->orig = b.orig;
      ed->now = b.now;
      ed->label = b.label;
      g_edits[k] = std::move(ed);
    }
    for (auto& kv : g_sedits) putBackSEdit(kv.second);
    g_sedits.clear();
    for (auto it = g_swaps.begin(); it != g_swaps.end();) {
      auto w = t.swaps.find(it->first);
      if (w != t.swaps.end() && w->second.folder == it->second.folder && w->second.code == it->second.code) { ++it; continue; }
      putBackSwap(it->second);
      it = g_swaps.erase(it);
    }
    for (const auto& [k, c] : t.swaps) {
      if (g_swaps.count(k)) continue;
      Swap sw;
      sw.folder = c.folder;
      sw.code = c.code;
      sw.added = c.added;
      sw.ver = c.ver;
      g_swaps[k] = std::move(sw);
    }
    const asw_engine* engine = asw_engine::get();
    for (auto it = g_rswaps.begin(); it != g_rswaps.end();) {
      auto w = t.routines.find(it->first);
      if (w != t.routines.end() && w->second.folder == it->second.sw.folder && w->second.code == it->second.sw.code) { ++it; continue; }
      putBackRoutine(it->second);
      it = g_rswaps.erase(it);
    }
    for (const auto& [k, c] : t.routines) {
      if (g_rswaps.count(k)) continue;
      RSwap r;
      r.sw.folder = c.folder;
      r.sw.code = c.code;
      r.sw.added = c.added;
      r.sw.ver = c.ver;
      r.note = c.note;
      g_rswaps[k] = std::move(r);
    }
    syncRoutines(engine, ents);
    g_states[0] = States{};
    g_states[1] = States{};
    for (int i = 0; i < 2; i++) if (ents[i]) readStates(ents[i], g_states[i]);
    for (const auto& [k, ed] : t.sedits) g_sedits[k] = ed;
    linkSigs();
    syncScripts(ents);
    g_sel_cache[0] = Sel{};
    g_sel_cache[1] = Sel{};
  }
  void histGo(int to, asw_entity* const ents[2], View& v) {
    histRecord();
    histStart();
    if (to < 0 || to >= static_cast<int>(g_hist.size()) || to == g_hist_at) return;
    const int from = g_hist_at;
    restoreSnap(g_hist[static_cast<size_t>(to)].after, ents);
    if(!legActive && pose_guide::active()>=0)pose_guide::scriptRestored();
    g_hist_at = to;projectTouched=true;
    g_hist_dirty = false;
    if (to == from - 1) v.status = "Undid: " + g_hist[static_cast<size_t>(from)].text;
    else if (to == from + 1) v.status = "Redid: " + g_hist[static_cast<size_t>(to)].text;
    else v.status = to == 0 ? std::string("Back to the start: every change since is undone.") : "Back to: " + g_hist[static_cast<size_t>(to)].text;
    COMBO_LOG("script & boxes: history: " + v.status + " (step " + std::to_string(to) + " of " + std::to_string(g_hist.size() - 1) + ")");
  }
  std::string histTextS(const SReq& r, const std::string& msg) {
    const std::string name = objName(sharedName(r.state));
    switch (r.t) {
      case SReq::Frames: return name + ": frames " + std::to_string(r.value);
      case SReq::Level: return name + ": attack level " + std::to_string(r.value);
      case SReq::Arg: return name + ": value " + std::to_string(r.value);
      case SReq::Name: return name + ": name " + r.text;
      case SReq::Replace: return name + ": line replaced";
      case SReq::ResetLine: return name + ": line reset";
      case SReq::Reset: return name + ": reset";
      case SReq::AuthorState:return "Created "+r.state;
        case SReq::ExRotation:{
          const auto& req=r.exRotation;
          const auto key=pose::ex::commandAt(req.fighter,req.before,req.at);
          return name+" / "+key.track+" "+pose::ex::property(req.op)+" +"+std::to_string(req.at);
        }
      case SReq::File: return "Loaded file: " + r.folder + ".bbs";
      case SReq::Version:
        if (r.folder.empty()) return name + ": today's version";
        if (r.folder.rfind("file:", 0) == 0) return name + ": loaded " + r.folder.substr(5) + ".bbs";
        return name + ": version " + verLabel(r.folder);
      default: return name + ": " + (msg.empty() ? std::string("line change") : msg);
    }
  }
  std::string histKeyS(const SReq& r) {
    if (r.t != SReq::Frames && r.t != SReq::Level && r.t != SReq::Arg) return {};
    return "s|" + std::to_string(r.side) + "|" + r.state + "|" + std::to_string(r.offset) + "|" + std::to_string(r.t == SReq::Arg ? r.field : -static_cast<int>(r.t) - 1);
  }
  bool sameKey(const SKey& a, const SKey& b) { return !(a < b) && !(b < a); }
  void refusePending(const std::pair<std::string, std::string>& key, Pending& p, asw_entity* const ents[2]) {
    const std::string& chr = key.first;
    const std::string& state = key.second;
    int waited = 0;
    for (auto it = g_sedits.begin(); it != g_sedits.end();) {
      if (it->first.chr != chr || it->first.state != state) { ++it; continue; }
      bool known = false;
      for (const SKey& a : p.after) if (sameKey(a, it->first)) known = true;
      if (!known) waited++;
      putBackSEdit(it->second);
      it = g_sedits.erase(it);
    }
    std::string no;
    if (auto cur = g_swaps.find(key); cur != g_swaps.end()) {
      no = cur->second.no;
      putBackSwap(cur->second);
      g_swaps.erase(cur);
    }
    for (int i = 0; i < 2; i++)
      if (ents[i] && !g_states[i].buf) readStates(ents[i], g_states[i]);
    bool back = false, kept = false;
    if (p.had) {
      Swap& b = g_swaps[key] = std::move(p.was);
      applySwap(chr, state, b, ents, true);
      kept = b.at.empty() && b.held;
      back = !b.at.empty() || kept;
      if (!back) g_swaps.erase(key);
      COMBO_LOG("script & boxes: " + chr + " " + state + (kept ? ": the copy loaded before is kept with its value edits (it isn't on in this fight)"
                                                                 : back ? ": the script loaded before is back in place" : ": the script loaded before couldn't be put back, the move is the game's own"));
    }
    g_states[0] = States{};
    g_states[1] = States{};
    for (int i = 0; i < 2; i++)
      if (ents[i]) readStates(ents[i], g_states[i]);
    const auto restore = [&](std::pair<SKey, SEdit>& d) {
      d.second.at.clear();
      const auto in = g_sedits.emplace(d.first, d.second);
      if (in.second) applySEdit(in.first->first, in.first->second, ents);
    };
    int shown = 0, lost = 0;
    if (p.line) {
      if (!p.had || back) for (auto& d : p.dropped) restore(d);
      else
        for (auto& d : p.dropped) {
          if (d.first.copy == p.on_copy) shown++;
          else if (!d.first.copy) restore(d);
          else lost++;
        }
    } else if (kept) for (auto& d : p.dropped) restore(d);
    const std::string why = no.empty() ? std::string("see combo_log.txt.") : no;
    refuse(p.req, chr, p.head + why);
    if (shown) {
      g_smsg += " The move is back to the game's own lines, and its " + std::to_string(shown) + " value edit(s) went with the copy.";
      COMBO_LOG("script & boxes: " + chr + " " + state + ": " + std::to_string(shown) + " value edit(s) dropped with the copy that couldn't be put back");
    }
    if (lost) g_smsg += " " + std::to_string(lost) + (lost == 1 ? " value edit" : " value edits") + " made on the earlier copy's lines couldn't be kept.";
    if (p.more) g_smsg += " " + std::to_string(p.more) + (p.more == 1 ? " later change" : " later changes") + " made while it waited went with it.";
    if (waited) g_smsg += " " + std::to_string(waited) + (waited == 1 ? " value edit" : " value edits") + " made while it waited went with it.";
    COMBO_LOG("script & boxes: " + chr + " " + state + ": the change that waited is refused: " + why +
              (p.more ? " (" + std::to_string(p.more) + " later change(s) dropped)" : std::string()) + (waited ? " (" + std::to_string(waited) + " value edit(s) dropped)" : std::string()));
    bool listed = false, popped = false;
    for (int i = 0; i <= g_hist_at && i < static_cast<int>(g_hist.size()); i++) {
      const auto h = g_hist[static_cast<size_t>(i)].after.swaps.find(key);
      if (h != g_hist[static_cast<size_t>(i)].after.swaps.end() && h->second.code == p.code) listed = true;
    }
    if (listed && !g_hist_dirty && !p.more && !waited && g_hist_at >= 1 && g_hist_at + 1 == static_cast<int>(g_hist.size())) {
      const auto last = g_hist.back().after.swaps.find(key);
      if (last != g_hist.back().after.swaps.end() && last->second.code == p.code && sameSnap(takeSnap(), g_hist[static_cast<size_t>(g_hist_at) - 1].after)) {
        g_hist.pop_back();
        g_hist_at--;
        popped = true;
      }
    }
    if (listed && !popped) {
      g_smsg += " Undo still lists this change.";
      COMBO_LOG("script & boxes: " + chr + " " + state + ": the refused change is still in the undo history (it shares its step with other changes)");
    }
    g_sel_cache[0] = Sel{};
    g_sel_cache[1] = Sel{};
    g_code_gen++;
  }
  void resolvePending(asw_entity* const ents[2]) {
    for (auto it = g_pending.begin(); it != g_pending.end();) {
      const auto sw = g_swaps.find(it->first);
      if (sw == g_swaps.end() || sw->second.code != it->second.code || !sw->second.at.empty()) { it = g_pending.erase(it); continue; }
      if (sw->second.near_wait && nearGoing()) { ++it; continue; }
      Pending p = std::move(it->second);
      const auto key = it->first;
      it = g_pending.erase(it);
      refusePending(key, p, ents);
    }
  }
  void keepPending(const char* when) {
    for (const auto& [key, p] : g_pending)
      COMBO_LOG("script & boxes: " + key.first + " " + key.second + ": still waiting for memory near the script " + when + ": kept like a change that is on");
    g_pending.clear();
  }
  void notePendingAfter() {
    for (auto& [key, p] : g_pending) {
      if (!p.fresh) continue;
      p.fresh = false;
      p.after.clear();
      for (const auto& [k, ed] : g_sedits) if (k.chr == key.first && k.state == key.second) p.after.push_back(k);
    }
  }
}  // namespace

const char* kindName(int kind) {
  static const char* const k[19] = {"Hurtbox", "Hitbox", "ExPoint", "ExRect", "ExVector", "Push", "TempCenter", "Neck", "Abdominal", "SPGuard",
                                    "RLeg", "LLeg", "Private0", "Private1", "Private2", "Private3", "ExtendJon", "Unknown", "ComboHitbox"};
  return kind >= 0 && kind < 19 ? k[kind] : "?";
}
bool editable(int kind) { return kind >= 0 && kind < 19; }  // every kind the box file has, not only hurt and hit

namespace {
  std::mutex g_label_m;
  std::map<std::string, std::map<std::string, std::string>> g_move_labels;
  std::filesystem::path moveLabelsFile() { return g_dir / "move_labels.txt"; }
  void readMoveLabels() {
    std::map<std::string, std::map<std::string, std::string>> out;
    try {
      std::ifstream f(moveLabelsFile(), std::ios::binary);
      std::string line;
      while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t a = line.find('\t');
        const size_t b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b == std::string::npos) continue;
        const std::string chr = line.substr(0, a), state = line.substr(a + 1, b - a - 1), label = line.substr(b + 1);
        if (chr.empty() || state.empty() || label.empty()) continue;
        out[state.rfind(kSharedPrefix, 0) == 0 || state.rfind(kCommonObjPrefix, 0) == 0 ? std::string("CMN") : chr][state] = label;
      }
    } catch (...) {}
    std::lock_guard<std::mutex> lk(g_label_m);
    g_move_labels.swap(out);
  }
  std::vector<lists::Entry> g_favs, g_recent;
  std::filesystem::path favFile() { return g_dir / "favourites.txt"; }
  std::filesystem::path recentFile() { return g_dir / "recent.txt"; }
  std::vector<lists::Entry> readList(const std::filesystem::path& p) {
    try {
      std::ifstream f(p, std::ios::binary);
      std::stringstream ss;
      ss << f.rdbuf();
      return lists::read(ss.str());
    } catch (...) {
      return {};
    }
  }
  bool writeList(const std::filesystem::path& f, const std::vector<lists::Entry>& v) {
    try {
      std::error_code ec;
      std::filesystem::create_directories(g_dir, ec);
      std::filesystem::path tmp = f;
      tmp += ".new";
      {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        o << lists::write(v);
        o.flush();
        if (!o.good()) return false;
      }
      std::filesystem::rename(tmp, f, ec);
      return !ec;
    } catch (...) {
      return false;
    }
  }
  void noteRecent(const std::string& fighter, const std::string& key) {
    if (fighter.empty() || key.empty()) return;
    const lists::Entry e{isShared(key) || isCmnObj(key) ? std::string("CMN") : fighter, key};
    std::lock_guard<std::mutex> lk(g_label_m);
    if (!g_recent.empty() && g_recent.front().chr == e.chr && g_recent.front().key == e.key) return;
    lists::touch(g_recent, e, 400);
    if (!writeList(recentFile(), g_recent)) COMBO_LOG("script & boxes: couldn't write StriveLabs_scripts/recent.txt");
  }
  bool writeMoveLabels() {
    try {
      std::error_code ec;
      std::filesystem::create_directories(g_dir, ec);
      const std::filesystem::path f = moveLabelsFile();
      std::filesystem::path tmp = f;
      tmp += ".new";
      {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        for (const auto& [chr, m] : g_move_labels)
          for (const auto& [state, label] : m) o << chr << '\t' << state << '\t' << label << '\n';
        o.flush();
        if (!o.good()) return false;
      }
      std::filesystem::rename(tmp, f, ec);
      return !ec;
    } catch (...) {
      return false;
    }
  }
}

bool setMoveLabel(const std::string& fighter, const std::string& state, const std::string& label) {
  if (fighter.empty() || state.empty()) return true;
  const std::string chr = isShared(state) || isCmnObj(state) ? std::string("CMN") : fighter;
  std::string clean;
  for (char ch : label) clean += ch == '\t' || ch == '\n' || ch == '\r' ? ' ' : ch;
  const size_t first = clean.find_first_not_of(' ');
  clean = first == std::string::npos ? std::string() : clean.substr(first, clean.find_last_not_of(' ') - first + 1);
  std::lock_guard<std::mutex> lk(g_label_m);
  const auto of_chr = g_move_labels.find(chr);
  if (clean.empty()) {
    if (of_chr == g_move_labels.end() || !of_chr->second.erase(state)) return true;
    if (of_chr->second.empty()) g_move_labels.erase(of_chr);
  } else {
    if (of_chr != g_move_labels.end()) {
      const auto it = of_chr->second.find(state);
      if (it != of_chr->second.end() && it->second == clean) return true;
    }
    g_move_labels[chr][state] = clean;
  }
  const bool ok = writeMoveLabels();
  if (!ok) COMBO_LOG("script & boxes: couldn't write StriveLabs_scripts/move_labels.txt");
  return ok;
}
bool isFavourite(const std::string& chr, const std::string& key) {
  const std::string c = isShared(key) || isCmnObj(key) ? std::string("CMN") : chr;
  std::lock_guard<std::mutex> lk(g_label_m);
  for (const lists::Entry& e : g_favs) if (e.chr == c && e.key == key) return true;
  return false;
}
void setFavourite(const std::string& chr, const std::string& key, bool on) {
  const lists::Entry e{isShared(key) || isCmnObj(key) ? std::string("CMN") : chr, key};
  std::lock_guard<std::mutex> lk(g_label_m);
  lists::toggle(g_favs, e, on);
  if (!writeList(favFile(), g_favs)) COMBO_LOG("script & boxes: couldn't write StriveLabs_scripts/favourites.txt");
}
std::vector<std::string> favourites(const std::string& chr) {
  std::lock_guard<std::mutex> lk(g_label_m);
  return lists::keysFor(g_favs, chr, 100000);
}
std::vector<std::string> recent(const std::string& chr) {
  std::lock_guard<std::mutex> lk(g_label_m);
  return lists::keysFor(g_recent, chr, 20);
}
std::map<std::string, std::string> moveLabels(const std::string& chr) {
  std::lock_guard<std::mutex> lk(g_label_m);
  const auto it = g_move_labels.find(chr);
  std::map<std::string, std::string> out = it == g_move_labels.end() ? std::map<std::string, std::string>() : it->second;
  if (const auto cm = g_move_labels.find("CMN"); cm != g_move_labels.end() && chr != "CMN") out.insert(cm->second.begin(), cm->second.end());
  return out;
}

void init(const std::filesystem::path& ue4ss_dir) {
  g_dir = ue4ss_dir / "StriveLabs_scripts";
  mod_projects::root=ue4ss_dir/"StriveLabs_projects";
  keepNearRoom();
  try {
    const uintptr_t p = sigscan::get().scan(PAT_BOX_READER);
    auto* d = new PLH::x64Detour(p, reinterpret_cast<uint64_t>(&hook_ReadBoxes), reinterpret_cast<uint64_t*>(&orig_ReadBoxes));
    if (!d->hook()) orig_ReadBoxes = nullptr;
  } catch (...) {
    orig_ReadBoxes = nullptr;
  }
  COMBO_LOG(orig_ReadBoxes ? "old hurtboxes: the game's box reader found" : "old hurtboxes: the game's box reader not found, the 4.09 hurtboxes option does nothing");
  readMoveLabels();
  {
    std::vector<lists::Entry> f = readList(favFile()), r = readList(recentFile());
    std::lock_guard<std::mutex> lk(g_label_m);
    g_favs = std::move(f);
    g_recent = std::move(r);
  }
  const auto db = g_dir / "db";
  g_db = Db{};
  g_db.ok = readRon(db / "GGSTRonRemake.ron");
  readLabels(db / "labels.json");
  if (g_db.ok) readDescs(db / "idNameWithDescription.json");
  const auto note = g_db.ok ? std::to_string(g_db.instr.size()) + " instructions (BBScriptDX's database)"
                            : "No instruction database (StriveLabs_scripts/db/GGSTRonRemake.ron): instructions show as numbers.";
  g_view.update([&](View& v) { v.db = g_db.ok; v.db_note = note; });
  COMBO_LOG("script & boxes: " + note);
}

void toggle() {
  g_open = !g_open;
  if(!g_open) { pose_guide::stop(); frame_pause::cancel(); }
  if (!g_open) { std::lock_guard<std::mutex> lk(g_req_m); g_reqs.clear(); }  // (one asked for as it closed would go in when it opens)
  if (!g_open) { std::lock_guard<std::mutex> lk(g_sreq_m); g_sreqs.clear(); }
  g_view.update([](View& v) { v.open = g_open.load(); });
}
void openForAnimation() { if (!g_open) toggle(); }
bool isOpen() { return g_open && GetTickCount64() - g_ticked < 1000; }
std::shared_ptr<const View> viewSnapshot() { return g_view.read(); }
View view() { return *viewSnapshot(); }
void exportState(int side) { exportMove(side, std::string()); }
void exportMove(int side, const std::string& name) {
  if (side < 0 || side > 1) return;
  { std::lock_guard<std::mutex> lk(g_export_m); g_export_name[side] = name; }
  g_export_state = side;
}
void exportCommonFile(int side) { exportMove(side,kWholeCommon); }
void exportWholeFile(int side, bool objects) { exportMove(side, objects ? kWholeObjects : kWholeFighter); }
void selectState(int side, const std::string& name) {
  if (side < 0 || side > 1) return;
  std::lock_guard<std::mutex> lk(g_sel_m);
  if(g_sel_want[side]!=name) {
    std::lock_guard<std::mutex> guard(frame_pause::guard);
    if(frame_pause::request.player()==side) frame_pause::request.clear();
  }
  g_sel_want[side] = name;
}
void setInline(int side, const std::vector<std::string>& keys) {
  if (side < 0 || side > 1) return;
  std::lock_guard<std::mutex> lk(g_sel_m);
  g_inl_want[side] = keys;
  if (g_inl_want[side].size() > 48) g_inl_want[side].resize(48);
}
void exportBoxes(int side) { g_export_boxes = side; }
void linkState(int side,const std::string& chr,const std::string& move,int offset,const std::string& key,const std::vector<uint8_t>& before) {
  SReq r;r.t=SReq::Paste;r.state=move;r.side=side;r.folder=chr;r.offset=offset;r.value=1;
  r.field=mod_projects::current.load();r.posePlan.before=before;r.posePlan.state=key;
  r.text=author::link(move,key);sask(std::move(r));
}
void newState(int side,const std::string& chr,const std::string& key,const std::string& text,bool copy) {
  SReq r;r.t=SReq::AuthorState;r.state=key;r.side=side;r.folder=chr;r.value=copy?1:0;
  r.field=mod_projects::current.load();r.text=text;sask(std::move(r));
}
void exportPak(int side) { g_export_pak = side; }
void editBox(int side, const std::string& sprite, int index, const BoxView& b, bool undo_point, const std::string& move) {
  Req r;
  r.t = Req::Set; r.side = side; r.sprite = sprite; r.move = move; r.index = index; r.b = b; r.undo_point = undo_point;
  ask(std::move(r));
}
void resetBox(int side, const std::string& sprite, int index) { Req r; r.t = Req::Reset; r.side = side; r.sprite = sprite; r.index = index; ask(std::move(r)); }
void addBox(int side, const std::string& sprite, int kind, int like, const std::string& move) { Req r; r.t = Req::Add; r.side = side; r.sprite = sprite; r.move = move; r.index = like; r.fields = kind; ask(std::move(r)); }
void removeBox(int side, const std::string& sprite, int index, const std::string& move) { Req r; r.t = Req::Remove; r.side = side; r.sprite = sprite; r.move = move; r.index = index; ask(std::move(r)); }
void setBoxKind(int side, const std::string& sprite, int index, int kind, const std::string& move) { Req r; r.t = Req::Kind; r.side = side; r.sprite = sprite; r.move = move; r.index = index; r.fields = kind; ask(std::move(r)); }
void copyBox(int side, const std::string& sprite, int index, int fields, const std::vector<std::string>& to, bool join) {
  Req r;
  r.t = Req::Copy; r.side = side; r.sprite = sprite; r.index = index; r.fields = fields; r.to = to; r.join = join;
  ask(std::move(r));
}
void resetSprite(const std::string& chr, const std::string& sprite, const std::string& move) { Req r; r.t = Req::ResetSprite; r.chr = chr; r.sprite = sprite; r.move = move; ask(std::move(r)); }
#if defined(STRIVELABS_MOTION_SELF_TEST)
// Dedicated no-render game-thread check against the mounted packages.
// No live animation, actor, input, project or game settings are touched.
template<class Run> static void motionCases(Run run){
  for(std::string who:{"SOL","KAO","CHP","ELP","FAU","INO","SIN","UNI","VEN"})
    for(std::string suffix:{"200","232","254"})run(who,suffix);
  for(std::string who:{"ABA","ABS","ANJ","AXL","BKN","COS","JHN","KYK","NAG","TST"})run(who,"200");
  run("JKO","205");run("LEO","270");run("RAM","232");run("RAM","233");run("BGT","232");
  run("KAO","410");run("KYK","232");
  run("MLL","530");run("MAY","271");run("MAY","320");
  run("GLD","200");run("MAY","200");run("MLL","200");
  run("JHN","640");run("KYK","071");run("ABA","202");run("ABA","501cs");
  run("JHN","213");run("JKO","234");run("UNI","033");run("UNI","068");run("UNI","082");
}
// Hidden diagnostic only. The engine owns the test objects. Inspect their
// compressed streams through the same resolver as the Training preview.
// No channel on a loaded object is changed by this test.
void motionNative(){
  using namespace RC::Unreal;
  if(!IsInGameThread() || !pak_mount::found()){COMBO_LOG("motion native: unavailable");return;}
  try{
    auto* registry=static_cast<UAssetRegistry*>(UAssetRegistryHelpers::GetAssetRegistry().ObjectPointer);
    if(!registry){COMBO_LOG("motion native: registry unavailable");return;}
    // Optional comparison of an installed project in the hidden check.
    wchar_t exe[MAX_PATH]{};
    if(GetModuleFileNameW(nullptr,exe,MAX_PATH)){
      std::wistringstream args(GetCommandLineW());std::wstring arg;
      while(args>>arg){
        const auto file=project_pack::checkPakArgument(arg);
        if(file.empty())continue;
        const auto base=std::filesystem::path(exe).parent_path().parent_path().parent_path();
        try{
          auto result=project_pack::checkMounted(base/"Content"/"Paks"/"~mods"/file,pak_mount::readFile);
          COMBO_LOG("motion project: "+result.summary());
        }catch(const std::exception& e){COMBO_LOG("motion project: "+std::string(e.what()));}
      }
    }

    int matched=0,total=0;
    auto run=[&](const std::string& who,const std::string& stem){
      WeaponSet set;
      if(!set.load(who,stem)){++total;COMBO_LOG("motion native: missing "+stem);return;}
      for(const auto& part:set.items){
        ++total;
        const auto& asset=part.asset;
        const auto& b=asset.package.uexp;const auto& l=asset.weapon;
        const auto full="/Game/"+part.path+"."+part.path.substr(part.path.rfind('/')+1);
        TrainingLeg clip;
        clip.path.assign(full.begin(),full.end());
        clip.trackMap.assign(b.begin()+l.map,b.begin()+l.map+4*l.n);
        clip.before.assign(b.begin()+l.first,b.begin()+l.end);
        auto data=registry->GetAssetByObjectPath(FName(clip.path.c_str(),FNAME_Add));
        const auto label=stem+" "+part.part;
        if(!data.PackageName().GetComparisonIndex()){COMBO_LOG("motion native: no registry entry "+label);continue;}
        auto* loaded=UAssetRegistryHelpers::GetAsset(data);
        if(!loaded){COMBO_LOG("motion native: load failed "+label);continue;}
        if(!clip.find(clip.before,false)){COMBO_LOG("motion native: stream unavailable "+label);continue;}
        auto wrong=clip.before;wrong.back()^=1;
        if(clip.find(wrong,false)){COMBO_LOG("motion native: mismatch guard failed "+label);continue;}
        ++matched;COMBO_LOG("motion native: matched "+label+" bytes="+std::to_string(clip.before.size()));
      }
    };
    motionCases([&](const std::string& who,const std::string& suffix){run(who,foldedWeapon(who)+suffix);});
    COMBO_LOG("motion native: complete "+std::to_string(matched)+"/"+std::to_string(total));
  }catch(...){COMBO_LOG("motion native: registry check unavailable");}
}


void motionCheck(const std::filesystem::path& catalog){
  // Audit script boundaries with the same size table the in-game editor
  // uses. Missing database descriptions must never shorten the walk.
  if(pak_mount::found()){
    bbscript::BBSInitializeFunctions();
    ops::Db db;
    if(bbscript::scriptReaderAvailable() && ops::readRon(catalog,db)){
      std::map<int,int> missing;
      int files=0,total=0,states=0;
      for(const auto& actor:gameinfo::roster)for(const char* suffix:{"","EF"}){
        const std::string who=actor.code;
        bake::Bytes a,b;
        ++total;
        if(!readWeaponPair("Chara/"+who+"/Common/Data/BBS_"+who+suffix,a,b) || b.size()<60)continue;
        int n=ops::rd(b.data()+52);
        if(n<=0 || n>8000 || 60+size_t(n)*36>b.size())continue;
        size_t k=56+size_t(n)*36,end=b.size()-4;
        while(k+4<=end){
          int op=ops::rd(b.data()+k);
          if(op<0 || op>=int(bbscript::opcode::MAX))break;
          int length=bbscript::instruction_sizes[op];
          if(length<4 || length%4 || size_t(length)>end-k)break;
          auto it=db.instr.find(op);
          if(it==db.instr.end() || it->second.size!=length)missing[op]=length;
          k+=length;
        }
        if(k==end){++files;states+=n;}
        else COMBO_LOG("motion script: incomplete "+who+suffix+" at "+std::to_string(k));
      }
      for(auto& [op,size]:missing)COMBO_LOG("motion script: size "+std::to_string(op)+" "+std::to_string(size));
      COMBO_LOG("motion script: complete "+std::to_string(files)+"/"+std::to_string(total)+" states="+std::to_string(states));
    }else COMBO_LOG("motion script: unavailable");
  }
  if(!pak_mount::found()){COMBO_LOG("motion self-test: file reader unavailable");return;}
  // Read and rebuild in temporary buffers, using the game's mounted body
  // clips, including a shared key and an evenly spaced rotation channel.
  auto legCheck=[](const std::string& who,const std::string& suffix,int time)->bool{
    auto code=foldedWeapon(who),root="Chara/"+who+"/Costume01/";
    bake::Package sk,clip,verify;
    bake::Bytes a,b;std::string why;std::vector<std::string> bones;
    if(!(readWeaponPair(root+"Mesh/"+code+"_body_Skeleton",a,b) ||
         readWeaponPair(root+"Mesh/"+code+"/"+code+"_body_Skeleton",a,b)) ||
       !sk.parse(a,b,why) || !leg_bake::skeleton(sk,bones) ||
       !readWeaponPair(root+"Animation/Default/body/"+code+suffix+"_body01",a,b) ||
       !clip.parse(a,b,why))return false;
    const auto it=std::find(bones.begin(),bones.end(),"G_thigh_L");
    if(it==bones.end())return false;
    int id=int(it-bones.begin());
    std::vector<leg_bake::Edit> edits={{"G_thigh_L",time,{6,-4,9}}};
    wp::Layout start,finish;wp::Channel first,last;
    if(!start.parse(b,int(bones.size())) || !start.channel(b,id,1,first))return false;
    if(!wp::isolateLegKeys(clip,bones,edits,a,b,false).empty() ||
       !leg_bake::apply(b,bones,edits).empty() || !verify.parse(a,b,why) ||
       !finish.parse(b,int(bones.size())) || !finish.channel(b,id,1,last))return false;
    for(int t=0;t<start.frames && t<=start.endFrame;t+=5){
      auto dist=(first.sample(t,true)-last.sample(t,true)).length();
      if(t==time ? dist<.001f : dist!=0.f)return false;
    }
    return true;
  };
  for(auto example:{std::pair{"SOL","200"},std::pair{"ZAT","200"},std::pair{"USG","045"}}){
    const bool ok=legCheck(example.first,example.second,std::string(example.first)=="SOL"?25:0);
    COMBO_LOG("motion leg: "+std::string(example.first)+example.second+(ok?" PASS":" FAILED"));
  }

  int passed=0,total=0,poses=0,files=0,arms=0,replays=0,replayKeys=0;
  auto test=[&](const std::string& who,const std::string& stem)->std::string{
    auto lower=foldedWeapon(who);
    WeaponSet set;
    if(!set.load(who,stem))return "weapon unavailable";
    bake::Package sk;bake::Bytes a,b;std::string why;
    wp::BodyRig rig;
    if(!readWeaponPair("Chara/"+who+"/Costume01/Mesh/"+lower+"_body_Skeleton",a,b) ||
       !sk.parse(a,b,why) || !rig.load(sk))return "body unavailable";
    int automatic=0,held=0,n=0,branches=0;
    std::string parts;
    for(auto& item:set.items){
      auto& c=item.asset;
      parts+=" "+item.part;
      for(auto& bone:item.branches){
        if(!item.choose(bone.id))return "branch";
        ++branches;
        for(int t=0;t<c.weapon.endFrame;t+=5){
          pose_guide::Sample s;
          if(!rig.sample(c,t,s))return "arm hierarchy unavailable at "+std::to_string(t);
          wp::Binding link;
          if(bone.automatic && c.bind(s,t,wp::Automatic,link))++automatic;
          else if(!c.bind(s,t,(bone.id%2?wp::Left:wp::Right),link))return "root unavailable";
          pose_guide::Angles v{};v[4]={6,11,-7};v[5]={4,-10,7};
          wp::Transform delta;
          if(!link.delta(pose_guide::rotate(s,v),delta))return "invalid pose delta";
          if(!c.track.exact(t))++held;
          bake::Bytes changed;std::vector<size_t> keys;
          if(!c.preview(t,delta,changed,keys))return "preview failed";
          auto copy=c.package.uexp;auto first=c.weapon.first;
          for(auto k:keys)std::memcpy(copy.data()+first+k,changed.data()+k,12);
          wp::Track view;
          if(!view.readFrom(c.weapon,copy,bone.id) || !wp::serializedNear(view.at(t),delta*c.track.at(t)))return "preview mismatch";
          for(auto k:keys)std::memcpy(copy.data()+first+k,c.package.uexp.data()+first+k,12);
          if(copy!=c.package.uexp)return "restore mismatch";
          if(t%10==0)item.edits[bone.id][t]=delta;
          ++n;
        }
      }
      TrainingLeg trial;
      if(item.planReplay(trial)){
        auto copy=trial.before;
        trial.write(copy.data(),trial.after);
        if(copy!=trial.after)return "replay mismatch";
        trial.write(copy.data(),trial.before);
        if(copy!=trial.before)return "replay restore mismatch";
        ++replays;for(const auto& entry:item.edits)replayKeys+=int(entry.second.size());
      }
      if(!item.build(a,b,why))return "export "+item.part+" "+why;
    }
    poses+=n;arms+=branches;files+=int(set.items.size());
    COMBO_LOG("motion self-test: "+stem+" PASS poses="+std::to_string(n)+" branches="+std::to_string(branches)+
              " near="+std::to_string(automatic)+" held="+std::to_string(held)+parts);
    return {};
  };
  auto run=[&](std::string who,std::string suffix){
    ++total;auto stem=foldedWeapon(who)+suffix;
    auto why=test(who,stem);
    if(why.empty())++passed;
    else COMBO_LOG("motion self-test: "+stem+" SKIP "+why);
  };
  motionCases(run);
  COMBO_LOG("motion self-test: complete, "+std::to_string(passed)+"/"+std::to_string(total)+" clips, "+std::to_string(files)+
            " files, "+std::to_string(arms)+" branches, "+std::to_string(poses)+" poses, replay files="+std::to_string(replays)+" edits="+std::to_string(replayKeys));
}
#endif

void beforeAdvance() {
  pose_guide::cancelRestore();
  if(!releaseBorrowed())finishLegTrial();
  if(grip.written)grip.release();
  for(auto& cell:frozenCell)if(cell.actor)cell={};
  if(still.capture)clearStill();
  std::lock_guard<std::mutex> guard(stillMutex);
  desiredStill={};
}
int pose::onFrame(unsigned capture,int frame,const pose::Pose& base,const pose::Pose& value) {
  StillRequest req;req.capture=capture;req.frame=frame;req.time=GetTickCount64();
  req.playing=base;req.wanted=value;
  {std::lock_guard<std::mutex> guard(stillMutex);desiredStill=req;}
  return stillState.load();
}
int pose::smearMode(unsigned id,int set){
  static std::atomic<uint64_t> selection{0};
  if(set>=0 && set<=4)selection=(uint64_t(id)<<32)|unsigned(set);
  const uint64_t current=selection.load();
  return (current>>32)==id?int(current&255):0;
}
int pose::gripMode(unsigned id,const std::string& sprite,int set){
  if(set<0 || set>wp::RightGuided)return handMode(id,sprite);
  std::lock_guard<std::mutex> lock(handMutex);
  if(id!=handCapture){handCapture=id;handOverrides.clear();}
  if(set==0)handOverrides.erase(sprite);else handOverrides[sprite]=set;
  gripRevision.fetch_add(1);
  return set;
}
std::vector<std::string> pose::weaponParts(unsigned id,const std::string& sprite){
  std::lock_guard<std::mutex> lock(handMutex);
  auto it=partList.find(sprite);
  return partCapture==id && it!=partList.end()?it->second:std::vector<std::string>{};
}
int pose::gripStatus(){return handStatus.load();}
bool pose::replayingWeapon(){return replayRunning.load();}
void pose::stopWeapon(){stopReplay=true;}
void pose::exportMotion(int side,Plan p,unsigned id,bool saved,bool replay){
  if(side<0 || side>1 || !id || p.state.empty() || p.opening || p.sprites.empty() ||
     p.original.size()!=p.sprites.size() || p.duration.size()!=p.sprites.size())return;
  if(saved){p.draft.first=0;p.draft.stop=int(p.sprites.size())-1;}
  else if(!pose::validatePose(p).empty())return;
  p.weaponCapture=id;p.savedMotion=saved;
  SReq r;r.t=SReq::PoseEdit;r.side=side;r.state=p.state;r.value=replay?-2:-1;r.posePlan=std::move(p);sask(std::move(r));
}
bool pose::testingLeg(){return legActive.load();}
void pose::undoLeg(){legUndo=true;}
void pose::saveLegPreview(unsigned capture){if(legActive && capture)legSave=capture;}
void pose::ex::apply(int side,const SideView& view,const Key& key,const Values& values){
  if(side<0 || side>1 || !key || (view.sel_kind!=kMove && view.sel_kind!=kRoutine) || view.sel_code.size()>(1u<<20) ||
     key.at>=view.sel_code.size() || key.value==values || !valid(values,key.op))return;
  SReq r;
  r.t=SReq::ExRotation;r.side=side;r.state=view.selected;r.offset=int(key.at);
  r.field=mod_projects::current.load();
  r.value=view.sel_kind;
  r.exRotation={view.move_owner,view.selected,view.move_version,view.sel_code,key.at,values,key.op};
  sask(std::move(r));
}
void pose::tryLeg(int side,pose::Plan p,int frame) {
  if(side<0 || side>1 || frame<0 || frame>=360 || !pose::validatePose(p).empty())return;
  if(p.fighter=="BED"){
    if(p.armAnimation || !pose::allowsLegs(p))return;
  }else if(p.armAnimation ? (pose::legs(p) || !pose::armKeyError(p).empty()) : !pose::legs(p))return;
  SReq r;r.t=SReq::PoseEdit;r.side=side;r.state=p.state;r.value=2+frame;r.posePlan=std::move(p);sask(std::move(r));
}
void pose::apply(int side, pose::Plan p, bool alignOnly) {
  if (side<0 || side>1 || p.state.empty() || (alignOnly ? !p.error.empty() : !pose::validatePose(p).empty())) return;
  if(!alignOnly && p.fighter!="BED" && (pose::changesForearm(p) || (p.keysOnly && pose::changesUpper(p))))p.armAnimation=true;
  SReq r;
  r.t=SReq::PoseEdit;
  r.value=alignOnly?1:0;
  r.side=side;
  r.state=p.state;
  r.posePlan=std::move(p);
  sask(std::move(r));
}
void transfer::apply(int side, transfer::Plan p) {
  if (!p.mask || side < 0 || side > 1 || p.state.empty()) return;
  SReq r;
  r.t = SReq::Transfer;
  r.side = side;
  r.state = p.state;
  r.plan = std::move(p);
  sask(std::move(r));
}
void resetAll() { Req r; r.t = Req::ResetAll; ask(std::move(r)); }
void setFrames(int side, const std::string& state, int offset, int frames) { SReq r; r.t = SReq::Frames; r.side = side; r.state = state; r.offset = offset; r.value = frames; sask(std::move(r)); }
void setLevel(int side, const std::string& state, int offset, int level) { SReq r; r.t = SReq::Level; r.side = side; r.state = state; r.offset = offset; r.value = level; sask(std::move(r)); }
void setArg(int side, const std::string& state, int offset, int field, int value) { SReq r; r.t = SReq::Arg; r.side = side; r.state = state; r.offset = offset; r.field = field; r.value = value; sask(std::move(r)); }
void loadMoveFile(int side, const std::string& state, const std::string& file) { loadVersion(side, state, "file:" + file); }
namespace {
  std::atomic<unsigned long long> g_reload_at{0};
  std::atomic<int> g_side_shown{0};
}
void shownSide(int side) { g_side_shown = side; }
void reloadMoveFiles() { g_reload_at = GetTickCount64(); }
void setName(int side, const std::string& state, int offset, int field, const std::string& name) {
  std::string t = name;
  const auto trim = [&] {
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == ',')) t.pop_back();
    size_t a = 0;
    while (a < t.size() && (t[a] == ' ' || t[a] == '\t')) a++;
    t.erase(0, a);
  };
  trim();
  if (t.rfind("s32", 0) == 0 && t.size() > 3 && (t[3] == '\'' || t[3] == '"')) t.erase(0, 3);
  if (t.size() >= 2 && (t.front() == '\'' || t.front() == '"') && t.back() == t.front()) t = t.substr(1, t.size() - 2);
  trim();
  SReq r; r.t = SReq::Name; r.side = side; r.state = state; r.offset = offset; r.field = field; r.text = t; sask(std::move(r));
}
void insertLine(int side, const std::string& state, int offset, int op) { SReq r; r.t = SReq::Insert; r.side = side; r.state = state; r.offset = offset; r.value = op; sask(std::move(r)); }
void copyLine(int side, const std::string& state, int offset) { SReq r; r.t = SReq::Copy; r.side = side; r.state = state; r.offset = offset; sask(std::move(r)); }
void removeLine(int side, const std::string& state, int offset) { SReq r; r.t = SReq::Remove; r.side = side; r.state = state; r.offset = offset; sask(std::move(r)); }
void pasteLines(int side, const std::string& state, int offset, const std::string& text) {
  SReq r; r.t = SReq::Paste; r.side = side; r.state = state; r.offset = offset; r.text = text; sask(std::move(r));
}
std::vector<int> removalPreview(const std::vector<uint8_t>& code, int offset) {
  std::vector<int> out;
  if (offset < 0 || !bbscript::instruction_sizes) return out;
  std::shared_lock<std::shared_mutex> db_lk(g_db_m);
  for (size_t p : ops::removedLines(ctx(), code, static_cast<size_t>(offset))) out.push_back(static_cast<int>(p));
  return out;
}
std::string linesText(const std::vector<uint8_t>& code, int offset) {
  if (offset < 0 || !bbscript::instruction_sizes) return {};
  std::shared_lock<std::shared_mutex> db_lk(g_db_m);
  return ops::linesText(ctx(), code, static_cast<size_t>(offset));
}
std::vector<std::pair<int, std::string>> insertable() {
  std::vector<std::pair<int, std::string>> out;
  if (!bbscript::instruction_sizes) return out;
  std::shared_lock<std::shared_mutex> db_lk(g_db_m);
  const ops::Ctx c = ctx();
  for (const auto& [o, in] : g_db.instr) {
    if (in.name.empty() || ops::sizeOf(c, o) < 4) continue;
    const int e = in.block > 0 ? ops::endFor(c, o) : -1;
    out.push_back({o, in.name + (e >= 0 ? "  (and " + ops::nameOf(c, e) + ")" : std::string())});
  }
  std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
  return out;
}
void setValueKind(int side, const std::string& state, int offset, int field, int tag) {
  SReq r; r.t = SReq::Tag; r.side = side; r.state = state; r.offset = offset; r.field = field; r.value = tag; sask(std::move(r));
}
std::vector<std::pair<int, std::string>> variables() {
  std::shared_lock<std::shared_mutex> db_lk(g_db_m);
  std::vector<std::pair<int, std::string>> out(g_db.vars.begin(), g_db.vars.end());
  std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
  return out;
}
std::vector<std::pair<std::string, std::string>> moveFiles(const std::string& chr) {
  std::vector<std::pair<std::string, std::string>> out;
  std::error_code ec;
  try {  // (a name the system code page can't hold is left out, never a throw out of the menu)
    const bool shared = chr == "CMN";
    const bool obj = chr.size() > 8 && chr.compare(chr.size() - 8, 8, "/objects") == 0;
    const bool cmn_obj = chr == "CMN/objects";
    for (const auto& e : std::filesystem::directory_iterator(g_dir / chr, ec)) {
      if (e.path().extension() != ".bbs") continue;
      try {
        const std::string stem = e.path().stem().string();
        if(shared && stem=="CMNEF_whole")continue;  // combined export, not a routine preset
        for (const std::string& n : moveFileNames(e.path())) out.push_back({stem, shared ? kSharedPrefix + n : cmn_obj ? kCommonObjPrefix + n : obj ? kObjectPrefix + n : n});
      } catch (...) {}
    }
  } catch (...) {}
  std::sort(out.begin(), out.end());
  return out;
}
void loadWholeFile(int side, const std::string& prefix, const std::string& file) { SReq r; r.t = SReq::File; r.side = side; r.state = prefix; r.folder = file; sask(std::move(r)); }
void reloadDatabase() { g_db_reload = true; }
void loadVersion(int side, const std::string& state, const std::string& folder) { SReq r; r.t = SReq::Version; r.side = side; r.state = state; r.folder = folder; sask(std::move(r)); }
void saveEdits(const std::string& name) { std::lock_guard<std::mutex> lk(g_io_m); g_io_save = name; g_io_when = GetTickCount64(); }
void loadEdits(const std::string& name) { std::lock_guard<std::mutex> lk(g_io_m); g_io_load = name; g_io_when = GetTickCount64(); }
std::vector<std::string> savedEdits() {
  std::vector<std::string> out;
  std::error_code ec;
  try {  // (as moveFiles: such a name is left out)
    for (const auto& e : std::filesystem::directory_iterator(editsDir(), ec)) {
      if (e.path().extension() != ".txt") continue;
      try { out.push_back(e.path().stem().string()); } catch (...) {}
    }
  } catch (...) {}
  std::sort(out.begin(), out.end());
  return out;
}
void replaceLine(int side, const std::string& state, int offset, int op) { SReq r; r.t = SReq::Replace; r.side = side; r.state = state; r.offset = offset; r.value = op; sask(std::move(r)); }
std::vector<std::pair<int, std::string>> replacements(int op) {
  std::vector<std::pair<int, std::string>> out = insertable();
  out.erase(std::remove_if(out.begin(), out.end(), [&](const auto& x) { return x.first == op; }), out.end());
  return out;
}
void resetMove(int side, const std::string& state) { SReq r; r.t = SReq::Reset; r.side = side; r.state = state; sask(std::move(r)); }
void resetLine(int side, const std::string& state, int offset) { SReq r; r.t = SReq::ResetLine; r.side = side; r.state = state; r.offset = offset; sask(std::move(r)); }
void undo() { Req r; r.t = Req::Undo; ask(std::move(r)); }
void redo() { Req r; r.t = Req::Redo; ask(std::move(r)); }
void historyGo(int step) { Req r; r.t = Req::Goto; r.index = step; ask(std::move(r)); }
void setKeep(bool keep) { g_keep = keep; }
void setHighlight(int side, int index) { g_hl_side = side; g_hl_index = index; }
namespace {
  std::mutex g_map_m;  // guards g_map, g_map_t
  ScreenMap g_map[2];
  unsigned long long g_map_t[2] = {};
}
void setScreenMap(const void* entity, const ScreenMap& m) {
  for (int s = 0; s < 2; s++)
    if (entity && g_ent[s] == entity) { std::lock_guard<std::mutex> lk(g_map_m); g_map[s] = m; g_map_t[s] = GetTickCount64(); }
}
bool screenMap(int side, ScreenMap& m) {
  if (side < 0 || side > 1) return false;
  std::lock_guard<std::mutex> lk(g_map_m);
  if (GetTickCount64() - g_map_t[side] > 200) return false;
  m = g_map[side];
  return true;
}
bool highlighted(const void* entity, int& index) {
  const int s = g_hl_side, i = g_hl_index;
  if (!isOpen() || s < 0 || s > 1 || i < 0 || !entity || g_ent[s] != entity) return false;
  index = i;
  return true;
}

void setOldHurtboxes(bool on) { g_old_want = on; }

namespace { bool g_holding = false; }
void outsideTraining() {
  weaponReplay.reset();grip.reset();clearStill();finishLegTrial();legUndo=false;legSave=0;
  g_sclear=true;g_smsg.clear();
  pose_guide::stop(); frame_pause::cancel();
  if (g_old_live.load(std::memory_order_relaxed) || g_old_base[0] || g_old_base[1]) oldBoxesOff();
  if (g_shape_live.load(std::memory_order_relaxed) || !g_shape_map.empty()) shapesOff(asw_engine::get());
  g_shape_cols = 0;
  g_shapes_dirty = !g_shapes.empty();
  g_file_job = FileJob{};
  if (!g_keep && !mod_projects::current.load() && !g_holding && !combo_trials::stockFight()) { g_shapes.clear(); g_new_units.clear(); }
  { std::lock_guard<std::mutex> lk(g_io_m); g_io_save.clear(); g_io_load.clear(); }  // (not carried into the next training)
  g_reload_at = 0;
  { std::lock_guard<std::mutex> lk(g_sreq_m); g_sreqs.clear(); }
  // In case a COL file outlives training (into an online fight, a replay, versus): the game's boxes go back before the
  // fight runs. Kept edits are picked up again in training, on the copies they find there. The same for script edits.
  if (!g_pending.empty()) keepPending("when training was left");
  liveOff();
  for (auto& kv : g_sedits) putBackSEdit(kv.second);
  for (auto& kv : g_swaps) putBackSwap(kv.second);
  putBackRoutines();
  if (!g_keep && !mod_projects::current.load() && !g_holding && !combo_trials::stockFight()) { g_sedits.clear(); g_swaps.clear(); g_rswaps.clear(); g_hist.clear(); g_hist_at = 0; g_hist_dirty = false; }
  dropScans();  // (the game may build its move lists again: found again in training)
  g_ef.clear();
  g_previewScripts[0] = g_previewScripts[1] = {};
  g_shared = SharedCache{};
  g_code_len.clear();
  if (g_edits.empty()) return;
  for (auto& kv : g_edits) {
    Edit& ed = *kv.second;
    for (hitbox* p : ed.at) if (writable(p, sizeof(hitbox)) && static_cast<int>(p->type) == ed.orig.kind && same(*p, ed.now)) put(p, ed.orig);
    ed.at.clear();
  }
  g_cols.clear();
  if (!g_keep && !mod_projects::current.load() && !g_holding && !combo_trials::stockFight()) { g_edits.clear(); g_undo.clear(); }
}

void showObject(int side, const void* id) { if (side >= 0 && side < 2) g_show[side] = id; }

namespace {
  // Edits go back on wherever their sprite shows: the fighters and every object
  void syncAll(asw_engine* engine) {
    if (g_edits.empty() || !engine) return;
    const int n = (std::min)(engine->entity_count, 107);
    for (int k = 0; k < n; k++) {
      asw_entity* e = engine->entities[k];
      if (!e) continue;
      const char* sn = e->get_sprite_name();
      const std::string sprite(sn, strnlen(sn, 32)), chr = chrOf(sprite);
      auto it = g_edits.lower_bound(Key{chr, sprite, -1});
      if (it == g_edits.end() || it->first.chr != chr || it->first.sprite != sprite) continue;  // (no edits for it: nothing to read)
      if (shapeCopyAt(reinterpret_cast<const uint8_t*>(e->hitboxes))) continue;
      const int total = boxCount(e);
      if (total >= 0) sync(e, chr, sprite, total);
    }
  }
}

namespace {
#include "project_session.inc"
}
void tick() {
  {
    static bool held = false;
    const bool hold = combo_trials::stockFight();
    if (hold && !held) {
      g_holding = true;
      outsideTraining();
      g_holding = false;
    }
    held = hold;
    if (hold) return;
  }
  if(stopReplay.exchange(false) && replayRunning){weaponReplay.reset();g_smsg="Stopped weapon replay.";}
  if(legUndo.exchange(false))finishLegTrial(true);
  if(legActive && legTrial.project!=mod_projects::current.load())finishLegTrial();
  g_ticked = GetTickCount64();
  asw_engine* engine = asw_engine::get();
  asw_entity* ents[2] = {};
  for (int i = 0; i < 2; i++) ents[i] = engine ? engine->players[i].entity : nullptr;
  {  // New script files mean a new fight, its COL files loaded again too: the old copies are gone
    // (the files' addresses tell; a copy is only ever written while it still holds the edit's last value)
    static const void* files[2] = {};
    bool fresh = false;
    for (int i = 0; i < 2; i++) {
      const asw_entity* e = ents[i];
      const void* f = e && e->bbs_file && readable(e->bbs_file, 8) ? *reinterpret_cast<const void* const*>(e->bbs_file) : nullptr;
      if (f != files[i]) { fresh = true; files[i] = f; }
    }
    if (fresh) {
      pose_guide::cancelRestore();
      weaponReplay.reset();grip.reset();clearStill();finishLegTrial();
      frame_pause::cancel();
      {
        static ULONGLONG taken = 0;
        std::vector<std::string> got = combo_trials::takeServedToday();
        if (!got.empty() || GetTickCount64() - taken > 5000) g_today_live = std::move(got);
        taken = GetTickCount64();
      }
      { std::lock_guard<std::mutex> lk(g_sreq_m); g_sreqs.clear(); }
      g_ver_said.clear();
      dropScans();  // (a new fight's files: their copies are found again)
      for (auto& [b, s] : g_near_search)
        if (s.job.valid()) g_near_orphans.push_back(std::move(s.job));
      g_near_search.clear();
      g_no_room = false;
      g_cols.clear();
      g_col_failed.clear();
      g_col_tried[0].clear();
      g_col_tried[1].clear();
      g_ef.clear();
      g_previewScripts[0] = g_previewScripts[1] = {};
      g_shared = SharedCache{};
      g_code_len.clear();
      if (!g_pending.empty()) keepPending("when the fight was loaded again");
      // Put back first, where the memory still holds our values (a file that outlived the fight must not keep them),
      // then the records go: picked up again on the new files
      liveOff();
      for (auto& kv : g_sedits) putBackSEdit(kv.second);
      for (auto& kv : g_swaps) putBackSwap(kv.second);
      putBackRoutines();
      for (auto& kv : g_edits) {
        Edit& ed = *kv.second;
        for (hitbox* p : ed.at) if (writable(p, sizeof(hitbox)) && static_cast<int>(p->type) == ed.orig.kind && same(*p, ed.now)) put(p, ed.orig);
        ed.at.clear();
      }
      if (!g_keep && !mod_projects::current.load()) { g_new_units.clear(); g_shapes.clear(); g_edits.clear(); g_undo.clear(); g_sedits.clear(); g_swaps.clear(); g_rswaps.clear(); g_hist.clear(); g_hist_at = 0; g_hist_dirty = false; g_file_watch.clear(); }
      g_file_queue.clear();
    }
    {
      static unsigned files_load = ~0u;
      const unsigned load = combo_trials::loadNumber();
      if (fresh || load != files_load) {
        files_load = load;
        std::map<std::string, int> got = combo_trials::filesThisLoad();
        if (got != g_files_live) {
          std::string l;
          for (const auto& [c, f] : got) l += (l.empty() ? "" : ", ") + c + (f == 1 ? " today's" : f == 0 ? " the version's own" : " both seen");
          COMBO_LOG("script & boxes: script files this load: " + (l.empty() ? std::string("none seen") : l));
        }
        g_files_live = std::move(got);
      }
    }
    static ULONGLONG synced = 0;  // (script edits onto the copies: after a new fight, and now and then)
    pollScans(ents);  // (a background search of the move list that's in: its copies written)
    const bool placed = stepNearSearches();
    static bool risc_was = false;
    const bool risc = combo_trials::oldRiscRules();
    if (fresh || placed || risc != risc_was || GetTickCount64() - synced > 1000) {
      syncScripts(ents);
      syncRoutines(engine, ents);
      syncRiscRoutines(engine, ents, risc);
      keepTodayTick(ents);
      risc_was = risc;
      synced = GetTickCount64();
      g_code_gen++;
    }
    if (g_db_reload.exchange(false)) {
      const auto db = g_dir / "db";
      {
        std::unique_lock<std::shared_mutex> db_lk(g_db_m);
        g_db = Db{};
        g_db.ok = readRon(db / "GGSTRonRemake.ron");
        readLabels(db / "labels.json");
        if (g_db.ok) readDescs(db / "idNameWithDescription.json");
      }
      const std::string note = g_db.ok ? std::to_string(g_db.instr.size()) + " instructions (BBScriptDX's database)"
                                       : "No instruction database (StriveLabs_scripts/db/GGSTRonRemake.ron): instructions show as numbers.";
      g_view.update([&](View& v) { v.db = g_db.ok; v.db_note = note; });
      g_smsg = "Database read again: " + note;
      g_sel_cache[0] = Sel{};
      g_sel_cache[1] = Sel{};
      g_cache[0] = Cache{};
      g_cache[1] = Cache{};
      g_code_gen++;
      COMBO_LOG("script & boxes: " + g_smsg);
    }
    if (!g_pending.empty()) resolvePending(ents);
    liveSync(engine, ents);
    oldBoxesTick(ents, fresh);
    shapesTick(engine, ents, fresh);
  }
  histStart();
  {  // Script edits asked for by the UI
    std::vector<SReq> sreqs;
    { std::lock_guard<std::mutex> lk(g_sreq_m); sreqs.swap(g_sreqs); }
    if(auto capture=legSave.exchange(0);capture && legActive){
      auto h=pose_guide::history();
      if(!g_open || h.id!=capture || capture!=legTrial.capture || h.side!=legTrial.side ||
         h.fighter!=legTrial.previewPlan.fighter || h.move!=legTrial.previewPlan.state ||
         legTrial.project!=mod_projects::current.load() || !Timeline::instance().isPaused()){
        g_smsg="Preview changed. Pause the edited move again before exporting.";
      }else{
        // Restore the live animation before passing the same checked draft
        // to the standard export path. Never package a preview twice.
        SReq r;r.t=SReq::PoseEdit;r.side=h.side;r.state=h.move;r.value=0;
        r.posePlan=legTrial.previewPlan;
        if(finishLegTrial())sreqs.push_back(std::move(r));
        else g_smsg="The preview clip changed. No file exported.";
      }
    }
    size_t reload_from = sreqs.size();
    bool reloading = false;
    int reload_kept = 0;
    if (const unsigned long long t = g_reload_at.exchange(0); t && GetTickCount64() - t < 1000) {
      reloading = true;
      std::vector<std::pair<std::string, std::string>> done;
      const int shown = g_side_shown.load();
      std::string shown_chr, shown_want;
      if (g_open && (shown == 0 || shown == 1) && ents[shown]) {
        shown_chr = sideChr(ents[shown]);
        std::lock_guard<std::mutex> lk(g_sel_m);
        shown_want = g_sel_want[shown];
      }
      g_reload_chr = shown_chr;
      g_reload_want = shown_want;
      g_file_queue.clear();
      const auto watched = [&](const std::string& chr, const std::string& key, const std::string& folder) {
        for (const FileWatch& w : g_file_watch)
          if (folder.substr(5) == w.stem && watchHolds(w, chr, key)) return true;
        return false;
      };
      for (const FileWatch& w : g_file_watch)
        for (int i = 0; i < 2; i++) {
          if (!ents[i] || sideChr(ents[i]) != w.chr) continue;
          SReq r;
          r.t = SReq::File; r.side = i; r.state = w.prefix; r.folder = w.stem;
          g_file_queue.push_back(std::move(r));
          break;
        }
      for (int i = 0; i < 2; i++) {
        if (!ents[i]) continue;
        const std::string chr = sideChr(ents[i]);
        for (const auto& [k, sw] : g_swaps) {
          const std::string& f = sw.folder;
          if (k.first != chr || (f.rfind("file:", 0) != 0 && f.rfind("edit:", 0) != 0) || f.size() <= 5) continue;
          if (watched(chr, k.second, f)) continue;
          if (std::find(done.begin(), done.end(), k) != done.end()) continue;
          done.push_back(k);
          bool touched = f.rfind("edit:", 0) == 0;
          if (!touched)
            for (const auto& [sk, ed] : g_sedits) if (sk.chr == chr && sk.state == k.second) { touched = true; break; }
          if (touched && !(chr == shown_chr && k.second == shown_want)) { reload_kept++; continue; }
          SReq r;
          r.t = SReq::Version; r.side = i; r.state = k.second; r.folder = "file:" + f.substr(5);
          sreqs.push_back(std::move(r));
        }
      }
      const int any_side = ents[0] ? 0 : 1;
      for (const auto& [k, sw] : g_swaps) {
        const std::string& f = sw.folder;
        if (k.first != "CMN" || !isObj(k.second) || (f.rfind("file:", 0) != 0 && f.rfind("edit:", 0) != 0) || f.size() <= 5 || !ents[any_side]) continue;
        bool touched = f.rfind("edit:", 0) == 0;
        if (!touched)
          for (const auto& [sk, ed] : g_sedits) if (sk.chr == "CMN" && sk.state == k.second) { touched = true; break; }
        const URef shown_unit = unitOf(shown_chr, shown_want);
        if (touched && !(shown_unit.chr == "CMN" && shown_unit.state == k.second)) { reload_kept++; continue; }
        SReq r;
        r.t = SReq::Version; r.side = any_side; r.state = kCommonObjPrefix + objName(k.second); r.folder = "file:" + f.substr(5);
        sreqs.push_back(std::move(r));
      }
      for (const auto& [k, rs] : g_rswaps) {
        const bool edited = rs.sw.folder.rfind("edit:", 0) == 0;
        if ((rs.sw.folder.rfind("file:", 0) != 0 && !edited) || rs.sw.folder.size() <= 5) continue;
        if (watched(k.first, unitState(k), rs.sw.folder)) continue;
        int side = k.first == "CMN" && ents[any_side] ? any_side : -1;
        for (int i = 0; i < 2 && side < 0; i++) if (ents[i] && sideChr(ents[i]) == k.first) side = i;
        if (side < 0) continue;
        SReq r;
        r.t = SReq::Version; r.side = side; r.state = unitState(k); r.folder = "file:" + rs.sw.folder.substr(5);
        if (edited) {
          const URef shown_unit = unitOf(shown_chr, shown_want);
          if (shown_want.empty() || rkeyOf(shown_unit.chr, shown_unit.state) != k) { reload_kept++; continue; }
          if (k.first == "CMN" && isObj(k.second)) r.state = kCommonObjPrefix + objName(k.second);
        }
        sreqs.push_back(std::move(r));
      }
    }
    const std::string kept_note = reload_kept == 0 ? std::string()
                                                   : " " + std::to_string(reload_kept) + (reload_kept == 1 ? " move has" : " moves have") + " changes made in the editor and stayed as they are (Reload file in the move's panel reloads one).";
    int reloaded = 0, reload_failed = 0;
    std::string reload_err;
    for (size_t k = 0; k < sreqs.size(); k++) {
      const bool mine = reloading && k >= reload_from;
      if (mine) g_smsg.clear();
      const std::string msg_was = g_smsg;
      g_smsg.clear();
      handleS(sreqs[k], ents);
      notePendingAfter();
      if (mine) histMark("Reloaded files");
      else histMark(histTextS(sreqs[k], g_smsg), histKeyS(sreqs[k]));
      if (g_smsg.empty()) g_smsg = msg_was;
      if (!mine) continue;
      if (g_smsg.rfind("Loaded ", 0) == 0 && g_smsg.find("couldn't") == std::string::npos) reloaded++;
      else { reload_failed++; if (reload_err.empty()) reload_err = g_smsg.empty() ? objName(sharedName(sreqs[k].state)) + " wasn't loaded." : g_smsg; }
    }
    if (reloading) {
      const int n = reloaded + reload_failed;
      const std::string files_note = g_file_queue.empty() ? std::string()
                                     : " Reading " + std::to_string(g_file_queue.size()) + (g_file_queue.size() == 1 ? " whole file" : " whole files") + " again.";
      if (n == 0) g_smsg = g_file_queue.empty() ? "Reload: no move or routine is loaded from a file." + kept_note : "Reload:" + files_note + kept_note;
      else if (!g_file_queue.empty()) g_smsg = "Reloaded " + std::to_string(reloaded) + " of " + std::to_string(n) + (n == 1 ? " file" : " files") + (reload_err.empty() ? "." : ". " + reload_err) + files_note + kept_note;
      else if (n > 1 || reload_failed || reload_kept) g_smsg = "Reloaded " + std::to_string(reloaded) + " of " + std::to_string(n) + (n == 1 ? " file" : " files") + (reload_err.empty() ? "." : ". " + reload_err) + kept_note;
      COMBO_LOG("script & boxes: reload: " + g_smsg);
      imgui_overlay::note(g_smsg);
      if (!g_open) g_smsg.clear();
    }
    if (!sreqs.empty()) { linkSigs(); g_code_gen++; }
    if (fileJobStep(ents)) { linkSigs(); g_code_gen++; }
    if (!g_file_job.on && !g_file_queue.empty()) {
      const SReq r = g_file_queue.front();
      g_file_queue.erase(g_file_queue.begin());
      g_file_reload = true;
      g_smsg.clear();
      handleS(r, ents);
      g_file_reload = false;
      if (!g_file_job.on) {
        COMBO_LOG("script & boxes: reload: " + g_smsg);
        imgui_overlay::note(g_smsg);
      }
      linkSigs();
      g_code_gen++;
    }
  }
  if (g_open || std::any_of(g_sedits.begin(), g_sedits.end(), [](const auto& kv) { return isObj(kv.first.state); }) ||
      std::any_of(g_swaps.begin(), g_swaps.end(), [](const auto& kv) { return isObj(kv.first.second); }) ||
      std::any_of(g_rswaps.begin(), g_rswaps.end(), [](const auto& kv) { return isObj(kv.first.second); })) {
    ScriptObjects objects;
    for (int i = 0; i < 2; i++) if (ents[i]) wantEf(sideChr(ents[i]), ents, &objects);
    wantCommonEf(engine);
    if (engine) {
      const std::string chrs[2] = {sideChr(ents[0]), sideChr(ents[1])};
      const int n = (std::min)(engine->entity_count, 107);
      for (int k = 0; k < n; k++) {
        asw_entity* o = engine->entities[k];
        if (!o || o->is_player) continue;
        for (int i = 0; i < 2; i++) {
          if (!ents[i] || o->parent_ply != ents[i] || chrs[i].empty()) continue;
          const std::string& chr = chrs[i];
          EfFiles& ef = g_ef[chr];
          const void* h = o->bbs_file;
          if (!h || std::find(ef.holders.begin(), ef.holders.end(), h) != ef.holders.end()) continue;
          if (ef.holders.size() < 256) ef.holders.push_back(h);
          addEf(chr, fileOf(o), ents, "an object out", false);
        }
      }
    }
    if (g_ef_added) { g_ef_added = false; syncScripts(ents); syncRoutines(engine, ents); g_code_gen++; }
  }
  if (!g_ver_note.empty()) {
    imgui_overlay::note(g_ver_note);
    if (g_open) g_smsg = g_smsg.empty() ? g_ver_note : g_smsg + " " + g_ver_note;
    g_ver_note.clear();
  }
  syncAll(engine);  // (open or closed: the edits stay, and go back on the copies a new fight loads as their sprites show)
  if(legActive && !g_open && (!legTrial.borrowed.empty() || !machineTrial.stem.empty()))finishLegTrial();
  if (!g_open) {weaponReplay.reset();grip.reset();clearStill();return;}
  // What each side shows: the fighter, or the object asked for while it's still out
  asw_entity* shown[2] = {ents[0], ents[1]};
  std::vector<ObjView> objects[2];
  int object[2] = {-1, -1};
  if (engine) {
    const int n = (std::min)(engine->entity_count, 107);
    for (int k = 0; k < n; k++) {
      asw_entity* o = engine->entities[k];
      if (!o || o->is_player) continue;
      for (int i = 0; i < 2; i++) {
        if (!ents[i] || o->parent_ply != ents[i]) continue;
        const char* sn = o->get_sprite_name();
        ObjView ov;
        ov.id = o;
        ov.sprite = std::string(sn, strnlen(sn, 32));
        const uint8_t* q = reinterpret_cast<const uint8_t*>(o->first_script_cmd);
        if (q && readable(q, 36) && i32(q) == 0) ov.state = cstr(q + 4, 32);  // (its state: beginState, then the name)
        if (o == g_show[i]) { shown[i] = o; object[i] = static_cast<int>(objects[i].size()); }
        objects[i].push_back(std::move(ov));
      }
    }
  }
  for (int i = 0; i < 2; i++) {
    if (object[i] < 0) g_show[i] = nullptr;  // (gone: back to the fighter, and a later object in its slot isn't taken for it)
    g_ent[i] = shown[i];
  }
  editor_view::Store<View>::Draft nextView;
  auto& v = nextView.get();
  if(legActive || pose_guide::active()<0)pose_guide::cancelRestore();
  bool previewReady=true;
  for (const auto& kv : sharedRoutines(engine)) v.shared_routines.push_back(kv.first);
  if (const auto ce = g_ef.find("CMN"); ce != g_ef.end() && !ce->second.files.empty()) v.shared_objects = ce->second.files.front().names;
  v.open = true;
  v.db = g_db.ok;
  {
    const auto previous = viewSnapshot();
    v.db_note = previous->db_note;
    if(previous->side[0].chr==sideChr(ents[0]) && previous->side[1].chr==sideChr(ents[1]))
      v.status = previous->status;
  }
  for (int i = 0; i < 2; i++) {
    SideView& s = v.side[i];
    const bool restoring=pose_guide::restorePending() && pose_guide::active()==i;
    asw_entity* e = shown[i];
    if (!e) {
      std::lock_guard<std::mutex> lk(frame_pause::guard);
      if(frame_pause::request.player()==i) frame_pause::request.clear();
      continue;
    }
    s.present = true;
    s.objects = std::move(objects[i]);
    s.object = object[i];
    const char* sn = e->get_sprite_name();
    s.sprite = std::string(sn, strnlen(sn, 32));
    s.chr = (e==ents[i] && s.sprite=="null") ? sideChr(e) : chrOf(s.sprite);
    s.sprite_frame = e->sprite_duration;
    s.sprite_frames = e->sprite_total_duration;
    s.sx = e->scale_x < 0 ? -1 : 1;
    s.sy = e->scale_y < 0 ? -1 : 1;
    {  // the sprite's boxes, kind by kind as the game lays them out (only if every one of them can be read)
      const int total = boxCount(e);
      for (int j = 0; j < total; j++) { const hitbox& b = e->hitboxes[j]; s.boxes.push_back({static_cast<int>(b.type), b.x, b.y, b.w, b.h}); }
    }
    s.push_on = e->is_pushbox_active();
    if (s.push_on) e->get_pushbox(&s.push[0], &s.push[1], &s.push[2], &s.push[3]);
    s.throw_range = e->throw_range;
    s.strike_invuln = e->is_strike_invuln();
    s.throw_invuln = e->is_throw_invuln();
    Cache& c = g_cache[i];
    if (c.first != e->first_script_cmd || c.entity != e || c.chr != s.chr) { readScript(e, c); c.entity = e; c.chr = s.chr; }  // a new state (or fighter)
    s.state = c.state;
    s.script = c.script;
    s.note = c.note;
    const ptrdiff_t next = e->next_script_cmd - e->first_script_cmd;
    for (size_t k = 0; k < s.script.size(); k++) if (s.script[k].offset == next) { s.current = static_cast<int>(k); break; }
    {  // The fighter's moves, and the one opened in the small panel
      States& st = g_states[i];
      asw_entity* const fe = ents[i];
      const std::string fchr = sideChr(fe);
      const uint8_t* buf = fileOf(fe);
      static const void* states_of[2] = {};
      if (st.buf != buf || st.names.empty() || states_of[i] != fe) { readStates(fe, st); states_of[i] = fe; }  // (a new fighter too)
      s.states = st.names;
      s.routines = st.routines;
      s.ex_scripts=st.ex_scripts;
      wantEf(fchr, ents);
      bool ef_found = false;
      if (auto ef = g_ef.find(fchr); ef != g_ef.end() && !ef->second.files.empty()) {
        s.obj_states = ef->second.files.front().names;
        s.obj_routines = ef->second.files.front().routines;
        ef_found = true;
      }
      for (const auto& [nk, nu] : g_new_units) {
        if (nk.first != fchr || isShared(nk.second) || gameHas(nk.first, nk.second)) continue;
        std::vector<std::string>& to = isObj(nk.second) ? (nu.routine ? s.obj_routines : s.obj_states) : (nu.routine ? s.routines : s.states);
        const std::string n = objName(nk.second);
        if (std::find(to.begin(), to.end(), n) == to.end()) to.push_back(n);
        s.new_keys.push_back(nk.second);
        if(linkReady(fchr,nk.second))s.links.push_back(nk.second);
      }
      if (const auto ef = g_ef.find(fchr); !ef_found) s.obj_note = ef != g_ef.end() && ef->second.tries > 1 ? std::string(kEfWait) : std::string("Looking for this fighter's object script...");
      pose_guide::selectFirst(i,s);
      std::string want;
      { std::lock_guard<std::mutex> lk(g_sel_m); want = g_sel_want[i]; }
      Sel& sel = g_sel_cache[i];
      const URef un = unitOf(fchr, want);
      const uint8_t* start = want.empty() ? nullptr : moveStart(i, un.chr, un.state);
      if (!start) { sel = Sel{}; }
      else if (sel.name != want || sel.start != start) {
        if (sel.name != want) noteRecent(fchr, want);
        sel.name = want;
        sel.start = start;
        readScriptAt(start, sel.c);
      }
      s.move_owner = fchr;
      s.move_version = copyVer(fchr);
      s.selected = sel.name;
      if (sel.start) {
        const ULONGLONG now_ms = GetTickCount64();
        if (sel.code_at != sel.start || sel.gen != g_code_gen || now_ms - sel.read >= 250) {
          // An incomplete decode at this same address also needs a retry.
          if(restoring && sel.code_at==sel.start)readScriptAt(sel.start,sel.c);
          sel.code = unitBytes(sel.start);
          sel.code_at = sel.start;
          sel.gen = g_code_gen;
          sel.read = now_ms;
        }
        s.sel_code = sel.code;
      }
      s.sel_script = sel.c.script;
      {
        static MarkCache sel_marks[2];
        unitMarks(sel_marks[i], i, un.chr, sel.name.empty() ? std::string() : un.state, s.sel_code, s.sel_script, s.sel_added, s.sel_paste_id);
      }
      if (!s.sel_script.empty()) {
        const auto& shared = sharedRoutines(engine);
        if (!shared.empty())
          for (InstrView& in : s.sel_script)
            if ((in.op == 17 || in.op == 75) && !in.call.empty()) in.call_shared = shared.count(in.call) > 0;
      }
      {
        static std::string vers_for[2];
        static std::vector<SideView::VersionView> vers[2];
        const std::string key = fchr + "/" + sel.name;
        const int kind = sel.name.empty() ? kMove : unitKind(i, un.chr, un.state);
        s.sel_kind = kind;
        if (!sel.name.empty() && vers_for[i] != key) { vers_for[i] = key; vers[i] = versionsOf(i, un.chr, un.state, kind); }
        if (!sel.name.empty()) s.sel_versions = vers[i];
        if (const auto rs = sel.name.empty() ? g_rswaps.end() : g_rswaps.find(rkeyOf(un.chr, un.state)); rs != g_rswaps.end()) {
          const std::string& f = rs->second.sw.folder;
          const std::string off = rs->second.sw.at.empty() ? std::string(" (not on)") : std::string();
          if (!off.empty()) s.sel_off = rs->second.dead || rs->second.sw.held ? rs->second.sw.no : std::string("Not on yet: it goes on once memory near the script (or the object script) is found.");
          if (f.rfind("file:", 0) == 0) { s.sel_file = f.substr(5); s.sel_loaded = s.sel_file + ".bbs" + off; }
          else if (f.rfind("edit:", 0) == 0) { s.sel_file = f.substr(5); s.sel_loaded = "lines changed" + off; }
          else s.sel_loaded = verLabel(f) + off;
        } else if (isShared(sel.name) && g_risc_rswaps.count(sharedName(sel.name))) s.sel_loaded = "4.06 R.I.S.C. rules";
        auto sw = sel.name.empty() ? g_swaps.end() : g_swaps.find({un.chr, un.state});
        if (sw != g_swaps.end()) {
          const std::string& f = sw->second.folder;
          const std::string off = sw->second.at.empty() ? std::string(" (not on)") : std::string();
          if (!off.empty() && !sw->second.no.empty()) s.sel_off = sw->second.no;
          // The script view may already contain the edit while the game's
          // own move list is still being prepared by the existing loader.
          if(kind==kMove && f.rfind("edit:",0)==0 && off.empty()) {
            const auto* file=g_states[i].buf;
            s.playback=g_table_scans.count(file) ? SideView::Playback::Preparing : SideView::Playback::Unconfirmed;
            if(auto copies=g_table_copies.find(file); copies!=g_table_copies.end()) {
              for(const auto& entry:sw->second.at) if(entry.ptr) {
                const auto addr=reinterpret_cast<uintptr_t>(entry.entry);
                for(const auto& table:copies->second) if(entry.ptr==table.ptr && addr>=table.base && addr-table.base<table.size)
                  s.playback=SideView::Playback::Ready;
              }
            }
          }
          if (f.rfind("file:", 0) == 0) { s.sel_file = f.substr(5); s.sel_loaded = s.sel_file + ".bbs" + off; }
          else if (f.rfind("edit:", 0) == 0) { s.sel_file = f.substr(5); s.sel_loaded = "lines changed" + off; }
          else s.sel_loaded = verLabel(f) + off;
        }
      }
      const bool sel_copy = startOnCopy(i, un.chr, un.state, sel.start);
      for (InstrView& in : s.sel_script) {
        in.edited = sEdited(un.chr, un.state, in.offset, sel_copy);
        auto rep = in.edited ? g_sedits.find(SKey{un.chr, un.state, in.offset, 0, sel_copy}) : g_sedits.end();
        if (rep != g_sedits.end()) { auto d = g_db.instr.find(rep->second.op); in.replaced_from = d != g_db.instr.end() ? d->second.name : std::to_string(rep->second.op); in.replaced_op = rep->second.op; }
      }
      if (!sel.name.empty()) {
        std::vector<std::string> keys;
        { std::lock_guard<std::mutex> lk(g_sel_m); keys = g_inl_want[i]; }
        auto& cache = g_inl_cache[i];
        for (auto it = cache.begin(); it != cache.end();) it = std::find(keys.begin(), keys.end(), it->first) == keys.end() ? cache.erase(it) : std::next(it);
        const auto& shared = sharedRoutines(engine);
        for (const std::string& key : keys) {
          SideView::UnitView u;
          u.key = key;
          InlCache& ic = cache[key];
          const URef ku = unitOf(fchr, key);
          const uint8_t* start = moveStart(i, ku.chr, ku.state);
          if (!start) { ic = InlCache{}; s.inl.push_back(std::move(u)); continue; }
          const ULONGLONG now_ms = GetTickCount64();
          if (ic.start != start || ic.gen != g_code_gen || now_ms - ic.read >= 250) {
            u.code = unitBytes(start);
            ic.gen = g_code_gen;
            ic.read = now_ms;
            if (ic.start != start || ic.code != u.code) { ic.start = start; ic.code = u.code; readScriptAt(start, ic.c); }
          } else u.code = ic.code;
          u.found = true;
          u.script = ic.c.script;
          unitMarks(ic.marks, i, ku.chr, ku.state, u.code, u.script, u.added, u.paste_id);
          const bool inl_copy = startOnCopy(i, ku.chr, ku.state, start);
          for (InstrView& in : u.script) {
            if ((in.op == 17 || in.op == 75) && !in.call.empty()) in.call_shared = shared.count(in.call) > 0;
            in.edited = sEdited(ku.chr, ku.state, in.offset, inl_copy);
            auto rep = in.edited ? g_sedits.find(SKey{ku.chr, ku.state, in.offset, 0, inl_copy}) : g_sedits.end();
            if (rep != g_sedits.end()) { auto d = g_db.instr.find(rep->second.op); in.replaced_from = d != g_db.instr.end() ? d->second.name : std::to_string(rep->second.op); in.replaced_op = rep->second.op; }
          }
          s.inl.push_back(std::move(u));
        }
        static std::vector<std::string> inl_said[2];
        static std::string inl_said_for[2];
        if (keys != inl_said[i] || (!keys.empty() && inl_said_for[i] != fchr + "/" + sel.name)) {
          inl_said[i] = keys;
          inl_said_for[i] = fchr + "/" + sel.name;
          std::string l;
          for (const SideView::UnitView& u : s.inl) l += (l.empty() ? "" : ", ") + (isCmnObj(u.key) ? "shared " + objName(unitOf(fchr, u.key).state) : objName(u.key)) + (u.found ? " (" + std::to_string(u.script.size()) + " lines)" : " (not found)");
          COMBO_LOG("script & boxes: its lines open in " + fchr + " " + sel.name + ": " + (l.empty() ? std::string("none") : l));
        }
      }
      if (sel.start && (reinterpret_cast<const char*>(sel.start) == e->first_script_cmd || liveBlockOf(un.chr, un.state, reinterpret_cast<const uint8_t*>(e->first_script_cmd))))  // it's the move playing
        for (size_t k = 0; k < s.sel_script.size(); k++) if (s.sel_script[k].offset == next) { s.sel_current = static_cast<int>(k); break; }
      if (s.sel_current >= 0) {
        const int next_line = s.sel_current;
        int named_before = -1, named_last = -1, any_before = -1;
        for (int k = 0; k < static_cast<int>(s.sel_script.size()); k++) {
          const InstrView& in = s.sel_script[static_cast<size_t>(k)];
          if (in.op != 2) continue;
          if (k < next_line) any_before = k;
          if (in.sprite == s.sprite) { named_last = k; if (k < next_line) named_before = k; }
        }
        // A hit event can display a future pose before its own script
        // instruction runs. Do not record that hit-stop image as the
        // editable boundary. The regular strip still tracks the sprite.
        s.earlyContact=false;
        if(named_before<0 && any_before>=0 && named_last>=next_line && pose_guide::active()==i){
          s.earlyContact=pose::aheadOfBoundary(s,next_line,named_last);
        }
        s.sel_current = named_before >= 0 ? named_before : named_last >= 0 ? named_last : any_before >= 0 ? any_before : next_line;
      }
      if (!s.sel_script.empty() && !g_db.ok) s.sel_frames.note = "no instruction database";
      else if (!s.sel_script.empty()) {  // its frames, and the one playing
        // (the box file: from the cache; looked for once per move and fighter, and again after a new fight, so a failed
        // lookup isn't repeated on every sprite)
        const Col* col = nullptr;
        const uint8_t* q = gameBoxes(reinterpret_cast<const uint8_t*>(e->hitboxes));
        for (const Col& c : g_cols) if (q >= c.base && q < c.base + c.size) col = &c;
        char who[40];
        snprintf(who, sizeof(who), "|%p", static_cast<const void*>(e));
        const std::string tried = s.selected + who;
        if (!col && q && g_col_tried[i] != tried) { g_col_tried[i] = tried; col = colOf(e); }
        s.sel_frames = buildFrames(s.sel_script, col);
        if (col && s.object < 0 && s.sel_kind == kMove)
          s.sel_frames.bodySamples = col->bodySamples;
        if (s.sel_current >= 0) {
          const CellView* at = nullptr;
          for (const CellView& c : s.sel_frames.cells) if (c.line == s.sel_current) at = &c;
          if (!at) for (const CellView& c : s.sel_frames.cells) if (c.line < s.sel_current && (!at || c.line > at->line)) at = &c;
          if (at) s.sel_frames.now = at->first + (std::min)((std::max)(static_cast<int>(e->sprite_duration), 0), at->dur - 1);
        }
      }
      // Use the same position as the white cursor on the move strip.
      // Also track a selected object script when the panel shows its owner.
      {
        std::lock_guard<std::mutex> lk(frame_pause::guard);
        auto& r=frame_pause::request;
        if(r.player()==i) {
          if(!r.matches(i,s) || g_side_shown.load()!=i || pose_guide::active()>=0 || !sel.start) r.clear();
          else {
            std::vector<frame_pause::Instance> live;
            auto observe=[&](asw_entity* actor) {
              if(!actor) return;
              auto* base=reinterpret_cast<const uint8_t*>(actor->first_script_cmd);
              if(!base || (base!=sel.start && !liveBlockOf(un.chr,un.state,base))) return;
              int frame=-1;
              if(actor==e) frame=s.sel_frames.now;
              else {
                const auto pc=reinterpret_cast<uintptr_t>(actor->next_script_cmd);
                const auto begin=reinterpret_cast<uintptr_t>(base);
                if(pc>=begin && pc-begin<=s.sel_code.size()) {
                  const char* name=actor->get_sprite_name();
                  const std::string sprite(name,strnlen(name,32));
                  for(const auto& cell:s.sel_frames.cells) {
                    if(cell.line<0 || size_t(cell.line)>=s.sel_script.size()) continue;
                    const auto offset=s.sel_script[cell.line].offset;
                    if(offset>=0 && size_t(offset)<pc-begin && cell.sprite==sprite)
                      frame=cell.first+std::clamp(int(actor->sprite_duration),0,cell.dur-1);
                  }
                }
              }
              live.push_back({actor,actor->action_time,frame});
            };
            if(s.sel_kind==kMove) observe(fe);
            else if(engine && fe && s.sel_kind==kObjState) {
              for(int j=0;j<(std::min)(engine->entity_count,107);++j) {
                auto* o=engine->entities[j];
                if(o && !o->is_player && o->parent_ply==fe) observe(o);
              }
            }
            auto& timeline=Timeline::instance();
            const int target=r.frame();
            auto result=r.tick(i,s,live,timeline.isPaused());
            if(result==frame_pause::Request::Resume) timeline.setPaused(false);
            if(result==frame_pause::Request::Pause) {
              timeline.setPaused(true);
              COMBO_LOG("script & boxes: frame pause P"+std::to_string(i+1)+" "+s.selected+" F"+std::to_string(target+1));
            }
          }
        }
      }
    }
    auto& hold=frozenCell[i];
    auto& clock=Timeline::instance();
    if(pose_guide::active()==i && s.present && s.object<0 && clock.isPaused() &&
       (s.selected==s.state || (restoring && s.selected.empty())) &&
       !clock.canAdvanceFrame() && e==ents[i] && e->first_script_cmd && e->next_script_cmd && !s.sprite.empty()) {
      int elapsed=int(e->sprite_duration);
      if(s.sel_frames.now>=0) {
        hold={};
        for(const auto& cell:s.sel_frames.cells)if(cell.sprite==s.sprite && cell.first<=s.sel_frames.now && s.sel_frames.now<cell.first+cell.dur){
          hold={e,e->first_script_cmd,e->next_script_cmd,s.move_owner,s.state,s.sprite,s.sel_frames.now,cell.first,cell.dur,elapsed};
          break;
        }
      } else if(hold.actor==e && hold.first==e->first_script_cmd && hold.next==e->next_script_cmd &&
                hold.elapsed==elapsed && hold.owner==s.move_owner && hold.state==s.state && hold.sprite==s.sprite) {
        for(const auto& cell:s.sel_frames.cells)if(cell.sprite==hold.sprite && cell.first==hold.start && cell.dur==hold.dur){
          s.sel_frames.now=hold.frame;
          break;
        }
        // A transient selection or decode gap must not lose the only
        // verified actor and timing while its script pointer is frozen.
        if(s.sel_frames.now<0 && !restoring)hold={};
      } else hold={};
    } else hold={};
    if(pose_guide::active()==i){
      pose_guide::refreshCamera(i);
      if(!still.capture || (still.clip.keys.empty() && (!still.machine || still.machine->preview.active<0)))
        pose_guide::observe(i,s);
      if(restoring){
        auto readAt=copyOff(s.move_owner,s.selected)?0:g_sel_cache[i].read;
        previewReady=pose_guide::restoreReady(i,s,readAt);
      }
    }
  }
  {  // Box edits asked for by the UI, then the boxes as they are now
    std::vector<Req> reqs;
    { std::lock_guard<std::mutex> lk(g_req_m); reqs.swap(g_reqs); }
    for (const Req& r : reqs) {
      if (r.t == Req::Undo || r.t == Req::Redo || r.t == Req::Goto) {
        const int at_was = g_hist_at;
        histRecord();
        histStart();
        if (r.t == Req::Goto && g_hist_at != at_was) continue;
        histGo(r.t == Req::Undo ? g_hist_at - 1 : r.t == Req::Redo ? g_hist_at + 1 : r.index, ents, v);
        g_code_gen++;
        g_smsg.clear();
        g_sclear = false;
        continue;
      }
      const std::string status_was = v.status;
      handle(r, shown, v);
      if (r.t == Req::Set) histMark("Box changed: " + r.sprite, "b|" + r.sprite + "|" + std::to_string(r.index));
      else if (r.t == Req::Add) histMark("Box added: " + r.sprite);
      else if (r.t == Req::Remove) histMark("Box removed: " + r.sprite);
      else if (r.t == Req::Kind) histMark("Box type changed: " + r.sprite);
      else if (r.t == Req::Reset) histMark("Box reset: " + r.sprite);
      else if (r.t == Req::Copy) histMark(v.status != status_was && v.status.rfind("Copied", 0) == 0 ? v.status : "Box copied: " + r.sprite, r.join ? "b|" + r.sprite + "|" + std::to_string(r.index) : std::string());
      else if (r.t == Req::ResetSprite) histMark("Boxes reset: " + r.sprite);
      else histMark("All boxes reset");
    }
    for (int i = 0; i < 2; i++) {
      SideView& s = v.side[i];
      if (!s.present) continue;
      for (size_t j = 0; j < s.boxes.size(); j++) {
        BoxView& b = s.boxes[j];
        const hitbox& h = shown[i]->hitboxes[j];
        b.x = h.x; b.y = h.y; b.w = h.w; b.h = h.h;
        auto it = g_edits.find(Key{s.chr, s.sprite, static_cast<int>(j)});
        if (it == g_edits.end() || sameBox(it->second->now, it->second->orig)) continue;
        const BoxView& o = it->second->orig;
        b.edited = true;
        b.ox = o.x; b.oy = o.y; b.ow = o.w; b.oh = o.h;
      }
      s.move_key = moveKeyOf(s);
      s.move_boxes = !s.move_key.empty() && g_shapes.count(ShapeKey{s.chr, moveShapeName(s.sprite, s.move_key)}) != 0;
      s.shaped = s.move_boxes || g_shapes.count(ShapeKey{s.chr, s.sprite}) != 0;
      s.can_shape = orig_ReadBoxes != nullptr;
    }
    for (const auto& kv : g_shapes)
      v.edits.push_back({kv.first.first, shapeSprite(kv.first), isMoveShape(kv.first) ? "its own boxes in " + objName(shapeState(kv.first)) : std::string("boxes added, removed or retyped"), shapeState(kv.first)});
    v.new_units.clear();
    for (const auto& kv : g_new_units) {
      const auto note = g_live_note.find(kv.first);
      v.new_units.push_back(kv.first.first + " " + kv.first.second + " (" + kv.second.stem + ".bbs): " + (isShared(kv.first.second) ? std::string("for the pak only") : note == g_live_note.end() ? std::string("being added") : note->second));
    }
    for (const auto& kv : g_edits) {
      if (sameBox(kv.second->now, kv.second->orig)) continue;
      if (v.edits.empty() || v.edits.back().chr != kv.first.chr || v.edits.back().sprite != kv.first.sprite) v.edits.push_back({kv.first.chr, kv.first.sprite, ""});
      v.edits.back().boxes += (v.edits.back().boxes.empty() ? "" : ", ") + kv.second->label;
    }
    v.keep = g_keep;
  }
  {  // Save / load, asked for by the UI
    std::string save, load;
    {
      std::lock_guard<std::mutex> lk(g_io_m);
      save.swap(g_io_save);
      load.swap(g_io_load);
      if (GetTickCount64() - g_io_when > 1500) { save.clear(); load.clear(); }
    }
    if (!save.empty()) v.status = ioSave(save);
    if (!load.empty()) { v.status = ioLoad(load, ents); histMark("Loaded edits: " + load); g_code_gen++; }
    if (g_sclear) { v.status.clear(); g_sclear = false; }
    if (!g_smsg.empty()) { v.status = g_smsg; g_smsg.clear(); }  // (a script request's result)
    histRecord();
    projectTick(ents,v.status);
    v.can_undo = g_hist_at > 0;
    v.can_redo = g_hist_at + 1 < static_cast<int>(g_hist.size());
    v.history_at = g_hist_at;
    for (const HistStep& h : g_hist) v.history.push_back(h.text);
  }
  if (const int side = g_export_pak.exchange(-1); side >= 0) v.status = exportScriptPak(side, ents);
  // Exports, asked for by the UI
  for (int which = 0; which < 2; which++) {
    const int side = (which ? g_export_boxes : g_export_state).exchange(-1);
    if (side < 0 || side > 1 || !v.side[side].present) continue;
    const SideView& s = v.side[side];
    if (which == 0) {
      std::string state_name;
      { std::lock_guard<std::mutex> lk(g_export_m); state_name.swap(g_export_name[side]); }
      if(state_name==kWholeCommon){
        std::string text;
        auto readUnit=[&](bool routine,const std::string& n){
          auto start=moveStart(side,"CMN",std::string(routine?kSharedPrefix:kObjectPrefix)+n);
          return start?unitBytes(start):ops::Bytes{};
        };
        auto err=ops::commonText(ctx(),v.shared_objects,v.shared_routines,readUnit,text);
        if(!err.empty()){v.status=err;continue;}
        auto file=g_dir/"CMN"/"CMNEF_whole.bbs";
        std::error_code ec;std::filesystem::create_directories(file.parent_path(),ec);
        std::string kept;
        if(ec || !keepOld(file,text,kept)){
          v.status="Could not prepare CMN/CMNEF_whole.bbs. Nothing overwritten.";continue;
        }
        writeFile(file,text,v.status);
        if(v.status.rfind("Saved",0)==0)
          v.status="Saved StriveLabs_scripts/CMN/CMNEF_whole.bbs ("+std::to_string(v.shared_objects.size())+
            " states, "+std::to_string(v.shared_routines.size())+" routines)."+
            (kept.empty()?std::string{}:" Previous file kept as "+kept+".");
        COMBO_LOG("CMNEF export: "+v.status);continue;
      }
      if (state_name == kWholeFighter || state_name == kWholeObjects) {
        const bool objects = state_name == kWholeObjects;
        const std::string fchr = sideChr(ents[side]);
        std::vector<std::string> keys;
        if (objects) {
          for (const std::string& n : s.obj_states) keys.push_back(kObjectPrefix + n);
          for (const std::string& n : s.obj_routines) keys.push_back(kObjectPrefix + n);
        } else {
          keys = s.states;
          keys.insert(keys.end(), s.routines.begin(), s.routines.end());
        }
        if (keys.empty()) { v.status = objects ? (s.obj_note.empty() ? std::string(kEfWait) : s.obj_note) : std::string("No script to export."); continue; }
        std::string text;
        int done = 0, missed = 0;
        std::string first_missed;
        for (const std::string& key : keys) {
          const URef eu = unitOf(fchr, key);
          if (g_new_units.count({eu.chr, eu.state}) && !gameHas(eu.chr, eu.state)) continue;
          const uint8_t* start = moveStart(side, eu.chr, eu.state);
          const std::vector<uint8_t> code = start ? unitBytes(start) : std::vector<uint8_t>();
          if (code.empty()) { missed++; if (first_missed.empty()) first_missed = objName(key); continue; }
          text += ops::textOf(ctx(), code);
          if (!text.empty() && text.back() != '\n') text += '\n';
          done++;
        }
        int fresh = 0;
        for (const auto& [nk, nu] : g_new_units) {
          if (nk.first != fchr || isObj(nk.second) != objects || isShared(nk.second)) continue;
          text += ops::textOf(ctx(), nu.code);
          if (!text.empty() && text.back() != '\n') text += '\n';
          fresh++;
        }
        if (!done) { v.status = "No script to export."; continue; }
        const std::filesystem::path dir = objects ? g_dir / fchr / "objects" : g_dir / fchr;
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const std::filesystem::path bbs = dir / (fchr + (objects ? "_objects_whole.bbs" : "_whole.bbs"));
        std::string kept;
        if (!keepOld(bbs, text, kept)) {
          v.status = "Couldn't keep a copy of the old " + bbs.filename().string() + ", so it wasn't written over: nothing exported.";
          COMBO_LOG("script & boxes: " + v.status);
          continue;
        }
        writeFile(bbs, text, v.status);
        if (v.status.rfind("Saved", 0) == 0) {
          v.status += ": " + std::to_string(done) + " moves and routines" + (fresh ? ", " + std::to_string(fresh) + " new" : std::string()) +
                      (missed ? ", " + std::to_string(missed) + " couldn't be read (" + first_missed + ")" : std::string()) +
                      (kept.empty() ? std::string() : " (the old file is kept as " + kept + ")");
          COMBO_LOG("script & boxes: " + v.status);
        }
        continue;
      }
      if (state_name.empty()) state_name = s.selected;
      if (state_name.empty()) { v.status = "Nothing is picked: click a move in the list once, then Save as text."; continue; }
      const bool opened = state_name == s.selected;
      const std::string fchr = sideChr(ents[side]);
      const URef eu = unitOf(fchr, state_name);
      const uint8_t* start = moveStart(side, eu.chr, eu.state);
      const std::vector<uint8_t> code = start ? unitBytes(start) : std::vector<uint8_t>();
      if (code.empty()) { v.status = "No script to export for " + state_name + "."; continue; }
      const std::string text = ops::textOf(ctx(), code);
      const std::filesystem::path dir = isShared(state_name) ? g_dir / "CMN" : isObj(eu.state) ? g_dir / eu.chr / "objects" : g_dir / fchr;
      const std::string file_name = isShared(state_name) ? sharedName(state_name) : objName(eu.state);
      const std::filesystem::path bbs = dir / ((file_name.empty() ? std::string("state") : file_name) + ".bbs");
      std::string kept;
      if (!keepOld(bbs, text, kept)) {
        v.status = "Couldn't keep a copy of the old " + bbs.filename().string() + ", so it wasn't written over: nothing exported.";
        COMBO_LOG("script & boxes: " + v.status);
        continue;
      }
      writeFile(bbs, text, v.status);
      if (!kept.empty() && v.status.rfind("Saved", 0) == 0) v.status += " (the old file is kept as " + kept + ")";
      if (opened && !s.sel_frames.cells.empty()) {  // (and the opened move's frames, as the strip shows them)
        std::string st;
        writeFile(dir / (file_name + "_frames.txt"), framesText(s.sel_frames, state_name), st);
        if (st.rfind("Saved", 0) != 0) v.status = st;  // (a failed frames file shows)
      }
    } else {
      std::string j = "{\n  \"entries\": [\n    {\n      \"name\": " + jsonStr(s.sprite) + ",\n      \"names\": [" + jsonStr(s.sprite) + "],\n      \"box_groups\": [";
      bool first_group = true;
      for (int k = 0; k < 19; k++) {
        std::string boxes;
        for (const BoxView& b : s.boxes)
          if (b.kind == k)
            boxes += std::string(boxes.empty() ? "" : ",") + "\n            { \"kind\": " + std::to_string(k) + ", \"x_offset\": " + num(b.x) + ", \"y_offset\": " + num(b.y) +
                     ", \"width\": " + num(b.w) + ", \"height\": " + num(b.h) + " }";
        if (boxes.empty()) continue;
        j += std::string(first_group ? "" : ",") + "\n        {\n          \"group_index\": " + std::to_string(k) + ",\n          \"boxes\": [" + boxes + "\n          ]\n        }";
        first_group = false;
      }
      j += "\n      ]\n    }\n  ]\n}\n";
      writeFile(g_dir / s.chr / ("COL_" + s.sprite + ".json"), j, v.status);
    }
  }
  {
    static std::string was;
    std::string note = g_no_room ? kNoRoomNote : "";
    if (nearGoing()) note += std::string(note.empty() ? "" : " ") + "Looking for memory near the script: changes waiting for it go on once it is found.";
    if (!g_old_script_note.empty()) note += (note.empty() ? "" : " ") + g_old_script_note;
    for (const auto& [k, sw] : g_swaps) {
      if (!isObj(k.second) || !sw.at.empty() || sw.no.empty() || sw.no == kNoRoomNote || !inFight(k.first, ents)) continue;
      const std::string what = objName(k.second) + (sw.folder.rfind("file:", 0) == 0 ? " (" + sw.folder.substr(5) + ".bbs)" : std::string());
      const auto ef = g_ef.find(k.first);
      note += std::string(note.empty() ? "" : " ") + (ef == g_ef.end() || ef->second.files.empty()
                                                         ? what + ": " + kEfWait
                                                         : what + " isn't on: " + sw.no);
    }
    if (!was.empty() && v.status.rfind(was, 0) == 0) v.status.erase(0, (std::min)(v.status.size(), was.size() + 1));
    if (!note.empty() && v.status.rfind(note, 0) != 0) v.status = v.status.empty() ? note : note + " " + v.status;
    was = note;
  }
  driveBorrowed(v,ents);
  // A history request may have arrived after this view was constructed.
  if(pose_guide::restorePending())previewReady=false;
  if(previewReady)driveStill(v,ents);else clearStill();
  // An applied pose can still be held on its original paused frame.
  // Keep that body preview alive when arming the weapon for playback.
  if(!weaponReplay.drive(v,ents)){
    if(previewReady)driveGrip(v,ents);else grip.reset();
  }
  g_view.publish(std::move(nextView), &g_open);
}
}  // namespace box_editor
