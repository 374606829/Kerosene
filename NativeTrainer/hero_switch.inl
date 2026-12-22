// The same asynchronous handoff used by story scripts. The free-roam
// selection wheel and its chapter / activity checks are not involved.
namespace heroSwitch {
struct Handoff {
    uint64_t deadline{},task{},pin{},settled{};
    bool submitted{},direct{};
};
Handoff op{};

void reset(){
    if(op.pin)shvi::script_object_unpin(op.pin);
    op={};
    state.pendingHero=0;
}
void finish(const char* text){
    reset();
    say(text);
}
void begin(uint64_t key,uint64_t now){
    if(state.pendingHero){say("主角正在切换。");return;}
    if(key!=hero::jason && key!=hero::lucia){say("请选择有效的故事主角。");return;}
    if(key==state.currentHero){say("该角色已经是当前主角。");return;}
    state.pendingHero=uint32_t(key);
    op.deadline=now+30000;
    say(key==hero::jason?"正在切换到杰森…":"正在切换到露西娅…");
}
void tick(uint64_t now){
    const auto target=state.pendingHero;
    if(!target)return;
    if(now>=op.deadline){finish("切换超时，游戏尚未确认目标主角。");return;}
    if(state.ready && state.currentHero==target){
        if(n::IS_PLAYER_SWITCH_IN_PROGRESS()){op.settled=0;return;}
        if(!op.settled)op.settled=now;
        if(now-op.settled>=1000){
            state.playerModel=model(player);
            // A cinematic can keep its own camera after the playable ped changes.
            // Don't destroy that camera or claim the player can already move.
            if(!n::IS_GAMEPLAY_CAM_RENDERING())
                finish(target==hero::jason?"已切到杰森，剧情仍在控制镜头。":"已切到露西娅，剧情仍在控制镜头。");
            else finish(target==hero::jason?"已切换到杰森。":"已切换到露西娅。");
        }
        return;
    }
    op.settled=0;
    if(!state.ready || op.direct)return;
    if(!op.submitted){
        // Never race an in-flight transition from the game's own wheel.
        if(n::IS_PLAYER_SWITCH_IN_PROGRESS())return;
        auto* api=shvi::api();
        if(!SHVI_API_HAS(api,script_object_unpin) || !api->script_object_pin ||
           !api->script_object_unpin || !api->script_function_call || !hasOwner || !preferOwner){
            finish("当前宿主缺少故事主角切换接口。");return;
        }
        if(!hasOwner()){preferOwner();return;}
        // 1794606036: the shared script wrapper supplies the engine's Task<int> type.
        uint64_t args[]={target,0,0,1,0};
        op.submitted=true;
        auto rc=shvi::script_function_call(0x48391B87u,0x029143u,args,5,&op.task,1);
        if(rc==SHVI_OK && op.task){
            if(shvi::script_object_pin(op.task,&op.pin)!=SHVI_OK)op.pin=0;
            return;
        }
    }else{
        uint32_t result{};unsigned status{};
        if(!op.pin || !readTask(op.task,&result,&status) || status<5 || (status==5 && result==1))return;
    }
    // The stock scene controller can also take over an existing story ped.
    // Only use it on a rejected task, never race a still-running transition.
    auto actor=storyActor(target);
    // A valid persistent record may still point at an unstreamed holding ped.
    // Only the async path above can load that character and their surroundings.
    if(!exists(actor) || !n::IS_PED_READY_TO_RENDER(actor) || !n::HAS_COLLISION_LOADED_AROUND_ENTITY(actor) ||
       !shvi::native_exists("_0x0AB768C90340657C") ||
       !shvi::nativedb::_UNNAMED::_0x0AB768C90340657C(n::GET_PLAYER_INDEX(),actor,false,false,false)){
        finish("游戏未能交接目标主角，请稍后重试。");return;
    }
    op.direct=true;
}
}
