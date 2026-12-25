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
    for (u32 k = 0; k < slot_count; ++k) {
        u32 i = 0;
        while (i < n && i < contract::kIdBytes && slots[k].id[i] == id[i]) {
            ++i;
        }
        if (i == n && (n == contract::kIdBytes || !slots[k].id[n])) {
            return k;
        }
    }
    return slot_count;
}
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
// A slot's content, read once (any role, at its first need): which presets/<id>/ files and aux
// presets its CONT holds, and from presets/<id>/default.json its name ("type", the manifest's name:
// tooling/loadable/ verify) and its catalog entry's default parameters ("engine" "params"). A mod
// turned off has none.
/// The most bytes a default preset may have to be read.
const u32 kPresetLimit = 4096;
/// Reads a slot's content once: its presets, and its default parameters where it lists them.
/// @param k The slot.
void contentScan(u32 k)
{
    Slot& s = slots[k];
    if (s.scanned) {
        return;
    }
    const Timer timer{content_cycles};
    s.scanned = 1;
    for (u32 i = 0; i < 8; ++i) {
        s.params[i] = 16384;
    }
    if (s.off || s.pool == contract::Extensions) {
        return;
    }
    File* const file = moduleOpen(k);
    if (!file) {
        return;
    }
    char prefix[32];
    presetsPrefix(k, prefix);
    u32 at = 0;
    u32 bytes = 0;
    cont::Walk w{};
    if (cont::start(w, file, &fileReadAt)) {
        while (cont::next(w)) {
            if (const char* rest = after(w.name, prefix)) {
                ++s.presets;
                if (sameText(rest, "default.json")) {
                    at = w.data, bytes = w.size;
                }
            } else if (after(w.name, "aux_presets/")) {
                s.aux = 1;
            }
        }
    }
    // Only an engine has presets: any other kind's manifest gives its name and defaults.
    const bool fromManifest = s.pool != contract::Engines;
    unsigned char head[kHead];
    if (fromManifest && fileReadAt(file, 0, head, kHead)) {
        at = get32(head + 20), bytes = get32(head + 24);
    }
    unsigned char* const text =
        bytes && bytes <= (fromManifest ? kManifestLimit : kPresetLimit)
            ? static_cast<unsigned char*>(
                  heapTake(alignUp(bytes, 4) + contract::kTokens * sizeof(contract::Token)))
            : nullptr;
    contract::Json j{};
    if (text && fileReadAt(file, at, text, bytes) &&
        contract::parse(j, text, bytes,
                        reinterpret_cast<contract::Token*>(text + alignUp(bytes, 4))) &&
        j.tokens[0].type == contract::Object) {
        const u32 t = contract::member(j, 0, fromManifest ? "name" : "type");
        const contract::Token& name = j.tokens[t];
        bool plain = t && name.type == contract::String && name.end > name.start &&
                     name.end - name.start < 16;
        for (u32 i = name.start; plain && i < name.end; ++i) {
            plain = text[i] >= ' ' && text[i] < 127 && text[i] != '"' && text[i] != '\\';
        }
        if (plain) {
            for (u32 i = 0; i < 16; ++i) {
                s.name[i] = i < name.end - name.start ? static_cast<char>(text[name.start + i]) : 0;
            }
            s.listed = 1;
            const u32 engine = fromManifest ? 0 : contract::member(j, 0, "engine");
            const u32 params = fromManifest ? contract::member(j, 0, "default_params")
                               : engine     ? contract::member(j, engine, "params")
                                            : 0;
            u32 v[8];
            u32 n = 0;
            if (params && j.tokens[params].type == contract::Array) {
                for (u32 e = params + 1; e < j.tokens[params].next && n < 9;
                     e = j.tokens[e].next, ++n) {
                    if (n == 8 || !contract::integer(j, e, v[n]) || v[n] > 32767) {
                        n = 9;
                    }
                }
            }
            if (n == 8) {
                for (u32 i = 0; i < 8; ++i) {
                    s.params[i] = v[i];
                }
            }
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

/// Stock's pass over every page's artwork at a start (8d520d34, its call at 8d520d50): see
/// showPage.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderPage(opxy::screen::Base* o)
{
    for (u32 k = 0; k < slot_count; ++k) {
        if (pageObject(k) == o) {
            return;
        }
    }
    stock<void(opxy::screen::Base*)>(OPXY_STOCK(8d520ce0))(o);
}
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
