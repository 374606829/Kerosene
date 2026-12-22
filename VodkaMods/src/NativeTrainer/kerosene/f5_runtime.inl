// Included by menu.cpp. Only Native owns the F5 home and the local navigation stack.
// Kerosene executes its own feature callbacks on the ViceHook script fibers.
namespace community {
std::atomic<uint64_t> heartbeat{}, requestUntil{};
std::atomic<unsigned> flags{};
std::atomic_bool back{}, nativeOpen{};
bool wasOpen{};
std::string unavailable = "社区运行时正在启动，请稍后重试。";

void load() {
    const auto root = dir.parent_path() / "LeonidaF5";
    std::error_code ec;
    if (!fs::is_regular_file(root / "Kerosene.asi", ec) ||
        !fs::is_regular_file(root / "ViceHook.dll", ec) ||
        !fs::is_regular_file(root / "Kerosene/locales/zh-CN.ini", ec)) {
        unavailable = "缺少社区运行时或中文目录，请安装完整的 LeonidaF5。";
    } else if (auto loaded = GetModuleHandleW(L"ViceHook.dll")) {
        wchar_t path[32768]{};
        GetModuleFileNameW(loaded, path, 32768);
        if (fs::equivalent(path, root / "ViceHook.dll", ec)) return;
        unavailable = "已有其他 ViceHook 在运行，未重复加载。";
    } else if (LoadLibraryExW((root / "ViceHook.dll").c_str(), nullptr,
                             LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        // The hook and its script threads stay loaded for the game lifetime.
        if(host && host->log) host->log(VICTORY_MOD_LOG_INFO, "Native F5: loaded LeonidaF5/ViceHook.dll");
        return;
    } else {
        unavailable = "社区运行时加载失败，系统错误 " + std::to_string(GetLastError());
    }
    if (host && host->log) host->log(VICTORY_MOD_LOG_WARNING, unavailable.c_str());
}
bool live(uint64_t now) {
    const auto stamp = heartbeat.load();
    return stamp && (stamp >= now || now - stamp < 3500);
}
void enter() {
    const auto now = GetTickCount64();
    if (!live(now)) {
        status(heartbeat.load() ? "社区运行时未响应，请查看 LeonidaF5/ViceHook.log。" : unavailable);
        return;
    }
    requestUntil = now + 2500;
}
unsigned poll(unsigned state) {
    flags = state;
    if (state & 2u) back = true;
    const auto now = GetTickCount64();
    heartbeat = now;
    const auto deadline = requestUntil.exchange(0);
    return (deadline > now ? 1u : 0u) | (nativeOpen.load() ? 2u : 0u);
}
bool frame(const victory_mod_frame* f, bool focused, uint64_t now) {
    const auto state = flags.load();
    const bool shown = live(now) && (state & 1u);
    if (shown) {
        open = editing = false;
        wasOpen = true;
        nativeOpen = false;
        inputCaptured = focused;
        if (focus) focus(inputCaptured ? 1 : 0);
        if (drawStory) drawStory(f, f->width*.4f, 0.f);
        return true;
    }
    if (wasOpen || back.load()) {
        wasOpen = false;
        open = back.exchange(false);
        editing = false;
        captureUntil = now + 180;
        nativeOpen = open;
        // The Back / F5 edge that dismissed the community page must not close or reopen Native.
        inputCaptured = focused;
        if (focus) focus(inputCaptured ? 1 : 0);
        return true;
    }
    if (const auto pending = requestUntil.load(); pending && pending <= now) {
        requestUntil = 0;
        status("打开社区功能超时，请检查 LeonidaF5/ViceHook.log。");
    }
    return false;
}
}
