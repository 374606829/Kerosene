// Offline story tick, Scarlett 1794606036. The residence door name may
// identify an upstairs room. The lobby, side entrances and double doors
// each have their own streamed records in the global door registry.
namespace buildingAccess {
constexpr uintptr_t registry=0x7c22880, resolve=0x686700, object=0x54aa3e0,
                    unpack=0x4dc3790, update=0x1360120;
constexpr uint32_t lock=1;
// 05504C00 resolves each flag from the highest active layer down to 0.
// 01360120 with replace=false preserves lower requests (including the
// location's layer 5 and script layers 7/8). The third word withdraws a
// single bit. Never use the script's clear-all request for this.
constexpr unsigned priority=12;
struct Flags {uint32_t mask,value,remove;};
struct Door {
    uint64_t id;
    uintptr_t record;
    uint32_t handle;
    Vec position;
};
struct Lease {
    Door door{};
    bool seen{};
};
struct Entry {uint64_t id;uintptr_t record;};
struct Bucket {uint8_t tag[16];Entry entries[16];};
static_assert(sizeof(Bucket)==0x110 && sizeof(Flags)==12);
struct Registry {uint32_t count,padding;const Bucket* data;};
struct Approach {
    Ref actor{};
    Vec sample{};
    uint64_t last{},advanced{},nextPush{};
};
struct Session {
    uintptr_t image{};
    uint64_t nextScan{},nextLog{};
    std::array<Lease,32> active{};
    Approach approach{};
    safehouses::Passage passage{};
    unsigned opened{},released{},failed{};
};
Session session;

bool matches(uintptr_t base){
    using anytimeCombat::context::matches;
    constexpr uint8_t table[]{0x8b,0x15,0x84,0xc0,0x59,7,0x85,0xd2,0x0f,0x84,0x9c,0,0,0,0x41,0x89,0xf0,0x48,0x8b,5,0x7a,0xc0,0x59,7};
    constexpr uint8_t stride[]{0x4c,0x69,0xc1,0x10,1,0,0};
    constexpr uint8_t record[]{0x49,0x8b,0x7c,1,0x18,0xeb,2};
    constexpr uint8_t lookup[]{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec,0x28};
    constexpr uint8_t entity[]{0x81,0xf9,0xff,0xff,1,0,0x74,0x4d,0x48,0x8b,0x15,0xf9,0x3e,0x71,5};
    constexpr uint8_t coords[]{0xc5,0xf8,0x28,0x40,0x70,0xc5,0xf8,0x29,1,0xe8,0xac,0x35,0xa7,4};
    constexpr uint8_t convert[]{0xc5,0xf9,0x6f,1,0xc5,0xf9,0x69,0xc8,0xc5,0xf1,0x72,0xe1,0x10};
    constexpr uint8_t request[]{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x58,0xc5,0xf9,0x7f,0x74,0x24,0x40};
    constexpr uint8_t insert[]{0x41,0x21,0xdd,0x43,0x09,0x5c,0xf1,0x40};
    constexpr uint8_t remove[]{0xf7,0xd3,0x43,0x21,0x5c,0xf1,0x40};
    constexpr uint8_t top[]{0xb8,0x0c,0,0,0,0x44,0x8b,0x6c,0xc6,0x44};
    return base && matches(base+resolve,lookup) && matches(base+0x6867f6,table) &&
        matches(base+0x686827,stride) && matches(base+0x686899,record) &&
        matches(base+object,entity) && matches(base+0x3501d6,coords) && matches(base+unpack,convert) &&
        matches(base+update,request) && matches(base+0x1360264,insert) &&
        matches(base+0x1360467,remove) && matches(base+0x5504fd5,top);
}

bool nearby(const Vec& a,const Vec& b,bool held){
    const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
    // A pivot can be at the floor, on the hinge of the opposite leaf.
    const float range=held?5.f:3.6f;
    return std::abs(z)<=2.2f && x*x+y*y<=range*range;
}
template<class T>T field(uintptr_t p,size_t offset){
    T value;
    std::memcpy(&value,reinterpret_cast<const void*>(p+offset),sizeof(value));
    return value;
}
struct Runtime {
    uintptr_t base;
    uintptr_t current(uint64_t id)const{
        return reinterpret_cast<uintptr_t(__fastcall*)(uint64_t)>(base+resolve)(id);
    }
    void change(uintptr_t record,Flags flags)const{
        reinterpret_cast<void(__fastcall*)(uintptr_t,uint16_t,Flags*,bool)>(base+update)(record,priority,&flags,false);
    }
};
constexpr size_t layer=0x40+priority*8;
bool ours(uintptr_t record){
    return (field<uint32_t>(record,layer)&lock) && !(field<uint32_t>(record,layer+4)&lock);
}
template<class Engine>
void release(Session& s,const Engine& engine,Lease& item){
    const auto& d=item.door;
    // Re-resolve the full key. Never dereference a cached, retired pointer.
    const auto record=engine.current(d.id);
    if(record && record==d.record && field<uint64_t>(record,0x10)==d.id && ours(record)){
        engine.change(record,{0,0,lock});
        ++s.released;
    }
    item={};
}
template<class Engine>
void consider(Session& s,const Engine& engine,const Door& d,const Vec& pos){
    if(!nearby(pos,d.position,true))return;
    Lease* slot=nullptr;
    bool held=false;
    for(auto& entry:s.active){
        if(!entry.door.id && !slot)slot=&entry;
        if(entry.door.id==d.id && entry.door.record==d.record){
            slot=&entry;held=true;break;
        }
    }
    if(!slot || !nearby(pos,d.position,held))return;
    if(!held && !(field<uint32_t>(d.record,0x34)&lock))return;
    const auto record=engine.current(d.id);
    if(!record || record!=d.record || field<uint64_t>(record,0x10)!=d.id ||
       field<uint32_t>(record,0x2c)!=d.handle)return;
    if(held && ours(record)){
        slot->seen=true;
        return;
    }
    // Respect pre-existing requests on the same layer. If a controller
    // retired our bit, consult the new effective state before renewing it.
    if(held)*slot={};
    const auto before=field<uint32_t>(record,0x34);
    if(!(before&lock) || (field<uint32_t>(record,layer)&lock))return;
    engine.change(record,{lock,0,0});
    if(ours(record))*slot={d,true};
    const auto after=field<uint32_t>(record,0x34);
    if(after&lock)++s.failed;
    else ++s.opened;
}
template<class Engine>
void sweep(Session& s,const Engine& engine,bool all){
    for(auto& item:s.active){
        if(item.door.id && (all || !item.seen))release(s,engine,item);
        item.seen=false;
    }
}
// Give contact physics the first chance. Only help a recent approach
// that has stalled facing a closed door. No input or ped task changes.
bool stalled(Approach& a,Ref actor,Vec pos,Vec face,uint64_t now){
    if(!a.last || now-a.last>450 || !same(actor,a.actor)){
        a={actor,pos,now};return false;
    }
    a.last=now;
    const float dx=pos.x-a.sample.x,dy=pos.y-a.sample.y;
    const float dist=dx*dx+dy*dy;
    if(dist>.035f || std::abs(pos.z-a.sample.z)>.6f){
        a.advanced=dist<1.44f && dx*face.x+dy*face.y>.14f?now:0;
        a.sample=pos;
    }
    return a.advanced && now-a.advanced>=300 && now-a.advanced<=1100 && now>=a.nextPush;
}
bool facing(Vec pos,Vec face,Vec hinge,float nx,float ny){
    const float dx=hinge.x-pos.x,dy=hinge.y-pos.y;
    const float ahead=dx*face.x+dy*face.y,side=dx*face.y-dy*face.x;
    return ahead>.05f && ahead<1.45f && std::abs(side)<1.32f &&
        std::abs(hinge.z-pos.z)<1.75f && std::abs(face.x*nx+face.y*ny)>.65f;
}
constexpr auto closed=shvi::sdk::EngineHash("IS_DOOR_CLOSED");
bool scan(Session& s,const Vec* pos,const Vec* push=nullptr,bool stalledAtDoor=false){
    const Runtime engine{s.image};
    __try{
        Door candidates[4]{};
        unsigned count=0;
        if(pos){
            const auto pool=field<Registry>(s.image,registry);
            if(!pool.count || !pool.data){
                if(!pool.count){s.active={};return true;}
                return false;
            }
            if(pool.count>8192 || (pool.count&(pool.count-1)))return false;
            for(unsigned i=0;i<pool.count;++i){
                const auto& bucket=pool.data[i];
                for(unsigned j=0;j<16;++j){
                    if(bucket.tag[j]>=128)continue;
                    const auto [id,record]=bucket.entries[j];
                    if(!id || !record || field<uint64_t>(record,0x10)!=id)continue;
                    const auto handle=field<uint32_t>(record,0x2c);
                    if((handle&0x1ffff)==0x1ffff)continue;
                    const auto entity=reinterpret_cast<uintptr_t(__fastcall*)(uint32_t)>(s.image+object)(handle);
                    if(!entity)continue;
                    alignas(16) Vec at{};
                    reinterpret_cast<void(__fastcall*)(uintptr_t,Vec*)>(s.image+unpack)(entity+0x70,&at);
                    const Door d{id,record,handle,at};
                    consider(s,engine,d,*pos);
                    // Approach a previously locked door before the player flinches
                    // or turns aside. Ordinary doors retain their contact physics.
                    if(push && count<std::size(candidates) && nearby(*pos,at,false) &&
                       (stalledAtDoor || std::any_of(s.active.begin(),s.active.end(),[&](const Lease& l){
                           return l.seen && l.door.id==id && l.door.record==record;
                       })) &&
                       facing(*pos,*push,at,field<float>(entity,0x50),field<float>(entity,0x54)))
                        candidates[count++]=d;
                }
            }
        }
        sweep(s,engine,!pos);
        for(unsigned i=0;i<count;++i){
            const auto& d=candidates[i];
            if(engine.current(d.id)!=d.record || field<uint32_t>(d.record,0x2c)!=d.handle ||
               (field<uint32_t>(d.record,0x34)&lock) || !shvi::invoke<bool>(closed,d.id))continue;
            shvi::nativedb::_UNNAMED::_0x5FADB2F0AE3EEE7D(d.id,1.f,true,*pos,0);
            s.approach.nextPush=s.approach.last+1800;
            shvi::api()->log("F5 building access: assisted door swing");
        }
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void reset(){
    if(session.image && session.image==titleImage.load() && !scan(session,nullptr))
        shvi::api()->log("F5 building access: cleanup interrupted");
    session={};
}
void set(bool enabled){
    if(!enabled){
        reset();state.buildingAccess=false;
        say("任意建筑可进已关闭，门锁恢复游戏控制。");return;
    }
    const auto image=titleImage.load();
    if(!matches(image) || !shvi::native_exists(closed) || !shvi::native_exists("_0x5FADB2F0AE3EEE7D")){
        say("当前版本的建筑入口接口未就绪。");return;
    }
    session.image=image;
    state.buildingAccess=true;
    say("任意建筑可进已开启，步行靠近门口即可推门。");
}
void tick(uint64_t now){
    if(now<session.nextScan)return;
    session.nextScan=now+80;
    if(!session.image || session.image!=titleImage.load()){
        reset();state.buildingAccess=false;return;
    }
    const bool walking=state.ready && !travel && !n::IS_PLAYER_TELEPORT_ACTIVE() &&
        !n::IS_PLAYER_SWITCH_IN_PROGRESS() && !n::IS_ENTITY_DEAD(player) && n::IS_SCREEN_FADED_IN() &&
        !n::IS_PED_IN_ANY_VEHICLE(player,false,false,false);
    const Vec pos=walking?n::GET_ENTITY_COORDS(player,true):Vec{};
    const bool moving=walking && !menuFocus && n::IS_GAMEPLAY_CAM_RENDERING();
    if(!moving)session.approach={};
    const Vec face=moving?n::GET_ENTITY_FORWARD_VECTOR(player):Vec{};
    const bool blocked=moving && stalled(session.approach,player,pos,face,now);
    const auto& a=session.approach;
    const bool push=blocked || (a.advanced && now==a.advanced && now>=a.nextPush);
    if(!scan(session,walking?&pos:nullptr,push?&face:nullptr,blocked)){
        reset();state.buildingAccess=false;
        say("建筑入口读取中断，已暂停任意建筑可进。");return;
    }
    if(moving && !state.intactSafehouses && !state.activeMission.owner && !event && !missionLaunch && !visit)
        safehouses::stepPassage(session.passage,now,pos);
    else session.passage={};
    if(now>=session.nextLog || session.opened || session.released || session.failed){
        unsigned active=0;
        for(const auto& item:session.active)active+=item.door.id!=0;
        char msg[208];
        std::snprintf(msg,sizeof(msg),"F5 building access: active=%u unlocked=%u released=%u blocked=%u pos=%.1f,%.1f,%.1f",
            active,session.opened,session.released,session.failed,pos.x,pos.y,pos.z);
        shvi::api()->log(msg);
        session.opened=session.released=session.failed=0;session.nextLog=now+10000;
    }
}
}
