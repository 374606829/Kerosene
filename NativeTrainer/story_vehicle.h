#pragma once
#include <cstdint>

namespace trainer {
// Four VM cells, in the order used by the original story000 vehicle producer.
struct alignas(16) VehicleStoryArgument {
    float position[4];
    uint64_t vehicleLo,vehicleHi;
};
static_assert(sizeof(VehicleStoryArgument)==32);

enum class VehicleStoryResult : int { Unavailable, AwaitOwner, Refused, Started };
using VehicleStoryOwner=uint32_t(__cdecl*)();
using StoryScriptCall=int(__cdecl*)(uint32_t,uint32_t,const uint64_t*,uint32_t,uint64_t*,uint32_t);
using StartVehicleStory=VehicleStoryResult(__cdecl*)(uint32_t,uint32_t*,uint64_t,uint64_t,
    const VehicleStoryArgument*,StoryScriptCall,uint64_t*);
}
