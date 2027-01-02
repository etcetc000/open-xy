/// @file
/// @brief What stock gets from a package without unpacking it: what its manifest says of the
/// content, and its page's artwork.
#pragma once

#include "LoadBytes.hpp"
#include "LoadContent.hpp"
#include "LoadFile.hpp"
#include "LoadGui.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadManifest.hpp"
#include "LoadPart.hpp"
#include "LoadPlan.hpp"
#include "LoadRows.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// ---- Content served from the .xymod (docs/loadable.md "Content") ----
// A mod's artwork, presets, aux presets and engine chooser entry stay in its package's CONT: the
// hooks here, in LoadCatalog.hpp and in LoadOverlay.hpp give stock each file when it asks for it,
// so nothing is unpacked into content/ and the loader keeps no content bytes. Stock's own files
// win: a real file at the same path is read.
/// Read the start's plan, unless that is done, as stock may ask for content before the loader
/// starts.
/// @return Whether there is any slot.
bool contentSlots()
{
    if (!contract_read) {
        startLog();
        readContract();
    }
    return slot_count != 0;
}
/// The slot of a mod id (`n` characters of `id`), or slot_count.
/// @param id The ID, which needs no NUL.
/// @param n Its length.
/// @return The slot.
u32 slotOf(const char* id, u32 n)
{
    const u32 planned = slotPlanned(id, n);
    if (planned < planned_count) {
        return planned;
    }
    for (u32 k = planned_count; k < slot_count; ++k) {
        if (!orderOf(slots[k].id, id, n)) {
            return k;
        }
    }
    return slot_count;
}

// BEGIN read manifest
/// Open a slot's package to read.
/// @param k The slot.
/// @return The file, or null.
File* moduleOpen(u32 k)
{
    Path path;
    modulePath(slots[k].id, path);
    return fileOpen(path, "rb");
}
// "presets/<id>/" into `out` (32 bytes).
/// Write the folder of a mod's own presets, presets/ and its ID with a slash after each.
/// @param k The slot.
/// @param out Set to it (32 bytes).
void presetsPrefix(u32 k, char* out)
{
    u32 n = 0;
    for (const char* c = "presets/"; *c;) {
        out[n++] = *c++;
    }
    for (u32 i = 0; i < contract::kIdBytes && slots[k].id[i]; ++i) {
        out[n++] = slots[k].id[i];
    }
    out[n++] = '/';
    out[n] = 0;
}
// What a manifest says of its file's content: the presets/<id>/ files and aux presets and, for the
// engine list, the name and default parameters. It may be wrong: whatever serves a file looks for
// it in CONT.
/// Take what a manifest says of its file's presets and engine list entry. It may be wrong: whatever
/// serves a file looks for it in the package.
/// @param k The slot, given its counts, name, default parameters and, on the GUI processor, the
/// paths.
/// @param j The parsed manifest.
void readContent(u32 k, const contract::Json& j)
{
    Slot& s = slots[k];
    char prefix[32];
    presetsPrefix(k, prefix);
    s.listed =
        s.pool !=
        contract::Engines; // an engine is listed for its default preset, any other kind always
    const u32 content = contract::member(j, 0, "content");
    const u32 params = contract::member(j, 0, "default_params");
    const u32 end =
        content && j.tokens[content].type == contract::Array ? j.tokens[content].next : 0;
    u32 bytes = 0;
    for (u32 keep = 0; keep < 2; ++keep) { // count them, then keep their paths
        if (keep) {
            if (!bytes || audio_role) {
                break;
            }
            s.paths = static_cast<char*>(heapKeep(bytes + 1));
            if (!s.paths) {
                break;
            }
        }
        bytes = 0;
        for (u32 e = content + 1; e < end; e = j.tokens[e].next) {
            const u32 path = contract::member(j, e, "path");
            const u32 from = j.tokens[path].start;
            const u32 n = j.tokens[path].end - from;
            const bool preset = contract::startsWith(j, path, prefix);
            if (!preset && !contract::startsWith(j, path, "aux_presets/")) {
                continue;
            }
            if (keep) {
                for (u32 i = 0; i < n; ++i) {
                    s.paths[bytes + i] = static_cast<char>(j.text[from + i]);
                }
                s.paths[bytes + n] = 0;
            } else {
                preset ? ++s.presets : s.aux = 1;
                if (preset && contract::endsWith(j, path, "/default.json")) {
                    s.listed = 1;
                }
            }
            bytes += n + 1;
        }
        if (keep) {
            s.paths[bytes] = 0;
        }
    }
    if (!contract::displayName(j, s.name)) {
        s.listed = 0;
    }
    u32 v[8];
    u32 n = 0;
    if (params && j.tokens[params].type == contract::Array) {
        for (u32 e = params + 1; e < j.tokens[params].next && n < 9; e = j.tokens[e].next, ++n) {
            if (n == 8 || !contract::integer(j, e, v[n]) || v[n] > 32767) {
                n = 9;
            }
        }
    }
    if (n == 8) {
        __builtin_memcpy(s.params, v, sizeof v);
    }
}
/// Read past what comes before a manifest. It is a few rows, there with what was read already; a
/// seek would ask the storage anew.
/// @param file The file.
/// @param room At least 512 bytes, which are overwritten.
/// @param bytes How many to pass.
/// @return Whether the file has them.
bool readOn(File* file, unsigned char* room, u32 bytes)
{
    u32 n = 0;
    for (; bytes; bytes -= n) {
        n = bytes < 512 ? bytes : 512;
        if (fileRead(room, 1, n, file) != n) {
            return false;
        }
    }
    return true;
}
/// A slot's file read no further than its manifest, once, for the plan. The head gives its kind,
/// and that its number's pool: all there is of a mod that is off, or an extension, which the start
/// reads whole. `headed` once the manifest is good and states marks (tooling/loadable/packing.py
/// start_marks); else the start reads the file whole, which gives the reason.
/// @param k The slot.
void readManifest(u32 k)
{
    Slot& s = slots[k];
    const Timer timer{manifest_cycles};
    for (u32& v : s.params) {
        v = 16384;
    }
    File* const file = moduleOpen(k);
    unsigned char head[kHead];
    if (!file || fileRead(head, 1, kHead, file) != kHead || !same(head, "XYMD")) {
        if (file) {
            fileClose(file);
        }
        return;
    }
    const contract::Kind* const kind = s.kind = kindOf(head);
    s.pool = kind ? kind->pool : static_cast<u32>(contract::Engines);
    s.effect = s.pool == contract::Effects;
    unsigned char* text = nullptr;
    u32 size = 0;
    u32 at = 0;
    u32 bytes = 0;
    if (!s.off && s.pool != contract::Extensions && get16(head + 6) == kHead) {
        size = get32(head + 8), at = get32(head + 20), bytes = get32(head + 24);
        if (get16(head + 4) >= kStandardMin && get16(head + 4) <= kStandardMax && size % 4 == 0 &&
            size <= kFileLimit && bytes && bytes <= kManifestLimit && at % kAlign == 0 &&
            at >= kHead + 16 * get16(head + 16) && at <= size && bytes <= size - at) {
            text = static_cast<unsigned char*>(
                heapTake(alignUp(bytes, 4) + contract::kTokens * sizeof(contract::Token)));
        }
    }
    if (text && readOn(file, text, at - kHead) && fileRead(text, 1, bytes, file) == bytes) {
        contract::Token* const tokens =
            reinterpret_cast<contract::Token*>(text + alignUp(bytes, 4));
        char need[32];
        u32 minor;
        const u32 reason = checkManifest(s, kind, text, bytes, tokens, s.name, minor, need);
        const contract::Json j{text, bytes, 0, 0, tokens, contract::kTokens, true}; // the values checkManifest found
        if (reason != 12) {
            readContent(k, j); // 12: there may be none
            contract::modVersion(j, s.version);
        }
        // A player's room: what the slot's waiting player keeps for a project, and its buffers (LoadRooms.hpp).
        s.playerKnown = !reason && !contract::playerRoom(j, s.playerRoom, s.playerExtra);
        const u32 marks = reason ? 0 : contract::member(j, 0, "start_marks");
        if (marks && contract::integer(j, marks, s.marks) &&
            opxy::platform::known_marks(s.marks, kind->code == opxy::platform::machine_kind::kDrum,
                                        kind->code == opxy::platform::machine_kind::kSample)) {
            s.crc = get32(head + 12);
            s.fileBytes = size;
            opxy::platform::barrier();
            s.headed = true;
        }
    }
    if (text) {
        heapGive(text);
    }
    fileClose(file);
    emit(put(put(put(put(put(put(0, "content slot ", k), " "), s.id), " presets=", s.presets),
                 " aux=", s.aux),
             s.listed ? " listed" : " unlisted"));
}

// END read manifest

// The artwork: stock's SVG reader (8d5f2400, which aborts on a missing file) for every page but
// the loader's. The generic page's artwork is the base's own copy (xymod.svg); a mod's own page's
// is display/<asset> from its .xymod, checked against the CRC taken when it was placed. The generic
// one shows instead when the file was replaced since, or when the page would take more than
// kArtworkRoom or leave stock's kernel heap less than kKernelReserve. Stock parses the text and
// keeps only the document (8d5f2160, which writes into the text: a temporary copy).
/// Stock's word with the bytes left in its kernel heap.
const u32 kKernelFree = 0x11800044; // stock's kernel heap: the bytes left (8c03d600 takes from it)
// What a page's texts always leave of it for the OS. Of the 200 KB free after a start, the most a
// session was seen to use is 1.1 KB (docs/loadable.md), and the most texts a published page has
// take 6.2 KB.
/// @var kTextMutex
/// Bytes of the kernel heap each text of a page takes.
/// @var kKernelReserve
/// Bytes a page's texts must leave there: 64 KiB.
const u32 kTextMutex = 96, kKernelReserve = 64 << 10;
/// The generic page's artwork, an SVG without a NUL.
const unsigned char kGenericPage[] = {OPXY_LOAD_GENERIC_PAGE};
/// Parse a page's artwork with stock's parser, on the GUI processor.
/// @param k The slot whose artwork it is, or any number past the last for the generic page's.
/// @return Stock's document, or null when the heap has no room for the text.
const void* parseSvg(u32 k)
{
    unsigned char* text = nullptr;
    u32 n = 0;
    if (k < slot_count && slots[k].artBytes) {
        const Slot& s = slots[k];
        text = static_cast<unsigned char*>(heapTake(s.artBytes + 1));
        File* const file = text ? moduleOpen(k) : nullptr;
        const bool read = file && fileReadAt(file, s.artAt, text, s.artBytes);
        if (file) {
            fileClose(file);
        }
        const bool good = read && crc32(0, text, s.artBytes) == s.artCrc;
        u32 texts = 0;
        const bool fits = good && svgBytes(text, s.artBytes, texts) <= kArtworkRoom &&
                          texts * kTextMutex + kKernelReserve <= get32(atAddress(kKernelFree));
        if (fits) {
            n = s.artBytes;
        } else if (text) {
            heapGive(text), text = nullptr;
        }
        if (!fits) {
            emit(put(put(put(put(0, "artwork slot ", k), " "), s.id),
                     good ? " too large: generic" : " unreadable: generic"));
        }
    }
    if (!n) {
        n = sizeof kGenericPage;
        text = static_cast<unsigned char*>(heapTake(n + 1));
        if (!text) {
            return nullptr;
        }
        copy(text, kGenericPage, n);
    }
    text[n] = 0;
    const void* const document = stock<const void*(unsigned char*)>(OPXY_STOCK(8d5f2160))(text);
    heapGive(text);
    return document;
}
} // namespace

/// The SVG reader's call in svg_loader (8d56d6b6): see parseSvg.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
const void* sdkLoaderSvg(const char* path)
{
    const char* name = path;
    for (const char* c = path; *c; ++c) {
        if (*c == '/') {
            name = c + 1;
        }
    }
    const bool generic = sameText(name, kAsset);
    if (!loading_page) {
        for (u32 k = 0; k < slot_count; ++k) {
            if (slots[k].running && slots[k].extension && slots[k].extension->artwork &&
                sameText(name, slots[k].extension->artwork)) {
                return parseSvg(k);
            }
        }
    }
    if (!loading_page && !generic) {
        return stock<const void*(const char*)>(OPXY_STOCK(8d5f2400))(path);
    }
    const void* const document = parseSvg(generic ? ~0u : art_slot);
    return document ? document : stock<const void*(const char*)>(OPXY_STOCK(8d5f2400))(path);
}
