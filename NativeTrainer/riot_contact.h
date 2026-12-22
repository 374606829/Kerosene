#pragma once
#include <cstdint>

namespace trainer::riot {
enum class Order { wait, pursue, melee, direct };

// One actor, one already selected opponent. The selection clock lives in
// world_riot, never here. Native actions and incoming hits take precedence.
struct Contact {
    std::uint64_t issuedAt{},busyUntil{},progressAt{};
    float bestRange{};
    Order last{Order::wait};
    bool inReach{};

    void busy(std::uint64_t now){busyUntil=now+800;}
    Order step(std::uint64_t now,float metres,bool fleeing,bool fighting,bool paired,bool canDirect){
        if(now<busyUntil)return Order::wait;
        const bool close=metres<=4.f;
        const auto elapsed=now-issuedAt;
        const auto issue=[&](Order order){
            last=order;issuedAt=now;inReach=close;
            bestRange=metres;progressAt=now;
            return order;
        };
        // A paired animation can exist without an AI combat task. Give an
        // existing pair time to finish, otherwise establish combat first.
        if(last==Order::wait){
            if(paired && !fleeing){issuedAt=now;last=Order::melee;inReach=close;return Order::wait;}
            return issue(Order::pursue);
        }
        if(fleeing || !close){
            // Combat state can remain true while a follow order carries
            // the actor away. Leave a working route alone as it closes in.
            if(metres+0.75f<bestRange){bestRange=metres;progressAt=now;}
            if(elapsed<1200)return Order::wait;
            const bool drifting=elapsed>=2400 && metres>bestRange+1.5f;
            const bool stalled=metres<=10.f && now-progressAt>=5000;
            if(fleeing || inReach || last!=Order::pursue || (!fighting && elapsed>=2400) ||
               drifting || stalled || elapsed>=15000)
                return issue(Order::pursue);
            return Order::wait;
        }
        inReach=true;
        // A stale melee target alone is not proof of an active exchange.
        if(paired && (elapsed<3500 || now<busyUntil+2000))return Order::wait;
        if(last==Order::pursue){
            if(elapsed<400)return Order::wait;
            return issue(Order::melee);
        }
        if(elapsed<2600)return Order::wait;
        if(last==Order::melee && canDirect)return issue(Order::direct);
        return issue(fighting?Order::melee:Order::pursue);
    }
};
}
