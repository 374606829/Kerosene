#pragma once
#include <cstdint>

namespace trainer::character {
struct Rating {
    int level, condition;
    uint32_t icon;
    const char* label[2];
};
struct PresetLabel { int id; const char* label; };
#include "character_catalog.inc"

struct RatingChoices {
    uint32_t available{};
    float scores[sizeof(ratings)/sizeof(*ratings)]{};
};
struct Relationship {
    int score{}, minimum{}, maximum{}, ceiling{};
    bool ready{}, disabled{}, locked{};
};
struct Rules {
    RatingChoices profile;
    Relationship relationship;
};

using ReadRules = int (__cdecl*)(Rules*);
using WriteRelationship = int (__cdecl*)(int,int);
using ListPhysiques = unsigned (__cdecl*)(uint32_t,int*,unsigned);
}
