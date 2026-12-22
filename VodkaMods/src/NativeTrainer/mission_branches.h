#pragma once
#include <cstdint>

namespace trainer::mission {

struct Active {
    uint32_t program{}, owner{}, stage{}, queued{};
    bool ready{};
};

struct Route {
    uint32_t program, stage;
    const char* label;
};
struct Mission {
    uint32_t program;
    uint64_t receiverType;
    const char* label;
};
#include "mission_branches.inc"
constexpr const Mission* find(uint32_t program) {
    for(const auto& mission:missions)if(mission.program==program)return &mission;
    return nullptr;
}
constexpr const Route* route(uint32_t program,uint32_t stage) {
    for(const auto& route:routes)if(route.program==program && route.stage==stage)return &route;
    return nullptr;
}
}
