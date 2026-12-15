// Kerosene - Remove All Ammo and Refill All Ammo through the game's own ammo records (Weapons > Ammo).
// On 1.0.2.1 the ammo natives can't be trusted: _REMOVE_ALL_PED_AMMO and SET_PED_AMMO_BY_TYPE 0 did nothing, and
//   ammo record   rec-0xC magazine size, rec-4 rounds in the magazine, rec+0 the TOTAL (magazine + spare: the HUD shows
//                 magazine / total - magazine). Total = magazine gave "25 / 0", both 0 gave "0 / 0".
#include "kerosene.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <vector>

namespace ammo {
constexpr uint64_t kPlayerRva = 0x0AB56E38;  // the local player's entity (wallet.cpp kInfoRva)
constexpr uint64_t kImageSize = 0x0B06D000;
constexpr uint64_t kStride = 0x11D0;          // pool object to pool object
constexpr uint64_t kHashOff = 0xE90, kCountOff = 0x1198, kRecPtrOff = 0x11A8, kOwnerOff = 0x11C8;  // in a pool object
constexpr uint64_t kOwnerEntityOff = 0x70, kRecFromPtr = 0x10;
constexpr int kMaxMisses = 64;                // slots without an object in a row before the walk stops
#if defined(_WIN32) && defined(_MSC_VER)
constexpr uintptr_t kScanFrom = 0x10000, kScanTo = 0x10000000000ull;  // the pool was at ~10 GB; heaps beyond 1 TB are skipped
constexpr size_t kChunk = 0x10000;
// ---- memory access: guarded in the game (no C++ objects in these functions: SEH rules), plain in the simulator ------
#if defined(_WIN32) && defined(_MSC_VER)
bool peek(uintptr_t src, void* dst, size_t n) {
    __try {
        memcpy(dst, reinterpret_cast<const void*>(src), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool swap32(uintptr_t at, uint32_t want, uint32_t put) {
    __try {
        return uint32_t(InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(at), LONG(put), LONG(want))) == want;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// The first 16-byte-aligned qword equal to a or b in [p, p + len): its offset, -1 none, -2 the memory faulted.
        const uint64_t* d = reinterpret_cast<const uint64_t*>(p);
        for (size_t i = 0; i < len / 8; i += 2)
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
    return -1;
}
bool region(uintptr_t at, uintptr_t* end, bool* search) {
    MEMORY_BASIC_INFORMATION mi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(at), &mi, sizeof mi)) return false;
    *end = reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize;
    *search = mi.State == MEM_COMMIT && mi.Type != MEM_IMAGE && (mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) &&
              !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS));
    return *end > at;
template <class T> bool read(uintptr_t at, T* out) { return at >= kScanFrom && peek(at, out, sizeof(T)); }

uintptr_t g_base = 0;
bool g_busy = false;
bool supported(bool loud) {
    if (getGameVersion() != KEROSENE_GAME_BUILD) {
        if (loud) util::notify("Remove All Ammo: needs game build 1.0.2.1");
        return false;
    uint64_t first = 0;  // the pistol class's first function must be in the game image
    if (!g_base || !read(g_base + kPoolClasses[0], &first) || first < g_base || first >= g_base + kImageSize) {
        if (loud) util::notify("Remove All Ammo: the game's weapon data can't be read");
        g_base = 0;
        return false;
    }
    return true;
bool isSlot(uintptr_t v) {
    uint64_t q = 0;
    return read(v, &q) && q >= g_base && q < g_base + kImageSize;
    uint64_t q = 0;
    for (int dir : {-1, 1}) {
        int misses = 0;
            if (isSlot(s)) { out.push_back(s); misses = 0; }
            else ++misses;
bool findPool() {
    g_slots.clear();
    const double t0 = util::now();
    double slice = t0;
    size_t searched = 0;
    uintptr_t at = kScanFrom, end = 0;
    bool search = false;
    while (at < kScanTo && region(at, &end, &search)) {
        for (uintptr_t p = search ? at : end; p < end && p < kScanTo;) {
            const size_t len = size_t(std::min<uintptr_t>(kChunk, end - p));
            const int64_t off = scanChunk(p, len, a, b);
                searched += len;
                              g_slots.size(), n, searched >> 20, util::now() - t0);
            if (util::now() - slice >= kBudget) {
                WAIT(0);
                slice = util::now();
    return false;
}

// The 16-bit copy of the total in the object's high half of kCountOff (it followed the total: 97, 295, 100, 300).
void setCount(uintptr_t o, uint32_t total) {
    uint32_t d = 0;
    if (read(o + kCountOff, &d) && (d >> 16) != (total & 0xFFFF)) swap32(o + kCountOff, d, (d & 0xFFFF) | (total << 16));
    if (total < m.total) { a = swap32(m.rec, m.total, total); b = swap32(m.rec - 4, m.mag, mag); }
    else { b = swap32(m.rec - 4, m.mag, mag); a = swap32(m.rec, m.total, total); }
    if (a) setCount(o, total);
    util::log("ammo: weapon %08X: %u / %u -> %u / %u %s", m.hash, m.mag, m.total, mag, total, a && b ? "ok" : "(changed meanwhile)");
bool start(const char* label, std::function<void()> fn) {
    if (g_busy) { util::notify("Remove All Ammo: still looking for your weapons, a moment"); return false; }
    g_busy = true;
    if (!jobs::post(label, [fn] {
            fn();
            g_busy = false;
        })) {
        g_busy = false;
        return false;
    }
    return true;
}
}  // namespace

void removeAll() {
    if (!supported(true)) return;
    start("Removing all ammo", [] {
        util::log("ammo: %d of your %d weapon(s) emptied, %d left alone (%zu pool object(s))", n, found, left, g_slots.size());
        else if (n == 1) util::notify("Ammo removed from 1 weapon");
        else if (n) util::notify("Ammo removed from %d weapons", n);
        else util::notify("No ammo to remove");
}  // namespace ammo
