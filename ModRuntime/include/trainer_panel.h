#pragma once
#include <cstdint>

// Synchronous F5 page submission. Pointers are borrowed until present returns.
// No STL objects, input callbacks or graphics primitives cross the module boundary.
namespace trainer_panel {
constexpr int pageSize=10;
struct Row { const char* label; const char* value; };
struct Page {
    uint32_t size=sizeof(Page);
    const char* banner{};
    const char* status{};
    const char* title{};
    const char* footer{};
    const char* hint{};
    int cursor{},count{};
    Row rows[pageSize]{}; // Current page only, starting at cursor / pageSize * pageSize.
    const char* notification{};
};
using Present=int(__cdecl*)(const void*,const Page*);
inline constexpr char entry[]="cheat_menu_present_v1";
}
