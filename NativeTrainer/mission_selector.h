#pragma once
#include "event_catalog.h"
#include "mission_branches.h"
#include <map>
#include <set>
#include <vector>

namespace trainer::mission {

enum class Kind { Story, Character, Contact, Other };
constexpr const char* kindName(Kind kind) {
    switch(kind){
    case Kind::Story:return "主线任务 · StoryMission";
    case Kind::Character:return "角色任务 · CharacterMission";
    case Kind::Contact:return "联系人任务 · ContactMission";
    default:return "其他原版任务 · CBDE051F";
    }
}
constexpr bool selectable(const CatalogEvent& event){
    return event.type==0x303B6E25 || event.type==0x9258E032 || event.type==0x98EB7FE1 || event.type==0xCBDE051F;
}
constexpr Kind kindOf(const CatalogEvent& event){
    switch(event.type){
    case 0x303B6E25:return Kind::Story;
    case 0x9258E032:return Kind::Character;
    case 0x98EB7FE1:return Kind::Contact;
    default:return Kind::Other;
    }
}

struct LaunchBinding { uint64_t lo,hi; uint32_t program,entry; const char* title; const char* option; };
struct EntryMetadata { uint64_t lo,hi; uint32_t program; const char* label; };
#include "mission_selector.inc"
constexpr const LaunchBinding* launchBinding(const CatalogEvent& event){
    for(const auto& binding:launchBindings)
        if(binding.lo==event.record.guidLo && binding.hi==event.record.guidHi)return &binding;
    return nullptr;
}
constexpr const EntryMetadata* entryData(const CatalogEvent& event){
    for(const auto& entry:entryMetadata)
        if(entry.lo==event.record.guidLo && entry.hi==event.record.guidHi)return &entry;
    return nullptr;
}
constexpr uint64_t routeSelection=1ull<<63;
inline const Route* launchRoute(const CatalogEvent& event,uint64_t selection){
    if(selection>>32 != routeSelection>>32)return nullptr;
    const auto* binding=launchBinding(event);
    return binding?route(binding->program,static_cast<uint32_t>(selection)):nullptr;
}

struct Continuation {unsigned target; const char* portName; uint32_t node,port;};
inline std::vector<Continuation> choices(const CatalogEvent& event) {
    // The graph export follows intermediary nodes, so several ports can reach
    // the same later record. Keep the destinations that distinguish a choice.
    std::map<std::pair<uint32_t,unsigned>, std::set<uint32_t>> portsForTarget;
    std::map<uint32_t,std::set<uint32_t>> portsForNode;
    for(unsigned i=0;i<event.edgeCount;++i){
        const auto& edge=catalogEdges[event.edgeStart+i];
        portsForTarget[{edge.node,edge.target}].insert(edge.port);
        portsForNode[edge.node].insert(edge.port);
    }
    std::vector<Continuation> result;
    for(unsigned i=0;i<event.edgeCount;++i){
        const auto& edge=catalogEdges[event.edgeStart+i];
        if(selectable(catalogEvents[edge.target]) && portsForNode.at(edge.node).size()>1 &&
           portsForTarget.at({edge.node,edge.target}).size()==1)
            result.push_back({edge.target,edge.portName,edge.node,edge.port});
    }
    return result;
}
}
