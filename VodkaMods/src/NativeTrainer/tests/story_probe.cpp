// QA-only SDK plugin, installed exclusively in a disposable story profile.
#include "../trainer_api.h"
#include "../discoveries.h"
#include "../story_nodes.h"
#include "../safehouses.h"
#include <windows.h>
#include <victory_mod_sdk.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>
namespace {
using namespace trainer;
const victory_mod_host_api* host{};
const victory_game_api* game{};
struct Sample { Action type; uint64_t key; };
std::vector<Sample> samples;
bool testSeat{};
bool testHotel{};
bool testHomes{};
std::filesystem::path commandFile;
void VICTORY_MOD_CALL load(const victory_mod_host_api* h){
    host=h;game=victory_mod_game(h);
    wchar_t path[32768]{};
    if(GetEnvironmentVariableW(L"TRAINER_QA_COMMAND_FILE",path,32768)) commandFile=path;
    testSeat=GetEnvironmentVariableW(L"TRAINER_QA_DRIVER",path,32768)!=0;
    testHotel=GetEnvironmentVariableW(L"TRAINER_QA_HOTEL",path,32768)!=0;
    testHomes=GetEnvironmentVariableW(L"TRAINER_QA_HOMES",path,32768)!=0;
    if(!GetEnvironmentVariableW(L"TRAINER_QA_CATALOG",path,32768))return;
    std::ifstream file{std::filesystem::path(path)};
    unsigned type;uint64_t key;
    while(file>>std::dec>>type>>std::hex>>key)if(type<=3 && key)samples.push_back({static_cast<Action>(type),key});
}
void sampleCatalog(const Snapshot& world,Submit request){
    static size_t index{};static int phase{};
    static int passed[4]{};
    static constexpr int goals[]={20,5,20,15};
    static uint64_t next{},owned{},removeAt{};
    if(world.busy || GetTickCount64()<next)return;
    if(testHotel){
        static int stage{};static uint64_t started=GetTickCount64();
        if(GetTickCount64()-started<12000)return;
        if(stage==0){Request hotel{Action::Event,0,0,0,0,2};if(!request(&hotel))return;++stage;next=GetTickCount64()+3000;return;}
        if(stage==1){
            if(world.event && world.phase<4)return;
            if(!world.event && !world.canReturn && GetTickCount64()-started<50000){stage=0;next=GetTickCount64()+1800;return;}
            char line[300];snprintf(line,sizeof(line),"QA path hotel phase=%d %s",world.phase,world.message);host->log(VICTORY_MOD_LOG_INFO,line);
            Request back{world.event?Action::CancelEvent:Action::Return};if(!request(&back))return;
            ++stage;next=GetTickCount64()+1200;return;
        }
        testHotel=false;
    }
    if(index>=samples.size()){
        static int seatStep{};static uint64_t car{};
        if(!testSeat||seatStep>3)return;
        if(seatStep==0){Request r{Action::Vehicle,0x4892BE1F9E76DE37ull};if(!request(&r))return;}
        if(seatStep==1){
            for(int i=0;i<world.count;++i)if(world.owned[i].model==0x4892BE1F9E76DE37ull)car=world.owned[i].id;
            if(!car){host->log(VICTORY_MOD_LOG_INFO,"QA driver vehicle unavailable");seatStep=4;return;}
            Request r{Action::DriverSeat,car};if(!request(&r))return;
        }
        if(seatStep==2){
            char line[300];snprintf(line,sizeof(line),"QA driver: %s",world.message);host->log(VICTORY_MOD_LOG_INFO,line);
            Request remove{Action::Remove,car};if(!request(&remove))return;
        }
        if(seatStep==3){char line[320];snprintf(line,sizeof(line),"QA driver FINISHED owned=%d %s",world.count,world.message);host->log(VICTORY_MOD_LOG_INFO,line);}
        ++seatStep;next=GetTickCount64()+600;return;
    }
    const auto item=samples[index];const auto type=static_cast<unsigned>(item.type);
    if(phase==0 && passed[type]>=goals[type]){++index;}
    else if(phase==0){
        Request create{item.type,item.key,0,0,0,1};
        if(!request(&create))return;
        phase=1;next=GetTickCount64()+450;
    }else if(phase==1){
        owned=0;
        for(int i=0;i<world.count;++i)if(world.owned[i].model==item.key && world.owned[i].preview)owned=world.owned[i].id;
        if(!owned){
            char msg[320];snprintf(msg,sizeof(msg),"QA sample declined %u %016llX %s",type,item.key,world.message);
            host->log(VICTORY_MOD_LOG_INFO,msg);++index;phase=0;
        }else{Request remove{Action::Remove,owned};if(!request(&remove))return;phase=2;removeAt=GetTickCount64();next=removeAt+350;}
    }else{
        bool exists=false;
        for(int i=0;i<world.count;++i)exists|=world.owned[i].id==owned;
        if(exists && GetTickCount64()-removeAt<3000){next=GetTickCount64()+250;return;}
        char msg[160];snprintf(msg,sizeof(msg),"QA sample %s %u %016llX",exists?"uncleared":"PASS",type,item.key);
        host->log(VICTORY_MOD_LOG_INFO,msg);
        if(!exists)++passed[type];++index;phase=0;
    }
    if(index==samples.size()){
        char msg[160];snprintf(msg,sizeof(msg),"QA catalog FINISHED ped=%d animal=%d vehicle=%d object=%d",passed[0],passed[1],passed[2],passed[3]);
        host->log(VICTORY_MOD_LOG_INFO,msg);
    }
}
void VICTORY_MOD_CALL frame(const victory_mod_frame*){
    static unsigned step{}, revision{};
    static uint64_t next{};
    static uint32_t weapon{};
    if(step>15 || GetTickCount64()<next)return;
    HMODULE dll=GetModuleHandleW(L"TrainerWorld.asi");if(!dll||!game)return;
    auto read=reinterpret_cast<Read>(GetProcAddress(dll,"trainer_read_v1"));
    auto request=reinterpret_cast<Submit>(GetProcAddress(dll,"trainer_submit"));
    if(!read||!request)return;
    Snapshot world{};read(&world,sizeof(world));
    if(!world.ready)return;
    static uint64_t warm=GetTickCount64();
    if(testHomes){
        static uint64_t landed{};
        static bool retry{};
        const bool lobby=GetEnvironmentVariableW(L"TRAINER_QA_LOBBY",nullptr,0)!=0;
        if(world.busy || GetTickCount64()-warm<24000){
            // Spawning the test partner must not restart the lobby clock.
            if(!lobby)landed=0;
            return;
        }
        const bool controls=GetEnvironmentVariableW(L"TRAINER_QA_CONTROLS",nullptr,0)!=0;
        if(step>=2 && step<=6 && !retry){
            if(std::strstr(world.message,"请等待当前转场结束")){
                --step;
                retry=true;
                landed=0;
                next=GetTickCount64()+1500;
                return;
            }
            if(!landed)landed=GetTickCount64();
            if(controls){
                const auto elapsed=GetTickCount64()-landed;
                if(lobby && GetEnvironmentVariableW(L"TRAINER_QA_LOBBY_RIOT",nullptr,0)){
                    // Replay the other switches recorded in the reported hotel session.
                    static unsigned setting{};
                    constexpr Action setup[]{Action::WorldDisarm,Action::RiotFriendlyFaction,
                        Action::SimplifiedMelee,Action::WorldRiot};
                    if(setting<4 && elapsed>=(setting==3?21000:1000+setting*1500)){
                        Request opt{setup[setting],0,0,0,0,int(setting!=1)};
                        if(request(&opt)){++setting;next=GetTickCount64()+500;}
                        return;
                    }
                }
                const bool desired=lobby?(elapsed>=15700 && elapsed<63200):elapsed>=1500 && elapsed<31700;
                if(world.anytimeCombat!=desired){
                    Request toggle{Action::AnytimeCombat,0,0,0,0,int(desired)};
                    if(request(&toggle))next=GetTickCount64()+500;
                }
            }
            const bool walkingDoors=GetEnvironmentVariableW(L"TRAINER_QA_HOME_DOORS",nullptr,0)!=0;
            if(GetTickCount64()-landed<(lobby?80500:walkingDoors || controls?35000:26000))return;
        }
        if(!step){
            // The normal menu supplies the image when the user opens F5.
            auto bind=reinterpret_cast<void(__cdecl*)(uintptr_t)>(GetProcAddress(dll,"trainer_bind_fitness"));
            if(!bind || !host->title_base || !host->title_base())return;
            if(GetEnvironmentVariableW(L"TRAINER_QA_CONTROLS",nullptr,0)){
                wchar_t image[24];
                swprintf_s(image,L"%llX",static_cast<unsigned long long>(host->title_base()));
                SetEnvironmentVariableW(L"TRAINER_QA_CONTROL_IMAGE",image);
            }
            bind(host->title_base());
        }
        constexpr unsigned order[]{1,2,4,3,0};
        if(lobby && step==2)step=6;
        if(step==3 && GetEnvironmentVariableW(L"TRAINER_QA_HOME_PAIR",nullptr,0))step=6;
        Request cmd{};
        if(step==0 || step==6){
            cmd.action=Action::IntactSafehouses;
            cmd.value=step==0;
        }else if(step<=5){
            if(!world.intactSafehouses && !lobby){
                host->log(VICTORY_MOD_LOG_INFO,"QA homes activation failed");
                step=16;return;
            }
            const auto& home=homes::all[order[step-1]];
            const auto& entry=home.entrance();
            if(lobby){
                cmd={Action::GoTo,0,1962.5f,1570.5f,4.5f,int(TravelTarget::Exact)};
            }else if(step<=2 && (GetEnvironmentVariableW(L"TRAINER_QA_HOME_DOORS",nullptr,0) ||
               (step==1 && GetEnvironmentVariableW(L"TRAINER_QA_STREET",nullptr,0)))){
                // Avoid the second leg entirely. The companion probe starts
                // at the script's exterior position, then walks across.
                const auto point=home.approach();
                cmd={Action::GoTo,0,point.x,point.y,point.z,int(TravelTarget::Exact)};
            }else cmd={Action::GoTo,0,entry.x,entry.y,entry.z,int(TravelTarget::StoryPosition)};
        }else if(step<=9 && GetEnvironmentVariableW(L"TRAINER_QA_STORY_COMBAT",nullptr,0)){
            // Exercise the existing scripted camera transition in this copy.
            if(step==8){cmd.action=Action::Event;cmd.value=1;}
            else {cmd.action=Action::AnytimeCombat;cmd.value=step==7;}
        }else{
            host->log(VICTORY_MOD_LOG_INFO,"QA homes finished");
            step=16;return;
        }
        if(request(&cmd)){
            retry=false;
            landed=0;
            next=GetTickCount64()+(step==8?62000:step==0 || step==6?4500:750);
            ++step;
        }
        return;
    }
    if(GetTickCount64()-warm<22000)return;
    if(!commandFile.empty()){
        next=GetTickCount64()+500;
        static uint32_t logged=~0u;
        if(logged!=world.revision){
            char msg[420];logged=world.revision;
            snprintf(msg,sizeof(msg),"QA story %s total=%d civil=%d enemy=%d law=%d lock=%d event=%d phase=%d",
                world.message,world.killCounts[0],world.killCounts[1],world.killCounts[2],world.killCounts[3],world.killLock,world.event,world.phase);
            host->log(VICTORY_MOD_LOG_INFO,msg);
            snprintf(msg,sizeof(msg),"QA profiles jason=%d/%.3f/%d lucia=%d/%.3f/%d",world.profileLevel[0],world.profileScore[0],world.profileCondition[0],world.profileLevel[1],world.profileScore[1],world.profileCondition[1]);
            host->log(VICTORY_MOD_LOG_INFO,msg);
        }
        if(world.busy)return;
        std::ifstream input(commandFile);
        std::string line;
        if(!std::getline(input,line))return;
        input.close();
        if(line=="noon" || line=="where"){
            if(line=="noon") game->set_world_time(12,0);
            uint32_t hour{},minute{};victory_vec3 pos{};
            if(game->world_time(&hour,&minute)!=VICTORY_GAME_OK || game->player_position(&pos)!=VICTORY_GAME_OK)return;
            char evidence[160];snprintf(evidence,sizeof(evidence),"QA location %.2f %.2f %.2f clock %02u:%02u",pos.x,pos.y,pos.z,hour,minute);
            host->log(VICTORY_MOD_LOG_INFO,evidence);
            std::error_code ec;std::filesystem::remove(commandFile,ec);return;
        }
        Request cmd{};
        if(line=="stats")cmd.action=Action::KillStats;
        else if(line=="clear")cmd.action=Action::KillClear;
        else if(line=="lock")cmd.action=Action::KillLock;
        else if(line=="cold")cmd.action=Action::ProfileCold;
        else if(line=="best")cmd.action=Action::ProfileBest;
        else if(line=="malibu"||line=="hotel"){cmd.action=Action::Event;cmd.value=line=="malibu"?1:2;}
        else if(line=="walkout")cmd.action=Action::WalkOut;
        else if(line=="witch"){cmd.action=Action::Event;cmd.value=3;}
        else if(line.rfind("node ",0)==0){
            int id{};std::istringstream args(line.substr(5));args>>id;
            if(!args || !storyNode(id))return;
            cmd.action=Action::Event;cmd.value=id;
            uint32_t phase{};if(args>>std::hex>>phase)cmd.key=phase;
        }
        else if(line.rfind("discovery ",0)==0){
            const auto it=std::find_if(std::begin(discoveries),std::end(discoveries),
                [&](const Discovery& d){return *d.label && line.substr(10)==d.label;});
            if(it==std::end(discoveries))return;
            cmd.action=Action::Event;cmd.value=100+static_cast<int>(it-std::begin(discoveries));
        }
        else if(line=="return")cmd.action=world.event?Action::CancelEvent:Action::Return;
        else return;
        if(request(&cmd)){std::error_code ec;std::filesystem::remove(commandFile,ec);}
        return;
    }
    if(!samples.empty()){sampleCatalog(world,request);return;}
    char line[440]; if(world.revision!=revision){revision=world.revision;snprintf(line,sizeof(line),"QA result owned=%d %s",world.count,world.message);host->log(VICTORY_MOD_LOG_INFO,line);}
    if(world.busy)return;
    next=GetTickCount64()+1800;
    if(step==0){
        auto count=game->weapon_count();if(!count)return;
        victory_weapon_info selected{};
        for(uint32_t i=0;i<count;++i){victory_weapon_info w{};if(game->weapon_info(i,&w)!=VICTORY_GAME_OK)continue;
            if(!selected.type || strstr(w.name,"Pistol"))selected=w;if(strstr(w.name,"Pistol"))break;}
        weapon=selected.type;int result=game->give_weapon(weapon,60);
        snprintf(line,sizeof(line),"QA weapons=%u selected=%s give=%d",count,selected.name,result);
        host->log(VICTORY_MOD_LOG_INFO,line);
    } else if(step==1){uint32_t id{};int result=game->give_weapon_result(&id);
        snprintf(line,sizeof(line),"QA weapon result=%d matched=%d equipped=%d",result,id==weapon,game->weapon_equipped(weapon));host->log(VICTORY_MOD_LOG_INFO,line);
    } else if(step>=2 && step<=6){
        static constexpr Request actions[]={{Action::Vehicle,0x4892BE1F9E76DE37ull},{Action::Ped,0x6B13B6B43F959856ull},
            {Action::Animal,0x16CE78044EED2B21ull},{Action::Object,0xE50AE4A6467B7A44ull},{Action::Heal}};
        if(!request(&actions[step-2]))return;
    } else if(step==7){Request clear{Action::RemoveAll};if(!request(&clear))return;}
    else if(step==8){Request ghost{Action::Event,0,0,0,0,2};if(!request(&ghost))return;next=GetTickCount64()+6000;}
    else if(step==9){
        if(world.event && world.phase<4)return;
        snprintf(line,sizeof(line),"QA hotel event=%d phase=%d",world.event,world.phase);host->log(VICTORY_MOD_LOG_INFO,line);
        Request back{world.event?Action::CancelEvent:Action::Return};if(!request(&back))return;
    } else if(step==10){Request alien{Action::Ped,0x25D186A80390651Bull};if(!request(&alien))return;}
    else if(step==11){Request vice{Action::Event,0,0,0,0,1};if(!request(&vice))return;next=GetTickCount64()+6000;}
    else if(step==12){if(world.event && world.phase<4)return;
        snprintf(line,sizeof(line),"QA malibu event=%d phase=%d",world.event,world.phase);host->log(VICTORY_MOD_LOG_INFO,line);
        Request back{world.event?Action::CancelEvent:Action::Return};if(!request(&back))return;}
    else if(step==13){Request room{Action::VisitInterior,0,1300.72f,1596.41f,300.25f};if(!request(&room))return;}
    else if(step==14){if(world.canReturn){Request back{Action::Return};if(!request(&back))return;}}
    else {snprintf(line,sizeof(line),"QA FINISHED owned=%d",world.count);host->log(VICTORY_MOD_LOG_INFO,line);}
    ++step;
}
const victory_mod_descriptor descriptor{sizeof(victory_mod_descriptor),VICTORY_MOD_SDK_ABI_VERSION,"Trainer isolated QA","1",load,frame,nullptr};
}
extern "C" VICTORY_MOD_EXPORT const victory_mod_descriptor* VICTORY_MOD_CALL victory_mod_query(){return &descriptor;}
