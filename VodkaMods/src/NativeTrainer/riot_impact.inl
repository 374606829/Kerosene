// Scarlett 1794606036. 0172B5C0 prepares the impact. Only some events go
// through 026CF4A0. There, a player component on the recipient AND a player
// source can reject an impact independently of both relationship groups.
namespace impact {
// 01BA4244 calls the melee contact loop. A slot 0E companion who is not
// currently a player (04E72580) and a player (04E238F0) skip the candidate
// in either order, BEFORE 00D1C240 even gets to ask about friendliness.
// The opposite entity is tested by the original code. For an ordinary NPC
// on that side both paths already fall through to the very same instruction.
using Companion=bool(__fastcall*)(uint32_t);
Companion originalCompanion{};
void* companionSite{};
uintptr_t victimCaller{},sourceCaller{};
std::atomic_uint32_t victimChecks{},sourceChecks{},victimSkips{},sourceSkips{};
bool contactClass(bool result,uintptr_t caller,uint32_t id){
    if((caller!=victimCaller && caller!=sourceCaller) || !enabled.load(std::memory_order_acquire))return result;
    const auto hero=controlledId.load(std::memory_order_acquire);
    if(!hero || id==hero || !former.contains(id) || participants.load(id)!=id || participants.load(hero)!=hero)
        return result;
    const bool victim=caller==victimCaller;
    ++(victim?victimChecks:sourceChecks);
    if(!result)return false;
    ++(victim?victimSkips:sourceSkips);
    return false;
}
bool __fastcall companion(uint32_t id){
    const auto caller=reinterpret_cast<uintptr_t>(_ReturnAddress());
    return contactClass(originalCompanion(id),caller,id);
}
bool bindContact(uintptr_t base){
    if(companionSite)return true;
    constexpr unsigned char meleeSweep[]{0xe8,0xf7,0x49,0xc1,1,0x84,0xc0,0x75,0x60};
    constexpr unsigned char slotTest[]{0x83,0xc1,0xe,0x66,0x83,0x3c,0x48,0xff,0x75,3,0x31,0xc0,0xc3};
    constexpr unsigned char slotEntry[]{
        0x56,0x48,0x83,0xec,0x20,0x89,0xce,0xe8,0x24,0,0,0,0x84,0xc0,0x75,8,0x31,0xc0,
        0x48,0x83,0xc4,0x20,0x5e,0xc3,0x89,0xf1,0xe8,0xb1,2,0xfe,0xff,0x34,1,0xeb,0xef};
    constexpr unsigned char recipient[]{
        0x89,0xf9,0x4c,0x89,0xf6,0xe8,0xd3,0x93,0x6b,1,0x48,0x8b,0x4c,0x24,0x68,0x44,0x8b,0xb1,
        0x9c,0,0,0,0x84,0xc0,0xf,0x84,0xcc,0,0,0,0x44,0x89,0xf1,0xe8,0x27,0xa7,0x66,1,0x84,0xc0,
        0xf,0x84,0xbc,0,0,0,0x48,0x8b,0x6c,0x24,0x70,0xe9,0xcc,0x13,0,0};
    constexpr unsigned char instigator[]{
        0x44,0x89,0xf1,0xe8,0xeb,0x92,0x6b,1,0x48,0x8b,0x6c,0x24,0x70,0x49,0x89,0xf6,
        0x84,0xc0,0x74,0xf,0x89,0xf9,0xe8,0x48,0xa6,0x66,1,0x84,0xc0,0xf,0x85,0xf7,0x12,0,0};
    constexpr unsigned char nextCandidate[]{0x48,0x8b,0x74,0x24,0x60,0x48,0x8d,0x46,0xff,0x48,0x85,0xf6,0x48,0x89,0xc6,0xf,0x8f,0x1f,0xea,0xff,0xff};
    if(!base || !matches(base+0x1BA4244,meleeSweep) || !matches(base+0x4E72580,slotEntry) ||
       !matches(base+0x4E725D2,slotTest) || !matches(base+0x37B91A3,recipient) ||
       !matches(base+0x37B928D,instigator) || !matches(base+0x37BA5A7,nextCandidate))return false;
    victimCaller=base+0x37B91AD;
    sourceCaller=base+0x37B9295;
    return attach(base+0x4E72580,&companion,originalCompanion,companionSite);
}

using Dispatch=bool(__fastcall*)(void*,void*);
using FilterHit=bool(__fastcall*)(const void*,const void*,const void*);
using IsPlayer=bool(__fastcall*)(uint32_t);
Dispatch originalDispatch{};
FilterHit originalFilter{};
IsPlayer originalIsPlayer{};
pedData::Lookup playerComponent{};
void *dispatchSite{},*filterSite{},*playerSite{};
uintptr_t playerCaller{};
trainer::RiotSlots unarmed;
constexpr uint32_t defaultSpec=0x5595784Fu; // WEAPONSPEC_UNARMED_DEFAULT

struct Counts {
    std::atomic_uint32_t attempts{},direct{},filtered{},rejected{},dual{},routed{},accepted{},spec{};
    void publish(const char* name){
        char text[224];
        snprintf(text,sizeof(text),"F5 riot impact %s attempts=%u unarmed=%u filtered=%u rejected=%u dual=%u routed=%u accepted=%u spec=%08X",
            name?name:"",attempts.exchange(0),direct.exchange(0),filtered.exchange(0),rejected.exchange(0),
            dual.exchange(0),routed.exchange(0),accepted.exchange(0),spec.exchange(0));
        if(name)shvi::api()->log(text);
    }
};
Counts out,in,ordinary;
void report(bool log=true){
    char line[160];
    snprintf(line,sizeof(line),"F5 riot collision formerVictim=%u formerSource=%u victimRouted=%u sourceRouted=%u",
        victimChecks.exchange(0),sourceChecks.exchange(0),victimSkips.exchange(0),sourceSkips.exchange(0));
    if(log)shvi::api()->log(line);
    out.publish(log?"playerToFormer":nullptr);
    in.publish(log?"formerToPlayer":nullptr);
    ordinary.publish(log?"playerAndNpc":nullptr);
}
struct Frame {
    const void* event;
    const void* victim;
    Counts* counts;
    uint32_t source,target;
    bool direct,inFilter;
};
thread_local Frame* current{};

template<class T> T read(const void* ptr,size_t offset){
    T v;
    std::memcpy(&v,static_cast<const unsigned char*>(ptr)+offset,sizeof(v));
    return v;
}
// Do not follow a transient entity from the last script tick. Both IDs must
// still include their generation, and the instigator must be the actual ped.
Frame identify(const void* event){
    if(!event || !enabled.load(std::memory_order_acquire))return {};
    __try {
        const auto hero=controlledId.load(std::memory_order_acquire);
        const auto source=read<uint32_t>(event,0x60);
        if(!hero || !source || participants.load(source)!=source)return {};
        const auto* victim=read<const void*>(event,0x20);
        if(!victim)return {};
        const auto target=memberId(victim);
        if(!target || source==target || (source!=hero && target!=hero))return {};
        const auto peer=source==hero?target:source;
        auto* counts=former.contains(peer)?(source==hero?&out:&in):&ordinary;
        const auto spec=read<uint32_t>(event,0x7c);
        const bool direct=read<uint32_t>(event,0x64)==source && spec &&
            (spec==defaultSpec || spec==unarmed.load(source));
        ++counts->attempts;
        counts->spec.store(spec,std::memory_order_relaxed);
        if(direct)++counts->direct;
        return {event,victim,counts,source,target,direct,false};
    } __except(EXCEPTION_EXECUTE_HANDLER){return {};}
}
bool __fastcall dispatch(void* event,void* result){
    if(!current && !enabled.load(std::memory_order_acquire))return originalDispatch(event,result);
    auto* previous=current;
    Frame frame=identify(event);
    // Mask an outer frame even when the nested event is unrelated.
    current=frame.counts?&frame:nullptr;
    bool ok{};
    __try {
        ok=originalDispatch(event,result);
        if(ok && frame.counts)++frame.counts->accepted;
    } __finally { current=previous; }
    return ok;
}
bool __fastcall filter(const void* event,const void* victim,const void* flags){
    auto* frame=current;
    const bool match=frame && frame->event==event && frame->victim==victim && !frame->inFilter;
    if(!frame)return originalFilter(event,victim,flags);
    if(match){
        ++frame->counts->filtered;
        frame->inFilter=true;
    }else current=nullptr;
    bool ok{};
    __try {
        ok=originalFilter(event,victim,flags);
        if(match && !ok)++frame->counts->rejected;
    } __finally {
        if(match)frame->inFilter=false;
        current=frame;
    }
    return ok;
}
// Read exactly the predicate at 026CFD2B / 026CFD4B. Never toggle the
// shared player setting, change the actual ped type or force filter success.
bool blocksPeer(uint32_t target){
    __try {
        const auto* component=playerComponent(target);
        const auto* data=component?read<const unsigned char*>(component,0x1080):nullptr;
        return data && (data[0x101]&4)!=0;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool classify(bool result,uintptr_t caller,uint32_t source){
    if(!result || caller!=playerCaller || !enabled.load(std::memory_order_acquire))return result;
    auto* f=current;
    if(!f || !f->inFilter || f->source!=source || f->counts==&ordinary)return result;
    ++f->counts->dual;
    const auto hero=controlledId.load(std::memory_order_acquire);
    if(!f->direct || (hero!=source && hero!=f->target) ||
       participants.load(source)!=source || participants.load(f->target)!=f->target ||
       !former.contains(source==hero?f->target:source) || !blocksPeer(f->target))return result;
    ++f->counts->routed;
    return false; // 026CFD61, continue the ordinary native tests
}
bool __fastcall isPlayer(uint32_t source){
    const auto caller=reinterpret_cast<uintptr_t>(_ReturnAddress());
    const bool result=originalIsPlayer(source);
    return caller==playerCaller?classify(result,caller,source):result;
}
bool bind(uintptr_t base){
    if(playerSite)return true;
    constexpr unsigned char prepare[]{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x38,2,0,0};
    constexpr unsigned char fields[]{0x48,0x89,0x51,0x20,0x4c,0x89,0x41,0x10,0x4c,0x89,0x49,0x28};
    constexpr unsigned char filterCall[]{0x4c,0x8b,0x74,0x24,0x60,0x4c,0x8b,0x44,0x24,0x70,0x48,0x89,0xd9,0x4c,0x89,0xf2,0xe8,0x12,0x3c,0xfa,0};
    constexpr unsigned char filterEntry[]{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0xa8,0,0,0,0x49,0x89,0xcd,0x8b,0x49,0x7c,0x4c,0x89,0xc6,0x49,0x89,0xd6};
    constexpr unsigned char resolveSource[]{0x89,0xe9,0xe8,0xc8,0x68,0x6d,2,0x41,0x8b,0x4d,0x64,0x49,0x89,0xc4,0xe8,0xc,0xf2,0xfa,0xfe,0x49,0x89,0xc7,0x4d,0x85,0xe4};
    constexpr unsigned char peerTest[]{
        0xe8,0x1a,0x68,0x6d,2,0x48,0x85,0xc0,0x74,9,0x48,0x8b,0xb8,0x80,0x10,0,0,0xeb,2,0x31,0xff,
        0x4d,0x85,0xff,0x74,0x26,0x41,0x8b,0x8f,0x9c,0,0,0,0xe8,9,0x2b,0x78,2,0x84,0xc0,0x74,0x16,
        0xf6,0x87,1,1,0,0,4,0x48,0x89,0xdf,0x48,0x8b,0x5c,0x24,0x38,0x74,0xd,0xe9,0x3e,9,0,0};
    constexpr unsigned char rejected[]{0x31,0xdb,0x89,0xd8,0x48,0x81,0xc4,0xa8,0,0,0};
    constexpr unsigned char thunk[]{0xe9,0xb,0,0,0};
    constexpr unsigned char playerSlot[]{0x83,0xc1,0x33,0x66,0x83,0x3c,0x48,0xff,0x75,3,0x31,0xc0,0xc3};
    if(!base || (!dispatchSite && !matches(base+0x172B5C0,prepare)) || !matches(base+0x172B54D,fields) ||
       !matches(base+0x172B879,filterCall) || (!filterSite && !matches(base+0x26CF4A0,filterEntry)) ||
       !matches(base+0x26CFC71,resolveSource) || !matches(base+0x26CFD21,peerTest) ||
       !matches(base+0x26D069F,rejected) || !matches(base+0x4E52850,thunk) || !matches(base+0x4E52882,playerSlot))return false;
    playerComponent=pedData::checkedLookup(base,0x4DA6540,0x33);
    playerCaller=base+0x26CFD47;
    return playerComponent && attach(base+0x172B5C0,&dispatch,originalDispatch,dispatchSite) &&
           attach(base+0x26CF4A0,&filter,originalFilter,filterSite) &&
           attach(base+0x4E52850,&isPlayer,originalIsPlayer,playerSite);
}
}
