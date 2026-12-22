namespace vehicleAccess {
// The same INPUT_ENTER hash used by the retail vehicle interaction script.
constexpr uint32_t enterControl=0xCEFD9220;
struct Entry {
    Ref target{};
    uint64_t selectUntil{},deadline{},settledAt{},checkAt{};
    bool askedDriver{},enterSubmitted{};
    unsigned securityRetries{};
};
std::optional<Entry> entry;
bool wasPressed{};

bool available(){
    return shvi::native_exists("GET_VEHICLE_PED_IS_ENTERING") &&
           shvi::native_exists("TASK_ENTER_VEHICLE") &&
           shvi::native_exists("TASK_LEAVE_VEHICLE") &&
           shvi::native_exists("_0xE0EF4FFB6A7C23C7") &&
           shvi::native_exists("_0xEF7185CF3B34C7C6") &&
           shvi::native_exists("SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER") &&
           shvi::native_exists("SET_VEHICLE_IS_STOLEN") &&
           shvi::native_exists("IS_VEHICLE_STOLEN") &&
           shvi::native_exists("SET_VEHICLE_ALARM") &&
           shvi::native_exists("IS_VEHICLE_ALARM_ACTIVATED") &&
           shvi::native_exists("_0xBAF45734DD937C4E");
}
void toggle(bool enable){
    if(enable && !available()){say("当前游戏接口缺少复制钥匙所需功能。");return;}
    state.keyClone=enable;
    entry.reset();
    wasPressed=true; // Wait for release, including when closing the F5 menu with a controller.
    say(enable?"复制钥匙已开启。靠近车辆，按游戏原本的上车键。":"复制钥匙已关闭。");
}
bool usable(Ref vehicle){
    return exists(vehicle) && !n::IS_ENTITY_DEAD(vehicle);
}
bool hotwireAvailable(){
    return shvi::native_exists("GET_VEHICLE_PED_IS_ENTERING") &&
           shvi::native_exists("GET_SEAT_PED_IS_TRYING_TO_ENTER") &&
           shvi::native_exists("_0xE0EF4FFB6A7C23C7");
}
void bypassHotwire(){
    if(!state.minigameSuccess || state.keyClone || !state.ready || menuFocus || visit || travel ||
       !hotwireAvailable() || n::GET_SEAT_PED_IS_TRYING_TO_ENTER(player)!=-1)return;
    const auto target=n::GET_VEHICLE_PED_IS_ENTERING(player,false);
    if(!usable(target))return;
    // Set only the original hotwire requirement on the engine-selected car.
    // Keep the stock driver task and the vehicle's locks and ownership.
    shvi::nativedb::VEHICLE::_0xE0EF4FFB6A7C23C7(target,false);
}
Ref nearbyTarget(){
    // The game can omit the entry task altogether when the tool is locked.
    // In that case choose a reachable vehicle by door distance and approach direction.
    Ref nearby[1024]{};
    const auto count=std::clamp(shvi::world_get_all(SHVI_ENTITY_VEHICLE,nearby,1024),0,1024);
    const auto origin=n::GET_ENTITY_COORDS(player,false);
    const auto forward=n::GET_ENTITY_FORWARD_VECTOR(player);
    constexpr auto driverDoor=static_cast<int32_t>(shvi::sdk::EngineHash("door_dside_f"));
    constexpr auto passengerDoor=static_cast<int32_t>(shvi::sdk::EngineHash("door_pside_f"));
    Ref result{};
    float best=100.f;
    for(int i=0;i<count;++i){
        Ref vehicle=nearby[i];
        if(!usable(vehicle))continue;
        const auto center=n::GET_ENTITY_COORDS(vehicle,false);
        if(distance2(origin,center)>100.f || std::abs(origin.z-center.z)>3.f)continue;
        float score=100.f;
        bool hasDoor=false;
        for(auto name:{driverDoor,passengerDoor}){
            const int bone=n::GET_ENTITY_BONE_INDEX_BY_NAME(vehicle,name);
            if(bone<0)continue;
            hasDoor=true;
            const auto pos=n::GET_WORLD_POSITION_OF_ENTITY_BONE(vehicle,bone);
            const auto dist=distance2(origin,pos);
            if(dist>4.5f*4.5f || std::abs(origin.z-pos.z)>2.f)continue;
            const auto approach=(pos.x-origin.x)*forward.x+(pos.y-origin.y)*forward.y;
            if(approach < -0.8f)continue;
            score=std::min(score,dist+(name==driverDoor?0.f:0.25f));
        }
        if(score==100.f){
            if(hasDoor)continue;
            const auto offset=n::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS(vehicle,origin);
            if((center.x-origin.x)*forward.x+(center.y-origin.y)*forward.y < -0.8f ||
               std::abs(offset.x)>2.4f || std::abs(offset.y)>3.2f)continue;
            score=distance2(origin,center)+4.f;
        }
        if(score<best && n::HAS_ENTITY_CLEAR_LOS_TO_ENTITY(player,vehicle,true,false)){
            best=score;result=vehicle;
        }
    }
    return result;
}
// Read the same fitted slots used by Kerosene's vehicle-part inspector. The script
// native can return zero outside the mod shop even when a part is still fitted.
constexpr uint32_t trackerSlot=0x8C570222;
constexpr uint32_t alarmSlot=static_cast<uint32_t>(shvi::sdk::EngineHash("alarm"));
constexpr uint32_t trackerItems[]{0x8BC8BE8D,0x3A402C7E,0xBCD8A25F,0x6CFDDD3E,0x2147F71C};
constexpr uintptr_t modComponentRva=0x04E681D0, readPartRva=0x01244DC0;
struct Parts {uint32_t tracker{},alarm{};};

bool partReaderMatches(uintptr_t base){
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 pe{};
    constexpr std::array<uint8_t,12> compSig{0xB8,0x11,0x05,0,0,0x48,0x8D,0x15,0xD4,0x71,0xD5,0x05};
    constexpr std::array<uint8_t,12> partSig{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x53,0x48};
    std::array<uint8_t,12> comp{},part{};
    using fitnessRuntime::read;
    return read(base,dos) && dos.e_magic==IMAGE_DOS_SIGNATURE && dos.e_lfanew>=0x40 && dos.e_lfanew<=0x1000 &&
           read(base+dos.e_lfanew,pe) && pe.Signature==IMAGE_NT_SIGNATURE && pe.FileHeader.TimeDateStamp==1794606036 &&
           pe.OptionalHeader.SizeOfImage==0x0B06D000 && read(base+modComponentRva,comp) && comp==compSig &&
           read(base+readPartRva,part) && part==partSig;
}

bool getParts(uintptr_t base,uint32_t ecs,Parts* out){
    using Component=uintptr_t(__fastcall*)(uint32_t);
    using ReadSlot=void(__fastcall*)(uint32_t*,uint32_t,uint32_t);
    __try {
        if(!reinterpret_cast<Component>(base+modComponentRva)(ecs))return false;
        const auto readSlot=reinterpret_cast<ReadSlot>(base+readPartRva);
        readSlot(&out->tracker,ecs,trackerSlot);
        readSlot(&out->alarm,ecs,alarmSlot);
        return out->tracker!=trackerSlot && out->alarm!=alarmSlot;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

std::optional<Parts> installedParts(Ref vehicle){
    static uintptr_t checkedBase{};
    static bool matched{};
    const auto base=titleImage.load();
    if(base!=checkedBase){checkedBase=base;matched=partReaderMatches(base);}
    if(!matched)return std::nullopt;
    const auto object=reinterpret_cast<uintptr_t>(shvi::entity_ptr(vehicle));
    uint32_t ecs{};
    Parts parts{};
    if(object && fitnessRuntime::read(object+0x9C,ecs) && ecs && getParts(base,ecs,&parts))return parts;
    return std::nullopt;
}

void disableSecurity(Ref vehicle,const std::optional<Parts>& parts){
    constexpr auto remove=shvi::sdk::EngineHash("_0xBAF45734DD937C4E");
    n::SET_VEHICLE_ALARM(vehicle,false);
    if(parts){
        if(parts->tracker){
            shvi::invoke<void>(remove,vehicle.lo,vehicle.hi,parts->tracker);
            shvi::invoke<void>(remove,vehicle.lo,vehicle.hi,trackerSlot);
        }
        if(parts->alarm){
            shvi::invoke<void>(remove,vehicle.lo,vehicle.hi,parts->alarm);
            shvi::invoke<void>(remove,vehicle.lo,vehicle.hi,alarmSlot);
        }
        return;
    }
    for(auto item:trackerItems)shvi::invoke<void>(remove,vehicle.lo,vehicle.hi,item);
    shvi::invoke<void>(remove,vehicle.lo,vehicle.hi,trackerSlot);
    shvi::invoke<void>(remove,vehicle.lo,vehicle.hi,alarmSlot);
}

void markOwned(Ref vehicle){
    n::SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER(vehicle,true);
    n::SET_VEHICLE_IS_STOLEN(vehicle,false);
}

void prepareEntry(Ref vehicle){
    markOwned(vehicle);
    disableSecurity(vehicle,installedParts(vehicle));
    n::SET_VEHICLE_DOORS_LOCKED(vehicle,1);
    n::SET_VEHICLE_DOORS_LOCKED_FOR_ALL_PLAYERS(vehicle,false);
    n::SET_VEHICLE_INDIVIDUAL_DOORS_LOCKED(vehicle,0,1);
    // These are the two original vehicle access-state setters used by the
    // title's security worker (bits 13 and 12 in its vehicle access flags).
    shvi::nativedb::VEHICLE::_0xE0EF4FFB6A7C23C7(vehicle,false);
    shvi::nativedb::VEHICLE::_0xEF7185CF3B34C7C6(vehicle,false);
}

void checkSecurity(Entry& run,uint64_t now){
    if(now<run.checkAt)return;
    const auto parts=installedParts(run.target);
    const bool alarm=n::IS_VEHICLE_ALARM_ACTIVATED(run.target);
    const bool stolen=n::IS_VEHICLE_STOLEN(run.target);
    const bool securityActive=alarm || (parts && (parts->tracker || parts->alarm));
    const auto elapsed=now-run.settledAt;
    if((stolen || securityActive) && run.securityRetries<3){
        ++run.securityRetries;
        if(stolen)markOwned(run.target);
        if(securityActive)disableSecurity(run.target,parts);
        run.checkAt=now+400;
        return;
    }
    if(elapsed>=5000){
        if(stolen || securityActive){
            say("已坐进驾驶位，车辆防盗状态未通过回读。");
        }else if(!parts){
            say("已坐进驾驶位，报警和失窃标记已清除，追踪器槽位无法回读。");
        }else{
            say("已坐进驾驶位，确认没有追踪器、报警器或失窃标记。");
        }
        entry.reset();
        return;
    }
    run.checkAt=run.settledAt+(elapsed<1500?1500:5000);
}

void tick(uint64_t now){
    if(!state.keyClone)return;
    const bool pressed=state.ready && n::IS_CONTROL_PRESSED(0,enterControl);
    const bool started=pressed && !wasPressed;
    wasPressed=pressed;
    if(!state.ready || visit || travel || boarding || n::IS_PLAYER_TELEPORT_ACTIVE() ||
       !n::IS_SCREEN_FADED_IN() || !n::IS_GAMEPLAY_CAM_RENDERING() || n::IS_PED_DEAD_OR_DYING(player,true)){
        entry.reset();return;
    }
    if(started && !entry && !menuFocus && !n::IS_PED_IN_ANY_VEHICLE(player,false,false,false)){
        entry=Entry{{},now+220,now+9500};
    }
    if(!entry)return;
    auto& run=*entry;
    if(!(run.target.lo || run.target.hi)){
        const auto selected=n::GET_VEHICLE_PED_IS_ENTERING(player,false);
        if(usable(selected) && distance2(n::GET_ENTITY_COORDS(player,false),n::GET_ENTITY_COORDS(selected,false))<144.f)
            run.target=selected;
        if(!run.target.lo && !run.target.hi && now>=run.selectUntil)run.target=nearbyTarget();
        if(!run.target.lo && !run.target.hi){
            if(now>=run.selectUntil){entry.reset();say("附近没有可进入的车辆。");}
            return;
        }
        const Ref driver=n::GET_PED_IN_VEHICLE_SEAT(run.target,-1);
        const auto partner=n::VI_GET_SECONDARY_PLAYER_PED();
        if(exists(driver) && exists(partner) && same(driver,partner)){
            entry.reset();say("另一位主角正在驾驶这辆车。");return;
        }
        shvi::api()->log("F5 key clone: preparing selected vehicle");
        prepareEntry(run.target);
    }
    if(!usable(run.target)){entry.reset();return;}
    const auto driver=n::GET_PED_IN_VEHICLE_SEAT(run.target,-1);
    const bool inVehicle=n::IS_PED_IN_ANY_VEHICLE(player,false,false,false);
    if(inVehicle && same(driver,player)){
        if(!run.settledAt){
            run.settledAt=now;
            run.checkAt=now+250;
            markOwned(run.target);
            n::SET_VEHICLE_ALARM(run.target,false);
            say("已确认驾驶位，正在复查追踪器和报警状态。");
        }
        checkSecurity(run,now);
        return;
    }
    if(run.settledAt || inVehicle || distance2(n::GET_ENTITY_COORDS(player,false),n::GET_ENTITY_COORDS(run.target,false))>144.f){
        entry.reset();return;
    }
    if(now>=run.deadline){entry.reset();say("游戏未确认进入目标车辆。");return;}
    if(menuFocus || run.enterSubmitted)return;
    if(exists(driver)){
        n::DISABLE_CONTROL_ACTION(0,enterControl,true);
        if(!run.askedDriver){
            run.askedDriver=true;
            shvi::api()->log("F5 key clone: requesting driver to leave");
            n::TASK_LEAVE_VEHICLE(driver,run.target,0,{},0,0);
        }
        return;
    }
    run.enterSubmitted=true;
    shvi::api()->log("F5 key clone: submitting native enter task");
    n::TASK_ENTER_VEHICLE(player,run.target,static_cast<int>(run.deadline-now),-1,2.f,1);
}
}
