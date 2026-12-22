#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace trainer::traffic {
inline constexpr float minMultiplier=1.f,maxMultiplier=1000.f,startSpeed=0.01f;
inline constexpr uint64_t sampleLifetime=1200;

struct SpeedSample {
    float original{}, multiplier{}, target{};
    uint64_t seen{},firstMismatch{};
    bool braking{},atTarget{},tryVector{};
};

enum class SpeedUpdate {None,Apply,Reached};

inline SpeedUpdate updateSpeed(SpeedSample& sample,float measured,float multiplier,uint64_t now,bool braking){
    if(!std::isfinite(measured) || measured<startSpeed){sample={};return SpeedUpdate::None;}
    sample.seen=now;
    if(braking){
        sample.braking=true;
        sample.atTarget=false;
        sample.firstMismatch=0;
        sample.tryVector=false;
        return SpeedUpdate::None;
    }
    // A vehicle can retain some of our boost after the brakes release.
    if(!sample.original || (sample.braking && measured<sample.original))sample.original=measured;
    sample.braking=false;
    if(sample.multiplier!=multiplier){
        sample.multiplier=multiplier;
        sample.atTarget=false;
        sample.firstMismatch=0;
        sample.tryVector=false;
    }
    sample.target=sample.original*multiplier;
    if(!std::isfinite(sample.target))return SpeedUpdate::None;
    const float tolerance=std::min(sample.target*0.02f,(sample.target-sample.original)*0.25f);
    if(std::abs(measured-sample.target)<=tolerance){
        sample.firstMismatch=0;
        sample.tryVector=false;
        if(sample.atTarget)return SpeedUpdate::None;
        sample.atTarget=true;
        return SpeedUpdate::Reached;
    }
    sample.atTarget=false;
    if(!sample.firstMismatch)sample.firstMismatch=now;
    return SpeedUpdate::Apply;
}

inline bool usesBrakePedal(float forwardSpeed,bool accelerate,bool brake){
    return forwardSpeed<0.f?accelerate:brake;
}
}
