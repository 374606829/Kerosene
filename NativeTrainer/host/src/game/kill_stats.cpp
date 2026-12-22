#include "game.h"
#include <algorithm>

namespace game {
namespace {
struct StatId { uint32_t base, qualifier, owner; };
using Write = uintptr_t (__fastcall*)(const StatId*,int,uintptr_t);
using Add = uintptr_t (__fastcall*)(const StatId*,int);
using Read = int (__fastcall*)(const StatId*);
constexpr code_signature readInt{0x00CA3610,{0x56,0x48,0x83,0xec,0x20,0x48,0x89,0xce,0x48,0x8b,0x0d,0x79}};
constexpr code_signature writeInt{0x0332F990,{0x56,0x57,0x53,0x48,0x83,0xec,0x20,0x48,0x89,0xcb,0x48,0x8b}};
constexpr code_signature addInt{0x0332FB30,{0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x89,0xcf,0x48,0x8b,0x0d}};
Write originalWrite{};
Add originalAdd{};
std::atomic<bool> ready{}, enabled{};
bool guarded(const StatId* id) {
    if(!enabled.load(std::memory_order_relaxed) || !id) return false;
    switch(id->base) {
        case 0x9752184E: case 0x9BE60922: case 0x5762A638: case 0xFB3E1DAE: case 0x39BD984E: return true;
        default: return false;
    }
}
uintptr_t __fastcall writeCounter(const StatId* id,int value,uintptr_t flags) {
    if(value>0 && guarded(id))
        value=std::min(value,title_function<Read>(readInt.rva)(id));
    return originalWrite(id,value,flags);
}
uintptr_t __fastcall addCounter(const StatId* id,int delta) {
    return originalAdd(id,delta>0 && guarded(id)?0:delta);
}
}
void bind_kill_stats() {
    if(!signature_matches(readInt) || !signature_matches(writeInt) || !signature_matches(addInt)) return;
    ready=hook(writeInt.rva,reinterpret_cast<void*>(&writeCounter),reinterpret_cast<void**>(&originalWrite))
       && hook(addInt.rva,reinterpret_cast<void*>(&addCounter),reinterpret_cast<void**>(&originalAdd));
    log("integer kill stat writes: %s",ready.load()?"bound":"unavailable");
}
extern "C" __declspec(dllexport) int __cdecl trainer_lock_kill_writes(int on) {
    const bool available=ready.load();
    enabled=available && on!=0;
    return available;
}
}
