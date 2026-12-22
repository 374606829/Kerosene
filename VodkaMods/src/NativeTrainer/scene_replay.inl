// Included in ScriptHook's GTA VI profile, where linked retail programs are registered.
struct SceneEdit {
    uint32_t program, codeSize, pool, offset, bytes;
    uint64_t original, replay;
};
constexpr SceneEdit sceneEdits[]{
#include "scene_replay.inc"
};
uint32_t requestedScene{};
uintptr_t editedScene{};

int ChangeSceneInstruction(uintptr_t program,const SceneEdit& edit,bool enable,bool allowExisting) {
    __try {
        ProgramInfo info{};
        if(!ReadProgram(program,&info) || !info.valid || !info.obfuscated || info.name!=edit.program ||
           *reinterpret_cast<const uint32_t*>(program+0xF8)!=edit.codeSize)return -1;
        const auto base=edit.pool?*reinterpret_cast<const uintptr_t*>(program+0xF0):info.code;
        const auto size=edit.pool?*reinterpret_cast<const uint32_t*>(program+0xFC):edit.codeSize;
        if(!base || edit.offset+edit.bytes>size)return -1;
        const auto address=base+edit.offset;
        const auto from=enable?edit.original:edit.replay, to=enable?edit.replay:edit.original;
        if(allowExisting && !memcmp(reinterpret_cast<const void*>(address),&to,edit.bytes))return 0;
        if(memcmp(reinterpret_cast<const void*>(address),&from,edit.bytes))return -1;
        const auto mask=from^to;
        unsigned first=0,last=edit.bytes-1;
        while(!(mask>>(first*8)&255))++first;
        while(!(mask>>(last*8)&255))--last;
        const auto aligned=(address+first)&~uintptr_t(7);
        if(((address+last)&~uintptr_t(7))!=aligned)return -1;
        const auto shift=8*((address+first)-aligned);
        const uint64_t bits=(mask>>(8*first))<<shift;
        auto* word=reinterpret_cast<volatile long long*>(aligned);
        const auto observed=static_cast<uint64_t>(InterlockedCompareExchange64(word,0,0));
        const auto wanted=(from>>(8*first))<<shift;
        if((observed&bits)!=(wanted&bits))return -1;
        return static_cast<uint64_t>(InterlockedCompareExchange64(word,observed^bits,observed))==observed?1:-1;
    } __except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}
bool ChangeVehicleScene(uintptr_t program,bool enable,bool allowExisting=true) {
    const SceneEdit* changed[sizeof(sceneEdits)/sizeof(*sceneEdits)]{};
    size_t count=0;
    for(const auto& edit:sceneEdits){
        if(edit.program!=requestedScene)continue;
        const int result=ChangeSceneInstruction(program,edit,enable,allowExisting);
        if(result>0)changed[count++]=&edit;
        if(result>=0)continue;
        while(count)ChangeSceneInstruction(program,*changed[--count],!enable,false);
        return false;
    }
    return true;
}
// Called with the profile's program registry mutex held. A streamed replacement
// has its own code and pool. Never transfer an edited address to the new program.
int LinkVehicleScene(uintptr_t program,bool relink=false) {
    if(program==editedScene)return !relink || ChangeVehicleScene(program,true)?1:-1;
    if(editedScene)ChangeVehicleScene(editedScene,false);
    editedScene=0;
    if(!ChangeVehicleScene(program,true,false))return -1;
    editedScene=program;
    SHVI_LOG("F5 vehicle scene gates ready for program %08X",requestedScene);
    return 1;
}
extern "C" __declspec(dllexport) int shvi_vehicle_scene_replay(uint32_t program) {
    std::lock_guard lock(g_programsMu);
    if(requestedScene!=program){
        if(editedScene && !ChangeVehicleScene(editedScene,false)){
            ProgramInfo info{};
            if(ReadProgram(editedScene,&info) && info.valid && info.name==requestedScene)return -1;
        }
        editedScene=0;
        requestedScene=0;
        if(!program)return 0;
        for(const auto& e:sceneEdits)if(e.program==program){requestedScene=program;break;}
        if(!requestedScene)return -1;
    }
    if(!program)return 0;
    auto it=g_programs.find(program);
    if(it==g_programs.end())return 0;
    ProgramInfo info{};
    if(!ReadProgram(it->second,&info) || !info.valid || info.name!=program)return 0;
    return LinkVehicleScene(it->second);
}
