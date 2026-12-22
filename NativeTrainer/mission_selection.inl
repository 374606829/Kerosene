// Run alongside the story scheduler. A reservation and a gameplay controller
// have separate lifetimes. Only a matched controller can receive a route.
struct MissionLaunch {
    const CatalogEvent* entry;
    const mission::Route* route;
    uint32_t stage,expectedProgram;
    uint64_t start,next,reservation{};
    unsigned refusals{};
    bool watchingChapter{},streaming{};
};
std::optional<MissionLaunch> missionLaunch;

void finishMissionLaunch(const char* message){
    if(!missionLaunch)return;
    if(missionLaunch->watchingChapter)watchChapter(0);
    replayScope(0,0,0,-1);
    missionLaunch.reset();
    state.launchingMission=0;
    say(message);
}

void startMissionLaunch(const Request& request,uint64_t now){
    const auto* entry=catalogEvent(request.value);
    if(!entry || !mission::selectable(*entry)){say("这个目录条目不是可启动的原版任务。");return;}
    const auto* route=mission::launchRoute(*entry,request.key);
    const auto* stage=request.key && !route?eventStage(*entry,request.key):nullptr;
    if(request.key && !route && !stage){say("这个任务没有登记所选分支或章节。");return;}
    if(missionLaunch || event || visit || travel){say("请先结束当前剧情调度或场地预览。");return;}
    if(!state.missionBranchesBound || !replayScope){say("原版任务接口尚未就绪。");return;}
    mission::Active current{};
    if(currentMission(current) || !n::IS_GAMEPLAY_CAM_RENDERING() || !n::IS_SCREEN_FADED_IN() ||
       n::IS_PLAYER_TELEPORT_ACTIVE()){
        say("请回到自由活动，再启动另一项任务。当前任务可在分支预选中操作。");return;
    }
    const auto& record=entry->record;
    const auto* binding=mission::launchBinding(*entry);
    const auto* meta=mission::entryData(*entry);
    const auto program=binding?binding->program:meta && meta->program?meta->program:record.program;
    if(contentInstance({record.guidLo,record.guidHi})){say("这个任务已经存在原版实例。");return;}
    bool watching=false;
    if(!route && record.program && entry->stageCount && watchChapter && activeChapter)
        watching=watchChapter(record.program)==1;
    if(stage && !watching){say("无法读取这个程序的原版章节控制器。");return;}
    const auto hour=withinStoryHours(n::GET_CLOCK_HOURS(),record.startHour,record.endHour)?-1:record.startHour;
    if(!replayScope(record.guidLo,record.guidHi,program,hour)){
        if(watching)watchChapter(0);
        say("当前版本无法调用原版任务预约接口。");return;
    }
    missionLaunch=MissionLaunch{entry,route,stage?stage->key:0,program,now,now};
    missionLaunch->watchingChapter=watching;
    state.launchingMission=request.value;
    say("正在请求原版调度器加载所选任务。");
}

void stepMissionLaunch(uint64_t now){
    if(!missionLaunch)return;
    auto& job=*missionLaunch;
    if(now-job.start>90000){
        finishMissionLaunch(job.reservation?"原版已受理任务，但未确认进入所选流程。":
            "原版调度器未加载所选任务。当前进度可能缺少该任务的初始化状态。");
        return;
    }
    if(!state.ready || now<job.next)return;
    job.next=now+150;
    const auto& d=job.entry->record;
    const Ref guid{d.guidLo,d.guidHi};
    if(!job.reservation){
        if(n::IS_PLAYER_TELEPORT_ACTIVE() || !n::IS_SCREEN_FADED_IN())return;
        job.reservation=contentInstance(guid);
        if(!job.reservation){
            const auto result=callStoryDirector(guid,job.reservation);
            if(result==DirectorResult::Wait){job.next=now;return;}
            if(result==DirectorResult::Unavailable){job.next=now+500;return;}
            if(result==DirectorResult::Refused){
                // Some original factories only initialize near their authored
                // start point. Stage once, then still require the launcher.
                const Vec position{d.x,d.y,d.z,0};
                if(!job.streaming && !d.shapePosition && std::isfinite(d.x) && std::isfinite(d.y) &&
                   std::isfinite(d.z) && d.z!=0.f &&
                   std::max(std::abs(d.x),std::abs(d.y))>10.f &&
                   distance2(position,n::GET_ENTITY_COORDS(player,true))>2500.f){
                    job.streaming=true;
                    const auto origin=n::GET_ENTITY_COORDS(player,true);
                    const auto vehicle=n::GET_VEHICLE_PED_IS_USING(player,false);
                    returnPoint=ReturnLocation{origin,vehicle,exists(vehicle)?n::GET_ENTITY_HEADING(vehicle):0.f};
                    n::START_PLAYER_TELEPORT(n::GET_PLAYER_INDEX(),position,n::GET_ENTITY_HEADING(player),
                        exists(vehicle),true,true,false,false,false);
                    say("正在载入原版任务入口，抵达后继续请求剧情调度。");
                }else if(++job.refusals>=4){
                    finishMissionLaunch("原版调度器拒绝加载该任务。当前故事世界可能缺少任务所需的状态。");return;
                }
                job.next=now+1200;
                return;
            }
        }
        if(!job.reservation)return;
        say("原版调度器已受理，正在等待任务控制器。");
    }

    if(replayInstance)replayInstance(static_cast<uint32_t>(job.reservation),true);
    static const auto reservationOwner=reinterpret_cast<uint32_t(__cdecl*)(uint32_t)>(
        GetProcAddress(GetModuleHandleW(L"gta6-mod-sdk.dll"),"trainer_mission_reservation_owner"));
    const auto owner=reservationOwner?reservationOwner(static_cast<uint32_t>(job.reservation)):0;
    if(job.watchingChapter){
        uint32_t chapterOwner{},current{},pending{};bool ready{};
        const auto receiver=activeChapter(&chapterOwner,&current,&pending,&ready);
        if(receiver && owner && chapterOwner==owner && n::IS_THREAD_ACTIVE(static_cast<int32_t>(owner),false)){
            if(!job.stage || current==job.stage){
                finishMissionLaunch(job.stage?"已确认原版任务进入所选章节。":"已确认原版任务开始。");return;
            }
            if(ready && !pending && hasOwner && preferInstance){
                if(static_cast<uint32_t>(hasOwner())!=owner){preferInstance(owner);job.next=now;return;}
                const uint64_t args[]{receiver,job.stage,0,0,0};
                uint64_t accepted{};
                if(shvi::script_function_call(director::mission,director::transition,args,5,&accepted,1)!=SHVI_OK){
                    finishMissionLaunch("原版任务已加载，所选章节调用未成功执行。");return;
                }
                job.next=now+950;
            }
        }
        if(job.stage)return;
    }
    mission::Active active{};
    if(!currentMission(active))return;
    if(job.route){
        if(active.program!=job.route->program)return;
        if(!armMissionBranch(*job.route,active)){
            finishMissionLaunch("原版任务已加载，所选路线的判定尚未匹配。");return;
        }
        finishMissionLaunch("已启动原版任务，将在接下来的剧情中按所选路线推进。");
    }else if((owner && active.owner==owner) || (job.expectedProgram && job.expectedProgram==active.program)){
        finishMissionLaunch("已确认原版任务开始。");
    }
}
