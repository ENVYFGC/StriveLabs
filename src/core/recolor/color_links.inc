// Local, named relationships. Binding a group edits only its membership file.
// Apply uses the editor's own pending changes, per-slot save and undo paths.
static void storeLinkBook(const Target& t, const Req& q) {
  if (slotOf(t) != q.text || !q.links || !linksFor(t)) return;
  const auto dest = linkPath(t);
  auto temp = dest;
  temp += ".new";
  std::error_code ec;
  std::filesystem::create_directories(dest.parent_path(), ec);
  std::ofstream out(temp, std::ios::trunc);
  writeLinks(out, *q.links);
  out.close();
  if (!out.fail() && !ec) std::filesystem::rename(temp, dest, ec);
  if (ec || out.fail()) { g_status = "Could not save links. The previous set is still active."; return; }
  link_cache[q.text] = q.links;
  g_status = "Links saved for this slot.";
}
static void refreshLinked(const Target& shown, const std::string& key) {
  if (key == keyOf(shown)) return;
  const auto slot = slotOf(shown);
  ++g_slot_gen[slot];
  g_refresh_wait.insert(slot);
  if (std::find(g_auto_paused.begin(), g_auto_paused.end(), key) == g_auto_paused.end()) g_auto_paused.push_back(key);
  for (Target& t : g_targets) {
    if (keyOf(t) != key) continue;
    if (!anyEdit(g_edits[key]) && !hasPaint(t)) show(t, Shown{});
    if (g_vecs_for != partKey(t)) {
      const auto& saved = g_vec_saved[partKey(t)];
      for (auto& row : vecsOf(t)) {
        if (isNumber(row.param) || isPicture(row.param)) continue;
        const auto it = saved.find(row.label);
        for (size_t i = 0; i < row.mids.size(); ++i) {
          const auto& p = row.paramOf(i);
          if (it != saved.end()) {
            if (!g_vec_orig.count({row.mids[i],p})) getVector(row.mids[i], wide(p).c_str(), g_vec_orig[{row.mids[i],p}].data());
            vecSet(row.mids[i], p, it->second.data());
          } else if (g_vec_orig.count({row.mids[i],p})) vecRestore(row.mids[i], p);
        }
      }
    }
  }
}
static void changeLink(const Target& t, const Req& q) {
  const auto slot = slotOf(t);
  const auto book = linksFor(t);
  if (!book || q.text.rfind(slot + "\t", 0) != 0) return;
  const auto it = book->find(q.text.substr(slot.size()+1));
  if (it == book->end() || it->second.empty()) return;
  std::map<std::string, Target> parts;
  std::map<std::string, std::vector<VecGroup>> materials;
  std::map<std::string, std::map<std::string,std::array<float,4>>> changes;
  std::map<std::string, std::map<int,uint32_t>> regions;
  fx_search::Colors effects;
  for (const auto& m : it->second) {
    auto color = fx_search::readRGB(q.f);
    if (q.f[3]) for (float& c : color) c *= m.value;
    if (m.type == 'E') { effects[m.key] = color; continue; }
    const int index = targetIndex(m.part);
    if (index < 0) { g_status = "Linked part missing. Check the group."; return; }
    auto part = g_targets[static_cast<size_t>(index)];
    part.look_p = m.part != partKey(part);
    if (m.part != keyOf(part) || slotOf(part) != slot || (part.look_p && !part.powered)) return;
    if (!g_edits_loaded.count(m.part)) { g_status = "Open " + kindOf(part) + " once before using this link."; return; }
    parts[m.part] = part;
    if (m.type == 'R') {
      const auto mp = g_maps.find(mapKey(part));
      if (mp == g_maps.end() || m.stamp != mapStamp(part) + "|" + minorsLine(*mp->second) + "|" + blobsLine(*mp->second) || m.region < 0 || m.region >= mp->second->regions) {
        g_status = "Region map changed. Rebind the affected colors."; return;
      }
      auto channel = [](float x) { return static_cast<uint32_t>(std::lround(std::clamp(x,0.f,1.f)*255)); };
      regions[m.part][m.region] = channel(color[0]) << 16 | channel(color[1]) << 8 | channel(color[2]);
    } else {
      if (!materials.count(m.part)) materials[m.part] = g_vecs_for == partKey(part) ? g_vecs : vecsOf(part);
      auto& rows = materials.at(m.part);
      auto row = std::find_if(rows.begin(), rows.end(), [&](const VecGroup& g) { return g.label == m.key.second; });
      if (row == rows.end() || isNumber(row->param) || isPicture(row->param)) { g_status = "A linked material is unavailable."; return; }
      const float scale = vecScale(*row);
      changes[m.part][row->label] = {color[0]*scale,color[1]*scale,color[2]*scale,row->cur[3]};
    }
  }
  // Check the effect side before touching any region or material.
  g_snap_kind = -1;
  if (!effects.empty()) {
    Req batch{kSwatches, -1, g_cap_gen};
    batch.text = slot;
    auto keys = std::make_shared<fx_search::Swatches>();
    for (const auto& row : effects) keys->insert(row.first);
    batch.swatches = keys;
    batch.tones = std::make_shared<const fx_search::Colors>(std::move(effects));
    if (!editSwatches(t, batch)) { g_status = "Load the linked effects first. No colors changed."; return; }
  } else pushUndo(t, kLinks, -1);
  auto& snap = g_undo[slot].back();
  for (const auto& [key, part] : parts) if (key != keyOf(t)) {
    auto before = snapOf(part);
    before.fx = snap.fx;
    before.cap = snap.cap;
    snap.linked.push_back(std::move(before));
  }
  g_snap_kind = -1;
  for (const auto& [key, part] : parts) {
    if (regions.count(key)) {
      auto& ed = g_edits[key];
      ed.resize(static_cast<size_t>(g_maps.at(mapKey(part))->regions));
      for (const auto& [r, lit] : regions[key]) {
        auto& e = ed[static_cast<size_t>(r)];
        e.has_lit = true; e.lit = lit;
        if (!e.has_shadow) e.derive = true;
      }
      if (key == keyOf(t)) { g_dirty = true; g_last_change = Clock::now() - std::chrono::seconds(1); }
      markUnsaved(part);
    }
    if (changes.count(key)) {
      for (const auto& [label, color] : changes[key]) {
        g_vec_saved[partKey(part)][label] = color;
        if (g_vecs_for == partKey(part)) for (auto& g : g_vecs) if (g.label == label) {
          std::copy_n(color.data(),4,g.cur); g.edited = true;
          for (size_t i = 0; i < g.mids.size(); ++i) vecSet(g.mids[i],g.paramOf(i),g.cur);
        }
      }
      markUnsavedVecs(part);
    }
    refreshLinked(t, key);
  }
  g_status = "Applied " + it->first + " to " + std::to_string(it->second.size()) + " linked colors.";
}
