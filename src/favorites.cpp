// The favorite rows that are switches (live, on their pages now) turned on or off at once, through their own change code.
int setAllSwitches(bool on) {
    int changed = 0;
    for (const Fav& f : g_favs) {
        int at = -1;
        bool live = false;
        const int page = ui::findRef(f.ref, &at, &live);
        if (page < 0 || at < 0 || !live) continue;
        ui::Item& it = ui::get(page).items[size_t(at)];
        if (it.type != ui::Type::Toggle || !it.b || it.badge == ui::Badge::NA) continue;
        if (it.badge == ui::Badge::Exp && !ui::settings.experimental) continue;
        if (*it.b == on) continue;
        *it.b = on;
        if (it.fn) it.fn();
        ++changed;
    }
    return changed;
}
int switchCount() {
    int n = 0;
    for (const Fav& f : g_favs) {
        int at = -1;
        bool live = false;
        const int page = ui::findRef(f.ref, &at, &live);
        n += page >= 0 && at >= 0 && live && ui::get(page).items[size_t(at)].type == ui::Type::Toggle;
    }
    return n;
}
