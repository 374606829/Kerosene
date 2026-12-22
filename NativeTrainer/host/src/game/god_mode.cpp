// God mode for the local player and, when explicitly shared, the other story lead.
//
// Ped damage entry point (RVA 026D4660): reads the health (0x14062DE50), subtracts the damage,
// sets the "killed" bit 0x04 of result+0x08 when health reaches 0 (or when result+0x08 has the
// forced-kill bit 0x40), then writes it through set_health 0x14191D9B0. Health itself is stored
// encrypted (3 entries of 0x44 bytes, rotate/xor per field), so the damage call is blocked for the
// local player entity instead of rewriting the value.
//
// Its only caller, the ped damage event handler (RVA 026D22A0, called once from the thunk
// 0161DAD0): (event, victim = [event+0x20], r8, result, event+0x10, event+0x18, 3 more stack
// values). Besides the call above it has three other paths that write health directly
// (0x14191D850 at 026D3384, 026D376F, 026D395B), so this is the hook that blocks every kind of
// damage. The victim is the same object the inner function receives as its entity (both read its
// handle at +0x9C).
#include "game.h"
#include "../../include/riot_feedback.h"

namespace game {
namespace {

constexpr uintptr_t ped_damage_rva = 0x026D4660;
constexpr uintptr_t ped_damage_event_rva = 0x026D22A0;
// Both start with the same register pushes; the RVA is what pins them to this build.
constexpr code_signature ped_damage_signature = {
    ped_damage_rva, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}};
constexpr code_signature ped_damage_event_signature = {
    ped_damage_event_rva, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}};

// (context, entity, damage, result, then 5 stack arguments the title reads at rsp+0x28..0x48).
using ped_damage_fn = void(__fastcall*)(uintptr_t context, uintptr_t entity, float damage, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9);
// (event, victim, r8, result, then the 5 stack values the thunk stores at rsp+0x20..0x40). No float
// register arguments: the thunk only uses xmm0/xmm1 to copy event fields onto the stack.
using ped_damage_event_fn = void(__fastcall*)(uintptr_t event, uintptr_t victim, uintptr_t arg3, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9);

bool event_hooked = false; // outer hook in place (covers every path); the inner one is a fallback
std::atomic<bool> god_mode{false};
// The menu owns the opt-in. The world script owns the pair independently of
// riots, targeting and squad membership. Never keep entity pointers here.
std::atomic<bool> shared_god{};
std::atomic<uint64_t> story_pair{},story_until{};
std::atomic<uint32_t> damage_blocked{0};
std::atomic<uint32_t> damage_seen{0};
ped_damage_fn original_ped_damage = nullptr;
ped_damage_event_fn original_ped_damage_event = nullptr;

// All ordinary and alternate damage paths in this title pass the computed
// remaining HP and the kill verdict to this commit before starting death effects.
using damage_commit_fn = void(__fastcall*)(uintptr_t,uintptr_t,float,uintptr_t,uintptr_t,uintptr_t,uintptr_t);
using health_write_fn = void(__fastcall*)(uintptr_t,float,int);
using script_health_fn = void(__fastcall*)(uintptr_t,int,uintptr_t,int);
damage_commit_fn original_commit{};
health_write_fn original_write{};
script_health_fn original_script_health{};
constexpr code_signature commit_signature{0x0191D850,{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x53,0x48}};
constexpr code_signature write_signature{0x0191D9B0,{0x56,0x53,0x48,0x83,0xec,0x38,0xc5,0xf8,0x29,0x74,0x24,0x20}};
constexpr code_signature script_health_signature{0x04BEFAE0,{0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x68,0xc5,0xf8,0x29,0x7c}};
constexpr uint64_t tripped = 1ull<<31;
std::atomic<uint64_t> health_floor{}; // generation-bearing entity handle, pending bit, HP threshold
std::atomic<bool> floor_available{};

// 026D25CF resolves event+60 as a generation-bearing source handle. The
// victim is supplied by the event thunk. Publish only handles across threads.
constexpr code_signature source_signature{0x026D25CF,{0x41,0x8b,0x47,0x60,0x48,0x89,0xc1,0x48,0x81,0xe1,0xff,0xff}};
constexpr code_signature commit_tail_signature{0x0191D980,{0x41,0x5d,0x41,0x5e,0x41,0x5f,0xe9,0x25,0,0,0,0x31}};
std::atomic<bool> contact_bound{},reaction_ready{};
std::atomic<uint64_t> contact_pair{},contact_until{},reaction_pair{},outgoing_pair{};
std::atomic<uint32_t> incoming_events{},outgoing_events{},protected_hits{};
thread_local uintptr_t protected_victim{};

bool record_contact(uintptr_t event,uintptr_t victim){
    const auto pair=contact_pair.load(std::memory_order_acquire);
    if(!pair || !event || !victim || GetTickCount64()>=contact_until.load())return false;
    __try {
        const auto source=*reinterpret_cast<const uint32_t*>(event+0x60);
        const auto target=*reinterpret_cast<const uint32_t*>(victim+player_ped_handle_offset);
        if(pair==trainer::riot::pairKey(source,target)){
            ++outgoing_events;
            return reaction_ready.load() && outgoing_pair.load()==pair;
        }
        else if(pair==trainer::riot::pairKey(target,source)){
            ++incoming_events;
            return reaction_ready.load() && reaction_pair.load()==pair;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
    return false;
}

uint64_t floor_for(uintptr_t entity) {
    auto state=health_floor.load();
    if(!state||!entity)return 0;
    __try {
        return uint32_t(state>>32)==*reinterpret_cast<const uint32_t*>(entity+player_ped_handle_offset) &&
               is_local_player(entity)?state:0;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool intercept_health(uint64_t state,float remaining,bool killed) {
    while(state){
        if(!killed && remaining>float(uint32_t(state)&0x7fffffffu))return false;
        const auto owner=state>>32;
        if(health_floor.compare_exchange_weak(state,state|tripped))return true;
        if((state>>32)!=owner)return false;
    }
    return false;
}
void __fastcall damage_commit(uintptr_t event,uintptr_t entity,float hp,uintptr_t result,uintptr_t a,uintptr_t b,uintptr_t c) {
    if(entity && entity==protected_victim){
        // Nonfatal commits notify the native listeners before tail-calling
        // health_write. Keep those notifications, suppress only the write.
        if(!result)return;
        auto& flags=*reinterpret_cast<uint8_t*>(result+8);
        if(hp>0.f && !(flags&0x44))original_commit(event,entity,hp,result,a,b,c);
        flags&=uint8_t(~0x44);
        return;
    }
    if(auto state=floor_for(entity)){
        auto* flags=result?reinterpret_cast<uint8_t*>(result+8):nullptr;
        if(intercept_health(state,hp,flags&&(*flags&0x44))){
            if(flags)*flags&=uint8_t(~0x44); // the caller consumes the kill verdict after commit
            return;
        }
    }
    original_commit(event,entity,hp,result,a,b,c);
}
void __fastcall health_write(uintptr_t entity,float hp,int flags) {
    if(entity && entity==protected_victim)return;
    if(!intercept_health(floor_for(entity),hp,false))original_write(entity,hp,flags);
}
void __fastcall script_health(uintptr_t ped,int hp,uintptr_t source,int flags) {
    if(ped && ped==protected_victim)return;
    if(!intercept_health(floor_for(ped),float(hp),false))original_script_health(ped,hp,source,flags);
}

// Returns true when the damage must be dropped. Faults (a victim we cannot read) let it through.
// Runs on whatever thread applies damage.
bool god_mode_blocks(uintptr_t victim) {
    if (!god_mode.load(std::memory_order_relaxed)) {
        return false;
    }
    damage_seen.fetch_add(1, std::memory_order_relaxed);
    bool player = false;
    __try {
        player = is_local_player(victim);
        if (!player && victim && shared_god.load(std::memory_order_acquire)) {
            const auto pair=story_pair.load(std::memory_order_acquire);
            if(pair && GetTickCount64()<story_until.load() &&
               uint32_t(pair)==*reinterpret_cast<const uint32_t*>(victim+player_ped_handle_offset)){
                // A world change can invalidate both IDs between ticks.
                const auto info=local_player_entity();
                player=info && uint32_t(pair>>32)==*reinterpret_cast<const uint32_t*>(info+player_ped_handle_offset);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (player) {
        damage_blocked.fetch_add(1, std::memory_order_relaxed);
    }
    return player;
}

void __fastcall ped_damage_event_detour(uintptr_t event, uintptr_t victim, uintptr_t arg3, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9) {
    const bool contact=record_contact(event,victim);
    auto state=floor_for(victim);
    if(state){
        auto& verdict=*reinterpret_cast<uint8_t*>(result+8);
        if((state&tripped)||((verdict&0x44)&&intercept_health(state,0,true))){
            verdict&=uint8_t(~0x44);
            return;
        }
    }
    if (god_mode_blocks(victim)) {
        // Keep the original invulnerability path for unrelated sources,
        // transformations, scripted kills and incomplete hook sets.
        if(!contact || state || protected_victim || !result ||
           (*reinterpret_cast<uint8_t*>(result+8)&0x44))return;
        protected_victim=victim;
        __try {
            original_ped_damage_event(event,victim,arg3,result,arg5,arg6,arg7,arg8,arg9);
            *reinterpret_cast<uint8_t*>(result+8)&=uint8_t(~0x44);
            ++protected_hits;
        } __finally {protected_victim=0;}
        return;
    }
    original_ped_damage_event(event, victim, arg3, result, arg5, arg6, arg7, arg8, arg9);
    if(state){
        auto& verdict=*reinterpret_cast<uint8_t*>(result+8);
        if((verdict&0x44)&&intercept_health(state,0,true))verdict&=uint8_t(~0x44);
    }
}

// Only reached when the outer hook is missing (or let the event through for another ped).
void __fastcall ped_damage_detour(uintptr_t context, uintptr_t entity, float damage, uintptr_t result,
    uintptr_t arg5, uintptr_t arg6, uintptr_t arg7, uintptr_t arg8, uintptr_t arg9) {
    if (!event_hooked && god_mode_blocks(entity)) {
        return; // result is left as the caller filled it: no damage, no "killed" bit
    }
    original_ped_damage(context, entity, damage, result, arg5, arg6, arg7, arg8, arg9);
}

} // namespace

bool bind_god_mode() {
    event_hooked = signature_matches(ped_damage_event_signature) &&
        hook(ped_damage_event_rva, reinterpret_cast<void*>(&ped_damage_event_detour),
            reinterpret_cast<void**>(&original_ped_damage_event));
    const bool inner = signature_matches(ped_damage_signature) &&
        hook(ped_damage_rva, reinterpret_cast<void*>(&ped_damage_detour), reinterpret_cast<void**>(&original_ped_damage));
    log("god mode hooks: damage event %s, damage %s", event_hooked ? "installed" : "UNAVAILABLE",
        inner ? "installed" : "UNAVAILABLE");
    const bool commit = signature_matches(commit_signature) &&
        hook(commit_signature.rva, reinterpret_cast<void*>(&damage_commit), reinterpret_cast<void**>(&original_commit));
    const bool write = signature_matches(write_signature) &&
        hook(write_signature.rva, reinterpret_cast<void*>(&health_write), reinterpret_cast<void**>(&original_write));
    const bool script = signature_matches(script_health_signature) &&
        hook(script_health_signature.rva, reinterpret_cast<void*>(&script_health), reinterpret_cast<void**>(&original_script_health));
    // An optional setter failing must not disarm the combat commit hook.
    floor_available.store(commit || write || script);
    const bool full = event_hooked && commit && write && script;
    const bool source=event_hooked && signature_matches(source_signature);
    reaction_ready.store(source && full && signature_matches(commit_tail_signature));
    contact_bound.store(source);
    log("local player health floor: %s (event=%d commit=%d write=%d script=%d)",
        full ? "available" : floor_available.load() ? "partial" : "unavailable",
        int(event_hooked), int(commit), int(write), int(script));
    return event_hooked || inner;
}

extern "C" __declspec(dllexport) void __cdecl trainer_share_god_mode(int enabled){
    shared_god.store(enabled!=0,std::memory_order_release);
    if(!enabled)story_pair.store(0,std::memory_order_release);
}
extern "C" __declspec(dllexport) int __cdecl trainer_shared_god_active(){
    return shared_god.load(std::memory_order_acquire) && god_mode.load();
}
extern "C" __declspec(dllexport) void __cdecl trainer_publish_heroes(uint32_t player,uint32_t other){
    const auto valid=[](uint32_t id){return (id&0x3e0000u)==0x60000u && (id&0x1ffffu)!=0x1ffffu;};
    const uint64_t pair=valid(player) && valid(other)?trainer::riot::pairKey(player,other):0;
    if(story_pair.load()!=pair){
        story_pair.store(0);
        if(pair)log("shared god: primary=%08X secondary=%08X",player,other);
    }
    story_until.store(pair?GetTickCount64()+750:0);
    story_pair.store(pair,std::memory_order_release);
}

// Script tick renews the pair at 100 ms intervals. A stalled or unloaded
// plugin must fail closed, even if its shutdown callback never runs.
extern "C" __declspec(dllexport) void __cdecl trainer_riot_contact(uint32_t player,uint32_t other,int melee,
                                                                  trainer::riot::Feedback* out){
    const uint64_t pair=contact_bound.load()?trainer::riot::pairKey(player,other):0;
    if(contact_pair.load()!=pair){
        contact_pair.store(0);
        reaction_pair.store(0);
        outgoing_pair.store(0);
        incoming_events=outgoing_events=protected_hits=0;
    }
    reaction_pair.store((melee&trainer::riot::incomingMelee)?pair:0);
    outgoing_pair.store((melee&trainer::riot::outgoingMelee)?pair:0);
    contact_until.store(pair?GetTickCount64()+350:0);
    contact_pair.store(pair,std::memory_order_release);
    if(out)*out={incoming_events.exchange(0),outgoing_events.exchange(0),protected_hits.exchange(0),
                 uint32_t(god_mode.load()),uint32_t(reaction_ready.load())};
}

victory_game_result VICTORY_MOD_CALL api_set_god_mode(int enabled) {
    if (!is_available(VICTORY_GAME_FEATURE_GOD_MODE)) {
        return VICTORY_GAME_UNAVAILABLE;
    }
    const bool on = enabled != 0;
    if (god_mode.exchange(on, std::memory_order_relaxed) != on) {
        log("god mode %s (%u of %u hits blocked so far)", on ? "on" : "off",
            damage_blocked.load(std::memory_order_relaxed), damage_seen.load(std::memory_order_relaxed));
    }
    return VICTORY_GAME_OK;
}

int VICTORY_MOD_CALL api_god_mode() {
    return god_mode.load(std::memory_order_relaxed) ? 1 : 0;
}

void VICTORY_MOD_CALL api_god_mode_counters(victory_counters* out) {
    if (out) {
        out->acted = damage_blocked.load(std::memory_order_relaxed);
        out->seen = damage_seen.load(std::memory_order_relaxed);
    }
}

// Zero disarms. A negative threshold acknowledges a protected handoff and
// re-arms the same actor atomically, including across a cancelled transformation.
extern "C" __declspec(dllexport) int __cdecl victory_local_health_floor(uintptr_t entity,int minimum) {
    if(!entity||!minimum){health_floor.store(0);return 0;}
    if(!floor_available.load())return -1;
    uint32_t handle{};
    __try {
        if(!is_local_player(entity))return -1;
        handle=*reinterpret_cast<const uint32_t*>(entity+player_ped_handle_offset);
    } __except(EXCEPTION_EXECUTE_HANDLER) { return -1; }
    if(!handle)return -1;
    auto state=health_floor.load();
    for(;;){
        auto desired=(uint64_t(handle)<<32)|uint32_t(minimum<0?-int64_t(minimum):minimum);
        if(minimum>0&&uint32_t(state>>32)==handle)desired|=state&tripped;
        if(state==desired||health_floor.compare_exchange_weak(state,desired))return (desired&tripped)?1:0;
    }
}
} // namespace game
