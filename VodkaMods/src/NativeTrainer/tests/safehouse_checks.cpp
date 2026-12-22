// The actual story-tick and detour helpers, driven by a fake native table.
#include "../safehouses.h"
#include <windows.h>
#include <intrin.h>
#include <MinHook.h>
#include <shvi/natives_full.hpp>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <optional>

namespace {
using namespace trainer;
using shvi::sdk::EngineHash;
using Ref=shvi_entity_ref;
using Vec=shvi::nativedb::Vec3;
namespace n=shvi::nativedb::all;
void check(bool ok,const char* text){
    if(!ok){std::fprintf(stderr,"FAIL: %s\n",text);std::exit(1);}
}
struct {bool ready{true},intactSafehouses{};struct {unsigned owner{};} activeMission;} state;
bool missionLaunch{},event{},visit{},travel{},preferInstance{true};
bool ownerAvailable=true;
int preferenceRequests{};
auto hasOwner=+[](){return int(ownerAvailable);};
auto preferOwner=+[](){++preferenceRequests;};
Ref player{1,2};
std::atomic_uintptr_t titleImage{};
void say(const char*){}
enum class DirectorResult {Wait, Refused, Acquired, Unavailable};
struct Scenario {
    const homes::Home* house{};
    uint64_t handle{77},property{},hub{};
    uint32_t active{},thread{},name{},occupancy{homes::occupied};
    int occupiedRequests{},occupiedClears{},swings{};
    bool closed{},ajar{};
    uint32_t roomKey{};
    Vec doorPos{},face{};
    int room{0x4301},currentRoom{},collisionRequests{},unlocks{},clears{},direct{},requests{},properties{};
    Vec pos{};
    bool fadedIn{true},teleporting{},camera{true},playing{true};
    bool locked{true},ready{true},car{},hubEnabled{},propertyEnabled{},scope{};
} s;
float distance2(Vec lhs,Vec rhs){
    const float x=lhs.x-rhs.x,y=lhs.y-rhs.y,z=lhs.z-rhs.z;
    return x*x+y*y+z*z;
}
void movePlayer(Vec point){s.pos=point;}
struct MapScenario {
    int created{},removed{};
    bool live[32]{};
    Vec location[32]{};
} blips;
bool isHub(Ref ref){
    if(ref.lo==s.house->hub->guidLo && ref.hi==s.house->hub->guidHi)return true;
    check(ref.lo==s.house->property->guidLo && ref.hi==s.house->property->guidHi,"only nearby property");
    return false;
}
bool contentEnabled(Ref ref){return isHub(ref)?s.hubEnabled:s.propertyEnabled;}
void enableContent(Ref ref,bool value){(isHub(ref)?s.hubEnabled:s.propertyEnabled)=value;}
void requestContent(Ref ref){if(isHub(ref))++s.requests;else ++s.properties;}
uint64_t contentInstance(Ref ref){return isHub(ref)?s.hub:s.property;}
int simulateReplayScope(uint64_t lo,uint64_t hi,uint32_t program,int hour){
    if(lo || hi)check(isHub({lo,hi}) && program==0x074C5C69 && hour==-1,"only the selected hub");
    s.scope=lo||hi;
    return 1;
}
auto* replayScope=&simulateReplayScope;
DirectorResult callStoryDirector(Ref ref,uint64_t& instance){
    check(s.scope && isHub(ref) && !s.hub,"no duplicate reservation");
    ++s.direct;
    instance=s.hub=15106;
    return DirectorResult::Acquired;
}
#include "../world_safehouses.inl"

namespace h=safehouses;
namespace a=safehouses::access;
uint64_t hash,args[8],result[2];
int count{};
uint64_t* invokeMock(){
    result[0]=result[1]=0;
    if(hash==EngineHash("BLIP_ADD_FOR_COORDS")){
        check(ownerAvailable && count==3 && args[0]==0xFA79D23F && blips.created<31,"native safehouse style");
        const auto id=++blips.created;
        std::memcpy(&blips.location[id],args+1,sizeof(Vec));
        blips.live[id]=true;
        result[0]=id;
    }else if(hash==EngineHash("DOES_BLIP_EXIST"))result[0]=args[0]<32 && blips.live[args[0]];
    else if(hash==EngineHash("GET_BLIP_COORDS")){
        check(args[0]<32 && blips.live[args[0]],"only query existing map marker");
        std::memcpy(result,&blips.location[args[0]],sizeof(Vec));
    }else if(hash==EngineHash("REMOVE_BLIP")){
        int& id=*reinterpret_cast<int*>(args[0]);
        check(ownerAvailable && id>0 && id<32 && blips.live[id],"remove valid blip by pointer");
        blips.live[id]=false;id=0;++blips.removed;
    }else if(hash==EngineHash("_0xD27A19DCD53DA5DB")){
        if(args[0]==homes::layers(*s.house)[0].group)result[0]=s.occupancy;
    }else if(hash==EngineHash("_0xEB259A73699446F5")){
        check(count==8 && args[0]==h::mapOwner && args[3]==3000,"temporary layer lease");
        if(args[1]==homes::layers(*s.house)[0].group){
            check(args[2]==homes::occupied,"request exact occupied state");++s.occupiedRequests;
        }
    }else if(hash==EngineHash("_0xE52EA7D1124F58AF")){
        check(count==3 && args[0]==h::mapOwner,"release only trainer map requests");
        if(args[1]==homes::layers(*s.house)[0].group)++s.occupiedClears;
    }else if(hash==EngineHash("GET_INTERIOR_AT_COORDS")){
        Vec v{};std::memcpy(&v,args,sizeof(v));
        const auto& p=s.house->landing;
        const auto out=s.house->passage().outside;
        check((v.x==s.house->roomX && v.y==s.house->roomY && v.z==s.house->roomZ) ||
              (v.x==out.x && v.y==out.y && v.z==out.z) ||
              (v.x==p.x && v.y==p.y && v.z==p.z),"query the correct floor");
        result[0]=s.room;
    }else if(hash==EngineHash("IS_VALID_INTERIOR"))result[0]=args[0]!=0;
    else if(hash==EngineHash("IS_INTERIOR_READY"))result[0]=s.ready;
    else if(hash==EngineHash("GET_INTERIOR_FROM_ENTITY"))result[0]=s.currentRoom;
    else if(hash==EngineHash("GET_ROOM_KEY_FROM_ENTITY"))result[0]=s.roomKey;
    else if(hash==EngineHash("PIN_INTERIOR_IN_MEMORY") || hash==EngineHash("UNPIN_INTERIOR"))
        check(false,"safehouses must not pin or unpin a streamed room");
    else if(hash==EngineHash("REQUEST_COLLISION_AT_COORD"))++s.collisionRequests;
    else if(hash==EngineHash("GET_ENTITY_COORDS"))std::memcpy(result,args[0]==91?&s.doorPos:&s.pos,sizeof(Vec));
    else if(hash==EngineHash("GET_ENTITY_FORWARD_VECTOR"))std::memcpy(result,&s.face,sizeof(Vec));
    else if(hash==EngineHash("_0x99F2649F4A35382E")){
        check(uint32_t(args[0])==s.house->door,"resolve exact door object");
        result[0]=91;result[1]=92;
    }else if(hash==EngineHash("DOES_ENTITY_EXIST"))result[0]=args[0]==91 && args[1]==92;
    else if(hash==h::doorOpen){
        check(count==2 && args[0]==s.handle && args[1]==0x3e800000,"read swing angle tolerance");
        result[0]=!s.closed && !s.ajar;
    }else if(hash==h::doorClosed){
        check(args[0]==s.handle,"check full-width closed handle");result[0]=s.closed;
    }else if(hash==EngineHash("_0x5FADB2F0AE3EEE7D")){
        check(count==6 && args[0]==s.handle && args[1]==0x3F800000 && args[2] && !args[5],"native door swing");
        ++s.swings;
    }
    else if(hash==EngineHash("IS_PLAYER_TELEPORT_ACTIVE"))result[0]=s.teleporting;
    else if(hash==EngineHash("IS_SCREEN_FADED_IN"))result[0]=s.fadedIn;
    else if(hash==EngineHash("IS_PED_IN_ANY_VEHICLE"))result[0]=s.car;
    else if(hash==EngineHash("IS_GAMEPLAY_CAM_RENDERING"))result[0]=s.camera;
    else if(hash==EngineHash("IS_PLAYER_PLAYING"))result[0]=s.playing;
    else if(hash==EngineHash("IS_THREAD_ACTIVE"))result[0]=s.active && uint32_t(args[0])==s.active;
    else if(hash==h::findDoor){
        check(count==1 && args[0]==s.house->door,"exact entrance hash");result[0]=s.handle;
    }else if(hash==h::doorLocked){
        check(args[0]==s.handle,"current door handle");result[0]=s.locked;
    }else if(hash==h::requestFlags){
        check(count==5 && args[0]==s.handle && args[1]==1 && (args[2]==1 || args[2]==h::passageMask) && !args[3] && !args[4],"temporary entrance flags");
        if(args[2]==1)++s.unlocks;
        s.locked=false;
    }else if(hash==h::clearFlags){
        check(count==2 && args[0]==s.handle && args[1]==1,"matching request release");
        ++s.clears;s.locked=true;
    }
    return result;
}
Vec entrance(){auto& e=s.house->entrance();return {e.x,e.y,e.z,0};}
Vec room(){return {s.house->roomX,s.house->roomY,s.house->roomZ,0};}
void start(size_t index){
    s={};s.house=&homes::all[index];
    h::enter(*s.house,1000);
}
bool tag(uint32_t key,bool real){
    // Both possible layouts are supported, including overlapping VM slots.
    uint64_t slot=key;
    a::NativeCall c{&slot,&slot,1,1};
    a::originalTag=real?+[](a::NativeCall* q){*q->result=1;}:+[](a::NativeCall* q){*q->result=0;};
    a::readTag(&c);
    return slot!=0;
}
void testConditions(){
    a::threadId=[](a::NativeCall* q){*q->result=s.thread;};
    a::threadName=[](a::NativeCall* q){check(q->argc==1 && q->args[0]==s.thread,"name for actual VM id");*q->result=s.name;};
    for(size_t i=0;i<std::size(homes::all);++i){
        start(i);
        s.thread=s.house->hub->name;
        check(!a::hubThread && tag(s.house->chapter,false),"support hub before first observation");
        check(!tag(homes::all[(i+1)%5].chapter,true),"hide only other chapters");
        check(tag(0xFE86C6B5,true)==(i!=1),"motel-specific branch");
        check(tag(0xCC9B51B9,true)==(i>2),"chapter 3 complete only in later chapters");
        s.thread=10919;s.name=s.house->hub->name;
        check(tag(s.house->chapter,false) && a::observedThread==10919,"non-catalogue VM thread at initialization");
        check(tag(0x90E8A8B9,true)==(i!=1) && tag(0x4AB0CC3B,true)==(i!=1),"motel handovers");
        check(tag(0xE5ACEE13,false)==(i==1),"motel inhabited branch");
        s.name=0;
        check(tag(123,true) && !tag(123,false),"unrelated story tag passthrough");
        s.thread=0xDEADBEEF;
        check(!tag(s.house->chapter,false) && tag(0xFE86C6B5,true),"other script unaffected");
        a::ChapterCondition c{};
        c.required={1,1,&s.house->chapter};
        uint32_t excluded[]{0x98175B29,0x63F7F2EB,0xCC9B51B9,0x47B03A5C};
        if(i==2)c.excluded={4,4,excluded};
        check(a::chapterPredicate(*s.house,c)==(i!=3),"catalog chapter condition including reordered exclusions");
        if(i==2){excluded[0]=excluded[1];check(!a::chapterPredicate(*s.house,c),"reject partial match");}
        c.any.count=1;
        check(!a::chapterPredicate(*s.house,c),"unrelated predicate ignored");
        h::leave();
        check(!a::current && !a::hubThread && !s.propertyEnabled && !s.hubEnabled,"release temporary view");
    }
}
void testRooms(){
    for(size_t i=0;i<std::size(homes::all);++i){
        start(i);
        s.currentRoom=0x5801;
        h::inspectRoom(1000,room());
        check(!s.collisionRequests && s.unlocks==1 && !h::stay.lastRoom,"a different interior cannot count as arrival");
        s.currentRoom=s.room;
        h::inspectRoom(1400,room());
        check((h::stay.status&16) && !s.collisionRequests && s.unlocks==1,"observe arrival without repeated requests");
        h::leave();
        check(!h::stay.targetRoom && s.clears==1 && s.locked,"forget room and release door");
    }
    start(1);
    s.car=true;s.room=0;
    h::inspectRoom(1000,entrance());
    check(!h::stay.targetRoom && !s.unlocks,"passing vehicle");
    s.car=false;s.room=0x6801;s.ready=false;
    h::inspectRoom(1400,entrance());
    check(!h::stay.ready && s.collisionRequests==2 && s.unlocks==1,"stream room and unlock from outside motel");
    s.ready=true;s.handle=78;
    h::inspectRoom(1800,entrance());
    check(h::stay.ready && s.collisionRequests==2,"late interior stops collision requests");
    s.room=0;
    h::inspectRoom(2200,entrance());
    check(!h::stay.ready && !h::stay.targetRoom,"do not retain stale room on stream change");
    h::leave();
    check(!s.clears,"never clear a recycled door");
    start(2);
    s.locked=false;
    h::inspectRoom(1000,entrance());
    h::leave();
    check(!s.unlocks && !s.clears,"already unlocked door is not owned");
}
void testDirector(){
    h::resolveOwner=[](uint32_t id){return id==s.hub?s.active:0u;};
    start(2);
    h::inspectRoom(1000,entrance());
    h::updateHub(2000,entrance());
    check(!s.direct && !s.requests && s.properties==1,"wait for property on arrival");
    s.property=111;
    h::updateHub(2100,entrance());
    check(s.requests==1 && !s.direct,"give property dispatcher first opportunity");
    h::updateHub(2900,entrance());
    check(s.direct==1 && !s.scope && !a::hubThread && h::stay.reservation==15106,"initial reservation without owner");
    h::updateHub(2950,entrance());
    s.hub=0;
    h::updateHub(3224,entrance());
    check(h::stay.attempts==1 && !h::stay.requested && !h::stay.reservation,"16:44:01 short-lived reservation");
    h::updateHub(3900,entrance());
    check(s.requests==1 && s.direct==2 && !s.scope,"Bayside dropped request retries through director");
    s.hub=16385;
    h::updateHub(3950,entrance());
    check(!a::hubThread && h::stay.attempts==1,"a new reservation alone is not success");
    s.active=s.house->hub->name;
    h::updateHub(4050,entrance());
    check(a::hubThread==s.active && !h::stay.attempts && s.direct==2,"observe native recovery");
    s.hub=0;
    h::updateHub(9100,entrance());
    check(a::hubThread==s.active && s.direct==2,"existing VM prevents duplicate start");
    state.activeMission.owner=1;
    h::tick(9200);
    check(!h::stay.home && !a::current && s.clears==1 && !h::stay.targetRoom,"mission takes control");
    state.activeMission.owner=0;
}
void testMap(){
    namespace m=h::map;
    m::update(1000,true);
    check(blips.created==5 && m::lastCount==5,"five simultaneous map markers");
    for(size_t i=0;i<5;++i){
        auto& entry=homes::all[i].entrance();
        auto v=blips.location[m::handles[i]];
        check(v.x==entry.x && v.y==entry.y && v.z==entry.z,"markers agree with quick travel");
    }
    check(blips.location[m::handles[4]].z<11.f,"tower street entrance");
    m::update(4000,true);
    check(blips.created==5,"no duplicate map markers");
    blips.live[1]=false;
    blips.location[2].x+=125.f;
    m::update(7000,true);
    check(blips.created==7 && blips.live[2] && !blips.removed,"replace missing / recycled IDs without deleting another marker");
    ownerAvailable=false;
    m::toggle(false);
    check(m::pendingRemoval && !blips.removed && preferenceRequests,"defer removal until valid owner");
    ownerAvailable=true;
    m::update(10000,false);
    check(!m::pendingRemoval && blips.removed==5 && blips.live[2],"remove only our five markers");
    m::nextCheck=0;
}
void testHandover(){
    constexpr uint32_t groups[]{0xB4832A65,0x1E021056,0x9E253B82,0x309B8995,0xB2F8B82B};
    for(size_t i=0;i<5;++i){
        s={};s.house=&homes::all[i];
        check(homes::layers(*s.house)[0].group==groups[i],"correct property-specific selector");
        s.occupancy=i==1?0xA69DE13A:0xE4DF46D5;
        h::enter(*s.house,1000);
        check(s.occupiedRequests==1 && !s.hubEnabled && (h::stay.pendingLayers&1),"restore occupancy before hub");
        h::repair(1200);
        check(s.occupiedRequests==1,"no per-frame map spam");
        if(i==1)s.occupancy=0xAEF8AB2C;
        h::repair(2600);
        check(s.occupiedRequests==2,"renew when story contests ownership");
        s.occupancy=homes::occupied;
        h::repair(2900);
        h::updateHub(2900,entrance());
        check(s.hubEnabled && !(h::stay.pendingLayers&1),"confirm occupied before enabling activities");
        h::leave();
        check(s.occupiedClears==1 && !s.hubEnabled,"return control on departure");
        start(i);
        h::leave();
        check(!s.occupiedRequests && !s.occupiedClears,"never claim a natural residence");
    }
    start(1);
    s.room=0x5B601;s.handle=0x71648F0105BE0BEFull;s.closed=true;s.locked=false;
    s.doorPos={-5362.7036f,3483.084f,67.08043f,0};
    Vec at{-5362.1f,3483.4f,66.7f,0};
    h::inspectRoom(1000,at);
    check(s.swings==1 && !s.unlocks,"17:14 motel shut but unlocked");
    h::inspectRoom(1400,at);
    s.car=true;
    h::inspectRoom(3800,at);
    s.car=false;s.ready=false;
    h::inspectRoom(4300,at);
    s.ready=true;s.doorPos.z+=5;
    h::inspectRoom(4800,at);
    check(s.swings==1,"respect cooldown, vehicle, streaming and floor");
    s.doorPos.z-=5;s.closed=false;
    h::inspectRoom(5200,at);
    check(s.swings==1,"do not force an already open entrance");
    s.ajar=true;
    h::inspectRoom(5600,at);
    check(s.swings==2,"an unlocked but barely open entrance still needs to swing");
    h::leave();
    check(s.clears==1,"release the swing request once");
}
void testAccessOnlyPassage(){
    for(unsigned i:{1u,2u}){
        s={};s.house=&homes::all[i];
        const auto path=s.house->passage();
        s.roomKey=path.outerKey;s.currentRoom=s.roomKey?s.room:0;
        const float sign=i==1?-1.f:1.f;
        auto p=entrance();p.z=path.outside.z;
        s.face={sign*.71f,sign*.71f};
        auto approach=[&](){
            h::Passage passage{};
            s.pos=p;
            h::stepPassage(passage,1000,{p.x-sign*.5f,p.y-sign*.5f,p.z});
            for(int t=1200;t<3000;t+=100)h::stepPassage(passage,t,p);
            return distance2(s.pos,p)>1.f;
        };
        check(!approach(),"locked threshold");
        s.locked=false;s.closed=true;
        check(!approach(),"closed threshold");
        s.closed=false;s.ready=false;
        check(!approach(),"missing interior");
        s.ready=true;
        check(approach() && !s.requests && !s.properties && !s.occupiedRequests,
              "known open passage without claiming a property");
    }
}
void testDoorApproach(){
    for(unsigned i:{1u,2u}){
        start(i);
        const auto path=s.house->passage();
        h::stay.ready=true;h::stay.propertyInstance=13;h::stay.reservation=17;h::stay.targetRoom=s.room;
        auto p=entrance();p.z=path.outside.z;
        const int corridor=path.outerKey?s.room:0;
        const float sign=i==1?-1.f:1.f;
        Vec approach{p.x-sign*.5f,p.y-sign*.5f,p.z,0};
        s.face={sign*.71f,sign*.71f,0,0};
        auto approachDoor=[&](uint64_t now,Vec point){
            h::stepDoor(now,point,corridor,path.outerKey);
        };
        for(int t=1200;t<2600;t+=200)approachDoor(t,p);
        check(!h::stay.doorCooldown,"standing by a doorway is not approaching");
        approachDoor(2600,approach);approachDoor(2800,p);
        s.car=true;approachDoor(3100,p);s.car=false;
        check(!h::stay.approach.seen,"vehicle cancels crossing");
        approachDoor(3400,approach);approachDoor(3600,p);
        s.face.x*=-1;approachDoor(3800,p);s.face.x*=-1;
        for(int t=4000;t<=5000;t+=200)approachDoor(t,p);
        check(!h::stay.doorCooldown,"turning aside cancels crossing");
        approachDoor(5200,approach);approachDoor(5400,p);
        const Vec rebound{p.x-.2f*sign,p.y,p.z,0};
        for(int t=5600;t<=6400;t+=200)approachDoor(t,rebound);
        check(!h::stay.doorCooldown,"give the door time to open first");
        ownerAvailable=false;
        approachDoor(6600,p);
        check(h::stay.doorCooldown && s.pos.x==s.house->landing.x,"blocked pedestrian enters correct home");
        s.face.x*=-1;s.face.y*=-1;
        const Vec inside{p.x+sign*.5f,p.y+sign*.5f,p.z,0};
        h::stepDoor(6800,inside,s.room,path.innerKey);
        check(!h::stay.approach.seen,"no immediate bounce back");
        h::stepDoor(9400,inside,s.room,path.innerKey);
        for(int t=9600;t<=10900;t+=200)h::stepDoor(t,p,s.room,path.innerKey);
        check(s.pos.x==path.outside.x,"player can exit with no mission entity owner tick");
        ownerAvailable=true;
        s.face.x*=-1;s.face.y*=-1;
        // Start each negative case from a real pending crossing. Interrupt
        // it just before the dwell expires, then hold at the threshold.
        for(int scenario=0;scenario<9;++scenario){
            const uint64_t t=17000+scenario*4000;
            approachDoor(t,approach);approachDoor(t+200,p);
            for(int k=400;k<=1000;k+=200)approachDoor(t+k,p);
            check(h::stay.approach.blocked,"pending pedestrian before interruption");
            switch(scenario){
            case 0: ++player.lo;approachDoor(t+1300,p);--player.lo;break;
            case 1: h::arrive(*s.house,t+1200);approachDoor(t+1300,p);h::arrival={};break;
            case 2: h::stepDoor(t+1300,p,s.room,0x87654321);break;
            case 3: approachDoor(t+1300,{p.x,p.y,p.z+3.5f,0});break;
            case 4: h::stay.ready=false;approachDoor(t+1300,p);h::stay.ready=true;break;
            case 5: h::stay.reservation=0;approachDoor(t+1300,p);h::stay.reservation=17;break;
            case 6: s.camera=false;approachDoor(t+1300,p);s.camera=true;break;
            case 7: h::stay.occupancy=0;approachDoor(t+1300,p);h::stay.occupancy=homes::occupied;break;
            case 8: approachDoor(t+1300,approach);break;
            }
            for(int k=1500;k<3000;k+=200)approachDoor(t+k,scenario==8?approach:p);
            check(s.pos.x==path.outside.x && !h::stay.approach.blocked,"interrupted crossing stays cancelled");
            h::stay.approach={};
        }
        h::leave();
    }
}
void testMotelArrival(){
    static_assert(EngineHash("PIN_INTERIOR_IN_MEMORY")==0x564900003ADA414Eull);
    s={};s.house=&homes::all[1];
    s.pos={-5362.7f,3483.1f,69.9f,0};
    s.room=0x5B601;s.currentRoom=0;s.handle=0x71648F0105BE0BEFull;
    s.locked=false;
    travel=true;
    h::tick(1000);
    travel=false;s.teleporting=true;
    h::tick(2000);
    s.teleporting=false;s.fadedIn=false;
    h::tick(2350);
    check(!h::stay.home && !s.properties,"no access during teleport or fade");
    s.fadedIn=true;
    h::tick(2700);
    h::tick(3449);
    check(!h::stay.home && !s.properties,"skip arrival tick and settle");
    h::tick(3450);
    check(h::stay.home==s.house && h::stay.targetRoom==0x5B601 && h::stay.ready &&
          !(h::stay.status&16) && !s.unlocks && !s.collisionRequests && s.properties==1,
          "17:05:21.485 motel ready, door unlocked, player outside");
    s.property=111;s.currentRoom=s.room;
    h::tick(4450);
    check((h::stay.status&16) && h::stay.pendingLayers && !s.requests,"entered while motel furniture streams");
    h::tick(6950);
    check(s.requests==1 && !s.collisionRequests,"pending furniture does not prevent native activities");
    s.active=s.house->hub->name;
    h::tick(7300);
    check(a::hubThread==s.active && !s.direct,"observe native hub");
    travel=true;
    h::tick(7301);
    check(!h::stay.home && !s.clears,"subsequent travel cleans up without claiming the door");
    travel=false;
}
void testHomeTravel(){
    a::originalChapter=[](const a::ChapterCondition*,void*){return 0;};
    a::ChapterCondition guard{};
    guard.required={1,1,&homes::all[2].chapter};
    guard.excluded={4,4,a::baysideExcluded};
    a::streaming=&homes::all[2];
    check(a::checkChapter(&guard,nullptr) && !a::current,"preload just the selected destination's chapter");
    guard.required.keys=&homes::all[1].chapter;
    guard.excluded={};
    check(!a::checkChapter(&guard,nullptr),"keep other residences on their own chapter");
    a::originalChapter=[](const a::ChapterCondition*,void*){return 2;};
    check(a::checkChapter(&guard,nullptr)==2,"preserve unevaluated state for unrelated content");
    guard.required.keys=&homes::all[2].chapter;
    guard.excluded={4,4,a::baysideExcluded};
    check(a::checkChapter(&guard,nullptr)==1,"pass full 32-bit success value to the dispatcher");
    a::streaming=nullptr;
    a::originalChapter=nullptr;
    for(size_t i=0;i<std::size(homes::all);++i){
        start(i);
        const auto& point=s.house->approach();
        const Vec p{point.x,point.y,point.z,0};
        const auto landing=s.house->landing;
        const Vec expected{landing.x,landing.y,landing.z,0};
        check(s.house->isDestination(entrance().x,entrance().y,entrance().z) && !s.house->isDestination(p.x+1.f,p.y,p.z),
              "only the selected original home destination");
        s.pos=p;
        if(i==2){s.currentRoom=s.room;s.roomKey=0xEA5C7C26;}
        h::inspectRoom(1200,p);
        check(!h::stay.lastRoom,"corridor is not the apartment");
        h::stepArrival(1400,p);
        check(!h::arrival.home,"no automatic entry when passing a home");
        h::arrive(*s.house,1600);
        h::stepArrival(1800,p);
        check(!h::arrival.stable,"require the property before entry");
        h::stay.propertyInstance=100;
        h::stepArrival(2200,p);
        h::stepArrival(3600,p);
        check(!distance2(s.pos,p),"wait for streaming");
        ownerAvailable=false;
        h::stepArrival(4250,p);
        check(!h::arrival.moved && !distance2(s.pos,p),"wait for an entity owner tick");
        ownerAvailable=true;
        h::stepArrival(4300,p);
        check(!distance2(s.pos,expected) && h::arrival.moved,"two-stage on-foot arrival");
        s.currentRoom=s.room;s.roomKey=0x709B882B;
        h::inspectRoom(4900,s.pos);
        h::stepArrival(5000,s.pos);
        check(!h::arrival.home && h::stay.lastRoom,"confirm target room");
        s.car=true;
        h::arrive(*s.house,5500);
        h::stepArrival(5600,p);
        check(!h::arrival.home,"vehicle cancels pending arrival");
        s.car=false;
        h::arrive(*s.house,5700);
        player.lo++;
        h::stepArrival(5800,p);
        player.lo--;
        check(!h::arrival.home,"player change cancels pending arrival");
        if(i==1){
            s.pos=p;
            s.camera=false;
            s.playing=false;
            h::stay.reservation=101;
            h::arrive(*s.house,6000);
            h::stepArrival(6300,p);
            check(!h::arrival.stable,"wait if the player is unavailable");
            s.playing=true;
            h::stepArrival(6800,p);
            h::stepArrival(8400,p);
            check(h::arrival.moved && !distance2(s.pos,expected),"idle camera during requested motel trip");
            h::arrival={};
        }
        h::leave();
    }
}
void testBindings(const wchar_t* path){
    std::ifstream file(path,std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    IMAGE_SECTION_HEADER code{};
    file.read(reinterpret_cast<char*>(&dos),sizeof(dos));
    check(file && dos.e_magic==IMAGE_DOS_SIGNATURE,"DOS header");
    file.seekg(dos.e_lfanew);
    file.read(reinterpret_cast<char*>(&nt),sizeof(nt));
    file.read(reinterpret_cast<char*>(&code),sizeof(code));
    check(file && nt.Signature==IMAGE_NT_SIGNATURE && nt.FileHeader.TimeDateStamp==1794606036u &&
          code.VirtualAddress==0x1000 && code.SizeOfRawData==0x5f3fa00,"local executable layout");
    const auto bytes=code.VirtualAddress+code.SizeOfRawData;
    auto* copy=static_cast<std::byte*>(VirtualAlloc(nullptr,bytes,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    check(copy,"private image allocation");
    file.seekg(code.PointerToRawData);
    file.read(reinterpret_cast<char*>(copy+code.VirtualAddress),code.SizeOfRawData);
    check(file.good(),"read executable");
    a::originalTag=nullptr;
    DWORD old{};
    check(VirtualProtect(copy,bytes,PAGE_EXECUTE_READ,&old),"private text copy");
    const auto image=reinterpret_cast<uintptr_t>(copy);
    check(a::bind(image),"validate local safehouse bindings");
    for(auto& b:a::bindings)check(copy[b.rva]==std::byte{0xE9},"all four detours installed");
    a::disable();
    check(a::bind(image),"repeat toggle");
    a::disable();
    for(auto& b:a::bindings){
        check(copy[b.rva]!=std::byte{0xE9},"restore original instructions");
        MH_RemoveHook(copy+b.rva);
    }
    VirtualFree(copy,0,MEM_RELEASE);
}
}
int wmain(int argc,wchar_t** argv){
    shvi_api api{};
    api.size=sizeof(api);api.log=[](const char*){};
    api.native_init=[](uint64_t key){hash=key;count=0;};
    api.native_push64=[](uint64_t slot){check(count<8,"argument count");args[count++]=slot;};
    api.native_call=invokeMock;
    shvi::api()=&api;
    testConditions();
    testRooms();
    testDirector();
    testMap();
    testHandover();
    testDoorApproach();
    testAccessOnlyPassage();
    testMotelArrival();
    testHomeTravel();
    if(argc==2)testBindings(argv[1]);
    std::puts("Safehouse checks passed");
}
