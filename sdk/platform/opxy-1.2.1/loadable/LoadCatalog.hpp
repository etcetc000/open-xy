/// @file
/// @brief The engine chooser's list: loaded machines' entries added to content/op1_factory.json
/// while stock reads it.
#pragma once

#include "LoadContract.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadPackage.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// The engine chooser: stock reads content/op1_factory.json once at boot (db2, 8d4e06e4) and keeps
// the parsed tree. While that read runs (sdkLoaderFactoryJson), the size and read hooks give it the
// file with each listed slot's entry added at the end of its number pool's list, as the managers'
// extended file had it: `,{"type":"<name>","default_params":[...]}`, and an effect's or a player's
// number as its "id" (a player's after stock's own offset). An aux-only mod (no
// presets/<id>/default.json) has none.
/// @var kLists
/// The engine chooser's lists: engines, effects and players.
/// @var kPlayerCatalogOffset
/// What a player's number is raised by for its "id" in the list.
const u32 kLists = 3, kPlayerCatalogOffset = OPXY_LOAD_PLAYER_CATALOG_OFFSET;
/// Each list's key in op1_factory.json, by contract::Pools.
const char* const kListKeys[kLists] = {"\"engine_types\"", "\"fx_types\"", "\"seq_types\""};
/// Each list's entries to add, in a temporary block that lasts as long as stock's read.
const char* catalog_text[kLists];
/// @var catalog_part
/// The bytes of each list's entries.
/// @var catalog_bytes
/// The bytes of all of them, which the file's size grows by.
u32 catalog_part[kLists], catalog_bytes; // each list's entries' bytes, and all of them
/// The open op1_factory.json, while the entries are being added.
File* catalog_file;
/// @var catalog_on
/// Stock is reading op1_factory.json and there are entries to add.
/// @var catalog_spliced
/// Every list was found and has its entries.
bool catalog_on, catalog_spliced;

// BEGIN catalog splice
/// Inserts `more` bytes of entries before the `]` that closes the list `key` in to[0, n), the text
/// after it moved up; when there is none, they are left out and spaces keep the length.
/// @param to The file's text, with room for `more` bytes after it.
/// @param n Its bytes.
/// @param key The list's key, quotes included.
/// @param text The entries, each with its comma first.
/// @param more Their bytes.
/// @return Whether the list was found.
bool spliceList(char* to, u32 n, const char* key, const char* text, u32 more)
{
    u32 at = 0;
    u32 depth = 0;
    bool found = false;
    bool quoted = false;
    for (u32 i = 0; i < n && !found; ++i) {
        u32 k = 0;
        while (key[k] && i + k < n && to[i + k] == key[k]) {
            ++k;
        }
        if (key[k]) {
            continue;
        }
        for (at = i + k; at < n; ++at) {
            const char c = to[at];
            if (quoted) {
                if (c == '\\') {
                    ++at;
                } else if (c == '"') {
                    quoted = false;
                }
            } else if (c == '"') {
                quoted = true;
            } else if (c == '[') {
                ++depth;
            } else if (c == ']' && depth) {
                --depth;
                found = !depth;
                if (found) {
                    break;
                }
            }
        }
        break;
    }
    if (!found) {
        for (u32 i = 0; i < more; ++i) {
            to[n + i] = ' ';
        }
        return false;
    }
    for (u32 i = n; i-- > at;) {
        to[i + more] = to[i];
    }
    for (u32 i = 0; i < more; ++i) {
        to[at + i] = text[i];
    }
    return true;
}

// END catalog splice
/// Add every list's entries to the file stock has just read.
/// @param to The file's text, with room for catalog_bytes after it.
/// @param n Its bytes.
void catalogSplice(char* to, u32 n)
{
    catalog_spliced = true;
    for (u32 list = 0; list < kLists; ++list) {
        if (!catalog_part[list]) {
            continue;
        }
        if (!spliceList(to, n, kListKeys[list], catalog_text[list], catalog_part[list])) {
            catalog_spliced = false;
        }
        n += catalog_part[list];
    }
}
} // namespace

// One list's entries, after text[0, n): the slots whose numbers are from its pool, in slot order.
/// Write a number in decimal, without a NUL.
/// @param text The output.
/// @param n The offset to write at.
/// @param v The number.
/// @return The offset after it.
static u32 putNumber(char* text, u32 n, u32 v)
{
    char digits[10];
    u32 d = 0;
    do {
        digits[d++] = static_cast<char>('0' + v % 10), v /= 10;
    } while (v);
    while (d) {
        text[n++] = digits[--d];
    }
    return n;
}
/// Write a list's entries: every listed slot whose number is from its pool, in slot order.
/// @param text The output, with 128 bytes for each entry.
/// @param n The offset to write at.
/// @param pool A contract::Pools value.
/// @return The offset after them.
static u32 putEntries(char* text, u32 n, u32 pool)
{
    for (u32 k = 0; k < slot_count; ++k) {
        const Slot& s = slots[k];
        if (!s.listed || s.pool != pool) {
            continue;
        }
        for (const char* c = ",{\"type\":\""; *c;) {
            text[n++] = *c++;
        }
        for (u32 i = 0; i < 16 && s.name[i]; ++i) {
            text[n++] = s.name[i];
        }
        text[n++] = '"';
        if (pool != contract::PoolEngines) {
            for (const char* c = ",\"id\":"; *c;) {
                text[n++] = *c++;
            }
            n = putNumber(text, n,
                          s.number + (pool == contract::PoolPlayers ? kPlayerCatalogOffset : 0));
        }
        for (const char* c = ",\"default_params\":["; *c;) {
            text[n++] = *c++;
        }
        for (u32 i = 0; i < 8; ++i) {
            n = putNumber(text, n, s.params[i]);
            text[n++] = i < 7 ? ',' : ']';
        }
        text[n++] = '}';
    }
    return n;
}
/// db2's read of content/op1_factory.json (8d4e06e4, read_json 8c042490): see catalogSplice.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
u32 sdkLoaderFactoryJson(const char* path, void* out)
{
    char* text = nullptr;
    u32 n = 0;
    u32 listed = 0;
    if (contentSlots()) {
        for (u32 k = 0; k < slot_count; ++k) {
            contentScan(k), listed += slots[k].listed;
        }
        text = listed ? static_cast<char*>(heapTake(listed * 128)) : nullptr;
    }
    for (u32 list = 0; list < kLists; ++list) {
        catalog_text[list] = text + n;
        if (text) {
            n = putEntries(text, n, list);
        }
        catalog_part[list] = static_cast<u32>(text + n - catalog_text[list]);
    }
    catalog_bytes = n;
    catalog_file = nullptr;
    catalog_spliced = false;
    catalog_on = n != 0;
    const u32 result = stock<u32(const char*, void*)>(OPXY_STOCK(8c042490))(path, out);
    catalog_on = false;
    if (text) {
        heapGive(text);
    }
    emit(put(put(put(0, "catalog entries=", listed), " bytes=", n), catalog_spliced ? " spliced"
                                                                    : n             ? " not spliced"
                                                                                    : ""));
    return result;
}
