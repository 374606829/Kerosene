#include "trainer_api.h"
#include "hero_wheel.h"
#include "discoveries.h"
#include "story_nodes.h"
#include "story_phases.h"
#include "event_catalog.h"
#include "safehouses.h"
#include "mission_selector.h"
#include "story_director_binding.h"
#include "story_vehicle.h"
#include "world_speed.h"
#include "simplified_melee.h"
#include "riot_slots.h"
#include "riot_contact.h"
#include "riot_identity.h"
#include "host/include/riot_feedback.h"
#include "reputation.h"
#include "story_plugin.h"
#include <filesystem>
#include <fstream>
#include <windows.h>
#include <intrin.h>
#include <MinHook.h>
#include <shvi/natives_full.hpp>
#include <shvi/vi_ui.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace {
using namespace trainer;
namespace n = shvi::nativedb::all;
using Vec = shvi::nativedb::Vec3;
using Ref = shvi_entity_ref;
struct Owned { Entity info; Ref ref; int owner{}; uint64_t deleteUntil{},nextDelete{}; };
struct Creation {
    Request request;
    Vec position;
    float heading;
    uint64_t deadline, next, task{}, pin{};
    int attempts{},owner{};
    bool requested{};
};
struct Seat {int index; Ref ped;};
struct VehicleTravel {
    Ref vehicle;
    uint64_t model;
    float heading;
    bool surfaceLanding;
    Vec origin{};
    float originHeading{};
    uint64_t movedAt{},nextPoll{};
    std::vector<Seat> occupants;
};
struct Travel {
    Vec dest;
    Ref player;
    uint64_t start;
    bool returning;
    std::optional<VehicleTravel> vehicle;
    bool probeOnFoot{};
    uint64_t nextProbe{};
    const homes::Home* destinationHome{};
};
std::optional<Creation> creation;
std::optional<Travel> travel;
struct InteriorVisit { Vec target,origin; uint64_t start,next; int pin{}; bool streaming{},entered{}; int floorProbe{}; };
std::optional<InteriorVisit> visit;
struct Boarding {Ref vehicle;uint64_t deadline;};
std::optional<Boarding> boarding;
using StoryReplay=int(__cdecl*)(int);
StoryReplay hotelReplay{},witchReplay{};
using WatchChapter=int(__cdecl*)(uint32_t);
using ActiveChapter=uintptr_t(__cdecl*)(uint32_t*,uint32_t*,uint32_t*,bool*);
WatchChapter watchChapter{};
ActiveChapter activeChapter{};
using ReplayScope=int(__cdecl*)(uint64_t,uint64_t,uint32_t,int);
using ReplayInstance=void(__cdecl*)(uint32_t,bool);
using BackseatPlaying=bool(__cdecl*)();
BackseatPlaying backseatPlaying{};
using VehicleScene=int(__cdecl*)(uint32_t);
ReplayScope replayScope{};
ReplayInstance replayInstance{};
VehicleScene vehicleScene{};
struct ActorEncounter {
    const char* name;
    uint32_t character;
    Vec entrance;
};
constexpr ActorEncounter westWitch{"西村女巫",0xBE9A5A62u,{-3276.1262f,-3252.879f,1.07f,0}};
struct StoryEntry { int id; Ref content; StoryReplay* replay; const Discovery* discovery{}; const ActorEncounter* encounter{}; const StoryNode* node{}; };
constexpr Ref westHamletLocal{0x424DFFB235E7B14Full,0x2FB6D42C14DF72B5ull};
constexpr StoryEntry storyEntries[]{
    {1,{0x11DA795B3490929Bull,0xD88CFFCE855FD7B4ull},nullptr},
    {2,{0x11D98E6C7FAB8215ull,0x26F9818995AF2C85ull},&hotelReplay},
    {3,westHamletLocal,&witchReplay,nullptr,&westWitch},
};
struct EventRun {
    int id,phase,hour,minute;
    bool wasPaused;
    Vec origin;
    uint64_t stepAt,start;
    uint64_t lastTrace{};
    unsigned hotelStep{};
    bool sawSceneEffect{};
    StoryEntry story{};
    bool enabledHere{},releasedForReload{};
    bool requestedAtSite{},actorWalk{},introduced{},scriptedVoice{};
    uint64_t actorWalkAt{},actorMissingSince{},lastActorLog{},instanceSeen{};
    bool preparingOnFoot{},sceneArmed{},scopeArmed{};
    bool natural{},sharedProgram{};
    const CatalogEvent* catalog{};
    uint64_t launchStage{},nextScopePoll{};
    bool loadingShape{},waitingForGround{};
    int leverOption{-1};
    unsigned presses{};
    uint64_t nextPress{},focusUntil{};
    bool hotelArmed{},hotelSealed{},hotelMapOn{},hotelMapOff{},exitSwung{},walkingOut{};
    uint64_t nextHotelPoll{};
    uint32_t hotelCueTime{};
    uint64_t loanVehicleId{};
    Ref storyVehicle{},previousVehicle{};
    bool watchingMission{};
    const StoryPhase* selectedPhase{};
    bool chapterEntered{};
    uint32_t observedChapter{};
    uint64_t chapterSelectedAt{},nextChapterCheck{},nextChapterRequest{};
    uint64_t siteRequestTime{};
    bool directorAttempted{};
};
std::optional<EventRun> event;
// Retain the original catalogue command, including its stage and mode.
// Catalog aliases can resolve to the same native event ID.
struct EventSwitch {
    Request next;
    uint64_t started, resumeAfter{}, walkAgain{};
    bool returning{}, stairs{}, walking{};
};
std::optional<EventSwitch> eventSwitch;
bool eventDestination(Action action){
    return action==Action::Event || action==Action::NaturalEvent ||
           action==Action::VisitInterior || action==Action::EventSite;
}
StoryNode catalogNode{};
StoryPhase catalogPhase{};
struct ReturnLocation { Vec position; Ref vehicle{}; float heading{}; };
std::optional<ReturnLocation> returnPoint;
std::vector<Owned> entities;
Ref player{};
uint64_t nextId = 1, lastSweep{};
Snapshot state{}, published{};
std::atomic_uintptr_t titleImage{};
std::mutex mailbox;
std::optional<Request> queued;
std::atomic_bool menuFocus{};
struct PhysiqueRequest { unsigned character; int preset; uint64_t deadline; };
std::optional<PhysiqueRequest> physiqueRequest;
using WatchMissionBranches=int(__cdecl*)(int);
using ReadMissionBranch=uintptr_t(__cdecl*)(mission::Active*);
WatchMissionBranches watchMissionBranches{};
ReadMissionBranch readMissionBranch{};
using SetDecisionRules=int(__cdecl*)(uint32_t,uint32_t,int);
SetDecisionRules setDecisionRules{};
uint64_t nextMissionBranchBind{};
struct MissionBranchRequest {
    const mission::Route* route;
    uint32_t owner;
};
std::optional<MissionBranchRequest> missionBranchRequest;
bool same(Ref a, Ref b) { return a.lo == b.lo && a.hi == b.hi; }
bool exists(Ref r) { return (r.lo || r.hi) && n::DOES_ENTITY_EXIST(r); }
uint64_t model(Ref r) { return shvi::invoke<uint64_t>(shvi::sdk::EngineHash("GET_ENTITY_MODEL"), r.lo, r.hi); }
bool typeMatches(const char* native, uint64_t key) {
    return (shvi::invoke<uint64_t>(shvi::sdk::EngineHash(native), key) & 255) != 0;
}
using PreferOwner=void(__cdecl*)();
using PreferInstance=void(__cdecl*)(uint32_t);
using HasOwner=int(__cdecl*)();
PreferOwner preferOwner{};
PreferInstance preferInstance{};
HasOwner hasOwner{};
using PullOption=int(__cdecl*)();
int pullOption(){
    static PullOption read=[]{
        const auto host=GetModuleHandleW(L"gta6-mod-sdk.dll");
        return host?reinterpret_cast<PullOption>(GetProcAddress(host,"trainer_malibu_pull_option")):nullptr;
    }();
    return read?read():-1;
}
uint32_t pullInput(int option){
    return option<0?0:static_cast<uint32_t>(shvi::invoke<uint64_t>(shvi::sdk::EngineHash("_0x53D9A003883D029E"),option));
}
bool pressLever(int option,bool focus=false) {
    using Press=int(__cdecl*)(int,int);
    static auto press=reinterpret_cast<Press>(GetProcAddress(GetModuleHandleW(L"gta6-mod-sdk.dll"),"trainer_press_malibu_lever"));
    return press && press(option,focus);
}
void say(const char* message) {
    snprintf(state.message, sizeof(state.message), "%s", message);
    ++state.revision;
    shvi::api()->log(message);
}
void publish() {
    state.count = static_cast<int>(entities.size());
    for (int i=0; i<state.count; ++i) state.owned[i]=entities[i].info;
    state.switchingEvent=eventSwitch.has_value();
    state.busy = state.switchingEvent || state.checkpointPending || state.pendingHero || creation.has_value() || travel.has_value() || boarding.has_value() || physiqueRequest.has_value() || (visit && !visit->entered) ||
        std::any_of(entities.begin(),entities.end(),[](const Owned& o){return o.deleteUntil!=0;});
    state.canReturn = returnPoint.has_value();
    std::lock_guard lock(mailbox);
    published = state;
    published.busy |= queued.has_value();
}
Vec ahead(float distance) {
    auto p=n::GET_ENTITY_COORDS(player,true), d=n::GET_ENTITY_FORWARD_VECTOR(player);
    p.x+=d.x*distance; p.y+=d.y*distance; p.z+=0.15f;
    return p;
}
float distance2(Vec a,Vec b) {
    float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
    return x*x+y*y+z*z;
}
void releaseTask() {
    if(creation && creation->pin) shvi::script_object_unpin(creation->pin);
    if(creation && creation->requested) shvi::invoke<void>(shvi::sdk::EngineHash("SET_MODEL_AS_NO_LONGER_NEEDED"),creation->request.key);
    creation.reset();
}
// ABI of the stock 1794606036 wrappers' Task<T>. A pin holds it until completion.
template<class Result>
bool readTask(uint64_t task, Result* ref, unsigned* status) {
    __try {
        auto p=reinterpret_cast<const unsigned char*>(task);
        *status=p[0x12];
        memcpy(ref,p+0x28,sizeof(*ref));
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void stepCreation(uint64_t now) {
    auto& c=*creation;
    if(now>=c.deadline) {
        char log[160];snprintf(log,sizeof(log),"F5 spawn timeout model=%016llX attempts=%d pinned=%d",c.request.key,c.attempts,c.pin!=0);
        shvi::api()->log(log);releaseTask();say("等待生成超时，未取得实体。");return;
    }
    if(now<c.next) return;
    if(!c.task) {
        if(!c.requested){
            shvi::invoke<void>(shvi::sdk::EngineHash("REQUEST_MODEL"),c.request.key,0);
            c.requested=true;
        }
        // The stock async wrapper also streams its asset. Some story-only models never
        // report loaded to a different script owner even when their wrapper can create them.
        if(!c.attempts && now+88000<c.deadline && !typeMatches("HAS_MODEL_LOADED",c.request.key)){c.next=now+100;return;}
        c.owner=hasOwner?hasOwner():0;
        if(preferOwner && hasOwner && !c.owner){preferOwner();return;}
        const bool vehicle=c.request.action==Action::Vehicle, object=c.request.action==Action::Object;
        uint64_t args[13]{};
        auto xy=shvi_f2u(c.position.x)|(shvi_f2u(c.position.y)<<32);
        args[0]=c.request.key;
        if(vehicle) {
            args[3]=0xFFFFFFFF00000000ull; args[4]=xy; args[5]=shvi_f2u(c.position.z);
            args[6]=shvi_f2u(c.heading); args[7]=1ull<<16; args[8]=1ull<<40;
            args[10]=shvi_f2u(-1.f)<<32;
        } else {
            args[1]=xy; args[2]=shvi_f2u(c.position.z);
            if(!object) { args[3]=shvi_f2u(c.heading); args[6]=1; args[10]=1; }
        }
        const uint32_t wrapper=vehicle?0xFFFFFF01u:object?0x1BE38u:0x18247u;
        ++c.attempts;
        if(shvi::script_function_call(0x48391B87u,wrapper,args,object?10:13,&c.task,1)!=SHVI_OK || !c.task) {
            releaseTask(); say(vehicle?"车辆创建接口拒绝请求，请用工作区启动器进入故事模式。":"当前故事脚本未受理创建。"); return;
        }
        if(shvi::script_object_pin(c.task,&c.pin)!=SHVI_OK || !c.pin) {
            releaseTask(); say("无法保持生成任务，已停止本次请求。"); return;
        }
    }
    Ref ref{}; unsigned status{};
    if(!readTask(c.task,&ref,&status)) { releaseTask(); say("生成任务已失效。"); return; }
    if(status==5 && exists(ref) && model(ref)==c.request.key) {
        if(distance2(c.position,n::GET_ENTITY_COORDS(ref,false))>900) {
            releaseTask(); say("返回的实体不在放置点附近，未接管。"); return;
        }
        bool preview=c.request.value!=0;
        if(preview)n::FREEZE_ENTITY_POSITION(ref,true);
        entities.push_back({{nextId++,c.request.key,c.request.action,preview,false,preview},ref,c.owner});
        Vec lo{},hi{};
        shvi::invoke<void>(shvi::sdk::EngineHash("GET_MODEL_DIMENSIONS"),c.request.key,shvi_p2u(&lo),shvi_p2u(&hi));
        auto& item=entities.back().info;
        item.width=hi.x-lo.x;item.length=hi.y-lo.y;item.height=hi.z-lo.z;
        char line[160];snprintf(line,sizeof(line),"F5 created model=%016llX ref=%llX:%llX attempts=%d",item.model,ref.lo,ref.hi,c.attempts);shvi::api()->log(line);
        releaseTask(); say("已在身边生成，已核对模型并加入本次实体。"); return;
    }
    if(status==5 && !(ref.lo||ref.hi)) {
        if(c.attempts>=90) {
            releaseTask(); say("游戏拒绝此模型或当前位置，未生成。"); return;
        }
        shvi::script_object_unpin(c.pin); c.pin=0; c.task=0; c.next=now+170+(c.attempts*37)%141;
    } else c.next=now+50;
}
void startCreation(Request r,uint64_t now) {
    auto api=shvi::api();
    if(entities.size()>=capacity) { say("本次实体已满，请先清理。"); return; }
    if(!SHVI_API_HAS(api,script_object_unpin) || !api->script_object_pin || !api->script_object_unpin || !api->script_function_call) {
        say("当前 ScriptHook 缺少原生实体创建接口。"); return;
    }
    if(!r.key || !typeMatches(r.action==Action::Object?"IS_MODEL_VALID":
                            r.action==Action::Vehicle?"IS_MODEL_A_VEHICLE":"IS_MODEL_A_PED",r.key)) {
        say("游戏未将这个标识识别为所选类型的模型。"); return;
    }
    Vec position=ahead(r.action==Action::Vehicle?7.f:3.5f);
    float heading=n::GET_ENTITY_HEADING(player);
    creation=Creation{r,position,heading,now+90000,now};
    say("正在请求原生模型与实体…"); stepCreation(now);
}
bool current(const Owned& o) { return exists(o.ref) && model(o.ref)==o.info.model && !same(player,o.ref); }
bool eraseEntity(Owned& o) {
    if(!current(o)) return true;
    if(o.info.kind==Action::Vehicle && same(o.ref,n::GET_VEHICLE_PED_IS_USING(player,false))) return false;
    Ref ref=o.ref;
    if(o.info.kind==Action::Vehicle) n::DELETE_VEHICLE(shvi_p2u(&ref));
    else if(o.info.kind==Action::Object) n::DELETE_OBJECT(shvi_p2u(&ref));
    else n::DELETE_PED(shvi_p2u(&ref));
    return !exists(o.ref);
}
bool queueDelete(Owned& o,uint64_t now) {
    if(o.info.kind==Action::Vehicle && same(o.ref,n::GET_VEHICLE_PED_IS_USING(player,false)))return false;
    o.deleteUntil=now+8000;o.nextDelete=now;
    return true;
}
void stepDeletes(uint64_t now) {
    bool expired=false,removed=false;
    for(auto it=entities.begin();it!=entities.end();){
        if(!it->deleteUntil){++it;continue;}
        if(!current(*it)){it=entities.erase(it);removed=true;continue;}
        if(now>=it->deleteUntil){it->deleteUntil=0;expired=true;++it;continue;}
        if(now<it->nextDelete){++it;continue;}
        if(preferOwner && hasOwner){
            int owner=hasOwner();
            if(!owner || (owner!=it->owner && it->deleteUntil-now>2500)){preferOwner();++it;continue;}
        }
        it->nextDelete=now+250;
        if(eraseEntity(*it)){it=entities.erase(it);removed=true;}else ++it;
    }
    if(expired)say("部分实体仍被游戏占用，已保留在管理列表。");
    else if(removed && std::none_of(entities.begin(),entities.end(),[](const Owned& o){return o.deleteUntil!=0;}))
        say(entities.empty()?"本次生成实体已清理。":"已确认所选实体离开世界。");
}
void manage(Request r) {
    if(r.action==Action::RemoveAll) {
        bool occupied=false;
        for(auto& o:entities)if(!queueDelete(o,GetTickCount64()))occupied=true;
        say(occupied?"正在清理，其余实体将保留玩家乘坐的车辆。":"正在清理并核对实体是否已离开世界。");return;
    }
    auto it=std::find_if(entities.begin(),entities.end(),[&](auto& o){return o.info.id==r.key;});
    if(it==entities.end() || !current(*it)) { say("实体已离开当前世界。"); return; }
    switch(r.action) {
    case Action::DriverSeat:{
        if(it->info.kind!=Action::Vehicle){say("当前实体不是载具。");break;}
        if(exists(n::GET_VEHICLE_PED_IS_USING(player,false)) || !n::IS_VEHICLE_SEAT_FREE(it->ref,-1)){
            say("请先下车，并选择驾驶位空闲的载具。");break;
        }
        if(it->info.frozen){n::FREEZE_ENTITY_POSITION(it->ref,false);it->info.frozen=false;it->info.preview=false;}
        n::SET_PED_INTO_VEHICLE(player,it->ref,-1);
        boarding=Boarding{it->ref,GetTickCount64()+4000};say("等待游戏确认驾驶位。");break;
    }
    case Action::Remove:
        say(queueDelete(*it,GetTickCount64())?"正在移除并核对实体。":"请先离开要删除的车辆。");
        break;
    case Action::Move: n::SET_ENTITY_COORDS(it->ref,ahead(4),false,false,false,false,-1.f); say("已请求移动到玩家面前。"); break;
    case Action::Distance: n::SET_ENTITY_COORDS(it->ref,ahead(float(std::clamp(r.value,2,12))),false,false,false,false,-1.f);say("预览距离已调整。");break;
    case Action::Keep: it->info.preview=false;it->info.frozen=false;n::FREEZE_ENTITY_POSITION(it->ref,false);say("已保留此实体并结束预览。");break;
    case Action::Turn: n::SET_ENTITY_HEADING(it->ref,n::GET_ENTITY_HEADING(it->ref)+0.523599f); say("已旋转 30°。"); break;
    case Action::Freeze:
        it->info.frozen=!it->info.frozen; n::FREEZE_ENTITY_POSITION(it->ref,it->info.frozen); say(it->info.frozen?"已冻结。":"已解除冻结。"); break;
    case Action::Follow:
        if(it->info.kind!=Action::Ped) { say("仅人形角色支持跟随。"); break; }
        it->info.following=!it->info.following;
        if(it->info.following) n::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(it->ref,player,{1,-2,0,0},2,-1,1.5f,true,false,false,false,false);
        else n::CLEAR_PED_TASKS(it->ref,true,true);
        say(it->info.following?"已下达跟随任务。":"已解除跟随。"); break;
    default: break;
    }
}
// Retail story000_script.rpf: GhostHotel at 0x03e00000, Malibu at 0x046bc000.
// Only the original director may produce the effect checked here. The trainer never plays it.
constexpr Vec hotelStreet{-654.15f,638.29f,3.91f,0}, hotelHall{-650.f,658.14f,8.72f,0},
    hotelStairs{-652.41f,660.77f,9.34f,0}, reactor{-1584.61f,-3592.16f,8.88f,0}, club{1300,1600,300,0};
constexpr Vec reactorLeverApproach{-1587.64f,-3593.88f,8.14f,0};
constexpr float leverHeading=5.142f; // Radians at the tested approach to the left of the reactor door.
constexpr Vec reactorApproach{-1583.30f,-3594.f,8.f,0}; // Content catalog TriggerPosition
bool contentEnabled(Ref content) {
    return shvi::invoke<bool>(shvi::sdk::EngineHash("_0x4EF42D5028285F5F"),content.lo,content.hi);
}
void enableContent(Ref content,bool enable) {
    shvi::invoke<void>(shvi::sdk::EngineHash("_0x7467DC6EF5A16C74"),content.lo,content.hi,enable?1u:0u);
}
void requestContent(Ref content) {
    shvi::invoke<void>(shvi::sdk::EngineHash("_0x2BAF357063FBEB02"),content.lo,content.hi);
}
// gamemodes::14831B can request the newly enabled GUID in the same frame.
// Request once after streaming so the original director has its local population.
void requestAtSite(EventRun& e) {
    if(e.requestedAtSite)return;
    requestContent(e.story.content);
    e.requestedAtSite=true;
    e.siteRequestTime=GetTickCount64();
}
enum class DirectorResult { Wait, Refused, Acquired, Unavailable };
DirectorResult callStoryDirector(Ref guid,uint64_t& instance) {
    using Resolve=uintptr_t(__cdecl*)(uint32_t*);
    static const auto resolve=reinterpret_cast<Resolve>(GetProcAddress(GetModuleHandleW(L"gta6-mod-sdk.dll"),"trainer_story_launcher"));
    uint32_t owner{};
    const auto launcher=resolve?resolve(&owner):0;
    if(!launcher || !hasOwner || !preferOwner)return DirectorResult::Unavailable;
    if(!owner || static_cast<uint32_t>(hasOwner())!=owner){
        if(preferInstance)preferInstance(owner);else preferOwner();
        return DirectorResult::Wait;
    }
    const uint64_t args[]{launcher,guid.lo,guid.hi};
    const auto status=shvi::script_function_call(director::program,director::start,args,3,&instance,1);
    if(status!=SHVI_OK)return DirectorResult::Unavailable;
    return instance?DirectorResult::Acquired:DirectorResult::Refused;
}
DirectorResult callVehicleStory(Ref guid,Ref vehicle,uint64_t& instance) {
    static const auto start=reinterpret_cast<StartVehicleStory>(
        GetProcAddress(GetModuleHandleW(L"gta6-mod-sdk.dll"),"trainer_start_vehicle_story"));
    const auto* api=shvi::api();
    if(!start || !hasOwner || !preferInstance || !SHVI_API_HAS(api,script_function_call))return DirectorResult::Unavailable;
    const Vec position=n::GET_ENTITY_COORDS(vehicle,false);
    if(!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))return DirectorResult::Unavailable;
    const VehicleStoryArgument arg{{position.x,position.y,position.z,position.w},vehicle.lo,vehicle.hi};
    uint32_t owner{};
    const auto result=start(hasOwner(),&owner,guid.lo,guid.hi,&arg,api->script_function_call,&instance);
    if(result==VehicleStoryResult::AwaitOwner){
        if(owner)preferInstance(owner);
        return DirectorResult::Wait;
    }
    if(result==VehicleStoryResult::Started){
        char line[176];
        snprintf(line,sizeof(line),"F5 vehicle story %016llX:%016llX instance=%llu vehicle=%016llX:%016llX",
                 guid.hi,guid.lo,instance,vehicle.hi,vehicle.lo);
        shvi::api()->log(line);
        return DirectorResult::Acquired;
    }
    return result==VehicleStoryResult::Refused?DirectorResult::Refused:DirectorResult::Unavailable;
}
uint64_t contentInstance(Ref content) {
    uint64_t instance{};
    return shvi::invoke<bool>(shvi::sdk::EngineHash("_0x21B255C247FD2A6A"),content.lo,content.hi,&instance)?instance:0;
}
uint64_t launchAtSite(EventRun& e,uint64_t now) {
    auto instance=contentInstance(e.story.content);
    if(instance){e.requestedAtSite=true;return instance;}
    if(e.directorAttempted)return 0;
    requestAtSite(e);
    if(now<e.siteRequestTime)return 0;
    const auto result=callStoryDirector(e.story.content,instance);
    e.directorAttempted=result==DirectorResult::Acquired;
    if(result!=DirectorResult::Wait)e.siteRequestTime=now+1000;
    return instance;
}
void movePlayer(Vec v) { n::SET_ENTITY_COORDS(player,v,false,false,false,false,-1.f); }
void streamTo(Vec v) { n::START_PLAYER_TELEPORT(n::GET_PLAYER_INDEX(),v,n::GET_ENTITY_HEADING(player),false,true,true,false,false,false); }
// Authored volume centres may be above unloaded interiors. Only place the player on a verified floor.
std::optional<Vec> floorAt(Vec target,int& probe) {
    Vec from=target,to=target,point{},normal{};
    from.z+=0.85f;to.z-=2.3f;
    int hit{};Ref hitEntity{};
    if(!probe) {
        n::REQUEST_COLLISION_AT_COORD(target);
        probe=n::START_SHAPE_TEST_LOS_PROBE(from,to,1,player,7);
        return {};
    }
    int result=n::GET_SHAPE_TEST_RESULT(probe,shvi_p2u(&hit),shvi_p2u(&point),shvi_p2u(&normal),shvi_p2u(&hitEntity),false);
    if(result==1) return {};
    probe=0;
    if(result!=2 || !hit || normal.z<0.5f || !std::isfinite(point.z) || point.z<to.z || point.z>from.z) return {};
    point.z+=0.9f;
    return point;
}
void closeVisit() {
    if(!visit)return;
    if(visit->streaming)n::NEW_LOAD_SCENE_STOP();
    if(visit->pin)n::UNPIN_INTERIOR(visit->pin);
    visit.reset();
}
void stepVisit(uint64_t now) {
    auto& v=*visit;
    if(v.entered){
        if(distance2(n::GET_ENTITY_COORDS(player,true),v.target)>2500)closeVisit();
        return;
    }
    if(now-v.start>18000){closeVisit();say("游戏未载入俱乐部地面，已保留出发位置。");return;}
    if(!v.floorProbe && now<v.next)return;
    v.next=now+450;
    if(!v.pin){
        int room=n::GET_INTERIOR_AT_COORDS(v.target);
        if(room && n::IS_VALID_INTERIOR(room)){v.pin=room;n::PIN_INTERIOR_IN_MEMORY(room);}
    }
    if(v.pin && !n::IS_INTERIOR_READY(v.pin))return;
    auto floor=floorAt(v.target,v.floorProbe);
    if(!floor)return;
    returnPoint=ReturnLocation{v.origin};
    movePlayer(*floor);
    if(v.streaming){n::NEW_LOAD_SCENE_STOP();v.streaming=false;}
    v.entered=true;
    say("已进入 Malibu 原版场地预览，可从菜单返回。");
}
void endEvent(bool restoreWorld) {
    if(!event)return;
    if(event->scopeArmed && replayScope)replayScope(0,0,0,-1);
    if(event->sceneArmed && vehicleScene)vehicleScene(0);
    if(event->watchingMission && watchChapter)watchChapter(0);
    if(event->id==2 && (event->phase==2 || event->walkingOut) && exists(player))n::CLEAR_PED_TASKS(player,false,false);
    if(event->actorWalk && exists(player))n::CLEAR_PED_TASKS(player,false,false);
    if(event->loadingShape)n::NEW_LOAD_SCENE_STOP();
    if(!event->natural && event->story.replay && *event->story.replay)(*event->story.replay)(0);
    if(event->releasedForReload && !event->enabledHere)enableContent(event->story.content,true);
    if(event->enabledHere)enableContent(event->story.content,false);
    if(restoreWorld && !event->natural){
        if(event->hotelSealed)n::SET_CLOCK_TIME(event->hour,event->minute,0,false);
        if(event->wasPaused && event->id==2)n::PAUSE_CLOCK(true,false);
    }
    event.reset();state.event=state.phase=0;
}
bool eventEffect(int id) {
    // Stage IG2 in the Malibu program and the timed hotel audio cue each
    // play an explicit stack ID, irrespective of the localized effect name.
    return n::_ANIMPOSTFX_IS_STACKHASH_PLAYING(id==1?0x29F64A90u:0xFE45B902u);
}
void requestEventSwitch(const Request& next,uint64_t now){
    if(eventSwitch){
        eventSwitch->next=next;
        say("已更新切换目标，离场后将启动最后选择的彩蛋。");
        return;
    }
    eventSwitch=EventSwitch{next,now};
    say("正在退出当前彩蛋，返程后将自动启动所选内容。");
}
void returnFromEvent(uint64_t now){
    endEvent(true);
    closeVisit();
    if(n::IS_PLAYER_TELEPORT_ACTIVE())n::STOP_PLAYER_TELEPORT();
    if(returnPoint){
        streamTo(returnPoint->position);
        travel=Travel{returnPoint->position,player,now,true};
    }
}
void activateEvent(uint64_t now);
const StoryPhase* resolvePhase(const EventRun& e,uint64_t stage){
    const auto* s=e.catalog?eventStage(*e.catalog,stage):nullptr;
    if(!s)return nullptr;
    const auto& d=e.catalog->record;
    if(const auto* placed=storyPhase(d.program,stage))return placed;
    catalogPhase={d.program,s->key,0,s->name,d.x,d.y,d.z,0};
    return &catalogPhase;
}
void beginEvent(const Request& request,uint64_t now) {
    int id=request.value;
    const auto stage=request.key;
    const bool natural=request.action==Action::NaturalEvent;
    const auto* raw=catalogEvent(id);
    if(raw)id=eventCommand(*raw);
    if(!eventSwitch && event && event->natural && natural && event->id==id && stage && event->catalog && eventStage(*event->catalog,stage)){
        event->launchStage=stage;event->chapterEntered=false;
        say("正在等待原版剧情自然进入所选章节。");return;
    }
    if(!eventSwitch && event && !event->natural && !natural && stage && event->id==id && event->watchingMission && event->requestedAtSite){
        const auto previous=event->selectedPhase?event->selectedPhase->stage:0u;
        const auto* phase=resolvePhase(*event,stage);
        if(!phase){say("当前任务未登记这个章节。");return;}
        if(phase->stage==previous && !event->chapterEntered){
            say("正在等待原版控制器切换到这个章节。");return;
        }
        event->selectedPhase=phase;
        event->chapterEntered=false;
        event->chapterSelectedAt=now;
        event->nextChapterCheck=now;
        event->nextChapterRequest=now;
        say("正在向当前原版任务请求章节。");return;
    }
    StoryEntry selected{};
    if(const auto* node=storyNode(id)){
        const auto& d=node->record;
        selected={id,{d.guidLo,d.guidHi},nullptr,&d,nullptr,node};
    }else if(raw && id>=catalogBase){
        const auto& d=raw->record;
        selected={id,{d.guidLo,d.guidHi},nullptr,&d};
    }else if(id>=100 && id-100<static_cast<int>(std::size(discoveries))){
        auto& d=discoveries[id-100];
        if(d.name==0xCED76548){id=2;selected=storyEntries[1];}
        else selected={id,{d.guidLo,d.guidHi},nullptr,&d};
    }else{
        auto it=std::find_if(std::begin(storyEntries),std::end(storyEntries),[id](const StoryEntry& s){return s.id==id;});
        if(it==std::end(storyEntries)){say("无法识别这个事件。");return;}
        selected=*it;
    }
    const auto* catalog=raw?raw:catalogGuid(selected.content.lo,selected.content.hi);
    if(stage && (!catalog || !eventStage(*catalog,stage))){
        say("这个原版入口没有登记所选章节。");return;
    }
    if(event && !eventSwitch && event->id==id && event->natural==natural && !stage && !event->launchStage){
        say("这个彩蛋已在运行。");return;
    }
    if(event || visit || eventSwitch){requestEventSwitch(request,now);return;}
    if(!n::IS_SCREEN_FADED_IN() || n::IS_PLAYER_TELEPORT_ACTIVE()){say("请等待故事画面转场结束后再启动。");return;}
    if(!natural && id<=2 && eventEffect(id)){say("原版彩蛋效果已经在运行。");return;}
    Vec origin=n::GET_ENTITY_COORDS(player,true);
    event=EventRun{id,1,n::GET_CLOCK_HOURS(),n::GET_CLOCK_MINUTES(),state.paused,origin,now,now};
    event->story=selected;
    event->catalog=catalog;
    if(event->catalog && event->catalog->stageCount){
        const auto pg=event->catalog->record.program;
        event->sharedProgram=std::any_of(std::begin(catalogEvents),std::end(catalogEvents),[&](const auto& other){
            return &other!=event->catalog && other.record.program==pg;
        });
    }
    if(!selected.node && selected.discovery && event->catalog && event->catalog->stageCount){
        const auto& d=*selected.discovery;
        catalogNode={id,StoryGroup::Catalog,d.label,d.label,d,0,StorySite::Authored};
        event->story.node=&catalogNode;
    }
    event->natural=natural;
    event->launchStage=stage;
    if(natural){
        if(event->catalog && event->catalog->stageCount && watchChapter && activeChapter)
            event->watchingMission=watchChapter(event->catalog->record.program)==1;
        const auto* location=event->catalog?&event->catalog->record:selected.discovery;
        if(selected.node && selected.node->site==StorySite::PlayerVehicle && event->catalog){
            // Vehicle follow-ups have no absolute location. The original initial
            // encounter in the same family supplies the approach point.
            for(const auto& related:catalogEvents)if(related.family==event->catalog->family &&
                related.type==event->catalog->type && (related.record.x || related.record.y || related.record.z)){
                location=&related.record;break;
            }
        }
        returnPoint=ReturnLocation{origin};state.event=id;state.phase=1;
        if(selected.encounter)streamTo(selected.encounter->entrance);
        else if(id==2)streamTo(hotelStreet);
        else if(location && (location->x||location->y||location->z))
            n::START_PLAYER_TELEPORT(n::GET_PLAYER_INDEX(),{location->x,location->y,location->z,0},
                n::GET_ENTITY_HEADING(player),exists(n::GET_VEHICLE_PED_IS_USING(player,false)),true,true,false,false,false);
        say("已选择原版条件，到场后由游戏自然判定。");return;
    }
    const auto vehicle=n::GET_VEHICLE_PED_IS_USING(player,false);
    if(id<=3 && exists(vehicle)){
        event->preparingOnFoot=true;returnPoint=ReturnLocation{origin};state.event=id;state.phase=1;
        n::TASK_LEAVE_VEHICLE(player,vehicle,16,{},0,0);
        say("正在下车，随后自动启动所选彩蛋。");return;
    }
    activateEvent(now);
}
void activateEvent(uint64_t now) {
    const int id=event->id;
    const auto origin=event->origin;
    const auto stage=event->launchStage;
    auto* entry=&event->story;
    const auto* meta=event->catalog?&event->catalog->record:entry->discovery;
    const int hour=meta && !withinStoryHours(event->hour,meta->startHour,meta->endHour)?meta->startHour:-1;
    if(!replayScope || !replayScope(entry->content.lo,entry->content.hi,meta?meta->program:0,hour)){
        endEvent(false);say("当前版本无法启用彩蛋的原版预约接口。");return;
    }
    event->scopeArmed=true;
    if(entry->replay && !*entry->replay){
        endEvent(false);say("此脚本版本无法启用原版重放条件。");return;
    }
    // The host can still know the previous streamed-out script here. Arm its
    // link callback now, then require a matching live program at the hotel.
    if(entry->replay)(*entry->replay)(1);
    if(event->catalog && event->catalog->stageCount){
        if(stage){
            const auto* phase=resolvePhase(*event,stage);
            if(!phase || !watchChapter || !activeChapter || contentInstance(entry->content) ||
               watchChapter(phase->program)!=1){
                endEvent(false);say("无法为新实例选择该阶段，请检查是否已有同一剧情正在运行。");return;
            }
            event->watchingMission=true;
            event->selectedPhase=phase;
            event->chapterSelectedAt=now;
        }else if(watchChapter && activeChapter){
            event->watchingMission=watchChapter(meta->program)==1;
        }
    }
    if(entry->node){
        returnPoint=ReturnLocation{origin};state.event=id;state.phase=1;
        const auto& node=*entry->node;
        if(node.site==StorySite::Authored){
            const auto& d=node.record;
            const auto* checkpoint=event->selectedPhase;
            const Vec position=checkpoint?Vec{checkpoint->x,checkpoint->y,checkpoint->z,0}:Vec{d.x,d.y,d.z,0};
            if(position.x || position.y || position.z)n::START_PLAYER_TELEPORT(n::GET_PLAYER_INDEX(),position,checkpoint?checkpoint->heading:n::GET_ENTITY_HEADING(player),
                exists(n::GET_VEHICLE_PED_IS_USING(player,false)),true,true,false,false,false);
        }else{
            if(contentInstance(entry->content)){endEvent(false);say("同一车辆剧情正在运行。");return;}
            event->sceneArmed=true;
            if(!vehicleScene || vehicleScene(node.record.program)<0){
                endEvent(false);say("车辆剧情脚本与本版的演出入口不匹配。");return;
            }
            event->storyVehicle=n::GET_VEHICLE_PED_IS_USING(player,false);
            const bool hasCar=exists(event->storyVehicle);
            const auto car=event->storyVehicle;
            const bool needRearSeat=node.record.program==0xB72410B4;
            const bool suitable=hasCar && n::IS_VEHICLE_DRIVEABLE(car,false,false) &&
                (!needRearSeat || (n::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(car)>=3 && n::IS_VEHICLE_SEAT_FREE(car,2))) &&
                (same(n::GET_PED_IN_VEHICLE_SEAT(car,-1),player) || n::IS_VEHICLE_SEAT_FREE(car,-1));
            if(!suitable){
                event->storyVehicle={};
                if(creation){endEvent(false);say("请等待当前实体生成后再调用车辆节点。");return;}
                event->loanVehicleId=nextId;
                event->previousVehicle=car;
                startCreation({Action::Vehicle,0x4A107770FE63D53Aull},now);
                if(hasCar)n::TASK_LEAVE_VEHICLE(player,car,16,{},0,0);
            }else if(!same(n::GET_PED_IN_VEHICLE_SEAT(car,-1),player))n::SET_PED_INTO_VEHICLE(player,car,-1);
        }
        say("正在准备原版剧情节点。");return;
    }
    event->enabledHere=!contentEnabled(entry->content);
    if(!entry->encounter && event->enabledHere)enableContent(entry->content,true);
    if(!entry->encounter)shvi::api()->log(event->enabledHere?"F5 story content activated by GUID":"F5 story content already active");
    returnPoint=ReturnLocation{origin};state.event=id;state.phase=1;
    if(state.paused && id==2)n::PAUSE_CLOCK(false,false);
    if(id==1){
        event->phase=state.phase=0;
        say("已启用 Malibu 剧情，等待原版调度器。");
    }else if(id==2){
        if(distance2(origin,hotelStreet)<62500.f){
            // The local eligibility volume is edge-triggered. Both the old
            // controller and the player must leave before starting a new visit.
            enableContent(entry->content,false);event->releasedForReload=true;
            event->phase=state.phase=0;
            streamTo({-2352.71f,-5522.37f,7.02f,0});
            say("正在离开酒店触发范围，等待原版重放。");
        }else{
            streamTo(hotelStreet);say("已启用酒店剧情，正在载入街口。");
        }
    }else if(entry->encounter){
        if(contentInstance(entry->content)){
            enableContent(entry->content,false);event->releasedForReload=true;
            event->phase=state.phase=0;
            Vec outside=entry->encounter->entrance;outside.x+=430.f;streamTo(outside);
            say("正在退出上一次遭遇的原版范围。");
        }else{
            streamTo(entry->encounter->entrance);say("正在载入西村的原版女巫初遇。");
        }
    }else{
        const auto& d=*entry->discovery;
        Vec target{d.x,d.y,d.z,0};
        if(d.shapePosition){
            event->waitingForGround=true;
            event->loadingShape=n::NEW_LOAD_SCENE_START_SPHERE(target,95.f,0);
            n::REQUEST_COLLISION_AT_COORD(target);
        }else if(d.x || d.y || d.z)
            n::START_PLAYER_TELEPORT(n::GET_PLAYER_INDEX(),target,n::GET_ENTITY_HEADING(player),
                exists(n::GET_VEHICLE_PED_IS_USING(player,false)),true,true,false,false,false);
        say("已向原版调度器请求发现事件，等待实例回读。");
    }
}
Ref storyActor(uint32_t name) {
    auto character=n::VI_GET_PERSISTENT_CHARACTER(name);
    if(!(character.lo||character.hi) || !n::_IS_PERSISTENT_CHARACTER_VALID(character) ||
       static_cast<uint32_t>(n::VI_GET_PERSCHAR_CHARACTER_HASH(character))!=name)return {};
    auto ped=n::_GET_PERSCHAR_PED_INDEX(character);
    return exists(ped)?ped:Ref{};
}
void approachActor(EventRun& e,Ref actor,Vec location,float gap,uint64_t now) {
    auto face=n::GET_ENTITY_FORWARD_VECTOR(actor);
    Vec stand{location.x+face.x*gap,location.y+face.y*gap,location.z,0};
    n::TASK_GO_TO_COORD_ANY_MEANS(player,stand,1.f,{},false,0x104083u,-1.f);
    e.actorWalk=true;e.actorWalkAt=now;
}
void stepActorEncounter(EventRun& e,Vec pos,uint64_t now) {
    const auto& scene=*e.story.encounter;
    auto announce=[&](const char* status){
        char message[220];
        snprintf(message,sizeof(message),"%s%s",scene.name,status);
        say(message);
    };
    if(now-e.lastTrace<300)return;
    e.lastTrace=now;
    if(!e.introduced && now-e.start>110000){
        endEvent(true);say("本次未确认存活角色在场开口，可返回出发点。");return;
    }
    if(n::IS_PLAYER_TELEPORT_ACTIVE() || !n::IS_SCREEN_FADED_IN())return;
    auto instance=contentInstance(e.story.content);
    if(e.phase==0){
        if(distance2(pos,scene.entrance)>365.f*365.f && !instance){
            streamTo(scene.entrance);e.phase=state.phase=1;
        }
        return;
    }
    if(e.phase==1 && distance2(pos,scene.entrance)<350.f*350.f){
        if(!contentEnabled(e.story.content))enableContent(e.story.content,true);
        if(!instance)instance=launchAtSite(e,now);
        else e.requestedAtSite=true;
    }
    auto actor=storyActor(scene.character);
    const bool alive=exists(actor) && !n::IS_ENTITY_DEAD(actor);
    Vec loc=alive?n::GET_ENTITY_COORDS(actor,true):Vec{};
    auto dist=alive?distance2(pos,loc):1.e12f;
    const bool voiced=alive && n::IS_SCRIPTED_SPEECH_PLAYING(actor);
    const bool playerVoice=n::IS_ANY_SPEECH_PLAYING(player);
    const bool animation=alive && n::IS_ENTITY_PLAYING_ANIM_SCENE(actor,31,{});
    if(e.phase==1 && instance && alive && dist<100.f*100.f){
        e.phase=state.phase=2;e.instanceSeen=instance;e.stepAt=now;
        approachActor(e,actor,loc,2.6f,now);
        announce("已到场，正在接近。");
    }
    if(e.instanceSeen && instance==e.instanceSeen && alive){
        e.actorMissingSince=0;
        e.scriptedVoice|=voiced;
        if(e.actorWalk && (now-e.actorWalkAt>12000 || (now-e.actorWalkAt>3500 && dist<10.f))){
            n::CLEAR_PED_TASKS(player,false,false);e.actorWalk=false;
            n::TASK_TURN_PED_TO_FACE_ENTITY(player,actor,900,0.f,0.f,0.f);
        }
        if(!e.introduced && !e.actorWalk && dist<36.f && e.scriptedVoice && n::IS_ENTITY_ON_SCREEN(actor)){
            e.introduced=true;e.phase=state.phase=3;
            if(e.story.replay && *e.story.replay)(*e.story.replay)(0);
            announce("初遇已触发。可以自行交谈或离开。");
        }
    }else if(e.instanceSeen){
        if(!e.actorMissingSince)e.actorMissingSince=now;
        // Idle view can suppress both gameplay camera and input flags until the next key.
        // Once both the original instance and its actor have left, this event owns no input.
        if(now-e.actorMissingSince>2500 && instance!=e.instanceSeen && !alive){
            const bool met=e.introduced;
            endEvent(true);
            say(met?"原版遭遇已结束，可返回出发点。":"原版实例已退出，本次未确认角色初遇。");return;
        }
    }
    if(distance2(pos,scene.entrance)>400.f*400.f && e.instanceSeen){
        endEvent(true);say("已离开女巫遭遇范围，可返回出发点。");return;
    }
    if(now-e.lastActorLog>=1000){
        e.lastActorLog=now;
        char msg[380];
        snprintf(msg,sizeof(msg),"F5 encounter %08X phase=%d instance=%llu alive=%d speech=%d line=%08X playerVoice=%d animated=%d onscreen=%d actor=%.1f,%.1f,%.1f player=%.1f,%.1f,%.1f clock=%02d:%02d",
            scene.character,e.phase,static_cast<unsigned long long>(instance),alive,voiced,alive?n::_GET_LAST_PLAYED_SPEECH_FOR_PED(actor):0,playerVoice,animation,alive&&n::IS_ENTITY_ON_SCREEN(actor),loc.x,loc.y,loc.z,pos.x,pos.y,pos.z,n::GET_CLOCK_HOURS(),n::GET_CLOCK_MINUTES());
        shvi::api()->log(msg);
    }
}
void stepHotel(EventRun& e,Vec pos,uint64_t now) {
    constexpr auto door=shvi::sdk::EngineHash("_0xB8F41C8FCC445A9F");
    constexpr auto locked=shvi::sdk::EngineHash("_0x3ADEA79DDF95AD81");
    constexpr auto areaState=shvi::sdk::EngineHash("_0xD27A19DCD53DA5DB");
    constexpr uint32_t active=uint32_t(shvi::sdk::EngineHash("active"));
    constexpr uint32_t inactive=uint32_t(shvi::sdk::EngineHash("inactive"));
    const auto elapsed=now-e.stepAt;
    if(now<e.nextHotelPoll)return;
    e.nextHotelPoll=now+250;
    if(n::IS_PLAYER_TELEPORT_ACTIVE() || !n::IS_SCREEN_FADED_IN()){
        if(now-e.start>120000 && e.phase<=3){endEvent(true);say("酒店载入超时，可返回出发地点。");}
        return;
    }
    if(!e.phase){
        if(elapsed>65000){endEvent(true);say("上一次酒店剧情尚未卸载，可返回出发点。");return;}
        if(elapsed<3000 || distance2(pos,hotelStreet)<62500.f || contentInstance(e.story.content))return;
        enableContent(e.story.content,true);
        if(!contentEnabled(e.story.content))return;
        e.releasedForReload=false;e.hotelStep=0;
        streamTo(hotelStreet);e.phase=state.phase=1;e.stepAt=now;
        say("酒店旧实例已退出，正在启动原版重放。");return;
    }
    auto entryDoor=shvi::invoke<uint64_t>(door,0xE97F9E7Au);
    auto exitDoor=shvi::invoke<uint64_t>(door,0x1484315Du);
    bool entryLocked=entryDoor && shvi::invoke<bool>(locked,entryDoor);
    bool exitLocked=exitDoor && shvi::invoke<bool>(locked,exitDoor);
    float exitRatio=exitDoor?shvi::invoke<float>(shvi::sdk::EngineHash("_0x568293CB26F4DBBC"),exitDoor):0.f;
    auto map=shvi::invoke<uint32_t>(areaState,0xB27D9FDCu);
    auto instance=contentInstance(e.story.content);
    if(e.phase==1 && distance2(pos,hotelStreet)<=2000)instance=launchAtSite(e,now);
    bool effect=eventEffect(e.id);
    if(now-e.lastTrace>=1200){
        auto cam=n::GET_FINAL_RENDERED_CAM_COORD();
        char s[310];snprintf(s,sizeof(s),"F5 hotel phase=%d instance=%llu doors=%llX/%llX locked=%d/%d exitRatio=%.3f map=%08X effect=%d interior=%d pos=%.2f,%.2f,%.2f camera=%.2f,%.2f,%.2f clock=%02d:%02d",
            e.phase,static_cast<unsigned long long>(instance),static_cast<unsigned long long>(entryDoor),static_cast<unsigned long long>(exitDoor),
            entryLocked,exitLocked,exitRatio,map,effect,n::GET_INTERIOR_FROM_ENTITY(player),pos.x,pos.y,pos.z,cam.x,cam.y,cam.z,n::GET_CLOCK_HOURS(),n::GET_CLOCK_MINUTES());
        shvi::api()->log(s);e.lastTrace=now;
    }
    if(e.phase<5 && now-e.start>160000){endEvent(true);say("未观察到完整的酒店开门、异变和离场顺序，可返回出发地点。");return;}
    if(e.phase==1){
        if(distance2(pos,hotelStreet)>2000 || !instance || elapsed<2000)return;
        if(!hotelReplay || hotelReplay(1)!=1){endEvent(true);say("酒店已观看条件与当前游戏版本不匹配。");return;}
        n::TASK_GO_TO_COORD_ANY_MEANS(player,hotelHall,1.6f,{},false,0x104083u,-1.f);
        e.phase=2;e.stepAt=now;say("已找到酒店原版实例，正在步行进入楼梯。");
    }else if(e.phase==2){
        if(exitLocked)e.hotelArmed=true;
        if(!e.hotelStep && e.hotelArmed && distance2(pos,hotelHall)<6.f){
            n::TASK_GO_TO_COORD_ANY_MEANS(player,hotelStairs,1.f,{},false,0x104083u,-1.f);
            e.hotelStep=1;e.stepAt=now;
        }else if(e.hotelArmed && entryLocked && exitLocked && distance2(pos,hotelStairs)<16.f){
            n::CLEAR_PED_TASKS(player,false,false);
            n::SET_ENTITY_HEADING(player,3.14f);
            shvi::invoke<void>(shvi::sdk::EngineHash("_0xE18B647351886512"),0.f,0.f,1.f,0u);
            e.hotelSealed=true;e.phase=3;e.stepAt=now;
        }else if(elapsed>30000 && !e.presses){
            // A blocked ambient pedestrian can occupy the nav link. The engine's
            // streaming transfer can enter the same authored volume on a loaded floor.
            streamTo(e.hotelStep?hotelStairs:hotelHall);
            ++e.presses;e.stepAt=now;
        }
    }else if(e.phase==3){
        if(entryLocked && exitLocked)e.hotelSealed=true;
        if(e.hotelSealed && effect && !e.sawSceneEffect){
            e.sawSceneEffect=true;e.hotelCueTime=uint32_t(n::GET_GAME_TIMER());
            shvi::api()->log("F5 hotel original sound and picture cue");
        }
        if(e.sawSceneEffect && map==active){e.hotelMapOn=true;e.phase=4;e.stepAt=now;say("酒店墙面异变已出现，原版演出进行中。");}
    }else if(e.phase==4){
        if(e.hotelMapOn && map==inactive)e.hotelMapOff=true;
        if(e.hotelMapOff && !exitLocked && std::abs(exitRatio)>0.04f)e.exitSwung=true;
        if(e.exitSwung && exitDoor && !exitLocked && !effect && uint32_t(n::GET_GAME_TIMER())-e.hotelCueTime>=23000){
            e.phase=5;e.stepAt=now;say("原版演出结束，出口门已解锁，可步行离开。");
        }
    }else if(e.phase==5){
        const bool outdoors=pos.z<6.f && (distance2(pos,hotelStairs)>900.f || pos.y<650.f);
        if(outdoors && (!e.walkingOut || distance2(pos,hotelStreet)<8.f) &&
           n::GET_INTERIOR_FROM_ENTITY(player)==0 && n::IS_GAMEPLAY_CAM_RENDERING()){
            shvi::api()->log("F5 hotel left building after original exit unlocked");
            endEvent(true);say("已从酒店离开，时钟已恢复。");return;
        }
    }
    state.phase=e.phase;
}
bool stepChapter(EventRun& e,uint64_t now) {
    if(e.selectedPhase && e.requestedAtSite && !e.chapterEntered && now>=e.nextChapterCheck){
        uint32_t owner{},current{},pending{};
        bool canSwitch{};
        const auto mission=activeChapter(&owner,&current,&pending,&canSwitch);
        uint64_t delay=100;
        if(mission && current!=e.observedChapter){
            char line[128];snprintf(line,sizeof(line),"F5 original mission=%08X current=%08X queued=%08X owner=%u",
                e.selectedPhase->program,current,pending,owner);shvi::api()->log(line);
            e.observedChapter=current;
        }
        if(mission && current==e.selectedPhase->stage){
            e.chapterEntered=true;
            say("原版控制器已进入所选章节，正在等待现场演出。");
        }else if(mission && canSwitch && !pending && !(e.sceneArmed && current==0xDA8F5F53u) &&
                 now>=e.nextChapterRequest && owner && hasOwner && preferOwner){
            if(static_cast<uint32_t>(hasOwner())!=owner){
                if(preferInstance)preferInstance(owner);else preferOwner();
                delay=0;
            }
            else{
                const uint64_t args[]{mission,e.selectedPhase->stage,0,0,0};
                uint64_t accepted{};
                const auto status=shvi::script_function_call(director::mission,director::transition,args,5,&accepted,1);
                if(status!=SHVI_OK){endEvent(true);say("原版章节调用未执行。");return false;}
                uint32_t after{},next{},actualOwner{};
                bool available{};
                activeChapter(&actualOwner,&after,&next,&available);
                char line[180];snprintf(line,sizeof(line),"F5 live chapter %08X -> %08X owner=%u accepted=%llu current=%08X queued=%08X",
                    current,e.selectedPhase->stage,owner,static_cast<unsigned long long>(accepted),after,next);shvi::api()->log(line);
                e.nextChapterRequest=now+(accepted?1500:750);
                delay=0;
            }
        }
        e.nextChapterCheck=now+delay;
        if(!e.chapterEntered && now-e.chapterSelectedAt>150000){
            endEvent(true);say("原版任务未进入所选章节，可返回出发地点。");return false;
        }
    }
    return true;
}
void stepEvent(uint64_t now) {
    auto& e=*event;auto pos=n::GET_ENTITY_COORDS(player,true);
    if(e.natural){
        if(now<e.nextScopePoll)return;
        e.nextScopePoll=now+500;
        const auto instance=contentInstance(e.story.content);
        if(e.watchingMission && replayInstance)replayInstance(static_cast<uint32_t>(instance),e.sharedProgram);
        if(e.watchingMission && e.launchStage && !e.chapterEntered){
            uint32_t owner{},current{},pending{};bool ready{};
            if(activeChapter(&owner,&current,&pending,&ready) && current==e.launchStage){
                e.chapterEntered=true;say("原版任务已自然进入所选章节。");
            }
        }
        if(instance && !e.instanceSeen){e.instanceSeen=instance;e.phase=state.phase=4;say("原版条件已满足，游戏已创建事件实例。");}
        else if(!instance && e.instanceSeen){endEvent(false);say("原版事件实例已退出。");}
        return;
    }
    if(e.preparingOnFoot){
        if(!exists(n::GET_VEHICLE_PED_IS_USING(player,false)) && n::IS_SCREEN_FADED_IN() && !n::IS_PLAYER_TELEPORT_ACTIVE()){
            e.preparingOnFoot=false;e.start=e.stepAt=now;activateEvent(now);
        }else if(now-e.start>15000){endEvent(false);say("游戏未完成下车，已结束本次请求。");}
        return;
    }
    if(e.scopeArmed && e.catalog && (e.watchingMission || e.catalog->record.startHour>=0) && replayInstance && now>=e.nextScopePoll){
        replayInstance(static_cast<uint32_t>(contentInstance(e.story.content)),e.sharedProgram);e.nextScopePoll=now+150;
        if(e.sceneArmed && !e.sawSceneEffect && backseatPlaying && backseatPlaying()){
            e.sawSceneEffect=true;e.phase=state.phase=4;
            shvi::api()->log("F5 original IG6 rear-seat animation scene started");
            say("女鬼后座的原版演出已开始播放。");
        }
    }
    if(e.sceneArmed && vehicleScene(e.story.node->record.program)<0){
        endEvent(true);say("原版车辆演出入口校验失败。");return;
    }
    if(e.id==1 && e.phase>=1 && e.phase<=3 && distance2(pos,reactor)<2000 &&
       !n::IS_PLAYER_TELEPORT_ACTIVE() && n::IS_SCREEN_FADED_IN())launchAtSite(e,now);
    if(!stepChapter(e,now))return;
    if(e.id==2){stepHotel(e,pos,now);return;}
    if(e.story.encounter){stepActorEncounter(e,pos,now);return;}
    if(e.story.discovery){
        if(const auto* node=e.story.node;node && !e.requestedAtSite){
            if(now-e.start>95000){
                const bool vehicle=node->site==StorySite::PlayerVehicle;
                endEvent(true);say(vehicle?"未能取得车辆或原版车辆事件调度器。":"未能准备节点所需的场地。");return;
            }
            if(n::IS_PLAYER_TELEPORT_ACTIVE() || !n::IS_SCREEN_FADED_IN())return;
            if(now<e.siteRequestTime)return;
            if(node->site==StorySite::Authored){
                const auto& d=node->record;
                const auto* checkpoint=e.selectedPhase;
                const Vec target=checkpoint?Vec{checkpoint->x,checkpoint->y,checkpoint->z,0}:Vec{d.x,d.y,d.z,0};
                if((target.x || target.y || target.z) && (std::hypot(pos.x-target.x,pos.y-target.y)>65.f || std::abs(pos.z-target.z)>8.f))return;
            }else if(e.storyVehicle.lo || e.storyVehicle.hi){
                if(!exists(e.storyVehicle) || !same(e.storyVehicle,n::GET_VEHICLE_PED_IS_USING(player,false))){
                    endEvent(true);say("已离开触发时的车辆，本次调用已取消。");return;
                }
            }else{
                if(creation)return;
                const auto it=std::find_if(entities.begin(),entities.end(),[&](const Owned& o){return o.info.id==e.loanVehicleId;});
                if(it==entities.end() || !current(*it)){
                    endEvent(true);say("未取得可用车辆，车辆节点已取消。");return;
                }
                const auto occupied=n::GET_VEHICLE_PED_IS_USING(player,false);
                if(!same(occupied,it->ref)){
                    if(exists(occupied) && same(occupied,e.previousVehicle))return;
                    if(exists(occupied) || !n::IS_VEHICLE_SEAT_FREE(it->ref,-1)){
                        endEvent(true);say("车辆已更换或驾驶位被占用，本次调用已取消。");return;
                    }
                    n::SET_PED_INTO_VEHICLE(player,it->ref,-1);
                    return;
                }
                e.storyVehicle=occupied;
            }
            if(node->site==StorySite::PlayerVehicle){
                if(!n::IS_PED_SITTING_IN_VEHICLE(player,e.storyVehicle))return;
                static const auto registeredOwner=reinterpret_cast<VehicleStoryOwner>(
                    GetProcAddress(GetModuleHandleW(L"gta6-mod-sdk.dll"),"trainer_vehicle_story_owner"));
                if(!registeredOwner || !hasOwner || !preferInstance){
                    endEvent(true);say("当前版本无法调用原版车辆事件服务。");return;
                }
                const auto owner=registeredOwner();
                if(!owner)return;
                if(static_cast<uint32_t>(hasOwner())!=owner){preferInstance(owner);return;}
            }
            if(!contentEnabled(e.story.content)){e.enabledHere=true;enableContent(e.story.content,true);}
            // Let an existing original instance retain its own script state.
            auto acquired=contentInstance(e.story.content);
            if(acquired && node->site==StorySite::PlayerVehicle){
                endEvent(true);say("同一车辆事件已在运行，请在结束后重新调用。");return;
            }
            if(!acquired){
                const auto result=node->site==StorySite::PlayerVehicle?callVehicleStory(e.story.content,e.storyVehicle,acquired):
                                                                       callStoryDirector(e.story.content,acquired);
                if(result==DirectorResult::Wait)return;
                if(result==DirectorResult::Refused){e.siteRequestTime=now+1000;return;}
                if(result==DirectorResult::Unavailable){
                    const bool vehicle=node->site==StorySite::PlayerVehicle;
                    endEvent(true);say(vehicle?"原版车辆参数提交失败。":"当前故事会话无法执行调度器调用。");return;
                }
            }
            e.requestedAtSite=true;
            e.start=now;
            if(e.selectedPhase)e.chapterSelectedAt=now;
            char trace[180];snprintf(trace,sizeof(trace),"F5 node=%d content=%08X program=%08X export=%08X offset=%06X original director returned=%llu",
                node->id,node->record.name,node->record.program,node->record.entry,node->offset,static_cast<unsigned long long>(acquired));shvi::api()->log(trace);
            say(node->site==StorySite::PlayerVehicle?"原版车辆事件已受理，等待现场演出。":"原版调度器已受理，等待现场剧情。");
        }
        if(e.phase==1 && now-e.start>90000){
            endEvent(true);say("原版调度器未创建实例，可返回出发地。");return;
        }
        if(!e.story.node && e.phase==1 && !e.waitingForGround &&
           !n::IS_PLAYER_TELEPORT_ACTIVE() && n::IS_SCREEN_FADED_IN())launchAtSite(e,now);
        if(now-e.lastTrace<1000 || n::IS_PLAYER_TELEPORT_ACTIVE())return;
        e.lastTrace=now;
        bool missionRunning=false;
        if(e.watchingMission && activeChapter){
            uint32_t owner{},current{},pending{};
            bool canSwitch{};
            missionRunning=activeChapter(&owner,&current,&pending,&canSwitch)!=0;
            if(missionRunning && !e.selectedPhase && current!=e.observedChapter){
                char line[128];snprintf(line,sizeof(line),"F5 native program=%08X entered chapter=%08X owner=%u",
                    e.story.node->record.program,current,owner);shvi::api()->log(line);
                snprintf(line,sizeof(line),"原版任务当前章节 %08X。",current);say(line);
                e.observedChapter=current;
            }
        }
        if(e.waitingForGround){
            const auto& d=*e.story.discovery;
            Vec point{},center{d.x,d.y,d.z,0};
            n::REQUEST_COLLISION_AT_COORD(center);
            if(n::GET_SAFE_COORD_FOR_PED(center,true,shvi_p2u(&point),16) &&
               std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z) &&
               std::hypot(point.x-center.x,point.y-center.y)<20.f && std::abs(point.z-center.z)<90.f){
                if(e.loadingShape){n::NEW_LOAD_SCENE_STOP();e.loadingShape=false;}
                e.waitingForGround=false;streamTo(point);
            }else if(now-e.start>5000){
                // Wetland and wilderness volumes can have no pedestrian navmesh.
                // Use the same collision-loading transfer as authored coordinates.
                if(e.loadingShape){n::NEW_LOAD_SCENE_STOP();e.loadingShape=false;}
                e.waitingForGround=false;streamTo(center);
                say("已定位地图触发区，正在由游戏载入当地地形。");
            }
            return;
        }
        auto instance=contentInstance(e.story.content);
        if(instance)e.actorMissingSince=0;
        if(instance && e.phase==1){
            char line[150];snprintf(line,sizeof(line),"F5 discovery %08X program=%08X entry=%08X instance=%llu",
                e.story.discovery->name,e.story.discovery->program,e.story.discovery->entry,static_cast<unsigned long long>(instance));
            shvi::api()->log(line);e.phase=state.phase=4;say("已读到原版实例，现场演出尚未核验。");
        }else if(e.phase==4 && !instance){
            if(e.story.node){
                if(e.watchingMission){
                    if(missionRunning){e.actorMissingSince=0;return;}
                    // A returned reservation and the mission's later callback
                    // have independent lifetimes. Keep listening for the latter.
                    if(!e.observedChapter && now-e.start<90000)return;
                }
                if(!e.actorMissingSince)e.actorMissingSince=now;
                if(now-e.actorMissingSince<12000)return;
            }
            const bool storyNodeEnded=e.story.node!=nullptr;
            const bool played=e.sceneArmed && e.sawSceneEffect;
            endEvent(true);say(played?"女鬼原版演出已播放，任务实例已退出。":storyNodeEnded?"剧情调度实例已退出，本次未确认指定演出。":"原版发现事件实例已退出。");
        }
        return;
    }
    const uint64_t elapsed=now-e.stepAt;
    if(e.phase<4 && !e.sawSceneEffect && now-e.start>150000){endEvent(true);say("未等到原版事件接管，可返回出发地点。");return;}
    if(!e.phase){
        if(elapsed>=6000 && n::IS_SCREEN_FADED_IN() && !n::IS_PLAYER_TELEPORT_ACTIVE()){
            streamTo(reactorApproach);e.stepAt=now;e.phase=state.phase=1;
            say("正在载入 2 号反应堆。");
        }
        return;
    }
    if(now-e.lastTrace>=3000){
        char s[190];snprintf(s,sizeof(s),"F5 event=%d phase=%d pos=%.2f,%.2f,%.2f interior=%d fade=%d effect=%d",e.id,e.phase,pos.x,pos.y,pos.z,
            n::GET_INTERIOR_FROM_ENTITY(player),n::IS_SCREEN_FADED_OUT(),eventEffect(e.id));shvi::api()->log(s);e.lastTrace=now;
        if(e.id==1){
            auto cam=n::GET_FINAL_RENDERED_CAM_COORD();
            auto instance=contentInstance(e.story.content);
            int opt=pullOption();
            snprintf(s,sizeof(s),"F5 Malibu instance=%d/%llu hour=%d wanted=%d option=%d input=%08X heading=%.1f gameplayCamera=%d camera=%.2f,%.2f,%.2f",
                int(instance!=0),static_cast<unsigned long long>(instance),n::GET_CLOCK_HOURS(),n::GET_PLAYER_WANTED_LEVEL(player),opt,pullInput(opt),n::GET_ENTITY_HEADING(player),
                n::IS_GAMEPLAY_CAM_RENDERING(),cam.x,cam.y,cam.z);
            shvi::api()->log(s);
        }
    }
    if(e.phase<4 && eventEffect(e.id))e.sawSceneEffect=true;
    if(e.phase==1){
        if(elapsed>45000){endEvent(true);say("事件区域载入超时，可从菜单返回出发点。");return;}
        if(elapsed<2000 || n::IS_PLAYER_TELEPORT_ACTIVE() || !n::IS_SCREEN_FADED_IN())return;
        if(distance2(pos,reactor)>2000)return;
        e.phase=2;e.stepAt=now;say("已抵达 2 号反应堆，正在尝试原版拉杆。");
    } else if(e.phase==2) {
        if(elapsed>=16000 && n::IS_SCREEN_FADED_IN()){
            n::START_PLAYER_TELEPORT(n::GET_PLAYER_INDEX(),reactorLeverApproach,leverHeading,false,true,true,false,false,false);
            e.phase=3;e.stepAt=now;
        }
    } else if(e.phase==3) {
        // The script creates the lever only after both its animation assets are ready.
        if(!e.sawSceneEffect && elapsed>=5000 && elapsed<90000 &&
            distance2(pos,reactorLeverApproach)<4.f && n::IS_SCREEN_FADED_IN() && !n::IS_PLAYER_TELEPORT_ACTIVE()){
            int option=pullOption();
            if(e.leverOption<0 && pullInput(option)==0xF2BB78BB){
                e.leverOption=option;
                n::SET_ENTITY_HEADING(player,leverHeading);
                // The switch is on the left side of the door. This is the stock gameplay camera,
                // looking back toward the switch from the same side as the verified pull.
                shvi::invoke<void>(shvi::sdk::EngineHash("_0xE18B647351886512"),shvi_f2u(1.08f),shvi_f2u(-0.08f),shvi_f2u(1.f),0u);
                pressLever(option,true);
                e.focusUntil=now+3000;e.nextPress=now+3850;
            }else if(option==e.leverOption && option>=0 && now<e.focusUntil){
                n::SET_CONTROL_VALUE_NEXT_FRAME(0,0xF84FA74F,1.f); // INPUT_AIM
            }else if(option>=0 && option==e.leverOption && now>=e.nextPress && e.presses<4){
                ++e.presses;e.nextPress=now+3500;
                if(pressLever(option)){
                    shvi::api()->log("F5 Malibu sent local interact button");
                    if(e.presses==1)say("已按下原版拉杆交互键。");
                }else if(e.presses==1)say("已找到原版拉杆，当前输入配置需要手柄 Y 确认。");
            }
        }
        if(e.sawSceneEffect && n::IS_SCREEN_FADED_IN() &&
           (distance2(pos,club)<2500 || distance2(n::GET_FINAL_RENDERED_CAM_COORD(),club)<2500)) {
            e.phase=4;e.stepAt=now;say("游戏已自行转场到 Malibu。");
        } else if(!e.sawSceneEffect && elapsed>90000u){
            endEvent(true);
            say("未检测到 Malibu 原版转场，可返回出发地点。");return;
        }
    } else if(e.phase==4 && elapsed>3000) {
        constexpr Vec malibuExit{1832.477f,1568.216f,5.771f,0};
        bool outside=!eventEffect(1) && distance2(pos,malibuExit)<10000 && n::IS_GAMEPLAY_CAM_RENDERING();
        if(outside && n::IS_SCREEN_FADED_IN()){
            if(e.id==1){
                const auto vehicle=n::GET_VEHICLE_PED_IS_USING(player,false);
                char result[160];
                snprintf(result,sizeof(result),"F5 Malibu original exit pos=%.2f,%.2f,%.2f vehicle=%016llX",
                    pos.x,pos.y,pos.z,static_cast<unsigned long long>(exists(vehicle)?model(vehicle):0));
                shvi::api()->log(result);
            }
            endEvent(true);say("已离开彩蛋区域，可返回出发地点。");return;
        }
    }
    state.phase=e.phase;
}
#include "vehicle_travel.inl"
#include "world_ped_flags.inl"
#include "world_disarm.inl"
#include "world_speed.inl"
#include "world_riot.inl"
#include "native_features.inl"
#include "fitness.inl"
#include "vehicle_access.inl"
#include "mission_branches.inl"
#include "story_plugins.inl"
#include "mission_checkpoints.inl"
#include "hero_switch.inl"
#include "mission_selection.inl"
#include "world_safehouses.inl"
#include "world_anytime_combat.inl"
#include "world_building_access.inl"
#include "world_map_reveal.inl"
#include "hero_wheel.inl"
void execute(Request r,uint64_t now) {
    char trace[96];snprintf(trace,sizeof(trace),"F5 command %u key=%016llX",static_cast<unsigned>(r.action),r.key);shvi::api()->log(trace);
    if(checkpointAction(r.action)){checkpoints::begin(r,now);return;}
    if(r.action==Action::SwitchHero){
        // Reject the legacy shortcut even if an old menu DLL is still loaded.
        if(r.value){say("请更新 F5 菜单以使用原生主角切换。");return;}
        heroSwitch::begin(r.key,now);return;
    }
    if(r.action==Action::SimplifiedMelee){
        const auto result=trainer::melee::setEnabled(r.value!=0,titleImage.load());
        state.simplifiedMelee=result.enabled;
        say(result.message);
        return;
    }
    if(r.action==Action::MapReveal){mapReveal::set(r.value!=0);return;}
    if(r.action==Action::IntactSafehouses && !r.value){safehouses::set(false);return;}
    if(r.action==Action::BuildingAccess && !r.value){buildingAccess::set(false);return;}
    if(r.action==Action::AnytimeCombat && !r.value){anytimeCombat::set(false);return;}
    if(r.action==Action::WorldRiot && !r.value){worldRiot::set(false);return;}
    if(r.action==Action::RiotFriendlyFaction){worldRiot::setFriends(r.value!=0);return;}
    if(!state.ready) { say("请先进入可操控角色的故事模式。"); return; }
    if(r.action<=Action::Object) { startCreation(r,now); return; }
    switch(r.action) {
    case Action::MissionBranch: selectMissionBranch(r);break;
    case Action::MissionLaunch: startMissionLaunch(r,now);break;
    case Action::MissionStopRequest:
        if(missionLaunch && !missionLaunch->reservation){
            if(missionLaunch->streaming && n::IS_PLAYER_TELEPORT_ACTIVE())n::STOP_PLAYER_TELEPORT();
            finishMissionLaunch("已停止请求任务载入。");
        }else if(missionLaunch) say("原版已接管任务，请使用游戏内的退出任务。");
        break;
    case Action::MinigameSuccess: toggleMinigameSuccess(r.value!=0);break;
    case Action::WorldDisarm: worldDisarm::set(r.value!=0);break;
    case Action::WorldHeavyWeapons: worldDisarm::setHeavy(r.value!=0);break;
    case Action::WorldTrafficMultiplier: worldSpeed::set(r.x);break;
    case Action::IntactSafehouses: safehouses::set(true);break;
    case Action::BuildingAccess: buildingAccess::set(true);break;
    case Action::AnytimeCombat: anytimeCombat::set(true);break;
    case Action::WorldRiot:
        if(state.anytimeCombat)anytimeCombat::release();
        worldRiot::set(true);break;
    case Action::KeyClone:vehicleAccess::toggle(r.value!=0);break;
    case Action::FitnessRead: case Action::FitnessSet:
        if(event || visit || !n::IS_GAMEPLAY_CAM_RENDERING()){say("请在自由活动时操作人物属性。");break;}
        fitnessRuntime::command(r);break;
    case Action::PhysiqueSet:
        if(event || visit || !n::IS_GAMEPLAY_CAM_RENDERING()){say("请在自由活动时切换体型。");break;}
        if(r.key>=std::size(fitness::characters) || r.value<0){
            say("原版体型选项无效。");break;
        }
        physiqueRequest=PhysiqueRequest{static_cast<unsigned>(r.key),r.value,now+3000};
        say("正在等待原版体型服务。");break;
    case Action::NativeFeature:features::command(r,now);break;
    case Action::KillStats: case Action::KillClear: case Action::KillLock:
    case Action::CharacterRead:
        reputation::command(r,state,say);break;
    case Action::ProfileCold: case Action::ProfileBest: case Action::ProfileSelect: case Action::RelationshipSet:
        if(event || visit || travel || !n::IS_GAMEPLAY_CAM_RENDERING()){say("请在自由活动时编辑人物状态。");break;}
        reputation::command(r,state,say);break;
    case Action::VisitInterior: {
        if(missionLaunch){say("请等待原版任务载入结束。");break;}
        Vec target{r.x,r.y,r.z,0};
        if(!std::isfinite(target.x)||!std::isfinite(target.y)||!std::isfinite(target.z))break;
        if(event || eventSwitch){requestEventSwitch(r,now);break;}
        if(visit){say("当前已在预览这个场地。");break;}
        if(!n::IS_SCREEN_FADED_IN() || n::IS_PLAYER_TELEPORT_ACTIVE() || exists(n::GET_VEHICLE_PED_IS_USING(player,false))){
            say("请在转场结束后徒步预览。");break;
        }
        visit=InteriorVisit{target,n::GET_ENTITY_COORDS(player,true),now,now};
        visit->streaming=n::NEW_LOAD_SCENE_START_SPHERE(target,55.f,0);
        say("正在载入原版场地，并检查脚下的地面。");break;
    }
    case Action::Scan: {
        Ref refs[512]{};
        auto origin=n::GET_ENTITY_COORDS(player,true);
        state.samples=0;
        for(auto kind:{SHVI_ENTITY_PED,SHVI_ENTITY_VEHICLE,SHVI_ENTITY_OBJECT}){
            const int count=std::clamp(shvi::world_get_all(kind,refs,512),0,512);
            for(int i=0;i<count && state.samples<128;++i){
                if(!exists(refs[i])||distance2(origin,n::GET_ENTITY_COORDS(refs[i],true))>10000.f)continue;
                const auto key=model(refs[i]);
                if(!key||std::any_of(state.nearby,state.nearby+state.samples,[=](auto s){return s.key==key;}))continue;
                auto type=kind==SHVI_ENTITY_VEHICLE?Action::Vehicle:kind==SHVI_ENTITY_OBJECT?Action::Object:
                    n::IS_PED_HUMAN(refs[i])?Action::Ped:Action::Animal;
                state.nearby[state.samples++]={key,type};
            }
        }
        ++state.scanRevision;say("已读取附近实际存在的模型。");break;
    }
    case Action::Event: case Action::NaturalEvent:
        if(missionLaunch){say("请等待原版任务载入结束。");break;}
        beginEvent(r,now);break;
    case Action::WalkOut:
        if(!event || event->id!=2 || event->phase!=5){say("请等酒店的原版出口解锁。");break;}
        n::TASK_GO_TO_COORD_ANY_MEANS(player,hotelStreet,1.f,{},false,0x104083u,-1.f);
        event->walkingOut=true;
        say("正在沿游戏导航路线步行到街口。");break;
    case Action::CancelEvent:
        if(eventSwitch){
            if(eventSwitch->walking && event && n::IS_GAMEPLAY_CAM_RENDERING())n::CLEAR_PED_TASKS(player,false,false);
            eventSwitch.reset();
            say(travel?"已取消下一项彩蛋，继续返程。":"已取消彩蛋切换。");break;
        }
        if(!event){say("当前未在尝试彩蛋。");break;}
        if(!event->natural && event->id==1 && (event->sawSceneEffect || eventEffect(1))){say("请从 Malibu 后楼梯离开，原版剧情会接管返程。");break;}
        returnFromEvent(now);
        say("已结束尝试，正在返回。");break;
    case Action::EventSite:
        if(!std::isfinite(r.x)||!std::isfinite(r.y)||!std::isfinite(r.z)){say("无效地点。");break;}
        if(event || visit || eventSwitch){requestEventSwitch(r,now);break;}
        r.action=Action::GoTo;
        r.value=static_cast<int>(TravelTarget::Exact);
        [[fallthrough]];
    case Action::GoTo: case Action::Return: {
        if(missionLaunch){say("请等待原版任务载入结束。");return;}
        if(event){say("请先选择退出当前彩蛋。");return;}
        if(r.action==Action::Return && !returnPoint) { say("尚无返回点。"); return; }
        if(!n::IS_SCREEN_FADED_IN() || n::IS_PLAYER_TELEPORT_ACTIVE()) { say("请等待当前转场结束。"); return; }
        const bool returning=r.action==Action::Return;
        Vec to=returning?returnPoint->position:Vec{r.x,r.y,r.z,0};
        if(!std::isfinite(to.x)||!std::isfinite(to.y)||!std::isfinite(to.z)) { say("无效地点。"); return; }
        const auto target=returning?TravelTarget::Exact:static_cast<TravelTarget>(r.value);
        const Ref vehicle=n::GET_VEHICLE_PED_IS_USING(player,false);
        if(exists(vehicle)){
            vehicleTravel::start(vehicle,to,returning,target,now);
            break;
        }
        if(target==TravelTarget::MapGround){
            if(visit && visit->entered)closeVisit();
            if(n::IS_LOAD_SCENE_ACTIVE() || !n::NEW_LOAD_SCENE_START_SPHERE(to,160.f,0)){
                say("游戏正在加载场景，请稍后重试。");break;
            }
            n::REQUEST_COLLISION_AT_COORD(to);
            travel=Travel{to,player,now,false,{},true};
            say("正在加载目的地并查找地表…");
            break;
        }
        if(!returning) returnPoint=ReturnLocation{n::GET_ENTITY_COORDS(player,true)};
        const homes::Home* destination{};
        if(state.intactSafehouses && target==TravelTarget::StoryPosition && !state.activeMission.owner && !visit)
            for(const auto& home:homes::all)if(home.isDestination(to.x,to.y,to.z)){
                destination=&home;
                const auto& point=home.approach();
                to={point.x,point.y,point.z,0};
                break;
            }
        if(destination){
            if(safehouses::stay.home)safehouses::leave();
            safehouses::access::streaming=destination;
        }
        streamTo(to);
        travel=Travel{to,player,now,returning};
        travel->destinationHome=destination;
        say("正在载入目的地…"); break;
    }
    case Action::Heal: {
        int hp=n::GET_ENTITY_MAX_HEALTH(player,false);
        if(hp<=0) { say("无法读取当前角色生命值。"); break; }
        n::SET_ENTITY_HEALTH(player,hp,{},false,false);
        say(n::GET_ENTITY_HEALTH(player)>=hp?"生命值已恢复。":"当前剧情限制了生命值。"); break;
    }
    case Action::Repair: {
        auto veh=n::GET_VEHICLE_PED_IS_USING(player,false);
        if(!exists(veh)) { say("请先进入需要修复的车辆。"); break; }
        n::SET_VEHICLE_FIXED(veh); n::SET_VEHICLE_ENGINE_HEALTH(veh,1000.f); n::SET_VEHICLE_BODY_HEALTH(veh,1000.f);
        say(n::GET_VEHICLE_ENGINE_HEALTH(veh)>=999.f?"当前车辆已修复。":"已请求修理，未确认引擎恢复。"); break;
    }
    case Action::ClockPause: state.paused=!state.paused; n::PAUSE_CLOCK(state.paused,false); say(state.paused?"时钟已暂停。":"时钟已恢复。"); break;
    case Action::Weather:
        features::weather(static_cast<uint32_t>(r.key));
        if(r.key && r.value==1)n::SET_WEATHER_TYPE(static_cast<uint32_t>(r.key),true,false,true,0.f,false,false);
        else if(r.key) n::SET_WEATHER_TYPE(static_cast<uint32_t>(r.key),true,true,false,0,false,true);
        else { n::CLEAR_OVERRIDE_WEATHER(); n::CLEAR_WEATHER_TYPE_PERSIST(); }
        say(r.key?"已请求切换天气。":"已恢复自然天气。"); break;
    default: manage(r); break;
    }
}
riot::PublishHeroes publishHeroes{};
riot::SharedGodActive sharedGodActive{};
uint64_t heroesAt{};
void updateHeroes(uint64_t now,bool changed){
    if(!publishHeroes || !sharedGodActive || (!changed && now<heroesAt))return;
    if(!sharedGodActive()){heroesAt=0;return;}
    heroesAt=now+100;
    uint32_t primary{},secondary{};
    if(state.ready && shvi::native_exists("VI_GET_SECONDARY_PLAYER_PED") &&
       worldRiot::pedData::handle(player,primary)){
        const auto other=n::VI_GET_SECONDARY_PLAYER_PED();
        if(exists(other) && !same(player,other) && worldRiot::pedData::handle(other,secondary)){
            publishHeroes(primary,secondary);
            return;
        }
    }
    publishHeroes(0,0);
}
void stepEventSwitch(uint64_t now){
    auto& change=*eventSwitch;
    if(now-change.started>150000){
        if(change.walking && event && state.ready && n::IS_GAMEPLAY_CAM_RENDERING())
            n::CLEAR_PED_TASKS(player,false,false);
        eventSwitch.reset();
        say("彩蛋离场超时，已取消下一项。");return;
    }
    if(!state.ready || travel || now<change.resumeAfter)return;
    if(!change.returning){
        // The original Malibu exit owns the actor swap, screen fade and
        // modern-day respawn. Reach the two recorded landings in order.
        if(event && event->id==1 && (event->sawSceneEffect || eventEffect(1))){
            if(!n::IS_PLAYER_TELEPORT_ACTIVE() && n::IS_SCREEN_FADED_IN() &&
               n::IS_GAMEPLAY_CAM_RENDERING() && n::GET_INTERIOR_FROM_ENTITY(player)==396289){
                constexpr Vec lower{1283.55f,1611.45f,301.02f,0}, upper{1285.40f,1610.41f,305.25f,0};
                const auto pos=n::GET_ENTITY_COORDS(player,true);
                if(!change.stairs && (distance2(pos,lower)<3.f || pos.z>303.f)){
                    change.stairs=true;change.walkAgain=0;
                }
                if(now>=change.walkAgain && distance2(pos,upper)>0.5f){
                    n::TASK_GO_TO_COORD_ANY_MEANS(player,change.stairs?upper:lower,1.6f,{},false,0x104083u,-1.f);
                    change.walking=true;
                    change.walkAgain=now+12000;
                }
            }
            stepEvent(now);
            return;
        }
        // Wait out title-owned camera transitions. Do not start a second
        // teleport on the same frame as the outgoing scene's transfer.
        if(!n::IS_SCREEN_FADED_IN() || n::IS_PLAYER_TELEPORT_ACTIVE())return;
        if(event && !n::IS_GAMEPLAY_CAM_RENDERING()){
            if(event->requestedAtSite || event->natural || event->hotelSealed)stepEvent(now);
            return;
        }
        change.returning=true;
        change.resumeAfter=now+350;
        returnFromEvent(now);
        return;
    }
    // The travel handler consumes the return point only on arrival.
    if(returnPoint){
        eventSwitch.reset();say("彩蛋返程未完成，已保留返回点并取消下一项。");return;
    }
    if(!n::IS_SCREEN_FADED_IN() || n::IS_PLAYER_TELEPORT_ACTIVE() ||
       !n::IS_GAMEPLAY_CAM_RENDERING() || n::IS_PLAYER_SWITCH_IN_PROGRESS())return;
    const auto next=change.next;
    eventSwitch.reset();
    shvi::api()->log("F5 event switch: original scene released, starting selection");
    execute(next,now);
}
void tick(void*) {
    uint64_t now=GetTickCount64();
    Ref next=n::PLAYER_PED_ID();
    const bool switched=!same(player,next);
    if(switched) {
        if(state.worldDisarmed)worldDisarm::onPlayerChange(next);
        if(state.worldRiot)worldRiot::release(next);
        if(state.simplifiedMelee)trainer::melee::tick(next,now,false);
        // In a cinematic the mission can replace the playable ped with a scene actor.
        bool sceneSwap=event && event->id==1 && event->phase>=3 && (event->sawSceneEffect || eventEffect(1));
        if(event && event->story.node && event->requestedAtSite &&
           !n::IS_GAMEPLAY_CAM_RENDERING() && contentInstance(event->story.content))sceneSwap=true;
        releaseTask(); vehicleTravel::close(); boarding.reset(); closeVisit();
        vehicleAccess::entry.reset();vehicleAccess::wasPressed=true;
        if(!sceneSwap){eventSwitch.reset();endEvent(false);returnPoint.reset();}
        entities.clear(); player=next;
    }
    const bool wasReady=state.ready;
    state.ready=exists(player);
    const auto characterHash=state.ready?uint32_t(n::VI_GET_PLAYER_CHARACTER_HASH(n::GET_PLAYER_INDEX())):0u;
    const bool heroChanged=state.currentHero!=characterHash;
    state.currentHero=characterHash;
    updateHeroes(now,switched || heroChanged || wasReady!=state.ready);
    state.nativeFeatureCount=static_cast<uint32_t>(featureCount);
    if(wasReady && !state.ready)features::resetSession();
    if(!state.ready){state.keyClone=false;vehicleAccess::entry.reset();}
    if(!state.ready)fitnessRuntime::clear();
    if(state.ready) reputation::tick(state,say);
    else if(state.statsRead) reputation::reset(state);
    const auto missionReceiver=updateMissionBranch(now);
    storyPlugins::update(missionReceiver);
    checkpoints::tick(now);
    heroSwitch::tick(now);
    heroWheel::tick(now);
    if(menuFocus && state.ready && shvi::native_exists("UI_DISABLE_MENU_CONTROLS")) shvi::vi::DisableMenuControls();
    std::optional<Request> picked;
    { std::lock_guard lock(mailbox); picked.swap(queued); }
    if(picked) execute(*picked,now);
    else if(state.ready && creation) stepCreation(now);
    if(!worldRiot::pending.empty())worldRiot::finishTeams(now);
    if(state.ready)features::tick(now);
    if(worldRiot::removeUntil)worldRiot::retire(now);
    if(state.simplifiedMelee)trainer::melee::tick(player,now,state.ready && !menuFocus && !event && !visit && !travel && !missionLaunch,
                                                 worldRiot::hostilePartner());
    vehicleAccess::bypassHotwire();
    vehicleAccess::tick(now);
    if(physiqueRequest)fitnessRuntime::applyPhysique(now);
    stepMissionLaunch(now);
    if(eventSwitch)stepEventSwitch(now);
    else if(event && state.ready)stepEvent(now);
    if(state.ready)stepDeletes(now);
    if(boarding && state.ready){
        if(exists(boarding->vehicle) && same(n::GET_PED_IN_VEHICLE_SEAT(boarding->vehicle,-1),player)){
            boarding.reset();say("游戏已确认玩家坐在驾驶位。");
        }else if(now>=boarding->deadline){boarding.reset();say("游戏没有确认玩家进入驾驶位。");}
    }
    if(visit && state.ready) stepVisit(now);
    if(travel && travel->vehicle)vehicleTravel::step(now);
    else if(travel && travel->probeOnFoot)vehicleTravel::stepGroundOnFoot(now);
    else if(travel && now-travel->start>500 && !n::IS_PLAYER_TELEPORT_ACTIVE()) {
        bool reached=state.ready && distance2(n::GET_ENTITY_COORDS(player,true),travel->dest)<225;
        if(reached && travel->returning){
            returnPoint.reset();
            if(eventSwitch)eventSwitch->resumeAfter=now+350;
        }
        if(reached && travel->destinationHome && state.intactSafehouses && same(player,travel->player)){
            safehouses::arrive(*travel->destinationHome,now);
            say("已到安全屋入口，等待房间就绪…");
        }else say(reached?"已抵达目的地。":"未到达指定位置，可使用返回。");
        travel.reset();
    } else if(travel && now-travel->start>45000) { n::STOP_PLAYER_TELEPORT(); travel.reset(); say("转场超时，已请求结束。"); }
    if(state.ready && (heroChanged || now-lastSweep>2000)) {
        state.playerModel=model(player);
        std::erase_if(entities,[](const Owned& o){return !current(o);}); lastSweep=now;
    }
    if(!state.ready)state.playerModel=0;
    if(state.intactSafehouses)safehouses::tick(now);
    else if(safehouses::map::pendingRemoval)safehouses::map::update(now,false);
    if(state.anytimeCombat)anytimeCombat::tick(now);
    if(state.buildingAccess)buildingAccess::tick(now);
    publish();
}
}
extern "C" __declspec(dllexport) int trainer_submit(const trainer::Request* request) {
    std::lock_guard lock(mailbox);
    if(!request || queued) return 0;
    if(published.busy && !(published.switchingEvent &&
       (eventDestination(request->action) || request->action==Action::CancelEvent)))return 0;
    queued=*request;
    published.busy=true;
    return 1;
}
extern "C" __declspec(dllexport) void trainer_read(trainer::Snapshot* out) {
    std::lock_guard lock(mailbox); if(out) memcpy(out,&published,offsetof(trainer::Snapshot,playerModel));
}
extern "C" __declspec(dllexport) void trainer_read_v1(trainer::Snapshot* out,std::size_t capacityBytes) {
    std::lock_guard lock(mailbox); if(out) memcpy(out,&published,(std::min)(sizeof(published),capacityBytes));
}
extern "C" __declspec(dllexport) void trainer_focus(int focus) { menuFocus=(focus!=0); }
extern "C" __declspec(dllexport) void trainer_draw_story_v1(const void* frame,float left,float top) {
    storyPlugins::draw(frame,left,top);
}
extern "C" __declspec(dllexport) int trainer_preview_plugin_v1(unsigned index,story_plugin::Preview* out,uint32_t size) {
    return storyPlugins::read(index,out,size);
}
extern "C" __declspec(dllexport) int trainer_enable_plugin_v1(unsigned index,int enabled) {
    return storyPlugins::set(index,enabled!=0);
}
extern "C" __declspec(dllexport) int trainer_request_hero_wheel(int enable) {
    if(enable && !heroWheel::setRules)return 0;
    heroWheel::requested.store(enable!=0);
    return 1;
}
extern "C" __declspec(dllexport) void trainer_bind_fitness(uintptr_t image) {titleImage.store(image);}
extern "C" SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* api) {
    if(!shvi_api_compatible(api) || !SHVI_API_HAS(api,tick_register) || !api->tick_register ||
       !api->game_build || api->game_build()!=1794606036u) return SHVI_E_ABI_MISMATCH;
    shvi::api()=api;
    HMODULE core=GetModuleHandleW(L"shvi_core.dll");
    preferOwner=core?reinterpret_cast<PreferOwner>(GetProcAddress(core,"shvi_prefer_entity_owner")):nullptr;
    preferInstance=core?reinterpret_cast<PreferInstance>(GetProcAddress(core,"shvi_prefer_story_instance")):nullptr;
    hasOwner=core?reinterpret_cast<HasOwner>(GetProcAddress(core,"shvi_is_entity_owner_tick")):nullptr;
    witchReplay=core?reinterpret_cast<StoryReplay>(GetProcAddress(core,"shvi_witch_replay")):nullptr;
    auto host=GetModuleHandleW(L"gta6-mod-sdk.dll");
    heroWheel::setRules=host?reinterpret_cast<heroWheel::SetRules>(GetProcAddress(host,"trainer_native_hero_wheel")):nullptr;
    heroWheel::bind(host);
    publishHeroes=host?reinterpret_cast<riot::PublishHeroes>(GetProcAddress(host,"trainer_publish_heroes")):nullptr;
    sharedGodActive=host?reinterpret_cast<riot::SharedGodActive>(GetProcAddress(host,"trainer_shared_god_active")):nullptr;
    worldRiot::watchContact=host?reinterpret_cast<riot::WatchContact>(GetProcAddress(host,"trainer_riot_contact")):nullptr;
    watchChapter=host?reinterpret_cast<WatchChapter>(GetProcAddress(host,"trainer_watch_chapter")):nullptr;
    activeChapter=host?reinterpret_cast<ActiveChapter>(GetProcAddress(host,"trainer_active_chapter")):nullptr;
    replayScope=host?reinterpret_cast<ReplayScope>(GetProcAddress(host,"trainer_replay_scope")):nullptr;
    backseatPlaying=host?reinterpret_cast<BackseatPlaying>(GetProcAddress(host,"trainer_backseat_playing")):nullptr;
    replayInstance=host?reinterpret_cast<ReplayInstance>(GetProcAddress(host,"trainer_replay_instance")):nullptr;
    vehicleScene=core?reinterpret_cast<VehicleScene>(GetProcAddress(core,"shvi_vehicle_scene_replay")):nullptr;
    hotelReplay=core?reinterpret_cast<StoryReplay>(GetProcAddress(core,"shvi_hotel_replay")):nullptr;
    watchMissionBranches=host?reinterpret_cast<WatchMissionBranches>(GetProcAddress(host,"trainer_watch_mission_branches")):nullptr;
    readMissionBranch=host?reinterpret_cast<ReadMissionBranch>(GetProcAddress(host,"trainer_mission_branch_state")):nullptr;
    setDecisionRules=host?reinterpret_cast<SetDecisionRules>(GetProcAddress(host,"trainer_set_decision_rules")):nullptr;
    api->log("Leonida F5: story world bridge loaded");
    storyPlugins::load(api);
    auto rc=api->tick_register(SHVI_THIS_MODULE,&tick,nullptr);
    if(rc!=SHVI_OK)storyPlugins::shutdown();
    return rc;
}
extern "C" SHVI_PLUGIN_EXPORT void shvi_plugin_unload() {
    if(shvi::api())shvi::api()->module_unregister(SHVI_THIS_MODULE);
    storyPlugins::shutdown();
    heroWheel::shutdown();
    heroSwitch::reset();
    mapReveal::shutdown();
    anytimeCombat::context::shutdown();
    if(publishHeroes)publishHeroes(0,0);
    worldRiot::stopFeedback();
    worldRiot::relations::shutdown();
    safehouses::shutdown();
    trainer::melee::shutdown();
    if(setDecisionRules)setDecisionRules(0,0,0);
    if(state.missionBranchesBound)watchMissionBranches(0);
    if(vehicleScene)vehicleScene(0);
    if(replayScope)replayScope(0,0,0,-1);
    if(watchChapter && event && event->watchingMission)watchChapter(0);
    if(witchReplay)witchReplay(0);
    if(hotelReplay)hotelReplay(0);
    reputation::reset(state);
    if(shvi::api()) creation.reset();
}
