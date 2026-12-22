#include "../trainer_api.h"
#include <windows.h>
#include <shvi/natives_full.hpp>
#include <stdexcept>
#include <string>

namespace {
using namespace trainer;
using Ref=shvi_entity_ref;
namespace n=shvi::nativedb::all;
Snapshot state{};
Ref player{1,2},partner{3,4};
uint32_t owner{},calls{},releases{},status{},result{},direct{},asked{};
uint64_t command{};
std::string message;
bool switching{},streamed=true;
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
auto hasOwner=+[](){return owner;};
auto preferOwner=+[](){++asked;};
bool readTask(uint64_t task,uint32_t* out,unsigned* code){
    check(task==12,"wrong task");*out=result;*code=status;return true;
}
Ref storyActor(uint32_t id){check(id==state.pendingHero,"unexpected target");return partner;}
bool exists(Ref ref){return ref.lo!=0;}
uint64_t model(Ref){return 42;}
void say(const char* text){message=text;}
#include "../hero_switch.inl"
}
int main(){
    shvi_api api{};api.size=sizeof(api);
    api.native_init=[](uint64_t h){command=h;};
    api.native_exists=[](uint64_t){return 1;};
    api.native_push64=[](uint64_t){};
    api.native_call=[](){
        static uint64_t ret[4]{};
        ret[0]=0;
        if(command==shvi::sdk::EngineHash("_0x0AB768C90340657C")){++direct;ret[0]=1;}
        if(command==shvi::sdk::EngineHash("IS_PLAYER_SWITCH_IN_PROGRESS"))ret[0]=switching;
        if(command==shvi::sdk::EngineHash("IS_PED_READY_TO_RENDER") ||
           command==shvi::sdk::EngineHash("HAS_COLLISION_LOADED_AROUND_ENTITY"))ret[0]=streamed;
        return ret;
    };
    api.script_function_call=[](uint32_t,uint32_t,const uint64_t* args,uint32_t count,uint64_t* out,uint32_t size){
        check(count==5 && size==1 && args[0]==state.pendingHero && !args[1],"story task arguments");
        ++calls;*out=12;return int(SHVI_OK);
    };
    api.script_object_pin=[](uint64_t,uint64_t* pin){*pin=13;return int(SHVI_OK);};
    api.script_object_unpin=[](uint64_t pin){check(pin==13,"wrong pin");++releases;return int(SHVI_OK);};
    shvi::api()=&api;
    state.ready=true;state.currentHero=hero::lucia;
    heroSwitch::begin(0,1);heroSwitch::begin(hero::lucia,2);
    check(!state.pendingHero && !calls,"invalid or redundant request");
    heroSwitch::begin(hero::jason,3);heroSwitch::tick(4);
    check(asked && !calls,"schedule script owner");
    owner=4;heroSwitch::tick(5);heroSwitch::tick(6);
    check(calls==1 && !direct && state.pendingHero==hero::jason,"single request");
    state.currentHero=hero::jason;switching=true;heroSwitch::tick(7);
    switching=false;heroSwitch::tick(1100);
    check(state.pendingHero && !releases,"still settling");
    heroSwitch::tick(2200);
    check(!state.pendingHero && releases==1 && state.playerModel==42 &&
          message.find("剧情仍在控制镜头")!=std::string::npos,"new protagonist during scripted camera");
    heroSwitch::begin(hero::lucia,2300);heroSwitch::tick(2301);
    status=5;result=0;heroSwitch::tick(2400);heroSwitch::tick(2600);
    check(direct==1 && state.pendingHero,"retry via current persistent character");
    state.currentHero=hero::lucia;heroSwitch::tick(2700);heroSwitch::tick(3800);
    check(!state.pendingHero && releases==2,"reverse handoff");
    heroSwitch::begin(hero::jason,4000);heroSwitch::tick(4100);
    status=5;result=1;heroSwitch::tick(5000);heroSwitch::tick(35000);
    check(message.find("超时")!=std::string::npos && !state.pendingHero && releases==3,
          "native success alone is insufficient");
    streamed=false;result=0;
    heroSwitch::begin(hero::jason,36000);heroSwitch::tick(36001);heroSwitch::tick(36002);
    check(!state.pendingHero && releases==4 && direct==1,"no takeover of a dormant holding ped");
    switching=true;const auto before=calls;
    heroSwitch::begin(hero::jason,40000);heroSwitch::tick(40001);
    check(calls==before,"do not race the original switch");
    state.currentHero=hero::jason;switching=false;
    heroSwitch::tick(40200);heroSwitch::tick(41200);
    check(calls==before && !state.pendingHero,"native handoff does not get replayed");
    heroSwitch::begin(hero::lucia,42000);heroSwitch::tick(42001);
    check(calls==before+1,"explicit immediate selection still uses the script");
    heroSwitch::reset();
}
