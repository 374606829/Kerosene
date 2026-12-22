// Included in world.cpp on the offline story tick.
namespace anytimeCombat {
constexpr uint32_t action(std::string_view name){
    return static_cast<uint32_t>(shvi::sdk::EngineHash(name));
}
// Resolve names against this profile's live input table. Do not
// synthesize presses, write velocity, skip scenes or consume menu keys.
constexpr auto sprint=action("INPUT_SPRINT"),jump=action("INPUT_JUMP");
static_assert(sprint==0x8ffc75d6 && jump==0xd9d0e1c0);
constexpr uint32_t inputs[]{
    action("INPUT_ATTACK"),action("INPUT_AIM"),action("INPUT_DRAW_WEAPON"),
    action("INPUT_SELECT_ITEM_WHEEL"),action("INPUT_OPEN_WHEEL_MENU"),
    action("INPUT_SELECT_NEXT_WEAPON"),action("INPUT_SELECT_PREV_WEAPON"),
    action("INPUT_PREV_WEAPON"),action("INPUT_NEXT_WEAPON"),action("INPUT_RELOAD"),
    action("INPUT_MELEE_ATTACK"),action("INPUT_MELEE_ATTACK_LIGHT"),
    action("INPUT_MELEE_ATTACK_HEAVY"),action("INPUT_MELEE_ATTACK_COMBO"),
    action("INPUT_MELEE_FIRE"),action("INPUT_MELEE_BLOCK"),action("INPUT_MELEE_COUNTER"),
    action("INPUT_MELEE_GRAPPLE"),action("INPUT_MELEE_GRAPPLE_RELEASE"),
    action("INPUT_MELEE_GRAPPLE_HOLD_ON"),action("INPUT_MELEE_GRAPPLE_ATTACK"),
    action("INPUT_MELEE_GRAPPLE_ATTACK_LIGHT"),action("INPUT_MELEE_GRAPPLE_ATTACK_HEAVY"),
    0x4D437B2Cu, // grapple attack hold
    action("INPUT_SELECT_WEAPON_UNARMED"),action("INPUT_SELECT_WEAPON_MELEE"),
    action("INPUT_SELECT_WEAPON_HANDGUN"),action("INPUT_SELECT_WEAPON_SHOTGUN"),
    action("INPUT_SELECT_WEAPON_SMG"),action("INPUT_SELECT_WEAPON_AUTO_RIFLE"),
    action("INPUT_SELECT_WEAPON_SNIPER"),action("INPUT_SELECT_WEAPON_HEAVY"),
    action("INPUT_SELECT_WEAPON_SPECIAL"),
    sprint,jump,action("INPUT_MOVE_UD"),action("INPUT_MOVE_LR"),
    action("INPUT_MOVE_UP_ONLY"),action("INPUT_MOVE_DOWN_ONLY"),
    action("INPUT_MOVE_LEFT_ONLY"),action("INPUT_MOVE_RIGHT_ONLY")
};
static_assert(inputs[0]==0x07CE1E61 && inputs[2]==0x9469BE68 && inputs[10]==0xB2F377E8);
constexpr auto selectionBlocked=shvi::sdk::EngineHash("_0x1DCC2C16FEAFF6BF");
constexpr auto allowSelection=shvi::sdk::EngineHash("_0xF3EC1BE581569450");
constexpr auto limitSelection=shvi::sdk::EngineHash("_0x91C88489A4B3C205");

// Scarlett 1794606036. The context resolver runs before PAD script controls.
// An inactive action has no input binding, so ENABLE_CONTROL_ACTION alone
// cannot revive it. Keep the title's priority and binding code intact. Only
// override a rejection for an action resolved from the local input table.
namespace context {
constexpr uintptr_t tableRva=0xab77b90,minimumRva=0xab7a310;
constexpr uintptr_t lookupRva=0xb1b050,testRva=0x1d66c0,refreshRva=0x1d6660;
// Scarlett 1794606036. 40F2E00 builds a new 96-bit spatial policy at
// +18 every update. Its visitor 40F3260 can replace OR accumulate a zone;
// 40F2FD7 compares the result with the previous frame and queues changes.
// Filter each actor's result BEFORE that comparison. D520F7 is only a reader
// which copies one of the resulting flags to the action controller.
constexpr uintptr_t areaRva=0x40f3260,localRva=0x4b0330;
constexpr uintptr_t queryRva=0x5289540;
constexpr uintptr_t blendRva=0x54191b0;
constexpr uint8_t blendCode[]{0x56,0x57,0x53,0x48,0x83,0xec,0x40,0xc5,0xf8,0x29,0x74,0x24,0x30};
constexpr uint8_t queryCode[]{0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x28,1,0,0};
constexpr uint8_t areaCode[]{0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x89,0xce,0x8b,0x4a,0x14,0x48,0x89,0xd7,0xb2,1};
constexpr uint8_t visitorCode[]{0x48,0x89,0x5e,8,0x4c,0x89,0x7e,0x10,0x48,0x89,0x56,0x18};
constexpr uint8_t replaceCode[]{0x48,0x8b,0x4e,0x10,0x49,0x83,0xc1,0x78,0x80,0x3a,0,0x4d,0x0f,0x44,0xc8,
    0x41,0x8b,0x51,8,0x89,0x51,8,0x49,0x8b,0x11,0x48,0x89,0x11};
constexpr uint8_t mergeCode[]{0x48,0x8b,0x4e,0x10,0x80,0x3a,0,0x4d,0x0f,0x45,0xc1,0x48,0x83,0xc0,0x28,
    0x41,0x8b,0x10,0x09,0x11,0x41,0x8b,0x50,4,0x09,0x51,4,0x41,0x8b,0x50,8,0x09,0x51,8};
constexpr uint8_t localCode[]{0x84,0xc9,0x75,0x08,0x48,0x8b,0x05,0xfd,0x6a,0x6a,0x0a,0xc3};
constexpr size_t stride=0x160;
constexpr uint8_t testCode[]{0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x89,0xce,0x89,0xd7,0x8b,0x89,0x30,1,0,0,
    0x8b,0x96,0x34,1,0,0,0xe8,0x84,0,0,0,0x39,0xf8};
constexpr uint8_t lookupCode[]{0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x28,0x48,0x89,0xd6,0x45,0x85,0xc0};
constexpr uint8_t refreshCode[]{0x56,0x48,0x83,0xec,0x20,0x48,0x89,0xce,0xe8,0x53,0,0,0,0x84,0xc0,0x74};
using Test=bool(__fastcall*)(uintptr_t,int);
using Lookup=void*(__fastcall*)(uintptr_t,uint32_t*,uint32_t);
using Refresh=void(__fastcall*)(uintptr_t,int);
Test original{};
struct AreaVisitor {
    const uintptr_t* actor;
    void* attributes;
    uint32_t* flags;
};
static_assert(offsetof(AreaVisitor,flags)==0x10);
using AreaTest=bool(__fastcall*)(AreaVisitor*,uintptr_t);
using LocalPed=uintptr_t(__fastcall*)(int);
AreaTest originalArea{};
using Query=uintptr_t(__fastcall*)(uintptr_t,const uint32_t*,uint32_t,uintptr_t);
Query originalQuery{};
LocalPed localPed{};
uintptr_t image{};
std::atomic_uintptr_t targets[std::size(inputs)]{};
std::atomic_bool live{};
std::atomic_uint hits{};
std::atomic_uint areaHits{};
std::atomic_bool areaActive{};
uintptr_t pool{};
uint8_t generation{};
unsigned matched{};
// Spatial bits added over the open street baseline. The pavement outside
// a door can still carry a second zone (including bits 22 and 23 checked
// by 14668F1 and 577796). Neither addresses nor room IDs select the policy.
// Do not touch the separate script mask, inventory or shared zone record.
constexpr uint32_t restricted[]{0x96c02f32u,0x48c0c145u,0x00010c00u};
// The input task requests a fast walk (1.5 / gait 2) indoors even with
// a native maximum of 3. Use the sprint request observed on the street.
// 54191B0 copies it immediately, applies gait transitions, then 9072E0
// still enforces the character's own movement limits.
struct Blend {float ratio,weight;uint32_t type,gait;};
using SetBlend=void(__fastcall*)(const uintptr_t*,Blend*);
SetBlend originalBlend{};
std::atomic_bool wantsRun{};
std::atomic_uint runChanges{};
void __fastcall move(const uintptr_t* controller,Blend* request){
    if(wantsRun.load(std::memory_order_relaxed) && live && !menuFocus &&
       request && request->ratio==1.5f && request->type==0 && request->gait==2 &&
       controller && *controller && *controller==localPed(0)){
        alignas(16) Blend running{3.f,request->weight,0,4};
        runChanges.fetch_add(1,std::memory_order_relaxed);
        originalBlend(controller,&running);
    }else originalBlend(controller,request);
}
// 5778D0 and 4F68BD0 fall back to a spatial query for actors without
// a populated policy cache. 2365C00 checks the same mask at +6C/+78.
// Filter only the requested restrictions. Preserve mixed queries, their
// original callback, and the wildcard used to enumerate zones.
std::atomic_uint queries{};
uintptr_t __fastcall queryArea(uintptr_t position,const uint32_t* mask,uint32_t kind,uintptr_t filter){
    if(!live.load(std::memory_order_acquire) || menuFocus || !mask ||
       (mask[0]==0xffffffffu && mask[1]==0xffffffffu && mask[2]==0x7fffffu))
        return originalQuery(position,mask,kind,filter);
    alignas(16) uint32_t keep[4]{};
    bool changed=false;
    for(size_t i=0;i<3;++i){
        keep[i]=mask[i]&~restricted[i];
        changed|=keep[i]!=mask[i];
    }
    if(!changed)return originalQuery(position,mask,kind,filter);
    queries.fetch_add(1,std::memory_order_relaxed);
    if(!(keep[0]|keep[1]|keep[2]))return 0;
    return originalQuery(position,keep,kind,filter);
}
std::atomic_uint observed[3]{};
std::atomic_uint visits{};
std::atomic_uint npcHits{};
std::atomic_bool restrictedThisFrame{};
bool __fastcall updateArea(AreaVisitor* visit,uintptr_t zone){
    const bool stop=originalArea(visit,zone);
    if(!live.load(std::memory_order_acquire) || menuFocus || !visit || !visit->actor ||
       !*visit->actor || !visit->flags)return stop;
    const bool local=*visit->actor==localPed(0);
    bool changed=false;
    for(size_t i=0;i<std::size(restricted);++i){
        const auto before=visit->flags[i];
        if(local)observed[i].fetch_or(before,std::memory_order_relaxed);
        if(before&restricted[i]){
            visit->flags[i]=before&~restricted[i];
            changed=true;
        }
    }
    if(!local){
        if(changed)npcHits.fetch_add(1,std::memory_order_relaxed);
        return stop;
    }
    visits.fetch_add(1,std::memory_order_relaxed);
    if(changed){
        restrictedThisFrame=true;
        areaHits.fetch_add(1,std::memory_order_relaxed);
    }
    return stop;
}
bool __fastcall allowed(uintptr_t entry,int minimum){
    if(original(entry,minimum))return true;
    if(!live.load(std::memory_order_acquire) || menuFocus || !entry)return false;
    for(auto& target:targets){
        if(target.load(std::memory_order_relaxed)==entry){
            hits.fetch_add(1,std::memory_order_relaxed);
            return true;
        }
    }
    return false;
}
template<size_t N>
bool matches(uintptr_t site,const uint8_t (&bytes)[N]){
    uint8_t actual[N];
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(site),actual,N,nullptr) &&
        !std::memcmp(bytes,actual,N);
}
bool bind(uintptr_t base){
    if(original)return image==base;
    auto failed=[](const char* step, MH_STATUS status){
        char line[128];
        snprintf(line,sizeof(line),"F5 free movement: %s failed (%d)",step,int(status));
        shvi::api()->log(line);
        return false;
    };
    if(!base || !matches(base+lookupRva,lookupCode) || !matches(base+testRva,testCode) ||
       !matches(base+refreshRva,refreshCode) || !matches(base+areaRva,areaCode) || !matches(base+queryRva,queryCode) ||
       !matches(base+localRva,localCode) || !matches(base+blendRva,blendCode) || !matches(base+0x40f2f39,visitorCode) ||
       !matches(base+0x40f32cf,replaceCode) || !matches(base+0x40f332e,mergeCode)){
        shvi::api()->log(base?"F5 free movement: incompatible title code":"F5 free movement: missing title image");
        return false;
    }
    const auto status=MH_Initialize();
    if(status!=MH_OK && status!=MH_ERROR_ALREADY_INITIALIZED)return failed("init",status);
    auto site=reinterpret_cast<void*>(base+testRva);
    auto area=reinterpret_cast<void*>(base+areaRva);
    auto result=MH_CreateHook(site,reinterpret_cast<void*>(&allowed),reinterpret_cast<void**>(&original));
    if(result!=MH_OK)return failed("input",result);
    result=MH_CreateHook(area,reinterpret_cast<void*>(&updateArea),reinterpret_cast<void**>(&originalArea));
    if(result!=MH_OK){
        MH_RemoveHook(site);original=nullptr;return failed("area",result);
    }
    localPed=reinterpret_cast<LocalPed>(base+localRva);
    auto query=reinterpret_cast<void*>(base+queryRva);
    result=MH_CreateHook(query,reinterpret_cast<void*>(&queryArea),reinterpret_cast<void**>(&originalQuery));
    if(result!=MH_OK){
        MH_RemoveHook(area);MH_RemoveHook(site);originalArea=nullptr;original=nullptr;localPed=nullptr;return failed("query",result);
    }
    auto blend=reinterpret_cast<void*>(base+blendRva);
    result=MH_CreateHook(blend,reinterpret_cast<void*>(&move),reinterpret_cast<void**>(&originalBlend));
    if(result!=MH_OK){
        MH_RemoveHook(query);MH_RemoveHook(area);MH_RemoveHook(site);
        originalArea=nullptr;original=nullptr;originalQuery=nullptr;localPed=nullptr;return failed("movement",result);
    }
    if((result=MH_EnableHook(blend))!=MH_OK || (result=MH_EnableHook(query))!=MH_OK ||
       (result=MH_EnableHook(area))!=MH_OK || (result=MH_EnableHook(site))!=MH_OK){
        MH_RemoveHook(blend);originalBlend=nullptr;
        MH_RemoveHook(query);originalQuery=nullptr;
        MH_RemoveHook(area);MH_RemoveHook(site);
        originalArea=nullptr;original=nullptr;localPed=nullptr;return failed("activate",result);
    }
    image=base;
    return true;
}
// Context changes can happen before F5 is opened. Re-evaluate already
// bound actions on both edges, using the current masks, never a saved mask.
bool apply(bool on){
    if(!image || (!on && !live.load()))return false;
    __try{
        const auto table=image+tableRva;
        const auto entries=*reinterpret_cast<uintptr_t*>(table+0x48);
        const auto serial=*reinterpret_cast<uint8_t*>(table+0x2785);
        if(on && live.load() && pool==entries && generation==serial)return true;
        live.store(false,std::memory_order_release);
        areaActive=false;
        wantsRun=false;
        restrictedThisFrame=false;
        visits=0;npcHits=0;
        queries=0;runChanges=0;
        for(auto& word:observed)word=0;
        if(!entries || !serial)return false;
        if(on){
            pool=entries;generation=serial;matched=0;hits=0;areaHits=0;
            for(size_t i=0;i<std::size(inputs);++i){
                uint32_t handle{};
                reinterpret_cast<Lookup>(image+lookupRva)(table,&handle,inputs[i]);
                const uint16_t index=uint16_t(handle);
                const bool found=index && uint8_t(handle>>16)==serial;
                targets[i].store(found?entries+stride*index:0,std::memory_order_relaxed);
                if(found)++matched;
            }
            if(!targets[0].load() || !targets[1].load() || !targets[10].load())return false;
            live.store(true,std::memory_order_release);
        }
        if(entries!=pool || generation!=serial)return false;
        const auto minimum=*reinterpret_cast<int*>(image+minimumRva);
        for(auto& target:targets){
            const auto entry=target.load(std::memory_order_relaxed);
            if(!entry)continue;
            const bool bound=(*reinterpret_cast<uint8_t*>(entry+0x158)&2)!=0;
            if(on ? !bound : (bound && !original(entry,minimum)))
                reinterpret_cast<Refresh>(image+refreshRva)(entry,minimum);
        }
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){live=false;return false;}
}
void shutdown(){
    live=false;

    if(image){
        MH_DisableHook(reinterpret_cast<void*>(image+blendRva));
        MH_DisableHook(reinterpret_cast<void*>(image+queryRva));
        MH_DisableHook(reinterpret_cast<void*>(image+areaRva));
        MH_DisableHook(reinterpret_cast<void*>(image+testRva));
    }
}
}

struct Session {
    Ref actor{};
    pedFlags::Override melee,switching,firing,friendly;
    int room{};
    uint64_t mission{};
    bool camera{};
    uint64_t reportAt{};
    uint32_t adjusted{};
    bool attackDown{},inMelee{},shooting{};
    unsigned presses{},meleeStarts{},fireStarts{},running{},jumping{},aiming{},sprints{},jumps{};
    Ref pendingTarget{};
    uint64_t retryAt{},lastEntry{};
    unsigned entries{};
};
Session active{};
bool blocked(Ref actor){
    return shvi::invoke<bool>(selectionBlocked,actor.lo,actor.hi,0);
}
void release(){
    context::apply(false);
    if(exists(active.actor)){
        active.melee.restore(active.actor,pedFlags::disableMelee);
        active.switching.restore(active.actor,pedFlags::blockWeaponSwitching);
        active.firing.restore(active.actor,pedFlags::blockWeaponFire);
        active.friendly.restore(active.actor,pedFlags::canAttackFriendly);
        // A restriction checked in an old scene must not follow the player.
        if(active.adjusted && same(player,active.actor) && state.ready &&
           active.room==n::GET_INTERIOR_FROM_ENTITY(player) && active.mission==state.activeMission.owner &&
           active.camera==n::IS_GAMEPLAY_CAM_RENDERING() && !blocked(player))
            shvi::invoke<void>(limitSelection,player.lo,player.hi,false,0);
    }
    active={};
}
// An accepted PAD action can still fail to start a melee task. Give the
// title the first opportunity, then submit at most one native request for
// the same close target. Never acquire another target during the delay.
bool inReach(Ref other){
    if(same(other,player) || !exists(other))return false;
    const auto origin=n::GET_ENTITY_COORDS(player,false);
    const auto p=n::GET_ENTITY_COORDS(other,false);
    const float dx=p.x-origin.x,dy=p.y-origin.y,dz=p.z-origin.z;
    const float d2=dx*dx+dy*dy;
    if(!(d2>0.01f && d2+dz*dz<=1.75f*1.75f && std::abs(dz)<0.8f))return false;
    const auto f=n::GET_ENTITY_FORWARD_VECTOR(player);
    const float front=dx*f.x+dy*f.y;
    return front>0.f && front*front>=0.75f*d2 && n::IS_ENTITY_A_PED(other) &&
        n::IS_PED_HUMAN(other) && !n::IS_PED_A_PLAYER(other) && !n::IS_ENTITY_DEAD(other) &&
        !n::IS_PED_IN_ANY_VEHICLE(other,true,true,true) && !n::IS_PED_RAGDOLL(other) &&
        n::GET_ROOM_KEY_FROM_ENTITY(other)==n::GET_ROOM_KEY_FROM_ENTITY(player) &&
        n::HAS_ENTITY_CLEAR_LOS_TO_ENTITY(player,other,true,false);
}
Ref closeTarget(){
    alignas(16) Ref target{};
    const auto index=n::GET_PLAYER_INDEX();
    if(n::GET_PLAYER_TARGET_ENTITY(index,shvi_p2u(&target)) ||
       n::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(index,shvi_p2u(&target)))
        return inReach(target)?target:Ref{};
    Ref nearby[512]{},unique{};
    const int count=std::clamp(shvi::world_get_all(SHVI_ENTITY_PED,nearby,512),0,512);
    for(int i=0;i<count;++i){
        if(!inReach(nearby[i]))continue;
        if(unique.lo || unique.hi)return {}; // ambiguous, leave target selection to the game
        unique=nearby[i];
    }
    return unique;
}
void tryEntry(uint64_t now,bool press,bool busy){
    if(!press && !active.retryAt)return;
    if(busy || !context::areaActive || !context::live || !n::IS_GAMEPLAY_CAM_RENDERING() ||
       !n::GET_ROOM_KEY_FROM_ENTITY(player) || n::IS_PED_IN_ANY_VEHICLE(player,true,true,true) ||
       n::IS_PED_RAGDOLL(player) || n::GET_PED_IS_GRAPPLING(player) || n::GET_PED_IS_BEING_GRAPPLED(player) ||
       n::IS_PED_PERFORMING_MELEE_ACTION(player,1,0)){
        active.retryAt=0;return;
    }
    const auto held=worldDisarm::currentHand(player,0);
    if(!held || (held!=0x5595784Fu && held!=n::_GET_DEFAULT_UNARMED_WEAPON_HASH(player))){
        active.retryAt=0;return;
    }
    if(!active.retryAt){
        if(now-active.lastEntry<1200 || !shvi::native_exists("TASK_MELEE"))return;
        active.pendingTarget=closeTarget();
        if(active.pendingTarget.lo || active.pendingTarget.hi)active.retryAt=now+170;
        return;
    }
    if(now<active.retryAt)return;
    const bool expired=now-active.retryAt>250;
    active.retryAt=0;
    if(expired || !inReach(active.pendingTarget))return;
    worldRiot::combat::startMelee(player,active.pendingTarget,worldRiot::combat::melee);
    active.lastEntry=now;++active.entries;
}
void tick(uint64_t now){
    if(!same(active.actor,player))release();
    if(!state.ready || travel || n::IS_ENTITY_DEAD(player) || n::IS_PLAYER_TELEPORT_ACTIVE() ||
       n::IS_PLAYER_SWITCH_IN_PROGRESS() || !n::IS_SCREEN_FADED_IN()){
        release();return;
    }
    if(menuFocus){
        active.retryAt=0;active.attackDown=true;
        context::apply(false);return;
    }
    active.actor=player;
    // No interior, mission, or gameplay-camera test. A scripted camera
    // can be active while the local player still has a playable ped.
    if(!context::apply(true)){
        release();state.anytimeCombat=false;
        say("随时可自由活动已暂停，无法识别当前动作表。");return;
    }
    context::areaActive=context::restrictedThisFrame.exchange(false);
    for(size_t i=0;i<std::size(inputs);++i)
        if(context::targets[i].load())n::ENABLE_CONTROL_ACTION(0,inputs[i],false);
    if(!state.worldRiot)active.friendly.set(player,pedFlags::canAttackFriendly,true);
    active.melee.set(player,pedFlags::disableMelee,false);
    active.switching.set(player,pedFlags::blockWeaponSwitching,false);
    active.firing.set(player,pedFlags::blockWeaponFire,false);
    const bool selectionRestricted=blocked(player);
    if(selectionRestricted){
        shvi::invoke<void>(allowSelection,player.lo,player.hi,false);
        active.room=n::GET_INTERIOR_FROM_ENTITY(player);
        active.mission=state.activeMission.owner;
        active.camera=n::IS_GAMEPLAY_CAM_RENDERING();
        ++active.adjusted;
    }
    // On 1794606036 DISABLE_PLAYER_FIRING (44FE3D0) ignores both
    // arguments and always disables two actions via 451A430 -> 198C8A0.
    // Calling it with false here would undo the input release above.
    // Let the game interpret aim, focus and draw. Never choose equipment for the player.
    const bool down=n::IS_CONTROL_PRESSED(0,inputs[0]) || n::IS_CONTROL_PRESSED(0,inputs[10]);
    const bool engaged=n::IS_PED_IN_MELEE_COMBAT(player) || n::IS_PED_RUNNING_MELEE_TASK(player);
    const bool shooting=n::IS_PED_SHOOTING(player);
    const bool sprinting=n::IS_CONTROL_PRESSED(0,sprint);
    context::wantsRun=sprinting && !down && !engaged && !shooting &&
       n::IS_GAMEPLAY_CAM_RENDERING() && (context::areaActive || n::GET_INTERIOR_FROM_ENTITY(player)) &&
       (std::abs(n::GET_CONTROL_NORMAL(0,action("INPUT_MOVE_UD")))>0.25f ||
        std::abs(n::GET_CONTROL_NORMAL(0,action("INPUT_MOVE_LR")))>0.25f ||
        n::IS_CONTROL_PRESSED(0,action("INPUT_MOVE_UP_ONLY")) ||
        n::IS_CONTROL_PRESSED(0,action("INPUT_MOVE_DOWN_ONLY")) ||
        n::IS_CONTROL_PRESSED(0,action("INPUT_MOVE_LEFT_ONLY")) ||
        n::IS_CONTROL_PRESSED(0,action("INPUT_MOVE_RIGHT_ONLY"))) &&
       !n::IS_PED_IN_ANY_VEHICLE(player,true,true,true) && !n::IS_PED_RAGDOLL(player) &&
       !n::IS_PED_DUCKING(player) && !n::IS_PED_CLIMBING(player) && !n::IS_PED_SWIMMING(player) &&
       !n::IS_CONTROL_PRESSED(0,inputs[1]) && !n::IS_PED_JUMPING(player);
    active.sprints+=sprinting;
    active.jumps+=n::IS_CONTROL_PRESSED(0,jump);
    active.running+=n::IS_PED_RUNNING(player)||n::IS_PED_SPRINTING(player);
    active.jumping+=n::IS_PED_JUMPING(player);
    active.aiming+=n::IS_PLAYER_FREE_AIMING(n::GET_PLAYER_INDEX());
    tryEntry(now,down && !active.attackDown,engaged || shooting);
    active.presses+=down && !active.attackDown;
    active.meleeStarts+=engaged && !active.inMelee;
    active.fireStarts+=shooting && !active.shooting;
    active.attackDown=down;active.inMelee=engaged;active.shooting=shooting;
    if(now>=active.reportAt){
        char line[512];
        snprintf(line,sizeof(line),"F5 anytime combat: room=%08X camera=%d mission=%u melee=%d switching=%d firing=%d selection=%d requests=%u bindings=%u overrides=%u visits=%u areaBypass=%u presses=%u meleeStarts=%u fireStarts=%u entries=%u policy=%08X/%08X/%08X sprintKey=%u jumpKey=%u running=%u jumping=%u aiming=%u npcArea=%u",
            n::GET_ROOM_KEY_FROM_ENTITY(player),n::IS_GAMEPLAY_CAM_RENDERING(),unsigned(state.activeMission.owner!=0),
            n::GET_PED_CONFIG_FLAG(player,pedFlags::disableMelee),
            n::GET_PED_CONFIG_FLAG(player,pedFlags::blockWeaponSwitching),
            n::GET_PED_CONFIG_FLAG(player,pedFlags::blockWeaponFire),blocked(player),active.adjusted,
            context::matched,context::hits.exchange(0),context::visits.exchange(0),
            context::areaHits.exchange(0),active.presses,active.meleeStarts,active.fireStarts,active.entries,
            context::observed[0].exchange(0),context::observed[1].exchange(0),context::observed[2].exchange(0),
            active.sprints,active.jumps,active.running,active.jumping,active.aiming,context::npcHits.exchange(0));
        active.sprints=active.jumps=active.running=active.jumping=active.aiming=0;
        active.presses=active.meleeStarts=active.fireStarts=active.entries=0;
        shvi::api()->log(line);active.reportAt=now+5000;
        snprintf(line,sizeof(line),"F5 free movement: spatialQueries=%u sprintRequests=%u",context::queries.exchange(0),context::runChanges.exchange(0));
        shvi::api()->log(line);
    }
}
void set(bool on){
    if(!on){
        state.anytimeCombat=false;
        release();
        say("随时可自由活动已关闭。");return;
    }
    if(!pedFlags::available() || !shvi::native_exists("ENABLE_CONTROL_ACTION") ||
       !shvi::native_exists(selectionBlocked) || !shvi::native_exists(allowSelection) ||
       !shvi::native_exists(limitSelection) ||
       !shvi::native_exists("GET_CURRENT_PED_WEAPON") ||
       !shvi::native_exists("_GET_DEFAULT_UNARMED_WEAPON_HASH") ||
       !shvi::native_exists("IS_CONTROL_PRESSED")){
        say("自由活动控制接口未就绪。");return;
    }
    if(!context::bind(titleImage.load())){say("自由活动区域规则未就绪。");return;}
    state.anytimeCombat=true;
    say("随时可自由活动已开启。");
}
}
