// The player's wallet. Money is an inventory item (type hash below) held in a per-currency
// container on the ped. Its int64 quantity is the balance. Item layout: +0x18 quantity,
// +0x38 -> item definition whose +0x08 is the type hash.
#include "game.h"

#include <algorithm>
#include <mutex>

namespace game {
namespace {

constexpr uint32_t money_item_hash = 0x7C407083;
constexpr uint32_t cash_currency_hash = 0x96F2DE61;
constexpr uint32_t checking_account_hash = 0x33D93B8C;
constexpr uint32_t bank_slot_hash = 0xC83AE766;
constexpr uint32_t bank_box_slot_hash = 0x58DD14DA;
constexpr uintptr_t item_children_offset = 0x08;
constexpr uintptr_t item_child_count_offset = 0x10;
constexpr uintptr_t item_quantity_offset = 0x18;
constexpr uintptr_t item_parent_offset = 0x30;
constexpr uintptr_t item_definition_offset = 0x38;
constexpr uintptr_t item_variant_offset = 0x40;
constexpr uintptr_t definition_hash_offset = 0x08;

// Title functions (RVAs). All but the HUD update are read-only queries.
constexpr uintptr_t local_bank_rva = 0x00B7C910;            // int64 () - two account currencies
constexpr uintptr_t local_stash_rva = 0x00B7C990;           // int64 () - what the HUD calls the bank
constexpr uintptr_t local_cash_rva = 0x00B7C9E0;            // int64 ()
constexpr uintptr_t local_total_rva = 0x00B7CA30;           // int64 ()
constexpr uintptr_t inventory_ready_rva = 0x00129270;       // uint32 (uint32 ped[+0x0C], uint64 ped[+0x10])
constexpr uintptr_t currency_definition_rva = 0x03338D40;   // void* (uint32 currency hash)
constexpr uintptr_t inventory_for_each_rva = 0x02EB7360;    // void (ped, currency definition, callback*)
constexpr uintptr_t item_lookup_rva = 0x02EB6CA0;           // item* (item**, uint16 count, uint32 type, uint32 variant)
constexpr uintptr_t callback_copy16_rva = 0x008D04C0;       // inplace-callback copy (16-byte payload)
constexpr uintptr_t callback_noop_rva = 0x00004380;         // inplace-callback destroy (ret)
// Posts the HUD's "wallet updated" message (lock-free pool + MPSC queue). The title's own
// wallet-changed handler (00B7C840) calls it with the four local balances above.
constexpr uintptr_t wallet_hud_update_rva = 0x00B7CA60;     // void (int64 total, cash, stash, bank)

constexpr std::array<code_signature, 11> signatures = {{
    {wallet_hud_update_rva, {0x48, 0x83, 0xEC, 0x48, 0x48, 0x8D, 0x44, 0x24, 0x40, 0x4C, 0x8D, 0x5C}},
    {local_bank_rva, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x1D, 0xA5, 0xFD, 0x09, 0x48}},
    {local_stash_rva, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x9D, 0xA4, 0xFD, 0x09, 0x48}},
    {local_cash_rva, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x4D, 0xA4, 0xFD, 0x09, 0x48}},
    {local_total_rva, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0xFD, 0xA3, 0xFD, 0x09, 0x48}},
    {inventory_ready_rva, {0x48, 0x89, 0xD0, 0x48, 0x85, 0xD2, 0x74, 0x0A, 0x89, 0xCA, 0x48, 0x89}},
    {currency_definition_rva, {0x56, 0x48, 0x8B, 0x05, 0x58, 0xE8, 0x87, 0x07, 0x48, 0x85, 0xC0, 0x74}},
    {inventory_for_each_rva, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xF8, 0x00, 0x00, 0x00}},
    {item_lookup_rva, {0x56, 0x57, 0x66, 0x85, 0xD2, 0x74, 0x6D, 0x0F, 0xB7, 0xD2, 0xC1, 0xE2}},
    {callback_copy16_rva, {0x48, 0x85, 0xC9, 0x74, 0x08, 0xC5, 0xF8, 0x10, 0x02, 0xC5, 0xF8, 0x11}},
    {callback_noop_rva, {0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
}};

using balance_fn = int64_t(__fastcall*)();
using inventory_ready_fn = uint32_t(__fastcall*)(uint32_t id, uint64_t storage);
using currency_definition_fn = void*(__fastcall*)(uint32_t currency_hash);
using inventory_for_each_fn = void(__fastcall*)(uintptr_t owner, void* currency_definition, void* callback);
using item_lookup_fn = uintptr_t(__fastcall*)(uintptr_t items, uint16_t count, uint32_t type_hash, uint32_t variant);
using wallet_hud_update_fn = void(__fastcall*)(int64_t total, int64_t cash, int64_t stash, int64_t bank);

// The title's inplace callback object: a 0x50-byte buffer whose payload starts at the first
// 16-byte boundary, followed by invoke/copy/destroy pointers. invoke(payload, element, variant)
// returns nonzero to continue iterating.
#pragma warning(push)
#pragma warning(disable : 4324) // padded to its 16-byte alignment on purpose
struct alignas(16) game_callback {
    void* payload[10];
    void* invoke;
    void* copy;
    void* destroy;
};
#pragma warning(pop)
static_assert(offsetof(game_callback, invoke) == 0x50);
static_assert(offsetof(game_callback, destroy) == 0x60);

struct money_scan {
    item_lookup_fn lookup;
    uint32_t count;
    std::array<uintptr_t, 8> items;
};

constexpr int64_t max_cash = 20000;
// Checking's boxes in spending order. These are item and child-slot IDs, not balance limits.
struct BankBox { uint32_t type; uint32_t cash_slot; };
constexpr std::array<BankBox, 4> checking_boxes{{
    {0x26457C8E, 0x006854CF},
    {0x33894998, 0x81CC2559},
    {0x00FC0216, 0x9E5F7B71},
    {0xDB44180C, 0x33AFF5CF},
}};
constexpr uintptr_t inventory_lock_rva = 0x0AAD44E0;
constexpr uintptr_t inventory_manager_rva = 0x0A922BD8;
constexpr uintptr_t inventory_enter_rva = 0x4B40;
constexpr uintptr_t inventory_leave_rva = 0x4D9DAB0;
constexpr uintptr_t inventory_for_id_rva = 0xB44D50;
constexpr uintptr_t inventory_find_item_rva = 0xD302C0;
constexpr uintptr_t item_slot_capacity_rva = 0x1729700;
constexpr std::array<code_signature, 8> bank_signatures{{
    {0x3EA8150, {0x48,0x83,0xEC,0x38,0x48,0x8B,0x01,0x48,0x8B,0x49,0x08,0x48}},
    {0x3EA8189, {0x48,0x8B,0x10,0x48,0x89,0xC1,0x48,0x83,0xC4,0x38,0x48,0xFF}},
    {0x3E8A20F, {0x48,0x8D,0x3D,0xCA,0xA2,0xC4,0x06,0x48,0x89,0xF9,0xE8,0x22}},
    {inventory_enter_rva, {0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x28}},
    {inventory_leave_rva, {0x48,0x8B,0x01,0xFF,0x49,0x10,0x75,0x2A,0x49,0xB8,0x00,0x00}},
    {inventory_for_id_rva, {0x56,0x57,0x53,0x48,0x83,0xEC,0x20,0x48,0x8D,0xB1,0x00,0x78}},
    {inventory_find_item_rva, {0x48,0x83,0xEC,0x38,0x89,0xD0,0x48,0x89,0xCA,0x48,0x8B,0x49}},
    {item_slot_capacity_rva, {0x56,0x57,0x48,0x83,0xEC,0x28,0x89,0xCF,0x48,0x8B,0x0D,0x91}},
}};
using inventory_lock_fn = void(__fastcall*)(uintptr_t);
using inventory_id_fn = int(__fastcall*)(uintptr_t);
using inventory_for_id_fn = uintptr_t(__fastcall*)(uintptr_t, int);
struct Guid { uint64_t low, high; };
using inventory_find_item_fn = uintptr_t(__fastcall*)(uintptr_t, uint32_t, const Guid*, uint32_t);
using item_slot_capacity_fn = int(__fastcall*)(uint32_t, uint32_t, uint32_t);
constexpr uintptr_t polygon_rva = 0x0070DE00;
constexpr uintptr_t polygon_bad_read_rva = 0x0070DEBE;
constexpr std::array<code_signature,3> polygon_signatures{{
    {polygon_rva,{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53}},
    {0x0070DC97,{0xE8,0x64,0x01,0x00,0x00,0x48,0xC7,0x87,0xF0,0x04,0x00,0x00}},
    {polygon_bad_read_rva,{0xC4,0x81,0x7A,0x10,0x1C,0x81,0xC4,0x81,0x72,0x5C,0x54,0x81}},
}};
using polygon_fn = void(__fastcall*)(uintptr_t);
polygon_fn original_polygon{};
std::atomic_bool polygon_guard_ready{}, polygon_reported{}, bank_inventory_bound{}, bank_disabled{};

enum class BankOperation { Read, Add, Set, Maximum };
struct BankRequest { uintptr_t ped{}; int64_t amount{}; BankOperation operation{}; };
struct BankResult { victory_game_result result{VICTORY_GAME_IDLE}; int64_t before{}, after{}; };
struct BankView {
    uintptr_t ped{};
    victory_game_result result{VICTORY_GAME_PENDING};
    victory_buckme_account account{};
};
std::mutex bank_mutex;
BankRequest pending_bank{};
BankResult bank_result{};
BankView bank_view{};
uintptr_t bank_read_ped{};

// The original caller discards the completed path after this call. Reject only the
// incomplete polygon, before it reaches the float read that faulted in all three reports.
bool missing_first_vertex(uintptr_t polygon) {
    __try {
        if (!polygon || *reinterpret_cast<const uint64_t*>(polygon + 0x4F0) < 3) return false;
        const auto paths = *reinterpret_cast<const uintptr_t* const* const*>(polygon + 0x508);
        const auto vertices = *reinterpret_cast<const uintptr_t* const*>(polygon + 0x338);
        if (!paths || !paths[0] || !paths[0][0] || !vertices) return true;
        const uint32_t id = *reinterpret_cast<const uint32_t*>(paths[0][0]);
        return !vertices[(id & 0x0FFFFFF0u) >> 4];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int polygon_fault(EXCEPTION_POINTERS* info) {
    const auto* fault = info->ExceptionRecord;
    return fault->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && fault->NumberParameters == 2 &&
           reinterpret_cast<uintptr_t>(fault->ExceptionAddress) == image_base + polygon_bad_read_rva &&
           fault->ExceptionInformation[0] == 0 && fault->ExceptionInformation[1] <= 15u * 20u
        ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}

void __fastcall guarded_polygon(uintptr_t polygon) {
    if (!missing_first_vertex(polygon)) {
        __try {
            original_polygon(polygon);
            return;
        } __except (polygon_fault(GetExceptionInformation())) {}
    }
    if (!polygon_reported.exchange(true)) warn("BuckMe display: discarded a polygon with an absent vertex page");
}

bool plausible_balance(int64_t value) {
    return value >= 0 && value <= 1000000000000LL;
}

// Guarded calls into title code. Functions using __try hold no C++ objects.
bool guarded_balance(uintptr_t rva, int64_t* out) {
    __try {
        *out = title_function<balance_fn>(rva)();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool guarded_wallet_hud_update(int64_t total, int64_t cash, int64_t stash, int64_t bank) {
    __try {
        title_function<wallet_hud_update_fn>(wallet_hud_update_rva)(total, cash, stash, bank);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t __fastcall collect_money_item(void* payload, uintptr_t element, uint32_t variant) {
    auto* scan = *static_cast<money_scan**>(payload);
    const uintptr_t list = *reinterpret_cast<const uintptr_t*>(element + 0x08);
    const uint16_t count = *reinterpret_cast<const uint16_t*>(element + 0x10);
    const uintptr_t item = scan->lookup(list, count, money_item_hash, variant);
    if (item && scan->count < scan->items.size()) {
        scan->items[scan->count++] = item;
    }
    return 1;
}

// Mirrors the title's balance getter (RVA 00B1EF00) but collects the item pointers it would sum.
// Returns 0 on success, 1 if the inventory is not ready, 2 if the currency is unknown, 3 on fault.
int guarded_collect_money(uintptr_t ped, uint32_t currency, money_scan* scan) {
    __try {
        const uint32_t id = *reinterpret_cast<const uint32_t*>(ped + 0x0C);
        const uint64_t storage = *reinterpret_cast<const uint64_t*>(ped + 0x10);
        if (!title_function<inventory_ready_fn>(inventory_ready_rva)(id, storage)) {
            return 1;
        }
        void* definition = title_function<currency_definition_fn>(currency_definition_rva)(currency);
        if (!definition) {
            return 2;
        }
        game_callback callback{};
        callback.payload[0] = scan;
        callback.invoke = reinterpret_cast<void*>(&collect_money_item);
        callback.copy = reinterpret_cast<void*>(image_base + callback_copy16_rva);
        callback.destroy = reinterpret_cast<void*>(image_base + callback_noop_rva);
        title_function<inventory_for_each_fn>(inventory_for_each_rva)(ped, definition, &callback);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 3;
    }
}

// A fault in the title's wallet code locks the feature for the rest of the session.
victory_game_result wallet_faulted(const char* where) {
    set_available(VICTORY_GAME_FEATURE_WALLET, false);
    warn("wallet disabled: %s faulted", where);
    return VICTORY_GAME_FAULT;
}

bool replace_quantity(uintptr_t item, int64_t expected, int64_t replacement) {
    __try {
        auto* quantity = reinterpret_cast<volatile LONG64*>(item + item_quantity_offset);
        return InterlockedCompareExchange64(quantity, replacement, expected) == expected;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template <typename T>
T inventory_field(uintptr_t item, uintptr_t offset) {
    return *reinterpret_cast<const T*>(item + offset);
}

bool is_item(uintptr_t item, uint32_t type, uint32_t slot) {
    if (!item || inventory_field<uint32_t>(item, item_variant_offset) != slot) return false;
    const auto definition = inventory_field<uintptr_t>(item, item_definition_offset);
    return definition && inventory_field<uint32_t>(definition, definition_hash_offset) == type;
}

uintptr_t first_child(uintptr_t parent, uint32_t type, uint32_t slot) {
    const auto children = inventory_field<const uintptr_t*>(parent, item_children_offset);
    const auto count = inventory_field<uint16_t>(parent, item_child_count_offset);
    for (uint16_t i = 0; i < count; ++i) {
        const auto item = children[i];
        if (is_item(item, type, slot) && inventory_field<uintptr_t>(item, item_parent_offset) == parent) return item;
    }
    return 0;
}

struct BankSlot { uintptr_t item{}; int64_t capacity{}, current{}, desired{}; };

// Calls the same inventory lookup and item-slot capacity used by the BuckMe scripts.
// Keep the inventory lock while discovering, updating and checking the currency rows.
BankResult apply_locked_buckme(const BankRequest& request, victory_buckme_account* account) {
    const auto ped_vtable = inventory_field<const inventory_id_fn*>(request.ped, 0);
    const auto id = ped_vtable[1](request.ped);
    const auto manager = inventory_field<uintptr_t>(image_base, inventory_manager_rva);
    if (id == -1 || !manager) return {VICTORY_GAME_NOT_READY};
    const auto inventory = title_function<inventory_for_id_fn>(inventory_for_id_rva)(manager, id);
    if (!inventory) return {VICTORY_GAME_NOT_READY};
    const Guid root{};
    const auto checking = title_function<inventory_find_item_fn>(inventory_find_item_rva)(
        inventory, checking_account_hash, &root, bank_slot_hash);
    if (!is_item(checking, checking_account_hash, bank_slot_hash)) return {VICTORY_GAME_NOT_READY};

    std::array<BankSlot, checking_boxes.size()> slots{};
    victory_buckme_account snapshot{};
    for (size_t i = 0; i < checking_boxes.size(); ++i) {
        const auto& box = checking_boxes[i];
        const auto container = first_child(checking, box.type, bank_box_slot_hash);
        if (!container) continue;
        auto& slot = slots[i];
        slot.capacity = title_function<item_slot_capacity_fn>(item_slot_capacity_rva)(money_item_hash, box.cash_slot, 0);
        if (slot.capacity <= 0) return {VICTORY_GAME_NOT_READY};
        snapshot.limit += slot.capacity;
        slot.item = first_child(container, money_item_hash, box.cash_slot);
        if (!slot.item) continue;
        slot.current = inventory_field<int64_t>(slot.item, item_quantity_offset);
        if (!plausible_balance(slot.current)) return {VICTORY_GAME_FAILED};
        snapshot.balance += slot.current;
        snapshot.writable_limit += slot.capacity;
    }
    if (!snapshot.limit) return {VICTORY_GAME_NOT_READY};
    *account = snapshot;
    const auto before = snapshot.balance;
    if (request.operation == BankOperation::Read) return {VICTORY_GAME_OK, before, before};

    int64_t target = snapshot.limit;
    if (request.operation == BankOperation::Set) target = (std::min)(request.amount, snapshot.limit);
    if (request.operation == BankOperation::Add && before < snapshot.limit) {
        target = before + (std::min)(request.amount, snapshot.limit - before);
    }
    if (target > snapshot.writable_limit) return {VICTORY_GAME_NO_CASH_ITEM, before, before};
    int64_t remaining = target;
    for (auto& slot : slots) {
        if (!slot.item) continue;
        slot.desired = (std::min)(remaining, slot.capacity);
        remaining -= slot.desired;
    }
    size_t applied = 0;
    for (; applied < slots.size(); ++applied) {
        const auto& slot = slots[applied];
        if (slot.item && slot.current != slot.desired && !replace_quantity(slot.item, slot.current, slot.desired)) break;
    }
    bool confirmed = applied == slots.size();
    if (confirmed) {
        for (const auto& slot : slots) {
            int64_t quantity{};
            if (slot.item && (!read(slot.item + item_quantity_offset, &quantity) || quantity != slot.desired)) {
                confirmed = false;
                break;
            }
        }
    }
    if (!confirmed) {
        bool reverted = true;
        while (applied) {
            const auto& slot = slots[--applied];
            if (slot.item && slot.current != slot.desired && !replace_quantity(slot.item, slot.desired, slot.current)) reverted = false;
        }
        if (!reverted) {
            *account = {};
            return {VICTORY_GAME_FAULT, before, before};
        }
        return {VICTORY_GAME_FAILED, before, before};
    }
    account->balance = target;
    return {VICTORY_GAME_OK, before, target};
}

BankResult guarded_buckme(const BankRequest& request, victory_buckme_account* account) {
    if (local_player_ped() != request.ped) return {VICTORY_GAME_NO_PLAYER};
    __try {
        const auto lock_address = image_base + inventory_lock_rva;
        title_function<inventory_lock_fn>(inventory_enter_rva)(lock_address);
        __try {
            return apply_locked_buckme(request, account);
        } __finally {
            title_function<inventory_lock_fn>(inventory_leave_rva)(lock_address);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {VICTORY_GAME_FAULT};
    }
}

victory_game_result queue_buckme(int64_t amount, BankOperation operation) {
    if (!is_available(VICTORY_GAME_FEATURE_WALLET) || !bank_inventory_bound || !polygon_guard_ready ||
        bank_disabled || !ensure_title_tick()) return VICTORY_GAME_UNAVAILABLE;
    const auto ped = local_player_ped();
    if (!ped) return VICTORY_GAME_NO_PLAYER;
    std::scoped_lock lock(bank_mutex);
    if (bank_result.result == VICTORY_GAME_PENDING) return VICTORY_GAME_PENDING;
    pending_bank = {ped, amount, operation};
    bank_result = {VICTORY_GAME_PENDING};
    return VICTORY_GAME_PENDING;
}

} // namespace

void bind_buckme_display_guard() {
    uintptr_t mismatch{};
    bank_inventory_bound = signatures_match(bank_signatures, &mismatch);
    if (!bank_inventory_bound) {
        warn("BuckMe inventory unavailable (signature %08llX)", static_cast<unsigned long long>(mismatch));
    }
    if (!signatures_match(polygon_signatures, &mismatch) ||
        !hook(polygon_rva, reinterpret_cast<void*>(&guarded_polygon), reinterpret_cast<void**>(&original_polygon))) {
        warn("BuckMe display guard unavailable (signature %08llX)", static_cast<unsigned long long>(mismatch));
        return;
    }
    polygon_guard_ready = true;
    log("BuckMe display guard bound");
}

victory_game_result VICTORY_MOD_CALL api_add_buckme(int64_t amount, int to_maximum) {
    if (!to_maximum && amount <= 0) return VICTORY_GAME_INVALID_ARGUMENT;
    return queue_buckme(amount, to_maximum ? BankOperation::Maximum : BankOperation::Add);
}

victory_game_result VICTORY_MOD_CALL api_set_buckme(int64_t amount) {
    if (amount < 0) return VICTORY_GAME_INVALID_ARGUMENT;
    return queue_buckme(amount, BankOperation::Set);
}

victory_game_result VICTORY_MOD_CALL api_buckme_account(victory_buckme_account* out) {
    if (!out) return VICTORY_GAME_INVALID_ARGUMENT;
    *out = {};
    if (!is_available(VICTORY_GAME_FEATURE_WALLET) || !bank_inventory_bound || bank_disabled ||
        !ensure_title_tick()) return VICTORY_GAME_UNAVAILABLE;
    const auto ped = local_player_ped();
    if (!ped) return VICTORY_GAME_NO_PLAYER;
    std::scoped_lock lock(bank_mutex);
    bank_read_ped = ped;
    if (bank_view.ped != ped) return VICTORY_GAME_PENDING;
    *out = bank_view.account;
    return bank_view.result;
}

victory_game_result VICTORY_MOD_CALL api_buckme_result(int64_t* before, int64_t* after) {
    std::scoped_lock lock(bank_mutex);
    if (before) *before = bank_result.before;
    if (after) *after = bank_result.after;
    return bank_result.result;
}

void wallet_title_tick() {
    BankRequest request{};
    {
        std::scoped_lock lock(bank_mutex);
        std::swap(request, pending_bank);
        if (!request.ped) request.ped = bank_read_ped;
        bank_read_ped = 0;
    }
    if (!request.ped) return;
    victory_buckme_account account{};
    const auto result = guarded_buckme(request, &account);
    if (result.result == VICTORY_GAME_FAULT) {
        bank_disabled = true;
        warn("BuckMe disabled: the inventory transaction or its rollback failed");
    }
    if (request.operation != BankOperation::Read && result.result == VICTORY_GAME_OK) {
        log("BuckMe checking: %lld -> %lld (current tier limit %lld)", result.before, result.after, account.limit);
    }
    std::scoped_lock lock(bank_mutex);
    bank_view = {request.ped, account.limit ? VICTORY_GAME_OK : result.result, account};
    if (request.operation != BankOperation::Read) bank_result = result;
}

bool bind_wallet() {
    uintptr_t mismatch = 0;
    if (!signatures_match(signatures, &mismatch)) {
        warn("wallet locked: code does not match at RVA %08llX", static_cast<unsigned long long>(mismatch));
        return false;
    }
    log("wallet bound");
    return true;
}

victory_game_result VICTORY_MOD_CALL api_wallet(victory_wallet* out) {
    if (!out) {
        return VICTORY_GAME_INVALID_ARGUMENT;
    }
    if (!is_available(VICTORY_GAME_FEATURE_WALLET)) {
        return VICTORY_GAME_UNAVAILABLE;
    }
    if (!local_player_ped()) {
        return VICTORY_GAME_NO_PLAYER;
    }
    int64_t cash = 0;
    int64_t bank = 0;
    int64_t stash = 0;
    int64_t total = 0;
    if (!guarded_balance(local_cash_rva, &cash) || !guarded_balance(local_bank_rva, &bank) ||
        !guarded_balance(local_stash_rva, &stash) || !guarded_balance(local_total_rva, &total)) {
        return wallet_faulted("reading the balances");
    }
    out->cash = cash;
    out->bank = stash;
    // The title's total is cash + stash + every account currency; derive the account part from it.
    out->accounts = (std::max)(bank, total - cash - stash);
    return VICTORY_GAME_OK;
}

victory_game_result VICTORY_MOD_CALL api_add_cash(int64_t amount, int64_t* before_out, int64_t* after_out) {
    if (amount <= 0) {
        return VICTORY_GAME_INVALID_ARGUMENT;
    }
    if (!is_available(VICTORY_GAME_FEATURE_WALLET)) {
        return VICTORY_GAME_UNAVAILABLE;
    }
    const uintptr_t ped = local_player_ped();
    if (!ped) {
        return VICTORY_GAME_NO_PLAYER;
    }

    money_scan scan{};
    scan.lookup = title_function<item_lookup_fn>(item_lookup_rva);
    const int result = guarded_collect_money(ped, cash_currency_hash, &scan);
    if (result == 3) {
        return wallet_faulted("the cash item scan");
    }
    if (result != 0) {
        return VICTORY_GAME_NOT_READY; // inventory or cash currency not registered yet
    }
    if (scan.count == 0) {
        return VICTORY_GAME_NO_CASH_ITEM;
    }

    const uintptr_t item = scan.items[0];
    uintptr_t definition = 0;
    uint32_t type_hash = 0;
    int64_t before = 0;
    if (!read(item + item_definition_offset, &definition) || !definition ||
        !read(definition + definition_hash_offset, &type_hash) || type_hash != money_item_hash ||
        !read(item + item_quantity_offset, &before) || !plausible_balance(before)) {
        warn("add cash blocked: cash item failed validation (type %08X)", type_hash);
        return VICTORY_GAME_FAILED;
    }

    int64_t cash_before{};
    if (!guarded_balance(local_cash_rva, &cash_before) || !plausible_balance(cash_before) || cash_before < before) {
        return VICTORY_GAME_FAILED;
    }
    if (before_out) {
        *before_out = cash_before;
    }
    if (after_out) *after_out = cash_before;
    if (cash_before >= max_cash) {
        return VICTORY_GAME_AT_LIMIT;
    }
    const int64_t increase = (std::min)(amount, max_cash - cash_before);
    const int64_t target = cash_before + increase;
    const int64_t after = before + increase;
    if (!replace_quantity(item, before, after)) {
        return VICTORY_GAME_FAILED;
    }

    // Re-read every balance through the title, then post the HUD update exactly as the title's
    // wallet-changed handler (00B7C840) does. The HUD counter itself only redraws on a real
    // transaction.
    int64_t game_cash = -1;
    int64_t game_bank = 0;
    int64_t game_stash = 0;
    int64_t game_total = 0;
    bool hud_posted = false;
    if (guarded_balance(local_cash_rva, &game_cash) && guarded_balance(local_bank_rva, &game_bank) &&
        guarded_balance(local_stash_rva, &game_stash) && guarded_balance(local_total_rva, &game_total)) {
        hud_posted = guarded_wallet_hud_update(game_total, game_cash, game_stash, game_bank);
    }
    log("add cash: %u cash item(s), quantity %lld -> %lld, title cash=%lld bank=%lld stash=%lld total=%lld, HUD update %s",
        scan.count, static_cast<long long>(before), static_cast<long long>(after), static_cast<long long>(game_cash),
        static_cast<long long>(game_bank), static_cast<long long>(game_stash), static_cast<long long>(game_total),
        hud_posted ? "posted" : "FAILED");
    if (after_out && game_cash >= 0) *after_out = game_cash;
    if (game_cash != target) {
        warn("add cash: expected total %lld, read %lld", static_cast<long long>(target), static_cast<long long>(game_cash));
        return VICTORY_GAME_FAILED;
    }
    return VICTORY_GAME_OK;
}

} // namespace game
