#pragma once
#include <cstdint>
#include <cstddef>
#include "native_features.h"
#include "fitness.h"
#include "mission_branches.h"
#include "character_attributes.h"

namespace trainer {
enum class Action : uint32_t {
    Ped, Animal, Vehicle, Object, Heal, Repair, ClockPause, Weather, Hud,
    Remove, RemoveAll, Move, Turn, Freeze, Follow, GoTo, Return, Event, CancelEvent, Keep, Distance, Scan, VisitInterior, DriverSeat,
    KillStats, KillClear, KillLock, ProfileCold, ProfileBest, WalkOut, NaturalEvent, NativeFeature, FitnessRead, FitnessSet, PhysiqueSet, KeyClone, MissionBranch,
    MinigameSuccess, CharacterRead, ProfileSelect, RelationshipSet, MissionLaunch, MissionStopRequest, WorldDisarm,
    WorldHeavyWeapons, WorldTrafficMultiplier, SimplifiedMelee, IntactSafehouses,
    WorldRiot, RiotFriendlyFaction, AnytimeCombat, CheckpointsRead, CheckpointJump, SwitchHero,
    BuildingAccess, MapReveal, EventSite
};
namespace hero {
// Persistent story character hashes, independent of ped models and outfits.
inline constexpr uint32_t jason=0x072B3FF4, lucia=0xD058819F;
inline constexpr uint32_t characters[]{jason,lucia};
constexpr const char* name(uint32_t id){
    return id==jason?fitness::characters[0]:id==lucia?fitness::characters[1]:nullptr;
}
}
constexpr bool checkpointAction(Action action){
    return action==Action::CheckpointsRead || action==Action::CheckpointJump;
}
struct Checkpoints {
    static constexpr uint32_t capacity=1024;
    uint32_t program{},owner{},count{},ids[capacity]{};
    bool matches(const mission::Active& active) const {
        return program && owner && program==active.program && owner==active.owner;
    }
    bool contains(uint32_t target) const {
        for(uint32_t i=0;i<count;++i)if(ids[i]==target)return true;
        return false;
    }
};
enum class TravelTarget : int { Exact, Waypoint, MapGround, StoryPosition };
struct Request {
    Action action{};
    uint64_t key{};     // Model key for creation, session id for an owned entity.
    float x{}, y{}, z{};
    int value{};
};
struct Entity { uint64_t id{}, model{}; Action kind{}; bool frozen{}, following{}, preview{}; float width{}, length{}, height{}; };
constexpr int capacity = 64;
struct Snapshot {
    uint32_t revision{};
    bool ready{}, busy{}, paused{}, hudHidden{}, canReturn{};
    int count{};
    int event{}, phase{};
    uint32_t scanRevision{};
    int samples{};
    struct Observed { uint64_t key; Action kind; } nearby[128]{};
    Entity owned[capacity]{};
    char message[224]{};
    uint64_t playerModel{};
    int killCounts[4]{};
    bool statsRead{},killLock{};
    float profileScore[2]{};
    int profileLevel[2]{};
    int profileCondition[2]{};
    bool killWriteGuard{};
    uint32_t nativeFeatureCount{};
    int featureSettings[originalFeatureCount]{};
    float position[3]{}, speedKmh{}, headingDegrees{};
    fitness::LegacyValue legacyFitness[2][4]{};
    fitness::LegacyValue legacyPhysiques[2]{};
    bool keyClone{};
    bool missionBranchesBound{};
    mission::Active activeMission{};
    uint32_t armedMissionBranch{};
    bool minigameSuccess{}, minigameSuccessBound{};
    character::Rules characterRules{};
    fitness::Value fitnessValues[2][4]{};
    fitness::Physique physiques[2]{};
    int launchingMission{};
    bool worldDisarmed{};
    bool worldHeavyWeapons{};
    float trafficMultiplier{1.f};
    bool simplifiedMelee{};
    bool intactSafehouses{};
    bool worldRiot{};
    bool riotFriendlyFaction{true};
    bool anytimeCombat{};
    Checkpoints checkpoints{};
    bool checkpointPending{};
    uint32_t currentHero{},pendingHero{};
    bool buildingAccess{};
    int extraSettings[featureCount-originalFeatureCount]{};
    bool mapReveal{}, switchingEvent{};
    int& setting(Feature id) {
        const auto index=static_cast<unsigned>(id);
        return index<originalFeatureCount ? featureSettings[index] : extraSettings[index-originalFeatureCount];
    }
};
using Submit = int (__cdecl*)(const Request*);
using Read = void (__cdecl*)(Snapshot*,std::size_t);
using Focus = void (__cdecl*)(int);
}
