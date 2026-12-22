#pragma once
#include "discoveries.h"

namespace trainer {
enum class StoryGroup { Ufo, Kyle, Highway, Catalog };
struct StoryGroupInfo { StoryGroup key; const char* label; };
inline constexpr StoryGroupInfo storyGroups[]{
    {StoryGroup::Ufo, "UFO 绑架与营救"}, {StoryGroup::Kyle, "凯尔 · 红色怪物"},
    {StoryGroup::Highway, "闹鬼公路 · 女鬼车辆遭遇"}
};
enum class StorySite { Authored, PlayerVehicle };
struct StoryNode {
    int id;
    StoryGroup group;
    const char* label;
    const char* script;
    Discovery record;
    uint32_t offset;
    StorySite site{StorySite::Authored};
};
// IDs are stable F5 commands. Each row identifies one GUID/entry pair in the
// retail content director. Zero is a valid default export of a story program.
inline constexpr StoryNode storyNodes[]{
#include "story_nodes.inc"
};
constexpr const StoryNode* storyNode(int id) {
    for(const auto& node:storyNodes)if(node.id==id)return &node;
    return nullptr;
}
}
