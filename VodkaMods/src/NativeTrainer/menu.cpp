#include "reputation.h"
#include "workspace_keys.h"
#include "trainer_panel.h"
#include "trainer_api.h"
#include "story_plugin.h"
#include "discoveries.h"
#include "story_nodes.h"
#include "story_phases.h"
#include "event_catalog.h"
#include "event_highlights.h"
#include "quick_travel.h"
#include "world_speed.h"
#include "mission_selector.h"
#include "kerosene/leonida_menu.h"
#include "host/include/riot_feedback.h"
#include <victory_mod_sdk.h>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

extern "C" IMAGE_DOS_HEADER __ImageBase;
namespace {
using namespace trainer;
namespace fs=std::filesystem;
const victory_mod_host_api* host{};
const victory_game_api* game{};
struct Model { Action kind; uint64_t key; std::string name,label,search; bool verified{}; };
std::vector<Model> models;
std::vector<victory_weapon_info> guns;
std::vector<uint64_t> favorites;
// Persistent IDs only. Do not retain closures, entity handles or old checkbox values.
constexpr size_t recentLimit=64;
std::vector<std::string> recent,pinned;
std::string toolQuery;
constexpr size_t pinLimit=50;
std::map<uint64_t,Action> observed;
constexpr uint64_t viceFavorite=1,ghostFavorite=2;
std::vector<victory_vec3> bookmarks;
fs::path dir;
std::string message,query;
bool open{},editing{},manualGod{},formGod{};
riot::ShareGod shareGod{};
bool verifiedOnly{},naturalEvents{};
bool heroShortcutEnabled{};
bool mergedMenu{};
std::string eventQuery,quickQuery,missionQuery,gunQuery;
std::atomic_bool inputCaptured{};
uint64_t captureUntil{}, toastUntil{};
Snapshot world{};
Submit submit{}; Read readWorld{}; Focus focus{};
using HeroWheelRequest=int (__cdecl*)(int);
HeroWheelRequest requestHeroWheel{};
using BindTitleImage=void (__cdecl*)(uintptr_t);
BindTitleImage bindTitleImage{};
bool titleImageBound{};
uint32_t lastRevision{},pendingGun{};
uint32_t lastScan{};
bool pendingBuckMe{};
uint64_t bankReadAt{};
std::optional<victory_buckme_account> bankAccount;
std::string bankDraft;
std::string speedDraft;
int rounds=60;
enum class Page { Home, Eggs, Guns, Peds, Animals, Vehicles, Props, Model, Owned, Entity, Player, SwitchHero, Locations, Climate, Favorites, Recent, Reputation, EventIndex, EventType, EventDetail, EventFamily, Highlights, HighlightTheme, Highlight, Features, FeatureChoices, Fitness, FitnessCharacter, FitnessChoices, PhysiqueChoices, ModelTools, BuckMe, MissionBranches, Profile, ProfileChoices, Relationship, RelationshipChoices, QuickTravel, QuickTravelGroup, MissionSelect, MissionStages, ConfirmStage, MissionList, MissionFamily, MissionEntry, WorldSpeed, RiotFactions, ToolSearch, Plugins };
struct View { Page page; int cursor{}; uint64_t key{}; unsigned batch{}; };
std::vector<View> stack{{Page::Home}};
struct Row { std::string label,value; std::function<void()> run; bool search{}, amountInput{}; std::string shortcut; };
std::vector<Row> rows;
std::string title;
std::mutex bridgeMutex;
leonida::Page bridgePage{};
std::optional<leonida::Input> bridgeInput;
std::atomic<uint64_t> bridgeHeartbeat{};
std::atomic<unsigned> bridgeFlags{};
unsigned bridgeOffset{};
uint64_t bridgeUpdated{}, bridgeNavigation{}, bridgeClose{};
bool bridgeEntered{};
leonida::Section bridgeSection{};
uint64_t noticeRevision{};
uint64_t parseHex(const std::string& s) {
    auto p=s.data(),end=p+s.size(); if(s.starts_with("0x")) p+=2;
    uint64_t n{}; auto [last,err]=std::from_chars(p,end,n,16);
    return err==std::errc{} && last==end?n:0;
}
std::string hex(uint64_t id) { char b[24]; snprintf(b,sizeof(b),"0x%016llX",id); return b; }
std::string lower(std::string s) { for(char& c:s) if(c>='A' && c<='Z') c+=32; return s; }
const Model* lookup(uint64_t key) {
    auto it=std::find_if(models.begin(),models.end(),[&](auto& m){return m.key==key;}); return it==models.end()?nullptr:&*it;
}
void status(const std::string& s) { message=s;++noticeRevision;if(host) host->log(VICTORY_MOD_LOG_INFO,s.c_str()); }
void loadCatalog() {
    std::ifstream file(dir/"models.tsv"); std::string line;
    std::map<std::string,Action> kinds{{"ped",Action::Ped},{"animal",Action::Animal},{"vehicle",Action::Vehicle},{"object",Action::Object}};
    std::vector<Model> entries;
    while(std::getline(file,line)) {
        if(line.empty()||line.front()=='#')continue;
        if(line.back()=='\r')line.pop_back();
        std::istringstream in(line); std::string kind,id,name,label;
        if(!std::getline(in,kind,'\t')||!std::getline(in,id,'\t')||!std::getline(in,name,'\t'))continue;
        std::string evidence;
        std::getline(in,label,'\t');std::getline(in,evidence);auto key=parseHex(id);
        if(!key||!kinds.contains(kind)||name.empty())continue;
        entries.push_back({kinds[kind],key,name,label.empty()?name:label,lower(name+" "+label+" "+id),evidence=="verified"});
    }
    if(!entries.empty()){
        std::stable_partition(entries.begin(),entries.end(),[](const Model& m){return m.verified;});
        models.swap(entries);
    }
}
fs::path profileDir() {
    wchar_t path[32768]{};
    const DWORD n=GetEnvironmentVariableW(L"VODKA_TRAINER_DIR",path,32768);
    return n && n<32768 && fs::path(path).is_absolute()?fs::path(path):dir;
}
void loadSettings() {
    heroShortcutEnabled=false;
    std::ifstream f(profileDir()/"trainer-user.txt"); std::string line;
    while(std::getline(f,line)) {
        if(line.size()<3)continue;
        std::string v=line.substr(2); auto id=parseHex(v);
        if(line[0]=='F'&&id) favorites.push_back(id);
        if(line[0]=='R' || line[0]=='U'){
            if(line[0]=='R'){if(!id)continue;v=hex(id);}
            else if(v.empty() || v.size()>96 || v.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_")!=std::string::npos)continue;
            if(recent.size()<recentLimit && std::find(recent.begin(),recent.end(),v)==recent.end())
                recent.push_back(v);
        }
        if(line[0]=='T' && pinned.size()<pinLimit && !v.empty() && v.size()<=96 &&
           v.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_")==std::string::npos &&
           std::find(pinned.begin(),pinned.end(),v)==pinned.end())pinned.push_back(v);
        if(line[0]=='Q') query=v;
        if(line=="H hero-switch")heroShortcutEnabled=true;
        if(line[0]=='M'){std::istringstream in(v);int kind{};std::string id;if(in>>kind>>id && kind>=0 && kind<=3 && parseHex(id))observed[parseHex(id)]=static_cast<Action>(kind);}
        if(line[0]=='P') { victory_vec3 p{}; std::istringstream in(v); if(in>>p.x>>p.y>>p.z && bookmarks.size()<32)bookmarks.push_back(p); }
    }
}
void save() {
    auto path=profileDir()/"trainer-user.txt",temp=profileDir()/"trainer-user.tmp";
    std::ofstream f(temp); if(!f) { status("当前目录无法保存设置。"); return; }
    for(const auto& id:pinned)f<<"T "<<id<<'\n';
    for(auto k:favorites) f<<"F "<<hex(k)<<'\n';
    for(const auto& id:recent)f<<(id.starts_with("0x")?"R ":"U ")<<id<<'\n';
    for(auto [k,kind]:observed) f<<"M "<<int(kind)<<' '<<hex(k)<<'\n';
    if(heroShortcutEnabled)f<<"H hero-switch\n";
    f<<"Q "<<query<<'\n';
    f.precision(9); for(auto p:bookmarks) f<<"P "<<p.x<<' '<<p.y<<' '<<p.z<<'\n';
    f.close(); if(!f || !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) status("设置写入失败。");
}
void (__cdecl *drawStory)(const void*,float,float){};
void connect() {
    if(readWorld)return;
    HMODULE mod=GetModuleHandleW(L"TrainerWorld.asi"); if(!mod)return;
    submit=reinterpret_cast<Submit>(GetProcAddress(mod,"trainer_submit"));
    focus=reinterpret_cast<Focus>(GetProcAddress(mod,"trainer_focus"));
    readWorld=reinterpret_cast<Read>(GetProcAddress(mod,"trainer_read_v1"));
    drawStory=reinterpret_cast<decltype(drawStory)>(GetProcAddress(mod,"trainer_draw_story_v1"));
    requestHeroWheel=reinterpret_cast<HeroWheelRequest>(GetProcAddress(mod,"trainer_request_hero_wheel"));
    if(heroShortcutEnabled && (!requestHeroWheel || !requestHeroWheel(1)))
        status("当前修改器组件不支持原生主角切换，请同步更新。");
    // Keep the original export name for compatibility with existing world modules.
    bindTitleImage=reinterpret_cast<BindTitleImage>(GetProcAddress(mod,"trainer_bind_fitness"));
    titleImageBound=false;
}
bool dispatch(Request r) {
    if(!submit||(!world.ready && !checkpointAction(r.action) && !(r.action==Action::MapReveal && !r.value))) { status("故事世界未就绪，请先进入可操控角色的存档。"); return false; }
    // Darner and VIctory map the game as a DLL. Publish its address before the
    // first command, retrying on later submissions if the host isn't ready yet.
    if(!titleImageBound && bindTitleImage && host && host->title_base){
        if(const auto image=host->title_base()){
            bindTitleImage(image);
            titleImageBound=true;
        }
    }
    if(!submit(&r)) { status("上一操作仍在进行。"); return false; }
    status("请求已提交，等待游戏回读。");return true;
}
void remember(std::string id,bool settingsChanged=false) {
    if(id.empty())return;
    if(!recent.empty() && recent.front()==id){if(settingsChanged)save();return;}
    std::erase(recent,id);
    recent.insert(recent.begin(),std::move(id));
    if(recent.size()>recentLimit)recent.resize(recentLimit);
    if(stack.back().page==Page::Recent){stack.back().cursor=0;bridgeOffset=0;}
    save();
}
void remember(uint64_t key){if(key)remember(hex(key));}
void add(std::string label,std::function<void()> fn={},std::string val={}) { rows.push_back({std::move(label),std::move(val),std::move(fn)}); }
// Normal pages and Recent share the same row factory and live readback.
// Only a successful call or accepted world request promotes a shortcut.
void option(std::string id,std::string label,std::function<bool()> run,std::string value={}){
    add(std::move(label),[id,run=std::move(run)]{if(run())remember(id);},std::move(value));
    rows.back().shortcut=std::move(id);
}
void toggle(std::string id,std::string label,Action action,bool active,bool ready=true){
    option(std::move(id),std::move(label),[=]{return dispatch({action,0,0,0,0,!active});},
           !ready?"未就绪":active?"[✓]":"[ ]");
}
void searchRow(const char* label,std::string value) {
    add(label,[]{editing=true;stack.back().batch=0;}, value.empty()?"全部":std::move(value));
    rows.back().search=true;
}
void go(Page page,uint64_t key=0) { stack.push_back({page,0,key}); editing=false; }
void link(std::string label,Page page,uint64_t key=0) { add(std::move(label),[=]{ go(page,key); },"›"); }
void favorite(uint64_t key){
    bool saved=std::find(favorites.begin(),favorites.end(),key)!=favorites.end();
    add(saved?"移出收藏":"加入收藏",[=]{if(saved)std::erase(favorites,key);else favorites.push_back(key);save();});
}
void cmd(std::string label,Action action,uint64_t key=0,std::string val={}) {
    auto run=[=]{return dispatch({action,key});};
    switch(action){
    case Action::Heal:case Action::Repair:case Action::ClockPause:case Action::Weather:
    case Action::KillStats:case Action::KillClear:case Action::KillLock:case Action::Return:
    case Action::Scan:
        option("cmd."+std::to_string(unsigned(action))+"."+hex(key),std::move(label),run,val);break;
    default:
        add(std::move(label),[=]{
            if(!run())return;
            if(action==Action::MissionBranch)remember("mission.branches");
            if(action==Action::RemoveAll || action==Action::Remove || action==Action::Move ||
               action==Action::Freeze || action==Action::Turn || action==Action::Keep ||
               action==Action::Follow || action==Action::DriverSeat)remember("models.owned");
        },val);break;
    }
}
void refreshFitness(){
    if(!bindTitleImage || !host || !host->title_base){status("需要配套的故事世界模块。");return;}
    dispatch({Action::FitnessRead});
}
std::string fitnessLevel(uint64_t attribute,int level){
    if(attribute==2){
        for(const auto& row:character::fatLabels)if(row.id==level)return row.label;
    }
    return "等级 "+std::to_string(level);
}
std::string physiqueName(int preset){
    for(const auto& row:character::physiqueLabels)if(row.id==preset)return row.label;
    return "体型 #"+std::to_string(preset);
}
std::string ratingName(const character::Rating& rating,unsigned subject){
    std::string label=rating.label[subject<std::size(fitness::characters)?subject:0];
    if(rating.condition && rating.level)label+=" · 警告 "+std::to_string(rating.condition);
    return label;
}
std::string currentRating(unsigned subject){
    if(!world.characterRules.profile.available)return "—";
    for(const auto& rating:character::ratings){
        if(reputation::matches(rating,world.profileLevel[subject],world.profileCondition[subject]))
            return ratingName(rating,subject);
    }
    return "原版等级 "+std::to_string(world.profileLevel[subject]);
}
void attributeLink(const char* label,Page page,uint64_t key=0,std::string current={}){
    add(label,[=]{go(page,key);dispatch({Action::CharacterRead});},current.empty()?"›":std::move(current));
}
void attributeChoice(std::string label,Action action,uint64_t subject,int value,bool current){
    add(std::move(label),[=]{
        if(!dispatch({action,subject,0,0,0,value}))return;
        const auto kind=action==Action::ProfileSelect?"profile.":action==Action::RelationshipSet?"relationship.":
                        action==Action::PhysiqueSet?"physique.":"fitness.";
        remember(kind+hex(subject));
    },current?"当前":"");
}
void weatherPreset(const char* label,uint32_t key){
    option("weather."+hex(key),label,[key]{return dispatch({Action::Weather,key,0,0,0,1});});
}
bool report(victory_game_result r,const char* ok) {
    static const char* reasons[]={"成功","等待游戏更新","尚未发起","当前版本无此能力","尚无当前角色","引擎未就绪","参数无效","游戏接口异常","游戏未确认修改","游戏拒绝请求","请先设置地图导航点","请先下车或等待剧情结束","地点超出地图","角色尚无现金物品","已达上限","地点被占用"};
    status(r==VICTORY_GAME_OK?ok:static_cast<unsigned>(r)<std::size(reasons)?reasons[r]:"未知游戏结果");
    return r==VICTORY_GAME_OK || r==VICTORY_GAME_PENDING;
}
bool hasBuckMe(){
    return game && game->struct_size>=offsetof(victory_game_api,set_buckme)+sizeof(game->set_buckme) &&
           game->add_buckme && game->buckme_result && game->buckme_account && game->set_buckme;
}
enum class BuckMeAction { Add, Maximum, Set };
void changeBuckMe(int64_t amount,BuckMeAction action){
    if(!hasBuckMe() || !world.ready){status("BuckMe 需要配套的故事模式修改器宿主。");return;}
    if(pendingBuckMe){status("上一笔 BuckMe 修改仍在处理。");return;}
    const auto result=action==BuckMeAction::Set?game->set_buckme(amount):game->add_buckme(amount,action==BuckMeAction::Maximum);
    if(result==VICTORY_GAME_OK || result==VICTORY_GAME_PENDING)remember("bank.buckme");
    if(result==VICTORY_GAME_PENDING){pendingBuckMe=true;status("余额修改已提交，等待游戏回读。");}
    else report(result,"");
}
bool setBuckMeFromText(std::string_view value){
    int64_t amount{};
    if(!value.empty()){
        const auto end=value.data()+value.size();
        const auto result=std::from_chars(value.data(),end,amount);
        if(value.front()>='0' && value.front()<='9' && result.ec==std::errc{} && result.ptr==end){
            changeBuckMe(amount,BuckMeAction::Set);
            return true;
        }
    }
    status("请输入非负整数金额，例如 2500。");
    return false;
}
void featureCommand(Feature id,int value) {
    if ((id==Feature::Wanted || id==Feature::WantedCap) && value>0 && game && game->wanted_mode()==VICTORY_WANTED_NEVER) {
        status("请先在玩家选项关闭永不通缉。"); return;
    }
    if(dispatch({Action::NativeFeature,static_cast<unsigned>(id),0,0,0,value}))
        remember("feature."+hex(static_cast<unsigned>(id)));
}
std::string multiplierText(float value){
    char text[24];std::snprintf(text,sizeof(text),"%.4g",value);return text;
}
bool setWorldSpeed(std::string_view text){
    float multiplier{};
    const auto end=text.data()+text.size();
    const auto result=std::from_chars(text.data(),end,multiplier,std::chars_format::fixed);
    if(result.ec!=std::errc{} || result.ptr!=end || !std::isfinite(multiplier) ||
       multiplier<traffic::minMultiplier || multiplier>traffic::maxMultiplier){
        status("请输入 1 到 1000 的倍率，例如 2.5。");return false;
    }
    if(!dispatch({Action::WorldTrafficMultiplier,0,multiplier}))return false;
    remember("world.speed");
    return true;
}
void featureGroup(FeatureGroup group) {
    static constexpr const char* titles[]{"玩家能力与通缉","武器套装与射击","当前车辆","移动与同伴","天气与时间扩展","世界选项"};
    title=titles[static_cast<unsigned>(group)];
    if(world.nativeFeatureCount!=featureCount){add("等待配套的故事世界模块");return;}
    if(group==FeatureGroup::World){
        toggle("world.disarm","所有人没有武器（仅 NPC）",Action::WorldDisarm,world.worldDisarmed);
        toggle("world.heavy","NPC 装备重武器（RPG）",Action::WorldHeavyWeapons,world.worldHeavyWeapons);
        add("世界车辆速度倍率",[]{speedDraft=multiplierText(world.trafficMultiplier);go(Page::WorldSpeed);},
            multiplierText(world.trafficMultiplier)+"× ›");
        rows.back().shortcut="world.speed";
        toggle("world.map_reveal","地图全开",Action::MapReveal,world.mapReveal);
        toggle("world.homes","安全屋完好",Action::IntactSafehouses,world.intactSafehouses);
        toggle("world.building_access","任意建筑可进",Action::BuildingAccess,world.buildingAccess);
        toggle("world.anytime_combat","随时可自由活动",Action::AnytimeCombat,world.anytimeCombat);
        if(game && game->struct_size>=offsetof(victory_game_api,jam_guns_counters)+sizeof(game->jam_guns_counters)
           && game->set_jam_guns && game->jam_guns){
            option("world.jam","NPC 枪械卡壳",[]{
                return report(game->set_jam_guns(!game->jam_guns()),"NPC 枪械卡壳设置已更新。");
            },game->jam_guns()?"[✓]":"[ ]");
        }
        toggle("world.riot","所有人暴动",Action::WorldRiot,world.worldRiot);
        add("　暴动阵营",[]{go(Page::RiotFactions);},
            world.riotFriendlyFaction?"包含友方阵营 ›":"不包含友方阵营 ›");
        rows.back().shortcut="world.factions";
    }
    for(const auto& row:featureRows) {
        if(row.group!=group)continue;
        auto id=row.id;
        if(mergedMenu) {
            switch(id) {
            case Feature::Vitals: case Feature::Wanted: case Feature::PoliceIgnore: case Feature::EveryoneIgnore:
            case Feature::Stamina: case Feature::Run: case Feature::Loadout: case Feature::ExplosiveShots: case Feature::OneShot:
            case Feature::AutoRepair: case Feature::Tyres: case Feature::Boost: case Feature::Stop: case Feature::Upright:
            case Feature::Power: case Feature::CarProtection: case Feature::BringPartner: case Feature::Hour:
            case Feature::Speed: case Feature::HoldWeather: case Feature::Rain: case Feature::Wind:
            case Feature::Traffic: case Feature::PedDensity: case Feature::NoCops: case Feature::Flee: case Feature::Gravity:
            case Feature::ClearArea: case Feature::Coords: case Feature::Speedometer: case Feature::Movement:
            case Feature::PlayerInvisible: case Feature::NoRagdoll:
                continue;
            default: break;
            }
        }
        auto value=world.setting(id);
        if(row.mode==FeatureMode::Action)add(row.label,[id]{featureCommand(id,0);});
        else if(row.mode==FeatureMode::Toggle)add(row.label,[id,value]{featureCommand(id,!value);},value?"开":"关");
        else {
            std::string hint="›";
            if(row.mode==FeatureMode::Setting)
                for(auto choice:row.choices)if(choice.value==value)hint=choice.label;
            add(row.label,[id]{go(Page::FeatureChoices,static_cast<unsigned>(id));},hint);
        }
        rows.back().shortcut="feature."+hex(static_cast<unsigned>(id));
    }
}
bool applyGod() {
    if(!game || !game->god_mode || !game->set_god_mode)return false;
    const bool wanted=manualGod||formGod;
    if((game->god_mode()!=0)!=wanted && game->set_god_mode(wanted)!=VICTORY_GAME_OK)return false;
    if(shareGod)shareGod(manualGod?1:0);
    return true;
}
void weapon(uint32_t type) {
    if(pendingGun) { status("上一把武器正在发放。"); return; }
    auto r=game->give_weapon(type,rounds);
    if(r==VICTORY_GAME_OK || r==VICTORY_GAME_PENDING)remember("item."+hex(type));
    if(r==VICTORY_GAME_PENDING) { pendingGun=type; status("正在发放指定武器…"); }
    else report(r,"武器已发放。");
}
struct WeaponLabel { uint32_t hash; const char* name; const char* aliases; };
const WeaponLabel* weaponLabel(uint32_t key){
    static const std::map<uint32_t,const WeaponLabel*> names=[]{
        static constexpr WeaponLabel labels[]{
#include "community_weapons.inc"
        };
        std::map<uint32_t,const WeaponLabel*> result;
        for(const auto& item:labels)result.emplace(item.hash,&item);
        return result;
    }();
    const auto it=names.find(key);
    return it==names.end()?nullptr:it->second;
}
void modelFilter(){
    option("models.verified","只看本机实测",[]{verifiedOnly=!verifiedOnly;stack.back().batch=0;return true;},verifiedOnly?"开":"关");
}
void category(Action kind) {
    int total=0,passed=0;
    for(const auto& m:models)if(m.kind==kind){++total;if(m.verified)++passed;}
    title+="   "+std::to_string(total)+" 项 · "+std::to_string(passed)+" 项实测";
    searchRow("搜索模型",query);
    cmd("收录附近 100 米的模型",Action::Scan);
    modelFilter();
    auto search=lower(query);
    constexpr unsigned limit=60;
    auto& view=stack.back();
    unsigned matches=0;
    for(const auto& m:models){
        if(m.kind!=kind || (verifiedOnly&&!m.verified) || (!search.empty() && m.search.find(search)==std::string::npos))continue;
        if(matches++/limit!=view.batch)continue;
        add(m.label,[id=m.key]{go(Page::Model,id);},m.verified?"已实测 ›":"›");
    }
    if(view.batch && view.batch*limit>=matches){view.batch=0;rows.clear();category(kind);return;}
    if(matches>limit){
        auto page=std::to_string(view.batch+1)+" / "+std::to_string((matches+limit-1)/limit);
        if(view.batch)add("上一页",[]{--stack.back().batch;stack.back().cursor=0;},page);
        if(matches>(view.batch+1)*limit)add("下一页",[]{++stack.back().batch;stack.back().cursor=0;},page);
    }
    if(rows.size()==3)add(models.empty()?"未找到 models.tsv":"没有匹配的模型");
}
void mergeObserved(){
    for(auto [key,kind]:observed)if(!lookup(key)){
        auto id=hex(key);models.push_back({kind,key,id,"现场模型 "+id,lower(id)});
    }
}
std::string eventGuid(const Discovery& d){
    char text[40];
    snprintf(text,sizeof(text),"%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
             uint32_t(d.guidLo),uint32_t(d.guidLo>>32)&65535,uint32_t(d.guidLo>>48),
             uint32_t(d.guidHi)&255,uint32_t(d.guidHi>>8)&255,uint32_t(d.guidHi>>16)&255,
             uint32_t(d.guidHi>>24)&255,uint32_t(d.guidHi>>32)&255,uint32_t(d.guidHi>>40)&255,
             uint32_t(d.guidHi>>48)&255,uint32_t(d.guidHi>>56));
    return text;
}
struct EventIndex {
    std::map<uint32_t,std::vector<unsigned>> types,families;
    std::vector<std::string> labels,search;
    std::map<int,unsigned> shortcuts;
    EventHighlights highlights;
    EventIndex():highlights(readHighlights(dir/"event_highlights.tsv")){
        for(unsigned i=0;i<std::size(catalogEvents);++i){
            const auto& e=catalogEvents[i];const auto& d=e.record;
            const int id=eventCommand(e);
            types[e.type].push_back(i);families[e.family].push_back(i);
            std::string label=d.label;
            if(id==1)label="罪恶都市穿越 · Malibu";
            else if(id==2)label="闹鬼酒店 · Marbelle";
            else if(id==3)label="沼泽女巫 · 西村初遇";
            else if(const auto* n=storyNode(id))label=n->label;
            else if(id>=100 && id<100+int(std::size(discoveries)) && *discoveries[id-100].label)label=discoveries[id-100].label;
            if(id<catalogBase)shortcuts[id]=i;
            labels.push_back(label);
            char ids[112];snprintf(ids,sizeof(ids),"%08X %08X %08X %08X %016llX %016llX",d.name,d.program,d.entry,e.type,d.guidLo,d.guidHi);
            search.push_back(lower(label+" "+d.label+" "+e.familyName+" "+e.typeName+" "+ids+" "+eventGuid(d)));
        }
        for(const auto& t:highlights.topics)for(const auto& route:t.routes){
            search[route.event]+=" "+lower(t.title+" "+route.label+" "+t.theme+" "+t.description);
        }
    }
};
const EventIndex& events(){static const EventIndex index;return index;}
void eventLink(unsigned i){
    const auto& d=catalogEvents[i].record;
    char key[16];snprintf(key,sizeof(key),"%08X",d.name);
    add(events().labels[i],[i]{go(Page::EventDetail,i);},key);
}
void eventShortcut(int id){
    const auto it=events().shortcuts.find(id);
    if(it!=events().shortcuts.end())eventLink(it->second);
}
std::string& searchInput(){
    switch(stack.back().page){
    case Page::ToolSearch:return toolQuery;
    case Page::Guns:return gunQuery;
    case Page::EventIndex:return eventQuery;
    case Page::WorldSpeed:return speedDraft;
    case Page::QuickTravelGroup:return quickQuery;
    case Page::MissionList:return missionQuery;
    default:return query;
    }
}
void quickGroupLink(QuickGroup group){
    add(quickGroupTitles[static_cast<unsigned>(group)],[group]{
        quickQuery.clear();go(Page::QuickTravelGroup,static_cast<unsigned>(group));
    },"›");
}
const QuickTravelCatalog& places(){
    static const QuickTravelCatalog catalog(events().highlights);
    return catalog;
}
std::string placeId(const QuickPlace& p){
    // Resolve against the live catalogue, never read arbitrary coordinates from settings.
    uint64_t key=14695981039346656037ull;
    for(unsigned char c:p.label)key=(key^c)*1099511628211ull;
    for(float v:{p.x,p.y,p.z}){uint32_t bits{};std::memcpy(&bits,&v,4);key=(key^bits)*1099511628211ull;}
    return "place."+hex(key^uint64_t(p.target));
}
void placeRow(const QuickPlace* place){
    add(place->label,[place]{
        if(dispatch({Action::GoTo,0,place->x,place->y,place->z,static_cast<int>(place->target)})){
            remember(placeId(*place));
            if(mergedMenu)++bridgeClose;
            open=false;if(focus)focus(0);
        }
    },place->source);
    rows.back().shortcut=placeId(*place);
}
void quickTravelPage(QuickGroup group){
    title=quickGroupTitles[static_cast<unsigned>(group)];
    if(group==QuickGroup::Story){
        for(const auto item:{QuickGroup::Landmarks,QuickGroup::MainStory,QuickGroup::OtherStory,QuickGroup::StoryHubs})
            quickGroupLink(item);
        return;
    }
    if(group==QuickGroup::Easter){
        quickGroupLink(QuickGroup::EasterHighlights);
        quickGroupLink(QuickGroup::EasterOriginal);
        return;
    }
    const auto& catalog=places();
    if(group!=QuickGroup::Safehouses)searchRow("搜索地点、原版名称或哈希",quickQuery);
    const auto term=lower(quickQuery);
    if(group==QuickGroup::All && term.empty())return;
    std::vector<const QuickPlace*> matches;
    const auto collect=[&](QuickGroup kind){
        for(const auto& place:catalog.at(kind)){
            if(term.empty() || lower(place.label).find(term)!=std::string::npos || lower(place.aliases).find(term)!=std::string::npos)
                matches.push_back(&place);
        }
    };
    if(group==QuickGroup::All){
        for(const auto kind:{QuickGroup::Safehouses,QuickGroup::Landmarks,QuickGroup::EasterHighlights,
                            QuickGroup::MainStory,QuickGroup::OtherStory,QuickGroup::StoryHubs,QuickGroup::EasterOriginal,QuickGroup::Community})collect(kind);
    }else collect(group);
    if(matches.empty()){add("没有匹配的地点");return;}
    constexpr unsigned perPage=40;
    const auto pages=static_cast<unsigned>((matches.size()+perPage-1)/perPage);
    auto& batch=stack.back().batch;
    batch=std::min(batch,pages-1);
    const auto end=std::min(matches.size(),std::size_t(batch+1)*perPage);
    for(size_t i=std::size_t(batch)*perPage;i<end;++i)placeRow(matches[i]);
    if(batch)add("上一页",[]{--stack.back().batch;stack.back().cursor=0;},std::to_string(batch)+" / "+std::to_string(pages));
    if(batch+1<pages)add("下一页",[]{++stack.back().batch;stack.back().cursor=0;},std::to_string(batch+2)+" / "+std::to_string(pages));
}
void startSelected(unsigned i,uint64_t stage=0){
    const auto id=eventCommand(catalogEvents[i]);
    if(dispatch({naturalEvents?Action::NaturalEvent:Action::Event,stage,0,0,0,catalogBase+int(i)})){
        if(id==1 || id==2)remember(id);
        else remember("event."+eventGuid(catalogEvents[i].record));
        if(mergedMenu)++bridgeClose;
        open=false;if(focus)focus(0);
    }
}
void eventCondition(){
    option("eventMode","完全符合原版条件",[]{naturalEvents=!naturalEvents;return true;},naturalEvents?"[✓]":"[ ]");
}
void modeRows(unsigned i){
    const bool changing=world.event && world.event!=eventCommand(catalogEvents[i]);
    add("开始触发",[i]{startSelected(i);},world.switchingEvent?"替换待启动彩蛋":
        changing?"自动退出当前彩蛋":naturalEvents?"到场等待原版判定":"默认解除触发限制");
    eventCondition();
}
void describe(const FeaturedTopic& topic){
    // Reserve room for wide CJK glyphs in the 424 px text column.
    std::string line;
    int width=0;
    for(unsigned char ch:topic.description){
        if(ch=='/'){if(!line.empty())add(line);line.clear();width=0;continue;}
        if((ch&0xc0)!=0x80){
            const int advance=ch<128?1:2;
            if(width+advance>42){add(line);line.clear();width=0;}
            width+=advance;
        }
        line+=char(ch);
    }
    if(!line.empty())add(line);
}
void eventDetail(unsigned i,const FeaturedTopic* featured=nullptr){
    if(i>=std::size(catalogEvents))return;
    const auto& e=catalogEvents[i];const auto& d=e.record;
    const int id=eventCommand(e);
    title=events().labels[i];
    modeRows(i);
    if(featured){title=featured->title;describe(*featured);}
    else if(stack.size()>1 && stack[stack.size()-2].page==Page::Highlight){
        const auto& topic=events().highlights.topics.at(stack[stack.size()-2].key);
        for(const auto& route:topic.routes)if(route.event==i){title=route.label;break;}
    }
    for(unsigned j=0;j<e.stageCount;++j){
        const auto& stage=catalogStages[e.stageStart+j];
        const auto* phase=storyPhase(d.program,stage.key);
        std::string label=phase?phase->label:stage.name;
        add(label,[i,key=stage.key]{startSelected(i,key);},"阶段 "+std::to_string(j+1)+" ›");
    }
    for(unsigned j=0;j<e.edgeCount;++j){
        const auto& edge=catalogEdges[e.edgeStart+j];
        const auto target=edge.target;
        add(std::string(edge.portName)+" → "+events().labels[target],[target]{go(Page::EventDetail,target);},"原版流程后继 ›");
    }
    if(events().families.at(e.family).size()>1)link(std::string("同组内容 · ")+e.familyName,Page::EventFamily,e.family);
    if(world.switchingEvent)cmd("取消彩蛋切换",Action::CancelEvent);
    else if(world.event)cmd(world.event==id?"结束本次事件并返回":"结束当前运行的事件并返回",Action::CancelEvent);
    if(id==1){add("预览 Malibu 俱乐部场地",[]{if(dispatch({Action::VisitInterior,0,1300.72f,1596.41f,300.25f}))remember(viceFavorite);});favorite(viceFavorite);}
    if(id==2){if(world.event==2 && world.phase==5)cmd("沿楼梯步行到街口",Action::WalkOut);favorite(ghostFavorite);}
    char line[152];
    snprintf(line,sizeof(line),"%s · NamedKey %08X",e.typeName,d.name);add(line);
    add(eventGuid(d));
    if(d.program){snprintf(line,sizeof(line),"程序 %08X · 导出 %08X",d.program,d.entry);add(line);}
    if(d.x || d.y || d.z){snprintf(line,sizeof(line),"原版地点 %.1f, %.1f, %.1f",d.x,d.y,d.z);add(line);}
    else add("原版地点由当前剧情提供");
    if(d.startHour>=0){snprintf(line,sizeof(line),"原版时段 %02d:00–%02d:00",d.startHour,d.endHour);add(line);}
}
void eventList(const std::vector<unsigned>& matches){
    auto& v=stack.back();
    constexpr unsigned size=40;
    if(matches.empty()){add("没有匹配的原版记录");return;}
    v.batch=(std::min)(v.batch,unsigned(matches.size()-1)/size);
    for(unsigned j=v.batch*size;j<matches.size() && j<(v.batch+1)*size;++j)eventLink(matches[j]);
    if(v.batch)add("上一页",[]{auto& v=stack.back();--v.batch;v.cursor=0;});
    if((v.batch+1)*size<matches.size())add("下一页",[]{auto& v=stack.back();++v.batch;v.cursor=0;});
}
struct MissionGroup {
    mission::Kind kind;
    std::string label,search;
    std::vector<unsigned> entries;
};
std::string missionTitle(unsigned index){
    const auto& event=catalogEvents[index];
    if(const auto* binding=mission::launchBinding(event))return binding->title;
    if(const auto* meta=mission::entryData(event);meta && *meta->label)return meta->label;
    return events().labels[index];
}
const std::vector<MissionGroup>& missionGroups(){
    static const auto groups=[] {
        std::vector<MissionGroup> result;
        std::map<std::pair<mission::Kind,std::string>,size_t> index;
        for(unsigned i=0;i<std::size(catalogEvents);++i){
            const auto& event=catalogEvents[i];
            if(!mission::selectable(event))continue;
            const auto kind=mission::kindOf(event);
            const auto* binding=mission::launchBinding(event);
            const auto* meta=mission::entryData(event);
            const std::string group=binding?binding->title:meta && *meta->label?meta->label:event.familyName;
            const auto [it,inserted]=index.try_emplace({kind,group},result.size());
            if(inserted)result.push_back({kind,group});
            auto& row=result[it->second];
            row.entries.push_back(i);
            row.search+=" "+events().search[i];
            if(meta)row.search+=" "+lower(meta->label);
            if(binding){
                row.search+=" "+lower(std::string(binding->title)+" "+binding->option);
                for(const auto& route:mission::routes)
                    if(route.program==binding->program)row.search+=" "+lower(route.label);
            }
        }
        for(auto& group:result){
            std::stable_sort(group.entries.begin(),group.entries.end(),[](unsigned a,unsigned b){
                const auto canonical=[](const CatalogEvent& e){return e.record.name==e.family;};
                const auto& left=catalogEvents[a];const auto& right=catalogEvents[b];
                if(canonical(left)!=canonical(right))return canonical(left);
                return std::string_view(left.record.label)<right.record.label;
            });
            if(group.entries.size()==1)group.label=missionTitle(group.entries.front());
            group.search+=" "+lower(group.label);
        }
        std::stable_sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.label<b.label;});
        return result;
    }();
    return groups;
}
void launchSelectedMission(unsigned index,uint64_t selection=0){
    if(dispatch({Action::MissionLaunch,selection,0,0,0,catalogBase+int(index)})){
        remember("mission."+eventGuid(catalogEvents[index].record));
        if(mergedMenu)++bridgeClose;
        open=false;if(focus)focus(0);
    }
}
void missionEntry(unsigned index){
    const auto& event=catalogEvents[index];
    const auto* binding=mission::launchBinding(event);
    title=missionTitle(index);
    add("开始任务",[index]{launchSelectedMission(index);},binding?binding->option:"原版默认入口");
    if(binding){
        for(const auto& route:mission::routes){
            if(route.program!=binding->program)continue;
            const auto choice=mission::routeSelection|route.stage;
            add(route.label,[index,choice]{launchSelectedMission(index,choice);},"启动任务并按此路线推进");
        }
    }
    for(unsigned j=0;j<event.stageCount;++j){
        const auto& stage=catalogStages[event.stageStart+j];
        const auto* phase=storyPhase(event.record.program,stage.key);
        add(phase?phase->label:stage.name,[index,key=stage.key]{launchSelectedMission(index,key);},"原版章节 · "+std::to_string(j+1));
    }
    for(const auto& choice:mission::choices(event)){
        add(std::string(choice.portName)+" → "+missionTitle(choice.target),
            [target=choice.target]{launchSelectedMission(target);},catalogEvents[choice.target].record.label);
    }
    if(world.launchingMission)cmd("停止等待任务载入",Action::MissionStopRequest);
    add(eventGuid(event.record),{},event.typeName);
}
void missionList(uint64_t kind){
    const auto& groups=missionGroups();
    const bool all=kind>static_cast<unsigned>(mission::Kind::Other);
    title=all?"全部任务":mission::kindName(static_cast<mission::Kind>(kind));
    searchRow("搜索任务、原版标识或路线",missionQuery);
    const auto term=lower(missionQuery);
    std::vector<unsigned> matches;
    for(unsigned i=0;i<groups.size();++i){
        if((all || static_cast<unsigned>(groups[i].kind)==kind) && groups[i].search.find(term)!=std::string::npos)
            matches.push_back(i);
    }
    if(matches.empty()){add("没有匹配的任务");return;}
    constexpr unsigned limit=38;
    auto& view=stack.back();
    view.batch=std::min(view.batch,unsigned(matches.size()-1)/limit);
    for(unsigned i=view.batch*limit;i<matches.size() && i<(view.batch+1)*limit;++i){
        const auto& group=groups[matches[i]];
        if(group.entries.size()==1)link(group.label,Page::MissionEntry,group.entries.front());
        else link(group.label,Page::MissionFamily,matches[i]);
    }
    if(view.batch)add("上一页",[]{--stack.back().batch;stack.back().cursor=0;});
    if((view.batch+1)*limit<matches.size())add("下一页",[]{++stack.back().batch;stack.back().cursor=0;});
}
void copySource(const std::string& url){
    const std::wstring wide(url.begin(),url.end());
    const size_t bytes=(wide.size()+1)*sizeof(wchar_t);
    const auto block=GlobalAlloc(GMEM_MOVEABLE,bytes);
    void* memory=block?GlobalLock(block):nullptr;
    if(!memory){if(block)GlobalFree(block);status("无法复制资料链接。");return;}
    std::memcpy(memory,wide.c_str(),bytes);GlobalUnlock(block);
    bool copied=false;
    const auto window=GetForegroundWindow();
    if(window && OpenClipboard(window)){
        copied=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,block);
        CloseClipboard();
    }
    if(!copied)GlobalFree(block);
    status(copied?"已复制资料链接。":"剪贴板正被占用。");
}
void topicLink(unsigned i){
    const auto& topic=events().highlights.topics[i];
    const auto count=topic.routes.size();
    add(topic.title,[i]{go(Page::Highlight,i);},count?std::to_string(count)+" 个入口":"现场线索");
}
void startOpening(const FeaturedTopic& t){
    if(!t.openingCount)return;
    unsigned selected=t.routes.front().event;
    victory_vec3 player{};
    if(t.openingCount>1 && game && game->player_position && game->player_position(&player)==VICTORY_GAME_OK){
        double best=HUGE_VAL;
        for(size_t j=0;j<t.openingCount;++j){
            const auto& d=catalogEvents[t.routes[j].event].record;
            if(!(d.x || d.y || d.z))continue;
            const auto distance=std::hypot(double(d.x)-player.x,double(d.y)-player.y,double(d.z)-player.z);
            if(distance<best){best=distance;selected=t.routes[j].event;}
        }
    }
    startSelected(selected);
}
void highlightDetail(unsigned i){
    const auto& book=events().highlights;
    if(i>=book.topics.size())return;
    const auto& topic=book.topics[i];
    // A single match uses the identical start / conditions / native stage UI.
    if(topic.routes.size()==1)eventDetail(topic.routes.front().event,&topic);
    else{
        title=topic.title;
        if(topic.routes.empty())add("原版启动入口待定位");
        else{
            add("开始触发",[i]{startOpening(events().highlights.topics[i]);},world.switchingEvent?"替换待启动彩蛋":
                world.event?"自动退出当前彩蛋":topic.openingCount>1?"就近选择开场":"原版开场");
            eventCondition();
        }
        describe(topic);
    }
    if(topic.routes.size()>1)for(const auto& r:topic.routes){
        const auto& d=catalogEvents[r.event].record;
        char site[40];
        if(d.x || d.y || d.z)snprintf(site,sizeof(site),"%.0f, %.0f",d.x,d.y);
        else snprintf(site,sizeof(site),"%08X",d.name);
        add(r.label,[id=r.event]{go(Page::EventDetail,id);},site);
    }
    for(const auto& r:topic.places){
        const auto& d=catalogEvents[r.event].record;
        option("site."+eventGuid(d),r.label,[p=&d]{return dispatch({Action::EventSite,0,p->x,p->y,p->z});});
    }
    const auto source=book.sources.find(topic.source);
    if(source!=book.sources.end()){
        add(source->second.first,[url=source->second.second]{copySource(url);},"复制链接");
    }
}
void recentPage();
void shortcutRows(const std::vector<std::string>& ids);
void toolSearch();
bool pinnable(const std::string& id){
    return id.starts_with("feature.") || id.starts_with("cmd.") || id.starts_with("world.") ||
        id.starts_with("player.") || id.starts_with("item.") || id.starts_with("weather.") ||
        id.starts_with("travel.") || id.starts_with("clock.") || id.starts_with("place.");
}
void togglePin(std::string id){
    if(std::erase(pinned,id))status("已从我的收藏移除。");
    else if(pinned.size()>=pinLimit){status("功能收藏已满，请先移除一项。");return;}
    else {pinned.push_back(id);status("已加入我的收藏。");}
    save();
}
std::string stageId(uint32_t id){
    char text[12];snprintf(text,sizeof text,"0x%08X",id);return text;
}
void readCheckpoints(){
    const auto a=world.activeMission;
    if(a.program && a.owner && !world.checkpointPending)
        dispatch({Action::CheckpointsRead,uint64_t(a.program)<<32,0,0,0,int(a.owner)});
}
void missionStages(View view){
    const auto a=world.activeMission;
    const auto& list=world.checkpoints;
    const bool confirm=view.page==Page::ConfirmStage;
    title=confirm?"确认跳转":"当前任务阶段";
    if(!a.program || !a.owner){add("未检测到正在执行的剧情任务");return;}
    if(world.checkpointPending){add("正在等待原版任务脚本…");return;}
    const auto target=uint32_t(view.key);
    if(confirm && (!list.matches(a) || uint32_t(view.key>>32)!=a.program || view.batch!=a.owner || !list.contains(target))){
        add("任务或检查点已变化，请返回重新读取");return;
    }
    const char* name="当前任务";
    for(const auto& entry:mission::entryMetadata)if(entry.program==a.program){name=entry.label;break;}
    if(!confirm){
        add(name,readCheckpoints,"重新读取");
        if(!list.matches(a)){add("选择上方任务可重新读取检查点");return;}
        if(!list.count){add("原版未提供可跳转的检查点");return;}
        if(!list.contains(a.stage))add("当前节点",{},stageId(a.stage));
    }
    for(uint32_t i=0;i<list.count;++i){
        const auto id=list.ids[i];
        if(confirm && target!=id)continue;
        const uint64_t key=(uint64_t(a.program)<<32)|id;
        std::string label="检查点 "+std::to_string(i+1);
        if(auto* phase=storyPhase(a.program,id))label+=" · "+std::string(phase->label);
        if(id==a.stage)label+="（当前）";
        if(!confirm){
            add(label,[key,owner=a.owner]{go(Page::ConfirmStage,key);stack.back().batch=owner;},stageId(id));
            continue;
        }
        add("取消",[]{stack.pop_back();});
        add(id==a.stage?"确认重新加载":"确认无条件跳转",[key,owner=a.owner]{
            if(!dispatch({Action::CheckpointJump,key,0,0,0,int(owner)}))return;
            stack.pop_back();
            if(mergedMenu)++bridgeClose;
            open=false;if(focus)focus(0);
            captureUntil=GetTickCount64()+200;
        });
        add(name,{},stageId(a.program));
        add(label,{},stageId(id));
        add("未保存的进度可能丢失，游戏可能自动存档");
        if(world.armedMissionBranch)add("跳转会取消当前的路线预选");
    }
}
#include "kerosene/f5_runtime.inl"
#include "plugin_preview.inl"
void buildRows(View view) {
    switch(view.page) {
    case Page::Plugins:pluginPreview();break;
    case Page::Home:
        if(mergedMenu){
            title="原版事件与本地功能";
            link("彩蛋或随机事件",Page::Eggs);
            link("任务选择",Page::MissionSelect);
            link("插件预览",Page::Plugins);
            link("犯罪档案与击杀",Page::Reputation);
            link("玩家选项",Page::Player);
            link("原车与乘客传送",Page::Locations);
            link("模型预览与道具摆放",Page::ModelTools);
            link("原版时钟扩展",Page::Climate);
            link("原版车辆操作",Page::Features,static_cast<unsigned>(FeatureGroup::Vehicle));
            link("世界选项",Page::Features,static_cast<unsigned>(FeatureGroup::World));
            link("最近使用",Page::Recent);
            break;
        }
        title="主菜单"; link("彩蛋或随机事件",Page::Eggs); link("任务选择",Page::MissionSelect);
        add("社区功能 · Kerosene",community::enter,"›");
        link("插件预览",Page::Plugins);
        link("武器与弹药",Page::Guns); link("召唤人物",Page::Peds); link("生成载具",Page::Vehicles);
        link("动物图鉴",Page::Animals); link("道具摆放",Page::Props); link("本次生成的实体",Page::Owned);
        link("玩家选项",Page::Player);
        link("传送与地点",Page::Locations); link("时间与天气",Page::Climate);
        link("犯罪档案与击杀",Page::Reputation);
        link("搜索功能",Page::ToolSearch);
        link("我的收藏",Page::Favorites); link("最近使用",Page::Recent);
        link("当前车辆",Page::Features,static_cast<unsigned>(FeatureGroup::Vehicle));
        link("世界选项",Page::Features,static_cast<unsigned>(FeatureGroup::World));
        add("重读模型目录",[]{loadCatalog();mergeObserved();status("已重新读取模型目录。");});break;
    case Page::MissionSelect:
        title="任务选择";
        add("当前任务阶段",[]{go(Page::MissionStages);readCheckpoints();},"›");
        link("当前任务分支预选",Page::MissionBranches);
        add("搜索全部任务",[]{missionQuery.clear();go(Page::MissionList,4);},"›");
        for(const auto kind:{mission::Kind::Story,mission::Kind::Character,mission::Kind::Contact,mission::Kind::Other})
            add(mission::kindName(kind),[kind]{missionQuery.clear();go(Page::MissionList,static_cast<unsigned>(kind));},"›");
        if(world.launchingMission)cmd("停止等待任务载入",Action::MissionStopRequest);
        break;
    case Page::MissionStages:case Page::ConfirmStage:missionStages(view);break;
    case Page::MissionList:missionList(view.key);break;
    case Page::MissionFamily:{
        const auto& group=missionGroups().at(view.key);
        title=group.label;
        for(const auto i:group.entries){
            const auto* binding=mission::launchBinding(catalogEvents[i]);
            link(binding?binding->option:events().labels[i],Page::MissionEntry,i);
        }
        break;
    }
    case Page::MissionEntry:missionEntry(unsigned(view.key));break;
    case Page::MissionBranches: {
        title="当前任务分支预选";
        const auto active=world.activeMission;
        if(!world.missionBranchesBound){add("需要配套的故事模式宿主与故事世界模块");break;}
        if(!active.program){add("当前没有检测到正在执行的剧情任务");break;}
        const auto* mission=mission::find(active.program);
        add(mission?mission->label:"当前剧情脚本",{},hex(active.program));
        add("原版当前节点",{},hex(active.stage));
        unsigned number=0;
        for(const auto& route:mission::routes){
            if(route.program!=active.program)continue;
            const auto key=static_cast<uint64_t>(route.program)<<32 | route.stage;
            add(std::to_string(++number)+" · "+route.label,[=]{
                if(dispatch({Action::MissionBranch,key,0,0,0,static_cast<int>(active.owner)}))remember("mission.branches");
            },world.armedMissionBranch==route.stage?"已预选":hex(route.stage));
        }
        if(!number)add("当前任务暂无已定位的分支");
        if(world.armedMissionBranch)cmd("取消预选",Action::MissionBranch);
        break;
    }
    case Page::Eggs:
        title="彩蛋或随机事件";
        if(!events().highlights.topics.empty())link("精选彩蛋与奇遇",Page::Highlights);
        link("浏览与搜索全部原版内容",Page::EventIndex);
        for(const auto& [type,group]:events().types){
            const char* category=nullptr;
            if(type==0x042879F4)category="随机互动 · InteractiveEvent";
            else if(type==0x06031D29)category="原版发现 · Discoverable";
            else if(type==0x9B8F9A35)category="隐藏内容 · Secret";
            else if(type==0x881750F6)category="谜题 · Puzzle";
            if(category)add(category,[type]{go(Page::EventType,type);},std::to_string(group.size()));
        }
        for(int id:{1,2,3,1001,1002,1003,1011,1021,1022,1023,1024})eventShortcut(id);
        if(world.switchingEvent)cmd("取消彩蛋切换",Action::CancelEvent);
        else if(world.event)cmd("结束本次事件并返回",Action::CancelEvent);
        add("召唤双头短吻鳄",[]{constexpr uint64_t key=0x16CE78044EED2B21ull;if(dispatch({Action::Animal,key}))remember(key);},"原生稀有动物");
        cmd("返回出发地点",Action::Return);break;
    case Page::Highlights:{
        title="精选彩蛋与奇遇";
        const auto& book=events().highlights;
        for(unsigned i=0;i<book.themes.size();++i){
            const auto count=std::count_if(book.topics.begin(),book.topics.end(),[&](const auto& t){return t.theme==book.themes[i];});
            add(book.themes[i],[i]{go(Page::HighlightTheme,i);},std::to_string(count)+" 项");
        }
        break;
    }
    case Page::HighlightTheme:{
        const auto& book=events().highlights;
        if(view.key>=book.themes.size())break;
        title=book.themes[view.key];
        for(unsigned i=0;i<book.topics.size();++i)if(book.topics[i].theme==title)topicLink(i);
        break;
    }
    case Page::Highlight:highlightDetail(unsigned(view.key));break;
    case Page::EventIndex:{
        title="原版内容目录";
        searchRow("搜索名称、事件组或哈希",eventQuery);
        if(eventQuery.empty()){
            for(const auto& [type,items]:events().types){
                const auto& e=catalogEvents[items.front()];
                add(e.typeName,[type]{go(Page::EventType,type);},std::to_string(items.size()));
            }
        }else{
            static std::string last;static std::vector<unsigned> filtered;
            if(last!=eventQuery){
                last=eventQuery;filtered.clear();const auto term=lower(last);
                for(unsigned i=0;i<events().search.size();++i)if(events().search[i].find(term)!=std::string::npos)filtered.push_back(i);
            }
            bool hasTopic=false;
            const auto term=lower(eventQuery);
            const auto& topics=events().highlights.topics;
            for(unsigned i=0;i<topics.size();++i)if(lower(topics[i].title).find(term)!=std::string::npos){
                topicLink(i);hasTopic=true;
            }
            if(!filtered.empty() || !hasTopic)eventList(filtered);
        }
        break;
    }
    case Page::EventType: case Page::EventFamily:{
        const bool family=view.page==Page::EventFamily;
        const auto& items=(family?events().families:events().types).at(uint32_t(view.key));
        const auto& sample=catalogEvents[items.front()];
        title=family?sample.familyName:sample.typeName;eventList(items);break;
    }
    case Page::EventDetail:eventDetail(unsigned(view.key));break;
    case Page::Guns:
        title="武器与弹药";
        link("武器套装与射击",Page::Features,static_cast<unsigned>(FeatureGroup::Weapons));
        option("item.rounds","每次发放弹数",[]{rounds=rounds>=120?12:rounds==12?30:rounds==30?60:120;return true;},std::to_string(rounds));
        if(game) {
            option("item.ammo","无限弹药",[]{return report(game->set_unlimited_ammo(!game->unlimited_ammo()),"弹药设置已更新。");},game->unlimited_ammo()?"开":"关");
            auto count=game->weapon_count();
            if(guns.size()!=count){guns.clear();for(uint32_t i=0;i<count;++i){victory_weapon_info w{};if(game->weapon_info(i,&w)==VICTORY_GAME_OK)guns.push_back(w);}}
            const bool history=stack.back().page==Page::Recent || stack.back().page==Page::Favorites;
            if(!history)searchRow("搜索武器、厂商或口径",gunQuery);
            const auto term=history?std::string{}:lower(gunQuery);
            const auto first=rows.size();
            for(auto& w:guns){
                if(history){
                    const auto& ids=stack.back().page==Page::Recent?recent:pinned;
                    const auto id="item."+hex(w.type);
                    if(std::find(ids.begin(),ids.end(),id)==ids.end())continue;
                }
                const auto* detail=weaponLabel(w.type);
                const std::string name=detail?detail->name:w.name;
                if(!term.empty() && lower(name+" "+w.name+" "+hex(w.type)+" "+(detail?detail->aliases:"")).find(term)==std::string::npos)continue;
                add(name,[id=w.type]{weapon(id);});
                rows.back().shortcut="item."+hex(w.type);
            }
            if(!term.empty() && first==rows.size())add("没有匹配的武器");
        }
        if(guns.empty())add("等待故事模式的武器目录"); break;
    case Page::Peds:title="人物模型";category(Action::Ped);break;
    case Page::Animals:title="动物模型";category(Action::Animal);break;
    case Page::Vehicles:title="载具目录";category(Action::Vehicle);break;
    case Page::Props:title="原生道具";category(Action::Object);break;
    case Page::ModelTools:
        title="模型预览与道具摆放";
        link("人物模型预览",Page::Peds);link("动物模型预览",Page::Animals);link("载具模型预览",Page::Vehicles);
        link("原生道具",Page::Props);link("本次生成的实体",Page::Owned);
        link("我的收藏",Page::Favorites);link("最近使用",Page::Recent);
        add("重读模型目录",[]{loadCatalog();mergeObserved();status("已重新读取模型目录。");});break;
    case Page::Model: {
        auto m=lookup(view.key);title=m?m->label:"未知模型";
        if(!m)break;
        const auto key=m->key;
        const auto kind=m->kind;
        if(!mergedMenu || m->kind==Action::Object || observed.contains(m->key))
            add("召唤到面前",[kind,key]{if(dispatch({kind,key}))remember(key);});
        add("现场预览",[kind,key]{if(dispatch({kind,key,0,0,0,1})){remember(key);go(Page::Owned);}},"冻结展示");
        favorite(m->key);
        add(m->verified?"本机故事模式已验证生成与清理":"候选模型 · 生成时由当前游戏核验");
        link("管理已生成的实体",Page::Owned); add(m->name); add(hex(m->key));
        break;
    }
    case Page::ToolSearch:toolSearch();break;
    case Page::Recent:recentPage();break;
    case Page::Favorites:
        if(!pinned.empty())shortcutRows(pinned);
        title="我的收藏";
        for(auto key:favorites){
            if(key==viceFavorite || key==ghostFavorite)eventShortcut(int(key));
            else if(auto m=lookup(key))link(m->label,Page::Model,key);
            else add("移除失效条目 "+hex(key),[key]{std::erase(favorites,key);save();});
        }
        if(rows.empty())add("暂无记录");break;
    case Page::Owned:
        title="本次生成的实体";
        if(world.count) {cmd("撤销上次生成",Action::Remove,world.owned[world.count-1].id);cmd("清理本次全部实体",Action::RemoveAll);}
        for(int i=0;i<world.count;++i){auto& e=world.owned[i];auto m=lookup(e.model);link("#"+std::to_string(e.id)+"  "+(m?m->label:hex(e.model)),Page::Entity,e.id);}
        if(!world.count)add("尚无本菜单生成的实体");break;
    case Page::Entity: {
        title="实体操作";auto e=std::find_if(world.owned,world.owned+world.count,[=](auto& v){return v.id==view.key;});
        if(e==world.owned+world.count){add("实体已失效");break;}
        if(e->width>0 && e->length>0 && e->height>0) {
            char size[96];snprintf(size,sizeof(size),"宽 %.2f  长 %.2f  高 %.2f 米",e->width,e->length,e->height);add(size);
        }
        cmd("移到玩家面前",Action::Move,e->id);cmd("旋转 30°",Action::Turn,e->id);
        if(e->kind==Action::Vehicle)cmd("坐进驾驶位",Action::DriverSeat,e->id);
        if(e->preview){for(int distance:{2,5,9})add("预览距离 "+std::to_string(distance)+" 米",[id=e->id,distance]{if(dispatch({Action::Distance,id,0,0,0,distance}))remember("models.owned");});
            cmd("保留预览实体",Action::Keep,e->id);}
        cmd(e->frozen?"解除冻结":"冻结位置",Action::Freeze,e->id);
        if(e->kind==Action::Ped)cmd(e->following?"解除跟随":"跟随玩家",Action::Follow,e->id);
        cmd("删除实体",Action::Remove,e->id);break;
    }
    case Page::Reputation: {
        title="犯罪档案与击杀";
        cmd("读取当前统计",Action::KillStats);
        const char* labels[]{"总人数","平民","敌对人员","执法人员"};
        for (int i=0;i<4;++i)
            add(labels[i],{},world.statsRead && world.killCounts[i]>=0?std::to_string(world.killCounts[i]):"—");
        cmd("一键清零击杀",Action::KillClear);
        cmd("锁定当前击杀上限",Action::KillLock,0,world.killLock?"开":"关");
        attributeLink("编辑犯罪档案",Page::Profile);
        break;
    }
    case Page::Profile:
        title="犯罪档案";
        for(unsigned subject=0;subject<std::size(fitness::characters);++subject)
            attributeLink(fitness::characters[subject],Page::ProfileChoices,subject,currentRating(subject));
        attributeLink("同时编辑两位主角",Page::ProfileChoices,std::size(fitness::characters));
        cmd("重新读取",Action::CharacterRead);
        break;
    case Page::ProfileChoices: {
        const auto subject=static_cast<unsigned>(view.key);
        const bool both=subject==std::size(fitness::characters);
        title=both?"犯罪档案 · 两位主角":std::string(fitness::characters[subject])+" · 犯罪档案";
        const auto available=world.characterRules.profile.available;
        for(unsigned i=0;i<std::size(character::ratings);++i){
            if(!(available&(1u<<i)))continue;
            const auto& rating=character::ratings[i];
            const auto selected=[&](unsigned c){return reputation::matches(rating,world.profileLevel[c],world.profileCondition[c]);};
            attributeChoice(ratingName(rating,subject),Action::ProfileSelect,subject,i,both?selected(0) && selected(1):selected(subject));
        }
        if(!available)cmd("重新读取原版评级",Action::CharacterRead);
        break;
    }
    case Page::Relationship: {
        title="杰森与露西娅 · 关系";
        const auto& relation=world.characterRules.relationship;
        if(relation.ready){
            add("当前关系分数",{},std::to_string(relation.score));
            if(relation.disabled || relation.locked)add(relation.disabled?"原版关系系统已停用":"原版剧情锁定关系");
            else attributeLink("编辑关系分数",Page::RelationshipChoices,0,
                std::to_string(relation.minimum)+"–"+std::to_string(relation.maximum));
            attributeLink("编辑完整分数范围",Page::RelationshipChoices,1,"0–"+std::to_string(relation.ceiling));
        }
        cmd("重新读取原版关系",Action::CharacterRead);
        break;
    }
    case Page::RelationshipChoices: {
        title="编辑关系分数";
        const auto& relation=world.characterRules.relationship;
        const bool full=view.key!=0;
        if(!relation.ready || (!full && (relation.locked || relation.disabled))){
            cmd("重新读取原版关系",Action::CharacterRead);break;
        }
        const int minimum=full?0:relation.minimum;
        const int maximum=full?relation.ceiling:relation.maximum;
        add("当前关系分数",{},std::to_string(relation.score));
        for(int score=minimum;score<=maximum;++score)
            attributeChoice(std::to_string(score),Action::RelationshipSet,full,score,score==relation.score);
        break;
    }
    case Page::SwitchHero:
        title="无条件切换主角";
        for(const auto id:hero::characters){
            const auto label=std::string("切换到")+hero::name(id);
            if(world.pendingHero){add(label,{},world.pendingHero==id?"正在切换":"请稍候");continue;}
            if(id==world.currentHero){add(label,{},"当前主角");continue;}
            add(label,[id]{
                if(!dispatch({Action::SwitchHero,id}))return;
                if(mergedMenu)++bridgeClose;
                open=false;if(focus)focus(0);
                captureUntil=GetTickCount64()+200;
            },"立即切换");
        }
        add("右方向键 + Q 原生切换解锁",[]{
            if(!requestHeroWheel || !requestHeroWheel(!heroShortcutEnabled)){
                status("当前修改器组件不支持原生主角切换，请同步更新。");
                return;
            }
            heroShortcutEnabled=!heroShortcutEnabled;
            status(heroShortcutEnabled?"按住右方向键，按 Q 后松开方向键。实时过场也可操作。":"已恢复原生切换限制。");
            remember("player.hero_switch",true);
        },heroShortcutEnabled?"[✓]":"[ ]");
        rows.back().shortcut="player.hero_switch";
        break;
    case Page::Player:
        title="玩家选项";
        if(const auto* name=hero::name(world.currentHero))add("当前角色",{},name);
        else if(world.playerModel){auto m=lookup(world.playerModel);add("当前角色",{},m?m->label:hex(world.playerModel));}
        link("无条件切换主角",Page::SwitchHero);
        toggle("player.keys","复制钥匙 · 车辆归属",Action::KeyClone,world.keyClone);
        toggle("player.minigames","小游戏自动成功",Action::MinigameSuccess,world.minigameSuccess,world.minigameSuccessBound);
        toggle("player.fight","格斗王模式",Action::SimplifiedMelee,world.simplifiedMelee);
        add("人物基础属性",[]{go(Page::Fitness);refreshFitness();},"›");
        link("玩家能力与通缉",Page::Features,static_cast<unsigned>(FeatureGroup::Player));
        if(!mergedMenu)link("BuckMe 银行",Page::BuckMe);
        if(!mergedMenu){cmd("恢复生命值",Action::Heal);cmd("修复当前车辆",Action::Repair);}
        if(!game)break;
        if(!mergedMenu){
            option("player.god","玩家无敌",[]{
                manualGod=!manualGod;
                if(!applyGod()){manualGod=!manualGod;status("无敌接口未就绪。");return false;}
                if(manualGod)status(shareGod?"杰森和露西娅共享无敌，切换角色后继续生效。":"当前宿主仅支持单人无敌。");
                else status(formGod?"已关闭双主角无敌，保留当前形态保护。":"已关闭双主角无敌。");
                return true;
            },manualGod?(shareGod?"[✓] 双主角":"[✓]"):formGod?"形态保护":"[ ]");
            option("player.wanted","永不通缉",[]{return report(game->set_wanted_mode(game->wanted_mode()==VICTORY_WANTED_NEVER?VICTORY_WANTED_NORMAL:VICTORY_WANTED_NEVER),"通缉设置已更新。");},game->wanted_mode()==VICTORY_WANTED_NEVER?"开":"关");
        }
        option("player.hidden","隐藏身份",[]{
            const auto mode=game->wanted_mode();
            if(mode==VICTORY_WANTED_NEVER){status("请先关闭永不通缉，再选择隐藏身份。");return false;}
            if(mode!=VICTORY_WANTED_HIDE_IDENTITY){
                victory_wanted_status info{};
                auto result=game->wanted_status(&info);
                if(result!=VICTORY_GAME_OK){report(result,"");return false;}
                if(info.police_engaged){status("警方已识别角色，请脱离追捕后再隐藏身份。");return false;}
            }
            return report(game->set_wanted_mode(mode==VICTORY_WANTED_HIDE_IDENTITY?VICTORY_WANTED_NORMAL:VICTORY_WANTED_HIDE_IDENTITY),"身份模式已更新。");
        },game->wanted_mode()==VICTORY_WANTED_HIDE_IDENTITY?"开":"关");
        if(!mergedMenu)for(int amount:{1000,10000,20000}) option("player.cash."+std::to_string(amount),amount==20000?"现金补到最大金额":"现金 +"+std::to_string(amount),[amount]{
            int64_t before{},after{};auto r=game->add_cash(amount,&before,&after);return report(r,("余额 "+std::to_string(before)+" → "+std::to_string(after)).c_str());});
        break;
    case Page::BuckMe: {
        title="BuckMe 银行";
        if(!hasBuckMe()){add("需要更新配套的修改器宿主");break;}
        const auto now=GetTickCount64();
        if(now>=bankReadAt && !pendingBuckMe){
            victory_buckme_account account{};
            const auto result=game->buckme_account(&account);
            if(result==VICTORY_GAME_OK)bankAccount=account;else bankAccount.reset();
            bankReadAt=now+(result==VICTORY_GAME_PENDING?120:1000);
        }
        add("活期余额",{},bankAccount?std::to_string(bankAccount->balance):"—");
        add("当前账户上限",{},bankAccount?std::to_string(bankAccount->limit):"—");
        add("自定义余额",[]{bankDraft.clear();editing=true;},"Enter 输入");
        rows.back().amountInput=true;
        add("最大金额",[]{changeBuckMe(0,BuckMeAction::Maximum);},"补到当前上限");
        for(int amount:{1000,10000,100000,1000000})add("增加 "+std::to_string(amount),[amount]{changeBuckMe(amount,BuckMeAction::Add);});
        if(bankAccount && bankAccount->writable_limit<bankAccount->limit){
            add("已建立余额项额度",{},std::to_string(bankAccount->writable_limit));
        }
        break;
    }
    case Page::Locations:
        title=mergedMenu?"原车与乘客传送":"传送与地点";
        link("剧情快速传送",Page::QuickTravel);
        quickGroupLink(QuickGroup::Community);
        link("移动与同伴",Page::Features,static_cast<unsigned>(FeatureGroup::Travel));if(game){
            option("travel.waypoint","前往地图导航点",[]{victory_vec3 p{};auto r=game->waypoint(&p);if(r!=VICTORY_GAME_OK){report(r,"");return false;}return dispatch({Action::GoTo,0,p.x,p.y,p.z,static_cast<int>(TravelTarget::Waypoint)});});
            option("travel.save","保存当前位置",[]{victory_vec3 p{};auto r=game->player_position(&p);if(r!=VICTORY_GAME_OK){report(r,"");return false;}if(bookmarks.size()>=32){status("地点书签已满。");return false;}bookmarks.push_back(p);save();status("地点书签已保存。");return true;});
        }
        cmd("返回出发地点",Action::Return);
        for(size_t i=0;i<bookmarks.size();++i){auto p=bookmarks[i];char b[100];snprintf(b,sizeof(b),"地点 %zu   %.1f, %.1f, %.1f",i+1,p.x,p.y,p.z);
            option("travel.bookmark."+hex(i),b,[p]{return dispatch({Action::GoTo,0,p.x,p.y,p.z});});}break;
    case Page::QuickTravel:
        title="剧情快速传送";
        for(const auto group:{QuickGroup::Safehouses,QuickGroup::Story,QuickGroup::Easter,QuickGroup::Community,QuickGroup::All})quickGroupLink(group);
        break;
    case Page::QuickTravelGroup:quickTravelPage(static_cast<QuickGroup>(view.key));break;
    case Page::Climate:
        title=mergedMenu?"原版时钟扩展":"时间与天气"; if(game && game->world_time && !mergedMenu) {
            uint32_t h{},m{};char b[12]="--:--";if(game->world_time(&h,&m)==VICTORY_GAME_OK)snprintf(b,sizeof(b),"%02u:%02u",h,m);
            for(int d:{60,-60,1,-1}) option("clock."+std::to_string(d),d==60?"增加一小时":d==-60?"减少一小时":d==1?"增加一分钟":"减少一分钟",[d]{uint32_t h{},m{};auto r=game->world_time(&h,&m);if(r==VICTORY_GAME_OK){int v=(int(h*60+m)+d+1440)%1440;r=game->set_world_time(v/60,v%60);}return report(r,"时钟已调整。");},b);
        }
        if(mergedMenu){
            const auto value=world.featureSettings[static_cast<unsigned>(Feature::PcClock)];
            add("跟随电脑本地时间",[value]{featureCommand(Feature::PcClock,!value);},value?"开":"关");
            rows.back().shortcut="feature."+hex(static_cast<unsigned>(Feature::PcClock));break;}
        cmd("暂停时钟",Action::ClockPause,0,world.paused?"开":"关");
        cmd("晴天",Action::Weather,0x614A1F91);cmd("阴天",Action::Weather,0xBB898D2D);cmd("雷雨",Action::Weather,0x7C1C4A13);
        cmd("大雾",Action::Weather,0xD61BDE01);cmd("恢复自然天气",Action::Weather);
        link("更多天气与时间设置",Page::Features,static_cast<unsigned>(FeatureGroup::Climate));break;
    case Page::RiotFactions:
        title="所有人暴动 · 阵营";
        add("包含友方阵营",[]{if(dispatch({Action::RiotFriendlyFaction,0,0,0,0,1}))remember("world.factions");},
            world.riotFriendlyFaction?"[✓]":"[ ]");
        add("不包含友方阵营",[]{if(dispatch({Action::RiotFriendlyFaction,0,0,0,0,0}))remember("world.factions");},
            world.riotFriendlyFaction?"[ ]":"[✓]");
        add("包含时，两位主角和友方保持同阵营");
        add("不包含时，同伴和关键配角也会互相攻击");
        break;
    case Page::WorldSpeed:
        title="世界车辆速度倍率";
        searchRow("自定义倍率（1–1000）",speedDraft);
        for(const float value:{1.f,2.f,5.f,10.f,25.f,50.f,100.f,250.f,500.f,1000.f}){
            add(value==1.f?"恢复原速（1×）":multiplierText(value)+"×",[value]{
                if(dispatch({Action::WorldTrafficMultiplier,0,value})){speedDraft=multiplierText(value);remember("world.speed");}
            },value==world.trafficMultiplier?"当前":"");
        }
        break;
    case Page::Features:
        featureGroup(static_cast<FeatureGroup>(view.key));
        if(view.key==static_cast<unsigned>(FeatureGroup::Climate)){
            weatherPreset("晴朗 · AM Clear",0xCF3A0F21);weatherPreset("高气压",0xF5A87B65);
            weatherPreset("混合云层",0xE606165B);weatherPreset("浓雾 · AM Fog",0x9033FF87);
            weatherPreset("大雨",0xC989B7CA);weatherPreset("雷暴 · AM Thunder Storm",0xFA4D667F);
            weatherPreset("雷电",0x437DDD7D);weatherPreset("热带风暴",0x06695AA4);weatherPreset("飓风",0x320D0951);
        }
        break;
    case Page::FeatureChoices:
        if(const auto* row=findFeature(view.key)){
            title=row->label;
            for(auto choice:row->choices){
                add(choice.label,[id=row->id,value=choice.value]{featureCommand(id,value);},
                    row->mode==FeatureMode::Setting && world.setting(row->id)==choice.value?"✓":"");
            }
        }
        break;
    case Page::Fitness:
        title="人物基础属性";
        for(unsigned c=0;c<std::size(fitness::characters);++c)link(fitness::characters[c],Page::FitnessCharacter,c);
        attributeLink("编辑犯罪档案",Page::Profile);
        attributeLink("杰森与露西娅 · 关系",Page::Relationship);
        add("重新读取原版属性",refreshFitness);
        break;
    case Page::FitnessCharacter: {
        const auto c=view.key;
        title=std::string(fitness::characters[c])+" · 基础属性";
        const auto body=world.physiques[c];
        if(body.count){
            add("体型",[c]{go(Page::PhysiqueChoices,c);},physiqueName(body.current));
        }else add("体型",{},"等待读取");
        for(unsigned a=0;a<std::size(fitness::labels);++a){
            const auto value=world.fitnessValues[c][a];
            if(value.count)add(fitness::labels[a],[c,a]{go(Page::FitnessChoices,c*std::size(fitness::labels)+a);},fitnessLevel(a,value.level));
            else add(fitness::labels[a],{},"等待读取");
        }
        add("重新读取原版属性",refreshFitness);
        break;
    }
    case Page::FitnessChoices: {
        const auto key=view.key;
        const auto c=key/std::size(fitness::labels),a=key%std::size(fitness::labels);
        const auto value=world.fitnessValues[c][a];
        title=std::string(fitness::characters[c])+" · "+fitness::labels[a];
        for(int level=0;level<static_cast<int>(value.count);++level)
            attributeChoice(fitnessLevel(a,level),Action::FitnessSet,key,level,level==value.level);
        if(!value.count)add("重新读取原版属性",refreshFitness);
        break;
    }
    case Page::PhysiqueChoices: {
        const auto c=view.key;
        const auto body=world.physiques[c];
        title=std::string(fitness::characters[c])+" · 体型";
        add("更换体型会同步力量和体脂，并重置关联训练进度");
        for(unsigned i=0;i<body.count;++i){
            const auto preset=body.choices[i];
            attributeChoice(physiqueName(preset),Action::PhysiqueSet,c,preset,preset==body.current);
        }
        if(!body.count)add("重新读取原版属性",refreshFitness);
        break;
    }
    }
}
#include "recent_menu.inl"
void page(){rows.clear();buildRows(stack.back());}
template<std::size_t N> void wireText(char (&out)[N],std::string_view input) {
    auto count=(std::min)(input.size(),N-1);
    while(count<input.size() && (static_cast<unsigned char>(input[count])&0xc0)==0x80)--count;
    std::memcpy(out,input.data(),count);
    out[count]='\0';
}
void updateKerosenePage(bool visible,uint64_t now) {
    std::optional<leonida::Input> input;
    {
        std::scoped_lock lock(bridgeMutex);
        input.swap(bridgeInput);
    }
    if((input && input->command==leonida::Command::Open) || (visible && !bridgeEntered)){
        if(input && input->command==leonida::Command::Open)bridgeSection=static_cast<leonida::Section>(input->item);
        stack={{bridgeSection==leonida::Section::Player?Page::Player:
                bridgeSection==leonida::Section::VehicleTravel?Page::Locations:
                bridgeSection==leonida::Section::BuckMe?Page::BuckMe:
                bridgeSection==leonida::Section::Plugins?Page::Plugins:
                bridgeSection==leonida::Section::MissionSelection?Page::MissionSelect:Page::Home}};
        bridgeEntered=true;
        bridgeOffset=0;
        ++bridgeNavigation;
    } else if(input && bridgeEntered) {
        using leonida::Command;
        const auto before=stack.back();
        const auto selected=bridgeOffset*leonida::rowsPerPage+input->item;
        switch(input->command){
        case Command::Select:
            if(selected<rows.size() && rows[selected].run && !rows[selected].search && !rows[selected].amountInput){auto run=rows[selected].run;run();}
            break;
        case Command::Search:
            if(selected<rows.size() && rows[selected].search){
                if(before.page==Page::WorldSpeed){if(setWorldSpeed(input->text))speedDraft=input->text;}
                else{searchInput()=input->text;stack.back().batch=0;save();}
            }
            break;
        case Command::SetAmount:
            if(selected<rows.size() && rows[selected].amountInput)setBuckMeFromText(input->text);
            break;
        case Command::Back: if(stack.size()>1)stack.pop_back();break;
        case Command::Previous: if(bridgeOffset)--bridgeOffset;break;
        case Command::Next: ++bridgeOffset;break;
        default: break;
        }
        const auto& after=stack.back();
        if(before.page!=after.page || before.key!=after.key || before.batch!=after.batch || input->command==Command::Search)
            bridgeOffset=0;
        if(before.page!=after.page || before.key!=after.key || before.batch!=after.batch || input->command!=Command::Select)
            ++bridgeNavigation;
    }
    if(visible && bridgeEntered && (input || now>=bridgeUpdated)){
        bridgeUpdated=now+120;
        page();
        leonida::Page next{};
        next.navigation=bridgeNavigation;
        next.ready=true;
        next.canBack=stack.size()>1;
        next.pages=(std::max)(1u,static_cast<unsigned>((rows.size()+leonida::rowsPerPage-1)/leonida::rowsPerPage));
        bridgeOffset=(std::min)(bridgeOffset,next.pages-1);
        next.index=bridgeOffset;
        unsigned begin=bridgeOffset*leonida::rowsPerPage;
        next.count=static_cast<unsigned>((std::min)(rows.size()-begin,std::size_t{leonida::rowsPerPage}));
        wireText(next.title,title);
        for(unsigned i=0;i<next.count;++i){
            const auto& row=rows[begin+i];
            auto& target=next.rows[i];
            target.kind=row.amountInput?leonida::RowKind::Amount:row.search?leonida::RowKind::Search:row.run?leonida::RowKind::Action:leonida::RowKind::Info;
            wireText(target.label,row.label);
            wireText(target.value,row.search?searchInput():row.value);
        }
        std::scoped_lock lock(bridgeMutex);
        const bool changed=bridgePage.navigation!=next.navigation || bridgePage.count!=next.count ||
            bridgePage.pages!=next.pages || std::strcmp(bridgePage.title,next.title) ||
            !std::equal(bridgePage.rows,bridgePage.rows+next.count,next.rows,[](const auto& left,const auto& right){
                return left.kind==right.kind && !std::strcmp(left.label,right.label) && !std::strcmp(left.value,right.value);
            });
        next.revision=bridgePage.revision+(changed||input?1:0);
        bridgePage=next;
        bridgePage.closeRequest=bridgeClose;
        bridgePage.noticeRevision=noticeRevision;
        wireText(bridgePage.notice,message);
    } else {
        std::scoped_lock lock(bridgeMutex);
        if(!visible)bridgePage.ready=false;
        bridgePage.closeRequest=bridgeClose;
        if(bridgePage.noticeRevision!=noticeRevision){bridgePage.noticeRevision=noticeRevision;wireText(bridgePage.notice,message);}
    }
}
void paste(std::string& query) {
    if(!OpenClipboard(nullptr))return;
    if(auto h=GetClipboardData(CF_UNICODETEXT)){if(auto p=static_cast<const wchar_t*>(GlobalLock(h))){
        size_t n=wcsnlen_s(p,128);char out[520]{};int bytes=WideCharToMultiByte(CP_UTF8,0,p,static_cast<int>(n),out,sizeof(out)-1,nullptr,nullptr);
        if(bytes>0){query.assign(out,bytes);query.resize(query.find_first_of("\r\n\t")==std::string::npos?query.size():query.find_first_of("\r\n\t"));}
        GlobalUnlock(h);}}
    CloseClipboard();
}
void inputSearch(const victory_mod_frame* f) {
    auto& query=searchInput();
    WorkspaceKeys keys;
    auto pressed=f->key_pressed;
    const bool numeric=stack.back().page==Page::WorldSpeed;
    if(keys.read("Search.Finish",[&]{return pressed(VK_RETURN)||pressed(VK_ESCAPE);})){
        if(numeric)editing=!pressed(VK_ESCAPE) && !setWorldSpeed(query);
        else{editing=false;save();}
        return;
    }
    if(keys.read("Search.Clear",[&]{return pressed(VK_DELETE);})){query.clear();return;}
    if(keys.read("Search.Erase",[&]{return pressed(VK_BACK);})){
        if(query.empty())return;
        auto i=query.size()-1;while(i && (static_cast<unsigned char>(query[i])&0xc0)==0x80)--i;query.resize(i);return;}
    if(keys.read("Search.Paste",[&]{return f->key_down(VK_CONTROL)&&pressed('V');})){paste(query);return;}
    if(f->key_down(VK_CONTROL)||f->key_down(VK_MENU))return;
    if(numeric){
        if(query.size()>=16)return;
        for(int digit=0;digit<10;++digit)if(pressed('0'+digit)||pressed(VK_NUMPAD0+digit))query+=char('0'+digit);
        if((pressed(VK_OEM_PERIOD)||pressed(VK_DECIMAL)) && query.find('.')==std::string::npos)query+='.';
        return;
    }
    if(query.size()>128)return;
    for(int k='A';k<='Z';++k)if(pressed(k))query+=char(k+32);
    for(int k='0';k<='9';++k)if(pressed(k))query+=char(k);
    if(pressed(VK_SPACE))query+=' ';if(pressed(VK_OEM_MINUS))query+=f->key_down(VK_SHIFT)?'_':'-';
}
void inputBuckMe(const victory_mod_frame* f){
    const auto pressed=f->key_pressed;
    if(pressed(VK_ESCAPE)){editing=false;return;}
    if(pressed(VK_RETURN)){editing=!setBuckMeFromText(bankDraft);return;}
    if(pressed(VK_DELETE)){bankDraft.clear();return;}
    if(pressed(VK_BACK)){if(!bankDraft.empty())bankDraft.pop_back();return;}
    if(f->key_down(VK_CONTROL) && pressed('V')){paste(bankDraft);return;}
    if(f->key_down(VK_CONTROL) || f->key_down(VK_MENU))return;
    for(int digit=0;digit<10 && bankDraft.size()<19;++digit){
        if(pressed('0'+digit) || pressed(VK_NUMPAD0+digit))bankDraft+=char('0'+digit);
    }
}
std::string fit(const victory_mod_frame* f,std::string txt,float size,float max) {
    float width{};f->measure_text(size,txt.c_str(),&width,nullptr);if(width<=max)return txt;
    do {auto i=txt.size()-1;while(i && (static_cast<unsigned char>(txt[i])&0xc0)==0x80)--i;txt.resize(i);
        f->measure_text(size,txt.c_str(),&width,nullptr);
    } while(!txt.empty()&&width>max-size);
    return txt+"…";
}
void paintPage(const victory_mod_frame* f,const trainer_panel::Page& page) {
    const int count=page.count,cursor=page.cursor;
    if(count<0||cursor<0||cursor>=(std::max)(count,1))return;
    float s=(std::min)(f->width/1280.f,f->height/720.f); if(s<=0)return;
    float x=30*s,y=42*s,w=450*s;
    auto rect=[&](float top,float height,uint32_t c){f->draw_rect(x,y+top*s,w,height*s,c);};
    auto text=[&](float lx,float top,float size,uint32_t c,const std::string& t){f->draw_text(x+lx*s,y+top*s,size*s,c,t.c_str());};
    rect(0,63,0x17243DF6);rect(60,3,0xF2979DFF);
    text(14,6,36,0xFFFFFFFF,fit(f,page.banner,36*s,420*s));
    if(std::strcmp(page.banner,"NATIVE TRAINER")==0)
        text(16,40,17,0xF0CC8FFF,page.status);
    else text(16,45,12,0xBBD4DEFF,fit(f,page.status,12*s,420*s));
    rect(63,32,0x121820F8);text(13,68,18,0xF4ACB5FF,fit(f,page.title,18*s,330*s));
    int first=cursor/trainer_panel::pageSize*trainer_panel::pageSize;
    text(360,70,14,0xEAEBEEFF,std::to_string(count?cursor+1:0)+" / "+std::to_string(count));
    float top=95;
    for(int i=first;i<(std::min)(first+trainer_panel::pageSize,count);++i,top+=30){bool sel=i==cursor;
        rect(top,30,sel?0xE5E9ECFF:0x14191DEB);uint32_t color=sel?0x16202CFF:0xF1F2F4FF;
        const auto& r=page.rows[i-first];text(12,top+4,17,color,fit(f,r.label,17*s,(!*r.value?424:320)*s));
        if(*r.value)text(335,top+5,15,color,fit(f,r.value,15*s,106*s));}
    rect(top,58,0x111720F8);
    text(12,top+5,15,0xF0CC8FFF,fit(f,page.footer,15*s,425*s));
    text(12,top+32,13,0xBAC2C9FF,fit(f,page.hint,13*s,425*s));
}
void toast(const victory_mod_frame* f,const char* value,int line=0){
    float s=(std::min)(f->width/1280.f,f->height/720.f);
    float y=f->height-(70+line*42)*s;
    f->draw_rect(30*s,y,530*s,38*s,0x14191DEB);
    f->draw_text(42*s,y+9*s,16*s,0xF2F2F2FF,fit(f,value,16*s,505*s).c_str());
}
void paint(const victory_mod_frame* f) {
    WorkspaceKeys keys;
    auto& v=stack.back();
    const int count=static_cast<int>(rows.size());
    const bool editingAmount=editing && v.page==Page::BuckMe;
    auto footer=editingAmount?"余额  "+bankDraft+"▏":editing?(v.page==Page::WorldSpeed?"倍率  ":"搜索  ")+searchInput()+"▏":
        message.empty()?keys.label("Trainer.Back","Backspace")+" 返回":message;
    auto hint=editingAmount?"Enter 确认 · Esc 取消 · Delete 清空":editing ? keys.label("Search.Paste","Ctrl+V")+" 粘贴 · "+keys.label("Search.Clear","Delete")+" 清空 · "+keys.label("Search.Finish","Enter")+" 完成"
        : keys.label("Global.TrainerMenu","F5")+" 关闭 · "+keys.label("Trainer.Previous","Up")+" / "+keys.label("Trainer.Next","Down")+" 选择 · "+keys.label("Trainer.Confirm","Enter")+" 确认";
    if(!editing && v.cursor>=0 && v.cursor<count && pinnable(rows[v.cursor].shortcut)){
        const auto& id=rows[v.cursor].shortcut;
        hint=std::find(pinned.begin(),pinned.end(),id)==pinned.end() ?
            "Enter 确认 · = 加入收藏 · 返回键 返回":"Enter 确认 · = 移出收藏 · 返回键 返回";
    }
    trainer_panel::Page panel;
    panel.banner="NATIVE TRAINER";panel.status="交流群：1127853060";
    panel.title=title.c_str();panel.cursor=v.cursor;panel.count=count;
    panel.footer=footer.c_str();panel.hint=hint.c_str();
    const int first=v.cursor/trainer_panel::pageSize*trainer_panel::pageSize;
    for(int i=first;i<(std::min)(first+trainer_panel::pageSize,count);++i){
        panel.rows[i-first]={rows[i].label.c_str(),rows[i].value.c_str()};
    }
    paintPage(f,panel);
}
void VICTORY_MOD_CALL onLoad(const victory_mod_host_api* h) {
    host=h;game=victory_mod_game(h);
    if(auto sdk=GetModuleHandleW(L"gta6-mod-sdk.dll"))
        shareGod=reinterpret_cast<riot::ShareGod>(GetProcAddress(sdk,"trainer_share_god_mode"));
    if(game && game->struct_size<offsetof(victory_game_api,weapon_equipped)+sizeof(game->weapon_equipped))game=nullptr;
    wchar_t path[32768]{};GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase),path,std::size(path));dir=fs::path(path).parent_path();
    wchar_t selected[2]{};
    if(GetEnvironmentVariableW(L"VODKA_F5",selected,2)==1 && selected[0]==L'0')return;
    community::load();
    loadCatalog();loadSettings();mergeObserved();status("原生修改器已载入。模型 "+std::to_string(models.size())+" · 原生操作 "+std::to_string(featureCount));
}
bool sdkMenuOpen(){
    const auto* sdk=victory_mod_menu(host);
    return sdk && sdk->struct_size>=sizeof(victory_menu_api) && sdk->is_open && sdk->is_open();
}
void vehicleShortcuts(const victory_mod_frame* f,bool hasFocus) {
    if(!hasFocus || inputCaptured || editing || !submit || !world.ready || world.busy ||
       world.nativeFeatureCount!=featureCount)return;
    Feature id;
    if(f->key_pressed(VK_NUMPAD3))id=Feature::Stop;
    else if(f->key_pressed(VK_NUMPAD9))id=Feature::Boost;
    else if(f->key_pressed(VK_ADD))id=Feature::CarJump;
    else return;
    if(sdkMenuOpen())return;
    // Use the same one-shot actions without changing the menu history or status.
    const Request request{Action::NativeFeature,static_cast<unsigned>(id),0,0,0,vehicleShortcut};
    submit(&request);
}
void renderFrame(const victory_mod_frame* f,bool hasFocus) {
    if(!f||f->struct_size<sizeof(victory_mod_frame)||!f->key_pressed||!f->draw_rect)return;
    static const bool storyOnly=[]{
        wchar_t value[2]{};
        return GetEnvironmentVariableW(L"VODKA_F5",value,2)==1 && value[0]==L'0';
    }();
    if(storyOnly){
        connect();
        if(!titleImageBound && bindTitleImage && host && host->title_base){
            if(const auto image=host->title_base()){
                bindTitleImage(image);
                titleImageBound=true;
            }
        }
        if(drawStory)drawStory(f,0.f,0.f);
        return;
    }
    connect();if(readWorld){readWorld(&world,sizeof(world));if(world.revision!=lastRevision){lastRevision=world.revision;message=world.message;++noticeRevision;toastUntil=GetTickCount64()+5500;}}
    if(world.scanRevision!=lastScan){
        lastScan=world.scanRevision;for(int i=0;i<world.samples;++i)observed[world.nearby[i].key]=world.nearby[i].kind;
        mergeObserved();save();
    }
    if(pendingGun && game){uint32_t id{};auto r=game->give_weapon_result(&id);
        if(r!=VICTORY_GAME_PENDING){if(id!=pendingGun)status("武器请求已被替换。");else if(r==VICTORY_GAME_OK)status(game->weapon_equipped(id)==1?"武器已装备。":"武器已发放，未确认装备。");else report(r,"");pendingGun=0;}}
    if(pendingBuckMe && hasBuckMe()){
        int64_t before{},after{};
        const auto result=game->buckme_result(&before,&after);
        if(result!=VICTORY_GAME_PENDING){
            pendingBuckMe=false;
            bankReadAt=0;
            if(result==VICTORY_GAME_OK){if(bankAccount)bankAccount->balance=after;status("BuckMe 活期余额 "+std::to_string(before)+" → "+std::to_string(after));}
            else if(result==VICTORY_GAME_NO_CASH_ITEM)status("部分存款格没有余额项。可先走原版存款，或输入已建立额度以内的金额。");
            else report(result,"");
        }
    }
    const auto now=GetTickCount64();
    static bool loggedReady=false;
    if(!loggedReady && world.ready && world.nativeFeatureCount==featureCount && host && host->log){
        loggedReady=true;
        host->log(VICTORY_MOD_LOG_INFO,"Native F5: TrainerWorld ready, matching feature catalog");
    }
#if defined(TRAINER_BRIDGE_TESTS)
    const auto heartbeat=bridgeHeartbeat.load();
    const bool active=heartbeat && (heartbeat>=now || now-heartbeat<2000);
    if(active!=mergedMenu){
        mergedMenu=active;open=false;editing=false;captureUntil=0;
        stack={{Page::Home}};bridgeEntered=false;bridgeUpdated=0;
        if(active && manualGod){manualGod=false;applyGod();}
        if(!active){std::scoped_lock lock(bridgeMutex);bridgePage.ready=false;bridgeInput.reset();}
    }
    if(mergedMenu){
        const auto flags=bridgeFlags.load();
        inputCaptured=hasFocus && (flags&leonida::MenuOpen);
        if(drawStory)drawStory(f,inputCaptured?f->width*.4f:0.f,0.f);
        if(focus)focus(inputCaptured?1:0);
        vehicleShortcuts(f,hasFocus);
        updateKerosenePage((flags&leonida::LocalPage)!=0,now);
        return;
    }
#endif
    if(community::frame(f,hasFocus,now))return;
    WorkspaceKeys keys;
    if(hasFocus && !f->key_down(VK_MENU) && keys.read("Global.TrainerMenu",[&]{return f->key_pressed(VK_F5);})){
        open=!open;editing=false;if(!open)captureUntil=GetTickCount64()+200;
        if(host && host->log)host->log(VICTORY_MOD_LOG_INFO,open?"Native F5 opened":"Native F5 closed");
    }
    community::nativeOpen=open;
    inputCaptured=hasFocus&&(open||GetTickCount64()<captureUntil);
    if(focus)focus(inputCaptured?1:0);
    vehicleShortcuts(f,hasFocus);
    if(drawStory){
        float s=(std::min)(f->width/1280.f,f->height/720.f);
        unsigned lines=0;
        if(!open && world.ready && world.nativeFeatureCount==featureCount){
            if(world.featureSettings[static_cast<unsigned>(Feature::Coords)])++lines;
            if(world.featureSettings[static_cast<unsigned>(Feature::Speedometer)])++lines;
        }
        drawStory(f,open?500*s:0.f,lines?(30+24*lines)*s:0.f);
    }
    if(!open){
        if(world.ready && world.nativeFeatureCount==featureCount){
            float s=(std::min)(f->width/1280.f,f->height/720.f);
            float y=22*s;
            auto line=[&](const char* value){f->draw_text(30*s,y,18*s,0xFFFFFFFF,value);y+=24*s;};
            char value[110];
            if(world.featureSettings[static_cast<unsigned>(Feature::Coords)]){
                snprintf(value,sizeof(value),"X %.1f   Y %.1f   Z %.1f   %.0f°",world.position[0],world.position[1],world.position[2],world.headingDegrees);line(value);
            }
            if(world.featureSettings[static_cast<unsigned>(Feature::Speedometer)]){
                snprintf(value,sizeof(value),"%.0f km/h",world.speedKmh);line(value);
            }
        }
        if(GetTickCount64()<toastUntil && !message.empty())toast(f,message.c_str());
        return;
    }
    page();auto& v=stack.back();int count=static_cast<int>(rows.size()); v.cursor=std::clamp(v.cursor,0,(std::max)(0,count-1));
    if(hasFocus && editing){if(v.page==Page::BuckMe)inputBuckMe(f);else inputSearch(f);}
    else if(hasFocus) {
        if(keys.read("Trainer.Back",[&]{return f->key_pressed(VK_BACK)||f->key_pressed(VK_ESCAPE);})){if(stack.size()>1)stack.pop_back();else {open=false;captureUntil=GetTickCount64()+200;return;}page();}
        else if(count && f->key_pressed(VK_OEM_PLUS) && pinnable(rows[v.cursor].shortcut)){
            togglePin(rows[v.cursor].shortcut);page();
        }
        else if(count){
            int d=0;if(keys.read("Trainer.Next",[&]{return f->key_pressed(VK_DOWN)||f->key_pressed(VK_NUMPAD2);}))d=1;if(keys.read("Trainer.Previous",[&]{return f->key_pressed(VK_UP)||f->key_pressed(VK_NUMPAD8);}))d=-1;
            if(keys.read("Trainer.PageNext",[&]{return f->key_pressed(VK_RIGHT)||f->key_pressed(VK_NEXT);}))d=10;if(keys.read("Trainer.PagePrevious",[&]{return f->key_pressed(VK_LEFT)||f->key_pressed(VK_PRIOR);}))d=-10;
            if(d)v.cursor=(v.cursor+d%count+count)%count;
            if(keys.read("Trainer.First",[&]{return f->key_pressed(VK_HOME);}))v.cursor=0;if(keys.read("Trainer.Last",[&]{return f->key_pressed(VK_END);}))v.cursor=count-1;
            if((keys.read("Trainer.Confirm",[&]{return f->key_pressed(VK_RETURN)||f->key_pressed(VK_NUMPAD5);}))&&rows[v.cursor].run){auto run=rows[v.cursor].run;run();page();}
        }
    }
    if(!open)return;
    stack.back().cursor=std::clamp(stack.back().cursor,0,(std::max)(0,int(rows.size())-1)); paint(f);
}
void VICTORY_MOD_CALL onFrame(const victory_mod_frame* f) {
    DWORD pid{}; auto window=GetForegroundWindow();if(window)GetWindowThreadProcessId(window,&pid);
    renderFrame(f,window && pid==GetCurrentProcessId());
}
void VICTORY_MOD_CALL onUnload(){
    if(requestHeroWheel)requestHeroWheel(0);
    if(focus)focus(0);
    inputCaptured=false;manualGod=false;applyGod();
}
const victory_mod_descriptor descriptor{sizeof(victory_mod_descriptor),VICTORY_MOD_SDK_ABI_VERSION,"Cheat Menu / Leonida Native Trainer","1.3.0",onLoad,onFrame,onUnload};
}
extern "C" VICTORY_MOD_EXPORT const victory_mod_descriptor* VICTORY_MOD_CALL victory_mod_query(){return &descriptor;}
extern "C" __declspec(dllexport) int __cdecl cheat_menu_set_form_god_mode(int active){formGod=active!=0;return applyGod();}
// Called synchronously by the existing WorldAppearance frame callback. The
// trainer owns all presentation. Guests cannot run F5 actions or take focus.
extern "C" __declspec(dllexport) int __cdecl cheat_menu_present_v1(const void* frame,const trainer_panel::Page* page){
    const auto* f=static_cast<const victory_mod_frame*>(frame);
    if(!f||f->struct_size<sizeof(*f)||!f->width||!f->height||!f->draw_text||!f->draw_rect||!f->measure_text||
       !page||page->size!=sizeof(*page)||open||inputCaptured)return 0;
    try{
        if(page->notification&&*page->notification){
            toast(f,page->notification,GetTickCount64()<toastUntil&&!message.empty()?1:0);
        }else{
            if(!page->banner||!page->status||!page->title||!page->footer||!page->hint||
               page->count<=0||page->count>65535||page->cursor<0||page->cursor>=page->count)return 0;
            const int first=page->cursor/trainer_panel::pageSize*trainer_panel::pageSize;
            for(int i=0;i<trainer_panel::pageSize&&i+first<page->count;++i)
                if(!page->rows[i].label||!page->rows[i].value)return 0;
            paintPage(f,*page);
        }
        static bool reported=false;
        if(!reported && host && host->log){
            reported=true;
            host->log(VICTORY_MOD_LOG_INFO,"Native F5: world panel v1 active");
        }
        return 1;
    }catch(...){return 0;}
}
extern "C" __declspec(dllexport) int __cdecl cheat_menu_captures_input(){return inputCaptured?1:0;}
// Read the host's atomic mode, even with the menu closed. No input or UI access.
extern "C" __declspec(dllexport) int __cdecl cheat_menu_never_wanted_active(){
    return game && game->wanted_mode ? int(game->wanted_mode()==VICTORY_WANTED_NEVER) : -1;
}
#if defined(TRAINER_BRIDGE_TESTS)
extern "C" __declspec(dllexport) int __cdecl leonida_menu_read(unsigned abi,unsigned flags,leonida::Page* out,std::size_t bytes){
    if(abi!=leonida::abi || !out || bytes!=sizeof(*out))return 0;
    bridgeFlags=flags;
    bridgeHeartbeat=GetTickCount64();
    std::unique_lock lock(bridgeMutex,std::try_to_lock);
    if(!lock)return 0;
    *out=bridgePage;
    return 1;
}
extern "C" __declspec(dllexport) int __cdecl leonida_menu_submit(unsigned abi,const leonida::Input* input,std::size_t bytes){
    if(abi!=leonida::abi || !input || bytes!=sizeof(*input))return 0;
    std::unique_lock lock(bridgeMutex,std::try_to_lock);
    if(!lock || bridgeInput)return 0;
    if(input->command==leonida::Command::Open){
        if(input->item>static_cast<unsigned>(leonida::Section::MissionSelection))return 0;
    }else if(!bridgePage.ready || bridgePage.revision!=input->revision ||
        ((input->command==leonida::Command::Select || input->command==leonida::Command::Search || input->command==leonida::Command::SetAmount) &&
         input->item>=bridgePage.count))return 0;
    bridgeInput=*input;
    bridgeInput->text[sizeof(bridgeInput->text)-1]='\0';
    return 1;
}
#endif

extern "C" __declspec(dllexport) unsigned __cdecl native_f5_kerosene_v1(unsigned state){
    return community::poll(state);
}
