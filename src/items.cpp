// ---- giving ---------------------------------------------------------------------------------------------------------
// Worker fiber. The game's own purchase transaction, without a price (wallet::addItems, from ReSerendipity's #223 as
// Gamen0ut's #236 uses it for the consumables in the same pockets slot): a transaction, one change per item in the slot
// the game finds for it, one commit. Read in game_scarlett_master.exe 1.0.2.1 (research/items/CATALOG.md):
// VI_GIVE_ITEM_TO_PED_ASYNC only reaches the weapon inventory (its submit, 0x2EE4C60, is the weapon inventory's), so anything else is
// accepted (status 5) and dropped; it stays as the last try (weapon parts, tools). The result is the game's own quantity.
const char* addItemsResult(int r) {
    switch (r) {
        case 0: return "committed";
        case 1: return "inventory not ready";
        case 2: return "no transaction";
        case 3: return "nothing to commit (no slot for it)";
        case 4: return "fault";
        case -1: return "not usable on this build";
        case -2: return "no inventory query";
        case -3: return "not in this build";
        default: return "?";
    }
}
int anywhere(int invId, const uint64_t root[2], uint32_t h, inv::Found* where = nullptr) {
    inv::Found f;
    int n = 0;
    inv::findUnder(invId, root, h, &f, 0, &n);
    if (where) *where = f;
    return n;
}
std::string giveNow(uint32_t h, int amount, bool mark) {
    const Ped p = game::me();
    // -1 is "no inventory"; a story character's id can be any other value, negative ones too (Jason's is 0xC0000003).
    const int invId = wardrobe::inventoryOf(p);
    if (invId == -1) return i18n::tr("Only Jason and Lucia keep items: be one of them (Model Changer > Restore Original Character)");
    const CatItem* it = findItem(h);
    const std::string nm = it ? shownName(*it) : util::fmt("0x%08X", h);
    amount = std::max(1, amount);
    uint64_t root[2] = {};
    const bool haveRoot = inv::rootOf(invId, root);
    // How many there are: the game's quantity, else the records.
    auto howMany = [&]() { const int q = quantity(invId, h); return q >= 0 ? q : haveRoot ? anywhere(invId, root, h) : 0; };
    const int had = howMany();
    const int foundBefore = collFound(h);
    int now = had;
    const char* how = nullptr;
    std::string why;
    bool anyTaken = false;
    auto waitFor = [&]() {
        for (int frame = 0; frame < 45; frame += 5) {
            now = howMany();
            if (now > had) return true;
            for (int w = 0; w < 5; ++w) WAIT(0);
        }
        return false;
    };
    // The purchase transaction: `amount` changes of one each, in one commit.
    std::vector<uint32_t> batch(size_t(std::min(amount, 25)), h);
    int kept = 0, refused = 0;
    const int r = wallet::addItems(p, batch.data(), int(batch.size()), &kept, &refused);
    util::log("items: add %08X x%d through the game's transaction: %s (%d in, %d without a slot)", h, amount,
              addItemsResult(r), kept, refused);
    if (r == 0) {
        anyTaken = true;
        if (waitFor()) how = "transaction";
    } else if (r == -3 && simGive) {  // the simulator: no game to call
        anyTaken = simGive(h, amount, &why);
        if (anyTaken && waitFor()) how = "transaction";
    } else if (r != -3 && r != -1) {
        why = addItemsResult(r);
    }
    if (!how && !(r == -3 && simGive)) {  // the weapon inventory's give: weapon parts and tools land through it
        const uint64_t none[2] = {0, 0};
        const bool taken = vspawn::giveQuantity(p, none, h, amount, 1, &why);
        util::log("items: give %08X x%d (weapon inventory): %s", h, amount, taken ? "taken" : why.c_str());
        anyTaken = anyTaken || taken;
        if (taken && waitFor()) how = "weapon inventory";
    }
    refreshHave(true);
    const int foundAfter = collFound(h);
    inv::Found at;
    if (haveRoot && now > had) anywhere(invId, root, h, &at);
    util::log("items: give %08X x%d: have %d -> %d%s; collection %08X found %d -> %d; under %08X in slot %08X", h, amount, had,
              now, how ? util::fmt(" (landed: %s)", how).c_str() : " (landed nowhere)", collCategory(h), foundBefore, foundAfter,
              at.parentItem, at.slot);
    if (!anyTaken)
        return util::fmt(i18n::tr("The game didn't take %s (%s)").c_str(), nm.c_str(), why.empty() ? "?" : why.c_str());
    std::string msg;
    if (now > had) msg = util::fmt(i18n::tr("%s: in your inventory").c_str(), nm.c_str());
    else if (foundAfter > foundBefore) return util::fmt(i18n::tr("%s: the game counted it as found in its collection (it keeps no item for it)").c_str(), nm.c_str());
    else return util::fmt(i18n::tr("%s: the game took it but it isn't in your inventory (the log says more)").c_str(), nm.c_str());
    if (mark && collCategory(h)) {
        if (markFound(h)) msg += i18n::tr(", and found in the game's collection");
        else msg += i18n::tr(" (the game's collection didn't count it)");
    }
    return msg;
}
void giveJob(uint32_t h, std::string nm) {
    const int amount = g_amount;
    const bool mark = g_markFound;
    jobs::post(util::fmt("Giving %s", nm.c_str()).c_str(), [h, amount, mark] {
        util::notify("%s", giveNow(h, amount, mark).c_str());
        ui::refresh();  // Have, and Missing Only's rows
    });
}
