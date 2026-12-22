// Keep the native partner wheel separate from the F5 instant handoff.
namespace heroWheel {
using namespace trainer::wheel;
using SetRules=int (__cdecl*)(int);
SetRules setRules{};
Watch watch{};
wheel::Read readFrame{};
std::atomic_bool requested{};
bool watching{},retry{},reported{},lastRight{},lastQ{},armed{};
int installed{};
uint64_t next{},nextWatch{};
constexpr uint32_t show=0xF72F6DE8u, select=0x970EED9Eu;

struct Gesture {
    uint32_t generation{},owner{},acceptedAt{},target{},interaction{};
    uint64_t began{},released{},lastTick{};
    bool selected{},refreshed{},openedHere{},cancel{};
};
Gesture gesture{};

void bind(HMODULE host){
    if(!host)return;
    watch=reinterpret_cast<Watch>(GetProcAddress(host,"trainer_watch_hero_wheel"));
    readFrame=reinterpret_cast<wheel::Read>(GetProcAddress(host,"trainer_hero_wheel_frame"));
}

void shutdown(){
    if(setRules)setRules(-1);
    if(watch)watch(0);
    gesture={};
}

bool apply(int mode,uint64_t now){
    if(mode==installed && ((!retry && !mode) || now<next))return !retry;
    const int result=setRules(mode);
    installed=mode;
    retry=result!=1;
    next=now+(result<0?1500:result==0?50:500);
    if(result<0){
        if(!reported)say(mode?"原生切换解锁未生效，请检查修改器版本。":"原生切换规则未能还原，正在重试。");
        reported=true;
    }else reported=false;
    return !retry;
}

bool activeWindow(){
    DWORD pid{};
    const auto window=GetForegroundWindow();
    return window && GetWindowThreadProcessId(window,&pid) && pid==GetCurrentProcessId();
}

uint32_t partner(){
    // The same story identity queried by the wheel at 37B280. A cinematic
    // can give the controlled actor a temporary, non-protagonist model.
    if(!shvi::native_exists("_0xD619914E19AA62DD"))return 0;
    const auto id=uint32_t(shvi::nativedb::POPULATION::_0xD619914E19AA62DD());
    return hero::name(id) && id!=state.currentHero?id:0;
}

bool onOwner(uint32_t owner){
    if(!owner || !hasOwner || !preferInstance)return false;
    if(uint32_t(hasOwner())==owner)return true;
    preferInstance(owner);
    return false;
}

// Re-read the GC handle after each call. Registering interactions and starting
// scene preparation can allocate objects or even retire the current controller.
uintptr_t current(Frame& frame){
    const auto object=readFrame?readFrame(&frame):0;
    return object && gesture.generation==frame.generation && gesture.owner==frame.owner &&
           !frame.pending && frame.acceptedAt==gesture.acceptedAt?object:0;
}

bool invokeWheel(uint32_t method,uintptr_t receiver,uint32_t id=0){
    auto* api=shvi::api();
    if(!api || !SHVI_API_HAS(api,script_function_call) || !api->script_function_call)return false;
    const uint64_t args[]{receiver,id};
    return shvi::script_function_call(program,method,args,method==refresh?1:2,nullptr,0)==SHVI_OK;
}

void cancel(uint64_t now){
    // Only close an interaction we actually opened. Releasing with id 0 is
    // the game's cancel path, provided the registered id is still nonzero.
    if(gesture.openedHere){
        Frame frame{};
        const auto object=current(frame);
        if(object && frame.opened && frame.interaction && frame.interaction==gesture.interaction){
            if(!onOwner(frame.owner) || !invokeWheel(release,object,0)){
                if(!gesture.cancel){gesture.cancel=true;gesture.released=now;}
                if(now-gesture.released<1000)return;
            }
        }
    }
    gesture={};
}

void confirm(uint64_t now,uintptr_t object,const Frame& frame){
    // Only this one synchronous use-changed call may confirm a selection
    // hidden by cinematic HUD suppression. Never leave that override armed.
    if(setRules(3)!=1){cancel(now);return;}
    bool called=false;
    __try {
        called=invokeWheel(release,object,frame.interaction);
    } __finally {
        installed=3;
        apply(1,now);
    }
    Frame after{};
    const bool accepted=called && readFrame(&after) && after.generation==gesture.generation &&
                        (after.pending || after.acceptedAt!=gesture.acceptedAt);
    if(!accepted){
        cancel(now);
        say("原生轮盘未受理切换，未执行瞬切。");
        return;
    }
    gesture={};
    shvi::api()->log("F5: native partner wheel accepted cinematic release");
}

void tick(uint64_t now){
    if(!setRules)return;
    if(!watching && watch && readFrame && now>=nextWatch){
        watching=watch(1)==1;
        nextWatch=now+2000;
    }
    const bool want=requested.load();
    // Story rules belong to the loaded program, not the current ped.
    const bool focus=want && !menuFocus && activeWindow();
    const bool right=focus && GetAsyncKeyState(VK_RIGHT)<0;
    const bool q=focus && GetAsyncKeyState('Q')<0;
    const bool start=armed && right && !lastRight;
    const bool press=q && !lastQ;
    lastRight=right;lastQ=q;
    const bool busy=!focus || state.pendingHero || state.checkpointPending ||
                    n::IS_PLAYER_SWITCH_IN_PROGRESS();
    if(busy || !state.ready || gesture.cancel || (gesture.generation && now-gesture.lastTick>1000)){
        armed=false;
        cancel(now);
        apply(want?1:0,now);
        return;
    }
    if(!right && !q)armed=true;
    if(!apply(gesture.selected?2:1,now))return;
    n::ENABLE_CONTROL_ACTION(0,show,false);
    if(n::IS_CONTROL_PRESSED(0,show) || right)n::ENABLE_CONTROL_ACTION(0,select,false);
    if(!right && !gesture.generation)return;

    Frame frame{};
    auto object=watching?readFrame(&frame):0;
    const bool scene=frame.blocked || !n::IS_GAMEPLAY_CAM_RENDERING() ||
        (shvi::native_exists("_0x5729033625EDA6F2") && shvi::nativedb::AUDIO::_0x5729033625EDA6F2());
    if(!scene || !object || frame.pending || n::IS_SCREEN_FADED_OUT()){
        if(scene && !object && right && press)say("剧情轮盘尚未注册，请等待原生菜单就绪。");
        cancel(now);
        return;
    }
    if(start && !gesture.generation){
        const auto target=partner();
        if(!target)return;
        gesture={frame.generation,frame.owner,frame.acceptedAt,target,0,now};
    }
    if(!gesture.generation)return;
    gesture.lastTick=now;
    if(frame.generation!=gesture.generation || frame.owner!=gesture.owner ||
       frame.acceptedAt!=gesture.acceptedAt || partner()!=gesture.target ||
       (shvi::native_exists("_0xDDDB538E4C474272") && shvi::nativedb::MISC::_0xDDDB538E4C474272())){
        cancel(now);
        return;
    }
    if(right && press && !gesture.released)gesture.selected=true;
    if(!right && !gesture.released)gesture.released=now;
    if(!gesture.selected && !right){cancel(now);return;}
    // Let normal interaction handling open first. A long hold can still
    // display the actual partner wheel when a cinematic masks the pad.
    if(!gesture.selected && (frame.opened || now-gesture.began<300))return;
    if(gesture.released && (right || now-gesture.released>1200)){
        if(!right)say("剧情轮盘暂时无法受理切换，请重新按键。");
        cancel(now);
        return;
    }
    if((gesture.selected && !apply(2,now)) || !onOwner(frame.owner))return;
    if(!frame.interaction && !gesture.refreshed){
        gesture.refreshed=true;
        if(!invokeWheel(refresh,object)){cancel(now);return;}
        object=current(frame);
        if(!object){gesture={};return;}
    }
    if(!frame.interaction)return;
    if(!frame.opened && !gesture.openedHere){
        if(!invokeWheel(open,object,frame.interaction)){cancel(now);return;}
        object=current(frame);
        if(!object || !frame.opened){gesture={};return;}
        gesture.openedHere=true;
        gesture.interaction=frame.interaction;
    }
    if(!gesture.released)return;
    if(!frame.opened || (gesture.openedHere && frame.interaction!=gesture.interaction)){
        cancel(now);
        return;
    }
    confirm(now,object,frame);
}
}
