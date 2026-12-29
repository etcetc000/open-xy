/// @file
/// One board packet carries one row. Publish its three queue entries together.
#include "../runtime/Barrier.hpp"
#include "../runtime/CodeCache.hpp"
#include "MultiLfoInternal.hpp"

namespace opxy {
namespace platform {
namespace multi_lfo {

/// Header includes a version, track number and the presence of visible controls.
constexpr u32 kHead = 4;
/// Per oscillator, one flag byte and up to eight little-endian words.
constexpr u32 kUnit = 1 + 4 * words;
/// One packet fits in the verified 249-byte board payload.
constexpr u32 kFrame = kHead + lfos * kUnit;
static_assert(kFrame <= 249, "board packet");

/// @param t Valid track.
/// @param withStock Include the visible oscillator at a stock pattern refresh.
/// @param overrideFront Optional visible controls after linked step routing.
void dispatchRow(u32 t, bool withStock, const Settings* overrideFront)
{
    const u32 bit = 1u << t;
    withStock = withStock || overrideFront || (linkedFront & bit);
    linkedFront = overrideFront ? linkedFront | bit : linkedFront & ~bit;
    unsigned char packet[kFrame];
    packet[0] = 'L';
    packet[1] = 1;
    packet[2] = static_cast<unsigned char>(t);
    packet[3] = withStock ? 1 : 0;
    Settings front = {};
    if (withStock) {
        if (overrideFront) {
            front = *overrideFront;
        } else {
            readStock(t, front);
        }
        if (!validSettings(t, front)) {
            packet[3] = withStock = false;
        }
    }
    const Settings* row = (locked & (1u << t)) ? effective[t] : slots_gui[t];
    u32 at = kHead;
    for (u32 c = 0; c < (withStock ? lfos : copies); ++c) {
        const Settings& s = c == copies ? front : row[c];
        packet[at++] = static_cast<unsigned char>(flags(s));
        for (i32 control : s.words) {
            const u32 v = static_cast<u32>(control);
            writeHalf(packet + at, v);
            writeHalf(packet + at + 2, v >> 16);
            at += 4;
        }
        if (c < copies) {
            refresh_mask.mark(t, c);
            dirty.remove(t * copies + c);
        }
    }
    idle_ticks = 0;
    boundaries &= ~(1u << t);
    switched &= ~(1u << t);
    sendFrame(packet, at);
}

namespace {
/// @param t Destination track.
/// @param at Start of three unpublished slots or a complete superseded row.
/// @param row Validated payload in background order with optional front.
/// @param front Whether the packet updates the visible oscillator.
/// @param replace Preserve a pending front when replacing just its background.
void writeRow(u32 t, u32 at, const Settings* row, bool front, bool replace)
{
    for (u32 c = 0; c < copies; ++c) {
        Change& change = pending[t][(at + c) % kPending];
        change.swap = false;
        if (!replace || c) {
            change.boundary = nullptr;
        }
        change.slot = c;
        change.next = row[c];
    }
    if (front) {
        Change& first = pending[t][at % kPending];
        first.stock = row[copies];
        // The consumer cannot release the second entry until the first is applied.
        Settings& before = pending[t][(at + 1) % kPending].stock;
        readAudioFront(t, before);
        first.boundary = &before;
    }
    barrier();
    gates[t].produced = at + copies;
}
} // namespace

/// @param data Payload including the row header.
/// @param bytes Number of payload bytes.
/// @return Whether every entry was valid. No partial row can be consumed.
bool receiveFrame(const unsigned char* data, u32 bytes)
{
    if (!on || !data || bytes < kHead || data[0] != 'L' || data[1] != 1 || data[2] >= tracks ||
        data[3] > 1 || bytes != kHead + (copies + data[3]) * kUnit) {
        return false;
    }
    const u32 t = data[2];
    Settings row[lfos];
    for (u32 c = 0; c < copies + data[3]; ++c) {
        Settings& s = row[c];
        const unsigned char* p = data + kHead + static_cast<__SIZE_TYPE__>(c) * kUnit;
        s.on = p[0] & 1;
        s.type = p[0] >> 1;
        ++p;
        for (i32& value : s.words) {
            value = static_cast<i32>(half(p) | (half(p + 2) << 16));
            p += 4;
        }
        if (!validSettings(t, s)) {
            return false;
        }
    }
    AudioGate& gate = gates[t];
    const u32 at = gate.produced;
    if (at - gate.consumed > kPending - copies) {
        // Only another complete row can occupy the reserved tail. Recheck
        // after excluding the local renderer, which may have drained it.
        InterruptsMasked guard;
        const bool replace = at - gate.consumed > kPending - copies;
        writeRow(t, replace ? at - copies : at, row, data[3] != 0, replace);
    } else {
        writeRow(t, at, row, data[3] != 0, false);
    }
    for (u32 c = 0; c < copies; ++c) {
        queued[t][c] = row[c];
    }
    return true;
}

/// @param t Stock track receiving a new pattern.
void refreshTrack(u32 t)
{
    if (!room || t >= tracks) {
        return;
    }
    const Turn turn(Turn::Never);
    if (turn) {
        refreshNow(t);
        return;
    }
    const InterruptsMasked masked; // as a step below
    lateRefresh = lateRefresh | (1u << t);
}

/// The same, for a caller that has the state.
/// @param t Stock track receiving a new pattern.
void refreshNow(u32 t)
{
    if (!synchronize()) {
        return;
    }
    if (boundaries & (1u << t)) {
        dispatchRow(t, view.count[t] != 0);
    }
}

namespace {
/// @param t Track whose linked sound supplies the current settings.
/// @param number Logical oscillator from the scene's own pattern.
/// @return Physical copy on the sound, or copies for the native editor.
u32 soundSlot(u32 t, u32 number)
{
    for (u32 c = 0; c < copies; ++c) {
        if (holders[t][c] == number) {
            return c;
        }
    }
    return copies;
}
} // namespace

/// @param t Track at note start.
/// @param position Stock ticks, 480 per step.
void step(u32 t, u32 position)
{
    if (!room || t >= tracks) {
        return;
    }
    const Turn turn(Turn::Never);
    if (turn) {
        stepNow(t, position);
        return;
    }
    // The task that has the state runs it as it gives the state back (endTurn).
    const InterruptsMasked masked;
    lateAt[t] = position;
    late = late | (1u << t);
}

/// The same, for a caller that has the state.
/// @param t Track at note start.
/// @param position Stock ticks, 480 per step.
void stepNow(u32 t, u32 position)
{
    if (!room || t >= tracks || (!room->automation.size() && !locked && !boundaries && view.count[t] <= 1)) {
        return;
    }
    if (!synchronize() || !view.count[t]) {
        return;
    }
    const u32 scene = view.selected[t];
    const u32 id = rowId(t, scene);
    const u32 bit = 1u << t;
    // Scene locks stay in the sequence's original order. A linked sound can
    // have a different page selected and a different order of hidden copies.
    const bool linked = view.current[t] != scene;
    const unsigned char* order = room->rows[t][scene].data;
    const bool saved = linked && validOrder(order);
    const u32 native = linked ? soundSlot(t, saved ? order[0] : 0) : copies;
    unsigned char* pattern = native < copies ? patternData(t, scene) : nullptr;
    if (!room->automation.count(id) && !(locked & bit) && !pattern) {
        if (boundaries & bit) {
            dispatchRow(t, false);
        }
        return;
    }
    Settings front = {};
    bool replaceFront = false;
    const u32 k = (position + 240u) / 480u;
    const bool before = (locked & bit) != 0;
    locked &= ~bit;
    if (k < kSteps && stepAllowed(t, k)) {
        for (u32 c = 0; c < copies; ++c) {
            effective[t][c] = slots_gui[t][c];
        }
        if (native < copies) {
            readStock(t, front);
        }
        if (native < copies && pattern) {
            const u32 mask = lockMask(pattern, k);
            for (u32 i = 0; i < settingWords(t); ++i) {
                if (!(mask & (1u << i))) {
                    continue;
                }
                const i32 value = static_cast<i32>(half(lockWord(pattern, k, i)) << 16);
                if (t >= instruments && i != 1 && value < 0) {
                    continue;
                }
                effective[t][native].words[i] = value;
                // Undo stock's application of this lock to a different LFO.
                replaceFront = true;
                locked |= bit;
            }
        }
        u32 lo = room->automation.base[id];
        u32 hi = room->automation.base[id + 1];
        while (lo < hi) {
            const u32 mid = (lo + hi) >> 1;
            if ((static_cast<u32>(room->automation.fields[mid].key) >> 5) < k) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        for (u32 i = lo; i < room->automation.base[id + 1]; ++i) {
            const Field& entry = room->automation.fields[i];
            if ((static_cast<u32>(entry.key) >> 5) != k) {
                break;
            }
            const u32 c = (entry.key >> 3) & 3;
            const u32 w = entry.key & 7;
            const i32 value = static_cast<i32>(static_cast<u32>(entry.value) << 16);
            if (t >= instruments && w != 1 && value < 0) {
                continue;
            }
            const u32 number = saved ? order[1 + c * (3 + 4 * words)] : kHolders[c];
            const u32 target = linked ? soundSlot(t, number) : c;
            if (target < copies) {
                effective[t][target].words[w] = value;
            } else {
                front.words[w] = value;
                replaceFront = true;
            }
            locked |= bit;
        }
    }
    if (before || ((boundaries | locked) & bit)) {
        dispatchRow(t, false, replaceFront ? &front : nullptr);
    }
}

} // namespace multi_lfo
} // namespace platform
} // namespace opxy
