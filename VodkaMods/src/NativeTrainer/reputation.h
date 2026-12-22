#pragma once
#include "trainer_api.h"

namespace trainer::reputation {
inline bool matches(const character::Rating& choice,int level,int condition) {
    return choice.condition==condition && (condition!=0 || choice.level==level);
}
void command(const Request& request, Snapshot& state, void (*message)(const char*));
void tick(Snapshot& state, void (*message)(const char*));
void reset(Snapshot& state);
}
