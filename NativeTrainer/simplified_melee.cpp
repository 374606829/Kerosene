#include "simplified_melee.h"
#include "riot_slots.h"

#include <windows.h>
#include <intrin.h>
#include <MinHook.h>
#include <shvi/natives_full.hpp>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>

namespace trainer::melee {
namespace {
namespace n = shvi::nativedb::all;

// Scarlett 1794606036. The engine has already filtered the animation, style,
// relationship, distance and motion branches when it calls this final chooser.
constexpr std::uintptr_t selectorRva = 0x57D21A0;
constexpr std::uintptr_t selectorReturnRva = 0x189A744;
constexpr std::uintptr_t collectRva = 0x1899FF0;
constexpr std::uintptr_t startRva = 0x46420A0;
constexpr std::uintptr_t actionRegistryRva = 0xABB6490;
constexpr std::uintptr_t findActionRva = 0x13D7DC0;
constexpr std::uintptr_t assignActionRva = 0xA410B0;
constexpr std::uintptr_t resolveEntityRva = 0x4DE7C70;
constexpr std::uintptr_t assignDefinitionRva = 0x872980;
constexpr std::uintptr_t phaseRva = 0x4641F30;
constexpr std::uintptr_t buttonRva = 0x439EEB0;
constexpr std::uintptr_t readA = 0x7A4391, readX = 0x7A43A5;
constexpr std::uintptr_t updateRva = 0x4672FA0;
constexpr std::uintptr_t struggleRva = 0x4673610;
constexpr std::uintptr_t struggleReturnRva = 0x467309B;
// The PAD lookup uses the hashes at 0x6191240, not the enum-name hashes.
constexpr std::uint32_t meleeAttack = 0xB2F377E8, meleeCombo = 0xD5D78128, meleeBlock = 0xB5EEEFB7;
constexpr std::uint32_t grappleAttack = 0xADEAF48C;
constexpr std::uint32_t grappleHold = 0x8440EEED, attackHold = 0x4D437B2C, releaseGrip = 0xDC348A49;
constexpr std::uint32_t noEntity = 0x1FFFF;
// Membership is for diagnostics only. Incoming attacks from former allies
// use the same native dodge, input and paired-task routes as every other NPC.
RiotSlots riotOpponents;
std::atomic_uint32_t riotDodges{};
std::atomic_uint32_t outSolo{},outPaired{},inSolo{},inPaired{};
bool riotOpponent(std::uint32_t id) {
    return id && id != noEntity && riotOpponents.load(id) == id;
}
constexpr std::size_t groupTableOffset = 0x420;
constexpr std::size_t groupCountOffset = 0x5AD8;
constexpr std::size_t maxGroups = 25;
constexpr std::uint64_t contextLifetime = 180;
constexpr std::uint64_t drawInterval = 140;

struct Candidate {
    const void* action;
    float weight;
    std::uint8_t coolingDown;
    std::byte rest[19];
};

struct ActionGroup {
    const void* definition;
    std::byte parameters[8];
    Candidate candidates[27];
    std::int32_t count;
};

static_assert(sizeof(Candidate) == 0x20 && offsetof(Candidate, coolingDown) == 0xC);
static_assert(sizeof(ActionGroup) == 0x378 && offsetof(ActionGroup, count) == 0x370);
static_assert(groupTableOffset + maxGroups * sizeof(ActionGroup) == groupCountOffset);

using MeleePhase = int (__fastcall*)(void*, int, int);
using SetButton = void (__fastcall*)(void*, std::uint32_t, std::uint32_t);
using UpdateStruggle = void (__fastcall*)(void*, const void*, const void*, float);
using ResolveStruggle = void (__fastcall*)(void*, std::uint32_t, bool);
using SelectAction = void (__fastcall*)(const ActionGroup*, const void*, void*);
using ResolveEntity = const void* (__fastcall*)(std::uint32_t);
using AssignDefinition = void (__fastcall*)(void*, const void*);
using Collect = void (__fastcall*)(void*, void*);
using Start = int (__fastcall*)(void*);
using FindAction = const void* (__fastcall*)(const void*, std::uint32_t);
Collect collect{};
Start startTask{};
FindAction findAction{};
AssignDefinition assignAction{};
const void* registrySlot{};
SelectAction original{};
MeleePhase meleePhase{};
SetButton setButton{};
UpdateStruggle updateStruggle{};
ResolveStruggle resolveStruggle{};
ResolveEntity resolveEntity{};
AssignDefinition assignDefinition{};
std::array<void*, 7> hookTargets{};
std::uintptr_t boundImage{};
std::atomic_bool enabled{};
std::atomic_uint32_t lastSelected{};
struct Counts {
    std::atomic_uint32_t threats{}, tapsA{}, tapsX{}, blockEdges{}, attackEdges{}, fallback{};
    std::atomic_uint32_t qteUpdates{}, filled{}, won{}, lastIncoming{}, lastPlayer{}, hpLost{};
    std::atomic_uint32_t dodges{}, guards{}, reactions{}, holds{}, counters{}, busy{};
    void reset() {
        threats = tapsA = tapsX = blockEdges = attackEdges = fallback = 0;
        qteUpdates = filled = won = lastIncoming = lastPlayer = hpLost = 0;
        dodges = guards = reactions = holds = counters = busy = 0;
    }
};
Counts counts;

struct CombatWindow {
    const void* actor{};
    const void* opponent{};
    std::uint64_t expires{};
    std::uint64_t nextDraw{};
    std::uint32_t previousAction{};
    bool attackHeld{};
};

std::mutex windowMutex;
CombatWindow combat;
std::uint64_t nextTrace{};
std::mt19937 random{GetCurrentProcessId() ^ static_cast<unsigned>(GetTickCount64())};

// Input is sampled on a different thread from the script. One press and one
// release per pair of game frames, even if a frame has several device polls.
enum class Key : unsigned { none, shift, space };
struct Assist {
    const void* actor{};
    std::uint32_t actorId{}, opponentId{noEntity}, heldId{noEntity}, dodgeSource{noEntity};
    std::uint64_t entryUntil{}, dodgeUntil{};
    const void* dodgeTask{};
    std::uint64_t expires{}, threatUntil{}, lastPoll{};
    bool defend{}, grappling{}, holding{}, releasing{};
    Key pressed{}, previous{};
    unsigned unconfirmed{};
    int health{};
    bool live(std::uint64_t now) const { return actor && now < expires; }
    Key request(std::uint64_t now) const {
        if (!live(now) || releasing) return Key::none;
        if (grappling) return Key::space;
        return defend && now < threatUntil ? Key::shift : Key::none;
    }
    bool pulse(Key key, std::uint64_t now) {
        if (request(now) != key || previous == key) return false;
        if (pressed != Key::none) return pressed == key;
        pressed = key;
        return true;
    }
};
std::mutex assistMutex;
Assist assist;

const void* activePlayer(bool defense) {
    if (!enabled.load(std::memory_order_acquire)) return nullptr;
    std::lock_guard lock(assistMutex);
    if (!assist.live(GetTickCount64()) || (defense && !assist.defend)) return nullptr;
    return assist.actor;
}

template <class T>
T field(const void* object, std::size_t offset) {
    T result;
    std::memcpy(&result, static_cast<const std::byte*>(object) + offset, sizeof(T));
    return result;
}

template <typename... Args>
void logBinding(const char* format, Args... args) {
    char message[320];
    std::snprintf(message, sizeof(message), format, args...);
    shvi::api()->log(message);
}

template <std::size_t N>
bool matches(std::uintptr_t image, std::uintptr_t rva, const std::uint8_t (&expected)[N]) {
    std::array<std::uint8_t, N> observed{};
    if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(image + rva),
                           observed.data(), observed.size(), nullptr)) {
        logBinding("F5 FightKing: read failed image=%p rva=%08llX error=%lu",
                   reinterpret_cast<void*>(image), rva, GetLastError());
        return false;
    }
    for (std::size_t i = 0; i < N; ++i) {
        if (observed[i] == expected[i]) continue;
        logBinding("F5 FightKing: signature mismatch image=%p rva=%08llX expected=%02X actual=%02X",
                   reinterpret_cast<void*>(image), rva + i, expected[i], observed[i]);
        return false;
    }
    return true;
}

// CMeleeAction::ActionTypes, low 64 bits (Scarlett 1794606036). The two
// halves of a paired move have different roles even when both carry DODGE.
namespace type {
constexpr auto attack = 1ull << 3, blocked = 1ull << 5, blocking = 1ull << 6;
constexpr auto dodge = 1ull << 12, evasion = 1ull << 21, partner = 1ull << 24;
constexpr auto grip = 1ull << 25, follow = 1ull << 26, breakout = 1ull << 27;
constexpr auto entry = 1ull << 30, escape = 1ull << 31, release = 1ull << 33;
constexpr auto transition = 1ull << 35, captive = 1ull << 38, reaction = 1ull << 40;
constexpr auto vehicle = 1ull << 41, finish = 1ull << 49;
constexpr auto passive = partner | reaction | blocking | release | vehicle;
}

std::uint64_t types(const void* action) { return field<std::uint64_t>(action, 0x78); }
std::uint32_t keyOf(const void* action) { return field<std::uint32_t>(action, 0x10); }
bool offensive(std::uint64_t flags) {
    return !(flags & type::passive) && (flags & (type::attack | type::entry | type::follow));
}
bool dodgePair(const void* action) {
    const auto* other = field<const void*>(action, 0x30);
    constexpr auto mask = type::blocking | type::dodge | type::reaction;
    return offensive(types(action)) && (types(action) & type::dodge) && other && (types(other) & mask) == mask;
}

// Query the live registry, never keep action pointers between tasks. Validate
// BOTH halves before replacing an action, including the partner's role.
struct Pair { std::uint32_t move, partner; };
constexpr Pair evasions[]{{0xC7C9A9D3, 0x3A74C3F9}, {0x91659B2E, 0x6B63C956},
                          {0xBAB70FAE, 0x0F7B6E03}, {0x48F3F229, 0xF417368A}};
std::atomic_uint32_t nextPair{};
const void* lookupPair(Pair pair, bool dodge, bool grapple = false) {
    const auto* registry = field<const void*>(registrySlot, 0);
    const auto* table = registry ? field<const void*>(registry, 8) : nullptr;
    const auto* move = table ? findAction(table, pair.move) : nullptr;
    if (!move || keyOf(move) != pair.move) return nullptr;
    const auto* other = field<const void*>(move, 0x30);
    if (!other || keyOf(other) != pair.partner || !(types(other) & type::reaction)) return nullptr;
    if (dodge) return dodgePair(move) ? move : nullptr;
    if (!offensive(types(move)) || (types(move) & (type::blocked | type::dodge)) ||
        (types(other) & (type::blocking | type::dodge | type::escape))) return nullptr;
    if (grapple != bool(types(move) & type::follow)) return nullptr;
    return move;
}

const void* defensivePair() {
    const auto first = nextPair.fetch_add(1, std::memory_order_relaxed);
    for (unsigned i = 0; i < std::size(evasions); ++i)
        if (const auto* move = lookupPair(evasions[(first + i) % std::size(evasions)], true)) return move;
    return nullptr;
}

// Only replace a failed attacking branch. In particular, don't reroll an
// already successful throw, transition, knockout, voluntary release or exit.
const void* winningPair(std::uint32_t id, std::uint64_t flags) {
    if (flags & type::grip) {
        // Keep the holder/captive animation sets in their original order.
        switch (id) {
        case 0x395581C3: case 0x8B7137DF:
            return lookupPair({0x230883A0, 0xC06CDA65}, false, true);
        case 0x42DB48AF: case 0x8D3823FB: case 0x9EF9C77E:
            return lookupPair({0x1AC8B2F7, 0x742D3F20}, false, true);
        case 0x06BDCAA9: case 0x9D523920:
            return lookupPair({0x1EC823E0, 0xE83431DC}, false, true);
        case 0x184B6DC4: case 0x39415653: case 0x9E7D2604: case 0xB588B87D: case 0xF7A3D850:
            return lookupPair({0x3B221104, 0x1A52C76C}, false, true);
        default: return nullptr;
        }
    }
    if (!(flags & type::attack) || (flags & type::captive)) return nullptr;
    switch (id) {
    case 0x1C8670AB: case 0x235187C2: case 0x2DBC690F: case 0x3E7C7934: case 0x434BD2C1:
    case 0x49040E43: case 0x4A3EE25B: case 0x5A02CFBE: case 0x6192602E: case 0x663F196E:
    case 0x750218C9: case 0xA4CE268C: case 0xAB0C4F2A: case 0xCA8B5E71: case 0xE46D3785:
    case 0xF0C96E4A: case 0xF8AD0921:
        return lookupPair({0x212D0EC9, 0xF6701EB3}, false);
    default:
        return lookupPair((id & 1) ? Pair{0x1144840D, 0x9227B056} : Pair{0x3F386876, 0xEBF32F11}, false);
    }
}

Assist snapshot(std::uint64_t now) {
    std::lock_guard lock(assistMutex);
    return assist.live(now) && enabled.load(std::memory_order_relaxed) ? assist : Assist{};
}

bool isBreakout(const Assist& state, std::uint32_t actor, std::uint64_t flags, std::uint64_t now) {
    if (state.releasing || (flags & type::passive)) return false;
    // The initiating captive (85E31F23 -> 94036750 in the log) can begin
    // while the script's IS_GRAPPLING flag is between two throw phases.
    if ((flags & type::captive) && (flags & (type::breakout | type::escape)) &&
        (state.defend || state.holding || now < state.entryUntil)) return true;
    return (state.holding || now < state.entryUntil) && state.heldId == actor &&
           (flags & (type::breakout | type::escape | type::follow));
}

// Called after the engine has finished using the selected definition. Its
// callers accept an empty result, just like a query with no eligible moves.
// Keep other NPCs from claiming the same animation slot during a live pair.
void filterQuery(const void* context, void* output, std::uint64_t now) {
    const auto* action = field<const void*>(output, 0);
    const auto* data = field<const void*>(context, 0);
    if (!action || !data) return;
    const auto state = snapshot(now);
    const auto* actor = field<const void*>(data, 0x890);
    if (!state.actor || !actor || actor == state.actor ||
        field<std::uint32_t>(data, 0x6E0) != state.actorId) return;
    const auto source = field<std::uint32_t>(actor, 0x9C);
    const auto flags = types(action);
    const bool resist = isBreakout(state, source, flags, now);
    const bool occupied = (now < state.dodgeUntil && source != state.dodgeSource) ||
                          ((state.holding || now < state.entryUntil) &&
                           source != state.heldId && state.heldId != noEntity);
    if (!resist && !(occupied && offensive(flags))) return;
    if (resist) ++counts.counters; else ++counts.busy;
    assignAction(output, nullptr);
    assignDefinition(static_cast<std::byte*>(output) + 8, nullptr);
    std::memset(static_cast<std::byte*>(output) + 0x60, 0, sizeof(std::uint32_t));
}

void __fastcall onCollect(void* context, void* output) {
    collect(context, output);
    if (context && output && enabled.load(std::memory_order_acquire))
        filterQuery(context, output, GetTickCount64());
}

// Last common point for queued attacks, counters and direct scripted tasks,
// before the game looks up motion data and creates the paired response.
void prepareTask(void* task, std::uint64_t now) {
    const auto state = snapshot(now);
    const auto* actor = field<const void*>(task, 0x10);
    const auto* action = field<const void*>(task, 0x128);
    if (!state.actor || !actor || !action) return;
    const auto flags = types(action);
    const auto id = keyOf(action);
    const auto target = field<std::uint32_t>(task, 0x220);
    const auto source = field<std::uint32_t>(actor, 0x9C);
    const bool local = actor == state.actor;
    const bool resist = !local && isBreakout(state, source, flags, now);
    const void* replacement{};
    const char* route{};
    if (local) {
        if (state.releasing || (!state.defend && !state.holding) || (flags & type::passive) ||
            target == state.actorId || target == noEntity) return;
        if (flags & (type::entry | type::follow | type::transition)) {
            std::lock_guard lock(assistMutex);
            if (actor == assist.actor && !assist.releasing) {
                assist.heldId = target;
                assist.entryUntil = now + 500;
            }
        }
        if (!(flags & type::blocked) || !resolveEntity(target)) return;
        replacement = winningPair(id, flags);
        route = "follow";
    } else {
        if (target != state.actorId || (flags & type::passive)) return;
        if (resist) {
            // A scripted breakout can bypass the chooser. Use the title's
            // empty-start path, before registering either half of the pair.
            ++counts.counters;
            route = "resist";
        } else {
            const bool thirdParty = state.grappling && !state.releasing && source != state.heldId &&
                                    !(flags & (type::grip | type::captive));
            if ((!state.defend && !thirdParty) || !offensive(flags)) return;
            const bool ready = dodgePair(action);
            replacement = ready ? action : defensivePair();
            route = ready ? "native" : "dodge";
        }
    }
    if (activePlayer(false) != state.actor) return;
    const auto chosen = replacement ? keyOf(replacement) : 0;
    const auto* partner = replacement ? field<const void*>(replacement, 0x30) : nullptr;
    const auto expected = partner ? keyOf(partner) : 0;
    if (replacement && !local) {
        std::lock_guard lock(assistMutex);
        if (state.actor != assist.actor) return;
        assist.dodgeSource = source;
        assist.dodgeUntil = now + 150;
    }
    if (replacement != action && (replacement || resist)) {
        assignAction(static_cast<std::byte*>(task) + 0x128, replacement);
        // Zero requests a fresh engine variant at 0x4648650 (and for the
        // partner at 0x5C32E00). Never reuse the previous animation ID.
        std::memset(static_cast<std::byte*>(task) + 0x500, 0, sizeof(std::uint32_t));
    }
    logBinding("F5 FightKing: route=%s hero=%08X focus=%08X source=%08X target=%08X move=%08X chosen=%08X partner=%08X",
               route, state.actorId, state.opponentId, source, target, id, chosen, expected);
}

int __fastcall onStart(void* task) {
    if (task && enabled.load(std::memory_order_acquire)) prepareTask(task, GetTickCount64());
    return startTask(task);
}

bool same(shvi_entity_ref a, shvi_entity_ref b) { return a.lo == b.lo && a.hi == b.hi; }

bool randomizable(std::uint32_t intent, bool attackHeld) {
    switch (intent) {
    case 0: return attackHeld;
    case 0x135: // INPUT_MELEE_ATTACK
    case 0x136: // Light
    case 0x137: // Heavy
    case 0x138: // Combo
    case 0x13D: // Grapple
    case 0x13F: // Grapple auto grab
        return true;
    default:
        return false;
    }
}

// Record the selector cue early, then track the executing task. Counters
// and branches can enter that task without passing the ordinary chooser.
void noticeStrike(const void* context, const void* action) {
    const auto* player = activePlayer(true);
    if (!player || !context || !action) return;
    const auto* data = field<const void*>(context, 0);
    if (!data || !field<const void*>(data, 0x890) || field<const void*>(data, 0x890) == player) return;
    const auto intent = field<std::uint32_t>(data, 0x8A8);
    if (types(action) & type::passive) return;
    if (!offensive(types(action)) && intent != 0x13C &&
        intent != 0x13D && intent != 0x13F) return;
    if (resolveEntity(field<std::uint32_t>(data, 0x6E0)) != player) return;
    std::lock_guard lock(assistMutex);
    if (assist.actor == player && assist.defend) {
        assist.threatUntil = GetTickCount64() + 160;
        counts.lastIncoming = field<std::uint32_t>(action, 0x10);
    }
}

void trackTask(const void* task, int phase, int event, std::uint64_t now) {
    if (!task || phase < 0 || phase > 3 || event < 0 || event > 2) return;
    const auto* actor = field<const void*>(task, 0x10);
    const auto* action = field<const void*>(task, 0x128);
    if (!actor || !action) return;
    std::unique_lock lock(assistMutex);
    if (!assist.live(now)) return;
    if (event == 2) {
        if (phase == 3 && assist.dodgeTask == task) {
            assist.dodgeTask = nullptr;
            assist.dodgeUntil = 0;
        }
        return;
    }
    const auto id = keyOf(action);
    const auto flags = types(action);
    // Phase entry counts attempts, not hits. The native paired-action
    // reference distinguishes synchronized moves from single strikes.
    if (phase == 3 && event == 0 && offensive(flags)) {
        const auto target = field<std::uint32_t>(task, 0x220);
        const bool paired = field<const void*>(action, 0x30) != nullptr;
        if (actor == assist.actor && riotOpponent(target))
            ++(paired ? outPaired : outSolo);
        else if (target == assist.actorId && riotOpponent(field<std::uint32_t>(actor, 0x9C)))
            ++(paired ? inPaired : inSolo);
    }
    if (actor == assist.actor) {
        if (event == 0) counts.lastPlayer = id;
        if (phase != 3) return;
        const auto target = field<std::uint32_t>(task, 0x220);
        if ((flags & type::grip) && !(flags & type::passive) && target != noEntity && !assist.releasing) {
            assist.heldId = target;
            assist.entryUntil = now + 250;
        } else if (flags & type::release) {
            assist.heldId = noEntity;
            assist.entryUntil = 0;
        }
        const bool dodge = (flags & type::evasion) || ((flags & type::dodge) && (flags & type::blocking));
        if (dodge) {
            assist.dodgeTask = task;
            assist.dodgeUntil = now + 100;
            if (target != noEntity) assist.dodgeSource = target;
        }
        if (event) return;
        if (dodge) {
            ++counts.dodges;
            if (riotOpponent(target)) ++riotDodges;
        }
        else if (flags & type::blocking) ++counts.guards;
        else if (flags & type::reaction) ++counts.reactions;
        if (dodge || (flags & (type::reaction | type::blocking | type::grip | type::captive))) {
            const auto hero = assist.actorId, focus = assist.opponentId;
            lock.unlock();
            logBinding("F5 FightKing: hero=%08X focus=%08X pairedWith=%08X playing=%08X types=%016llX",
                       hero, focus, target, id, static_cast<unsigned long long>(flags));
        }
        return;
    }
    // Target is the entity ID (task + 0x1C0 + 0x60). No lock-on, current
    // opponent or AI button intent is required for an incoming counter.
    if (!assist.defend || field<std::uint32_t>(task, 0x220) != assist.actorId ||
        !offensive(flags)) return;
    if (phase == 3 && !event) ++counts.threats;
    counts.lastIncoming = id;
    assist.threatUntil = now + 95;
}

int __fastcall onPhase(void* task, int phase, int event) {
    if (enabled.load(std::memory_order_acquire)) trackTask(task, phase, event, GetTickCount64());
    return meleePhase(task, phase, event);
}

// 0x7A4150 merges the physical pad and Darner keyboard before these calls.
// Only augment slot zero at the game's two A/X reads. Do not send OS keys,
// alter the real input, or consume a hit if the game declines the dodge.
std::uint32_t buttonValue(std::uintptr_t caller, const void* pad, std::uint32_t index,
                          std::uint32_t physical, std::uint64_t now) {
    const bool a = caller == readA && index == 6;
    if ((!a && !(caller == readX && index == 7)) || !pad ||
        field<std::uint32_t>(pad, 0x2C) != 0) return physical;
    std::lock_guard lock(assistMutex);
    if (!assist.live(now)) return physical;
    assist.lastPoll = now;
    const bool newTap = assist.pressed == Key::none;
    if (physical || !assist.pulse(a ? Key::shift : Key::space, now)) return physical;
    if (newTap) {
        if (a) ++counts.tapsA; else ++counts.tapsX;
    }
    return a ? 4u : 16u;
}

void __fastcall onButton(void* pad, std::uint32_t index, std::uint32_t value) {
    if ((index == 6 || index == 7) && enabled.load(std::memory_order_acquire))
        value = buttonValue(reinterpret_cast<std::uintptr_t>(_ReturnAddress()) - boundImage,
                            pad, index, value, GetTickCount64());
    setButton(pad, index, value);
}

// These three callers pass actual participants, even for a reversed grapple.
// Limit the resolver to this synchronous update on the same worker thread.
struct Struggle {
    void* meter{};
    const void* actor{};
    bool first{};
};
thread_local Struggle current;

bool localStruggle(std::uintptr_t caller, void* meter, const void* first, const void* second,
                   const void* player) {
    if (caller != 0x4671129 && caller != 0x4671EBB && caller != 0x4674684) return false;
    return player && meter && first && (player == first || player == second) &&
           field<std::uint32_t>(meter, 0x34) == 0;
}

void __fastcall onStruggle(void* meter, const void* first, const void* second, float delta) {
    const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress()) - boundImage;
    const auto state = snapshot(GetTickCount64());
    const auto* player = state.releasing ? nullptr : state.actor;
    const auto saved = current;
    current = {};
    if (localStruggle(caller, meter, first, second, player)) {
        current = {meter, player, player == first};
        ++counts.qteUpdates;
        // The game's grapple-attack callback sets this edge. The native update
        // clears it at 0x46737C0. A listener can be late on the first tick.
        const auto flags = field<std::uint8_t>(meter, 0x30);
        if (flags & 8) static_cast<std::uint8_t*>(meter)[0x30] |= 1;
    }
    updateStruggle(meter, first, second, delta);
    if (current.meter && field<std::uint32_t>(meter, 0x34) == (current.first ? 1u : 2u)) ++counts.won;
    current = saved;
}

bool fillStruggle(void* meter, bool playerFirst, const void* player) {
    if (!player || !meter || current.meter != meter || current.actor != player ||
        current.first != playerFirst || field<std::uint32_t>(meter, 0x34) != 0) return false;
    const auto limit = field<float>(meter, 8);
    const auto value = field<float>(meter, 4);
    if (!std::isfinite(limit) || limit <= 0 || !std::isfinite(value) || value >= limit) return false;
    // After decay and clamping, let the engine settle the correct side and
    // advance the paired animation. No result flags or damage are forced.
    std::memcpy(static_cast<std::byte*>(meter) + 4, &limit, sizeof(limit));
    return true;
}

void __fastcall finishStruggle(void* meter, std::uint32_t first, bool playerFirst) {
    if (reinterpret_cast<std::uintptr_t>(_ReturnAddress()) == boundImage + struggleReturnRva &&
        fillStruggle(meter, playerFirst, activePlayer(false))) ++counts.filled;
    resolveStruggle(meter, first, playerFirst);
}

bool choose(const ActionGroup* selectedGroup, const void* context, const void* frame,
            ActionGroup& single) {
    if (!context) return false;
    const auto* data = field<const void*>(context, 0);
    if (!data) return false;

    std::unique_lock lock(windowMutex, std::try_to_lock);
    const auto now = GetTickCount64();
    if (!lock) return false;
    const auto state = snapshot(now);
    const auto* actor = field<const void*>(data, 0x890);
    if (!state.actor || !actor || state.releasing) return false;
    const auto target = field<std::uint32_t>(data, 0x6E0);
    const bool incoming = actor != state.actor;
    if (incoming && (!state.defend || target != state.actorId)) return false;

    const auto* groups = reinterpret_cast<const ActionGroup*>(
        static_cast<const std::byte*>(frame) + groupTableOffset);
    const auto count = field<std::int32_t>(frame, groupCountOffset);
    const auto index = reinterpret_cast<std::uintptr_t>(selectedGroup) - reinterpret_cast<std::uintptr_t>(groups);
    if (count <= 0 || static_cast<std::size_t>(count) > maxGroups || index % sizeof(ActionGroup) ||
        index / sizeof(ActionGroup) >= static_cast<std::size_t>(count))
        return false;

    // Prefer the game's own eligible candidates and their precomputed
    // variants. Only use the registry fallback for a task still set to fail.
    if (selectedGroup->count < 1 || selectedGroup->count > std::size(selectedGroup->candidates)) return false;
    bool failedGrip = false;
    for (int j = 0; j < selectedGroup->count; ++j) {
        const auto* action = selectedGroup->candidates[j].action;
        if (!action) continue;
        const auto flags = types(action);
        if (!offensive(flags)) return false;
        if (incoming) continue;
        if ((flags & (type::grip | type::entry | type::follow | type::transition | type::finish)) &&
            !(flags & type::blocked)) return false;
        if ((flags & type::follow) && (flags & type::blocked)) failedGrip = true;
    }
    const bool draw = !incoming && !failedGrip;
    if (failedGrip && (!state.holding || target != state.heldId)) return false;
    if (draw && (now >= combat.expires || now < combat.nextDraw || actor != combat.actor ||
        !state.defend || state.request(now) != Key::none ||
        !randomizable(field<std::uint32_t>(data, 0x8A8), combat.attackHeld) ||
        resolveEntity(target) != combat.opponent)) return false;

    const ActionGroup* pickedGroup{};
    const Candidate* picked{};
    std::uint32_t pickedKey{};
    double totalWeight{};
    for (int i = 0; i < count; ++i) {
        const auto& group = groups[i];
        if (!group.definition || group.count <= 0 || static_cast<std::size_t>(group.count) > std::size(group.candidates)) continue;
        const auto groupWeight = field<std::int8_t>(group.definition, 0x38);
        if (groupWeight <= 0) continue;
        for (int j = 0; j < group.count; ++j) {
            const auto& candidate = group.candidates[j];
            if (!candidate.action || candidate.coolingDown || !std::isfinite(candidate.weight) || candidate.weight <= 0)
                continue;
            const auto key = field<std::uint32_t>(candidate.action, 0x10);
            const auto flags = types(candidate.action);
            if (!key || !offensive(flags)) continue;
            if (incoming) {
                if (!dodgePair(candidate.action)) continue;
            } else {
                if (flags & (type::blocked | type::breakout | type::escape | type::captive)) continue;
                if (failedGrip && !(flags & type::follow)) continue;
                if (draw && key == combat.previousAction) continue;
            }
            const double weight = groupWeight * static_cast<double>(candidate.weight) / group.count;
            totalWeight += weight;
            if (!picked || std::generate_canonical<double, 53>(random) * totalWeight < weight) {
                pickedGroup = &group;
                picked = &candidate;
                pickedKey = key;
            }
        }
    }
    if (!picked) return false;

    // The original single-candidate path still registers cooldown and builds
    // the original action packet with the game's own reference handling.
    single.definition = pickedGroup->definition;
    std::memcpy(single.parameters, pickedGroup->parameters, sizeof(single.parameters));
    single.candidates[0] = *picked;
    single.count = 1;
    if (draw) {
        combat.previousAction = pickedKey;
        combat.nextDraw = now + drawInterval;
    }
    return true;
}

void __fastcall selectAction(const ActionGroup* group, const void* context, void* output) {
    if (enabled.load(std::memory_order_acquire) && group && output &&
        reinterpret_cast<std::uintptr_t>(_ReturnAddress()) == boundImage + selectorReturnRva) {
        // Exact caller's outgoing frame. The offsets are checked with the build's
        // call-site and candidate-table instructions before installing the hook.
        const auto* frame = static_cast<const std::byte*>(_AddressOfReturnAddress()) + sizeof(void*);
        ActionGroup single{};
        if (field<const void*>(output, 8) == group->definition && choose(group, context, frame, single)) {
            // The caller already retained the original group's definition in
            // the packet. Use its reference setter if the draw changed groups.
            if (single.definition != group->definition)
                assignDefinition(static_cast<std::byte*>(output) + 8, single.definition);
            original(&single, context, output);
            if (field<const void*>(output, 0) == single.candidates[0].action) {
                if (dodgePair(single.candidates[0].action))
                    noticeStrike(context, single.candidates[0].action);
                else
                    lastSelected.store(keyOf(single.candidates[0].action), std::memory_order_relaxed);
            }
            return;
        }
        original(group, context, output);
        noticeStrike(context, field<const void*>(output, 0));
        return;
    }
    original(group, context, output);
}

const char* bind(std::uintptr_t image) {
    if (!image) image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"game_scarlett_master.exe"));
    if (!image) return "格斗王模式未开启，尚未取得游戏映像地址。";
    if (!SHVI_API_HAS(shvi::api(), entity_ptr) || !shvi::api()->entity_ptr)
        return "格斗王模式未开启，脚本核心缺少角色查询接口。";
    if (boundImage) return boundImage == image ? nullptr : "格斗王模式未开启，游戏映像地址已更换。";

    constexpr std::uint8_t prologue[]{0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x38,0xC5,0xF8,0x29,0x74,0x24,0x20,
                                      0x83,0xB9,0x70,0x03,0,0,1};
    constexpr std::uint8_t caller[]{0x4C,0x8D,0x7D,0x08,0x4C,0x89,0xF9,0xE8,0x4A,0x82,0xFD,0xFE,
                                    0x4C,0x89,0xF1,0x48,0x89,0xFA,0x49,0x89,0xE8,0xE8,0x5C,0x7A,0xF3,0x03,0x48,0x89,0xD9};
    constexpr std::uint8_t table[]{0x48,0x63,0x94,0x24,0xD8,0x5A,0,0,0x48,0x85,0xD2,0x0F,0x8E,0x03,0x03,0,0,
                                   0x4C,0x8D,0xBC,0x24,0x20,0x04,0,0,0x4C,0x8D,0x0D,0x65,0x9A,0x65,0x04,0x41,0xB8,0x78,0x03,0,0};
    constexpr std::uint8_t resolver[]{0x89,0xCA,0x81,0xE2,0xFF,0xFF,0x01,0x00,0x81,0xFA,0xFF,0xFF,0x01,0x00,0x75,0x03,0x31,0xC0,0xC3};
    constexpr std::uint8_t setter[]{0x56,0x57,0x53,0x48,0x83,0xEC,0x20,0x48,0x39,0x11,0x75,0x08};
    constexpr std::uint8_t phase[]{0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x28,0x48,0x8B,0x71,0x10,0x41,0x83,0xF8,2};
    constexpr std::uint8_t taskAction[]{0x48,0x8B,0x91,0x28,1,0,0,0x48,0x85,0xD2,0x0F,0x84,0x54,7,0,0};
    constexpr std::uint8_t taskTarget[]{0x8B,0x8F,0x20,2,0,0,0x8A,0x97,0x70,2,0,0,0xE8,0x21,0x61,0xD6,0xFC};
    constexpr std::uint8_t attackAttr[]{0xF6,0xC1,1,0x74,6,0xF6,0x47,0x78,8,0x75,0x75};
    constexpr std::uint8_t button[]{0xB8,1,0,0,0,0xC4,0xE2,0x69,0xF7,0xC0,0x45,0x85,0xC0,0x74,0x10};
    constexpr std::uint8_t slot[]{0x8B,0x51,0x2C,0x48,0x8D,0x0D,0x6E,0xEE,0x30,9,0xE8,0x79,0x4E,0xAF,0xFF};
    constexpr std::uint8_t padKeys[]{0x41,0x89,0xF8,0x48,0x89,0xF1,0xBA,6,0,0,0,0x41,0x83,0xE0,4,0xE8,0x1F,0xAB,0xBF,3,
                                    0x41,0x89,0xF8,0x48,0x89,0xF1,0xBA,7,0,0,0,0x41,0x83,0xE0,0x10,0xE8,0x0B,0xAB,0xBF,3};
    constexpr std::uint8_t update[]{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x40};
    constexpr std::uint8_t grapple1[]{0x4C,0x89,0xE1,0x48,0x89,0xF2,0x4D,0x89,0xF0,0x48,0x8B,0x00,0xC5,0xFA,0x10,0x98,0xA0,0x12,0,0,0xE8,0x77,0x1E,0,0};
    constexpr std::uint8_t grapple2[]{0x4C,0x89,0xF9,0x48,0x89,0xDA,0x4D,0x89,0xF0,0x48,0x8B,0x00,0xC5,0xFA,0x10,0x98,0xA0,0x12,0,0,0xE8,0xE5,0x10,0,0};
    constexpr std::uint8_t grapple3[]{0x45,0x31,0xC0,0xE8,0x1C,0xE9,0xFF,0xFF,0x48,0x89,0xF1};
    constexpr std::uint8_t tap[]{0x83,0x7A,0x10,1,0x75,0x0D,0x80,0x49,0x30,1};
    constexpr std::uint8_t clearTap[]{0x80,0x61,0x30,0xFC,0xC3};
    constexpr std::uint8_t struggle[]{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x58};
    constexpr std::uint8_t settle[]{0x48,0x89,0xF1,0x41,0x89,0xE8,0xE8,0x75,5,0,0};
    constexpr std::uint8_t progress[]{0xC5,0xFA,0x10,0x76,4,0xC5,0xFA,0x10,0x7E,8};
    constexpr std::uint8_t result[]{0x89,0x6E,0x34,0x45,0x84,0xC0};
    constexpr std::uint8_t subscribe[]{0xE8,0xFC,0x88,0xB5,0xFF,0x80,0x4E,0x30,8};
    constexpr std::uint8_t query[]{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0xB8,0x18,0x5B,0,0};
    constexpr std::uint8_t start[]{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x38};
    constexpr std::uint8_t lookup[]{0x56,0x44,0x0F,0xB7,0x81,0xA8,0,0,0,0x4D,0x85,0xC0,0x74,0x52};
    constexpr std::uint8_t registry[]{0x48,0x8B,0x05,0x31,0xB7,0x56,6,0x44,0x89,0xF2,0x48,0x8B,0x48,8,0xE8,0x55,0xD0,0xD8,0xFC};
    constexpr std::uint8_t paired[]{0x48,0x8B,0x86,0x28,1,0,0,0x8B,0xAB,0x9C,0,0,0,0x4C,0x8B,0x78,0x30};
    constexpr std::uint8_t retain[]{0x48,0x8D,0x86,0x28,1,0,0,0x48,0x39,0xC7,0x74,0x0D,0x48,0x8B,0x10,
                                    0x48,0x8D,0x4C,0x24,0x30,0xE8,0xC2,0xF9,0x3F,0xFC};
    constexpr std::uint8_t fresh[]{0x83,0xB9,0,5,0,0,0,0x48,0x89,0xD7,0x48,0x89,0xCE,0x0F,0x85,0x88,0,0,0};
    constexpr std::uint8_t empty[]{0xBE,1,0,0,0,0xEB,0x8A};
    if (!matches(image, collectRva, query) || !matches(image, startRva, start) ||
        !matches(image, findActionRva, lookup) || !matches(image, 0x464AD58, registry) ||
        !matches(image, assignActionRva, setter) || !matches(image, 0x46459D4, paired) ||
        !matches(image, 0x46416D5, retain) || !matches(image, 0x4648659, fresh) || !matches(image, 0x4642814, empty) ||
        !matches(image, selectorRva, prologue) || !matches(image, 0x189A72A, caller) ||
        !matches(image, 0x189A52B, table) || !matches(image, resolveEntityRva, resolver) ||
        !matches(image, assignDefinitionRva, setter) || !matches(image, phaseRva, phase) ||
        !matches(image, 0x46420B0, taskAction) || !matches(image, 0x46421EE, taskTarget) ||
        !matches(image, 0x4BE742C, attackAttr) || !matches(image, buttonRva, button) ||
        !matches(image, 0x7A41A8, slot) || !matches(image, 0x7A437D, padKeys) ||
        !matches(image, updateRva, update) || !matches(image, 0x4671110, grapple1) ||
        !matches(image, 0x4671EA2, grapple2) || !matches(image, 0x467467C, grapple3) ||
        !matches(image, 0x46558A0, tap) || !matches(image, 0x46737C0, clearTap) ||
        !matches(image, struggleRva, struggle) || !matches(image, 0x4673090, settle) ||
        !matches(image, 0x4673686, progress) || !matches(image, 0x4673724, result) ||
        !matches(image, 0x4673F5F, subscribe))
        return "格斗王模式未开启，原版格斗指令校验失败。";

    const auto initialized = MH_Initialize();
    if (initialized != MH_OK && initialized != MH_ERROR_ALREADY_INITIALIZED) {
        logBinding("F5 FightKing: MH_Initialize %s", MH_StatusToString(initialized));
        return "格斗王模式未开启，挂钩初始化失败。";
    }
    const std::array targets{reinterpret_cast<void*>(image + selectorRva),
                             reinterpret_cast<void*>(image + phaseRva),
                             reinterpret_cast<void*>(image + buttonRva),
                             reinterpret_cast<void*>(image + updateRva),
                             reinterpret_cast<void*>(image + struggleRva),
                             reinterpret_cast<void*>(image + collectRva),
                             reinterpret_cast<void*>(image + startRva)};
    const std::array detours{reinterpret_cast<void*>(&selectAction),
                             reinterpret_cast<void*>(&onPhase),
                             reinterpret_cast<void*>(&onButton),
                             reinterpret_cast<void*>(&onStruggle),
                             reinterpret_cast<void*>(&finishStruggle),
                             reinterpret_cast<void*>(&onCollect),
                             reinterpret_cast<void*>(&onStart)};
    std::array<void*, targets.size()> trampolines{};
    static_assert(targets.size() == hookTargets.size() && detours.size() == targets.size());
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const auto created = MH_CreateHook(targets[i], detours[i], &trampolines[i]);
        if (created != MH_OK) {
            logBinding("F5 FightKing: MH_CreateHook target=%p %s", targets[i], MH_StatusToString(created));
            for (std::size_t j = 0; j < i; ++j) MH_RemoveHook(targets[j]);
            return "格斗王模式未开启，无法安装格斗挂钩。";
        }
    }

    HMODULE module{};
    // A game worker may still be leaving the detour when the plugin unloads.
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            reinterpret_cast<LPCWSTR>(&selectAction), &module)) {
        logBinding("F5 FightKing: module pin failed error=%lu", GetLastError());
        for (auto* target : targets) MH_RemoveHook(target);
        return "格斗王模式未开启，无法固定世界模块。";
    }
    boundImage = image;
    resolveEntity = reinterpret_cast<ResolveEntity>(image + resolveEntityRva);
    assignDefinition = reinterpret_cast<AssignDefinition>(image + assignDefinitionRva);
    original = reinterpret_cast<SelectAction>(trampolines[0]);
    meleePhase = reinterpret_cast<MeleePhase>(trampolines[1]);
    setButton = reinterpret_cast<SetButton>(trampolines[2]);
    updateStruggle = reinterpret_cast<UpdateStruggle>(trampolines[3]);
    resolveStruggle = reinterpret_cast<ResolveStruggle>(trampolines[4]);
    collect = reinterpret_cast<Collect>(trampolines[5]);
    startTask = reinterpret_cast<Start>(trampolines[6]);
    findAction = reinterpret_cast<FindAction>(image + findActionRva);
    assignAction = reinterpret_cast<AssignDefinition>(image + assignActionRva);
    registrySlot = reinterpret_cast<const void*>(image + actionRegistryRva);
    hookTargets = targets;
    return nullptr;
}

void clearWindow() {
    std::scoped_lock lock(windowMutex, assistMutex);
    combat = {};
    assist = {};
}

shvi_entity_ref nearbyOpponent(shvi_entity_ref player, shvi_entity_ref hostilePartner) {
    if (!n::IS_PED_IN_MELEE_COMBAT(player)) return {};
    const auto opponent = n::GET_MELEE_TARGET_FOR_PED(player);
    if (!opponent.lo || same(player, opponent) || !n::DOES_ENTITY_EXIST(opponent) ||
        !n::IS_PED_HUMAN(opponent) || (n::IS_PED_A_PLAYER(opponent) && !same(opponent, hostilePartner)) ||
        n::IS_PED_DEAD_OR_DYING(opponent, false) || n::IS_PED_IN_ANY_VEHICLE(opponent, true, true, true) ||
        (!n::IS_PED_IN_COMBAT(player, opponent) && !n::IS_PED_IN_COMBAT(opponent, player) &&
         !same(player, n::GET_MELEE_TARGET_FOR_PED(opponent)))) return {};

    const auto from = n::GET_ENTITY_COORDS(player, true);
    const auto to = n::GET_ENTITY_COORDS(opponent, true);
    const auto dx = from.x - to.x, dy = from.y - to.y, dz = from.z - to.z;
    return dx * dx + dy * dy + dz * dz <= 16.f ? opponent : shvi_entity_ref{};
}

Key publishPlayer(const void* actor, std::uint32_t id, bool defend, bool grapple,
                  bool attacking, int health, std::uint64_t now, bool confirmed = false,
                  std::uint32_t opponentId = noEntity, bool holding = false, bool releasing = false) {
    std::lock_guard lock(assistMutex);
    if (actor != assist.actor || id != assist.actorId || !assist.live(now)) assist = {};
    if (assist.health > health)
        counts.hpLost += static_cast<unsigned>(assist.health - health);
    const auto prior = assist.request(now);
    assist.actor = actor;
    assist.actorId = id;
    assist.opponentId = opponentId;
    assist.holding = holding && !releasing;
    assist.releasing = releasing;
    if (assist.holding && opponentId != noEntity && assist.heldId == noEntity)
        assist.heldId = opponentId;
    if (releasing || (grapple && !holding) || (!holding && now >= assist.entryUntil)) {
        assist.heldId = noEntity;
        assist.entryUntil = 0;
    }
    assist.health = health;
    assist.expires = now + contextLifetime;
    assist.defend = defend && !grapple;
    assist.grappling = grapple;
    if (!assist.defend) assist.threatUntil = 0;
    else if (attacking && now + 70 > assist.threatUntil) assist.threatUntil = now + 70;
    assist.previous = assist.pressed;
    assist.pressed = Key::none;
    const auto key = assist.request(now);
    if (key != prior || key == Key::none || confirmed) assist.unconfirmed = 0;
    else if (assist.previous == key) ++assist.unconfirmed;
    // A controller poll by itself doesn't prove the contextual action fired.
    // If it didn't, queue the corresponding action on a press frame only.
    if (key != Key::none && (!assist.lastPoll || now > assist.lastPoll + 100 || assist.unconfirmed >= 2)
            && assist.pulse(key, now)) return key;
    return Key::none;
}

void trace() {
    const auto action = lastSelected.exchange(0);
    const auto incoming = counts.lastIncoming.exchange(0), local = counts.lastPlayer.exchange(0);
    const auto tasks = counts.threats.exchange(0), a = counts.tapsA.exchange(0), x = counts.tapsX.exchange(0);
    const auto block = counts.blockEdges.exchange(0), hit = counts.attackEdges.exchange(0);
    const auto fallback = counts.fallback.exchange(0), hp = counts.hpLost.exchange(0);
    const auto updates = counts.qteUpdates.exchange(0), fills = counts.filled.exchange(0), wins = counts.won.exchange(0);
    const auto dodges = counts.dodges.exchange(0), guards = counts.guards.exchange(0), reactions = counts.reactions.exchange(0);
    const auto holds = counts.holds.exchange(0), counters = counts.counters.exchange(0), busy = counts.busy.exchange(0);
    if (action || incoming || local || tasks || a || x || block || hit || fallback || hp || updates || fills || wins ||
        dodges || guards || reactions || holds || counters || busy)
        logBinding("F5 FightKing: incoming=%08X starts=%u player=%08X draw=%08X A=%u X=%u PAD=%u "
                   "blockEdges=%u attackEdges=%u hpLost=%u QTE ticks=%u fills=%u wins=%u "
                   "dodge=%u guard=%u reaction=%u hold=%u resist=%u busy=%u",
                   incoming, tasks, local, action, a, x, fallback, block, hit, hp, updates, fills, wins,
                   dodges, guards, reactions, holds, counters, busy);
}
}

void setRiotOpponent(std::uint32_t id, bool tracked) {
    if (!id || id == noEntity) return;
    if (tracked) riotOpponents.store(id,id);
    else riotOpponents.forget(id);
}
RiotMoves takeRiotMoves() {
    return {outSolo.exchange(0),outPaired.exchange(0),inSolo.exchange(0),inPaired.exchange(0),riotDodges.exchange(0),enabled.load()};
}

ToggleResult setEnabled(bool enable, std::uintptr_t image) {
    enabled.store(false, std::memory_order_release);
    clearWindow();
    nextTrace = 0;
    lastSelected.store(0, std::memory_order_relaxed);
    counts.reset();
    if (!enable) return {false, "格斗王模式已关闭。"};
    if (const auto* error = bind(image)) return {false, error};
    for (auto* target : hookTargets) {
        const auto status = MH_EnableHook(target);
        if (status != MH_OK && status != MH_ERROR_ENABLED) {
            logBinding("F5 FightKing: MH_EnableHook target=%p %s", target, MH_StatusToString(status));
            for (auto* installed : hookTargets) MH_DisableHook(installed);
            return {false, "格斗王模式未开启，无法启用格斗挂钩。"};
        }
    }
    enabled.store(true, std::memory_order_release);
    logBinding("F5 FightKing: paired defense, follow-ups and grapple QTE bound image=%p",
               reinterpret_cast<void*>(boundImage));
    return {true, "格斗王模式已开启，自动闪避并接管格斗连按。"};
}

void tick(shvi_entity_ref player, std::uint64_t now, bool gameplay, shvi_entity_ref hostilePartner) {
    if (!enabled.load(std::memory_order_acquire)) return;
    if (!gameplay) { clearWindow(); return; }
    if (now >= nextTrace) {
        trace();
        nextTrace = now + 1000;
    }
    if (!n::IS_SCREEN_FADED_IN() || n::IS_PED_DEAD_OR_DYING(player, true) ||
        n::IS_PED_IN_ANY_VEHICLE(player, true, true, true) || n::IS_PED_CLIMBING(player) ||
        n::IS_PED_SWIMMING(player)) { clearWindow(); return; }

    const auto* actorPtr = shvi::entity_ptr(player);
    if (!actorPtr) { clearWindow(); return; }
    std::uint32_t weapon{};
    const auto unarmed = n::_GET_DEFAULT_UNARMED_WEAPON_HASH(player);
    n::GET_CURRENT_PED_WEAPON(player, reinterpret_cast<std::uintptr_t>(&weapon), 0, false);
    const bool holding = n::GET_PED_IS_GRAPPLING(player);
    const bool grapple = holding || n::GET_PED_IS_BEING_GRAPPLED(player);
    const bool release = holding && n::IS_CONTROL_PRESSED(0, releaseGrip);
    const bool defend = !grapple && unarmed && weapon == unarmed && !n::IS_PED_RAGDOLL(player) &&
                        (n::IS_GAMEPLAY_CAM_RENDERING() || n::IS_PED_IN_MELEE_COMBAT(player));
    const auto opponent = holding ? n::GET_MELEE_TARGET_FOR_PED(player) :
                          defend ? nearbyOpponent(player, hostilePartner) : shvi_entity_ref{};
    const auto* opponentPtr = opponent.lo ? shvi::entity_ptr(opponent) : nullptr;
    const bool attacking = defend && opponentPtr && n::IS_PED_PERFORMING_MELEE_ACTION(opponent, 1, 0) &&
                           same(player, n::GET_MELEE_TARGET_FOR_PED(opponent));
    const bool block = defend && n::IS_CONTROL_JUST_PRESSED(0, meleeBlock);
    const bool hit = grapple && (n::IS_CONTROL_JUST_PRESSED(0, grappleAttack) ||
                                 n::IS_CONTROL_JUST_PRESSED(0, meleeAttack));
    if (block) ++counts.blockEdges;
    if (hit) ++counts.attackEdges;
    const auto fallback = publishPlayer(actorPtr, field<std::uint32_t>(actorPtr, 0x9C), defend, grapple,
                                        attacking, n::GET_ENTITY_HEALTH(player), now, block || hit,
                                        opponentPtr ? field<std::uint32_t>(opponentPtr, 0x9C) : noEntity,
                                        holding, release);
    if (holding && !release) {
        const bool grip = n::SET_CONTROL_VALUE_NEXT_FRAME(0, grappleHold, 1.f);
        const bool follow = n::SET_CONTROL_VALUE_NEXT_FRAME(0, attackHold, 1.f);
        if (grip || follow) ++counts.holds;
    }
    if (fallback == Key::shift && n::SET_CONTROL_VALUE_NEXT_FRAME(0, meleeBlock, 1.f)) ++counts.fallback;
    if (fallback == Key::space && n::SET_CONTROL_VALUE_NEXT_FRAME(0, grappleAttack, 1.f)) ++counts.fallback;
    const bool pressed = defend && opponentPtr && (n::IS_CONTROL_PRESSED(0, meleeAttack) || n::IS_CONTROL_PRESSED(0, meleeCombo));
    std::lock_guard lock(windowMutex);
    if (!defend || !opponentPtr) { combat = {}; return; }
    if (combat.actor != actorPtr || combat.opponent != opponentPtr || now >= combat.expires) combat = {};
    combat.actor = actorPtr;
    combat.opponent = opponentPtr;
    combat.expires = now + contextLifetime;
    combat.attackHeld = pressed;
}

void shutdown() {
    enabled.store(false, std::memory_order_release);
    clearWindow();
    for (auto* target : hookTargets) if (target) MH_DisableHook(target);
}
}
