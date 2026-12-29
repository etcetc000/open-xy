/// @file
/// @brief Machines a project names that have no slot at this start: one that is off, was removed or
/// was never installed here. Each gets a slot behind the start's, on the GUI role alone, until the
/// restart.
#pragma once

#include "../runtime/Barrier.hpp"
#include "LoadActivate.hpp"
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
/// @return 19 or 17 when the start left it out, 22 when its file is here but not enabled, 1 without
/// a file.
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
/// Gives a machine that has none a slot, on the worker.
/// @param pool contract::Engines, Effects or Players.
/// @param id Its ID.
/// @param name What the project calls it, or null.
/// @return The slot, or slot_count when there is no room for another.
u32 addMissing(u32 pool, const char* id, const char* name)
{
    const u32 k = slot_count;
    if (k >= slot_room) {
        emit(put(0, "missing machine: no slot left"));
        return k;
    }
    Slot& s = slots[k];
    const u32 length = textLength(id);
    __builtin_memcpy(s.id, id, length);
    if (!name || !contract::displayName(name, textLength(name), s.name)) {
        __builtin_memcpy(s.name, id, length < sizeof s.name ? length : sizeof s.name - 1);
    }
    s.number = opxy::platform::kFirstModNumber + k;
    s.pool = pool;
    s.effect = pool == contract::Effects;
    s.off = s.reason = whyMissing(s.id);
    Placed o = {};
    u32 ticks;
    prepareSlot(k, o, ticks);
    registerPage(k);
    addCompanion(s);
    // A preset saved from its track names the machine by it.
    if (length < sizeof mod_records[k].name) {
        __builtin_memcpy(mod_records[k].name, id, length);
    }
    opxy::platform::barrier();
    slot_count = k + 1;
    if (pool == contract::Players) {
        addPlayer(k);
    }
    status_due = true;
    emit(put(put(put(put(put(put(0, "missing slot "), k), " "), s.id), " "), kWhy[s.reason]));
    return k;
}
} // namespace

// The project reader's questions (documented in ProjectCompanion.hpp).
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
opxy::u32 sdkLoaderNumber(opxy::u32 pool, const char* id, const char* name, const char* version)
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
    opxy::platform::copyName(slots[k].savedName, name);
    opxy::platform::copyName(slots[k].savedVersion, version);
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
            return sdkLoaderNumber(pool, h.id, nullptr, nullptr);
        }
    }
    for (const contract::Fixed& f : kFixedNumbers) {
        if (f.pool == pool && f.number == number) {
            return sdkLoaderNumber(pool, f.id, nullptr, nullptr);
        }
    }
    return 0;
}

// END missing
