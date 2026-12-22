namespace worldSpeed {
constexpr uint64_t tryGetControlInput=0x2FB102F52A8CC950ULL;
constexpr uint64_t isHandbrakeOn=0x2BDACD959D4223F0ULL;
constexpr uint64_t serviceBrakeKey=0x0E83633C00000000ULL;
constexpr uint32_t accelerateAction=0x02DC27EC,brakeAction=0x3217E4BD;
constexpr uint32_t handbrakeAction=0x0C1C2A6C,alternateHandbrakeAction=0xAC4B1D5C;

std::vector<Ref> vehicles;
std::map<std::pair<uint64_t,uint64_t>,traffic::SpeedSample> samples;
std::map<std::pair<uint64_t,uint64_t>,Ref> railCars;
uint64_t nextScan{};
uint64_t nextReachedTrace{},nextRetryTrace{},nextPlayerTrace{};
bool canReadHandbrake{},canReadBrake{};

void reset(){
    state.trafficMultiplier=1.f;
    vehicles.clear();samples.clear();railCars.clear();nextScan=0;
    nextReachedTrace=0;nextRetryTrace=0;nextPlayerTrace=0;
}

void set(float multiplier){
    if(!std::isfinite(multiplier) || multiplier<traffic::minMultiplier || multiplier>traffic::maxMultiplier){
        say("请输入 1 到 1000 之间的车辆速度倍率。");return;
    }
    if(multiplier==1.f){reset();say("已恢复原版车辆速度控制。");return;}
    if(!shvi::native_exists("GET_ENTITY_SPEED_VECTOR") ||
       shvi::world_get_all(SHVI_ENTITY_VEHICLE,nullptr,0)<0){
        say("当前故事世界的车辆池或速度接口尚未就绪。");return;
    }
    state.trafficMultiplier=multiplier;
    canReadHandbrake=shvi::native_exists(isHandbrakeOn);
    canReadBrake=shvi::native_exists(tryGetControlInput);
    nextReachedTrace=0;nextRetryTrace=0;nextPlayerTrace=0;
    char text[100];std::snprintf(text,sizeof(text),"世界车辆速度倍率 %.4g×。",multiplier);say(text);
}

bool isBraking(Ref vehicle,float along,bool playerDriving,bool rail){
    if(playerDriving && (n::IS_CONTROL_PRESSED(0,handbrakeAction) ||
                         n::IS_CONTROL_PRESSED(0,alternateHandbrakeAction) ||
                         traffic::usesBrakePedal(along,n::IS_CONTROL_PRESSED(0,accelerateAction),
                                                 n::IS_CONTROL_PRESSED(0,brakeAction))))return true;
    if(canReadHandbrake && shvi::invoke<bool>(isHandbrakeOn,vehicle.lo,vehicle.hi))return true;
    if(!rail && n::IS_VEHICLE_STOPPED_AT_TRAFFIC_LIGHTS(vehicle))return true;
    // The read uses the same control key as the game's SET_VEHICLE_BRAKE.
    float brake{};
    return canReadBrake && shvi::invoke<bool>(tryGetControlInput,vehicle.lo,vehicle.hi,serviceBrakeKey,&brake) &&
        brake>0.f;
}

const char* apply(Ref vehicle,Vec velocity,float speed,float along,traffic::SpeedSample& sample,uint64_t now,bool rail){
    if(rail){
        n::SET_TRAIN_SPEED(vehicle,std::copysign(sample.target,along));
        return "rail";
    }
    // The vehicle command also updates the path used by kinematic traffic.
    // Use one command per tick so a deferred forward request is not followed by
    // a conflicting vector write. Try the vector path on persistent misses.
    const bool longitudinal=std::abs(along)>=0.95f*speed;
    const bool alternate=now-sample.firstMismatch>=200;
    if(longitudinal && (!alternate || !sample.tryVector)){
        sample.tryVector=alternate;
        n::SET_VEHICLE_FORWARD_SPEED(vehicle,std::copysign(sample.target,along),false);
        return "forward";
    }
    sample.tryVector=false;
    const float ratio=sample.target/speed;
    n::SET_ENTITY_VELOCITY(vehicle,{velocity.x*ratio,velocity.y*ratio,velocity.z*ratio,0.f});
    return "vector";
}

void process(Ref vehicle,float multiplier,uint64_t now,bool playerDriving){
    // GET_ENTITY_SPEED_VECTOR takes the entity reference in its first two cells.
    auto v=shvi::invoke<Vec>(shvi::sdk::EngineHash("GET_ENTITY_SPEED_VECTOR"),vehicle.lo,vehicle.hi,false);
    float speed=std::hypot(v.x,v.y,v.z);
    Vec heading{};
    if(speed<traffic::startSpeed){
        const float scalar=n::GET_ENTITY_SPEED(vehicle);
        if(scalar>=traffic::startSpeed && std::isfinite(scalar)){
            // Use the local velocity sign if a low-detail vehicle exposes a
            // scalar and direction without a usable world-space vector.
            const auto local=shvi::invoke<Vec>(shvi::sdk::EngineHash("GET_ENTITY_SPEED_VECTOR"),vehicle.lo,vehicle.hi,true);
            heading=n::GET_ENTITY_FORWARD_VECTOR(vehicle);
            const float signedSpeed=std::copysign(scalar,local.y);
            v={heading.x*signedSpeed,heading.y*signedSpeed,heading.z*signedSpeed,0.f};speed=scalar;
        }
    }
    auto key=std::pair{vehicle.lo,vehicle.hi};
    auto rail=railCars.find(key);
    if(!std::isfinite(speed) || speed<traffic::startSpeed){
        if(rail!=railCars.end())key={rail->second.lo,rail->second.hi};
        if(auto it=samples.find(key);it!=samples.end() && it->second.seen!=now &&
           (rail==railCars.end() || same(vehicle,rail->second)))samples.erase(it);
        return;
    }
    if(rail==railCars.end() && !samples.contains(key)){
        // This predicate takes the full 64-bit model key. _GET_TRAIN_CAR
        // resolves the last linked carriage, shared by the whole train.
        if(shvi::invoke<bool>(shvi::sdk::EngineHash("IS_THIS_MODEL_A_TRAIN"),model(vehicle))){
            const auto last=n::_GET_TRAIN_CAR(vehicle);
            rail=railCars.emplace(key,last.lo || last.hi?last:vehicle).first;
        }
    }
    if(rail!=railCars.end())key={rail->second.lo,rail->second.hi};
    auto& sample=samples[key];
    if(sample.seen==now)return;
    if(heading.x==0.f && heading.y==0.f && heading.z==0.f)heading=n::GET_ENTITY_FORWARD_VECTOR(vehicle);
    const float along=v.x*heading.x+v.y*heading.y+v.z*heading.z;
    const bool onRails=rail!=railCars.end();
    const auto update=traffic::updateSpeed(sample,speed,multiplier,now,isBraking(vehicle,along,playerDriving,onRails));
    if(update==traffic::SpeedUpdate::None)return;

    const bool reached=update==traffic::SpeedUpdate::Reached;
    const char* path="readback";
    if(!reached){
        if(!exists(vehicle))return;
        path=apply(vehicle,v,speed,along,sample,now,onRails);
    }
    const uint64_t mismatchMs=reached?0:now-sample.firstMismatch;
    if(!reached && !playerDriving && mismatchMs<200)return;
    auto& nextTrace=playerDriving?nextPlayerTrace:(reached?nextReachedTrace:nextRetryTrace);
    if(now<nextTrace)return;
    nextTrace=now+500;
    const char* result=reached?"reached":(mismatchMs?"retrying":"request");
    char line[240];
    std::snprintf(line,sizeof(line),"F5 traffic %s model=%016llX player=%d rail=%d multiplier=%.4g start=%.3f target=%.3f observed=%.3f mismatch_ms=%llu path=%s",
        result,static_cast<unsigned long long>(model(vehicle)),playerDriving,onRails,multiplier,
        sample.original,sample.target,speed,static_cast<unsigned long long>(mismatchMs),path);
    shvi::api()->log(line);
}

void tick(uint64_t now){
    const float multiplier=state.trafficMultiplier;
    if(multiplier<=1.f)return;
    const auto currentVehicle=n::GET_VEHICLE_PED_IS_USING(player,false);
    if(currentVehicle.lo || currentVehicle.hi)
        process(currentVehicle,multiplier,now,same(n::GET_PED_IN_VEHICLE_SEAT(currentVehicle,-1),player));
    if(now>=nextScan){
        nextScan=now+100;
        const int count=shvi::world_get_all(SHVI_ENTITY_VEHICLE,nullptr,0);
        vehicles.resize(std::max(0,count));
        if(count>0){
            const int filled=shvi::world_get_all(SHVI_ENTITY_VEHICLE,vehicles.data(),count);
            vehicles.resize(std::clamp(filled,0,count));
        }
        std::erase_if(samples,[now](const auto& entry){
            return now-entry.second.seen>traffic::sampleLifetime && !exists({entry.first.first,entry.first.second});
        });
        std::erase_if(railCars,[](const auto& entry){return !exists({entry.first.first,entry.first.second}) || !exists(entry.second);});
    }
    for(const auto vehicle:vehicles){
        if(!same(vehicle,currentVehicle))process(vehicle,multiplier,now,false);
    }
}
}
