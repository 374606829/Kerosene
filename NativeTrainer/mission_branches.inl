// Included in the story world tick, where ScriptHook can confirm the active owner.
uintptr_t currentMission(mission::Active& state) {
    state={};
    if(!readMissionBranch)return 0;
    const auto object=readMissionBranch(&state);
    if(state.owner && n::IS_THREAD_ACTIVE(static_cast<int32_t>(state.owner),false))return object;
    state={};
    return 0;
}

bool syncDecisionRules(const mission::Route* route,bool minigames) {
    return setDecisionRules && setDecisionRules(route?route->program:0,route?route->stage:0,minigames)==1;
}

void cancelMissionBranch() {
    if(!syncDecisionRules(nullptr,state.minigameSuccess)){
        say("原版任务判定未能恢复，正在重试。");
        return;
    }
    missionBranchRequest.reset();
    state.armedMissionBranch=0;
    say("已取消预选路线。");
}

bool armMissionBranch(const mission::Route& route,const mission::Active& active) {
    if(!active.owner || active.program!=route.program)return false;
    if(!syncDecisionRules(&route,state.minigameSuccess)){
        const auto* previous=missionBranchRequest?missionBranchRequest->route:nullptr;
        if(!syncDecisionRules(previous,state.minigameSuccess)){
            missionBranchRequest.reset();
            state.armedMissionBranch=0;
        }
        return false;
    }
    missionBranchRequest=MissionBranchRequest{&route,active.owner};
    state.armedMissionBranch=route.stage;
    return true;
}

void selectMissionBranch(const Request& request) {
    if(!state.missionBranchesBound)return;
    if(!request.key){cancelMissionBranch();return;}
    const auto program=static_cast<uint32_t>(request.key>>32);
    const auto* route=mission::route(program,static_cast<uint32_t>(request.key));
    if(!route){say("当前任务没有已定位的原版分支。");return;}
    mission::Active active{};
    if(!currentMission(active) || active.program!=program || active.owner!=static_cast<uint32_t>(request.value)){
        say("任务已切换，请重新打开分支菜单。");
        return;
    }
    say(armMissionBranch(*route,active)?"路线已预选。任务会从当前进度继续，到达原版判定点后生效。":
        "原版判定未匹配，未预选该路线。");
}

void toggleMinigameSuccess(bool enable) {
    if(!state.minigameSuccessBound){say("小游戏判定接口未就绪。");return;}
    const auto* route=missionBranchRequest?missionBranchRequest->route:nullptr;
    if(!syncDecisionRules(route,enable)){
        syncDecisionRules(route,state.minigameSuccess);
        say("小游戏原版判定未匹配，开关设置未更新。");
        return;
    }
    state.minigameSuccess=enable;
    say(enable?"已启用已接入小游戏的原版成功流程。":"已恢复小游戏默认判定。");
}

uintptr_t updateMissionBranch(uint64_t now) {
    if(now>=nextMissionBranchBind && (!state.missionBranchesBound || !state.minigameSuccessBound)){
        nextMissionBranchBind=now+2000;
        if(!state.minigameSuccessBound)state.minigameSuccessBound=syncDecisionRules(nullptr,false);
        if(!state.missionBranchesBound)
            state.missionBranchesBound=watchMissionBranches && readMissionBranch && watchMissionBranches(1)==1;
    }
    state.activeMission={};
    const auto object=state.missionBranchesBound?currentMission(state.activeMission):0;
    const bool sameOwner=missionBranchRequest && (object?
        state.activeMission.owner==missionBranchRequest->owner && state.activeMission.program==missionBranchRequest->route->program:
        n::IS_THREAD_ACTIVE(static_cast<int32_t>(missionBranchRequest->owner),false));
    if(missionBranchRequest && !sameOwner){
        missionBranchRequest.reset();
        state.armedMissionBranch=0;
    }
    if(state.minigameSuccessBound)
        syncDecisionRules(sameOwner?missionBranchRequest->route:nullptr,state.minigameSuccess);
    return object;
}
