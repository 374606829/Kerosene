// The running story instance owns both the native span and the GC receiver.
// Keep only value IDs between ticks, including while the confirmation is open.
namespace checkpoints {
struct Operation {
    uint32_t program,owner,target;
    uint64_t deadline;
    bool sent{},changed{};
    uint64_t readySince{};
    uint32_t loadedOwner{};
};
Operation op{};

void finish(const char* message){
    state.checkpointPending=false;
    op={};
    say(message);
}
void begin(Request r,uint64_t now){
    const auto program=uint32_t(r.key>>32),owner=uint32_t(r.value);
    const auto target=r.action==Action::CheckpointJump?uint32_t(r.key):0;
    if(!owner || !program || state.activeMission.owner!=owner || state.activeMission.program!=program ||
       (r.action==Action::CheckpointJump && (!target || !state.checkpoints.matches(state.activeMission) ||
                                             !state.checkpoints.contains(target)))){
        say("任务或检查点已变化，请重新读取。");return;
    }
    if(!target)state.checkpoints={};
    op={program,owner,target,now+6000};
    state.checkpointPending=true;
}

bool copyIds(uint32_t* out,uintptr_t data,uint32_t count){
    __try {std::memcpy(out,reinterpret_cast<const void*>(data),sizeof(uint32_t)*count);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool readList(){
    // Same span as the stock story controller's next-checkpoint lookup.
    constexpr auto hash=shvi::sdk::EngineHash("_0xA7C8BB82E66EA20D");
    if(!shvi::native_exists(hash)){finish("当前版本缺少原版检查点接口。");return false;}
    const auto span=shvi::invoke<Ref>(hash);
    const auto count=uint32_t(span.hi);
    uint32_t ids[Checkpoints::capacity];
    state.checkpoints={};
    if(count>Checkpoints::capacity || (count && (span.hi>>32!=sizeof(uint32_t) ||
       !span.lo || !copyIds(ids,span.lo,count)))){
        finish("检查点表无效，已停止读取。");return false;
    }
    auto& list=state.checkpoints;
    list.program=op.program;
    list.owner=op.owner;
    for(uint32_t i=0;i<count;++i)
        if(ids[i] && !list.contains(ids[i]))list.ids[list.count++]=ids[i];
    if(!list.count){finish("当前任务没有提供可跳转的检查点。");return false;}
    return true;
}
void tick(uint64_t now){
    const auto& active=state.activeMission;
    if(state.checkpoints.owner && !state.checkpoints.matches(active))state.checkpoints={};
    if(!state.checkpointPending)return;
    if(now>=op.deadline){
        finish(op.sent?"未能确认已进入目标阶段，请重新读取当前任务。":"等待当前任务脚本超时，请重试。");return;
    }
    const bool same=active.program==op.program && active.owner==op.owner;
    if(op.sent){
        if(!active.owner){op.readySince=0;return;}
        // A successful native restart can replace the script instance. Only
        // observe the replacement. Never send the request a second time.
        if(active.program!=op.program){finish("任务已切换，无法确认目标阶段。");return;}
        op.changed|=!same || active.stage!=op.target || active.queued || !active.ready;
        // The controller can expose a ready tick before the restart finishes.
        // Don't let another jump race the native handoff.
        if(!op.changed || active.stage!=op.target || active.queued || !active.ready){
            op.readySince=0;return;
        }
        if(!op.readySince || op.loadedOwner!=active.owner){
            op.readySince=now;op.loadedOwner=active.owner;
        }
        if(now-op.readySince>=2000)
            finish("已确认进入目标检查点。");
        return;
    }
    if(!same){finish("当前任务已变化，请重新读取。");return;}
    if(!hasOwner || !preferInstance){finish("当前宿主缺少任务调度接口。");return;}
    if(uint32_t(hasOwner())!=op.owner){preferInstance(op.owner);return;}
    if(!readList())return;
    if(!op.target){finish("已读取当前任务检查点。");return;}
    mission::Active live{};
    const auto receiver=currentMission(live);
    if(!receiver || !state.checkpoints.matches(live) || !state.checkpoints.contains(op.target)){
        finish("目标已不属于当前任务，请重新读取。");return;
    }
    if(missionBranchRequest){
        cancelMissionBranch();
        if(missionBranchRequest){finish("无法清除原路线预选，未跳转。");return;}
    }
    auto* api=shvi::api();
    uint64_t args[]={receiver,op.target};
    // Common story skip/reload handler for the supported script build.
    if(!SHVI_API_HAS(api,script_function_call) || !api->script_function_call ||
       shvi::script_function_call(0xB63FE7D7u,0x00ADE3u,args,2,nullptr,0)!=SHVI_OK){
        finish("原版加载调用失败，未确认跳转。");return;
    }
    op.sent=true;
    op.changed=live.stage!=op.target;
    op.deadline=now+60000;
    say("已请求原版加载，正在核对当前阶段。");
}
}
