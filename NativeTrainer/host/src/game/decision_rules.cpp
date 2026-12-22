#include "game.h"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <mutex>

namespace game {
namespace {
// The retail linker resolves each imported program by hash through this
// registry. The address and virtual call are verified against the title.
constexpr code_signature findProgramCall{0x03E094B1,{0x48,0x8b,0x0d,0xc8,0x8d,0xe2,0x02,0x8b,0x54,0x18,0x20,0x48}};
constexpr uintptr_t programRegistry=0x06C32280;

struct DecisionEdit {
    uint32_t program, codeSize, pool, offset, count;
    uint64_t original, selected;
};
struct DecisionGroup { uint32_t program, route, first, count; };
#include "../../../decision_rules.inc"
#include "../../../hero_wheel.inc"

struct Program { uintptr_t object{}, code{}, data{}; uint32_t codeSize{}, dataSize{}; };
struct Applied { Program program; uint32_t pending{}; };
std::mutex rulesMutex;
std::array<Applied,std::size(decisionGroups)> applied{};

uintptr_t programByName(uint32_t hash) {
    uintptr_t registry{}, vtable{}, function{};
    if(!read(image_base+programRegistry,&registry) || !registry || !read(registry,&vtable) ||
       vtable<image_base || vtable-image_base>=expected_image_size || !read(vtable+0x18,&function) ||
       function<image_base || function-image_base>=expected_image_size)return 0;
    MEMORY_BASIC_INFORMATION region{};
    if(!VirtualQuery(reinterpret_cast<const void*>(function),&region,sizeof(region)) ||
       !((region.Protect&0xff)&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)))return 0;
    __try {
        return reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t,uint32_t)>(function)(registry,hash);
    } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

Program currentProgram(uint32_t hash) {
    Program p{};
    p.object=programByName(hash);
    uint32_t name{};
    uint16_t version{};
    uint8_t flags{};
    if(!p.object || !read(p.object+0x10,&name) || name!=hash || !read(p.object+0x18,&version) || version!=0x6F ||
       !read(p.object+0x111,&flags) || !(flags&1) || !read(p.object+0xE8,&p.code) || !p.code ||
       !read(p.object+0xF0,&p.data) || !read(p.object+0xF8,&p.codeSize) || !read(p.object+0xFC,&p.dataSize))return {};
    return p;
}

// Every edit changes bits within one aligned eight-byte word. Keep unrelated
// bytes in that word intact, including patches owned by other systems.
int patchInstruction(const Program& program,const DecisionEdit& edit,bool enable) {
    if(program.codeSize!=edit.codeSize)return -1;
    const auto base=edit.pool?program.data:program.code;
    const auto size=edit.pool?program.dataSize:program.codeSize;
    if(!base || !edit.count || edit.count>8 || edit.offset+edit.count>size)return -1;
    const auto address=base+edit.offset;
    const auto from=enable?edit.original:edit.selected, to=enable?edit.selected:edit.original;
    __try {
        if(!memcmp(reinterpret_cast<const void*>(address),&to,edit.count))return 0;
        if(memcmp(reinterpret_cast<const void*>(address),&from,edit.count))return -1;
        const auto mask=from^to;
        if(!mask)return -1;
        unsigned first=0,last=edit.count-1;
        while(!((mask>>(8*first))&255))++first;
        while(!((mask>>(8*last))&255))--last;
        const auto aligned=(address+first)&~uintptr_t(7);
        if(((address+last)&~uintptr_t(7))!=aligned)return -1;
        const auto shift=8*(address+first-aligned);
        const auto bits=(mask>>(8*first))<<shift;
        const auto wanted=(from>>(8*first))<<shift;
        auto* word=reinterpret_cast<volatile LONG64*>(aligned);
        const auto observed=static_cast<uint64_t>(InterlockedCompareExchange64(word,0,0));
        if((observed&bits)!=(wanted&bits))return -1;
        return static_cast<uint64_t>(InterlockedCompareExchange64(word,observed^bits,observed))==observed?1:-1;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

bool sameProgram(const Program& a,const Program& b) {
    return a.object==b.object && a.code==b.code && a.data==b.data &&
           a.codeSize==b.codeSize && a.dataSize==b.dataSize;
}

bool restoreGroup(const DecisionGroup& group,Applied& state,const Program& loaded,
                  const DecisionEdit* edits=decisionEdits) {
    if(!state.pending)return true;
    // Stream-out retires the old code allocation. Never write through a stale
    // program pointer or undo a rule in a different copy of the script.
    if(!sameProgram(loaded,state.program)){state={};return true;}
    for(uint32_t i=group.count;i;--i){
        const auto bit=1u<<(i-1);
        if((state.pending&bit) && patchInstruction(loaded,edits[group.first+i-1],false)>=0)
            state.pending&=~bit;
    }
    if(!state.pending)state={};
    return state.pending==0;
}

bool applyGroup(const DecisionGroup& group,Applied& state,const Program& loaded,
                const DecisionEdit* edits=decisionEdits) {
    // Minigame programs stream in on demand. The next tick applies the rule
    // once the retail registry has an instance of the program.
    if(!loaded.object)return group.route==0;
    if(!sameProgram(loaded,state.program))state={loaded,0};
    for(uint32_t i=0;i<group.count;++i){
        const auto bit=1u<<i;
        const auto result=patchInstruction(loaded,edits[group.first+i],true);
        if(result<0 || (result==0 && !(state.pending&bit))){
            restoreGroup(group,state,loaded,edits);
            return false;
        }
        state.pending|=bit;
    }
    return true;
}
}

// Independent of mission decisions. Only the story partner wheel is edited,
// never the common protagonist service used by mission scripts and timers.
// 1 ordinary wheel, 2 cinematic input, 3 one scoped cinematic confirmation.
// 0 restores and refreshes the prompt, -1 restores immediately.
// Result 0 asks the caller to retry on the next story tick.
extern "C" __declspec(dllexport) int __cdecl trainer_native_hero_wheel(int mode) {
    constexpr DecisionGroup wheel{wheelEdits[0].program,0,0,std::size(wheelEdits)};
    constexpr DecisionGroup refresh{wheel.program,0,0,std::size(wheelRefresh)};
    constexpr DecisionGroup scene{wheel.program,0,0,std::size(wheelCinematic)};
    constexpr DecisionGroup release{wheel.program,0,0,std::size(wheelConfirm)};
    static Applied rules{},prompt{},cinematic{},confirm{};
    static ULONGLONG refreshUntil{};
    std::lock_guard lock(rulesMutex);
    if(mode<=0 && !rules.pending && !prompt.pending && !cinematic.pending && !confirm.pending)return 1;
    if(!image_base)return 0;
    if(!signature_matches(findProgramCall))return -1;
    const auto loaded=currentProgram(wheel.program);
    if(!loaded.object)return 0;
    const bool active=rules.pending && sameProgram(loaded,rules.program);
    if(mode==3){
        if(!active || prompt.pending || !cinematic.pending ||
           !sameProgram(loaded,cinematic.program) || confirm.pending)return 0;
        return applyGroup(release,confirm,loaded,wheelConfirm)?1:-1;
    }
    if(!restoreGroup(release,confirm,loaded,wheelConfirm))return -1;
    if(mode!=2 && !restoreGroup(scene,cinematic,loaded,wheelCinematic))return -1;
    const bool enable=mode>0;
    const bool changed=active!=enable;
    const auto now=GetTickCount64();
    if(changed && mode>=0){
        if(!applyGroup(refresh,prompt,loaded,wheelRefresh))return -1;
        refreshUntil=now+250;
    }
    bool ok=enable?applyGroup(wheel,rules,loaded,wheelEdits)
                  :restoreGroup(wheel,rules,loaded,wheelEdits);
    if(ok && mode==2)ok=applyGroup(scene,cinematic,loaded,wheelCinematic);
    if(!ok){
        restoreGroup(scene,cinematic,loaded,wheelCinematic);
        restoreGroup(wheel,rules,loaded,wheelEdits);
    }
    if(!ok || mode<0 || now>=refreshUntil){
        if(!restoreGroup(refresh,prompt,loaded,wheelRefresh) || !ok)return -1;
    }
    return prompt.pending?0:1;
}

extern "C" __declspec(dllexport) int __cdecl trainer_set_decision_rules(uint32_t program,uint32_t route,int minigames) {
    if(!image_base || !signature_matches(findProgramCall))return 0;
    std::lock_guard lock(rulesMutex);
    const auto want=[&](const DecisionGroup& group){
        return group.route?group.program==program && group.route==route:minigames!=0;
    };
    bool restored=true;
    bool recognized=!route;
    for(size_t i=0;i<std::size(decisionGroups);++i){
        const auto& group=decisionGroups[i];
        if(!want(group) && applied[i].pending)
            restored=restoreGroup(group,applied[i],currentProgram(group.program)) && restored;
    }
    if(!restored)return 0;
    bool accepted=true;
    for(size_t i=0;i<std::size(decisionGroups);++i){
        const auto& group=decisionGroups[i];
        if(!want(group))continue;
        recognized=recognized || group.route!=0;
        accepted=applyGroup(group,applied[i],currentProgram(group.program)) && accepted;
    }
    return recognized && accepted?1:0;
}
}
