#include "game.h"
#include "../../../mission_branches.h"
#include "../../../story_director_binding.h"
#include "../../../story_vehicle.h"
#include "../../../hero_wheel.h"
#include <chrono>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>

namespace game {
static uint32_t reservationOwner(uint32_t reservation);
namespace {
struct DirectorHandle { uint32_t handle,heap,registration; };
struct alignas(16) Pin { uint32_t handle,instance,program,reserved; };
uintptr_t objectAtHandle(uint32_t handle,uint32_t heapIndex) {
    if(!(handle&0x80000000) || heapIndex>2)return 0;
    const unsigned slot=(handle&0x0ffffff0u)>>4, table=handle&15;
    uintptr_t heap{},slots{},encoded{};
    if(!read(image_base+0xABC3C20+8*heapIndex,&heap) || !heap)return 0;
    const auto handles=heap+5512+64*table;
    uint32_t capacity{},stride{};
    if(!read(handles+16,&capacity) || !read(handles+20,&stride) || slot>=capacity ||
       stride!=sizeof(uintptr_t) || !read(handles+8,&slots) || !slots || !read(slots+slot*stride,&encoded))return 0;
    return encoded&0x000000ffffffffffull;
}
uintptr_t receiverOf(uintptr_t delegate,uint32_t method) {
    uint32_t callback{};
    uintptr_t receiver{};
    return delegate && read(delegate+24,&callback) && callback==method &&
           read(delegate+40,&receiver)?receiver:0;
}
struct NativeCall { const uint64_t* args; uint64_t* result; uint32_t argc,retc; };
using NativeHandler=void(__fastcall*)(NativeCall*);
struct ReplayScope {
    uint64_t lo{},hi{};
    uint32_t program{},reservation{},owner{};
    int hour{-1};
};
std::shared_mutex replayMutex;
ReplayScope replay{};
std::atomic_bool replayArmed{};
std::atomic_uint replayClockOwner{};
std::atomic_bool clockPending{};
NativeHandler originalReserve{},originalHour{},originalMinute{};

void __fastcall reserveForReplay(NativeCall* c) {
    if(replayArmed.load(std::memory_order_acquire) && c && c->argc==6 && c->args && c->result && c->retc==1){
        ReplayScope scope;
        {std::shared_lock lock(replayMutex);scope=replay;}
        if((scope.lo || scope.hi) && c->args[0]==scope.lo && c->args[1]==scope.hi){
            // gamemodes::17A886 -> retail reservation native -> 1B9B970.
            // Argument 4 is the reservation override propagated to 2B2D320.
            // It keeps the real registration, output handle and factory payload.
            uint64_t args[6];
            std::memcpy(args,c->args,sizeof(args));args[4]=1;
            NativeCall copy=*c;copy.args=args;originalReserve(&copy);
            uint32_t id{};
            if(*c->result>=5 && read(args[2],&id) && id && id!=UINT32_MAX){
                std::unique_lock lock(replayMutex);
                if(replay.lo==scope.lo && replay.hi==scope.hi && replay.reservation!=id){
                    replay.reservation=id;replay.owner=0;replayClockOwner.store(0);clockPending.store(replay.hour>=0);
                }
            }
            return;
        }
    }
    originalReserve(c);
}
bool clockForReplay(NativeCall* c,bool minute) {
    auto owner=replayClockOwner.load(std::memory_order_acquire);
    if(!owner && clockPending.load(std::memory_order_acquire)){
        ReplayScope scope;
        {std::shared_lock lock(replayMutex);scope=replay;}
        if(scope.hour>=0 && scope.reservation)owner=reservationOwner(scope.reservation);
        if(owner){
            std::unique_lock lock(replayMutex);
            if(replay.lo!=scope.lo || replay.hi!=scope.hi || replay.reservation!=scope.reservation)return false;
            replay.owner=owner;replayClockOwner.store(owner);clockPending.store(false);
        }
    }
    if(!owner || !c || c->argc || c->retc!=1 || !c->result)return false;
    uint64_t thread{};
    NativeCall query{nullptr,&thread,0,1};
    title_function<NativeHandler>(0x4468FF0)(&query);
    if(uint32_t(thread)!=owner)return false;
    std::shared_lock lock(replayMutex);
    if(replay.owner!=owner || replay.hour<0)return false;
    *c->result=minute?30:replay.hour;return true;
}
void __fastcall replayHour(NativeCall* c){if(!clockForReplay(c,false))originalHour(c);}
void __fastcall replayMinute(NativeCall* c){if(!clockForReplay(c,true))originalMinute(c);}

bool bindReplayNative(const code_signature& sig,NativeHandler detour,NativeHandler& original){
    return original || (signature_matches(sig) && hook(sig.rva,reinterpret_cast<void*>(detour),reinterpret_cast<void**>(&original)));
}
NativeHandler originalCallback{},originalRegistration{};
std::mutex chapterMutex;
uint32_t wantedProgram{};
struct ChapterBinding {
    Pin pin{};
    uint32_t heap{};
    uint32_t method{};
    bool logged{};
    ~ChapterBinding(){
        if(pin.handle)reinterpret_cast<int64_t(*)(Pin*)>(image_base+0x205D410)(&pin);
    }
};
using ChapterPtr=std::unique_ptr<ChapterBinding>;
std::map<DWORD,ChapterPtr> registeringChapters;
std::map<uint32_t,ChapterPtr> chapters;
ChapterPtr activeStoryMission;
bool watchStoryMissions{};
uint32_t chapterOwner{};
bool requireChapterOwner{};
void releaseChapter() {
    std::erase_if(registeringChapters,[](const auto& entry){return entry.second->method==trainer::director::chapterCallback;});
    chapters.clear();chapterOwner=0;requireChapterOwner=false;
}
ChapterBinding* selectedChapter(){
    const auto it=chapters.find(chapterOwner);
    if(it!=chapters.end())return it->second.get();
    return !requireChapterOwner && !chapterOwner && chapters.size()==1?chapters.begin()->second.get():nullptr;
}
void __fastcall registerCallback(NativeCall* c) {
    originalCallback(c);
    if(!c || c->argc!=1 || !c->args)return;
    std::lock_guard lock(chapterMutex);
    const auto dg=c->args[0];uint32_t method{};
    if(!dg || !read(dg+24,&method))return;
    const bool story=watchStoryMissions && method==trainer::mission::callback;
    const bool replayChapter=wantedProgram && method==trainer::director::chapterCallback;
    if(!story && !replayChapter)return;
    const auto thread=GetCurrentThreadId();
    registeringChapters.erase(thread);
    auto entry=std::make_unique<ChapterBinding>();
    entry->method=method;
    auto& chapter=entry->pin;
    reinterpret_cast<char(*)(Pin*,uint64_t)>(image_base+0x381A110)(&chapter,dg);
    // A pin records script instance and program, while the director's own
    // handle records heap and instance. Identify the heap from the live delegate.
    if(!chapter.instance || !chapter.program || (replayChapter && chapter.program!=wantedProgram))return;
    while(entry->heap<3 && objectAtHandle(chapter.handle,entry->heap)!=dg)++entry->heap;
    if(entry->heap==3)return;
    registeringChapters[thread]=std::move(entry);
}
void __fastcall registerMission(NativeCall* c) {
    originalRegistration(c);
    std::lock_guard lock(chapterMutex);
    const auto it=registeringChapters.find(GetCurrentThreadId());
    if(it==registeringChapters.end())return;
    if(c && c->args && c->argc==3 && uint32_t(c->args[1])==it->second->pin.program){
        const auto instance=it->second->pin.instance;
        if(it->second->method==trainer::mission::callback){
            if(c->args[2]==1)activeStoryMission=std::move(it->second);
        }
        else if(it->second->pin.program==wantedProgram)chapters[instance]=std::move(it->second);
    }
    registeringChapters.erase(it);
}
bool bindMissionRegistration() {
    constexpr std::array<uint8_t,12> prologue{0x56,0x57,0x48,0x83,0xec,0x28,0x83,0x79,0x10,0,0x48,0x89};
    return bindReplayNative({0x4465CD0,prologue},registerCallback,originalCallback) &&
           bindReplayNative({0x4468310,prologue},registerMission,originalRegistration);
}
}
extern "C" __declspec(dllexport) int __cdecl trainer_replay_scope(uint64_t lo,uint64_t hi,uint32_t program,int hour) {
    std::unique_lock lock(replayMutex);
    replayArmed.store(false);replayClockOwner.store(0);clockPending.store(false);replay={};
    if(!(lo|hi))return 1;
    constexpr std::array<uint8_t,12> getter{0x56,0x57,0x48,0x83,0xec,0x28,0x83,0x79,0x10,0,0x48,0x89};
    if(!image_base || hour < -1 || hour>23 ||
       !bindReplayNative({0x4A965A0,{0x56,0x48,0x83,0xec,0x40,0x83,0x79,0x10,0,0x48,0x89,0xce}},reserveForReplay,originalReserve))return 0;
    if(hour>=0 && (!signature_matches({0x4468FF0,getter}) ||
       !bindReplayNative({0x3CD0E10,getter},replayHour,originalHour) ||
       !bindReplayNative({0x3CD0E60,getter},replayMinute,originalMinute)))return 0;
    replay={lo,hi,program,0,0,hour};replayArmed.store(true,std::memory_order_release);
    return 1;
}
// The game's mission runtime registers a delegate followed by its own program
// identity on the same thread. Retain the delegate through the original GC.
extern "C" __declspec(dllexport) int __cdecl trainer_watch_chapter(uint32_t program) {
    std::lock_guard lock(chapterMutex);
    if(!image_base)return 0;
    wantedProgram=0;releaseChapter();
    if(!program)return 1;
    if(!bindMissionRegistration())return 0;
    wantedProgram=program;return 1;
}

extern "C" __declspec(dllexport) int __cdecl trainer_watch_mission_branches(int enable) {
    std::lock_guard lock(chapterMutex);
    if(!enable){
        watchStoryMissions=false;
        activeStoryMission.reset();
        std::erase_if(registeringChapters,[](const auto& entry){return entry.second->method==trainer::mission::callback;});
        return 1;
    }
    if(!image_base || !bindMissionRegistration())return 0;
    watchStoryMissions=true;
    return 1;
}

// This observer can run more than once per game frame. Count the actual
// polling cost (including lock contention) without logging per script tick.
static uintptr_t missionBranchState(trainer::mission::Active* out) {
    if(!out)return 0;
    *out={};
    std::lock_guard lock(chapterMutex);
    if(!activeStoryMission)return 0;
    const auto& binding=*activeStoryMission;
    const auto& pin=binding.pin;
    const auto object=receiverOf(objectAtHandle(pin.handle,binding.heap),trainer::mission::callback);
    uintptr_t type{}, controller{}, back{};
    uint64_t name{}, flags{};
    uint32_t stage{}, queued{}, status{};
    if(!object || !read(object,&type) || !type || !read(type+16,&name) ||
       !read(object+8,&flags) || !read(object+0x1D8,&controller) || !controller ||
       !read(controller+8,&back) || back!=object ||
       !read(controller+24,&stage) || !stage || !read(controller+40,&status))return 0;
    if((status&4) && !read(controller+36,&queued))return 0;
    const auto* mission=trainer::mission::find(pin.program);
    const bool typed=!mission || mission->receiverType==name;
    *out={pin.program,pin.instance,stage,queued,typed && status==0 && !(flags&0x80000)};
    return typed?object:0;
}

extern "C" __declspec(dllexport) uintptr_t __cdecl trainer_mission_branch_state(trainer::mission::Active* out) {
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    const auto object = missionBranchState(out);
    const auto end = Clock::now();
    static std::mutex meter;
    static auto since = start;
    static unsigned polls{}, live{};
    static double total{}, peak{};
    const double ms = std::chrono::duration<double, std::milli>(end-start).count();
    std::unique_lock lock(meter);
    ++polls;
    if (object) ++live;
    total += ms;
    if (ms > peak) peak = ms;
    if (end - since >= std::chrono::seconds(5)) {
        const auto n = polls, active = live;
        const double sum = total, worst = peak;
        since = end;
        polls = live = 0;
        total = peak = 0;
        lock.unlock();
        if (active || sum > 5.0)
            log("F5 mission observer: polls=%u live=%u total_ms=%.2f max_ms=%.2f", n, active, sum, worst);
    }
    return object;
}
extern "C" __declspec(dllexport) uintptr_t __cdecl trainer_active_chapter(uint32_t* owner,uint32_t* current,uint32_t* queued,bool* canSwitch) {
    std::lock_guard lock(chapterMutex);
    auto* binding=selectedChapter();
    if(!binding || !owner || !current || !queued || !canSwitch)return 0;
    auto& chapter=binding->pin;
    auto mission=receiverOf(objectAtHandle(chapter.handle,binding->heap),trainer::director::chapterCallback);
    uintptr_t controller{},back{};uint32_t flags{},controllerFlags{};
    // f_178 is the boxed stage controller. A boxed value begins at +8.
    if(!mission || !read(mission+8,&flags) || !read(mission+0x178,&controller) || !controller ||
       !read(controller+8,&back) || !read(controller+24,current) || !read(mission+0x1c0,queued) ||
       !read(controller+40,&controllerFlags))return 0;
    if(!binding->logged){
        log("F5 chapter controller flags=%08X ownerMatch=%d current=%08X",flags,int(back==mission),*current);
        binding->logged=true;
    }
    // The stock transition forwards bit 0 as a mode argument. Both values
    // are valid, including an actively running farm chapter with bit 0 clear.
    if(back!=mission || !*current)return 0;
    if(!*queued && (controllerFlags&4) && !read(controller+36,queued))return 0;
    *canSwitch=controllerFlags==0;
    *owner=chapter.instance;return mission;
}
extern "C" __declspec(dllexport) bool __cdecl trainer_backseat_playing(){
    std::lock_guard lock(chapterMutex);
    auto* b=selectedChapter();
    if(!b || b->pin.program!=0xB72410B4)return false;
    const auto mission=receiverOf(objectAtHandle(b->pin.handle,b->heap),trainer::director::chapterCallback);
    uint32_t flags{};
    return mission && read(mission+0x270,&flags) && (flags&2);
}
// The story service registers its managed delegate with 5860304CCB943C5F.
// Resolve the game's own GC handle each time; the collector moves both
// objects even while the same save is open. Called on the script thread.
namespace {
struct StoryRegistration {
    uintptr_t manager{},service{};
    DirectorHandle handle{};
};
bool registration(uint32_t methodWanted,uint32_t managerField,StoryRegistration& result) {
    constexpr code_signature holderCheck{0x2B2DDA0,{0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x30,0x83,0x3D}};
    if(!image_base || !signature_matches(holderCheck))return false;
    DirectorHandle h{};
    int32_t displacement{};
    if(!read(image_base+holderCheck.rva+12,&displacement))return false;
    const auto root=image_base+holderCheck.rva+17+displacement;
    if(!read(root,&h))return false;
    uintptr_t receiver=receiverOf(objectAtHandle(h.handle,h.heap),trainer::director::notification),manager{},back{};
    // gamemodes' registration callback is a bound method on the dispatcher.
    // Its constructor retains the public director, which points back at it.
    if(!receiver || !read(receiver+0x58,&manager) || !manager ||
       !read(manager+0x50,&back) || back!=receiver)return false;
    // Each registered factory keeps a bound receiver and its owning director.
    uintptr_t dictionary{},entries{};
    uint32_t count{},entryCapacity{},entryStride{};
    if(!read(manager+0x38,&dictionary) || !dictionary || !read(dictionary+0x10,&entries) || !entries ||
       !read(dictionary+0x18,&count) || !read(entries+8,&entryCapacity) || !read(entries+0x10,&entryStride) ||
       count>entryCapacity || count>1024 || entryStride!=24)return false;
    for(uint32_t i=0;i<count;++i){
        uintptr_t value{},record{},factory{},service{},parent{};
        uint32_t method{};
        if(!read(entries+40+entryStride*i+16,&value) || !value || !read(value+8,&record) || !record ||
           !read(record+16,&factory) || !factory || !read(factory+24,&method) || method!=methodWanted ||
           !read(factory+40,&service) || !service || !read(service+managerField,&parent) || parent!=manager)continue;
        if(methodWanted==trainer::director::vehicleFactory){
            uint32_t recordKey{},serviceKey{};
            if(!read(record+8,&recordKey) || !read(service+trainer::director::vehicleKeyField,&serviceKey) ||
               recordKey!=trainer::director::vehicleKey || serviceKey!=recordKey)continue;
        }
        result={manager,service,h};
        return true;
    }
    return false;
}

// The BOX opcode in this title allocates from the current script heap and
// copies the value at +8. Its tracked arena uses the engine's copy barrier.
constexpr code_signature allocateBox{0x7CD470,{0x56,0x57,0x53,0x48,0x83,0xec,0x30,0x48,0x8d,0x5c,0x24,0x28}};
constexpr code_signature copyTracked{0x53C7FE0,{0x56,0x57,0x48,0x83,0xec,0x28,0x4c,0x89,0xc7,0x48,0x89,0xce}};
constexpr code_signature enterHeap{0x644B10,{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53}};
constexpr code_signature leaveHeap{0x644920,{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec}};
constexpr code_signature keepObject{0x381A110,{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec}};
constexpr code_signature dropObject{0x205D410,{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec}};

uintptr_t resolveVehiclePayloadType(uintptr_t service){
    using namespace trainer::director;
    uintptr_t serviceType{};
    uint64_t serviceName{},payloadName{};
    uint16_t size{};
    uint32_t flags{};
    constexpr uintptr_t stride=136;
    if(!read(service,&serviceType) || serviceType<stride*vehicleServiceIndex ||
       !read(serviceType+16,&serviceName) || serviceName!=vehicleServiceType)return 0;
    const auto type=serviceType-stride*vehicleServiceIndex+stride*vehiclePayloadIndex;
    if(!read(type+16,&payloadName) || payloadName!=trainer::director::vehiclePayloadType ||
       !read(type+0x70,&size) || size!=sizeof(trainer::VehicleStoryArgument) ||
       !read(type+0x6c,&flags) || (flags&0x80000000))return 0;
    return type;
}

trainer::VehicleStoryResult dispatchVehicle(const StoryRegistration& registrationBefore,uintptr_t type,
    uint64_t guidLo,uint64_t guidHi,const trainer::VehicleStoryArgument* value,trainer::StoryScriptCall call,uint64_t* instance){
    using Result=trainer::VehicleStoryResult;
    alignas(16) uint32_t saved[16]{};
    Pin pin{};
    bool entered=false;
    __try {
        title_function<void*(*)(uint32_t*,uint32_t)>(enterHeap.rva)(saved,registrationBefore.handle.heap);
        entered=true;
        uintptr_t object{},actualType{},arena{};
        title_function<void*(*)(uintptr_t*,uintptr_t)>(allocateBox.rva)(&object,type);
        if(!object || !read(object,&actualType) || actualType!=type || !read(image_base+0xABCE1E8,&arena))
            return Result::Unavailable;
        auto* dest=reinterpret_cast<void*>(object+8);
        if(object+8-arena<0x1000000u)
            title_function<void*(*)(void*,const void*,size_t)>(copyTracked.rva)(dest,value,sizeof(*value));
        else std::memcpy(dest,value,sizeof(*value));
        title_function<char(*)(Pin*,uint64_t)>(keepObject.rva)(&pin,object);
        if(!pin.handle)return Result::Unavailable;
        // The allocation may have moved the manager. Reacquire the registered
        // receiver and the pinned argument before crossing back into the VM.
        StoryRegistration current{};
        if(!registration(trainer::director::vehicleFactory,trainer::director::vehicleManagerField,current) ||
           current.handle.registration!=registrationBefore.handle.registration ||
           current.handle.heap!=registrationBefore.handle.heap)return Result::Unavailable;
        // The title's keepObject and dropObject helpers both enter heap 2 for
        // the handle table, irrespective of the object's allocation heap.
        const auto boxed=objectAtHandle(pin.handle,2);
        trainer::VehicleStoryArgument copy{};
        if(!boxed || !read(boxed,&actualType) || actualType!=type || !read(boxed+8,&copy) ||
           std::memcmp(&copy,value,sizeof(copy))!=0)return Result::Unavailable;
        const uint64_t args[]{current.manager,trainer::director::vehicleKey,guidLo,guidHi,boxed,1,0,0};
        const int status=call(trainer::director::program,trainer::director::vehicleDispatch,args,8,instance,1);
        if(status!=0)return Result::Unavailable;
        return *instance?Result::Started:Result::Refused;
    } __finally {
        __try { if(pin.handle)title_function<int64_t(*)(Pin*)>(dropObject.rva)(&pin); }
        __finally { if(entered)title_function<int64_t(*)(uint32_t*)>(leaveHeap.rva)(saved); }
    }
}
}

namespace {
// The partner wheel registers a pair of callbacks even when the cinematic
// removes its HUD interaction. Follow that lifecycle, not the temporary ped.
std::mutex wheelMutex;
std::mutex wheelInstall;
NativeHandler originalGoalRegister{},originalGoalDelete{};
ChapterPtr wheelBinding;
uint32_t wheelGeneration{};
bool watchingWheel{};

bool wheelReceiver(uintptr_t object){
    uintptr_t type{};
    uint64_t name{};
    return object && read(object,&type) && type && read(type+16,&name) &&
           name==trainer::wheel::controllerType;
}

void __fastcall goalRegistered(NativeCall* c){
    originalGoalRegister(c);
    if(!c || !c->args || c->argc!=3 || uint32_t(c->args[0])!=trainer::wheel::context)return;
    std::lock_guard lock(wheelMutex);
    if(!watchingWheel)return;
    wheelBinding.reset();
    const auto dg=c->args[1];
    const auto receiver=receiverOf(dg,trainer::wheel::enterScene);
    if(!wheelReceiver(receiver) || receiverOf(c->args[2],trainer::wheel::exitScene)!=receiver)return;
    auto entry=std::make_unique<ChapterBinding>();
    entry->method=trainer::wheel::enterScene;
    title_function<char(*)(Pin*,uint64_t)>(keepObject.rva)(&entry->pin,dg);
    if(!entry->pin.handle || !entry->pin.instance)return;
    while(entry->heap<3 && objectAtHandle(entry->pin.handle,entry->heap)!=dg)++entry->heap;
    if(entry->heap==3)return;
    wheelBinding=std::move(entry);
    ++wheelGeneration;
    log("Native partner wheel registered: instance %u generation %u",wheelBinding->pin.instance,wheelGeneration);
}

void __fastcall goalDeleted(NativeCall* c){
    if(c && c->args && c->argc==1 && uint32_t(c->args[0])==trainer::wheel::context){
        std::lock_guard lock(wheelMutex);
        wheelBinding.reset();
    }
    originalGoalDelete(c);
}
}

extern "C" __declspec(dllexport) int __cdecl trainer_watch_hero_wheel(int enable){
    std::lock_guard install(wheelInstall);
    if(enable){
        if(!image_base || !signature_matches(keepObject) || !signature_matches(dropObject))return 0;
        // Install teardown first. Never retain an unpaired registration.
        if(!bindReplayNative({0x3C070E0,{0x56,0x57,0x48,0x83,0xec,0x28,0x83,0x79,0x10,0,0x48,0x89}},
                             goalDeleted,originalGoalDelete) ||
           !bindReplayNative({0x3C10460,{0x56,0x48,0x83,0xec,0x30,0x83,0x79,0x10,0,0x48,0x89,0xce}},
                             goalRegistered,originalGoalRegister))return 0;
    }
    std::lock_guard lock(wheelMutex);
    watchingWheel=enable!=0;
    if(!watchingWheel)wheelBinding.reset();
    return 1;
}

void bind_hero_wheel_observer(){
    if(!trainer_watch_hero_wheel(1))warn("Native partner wheel observation unavailable");
}

extern "C" __declspec(dllexport) uintptr_t __cdecl trainer_hero_wheel_frame(trainer::wheel::Frame* out){
    if(!out)return 0;
    *out={};
    std::lock_guard lock(wheelMutex);
    if(!wheelBinding)return 0;
    const auto& b=*wheelBinding;
    const auto obj=receiverOf(objectAtHandle(b.pin.handle,b.heap),b.method);
    trainer::wheel::Frame value{wheelGeneration,b.pin.instance};
    if(!wheelReceiver(obj) || !read(obj+0xF8,&value.interaction) || !read(obj+0xFC,&value.acceptedAt) ||
       !read(obj+0x101,&value.opened) || !read(obj+0x102,&value.pending) ||
       !read(obj+0x104,&value.blocked) || value.opened>1 || value.pending>1 || value.blocked>1)return 0;
    *out=value;
    return obj;
}

extern "C" __declspec(dllexport) uintptr_t __cdecl trainer_story_launcher(uint32_t* owner) {
    StoryRegistration r{};
    if(!owner || !registration(trainer::director::launcherFactory,0x40,r))return 0;
    *owner=r.handle.registration;
    return r.service;
}

// gamemodes::17A886 stores the reservation in dispatcher.f_30. Its launch
// callback (2E99FC -> 29789A) records the child VM thread in record.f_40.f_48.
static uint32_t reservationOwner(uint32_t reservation){
    if(!reservation)return 0;
    StoryRegistration r{};
    uintptr_t dispatcher{},dict{},slots{};
    uint32_t count{},capacity{},stride{};
    if(!registration(trainer::director::launcherFactory,0x40,r) || !read(r.manager+0x50,&dispatcher) || !dispatcher ||
       !read(dispatcher+0x30,&dict) || !dict || !read(dict+0x10,&slots) || !slots || !read(dict+0x18,&count) ||
       !read(slots+8,&capacity) || !read(slots+16,&stride) || count>capacity || count>4096 || stride!=24)return 0;
    for(uint32_t i=0;i<count;++i){
        const auto row=slots+40+i*stride;
        uint32_t key{},instance{},thread{};
        uintptr_t record{},parent{},child{},back{};
        if(!read(row+8,&key) || key!=reservation || !read(row+16,&record) || !record ||
           !read(record+0x50,&instance) || instance!=reservation || !read(record+0x58,&parent) || parent!=dispatcher ||
           !read(record+0x40,&child) || !child || !read(child+0x10,&back) || back!=record ||
           !read(child+0x48,&thread) || !thread || thread==UINT32_MAX)continue;
        return thread;
    }
    return 0;
}
extern "C" __declspec(dllexport) void __cdecl trainer_replay_instance(uint32_t reservation,bool sharedProgram){
    ReplayScope scope;
    {std::shared_lock lock(replayMutex);scope=replay;}
    if(!reservation)reservation=scope.reservation;
    auto owner=reservation==scope.reservation?scope.owner:0u;
    if(!owner && reservation)owner=reservationOwner(reservation);
    if(owner && (scope.lo|scope.hi)){
        std::unique_lock lock(replayMutex);
        if(scope.lo==replay.lo && scope.hi==replay.hi && (!replay.reservation || replay.reservation==reservation)){
            replay.reservation=reservation;replay.owner=owner;
            if(replay.hour>=0){replayClockOwner.store(owner,std::memory_order_release);clockPending.store(false);}
        }
    }
    std::lock_guard lock(chapterMutex);
    requireChapterOwner=sharedProgram;
    if(owner)chapterOwner=owner;
}

extern "C" __declspec(dllexport) uint32_t __cdecl trainer_mission_reservation_owner(uint32_t reservation){
    return reservation && image_base?reservationOwner(reservation):0;
}

extern "C" __declspec(dllexport) uint32_t __cdecl trainer_vehicle_story_owner(){
    StoryRegistration r{};
    return registration(trainer::director::vehicleFactory,trainer::director::vehicleManagerField,r)?r.handle.registration:0;
}

extern "C" __declspec(dllexport) trainer::VehicleStoryResult __cdecl trainer_start_vehicle_story(
    uint32_t owner,uint32_t* requestedOwner,uint64_t guidLo,uint64_t guidHi,
    const trainer::VehicleStoryArgument* value,trainer::StoryScriptCall call,uint64_t* instance){
    using Result=trainer::VehicleStoryResult;
    if(!requestedOwner || !instance || !value || !call || !(value->vehicleLo|value->vehicleHi))return Result::Unavailable;
    *requestedOwner=0;*instance=0;
    StoryRegistration r{};
    if(!registration(trainer::director::vehicleFactory,trainer::director::vehicleManagerField,r))return Result::AwaitOwner;
    *requestedOwner=r.handle.registration;
    if(!owner || owner!=*requestedOwner)return Result::AwaitOwner;
    const auto type=resolveVehiclePayloadType(r.service);
    uintptr_t mismatch{};
    if(!type || r.handle.heap>2 || !signatures_match(std::array{allocateBox,copyTracked,enterHeap,leaveHeap,keepObject,dropObject},&mismatch))
        return Result::Unavailable;
    __try { return dispatchVehicle(r,type,guidLo,guidHi,value,call,instance); }
    __except(EXCEPTION_EXECUTE_HANDLER){return Result::Unavailable;}
}
}
