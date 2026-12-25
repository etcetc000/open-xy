/// @file
/// @brief The engine chooser's list: loaded machines' entries added to content/op1_factory.json
/// while stock reads it.
#pragma once

#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadPackage.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// The engine chooser: stock reads content/op1_factory.json once at boot (db2, 8d4e06e4) and keeps
// the parsed tree. While that read runs (sdkLoaderFactoryJson), the size and read hooks give it the
// file with each listed slot's entry added at the end of "engine_types", as the managers' extended
// file had it:
// `,{"type":"<name>","default_params":[...]}`. An aux-only mod (no presets/<id>/default.json) has
// none.
/// Each list's entries to add, in a temporary block that lasts as long as stock's read.
const char* catalog_text;
/// The bytes of all of them, which the file's size grows by.
u32 catalog_bytes;
/// The open op1_factory.json, while the entries are being added.
File* catalog_file;
/// @var catalog_on
/// Stock is reading op1_factory.json and there are entries to add.
/// @var catalog_spliced
/// Every list was found and has its entries.
bool catalog_on, catalog_spliced;
/// Inserts the entries before the `]` that closes "engine_types" in to[0, n), the text after it
/// moved up; when there is none, they are left out and spaces keep the length.
/// @param to The file's text, with room for catalog_bytes after it.
/// @param n Its bytes.
void catalogSplice(char* to, u32 n)
{
    const char* const key = "\"engine_types\"";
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
    catalog_spliced = found;
    if (!found) {
        for (u32 i = 0; i < catalog_bytes; ++i) {
            to[n + i] = ' ';
        }
        return;
    }
    for (u32 i = n; i-- > at;) {
        to[i + catalog_bytes] = to[i];
    }
    for (u32 i = 0; i < catalog_bytes; ++i) {
        to[at + i] = catalog_text[i];
    }
}
} // namespace
