// The game checks shared party/partner state before the relationship table.
// Keep the temporary override local to pairs in the current free-for-all.
namespace relations {
using Friendly=bool(__fastcall*)(const void*,const void*,bool,bool,bool,bool);
Friendly original{};
void* address{};
std::atomic_bool enabled{};
trainer::RiotSlots participants,opponents;
riot::FormerAllies former;
std::atomic_uint32_t controlledId{};
std::atomic_uint32_t overrides{};

uint32_t memberId(const void* actor){
    uint32_t id{};
    std::memcpy(&id,static_cast<const unsigned char*>(actor)+0x9C,sizeof(id));
    return id && participants.load(id)==id?id:0;
}
bool selected(uint32_t a,uint32_t b){
    return opponents.load(a)==b || opponents.load(b)==a;
}
void selectOpponent(uint32_t id,uint32_t target){
    if(id && participants.load(id)==id)opponents.store(id,target);
}
bool __fastcall friendly(const void* left,const void* right,bool a,bool b,bool c,bool d){
    if(enabled.load(std::memory_order_acquire) && left && right && left!=right){
        const auto x=memberId(left),y=memberId(right),hero=controlledId.load(std::memory_order_relaxed);
        if(x && y && (x==hero || y==hero || selected(x,y) || former.contains(x) || former.contains(y))){
            overrides.fetch_add(1,std::memory_order_relaxed);
            return false;
        }
    }
    return original(left,right,a,b,c,d);
}
template<size_t N>
bool matches(uintptr_t addressToRead,const unsigned char (&expected)[N]){
    unsigned char code[N];
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(addressToRead),code,N,nullptr)
        && !std::memcmp(code,expected,N);
}
#include "riot_pressure.inl"

// GET_RELATIONSHIP_BETWEEN_PEDS (02145170) returns only the matrix byte.
// AI classification (04FC0140) has a separate special-case test at
// 04FC036C, *before* its HATE branch. Remove that exception only when the
// original matrix already says HATE for a converted pair. The game still
// runs the ordinary classification, perception and attack checks.
using Special=bool(__fastcall*)(const void*,const void*);
using Matrix=int(__fastcall*)(const void*,const void*);
using Join=void(__fastcall*)(void*,const void*,uint32_t);
Special originalSpecial{};
Matrix matrix{};
Join originalJoin{};
void *specialSite{},*joinSite{};
uintptr_t specialCaller{};
std::atomic_uint32_t specialChecks{},specialSkipped{},preventedJoins{};

bool resolveSpecial(bool result,uintptr_t caller,const void* target,const void* source){
    if(!enabled.load(std::memory_order_acquire) || caller!=specialCaller ||
       !source || !target || source==target)return result;
    const auto a=memberId(source),b=memberId(target);
    if(!a || !b || (!former.contains(a) && !former.contains(b)))return result;
    specialChecks.fetch_add(1,std::memory_order_relaxed);
    if(!result || matrix(source,target)!=5)return result;
    specialSkipped.fetch_add(1,std::memory_order_relaxed);
    return false;
}
bool __fastcall special(const void* target,const void* source){
    const auto caller=reinterpret_cast<uintptr_t>(_ReturnAddress());
    return resolveSpecial(originalSpecial(target,source),caller,target,source);
}

// SET_PED_AS_GROUP_MEMBER passes group+20 to the roster insert. The
// leader's handle is group+E80 (GET_PED_AS_GROUP_LEADER). Never prevent a
// new mission team, the current player, or an unrelated NPC from joining.
void __fastcall join(void* roster,const void* ped,uint32_t flags){
    if(enabled.load(std::memory_order_acquire) && roster && ped){
        const auto id=memberId(ped);
        if(former.contains(id)){
            uint32_t leader{};
            std::memcpy(&leader,static_cast<const unsigned char*>(roster)+0xE60,sizeof(leader));
            if(former.preventJoin(id,leader,controlledId.load(std::memory_order_acquire))){
                preventedJoins.fetch_add(1,std::memory_order_relaxed);
                return;
            }
        }
    }
    originalJoin(roster,ped,flags);
}
template<class Fn>
bool attach(uintptr_t at,Fn handler,Fn& saved,void*& site){
    if(site)return true;
    auto* entry=reinterpret_cast<void*>(at);
    if(MH_CreateHook(entry,reinterpret_cast<void*>(handler),reinterpret_cast<void**>(&saved))!=MH_OK)return false;
    if(MH_EnableHook(entry)!=MH_OK){MH_RemoveHook(entry);saved=nullptr;return false;}
    site=entry;return true;
}
#include "riot_impact.inl"

// The companion service posts a 12-byte command (039A6C56..039A6C86).
// Its reset flag changes both relationship hashes back to A448EF1C, even
// when a group join was not observed. Preserve the rest of the callback.
struct CompanionUpdate {uint32_t actor;uint8_t reset,pad[3];uint32_t leader;};
static_assert(sizeof(CompanionUpdate)==12);
using Update=void(__fastcall*)(const CompanionUpdate*);
Update originalUpdate{};
void* updateSite{};
std::atomic_uint32_t preventedResets{};
void __fastcall updateCompanion(const CompanionUpdate* event){
    if(enabled.load(std::memory_order_acquire) && event && event->reset==1 &&
       event->actor && participants.load(event->actor)==event->actor &&
       former.preventJoin(event->actor,event->leader,controlledId.load(std::memory_order_acquire))){
        auto local=*event;
        local.reset=0;
        ++preventedResets;
        originalUpdate(&local);
        return;
    }
    originalUpdate(event);
}
bool bindCompanion(uintptr_t base){
    if(updateSite)return true;
    constexpr unsigned char updateEntry[]{0x56,0x57,0x48,0x83,0xec,0x28,0x44,0x8b,1,0x49,0x81,0xf8,0xff,0xff,1,0,0xf,0x84,0xfb,0,0,0};
    constexpr unsigned char resetCall[]{0x80,0x79,4,1,0x75,0x12,0x48,0x8d,0x15,0xf5,0x92,0xc0,2,0x48,0x89,0xf1,0x41,0xb0,1,0xe8,0x62,0xba,0xd9,0xfd};
    constexpr unsigned char leaderField[]{0x8b,0x57,8,0x48,0x81,0xfa,0xff,0xff,1,0};
    return base && matches(base+0x39A6FC0,updateEntry) && matches(base+0x39A7026,resetCall) &&
           matches(base+0x39A7052,leaderField) && attach(base+0x39A6FC0,&updateCompanion,originalUpdate,updateSite);
}
bool bindSpecial(uintptr_t base){
    if(specialSite)return true;
    constexpr unsigned char specialEntry[]{0x56,0x57,0x48,0x83,0xec,0x28,0x45,0x31,0xc0,0x48,0x89,0xd7,0x48,0x89,0xce};
    constexpr unsigned char specialTest[]{0x48,0x89,0xf1,0x48,0x89,0xfa,0xe8,0x6f,2,0,0,0x84,0xc0,0xf,0x84,0x5c,0xfe,0xff,0xff,0xb8,2,0,0,0};
    constexpr unsigned char hateTest[]{0x41,0x83,0xff,5,0xf,0x84,0x9f,0,0,0};
    constexpr unsigned char hatePath[]{0x31,0xc0,0xeb,0xba};
    constexpr unsigned char matrixEntry[]{0x56,0x57,0x53,0x48,0x83,0xec,0x20,0x31,0xf6,0x48,0x85,0xc9,0x74,0x2b};
    constexpr unsigned char matrixCaller[]{0xe8,0xa4,0x6c,0x57,0xfd,0x48,0x8b,0x4e,8};
    if(!matches(base+0x4FC05E0,specialEntry) || !matches(base+0x4FC0366,specialTest) ||
       !matches(base+0x4FC01D5,hateTest) || !matches(base+0x4FC027E,hatePath) ||
       !matches(base+0x2145170,matrixEntry) || !matches(base+0x4BCE4C7,matrixCaller))return false;
    matrix=reinterpret_cast<Matrix>(base+0x2145170);
    specialCaller=base+0x4FC0371;
    return attach(base+0x4FC05E0,&special,originalSpecial,specialSite);
}
bool bindJoin(uintptr_t base){
    if(joinSite)return true;
    constexpr unsigned char joinEntry[]{0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x30,0x44,0x89,0xc3,0x48,0x89,0xd6};
    constexpr unsigned char joinCall[]{0x4c,0x89,0xf1,0x4c,0x89,0xfa,0x41,0x89,0xc0,0xe8,0x0b,0x4f,0xc3,0xfc};
    constexpr unsigned char rosterOffset[]{0x49,0x83,0xc6,0x20,0x4c,0x89,0xf1};
    constexpr unsigned char leaderOffset[]{0x8b,0x88,0x80,0x0e,0,0,0x48,0x81,0xf9,0xff,0xff,1,0};
    if(!matches(base+0x1817240,joinEntry) || !matches(base+0x4BE2327,joinCall) ||
       !matches(base+0x4BE2270,rosterOffset) || !matches(base+0x4BEA897,leaderOffset))return false;
    return attach(base+0x1817240,&join,originalJoin,joinSite);
}
bool install(uintptr_t base){
    if(address)return true;
    // _IS_FRIENDLY_WITH_PED -> 04BE8140 -> 04FE0120. Verify both the
    // caller and the Respect/Like branch before attaching on this build.
    constexpr unsigned char entry[]{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x38};
    constexpr unsigned char caller[]{0xe8,0xbb,0x7f,0x3f,0x00,0xeb,0x02,0x31,0xc0};
    constexpr unsigned char check[]{0x89,0xc0,0x41,0x8a,0x44,7,0x14,0x3c,1,0xf,0x84,0xdf,0xfe,0xff,0xff,0x3c,2};
    if(!base || !matches(base+0x4FE0120,entry) || !matches(base+0x4BE8160,caller) ||
       !matches(base+0x4FE0294,check))return false;
    auto init=MH_Initialize();
    if(init!=MH_OK && init!=MH_ERROR_ALREADY_INITIALIZED)return false;
    HMODULE pinned{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                         reinterpret_cast<LPCWSTR>(&friendly),&pinned))return false;
    auto* target=reinterpret_cast<void*>(base+0x4FE0120);
    if(MH_CreateHook(target,reinterpret_cast<void*>(&friendly),reinterpret_cast<void**>(&original))!=MH_OK)return false;
    if(MH_EnableHook(target)!=MH_OK){MH_RemoveHook(target);original=nullptr;return false;}
    address=target;
    return true;
}
void stop(){
    enabled.store(false,std::memory_order_release);
    pressure::stop();
    controlledId.store(0,std::memory_order_relaxed);
}
void shutdown(){
    stop();
    for(auto site:{impact::companionSite,impact::playerSite,impact::filterSite,impact::dispatchSite,updateSite,joinSite,specialSite,address})
        if(site)MH_DisableHook(site);
    pressure::shutdown();
}
void forget(uint32_t id){
    former.forget(id);
    if(id && participants.load(id)==id)impact::unarmed.store(id,0);
    selectOpponent(id,0);
    participants.forget(id);
}
void enter(Ref ped,uint32_t& stored){
    uint32_t id{};
    if(!pedData::handle(ped,id))return;
    if(stored!=id){
        forget(stored);stored=id;
        opponents.store(id,0);
        impact::unarmed.store(id,0);
    }
    participants.store(id,id);
    if(same(ped,player))controlledId.store(id,std::memory_order_release);
}

// GET_ENTITY_CAN_BE_DAMAGED uses this optional, non-allocating component
// lookup. Its relationship filter (+18,+1c) is independent of invincibility.
pedData::Lookup damageComponent{};
struct Filter {uint32_t kind{},hash{};};
bool readFilter(Ref ped,Filter& out){
    uint32_t id{};
    if(!damageComponent || !pedData::handle(ped,id))return false;
    __try {
        const auto* data=damageComponent(id);
        if(!data)return false;
        std::memcpy(&out,data+0x18,sizeof(out));
        return out.kind<=2;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void begin(uintptr_t base){
    constexpr unsigned char component[]{0xb8,0x11,5,0,0,0x48,0x8d,0x15,4,0x82,0x8c,5,0xc4,0xe2};
    damageComponent=base && matches(base+0x52F71A0,component)?reinterpret_cast<pedData::Lookup>(base+0x52F71A0):nullptr;
    const bool ready=install(base);
    const bool boundSpecial=ready && bindSpecial(base);
    const bool boundJoin=ready && bindJoin(base);
    const bool boundCompanion=ready && bindCompanion(base);
    const bool boundContact=ready && impact::bindContact(base);
    const bool boundImpact=ready && impact::bind(base);
    overrides=specialChecks=specialSkipped=preventedJoins=preventedResets=0;
    impact::report(false);
    enabled.store(ready,std::memory_order_release);
    char line[160];
    snprintf(line,sizeof(line),"F5 riot: pair override=%d damage filter=%d enemyBranch=%d rosterGuard=%d companionGuard=%d collisionGate=%d impactGate=%d",
        int(ready),int(damageComponent!=nullptr),int(boundSpecial),int(boundJoin),int(boundCompanion),int(boundContact),int(boundImpact));
    shvi::api()->log(line);
}
struct Access {
    uint32_t id{};
    pedFlags::Override attack,lockOn,disableLock,grapple,melee,meleeDamage,hitReaction,aimBlock;
    Filter saved{};
    bool changedDamage{};
    void apply(Ref ped,bool controlled,uint32_t playerSide,uint32_t riotSide,bool formerAlly=false){
        enter(ped,id);
        if(id && (controlled || formerAlly) && !impact::unarmed.load(id))
            impact::unarmed.store(id,n::_GET_DEFAULT_UNARMED_WEAPON_HASH(ped));
        attack.set(ped,pedFlags::canAttackFriendly,true);
        melee.set(ped,pedFlags::disableMelee,false);
        meleeDamage.set(ped,pedFlags::forceMeleeDamage,true);
        // ForceMeleeDamage does not enable the victim's response animation.
        if(controlled || formerAlly)hitReaction.set(ped,pedFlags::disableMeleeHitReactions,false);
        if(!controlled){
            lockOn.set(ped,pedFlags::allowPlayerLockOnIfFriendly,true);
            disableLock.set(ped,pedFlags::disablePlayerLockon,false);
            grapple.set(ped,pedFlags::disableGrappleByPlayer,false);
            if(!n::GET_ENTITY_CAN_BE_DAMAGED(ped)){
                n::SET_ENTITY_CAN_BE_DAMAGED(ped,true);changedDamage=true;
            }
        }
        // The player can have a group filter too. Leave personal invincibility
        // and unrelated player-side restrictions in their original state.
        Filter filter{};
        if(!readFilter(ped,filter) || !filter.hash)return;
        if(filter.kind==1 && (filter.hash==riotSide || (!controlled && filter.hash==playerSide))){
            saved=filter;
            n::SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP(ped,true,filter.hash);
        }else if(filter.kind==2 && (!controlled || filter.hash!=riotSide)){
            saved=filter;
            n::SET_ENTITY_ONLY_DAMAGED_BY_RELATIONSHIP_GROUP(ped,false,filter.hash);
        }
    }
    void restore(Ref ped){
        aimBlock.restore(ped,pedFlags::blockWeaponFire);
        attack.restore(ped,pedFlags::canAttackFriendly);
        lockOn.restore(ped,pedFlags::allowPlayerLockOnIfFriendly);
        disableLock.restore(ped,pedFlags::disablePlayerLockon);
        grapple.restore(ped,pedFlags::disableGrappleByPlayer);
        melee.restore(ped,pedFlags::disableMelee);
        meleeDamage.restore(ped,pedFlags::forceMeleeDamage);
        hitReaction.restore(ped,pedFlags::disableMeleeHitReactions);
        Filter current{};
        if(saved.kind && readFilter(ped,current) && !current.kind){
            if(saved.kind==1)n::SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP(ped,false,saved.hash);
            if(saved.kind==2)n::SET_ENTITY_ONLY_DAMAGED_BY_RELATIONSHIP_GROUP(ped,true,saved.hash);
        }
        if(changedDamage && n::GET_ENTITY_CAN_BE_DAMAGED(ped))n::SET_ENTITY_CAN_BE_DAMAGED(ped,false);
    }
};
}
