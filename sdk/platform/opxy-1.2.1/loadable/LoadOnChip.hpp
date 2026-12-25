/// @file
/// @brief On-chip memory: a slot's blob for the L2 loader, from its file's L2PL section.
#pragma once

#include "../runtime/L2Loader.hpp"
#include "LoadBytes.hpp"
#include "LoadHeap.hpp"
#include "LoadPart.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
namespace ll = opxy::platform::l2_loader;

// L2PL 1.1 (tooling/loadable/container.py encode_l2pl, decode_l2pl): the part's on-chip-loader
// blob, resolved at the placed part's address and against kExports (for base-export veneers) into a
// block the slot holds (s.l2), its number the slot's engine; added when the slot is activated
// (decide). 0, else why it has none: 1 a malformed record, 2 none in the file, 17 no room. The
// loader checks the blob itself (L2Loader.hpp add); here that every part offset is inside the
// part's image and every export ordinal is within kExportCount.

// BEGIN l2_prepare
/// Build a slot's blob for the on-chip loader from its file's L2PL section, at the addresses its
/// audio part was placed at.
/// @param d The section.
/// @param n Its bytes.
/// @param s The slot, which holds the blob's block.
/// @param p The placed audio part.
/// @return 0, 1 for a malformed section or 17 when there is no room.
u32 l2Prepare(const unsigned char* d, u32 n, Slot& s, const Part& p)
{
    if (n < 24) {
        return 1;
    }
    const u32 segments = get32(d + 4);
    const u32 entries = get32(d + 8);
    const u32 patches = get32(d + 12);
    const u32 addresses = get32(d + 16);
    const u32 halves = get32(d + 20);
    if (segments > ll::kMaxSegments || entries > ll::kMaxEntries || addresses > ll::kMaxAddresses ||
        patches > ll::kMaxPatches || halves > ll::kMaxPatches - patches) {
        return 1;
    }
    const u32 base = 24 + 12 * (segments + entries + addresses + halves) + 8 * patches;
    if (n < base) {
        return 1;
    }
    u32 exportHalves = 0;
    if (n > base) {
        if (n - base < 4) {
            return 1;
        }
        exportHalves = get32(d + base);
        if (exportHalves > ll::kMaxPatches - patches - halves ||
            n - base - 4 != 12 * exportHalves) {
            return 1;
        }
    }
    const u32 totalPatches = patches + halves + exportHalves;
    const unsigned char* row = d + 24;
    const u32 bytes = sizeof(ll::Blob) + sizeof(ll::Segment) * segments +
                      sizeof(ll::Entry) * entries + sizeof(ll::Patch) * totalPatches +
                      sizeof(ll::Address) * addresses;
    const u32 at = take(s, bytes, 4);
    if (!at) {
        return 17;
    }
    ll::Blob* b = reinterpret_cast<ll::Blob*>(atAddress(at));
    ll::Segment* segment = reinterpret_cast<ll::Segment*>(b + 1);
    ll::Entry* entry = reinterpret_cast<ll::Entry*>(segment + segments);
    ll::Patch* patch = reinterpret_cast<ll::Patch*>(entry + entries);
    ll::Address* address = reinterpret_cast<ll::Address*>(patch + totalPatches);
    bool ok = true;
    for (u32 k = 0; k < segments; ++k, row += 12) {
        const u32 off = get32(row);
        const u32 size = get32(row + 4);
        ok = ok && off <= p.image && size <= p.image - off;
        segment[k] = {p.at + off, size, get32(row + 8)};
    }
    for (u32 k = 0; k < entries; ++k, row += 12) {
        const u32 word = get32(row);
        const u32 original = get32(row + 4);
        ok = ok && word < p.image && p.image - word >= 4 && original < p.image;
        entry[k] = {p.at + word, p.at + original, get32(row + 8)};
    }
    for (u32 k = 0; k < patches; ++k, row += 8) {
        patch[k] = {get32(row), get32(row + 4)};
    }
    for (u32 k = 0; k < addresses; ++k, row += 12) {
        address[k] = {get32(row), get32(row + 4), get32(row + 8)};
    }
    for (u32 k = 0; k < halves; ++k, row += 12) {
        const u32 high = get32(row + 4);
        const u32 off = get32(row + 8);
        const u32 there = p.at + off;
        ok = ok && high <= 1 && off < p.image;
        patch[patches + k] = {get32(row), high ? there >> 16 : there & 0xffff};
    }
    if (n > base) {
        row += 4;
        for (u32 k = 0; k < exportHalves; ++k, row += 12) {
            const u32 high = get32(row + 4);
            const u32 ordinal = get32(row + 8);
            if (high > 1 || ordinal >= kExportCount) {
                ok = false;
                break;
            }
            const u32 there = value(static_cast<const char*>(kExports[ordinal]));
            patch[patches + halves + k] = {get32(row), high ? there >> 16 : there & 0xffff};
        }
    }
    *b = {s.number, s.effect ? 1u : 0u, get32(d), segments,  segment, entries,
          entry,    totalPatches,       patch,    addresses, address};
    if (!ok) {
        giveLast(s);
        return 1;
    }
    s.l2 = at;
    return 0;
}

// END l2_prepare

/// Prepare a slot's blob when the build has the on-chip loader. Why it has none goes to
/// Slot::l2Why.
/// @param s The slot.
/// @param section Each known section's start in the file's copy, or null.
/// @param bytes Each one's size.
/// @param audio The placed audio part.
void prepareL2(Slot& s, const unsigned char* const* section, const u32* bytes, const Part& audio)
{
    if (l2Enabled()) {
        s.l2Why = section[kL2pl] ? l2Prepare(section[kL2pl], bytes[kL2pl], s, audio) : 2;
    }
}

/// A slot's blob.
/// @param s The slot, whose l2 is set.
/// @return It, in the slot's block.
const ll::Blob* blobOf(const Slot& s)
{
    return reinterpret_cast<const ll::Blob*>(atAddress(s.l2));
}
/// Add a slot's blob to the on-chip loader's table.
/// @param s The slot, whose l2Entry is set.
/// @return An ll::Added value.
u32 addL2(Slot& s)
{
    return sdkL2Add(blobOf(s), s.machine != nullptr, &s.l2Entry);
}
/// Whether this build offers a service.
/// @tparam N The size of the name with its NUL.
/// @param name The service, as a manifest names it.
/// @return Whether it does.
template <u32 N> bool hasService(const char (&name)[N])
{
    return contract::offers(sdk_loader_capabilities, sdk_loader_capability_count,
                            reinterpret_cast<const unsigned char*>(name), N - 1);
}
} // namespace
