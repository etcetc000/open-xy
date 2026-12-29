/// @file
/// @brief What the project reader asks of the loader: the number that a machine a project names has
/// at this start.
#pragma once

#include "LoadPlan.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// BEGIN missing
/// The characters of an ID.
/// @param id The ID, ended by a NUL.
/// @return How many there are.
u32 idLength(const char* id)
{
    u32 n = 0;
    while (id[n]) {
        ++n;
    }
    return n;
}
} // namespace

// The project reader's questions (documented in ProjectCompanion.hpp).
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
opxy::u32 sdkLoaderNumber(opxy::u32 pool, const char* id)
{
    if (audio_role) {
        return 0;
    }
    const u32 k = slotNamed(pool, id, idLength(id));
    return k < slot_count ? slots[k].number : 0;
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
            return sdkLoaderNumber(pool, h.id);
        }
    }
    for (const contract::Fixed& f : kFixedNumbers) {
        if (f.pool == pool && f.number == number) {
            return sdkLoaderNumber(pool, f.id);
        }
    }
    return 0;
}

// END missing
