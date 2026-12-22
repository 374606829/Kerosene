#pragma once
#include <cstdint>

namespace trainer::riot {
// Cumulative event counters. Damage events, paired animation requests and
// actual HP changes are different measurements.
struct Feedback {
    std::uint32_t incoming{},outgoing{},protectedHits{};
    std::uint32_t god{},ready{};
};
using WatchContact=void(__cdecl*)(std::uint32_t,std::uint32_t,int,Feedback*);
inline constexpr int incomingMelee=1,outgoingMelee=2;
using ShareGod=void(__cdecl*)(int);
using SharedGodActive=int(__cdecl*)();
using PublishHeroes=void(__cdecl*)(std::uint32_t,std::uint32_t);
constexpr std::uint64_t pairKey(std::uint32_t player,std::uint32_t other){
    return player && other && player!=other ? (std::uint64_t(player)<<32)|other : 0;
}
}
