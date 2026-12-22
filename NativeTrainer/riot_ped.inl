// Scarlett 1794606036. Pool membership does not imply that a ped owns every
// AI component. The retail attribute and current-target getters take a lock,
// then dereference optional components without checking for null. An exception
// caught by the script host skips the unlock. Never call those two wrappers.
namespace pedData {
using Lookup=const unsigned char* (__fastcall*)(uint32_t);
Lookup combat{},defaults{},targets{};

// These leaf functions are read-only ECS lookups. Each returns null for a
// missing slot. Check the entity type, component number and missing-slot path.
Lookup checkedLookup(uintptr_t base,uintptr_t rva,uint8_t slot){
    if(!base)return nullptr;
    constexpr uint8_t pedType[]{0x89,0xC8,0x25,0,0,0x3E,0,0x3D,0,0,6,0,0x75,0x3A,0x81,0xE1,0xFF,0xFF,1,0};
    const uint8_t select[]{0x83,0xC1,slot,0x0F,0xB7,0x04,0x48,0x48,0x3D,0xFF,0xFF,0,0,0x74,0x17};
    uint8_t code[75]{};
    if(!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(base+rva),code,sizeof(code),nullptr) ||
       std::memcmp(code,pedType,sizeof(pedType)) || std::memcmp(code+0x22,select,sizeof(select)) ||
       std::memcmp(code+0x47,"\xC3\x31\xC0\xC3",4))return nullptr;
    return reinterpret_cast<Lookup>(base+rva);
}
Lookup bind(uintptr_t base,uintptr_t rva,uint8_t slot){
    if(!SHVI_API_HAS(shvi::api(),entity_ptr) || !shvi::api()->entity_ptr)return nullptr;
    return checkedLookup(base,rva,slot);
}
void initialize(uintptr_t base){
    combat=bind(base,0x4EDB7B0,0x0F);
    defaults=bind(base,0x4FA1860,0x25);
    targets=bind(base,0x4DA10F0,0x46);
    char trace[112];
    snprintf(trace,sizeof(trace),"F5 riot: optional combat=%d defaults=%d target=%d",int(combat!=nullptr),int(defaults!=nullptr),int(targets!=nullptr));
    shvi::api()->log(trace);
}
bool handle(Ref ped,uint32_t& id){
    const auto* entity=static_cast<const unsigned char*>(shvi::entity_ptr(ped));
    return entity && ReadProcessMemory(GetCurrentProcess(),entity+0x9C,&id,sizeof(id),nullptr) &&
           (id&0x3E0000u)==0x60000u && (id&0x1FFFFu)!=0x1FFFFu;
}
// 04BEB080 assumes a task component and 04F3EA40 immediately dereferences
// the task tree. A streamed background ped can lack either.
bool taskReady(Ref ped){
    uint32_t id{};
    if(!targets || !handle(ped,id))return false;
    __try {
        const auto* data=targets(id);
        const void* tree{};
        if(data)std::memcpy(&tree,data+0x650,sizeof(tree));
        return tree!=nullptr;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Mirror 04EDB730 including the default profile for peds that have not
// yet entered combat. Never edit the shared profile. On release only check
// the private bits written by SET_PED_COMBAT_ATTRIBUTES (0208D8A0).
struct Flags {
    uint32_t words[6]{};
    bool get(unsigned index) const{return (words[index/32] & (1u<<(index%32)))!=0;}
};
bool flags(Ref ped,Flags& bits,bool privateOnly=false){
    uint32_t id{};
    if(!combat || !handle(ped,id))return false;
    __try {
        const auto* data=combat(id);
        if(data && (privateOnly || data[0x1CA0])){
            std::memcpy(bits.words,data+0x15C8,sizeof(bits.words));
            return true;
        }
        if(privateOnly || !defaults)return false;
        const auto* base=defaults(id);
        const unsigned char* profile{};
        if(base)std::memcpy(&profile,base+0x1568,sizeof(profile));
        if(!profile)return false;
        std::memcpy(bits.words,profile+0x10,sizeof(bits.words));
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Reproduce the read-only target comparison from 0x3CE2F30. If the actor
// streams out or the target changed, leave any replacement task alone.
bool targeting(Ref ped,Ref target){
    uint32_t id{},expected{};
    if(!targets || !handle(ped,id) || !handle(target,expected))return false;
    __try {
        const auto* data=targets(id);
        if(!data)return false;
        int count{};
        std::memcpy(&count,data+0x1A4,sizeof(count));
        if(count<1 || count>256)return false;
        for(int i=0;i<count;++i){
            const auto* entry=data+0x1A8+i*16;
            uint32_t tag{},current{};
            std::memcpy(&tag,entry+4,sizeof(tag));
            if((tag&0x7FFFFFFFu)!=0x6F175677u)continue;
            std::memcpy(&current,entry+8,sizeof(current));
            return !(tag&0x80000000u) && current==expected;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    return false;
}
}
