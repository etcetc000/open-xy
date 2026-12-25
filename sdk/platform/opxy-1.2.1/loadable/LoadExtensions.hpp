/// @file
/// @brief An extension's placed record, checked for its row, and the note of those left out.
#pragma once

#include <opxy/extension/SampleStudio.hpp>

#include "../../common/extension/ExtensionRecord.hpp"
#include "../drum/DrumlinePage.hpp"
#include "LoadContract.hpp"

namespace opxy::platform::contract {
/// The reason a mod is left out for one that already has what it claims (tooling/loadable/xymod.py
/// REASONS).
inline constexpr u32 kConflict = 29;
/// Take a placed extension's record from its part and hold its row in the extension table. The
/// record must be the package's (its kind and ID) and point only into its part. Return 0 with
/// `held` set, 13 for a record this base can't run, or kConflict with the other extension's ID in
/// `need` (32 bytes).
/// @param row The extension's row in the table.
/// @param id The package's ID.
/// @param at The record's address.
/// @param first The part's first address.
/// @param end The address past its image.
/// @param held Set to the record once the row is held.
/// @param need Set to the other extension's ID.
/// @return 0, 13 or kConflict.
static u32 holdExtension(u32 row, const char* id, u32 at, u32 first, u32 end,
                         const ExtensionRecord*& held, char* need)
{
    const auto inside = [first, end](const void* p, u32 bytes) {
        const u32 from = static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(p));
        return from % 4 == 0 && from >= first && from <= end && bytes <= end - from;
    };
    const auto named = [first, end](const char* p) { // a name of at most 63 characters
        const u32 from = static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(p));
        for (u32 i = 0; from >= first && from < end && i < end - from && i < 64; ++i) {
            if (!p[i]) {
                return true;
            }
        }
        return false;
    };
    const auto placedMaster = [&](const master_processor::Registration* m) {
        if (!inside(m, sizeof *m) || !inside(m->processor, sizeof *m->processor) ||
            !inside(m->display, sizeof *m->display) || !named(m->id) ||
            !named(m->processor->label) || m->parameterCount > parameter_slots ||
            !inside(m->parameters, m->parameterCount * sizeof *m->parameters)) {
            return false;
        }
        for (u32 i = 0; i < m->parameterCount; ++i) {
            if (!named(m->parameters[i].id) || !named(m->parameters[i].label)) {
                return false;
            }
        }
        return true;
    };
    const auto placedPage = [&](const DrumlinePage* page) {
        if (!inside(page, sizeof *page) || !page->tag || page->tag >> 16 ||
            !inside(page->processor, sizeof *page->processor) || !page->count ||
            page->count > drumline::max_parameters ||
            !inside(page->parameters, page->count * sizeof *page->parameters)) {
            return false;
        }
        for (u32 i = 0; i < page->count; ++i) {
            const DrumlinePageParameter& p = page->parameters[i];
            if (!named(p.label) || p.count < 2 || p.count > 32 || p.neutral >= p.count ||
                p.role > kDrumlineSend2 || p.bits > 5 || p.shift + p.bits > 16 ||
                !inside(static_cast<const void*>(p.choices), p.count * sizeof *p.choices)) {
                return false;
            }
            for (u32 c = 0; c < p.count; ++c) {
                if (!named(p.choices[c])) {
                    return false;
                }
            }
        }
        return true;
    };
    const auto placedStudio = [&](const studio::Editor* editor, const studio::Player* player) {
        if (!inside(editor, sizeof *editor) || !inside(player, sizeof *player)) {
            return false;
        }
        // Every callback is set: a table is its callbacks alone.
        static_assert(sizeof *editor == 4 * sizeof(void*) && sizeof *player == 6 * sizeof(void*),
                      "");
        const auto* const keys = reinterpret_cast<const void* const*>(editor);
        const auto* const sound = reinterpret_cast<const void* const*>(player);
        bool set = true;
        for (u32 i = 0; i < 4; ++i) {
            set &= inside(keys[i], 1);
        }
        for (u32 i = 0; i < 6; ++i) {
            set &= inside(sound[i], 1);
        }
        return set;
    };
    const auto* const record =
        reinterpret_cast<const ExtensionRecord*>(static_cast<__UINTPTR_TYPE__>(at));
    if (!inside(record, sizeof *record) || record->kind != extension_kind ||
        !inside(record->hooks, sizeof *record->hooks) ||
        (record->motion &&
         (!inside(record->motion, sizeof *record->motion) ||
          (record->motion->monitor_text &&
           !inside(record->motion->monitor_text, sizeof *record->motion->monitor_text)))) ||
        (record->live && (!inside(record->live, sizeof *record->live) ||
                          (record->live->controls &&
                           !inside(record->live->controls, sizeof *record->live->controls)))) ||
        (record->master && !placedMaster(record->master)) ||
        (record->page && !placedPage(record->page)) ||
        ((record->editor || record->player) && !placedStudio(record->editor, record->player)) ||
        (record->artwork && !named(record->artwork)) || !named(record->id)) {
        return 13;
    }
    for (u32 i = 0; record->id[i] || id[i]; ++i) {
        if (record->id[i] != id[i]) {
            return 13;
        }
    }
    const char* other;
    if (sdkExtensionsHold(row, record, &other)) {
        held = record;
        return 0;
    }
    for (u32 i = 0; other && other[i] && i < 31; ++i) {
        need[i] = other[i];
        need[i + 1] = 0;
    }
    return other ? kConflict : 13;
}

/// The one line about a start's extensions that did not load, as long as stock's popup takes (31
/// characters).
struct ExtensionNote {
    /// The line, 32 bytes with its NUL.
    char* text;
    u32 count; ///< Those added.
    u32 used;  ///< The line's length.
    /// Add one: "<id>: <message>" while it is alone, then "<n> extensions off".
    /// @param id The extension's ID.
    /// @param message What its reason says.
    /// @param detail What the message is about, or an empty text.
    void add(const char* id, const char* message, const char* detail)
    {
        used = 0;
        if (++count == 1) {
            put(id);
            put(": ");
            put(message);
            put(*detail ? " " : "");
            put(detail);
            return;
        }
        const char digits[] = {static_cast<char>('0' + count / 100),
                               static_cast<char>('0' + count / 10 % 10),
                               static_cast<char>('0' + count % 10), 0};
        put(digits + (count < 10 ? 2 : count < 100 ? 1 : 0));
        put(" extensions off");
    }

    /// Append a text, as far as the line has room.
    /// @param from The text.
    void put(const char* from)
    {
        while (*from && used < 31) {
            text[used++] = *from++;
        }
        text[used] = 0;
    }
};
} // namespace opxy::platform::contract
