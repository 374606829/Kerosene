// Exercise the actual detour helpers and script tick without running the game.
#include "../simplified_melee.cpp"
#include <cstdlib>
#include <fstream>
#include <limits>

namespace {
using namespace trainer::melee;
using shvi::sdk::EngineHash;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        std::exit(1);
    }
}

std::array<std::byte, 0xA0> player{}, enemy{}, third{};
const void* entity(std::uint32_t id) {
    return id == 1 ? &player : id == 2 ? &enemy : id == 3 ? &third : nullptr;
}
template<class T, std::size_t N>
void put(std::array<std::byte, N>& bytes, std::size_t at, T value) {
    check(at + sizeof(value) <= N, "test field bounds");
    std::memcpy(bytes.data() + at, &value, sizeof(value));
}

void testInputs() {
    check(randomizable(0x135, false) && randomizable(0, true), "normal attack draw");
    for (auto intent : {0x13B, 0x13C, 0x13E, 0x141, 0x143, 0x144})
        check(!randomizable(intent, true), "preserve defense, counter and QTE choices");
    std::array<std::byte, 0x30> pad{};
    std::array<std::byte, 0x224> task{};
    std::array<std::byte, 0x80> action{};
    put(action, 0x10, 0xABCDEu);
    put(action, 0x78, 8u);
    put(task, 0x10, &enemy);
    put(task, 0x128, action.data());
    put(task, 0x220, 2u);
    const auto a = [&](std::uint64_t now, unsigned value = 0) {
        return buttonValue(readA, &pad, 6, value, now);
    };
    const auto x = [&](std::uint64_t now) { return buttonValue(readX, &pad, 7, 0, now); };
    const auto frame = [&](std::uint64_t now) {
        return publishPlayer(&player, 1, true, false, false, 100, now, true);
    };
    check(frame(1000) == Key::none, "no synthetic controls at rest");
    put(enemy, 0x9c, 2u);
    setRiotOpponent(2,true);
    put(task, 0x10, &player);
    trackTask(&task, 3, 0, 1000);
    trackTask(&task, 3, 1, 1000);
    put(action, 0x30, &action);
    trackTask(&task, 3, 0, 1000);
    put(task, 0x10, &enemy);
    put(task, 0x220, 1u);
    trackTask(&task, 3, 0, 1000);
    put(action, 0x30, std::uintptr_t{});
    trackTask(&task, 3, 0, 1000);
    const auto moves=takeRiotMoves();
    check(moves.outSolo==1 && moves.inSolo==1 && moves.outPaired==1 && moves.inPaired==1 &&
          !takeRiotMoves().inSolo,"count only offensive phase entries and separate paired moves");
    check(a(1000)==4 && counts.threats==2,"former ally strikes request normal defense");
    counts.reset();
    setRiotOpponent(2,false);
    put(enemy, 0x9c, 0u);
    put(task, 0x220, 2u);
    clearWindow();
    frame(1000);
    trackTask(&task, 3, 0, 1000);
    check(!a(1000) && !x(1000), "ignore NPC versus NPC");
    put(task, 0x220, 1u);
    put(task, 0x10, &player);
    trackTask(&task, 3, 0, 1000);
    check(!a(1000) && counts.lastPlayer == 0xABCDEu, "observe own move without defending against it");
    put(task, 0x10, &enemy);
    put(action, 0x78, 0u);
    trackTask(&task, 3, 0, 1000);
    check(!a(1000), "non-attack");
    put(action, 0x78, 8u);
    trackTask(&task, 3, 0, 1000);
    check(counts.threats == 1 && counts.lastIncoming == 0xABCDEu, "counter without selector or lock-on");
    check(!buttonValue(readX, &pad, 6, 0, 1000) && !buttonValue(readA, &pad, 7, 0, 1000), "caller validation");
    put(pad, 0x2C, 1u);
    check(!a(1000), "other controller");
    put(pad, 0x2C, 0u);
    check(a(1000, 4) == 4 && a(1000) == 4 && a(1000) == 4 && !x(1000), "A only, repeated poll stable");
    for (int i = 1; i <= 12; ++i) {
        const auto now = 1000 + i * 34;
        if (i == 1) put(task, 0x10, &task);
        trackTask(&task, 3, i == 1 ? 0 : 1, now);
        check(frame(now) == Key::none, "no second stream filling release frames");
        check(a(now) == (i % 2 ? 0 : 4) && !x(now), "rapid counters keep press/release edges");
        check(a(now, 4) == 4, "manual press preserved even on release frame");
    }
    check(counts.threats == 2 && !a(1506), "second attacker observed, auto guard expires");
    check(!a(1600) && !x(1600), "stale frame");
    clearWindow();
    check(frame(2000) == Key::none && !a(2000), "quiet before grab");
    for (int i = 0; i < 6; ++i) {
        const auto now = 2030 + 30 * i;
        check(publishPlayer(&player, 1, false, true, false, 100, now, true) == Key::none, "grapple on controller");
        trackTask(&task, 3, 1, now);
        check(!a(now) && x(now) == (i % 2 ? 0 : 16), "only X while grappling, no A release");
    }
    frame(2220);
    check(!a(2220) && !x(2220), "no jump after grapple");
    trackTask(&task, 3, 0, 2220);
    check(publishPlayer(&enemy, 2, true, false, false, 100, 2250) == Key::none && !a(2250), "player change");
    clearWindow();
    frame(3000);
    check(!a(3000), "first pad poll");
    for (int i = 0; i < 6; ++i) {
        const auto now = 3030 + 30 * i;
        const auto fallback = publishPlayer(&player, 1, true, false, true, 100, now);
        check(fallback == (i == 4 ? Key::shift : Key::none), "fallback only on unacknowledged tap");
        check(a(now) == (i % 2 ? 0 : 4), "unconfirmed taps still preserve the release frame");
    }
    check(publishPlayer(&player, 1, true, false, true, 97, 3220, true) == Key::none &&
          counts.hpLost == 3, "confirmed input ends fallback, damage logged independently");
    publishPlayer(&player, 1, true, false, false, 95, 3370);
    check(counts.hpLost == 5, "damage also recorded after the short input window closes");
    clearWindow();
    counts.reset();
}

void testPairs() {
    shvi_api api{};
    api.size = sizeof(api);
    api.log = [](const char*) {};
    shvi::api() = &api;
    enabled = true;
    clearWindow();
    counts.reset();
    put(player, 0x9C, 1u);
    put(enemy, 0x9C, 2u);
    put(third, 0x9C, 3u);
    resolveEntity = entity;
    assignDefinition = assignAction = [](void* address, const void* value) {
        std::memcpy(address, &value, sizeof(value));
    };
    using Action = std::array<std::byte, 0x90>;
    static std::array<Action, 8> moves{}, partners{};
    const auto add = [](unsigned i, Pair pair, std::uint64_t flags, std::uint64_t response) {
        put(moves[i], 0x10, pair.move);
        put(moves[i], 0x78, flags);
        put(moves[i], 0x30, &partners[i]);
        put(partners[i], 0x10, pair.partner);
        put(partners[i], 0x78, response);
    };
    for (unsigned i = 0; i < std::size(evasions); ++i)
        add(i, evasions[i], 0x1028, 0x10001001050);
    add(4, {0x1144840D, 0x9227B056}, 0x2000000000000008, 0x10001000000);
    add(5, {0x1AC8B2F7, 0x742D3F20}, 0x2000000006000000, 0x14001000000);
    add(6, {0x3B221104, 0x1A52C76C}, 0x2000000006000000, 0x14001000000);
    add(7, {0x212D0EC9, 0xF6701EB3}, 8, 0x10001000000);
    std::array<const void*, 2> registry{nullptr, &moves};
    const void* root = &registry;
    registrySlot = &root;
    findAction = [](const void* table, std::uint32_t id) -> const void* {
        check(table == &moves, "use current registry");
        for (const auto& move : moves) if (keyOf(&move) == id) return &move;
        return nullptr;
    };
    const auto now = GetTickCount64();
    const auto publish = [&](unsigned hero, unsigned focus, bool holding = false, bool releasing = false) {
        publishPlayer(entity(hero), hero, !holding, holding, false, 100, now, false, focus, holding, releasing);
    };
    Action originalAction{};
    std::array<std::byte, 0x508> task{};
    auto prepare = [&](unsigned actor, unsigned target, std::uint32_t id, std::uint64_t flags) {
        put(originalAction, 0x10, id);
        put(originalAction, 0x78, flags);
        put(task, 0x10, entity(actor));
        put(task, 0x128, &originalAction);
        put(task, 0x220, target);
        put(task, 0x500, 0x5555u);
        prepareTask(&task, now);
        return field<const void*>(&task, 0x128);
    };
    auto query = [&](unsigned actor, unsigned target, std::uint64_t flags) {
        Action output{}, move{};
        std::array<std::byte, 0x898> data{};
        const void* ctx = &data;
        put(data, 0x890, entity(actor));
        put(data, 0x6E0, target);
        put(move, 0x78, flags);
        put(output, 0, &move);
        put(output, 8, &data);
        put(output, 0x60, 0x1234u);
        filterQuery(&ctx, &output, now);
        const bool accepted = field<const void*>(&output, 0) != nullptr;
        check(accepted == bool(field<const void*>(&output, 8)) &&
              accepted == bool(field<unsigned>(&output, 0x60)), "clear complete failed query");
        return accepted;
    };
    publish(1, 2);
    setRiotOpponent(2,true);
    setRiotOpponent(3,true);
    {
        alignas(ActionGroup) std::array<std::byte, groupCountOffset + 4> frame{};
        std::array<std::byte, 0x8AC> data{};
        std::array<std::byte, 0x40> definition{};
        put(definition, 0x38, 1u);
        put(frame, groupCountOffset, 2);
        auto* groups = reinterpret_cast<ActionGroup*>(frame.data() + groupTableOffset);
        for (int i = 0; i < 2; ++i) {
            groups[i].definition = &definition;
            groups[i].count = 1;
            groups[i].candidates[0].weight = 1.f;
        }
        groups[0].candidates[0].action = &originalAction;
        groups[1].candidates[0].action = &moves[1];
        put(originalAction, 0x10, 0x0BD8BD7Cu);
        put(originalAction, 0x78, 8ull);
        put(data, 0x890, &third);
        put(data, 0x6E0, 1u);
        const void* ctx = &data;
        ActionGroup chosen{};
        check(choose(groups, &ctx, &frame, chosen) && chosen.candidates[0].action == &moves[1],
              "prefer eligible third-party dodge even when the hero has no draw window");
        groups[1].candidates[0].coolingDown = 1;
        check(!choose(groups, &ctx, &frame, chosen), "skip cooling-down native option");
        groups[1].candidates[0].coolingDown = 0;
        put(data, 0x6E0, 2u);
        check(!choose(groups, &ctx, &frame, chosen), "no changes to AI duels");
        publish(1, 2, true);
        put(data, 0x890, &player);
        put(originalAction, 0x78, 0x2000000006000020ull);
        groups[1].candidates[0].action = &moves[5];
        check(choose(groups, &ctx, &frame, chosen) && chosen.candidates[0].action == &moves[5],
              "use unblocked eligible grapple candidate");
        put(originalAction, 0x78, 0x806000000ull);
        check(!choose(groups, &ctx, &frame, chosen), "preserve native throw transition");
        publish(1, 2);
    }
    nextPair = 0;
    check(prepare(2, 1, 0x0BD8BD7C, 8) == &moves[0] && field<unsigned>(&task, 0x500) == 0,
          "14:54:56 counter before first poll, refresh variant");
    put(task, 0x10, &player);
    put(task, 0x128, &partners[0]);
    put(task, 0x220, 2u);
    trackTask(&task, 3, 0, now);
    trackTask(&task, 3, 1, now);
    check(counts.dodges == 1 && !counts.reactions && !query(3, 1, 8), "one actual dodge, no double pairing");
    check(takeRiotMoves().dodges==1,"former ally dodge observed at phase start");
    trackTask(&task, 3, 2, now);
    check(query(3, 1, 8) && prepare(3, 1, 0xE4A36187, 8) == &moves[1], "14:53:48 attack outside focus");
    check(prepare(3, 2, 0xE4A36187, 8) == &originalAction, "unrelated NPCs");
    check(prepare(3, 1, 0xA866CA3F, 0x10001000010) == &originalAction, "never convert paired reaction");
    setRiotOpponent(2,false);
    setRiotOpponent(3,false);
    check(prepare(1, 2, 0x91C7487F, 0x28) == &moves[4], "player attack that would be blocked");
    check(prepare(1, 2, 0xAB0C4F2A, 0x28) == &moves[7], "second animation family");
    check(prepare(1, 2, 0xF674F890, 0x42000000) == &originalAction, "14:54:13 original entry");
    publish(1, 2, true);
    check(prepare(1, 2, 0x04A230D0, 0x806000000) == &originalAction, "14:54:14 grapple transition");
    check(!query(2, 1, 0x4008000000) && prepare(2, 1, 0x85E31F23, 0x4008000000) == nullptr,
          "14:54:16 prevent 85E31F23 before it can start the hero's 94036750 loss reaction");
    clearWindow();
    publish(1, noEntity);
    check(!query(2, 1, 0x4008000000), "same captive breakout while grip or focus is transiently unavailable");
    publish(1, 2, true);
    check(prepare(3, 1, 0x96EBB118, 0x2000000000000008) == &moves[2], "third-party attack already queued during hold");
    check(prepare(1, 2, 0x42DB48AF, 0x2000000006000020) == &moves[5] &&
          prepare(1, 2, 0x184B6DC4, 0x2000000006000020) == &moves[6], "paired hold attacks for both roles");
    check(prepare(1, 2, 0xC4306EA8, 0x2002000806000000) == &originalAction &&
          prepare(1, 2, 0x66F6662B, 0x202000000) == &originalAction, "preserve finish and normal release");
    constexpr auto escape = 0x4088000000ull;
    check(!query(2, 1, escape) && prepare(2, 1, 0x0321421B, escape) == nullptr, "escape query and direct breakout");
    check(query(2, 1, escape | type::reaction) && query(3, 2, escape) && !query(3, 1, 8),
          "partner reaction, unrelated escape and busy holder");
    publish(1, 2, true, true);
    check(query(2, 1, escape) && prepare(2, 1, 0x0321421B, escape) == &originalAction, "allow deliberate release");
    publish(2, 1);
    nextPair = 2;
    check(!assist.holding && !assist.dodgeUntil && prepare(3, 1, 0x0BD8BD7C, 8) == &originalAction,
          "previous hero receives no help after switch");
    check(prepare(3, 2, 0x96EBB118, 0x2000000000000008) == &moves[2], "second hero, third-party punch");
    publish(2, noEntity);
    check(prepare(1, 2, 0xEAC4D157, 0x400000000008) == &moves[3], "kick without any focus");
    root = nullptr;
    check(prepare(1, 2, 0x0BD8BD7C, 8) == &originalAction && field<unsigned>(&task, 0x500) == 0x5555,
          "missing registry keeps original attack");
    root = &registry;
    for (auto& p : partners) put(p, 0x10, 0u);
    check(prepare(1, 2, 0x0BD8BD7C, 8) == &originalAction, "reject mismatched partner");
    clearWindow();
    registrySlot = nullptr;
    counts.reset();
    shvi::api() = nullptr;
}

void testGrapple() {
    std::array<std::byte, 0x68> meter{};
    put(meter, 4, -2.f);
    put(meter, 8, 9.f);
    check(!localStruggle(0, meter.data(), &player, &enemy, &player), "foreign caller");
    check(!localStruggle(0x4671129, meter.data(), &enemy, &enemy, &player), "NPCs");
    check(!localStruggle(0x4671129, meter.data(), &player, &enemy, nullptr), "disabled");
    check(!fillStruggle(meter.data(), true, &player), "resolver outside local update");
    for (auto caller : {0x4671129, 0x4671EBB, 0x4674684}) {
        for (bool first : {true, false}) {
            check(localStruggle(caller, meter.data(), first ? &player : &enemy, first ? &enemy : &player,
                                &player), "both participants at all three update sites");
            current = {meter.data(), &player, first};
            put(meter, 4, -2.f);
            auto expected = meter;
            put(expected, 4, 9.f);
            check(!fillStruggle(meter.data(), !first, &player), "mismatched game role");
            check(!fillStruggle(meter.data(), first, &enemy), "changed player");
            check(!fillStruggle(expected.data(), first, &player), "unrelated meter");
            check(fillStruggle(meter.data(), first, &player) && meter == expected,
                  "only fill local progress even before input registration");
            check(!fillStruggle(meter.data(), first, &player), "already full");
        }
    }
    put(meter, 4, 0.f);
    put(meter, 0x34, 2u);
    check(!fillStruggle(meter.data(), false, &player), "already resolved");
    put(meter, 0x34, 0u);
    for (float limit : {0.f, -1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        put(meter, 8, limit);
        check(!fillStruggle(meter.data(), false, &player), "invalid progress limit");
    }
    current = {};
}

std::uint64_t hash, args[8], result[2];
int count, inputs, holds, holdAttacks;
std::uint32_t lastInput;
bool attacking, grappling, grabbed, driving, armed, release, camera = true, hasTarget = true;
std::uint64_t* nativeCall() {
    result[0] = result[1] = 0;
    if (hash == EngineHash("IS_SCREEN_FADED_IN") || hash == EngineHash("IS_PED_HUMAN") ||
        hash == EngineHash("DOES_ENTITY_EXIST") || hash == EngineHash("IS_PED_IN_COMBAT")) result[0] = 1;
    if (hash == EngineHash("IS_GAMEPLAY_CAM_RENDERING")) result[0] = camera;
    if (hash == EngineHash("IS_PED_IN_MELEE_COMBAT")) result[0] = hasTarget;
    if (hash == EngineHash("GET_MELEE_TARGET_FOR_PED")) result[0] = args[0] == 1 ? 2 : 1;
    if (hash == EngineHash("IS_PED_IN_ANY_VEHICLE")) result[0] = driving;
    if (hash == EngineHash("IS_PED_PERFORMING_MELEE_ACTION")) result[0] = attacking;
    if (hash == EngineHash("GET_PED_IS_GRAPPLING")) result[0] = grappling;
    if (hash == EngineHash("GET_PED_IS_BEING_GRAPPLED")) result[0] = grabbed;
    if (hash == EngineHash("IS_CONTROL_PRESSED") && args[1] == releaseGrip) result[0] = release;
    if (hash == EngineHash("_GET_DEFAULT_UNARMED_WEAPON_HASH")) result[0] = 1;
    if (hash == EngineHash("GET_CURRENT_PED_WEAPON")) {
        *reinterpret_cast<std::uint32_t*>(args[2]) = armed ? 2 : 1;
        result[0] = 1;
    }
    if (hash == EngineHash("SET_CONTROL_VALUE_NEXT_FRAME")) {
        check(count == 3 && !args[0] && args[2] == 0x3F800000, "contextual PAD edge");
        if (args[1] == grappleHold) ++holds;
        else if (args[1] == attackHold) ++holdAttacks;
        else { ++inputs; lastInput = static_cast<unsigned>(args[1]); }
        result[0] = 1;
    }
    return result;
}

void testTick() {
    shvi_api api{};
    api.size = sizeof(api);
    api.log = [](const char*) {};
    api.entity_ptr = [](const shvi_entity_ref* ref) -> void* { return ref->lo == 1 ? &player : &enemy; };
    api.native_init = [](std::uint64_t h) { hash = h; count = 0; };
    api.native_push64 = [](std::uint64_t value) { check(count < 8, "native arguments"); args[count++] = value; };
    api.native_call = nativeCall;
    shvi::api() = &api;
    enabled = true;
    resolveEntity = entity;
    put(player, 0x9C, 1u);
    put(enemy, 0x9C, 2u);
    auto frame = [](bool gameplay = true) { tick({1, 0}, GetTickCount64(), gameplay); };
    frame();
    check(!inputs && activePlayer(true) == &player, "defense ready at rest");
    std::array<std::byte, 0x8AC> data{};
    std::array<std::byte, 0x80> action{};
    put(action, 0x78, 8u);
    put(data, 0x890, &enemy);
    put(data, 0x6E0, 1u);
    put(data, 0x8A8, 0x13Cu);
    const auto* context = data.data();
    put(action, 0x78, 0u); // Counter from a branch without the ordinary strike attribute.
    noticeStrike(&context, &action);
    frame();
    check(inputs == 1 && lastInput == meleeBlock, "counter triggers early tap without device poll");
    attacking = true;
    frame();
    check(inputs == 1, "release instead of holding guard");
    frame();
    check(inputs == 2 && lastInput == meleeBlock, "fresh edge");
    grappling = true;
    hasTarget = camera = false;
    frame();
    check(inputs == 3 && lastInput == grappleAttack, "attack without control during offensive grab");
    check(!activePlayer(true) && activePlayer(false) == &player, "grapple without camera or lock");
    frame();
    check(inputs == 3 && holds == 2 && holdAttacks == 2, "release X but maintain grip");
    release = true;
    frame();
    check(inputs == 3 && holds == 2 && holdAttacks == 2 && !assist.holding, "deliberate release");
    release = false;
    grappling = false;
    grabbed = true;
    frame();
    check(inputs == 4 && lastInput == grappleAttack && holds == 2 && holdAttacks == 2, "struggle when grabbed");
    driving = true;
    frame();
    check(!activePlayer(false), "vehicle clears assist");
    driving = grabbed = false;
    hasTarget = camera = armed = true;
    frame();
    check(!activePlayer(true) && !combat.actor, "no defense while armed");
    armed = false;
    frame(false);
    check(!activePlayer(false) && assist.pressed == Key::none && assist.previous == Key::none, "menu clears input");
    frame();
    setEnabled(false, 0);
    frame();
    check(inputs == 5 && !activePlayer(false) && !combat.actor, "toggle clears all assistance");
    shvi::api() = nullptr;
}

// Optional local compatibility test. Only install the hooks into a private
// copy of this build's text section. No title entry point or game code runs.
void testBindings(const wchar_t* path) {
    std::ifstream file(path, std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    IMAGE_SECTION_HEADER code{};
    file.read(reinterpret_cast<char*>(&dos), sizeof(dos));
    check(file && dos.e_magic == IMAGE_DOS_SIGNATURE, "DOS header");
    file.seekg(dos.e_lfanew);
    file.read(reinterpret_cast<char*>(&nt), sizeof(nt));
    file.read(reinterpret_cast<char*>(&code), sizeof(code));
    check(file && nt.Signature == IMAGE_NT_SIGNATURE && nt.FileHeader.TimeDateStamp == 1794606036u &&
          code.VirtualAddress == 0x1000 && code.SizeOfRawData == 0x5f3fa00, "expected local title build");
    const auto bytes = code.VirtualAddress + code.SizeOfRawData;
    auto* copy = static_cast<std::byte*>(VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    check(copy, "allocate private image");
    file.seekg(code.PointerToRawData);
    file.read(reinterpret_cast<char*>(copy + code.VirtualAddress), code.SizeOfRawData);
    check(file.good(), "read text section");
    shvi_api api{};
    api.size = sizeof(api);
    api.log = [](const char* text) { std::puts(text); };
    api.entity_ptr = [](const shvi_entity_ref*) -> void* { return nullptr; };
    shvi::api() = &api;
    const auto image = reinterpret_cast<std::uintptr_t>(copy);
    copy[struggleRva] ^= std::byte{1};
    check(!setEnabled(true, image).enabled && !boundImage, "mismatch rejects whole binding");
    copy[struggleRva] ^= std::byte{1};
    for (auto offset : {collectRva, startRva, findActionRva, assignActionRva, std::uintptr_t{0x46459D4}}) {
        copy[offset] ^= std::byte{1};
        check(!setEnabled(true, image).enabled && !boundImage, "reject changed pair layout before installation");
        copy[offset] ^= std::byte{1};
    }
    DWORD previous{};
    check(VirtualProtect(copy, bytes, PAGE_EXECUTE_READ, &previous), "protect private test image");
    const auto before = std::array{field<std::uint64_t>(copy, selectorRva), field<std::uint64_t>(copy, phaseRva),
                                   field<std::uint64_t>(copy, buttonRva), field<std::uint64_t>(copy, updateRva),
                                   field<std::uint64_t>(copy, struggleRva), field<std::uint64_t>(copy, collectRva),
                                   field<std::uint64_t>(copy, startRva)};
    check(setEnabled(true, image).enabled, "bind all hooks");
    for (auto* target : hookTargets) check(field<std::uint8_t>(target, 0) == 0xE9, "detour installed");
    check(!setEnabled(false, image).enabled && setEnabled(true, image).enabled, "repeat toggle");
    shutdown();
    for (std::size_t i = 0; i < hookTargets.size(); ++i) {
        check(field<std::uint64_t>(hookTargets[i], 0) == before[i], "restore original prologue");
        check(MH_RemoveHook(hookTargets[i]) == MH_OK, "release test hook");
    }
    VirtualFree(copy, 0, MEM_RELEASE);
    shvi::api() = nullptr;
}
}

int wmain(int argc, wchar_t** argv) {
    testInputs();
    testGrapple();
    testPairs();
    testTick();
    if (argc == 2) testBindings(argv[1]);
    std::puts("Melee checks passed");
}
