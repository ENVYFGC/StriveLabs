// Comparison writes only to live rendering objects. The edit maps, undo,
// recovery, and save routines continue to see the current working version.
namespace {
struct CompareRequest {
  int source = 0, scope = 0;
  std::string key;
  Clock::time_point until{};
  fx_search::Swatch hover;
} compare_request; // protected by g_m
struct Comparison {
  CompareRequest want;
  Snap data;
  std::future<Pngs> job;
  Shown temporary;
  bool showing = false, unavailable = false;
  uint32_t generation = 0;
  int worn = 0;
} comparison;

using SavedRGB = std::map<std::string, std::array<float, 3>>;
SavedRGB comparisonFile(const std::filesystem::path& path) {
  SavedRGB values;
  std::ifstream in(path);
  for (std::string line; std::getline(in, line);) {
    const size_t tab = line.rfind('\t');
    if (tab == std::string::npos) continue;
    std::istringstream stream(line.substr(tab+1));
    std::array<float,3> c;
    if (stream >> c[0] >> c[1] >> c[2]) values[line.substr(0, tab)] = c;
  }
  return values;
}
void compareEffects(const Snap* data) {
  const auto& caps = data ? data->cap : g_cap_saved;
  const auto& fx = data ? data->fx : g_fx_saved[g_fx_for];
  const auto& want = comparison.want;
  for (auto& f : fxList()) {
    if (want.source == 4 && want.hover.first != f.label) continue;
    if (!data) { fxApply(f); continue; }
    FxColor sample = f;
    auto found = fx.find(f.label);
    sample.edited = found != fx.end();
    if (sample.edited) std::copy_n(found->second.data(), 3, sample.rgb);
    sample.per.clear();
    const std::string prefix = f.label + "@";
    for (auto p = fx.lower_bound(prefix); p != fx.end() && p->first.rfind(prefix, 0) == 0; ++p)
      sample.per[p->first.substr(prefix.size())] = p->second;
    fxApply(sample);
  }
  for (auto& c : g_cap) {
    if (want.source == 4) break;
    const std::string key = c.path + "\t" + std::to_string(c.index);
    if (!c.edited && !comparison.data.cap.count(key)) continue;
    if (!data) { capApply(c); continue; }
    CapColor sample = c;
    auto found = caps.find(key);
    sample.edited = found != caps.end();
    if (sample.edited) std::copy_n(found->second.data(), 3, sample.rgb);
    capApply(sample);
  }
  std::set<std::string> seen;
  for (const auto& m : g_matc) {
    const auto key = m.path + "\t@" + m.param;
    if (want.source == 4 && (!want.hover.first.empty() || want.hover.second != key)) continue;
    if ((!m.edited && !comparison.data.cap.count(key)) || !m.mic.alive() || !seen.insert(key).second) continue;
    const auto it = caps.find(key);
    if (data) {
      if (it == caps.end()) g_material_preview[key] = std::nullopt;
      else g_material_preview[key] = it->second;
    }
    matSet(m.mic.obj, m.param, m.orig, it == caps.end() ? nullptr : it->second.data());
  }
}
void compareMaterials(const Target& t, const Snap* data) {
  if (g_vecs_for != partKey(t)) return;
  const auto& vec = data ? data->vec : g_vec_saved[partKey(t)];
  for (auto& g : g_vecs) {
    if (isPicture(g.param) || isNumber(g.param)) continue;
    if (comparison.want.source == 4 && comparison.want.hover.second != g.label) continue;
    if (!g.edited && !comparison.data.vec.count(g.label)) continue;
    auto value = vec.find(g.label);
    for (size_t k = 0; k < g.mids.size(); ++k) {
      if (value != vec.end()) vecSet(g.mids[k], g.paramOf(k), value->second.data());
      else vecRestore(g.mids[k], g.paramOf(k));
    }
  }
}
void stopComparison() {
  auto& c = comparison;
  if (!c.want.source) return;
  g_material_preview.clear();
  Target* t = target();
  if (c.showing && t && c.want.key == keyOf(*t) && asw_engine::get() == g_fight) {
    if (c.want.scope == 1) show(*t, edited(*t));
    if (c.want.scope == 2) compareMaterials(*t, nullptr);
    if (c.want.scope == 3 && g_cap_slot == slotOf(*t) && g_fx_for == g_cap_slot) compareEffects(nullptr);
  }
  if (c.job.valid()) g_png_orphans.push_back(std::move(c.job));
  for (const auto& owner : g_preview_textures) fxPicDrop(owner);
  g_preview_textures.clear();
  unroot(c.temporary);
  c = {};
}
bool compareReady(const CompareRequest& r, const Target* t) {
  return r.source && g_open && t && !g_outside && asw_engine::get() == g_fight && g_worn &&
         r.key == keyOf(*t) && g_worn_key == r.key && !g_probe.on && !g_pick_scanning && !g_mapping &&
         !g_scan_on && !g_export && !g_bake && !g_confirm_close && r.until > Clock::now();
}
void checkComparison() {
  auto& c = comparison;
  if (!c.want.source) return;
  bool stop;
  {
    std::lock_guard<std::mutex> lock(g_m);
    stop = !g_reqs.empty() || compare_request.source != c.want.source || compare_request.scope != c.want.scope ||
           compare_request.key != c.want.key || compare_request.hover != c.want.hover;
    c.want.until = compare_request.until;
  }
  if (stop || !compareReady(c.want, target()) || c.worn != g_worn_serial || c.generation != g_cap_gen) stopComparison();
}
void drawComparison() {
  Target* t = target();
  CompareRequest request;
  { std::lock_guard<std::mutex> lock(g_m); request = compare_request; }
  auto& c = comparison;
  if (!compareReady(request, t)) { stopComparison(); return; }
  if (c.showing || c.unavailable) return;
  if (!c.want.source) {
    if (request.scope == 3 && (slotOf(*t) != g_cap_slot || g_fx_for != g_cap_slot)) return;
    if (request.scope == 1 && (g_dirty || g_tex_job.valid() || g_encoding != 0)) return;
    Snap data;
    PaintBytes paint;
    if (request.source == 4) {
      const auto& [label, key] = request.hover;
      auto marker = [](const float* rgb) { return rgb[1] > .6f ? fx_search::RGB{1,0,1} : fx_search::RGB{0,1,0}; };
      if (request.scope == 2) {
        auto it = std::find_if(g_vecs.begin(), g_vecs.end(), [&](const VecGroup& g) { return g.label == key; });
        if (it == g_vecs.end() || isPicture(it->param) || isNumber(it->param)) return;
        auto rgb = marker(it->cur);
        float scale = vecScale(*it);
        data.vec[key] = {rgb[0]*scale,rgb[1]*scale,rgb[2]*scale,it->cur[3]};
      } else if (label.empty()) {
        const auto it = std::find_if(g_matc.begin(), g_matc.end(), [&](const MatColor& m) { return m.path + "\t@" + m.param == key; });
        if (it == g_matc.end() || !it->mic.alive()) return;
        data.cap[key] = marker(it->rgb);
      } else {
        const auto& list = fxList();
        const auto f = std::find_if(list.begin(), list.end(), [&](const FxColor& row) { return row.label == label; });
        if (f == list.end()) return;
        data.fx = g_fx_saved[g_fx_for];
        data.fx[key.empty() ? label : label + "@" + key] = marker(f->per.count(key) ? f->per.at(key).data() : f->rgb);
      }
    } else if (request.source == 2) {
      if (request.scope == 3) {
        data.cap = comparisonFile(capFile(g_cap_slot));
        data.fx = comparisonFile(fxFile(t->chr, t->color));
      } else {
        loadEdits(*t, data.ed, static_cast<int>(g_worn->lit.size()), false, {}, false, &data.vec);
        if (request.scope == 1) {
          const auto bytes = readBytes(paintFile(*t));
          if (!bytes.empty()) paint = std::make_shared<const std::vector<uint8_t>>(bytes);
        }
      }
    } else if (request.source == 3) {
      const auto& history = g_undo[slotOf(*t)];
      const Snap* previous = nullptr;
      auto different = [&](const Snap& before) {
        if (before.paint || before.fix) return false;
        if (request.scope == 3) return before.has_cap && (before.cap != g_cap_saved || before.fx != g_fx_saved[g_fx_for]);
        if (before.key != request.key) return false;
        if (request.scope == 2) return before.vec != g_vec_saved[partKey(*t)];
        const auto& current = g_edits[request.key];
        for (size_t i = 0; i < g_worn->lit.size(); ++i)
          if (pairOf(static_cast<int>(i), current) != pairOf(static_cast<int>(i), before.ed)) return true;
        return false;
      };
      for (auto it = history.rbegin(); it != history.rend() && !previous; ++it) {
        if (different(*it)) previous = &*it;
        else for (const auto& part : it->linked) if (different(part)) { previous = &part; break; }
      }
      if (!previous) {
        c.want = request; c.generation = g_cap_gen; c.worn = g_worn_serial; c.unavailable = true;
        if (g_status != "No previous color edit here.") { g_status = "No previous color edit here."; g_view_dirty = true; }
        return;
      }
      data = *previous;
      if (request.scope == 1) paint = paintBytes(*t);
    }
    c.want = request;
    c.generation = g_cap_gen;
    c.worn = g_worn_serial;
    c.data = std::move(data);
    g_blinks_left = 0;
    if (request.scope == 3) { c.showing = true; compareEffects(&c.data); return; }
    if (request.scope == 2) { c.showing = true; compareMaterials(*t, &c.data); return; }
    if (anyEdit(c.data.ed) || paint) {
      c.job = startEncode(g_worn, c.data.ed, g_follow, paint);
      if (!c.job.valid()) { stopComparison(); return; }
    }
  }
  if (c.job.valid()) {
    if (c.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    Pngs colors = c.job.get();
    if (!ctxOf(*t) || !importPngs(ctxOf(*t), colors, c.temporary)) { stopComparison(); return; }
  }
  c.showing = true;
  show(*t, c.temporary);
}
}
void compareColors(int source, int scope, const std::string& key, const fx_search::Swatch& hover) {
  std::lock_guard<std::mutex> lock(g_m);
  compare_request = {source,scope,key, Clock::now() + std::chrono::milliseconds(280),hover};
}
