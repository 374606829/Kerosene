// Gameplay commands adapted from ViceMenu (MIT). See ViceMenu-LICENSE.txt.
// Included by world.cpp: all natives here run on the same script tick as the existing trainer.
namespace features {
using F = Feature;
int& setting(F id) { return state.setting(id); }
uint32_t selectedWeather{};
uint64_t nextSlowTick{},nextHud{};
bool jumpStarted{}, sixStars{};
uint64_t nextFocus{}, nextImpact{}, nextRegen{}, regenAt{};
int lastHp{};
uint32_t gripTick{};
constexpr int ragdollMask=0x3FFFF & ~(1<<12);
void ragdoll(Ref ped,bool prevent){
    n::SET_PED_CAN_RAGDOLL(ped,!prevent);
    n::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(ped,!prevent);
    if(prevent)n::SET_RAGDOLL_BLOCKING_FLAGS(ped,ragdollMask);
    else n::CLEAR_RAGDOLL_BLOCKING_FLAGS(ped,ragdollMask);
}
void resetActorTimers(){
    nextFocus=nextImpact=nextRegen=regenAt=0;
    lastHp=0;
}
void abilities(uint64_t now){
    // Kerosene player.cpp: health is sampled twice a second. Damage restarts the grace period.
    if(setting(F::Regen) && now>=nextRegen){
        nextRegen=now+500;
        const int hp=n::GET_ENTITY_HEALTH(player),cap=n::GET_ENTITY_MAX_HEALTH(player,false);
        if(hp<lastHp)regenAt=now+1500;
        lastHp=hp;
        if(hp>0 && hp<cap && now>=regenAt && !n::IS_PED_DEAD_OR_DYING(player,true)){
            lastHp=hp+(std::min)(cap-hp,(std::max)(1,cap/25));
            n::SET_ENTITY_HEALTH(player,lastHp,{},false,false);
        }
    }
    if(setting(F::Focus) && now>=nextFocus){
        nextFocus=now+250;
        if(n::IS_SPECIAL_ABILITY_ENABLED(player,0))n::VI_CHARGE_SPECIAL_ABILITY(player,0,100.f,true,false);
    }
}
void grip(Ref v){
    const auto ms=static_cast<uint32_t>(n::GET_GAME_TIMER());
    const auto elapsed=ms-gripTick;
    gripTick=ms;
    if(!elapsed || elapsed>250 || travel || setting(F::Movement) || !same(n::GET_PED_IN_VEHICLE_SEAT(v,-1),player))return;
    const float speed=n::GET_ENTITY_SPEED(v);
    if(speed<1.f || n::IS_ENTITY_IN_AIR(v) || n::IS_ENTITY_IN_WATER(v) || n::GET_ENTITY_UPRIGHT_VALUE(v)<0.35f)return;
    const float k=(std::min)(1.f,speed/20.f);
    const float dv=(setting(F::Grip)/100.f-1.f)*9.81f*k*k*(std::min)(0.1f,elapsed/1000.f);
    n::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(v,1,{0,0,-dv,0},false,true,true,false);
}

struct Target {
    Ref entity{};
    bool hidden{}, wasVisible{}, protectedCar{}, couldTakeDamage{}, tyresCouldBurst{};
    bool ignoresPolice{}, ignoresEveryone{}, seatbelt{}, noRagdoll{}, run{}, power{}, noReload{}, road{};
    int topSpeed{};
};
Target actor, car;

void restore(Target& t) {
    if(exists(t.entity)){
        if(t.hidden)n::SET_ENTITY_VISIBLE(t.entity,t.wasVisible);
        if(t.protectedCar){
            n::SET_ENTITY_CAN_BE_DAMAGED(t.entity,t.couldTakeDamage);
            n::SET_VEHICLE_TYRES_CAN_BURST(t.entity,t.tyresCouldBurst);
        }
        if(t.ignoresPolice)n::SET_POLICE_IGNORE_PLAYER(t.entity,false);
        if(t.ignoresEveryone)n::SET_EVERYONE_IGNORE_PLAYER(t.entity,false);
        if(t.seatbelt)n::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(t.entity,0);
        if(t.noRagdoll)ragdoll(t.entity,false);
        if(t.noReload)n::SET_PED_INFINITE_AMMO_CLIP(t.entity,false);
        if(t.topSpeed)n::MODIFY_VEHICLE_TOP_SPEED(t.entity,0.f);
        if(t.run)n::SET_PED_MOVE_RATE_OVERRIDE(t.entity,1.f);
        if(t.power)n::SET_VEHICLE_CHEAT_POWER_INCREASE(t.entity,1.f);
    }
    t={};
}
bool bind(Target& t,Ref ref){
    if(same(t.entity,ref))return false;
    restore(t); t.entity=ref;return true;
}
void visibility(Target& t,bool enable){
    if(enable){
        if(!t.hidden)t.wasVisible=n::IS_ENTITY_VISIBLE(t.entity);
        n::SET_ENTITY_VISIBLE(t.entity,false);
    }else if(t.hidden)n::SET_ENTITY_VISIBLE(t.entity,t.wasVisible);
    t.hidden=enable;
}
void protection(Target& t,bool enable){
    if(enable){
        if(!t.protectedCar){
            t.couldTakeDamage=n::GET_ENTITY_CAN_BE_DAMAGED(t.entity);
            t.tyresCouldBurst=n::GET_VEHICLE_TYRES_CAN_BURST(t.entity);
        }
        n::SET_ENTITY_CAN_BE_DAMAGED(t.entity,false);n::SET_VEHICLE_TYRES_CAN_BURST(t.entity,false);
    }else if(t.protectedCar){
        n::SET_ENTITY_CAN_BE_DAMAGED(t.entity,t.couldTakeDamage);
        n::SET_VEHICLE_TYRES_CAN_BURST(t.entity,t.tyresCouldBurst);
    }
    t.protectedCar=enable;
}
void launch(Ref target,float forward,float up){
    const auto f=n::GET_ENTITY_FORWARD_VECTOR(target);
    n::SET_ENTITY_VELOCITY(target,{f.x*forward,f.y*forward,up,0});
}
void teleport(Ref target,Vec p){n::SET_ENTITY_COORDS(target,p,false,false,false,false,-1.f);}
struct Motion {
    Ref mover{};
    Vec position{};
    bool changedCollision{};
} motion;
void stopMotion(){
    if(motion.changedCollision && exists(motion.mover))n::SET_ENTITY_COLLISION(motion.mover,true,true,false);
    motion={};setting(F::Movement)=0;
}
void moveManually(){
    const int mode=setting(F::Movement);
    if(!mode)return;
    if(event||visit||travel||boarding||!n::IS_SCREEN_FADED_IN()||!n::IS_GAMEPLAY_CAM_RENDERING()||n::IS_PLAYER_TELEPORT_ACTIVE()){
        stopMotion();return;
    }
    const auto vehicle=n::GET_VEHICLE_PED_IS_USING(player,false);
    const Ref mover=exists(vehicle)?vehicle:player;
    if(!same(motion.mover,mover)){
        if(motion.mover.lo || motion.mover.hi){stopMotion();return;}
        motion.mover=mover;motion.position=n::GET_ENTITY_COORDS(mover,false);
        if(mode==2 && !n::GET_ENTITY_COLLISION_DISABLED(mover)){
            n::SET_ENTITY_COLLISION(mover,false,false,false);motion.changedCollision=true;
        }
    }
    if(mode==2 && !menuFocus){
        DWORD pid{};GetWindowThreadProcessId(GetForegroundWindow(),&pid);
        if(pid==GetCurrentProcessId()){
            auto down=[](int key){return GetAsyncKeyState(key)<0?1:0;};
            const float step=(down(VK_SHIFT)?60.f:15.f)*std::clamp(n::GET_FRAME_TIME(),0.f,0.1f);
            const int forward=down('W')-down('S');
            const auto camera=n::GET_GAMEPLAY_CAM_COORD();
            const float dx=motion.position.x-camera.x,dy=motion.position.y-camera.y,dz=motion.position.z-camera.z;
            const float length=std::sqrt(dx*dx+dy*dy+dz*dz);
            if(length>0.01f){
                motion.position.x+=step*forward*dx/length;
                motion.position.y+=step*forward*dy/length;
                motion.position.z+=step*forward*dz/length;
            }
            motion.position.z+=step*(down(VK_SPACE)-down(VK_CONTROL));
        }
    }
    // Pin the transform without taking ownership of another mod's entity-freeze flag.
    n::SET_ENTITY_VELOCITY(mover,{0,0,0,0});teleport(mover,motion.position);
}
uint32_t hash(const char* name){return static_cast<uint32_t>(shvi::sdk::EngineHash(name));}
void weather(uint32_t key){
    selectedWeather=key;
    if(!key)setting(F::HoldWeather)=0;
}
void updateDensity(int value,bool vehicles){
    if(!value)return;
    float density=value<0?0.f:value/100.f;
    if(vehicles){
        n::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(density);
        n::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(density);
        n::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(density);
    }else{
        n::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(density);
        n::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(density);
        n::_SET_AMBIENT_PED_DENSITY_MULTIPLIER_THIS_FRAME(density);
    }
}
// Kerosene weapons.cpp. Resolve the camera ray once per shot interval, including surfaces.
void aimedShots(uint64_t now){
    if(now<nextImpact || !n::IS_PED_SHOOTING(player) || !n::IS_GAMEPLAY_CAM_RENDERING())return;
    nextImpact=now+80;
    const Vec from=n::GET_GAMEPLAY_CAM_COORD(),rot=n::GET_GAMEPLAY_CAM_ROT(2);
    const Vec pos=n::GET_ENTITY_COORDS(player,false);
    const auto direction=[&](float k){
        const float c=std::cos(rot.x*k);
        return Vec{-std::sin(rot.z*k)*c,std::cos(rot.z*k)*c,std::sin(rot.x*k),0};
    };
    const auto alignment=[&](Vec d){
        return (pos.x-from.x)*d.x+(pos.y-from.y)*d.y+(pos.z+0.4f-from.z)*d.z;
    };
    const Vec degrees=direction(0.01745329252f),radians=direction(1.f);
    const Vec d=alignment(radians)>alignment(degrees)?radians:degrees;
    const Vec to{from.x+d.x*1000.f,from.y+d.y*1000.f,from.z+d.z*1000.f,0};
    const auto probe=n::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(from,to,-1,player,7);
    alignas(16) uint64_t hit[2]{};
    alignas(16) Vec point{},normal{};
    alignas(16) Ref target{};
    const auto result=n::GET_SHAPE_TEST_RESULT(probe,shvi_p2u(hit),shvi_p2u(&point),shvi_p2u(&normal),shvi_p2u(&target),false);
    if(result!=2 || !(hit[0]&255) || !std::isfinite(point.x+point.y+point.z))return;
    if(exists(target) && !same(target,player)){
        if(setting(F::OneShot) && n::IS_ENTITY_A_PED(target))n::SET_ENTITY_HEALTH(target,0,player,false,false);
        if(setting(F::ForceShots) && !same(target,n::GET_VEHICLE_PED_IS_USING(player,false)))
            n::APPLY_FORCE_TO_ENTITY(target,1,{60.f*d.x,60.f*d.y,60.f*d.z+10.f,0},{},0,false,true,true,false,true);
    }
    const float x=point.x-pos.x,y=point.y-pos.y,z=point.z-pos.z;
    if(x*x+y*y+z*z<9.f)return;
    if(setting(F::ExplosiveShots))n::ADD_EXPLOSION(point,2,1.f,true,false,1.f);
    if(setting(F::IncendiaryShots))n::START_SCRIPT_FIRE(point,25.f,0,1.f,0);
}
void tick(uint64_t now){
    if(state.worldDisarmed || state.worldHeavyWeapons)worldDisarm::tick(now);
    worldSpeed::tick(now);
    if(state.worldRiot)worldRiot::tick(now);
    const bool changed=bind(actor,player);
    if(changed){
        jumpStarted=false;resetActorTimers();
        if(motion.mover.lo || motion.mover.hi)stopMotion();
    }
    moveManually();
    abilities(now);
    if(setting(F::NoReload)||actor.noReload)n::SET_PED_INFINITE_AMMO_CLIP(player,setting(F::NoReload)!=0);
    actor.noReload=setting(F::NoReload)!=0;
    if(setting(F::NoRagdoll)||actor.noRagdoll)ragdoll(player,setting(F::NoRagdoll)!=0);
    actor.noRagdoll=setting(F::NoRagdoll)!=0;
    const bool slow=now>=nextSlowTick || changed;
    if(slow)nextSlowTick=now+500;
    if(slow){
        visibility(actor,setting(F::PlayerInvisible)!=0);
        if(setting(F::PoliceIgnore)||actor.ignoresPolice)n::SET_POLICE_IGNORE_PLAYER(player,setting(F::PoliceIgnore)!=0);
        if(setting(F::EveryoneIgnore)||actor.ignoresEveryone)n::SET_EVERYONE_IGNORE_PLAYER(player,setting(F::EveryoneIgnore)!=0);
        if(setting(F::Seatbelt)||actor.seatbelt)n::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(player,setting(F::Seatbelt)?1:0);
        actor.ignoresPolice=setting(F::PoliceIgnore)!=0;actor.ignoresEveryone=setting(F::EveryoneIgnore)!=0;
        actor.seatbelt=setting(F::Seatbelt)!=0;
        if(setting(F::Stamina))n::_RESTORE_PED_STAMINA(player,100.f);
        if(setting(F::NoCops))n::SET_CREATE_RANDOM_COPS(false);
        if(setting(F::NoBoats))n::SET_RANDOM_BOATS(false);
        if(setting(F::NoTrains))n::SET_RANDOM_TRAINS(false);
        if(setting(F::HoldWeather) && selectedWeather && !event)n::SET_WEATHER_TYPE(selectedWeather,true,false,true,0.f,false,false);
        if(setting(F::PcClock) && !state.paused && !event){
            SYSTEMTIME t{};GetLocalTime(&t);n::SET_CLOCK_TIME(t.wHour,t.wMinute,t.wSecond,false);
        }
    }
    const int rate=setting(F::Run);
    if(rate || actor.run)n::SET_PED_MOVE_RATE_OVERRIDE(player,rate?rate/100.f:1.f);
    actor.run=rate!=0;
    if(setting(F::Speed))n::SET_TIME_SCALE(setting(F::Speed)/100.f);
    updateDensity(setting(F::Traffic),true);updateDensity(setting(F::PedDensity),false);
    if(setting(F::Flee))n::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(player);
    if(setting(F::SuperJump)){
        const bool jumping=n::IS_PED_JUMPING(player);
        if(jumping && !jumpStarted)launch(player,8.f,16.f);
        jumpStarted=jumping;
    }
    if(setting(F::OneShot)||setting(F::ExplosiveShots)||setting(F::IncendiaryShots)||setting(F::ForceShots))aimedShots(now);
    const bool carEffects=setting(F::CarVisible)||setting(F::CarProtection)||setting(F::AutoRepair)||setting(F::Power)||setting(F::TopSpeed)||setting(F::Grip);
    const bool telemetry=(setting(F::Coords)||setting(F::Speedometer)) && now>=nextHud;
    if(carEffects || telemetry || car.entity.lo || car.entity.hi){
        const Ref v=n::GET_VEHICLE_PED_IS_USING(player,false);
        const bool inCar=exists(v);
        const bool changedCar=bind(car,(carEffects && inCar)?v:Ref{});
        if(carEffects && inCar){
            if(changedCar){
                constexpr uint64_t roadModels[]{
#include "community_road.inc"
                };
                car.road=std::binary_search(std::begin(roadModels),std::end(roadModels),model(v));
                gripTick=0;
            }
            if(car.topSpeed!=setting(F::TopSpeed)){
                car.topSpeed=setting(F::TopSpeed);
                n::MODIFY_VEHICLE_TOP_SPEED(v,float(car.topSpeed));
            }
            if(car.road && setting(F::Grip))grip(v);
            if(changedCar || slow){
                visibility(car,setting(F::CarVisible)!=0);
                protection(car,setting(F::CarProtection)!=0);
                if(setting(F::AutoRepair)){
                    n::SET_VEHICLE_FIXED(v);n::SET_VEHICLE_ENGINE_HEALTH(v,1000.f);n::SET_VEHICLE_BODY_HEALTH(v,1000.f);
                    n::SET_VEHICLE_PETROL_TANK_HEALTH(v,1000.f);n::SET_VEHICLE_DIRT_LEVEL(v,0.f);
                }
            }
            const int power=setting(F::Power);
            if(power || car.power)n::SET_VEHICLE_CHEAT_POWER_INCREASE(v,power?float(power):1.f);
            car.power=power!=0;
        }
        if(telemetry){
            nextHud=now+100;
            const Ref mover=inCar?v:player;
            if(setting(F::Coords)){
                const auto p=n::GET_ENTITY_COORDS(mover,false);
                state.position[0]=p.x;state.position[1]=p.y;state.position[2]=p.z;
                state.headingDegrees=n::GET_ENTITY_HEADING(mover)*57.2957795f;
            }
            if(setting(F::Speedometer))state.speedKmh=n::GET_ENTITY_SPEED(mover)*3.6f;
        }
    }
}
void resetSession(){
    worldDisarm::reset();
    worldSpeed::reset();
    worldRiot::reset();
    stopMotion();
    restore(actor);restore(car);
    if(setting(F::Speed))n::SET_TIME_SCALE(1.f);
    if(setting(F::NoCops))n::SET_CREATE_RANDOM_COPS(true);
    if(setting(F::NoBoats))n::SET_RANDOM_BOATS(true);
    if(setting(F::NoTrains))n::SET_RANDOM_TRAINS(true);
    if(setting(F::HoldWeather))n::CLEAR_WEATHER_TYPE_PERSIST();
    std::fill_n(state.featureSettings,originalFeatureCount,0);
    std::fill_n(state.extraSettings,featureCount-originalFeatureCount,0);
    resetActorTimers();gripTick=0;
    if(sixStars)n::SET_MAX_WANTED_LEVEL(5);
    sixStars=false;
    selectedWeather=0;nextSlowTick=0;nextHud=0;jumpStarted=false;
}
void command(const Request& request,uint64_t now){
    const auto* row=findFeature(request.key);
    if(!row){say("无法识别该原生操作。");return;}
    const auto id=row->id;
    const int v=request.value;
    if((row->mode==FeatureMode::Toggle && v!=0 && v!=1) ||
       (!row->choices.empty() && std::none_of(row->choices.begin(),row->choices.end(),[v](Choice c){return c.value==v;}))){
        say("该选项没有这个取值。");return;
    }
    if(row->mode==FeatureMode::Toggle || row->mode==FeatureMode::Setting){
        if(id==F::Flee && v && state.worldRiot)worldRiot::set(false);
        if(id==F::Movement){
            if(v && (event||visit||travel||!n::IS_SCREEN_FADED_IN()||!n::IS_GAMEPLAY_CAM_RENDERING())){
                say("请在可自由移动时启用穿行或固定位置。");return;
            }
            stopMotion();
        }
        if(id==F::HoldWeather && v && !selectedWeather){say("请先在天气菜单选择一种天气。");return;}
        if(id==F::PcClock && v && state.paused){say("请先恢复时钟，再开启跟随电脑时间。");return;}
        if(id==F::Speed && !v && setting(id))n::SET_TIME_SCALE(1.f);
        if(id==F::NoCops && !v && setting(id))n::SET_CREATE_RANDOM_COPS(true);
        if(id==F::NoTrains && !v && setting(id))n::SET_RANDOM_TRAINS(true);
        if(id==F::NoBoats && !v && setting(id))n::SET_RANDOM_BOATS(true);
        if(id==F::HoldWeather && !v && setting(id))n::CLEAR_WEATHER_TYPE_PERSIST();
        if(id==F::SuperJump)jumpStarted=false;
        if(id==F::Regen){lastHp=0;nextRegen=regenAt=0;}
        if(id==F::Grip)gripTick=0;
        if(v && (id==F::ExplosiveShots||id==F::IncendiaryShots||id==F::ForceShots)){
            setting(F::ExplosiveShots)=setting(F::IncendiaryShots)=setting(F::ForceShots)=0;
        }
        setting(id)=v;nextSlowTick=0;nextHud=0;
        char msg[180];snprintf(msg,sizeof(msg),"%s · %s",row->label,
            row->mode==FeatureMode::Toggle?(v?"开":"关"):
            std::find_if(row->choices.begin(),row->choices.end(),[v](Choice c){return c.value==v;})->label);
        say(msg);return;
    }
    const Ref vehicle=n::GET_VEHICLE_PED_IS_USING(player,false);
    const bool inCar=exists(vehicle);
    const bool shortcut=v==vehicleShortcut && (id==F::Boost || id==F::Stop || id==F::CarJump);
    if(shortcut && (menuFocus || !inCar || !n::IS_SCREEN_FADED_IN() || !n::IS_GAMEPLAY_CAM_RENDERING()))return;
    if(row->group==FeatureGroup::Vehicle && !inCar){say("请先坐进要操作的车辆。");return;}
    const Ref mover=inCar?vehicle:player;
    if(row->group==FeatureGroup::Travel && (event||visit||travel||n::IS_PLAYER_TELEPORT_ACTIVE()||!n::IS_SCREEN_FADED_IN())){
        say("请先完成当前转场或退出正在预览的事件。");return;
    }
    if(row->group==FeatureGroup::Travel && id!=F::BringPartner && setting(F::Movement))stopMotion();
    char msg[180];
    switch(id){
    case F::MaxHealth:
        n::SET_PED_MAX_HEALTH(player,v);n::SET_ENTITY_HEALTH(player,v,{},false,false);
        snprintf(msg,sizeof(msg),"当前生命 %d，生命上限 %d。",n::GET_ENTITY_HEALTH(player),n::GET_ENTITY_MAX_HEALTH(player,false));say(msg);return;
    case F::Wanted:
        n::CLEAR_PLAYER_WANTED_LEVEL(player);
        if(v==6){n::SET_MAX_WANTED_LEVEL(6);n::_SET_MAX_WANTED_LEVEL_2(20000);}
        else if(sixStars)n::SET_MAX_WANTED_LEVEL(5);
        sixStars=v==6;
        if(v)n::VI_RAISE_PLAYER_WANTED_LEVEL(player,v);
        snprintf(msg,sizeof(msg),"已请求 %d 星，当前回读 %d 星。",v,n::GET_PLAYER_WANTED_LEVEL(player));say(msg);return;
    case F::WantedCap:
        sixStars=false;n::SET_MAX_WANTED_LEVEL(v);if(v==6)n::_SET_MAX_WANTED_LEVEL_2(20000);snprintf(msg,sizeof(msg),"当前通缉上限 %d 星。",n::GET_MAX_WANTED_LEVEL());say(msg);return;
    case F::Vitals:{
        int available=0,full=0;
        for(int i=0;i<6;++i){
            const float max=n::VI_GET_PED_VITAL_MAX(player,i);
            if(max<=0 || !std::isfinite(max))continue;
            ++available;n::VI_SET_PED_VITAL(player,max,i);
            if(n::VI_GET_PED_VITAL(player,i)>=max-0.01f)++full;
        }
        if(!available){say("当前人物没有可恢复的生理指标。");return;}
        snprintf(msg,sizeof(msg),"当前人物有 %d 项生理指标，已回读满值 %d 项。",available,full);say(msg);return;
    }
    case F::RefillFocus:
        if(!n::IS_SPECIAL_ABILITY_ENABLED(player,0)){say("当前角色尚未启用专注能力。");return;}
        for(int i=0;i<16;++i){
            const float before=n::VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT(player,0);
            n::VI_CHARGE_SPECIAL_ABILITY(player,0,100.f,true,false);
            if(n::VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT(player,0)<=before)break;
        }
        snprintf(msg,sizeof(msg),"当前专注值 %.1f",n::VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT(player,0));say(msg);return;
    case F::RefillAmmo:
        if(!n::_REFILL_AMMO_IN_CURRENT_PED_WEAPON(player)){say("当前武器无法补充弹药。");return;}
        break;
    case F::Launch:launch(player,0,25);break;
    case F::Loadout:{
        static constexpr const char* names[]{"LOADOUT_CHEAT_BASIC_WEAPONS","LOADOUT_CHEAT_GUNSLINGER_WEAPONS","LOADOUT_CHEAT_HEAVY_WEAPONS","LOADOUT_CHEAT_STEALTH_WEAPONS"};
        n::_GIVE_WEAPON_COLLECTION_TO_PED(player,hash(names[v]),hash("loadout"));break;
    }
    case F::Wash:n::SET_VEHICLE_DIRT_LEVEL(vehicle,0);break;
    case F::Tyres:for(int i=0;i<8;++i)n::SET_VEHICLE_TYRE_FIXED(vehicle,i);break;
    case F::Doors:
        if(v)for(int i=0;i<6;++i)n::SET_VEHICLE_DOOR_OPEN(vehicle,i,false,false);
        else n::SET_VEHICLE_DOORS_SHUT(vehicle,false);
        break;
    case F::Locks:n::SET_VEHICLE_DOORS_LOCKED(vehicle,v);break;
    case F::Lights:n::SET_VEHICLE_LIGHTS(vehicle,v);break;
    case F::Engine:n::SET_VEHICLE_ENGINE_ON(vehicle,true,true,false);break;
    case F::Boost:n::SET_VEHICLE_FORWARD_SPEED(vehicle,n::GET_ENTITY_SPEED(vehicle)+vehicleBoostStep(v),false);break;
    case F::Stop:n::SET_VEHICLE_FORWARD_SPEED(vehicle,0,false);break;
    case F::CarJump:launch(vehicle,n::GET_ENTITY_SPEED(vehicle),9.f);break;
    case F::Upright:{
        auto rot=n::GET_ENTITY_ROTATION(vehicle,2);n::SET_ENTITY_ROTATION(vehicle,{0,0,rot.z,0},2,true);break;
    }
    case F::Detonate:n::EXPLODE_VEHICLE(vehicle,true,false,{});break;
    case F::NearestSeat:{
        const Ref nearest=n::GET_CLOSEST_VEHICLE(n::GET_ENTITY_COORDS(player,false),50.f,0,70);
        if(!exists(nearest)){say("50 米内未找到车辆。");return;}
        n::SET_PED_INTO_VEHICLE(player,nearest,-1);boarding=Boarding{nearest,now+4000};say("等待游戏确认驾驶位。");return;
    }
    case F::ToPartner:case F::BringPartner:{
        auto partner=n::VI_GET_SECONDARY_PLAYER_PED();
        if(!exists(partner)||same(partner,player)){say("另一位主角当前未载入。");return;}
        if(id==F::ToPartner){
            const auto p=n::GET_ENTITY_COORDS(partner,false);
            if(!std::isfinite(p.z)||p.z < -100.f || p.z > 3000.f){say("另一位主角当前位于地图外。");return;}
            const auto destination=n::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(partner,{0,-2.5f,0,0});
            if(inCar){vehicleTravel::start(vehicle,destination,false,TravelTarget::Exact,now);return;}
            teleport(mover,destination);
        }else teleport(partner,n::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(player,{0,2.5f,0,0}));
        break;
    }
    case F::StepForward:case F::StepUp:case F::StepDown:
        teleport(mover,n::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(mover,{0,id==F::StepForward?5.f:0.f,id==F::StepUp?5.f:id==F::StepDown?-5.f:0.f,0}));break;
    case F::Hour:
        if(setting(F::PcClock)){say("请先关闭跟随电脑本地时间。");return;}
        n::SET_CLOCK_TIME(v,0,0,false);break;
    case F::Rain:n::SET_RAIN(v/100.f);break;
    case F::Wind:n::SET_WIND_SPEED(float(v));break;
    case F::Gravity:n::SET_GRAVITY_LEVEL(v);break;
    case F::ClearArea:n::CLEAR_AREA(n::GET_ENTITY_COORDS(player,false),50.f,0);break;
    case F::Explosion:n::ADD_EXPLOSION(n::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(player,{0,12,0,0}),2,1.f,true,false,1.f);break;
    case F::ClearEffects:n::CLEAR_TIMECYCLE_MODIFIER();break;
    case F::SkipTrack:n::SKIP_RADIO_FORWARD();break;
    case F::StopShake:n::STOP_GAMEPLAY_CAM_SHAKING(true);break;
    case F::LogPosition:{
        auto p=n::GET_ENTITY_COORDS(mover,false);
        snprintf(msg,sizeof(msg),"X %.2f   Y %.2f   Z %.2f",p.x,p.y,p.z);say(msg);return;
    }
    case F::EntityCounts:{
        int peds=shvi::world_get_all(SHVI_ENTITY_PED,nullptr,0);
        int vehicles=shvi::world_get_all(SHVI_ENTITY_VEHICLE,nullptr,0);
        int objects=shvi::world_get_all(SHVI_ENTITY_OBJECT,nullptr,0);
        if(peds<0 || vehicles<0 || objects<0){say("当前世界的实体数量尚不可读。");return;}
        snprintf(msg,sizeof(msg),"已载入：%d 人物，%d 车辆，%d 物体。",peds,vehicles,objects);say(msg);return;
    }
    default:say("该原生操作没有可用的处理方法。");return;
    }
    if(!shortcut){snprintf(msg,sizeof(msg),"已调用：%s",row->label);say(msg);}
}
}
