/// @file
/// @brief The package format's constants, and one part placed in memory: its fix-ups, veneers and
/// caches.
#pragma once

#include "../runtime/CodeCache.hpp"
#include "LoadBytes.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// ---- The loader (tooling/loadable/reference_loader.py place, place_gui, placePart): reasons as
// REASONS there. ---- The sections this runtime reads, the majors it knows (bits 8-15 of a
// section's word), and the capabilities (the manifest's needs) it provides. Bit 16 marks a section
// required: one this runtime does not read, or knows only at a lower major, refuses the file; any
// other is skipped. The package formats it loads: kStandardMin..kStandardMax.
/// The section tags this runtime reads, in the order of the kDesc.. indexes below.
const char* const kTags[] = {"DESC", "REQS", "AUDP", "GUIP", "L2PL", "CONT", "MACH"};
/// For each tag, the highest major version this runtime knows (bits 8-15 of a section's word).
const u32 kTagMajors[] = {1, 1, 1, 1, 1, 1, 1};
/// @var kTagCount
/// How many tags there are.
/// @var kDesc
/// The descriptor's index in kTags.
/// @var kReqs
/// The index of the working memory requests.
/// @var kAudp
/// The index of the audio part.
/// @var kGuip
/// The index of the GUI part.
/// @var kL2pl
/// The index of the on-chip loader's blob.
/// @var kCont
/// The index of the packaged content.
/// @var kMach
/// The index of a whole machine.
const u32 kTagCount = 7, kDesc = 0, kReqs = 1, kAudp = 2, kGuip = 3, kL2pl = 4, kCont = 5,
          kMach = 6;
/// @var kStandardMin
/// The oldest package format this runtime loads.
/// @var kStandardMax
/// The newest package format this runtime loads.
/// @var kCritical
/// The bit of a section's word that marks the section required.
const u32 kStandardMin = 4, kStandardMax = 4, kCritical = 1u << 16;
/// @var kManifestLimit
/// The manifest's most bytes.
/// @var kMaxSections
/// The most sections in a file.
/// @var kAlign
/// The alignment of the manifest and of each section in the file, in bytes.
const u32 kManifestLimit = 16384, kMaxSections = cont::kMaxSections, kAlign = 16;
/// @var kOs
/// This base's stock OS version.
/// @var kImport
/// The name of the interface a file's parts import.
const char kOs[] = OPXY_LOAD_OS, kImport[] = OPXY_LOAD_IMPORT;
/// @var kDisplayState
/// The purpose of a REQS request for the page's own state.
/// @var kControlState
/// The purpose of a REQS request for the track control's states.
const u32 kDisplayState = 3, kControlState = 4; // request purposes
/// The DESC 1.2 display record (tooling/loadable/descriptors.py DISPLAY): the budget, flags, frame
/// bytes, artwork.
struct DisplayRecord {
    /// @var bytes
    /// The record's bytes, a multiple of 4, at least this struct's.
    /// @var paths
    /// How many paths the page draws; they are its first nodes.
    /// @var points
    /// The most points in a path, or commands with kQuadratic.
    /// @var nodes
    /// How many artwork nodes a frame moves and paints.
    /// @var texts
    /// How many texts a frame sets.
    /// @var palette
    /// How many colours the artwork's palette has.
    /// @var flags
    /// How the page draws, as in LoadDescriptor.hpp: kPercentSends and on.
    /// @var frame
    /// The frame's bytes, which must be FrameAt's end.
    u32 bytes, paths, points, nodes, texts, palette, flags, frame;
    /// @var stem
    /// The start of the artwork's element IDs, which ends in a NUL (artworkName).
    /// @var asset
    /// The artwork's file name in the package's display/, which ends in a NUL.
    char stem[32], asset[32];
};
static_assert(sizeof(DisplayRecord) == 96, "DESC display record");
/// What a slot's file gave: filled in as the file is read and placed, used to register the slot,
/// then dropped.
struct Placed {
    /// True when the slot is registered from the file's head and manifest alone, with nothing
    /// placed (readManifest).
    bool head{}; // registered from the file's head and manifest: nothing is placed (readManifest)
    /// @var at
    /// The address of the descriptor's copy (GUI role), or 0.
    /// @var end
    /// The address after the descriptor's copy.
    /// @var flag
    /// The engine record's flag: 1 for an engine that receives samples, else 0.
    /// @var marks
    /// The manifest's start marks: what stock and the SDK ask of a kit or a sample engine.
    /// @var parameters
    /// How many parameters it names, 0-8.
    /// @var fileBytes
    /// The file's bytes.
    /// @var minor
    /// The interface's minor version its file was built for.
    u32 at{}, end{}, flag{}, marks{}, parameters{}, fileBytes{}, minor{};
    /// DESC's voice record: what the base's voice pool holds for a synth.
    loaded::Shape shape; // DESC's voice record
    /// For each parameter, its position in the LFO's strip of targets (0-3), from the descriptor.
    u8 lfo[8]{};
    /// @var name
    /// The mod's name, which ends in a NUL.
    /// @var need
    /// The missing need or import, or the conflicting mod, that a refusal names.
    /// @var labels
    /// Each parameter's label, which ends in a NUL.
    char name[16]{}, need[32]{}, labels[8][16]{};
    // The GUI role: why it draws the generic page (tooling/loadable/xymod.py DISPLAY_REASONS, 0:
    // the part), the GUI part, its display state, its display record (in the descriptor's copy),
    // the run-time renderer's memory and its track control states (address and bytes).
    /// @var display
    /// Why the generic page is drawn (tooling/loadable/xymod.py DISPLAY_REASONS), or 0 when the
    /// part draws its own.
    /// @var state
    /// The address of the page's own state, a block of the GUI part.
    /// @var renderer
    /// The address of the run-time renderer's memory.
    /// @var rendererBytes
    /// The renderer's bytes, its frame included.
    /// @var controlState
    /// The address of the track control's states, or 0.
    /// @var controlBytes
    /// The bytes of the track control's states.
    u32 display{}, state{}, renderer{}, rendererBytes{}, controlState{}, controlBytes{};
    /// The placed GUI part; all zero for the generic page.
    Part gui{};
    /// The display record in the descriptor's copy, or null.
    const DisplayRecord* record{};
    /// The placed audio part, on the audio role (and on the GUI role with --loadable-preload).
    Part audio{}; // the audio role's (and the GUI role's, preloading)
};

// A part's header (AUDP or GUIP; its first 32 bytes and its entry table, at most 288
// bytes): 0, or 13 when malformed. Offsets are from the part's start.
/// The most bytes a part's header and entry table take: 32 and 256.
const u32 kPartHead = 32 + 256;
/// A part's header, read and checked by partHead. Offsets are from the part's start.
struct PartHead {
    /// @var image
    /// The bytes of the part's code and data.
    /// @var bss
    /// The bytes of zeroed memory after the image.
    /// @var align
    /// The alignment the image needs, 32 to 4096 bytes.
    /// @var entryTable
    /// Where the entry table is, 32 to 256.
    /// @var entries
    /// How many entries it has, at most 8: each an offset in the image.
    /// @var imports
    /// How many routines of the interface the part uses.
    /// @var fixups
    /// How many fix-up records there are.
    /// @var fixupBytes
    /// The bytes of a fix-up record, 12 to 64.
    /// @var imagesAt
    /// Where the image starts.
    /// @var importsAt
    /// Where the import ordinals start, 4 bytes each.
    /// @var fixupsAt
    /// Where the fix-up records start.
    u32 image, bss, align, entryTable, entries, imports, fixups, fixupBytes, imagesAt, importsAt,
        fixupsAt;
};
/// Read and check a part's header, its entry table and the bounds of what follows.
/// @param part The part in the file's copy.
/// @param partBytes The section's bytes.
/// @param entriesNeeded The fewest entries the part must have.
/// @param h Receives the header.
/// @return 0, or 13 when it is malformed.
u32 partHead(const unsigned char* part, u32 partBytes, u32 entriesNeeded, PartHead& h)
{
    if (partBytes < 32) {
        return 13;
    }
    h = PartHead{get32(part),
                 get32(part + 4),
                 get32(part + 8),
                 get32(part + 12),
                 get32(part + 16),
                 get32(part + 20),
                 get32(part + 24),
                 get32(part + 28),
                 0,
                 0,
                 0};
    if (!powerOfTwo(h.align, kLine, 4096) || h.entryTable < 32 || h.entryTable % 4 ||
        h.entryTable > 256 || h.entries < entriesNeeded || h.entries > 8 || !h.image ||
        h.image >= 1u << 24 || h.bss >= 1u << 28 || h.fixups > kMaxFixups ||
        h.imports > kMaxImports || h.fixupBytes < 12 || h.fixupBytes % 4 || h.fixupBytes > 64) {
        return 13;
    }
    h.imagesAt = h.entryTable + 4 * h.entries;
    h.importsAt = h.imagesAt + alignUp(h.image, 4);
    h.fixupsAt = h.importsAt + 4 * h.imports;
    if (partBytes < h.fixupsAt || (partBytes - h.fixupsAt) / h.fixupBytes != h.fixups ||
        (partBytes - h.fixupsAt) % h.fixupBytes) {
        return 13;
    }
    for (u32 k = 0; k < h.entries; ++k) {
        const u32 e = get32(part + h.entryTable + static_cast<Address>(4 * k));
        if (e >= h.image || (e & 1)) {
            return 13;
        }
    }
    return 0;
}
// A call out of the part (to an export) that its CALL or JUMP.L cannot reach
// from the heap (+-16 MiB) goes through a veneer the loader writes after the part's blocks:
// `P2.H = target; P2.L = target; JUMP (P2)`, as the L2 loader's veneers (P2 is free at a
// call and at a tail jump). kVeneer bytes each; one per such fix-up at most.
/// Bytes of one veneer: three Blackfin instructions of 4, 4 and 2 bytes.
const u32 kVeneer = 10;
/// Whether a fix-up record is a call or jump to an export, which may need a veneer.
/// @param x The fix-up record.
/// @return True for a call (kind 4) against an import (base 1).
bool needsVeneer(const unsigned char* x)
{
    return x[4] == 4 && x[5] == 1;
}
// One fix-up record applied to a part placed at `start` (its image at `place`, `image`
// bytes, then `bss`), with its import table (ordinals, 4 bytes each, already checked) and
// its blocks; `given`: the slot's number and page, which a machine's part is linked without;
// `veneer`: where the next veneer goes. 0, or the reason (14, 15).

// BEGIN fix
/// How many values the loader gives a part: the slot's number and its page.
const u32 kGiven = 2;
/// Apply one fix-up record to a placed part. Its value is an address in the part, an import, a
/// block or a given value, plus an addend. It goes in as a 32-bit word, a low half, a high half or
/// a call's distance.
/// @param x The fix-up record, at least 12 bytes.
/// @param place The part's image in memory.
/// @param start The image's address.
/// @param image The image's bytes.
/// @param bss The bytes of zeroed memory after the image.
/// @param importTable The part's imports, a 4-byte export ordinal each, already checked.
/// @param imports How many imports there are.
/// @param blockAt The blocks' addresses.
/// @param blockBytes The blocks' bytes.
/// @param blocks How many blocks there are.
/// @param given The slot's number and page.
/// @param veneer The address for the next veneer, moved on when one is written.
/// @return 0, 14 for a malformed record, or 15 for a call out of reach.
u32 fix(const unsigned char* x, unsigned char* place, u32 start, u32 image, u32 bss,
        const unsigned char* importTable, u32 imports, const u32* blockAt, const u32* blockBytes,
        u32 blocks, const u32* given, u32& veneer)
{
    const u32 offset = get32(x);
    const u32 kind = x[4];
    const u32 base = x[5];
    const u32 index = get16(x + 6);
    const u32 addend = get32(x + 8);
    const u32 width = kind == 1 || kind == 4 ? 4 : 2;
    if (kind < 1 || kind > 4 || offset > image || width > image - offset ||
        (kind != 1 && (offset & 1))) {
        return 14;
    }
    u32 v;
    if (base == 0 && addend <= image + bss) {
        v = start + addend;
    } else if (base == 1 && index < imports) {
        v = value(static_cast<const char*>(
                kExports[get32(importTable + static_cast<Address>(4 * index))])) +
            addend;
    } else if (base == 2 && index < blocks && addend <= blockBytes[index]) {
        v = blockAt[index] + addend;
    } else if (base == 3 && index < kGiven) {
        v = given[index] + addend;
    } else {
        return 14;
    }
    unsigned char* p = place + offset;
    if (kind == 1) {
        put16(p, v);
        put16(p + 2, v >> 16);
    } else if (kind == 2) {
        put16(p, v);
    } else if (kind == 3) {
        put16(p, v >> 16);
    } else {
        const u32 first = get16(p) & 0xff00;
        if (first != 0xe200 && first != 0xe300) {
            return 14;
        }
        int distance = static_cast<int>(v - (start + offset));
        if ((distance < -(1 << 24) || distance >= (1 << 24)) && needsVeneer(x)) {
            unsigned char* w = atAddress(veneer);
            put16(w, 0xe14a);
            put16(w + 2, v >> 16);
            put16(w + 4, 0xe10a);
            put16(w + 6, v);
            put16(w + 8, 0x0052);
            distance = static_cast<int>(veneer - (start + offset));
            veneer += kVeneer;
        }
        if ((distance & 1) || distance < -(1 << 24) || distance >= (1 << 24)) {
            return 15; // beyond +-16 MiB
        }
        const u32 field = static_cast<u32>(distance >> 1) & 0xffffff;
        put16(p, first | field >> 16);
        put16(p + 2, field);
    }
    return 0;
}

// END fix

// One part (AUDP or GUIP) from the file's copy into a heap block of slot s, aligned as it
// and its blocks ask, its blocks after it; fix-ups applied, caches synced. 0, or the reason
// (13-17; 17: the heap refused the block; kMissingExport).
/// The reason for a part that imports an export this base leaves out: one whose service this build doesn't link and
/// whose 0 a mod can't take for "none", bound to kitMissing (tooling/loadable/xymod.py REASONS).
const u32 kMissingExport = 32;
/// A service's export, which a base may leave out.
struct ServiceExport {
    /// Its place in the export table.
    u32 ordinal;
    /// Its name, short.
    const char* name;
};
/// Those exports (sdk/abi/exports.json "services"), by name for the refusal.
const ServiceExport kServiceExports[] = {OPXY_LOAD_SERVICE_EXPORTS};
/// Place one part (AUDP or GUIP) from the file's copy in a heap block of the slot, with its blocks
/// after it, apply its fix-ups and sync the caches.
/// @param part The part in the file's copy.
/// @param partBytes The section's bytes.
/// @param s The slot that holds the memory.
/// @param blockBytes Each block's bytes.
/// @param blockAlign Each block's alignment, a power of two.
/// @param purposes Each block's purpose, copied to `o`.
/// @param blocks How many blocks there are, at most 4.
/// @param entriesNeeded The fewest entries the part must have.
/// @param o Receives where everything is.
/// @param need Set to the export it lacks, for kMissingExport (32 bytes).
/// @return 0, or the reason (13-17; 17: the heap refused the block; kMissingExport).
u32 placePart(const unsigned char* part, u32 partBytes, Slot& s, const u32* blockBytes,
              const u32* blockAlign, const u32* purposes, u32 blocks, u32 entriesNeeded, Part& o,
              char* need)
{
    PartHead h{};
    if (const u32 reason = partHead(part, partBytes, entriesNeeded, h)) {
        return reason;
    }
    for (u32 k = 0; k < h.imports; ++k) {
        const u32 ordinal = get32(part + h.importsAt + static_cast<Address>(4 * k));
        if (ordinal >= kExportCount) {
            return 16;
        }
        // A build without the export's service binds kitMissing there: refused before anything runs.
        if (kExports[ordinal] == reinterpret_cast<const void*>(&kitMissing)) {
            const char* name = "";
            for (const ServiceExport& e : kServiceExports) {
                name = e.ordinal == ordinal ? e.name : name;
            }
            u32 n = 0;
            for (; name[n] && n < 31; ++n) {
                need[n] = name[n];
            }
            need[n] = 0;
            return kMissingExport;
        }
    }
    u32 align = h.align;
    u32 next = h.image + h.bss;
    u32 blockAt[4];
    u32 callsOut = 0;
    for (u32 k = 0; k < blocks; ++k) {
        if (blockAlign[k] > align) {
            align = blockAlign[k];
        }
        blockAt[k] = alignUp(next, blockAlign[k]);
        next = blockAt[k] + blockBytes[k];
        if (next >= 1u << 30) {
            return 13;
        }
    }
    for (u32 k = 0; k < h.fixups; ++k) {
        callsOut += needsVeneer(part + h.fixupsAt + static_cast<Address>(h.fixupBytes * k));
    }
    const u32 veneers = alignUp(next, 4);
    stageEnd(StageCheck);
    const u32 start = take(s, veneers + kVeneer * callsOut, align);
    if (!start) {
        return 17;
    }
    for (u32 k = 0; k < blocks; ++k) {
        o.blockAt[k] = start + blockAt[k];
        o.purposes[k] = purposes[k];
    }
    unsigned char* place = atAddress(start);
    copy(place, part + h.imagesAt, h.image);
    clear(start + h.image, start + next); // bss and blocks start zeroed
    const u32 given[kGiven] = {s.number, s.page};
    u32 veneer = start + veneers;
    for (u32 k = 0; k < h.fixups; ++k) {
        if (const u32 reason = fix(part + h.fixupsAt + static_cast<Address>(h.fixupBytes * k),
                                   place, start, h.image, h.bss, part + h.importsAt, h.imports,
                                   o.blockAt, blockBytes, blocks, given, veneer)) {
            return reason;
        }
    }
    stageEnd(StagePlace);
    // Only the code needs the caches synced: the image and the veneers. The bss and blocks
    // are reached only through the data cache, never fetched or moved by DMA.
    sdkLoaderSync(start, start + h.image);
    if (veneer > start + veneers) {
        sdkLoaderSync(start + veneers, veneer);
    }
    // Another part may have run here: its branches must not be predicted for this one's
    // (CodeCache.hpp).
    opxy::platform::clearBranchPredictor();
    stageEnd(StageSync);
    o.at = start;
    o.end = start + next;
    o.image = h.image;
    o.imports = h.imports;
    o.fixups = h.fixups;
    o.veneers = (veneer - (start + veneers)) / kVeneer;
    o.blocks = blocks;
    for (u32 k = 0; k < 8; ++k) {
        o.entries[k] =
            k < h.entries ? start + get32(part + h.entryTable + static_cast<Address>(4 * k)) : 0;
    }
    return 0;
}
} // namespace
