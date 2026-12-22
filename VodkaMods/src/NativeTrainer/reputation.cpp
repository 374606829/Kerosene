#include "reputation.h"
#include <windows.h>
#include <shvi/natives_full.hpp>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace trainer::reputation {
namespace {
namespace n = shvi::nativedb::all;
#include "kill_stats.inc"
struct StatId { uint32_t base, qualifier, scope; };
static_assert(sizeof(StatId) == 12);
struct Counter { StatId id; int ceiling = -1; };
std::vector<Counter> counters;
enum class Mode { Idle, Clear, VerifyClear, Capture, Locked };
Mode mode = Mode::Idle;
size_t cursor{};
unsigned readable{}, failed{};
constexpr uint32_t kills = 0x9752184E, story = 0x5B5EEFFE;
constexpr std::array<uint32_t, 4> summary{0x4A7F0E41,0x8059C6EF,0x6FFA9DD3,0x11CA4541};
constexpr std::array<uint32_t, 2> characters{0x257E5BAC,0x2FE5AF54};
bool guardWrites(bool on) {
    const auto host=GetModuleHandleW(L"gta6-mod-sdk.dll");
    using Guard=int (__cdecl*)(int);
    const auto guard=host?reinterpret_cast<Guard>(GetProcAddress(host,"trainer_lock_kill_writes")):nullptr;
    return guard && guard(on?1:0);
}
bool read(const StatId& id, int& out) {
    return n::STAT_ID_GET_INT(reinterpret_cast<uintptr_t>(&id),reinterpret_cast<uintptr_t>(&out)) && out >= 0;
}
bool profilesReady(){
    return shvi::native_exists("_0xDBC5FD94E329B1B7") && shvi::native_exists("_0x6FD083FFCF8D1155") &&
           shvi::native_exists("_0x8E7E5529D775CC9F");
}
void refreshCharacters(Snapshot& state){
    state.characterRules={};
    const auto host=GetModuleHandleW(L"gta6-mod-sdk.dll");
    const auto query=host?reinterpret_cast<character::ReadRules>(GetProcAddress(host,"trainer_read_character_rules")):nullptr;
    if(query)query(&state.characterRules);
    if(!profilesReady()){state.characterRules.profile={};return;}
    for (size_t i=0;i<characters.size();++i) {
        state.profileScore[i]=shvi::nativedb::PLAYER::_0xDBC5FD94E329B1B7(characters[i]);
        state.profileLevel[i]=shvi::nativedb::PLAYER::_0x6FD083FFCF8D1155(characters[i]);
        state.profileCondition[i]=shvi::nativedb::PLAYER::_0x8E7E5529D775CC9F(characters[i]);
    }
}
void refresh(Snapshot& state) {
    refreshCharacters(state);
    for (size_t i=0;i<summary.size();++i) {
        int value{};
        state.killCounts[i]=read({kills,summary[i],story},value)?value:-1;
    }
    state.statsRead=true;
}
void applyProfile(const Request& request, Snapshot& state, void (*message)(const char*)) {
    namespace player = shvi::nativedb::PLAYER;
    const auto subject=request.key;
    const auto index=request.value;
    refreshCharacters(state);
    if(subject>characters.size() || index<0 || index>=int(std::size(character::ratings)) ||
       !(state.characterRules.profile.available&(1u<<index)) ||
       !shvi::native_exists("_0xB99BA0E3611EFFBB") || !shvi::native_exists("_0x4FA3A918D3A62600")){
        message("当前原版评级不可用，请重新读取。");return;
    }
    const auto& choice=character::ratings[index];
    const auto target=state.characterRules.profile.scores[index];
    const auto first=subject==characters.size()?0:subject;
    const auto end=subject==characters.size()?characters.size():subject+1;
    float oldScores[2]{};
    int oldConditions[2]{};
    for(size_t i=first;i<end;++i){
        oldScores[i]=state.profileScore[i];
        oldConditions[i]=state.profileCondition[i];
        if(!std::isfinite(oldScores[i])){message("当前犯罪档案不可读取。");return;}
    }
    for(size_t i=first;i<end;++i){
        if(choice.level && state.profileLevel[i]!=choice.level)
            player::_0x4FA3A918D3A62600(characters[i],target);
        player::_0xB99BA0E3611EFFBB(characters[i],choice.condition);
    }
    refreshCharacters(state);
    for(size_t i=first;i<end;++i){
        if(matches(choice,state.profileLevel[i],state.profileCondition[i]) &&
           (!choice.level || state.profileLevel[i]==choice.level))continue;
        for(size_t j=first;j<end;++j){
            player::_0x4FA3A918D3A62600(characters[j],oldScores[j]);
            player::_0xB99BA0E3611EFFBB(characters[j],oldConditions[j]);
        }
        refreshCharacters(state);
        message("原版游戏未返回目标评级，已请求恢复原值。");
        return;
    }
    message("游戏已回读所选犯罪档案。");
}
void applyRelationship(const Request& request,Snapshot& state,void (*message)(const char*)){
    const auto host=GetModuleHandleW(L"gta6-mod-sdk.dll");
    const auto set=host?reinterpret_cast<character::WriteRelationship>(
        GetProcAddress(host,"trainer_write_relationship_score")):nullptr;
    const bool accepted=set && request.key<=1 && set(request.value,static_cast<int>(request.key))==1;
    refreshCharacters(state);
    message(accepted && state.characterRules.relationship.ready &&
        state.characterRules.relationship.score==request.value?
        "游戏已回读杰森与露西娅的关系分数。":"游戏未确认该关系分数，请重新读取当前状态。");
}
}

void reset(Snapshot& state) {
    if(state.killWriteGuard) guardWrites(false);
    state.killWriteGuard=false;
    mode=Mode::Idle;
    counters.clear();
    state.killLock=false;
    state.statsRead=false;
    state.characterRules={};
}
void command(const Request& request, Snapshot& state, void (*message)(const char*)) {
    const auto action=request.action;
    if (action==Action::KillStats) {
        refresh(state);
        message(state.killCounts[0]>=0?"已读取故事击杀统计。":"游戏尚未提供故事统计。");
        return;
    }
    if (action==Action::CharacterRead){refreshCharacters(state);return;}
    if (action==Action::ProfileSelect){applyProfile(request,state,message);return;}
    if (action==Action::RelationshipSet){applyRelationship(request,state,message);return;}
    // Requests from previously installed menu DLLs share the story module.
    if(action==Action::ProfileCold || action==Action::ProfileBest){
        const auto level=action==Action::ProfileCold?5:7;
        for(size_t index=0;index<std::size(character::ratings);++index){
            const auto& rating=character::ratings[index];
            if(rating.condition || rating.level!=level)continue;
            applyProfile({Action::ProfileSelect,characters.size(),0,0,0,static_cast<int>(index)},state,message);
            return;
        }
        return;
    }
    if (action==Action::KillLock && (mode==Mode::Locked || mode==Mode::Capture)) {
        guardWrites(false);
        state.killWriteGuard=false;
        mode=Mode::Idle;
        state.killLock=false;
        message("已解除击杀数字锁定。");
        return;
    }
    if (mode==Mode::Clear || mode==Mode::VerifyClear || mode==Mode::Capture) { message("正在处理现有请求。");return; }
    refresh(state);
    for (int value:state.killCounts) if (value<0) {message("当前存档的击杀统计尚未就绪。");return;}
    if (counters.empty()) for (const auto& d:definitions) {
        for (size_t i=0;i<std::size(scopes);++i)
            if (d.scopes & (1u<<i)) counters.push_back({{d.base,d.qualifier,scopes[i]}});
    }
    cursor=readable=failed=0;
    if (action==Action::KillClear) {
        mode=Mode::Clear;
        message("正在清零并回读击杀记录。");
    } else {
        mode=Mode::Capture;
        message("正在记录当前击杀数作为上限。");
    }
}
void tick(Snapshot& state, void (*message)(const char*)) {
    if (mode==Mode::Idle) return;
    constexpr size_t batch=48;
    for (size_t i=0; i<batch && cursor<counters.size(); ++i,++cursor) {
        auto& counter=counters[cursor];
        int value{};
        if (!read(counter.id,value)) {
            if (mode!=Mode::Locked) counter.ceiling=-1;
            continue;
        }
        ++readable;
        if (mode==Mode::Capture) {counter.ceiling=value;continue;}
        if (mode==Mode::VerifyClear) {if(value!=0) ++failed;continue;}
        const int target=mode==Mode::Clear?0:counter.ceiling;
        if (target<0) {counter.ceiling=value;continue;}
        if (value>target) n::STAT_ID_SET_INT(reinterpret_cast<uintptr_t>(&counter.id),target);
        if (mode==Mode::Clear) counter.ceiling=0;
        else if (value<target) counter.ceiling=value;
    }
    if (cursor<counters.size()) return;
    if(mode==Mode::Clear) {
        // The native queues writes. Read them on the following sweep.
        mode=Mode::VerifyClear;
        cursor=readable=failed=0;
        return;
    }
    refresh(state);
    if (mode!=Mode::Locked) {
        char msg[190];
        if (mode==Mode::Capture) {
            state.killLock=readable>0;
            state.killWriteGuard=state.killLock && guardWrites(true);
        }
        if(mode==Mode::Capture)
            snprintf(msg,sizeof(msg),"%s，可读取 %u/%zu 项。",state.killWriteGuard?"已锁定原版击杀写入":"已启用击杀上限巡检",readable,counters.size());
        else snprintf(msg,sizeof(msg),"已回读 %u/%zu 项击杀记录，仍非零 %u 项。",readable,counters.size(),failed);
        message(msg);
    }
    mode=state.killLock?Mode::Locked:Mode::Idle;
    cursor=readable=failed=0;
}
}
