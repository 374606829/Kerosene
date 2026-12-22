#pragma once
#include <cstdint>
namespace trainer {
struct StoryPhase {
    uint32_t program,stage,scene;
    const char* label;
    float x,y,z,heading;
};
inline constexpr StoryPhase storyPhases[]{
#include "story_phases.inc"
};
constexpr const StoryPhase* storyPhase(uint32_t program,uint64_t stage) {
    for(const auto& phase:storyPhases)if(phase.program==program && phase.stage==stage)return &phase;
    return nullptr;
}
}
