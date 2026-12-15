    uint64_t model = 0;
    float sx = 0, sy = 0, distance = 0, radius = 0;
};
struct Shot {
    uint32_t weapon = 0;
    int hpBefore = 0, damage = 0;
std::vector<Candidate> g_candidates;
void clearTracking() {
    g_candidates.clear();
        for (const Candidate& c : g_candidates)
            if (c.ped == p) return;
    const int next = hp > s.damage ? hp - s.damage : 0;
void drawRing(float aspect) {
    constexpr float kTau = 6.2831853f;
    const float radius = float(g_fov) * 0.01f;
    const float size = std::max(ui::PY(1.5f), 0.0018f);
    const int segments = std::clamp(int(kTau * radius / (3.f * size)), 32, 96);
    const uint32_t colour = g_lock.ped.valid() ? 0x91DDC695u : 0xE1E8EF68u;
    float x = radius, y = 0;
    for (int i = 0; i < segments; ++i) {
        dot(0.5f + x / aspect, 0.5f + y, size / aspect, size, colour);
void drawLock(float aspect) {
    const float half = std::max(ui::PY(4.f), 0.0045f), side = half * 2.f;
    const float stroke = std::max(ui::PY(1.f), 0.0012f);
        const float end = 1.f - half * 1.5f / g_lock.radius;
        for (int i = 1; i <= 12; ++i) {
            const float t = end * float(i) / 13.f;
            dot(0.5f + (x - 0.5f) * t, 0.5f + (y - 0.5f) * t, stroke / aspect, stroke, 0x91DDC678u);
        }
    }
    const uint32_t colour = 0x91DDC6E8u;
    const float left = x - half / aspect, top = y - half;
    ui::rect(left, top, side / aspect, stroke, colour);
    ui::rect(left, top + side - stroke, side / aspect, stroke, colour);
    ui::rect(left, top + stroke, stroke / aspect, side - 2.f * stroke, colour);
    ui::rect(left + (side - stroke) / aspect, top + stroke, stroke / aspect, side - 2.f * stroke, colour);
}  // namespace

int buildMenu() {
    const int id = ui::create("Aim Assist");
        .list("Mode", &g_mode, {"Off", "Silent Aim (Bullet)", "Silent Aim (Direct Hit)"},
        .list("Target Filter", &g_filter, {"Hostile Only", "Hostile, Police & Gangs", "All Living Peds"},
            if (!g_lock.ped.valid()) return i18n::tr("None");
            const std::string name = peds::nameOf(g_lock.model);
void tick(double now) {
    if (g_mode == kOff) return;
    if (now >= g_nextScan) {
void draw() {
    const float aspect = ui::winAspect();
    if (g_showFov) drawRing(aspect);
    clearTracking();
}

}
