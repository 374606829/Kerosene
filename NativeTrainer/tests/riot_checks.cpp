// Offline checks. The optional file argument tests bindings on a private
// copy of .text only. No title code runs and no save data is loaded.
#include "../riot_contact.h"
#include "../riot_identity.h"
#include "../host/src/game/god_mode.cpp"
#include <intrin.h>
#include <MinHook.h>
#include <shvi/natives_full.hpp>
#include <algorithm>
#include <fstream>
#include <cstdio>
#include <cstdlib>

namespace {
using namespace trainer;
namespace n=shvi::nativedb::all;
using Ref=shvi_entity_ref;
Ref player{};
bool same(Ref a,Ref b){return a.lo==b.lo && a.hi==b.hi;}
#include "../world_ped_flags.inl"
#include "../riot_ped.inl"
#include "../riot_relations.inl"

void check(bool ok,const char* name){
    if(!ok){std::fprintf(stderr,"FAIL %s\n",name);std::exit(1);}
}
void factionChecks(){
    riot::Faction f;
    uint32_t current=11,base=22,writes=0;
    auto setBase=[&](uint32_t id){base=id;++writes;};
    auto setCurrent=[&](uint32_t id){current=id;++writes;};
    auto apply=[&](bool convert){f.apply(55,current,base,convert,setBase,setCurrent);};
    auto restore=[&](){f.restore(55,current,base,setBase,setCurrent);};
    apply(true);
    check(base==55 && current==55 && f.previous==11 && f.base==22,"convert both groups");
    apply(true);
    check(writes==2,"no duplicate faction writes");
    base=33;current=33;
    apply(true);
    check(current==55 && base==55 && writes==4,"reassert after scripted reset");
    restore();
    check(current==11 && base==22 && !f.active,"restore distinct original values");
    apply(false);
    check(current==55 && base==22,"ordinary NPC default unchanged");
    apply(true);
    check(base==55 && f.previous==11,"late companion classification");
    current=44;
    restore();
    check(current==44 && base==22,"preserve new mission override");
    current=0;base=0;
    apply(true);
    check(!f.active && !base && !current,"no irreversible writes on unavailable identity");
}
void pursuit(){
    using namespace trainer::riot;
    Contact c{};
    check(c.step(10000,2.f,false,false,false,true)==Order::pursue,"establish hostility first");
    check(c.step(10200,2.f,false,true,false,true)==Order::wait,"give AI time");
    check(c.step(10400,2.f,false,true,false,true)==Order::melee,"transition to melee");
    c.busy(10800);
    check(c.step(11300,6.f,true,false,false,true)==Order::wait,"do not cancel impact");
    check(c.step(11600,6.f,true,false,false,true)==Order::pursue,"recover from flight");
    check(c.step(11800,6.f,true,false,false,true)==Order::wait,"throttle flight recovery");
    check(c.step(14000,6.f,false,true,false,true)==Order::wait,"keep healthy chase");
    check(c.step(14500,2.f,false,true,false,true)==Order::melee,"back in reach");
    check(c.step(17100,2.f,false,false,true,true)==Order::wait,"preserve pairing");
    check(c.step(18100,2.f,false,false,true,true)==Order::direct,"recover stale pairing");
    check(c.step(19500,6.f,false,true,false,true)==Order::pursue,"recover drift without flee flag");
    Contact active{};
    check(active.step(10000,2.f,false,false,true,true)==Order::wait,"no interruption at entry");
    for(unsigned i=11000;i<71000;i+=1000){
        active.busy(i);
        check(active.step(i+900,2.f,false,true,true,true)==Order::wait,"ongoing exchanges");
    }
    check(active.step(74000,2.f,false,false,true,false)==Order::pursue,"fallback without direct task");
    Contact route{};
    check(route.step(10000,12.f,false,false,false,true)==Order::pursue,"initial approach");
    check(route.step(12400,8.f,false,true,false,true)==Order::wait,"route making progress");
    check(route.step(15000,5.f,false,true,false,true)==Order::wait,"preserve route");
    check(route.step(15400,7.23f,false,true,false,true)==Order::pursue,"drifting despite active combat");
    check(route.step(17900,7.4f,false,true,false,true)==Order::wait,"ignore small distance changes");
    check(route.step(20400,7.4f,false,true,false,true)==Order::pursue,"stalled approach");
}
struct Ped {unsigned char pad[0x9c]{};uint32_t id{};};
struct Event {unsigned char pad[0x60]{};uint32_t source{};};
static_assert(offsetof(Ped,id)==game::player_ped_handle_offset && offsetof(Event,source)==0x60);
Ped hero{{},0x860001},other{{},0x860002};
void enemyChecks(){
    using namespace relations;
    constexpr uint32_t third=0x860003;
    participants.store(hero.id,hero.id);
    participants.store(other.id,other.id);
    controlledId=hero.id;former.mark(other.id,third);
    specialCaller=123;
    matrix=[](const void* source,const void* target){
        return source==&hero && target==&other?5:2;
    };
    check(resolveSpecial(true,123,&other,&hero),"off leaves original relationship intact");
    enabled=true;
    check(!resolveSpecial(true,123,&other,&hero),"HATE continues to native branch");
    check(resolveSpecial(true,123,&hero,&other),"preserve other direction when matrix differs");
    check(resolveSpecial(true,124,&other,&hero),"preserve other call sites");
    check(!resolveSpecial(false,123,&other,&hero),"keep original negative result");
    static unsigned joined{};
    originalJoin=[](void*,const void*,uint32_t){++joined;};
    struct Team {unsigned char prefix[0xe60]{};uint32_t leader{};} team;
    team.leader=hero.id;
    join(&team,&other,0);
    team.leader=third;
    join(&team,&other,0);
    check(!joined && preventedJoins==2,"reject former team and hero rejoin");
    team.leader=0x860009;join(&team,&other,0);
    join(&team,&hero,0);
    Ped recycled{{},other.id+(1u<<22)};
    team.leader=hero.id;join(&team,&recycled,0);
    check(joined==3,"unrelated squad, controlled character and recycled handle");
    static CompanionUpdate received{};
    originalUpdate=[](const CompanionUpdate* event){received=*event;};
    CompanionUpdate update{other.id,1,{},hero.id};
    updateCompanion(&update);
    check(!received.reset && update.reset && received.actor==other.id && received.leader==hero.id,
          "skip only companion faction reset, keep original command intact");
    update.leader=0x860009;updateCompanion(&update);
    check(received.reset,"unrelated companion command unchanged");
    update.leader=hero.id;update.actor=recycled.id;updateCompanion(&update);
    check(received.reset,"recycled companion not affected");
    originalUpdate=nullptr;
    forget(other.id);join(&team,&other,0);
    check(joined==4 && resolveSpecial(true,123,&other,&hero),"release restores native behaviour");
    forget(hero.id);stop();
    originalJoin=nullptr;matrix=nullptr;specialCaller=0;
}
struct ImpactEvent {
    uint8_t prefix[0x20]{};
    Ped* victim{};
    uint8_t pad[0x38]{};
    uint32_t source{},owner{};
    uint8_t tail[0x14]{};
    uint32_t spec{};
};
static_assert(offsetof(ImpactEvent,source)==0x60 && offsetof(ImpactEvent,spec)==0x7c);
void impactChecks(){
    using namespace relations;
    namespace hit=relations::impact;
    Ped civilian{{},0x860003};
    static unsigned char slot[0x1088]{},settings[0x102]{};
    auto* ptr=settings;
    std::memcpy(slot+0x1080,&ptr,sizeof(ptr));
    settings[0x101]=4;
    hit::playerComponent=[](uint32_t id)->const unsigned char*{
        return id==hero.id || id==other.id?slot:nullptr;
    };
    hit::playerCaller=123;
    participants.store(hero.id,hero.id);participants.store(other.id,other.id);
    participants.store(civilian.id,civilian.id);
    controlledId=hero.id;
    former.mark(other.id,hero.id);
    enabled=true;
    hit::victimCaller=101;hit::sourceCaller=102;
    // Mirror the two short circuits to the next contact in 037B8C40.
    auto admitted=[](uint32_t source,uint32_t target){
        if(hit::contactClass(target==other.id,101,target) && source==hero.id)return false;
        if(hit::contactClass(source==other.id,102,source) && target==hero.id)return false;
        return true;
    };
    check(admitted(hero.id,other.id) && admitted(other.id,hero.id),"both orders survive original contact scan");
    check(hit::victimSkips==1 && hit::sourceSkips==1,"per-direction companion contact readback");
    check(hit::contactClass(true,103,other.id) && hit::contactClass(true,101,civilian.id) &&
          hit::contactClass(true,102,hero.id) && hit::contactClass(true,101,other.id+(1u<<22)),
          "leave unrelated callers, bystanders, controlled actor and reused slots intact");
    check(!hit::contactClass(false,101,other.id),"preserve native negative classification");
    controlledId=other.id;
    check(hit::contactClass(true,101,other.id),"never reclassify the newly controlled character");
    controlledId=hero.id;
    static bool bypass{},rejectLater{},nested{};
    hit::originalDispatch=[](void* p,void*){
        auto* event=static_cast<ImpactEvent*>(p);
        return bypass || hit::filter(p,event->victim,nullptr);
    };
    hit::originalFilter=[](const void* p,const void*,const void*){
        const auto* event=static_cast<const ImpactEvent*>(p);
        const auto id=event->source;
        check(hit::classify(true,124,id) && hit::classify(true,123,id+1),"keep other callers and sources");
        check(!hit::classify(false,123,id),"never promote an NPC to player");
        if(nested){
            nested=false;
            ImpactEvent unrelated{};
            check(!hit::dispatch(&unrelated,nullptr),"nested unrelated hit cannot inherit outer permission");
        }
        return !hit::classify(true,123,id) && !rejectLater;
    };
    ImpactEvent event{};
    auto send=[&](Ped& source,Ped& victim,uint32_t spec=hit::defaultSpec){
        event.victim=&victim;event.source=event.owner=source.id;event.spec=spec;
        const bool result=hit::dispatch(&event,nullptr);
        check(!hit::current && hit::classify(true,123,event.source),"event scope always cleared");
        return result;
    };
    nested=true;
    check(send(hero,other) && send(other,hero),"both directions continue the ordinary branch");
    check(hit::out.routed==1 && hit::in.routed==1 && hit::out.accepted==1 && hit::in.accepted==1,
          "separate player and former ally readback");
    check(!send(hero,civilian) && !send(civilian,hero) && !send(other,civilian),"unrelated NPCs unaffected");
    check(!send(hero,other,0) && !send(other,hero,77),"unknown and unrelated specs unchanged");
    hit::unarmed.store(other.id,77);
    check(send(other,hero,77) && !send(hero,other,77),"per-ped unarmed spec");
    event.spec=hit::defaultSpec;
    event.owner=civilian.id;
    check(!hit::dispatch(&event,nullptr),"indirect damage never rerouted");
    settings[0x101]=0;
    check(!send(hero,other),"no change when native flag clear");
    settings[0x101]=4;
    rejectLater=true;
    check(!send(hero,other),"respect remaining impact checks");
    rejectLater=false;
    bypass=true;
    const auto before=hit::out.filtered.load();
    check(send(hero,other) && before==hit::out.filtered,"unfiltered paths stay unfiltered");
    bypass=false;
    Ped reused{{},other.id+(1u<<22)};
    check(!send(hero,reused) && !send(reused,hero),"stale actor generation");
    former.forget(other.id);
    check(!send(hero,other),"removed former ally has no exception");
    check(!admitted(hero.id,other.id) && !admitted(other.id,hero.id),"preserve both native exclusions after release");
    former.mark(other.id,hero.id);
    stop();
    check(!admitted(hero.id,other.id) && !admitted(other.id,hero.id),"both native exclusions after shutdown");
    check(!send(hero,other),"feature off uses original damage check");
    forget(hero.id);forget(other.id);forget(civilian.id);
    hit::originalFilter=nullptr;hit::originalDispatch=nullptr;hit::playerComponent=nullptr;
    hit::playerCaller=0;hit::report(false);
}
void bindingChecks(const wchar_t* path){
    using namespace relations;
    std::ifstream file(path,std::ios::binary);
    IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};IMAGE_SECTION_HEADER code{};
    file.read(reinterpret_cast<char*>(&dos),sizeof(dos));
    check(file && dos.e_magic==IMAGE_DOS_SIGNATURE,"image header");
    file.seekg(dos.e_lfanew);
    file.read(reinterpret_cast<char*>(&nt),sizeof(nt));
    file.read(reinterpret_cast<char*>(&code),sizeof(code));
    check(file && nt.Signature==IMAGE_NT_SIGNATURE && nt.FileHeader.TimeDateStamp==1794606036u &&
          code.VirtualAddress==0x1000 && code.SizeOfRawData==0x5f3fa00,"expected build");
    const auto bytes=code.VirtualAddress+code.SizeOfRawData;
    auto* data=static_cast<uint8_t*>(VirtualAlloc(nullptr,bytes,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    check(data!=nullptr,"private text section");
    file.seekg(code.PointerToRawData);
    file.read(reinterpret_cast<char*>(data+code.VirtualAddress),code.SizeOfRawData);
    check(file.good(),"read local text");
    const auto image=reinterpret_cast<uintptr_t>(data);
    data[0x4FC01D5]^=1;
    check(!bindSpecial(image),"reject changed HATE comparison");
    data[0x4FC01D5]^=1;
    data[0x4BEA897]^=1;
    check(!bindJoin(image),"reject changed leader field");
    data[0x4BEA897]^=1;
    data[0x39A7026]^=1;
    check(!bindCompanion(image),"reject changed companion command");
    data[0x39A7026]^=1;
    for(auto rva:{0x1BA4244,0x4E725D4,0x37B91A8,0x37B9290,0x37BA5A7}){
        data[rva]^=1;
        check(!impact::bindContact(image),"reject mismatched collision branch");
        data[rva]^=1;
    }
    data[0x26CFD51]^=1;
    check(!impact::bind(image),"reject changed player impact bit");
    data[0x26CFD51]^=1;
    data[0x4DA6564]^=1;
    check(!impact::bind(image),"reject changed player component slot");
    data[0x4DA6564]^=1;
    DWORD old{};
    check(VirtualProtect(data,bytes,PAGE_EXECUTE_READ,&old),"protect copy");
    check(install(image) && bindSpecial(image) && bindJoin(image),"bind actual relationship sites on copy");
    check(impact::bindContact(image) && data[0x4E72580]==0xe9 &&
          impact::victimCaller==image+0x37B91AD && impact::sourceCaller==image+0x37B9295,"bind original collision tests");
    check(bindCompanion(image) && impact::bind(image) && impact::bind(image),"bind original impact and companion sites on copy");
    check(data[0x39A6FC0]==0xe9 && data[0x172B5C0]==0xe9 && data[0x26CF4A0]==0xe9 &&
          data[0x4E52850]==0xe9 && std::memcmp(data+0x4E52850,"\xe9\x0b\0\0\0",5),"installed impact hooks");
    check(data[0x4FE0120]==0xe9 && data[0x4FC05E0]==0xe9 && data[0x1817240]==0xe9,"installed branches");
    shutdown();
    check(data[0x4FE0120]==0x41 && data[0x4FC05E0]==0x56 && data[0x1817240]==0x41,"restored entries");
    check(data[0x4E72580]==0x56 && data[0x39A6FC0]==0x56 && data[0x172B5C0]==0x41 && data[0x26CF4A0]==0x41 &&
          !std::memcmp(data+0x4E52850,"\xe9\x0b\0\0\0",5),"restore impact sites and jump thunk");
    for(auto* site:{address,specialSite,joinSite,updateSite,impact::companionSite,impact::dispatchSite,impact::filterSite,impact::playerSite})
        check(MH_RemoveHook(site)==MH_OK,"remove test bindings");
    VirtualFree(data,0,MEM_RELEASE);
}
unsigned events{},commits{},writes{},scripts{};
bool lethal{};
void __fastcall writeHp(uintptr_t,float,int){++writes;}
void __fastcall scriptHp(uintptr_t,int,uintptr_t,int){++scripts;}
void __fastcall commit(uintptr_t,uintptr_t victim,float hp,uintptr_t,uintptr_t,uintptr_t,uintptr_t){
    ++commits;
    game::health_write(victim,hp,0);
}
void __fastcall receive(uintptr_t e,uintptr_t v,uintptr_t,uintptr_t r,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t){
    ++events;
    if(lethal)*reinterpret_cast<unsigned char*>(r+8)|=0x44;
    game::damage_commit(e,v,lethal?0.f:95.f,r,0,0,0);
    game::script_health(v,95,0,0);
}
unsigned hit(uint32_t source,Ped& target,unsigned char flags=0){
    Event event{{},source};
    unsigned char result[16]{};
    result[8]=flags;
    game::ped_damage_event_detour(uintptr_t(&event),uintptr_t(&target),0,uintptr_t(result),0,0,0,0,0);
    return result[8];
}
}

namespace game {
bool is_local_player(uintptr_t p){return p==uintptr_t(&hero);}
uintptr_t local_player_entity(){return uintptr_t(&hero);}
bool signature_matches(const code_signature&){return false;}
bool hook(uintptr_t,void*,void**){return false;}
bool is_available(victory_game_feature){return true;}
void log(const char*,...){}
}

int wmain(int argc,wchar_t** argv){
    factionChecks();
    enemyChecks();
    impactChecks();
    if(argc==2)bindingChecks(argv[1]);
    pursuit();
    using namespace game;
    original_commit=commit;original_write=writeHp;original_script_health=scriptHp;
    original_ped_damage_event=receive;
    contact_bound=true;reaction_ready=true;god_mode=true;
    trainer::riot::Feedback f{};
    auto arm=[&](int melee){trainer_riot_contact(hero.id,other.id,melee,&f);};
    arm(0);
    hit(other.id,hero);
    check(!events,"no exception outside the contact");
    arm(1);
    check(f.incoming==1 && !f.protectedHits && f.god && f.ready,"count rejected events separately");
    hit(other.id+(1u<<22),hero);
    check(!events,"ignore reused handle");
    hit(other.id,hero);
    check(events==1 && commits==1 && !writes && !scripts && !protected_victim,"native response only");
    hit(hero.id,other);
    check(events==2 && commits==2 && writes==1 && scripts==1,"other actor can lose HP");
    arm(1);
    check(f.incoming==1 && f.outgoing==1 && f.protectedHits==1,"per-direction counters");
    lethal=true;
    check(hit(other.id,hero,0x10)==0x10 && commits==2 && writes==1,"suppress lethal verdict");
    lethal=false;
    hit(other.id,hero,0x40);
    check(events==3,"scripted kill stays blocked");
    health_floor=(uint64_t(hero.id)<<32)|25;
    hit(other.id,hero);
    health_floor=0;
    reaction_ready=false;
    hit(other.id,hero);
    reaction_ready=true;
    contact_until=0;
    hit(other.id,hero);
    trainer_riot_contact(0,0,0,nullptr);
    hit(other.id,hero);
    check(events==3,"floor, incomplete hooks, expiry and shutdown");
    arm(1);
    god_mode=false;
    hit(other.id,hero);
    check(events==4 && commits==3 && writes==2 && scripts==2,"native damage when god mode is off");
    god_mode=true;
    trainer_publish_heroes(hero.id,other.id);
    check(!trainer_shared_god_active() && !god_mode_blocks(uintptr_t(&other)),"form protection remains local");
    trainer_share_god_mode(1);
    check(trainer_shared_god_active(),"request secondary player on script tick");
    Ped unrelated{{},0x860003},reused{{},other.id+(1u<<22)};
    check(god_mode_blocks(uintptr_t(&hero)) && god_mode_blocks(uintptr_t(&other)) &&
          !god_mode_blocks(uintptr_t(&unrelated)) && !god_mode_blocks(uintptr_t(&reused)),
          "protect both story protagonists only, even outside riots");
    trainer_riot_contact(0,0,0,nullptr);
    hit(unrelated.id,other);
    check(events==4 && writes==2 && scripts==2,"partner protected without a riot");
    arm(trainer::riot::incomingMelee | trainer::riot::outgoingMelee);
    hit(hero.id,other);
    hit(other.id,hero);
    check(events==6 && commits==5 && writes==2 && scripts==2 && !protected_victim,
          "both keep native contact feedback without HP loss");
    lethal=true;
    check(hit(hero.id,other)==0 && events==7 && commits==5 && !protected_victim,"no fatal verdict for partner");
    lethal=false;
    trainer_share_god_mode(0);
    check(!story_pair && !trainer_shared_god_active() && !god_mode_blocks(uintptr_t(&other)) &&
          god_mode_blocks(uintptr_t(&hero)),"unshare while form remains active");
    trainer_share_god_mode(1);
    trainer_publish_heroes(hero.id,other.id);
    story_until=0;
    check(!god_mode_blocks(uintptr_t(&other)),"stalled world cannot retain a stale partner");
    trainer_publish_heroes(hero.id,other.id);
    std::swap(hero.id,other.id);
    check(!god_mode_blocks(uintptr_t(&other)),"do not trust old IDs while switching");
    trainer_publish_heroes(hero.id,other.id);
    check(god_mode_blocks(uintptr_t(&other)),"follow roles after swap");
    trainer_publish_heroes(0,0);
    check(!god_mode_blocks(uintptr_t(&other)),"world unload clears partner");
    trainer_share_god_mode(0);
    std::puts("Riot contact and damage routing checks passed");
}
