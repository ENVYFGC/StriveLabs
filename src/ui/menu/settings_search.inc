// Build the index once, from the complete settings catalog. Looking up a
// control never executes it or scans a recordings directory.
struct SearchEntry {
  unsigned id;
  std::string label, path, term, words, location;
  bool binding = false;
};

std::string searchText(std::string_view source) {
  std::string out;
  for (unsigned char c : source) {
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 128) out += static_cast<char>(c);
    else if (!out.empty() && out.back() != ' ') out += ' ';
  }
  if (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

const std::vector<SearchEntry>& searchIndex() {
  static const auto index = [] {
    std::vector<SearchEntry> result;
    for (const auto& root : ROOT_PAGES) {
      const std::string page = clean(root.label);
      const auto& defs = catalog(root.page);
      std::string extra;
      if (root.page == MenuPage::FrameBar) extra = "framebar";
      if (root.page == MenuPage::Recordings) extra = "dummy files capture stream load slots profiles import export mix tree mixtree mixup eddienput drills";
      if (root.page == MenuPage::ComboTrials) extra = "practice watch demo try";
      if (root.page == MenuPage::ComboSearch) extra = "combo maker download";
      result.push_back({pageId(root.page), page, "Open page", searchText(page), searchText(page + " " + extra), searchText(page)});
      std::string path = page;
      for (const auto& d : defs) {
        if (d.action == Action::Notice || d.action == Action::ResetSection || d.action == Action::Legend) continue;
        if (d.wall_damage && !d.wall_mode) continue;  // search the mode, even when the numeric field is hidden
      const std::string name = clean(d.label);
        const bool group = d.action == Action::Group;
        if (group) path = page + "  /  " + name;
        std::string words = name + " " + path + " " + d.keywords;
        if (d.setting) words += " " + d.setting->id_;
        if (d.number) words += " " + d.number->id_;
        if (d.capture >= 0) words += " binding keybind shortcut hotkey keyboard controller pad";
        if (root.page == MenuPage::FrameBar) words += " framebar";
        const auto& location = group ? page : path;
        result.push_back({d.id, name, location, searchText(name), searchText(words), searchText(location + " " + name), d.capture >= 0});
      }
    }
    return result;
  }();
  return index;
}

struct SettingsSearch {
  std::string query;
  std::vector<const SearchEntry*> hits;
  int cursor = 0;
  unsigned epoch = 0, reveal = 0;

  bool active() const { return !query.empty(); }
  void clear() { query.clear(); hits.clear(); cursor = 0; ++epoch; }
  void find(const std::string& input) {
    if (input == query) return;
    query = input;
    cursor = 0;
    hits.clear();
    const std::string phrase = searchText(input);
    if (phrase.empty()) return;
    std::vector<std::string> tokens;
    std::istringstream ss(phrase);
    for (std::string t; ss >> t; ) tokens.push_back(t);
    for (const auto& item : searchIndex()) {
      if (std::all_of(tokens.begin(), tokens.end(), [&](const auto& t) { return item.words.find(t) != std::string::npos; }))
        hits.push_back(&item);
    }
    auto rank = [&](const SearchEntry* e) {
      // Prefer visible names and paths before aliases. "Damage window
      // position" should not select the meters' "Under damage" option.
      if (e->term == phrase) return 0;
      if (e->term.starts_with(phrase)) return 1;
      if (e->term.find(phrase) != std::string::npos) return 2;
      if (e->location.ends_with(phrase)) return 3;
      if (std::all_of(tokens.begin(), tokens.end(), [&](const auto& t) { return e->location.find(t) != std::string::npos; }))
        return 4;
      return 5;
    };
    // "Show timeline" opens the setting. "Show timeline hotkey" opens
    // its control. Keep exact action names ahead of weaker keyword matches.
    std::stable_sort(hits.begin(), hits.end(), [&](auto* a, auto* b) {
      return std::pair{rank(a), a->binding} < std::pair{rank(b), b->binding};
    });
  }
  void step(int direction) {
    if (!hits.empty()) cursor = (cursor + (direction > 0 ? 1 : -1) + static_cast<int>(hits.size())) % static_cast<int>(hits.size());
  }
  unsigned selection() const { return hits.empty() ? 0u : hits[cursor]->id; }
  bool contains(unsigned id) const {
    return std::any_of(hits.begin(), hits.end(), [id](const auto* e) { return e->id == id; });
  }
  void present(MenuView& v) const {
    v.search_epoch = epoch;
    v.reveal_epoch = reveal;
    v.capturing_key = binds::capturing >= 0;
    if (!active()) return;
    v.searching = true;
    v.poppable = v.nav_focus = v.back_focus = v.bar_legend = false;
    v.title = hits.empty() ? "No matches" : std::to_string(hits.size()) + (hits.size() == 1 ? " result" : " results");
    v.cursor = hits.empty() ? -1 : cursor;
    v.nav = -1;
    v.status.clear();
    v.page_tip = hits.empty() ? "Try a shorter search, such as opacity, input or camera." :
      "Choose a result to jump to it. Up and Down select, Enter opens, Esc clears.";
    v.rows.clear();
    for (const auto* e : hits) {
      MenuRowView r;
      r.kind = MenuRowView::Kind::Result;
      r.id = e->id;
      r.label = e->binding ? "Bind " + e->label : e->label;
      r.value = e->path;
      v.rows.push_back(std::move(r));
    }
  }
};
SettingsSearch settings_search;
