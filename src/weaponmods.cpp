// No Spread: the weapon's stats block is [[def + 0x28] + 0x68] (def from the item-definition lookup at RVA 0x0081790);
// +0x24 is how far each bullet strays (AccuracySpread) and +0x50 how wide the crosshair circle grows while firing
// (RecoilAccuracyMax). Both go to 0. +0x68 must stay: at 0 the circle sits at its widest.
// No Recoil: the climb is the camera following your ped's recoil state. As the camera finds it (RVA 0x17B2C40): the
// ped's entity id at +0x9C to its object (RVA 0x4F3A1D0), whose +0x1410 goes to RVA 0x50975B0; [that + 0xBB0] holds
bool g_noSpread = false, g_noRecoil = false;
double g_nextAccuracy = 0;
std::map<uintptr_t, std::array<float, 8>> g_recoilKept;  // range box -> its +0x10..+0x2C
constexpr uintptr_t kWeaponDefFn = 0x0081790, kRecoilOwnerFn = 0x50975B0, kEntityFn = 0x4F3A1D0, kRangeBoxVtbl = 0x63E5680;

#if defined(_WIN32) && defined(_MSC_VER)
bool memRead(uintptr_t a, void* out, size_t n) {
    __try { memcpy(out, reinterpret_cast<const void*>(a), n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool memWrite(uintptr_t a, const void* in, size_t n) {
    __try { memcpy(reinterpret_cast<void*>(a), in, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
uintptr_t weaponDef(uint32_t h) {
    const uintptr_t b = gameBase();
    if (!b) return 0;
    __try { return reinterpret_cast<uintptr_t (*)(uint32_t)>(b + kWeaponDefFn)(h); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
uintptr_t recoilOwner(uintptr_t ped) {
    const uintptr_t b = gameBase();
    if (!b || ped < 0x10000) return 0;
    uint32_t id = 0;  // as the camera does (0x17B2C40): the ped's entity id at +0x9C to the object that holds its weapon state
    if (!memRead(ped + 0x9C, &id, 4) || (id & 0x3E0000) != 0x60000) return 0;
    __try {
        const uintptr_t obj = reinterpret_cast<uintptr_t (*)(uint32_t)>(b + kEntityFn)(id);
        return obj < 0x10000 ? 0 : reinterpret_cast<uintptr_t (*)(uintptr_t, uint32_t)>(b + kRecoilOwnerFn)(obj + 0x1410, 0);
bool memRead(uintptr_t, void*, size_t) { return false; }
bool memWrite(uintptr_t, const void*, size_t) { return false; }
uintptr_t gameBase() { return 0; }
uintptr_t weaponDef(uint32_t) { return 0; }
uintptr_t recoilOwner(uintptr_t) { return 0; }
    uintptr_t def = weaponDef(w), data = 0, stats = 0;
    if (def < 0x10000 || !memRead(def + 0x28, &data, 8) || data < 0x10000 || !memRead(data + 0x68, &stats, 8) || stats < 0x10000) return 0;
    return stats;
void spreadOff(uint32_t w) {
    const uintptr_t s = statsOf(w);
    uintptr_t entries = 0;
    uint16_t n = 0;
    if (pattern < 0x10000 || !memRead(pattern + 0x30, &entries, 8) || entries < 0x10000 || !memRead(pattern + 0x38, &n, 2)) return;
    for (uint16_t i = 0; i < n && i < 16; ++i) {
        uintptr_t list = 0;
        uint16_t m = 0;
        if (!memRead(entries + i * 0x18 + 8, &list, 8) || list < 0x10000 || !memRead(entries + i * 0x18 + 0x10, &m, 2)) continue;
        for (uint16_t j = 0; j < m && j < 16; ++j) {
            uintptr_t box = 0, vt = 0;
            if (!memRead(list + j * 8, &box, 8) || box < 0x10000 || g_recoilKept.count(box)) continue;
            if (!memRead(box, &vt, 8) || vt != base + kRangeBoxVtbl) continue;  // only the range boxes this was found on
            std::array<float, 8> was{};
            if (!memRead(box + 0x10, was.data(), sizeof was)) continue;
            const std::array<float, 8> zero{};
            if (memWrite(box + 0x10, zero.data(), sizeof zero)) g_recoilKept[box] = was;
    const uintptr_t base = gameBase();
    const uintptr_t owner = recoilOwner(uintptr_t(metaped::pedObject(p)));
    uintptr_t holder = 0;
    uint32_t count = 0;
    if (!base || owner < 0x10000 || !memRead(owner + 0xBB0, &holder, 8) || holder < 0x10000 || !memRead(holder + 0x28, &count, 4)) return;
    for (uint32_t k = 0; k < count && k < 8; ++k) {
        uintptr_t state = 0, pattern = 0;
        if (memRead(holder + 0x10 + k * 8, &state, 8) && state > 0x10000 && memRead(state, &pattern, 8)) patternOff(base, pattern);
    }
}
void spreadBack() {
    g_spreadKept.clear();
}
void recoilBack() {
    for (auto& [box, was] : g_recoilKept) memWrite(box + 0x10, was.data(), sizeof was);
    g_recoilKept.clear();
    if (!g_noRecoil && !g_recoilKept.empty()) recoilBack();
    if ((!tuned() && !g_noRecoil) || now < g_nextAccuracy) return;
    g_nextAccuracy = now + 0.25;
    if (g_noRecoil) recoilOff(p);
}
}
    });
}
}
}
