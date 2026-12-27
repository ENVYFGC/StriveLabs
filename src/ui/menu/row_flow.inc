// A row is measured once before scrolling, with the actual ImGui fonts.
// Use the same wrap width for measurement, drawing and hit targets, including
// long recording filenames with no spaces and UTF-8 names from the game.
float wrap_height(ImFont* font, const char* value, float width) {
  if (!value || !*value) return 0;
  return font->CalcTextSizeA(font->FontSize, FLT_MAX, std::max(1.f,width), value).y;
}
void wrap_text(ImDrawList* dl, ImFont* font, ImVec2 at, ImU32 ink, const char* value, float width) {
  if (value && *value) dl->AddText(font, font->FontSize, at, ink, value, nullptr, std::max(1.f,width));
}
std::string reset_label(const MenuRowView& r) {
  if (r.layout_reset) return r.confirming ? "Reset all windows?" : "All window positions";
  if (r.confirming) return "Reset " + r.label + "?";
  if (!r.choice) return "Using defaults";
  return std::to_string(r.choice) + (r.choice == 1 ? " change" : " changes") + " in this section";
}
const std::string& arrow_value(const MenuRowView& r) {
  if (r.kind == MenuRowView::Kind::Choice && r.choice >= 0 && r.choice < static_cast<int>(r.choices.size()))
    return r.choices[r.choice];
  return r.value;
}
struct RowFlow {
  float h = ROW_H*S, section = 0;
  float label_h = 0, label_w = 0, value_h = 0, control_h = CHIP_H*S;
  float width = 0, key_width = 0, pad_width = 0;
  bool below = false, chips = false;
};
RowFlow measure_row(const MenuRowView& r, float available, const MenuView* view, float pick = 0.f) {
  using K = MenuRowView::Kind;
  RowFlow m;
  const float room = std::max(available, 60*S);
  const float gap = 10*S;
  const char* name = r.label.c_str();
  if (!r.section.empty())
    m.section = std::max(28*S, wrap_height(f_small,upper(r.section).c_str(),room) + 10*S);
  if (r.kind == K::Result) {
    m.label_w = room - 16*S;
    m.label_h = wrap_height(f_bold,name,m.label_w);
    m.value_h = wrap_height(f_small,r.value.c_str(),m.label_w);
    m.h = std::max((tight ? 42 : 45)*S, m.label_h + m.value_h + 11*S);
    return m;
  }
  if (r.kind == K::Fold) {
    m.label_w = std::max(40*S,room - 22*S - text_w(f_small,r.value));
    m.label_h = r.id ? wrap_height(f_bold,name,m.label_w) : wrap_height(f_small,upper(r.label).c_str(),m.label_w);
    m.h = std::max((tight ? 29 : 33)*S, m.label_h + 10*S);
    return m;
  }
  if (r.kind == K::Legend && view) {
    m.h = draw_bar_legend(nullptr,0,room,0,FLT_MAX,*view,false) + 14*S;
    return m;
  }
  if (r.kind == K::Reset) {
    const float actions = r.confirming ? text_w(f_small,"Reset")+text_w(f_small,"Cancel")+52*S :
      r.layout_reset || r.choice ? text_w(f_small,"Reset...")+28*S : 0.f;
    m.label_w = std::max(24*S,room-actions);
    m.label_h = wrap_height(f_small,reset_label(r).c_str(),m.label_w);
    m.h = std::max(m.h,m.label_h+10*S);
    if (r.confirming) {
      m.value_h = wrap_height(f_small,r.value.c_str(),room);
      m.h += m.value_h + 5*S;
    }
    return m;
  }
  if (r.caution) {
    m.h = wrap_height(f_small,name,room) + 14*S;
    return m;
  }
  const float label_w = std::max(text_w(f_body,r.label),text_w(f_bold,r.label));
  const float free = room-label_w-gap;
  if (*r.disabled) {
    m.width = std::min(room,text_w(f_small,r.disabled)+S);
    m.value_h = wrap_height(f_small,r.disabled,m.width);
    m.control_h = std::max(m.control_h,m.value_h);
  } else if (r.kind == K::Bind) {
    const auto& pad = r.choices.empty() ? std::string("none") : r.choices.front();
    const float left = text_w(f_small,"Key")+21*S, right = text_w(f_small,"Pad")+21*S;
    m.key_width = std::max(87*S, left + text_w(f_small,r.value) + 2*S);
    m.pad_width = std::max(103*S, right + text_w(f_small,pad) + 2*S);
    // Keep both buttons still while the prompt changes as a chord is held.
    m.width = r.capturing ? 117*S + std::max({text_w(f_small,"Press pad..."),text_w(f_small,"Press key..."),text_w(f_small,"Release")})
                          : m.key_width + m.pad_width + 5*S;
    m.below = room < 375*S || free < m.width;
    if (m.below && !r.capturing) {
      // Split the available width evenly when possible, otherwise give a
      // long chord extra space before wrapping either device onto two lines.
      const float both = room-5*S;
      const float required = m.key_width+m.pad_width;
      if (required <= both) m.key_width = std::clamp(both*.5f,m.key_width,std::max(m.key_width,both-m.pad_width));
      else m.key_width = std::clamp(both*m.key_width/required,both*.34f,both*.66f);
      m.pad_width = both-m.key_width;
      m.value_h = std::max(wrap_height(f_small,r.value.c_str(),m.key_width-left),
                           wrap_height(f_small,pad.c_str(),m.pad_width-right));
      m.control_h = std::max(m.control_h,m.value_h+8*S);
      m.width = room;
    }
  } else if (r.kind==K::Preset && view && !view->key_presets.names.empty()) {
    const auto& presets = view->key_presets;
    const auto& title = presets.names[presets.active];
    if (presets.blocked) m.width = text_w(f_small,"Presets unavailable");
    else {
      const float want = text_w(f_small,title)+30*S;
      const float base = std::clamp(free-60*S,75*S,196*S);
      m.width = std::min(room,60*S+std::max(base,want));
      m.value_h = wrap_height(f_small,title.c_str(),m.width-90*S);
      m.control_h = std::max(24*S,m.value_h+10*S);
    }
  } else if (r.kind==K::Theme) {
    const float want = std::ceil(text_w(f_small,r.value)) + 120*S;
    m.width = std::min(room,std::max(want,234*S));
    m.value_h = wrap_height(f_small,r.value.c_str(),std::max(1.f,m.width-116*S));
    m.control_h = std::max(24*S,m.value_h+8*S);
  } else if (r.kind==K::Action || r.kind==K::Open) {
    // Word wrapping can break exactly at a measured glyph boundary. Leave
    // room for fractional glyph advances so a short action stays on one line.
    m.width = std::min(room,std::ceil(text_w(f_small,r.value))+22*S+2.f);
    m.value_h = wrap_height(f_small,r.value.c_str(),m.width-22*S);
    m.control_h = std::max(m.control_h,m.value_h+8*S);
  } else if (r.kind==K::Field) m.width = std::min(room,std::max(pick,96*S)+2*CHIP_H*S+8*S);
  else if (r.kind==K::Number && r.integer) {
    const float pad = (2*CHIP_H+8)*S;
    m.width = std::min(room, std::max(144*S, text_w(f_small,"10000")+pad+18*S));
    m.value_h = f_small->FontSize;
    m.control_h = std::max(m.control_h, m.value_h+8*S);
  }
  else if (r.kind==K::Number && r.ranged && r.hi>r.lo && r.step>0) {
    m.width = std::min(230*S,std::max(room*.52f, std::min(room,148*S)));
  } else if (r.kind==K::Choice && is_toggle(r)) m.width = 36*S;
  else if (r.kind==K::Choice || r.kind==K::Number) {
    if (r.kind==K::Choice && !r.arrows && r.choices.size()<=6 && !r.choices.empty()) {
      float chips = 0;
      for (const auto& item : r.choices) chips += text_w(f_small,item)+19*S;
      if (!r.value.empty()) chips += text_w(f_small,r.value)+10*S;
      if (chips<=free || (chips<=room && !r.value.empty())) { m.chips=true; m.width=chips; }
    }
    if (!m.chips) {
      const auto& value = arrow_value(r);
      const float pad = (2*CHIP_H+8)*S;
      const float want = text_w(f_small,value)+pad;
      const float aligned = std::max(96*S,pick)+pad;
      m.width = std::min(room,std::max(want,std::min(aligned,std::max(free,110*S))));
      m.value_h = wrap_height(f_small,value.c_str(),m.width-pad);
      m.control_h = std::max(m.control_h,m.value_h+6*S);
    }
  }
  m.below |= m.width>0 && m.width>free;
  m.label_w = m.below || m.width<=0 ? room : std::max(1.f,room-m.width-gap);
  m.label_h = std::max(wrap_height(f_body,name,m.label_w),wrap_height(f_bold,name,m.label_w));
  if (m.below) m.h = m.label_h + m.control_h + 16*S;
  else m.h = std::max({m.h, m.label_h+10*S, m.control_h+6*S});
  return m;
}
// Keep the footer stable while the pointer travels across the rows. Allocate
// space for this page's longest hint, including the current status message.
struct FooterFlow {
  float help = 0, status = 0;
  float height() const { return help + status + (status ? 20 : 14)*S; }
};
FooterFlow measure_footer(const MenuView& v, float width, float height) {
  const float line = f_small->FontSize;
  FooterFlow f;
  f.status = std::min(3*line,wrap_height(f_small,v.status.c_str(),width));
  f.help = std::max(3*line,wrap_height(f_small,v.page_tip,width));
  for (const auto& row : v.rows)
    if (*row.help()) f.help = std::max(f.help,wrap_height(f_small,row.help(),width));
  f.help = std::min(f.help,std::max(3*line,height*.45f-f.status-20*S));
  return f;
}
void draw_note(ImDrawList* dl, const char* id, const char* message, ImVec2 pos, float w, float h, ImU32 ink) {
  if (!message || !*message || h <= 0 || w <= 0) return;
  const bool more = wrap_height(f_small,message,w) > h+.1f;
  const float wrap = more ? std::max(1.f,w-9*S) : w;
  const float content = wrap_height(f_small,message,wrap);
  const ImVec2 end(pos.x+w,pos.y+h);
  float offset = 0.f;
  if (more) {
    auto* store = ImGui::GetStateStorage();
    const ImGuiID scroll_id = ImGui::GetID(id);
    const ImGuiID last_id = scroll_id ^ 0xb40512f6u;
    const int key = static_cast<int>(ImHashData(message,strlen(message)));
    if (store->GetInt(last_id)==key) offset = store->GetFloat(scroll_id);
    if (ImGui::IsMouseHoveringRect(pos,end) && over_window()) offset -= ImGui::GetIO().MouseWheel*f_small->FontSize;
    offset = std::clamp(offset,0.f,std::max(0.f,content-h));
    store->SetInt(last_id,key);
    store->SetFloat(scroll_id,offset);
    draw_scrollbar(dl,end.x,pos.y,end.y,content,offset);
  }
  dl->PushClipRect({pos.x,pos.y-1},{end.x,end.y+1},true);
  wrap_text(dl,f_small,{pos.x,pos.y-offset},ink,message,wrap);
  dl->PopClipRect();
}
