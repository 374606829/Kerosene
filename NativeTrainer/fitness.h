#pragma once
#include <cstdint>

namespace trainer::fitness {
inline constexpr const char* characters[]{"杰森", "露西娅"};
inline constexpr const char* labels[]{"力量", "有氧", "体脂", "专注"};
struct Value { int level{}; uint32_t count{}; };
inline constexpr unsigned presetCapacity=64;
struct Physique { int current{}; uint32_t count{}; int choices[presetCapacity]{}; };
// Layout read by trainer versions that predate the live choice lists.
struct LegacyValue { int current{}; uint32_t choices{}; };
}
