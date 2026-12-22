#pragma once
#include <windows.h>

namespace f5client {
inline bool returnToNative{}, nativeOpen{};
// Only the UI fiber touches Kerosene state. The host exchanges flags, never callbacks or menu objects.
inline bool poll(bool visible, bool clean) {
    HMODULE owner{};
    if (!GetModuleHandleExW(0, L"CheatMenuMod.dll", &owner)) return false;
    using Poll = unsigned (__cdecl*)(unsigned);
    auto exchange = reinterpret_cast<Poll>(GetProcAddress(owner, "native_f5_kerosene_v1"));
    const unsigned flags = (visible ? 1u : 0u) | (returnToNative ? 2u : 0u) | (clean ? 4u : 0u);
    const unsigned reply = exchange ? exchange(flags) : 0;
    FreeLibrary(owner);
    returnToNative = false;
    nativeOpen = (reply & 2u) != 0;
    return (reply & 1u) != 0;
}
}
