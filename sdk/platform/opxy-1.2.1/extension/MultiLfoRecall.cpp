/// @file
/// Checkpoint transactions and sound-only edits on the GUI role.
#include "../runtime/Barrier.hpp"
#include "MultiLfoInternal.hpp"

namespace opxy {
namespace platform {
namespace multi_lfo {

/// @param out Destination in the checkpoint's own bounded snapshot.
/// @return False when stock is changing the open project.
bool capture(Snapshot& out)
{
    const Turn turn(Turn::Short);
    if (!turn || !synchronize()) {
        return false;
    }
    out.size = encodeBank(out.data, &out.pool);
    if (!out.size) {
        out.size = mask_bytes;
    }
    return true;
}

namespace {
/// Operation on the references covered by one checkpoint.
enum class Action {
    Check,   ///< Test capacity without replacing rows.
    Compare, ///< Compare affected rows and locks.
    Apply,   ///< Replace the preflighted rows.
};

/// @param saved Snapshot produced by capture.
/// @param masks One mask per track, including linked sounds.
/// @param action Preflight, compare or commit.
/// @return Whether the requested operation succeeded.
bool checkpointRows(const Snapshot& saved, const u32* masks, Action action)
{
    if (!synchronize() || !completeBank(saved.data, saved.size, save_version)) {
        return false;
    }
    for (u32 t = 0; t < tracks; ++t) {
        remember(t);
    }
    const unsigned char* row = saved.data + mask_bytes;
    const unsigned char* entry = saved.data + prefixSize(saved.data);
    const unsigned char* end = saved.data + saved.size;
    u32 budget = room->automation.size();
    if (action == Action::Apply) {
        // Release all replaced rows first. Preflight checked their combined size.
        for (u32 id = 0; id < tracks * patterns; ++id) {
            if (masks[id / patterns] & (1u << (id % patterns))) {
                room->automation.replace(id, nullptr, 0);
            }
        }
    }
    for (u32 id = 0; id < tracks * patterns; ++id) {
        const u32 t = id / patterns;
        const u32 i = id % patterns;
        const bool present = saved.data[id / 8] & (1u << (id % 8));
        const u32 n = entry < end && entry[0] == id ? half(entry + 1) : 0;
        if (masks[t] & (1u << i)) {
            PatternRow& target = room->rows[t][i];
            if (action == Action::Check) {
                budget = budget - room->automation.count(id) + n;
            } else if (action == Action::Compare) {
                if (target.zero != saved.pool.get(id) || room->automation.count(id) != n) {
                    return false;
                }
                for (u32 k = 0; k < track_bytes; ++k) {
                    if (target.data[k] != (present ? row[k] : 0)) {
                        return false;
                    }
                }
                for (u32 k = 0; k < n; ++k) {
                    const Field& f = room->automation.fields[room->automation.base[id] + k];
                    const u32 offset = 3 + k * 4;
                    if (f.key != half(entry + offset) || f.value != half(entry + offset + 2)) {
                        return false;
                    }
                }
            } else {
                for (u32 k = 0; k < track_bytes; ++k) {
                    target.data[k] = present ? row[k] : 0;
                }
                target.zero = present ? static_cast<unsigned char>(saved.pool.get(id)) : 0;
                if (n) {
                    decodeFields(entry + 3, n);
                    room->automation.replace(id, room->scratch, n);
                }
                if (i == view.current[t]) {
                    restore(t, target.data, target.zero);
                }
            }
        }
        if (present) {
            row += track_bytes;
        }
        if (n) {
            entry += 3 + n * 4;
        }
    }
    return action != Action::Check || budget <= lock_limit;
}

} // namespace

/// @param saved Stored checkpoint.
/// @param masks Affected patterns.
/// @return Whether the retained settings and hidden locks match.
bool compare(const Snapshot& saved, const u32* masks)
{
    const Turn turn(Turn::Short);
    return turn && checkpointRows(saved, masks, Action::Compare);
}
/// @param saved Stored checkpoint.
/// @param masks Affected patterns.
/// @return Whether the complete restore will fit.
bool canRestore(const Snapshot& saved, const u32* masks)
{
    const Turn turn(Turn::Short);
    return turn && checkpointRows(saved, masks, Action::Check);
}
/// @param saved Validated checkpoint.
/// @param masks Affected patterns after stock has restored its scene assignments.
void recall(const Snapshot& saved, const u32* masks)
{
    const Turn turn(Turn::Always); // stock's part of the recall is done
    if (turn && checkpointRows(saved, masks, Action::Check)) {
        forgetDisplay();
        checkpointRows(saved, masks, Action::Apply);
    }
}

/// @param track Track being exported.
/// @param row Selection and three background slots accompanying stock's own preset.
/// @return The four explicit type-zero assignments from the same turn, or zero on failure.
u32 exportSound(u32 track, unsigned char* row)
{
    if (track < tracks && synchronize()) {
        encodeRow(track, row);
        return assignedZero[track] & 15u;
    }
    return 0;
}

/// @param t Destination track.
/// @param row Controls accompanying the incoming stock sound, or null for a stock preset.
/// @param assigned Optional low four bits in the incoming sound's logical slot order.
void importSound(u32 t, const unsigned char* row, u32 assigned)
{
    if (t >= tracks || !synchronize() || !view.count[t]) {
        return;
    }
    const u32 index = view.current[t];
    const bool valid = row && validOrder(row);
    const u32 next = valid ? row[0] : 0;
    assigned = valid ? assigned & 15u : 0;
    // Sound changes keep the destination's automation on the same logical LFOs.
    if (next != visible[t]) {
        for (u32 c = 0; c < copies; ++c) {
            if (holders[t][c] != next) {
                continue;
            }
            if (exchangeLocks(t, index, c)) {
                holders[t][c] = visible[t];
                visible[t] = static_cast<unsigned char>(next);
            }
            break;
        }
    }
    Settings incoming[lfos] = {};
    if (valid) {
        const unsigned char* p = row + 1;
        for (u32 c = 0; c < copies; ++c) {
            Settings s = {};
            const u32 lfo = *p++;
            p = readSettings(p, s);
            if (validSettings(t, s)) {
                incoming[lfo] = s;
            } else {
                // A rejected copy must not become a silent, assigned Tremolo.
                assigned &= ~(1u << lfo);
            }
        }
    }
    // A preset or sound paste cannot cancel the incoming stock controls.
    // If the lock pool prevented a swap, put the incoming front on the
    // current page and exchange the two affected identities in the import.
    if (visible[t] != next) {
        incoming[next] = incoming[visible[t]];
        if (((assigned >> next) ^ (assigned >> visible[t])) & 1u) {
            assigned ^= (1u << next) | (1u << visible[t]);
        }
    }
    assignedZero[t] = static_cast<unsigned char>(assigned);
    for (u32 c = 0; c < copies; ++c) {
        set(t, c, incoming[holders[t][c]]);
    }
    locked &= ~(1u << t);
    boundaries |= 1u << t;
    forgetDisplay();
}

/// @param t Track number.
/// @param index Pattern selected by the sound copy.
/// @param paste True when stock has pasted the sound.
void soundClipboard(u32 t, u32 index, bool paste)
{
    if (t >= tracks || !synchronize()) {
        return;
    }
    if (missedSound) {
        missedSound = false;
        soundSource = tracks;
    }
    if (paste) {
        if (soundSource < tracks && (soundSource < instruments) == (t < instruments)) {
            importSound(t, sound.data, sound.zero);
        }
    } else if (index < view.count[t]) {
        remember(t);
        sound = room->rows[t][index];
        soundSource = t;
    }
}

} // namespace multi_lfo
} // namespace platform
} // namespace opxy
