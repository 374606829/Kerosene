// Scarlett 1794606036. Keep both the save's explored cells and the game's
// exploration updates intact. Only the map renderer and POI views see overrides.
namespace mapReveal {
constexpr uintptr_t fog=0x2a61840, explored=0x1701e60;
// Keep the VEX vxorps xmm0,xmm0,xmm0 in the title. HDE64 cannot
// relocate it. No argument or stack adjustment precedes this site.
constexpr uintptr_t fogHook=fog+4;
constexpr uint32_t leonida=0x36548962;
using Coverage=float(__fastcall*)(void*,uint32_t);
using Known=bool(__fastcall*)(void*,uint32_t,const void*);
Coverage originalCoverage{};
Known originalKnown{};
std::atomic_bool enabled{};
uintptr_t image{};

void logFailure(const char* step,MH_STATUS status){
    char line[160];
    snprintf(line,sizeof(line),"F5 map reveal: %s failed (%s)",step,MH_StatusToString(status));
    shvi::api()->log(line);
}
template<size_t N> bool checkCode(uintptr_t site,const uint8_t (&signature)[N]){
    uint8_t code[N];
    if(ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(site),code,N,nullptr) &&
       !std::memcmp(code,signature,N))return true;
    char line[128];
    snprintf(line,sizeof(line),"F5 map reveal: unexpected code at %p",reinterpret_cast<void*>(site));
    shvi::api()->log(line);
    return false;
}
bool compatible(uintptr_t base){
    // The first four bytes zero XMM0. Enter after that VEX instruction so
    // MinHook relocates only test edx,edx / je / mov r8d,edx.
    return base &&
        checkCode(base+fog,{0xc5,0xf8,0x57,0xc0,0x85,0xd2,0x74,0x2f,0x41,0x89,0xd0,0xb8,0x62,0x89,0x54,0x36}) &&
        checkCode(base+0x2a6186a,{0x80,0xb8,0xdd,0,0,0,0,0x75,5,0xc5,0xf8,0x57,0xc0,0xc3}) &&
        checkCode(base+0x10dd0c7,{0xe8,0x74,0x47,0x98,0x01}) &&
        checkCode(base+explored,{0x56,0x57,0x53,0x48,0x83,0xec,0x30,0xc4,0xc1,0x7a,0x7e,0}) &&
        checkCode(base+0x2a5f967,{0xe8,0xf4,0x24,0xca,0xfe}) &&
        checkCode(base+0x552cb07,{0xe8,0x54,0x53,0x1d,0xfc}) &&
        checkCode(base+0x552cb92,{0xe8,0xc9,0x52,0x1d,0xfc});
}
float __fastcall coverage(void* table,uint32_t count){
    // The trampoline starts after the zero instruction, so handle the
    // empty table explicitly even when the display override is off.
    if(!count || !table)return 0.f;
    if(enabled.load(std::memory_order_relaxed))return 1.f;
    return originalCoverage(table,count);
}
bool visibleInView(uint32_t map,uintptr_t caller){
    return map==leonida && (caller==0x2a5f96c || caller==0x552cb0c || caller==0x552cb97);
}
bool __fastcall known(void* manager,uint32_t map,const void* at){
    // In particular, the script query at 17133A8 must get the actual answer.
    if(enabled.load(std::memory_order_acquire) &&
       visibleInView(map,uintptr_t(_ReturnAddress())-image))return true;
    return originalKnown(manager,map,at);
}
bool bind(uintptr_t base){
    if(image)return image==base;
    if(!compatible(base))return false;
    auto result=MH_Initialize();
    if(result!=MH_OK && result!=MH_ERROR_ALREADY_INITIALIZED){logFailure("init",result);return false;}
    auto layer=reinterpret_cast<void*>(base+fogHook);
    auto points=reinterpret_cast<void*>(base+explored);
    result=MH_CreateHook(layer,reinterpret_cast<void*>(&coverage),reinterpret_cast<void**>(&originalCoverage));
    if(result!=MH_OK){logFailure("create coverage",result);return false;}
    result=MH_CreateHook(points,reinterpret_cast<void*>(&known),reinterpret_cast<void**>(&originalKnown));
    if(result==MH_OK){
        result=MH_EnableHook(layer);
        if(result==MH_OK){
            result=MH_EnableHook(points);
            if(result==MH_OK){image=base;return true;}
            logFailure("enable POI",result);
        }else logFailure("enable coverage",result);
        MH_RemoveHook(points);
    }else{
        logFailure("create POI",result);
    }
    MH_RemoveHook(layer);
    originalCoverage=nullptr;
    originalKnown=nullptr;
    return false;
}
void set(bool on){
    if(on){
        if(!state.ready){say("请先进入可操控角色的故事模式。");return;}
        const auto base=titleImage.load();
        if(!base){say("未找到游戏主模块，请稍后重试地图全开。");return;}
        if(!bind(base)){say("地图显示初始化失败，详情见 shvi.log 中的 F5 map reveal。");return;}
    }
    enabled.store(on);
    state.mapReveal=on;
    shvi::api()->log(on?"F5 map reveal: view on":"F5 map reveal: original view");
    say(on?"地图全开已开启。":"已恢复实际探索范围。");
}
void shutdown(){
    enabled.store(false);
    state.mapReveal=false;
    if(image){
        MH_RemoveHook(reinterpret_cast<void*>(image+explored));
        MH_RemoveHook(reinterpret_cast<void*>(image+fogHook));
        image=0;
    }
}
}
