#include "../trainer_api.h"
#include <windows.h>
#include <shvi/shvi.hpp>
#include <cstring>
#include <stdexcept>
#include <string>

namespace {
using namespace trainer;
using Ref=shvi_entity_ref;
Snapshot state{};
int owner{},preferred{},calls{};
uint32_t ids[]={0,8,8,0x80000001,7};
uint64_t span[]={uintptr_t(ids),(4ull<<32)|5};
std::string message;
bool missionBranchRequest{};
void cancelMissionBranch(){missionBranchRequest=false;}
uintptr_t currentMission(mission::Active& active){active=state.activeMission;return 123;}
auto hasOwner=+[](){return owner;};
auto preferInstance=+[](int id){preferred=id;};
void say(const char* s){message=s;}
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
#include "../mission_checkpoints.inl"
}
int main(){
    shvi_api api{};
    api.size=sizeof(api);
    api.native_exists=[](uint64_t){return 1;};
    api.native_init=[](uint64_t){};
    api.native_call=[](){return span;};
    api.script_function_call=[](uint32_t,uint32_t,const uint64_t* args,uint32_t count,uint64_t*,uint32_t){
        check(count==2 && args[0]==123 && args[1]==7,"wrong receiver or target");
        ++calls;return int(SHVI_OK);
    };
    shvi::api()=&api;
    constexpr uint32_t program=0xbad12345;
    constexpr uint64_t key=uint64_t(program)<<32;
    Request read{Action::CheckpointsRead,key,0,0,0,42},jump{Action::CheckpointJump,key|7,0,0,0,42};
    auto& active=state.activeMission;
    active={program,42,8,0,false};
    checkpoints::begin(read,1);checkpoints::tick(2);
    check(preferred==42 && !state.checkpoints.count,"wait for correct thread");
    owner=42;checkpoints::tick(3);
    const auto& list=state.checkpoints;
    check(list.count==3 && list.ids[0]==8 && list.ids[1]==0x80000001 && list.ids[2]==7,"ordered span");
    checkpoints::begin(jump,4);ids[4]=6;checkpoints::tick(5);
    check(!calls && !list.contains(7),"target removed after selection");
    ids[4]=7;checkpoints::begin(read,6);checkpoints::tick(7);
    checkpoints::begin(jump,8);active.owner=43;checkpoints::tick(9);
    check(!calls && !list.count,"stale owner");
    active.owner=42;checkpoints::begin(read,10);checkpoints::tick(11);
    missionBranchRequest=true;
    checkpoints::begin(jump,12);checkpoints::tick(13);
    check(calls==1 && !missionBranchRequest && state.checkpointPending,"single load without prior progress");
    active={};checkpoints::tick(14);
    active={program,56,7,0,true};checkpoints::tick(20);
    active.ready=false;checkpoints::tick(500);
    active.ready=true;checkpoints::tick(2500);
    check(state.checkpointPending && calls==1,"transient ready should not finish");
    checkpoints::tick(4500);
    check(!state.checkpointPending && calls==1 && message.starts_with("已确认"),"replacement owner confirmed");
    active.owner=42;span[1]=(4ull<<32)|2048;
    checkpoints::begin(read,5000);checkpoints::tick(5001);
    check(!state.checkpointPending && !list.count && calls==1,"bad length");
}
