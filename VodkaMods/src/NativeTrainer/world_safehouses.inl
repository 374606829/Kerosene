// Included in world.cpp on the SHVI story tick.
namespace safehouses {
#include "safehouse_access.inl"
#include "safehouse_map.inl"

using ResolveOwner=uint32_t(__cdecl*)(uint32_t);
ResolveOwner resolveOwner{};
constexpr uint32_t mapOwner=0x4635484D; // Private F5HM world-state request owner.
struct DoorApproach {
    Ref actor{};
    Vec sample{};
    bool exiting{};
    uint64_t seen{},approached{},blocked{};
};
struct Stay {
    const homes::Home* home{};
    bool hubEnabledHere{},propertyEnabledHere{},requested{},ready{},needsHub{};
    uint32_t claimed{},pendingLayers{},attempts{};
    uint64_t renew{},nextLaunch{},waitingSince{},reservation{},nextReport{},nextInterior{};
    uint64_t enteredAt{},nextProperty{},nextStatus{},doorLease{},nextDoor{},propertyInstance{};
    uint64_t nextSwing{},nextOccupancy{};
    DoorApproach approach{};
    uint64_t doorCooldown{};
    uint32_t occupancy{~0u};
    int lastRoom{},targetRoom{};
    uint32_t status{~0u};
    uint32_t lastDamage{~0u};
};
Stay stay{};
uint64_t nextPoll{};
bool arriving{};
// Only an explicit on-foot story destination can arm the second leg.
// A waypoint, driving past the door, or opening the menu never does.
struct Arrival {
    const homes::Home* home{};
    Ref actor{};
    uint64_t start{},stable{},moved{};
    int room{};
    Vec outside{};
};
Arrival arrival{};
void arrive(const homes::Home& home,uint64_t now){
    arrival={&home,player,now};
}

Ref guid(const Discovery& d){return {d.guidLo,d.guidHi};}
void report(const char* status,uint32_t extra=0) {
    char msg[196];
    snprintf(msg,sizeof(msg),"F5 safehouses: %s hub=%08X property=%08X reservation=%llu thread=%u layers=%X detail=%08X",
             status,stay.home->hub->name,stay.home->property->name,stay.reservation,access::hubThread.load(),stay.claimed,extra);
    shvi::api()->log(msg);
}

// Same per-owner requests as storyhubs (the 05A7BD cleanup) and gamemodes::0BE826.
// Refresh a finite lease so map changes also expire on an unexpected unload.
uint32_t layerState(uint32_t group){
    return shvi::invoke<uint32_t>(shvi::sdk::EngineHash("_0xD27A19DCD53DA5DB"),group);
}
constexpr auto findDoor=shvi::sdk::EngineHash("_0xB8F41C8FCC445A9F");
constexpr auto doorLocked=shvi::sdk::EngineHash("_0x3ADEA79DDF95AD81");
constexpr auto requestFlags=shvi::sdk::EngineHash("_0x395269F19E3F424E");
constexpr auto clearFlags=shvi::sdk::EngineHash("_0xADC134C21B0AB75D");
constexpr auto doorClosed=shvi::sdk::EngineHash("IS_DOOR_CLOSED");
constexpr auto doorOpen=shvi::sdk::EngineHash("_0x53E6C6D4AD58F0D5");
constexpr uint32_t passageMask=0x01200001; // 091BD8 swing flags plus lock
void releaseDoor(){
    if(!stay.doorLease)return;
    const auto door=shvi::invoke<uint64_t>(findDoor,stay.home->door);
    // A stream change can recycle the handle. Don't clear a new door's
    // request or a lock subsequently imposed by the story.
    if(door && door==stay.doorLease && !shvi::invoke<bool>(doorLocked,door))
        shvi::invoke<void>(clearFlags,door,1u);
    stay.doorLease=0;
}
// For the two vacated apartments the scripted door can report full travel
// even though the former doorway still blocks the player. Give normal
// movement priority. Require a recent approach on the correct floor, then
// a sustained stop facing through the opening on the same side of the door.
void crossThreshold(const homes::Home& home,DoorApproach& a,uint64_t& cooldown,int targetRoom,
                    uint64_t now,const Vec& pos,int room,uint32_t key,bool managed){
    const auto path=home.passage();
    if(!path.innerKey)return;
    const auto& entry=home.entrance();
    const bool exiting=key==path.innerKey && room==targetRoom;
    const bool outside=key==path.outerKey && (path.outerKey?room==targetRoom:!room);
    float x=pos.x-entry.x,y=pos.y-entry.y;
    if(arrival.home || now<cooldown || (!exiting && !outside) ||
       x*x+y*y>16.f || std::abs(pos.z-path.outside.z)>1.f ||
       !n::IS_SCREEN_FADED_IN() || !n::IS_GAMEPLAY_CAM_RENDERING() ||
       !n::IS_PLAYER_PLAYING(n::GET_PLAYER_INDEX()) || n::IS_PED_IN_ANY_VEHICLE(player,false,false,false)){
        a={};return;
    }
    if(managed)nextPoll=std::min(nextPoll,now+100);
    if(!a.seen || now-a.seen>650 || a.exiting!=exiting || a.actor.lo!=player.lo ||
       a.actor.hi!=player.hi || distance2(pos,a.sample)>2.25f){
        a={player,pos,exiting,now};return;
    }
    a.seen=now;
    const auto& target=exiting?path.outside:home.landing;
    const float dx=target.x-pos.x,dy=target.y-pos.y;
    const float len=std::sqrt(dx*dx+dy*dy);
    const auto face=n::GET_ENTITY_FORWARD_VECTOR(player);
    if(!(len>0.8f && face.x*dx+face.y*dy>0.68f*len)){
        a={player,pos,exiting,now};return;
    }
    const float mx=pos.x-a.sample.x,my=pos.y-a.sample.y;
    // At a blocked door the ped takes a short sideways/recoil step. Keep
    // the last forward approach until a real retreat or change of facing.
    const float progress=(mx*dx+my*dy)/len;
    if(progress>0.28f || progress<-.34f || mx*mx+my*my>.50f*.50f){
        a.sample=pos;
        a.approached=progress>0.28f?now:0;
        a.blocked=0;
        return;
    }
    if(x*x+y*y>1.45f*1.45f || !a.approached || (!a.blocked && now-a.approached>1800)){
        a.blocked=0;return;
    }
    const Vec dest{target.x,target.y,target.z,0};
    if(!a.blocked){
        a.blocked=now;
        n::REQUEST_COLLISION_AT_COORD(dest);
        return;
    }
    // Like stepVisit, move the existing player on the current script tick.
    // A script that can create mission entities may never run indoors.
    if(now-a.blocked<850)return;
    if(!exiting && n::GET_INTERIOR_AT_COORDS(dest)!=targetRoom){
        if(managed)report("door destination unavailable",key);
        a={};return;
    }
    if(!managed){
        const auto door=shvi::invoke<uint64_t>(findDoor,home.door);
        if(!door || shvi::invoke<bool>(doorLocked,door) || !shvi::invoke<bool>(doorOpen,door,0.25f))return;
    }
    a={};
    cooldown=now+2400;
    if(managed){
        stay.nextInterior=stay.nextStatus=0;
        report(exiting?"door exit assisted":"door entry assisted",key);
    }else shvi::api()->log("F5 building access: former residence threshold assisted");
    movePlayer(dest);
}
void stepDoor(uint64_t now,const Vec& pos,int room,uint32_t key){
    if(!stay.ready || !stay.propertyInstance || !stay.reservation || stay.occupancy!=homes::occupied){
        stay.approach={};return;
    }
    crossThreshold(*stay.home,stay.approach,stay.doorCooldown,stay.targetRoom,now,pos,room,key,true);
}
// The access-only toggle never activates property scripts or changes ownership.
// Reuse only the known two-sided passages when their rooms already exist.
struct Passage {
    DoorApproach approach{};
    uint64_t cooldown{};
    const homes::Home* home{};
};
void stepPassage(Passage& p,uint64_t now,Vec pos){
    for(const auto& home:homes::all){
        if(!home.passage().innerKey)continue;
        const auto& entry=home.entrance();
        if(distance2(pos,{entry.x,entry.y,entry.z,0})>20.f)continue;
        const int target=n::GET_INTERIOR_AT_COORDS({home.roomX,home.roomY,home.roomZ,0});
        if(!target || !n::IS_VALID_INTERIOR(target) || !n::IS_INTERIOR_READY(target))break;
        if(p.home!=&home)p={{},0,&home};
        const int room=n::GET_INTERIOR_FROM_ENTITY(player);
        crossThreshold(home,p.approach,p.cooldown,target,now,pos,room,
                       room?n::GET_ROOM_KEY_FROM_ENTITY(player):0u,false);
        return;
    }
    p={};
}
void inspectRoom(uint64_t now,const Vec& pos){
    if(now<stay.nextInterior)return;
    const auto& home=*stay.home;
    const Vec anchor{home.roomX,home.roomY,home.roomZ,0};
    const bool close=home.atEntrance(pos.x,pos.y,pos.z);
    stay.nextInterior=now+(close?300:1000);
    // Observe the streamed interior without claiming a script-owned pin.
    // The pin native faulted on arrival even with a valid, ready room.
    const int target=n::GET_INTERIOR_AT_COORDS(anchor);
    stay.targetRoom=target && n::IS_VALID_INTERIOR(target)?target:0;
    stay.ready=stay.targetRoom && n::IS_INTERIOR_READY(stay.targetRoom);
    if(close && !stay.ready)n::REQUEST_COLLISION_AT_COORD(anchor);
    const auto door=shvi::invoke<uint64_t>(findDoor,home.door);
    const bool locked=door && shvi::invoke<bool>(doorLocked,door);
    // The auto-generated wrapper truncates this title's 64-bit door handle.
    const bool closed=door && shvi::invoke<bool>(doorClosed,door);
    const bool onFoot=close && !n::IS_PED_IN_ANY_VEHICLE(player,false,false,false);
    if(!close)releaseDoor();
    else if(locked && now>=stay.nextDoor && onFoot){
        // Same scripted flag request as the original entrance controllers:
        // mask bit 0 (lock), value 0. No swing, collision or position override.
        shvi::invoke<void>(requestFlags,door,1u,1u,0u,0u);
        stay.doorLease=door;
        stay.nextDoor=now+1200;
        report("door unlock requested",home.door);
    }
    const int room=n::GET_INTERIOR_FROM_ENTITY(player);
    const auto roomKey=room?n::GET_ROOM_KEY_FROM_ENTITY(player):0u;
    const bool inside=stay.ready && room==stay.targetRoom &&
        !(&home==&homes::all[2] && roomKey==0xEA5C7C26); // shared corridor
    // An unlocked door can still be shut after the handover. Use the
    // controller's 091BD8 swing request only at the actual streamed door,
    // never at the tower lobby, from a vehicle or for a missing room.
    const bool formerRoom=&home==&homes::all[1] || &home==&homes::all[2];
    const bool passable=door && (formerRoom?shvi::invoke<bool>(doorOpen,door,0.25f):!closed);
    if(onFoot && door && (formerRoom || closed) && !locked && stay.ready && stay.occupancy==homes::occupied &&
       now>=stay.nextSwing && (n::IS_GAMEPLAY_CAM_RENDERING() || (formerRoom && stay.reservation))){
        const auto entity=shvi::nativedb::CAM::_0x99F2649F4A35382E(static_cast<int>(home.door));
        const bool existsHere=(entity.lo || entity.hi) && n::DOES_ENTITY_EXIST(entity);
        const auto origin=existsHere?n::GET_ENTITY_COORDS(entity,true):Vec{};
        if(formerRoom && now>=stay.nextStatus){
            char msg[156];
            snprintf(msg,sizeof(msg),"F5 safehouses: door object=%d position=%.2f,%.2f,%.2f passable=%d closed=%d hub=%08X",
                existsHere,origin.x,origin.y,origin.z,passable,closed,home.hub->name);
            shvi::api()->log(msg);
        }
        if(!passable && existsHere){
            const float dx=origin.x-pos.x,dy=origin.y-pos.y,dz=origin.z-pos.z;
            if(dx*dx+dy*dy<2.5f*2.5f && std::abs(dz)<2.f){
                if(formerRoom){
                    shvi::invoke<void>(requestFlags,door,1u,passageMask,0u,0u);
                    stay.doorLease=door;
                }
                shvi::nativedb::_UNNAMED::_0x5FADB2F0AE3EEE7D(door,1.f,true,pos,0);
                stay.nextSwing=now+2500;
                report("entrance swing",home.door);
            }
        }
    }
    const uint32_t status=unsigned(close)|(unsigned(door!=0)<<1)|(unsigned(locked)<<2)|
                          (unsigned(stay.ready)<<3)|(unsigned(inside)<<4)|(unsigned(closed)<<5);
    if(stay.status!=status || now>=stay.nextStatus){
        char line[384];
        snprintf(line,sizeof(line),"F5 safehouses: access hub=%08X door=%08X handle=%llX locked=%d closed=%d near=%d "
                 "room=%08X ready=%d playerRoom=%08X roomKey=%08X inside=%d propertyInstance=%llu thread=%08X "
                 "chapterChecks=%u tagReads=%u ownerReads=%u occupied=%d script=%08X pos=%.1f,%.1f,%.1f enabled=%d cam=%d",
                 home.hub->name,home.door,door,locked,closed,close,stay.targetRoom,stay.ready,room,roomKey,inside,
                 stay.propertyInstance,access::hubThread.load(),access::chapterMatches.load(),
                 access::tagReads.load(),access::ownerReads.load(),stay.occupancy==homes::occupied,
                 access::observedName.load(),pos.x,pos.y,pos.z,contentEnabled(guid(*home.hub)),n::IS_GAMEPLAY_CAM_RENDERING());
        shvi::api()->log(line);
        stay.status=status;
        stay.nextStatus=now+(inside && access::hubThread.load()?15000:4000);
    }
    if(!inside){stay.lastRoom=0;return;}
    if(stay.lastRoom!=room){
        stay.lastRoom=room;
        stay.lastDamage=~0u;
        report("interior loaded",room);
    }
    uint32_t damage{};
    if(stay.home==&homes::all[0]){
        constexpr uint32_t damaged[]{0xAB5C6C8C,0x94FD3F7A,0xC64B28C7,0xC3D013A2};
        if(!n::_IS_INTERIOR_ENTITY_SET_VALID(room,static_cast<int>(damaged[0])))return;
        for(unsigned i=0;i<std::size(damaged);++i)
            if(n::IS_INTERIOR_ENTITY_SET_ACTIVE(room,static_cast<int>(damaged[i])))damage|=1u<<i;
    }
    if(stay.lastDamage!=damage){
        stay.lastDamage=damage;
        if(stay.home==&homes::all[0])report("visible damage mask",damage);
    }
}
void repair(uint64_t now){
    const auto layers=homes::layers(*stay.home);
    if(layers.empty())return;
    const bool renew=now>=stay.renew;
    uint32_t pending{};
    for(unsigned i=0;i<layers.size();++i){
        const auto& layer=layers[i];
        const uint32_t bit=1u<<i;
        const auto current=layerState(layer.group);
        const bool broken=layer.needsRepair(current);
        if(i==0 && stay.occupancy!=current){
            stay.occupancy=current;
            stay.nextStatus=0;
            report(broken?"residence pending":"residence occupied",current);
        }
        if(broken)pending|=bit;
        if(!(stay.claimed&bit) && !broken)continue;
        if(!renew && (stay.claimed&bit) && !(i==0 && broken && now>=stay.nextOccupancy))continue;
        shvi::invoke<void>(shvi::sdk::EngineHash("_0xEB259A73699446F5"),
                           mapOwner,layer.group,layer.intact,3000u,1u,0u,12.f,0u);
        stay.claimed|=bit;
        if(i==0)stay.nextOccupancy=now+1500;
    }
    stay.pendingLayers=pending;
    if(renew)stay.renew=now+5000;
    if(now>=stay.nextReport){
        report(pending?"map state pending":"map state matched",pending);
        stay.nextReport=now+(pending?5000:30000);
    }
}
void leave(){
    if(!stay.home){access::clear();return;}
    report("released");
    access::clear();
    releaseDoor();
    const auto layers=homes::layers(*stay.home);
    for(unsigned i=0;i<layers.size();++i)if(stay.claimed&(1u<<i))
        shvi::invoke<void>(shvi::sdk::EngineHash("_0xE52EA7D1124F58AF"),mapOwner,layers[i].group,1u);
    // Never stop a pre-existing hub or overwrite another chapter's real grants.
    if(stay.hubEnabledHere)enableContent(guid(*stay.home->hub),false);
    if(stay.propertyEnabledHere)enableContent(guid(*stay.home->property),false);
    stay={};
}
void enter(const homes::Home& home,uint64_t now){
    stay.home=&home;
    access::current.store(&home);
    access::streaming=nullptr;
    const auto hub=guid(*home.hub), property=guid(*home.property);
    stay.propertyEnabledHere=!contentEnabled(property);
    stay.needsHub=!contentEnabled(hub);
    repair(now);
    if(stay.propertyEnabledHere)enableContent(property,true);
    if(stay.needsHub && stay.occupancy==homes::occupied){
        enableContent(hub,true);
        stay.hubEnabledHere=true;
    }
    stay.propertyInstance=contentInstance(property);
    if(!stay.propertyInstance)requestContent(property);
    stay.enteredAt=now;
    stay.nextProperty=now+2500;
    stay.nextLaunch=now+900;
    report("entered",home.hub->entry);
}
void observe(uint64_t reservation) {
    const auto known=access::hubThread.load();
    if(reservation && stay.reservation==reservation && known && n::IS_THREAD_ACTIVE(static_cast<int32_t>(known),false))return;
    auto owner=reservation?resolveOwner(static_cast<uint32_t>(reservation)):0u;
    if(owner && !n::IS_THREAD_ACTIVE(static_cast<int32_t>(owner),false))owner=0;
    const auto observed=access::observedThread.load();
    if(!owner && observed && n::IS_THREAD_ACTIVE(static_cast<int32_t>(observed),false))owner=observed;
    if(!owner && n::IS_THREAD_ACTIVE(static_cast<int32_t>(stay.home->hub->name),false))
        owner=stay.home->hub->name;
    const auto previous=access::hubThread.exchange(owner);
    const bool changed=stay.reservation!=reservation || previous!=owner;
    stay.reservation=reservation;
    if(changed){
        stay.nextStatus=0;
        report(owner?"hub thread":"reservation");
    }
}
void updateHub(uint64_t now,const Vec& pos){
    const auto& home=*stay.home;
    const auto hub=guid(*home.hub),property=guid(*home.property);
    stay.propertyInstance=contentInstance(property);
    if(!stay.propertyInstance && now>=stay.nextProperty){
        if(stay.propertyEnabledHere && !contentEnabled(property))enableContent(property,true);
        requestContent(property);
        stay.nextProperty=now+4000;
    }
    if(stay.needsHub && !stay.hubEnabledHere && (stay.occupancy==homes::occupied || now-stay.enteredAt>=3500)){
        if(!contentEnabled(hub)){
            enableContent(hub,true);
            stay.hubEnabledHere=true;
        }
        stay.needsHub=false;
    }
    const auto instanceNow=contentInstance(hub);
    const bool pending=stay.reservation && !access::hubThread.load();
    observe(instanceNow);
    if(access::hubThread.load()){
        stay.attempts=0;
        stay.waitingSince=0;
        stay.nextLaunch=now+2000;
        return;
    }
    if(instanceNow){
        // A reservation is not a running hub. Watch short-lived launches
        // until the owner appears. Never launch on top of a live request.
        if(!stay.waitingSince)stay.waitingSince=now;
        if(now-stay.waitingSince<1500)nextPoll=now+50;
        return;
    }
    if(pending){
        ++stay.attempts;
        stay.waitingSince=0;
        stay.requested=false;
        stay.nextLaunch=now+(stay.attempts<3?500:stay.attempts<5?4000:30000);
        report("reservation dropped",stay.attempts);
        if(!contentEnabled(hub)){
            enableContent(hub,true);
            stay.hubEnabledHere=true;
            report("hub re-enabled");
        }
    }
    if(now<stay.nextLaunch || !n::IS_GAMEPLAY_CAM_RENDERING())return;
    // Natural trigger volumes remain active. Do not force an interior
    // reservation for someone merely passing the building on the road.
    if(!home.canLaunch(pos.x,pos.y,pos.z) || n::IS_PED_IN_ANY_VEHICLE(player,false,false,false))return;
    // Warm up the separate property and the actual apartment before asking
    // for the activity script. Some homes stream only after the hub starts.
    if(now-stay.enteredAt<3500 && (!stay.propertyInstance || !stay.ready || stay.pendingLayers))return;
    // A rejected natural reservation (Bayside, 17:14:36) used to keep
    // requesting the same path forever. Retry through the scoped director.
    if(!stay.requested && !stay.attempts){
        if(stay.hubEnabledHere && !contentEnabled(hub))enableContent(hub,true);
        requestContent(hub);
        stay.requested=true;
        stay.nextLaunch=now+700;
        nextPoll=now+50;
        return;
    }
    if(!stay.waitingSince)stay.waitingSince=now;
    uint64_t instance{};
    auto result=DirectorResult::Unavailable;
    if(replayScope(hub.lo,hub.hi,home.hub->program,-1)==1){
        result=callStoryDirector(hub,instance);
        replayScope(0,0,0,-1);
    }
    if(result==DirectorResult::Wait && now-stay.waitingSince<1200){
        nextPoll=now; // The requested gamemodes owner may run only on the next tick.
        return;
    }
    stay.waitingSince=0;
    if(result==DirectorResult::Acquired){
        observe(instance);
        stay.waitingSince=now;
        nextPoll=now+50;
        stay.nextLaunch=now+1500;
    }else{
        ++stay.attempts;
        stay.requested=false;
        if(stay.attempts==1 || stay.attempts%5==0)report("director deferred",static_cast<uint32_t>(result));
        stay.nextLaunch=now+(stay.attempts<3?2000:10000);
    }
}
void stepArrival(uint64_t now,const Vec& pos){
    if(!arrival.home)return;
    if(stay.home!=arrival.home || arrival.actor.lo!=player.lo || arrival.actor.hi!=player.hi ||
       n::IS_PED_IN_ANY_VEHICLE(player,false,false,false)){
        arrival={};return;
    }
    const auto& h=*stay.home;
    const auto& e=h.approach();
    const Vec dest{h.landing.x,h.landing.y,h.landing.z,0};
    if(arrival.moved){
        if(now-arrival.moved<600)return;
        if(stay.lastRoom==arrival.room && distance2(pos,dest)<16.f){
            report("room arrival verified",n::GET_ROOM_KEY_FROM_ENTITY(player));
            say("已进入安全屋。");
            arrival={};
        }else if(now-arrival.moved>=2500 || pos.z<dest.z-3.f){
            if(pos.z<dest.z-3.f && n::IS_GAMEPLAY_CAM_RENDERING())movePlayer(arrival.outside);
            report("room arrival not confirmed");
            say("未确认进入房间，可使用返回。");
            arrival={};
        }
        return;
    }
    if(now-arrival.start>27000 || distance2(pos,{e.x,e.y,e.z,0})>64.f){
        arrival={};say("已停在安全屋入口。");return;
    }
    // The idle camera can take over between the two legs. Only accept it
    // during a player-requested trip with an active hub and a live player.
    const bool playable=n::IS_GAMEPLAY_CAM_RENDERING() ||
        (stay.reservation && now-stay.enteredAt>=4000 && n::IS_PLAYER_PLAYING(n::GET_PLAYER_INDEX()));
    if(!stay.ready || stay.occupancy!=homes::occupied || !stay.propertyInstance ||
       !n::IS_SCREEN_FADED_IN() || !playable ||
       n::GET_INTERIOR_AT_COORDS(dest)!=stay.targetRoom){
        arrival.stable=0;return;
    }
    if(!arrival.stable || arrival.room!=stay.targetRoom){
        arrival.stable=now;
        arrival.room=stay.targetRoom;
        n::REQUEST_COLLISION_AT_COORD(dest);
        return;
    }
    if(now-arrival.stable<1500 || now-stay.enteredAt<3200)return;
    if(!hasOwner || !hasOwner()){
        if(preferOwner)preferOwner();
        return;
    }
    arrival.moved=now;
    arrival.outside=pos;
    stay.nextInterior=stay.nextStatus=0;
    report("room arrival requested",arrival.room);
    movePlayer(dest);
    report("room position applied",arrival.room);
}
void tick(uint64_t now){
    if(!travel && !arrival.home)access::streaming=nullptr;
    if(!state.ready || state.activeMission.owner || missionLaunch || event || visit || travel){
        if(!state.ready || state.activeMission.owner || missionLaunch || event || visit)access::streaming=nullptr;
        arrival={};
        if(stay.home)leave();
        arriving=bool(travel);
        nextPoll=0;
        return;
    }
    if(now<nextPoll)return;
    nextPoll=now+350;
    if(n::IS_PLAYER_TELEPORT_ACTIVE()){
        access::streaming=nullptr;
        arrival={};
        if(stay.home)leave();
        arriving=true;
        return;
    }
    // Travel can finish earlier in this same world tick. Wait for fade-in
    // and give the normal area streamer time to settle before entering.
    if(arriving){
        if(!n::IS_SCREEN_FADED_IN())return;
        arriving=false;
        nextPoll=now+750;
        return;
    }
    map::update(now,true);
    if(n::IS_ENTITY_DEAD(player) || n::IS_PLAYER_SWITCH_IN_PROGRESS()){
        access::streaming=nullptr;
        arrival={};
        if(stay.home)leave();
        return;
    }
    const auto pos=n::GET_ENTITY_COORDS(player,true);
    if(!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z))return;
    if(stay.home && !stay.home->nearby(pos.x,pos.y,pos.z,true))leave();
    if(!stay.home){
        for(const auto& home:homes::all)if(home.nearby(pos.x,pos.y,pos.z,false)){
            enter(home,now);
            break;
        }
    }else repair(now);
    if(stay.home){
        inspectRoom(now,pos);
        updateHub(now,pos);
        if(stay.home->passage().innerKey && stay.home->atEntrance(pos.x,pos.y,pos.z)){
            const int room=n::GET_INTERIOR_FROM_ENTITY(player);
            stepDoor(now,pos,room,room?n::GET_ROOM_KEY_FROM_ENTITY(player):0u);
        }else stay.approach={};
    }
    stepArrival(now,pos);
}
void set(bool enabled){
    arriving=false;
    if(!enabled){
        arrival={};
        leave();map::toggle(false);access::disable();state.intactSafehouses=false;
        say("已撤销安全屋请求，恢复剧情控制。");return;
    }
    resolveOwner=reinterpret_cast<ResolveOwner>(GetProcAddress(GetModuleHandleW(L"gta6-mod-sdk.dll"),
                                                                "trainer_mission_reservation_owner"));
    if(!resolveOwner || !replayScope || !hasOwner || !preferInstance || !preferOwner ||
       !shvi::native_exists("BLIP_ADD_FOR_COORDS") || !shvi::native_exists("DOES_BLIP_EXIST") ||
       !shvi::native_exists("GET_BLIP_COORDS") || !shvi::native_exists("REMOVE_BLIP") ||
       !shvi::native_exists(doorClosed) || !shvi::native_exists(doorOpen) || !shvi::native_exists("_0x99F2649F4A35382E") ||
       !shvi::native_exists("_0x5FADB2F0AE3EEE7D") ||
       !shvi::native_exists("_0xD27A19DCD53DA5DB") || !shvi::native_exists("_0xEB259A73699446F5") ||
       !shvi::native_exists("_0xE52EA7D1124F58AF") || !shvi::native_exists(findDoor) ||
       !shvi::native_exists(doorLocked) || !shvi::native_exists(requestFlags) ||
       !shvi::native_exists(clearFlags) || !shvi::native_exists("GET_INTERIOR_AT_COORDS") ||
       !shvi::native_exists("REQUEST_COLLISION_AT_COORD") || !shvi::native_exists("GET_ROOM_KEY_FROM_ENTITY") ||
       !shvi::native_exists("IS_PLAYER_PLAYING")){
        shvi::api()->log("F5 safehouses: missing story director or map state API");
        say("安全屋调度接口未就绪，未开启。");return;
    }
    if(!access::bind(titleImage.load())){
        say("安全屋接口未就绪，未开启。请查看 F5 safehouses 日志。");return;
    }
    state.intactSafehouses=true;
    map::toggle(true);
    nextPoll=0;
    shvi::api()->log("F5 safehouses: five residences, occupied variants, post-travel delay enabled");
    say("地图已标出五处安全屋。步行使用剧情快速传送可直达屋内。");
}
void shutdown(){
    // Unload can run outside a script tick. Never invoke a script native here.
    access::disable();
    state.intactSafehouses=false;
}
}
