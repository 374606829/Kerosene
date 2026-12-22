#pragma once
#include "riot_slots.h"

namespace trainer::riot {
// The current group can fall back to the default. Read both before writing
// either one and restore the default before the current override.
struct Faction {
    std::uint32_t previous{},base{};
    bool active{},changedBase{};

    template<class WriteBase,class WriteCurrent>
    void apply(std::uint32_t enemy,std::uint32_t current,std::uint32_t defaultId,bool convert,
               WriteBase writeBase,WriteCurrent writeCurrent){
        if(!enemy)return;
        if(!active){
            previous=current?current:defaultId;
            if(!previous || previous==enemy)return;
        }
        const bool setBase=convert && defaultId && defaultId!=enemy;
        if(setBase){
            if(!changedBase)base=defaultId;
            changedBase=true;
            writeBase(enemy);
        }
        // Also refresh the script override when its old default changed.
        if(setBase || current!=enemy){
            active=true;
            writeCurrent(enemy);
        }
    }
    template<class WriteBase,class WriteCurrent>
    void restore(std::uint32_t enemy,std::uint32_t current,std::uint32_t defaultId,
                 WriteBase writeBase,WriteCurrent writeCurrent){
        if(enemy && changedBase && defaultId==enemy)writeBase(base);
        if(enemy && active && current==enemy)writeCurrent(previous);
        *this={};
    }
};

// Full, generation-bearing handles only. The callbacks never hold a script
// reference, allocate a page, or look up the roster on a worker thread.
struct FormerAllies {
    RiotSlots members,leaders;
    void mark(std::uint32_t actor,std::uint32_t leader){
        if(!actor)return;
        leaders.store(actor,leader);
        members.store(actor,actor);
    }
    void forget(std::uint32_t actor){
        if(actor && members.load(actor)==actor){
            members.forget(actor);
            leaders.store(actor,0);
        }
    }
    bool contains(std::uint32_t actor) const{return actor && members.load(actor)==actor;}
    bool preventJoin(std::uint32_t actor,std::uint32_t leader,std::uint32_t hero) const{
        return hero && actor!=hero && leader && actor!=leader && contains(actor) &&
               (leader==hero || leaders.load(actor)==leader);
    }
};
}
