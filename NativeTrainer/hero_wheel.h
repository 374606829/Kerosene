#pragma once
#include <cstdint>

namespace trainer::wheel {
// Scarlett 1794606036. See tools/hero_wheel.py for the callback registrations.
inline constexpr uint32_t program=0x0E8E47D1, context=0x5F6C1D83;
inline constexpr uint32_t enterScene=0x36EDD9, exitScene=0x36EDC4;
inline constexpr uint32_t refresh=0x35438D, open=0x30F7CC, release=0x30FB27;
inline constexpr uint64_t controllerType=0x5300655A175EAD8Eull;

// The caller may only borrow the receiver in the current script callback.
// Keep the generation, never a raw VM address, across ticks.
struct Frame {
    uint32_t generation{},owner{},interaction{},acceptedAt{};
    uint8_t opened{},pending{},blocked{};
};
using Watch=int (__cdecl*)(int);
using Read=uintptr_t (__cdecl*)(Frame*);
}
