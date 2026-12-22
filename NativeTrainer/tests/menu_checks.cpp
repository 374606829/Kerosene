#include "../menu.cpp"
#include <stdexcept>
namespace {
int pressedKey{};
Request selected{};
uintptr_t publishedImage{};
std::vector<std::string> painted;
int VICTORY_MOD_CALL pressed(uint32_t key){return static_cast<int>(key)==pressedKey;}
bool rightHeld{},qHeld{};
int VICTORY_MOD_CALL down(uint32_t vk){return (vk==VK_RIGHT && rightHeld) || (vk=='Q' && qHeld);}
void VICTORY_MOD_CALL draw(float,float,float,uint32_t,const char* s){painted.emplace_back(s);}
void VICTORY_MOD_CALL rect(float,float,float,float,uint32_t){}
void VICTORY_MOD_CALL measure(float size,const char* s,float* w,float* h){if(w)*w=std::strlen(s)*size*.35f;if(h)*h=size;}
void check(bool value,const char* why){if(!value)throw std::runtime_error(why);}
void key(int k,bool focused=true){victory_mod_frame f{sizeof(f),1280,720,.016f,draw,measure,down,pressed,rect};painted.clear();pressedKey=k;renderFrame(&f,focused);}
bool shows(const char* s){return std::ranges::find(painted,std::string(s))!=painted.end();}
int shortcuts{};
int __cdecl recordShortcut(const Request* r){selected=*r;++shortcuts;return 1;}
void testHeroKeys(){
    const int before=shortcuts;
    submit=recordShortcut;world.ready=true;world.currentHero=hero::lucia;
    auto press=[](bool right,bool q,bool focused=true){rightHeld=right;qHeld=q;key(0,focused);};
    press(true,false);press(true,true);press(false,false);
    check(!heroShortcutEnabled && shortcuts==before,"hero shortcut defaults off");
    heroShortcutEnabled=true;
    press(true,false);press(false,false);press(false,true);press(true,true);press(false,false);
    press(true,false,false);press(true,true);press(false,false);
    open=true;press(true,false);open=false;press(true,true);press(false,false);
    editing=true;press(true,true);editing=false;press(false,false);
    world.pendingHero=hero::jason;press(true,true);world.pendingHero=0;press(true,true);press(false,false);
    press(true,false);world.currentHero=hero::jason;press(true,true);press(false,false);
    check(shortcuts==before,"ignore single keys, Q first, stale hero, menu input and focus changes");
    world.currentHero=hero::lucia;
    press(true,false);press(true,true);
    check(shortcuts==before,"Right then Q belongs to the native wheel");
    world.currentHero=hero::jason;
    press(true,true);press(true,false);press(true,true);press(false,false);
    check(shortcuts==before,"held Right cannot bounce to original hero");
    press(true,true);press(false,false);
    check(shortcuts==before,"a new chord cannot submit an immediate switch");
    world.currentHero=world.pendingHero=hero::lucia;
    press(true,false);world.pendingHero=0;press(true,true);press(false,false);
    check(shortcuts==before,"no fallback after a previous switch finishes");
    heroShortcutEnabled=false;shortcuts=before;world={};selected={};submit=nullptr;
}
void testVehicleKeys(){
    auto history=recent;
    submit=recordShortcut;
    world.nativeFeatureCount=featureCount;
    key(VK_NUMPAD9);
    world.ready=true;world.busy=true;key(VK_ADD);world.busy=false;
    key(VK_NUMPAD9,false);
    key('9');key('3');key(VK_OEM_PLUS);key(VK_PRIOR);key(VK_NEXT);
    editing=true;key(VK_NUMPAD3);editing=false;
    captureUntil=GetTickCount64()+200;key(VK_NUMPAD3);captureUntil=0;
    victory_menu_api sdk{};sdk.struct_size=sizeof(sdk);sdk.is_open=[](){return 1;};
    static const victory_menu_api* menuApi=&sdk;
    victory_mod_host_api fake{};fake.struct_size=sizeof(fake);fake.menu=[](){return menuApi;};
    host=&fake;key(VK_ADD);host=nullptr;
    check(!shortcuts,"no keypad actions while unavailable, editing, unfocused or on unrelated keys");
    auto expect=[](int vk,Feature id){
        const int count=shortcuts;key(vk);key(0);
        check(shortcuts==count+1 && selected.action==Action::NativeFeature &&
              selected.key==unsigned(id) && selected.value==vehicleShortcut,"keypad vehicle action");
    };
    expect(VK_NUMPAD9,Feature::Boost);
    check(std::abs(vehicleBoostStep(selected.value)*3.6f-15.f)<.001f && vehicleBoostStep(0)==15.f,
          "keypad adds 15 km/h and menu adds 15 m/s");
    expect(VK_NUMPAD3,Feature::Stop);expect(VK_ADD,Feature::CarJump);
    check(history==recent,"shortcuts preserve menu history");
    selected={};submit=nullptr;world={};
}
}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    dir=fs::absolute(argv[1]);loadCatalog();
    check(models.size()>7600,"community and native model catalogs are present");
    check(weaponLabel(0x63701876) && std::string(weaponLabel(0x63701876)->aliases).find("Duke")!=std::string::npos,"weapon metadata");
    check(!weaponLabel(0),"unknown weapons preserve their native name");
    testVehicleKeys();
    testHeroKeys();
    key(VK_F5);check(open&&shows("NATIVE TRAINER")&&shows("武器与弹药"),"F5 did not open the trainer");
    submit=recordShortcut;world.ready=true;world.nativeFeatureCount=featureCount;
    key(VK_NUMPAD3);check(shortcuts==3,"F5 owns keypad input");
    submit=nullptr;world={};
    auto choose=[&](const std::string& label){
        const auto it=std::find_if(rows.begin(),rows.end(),[&](const auto& row){return row.label==label;});
        check(it!=rows.end(),label.c_str());
        stack.back().cursor=int(it-rows.begin());key(VK_RETURN);
    };
    submit=[](const Request* r){selected=*r;return 1;};
    world.activeMission={0x1234abcd,27,0x80000002,0,false};
    choose("任务选择");choose("当前任务阶段");
    check(selected.action==Action::CheckpointsRead && selected.key==0x1234abcd00000000ull && selected.value==27,
          "request only the active mission even when player control is unavailable");
    auto& list=world.checkpoints;
    list={0x1234abcd,27,3,{0x12,0x80000002,0xf0000010}};
    key(0);
    check(rows.size()==4 && rows[2].label=="检查点 2（当前）","ordered runtime list without catalogue entry");
    choose("检查点 3");choose("取消");
    check(selected.action==Action::CheckpointsRead,"cancel must never jump");
    choose("检查点 3");world.activeMission.owner=28;key(VK_NUMPAD5);
    check(selected.action==Action::CheckpointsRead && rows.size()==1,"ignore stale confirmation");
    key(VK_BACK);world.activeMission.owner=27;key(0);
    choose("检查点 2（当前）");choose("取消");
    choose("检查点 3");choose("确认无条件跳转");
    check(!open && selected.action==Action::CheckpointJump && selected.key==0x1234abcdf0000010ull &&
          selected.value==27,"confirmed jump retains program, owner and full unsigned target");
    submit=nullptr;world={};selected={};captureUntil=0;
    key(VK_F5);key(VK_BACK);key(VK_BACK);
    submit=[](const Request* r){selected=*r;return 1;};
    world.ready=true;world.currentHero=hero::lucia;
    choose("玩家选项");choose("无条件切换主角");
    check(rows.size()==3 && rows[1].value=="当前主角" && !rows[1].run,"current protagonist disabled");
    requestHeroWheel=[](int){return 1;};
    const char* heroKeysLabel="右方向键 + Q 原生切换解锁";
    choose(heroKeysLabel);
    check(heroShortcutEnabled && rows[2].value=="[✓]" && selected.action!=Action::SwitchHero,"checkbox alone never switches");
    heroShortcutEnabled=false;recent.clear();loadSettings();
    check(heroShortcutEnabled,"restore enabled shortcut");
    choose(heroKeysLabel);heroShortcutEnabled=true;recent.clear();loadSettings();
    check(!heroShortcutEnabled && rows[2].value=="[ ]","unchecked shortcut stays off");
    key(VK_BACK);key(VK_BACK);choose("最近使用");
    choose(heroKeysLabel);check(heroShortcutEnabled && rows.front().value=="[✓]","live checkbox in Recent");
    choose(heroKeysLabel);key(VK_BACK);choose("玩家选项");choose("无条件切换主角");
    choose("切换到杰森");
    check(!open && selected.action==Action::SwitchHero && selected.key==hero::jason,"Jason request from player page");
    world.pendingHero=hero::jason;key(VK_F5);
    check(!rows[0].run && !rows[1].run,"no duplicate transition");
    world.pendingHero=0;world.currentHero=hero::jason;key(0);
    stack.back().cursor=1;key(VK_NUMPAD5);
    check(!open && selected.key==hero::lucia,"switch back with keypad");
    submit=nullptr;world={};selected={};captureUntil=0;
    key(VK_F5);key(VK_BACK);key(VK_BACK);
    choose("彩蛋或随机事件");
    submit=[](const Request* r){selected=*r;return 1;};world.ready=true;
    for(int id:{1,2,3}){
        auto index=events().shortcuts.at(id);
        choose(events().labels[index]);
        check(rows[0].label=="开始触发" && rows[1].value=="[ ]","default event mode");
        choose("开始触发");
        check(!open && selected.action==Action::Event && selected.value==catalogBase+int(index),"original story action");
        key(VK_F5);key(VK_BACK);
    }
    choose("浏览与搜索全部原版内容");
    check(rows.size()==events().types.size()+1,"every original content type is browsable");
    choose("InteractiveEvent");
    check(rows.size()==41,"paged content catalogue");
    choose("下一页");check(stack.back().batch==1,"next catalogue page");
    key(VK_BACK);key(VK_BACK);
    const auto index=events().shortcuts.at(1003);
    choose(events().labels[index]);
    const auto& encounter=catalogEvents[index];check(encounter.stageCount>0,"UFO mission stage table");
    const auto& stage=catalogStages[encounter.stageStart+encounter.stageCount-1];
    const auto* caption=storyPhase(encounter.record.program,stage.key);
    choose(caption?caption->label:stage.name);
    check(!open && selected.value==catalogBase+int(index) && selected.key==stage.key,"selected native stage");
    key(VK_F5);choose("完全符合原版条件");choose("开始触发");
    check(!open && selected.action==Action::NaturalEvent && !selected.key,"natural mode request");
    key(VK_F5);choose("完全符合原版条件");
    while(stack.size()>1)key(VK_BACK);
    world.nativeFeatureCount=static_cast<uint32_t>(featureCount);
    choose("搜索功能");
    choose("输入功能名或分类");toolQuery="无限专注";key(VK_RETURN);
    check(rows.size()==2,"search returns only matching native tools");
    key(VK_DOWN);key(VK_OEM_PLUS);
    check(pinned.size()==1,"pin native option");
    pinned.clear();loadSettings();
    check(pinned.size()==1,"pinned option round trip");
    key(VK_BACK);choose("我的收藏");choose("无限专注");
    check(selected.key==unsigned(Feature::Focus) && selected.value==1,"pinned native action");
    world.setting(Feature::Focus)=1;key(0);
    check(rows.front().value=="开","pinned item live readback");
    key(VK_OEM_PLUS);check(pinned.empty(),"unpin native option");
    key(VK_BACK);choose("当前车辆");choose("公路车辆抓地力");choose("2.5×");
    check(selected.key==unsigned(Feature::Grip) && selected.value==250,"road grip");
    key(VK_BACK);key(VK_BACK);choose("玩家选项");choose("玩家能力与通缉");choose("设置当前通缉星级");choose("6 星");
    check(selected.key==unsigned(Feature::Wanted) && selected.value==6,"six stars");
    key(VK_BACK);key(VK_BACK);key(VK_BACK);
    choose("传送与地点");choose("社区地图地点");choose("搜索地点、原版名称或哈希");
    quickQuery="L1848";key(VK_RETURN);key(0);
    check(rows.size()==2,"community landmark alias search");
    choose("安柏西亚山丘 · 凯莉郡");
    check(!open && selected.action==Action::GoTo && selected.value==int(TravelTarget::MapGround),"community ground route");
    key(VK_F5);key(VK_BACK);key(VK_BACK);
    choose("世界选项");
    for(const auto* id:{"world.disarm","world.heavy","world.speed","world.map_reveal","world.homes","world.building_access","world.anytime_combat","world.riot","world.factions"}){
        check(std::ranges::count_if(rows,[&](const auto& row){return row.shortcut==id && row.run;})==1,id);
    }
    auto mapChecked=[](const char* expected){
        return std::ranges::any_of(rows,[&](const auto& row){return row.label=="地图全开" && row.value==expected;});
    };
    check(mapChecked("[ ]"),"full map defaults off");
    choose("地图全开");
    check(selected.action==Action::MapReveal && selected.value==1 && recent.front()=="world.map_reveal",
          "full map uses world toggle and recent");
    world.mapReveal=true;key(0);
    check(mapChecked("[✓]"),"full map reads back world state");
    choose("地图全开");
    check(selected.action==Action::MapReveal && selected.value==0,"disable full map");
    world.mapReveal=false;key(0);
    check(mapChecked("[ ]"),"full map unchecked again");
    choose("任意建筑可进");
    check(selected.action==Action::BuildingAccess && selected.value==1 && recent.front()=="world.building_access",
          "nearby entrance toggle in standalone and recent");
    choose("世界车辆速度倍率");choose("自定义倍率（1–1000）");
    key(VK_DELETE);key('7');key(VK_OEM_PERIOD);key('5');key(VK_RETURN);
    check(!editing && selected.action==Action::WorldTrafficMultiplier && selected.x==7.5f,
          "standalone custom speed supports typed decimals");
    while(stack.size()>1)key(VK_BACK);
    // Use the real keyboard path, including the on-disk mixed history and live
    // checkbox values. This profile is CTest's isolated catalog copy.
    static int localGod{},sharedGod{};
    victory_game_api fake{};
    fake.struct_size=sizeof(fake);
    fake.god_mode=[](){return localGod;};
    fake.set_god_mode=[](int on){localGod=on;return VICTORY_GAME_OK;};
    fake.wanted_mode=[](){return VICTORY_WANTED_NORMAL;};
    shareGod=[](int on){sharedGod=on;};
    game=&fake;
    const auto home=[](){while(stack.size()>1)key(VK_BACK);};
    auto rowWith=[](std::string_view label)->const Row&{
        for(const auto& row:rows)if(row.label==label)return row;
        throw std::runtime_error(std::string(label));
    };
    choose("玩家选项");
    const auto beforeFailure=recent;
    world.ready=false;choose("复制钥匙 · 车辆归属");
    check(recent==beforeFailure,"rejected command absent from history");
    world.ready=true;choose("格斗王模式");world.simplifiedMelee=true;
    choose("复制钥匙 · 车辆归属");world.keyClone=true;
    choose("小游戏自动成功");world.minigameSuccessBound=world.minigameSuccess=true;
    choose("玩家无敌");check(localGod && sharedGod && manualGod,"manual god protects both");
    home();choose("世界选项");choose("所有人暴动");world.worldRiot=true;
    choose("安全屋完好");world.intactSafehouses=true;
    home();choose("玩家选项");choose("玩家能力与通缉");choose("无限耐力");
    world.featureSettings[unsigned(Feature::Stamina)]=1;
    choose("奔跑速度");choose("2×");
    world.featureSettings[unsigned(Feature::Run)]=200;
    home();choose("最近使用");
    check(rows.front().label=="奔跑速度" && rows.front().value=="2×","latest setting links to original editor");
    check(rowWith("无限耐力").value=="开" && rowWith("所有人暴动").value=="[✓]" &&
          rowWith("安全屋完好").value=="[✓]" && rowWith("格斗王模式").value=="[✓]" &&
          rowWith("小游戏自动成功").value=="[✓]" && rowWith("复制钥匙 · 车辆归属").value=="[✓]" &&
          rowWith("玩家无敌").value=="[✓] 双主角","live state of recent toggles");
    rowWith("世界车辆速度倍率");
    const auto historyCount=recent.size();
    choose("格斗王模式");
    check(selected.action==Action::SimplifiedMelee && !selected.value && recent.size()==historyCount &&
          rows.front().label=="格斗王模式" && stack.back().cursor==0,"repeat promotes without duplicate");
    world.simplifiedMelee=false;key(0);
    check(rows.front().value=="[ ]","history reads actual state, not saved on flag");
    check(cheat_menu_set_form_god_mode(1),"form god active");
    choose("玩家无敌");
    check(!manualGod && localGod && !sharedGod,"form mode does not leak to partner");
    check(cheat_menu_set_form_god_mode(0) && !localGod,"last god source releases");
    choose("无限耐力");
    check(selected.action==Action::NativeFeature && selected.key==unsigned(Feature::Stamina) && !selected.value,
          "native toggle uses latest snapshot");
    choose("奔跑速度");
    check(stack.back().page==Page::FeatureChoices,"setting opens original editor from history");
    key(VK_BACK);
    remember(models.front().key);remember(1);
    const auto savedRecent=recent;
    recent.clear();loadSettings();
    check(recent==savedRecent && recent.front()==hex(1),"options and legacy model/event IDs round trip");
    key(0);rowWith(models.front().label);rowWith("罪恶都市穿越 · Malibu");rowWith("玩家无敌");
    choose("世界车辆速度倍率");check(stack.back().page==Page::WorldSpeed,"recent editor preserves input context");
    home();
    static int jam{};
    fake.jam_guns=[](){return jam;};
    fake.set_jam_guns=[](int enabled){jam=enabled;return VICTORY_GAME_OK;};
    choose("世界选项");choose("NPC 枪械卡壳");check(jam==1,"NPC jam enabled via native F5");
    choose("NPC 枪械卡壳");check(!jam,"NPC jam reversible");
    home();game=nullptr;shareGod=nullptr;
    world.worldRiot=world.intactSafehouses=world.keyClone=world.minigameSuccess=false;
    world.featureSettings[unsigned(Feature::Stamina)]=world.featureSettings[unsigned(Feature::Run)]=0;
    submit=nullptr;world.ready=false;
    static_assert(withinStoryHours(23,19,6) && withinStoryHours(0,19,6) && !withinStoryHours(12,19,6));
    static_assert(withinStoryHours(8,8,18) && !withinStoryHours(18,8,18) && withinStoryHours(12,-1,-1));
    choose("召唤人物");
    key(VK_RETURN);for(char k:std::string("KENT"))key(k);key(VK_RETURN);
    check(shows("肯特·保罗 Kent Paul"),"typed model search");
    key(VK_DOWN);key(VK_DOWN);key(VK_DOWN);key(VK_RETURN);check(shows("现场预览")&&shows("召唤到面前"),"model operations");
    key(VK_RETURN);check(message.find("故事世界未就绪")!=std::string::npos,"offline denial");
    key(VK_F5);check(!open,"F5 did not close the trainer");

    // The merged UI may run on another fiber. It receives snapshots and submits page commands to the host.
    leonida::Page shared{};
    const auto read=[&]{
        check(leonida_menu_read(leonida::abi,leonida::MenuOpen|leonida::LocalPage,&shared,sizeof(shared))==1,"bridge read");
    };
    const auto send=[&](leonida::Input input){
        check(leonida_menu_submit(leonida::abi,&input,sizeof(input))==1,"bridge command");
        key(0);read();
    };
    const auto rowIndex=[&](std::string_view label){
        for(unsigned i=0;i<shared.count;++i)if(shared.rows[i].label==label)return i;
        throw std::runtime_error(std::string(label));
    };
    const auto select=[&](std::string_view label){send({shared.revision,leonida::Command::Select,rowIndex(label)});};
    submit=recordShortcut;world.ready=true;world.nativeFeatureCount=featureCount;
    check(leonida_menu_read(leonida::abi,0,&shared,sizeof(shared))==1,"closed merged menu");
    key(VK_NUMPAD9);
    check(shortcuts==4 && selected.key==unsigned(Feature::Boost),"closed merged menu allows shortcuts");
    read();key(VK_ADD);check(shortcuts==4,"open merged menu owns keypad input");
    submit=nullptr;world.ready=false;
    read();key(VK_F5);
    check(mergedMenu && !open && cheat_menu_captures_input(),"single F5 owner");
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::Player)});
    check(shared.ready && !shared.canBack,"player shortcut");
    select("无条件切换主角");select(heroKeysLabel);
    check(heroShortcutEnabled && std::string_view(shared.rows[rowIndex(heroKeysLabel)].value)=="[✓]",
          "merged player page reports the same checkbox");
    select(heroKeysLabel);send({shared.revision,leonida::Command::Back,0});
    check(rowIndex("小游戏自动成功")==rowIndex("复制钥匙 · 车辆归属")+1,"minigame toggle under key clone");
    rowIndex("人物基础属性");
    check(std::none_of(shared.rows,shared.rows+shared.count,[](const auto& row){
        return std::string_view(row.label)=="玩家无敌";
    }),"duplicate player action");
    check(std::string_view(shared.rows[rowIndex("格斗王模式")].value)=="[ ]","melee starts disabled");
    // A fresh Darner session must not depend on opening Fitness or Key Clone first.
    victory_mod_host_api testHost{};
    testHost.log=[](victory_mod_log_level,const char*){};
    testHost.title_base=[](){return uintptr_t{0x140000000};};
    host=&testHost;
    bindTitleImage=[](uintptr_t image){publishedImage=image;};
    submit=[](const Request* r){
        check(publishedImage==0x140000000,"publish the mapped image before the first melee submission");
        selected=*r;
        return 1;
    };
    world.ready=true;
    select("格斗王模式");
    check(selected.action==Action::SimplifiedMelee && selected.value==1,"enable melee from player options");
    world.simplifiedMelee=true;
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::Player)});
    check(std::string_view(shared.rows[rowIndex("格斗王模式")].value)=="[✓]","melee shows active state");
    select("格斗王模式");
    check(selected.action==Action::SimplifiedMelee && selected.value==0,"disable melee from player options");
    world.simplifiedMelee=false;
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::Home)});
    select("最近使用");
    check(std::string_view(shared.rows[rowIndex("格斗王模式")].value)=="[ ]","merged history refresh");
    select("格斗王模式");
    check(selected.action==Action::SimplifiedMelee && selected.value==1,"merged recent action");
    host=nullptr;bindTitleImage=nullptr;titleImageBound=false;
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::Home)});
    world.nativeFeatureCount=static_cast<uint32_t>(featureCount);
    submit=[](const Request* r){selected=*r;return 1;};world.ready=true;
    select("世界选项");
    constexpr auto homesLabel="安全屋完好";
    check(std::string_view(shared.rows[rowIndex(homesLabel)].value)=="[ ]","safehouses default off");
    select(homesLabel);
    check(selected.action==Action::IntactSafehouses && selected.value==1,"enable intact safehouses");
    world.intactSafehouses=true;
    bridgeUpdated=0;key(0);read();
    check(std::string_view(shared.rows[rowIndex(homesLabel)].value)=="[✓]","safehouses reflect the runtime");
    select(homesLabel);
    check(selected.action==Action::IntactSafehouses && selected.value==0,"disable intact safehouses");
    world.intactSafehouses=false;
    constexpr auto entryLabel="任意建筑可进";
    check(std::string_view(shared.rows[rowIndex(entryLabel)].value)=="[ ]","building access defaults off");
    select(entryLabel);
    check(selected.action==Action::BuildingAccess && selected.value==1,"enable building access independently");
    world.buildingAccess=true;world.worldRiot=true;
    bridgeUpdated=0;key(0);read();
    check(std::string_view(shared.rows[rowIndex(entryLabel)].value)=="[✓]" &&
          std::string_view(shared.rows[rowIndex(homesLabel)].value)=="[ ]","entry and riot without safehouse changes");
    select(entryLabel);
    check(selected.action==Action::BuildingAccess && selected.value==0,"disable building access");
    world.buildingAccess=world.worldRiot=false;
    bridgeUpdated=0;key(0);read();
    constexpr auto combatLabel="随时可自由活动";
    check(std::string_view(shared.rows[rowIndex(combatLabel)].value)=="[ ]","combat default off");
    select(combatLabel);
    check(selected.action==Action::AnytimeCombat && selected.value==1,"enable combat independently");
    world.anytimeCombat=true;
    bridgeUpdated=0;key(0);read();
    check(std::string_view(shared.rows[rowIndex(combatLabel)].value)=="[✓]","combat readback");
    select(combatLabel);
    check(selected.action==Action::AnytimeCombat && selected.value==0,"disable combat");
    world.anytimeCombat=false;
    constexpr auto riotLabel="所有人暴动";
    constexpr auto riotMode="　暴动阵营";
    check(rowIndex(riotMode)==rowIndex(riotLabel)+1 && world.riotFriendlyFaction &&
          std::string_view(shared.rows[rowIndex(riotLabel)].value)=="[ ]","riot defaults off with friends");
    select(riotMode);
    check(std::string_view(shared.rows[rowIndex("包含友方阵营")].value)=="[✓]","friendly side selected");
    select("不包含友方阵营");
    check(selected.action==Action::RiotFriendlyFaction && selected.value==0,"choose free for all before enabling");
    world.riotFriendlyFaction=false;
    send({shared.revision,leonida::Command::Back});
    check(std::string_view(shared.rows[rowIndex(riotMode)].value)=="不包含友方阵营 ›","mode visible in world menu");
    select(riotLabel);
    check(selected.action==Action::WorldRiot && selected.value==1,"enable riot");
    world.worldRiot=true;
    bridgeUpdated=0;key(0);read();
    check(std::string_view(shared.rows[rowIndex(riotLabel)].value)=="[✓]","riot reflects runtime state");
    select(riotMode);
    select("包含友方阵营");
    check(selected.action==Action::RiotFriendlyFaction && selected.value==1,"restore friendly side while active");
    world.riotFriendlyFaction=true;
    send({shared.revision,leonida::Command::Back});
    select(riotLabel);
    check(selected.action==Action::WorldRiot && selected.value==0,"disable riot");
    world.worldRiot=false;
    constexpr auto disarmLabel="所有人没有武器（仅 NPC）";
    check(std::string_view(shared.rows[rowIndex(disarmLabel)].value)=="[ ]","world disarm is off by default");
    select(disarmLabel);
    check(selected.action==Action::WorldDisarm && selected.value==1,"world disarm checkbox enables the runtime effect");
    world.worldDisarmed=true;
    bridgeUpdated=0;key(0);read();
    check(std::string_view(shared.rows[rowIndex(disarmLabel)].value)=="[✓]","world disarm uses the actual runtime state");
    select(disarmLabel);
    check(selected.action==Action::WorldDisarm && selected.value==0,"world disarm checkbox disables the effect");
    world.worldDisarmed=false;
    select("NPC 装备重武器（RPG）");
    check(selected.action==Action::WorldHeavyWeapons && selected.value==1,"world heavy weapons checkbox dispatches");
    select("世界车辆速度倍率");
    select("100×");
    check(selected.action==Action::WorldTrafficMultiplier && selected.x==100.f,"traffic speed has a 100x preset");
    select("1000×");
    check(selected.x==1000.f,"traffic speed has a 1000x preset");
    leonida::Input speedInput{shared.revision,leonida::Command::Search,rowIndex("自定义倍率（1–1000）")};
    std::strcpy(speedInput.text,"2.5");send(speedInput);
    check(selected.action==Action::WorldTrafficMultiplier && selected.x==2.5f,"custom decimal reaches the game");
    speedInput.revision=shared.revision;
    std::strcpy(speedInput.text,"1001");send(speedInput);
    check(selected.x==2.5f,"out-of-range multiplier does not dispatch");
    select("恢复原速（1×）");
    check(selected.x==1.f,"traffic speed can be reset");
    traffic::SpeedSample motion{};
    using SpeedUpdate=traffic::SpeedUpdate;
    check(traffic::updateSpeed(motion,0.f,100.f,100,false)==SpeedUpdate::None,"stopped vehicles stay stopped");
    check(traffic::updateSpeed(motion,0.25f,100.f,116,false)==SpeedUpdate::Apply && motion.target==25.f,
          "moving below the old threshold gets the full speed in the first tick");
    check(traffic::updateSpeed(motion,25.f,100.f,132,false)==SpeedUpdate::Reached &&
          traffic::updateSpeed(motion,25.f,100.f,148,false)==SpeedUpdate::None,"verified vehicle boost does not compound");
    check(traffic::updateSpeed(motion,0.25f,100.f,164,false)==SpeedUpdate::Apply && motion.target==25.f,
          "vehicles return to the target after the game overwrites a successful boost");
    check(traffic::updateSpeed(motion,25.f,1000.f,180,false)==SpeedUpdate::Apply && motion.target==250.f,
          "changing a running vehicle to 1000x keeps its unmodified start speed");
    for(uint64_t now=196;now<=1800;now+=16){
        check(traffic::updateSpeed(motion,0.25f,1000.f,now,false)==SpeedUpdate::Apply && motion.target==250.f,
              "stock-speed readback is corrected every tick regardless of previous misses");
    }
    check(traffic::updateSpeed(motion,200.f,1000.f,1820,true)==SpeedUpdate::None &&
          traffic::updateSpeed(motion,5.f,1000.f,1840,true)==SpeedUpdate::None &&
          traffic::updateSpeed(motion,5.f,1000.f,1856,false)==SpeedUpdate::Apply && motion.target==250.f,
          "braking yields and releasing the brakes does not multiply residual boost");
    check(traffic::updateSpeed(motion,0.f,1000.f,1872,false)==SpeedUpdate::None &&
          traffic::updateSpeed(motion,0.5f,1000.f,1888,false)==SpeedUpdate::Apply && motion.target==500.f,
          "a new start after stopping uses the new measured speed immediately");
    check(traffic::updateSpeed(motion,500.f,1000.f,4800,false)==SpeedUpdate::Reached && motion.target==500.f,
          "a sampling gap does not multiply a still-moving vehicle's boosted readback");
    traffic::SpeedSample slowRoll{};
    check(traffic::updateSpeed(slowRoll,0.02f,1.01f,4800,false)==SpeedUpdate::Apply,
          "small custom multipliers still apply to creeping vehicles");
    check(traffic::usesBrakePedal(2.f,false,true) && traffic::usesBrakePedal(-2.f,true,false) &&
          !traffic::usesBrakePedal(-2.f,false,true),"reverse throttle is not treated as a brake pedal");
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::VehicleTravel)});
    check(std::string_view(shared.title)=="原车与乘客传送","original vehicle travel shortcut");
    rowIndex("返回出发地点");
    select("剧情快速传送");
    rowIndex("安全屋");rowIndex("特殊剧情地点");rowIndex("彩蛋位置");
    const QuickTravelCatalog destinations(events().highlights);
    check(destinations.at(QuickGroup::Community).size()==1414,"all community map points");
    check(destinations.at(QuickGroup::Safehouses).size()==5,"all five chapter safehouses");
    const auto& tower=destinations.at(QuickGroup::Safehouses).back();
    check(tower.target==TravelTarget::StoryPosition && tower.z>9.f && tower.z<10.f &&
          tower.x<-28.f && tower.y<-939.f,"tower uses the original real-estate lobby");
    const auto& startupSites=destinations.at(QuickGroup::MainStory);
    for(const auto& event:catalogEvents){
        const auto& d=event.record;
        if(event.type!=0x303B6E25 || std::max(std::abs(d.x),std::abs(d.y))<=10.f)continue;
        char id[10];std::snprintf(id,sizeof(id),"%08X",d.name);
        check(std::ranges::any_of(startupSites,[&](const auto& place){
            return place.aliases.find(id)!=std::string::npos;
        }),"all native main-story records with a world position are searchable");
    }
    select("特殊剧情地点");select("主线任务地点");select("下一页");
    check(stack.back().batch==1,"quick travel mission pagination");
    send({shared.revision,leonida::Command::Back});
    send({shared.revision,leonida::Command::Back});
    select("安全屋");
    check(shared.count==5,"quick travel safehouse menu");
    submit=[](const Request* r){selected=*r;return 1;};world.ready=true;
    select("第 2 章 · 星光汽车旅馆 Starlet Motel");
    check(selected.action==Action::GoTo && selected.value==static_cast<int>(TravelTarget::StoryPosition) &&
          selected.x < -5300.f && selected.z>60.f,"native safehouse uses the original 3D position");
    send({shared.revision,leonida::Command::Back});
    select("搜索全部地点");
    leonida::Input placeSearch{shared.revision,leonida::Command::Search,rowIndex("搜索地点、原版名称或哈希")};
    std::strcpy(placeSearch.text,"Marbelle");send(placeSearch);
    select("闹鬼酒店 · Marbelle Hotel");
    check(selected.action==Action::GoTo && selected.value==static_cast<int>(TravelTarget::MapGround) &&
          selected.x < -645.f && selected.x > -660.f,"zero-height native point requests ground resolution only");
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::VehicleTravel)});
    select("剧情快速传送");select("彩蛋位置");select("经典彩蛋地点");
    select("罪恶都市穿越 · Malibu 反应堆入口");
    check(selected.action==Action::GoTo && selected.value==static_cast<int>(TravelTarget::StoryPosition) &&
          selected.x<-1580.f && selected.z==8.f,"Malibu quick travel goes to the reactor without starting the event");
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::Home)});
    const leonida::Input stale{shared.revision,leonida::Command::Select,rowIndex("彩蛋或随机事件")};
    select("彩蛋或随机事件");
    check(!leonida_menu_submit(leonida::abi,&stale,sizeof(stale)),"reject stale selection");
    select("浏览与搜索全部原版内容");
    select("InteractiveEvent");
    check(shared.pages==1,"native catalog pagination remains in a single bridge page");
    rowIndex("下一页");
    send({shared.revision,leonida::Command::Back});
    leonida::Input search{shared.revision,leonida::Command::Search,rowIndex("搜索名称、事件组或哈希")};
    std::strcpy(search.text,"Malibu");send(search);
    check(eventQuery=="Malibu","bridge search reaches original catalog");
    send({shared.revision,leonida::Command::Back});
    select(events().labels[events().shortcuts.at(1)]);
    const auto close=shared.closeRequest;
    submit=[](const Request* r){selected=*r;return 1;};world.ready=true;
    select("开始触发");
    check(selected.action==Action::Event && selected.value==catalogBase+int(events().shortcuts.at(1)) &&
          shared.closeRequest==close+1,"merged menu starts native event and requests close");

    world.characterRules.profile.available=(1u<<std::size(character::ratings))-1;
    world.profileLevel[0]=5;
    world.characterRules.relationship={45,22,69,100,true,false,false};
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::Home)});
    select("犯罪档案与击杀");
    select("编辑犯罪档案");
    select("杰森");
    check(std::string_view(shared.rows[rowIndex("冷酷")].value)=="当前","marks the game's current rating");
    rowIndex("疯狂 · 警告 2");
    select("不可救药");
    check(selected.action==Action::ProfileSelect && selected.key==0 &&
          selected.value>=0 && selected.value<static_cast<int>(std::size(character::ratings)) &&
          character::ratings[selected.value].condition==3,"profile requests a native catalog entry for one character");
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::Player)});
    select("人物基础属性");
    select("杰森与露西娅 · 关系");
    select("编辑关系分数");
    check(rowIndex("22")<rowIndex("69"),"relationship uses current story bounds");
    select("61");
    check(selected.action==Action::RelationshipSet && selected.key==0 && selected.value==61,"exact relationship value");
    send({shared.revision,leonida::Command::Back});
    world.characterRules.relationship.locked=true;
    key(0);read();
    select("编辑完整分数范围");
    select("0");
    check(selected.action==Action::RelationshipSet && selected.key==1 && selected.value==0,"full range edit is explicit");

    world.missionBranchesBound=true;
    const auto missionMenu=static_cast<unsigned>(leonida::Section::MissionSelection);
    send({0,leonida::Command::Open,missionMenu});
    check(std::string_view(shared.title)=="任务选择","mission shortcut opens selector");
    select("当前任务分支预选");
    check(shared.count==1 && shared.rows[0].kind==leonida::RowKind::Info,"no branch offered in free roam");
    send({shared.revision,leonida::Command::Back});
    select("搜索全部任务");
    leonida::Input missionSearch{shared.revision,leonida::Command::Search,rowIndex("搜索任务、原版标识或路线")};
    std::strcpy(missionSearch.text,"BAN_FINAL");send(missionSearch);
    select("第三章 · 银行劫案");
    auto launchedClose=shared.closeRequest;
    select("完美撤离 · 妮可存活");
    const auto* bankMission=catalogEvent(selected.value);
    check(bankMission && bankMission->record.name==0xE9816D77 && selected.action==Action::MissionLaunch &&
          selected.key==(mission::routeSelection|0x4BDE00C1ull) && shared.closeRequest==launchedClose+1,
          "the selector launches the bank mission with a route from free roam");
    select("开始任务");
    check(selected.action==Action::MissionLaunch && !selected.key,"default mission uses the original flow");
    send({0,leonida::Command::Open,missionMenu});
    select("搜索全部任务");
    missionSearch={shared.revision,leonida::Command::Search,rowIndex("搜索任务、原版标识或路线")};
    std::strcpy(missionSearch.text,"BIL_FINALE_M");send(missionSearch);
    select("路的尽头");select("孟德斯线路 · BIL_FINALE_M");
    select("孟德斯背叛 · 沼泽鳄鱼片尾");
    check(selected.action==Action::MissionLaunch && catalogEvent(selected.value)->record.name==0xF8FB7ACC &&
          selected.key==(mission::routeSelection|0xDFC8514Full),"finale uses its own original variant entry");
    const auto& groups=missionGroups();
    size_t allEntries=0;
    bool hasRealChoice=false;
    for(const auto& group:groups)for(const auto index:group.entries){
        ++allEntries;
        const auto& original=catalogEvents[index];
        if(original.record.name==0x7ACF21D1)hasRealChoice=mission::choices(original).size()==2;
    }
    check(allEntries==std::ranges::count_if(catalogEvents,mission::selectable),"all native mission records enter the selector");
    check(hasRealChoice,"original conditional output ports are preserved");
    world.activeMission={0x73E0C081,37,0xF49E594E,0,true};
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::Home)});
    check(rowIndex("任务选择")==rowIndex("彩蛋或随机事件")+1,"mission selector follows events");
    select("任务选择");select("当前任务分支预选");
    const auto armedClose=shared.closeRequest;
    select("1 · 完美撤离 · 妮可存活");
    check(selected.action==Action::MissionBranch && selected.key==0x73E0C0814BDE00C1ull &&
          selected.value==37 && armedClose==shared.closeRequest,"branch is preselected without closing the menu");
    world.activeMission={0xDE343EEE,38,0x92A0F5C1,0,true};
    send({0,leonida::Command::Open,missionMenu});select("当前任务分支预选");
    select("3 · 孟德斯背叛 · 沼泽鳄鱼片尾");
    check(selected.action==Action::MissionBranch && selected.key==0xDE343EEEDFC8514Full &&
          selected.value==38,"finale exposes the native cross-script handoff");
    world.activeMission={0x12345678,39,0xF49E594E,0,true};
    send({0,leonida::Command::Open,missionMenu});select("当前任务分支预选");
    rowIndex("当前任务暂无已定位的分支");

    static int64_t bankAddition=-1;
    static int bankMaximum=-1;
    static int64_t bankSet=-1;
    victory_game_api mockApi{};
    mockApi.struct_size=sizeof(mockApi);
    mockApi.buckme_account=[](victory_buckme_account* out){*out={125,100000,100000};return VICTORY_GAME_OK;};
    mockApi.add_buckme=[](int64_t amount,int maximum){bankAddition=amount;bankMaximum=maximum;return VICTORY_GAME_PENDING;};
    mockApi.set_buckme=[](int64_t amount){bankSet=amount;return VICTORY_GAME_PENDING;};
    mockApi.buckme_result=[](int64_t*,int64_t*){return VICTORY_GAME_PENDING;};
    game=&mockApi;
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::BuckMe)});
    check(std::string_view(shared.title)=="BuckMe 银行","bank shortcut");
    check(std::string_view(shared.rows[rowIndex("当前账户上限")].value)=="100000","displays the actual checking tier");
    check(shared.rows[rowIndex("自定义余额")].kind==leonida::RowKind::Amount,"custom amount opens text entry");
    select("最大金额");
    check(bankAddition==0 && bankMaximum==1 && pendingBuckMe,"maximum queues a bank operation");
    select("增加 1000");
    check(bankAddition==0 && bankMaximum==1,"pending bank operation cannot be resubmitted");
    pendingBuckMe=false;
    auto enterAmount=[&](const char* value){
        leonida::Input amount{shared.revision,leonida::Command::SetAmount,rowIndex("自定义余额")};
        std::strcpy(amount.text,value);
        send(amount);
    };
    enterAmount("9223372036854775808");
    enterAmount("-1");
    check(bankSet==-1 && !pendingBuckMe,"invalid text cannot submit an inventory write");
    enterAmount("0");
    check(bankSet==0 && pendingBuckMe,"zero is an absolute balance");
    pendingBuckMe=false;
    enterAmount("50000");
    check(bankSet==50000 && pendingBuckMe,"typed amount is sent as an absolute balance");
    game=nullptr;pendingBuckMe=false;
    send({0,leonida::Command::Open,static_cast<unsigned>(leonida::Section::Home)});
    select("最近使用");
    rowWith("BuckMe 银行");
    rowWith("当前任务分支预选");
    rowWith("第 2 章 · 星光汽车旅馆 Starlet Motel");
    rowWith("罪恶都市穿越 · Malibu 反应堆入口");
    rowWith("　暴动阵营");
    check(!pendingBuckMe,"history never resubmits money edits");
    const auto beforeRecent=recent;
    recent={"fitness.0xFFFFFFFFFFFFFFFF","physique.0x00000000F0000000","feature.0xFFFFFFFFFFFFFFFF",
            "mission.invalid","site.invalid","place.missing","event.missing","unknown"};
    page();
    check(rows.size()==1 && rows.front().label=="暂无记录","stale history cannot create invalid actions");
    recent=beforeRecent;
    for(unsigned i=0;i<recentLimit+3;++i)remember(hex(models.at(i).key));
    check(recent.size()==recentLimit && recent.front()==hex(models.at(recentLimit+2).key),
          "history bounded and most recently used first");
    return 0;
}
