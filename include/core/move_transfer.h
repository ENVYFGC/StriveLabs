#pragma once
#include "box_editor.h"

namespace box_editor::transfer {
using ops::Bytes;
struct Phase {
  int frames = 0;
  std::vector<size_t> offsets;
};
struct Move {
  std::string fighter, state;
  int version = -1;
  Bytes code;
  Phase phase[3];
  std::string timingError;
  int damage = -1, level = -1;
  size_t damageAt = 0, levelAt = 0;
  bool valid() const { return !fighter.empty() && !state.empty() && code.size() >= 40; }
};
inline Move capture(const SideView& s) {
  Move m;
  const auto& b = s.sel_code;
  if (s.sel_kind || s.selected.empty() || s.selected.size() >= 32 || b.size() < 40 || b.size() > (1u<<20) ||
      ops::rd(b.data()) != 0 || ops::rd(b.data()+b.size()-4) != 1 ||
      std::memcmp(b.data()+4,s.selected.c_str(),s.selected.size()+1) ||
      s.sel_script.empty() || s.sel_script.back().op != 1 || s.sel_script.back().offset != int(b.size()-4)) return m;
  m.fighter = s.move_owner;
  m.version = s.move_version;
  m.state = s.selected;
  m.code = b;
  const auto& f = s.sel_frames;
  if (!f.linear || f.multi || f.active <= 0 || f.startup < 1 || f.recovery < 0)
    m.timingError = "Timing needs one measured attack with a fixed duration.";
  std::set<int> seen;
  for (const auto& cell : f.cells) {
    if (!m.timingError.empty()) break;
    if (cell.phase == 4) continue;
    if (cell.held || cell.phase < 0 || cell.phase > 3 || cell.phase == 2 || cell.line < 0 ||
        size_t(cell.line) >= s.sel_script.size() || !seen.insert(cell.line).second) {
      m.timingError = "Held, repeated or interrupted phases cannot be retimed."; break;
    }
    const auto& row = s.sel_script[size_t(cell.line)];
    if (row.op != 2 || row.offset < 36 || size_t(row.offset)+40 > b.size() || cell.dur < 1 ||
        cell.dur >= 1000 || ops::rd(b.data()+row.offset) != 2 || ops::rd(b.data()+row.offset+36) != cell.dur) {
      m.timingError = "The frame strip has changed. Reopen the move."; break;
    }
    auto& p = m.phase[cell.phase == 3 ? 2 : cell.phase];
    p.frames += cell.dur;
    p.offsets.push_back(size_t(row.offset));
  }
  if (m.timingError.empty() && (m.phase[0].frames+1 != f.startup || m.phase[1].frames != f.active || m.phase[2].frames != f.recovery))
    m.timingError = "The frame strip has gaps or branches.";
  int damageRows = 0;
  for (const auto& row : s.sel_script) if (row.name == "damage") {
    ++damageRows;
    if (row.argv.size() != 1 || row.offset < 36) continue;
    const auto& a = row.argv.front();
    if (!a.editable || !(a.kind == 0 || (a.kind == 1 && a.tag == 0)) || a.value < 0 ||
        (a.field != 4 && a.field != 8) || size_t(row.offset)+a.field+4 > b.size()) continue;
    m.damageAt = size_t(row.offset)+a.field;
    if (ops::rd(b.data()+m.damageAt) == a.value) m.damage = a.value;
  }
  if (damageRows != 1) m.damage = -1;
  if (f.levels.size()==1 && f.levels[0].event.empty()) {
    const int line = f.levels[0].line;
    if (line >= 0 && size_t(line) < s.sel_script.size()) {
      const auto& row = s.sel_script[size_t(line)];
      if ((row.op==17 || row.op==75) && row.offset>=36 && size_t(row.offset)+36<=b.size() &&
          f.levels[0].level>=0 && f.levels[0].level<=4 && row.call=="cmn_AtkLv"+std::to_string(f.levels[0].level) &&
          !std::memcmp(b.data()+row.offset+4,row.call.c_str(),11)) {
        m.levelAt = size_t(row.offset)+13;
        m.level = f.levels[0].level;
      }
    }
  }
  return m;
}
enum Field { Startup=1, Active=2, Recovery=4, Damage=8, Level=16, Entire=32 };
struct Plan {
  std::string fighter, source, state;
  int version = -1;
  Bytes before, after;
  int mask = 0;
};
inline bool fits(const Phase& from, const Phase& to) {
  return !to.offsets.empty() && from.frames >= int(to.offsets.size()) && from.frames <= int(to.offsets.size())*999;
}
inline int options(const Move& from,const Move& to) {
  if (!from.valid() || !to.valid() || (from.fighter == to.fighter && from.state == to.state && from.code == to.code)) return 0;
  int bits=0;
  if (from.fighter == to.fighter && from.version >= 0 && from.version == to.version &&
      (from.code.size()!=to.code.size() || !std::equal(from.code.begin()+36,from.code.end(),to.code.begin()+36))) bits|=Entire;
  if (from.timingError.empty() && to.timingError.empty())
    for (int n=0;n<3;n++) if (from.phase[n].frames != to.phase[n].frames && fits(from.phase[n],to.phase[n])) bits|=1<<n;
  if (from.damage >= 0 && to.damage >= 0 && from.damage != to.damage) bits|=Damage;
  if (from.level >= 0 && to.level >= 0 && from.level != to.level) bits|=Level;
  return bits;
}
// Scale each phase independently. Keep each recipient pose for at least
// one frame and distribute rounding across the whole phase.
inline Plan make(const Move& from,const Move& to,int mask) {
  if (!mask || (mask & ~options(from,to)) || ((mask & Entire) && mask!=Entire)) return {};
  Plan p{to.fighter,from.fighter+" / "+from.state,to.state,to.version,to.code,to.code,mask};
  if (mask==Entire) {
    p.after.resize(36);
    p.after.insert(p.after.end(),from.code.begin()+36,from.code.end());
    return p;
  }
  for(int n=0;n<3;n++) if (mask & (1<<n)) {
    const auto& phase=to.phase[n];
    int left=from.phase[n].frames, weight=phase.frames, remaining=int(phase.offsets.size());
    for (auto off : phase.offsets) {
      const int old=ops::rd(to.code.data()+off+36);
      --remaining;
      const int scaled=int((int64_t(old)*left+weight/2)/weight);
      const int frames=std::clamp(scaled,(std::max)(1,left-remaining*999),(std::min)(999,left-remaining));
      std::memcpy(p.after.data()+off+36,&frames,4);
      weight-=old; left-=frames;
    }
    if (left) return {};
  }
  if(mask & Damage) std::memcpy(p.after.data()+to.damageAt,&from.damage,4);
  if(mask & Level) p.after[to.levelAt]=uint8_t('0'+from.level);
  return p;
}
void apply(int side, Plan p);
} // namespace box_editor::transfer
