namespace worldDisarm {
constexpr auto defaultRemoveReason=static_cast<uint32_t>(shvi::sdk::EngineHash("DEFAULT"));
constexpr auto rpg=static_cast<uint32_t>(shvi::sdk::EngineHash("WEAPONSPEC_LAUNCHED_RPG_DEFAULT"));
static_assert(rpg==0x1FEF3CBDu);
std::vector<Ref> peds;
size_t cursor{};
uint64_t nextScan{};
struct Armament {uint64_t lastSeen{},next{},pin{},pinUntil{};unsigned attempts{};bool equipped{};};
std::map<std::pair<uint64_t,uint64_t>,Armament> armaments;
struct Hands {
    Ref ped{};
    pedFlags::Override firing,switching;
    uint64_t seen{};
    void restore(){
        if(!exists(ped))return;
        switching.restore(ped,pedFlags::blockWeaponSwitching);
        firing.restore(ped,pedFlags::blockWeaponFire);
    }
};
std::map<std::pair<uint64_t,uint64_t>,Hands> hands;
uint64_t sweep{},nextReport{},nextPartner{};
struct Report {
    unsigned checked{},switched{},empty{},armed{},unknown{},blocked{};
    int partner{-1};
} report;
void onPlayerChange(Ref current){
    if(auto it=hands.find({current.lo,current.hi});it!=hands.end()){
        it->second.restore();
        hands.erase(it);
    }
    peds.clear();cursor=0;nextScan=nextPartner=nextReport=0;
}
void clearHands(){
    for(auto& [_,h]:hands)h.restore();
    hands.clear();nextPartner=nextReport=0;report={};
}

void release(Armament& loadout){
    if(loadout.pin)shvi::script_object_unpin(loadout.pin);
    loadout.pin=0;
}
void clearArmaments(){
    for(auto& [_,loadout]:armaments)release(loadout);
    armaments.clear();
}
void reset(){
    state.worldDisarmed=false;
    state.worldHeavyWeapons=false;
    peds.clear();
    clearHands();
    clearArmaments();
    cursor=0;nextScan=0;
}

void set(bool enable){
    if(!enable){state.worldDisarmed=false;clearHands();say("已恢复 NPC 自主装备。");return;}
    if(!SHVI_API_HAS(shvi::api(),world_get_all) || !pedFlags::available() ||
       !shvi::native_exists("_GET_DEFAULT_UNARMED_WEAPON_HASH") ||
       !shvi::native_exists("GET_CURRENT_PED_WEAPON") || !shvi::native_exists("SET_CURRENT_PED_WEAPON") ||
       !shvi::native_exists("_HIDE_PED_WEAPONS") || !shvi::native_exists("VI_GET_SECONDARY_PLAYER_PED")){
        say("当前游戏版本缺少人物武器或世界人物接口。");return;
    }
    if(shvi::world_get_all(SHVI_ENTITY_PED,nullptr,0)<0){say("当前无法读取世界人物，请稍后重试。");return;}
    reset();
    state.worldDisarmed=true;
    say("已开启解除武装，仅保留当前操控角色的装备。");
}

void setHeavy(bool enable){
    if(!enable){state.worldHeavyWeapons=false;clearArmaments();say("已停止向 NPC 发放重武器。");return;}
    const auto* api=shvi::api();
    if(!SHVI_API_HAS(api,script_object_unpin) || !api->script_function_call || !api->script_object_pin ||
       !api->script_object_unpin ||
       !shvi::native_exists("IS_PED_CARRYING_WEAPON") || !n::IS_WEAPON_VALID(rpg) ||
       shvi::world_get_all(SHVI_ENTITY_PED,nullptr,0)<0){
        say("当前故事世界无法使用 NPC 的原版 RPG 发放接口。");return;
    }
    reset();
    state.worldHeavyWeapons=true;
    say("已开启 NPC 原版 RPG，解除武装已关闭。");
}

uint32_t currentHand(Ref ped,int slot){
    alignas(16) uint64_t result[2]{};
    if(!n::GET_CURRENT_PED_WEAPON(ped,shvi_p2u(result),slot,false))return 0;
    return static_cast<uint32_t>(result[0]);
}
void disarmNpc(Ref ped,bool isPartner,bool count=true){
    if(same(ped,player) || !exists(ped) || !n::IS_PED_HUMAN(ped) || n::IS_PED_DEAD_OR_DYING(ped,false))return;
    auto& h=hands[{ped.lo,ped.hi}];
    if(!isPartner && h.seen==sweep)return;
    h.ped=ped;h.seen=sweep;
    // Match the story's holster + unarmed sequence (0E8E47D1). Removing
    // "best in inventory" misses equipped items and can erase partner gear.
    constexpr uint32_t fallback=0x5595784Fu;
    const auto unarmed=n::_GET_DEFAULT_UNARMED_WEAPON_HASH(ped);
    const auto armed=[unarmed](uint32_t item){return item && item!=unarmed && item!=fallback;};
    // The story checks slots 0 and 1 independently. An unreadable hand
    // cannot count as a confirmed unarmed actor.
    uint32_t held[]{currentHand(ped,0),currentHand(ped,1)};
    const bool blocked=h.firing.set(ped,pedFlags::blockWeaponFire,true);
    const bool requested=armed(held[0]) || armed(held[1]);
    if(requested){
        h.switching.set(ped,pedFlags::blockWeaponSwitching,false);
        n::_HIDE_PED_WEAPONS(ped,2,true);
        for(int slot=0;slot<2;++slot){
            if(armed(held[slot]))
                n::SET_CURRENT_PED_WEAPON(ped,unarmed?unarmed:fallback,true,slot,false,false,4);
        }
        held[0]=currentHand(ped,0);held[1]=currentHand(ped,1);
    }
    const bool stillArmed=armed(held[0]) || armed(held[1]);
    const bool empty=held[0] && held[1] && !stillArmed;
    if(empty)h.switching.set(ped,pedFlags::blockWeaponSwitching,true);
    if(isPartner)report.partner=stillArmed?0:empty?1:-1;
    if(!count)return;
    ++report.checked;
    if(blocked)++report.blocked;
    if(requested && empty)++report.switched;
    if(empty)++report.empty;
    else if(stillArmed)++report.armed;
    else ++report.unknown;
}
void finishSweep(uint64_t now){
    for(auto it=hands.begin();it!=hands.end();){
        if(it->second.seen==sweep){++it;continue;}
        it->second.restore();it=hands.erase(it);
    }
    if(now<nextReport)return;
    char line[220];
    snprintf(line,sizeof(line),"F5 disarm checked=%u switched=%u unarmed=%u stillArmed=%u unreadable=%u fireBlocked=%u partnerUnarmed=%d",
        report.checked,report.switched,report.empty,report.armed,report.unknown,report.blocked,report.partner);
    shvi::api()->log(line);nextReport=now+5000;
}

void armNpc(Ref ped,uint64_t now,unsigned& grants){
    auto& loadout=armaments[{ped.lo,ped.hi}];
    loadout.lastSeen=now;
    if(loadout.pin && now>=loadout.pinUntil)release(loadout);
    if(!loadout.pin && now<loadout.next)return;
    if(n::IS_PED_CARRYING_WEAPON(ped,rpg)){
        release(loadout);
        if(!loadout.equipped)n::SET_CURRENT_PED_WEAPON(ped,rpg,true,0,false,false,4);
        const auto ammo=n::GET_PED_AMMO_TYPE_FROM_WEAPON(ped,rpg);
        if(ammo && n::GET_PED_AMMO_BY_TYPE(ped,ammo)<8)n::SET_PED_AMMO_BY_TYPE(ped,ammo,8,0);
        loadout.equipped=true;loadout.attempts=0;loadout.next=now+1500;
        return;
    }
    if(loadout.pin || !grants)return;
    if(hasOwner && preferOwner && !hasOwner()){preferOwner();return;}
    --grants;
    loadout.equipped=false;
    loadout.next=now+(++loadout.attempts%3==0?20000:2000);
    if(n::HAS_PED_GOT_WEAPON(ped,rpg,0,false)){
        n::SET_CURRENT_PED_WEAPON(ped,rpg,true,0,false,false,4);
        return;
    }
    // Retail game-services wrapper provides the right VM task type. Use the
    // game's pickup/equip behavior, replacing a full slot without spawning a drop.
    const uint64_t args[19]{ped.lo,ped.hi,rpg,1,0xFFFFFFFFu,0,defaultRemoveReason,0,0,1,0,0,0,0,0,0,0,0,2};
    uint64_t task{};
    if(shvi::script_function_call(0x08D17348u,0x078366u,args,static_cast<uint32_t>(std::size(args)),&task,1)==SHVI_OK && task){
        if(shvi::script_object_pin(task,&loadout.pin)==SHVI_OK)loadout.pinUntil=now+2000;
    }
}

void tick(uint64_t now){
    if(state.worldHeavyWeapons && !n::IS_GAMEPLAY_CAM_RENDERING())return;
    const auto partner=n::VI_GET_SECONDARY_PLAYER_PED();
    if(state.worldDisarmed && now>=nextPartner && (cursor<peds.size() || now<nextScan)){
        disarmNpc(partner,true,false);nextPartner=now+120;
    }
    if(cursor>=peds.size()){
        if(now<nextScan)return;
        nextScan=now+(state.worldDisarmed?180:350);
        const int count=shvi::world_get_all(SHVI_ENTITY_PED,nullptr,0);
        if(count<0){peds.clear();cursor=0;return;}
        peds.resize(count);
        const int total=count?shvi::world_get_all(SHVI_ENTITY_PED,peds.data(),count):0;
        if(total<0){peds.clear();cursor=0;return;}
        peds.resize(std::clamp(total,0,count));
        cursor=0;
        if(state.worldDisarmed){
            ++sweep;report={};
            disarmNpc(partner,true);nextPartner=now+120;
        }
        if(state.worldHeavyWeapons){
            for(auto it=armaments.begin();it!=armaments.end();){
                if(it->second.pin && now>=it->second.pinUntil)release(it->second);
                if(now-it->second.lastSeen>5000){release(it->second);it=armaments.erase(it);}
                else ++it;
            }
        }
    }
    unsigned grants=2;
    // Limit native calls per frame even in a dense scene.
    const auto end=std::min(cursor+32,peds.size());
    for(;cursor<end;++cursor){
        const auto ped=peds[cursor];
        if(state.worldDisarmed){
            if(!same(ped,partner))disarmNpc(ped,false);
            continue;
        }
        if(same(ped,player) || same(ped,partner) || !exists(ped) || n::IS_PED_A_PLAYER(ped) ||
           !n::IS_PED_HUMAN(ped) || n::IS_PED_DEAD_OR_DYING(ped,false))continue;
        armNpc(ped,now,grants);
    }
    if(state.worldDisarmed && cursor>=peds.size())finishSweep(now);
}
}
