// Runs exclusively on the world script tick. Never change a relationship
// between two game-owned factions, or queue a task on the controlled ped.
namespace worldRiot {
#include "riot_ped.inl"
#include "riot_relations.inl"
#include "riot_combat.inl"
constexpr uint32_t groupName=static_cast<uint32_t>(shvi::sdk::EngineHash("F5_WORLD_RIOT"));
constexpr uint32_t companion=static_cast<uint32_t>(shvi::sdk::EngineHash("COMPANION"));
constexpr int hate=5;
struct Membership {
    Ref ped{},squad{},leader{};
    uint32_t script{};
    uint64_t deadline{};
};
std::vector<Membership> pending;
struct Actor {
    Ref ped{},choice{},target{};
    relations::Access access{};
    combat::Behaviour behaviour{};
    riot::Contact contact{};
    Membership team{};
    Vec pos{};
    riot::Faction faction{};
    uint32_t teamLeader{};
    uint64_t seen{},expires{},retry{},checkAt{},sampled{},lastAttack{},nextChoice{};
    uint32_t task{},naturalId{};
    bool friendly{},formerAlly{},available{},observed{},meleeObserved{},attacked{},blockedEvents{};
};
using Key=std::pair<uint64_t,uint64_t>;
Key key(Ref ped){return {ped.lo,ped.hi};}
std::map<Key,Actor> actors;
std::vector<Ref> pool;
std::vector<Actor*> roster;
std::vector<uint32_t> hostileLinks;
uint32_t group{},playerFaction{},owner{};
Ref partner{},playerSquad{};
size_t scan{},dispatch{};
constexpr uint64_t choiceIntervalMs=60000;
uint64_t generation{},nextScan{},nextLog{},ownerDeadline{},nextOwnerRequest{},removeUntil{},nextPair{};
uint64_t cameraAway{};
riot::WatchContact watchContact{};
riot::Feedback feedback{};
void stopFeedback(){
    if(watchContact)watchContact(0,0,0,nullptr);
    feedback={};
}
unsigned issued{},meleeIssued{},directIssued{},searches{},retargets{},friends{},joined{},taskOnly{},aimOverrides{};
bool rosterReady{};
struct PairReadback {
    bool targetedPlayer{},swungAtPlayer{},targetedPartner{},swungAtPartner{};
    unsigned requests{},pursuits{},fled{},detached{},stillMember{},baseChanges{},activeChanges{};
    int playerHp{-1},partnerHp{-1};
    unsigned playerLost{},partnerLost{};
} pairReadback;

bool valid(Ref ref){return ref.lo || ref.hi;}
bool live(Ref ped){return exists(ped) && !n::IS_PED_DEAD_OR_DYING(ped,false);}
Ref hostilePartner(){
    const auto it=actors.find(key(partner));
    return state.worldRiot && !state.riotFriendlyFaction && it!=actors.end() &&
           it->second.available && !it->second.friendly && pedData::taskReady(partner) ? partner : Ref{};
}
bool linkable(uint32_t id){return id && id!=0x252FF97Du && id!=group;}
void link(uint32_t id){
    if(!linkable(id) || std::find(hostileLinks.begin(),hostileLinks.end(),id)!=hostileLinks.end())return;
    n::SET_RELATIONSHIP_BETWEEN_GROUPS(hate,group,id);
    n::SET_RELATIONSHIP_BETWEEN_GROUPS(hate,id,group);
    hostileLinks.push_back(id);
}
void holdContact(Actor& a,bool on,bool approaching=false){
    // Snapshot by ownership. A story ped may already be ignoring events.
    // Once in reach, leave native reaction events available to both peds.
    if(on && approaching){
        if(n::_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS(a.ped))return;
        n::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(a.ped,true);
        a.blockedEvents=n::_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS(a.ped);
    }else{
        if(!on)a.contact={};
        if(a.blockedEvents && n::_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS(a.ped))
            n::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(a.ped,false);
        a.blockedEvents=false;
    }
}
void cancel(Actor& a,Ref controlled,uint64_t now){
    holdContact(a,false);
    relations::selectOpponent(a.access.id,0);
    a.choice={};
    // A script may already have taken the actor back. Never clear arbitrary
    // ambient/mission tasks, or interrupt the new playable character.
    if(a.task && (combat::isMelee(a.task) || now<a.expires) && !same(a.ped,controlled) &&
       live(a.ped) && live(a.target) && pedData::taskReady(a.ped) &&
       n::GET_SCRIPT_TASK_STATUS(a.ped,a.task,false)==1 &&
       (combat::isMelee(a.task) ? combat::meleeTarget(a.ped,a.target) :
        pedData::targeting(a.ped,a.target) && n::IS_PED_IN_COMBAT(a.ped,a.target)))
        n::CLEAR_PED_TASKS(a.ped,false,false);
    a.target={};a.task=0;a.expires=a.retry=a.lastAttack=0;
}
// A mission squad reference may only resolve in the script that supplied it.
// Re-read the leader's live group before passing any squad reference back.
bool rejoin(const Membership& m,Ref controlled,uint64_t now){
    if(same(m.ped,controlled) || !live(m.ped) || !live(m.leader) || n::IS_PED_IN_GROUP(m.ped,false))return true;
    const auto current=n::GET_PED_GROUP_INDEX(m.leader);
    if(!valid(current) && m.script && now<m.deadline && static_cast<uint32_t>(hasOwner())!=m.script){
        if(now>=nextOwnerRequest){preferInstance(m.script);nextOwnerRequest=now+300;}
        return false;
    }
    if(same(current,m.squad) && n::DOES_GROUP_EXIST(current) && same(n::GET_PED_AS_GROUP_LEADER(current),m.leader))
        n::SET_PED_AS_GROUP_MEMBER(m.ped,current);
    return true;
}
void finishTeams(uint64_t now){
    std::erase_if(pending,[now](const Membership& m){return rejoin(m,player,now);});
}
void restoreFaction(Actor& a){
    if(!a.faction.active)return;
    const auto current=static_cast<uint32_t>(n::GET_PED_RELATIONSHIP_GROUP_HASH(a.ped));
    const auto base=a.faction.changedBase?n::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(a.ped):0;
    a.faction.restore(group,current,base,
        [&](uint32_t id){n::SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(a.ped,id);},
        [&](uint32_t id){n::SET_PED_RELATIONSHIP_GROUP_HASH(a.ped,id);});
}
void restore(Actor& a,Ref controlled,uint64_t now){
    trainer::melee::setRiotOpponent(a.naturalId,false);
    relations::forget(a.access.id);
    if(!exists(a.ped))return;
    a.access.restore(a.ped);
    cancel(a,controlled,now);
    restoreFaction(a);
    a.behaviour.restore(a.ped);
    if(valid(a.team.squad)){
        a.team.deadline=now+3000;
        if(!rejoin(a.team,controlled,now))pending.push_back(a.team);
    }
}
// Remove the script-owned resource only on its creator's tick. The game
// releases it itself when the script exits. No ownerless native calls here.
void retire(uint64_t now){
    if(!group || state.worldRiot)return;
    if(owner && hasOwner && static_cast<uint32_t>(hasOwner())==owner){
        n::REMOVE_RELATIONSHIP_GROUP(group);
    }else if(now<removeUntil){
        if(now>=nextOwnerRequest && preferInstance){preferInstance(owner);nextOwnerRequest=now+300;}
        return;
    }else shvi::api()->log("F5 riot: links removed, inactive group left for script cleanup");
    group=owner=0;removeUntil=0;
}
void release(Ref controlled){
    stopFeedback();cameraAway=0;
    relations::stop();
    nextPair=0;aimOverrides=0;
    const auto now=GetTickCount64();
    for(auto& [_,a]:actors)restore(a,controlled,now);
    if(group){
        for(auto id:hostileLinks){
            n::SET_RELATIONSHIP_BETWEEN_GROUPS(0,group,id);
            n::SET_RELATIONSHIP_BETWEEN_GROUPS(0,id,group);
        }
        n::SET_RELATIONSHIP_BETWEEN_GROUPS(0,group,group);
    }
    hostileLinks.clear();roster.clear();pool.clear();actors.clear();
    scan=dispatch=0;nextScan=ownerDeadline=nextOwnerRequest=nextLog=0;
    rosterReady=false;issued=meleeIssued=directIssued=searches=retargets=0;partner={};pairReadback={};
    trainer::melee::takeRiotMoves();
}
void reset(){
    release(player);state.worldRiot=false;
    if(group){const auto now=GetTickCount64();removeUntil=now+3000;retire(now);}
}
void setFriends(bool include){
    if(state.riotFriendlyFaction==include)return;
    if(state.worldRiot)release(player);
    state.riotFriendlyFaction=include;
    say(include?"暴动保留友方，两位主角和同伴同队。":"暴动不保留友方，另一位主角和配角也会参战。");
}
void set(bool on){
    if(!on){reset();say("已停止暴动并撤销临时敌对关系。");return;}
    if(state.worldRiot)return;
    if(!hasOwner || !preferOwner || !preferInstance){say("当前脚本模块不支持临时暴动阵营。");return;}
    if(!SHVI_API_HAS(shvi::api(),world_get_all) || !pedFlags::available() ||
       shvi::world_get_all(SHVI_ENTITY_PED,nullptr,0)<0){
        say("当前无法读取世界人物。");return;
    }
    for(auto name:{"ADD_RELATIONSHIP_GROUP","REMOVE_RELATIONSHIP_GROUP","SET_RELATIONSHIP_BETWEEN_GROUPS",
                   "GET_PED_RELATIONSHIP_GROUP_HASH","GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH",
                   "SET_PED_RELATIONSHIP_GROUP_HASH","SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH",
                   "GET_RELATIONSHIP_BETWEEN_PEDS","VI_GET_SECONDARY_PLAYER_PED","IS_PED_GROUP_MEMBER",
                   "GET_PED_GROUP_INDEX","IS_PED_IN_GROUP","DOES_GROUP_EXIST","GET_PED_AS_GROUP_LEADER","REMOVE_PED_FROM_GROUP",
                   "SET_PED_AS_GROUP_MEMBER","SET_PED_COMBAT_ATTRIBUTES",
                   "GET_PLAYER_TARGET_ENTITY","GET_ENTITY_PLAYER_IS_FREE_AIMING_AT",
                   "GET_ENTITY_CAN_BE_DAMAGED","SET_ENTITY_CAN_BE_DAMAGED",
                   "SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP","SET_ENTITY_ONLY_DAMAGED_BY_RELATIONSHIP_GROUP",
                   "IS_THREAD_ACTIVE","TASK_COMBAT_PED","IS_PED_IN_COMBAT",
                   "IS_PED_IN_MELEE_COMBAT","GET_MELEE_TARGET_FOR_PED",
                   "IS_PED_PERFORMING_MELEE_ACTION","GET_PED_IS_GRAPPLING","GET_PED_IS_BEING_GRAPPLED",
                   "IS_PED_FLEEING","IS_PED_RAGDOLL","IS_PED_IN_ANY_VEHICLE",
                   "_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS","SET_BLOCKING_OF_NON_TEMPORARY_EVENTS",
                   "GET_CURRENT_PED_WEAPON","_GET_DEFAULT_UNARMED_WEAPON_HASH","GET_ENTITY_PROOFS",
                   "HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY",
                   "GET_SCRIPT_TASK_STATUS","CLEAR_PED_TASKS"}){
        if(!shvi::native_exists(name)){
            char message[160];snprintf(message,sizeof(message),"无法开启暴动，缺少原生接口 %s",name);say(message);return;
        }
    }
    pedData::initialize(titleImage.load());
    combat::initialize(titleImage.load());
    state.worldRiot=true;removeUntil=0;
    state.featureSettings[static_cast<unsigned>(Feature::Flee)]=0;
    say(state.riotFriendlyFaction?"开启暴动，保留主角和友方阵营。":"开启暴动，所有人互为敌人。");
}
bool start(uint64_t now){
    if(group){
        if(!nextScan)n::SET_RELATIONSHIP_BETWEEN_GROUPS(hate,group,group);
        return true;
    }
    const auto current=static_cast<uint32_t>(hasOwner());
    if(!current){
        // Entering a new interior can take more than five seconds to
        // return an owner tick. Keep waiting without dispatching any task.
        if(!ownerDeadline)ownerDeadline=now+15000;
        if(now>=ownerDeadline){reset();say("未取得故事脚本上下文，已停止暴动。");}
        else if(now>=nextOwnerRequest){preferOwner();nextOwnerRequest=now+200;}
        return false;
    }
    alignas(16) uint32_t id{};
    if(!n::ADD_RELATIONSHIP_GROUP(static_cast<int>(groupName),shvi_p2u(&id)) || !id){
        reset();say("游戏未能建立暴动阵营，已停止暴动。");return false;
    }
    group=id;owner=current;ownerDeadline=0;
    n::SET_RELATIONSHIP_BETWEEN_GROUPS(hate,group,group);
    return true;
}
bool ally(Ref ped,Ref squad,uint32_t faction){
    if(same(ped,partner) || (valid(playerSquad) && same(playerSquad,squad)))return true;
    const auto matches=[](uint32_t id){return id==companion || (linkable(id) && id==playerFaction);};
    if(matches(faction) || matches(n::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(ped)))return true;
    // VI relationships: 0 none, 1 respect, 2 like, 3 ignore, 4 dislike, 5 hate.
    const auto positive=[](uint32_t relation){return relation==1 || relation==2;};
    return positive(n::GET_RELATIONSHIP_BETWEEN_PEDS(ped,player)) ||
           positive(n::GET_RELATIONSHIP_BETWEEN_PEDS(player,ped));
}
// Story follow orders can rejoin the companion independently of faction
// membership. Finish both changes before publishing the contact flags.
void moveToRiot(Actor& a,Ref squad,uint32_t faction){
    if(same(a.ped,player) || a.friendly)return;
    const bool convert=a.formerAlly && !state.riotFriendlyFaction;
    const bool other=same(a.ped,partner);
    // Removal can itself change both hashes, so save the pre-detach view.
    const auto base=(convert || !faction)?n::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(a.ped):0;
    if(convert){
        relations::enter(a.ped,a.access.id);
        relations::former.mark(a.access.id,a.teamLeader);
    }
    bool detached=false;
    if(valid(squad) && n::DOES_GROUP_EXIST(squad) && n::IS_PED_GROUP_MEMBER(a.ped,squad,false)){
        const auto leader=n::GET_PED_AS_GROUP_LEADER(squad);
        if(!same(a.ped,leader) && live(leader)){
            if(!valid(a.team.squad)){
                a.team={a.ped,squad,leader,static_cast<uint32_t>(hasOwner())};
                if(convert && pedData::handle(leader,a.teamLeader))
                    relations::former.mark(a.access.id,a.teamLeader);
            }
            n::REMOVE_PED_FROM_GROUP(a.ped);
            detached=true;
            if(other){
                ++pairReadback.detached;
                if(n::DOES_GROUP_EXIST(squad) && n::IS_PED_GROUP_MEMBER(a.ped,squad,false))
                    ++pairReadback.stillMember;
            }
        }
    }
    if(detached && a.faction.active)faction=n::GET_PED_RELATIONSHIP_GROUP_HASH(a.ped);
    const auto currentBase=(detached && a.faction.changedBase)?n::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(a.ped):base;
    a.faction.apply(group,faction,currentBase,convert,
        [&](uint32_t id){
            n::SET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(a.ped,id);
            if(other)++pairReadback.baseChanges;
        },
        [&](uint32_t id){
            n::SET_PED_RELATIONSHIP_GROUP_HASH(a.ped,id);
            if(other)++pairReadback.activeChanges;
        });
}
void collect(Ref ped,uint64_t now){
    if(!live(ped) || !n::IS_PED_HUMAN(ped))return;
    // Background representations have no task tree. They will be admitted
    // when promoted to actual actors, without consuming combat resources.
    if(!same(ped,player) && !pedData::taskReady(ped)){
        if(auto it=actors.find(key(ped));it!=actors.end()){
            holdContact(it->second,false);
            relations::former.forget(it->second.access.id);
            it->second.available=false;
            it->second.seen=generation; // keep its existing selection deadline
        }
        return;
    }
    auto& a=actors[key(ped)];
    if(a.seen==generation)return;
    const bool fresh=!a.seen;
    a.ped=ped;a.seen=generation;a.pos=n::GET_ENTITY_COORDS(ped,false);a.sampled=now;a.available=true;
    if(fresh)roster.push_back(&a);
    if(state.riotFriendlyFaction)relations::enter(ped,a.access.id);
    if(same(ped,player)){
        if(!state.riotFriendlyFaction)a.access.apply(ped,true,playerFaction,group);
        a.friendly=true;return;
    }
    auto faction=n::GET_PED_RELATIONSHIP_GROUP_HASH(ped);
    const auto squad=n::GET_PED_GROUP_INDEX(ped);
    // Classify using the original faction, before moving a ped into the riot.
    // Recheck scripted changes, including a new follower joining mid-fight.
    if(fresh || faction!=group || same(ped,partner) || (valid(playerSquad) && same(squad,playerSquad))){
        const bool originalAlly=ally(ped,squad,faction);
        a.formerAlly|=originalAlly;
        const bool friendly=state.riotFriendlyFaction && originalAlly;
        if(a.friendly!=friendly){
            cancel(a,player,now);
            if(friendly && a.faction.active){
                restoreFaction(a);
                faction=n::GET_PED_RELATIONSHIP_GROUP_HASH(ped);
            }
        }
        a.friendly=friendly;
    }
    if(a.friendly){
        ++friends;link(faction);
    }else{
        moveToRiot(a,squad,faction);
        if(faction==group || n::GET_PED_RELATIONSHIP_GROUP_HASH(ped)==group)++joined;
    }
    if(!state.riotFriendlyFaction){
        a.access.apply(ped,false,playerFaction,group,a.formerAlly);
        if(a.formerAlly && a.naturalId!=a.access.id){
            trainer::melee::setRiotOpponent(a.naturalId,false);
            a.naturalId=a.access.id;
            trainer::melee::setRiotOpponent(a.naturalId,true);
        }
    }
    if(!a.behaviour.apply(ped))++taskOnly;
}
// Keep the previous roster through collection. Only positions and team
// membership enter the distance comparison, never crowd size or old aggro.
void sample(Actor& a,uint64_t now){
    if(!a.available || a.sampled==now)return;
    a.sampled=now;a.available=live(a.ped);
    if(a.available)a.pos=n::GET_ENTITY_COORDS(a.ped,false);
}
// The world scan discovers new peds. Only this per-actor deadline permits
// a nearest-neighbour search, even if a victim disappears mid-minute.
Actor* selectedTarget(Actor& a,uint64_t now){
    if(now>=a.nextChoice){
        a.nextChoice=now+choiceIntervalMs;
        ++searches;
        Actor* best=nullptr;
        float bestDistance=0;
        for(auto* b:roster){
            if(b==&a || !b->available || (a.friendly && b->friendly))continue;
            // All searches share position samples from the same sweep.
            if(now-b->sampled>=1000)sample(*b,now);
            if(!b->available)continue;
            const auto d=distance2(a.pos,b->pos);
            if(!std::isfinite(d))continue;
            if(!best || d<bestDistance || (d==bestDistance && same(b->ped,a.choice))){
                best=b;bestDistance=d;
            }
        }
        if(!best){cancel(a,player,now);return nullptr;}
        if(!same(a.choice,best->ped)){
            if(valid(a.choice))++retargets;
            a.contact={};
            a.choice=best->ped;
            a.retry=0;
        }
        relations::selectOpponent(a.access.id,best->access.id);
    }
    if(!valid(a.choice))return nullptr;
    const auto it=actors.find(key(a.choice));
    if(it!=actors.end()){
        auto& b=it->second;
        sample(b,now);
        if(b.available && !(a.friendly && b.friendly))return &b;
    }
    cancel(a,player,now);
    return nullptr;
}
void engage(Actor& a,uint64_t now){
    if(same(a.ped,player) || now<a.checkAt || (!valid(a.choice) && now<a.nextChoice))return;
    a.checkAt=now+(same(a.ped,partner)?200:550);
    sample(a,now);
    if(!a.available || !pedData::taskReady(a.ped)){
        if(a.blockedEvents && exists(a.ped))holdContact(a,false);
        return;
    }
    auto* b=selectedTarget(a,now);
    if(!b || relations::pressure::congested.load(std::memory_order_relaxed))return;
    const bool changed=!same(a.target,b->ped);
    const float range2=distance2(a.pos,b->pos);
    if(!std::isfinite(range2))return;
    const bool close=range2<=4.f*4.f;
    const bool fighting=n::IS_PED_IN_COMBAT(a.ped,b->ped);
    a.observed|=fighting;
    const bool former=!state.riotFriendlyFaction && a.formerAlly;
    const bool contact=former && combat::meleeAvailable && combat::onFoot(a.ped) &&
        combat::onFoot(b->ped) && pedData::taskReady(b->ped) &&
        (state.worldDisarmed || combat::emptyHanded(a.ped));
    if(contact || a.blockedEvents || a.contact.last!=riot::Order::wait)holdContact(a,contact,!close);
    if(n::IS_PED_RAGDOLL(a.ped) || n::GET_PED_IS_GRAPPLING(a.ped) ||
       n::GET_PED_IS_BEING_GRAPPLED(a.ped)){
        if(contact)a.contact.busy(now);
        return;
    }
    if(n::IS_PED_PERFORMING_MELEE_ACTION(a.ped,1,0)){
        a.attacked=true;a.lastAttack=now;
        if(contact)a.contact.busy(now);
        a.meleeObserved|=combat::meleeTarget(a.ped,b->ped);
        return;
    }
    uint32_t nextTask=combat::chase;
    if(contact){
        // Do not replace the recipient's task between the wind-up and impact.
        if(close && combat::meleeTarget(b->ped,a.ped) && n::IS_PED_PERFORMING_MELEE_ACTION(b->ped,1,0)){
            a.contact.busy(now);
            return;
        }
        const bool paired=combat::meleeTarget(a.ped,b->ped);
        const bool fleeing=n::IS_PED_FLEEING(a.ped);
        if(fleeing && same(a.ped,partner))++pairReadback.fled;
        a.meleeObserved|=paired;
        switch(a.contact.step(now,std::sqrt(range2),fleeing,fighting,paired,combat::directAvailable)){
        case riot::Order::wait:return;
        case riot::Order::pursue:
            if(same(a.ped,partner) && same(b->ped,player))++pairReadback.pursuits;
            break;
        case riot::Order::melee:nextTask=combat::melee;break;
        case riot::Order::direct:nextTask=combat::direct;break;
        }
    }else if(close && !former && combat::meleeAvailable && combat::onFoot(a.ped) &&
             combat::onFoot(b->ped) && (state.worldDisarmed || combat::emptyHanded(a.ped)) &&
             pedData::taskReady(b->ped)){
        nextTask=combat::melee;
        // Never interrupt an active native pairing just because the AI has
        // not swung recently. A new contact may transition from pursuit.
        if(combat::meleeTarget(a.ped,b->ped)){
            a.meleeObserved=true;
            return;
        }
        if(!changed && combat::isMelee(a.task)){
            if(now<a.retry || now<a.lastAttack+1600)return;
            if(a.task==combat::melee && combat::directAvailable)nextTask=combat::direct;
        }
    }else if(!changed && (now<a.retry ||
             (fighting && now<a.expires && !n::IS_PED_FLEEING(a.ped))))return;
    // Both tasks already take the exact target. REGISTER_TARGET also adds
    // perception entries that outlive the script task, so never call it here.
    const bool useMelee=combat::isMelee(nextTask);
    if(useMelee){
        combat::startMelee(a.ped,b->ped,nextTask);
        if(nextTask==combat::direct)++directIssued;
        if(same(a.ped,partner) && same(b->ped,player))++pairReadback.requests;
        ++meleeIssued;
    }else n::TASK_COMBAT_PED(a.ped,b->ped,0,0,combat::chaseMs,0);
    const bool initial=changed || !a.task || (useMelee && a.task==combat::chase);
    a.target=b->ped;a.task=nextTask;
    a.retry=now+((initial || (former && !useMelee))?1800:useMelee?5000:8000);
    a.expires=now+combat::chaseMs;++issued;
}
// Check the extra firing restriction only while the player has one. Do not
// clear a general story restriction when aiming away from the active riot.
void updateAim(){
    auto it=actors.find(key(player));
    if(it==actors.end())return;
    auto& block=it->second.access.aimBlock;
    if(!block.changed && !n::GET_PED_CONFIG_FLAG(player,pedFlags::blockWeaponFire))return;
    const auto index=n::GET_PLAYER_INDEX();
    alignas(16) Ref target{};
    const auto aimed=[&]{
        auto t=actors.find(key(target));
        return t!=actors.end() && !t->second.friendly && live(target);
    };
    if((n::GET_PLAYER_TARGET_ENTITY(index,shvi_p2u(&target)) && aimed()) ||
       (n::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(index,shvi_p2u(&target)) && aimed())){
        const bool changed=block.changed;
        if(block.set(player,pedFlags::blockWeaponFire,false) && !changed)++aimOverrides;
    }else block.restore(player,pedFlags::blockWeaponFire);
}
// The faster update only reduces latency. Both protagonists use the same
// nearest-rival rule and only the non-controlled one receives AI tasks.
void updatePair(uint64_t now){
    if(state.riotFriendlyFaction || now<nextPair)return;
    nextPair=now+100;
    uint32_t playerId{},partnerId{};
    Vec playerPos{};
    int contactDirections=0;
    for(Ref ped:{player,partner}){
        auto it=actors.find(key(ped));
        if(it==actors.end())continue;
        auto& a=it->second;
        sample(a,now);
        if(!a.available || !pedData::taskReady(ped))continue;
        const bool controlled=same(ped,player);
        if(!controlled)moveToRiot(a,n::GET_PED_GROUP_INDEX(ped),n::GET_PED_RELATIONSHIP_GROUP_HASH(ped));
        a.access.apply(ped,controlled,playerFaction,group,a.formerAlly);
        auto& previous=same(ped,player)?pairReadback.playerHp:pairReadback.partnerHp;
        auto& lost=same(ped,player)?pairReadback.playerLost:pairReadback.partnerLost;
        const int hp=n::GET_ENTITY_HEALTH(ped);
        if(previous>hp)lost+=static_cast<unsigned>(previous-hp);
        previous=hp;
        if(controlled){playerId=a.access.id;playerPos=a.pos;continue;}
        partnerId=a.access.id;
        const bool paired=combat::meleeTarget(ped,player);
        if(paired){
            pairReadback.targetedPlayer=true;a.meleeObserved=true;
            const bool swing=n::IS_PED_PERFORMING_MELEE_ACTION(ped,1,0);
            pairReadback.swungAtPlayer|=swing;
            if(swing)a.contact.busy(now);
        }
        const bool outgoing=combat::meleeTarget(player,ped);
        if(outgoing){
            pairReadback.targetedPartner=true;
            const bool swing=n::IS_PED_PERFORMING_MELEE_ACTION(player,1,0);
            pairReadback.swungAtPartner|=swing;
            if(swing)a.contact.busy(now);
        }
        engage(a,now);
        // A spontaneous counter targets the hero even if the last 60-second
        // search chose somebody else. The live task owns the contact.
        if((paired || outgoing) && playerId && a.formerAlly && combat::onFoot(ped) && combat::onFoot(player) &&
           distance2(a.pos,playerPos)<=4.f*4.f){
            if(paired && combat::emptyHanded(ped))contactDirections|=riot::incomingMelee;
            if(outgoing && combat::emptyHanded(player))contactDirections|=riot::outgoingMelee;
        }
    }
    if(watchContact){
        riot::Feedback sample{};
        watchContact(playerId,partnerId,contactDirections,&sample);
        feedback.incoming+=sample.incoming;feedback.outgoing+=sample.outgoing;
        feedback.protectedHits+=sample.protectedHits;
        feedback.god=sample.god;feedback.ready=sample.ready;
    }
}
void logPair(uint64_t now){
    if(state.riotFriendlyFaction)return;
    const bool present=!same(partner,player) && live(partner);
    char line[240];
    snprintf(line,sizeof(line),"F5 riot pair checks=%u playerAttack=%d partnerAttack=%d lockOn=%d damage=%d fightingPlayer=%d playerFireBlocked=%d aimOverrides=%u",
        relations::overrides.exchange(0),int(n::GET_PED_CONFIG_FLAG(player,pedFlags::canAttackFriendly)),
        present?int(n::GET_PED_CONFIG_FLAG(partner,pedFlags::canAttackFriendly)):-1,
        present?int(n::GET_PED_CONFIG_FLAG(partner,pedFlags::allowPlayerLockOnIfFriendly) &&
            !n::GET_PED_CONFIG_FLAG(partner,pedFlags::disablePlayerLockon)):-1,
        present?int(n::GET_ENTITY_CAN_BE_DAMAGED(partner)):-1,
        present?int(n::IS_PED_IN_COMBAT(partner,player)):-1,
        int(n::GET_PED_CONFIG_FLAG(player,pedFlags::blockWeaponFire)),aimOverrides);
    aimOverrides=0;
    shvi::api()->log(line);
    snprintf(line,sizeof(line),"F5 riot enemy specialChecks=%u normalHate=%u preventedJoins=%u stillMember=%u defaultWrites=%u currentWrites=%u preventedResets=%u",
        relations::specialChecks.exchange(0),relations::specialSkipped.exchange(0),relations::preventedJoins.exchange(0),
        pairReadback.stillMember,pairReadback.baseChanges,pairReadback.activeChanges,relations::preventedResets.exchange(0));
    shvi::api()->log(line);
    relations::impact::report();
    const auto moves=trainer::melee::takeRiotMoves();
    snprintf(line,sizeof(line),"F5 riot moves fightKing=%d outSolo=%u outPaired=%u inSolo=%u inPaired=%u playerDodges=%u",
        int(moves.observing),moves.outSolo,moves.outPaired,moves.inSolo,moves.inPaired,moves.dodges);
    shvi::api()->log(line);
    if(present){
        const auto it=actors.find(key(partner));
        const auto* other=it==actors.end()?nullptr:&it->second;
        const auto squad=n::GET_PED_GROUP_INDEX(player);
        snprintf(line,sizeof(line),"F5 riot faction group=%08X player=%08X partner=%08X default=%08X previous=%08X previousDefault=%08X inPlayerSquad=%d",
            group,playerFaction,uint32_t(n::GET_PED_RELATIONSHIP_GROUP_HASH(partner)),
            uint32_t(n::GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH(partner)),other?other->faction.previous:0u,
            other?other->faction.base:0u,int(valid(squad) && n::DOES_GROUP_EXIST(squad) && n::IS_PED_GROUP_MEMBER(partner,squad,false)));
        shvi::api()->log(line);
        const float d=std::sqrt(distance2(n::GET_ENTITY_COORDS(player,false),n::GET_ENTITY_COORDS(partner,false)));
        snprintf(line,sizeof(line),"F5 riot melee distance=%.2f selectedPlayer=%d nextSearchMs=%llu requests=%u targetPlayer=%d swingAtPlayer=%d targetPartner=%d swingAtPartner=%d",
            d,other && valid(other->choice)?int(same(other->choice,player)):-1,
            static_cast<unsigned long long>(other && other->nextChoice>now?other->nextChoice-now:0),pairReadback.requests,
            int(pairReadback.targetedPlayer),int(pairReadback.swungAtPlayer),
            int(pairReadback.targetedPartner),int(pairReadback.swungAtPartner));
        shvi::api()->log(line);
        const auto hero=actors.find(key(player));
        snprintf(line,sizeof(line),"F5 riot contact pursue=%u fleeingSamples=%u detach=%u task=%X ignoreEvents=%d relation=%d/%d noReaction=%d/%d restoredReaction=%d/%d",
            pairReadback.pursuits,pairReadback.fled,pairReadback.detached,other?other->task:0u,
            int(n::_GET_BLOCKING_OF_NON_TEMPORARY_EVENTS(partner)),
            int(n::GET_RELATIONSHIP_BETWEEN_PEDS(player,partner)),int(n::GET_RELATIONSHIP_BETWEEN_PEDS(partner,player)),
            int(n::GET_PED_CONFIG_FLAG(player,pedFlags::disableMeleeHitReactions)),
            int(n::GET_PED_CONFIG_FLAG(partner,pedFlags::disableMeleeHitReactions)),
            int(hero!=actors.end() && hero->second.access.hitReaction.changed),int(other && other->access.hitReaction.changed));
        shvi::api()->log(line);
        snprintf(line,sizeof(line),"F5 riot events bound=%d feedback=%u god=%u fromPartner=%u fromPlayer=%u protected=%u",
            int(watchContact!=nullptr),feedback.ready,feedback.god,feedback.incoming,feedback.outgoing,feedback.protectedHits);
        shvi::api()->log(line);
        // Damage history is the game's own, not a hit count for this window.
        snprintf(line,sizeof(line),"F5 riot damage history playerByPartner=%d partnerByPlayer=%d playerMelee=%d partnerMelee=%d partnerProofs=%X",
            int(n::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(player,partner,true,false)),
            int(n::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(partner,player,true,false)),
            int(n::GET_PED_CONFIG_FLAG(player,pedFlags::forceMeleeDamage)),
            int(n::GET_PED_CONFIG_FLAG(partner,pedFlags::forceMeleeDamage)),n::GET_ENTITY_PROOFS(partner));
        shvi::api()->log(line);
    }
    snprintf(line,sizeof(line),"F5 riot hp playerLost=%u partnerLost=%u",
             pairReadback.playerLost,pairReadback.partnerLost);
    shvi::api()->log(line);
    const int h=pairReadback.playerHp,p=pairReadback.partnerHp;
    feedback={};
    pairReadback={};pairReadback.playerHp=h;pairReadback.partnerHp=p;
}
void dispatchBatch(uint64_t now){
    if(!rosterReady || roster.empty())return;
    // Keep the cursor across sweeps. A crowded street cannot starve the
    // last NPCs by rebuilding the roster while the first few are busy.
    const auto before=issued;
    updatePair(now);
    for(size_t i=0;i<std::min<size_t>(roster.size(),16) && issued-before<3;++i){
        if(dispatch>=roster.size())dispatch=0;
        engage(*roster[dispatch++],now);
    }
}
void report(uint64_t now){
    unsigned observed=0,meleeSeen=0,attacked=0;
    for(auto* a:roster){
        observed+=a->observed;meleeSeen+=a->meleeObserved;attacked+=a->attacked;
        a->observed=a->meleeObserved=a->attacked=false;
    }
    char trace[256];
    snprintf(trace,sizeof(trace),"F5 riot friends=%d humans=%zu allies=%u inGroup=%u taskOnly=%u issued=%u observed=%u partner=%d meleeIssued=%u direct=%u meleeSeen=%u attacking=%u retargets=%u searches=%u",
        int(state.riotFriendlyFaction),roster.size(),friends,joined,taskOnly,issued,observed,int(actors.contains(key(partner))),
        meleeIssued,directIssued,meleeSeen,attacked,retargets,searches);
    shvi::api()->log(trace);logPair(now);relations::pressure::report();nextLog=now+5000;
    issued=meleeIssued=directIssued=searches=retargets=0;
}
void tick(uint64_t now){
    const bool switching=n::IS_PLAYER_SWITCH_IN_PROGRESS();
    const bool faded=!n::IS_SCREEN_FADED_IN();
    const bool dead=n::IS_PED_DEAD_OR_DYING(player,false);
    if(switching || faded || dead){
        if(nextScan || ownerDeadline){
            shvi::api()->log(switching?"F5 riot reset: switch":faded?"F5 riot reset: fade":"F5 riot reset: death");
            release(player);
        }
        return;
    }
    // Camera ownership can briefly move to detached JACK or a paired action.
    // Keep the roster alive while avoiding task dispatch during cinematics.
    if(!n::IS_GAMEPLAY_CAM_RENDERING()){
        if(!n::IS_CINEMATIC_CAM_RENDERING())return;
        if(!nextScan && !ownerDeadline)return;
        if(!cameraAway)cameraAway=now;
        if(now-cameraAway>=5000){
            shvi::api()->log("F5 riot: prolonged cinematic, pausing dispatch");
            cameraAway=now;
        }
        return;
    }
    cameraAway=0;
    // A story transition can remove the group while the option stays on.
    if(group && pool.empty() && now>=nextScan && !n::IS_THREAD_ACTIVE(static_cast<int32_t>(owner),false)){
        shvi::api()->log("F5 riot reset: script owner");
        release(player);group=owner=0;
    }
    if(!start(now))return;
    if(!(nextScan?relations::pressure::sample(now):relations::pressure::begin(titleImage.load(),now))){
        reset();say("未能核验暴动目标池，已停止暴动以避免游戏卡死。");return;
    }
    if(!nextScan && !state.riotFriendlyFaction)relations::begin(titleImage.load());
    if(nextScan && !state.riotFriendlyFaction)updateAim();
    if(pool.empty() && now>=nextScan){
        nextScan=now+1500;
        const int count=shvi::world_get_all(SHVI_ENTITY_PED,nullptr,0);
        if(count<0)return;
        playerFaction=n::GET_PED_RELATIONSHIP_GROUP_HASH(player);
        playerSquad=n::GET_PED_GROUP_INDEX(player);
        const auto nextPartner=n::VI_GET_SECONDARY_PLAYER_PED();
        if(!same(partner,nextPartner)){stopFeedback();pairReadback={};nextPair=0;}
        partner=nextPartner;
        link(playerFaction);
        pool.resize(size_t(count)+2);
        pool[0]=player;pool[1]=partner;
        const int got=count?shvi::world_get_all(SHVI_ENTITY_PED,pool.data()+2,count):0;
        if(got<0){pool.clear();return;}
        pool.resize(size_t(std::min(got,count))+2);
        ++generation;scan=0;friends=joined=taskOnly=0;
    }
    if(!pool.empty()){
        const auto end=std::min(scan+16,pool.size());
        for(;scan<end;++scan)collect(pool[scan],now);
        if(scan==pool.size()){
            // Drop pointers before erasing their owning map nodes.
            std::erase_if(roster,[](const Actor* a){return a->seen!=generation;});
            for(auto it=actors.begin();it!=actors.end();){
                if(it->second.seen==generation){++it;continue;}
                restore(it->second,player,now);it=actors.erase(it);
            }
            pool.clear();rosterReady=true;
        }
    }
    dispatchBatch(now);
    if(rosterReady && pool.empty() && now>=nextLog)report(now);
}
}
