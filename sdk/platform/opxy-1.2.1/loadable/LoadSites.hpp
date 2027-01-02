/// @file
/// @brief Switches the base's own changes to stock's code on for the extension files that ask for
/// them.
#pragma once

#include "LoadContract.hpp"

namespace opxy::platform::contract {
/// The reason a file is refused when stock's code is not what the base expects
/// (tooling/loadable/xymod.py REASONS).
inline constexpr u32 kSiteDiffers = 30;

/// One instruction of stock's code and what replaces it: fixed bytes of the same length, or a call
/// of `hook`. The base's table of them is fixed when it is built (tooling/loadable/loader_source.py
/// site_table), so a file chooses only among its groups (ExtensionRecord::sites).
struct Site {
    unsigned char* at;       ///< The instruction, which is 2-byte aligned.
    u32 group;               ///< Its group's bit.
    u32 halves;              ///< Its length in half-words: 2 or 4.
    unsigned short stock[4]; ///< Stock's instruction.
    unsigned short ours[4];  ///< The replacement, unless `hook`.
    const void* hook;        ///< What the replacement calls, or null.
};
/// One half-word of a site, in stock's code.
/// @param s The site.
/// @param i Which, from 0.
/// @return It, to read or write.
inline volatile unsigned short& siteHalf(const Site& s, u32 i)
{
    return reinterpret_cast<volatile unsigned short*>(s.at)[i];
}
/// The replacement: false when the hook is out of a call's reach (24 bits of half-words).
/// @param s The site.
/// @param to Set to the replacement.
/// @return Whether it can be written.
static bool siteReplacement(const Site& s, unsigned short (&to)[4])
{
    for (u32 i = 0; i < 4; ++i) {
        to[i] = s.ours[i];
    }
    if (!s.hook) {
        return true;
    }
    const auto distance = static_cast<__INTPTR_TYPE__>(reinterpret_cast<__UINTPTR_TYPE__>(s.hook) -
                                                       reinterpret_cast<__UINTPTR_TYPE__>(s.at));
    if (s.halves != 2 || distance % 2 || distance < -(1 << 24) || distance >= 1 << 24) {
        return false;
    }
    const u32 field = static_cast<u32>(distance / 2) & 0xffffff;
    to[0] = static_cast<unsigned short>(0xe300 | field >> 16);
    to[1] = static_cast<unsigned short>(field);
    return true;
}
/// Whether stock's code has these bytes at a site now.
/// @param s The site.
/// @param bytes The instruction. Only the site's length is compared.
/// @return True when it has.
static bool siteHolds(const Site& s, const unsigned short (&bytes)[4])
{
    for (u32 i = 0; i < s.halves; ++i) {
        if (siteHalf(s, i) != bytes[i]) {
            return false;
        }
    }
    return true;
}
/// Whether every one of `groups` can be switched: the table has it, and each of its sites holds
/// exactly stock's instruction or the replacement.
/// @param sites The base's table.
/// @param count Its sites.
/// @param groups The groups asked for, a bit each.
/// @return True when all of them can.
static bool sitesReady(const Site* sites, u32 count, u32 groups)
{
    u32 known = 0;
    for (u32 k = 0; k < count; ++k) {
        const Site& s = sites[k];
        if (!(s.group & groups)) {
            continue;
        }
        known |= s.group;
        unsigned short ours[4];
        if (!siteReplacement(s, ours) || !(siteHolds(s, s.stock) || siteHolds(s, ours))) {
            return false;
        }
    }
    return !(groups & ~known);
}
/// Leave exactly the `wanted` groups on: write the replacement at each of their sites that holds
/// stock's instruction, and stock's back at each other site this wrote (`written`, a bit each). A
/// group that is not ready is left alone, and so is a replacement the image came with. `publish(at,
/// bytes)` makes what was written there run. The caller masks interrupts.
/// @param sites The base's table.
/// @param count Its sites, at most 32.
/// @param wanted The groups to have on, a bit each.
/// @param written The sites switched on so far, which is kept up to date.
/// @param publish Called with each written site's address and bytes.
template <class Publish>
static void sitesSet(const Site* sites, u32 count, u32 wanted, u32& written, const Publish& publish)
{
    for (u32 k = 0; k < count; ++k) {
        const Site& s = sites[k];
        const bool on = (s.group & wanted) != 0;
        unsigned short ours[4];
        if (on == ((written >> k & 1) != 0) || !sitesReady(sites, count, s.group) ||
            !siteReplacement(s, ours) || !siteHolds(s, on ? s.stock : ours)) {
            continue;
        }
        for (u32 i = 0; i < s.halves; ++i) {
            siteHalf(s, i) = on ? ours[i] : s.stock[i];
        }
        publish(s.at, 2 * s.halves);
        written ^= 1U << k;
    }
}
} // namespace opxy::platform::contract
