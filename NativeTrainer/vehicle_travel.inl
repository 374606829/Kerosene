namespace vehicleTravel {
void close(){
    if(travel && (travel->vehicle || travel->probeOnFoot))n::NEW_LOAD_SCENE_STOP();
    travel.reset();
}
std::vector<Seat> seats(Ref vehicle){
    std::vector<Seat> occupants;
    const int passengerSeats=std::clamp(n::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(vehicle),0,64);
    occupants.reserve(passengerSeats+1);
    for(int seat=-1;seat<passengerSeats;++seat){
        const auto ped=n::GET_PED_IN_VEHICLE_SEAT(vehicle,seat);
        if(exists(ped))occupants.push_back({seat,ped});
    }
    return occupants;
}
void start(Ref vehicle,Vec to,bool returning,TravelTarget target,uint64_t now){
    if(!n::IS_PED_IN_ANY_VEHICLE(player,false,false,false)){
        say("请等角色坐稳再传送。");return;
    }
    if(visit && visit->entered)closeVisit();
    const bool quick=target==TravelTarget::MapGround || target==TravelTarget::StoryPosition;
    Vec loadCenter=to;
    if(quick && (loadCenter.z>130.f || loadCenter.z<0.f))loadCenter.z=0.f;
    if(n::IS_LOAD_SCENE_ACTIVE() || !n::NEW_LOAD_SCENE_START_SPHERE(loadCenter,quick?160.f:85.f,0)){
        say("游戏正在加载场景，请稍后重试。");return;
    }
    if(quick)n::REQUEST_COLLISION_AT_COORD(loadCenter);
    const float heading=returning && same(returnPoint->vehicle,vehicle)?
        returnPoint->heading:n::GET_ENTITY_HEADING(vehicle);
    travel=Travel{to,player,now,returning,VehicleTravel{vehicle,model(vehicle),heading,target!=TravelTarget::Exact}};
    say("正在载入目的地，将携带原车、车载物品和乘客。");
}
std::optional<float> groundHeight(Vec to){
    Vec probe=to;
    probe.z+=500.f;
    Vec height{},normal{};
    if(!n::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(probe,shvi_p2u(&height),shvi_p2u(&normal)) ||
       !std::isfinite(height.x))return {};
    return height.x;
}
bool locateSurface(Vec& to,const VehicleTravel& trip){
    if(!trip.surfaceLanding)return true;
    const bool boat=n::IS_THIS_MODEL_A_BOAT(static_cast<uint32_t>(trip.model));
    if(boat){
        Vec probe=to;
        probe.z+=500.f;
        // The native fills a scalar at this output slot.
        Vec surface{};
        if(!n::GET_WATER_HEIGHT_NO_WAVES(probe,shvi_p2u(&surface)) || !std::isfinite(surface.x))return false;
        to.z=surface.x+0.45f;
    }else{
        const auto elevation=groundHeight(to);
        if(!elevation)return false;
        Vec minimum{},maximum{};
        shvi::invoke<void>(shvi::sdk::EngineHash("GET_MODEL_DIMENSIONS"),trip.model,shvi_p2u(&minimum),shvi_p2u(&maximum));
        to.z=*elevation+std::clamp(-minimum.z,0.35f,3.f)+0.25f;
    }
    return true;
}
void stepGroundOnFoot(uint64_t now){
    auto& plan=*travel;
    if(!state.ready || !same(plan.player,player) || exists(n::GET_VEHICLE_PED_IS_USING(player,false)) ||
       !n::IS_SCREEN_FADED_IN() || n::IS_PLAYER_TELEPORT_ACTIVE()){
        close();say("角色状态已变化，传送已取消。");return;
    }
    if(now-plan.start>18000){
        close();say("未能确认目的地的地表，角色留在原处。");return;
    }
    if(now<plan.nextProbe)return;
    plan.nextProbe=now+150;
    if(!n::IS_LOAD_SCENE_LOADED())return;
    const auto height=groundHeight(plan.dest);
    if(!height)return;
    plan.dest.z=*height+0.6f;
    returnPoint=ReturnLocation{n::GET_ENTITY_COORDS(player,true)};
    n::NEW_LOAD_SCENE_STOP();
    plan.probeOnFoot=false;
    plan.start=now;
    streamTo(plan.dest);
}
void step(uint64_t now){
    auto& plan=*travel;
    auto& trip=*plan.vehicle;
    const auto vehicle=trip.vehicle;
    if(!state.ready || !same(plan.player,player) || !exists(vehicle) || model(vehicle)!=trip.model){
        close();say("原车或角色已离开当前世界，带车传送已结束。");return;
    }
    if(!trip.movedAt){
        if(!same(n::GET_VEHICLE_PED_IS_USING(player,false),vehicle) ||
           !n::IS_PED_IN_ANY_VEHICLE(player,false,false,false)){
            close();say("角色离开了原车，传送已取消。");return;
        }
        if(now-plan.start>18000){
            close();say("未能载入目的地或找到适合原车的落点，车辆留在原处。");return;
        }
        if(now<trip.nextPoll)return;
        trip.nextPoll=now+150;
        if(!n::IS_LOAD_SCENE_LOADED())return;
        auto destination=plan.dest;
        if(!locateSurface(destination,trip))return;
        shvi::api()->log("F5 vehicle travel: scene ready, reading seats");
        trip.occupants=seats(vehicle);
        if(std::none_of(trip.occupants.begin(),trip.occupants.end(),[](const Seat& seat){return same(seat.ped,player);})){
            close();say("尚未读取到角色的确切座位，车辆留在原处。");return;
        }
        trip.origin=n::GET_ENTITY_COORDS(vehicle,false);
        trip.originHeading=n::GET_ENTITY_HEADING(vehicle);
        plan.dest=destination;
        // Move the authoritative vehicle entity. The original inventory,
        // trunk storage and attachments remain owned by that instance.
        shvi::api()->log("F5 vehicle travel: moving original vehicle");
        n::SET_ENTITY_COORDS_NO_OFFSET(vehicle,destination,false,false,false,-1.f);
        n::SET_ENTITY_HEADING(vehicle,trip.heading);
        n::SET_ENTITY_VELOCITY(vehicle,{0,0,0,0});
        trip.movedAt=now;
        trip.nextPoll=now+100;
        shvi::api()->log("F5 vehicle travel: move issued");
        return;
    }
    if(now<trip.nextPoll)return;
    trip.nextPoll=now+150;
    const auto position=n::GET_ENTITY_COORDS(vehicle,false);
    const bool arrived=distance2(position,plan.dest)<225.f;
    size_t kept=0;
    bool playerSeated=false;
    if(arrived){
        for(const auto& seat:trip.occupants){
            const auto current=n::GET_PED_IN_VEHICLE_SEAT(vehicle,seat.index);
            const bool local=same(seat.ped,player);
            if(same(current,seat.ped)){
                ++kept;playerSeated|=local;continue;
            }
            if(exists(current) || !exists(seat.ped))continue;
            const auto otherVehicle=n::GET_VEHICLE_PED_IS_USING(seat.ped,false);
            if(exists(otherVehicle) && !same(otherVehicle,vehicle))continue;
            const auto pedPos=n::GET_ENTITY_COORDS(seat.ped,false);
            if(distance2(pedPos,trip.origin)<225.f || distance2(pedPos,position)<225.f)
                n::SET_PED_INTO_VEHICLE(seat.ped,vehicle,seat.index);
        }
    }
    const size_t expected=trip.occupants.size();
    const bool retained=kept==expected;
    if((!arrived || !retained) && now-trip.movedAt<2600)return;
    if(arrived && !plan.returning)returnPoint=ReturnLocation{trip.origin,vehicle,trip.originHeading};
    if(arrived && retained && plan.returning)returnPoint.reset();
    char message[180];
    if(arrived && retained)
        snprintf(message,sizeof(message),"原车已抵达，已核对 %zu 个原座位。",kept);
    else if(arrived)
        snprintf(message,sizeof(message),"原车已抵达，确认 %zu/%zu 个原座位%s。",kept,expected,playerSeated?"":"，玩家座位未确认");
    else snprintf(message,sizeof(message),"游戏未确认原车到达目的地。");
    close();
    say(message);
}
}
