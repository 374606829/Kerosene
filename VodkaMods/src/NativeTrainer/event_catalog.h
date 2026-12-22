#pragma once
#include "story_nodes.h"
#include <iterator>

namespace trainer {
struct EventStage {uint32_t key;const char* name;};
struct EventEdge {unsigned target;uint32_t node,port;const char* portName;};
struct CatalogEvent {
    Discovery record;
    uint32_t type,family;
    const char* typeName;
    const char* familyName;
    unsigned stageStart,stageCount,edgeStart,edgeCount;
};
#include "event_catalog.inc"
constexpr int catalogBase=10000;
inline const CatalogEvent* catalogEvent(int id) {
    return id>=catalogBase && unsigned(id-catalogBase)<std::size(catalogEvents)?&catalogEvents[id-catalogBase]:nullptr;
}
inline const CatalogEvent* catalogGuid(uint64_t lo,uint64_t hi) {
    for(const auto& e:catalogEvents)if(e.record.guidLo==lo && e.record.guidHi==hi)return &e;
    return nullptr;
}
inline int eventCommand(const CatalogEvent& e){
    const auto& d=e.record;
    if(d.guidLo==0x11DA795B3490929Bull && d.guidHi==0xD88CFFCE855FD7B4ull)return 1;
    if(d.guidLo==0x11D98E6C7FAB8215ull && d.guidHi==0x26F9818995AF2C85ull)return 2;
    if(d.guidLo==0x424DFFB235E7B14Full && d.guidHi==0x2FB6D42C14DF72B5ull)return 3;
    for(const auto& n:storyNodes)if(n.record.guidLo==d.guidLo && n.record.guidHi==d.guidHi)return n.id;
    for(unsigned i=0;i<std::size(discoveries);++i)
        if(discoveries[i].guidLo==d.guidLo && discoveries[i].guidHi==d.guidHi)return 100+i;
    return catalogBase+int(&e-catalogEvents);
}
inline const EventStage* eventStage(const CatalogEvent& e,uint64_t id){
    for(unsigned i=0;i<e.stageCount;++i){const auto& s=catalogStages[e.stageStart+i];if(s.key==id)return &s;}
    return nullptr;
}
}
