// Isolated profile only. Pairs with TrainerStoryProbe's five stops.
#include "../safehouses.h"
#include "../trainer_api.h"
#include <windows.h>
#include <shvi/natives_full.hpp>
#include <cstdio>
#include <cmath>
#include <cstring>
namespace {
namespace n=shvi::nativedb::all;
void observeControls(uint64_t now){
    static uint64_t next{};
    if(now<next)return;
    next=now+2000;
    wchar_t base[24]{};
    if(!GetEnvironmentVariableW(L"TRAINER_QA_CONTROL_IMAGE",base,24))return;
    const auto image=wcstoull(base,nullptr,16);
    if(!image)return;
    __try{
        auto pad=reinterpret_cast<uintptr_t(*)(int)>(image+0xA335D0)(0);
        if(!pad)return;
        auto table=pad+0x2c0;
        const char* names[]={"INPUT_ATTACK","INPUT_AIM","INPUT_MELEE_ATTACK","INPUT_MELEE_BLOCK",
            "INPUT_MELEE_GRAPPLE","INPUT_DRAW_WEAPON","INPUT_SELECT_ITEM_WHEEL","INPUT_RELOAD",
            "INPUT_SELECT_NEXT_WEAPON","INPUT_MOVE_LR","INPUT_SELECT_WEAPON_UNARMED","INPUT_MELEE_ATTACK_LIGHT",
            "INPUT_MELEE_ATTACK_HEAVY","INPUT_MELEE_ALTERNATE","INPUT_WEAPON_WHEEL_NEXT",
            "INPUT_CONTEXT","INPUT_ENTER","INPUT_JUMP"};
        char buf[480]="QA input";
        int used=8;
        for(int i=0;i<int(sizeof(names)/sizeof(*names));++i){
            uint32_t id{};
            reinterpret_cast<void*(*)(uintptr_t,uint32_t*,uint32_t)>(image+0xB1B050)(
                table,&id,uint32_t(shvi::sdk::EngineHash(names[i])));
            if(!(id&65535))continue;
            const auto entry=*reinterpret_cast<uintptr_t*>(table+0x48)+(id&65535)*0x160;
            used+=snprintf(buf+used,sizeof(buf)-used," %d[%d]=%02X/%04X",i,id&65535,
                *reinterpret_cast<uint8_t*>(entry+0x158),*reinterpret_cast<uint16_t*>(entry+0x115));
        }
        shvi::api()->log(buf);
    }__except(EXCEPTION_EXECUTE_HANDLER){shvi::api()->log("QA input unavailable");}
}
// gamemodes.story000::105F4D passes a 10-cell struct by value. The
// generated scalar wrapper splits the packed floats at the wrong offsets.
void walkThroughDoor(shvi_entity_ref ped,trainer::homes::Home::Point p){
    using Vec=shvi::nativedb::Vec3;
    struct Route {
        Vec target;
        float speed;
        int timeout,flags;
        float radius,heading;
        uint32_t unused[7];
        Vec offset;
    };
    Route r{{p.x,p.y,p.z,0},1.f,-1,0,0.25f,40000.f};
    static_assert(sizeof(Route)==80 && offsetof(Route,offset)==64);
    uint64_t args[10]{};
    std::memcpy(args,&r,sizeof(args));
    shvi::invoke<void>(shvi::sdk::EngineHash("TASK_GO_STRAIGHT_TO_COORD"),ped.lo,ped.hi,
        args[0],args[1],args[2],args[3],args[4],args[5],args[6],args[7],args[8],args[9]);
}
// Offline hotel control test. Exercise the same player and doorway as the
// reported session, without invoking gameplay tasks on NPCs.
void hotelDoor(uint64_t now,const trainer::Snapshot& world,HMODULE mod){
    static uint64_t started{},next{};
    static int last=-1;
    if(!world.ready || world.busy || n::IS_PLAYER_TELEPORT_ACTIVE() ||
       !n::IS_SCREEN_FADED_IN())return;
    const auto actor=n::PLAYER_PED_ID();
    if(!n::DOES_ENTITY_EXIST(actor) || n::IS_PED_IN_ANY_VEHICLE(actor,false,false,false))return;
    const auto p=n::GET_ENTITY_COORDS(actor,true);
    static shvi_entity_ref target{};
    static uint64_t requested{};
    if(!requested && !started && (std::abs(p.x-1960.f)>30 || std::abs(p.y-1572.f)>30 || std::abs(p.z-4.5f)>8))return;
    if(started && now-started>17600 && GetEnvironmentVariableW(L"TRAINER_QA_PARTNER",nullptr,0)){
        if(!requested){
            auto submit=reinterpret_cast<trainer::Submit>(GetProcAddress(mod,"trainer_submit"));
            trainer::Request create{trainer::Action::Ped,0x7836E06DB44B1C9Aull};
            if(submit && submit(&create))requested=now;
            return;
        }
        if(!target.lo && world.count){
            static shvi_entity_ref peds[2048];
            int count=shvi::world_get_all(SHVI_ENTITY_PED,peds,2048);
            for(int i=0;i<count && i<2048;++i){
                const auto ref=peds[i];
                if(!n::DOES_ENTITY_EXIST(ref) || shvi::invoke<uint64_t>(shvi::sdk::EngineHash("GET_ENTITY_MODEL"),ref.lo,ref.hi)!=0x7836E06DB44B1C9Aull)continue;
                target=ref;
                n::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(target,false);
                auto at=p;at.y+=1.1f;
                n::SET_ENTITY_COORDS(target,at,false,false,false,false,-1.f);
                n::SET_ENTITY_HEADING(target,180.f);
                break;
            }
        }
        if(!target.lo && now-requested<4000)return;
    }
    if(!started)started=now;
    auto t=now-started;
    int k=int(t/9200);
    if(k>=8)return;
    const auto phase=uint32_t(t%9200);
    if(k>=5 && k<7 && phase>=700 && phase<1080)n::SET_CONTROL_VALUE_NEXT_FRAME(0,uint32_t(shvi::sdk::EngineHash("INPUT_SELECT_WEAPON_HANDGUN")),1.f);
    if(k>=5 && k<7 && phase>=1300 && phase<1700)n::SET_CONTROL_VALUE_NEXT_FRAME(0,0x9469BE68,1.f);
    if(k>=2 && k<5 && phase>=3950 && phase<5630 && (phase-3950)%640<280)
        n::SET_CONTROL_VALUE_NEXT_FRAME(0,0xB2F377E8,1.f);
    if((k!=last && k<2) || (now>=next && (std::abs(p.x-1960.f)>10 || std::abs(p.y-1572.f)>10 || std::abs(p.z-4.5f)>3))){
        last=k;
        const shvi::nativedb::Vec3 dest=k?shvi::nativedb::Vec3{1956.5f,1575.1f,4.6f,0}:
            shvi::nativedb::Vec3{1962.5f,1570.5f,4.5f,0};
        n::SET_ENTITY_COORDS(actor,dest,false,false,false,false,-1.f);
        n::SET_ENTITY_HEADING(actor,0.f);
        if(target.lo && n::DOES_ENTITY_EXIST(target)){
            auto at=dest;at.y+=1.05f;
            n::SET_ENTITY_COORDS(target,at,false,false,false,false,-1.f);
            n::SET_ENTITY_HEADING(target,180.f);
        }
        next=now+1250;
        return;
    }
    static unsigned seen{};
    if(phase>=2900 && phase<3400){
        n::SET_CONTROL_VALUE_NEXT_FRAME(0,0xB2F377E8,1.f);
        n::SET_CONTROL_VALUE_NEXT_FRAME(0,0x07CE1E61,1.f);
    }
    if(k!=3 && phase>=2050 && phase<8200)n::SET_CONTROL_VALUE_NEXT_FRAME(0,0xF84FA74F,1.f);
    if(phase>=6300 && phase<6960){
        n::SET_CONTROL_VALUE_NEXT_FRAME(0,0x07CE1E61,1.f);
        n::SET_CONTROL_VALUE_NEXT_FRAME(0,0xB2F377E8,1.f);
    }
    if(n::IS_PED_RUNNING_MELEE_TASK(actor) || n::IS_PED_IN_MELEE_COMBAT(actor))seen|=1;
    if(n::IS_PLAYER_FREE_AIMING(n::GET_PLAYER_INDEX()))seen|=2;
    if(n::IS_CONTROL_PRESSED(0,0xB2F377E8))seen|=4;
    if(n::IS_CONTROL_PRESSED(0,0xF84FA74F))seen|=8;
    if(n::IS_PED_SHOOTING(actor))seen|=32;
    if(n::IS_PED_PERFORMING_MELEE_ACTION(actor,1,0))seen|=16;
    if(n::IS_CONTROL_PRESSED(0,0x07CE1E61))seen|=64;
    if(n::IS_PED_WEAPON_READY_TO_SHOOT(actor))seen|=128;
    if(now<next)return;
    next=now+440;
    const auto room=n::GET_ROOM_KEY_FROM_ENTITY(actor);
    alignas(16) uint64_t item[2]{};
    n::GET_CURRENT_PED_WEAPON(actor,shvi_p2u(item),0,false);
    char msg[256];
    snprintf(msg,sizeof(msg),"QA lobby k=%d phase=%u room=%08X p=%.1f,%.1f,%.1f mode=%d flags=%02X item=%08X cam=%d",
        k,phase,room,p.x,p.y,p.z,world.anytimeCombat,seen,uint32_t(item[0]),n::IS_GAMEPLAY_CAM_RENDERING());
    if(target.lo && n::DOES_ENTITY_EXIST(target)){
        const auto tp=n::GET_ENTITY_COORDS(target,true);
        const auto z=strlen(msg);
        const auto v=n::GET_ENTITY_FORWARD_VECTOR(actor);
        snprintf(msg+z,sizeof(msg)-z," range=%.1f front=%.1f hp=%d",std::hypot(p.x-tp.x,p.y-tp.y),(tp.x-p.x)*v.x+(tp.y-p.y)*v.y,int(n::GET_ENTITY_HEALTH(target)));
    }
    shvi::api()->log(msg);seen=0;
}
void sample(void*) {
    static uint64_t next{},arrival{};
    static const trainer::homes::Home* current{};
    static bool walking{},outside{},returning{};
    static const bool doorTest=GetEnvironmentVariableW(L"TRAINER_QA_HOME_DOORS",nullptr,0)!=0;
    static const bool controls=GetEnvironmentVariableW(L"TRAINER_QA_CONTROLS",nullptr,0)!=0;
    const auto now=GetTickCount64();
    if(controls)observeControls(now);
    if(now<next)return;
    next=now+500;
    const auto mod=GetModuleHandleW(L"TrainerWorld.asi");
    auto read=mod?reinterpret_cast<trainer::Read>(GetProcAddress(mod,"trainer_read_v1")):nullptr;
    if(!read)return;
    trainer::Snapshot world{};
    read(&world,sizeof(world));
    if(GetEnvironmentVariableW(L"TRAINER_QA_LOBBY",nullptr,0)){
        next=now;
        hotelDoor(now,world,mod);
        return;
    }
    if(controls && world.ready && !world.busy && !world.intactSafehouses && !world.event &&
       !world.anytimeCombat && !arrival && n::IS_GAMEPLAY_CAM_RENDERING() && n::IS_SCREEN_FADED_IN()){
        const auto actor=n::PLAYER_PED_ID();
        static uint64_t exitAt{};
        if(n::DOES_ENTITY_EXIST(actor) && n::IS_PED_IN_ANY_VEHICLE(actor,false,false,false) && now>=exitAt){
            n::TASK_LEAVE_ANY_VEHICLE(actor,0,0);
            exitAt=now+5000;
        }
    }
    if(controls && world.event && world.ready && world.anytimeCombat){
        const auto scenePed=n::PLAYER_PED_ID();
        static uint64_t began{},report{};
        if(!n::DOES_ENTITY_EXIST(scenePed) || !n::IS_SCREEN_FADED_IN() || n::IS_PLAYER_TELEPORT_ACTIVE())return;
        const bool camera=n::IS_GAMEPLAY_CAM_RENDERING();
        if(!camera && !began)began=now;
        if(!camera && began && now-began<3500){
            if(now-began<420)n::SET_CONTROL_VALUE_NEXT_FRAME(0,0x9469BE68,1.f);
            if(now-began>1300)n::SET_CONTROL_VALUE_NEXT_FRAME(0,0xF84FA74F,1.f);
        }
        if(now>=report){
            alignas(16) uint64_t equipped[2]{};
            n::GET_CURRENT_PED_WEAPON(scenePed,shvi_p2u(equipped),0,false);
            char line[140];
            snprintf(line,sizeof(line),"QA scene phase=%d camera=%d mode=%d equipment=%08X aim=%d",world.phase,camera,
                world.anytimeCombat,uint32_t(equipped[0]),n::IS_PLAYER_FREE_AIMING(n::GET_PLAYER_INDEX()));
            shvi::api()->log(line);report=now+1000;
        }
        next=now;return;
    }
    if(controls && world.busy)return;
    if(!world.ready || !world.intactSafehouses || world.busy || world.activeMission.owner ||
       n::IS_PLAYER_TELEPORT_ACTIVE() || !n::IS_SCREEN_FADED_IN()){
        current=nullptr;
        return;
    }
    const auto ped=n::PLAYER_PED_ID();
    if(!n::DOES_ENTITY_EXIST(ped) || n::IS_PED_IN_ANY_VEHICLE(ped,false,false,false))return;
    const auto pos=n::GET_ENTITY_COORDS(ped,true);
    for(auto& home:trainer::homes::all){
        if(!home.atEntrance(pos.x,pos.y,pos.z))continue;
        if(current!=&home){current=&home;arrival=now;walking=false;outside=false;returning=false;}
        const bool motel=&home==&trainer::homes::all[1];
        const bool crossing=doorTest && (motel || &home==&trainer::homes::all[2]);
        if(now-arrival<(crossing?5500:8000))return;
        const shvi::nativedb::Vec3 dest{home.roomX,home.roomY,home.roomZ,0};
        const int room=n::GET_INTERIOR_AT_COORDS(dest);
        if(!room || !n::IS_INTERIOR_READY(room))return;
        if(controls && !crossing && (room==n::GET_INTERIOR_FROM_ENTITY(ped) || GetEnvironmentVariableW(L"TRAINER_QA_STREET",nullptr,0))){
            const auto elapsed=now-arrival;
            static unsigned seen=0;
            static uint64_t last=0,segment=0;
            if(segment!=arrival){last=0;seen=0;segment=arrival;}
            alignas(16) uint64_t held[2]{};
            n::GET_CURRENT_PED_WEAPON(ped,shvi_p2u(held),0,false);
            const auto item=static_cast<uint32_t>(held[0]);
            if(n::IS_PED_RUNNING_MELEE_TASK(ped) || n::IS_PED_IN_MELEE_COMBAT(ped))seen|=1;
            if(n::IS_PLAYER_FREE_AIMING(n::GET_PLAYER_INDEX()))seen|=2;
            if(n::IS_CONTROL_PRESSED(0,0xB2F377E8))seen|=4;
            if(n::IS_CONTROL_PRESSED(0,0xF84FA74F))seen|=8;
            if(n::IS_CONTROL_PRESSED(0,0x9469BE68))seen|=16;
            if(n::IS_PED_SHOOTING(ped))seen|=32;
            if(n::IS_CONTROL_PRESSED(0,0x07CE1E61))seen|=64;
            if(n::IS_PED_WEAPON_READY_TO_SHOOT(ped))seen|=128;
            const auto phase=(elapsed-8000)%12000;
            if(phase<450 || (phase>1700 && phase<2050)){
                n::SET_CONTROL_VALUE_NEXT_FRAME(0,0xB2F377E8,1.f);
                if(static_cast<uint32_t>(item)==0x5595784Fu)n::SET_CONTROL_VALUE_NEXT_FRAME(0,0x07CE1E61,1.f);
            }
            if(phase>3000 && phase<3450)n::SET_CONTROL_VALUE_NEXT_FRAME(0,uint32_t(shvi::sdk::EngineHash("INPUT_SELECT_WEAPON_HANDGUN")),1.f);
            if(phase>3800 && phase<4300)n::SET_CONTROL_VALUE_NEXT_FRAME(0,0x9469BE68,1.f);
            if(phase>5100 && phase<9700)n::SET_CONTROL_VALUE_NEXT_FRAME(0,0xF84FA74F,1.f);
            if(phase>6350 && phase<9100 && item && item!=0x5595784Fu && world.anytimeCombat)
                n::SET_CONTROL_VALUE_NEXT_FRAME(0,0x07CE1E61,1.f);
            if(phase>10200 && phase<11000)n::SET_CONTROL_VALUE_NEXT_FRAME(0,0x1F6D95E5,1.f);
            if(now>=last){
                char line[200];
                snprintf(line,sizeof(line),"QA action hub=%08X t=%llu seen=%02X equipment=%08X mode=%d best=%08X room=%08X",
                    home.hub->name,elapsed,seen,item,
                    world.anytimeCombat,n::GET_BEST_PED_WEAPON(ped,false,true),n::GET_ROOM_KEY_FROM_ENTITY(ped));
                shvi::api()->log(line);last=now+1000;seen=0;
            }
            next=now;
            return;
        }
        const float dx=pos.x-dest.x,dy=pos.y-dest.y,dz=pos.z-dest.z;
        if(crossing && !outside){
            const auto core=GetModuleHandleW(L"shvi_core.dll");
            auto owner=reinterpret_cast<int(__cdecl*)()>(GetProcAddress(core,"shvi_is_entity_owner_tick"));
            auto prefer=reinterpret_cast<void(__cdecl*)()>(GetProcAddress(core,"shvi_prefer_entity_owner"));
            if(!owner || !owner()){
                if(prefer)prefer();
                next=now;
                return;
            }
            const auto p=home.passage().outside;
            const shvi::nativedb::Vec3 door{p.x,p.y,p.z,0};
            shvi::api()->log("QA placing player at outside point");
            n::SET_ENTITY_COORDS(ped,door,false,false,false,false,-1.f);
            shvi::api()->log("QA outside point applied");
            outside=true;
            return;
        }
        if(!walking && now-arrival>=(crossing?8500:11000) &&
           (crossing || room==n::GET_INTERIOR_FROM_ENTITY(ped)) && std::abs(dz)<2.f){
            if(crossing)walkThroughDoor(ped,home.landing);
            else n::TASK_GO_TO_COORD_ANY_MEANS(ped,dest,1.f,{},false,0x104083u,-1.f);
            walking=true;
        }
        int thread=0, count=0;
        n::SCRIPT_THREAD_ITERATOR_RESET();
        for(int i=0;i<350;++i){
            const int t=n::SCRIPT_THREAD_ITERATOR_GET_NEXT_THREAD_ID();
            if(!t)break;
            ++count;
            if(n::_GET_HASH_OF_THREAD(t)==home.hub->program)thread=t;
        }
        if(crossing && walking && !returning && now-arrival>=18700 &&
           n::GET_ROOM_KEY_FROM_ENTITY(ped)==home.passage().innerKey){
            walkThroughDoor(ped,home.passage().outside);
            returning=true;
        }
        const auto f=n::GET_ENTITY_FORWARD_VECTOR(ped);
        char line[224];
        snprintf(line,sizeof(line),"QA walk hub=%08X walking=%d distance=%.1f inside=%d pos=%.1f,%.1f,%.1f room=%08X active=%d count=%d face=%.2f,%.2f returning=%d",
            home.hub->name,walking,std::sqrt(dx*dx+dy*dy+dz*dz),room==n::GET_INTERIOR_FROM_ENTITY(ped),
            pos.x,pos.y,pos.z,n::GET_ROOM_KEY_FROM_ENTITY(ped),thread,count,f.x,f.y,returning);
        shvi::api()->log(line);
        next=now+2000;
        break;
    }
}
}
extern "C" SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* api){
    wchar_t flag[4]{};
    if(GetEnvironmentVariableW(L"TRAINER_QA_HOMES",flag,4)!=1 || flag[0]!=L'1' ||
       !shvi_api_compatible(api) || !SHVI_API_HAS(api,tick_register) ||
       !api->tick_register || !api->game_build || api->game_build()!=1794606036u)return SHVI_E_NOT_READY;
    shvi::api()=api;
    return api->tick_register(SHVI_THIS_MODULE,&sample,nullptr);
}
