// ---- the index -----------------------------------------------------------------------------------------------------
void buildIndex() {
    const auto t0 = std::chrono::steady_clock::now();
    g_index.clear();
    g_chains.assign(1, {});
    g_paths.assign(1, std::string());
    g_lowPaths.assign(1, std::string());
    const int pages = ui::menuCount();
    std::vector<char> seen(size_t(pages), 0);
    struct Q { int page, chain; bool setup; };
    std::vector<Q> queue{{0, 0, false}};
    seen[0] = 1;
    int walked = 0;
    for (size_t qi = 0; qi < queue.size() && int(g_index.size()) < kMaxEntries; ++qi) {
        const Q q = queue[qi];
        ui::Menu& m = ui::get(q.page);
        if (m.copies) continue;  // Favorites, Search All: copies of other pages' rows
        if (m.rebuild) {
            if (q.setup) continue;  // its rows depend on what a link set up: not searched (its link is)
            ui::rebuildMenu(q.page);  // as when you open it
        }
        ++walked;
        const size_t n = m.items.size();
        for (size_t i = 0; i < n; ++i) {
            const ui::Item& it = ui::get(q.page).items[i];  // read again each time: nothing below rebuilds this page
            if (it.label.empty() || it.key.empty()) continue;
            if (it.type == ui::Type::Link && it.target == g_menu) continue;  // Search All itself
            Entry e;
            e.page = q.page;
            e.chain = q.chain;
            e.key = it.key;
            e.label = it.label;
            e.lowLabel = lower(it.label);
            e.lowKey = lower(it.key);
            e.lowDesc = lower(it.desc);
            e.type = it.type;
            e.live = !q.setup;
            g_index.push_back(std::move(e));
            if (it.type != ui::Type::Link || it.target < 0 || it.target >= pages || seen[size_t(it.target)]) continue;
            const bool setup = q.setup || bool(it.fn);
            if (setup && ui::get(it.target).rebuild) continue;  // a category's page: what it shows depends on the link
            seen[size_t(it.target)] = 1;
            std::vector<std::string> chain = g_chains[size_t(q.chain)];
            chain.push_back(it.key);
            g_chains.push_back(std::move(chain));
            const std::string& up = g_paths[size_t(q.chain)];
            g_paths.push_back(up.empty() ? it.label : up + " > " + it.label);
            g_lowPaths.push_back(lower(g_paths.back()));
            queue.push_back({it.target, int(g_chains.size()) - 1, setup});
        }
    }
    g_indexedAt = util::now();
    g_indexedPages = walked;
    g_indexedMenus = pages;
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    util::log("search: %d rows on %d pages indexed in %.1f ms", int(g_index.size()), walked, ms);
}
bool indexStale() {
    return g_indexedAt < 0 || util::now() - g_indexedAt > kIndexAge || g_indexedMenus != ui::menuCount();
}

// How well an entry matches every word (0: not every word is in it). The name first, the English name, the pages on
// the way, then (words of three letters or more) the description.
int score(const Entry& e, const std::vector<std::string>& ws, const std::string& whole) {
    int total = 0;
    const std::string& path = g_lowPaths[size_t(e.chain)];
    for (const std::string& w : ws) {
        int s = 0;
        const size_t at = e.lowLabel.find(w);
        if (at == 0) s = 100;
        else if (at != std::string::npos && !std::isalnum(static_cast<unsigned char>(e.lowLabel[at - 1]))) s = 80;
        else if (at != std::string::npos) s = 45;
        else if (e.lowKey.find(w) != std::string::npos) s = e.lowKey.rfind(w, 0) == 0 ? 40 : 30;
        else if (path.find(w) != std::string::npos) s = 35;  // it's on that page: "repair vehicle" is Vehicle's Instant Repair
        else if (w.size() >= 3 && e.lowDesc.find(w) != std::string::npos) s = 3;  // only mentioned: a weak sign
        if (!s) return 0;
        total += s;
    }
    if (e.lowLabel == whole || e.lowKey == whole) total += 160;
    else if (e.lowLabel.rfind(whole, 0) == 0 || e.lowKey.rfind(whole, 0) == 0) total += 60;
    if (e.type == ui::Type::Link) total += 3;
    if (e.type == ui::Type::Info) total -= 20;
    if (!e.live) total -= 4;
    return std::max(total, 1);
}

ui::RowRef refOf(const Entry& e) {
    ui::RowRef r;
    r.chain = g_chains[size_t(e.chain)];
    r.page = ui::pageName(e.page);
    r.key = e.key;
    return r;
}
