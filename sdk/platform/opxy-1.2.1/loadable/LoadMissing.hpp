/// @file
/// @brief Machines a project names that have no slot at this start: one that is off, was removed or
/// was never installed here. Each gets a slot behind the start's, on the GUI role alone.
#pragma once

#include "../runtime/Barrier.hpp"
#include "LoadActivate.hpp"
#include "LoadFollow.hpp"
#include "LoadGui.hpp"
#include "LoadPlan.hpp"
#include "LoadRows.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// Such a slot is one that was off at the start in every way: the same silent factory, stand-in
// player and page with its ID and why it isn't here, and a companion row, so a save lists the
// machine under its ID with what the project keeps for it. The audio role never hears of it: a
// number past its slots is silent there (startRecords).
// It keeps the slot until all of its pool's are taken. Then the one no project has named for longest
// is another machine's from there on. That is never one that anything still names: without another
// the machine gets none, and the load says that something was left out.

// BEGIN missing
/// The characters of a text.
/// @param text The text.
/// @return How many there are.
u32 textLength(const char* text)
{
    u32 n = 0;
    while (text[n]) {
        ++n;
    }
    return n;
}
/// Why a machine has no slot.
/// @param id Its ID. A mod the start left out is no longer listed as that: the status file has its
/// slot from here on.
/// @return The start's reason when it left it out (startSlots), 22 when its file is here but not
/// enabled, 1 without a file.
u32 whyMissing(const char* id)
{
    for (u32 i = 0; i < left_count; ++i) {
        if (!contract::compare(left_out[i], id)) {
            const u32 reason = left_reason[i];
            contract::copyId(left_out[i], left_out[--left_count]);
            left_reason[i] = left_reason[left_count];
            return reason;
        }
    }
    // No file has a longer name, and its path would be another's.
    return textLength(id) < contract::kIdBytes && packageInstalled(id, nullptr) ? 22 : 1;
}
/// Stock's clipboard for patterns: what it holds. Its other contents name no machine.
OPXY_STOCK_AT(kClipKind, 8409fa2c);
/// The pattern there. No change of project clears it.
OPXY_STOCK_AT(kClip, 84ffd208);
/// @var kClipPattern
/// A whole pattern was copied.
/// @var kClipSound
/// A track's sound was.
const u32 kClipPattern = 1, kClipSound = 3;
/// How many slots each pool's missing machines have.
u32 missing_taken[3];
/// Goes up each time a project names a missing machine.
u32 missing_asks;
/// How far it was when the last project was loaded: what was named since is the next one's.
u32 missing_loaded;
/// The slot of a pool's missing machine that no project has named for longest.
/// @param pool contract::Engines, Effects or Players.
/// @return It, or slot_count when something still names each.
u32 oldestMissing(u32 pool)
{
    // What the open project names, and what stock's clipboard holds, is needed as much as what was
    // just asked for.
    const auto again = [](u32 k) {
        if (k >= planned_count && k < slot_count) {
            slots[k].namedAt = ++missing_asks;
        }
    };
    if (const u32 project = stockWord(kOpenProject)) {
        eachPattern(atAddress(project),
                    [&](u32 track, const u32* block) { eachNamed(track, block, again); });
    }
    if (const u32 kind = stockWord(kClipKind); kind == kClipPattern || kind == kClipSound) {
        const u32* const block = reinterpret_cast<const u32*>(atAddress(kClip));
        again(block[6] - opxy::platform::kFirstModNumber);
        again(block[13] - opxy::platform::kFirstModNumber);
    }
    u32 oldest = slot_count;
    for (u32 k = planned_count; k < slot_count; ++k) {
        if (slots[k].pool != pool) {
            continue;
        }
        if (pool == contract::Players && playerKept(slots[k].number)) {
            again(k);
        }
        if (slots[k].namedAt <= missing_loaded &&
            (oldest == slot_count || slots[k].namedAt < slots[oldest].namedAt)) {
            oldest = k;
        }
    }
    return oldest;
}
/// Gives a machine that has none a slot, on the worker.
/// @param pool contract::Engines, Effects or Players.
/// @param id Its ID.
/// @param name What the project calls it, or null.
/// @return The slot, or slot_count when there is no room for another.
u32 addMissing(u32 pool, const char* id, const char* name)
{
    if (!slot_room) {
        missingTake();
    }
    const bool full = missing_taken[pool] == kMissingOf[pool];
    const u32 k = full ? oldestMissing(pool) : slot_count;
    if (k >= slot_room || (full && k == slot_count)) {
        emit(put(0, "missing machine: no slot left"));
        return slot_count;
    }
    Slot& s = slots[k];
    const u32 length = textLength(id);
    for (u32 i = 0; i < sizeof s.id; ++i) {
        s.id[i] = i < length ? id[i] : 0;
    }
    if (!name || !contract::displayName(name, textLength(name), s.name)) {
        for (u32 i = 0; i < sizeof s.name - 1; ++i) {
            s.name[i] = s.id[i];
        }
    }
    s.off = s.reason = whyMissing(s.id);
    if (!full) { // else all that is there goes by the slot, and is the same but for these
        ++missing_taken[pool];
        s.pool = pool;
        s.effect = pool == contract::Effects;
        Placed o = {};
        u32 ticks;
        prepareSlot(k, o, ticks);
        startPage(k);
        addCompanion(s);
        opxy::platform::barrier();
        slot_count = k + 1;
        if (pool == contract::Players) {
            addPlayer(k);
        }
    }
    // A preset saved from its track names the machine by it, so it has the whole ID or none. Stock
    // takes a machine whose record has no name at all for one that isn't there: hence the dash.
    auto& record = mod_records[k];
    for (u32 i = 0; i < sizeof record.name; ++i) {
        record.name[i] = length < sizeof record.name ? s.id[i] : i ? 0 : '-';
    }
    status_due = true;
    emit(put(put(put(put(put(put(0, "missing slot "), k), " "), s.id), " "), kWhy[s.reason]));
    return k;
}
} // namespace

// The project reader's questions (documented in ProjectCompanion.hpp).
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
opxy::u32 sdkLoaderNumber(opxy::u32 pool, const char* id, const char* name)
{
    if (audio_role) {
        return 0;
    }
    u32 k = slotNamed(pool, id, textLength(id));
    if (k == slot_count) {
        k = addMissing(pool, id, name);
    }
    if (k == slot_count) {
        return 0;
    }
    slots[k].namedAt = ++missing_asks;
    return slots[k].number;
}
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
opxy::u32 sdkLoaderUnlisted(opxy::u32 pool, opxy::u32 number)
{
    if (number > 255 || kTakenNumbers[pool][number >> 5] >> (number & 31) & 1) {
        return 0;
    }
    for (u32 i = 0; i < saved_count; ++i) {
        const contract::Held& h = saved_numbers[i];
        if (h.pool == pool && h.number == number) {
            return sdkLoaderNumber(pool, h.id, nullptr);
        }
    }
    for (const contract::Fixed& f : kFixedNumbers) {
        if (f.pool == pool && f.number == number) {
            return sdkLoaderNumber(pool, f.id, nullptr);
        }
    }
    return 0;
}

// END missing
