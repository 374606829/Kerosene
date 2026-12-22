// Game-facing controls are mocked. The optional argument also checks the
// hook signatures against a private copy of the installed title.
#include "../trainer_api.h"
#include <windows.h>
#include <MinHook.h>
#include <shvi/natives_full.hpp>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace {
using namespace trainer;
using Ref=shvi_entity_ref;
using shvi::sdk::EngineHash;
namespace n=shvi::nativedb::all;
void check(bool value,const char* text){
    if(!value){std::fprintf(stderr,"FAILED %s\n",text);std::exit(1);}
}
Snapshot state{};
Ref player{1,7};
std::atomic_uintptr_t titleImage{};
bool travel{},menuFocus{};
bool same(Ref a,Ref b){return a.lo==b.lo && a.hi==b.hi;}
bool exists(Ref a){return a.lo==1 || a.lo==2;}
void say(const char*){}
uint32_t held=0x5595784Fu;
namespace worldDisarm { uint32_t currentHand(Ref,int){return held;} }
unsigned requests{};
namespace worldRiot::combat {
constexpr unsigned melee=0x7a;
void startMelee(Ref actor,Ref target,unsigned task){
    check(same(actor,player) && target.lo==2 && task==melee,"only chosen melee partner");
    ++requests;
}
}
#include "../world_ped_flags.inl"
#include "../world_anytime_combat.inl"
using Vec=shvi::nativedb::Vec3;
bool event{},missionLaunch{},visit{};
namespace safehouses { struct Passage {}; void stepPassage(Passage&,uint64_t,Vec){} }
#include "../world_building_access.inl"
#include "../world_map_reveal.inl"
namespace combat=anytimeCombat;
namespace ctx=combat::context;
bool flags[3][1116]{},selection[3]{},camera{},dead{},switching{};
uint32_t pressed{};
bool visible=true;
float front=1.3f;
int room=12,controls{};
uint64_t key{},args[8]{},result{};
unsigned count{};
uint64_t* invoke(){
    alignas(16) static shvi::nativedb::Vec3 point{};
    result=0;
    if(key==EngineHash("GET_ENTITY_COORDS") || key==EngineHash("GET_ENTITY_FORWARD_VECTOR")){
        point={0,key==EngineHash("GET_ENTITY_FORWARD_VECTOR")?1.f:args[0]==2?front:0.f,0,0};
        return reinterpret_cast<uint64_t*>(&point);
    }
    if(key==EngineHash("GET_PED_CONFIG_FLAG"))result=flags[args[0]][args[2]];
    else if(key==EngineHash("SET_PED_CONFIG_FLAG"))flags[args[0]][args[2]]=args[3]!=0;
    else if(key==EngineHash("IS_CONTROL_PRESSED"))result=pressed && args[1]==pressed;
    else if(key==EngineHash("IS_PED_IN_MELEE_COMBAT") || key==EngineHash("IS_PED_RUNNING_MELEE_TASK") ||
            key==EngineHash("IS_PED_SHOOTING"))result=false;
    else if(key==EngineHash("IS_PED_IN_ANY_VEHICLE") || key==EngineHash("IS_PED_RUNNING") ||
            key==EngineHash("IS_PED_SPRINTING") || key==EngineHash("IS_PED_JUMPING") ||
            key==EngineHash("IS_PLAYER_FREE_AIMING"))result=false;
    else if(key==EngineHash("IS_PED_RAGDOLL") || key==EngineHash("IS_PED_A_PLAYER") ||
            key==EngineHash("GET_PED_IS_GRAPPLING") || key==EngineHash("GET_PED_IS_BEING_GRAPPLED") ||
            key==EngineHash("IS_PED_PERFORMING_MELEE_ACTION") || key==EngineHash("GET_PLAYER_INDEX"))result=false;
    else if(key==EngineHash("IS_ENTITY_A_PED") || key==EngineHash("IS_PED_HUMAN"))result=true;
    else if(key==EngineHash("HAS_ENTITY_CLEAR_LOS_TO_ENTITY"))result=visible;
    else if(key==EngineHash("GET_PLAYER_TARGET_ENTITY")){
        *reinterpret_cast<Ref*>(args[1])={2,7};result=true;
    }
    else if(key==EngineHash("GET_ROOM_KEY_FROM_ENTITY"))result=room;
    else if(key==EngineHash("_GET_DEFAULT_UNARMED_WEAPON_HASH"))result=0x5595784Fu;
    else if(key==EngineHash("GET_BEST_PED_WEAPON") || key==EngineHash("SET_CURRENT_PED_WEAPON") ||
            key==EngineHash("SET_CONTROL_VALUE_NEXT_FRAME")){
        check(false,"free movement must not select equipment or synthesize buttons");
    }else if(key==EngineHash("DISABLE_PLAYER_FIRING")){
        check(false,"DISABLE_PLAYER_FIRING always disables on this build");
    }else if(key==EngineHash("ENABLE_CONTROL_ACTION")){
        check(args[0]==0 && !args[2],"no related controls");
        check(args[1]==combat::inputs[0] || args[1]==combat::inputs[1] || args[1]==combat::inputs[2] || args[1]==combat::inputs[10] ||
              args[1]==combat::sprint || args[1]==combat::jump,"only resolved controls");
        ++controls;
    }else if(key==combat::selectionBlocked)result=selection[args[0]];
    else if(key==combat::allowSelection)selection[args[0]]=false;
    else if(key==combat::limitSelection)selection[args[0]]=true;
    else if(key==EngineHash("IS_ENTITY_DEAD"))result=dead;
    else if(key==EngineHash("IS_PLAYER_SWITCH_IN_PROGRESS"))result=switching;
    else if(key==EngineHash("IS_SCREEN_FADED_IN"))result=1;
    else if(key==EngineHash("IS_GAMEPLAY_CAM_RENDERING"))result=camera;
    else if(key==EngineHash("GET_INTERIOR_FROM_ENTITY"))result=room;
    else if(key!=EngineHash("IS_PLAYER_TELEPORT_ACTIVE"))
        check(false,"unexpected native");
    return &result;
}
bool permit{};
bool __fastcall policy(uintptr_t,int){return permit;}
uintptr_t hero=11;
uintptr_t __fastcall currentHero(int index){check(index==0,"local player index");return hero;}
unsigned updates{};
using Flags=std::array<uint32_t,3>;
Flags forwarded{};
uintptr_t __fastcall spatial(uintptr_t point,const uint32_t* mask,uint32_t kind,uintptr_t filter){
    check(point==7 && kind==1 && filter==16,"preserve spatial query parameters");
    std::copy_n(mask,3,forwarded.begin());
    return 42;
}
ctx::Blend gait{};
void __fastcall movement(const uintptr_t*,ctx::Blend* input){gait=*input;}
bool __fastcall zone(ctx::AreaVisitor* v,uintptr_t input){
    ++updates;
    const auto& zone=*reinterpret_cast<const Flags*>(input);
    if(!v || !v->flags)return false;
    for(int i=0;i<3;++i)v->flags[i]=v->attributes?zone[i]:v->flags[i]|zone[i];
    return v->attributes!=nullptr;
}
void testArea(){
    ctx::localPed=currentHero;ctx::originalArea=zone;
    constexpr Flags lobby{0x96eeef73,0x4bc4c145,0x00010c49};
    constexpr Flags street{0x002ec041,0x03040000,0x00001049};
    constexpr Flags cleared{0x002ec041,0x03040000,0x00000049};
    auto sample=[&](uintptr_t actor,const Flags& value,bool replace=true){
        Flags bits{};
        ctx::AreaVisitor visit{&actor,replace?&bits:nullptr,bits.data()};
        const auto prev=updates;
        check(ctx::updateArea(&visit,uintptr_t(&value))==replace && updates==prev+1,
              "preserve visitor continuation and call once");
        return bits;
    };
    ctx::live=false;
    check(sample(11,lobby)==lobby,"disabled preserves lobby policy");
    ctx::live=true;
    check(sample(11,lobby)==cleared && sample(11,lobby,false)==cleared,"replace and merge paths");
    check(sample(11,street)==street && ctx::areaHits==2,"no overrides on street");
    check(sample(12,lobby)==cleared && ctx::npcHits==1 && sample(0,lobby)==lobby,"NPC and missing actor");
    hero=12;
    check(sample(11,lobby)==cleared && sample(12,{0,0x8102,0})==Flags{0,2,0},"follow hero, preserve separate lock");
    ctx::originalQuery=spatial;
    auto query=[](const Flags& bits){return ctx::queryArea(7,bits.data(),1,16);};
    check(query({0xc00000u,0,0})==0,"uncached actor restrictions");
    check(query(lobby)==42 && forwarded==cleared,"preserve unrelated area queries");
    check(query(street)==42 && forwarded==street,"street passthrough");
    const Flags wildcard{0xffffffffu,0xffffffffu,0x7fffffu};
    check(query(wildcard)==42 && forwarded==wildcard,"preserve wildcard enumeration");
    ctx::originalBlend=movement;
    ctx::Blend walk{1.5f,0.5f,0,2};
    ctx::move(&hero,&walk);
    check(gait.ratio==1.5f,"walking without sprint");
    ctx::wantsRun=true;
    ctx::move(&hero,&walk);
    check(gait.ratio==3.f && gait.gait==4 && walk.ratio==1.5f,"sprint without changing original request");
    uintptr_t npc=11;
    ctx::move(&npc,&walk);
    check(gait.ratio==1.5f,"do not apply player input to NPCs");
    ctx::Blend idle{0.f,0.5f,0,0};
    ctx::move(&hero,&idle);
    check(gait.ratio==0.f,"never move an idle actor");
    ctx::Blend other{1.5f,0.5f,1,2};
    ctx::move(&hero,&other);
    check(gait.ratio==1.5f && gait.type==1,"preserve non-locomotion requests");
    menuFocus=true;
    ctx::move(&hero,&walk);
    check(gait.ratio==1.5f && query(lobby)==42 && forwarded==lobby,"no movement override at menu");
    check(sample(12,lobby)==lobby,"menu priority");
    menuFocus=false;
    ctx::AreaVisitor missing{&hero,nullptr,nullptr};
    check(!ctx::updateArea(&missing,uintptr_t(&lobby)),"missing policy");
    ctx::live=false;
    check(sample(12,lobby)==lobby && ctx::areaHits.exchange(0)==3 && query(lobby)==42 && forwarded==lobby,
          "resume native policy");
    ctx::originalBlend=nullptr;ctx::originalQuery=nullptr;ctx::wantsRun=false;ctx::restrictedThisFrame=false;
    ctx::localPed=nullptr;ctx::originalArea=nullptr;ctx::areaActive=false;
}
void testEntry(){
    camera=true;ctx::live=true;
    combat::tryEntry(2000,true,false);
    check(!combat::active.retryAt,"no retry on street");
    ctx::areaActive=true;
    combat::tryEntry(2100,false,false);
    check(!combat::active.retryAt,"no input");
    combat::tryEntry(2200,true,false);
    check(combat::active.retryAt && !requests,"give game first chance");
    combat::tryEntry(2300,false,true);
    check(!combat::active.retryAt && !requests,"native combat cancels retry");
    combat::tryEntry(2400,true,false);
    visible=false;combat::tryEntry(2600,false,false);
    check(!requests,"line of sight lost");
    visible=true;front=-1;combat::tryEntry(2700,true,false);
    check(!combat::active.retryAt,"no target behind");
    front=1.3f;combat::tryEntry(2800,true,false);
    combat::tryEntry(3000,false,false);combat::tryEntry(3210,false,false);
    check(requests==1 && !combat::active.retryAt,"single entry");
    held=123;combat::tryEntry(5000,true,false);
    check(!combat::active.retryAt,"no armed entry");
    held=0x5595784Fu;front=1.8f;
    combat::tryEntry(5100,true,false);
    check(!combat::active.retryAt,"no approach from out of reach");
    front=1.3f;
    combat::tryEntry(5200,true,false);
    ctx::areaActive=false;combat::tryEntry(5400,false,false);
    check(!combat::active.retryAt && requests==1,"leave the restricted area before entry");
    ctx::areaActive=true;
    combat::tryEntry(5600,true,false);combat::tryEntry(6400,false,false);
    check(!combat::active.retryAt && requests==1,"never replay a stale press");
    room=0;combat::tryEntry(6500,true,false);
    check(!combat::active.retryAt,"no entry outside a room");
    room=12;camera=false;ctx::live=false;ctx::areaActive=false;
    combat::active={};
}
alignas(16) uint8_t table[0x3000]{},entries[7*ctx::stride]{};
void prime(){
    // Keep the test bindings native-enabled while refreshing the mock.
    combat::active.actor=player;
    permit=true;
    ctx::original=policy;
    ctx::image=reinterpret_cast<uintptr_t>(table)-ctx::tableRva;
    titleImage=ctx::image;
    ctx::pool=reinterpret_cast<uintptr_t>(entries);
    ctx::generation=1;
    std::memcpy(table+0x48,&ctx::pool,sizeof(ctx::pool));
    table[0x2785]=1;
    int index=0;
    for(size_t i=0;i<std::size(combat::inputs);++i){
        if(i!=0 && i!=1 && i!=2 && i!=10 && combat::inputs[i]!=combat::sprint && combat::inputs[i]!=combat::jump)continue;
        auto entry=ctx::pool+ctx::stride*(++index);
        *reinterpret_cast<uint8_t*>(entry+0x158)=2;
        ctx::targets[i]=entry;
    }
    ctx::live=true;
}
void testPolicy(){
    state.ready=true;
    state.activeMission.owner=42;
    combat::set(true);
    check(!state.anytimeCombat,"missing build fails closed");
    prime();
    permit=false;
    check(ctx::allowed(ctx::targets[10],3) && !ctx::allowed(ctx::pool,3),"deny unrelated context actions");
    menuFocus=true;
    check(!ctx::allowed(ctx::targets[0],3),"menu has priority");
    menuFocus=false;
    permit=true;
    check(ctx::allowed(ctx::pool,3),"preserve native approvals");
    flags[1][25]=flags[1][197]=flags[1][737]=selection[1]=true;
    combat::set(true);
    check(state.anytimeCombat,"can enable in mission");
    combat::tick(6000);
    check(controls==6 && !selection[1] && flags[1][33] && !flags[1][25] && !flags[1][197] && !flags[1][737],
          "script camera and live player");
    const auto beforeAim=requests;
    camera=true;
    auto frame=[](uint64_t time,uint32_t input){
        ctx::restrictedThisFrame=room!=0;
        pressed=input;combat::tick(time);
        check(!combat::active.retryAt && !ctx::wantsRun,"no melee or sprint from aim");
    };
    for(int scene:{0,12}){
        room=scene;
        const auto t=scene ? 8500 : 6100;
        frame(t,combat::inputs[1]);frame(t+320,combat::inputs[1]);frame(t+710,0);
        frame(t+800,combat::inputs[1]);frame(t+850,0);frame(t+1130,0);
        frame(t+1200,combat::inputs[2]);frame(t+1250,0);frame(t+1500,0);
        held=123;frame(t+1600,combat::inputs[1]);frame(t+2000,0);held=0x5595784Fu;
    }
    check(requests==beforeAim,"aim and manual draw never request a melee task");
    camera=false;
    const auto beforeMenu=controls;
    menuFocus=true;
    combat::tick(10600);
    check(controls==beforeMenu && !ctx::live,"pause at overlay");
    menuFocus=false;
    combat::set(false);
    check(!state.anytimeCombat && selection[1] && !flags[1][33] && flags[1][25] && flags[1][197] && flags[1][737],
          "restore same scene");
    prime();
    combat::set(true);
    combat::tick(8000);
    ++room;
    combat::set(false);
    check(!selection[1],"never carry old selection lock forward");
    prime();
    combat::set(true);
    combat::tick(8300);
    player={2,7};
    flags[2][33]=true;
    switching=true;
    combat::tick(8400);
    check(!flags[1][33] && flags[1][25] && !ctx::live,"release first hero on switch");
    switching=false;
    prime();
    combat::tick(8500);
    check(combat::active.actor.lo==2,"follow second hero");
    dead=true;
    combat::tick(8600);
    check(!ctx::live && flags[2][33] && !flags[2][25],"death and original flags");
    dead=false;travel=true;
    prime();combat::tick(8700);
    check(!ctx::live && !combat::active.actor.lo,"do not retain a player while travelling");
    travel=false;
    prime();
    flags[2][33]=false;state.worldRiot=true;
    combat::tick(8800);
    check(!flags[2][33],"leave faction control with the riot option");
    state.ready=false;
    combat::set(false);
    ctx::image=0;ctx::original=nullptr;
}
void testBuildingAccess(){
    namespace doors=buildingAccess;
    const Vec north{0,1},forward{0,.32f},hinge{.68f,1.f,-1};
    doors::Approach a{};
    const Ref firstHero{1,7};
    check(!doors::stalled(a,firstHero,{},north,100) && !doors::stalled(a,firstHero,{},north,410),
          "idle near a door");
    check(!doors::stalled(a,firstHero,forward,north,510) && !doors::stalled(a,firstHero,forward,north,740) &&
          doors::stalled(a,firstHero,forward,north,850),"allow normal push before assisting");
    check(doors::facing(forward,north,hinge,0,1) && !doors::facing(forward,north,hinge,1,0) &&
          !doors::facing(forward,north,{0,-1},0,1) && !doors::facing(forward,north,{0,1,3},0,1),
          "only push doors ahead on same floor");
    a.nextPush=2650;
    check(!doors::stalled(a,firstHero,forward,north,970) && !doors::stalled(a,{2,7},forward,north,1100) &&
          !a.advanced,"swing cooldown and hero change");
    check(!doors::stalled(a,{2,7},{0,8},north,1300) && !a.advanced,"ignore teleport");
    struct Record {
        uint32_t words[64]{};
        uint32_t& mask(unsigned layer){return words[16+layer*2];}
        uint32_t& value(unsigned layer){return words[17+layer*2];}
        uint32_t& effective(){return words[0x34/4];}
        void resolve(){
            effective()=0;
            for(unsigned i=0;i<=12;++i)
                effective()=(effective()&~mask(i))|(value(i)&mask(i));
        }
    };
    struct Engine {
        Record records[5]{};
        uintptr_t current(uint64_t id)const{
            return reinterpret_cast<uintptr_t>(&records[id>>32]);
        }
        void change(uintptr_t record,doors::Flags f)const{
            auto& d=*reinterpret_cast<Record*>(record);
            check((f.mask|f.remove)==1 && !f.value,"only change lock bit");
            d.mask(12)=(d.mask(12)|f.mask)&~f.remove;
            d.value(12)&=~f.mask;
            d.resolve();
        }
    } engine;
    doors::Session session{};
    auto door=[&](unsigned index,Vec v={}){
        const auto key=(uint64_t(index)<<32)|0xabcdu;
        return doors::Door{key,engine.current(key),27,v};
    };
    auto see=[&](unsigned index,Vec pos={}){doors::consider(session,engine,door(index),pos);};
    for(unsigned i=0;i<5;++i){
        auto& d=engine.records[i];
        auto key=door(i).id;
        std::memcpy(d.words+4,&key,sizeof(key));
        d.words[0x2c/4]=27;
        d.mask(0)=0x7ffffff;d.value(0)=0x1070000;
        d.mask(5)=0x7ffc1;d.value(5)=i==4?0:1;
        d.mask(12)=d.value(12)=0x10;
        d.resolve();
    }
    see(0,{3.7f,0,0});see(1,{0,0,3.2f});see(4);
    auto stale=door(2);stale.handle++;
    doors::consider(session,engine,stale,{});
    check(!session.opened,"skip distant, upstairs, unlocked and recycled objects");
    for(unsigned i=0;i<4;++i)see(i);
    doors::sweep(session,engine,false);
    auto& first=engine.records[0];
    check(session.opened==4 && first.effective()==0x1000010 && first.value(5)==1,
          "both pairs at lobby, distinct full keys, venue lock preserved");
    see(0,{4.9f,0,0});see(1);see(2);see(3);
    doors::sweep(session,engine,false);
    check(session.opened==4 && !session.released,"stable through doorway, no duplicate changes");
    first.value(5)=0;first.resolve();
    see(0,{5.1f,0,0});see(1);
    doors::sweep(session,engine,false);
    check(session.released==3 && first.mask(12)==0x10 && !(first.effective()&1) &&
          (engine.records[2].effective()&1),"restore current venue rules and release missing doors");
    doors::sweep(session,engine,true);
    check(session.released==4 && (engine.records[1].effective()&1),"disable while at door");
    first.value(0)|=1;first.mask(5)=0;first.resolve();see(0);
    check(session.opened==5 && !(first.effective()&1),"base map lock");
    first.mask(12)=first.value(12)=0x11;first.resolve();see(0);
    doors::sweep(session,engine,true);
    check(first.value(12)==0x11 && first.mask(12)==0x11,"leave another active owner intact");
    see(3);
    engine.records[3].words[4]++;
    doors::sweep(session,engine,true);
    check(session.released==4,"never write to a retired record");
}
void testImage(const wchar_t* path){
    std::ifstream file(path,std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    IMAGE_SECTION_HEADER code{};
    file.read(reinterpret_cast<char*>(&dos),sizeof(dos));
    check(file && dos.e_magic==IMAGE_DOS_SIGNATURE,"DOS header");
    file.seekg(dos.e_lfanew);
    file.read(reinterpret_cast<char*>(&nt),sizeof(nt));
    file.read(reinterpret_cast<char*>(&code),sizeof(code));
    check(file && nt.FileHeader.TimeDateStamp==1794606036u && code.SizeOfRawData==0x5f3fa00 &&
          code.VirtualAddress==0x1000,"title build");
    size_t bytes=code.VirtualAddress+code.SizeOfRawData;
    auto copy=static_cast<uint8_t*>(VirtualAlloc(nullptr,bytes,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    check(copy,"private text");
    file.seekg(code.PointerToRawData);
    file.read(reinterpret_cast<char*>(copy+code.VirtualAddress),code.SizeOfRawData);
    check(buildingAccess::matches(uintptr_t(copy)),"door registry and request functions");
    copy[0x1360264]^=1;
    check(!buildingAccess::matches(uintptr_t(copy)),"reject incompatible door request");
    copy[0x1360264]^=1;
    for(auto offset:{ctx::areaRva,ctx::testRva,ctx::blendRva,ctx::queryRva}){
        copy[offset+8]^=1;
        check(!ctx::bind(reinterpret_cast<uintptr_t>(copy)) && !ctx::original && !ctx::originalArea &&
              !ctx::originalBlend && !ctx::originalQuery,"reject incompatible code before installing hooks");
        copy[offset+8]^=1;
    }
    check(mapReveal::compatible(uintptr_t(copy)),"map reader signatures");
    copy[mapReveal::explored]^=1;
    check(!mapReveal::bind(uintptr_t(copy)) && !mapReveal::image,"wrong map lookup leaves both sites alone");
    copy[mapReveal::explored]^=1;
    DWORD old{};
    check(file && VirtualProtect(copy,bytes,PAGE_EXECUTE_READ,&old),"read text");
    check(ctx::bind(reinterpret_cast<uintptr_t>(copy)),"compatible local resolver");
    titleImage=uintptr_t(copy);
    state.ready=true;
    mapReveal::set(true);
    check(state.mapReveal && mapReveal::image==uintptr_t(copy),"map display hooks alongside free movement");
    auto query=reinterpret_cast<mapReveal::Coverage>(copy+mapReveal::fog);
    void* bucket=nullptr;
    check(query(&bucket,1)==1.f && query(nullptr,0)==0.f,"render full world only with a map");
    mapReveal::set(false);
    check(!state.mapReveal && query(&bucket,1)==0.f,"original empty map restored");
    mapReveal::set(true);
    check(query(&bucket,1)==1.f,"re-enable without double binding");
    mapReveal::shutdown();
    check(mapReveal::compatible(uintptr_t(copy)),"unload restores both map functions");
    ctx::shutdown();
    check(ctx::matches(reinterpret_cast<uintptr_t>(copy)+ctx::testRva,ctx::testCode) &&
          ctx::matches(reinterpret_cast<uintptr_t>(copy)+ctx::blendRva,ctx::blendCode) &&
          ctx::matches(reinterpret_cast<uintptr_t>(copy)+ctx::queryRva,ctx::queryCode) &&
          ctx::matches(reinterpret_cast<uintptr_t>(copy)+ctx::areaRva,ctx::areaCode),"restore every hook");
    MH_RemoveHook(copy+ctx::blendRva);
    MH_RemoveHook(copy+ctx::queryRva);
    MH_RemoveHook(copy+ctx::areaRva);
    MH_RemoveHook(copy+ctx::testRva);
    VirtualFree(copy,0,MEM_RELEASE);
}
}
int wmain(int argc,wchar_t** argv){
    shvi_api api{};
    api.size=sizeof(api);
    api.log=[](const char*){};
    api.native_init=[](uint64_t k){key=k;count=0;};
    api.native_push64=[](uint64_t value){check(count<8,"args");args[count++]=value;};
    api.native_call=invoke;
    api.native_exists=[](uint64_t){return 1;};
    shvi::api()=&api;
    check(!state.mapReveal && !mapReveal::enabled,"map reveal off at startup");
    mapReveal::set(true);
    check(!state.mapReveal,"reject missing map");
    check(mapReveal::visibleInView(mapReveal::leonida,0x2a5f96c) &&
          mapReveal::visibleInView(mapReveal::leonida,0x552cb0c) &&
          mapReveal::visibleInView(mapReveal::leonida,0x552cb97) &&
          !mapReveal::visibleInView(mapReveal::leonida,0x17133ad) &&
          !mapReveal::visibleInView(0,0x2a5f96c),"only map POIs, never script queries");
    testArea();testEntry();testPolicy();testBuildingAccess();
    if(argc==2)testImage(argv[1]);
    puts("Free movement and building access checks passed");
}
