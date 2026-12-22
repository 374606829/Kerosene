#pragma once

#include <cstdint>
#include <shvi/shvi.h>

namespace trainer::melee {
struct ToggleResult {
    bool enabled;
    const char* message;
};
ToggleResult setEnabled(bool enable, std::uintptr_t image);
void setRiotOpponent(std::uint32_t id, bool tracked);
struct RiotMoves {
    unsigned outSolo{},outPaired{},inSolo{},inPaired{},dodges{};
    bool observing{};
};
RiotMoves takeRiotMoves();
void tick(shvi_entity_ref player, std::uint64_t now, bool gameplay, shvi_entity_ref hostilePartner = {});
void shutdown();
}
