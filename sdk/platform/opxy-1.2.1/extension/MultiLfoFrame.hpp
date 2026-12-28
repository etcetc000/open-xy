/// @file
/// One board packet carries one row. Publish its three queue entries together.
#pragma once

namespace {
/// Header includes a version, track number and the presence of visible controls.
constexpr u32 kHead = 4;
/// Per oscillator, one flag byte and up to eight little-endian words.
constexpr u32 kUnit = 1 + 4 * words;
/// One packet fits in the verified 249-byte board payload.
constexpr u32 kFrame = kHead + lfos * kUnit;
static_assert(kFrame <= 249, "board packet");

/// @param t Valid track.
/// @param withStock Include the visible oscillator at a stock pattern refresh.
void dispatchRow(u32 t, bool withStock)
{
    unsigned char packet[kFrame];
    packet[0] = 'L';
    packet[1] = 1;
    packet[2] = static_cast<unsigned char>(t);
    packet[3] = withStock ? 1 : 0;
    Settings front = {};
    if (withStock) {
        readStock(t, front);
        if (!validSettings(t, front)) packet[3] = withStock = false;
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
} // namespace

/// @param data Payload including the row header.
/// @param bytes Number of payload bytes.
/// @return Whether every entry fit and was valid. No partial row can be consumed.
bool receiveFrame(const unsigned char* data, u32 bytes)
{
    if (!data || bytes < kHead || data[0] != 'L' || data[1] != 1 ||
        data[2] >= tracks || data[3] > 1 || bytes != kHead + (copies + data[3]) * kUnit)
        return false;
    const u32 t = data[2];
    AudioGate& gate = gates[t];
    const u32 at = gate.produced;
    if (at - gate.consumed > kPending - copies) return false;
    for (u32 c = 0; c < copies + data[3]; ++c) {
        Change& change = pending[t][(at + (c == copies ? 0 : c)) % kPending];
        if (c != copies) {
            change.swap = false;
            change.boundary = c == 0 && data[3];
            change.slot = c;
        }
        Settings& s = c == copies ? change.stock : change.next;
        const unsigned char* p = data + kHead + c * kUnit;
        s.on = p[0] & 1;
        s.type = p[0] >> 1;
        ++p;
        for (i32& value : s.words) {
            value = static_cast<i32>(half(p) | (half(p + 2) << 16));
            p += 4;
        }
        if (!validSettings(t, s)) return false;
    }
    for (u32 c = 0; c < copies; ++c) queued[t][c] = pending[t][(at + c) % kPending].next;
    barrier();
    gate.produced = at + copies;
    return true;
}

/// @param t Stock track receiving a new pattern.
void refreshTrack(u32 t)
{
    if (t >= tracks || !synchronize()) return;
    if (boundaries & (1u << t)) dispatchRow(t, view.count[t] != 0);
}

/// @param t Track at note start.
/// @param position Stock ticks, 480 per step.
void step(u32 t, u32 position)
{
    if (t >= tracks || (automation.size() == 0 && !locked && !boundaries)) return;
    if (!synchronize() || !view.count[t]) return;
    const u32 id = rowId(t, view.selected[t]);
    const u32 bit = 1u << t;
    if (automation.count(id) == 0 && !(locked & bit)) {
        if (boundaries & bit) dispatchRow(t, false);
        return;
    }
    const u32 k = (position + 240u) / 480u;
    const bool before = (locked & bit) != 0;
    locked &= ~bit;
    if (k < kSteps && automation.count(id) && stepAllowed(t, k)) {
        for (u32 c = 0; c < copies; ++c) effective[t][c] = slots_gui[t][c];
        u32 lo = automation.base[id], hi = automation.base[id + 1];
        while (lo < hi) {
            const u32 mid = (lo + hi) >> 1;
            if ((static_cast<u32>(automation.fields[mid].key) >> 5) < k) lo = mid + 1;
            else hi = mid;
        }
        for (u32 i = lo; i < automation.base[id + 1]; ++i) {
            const Field& entry = automation.fields[i];
            if ((static_cast<u32>(entry.key) >> 5) != k) break;
            const u32 c = (entry.key >> 3) & 3, w = entry.key & 7;
            const i32 value = static_cast<i32>(static_cast<u32>(entry.value) << 16);
            if (t >= instruments && w != 1 && value < 0) continue;
            effective[t][c].words[w] = value;
            locked |= bit;
        }
    }
    if (before || ((boundaries | locked) & bit)) dispatchRow(t, false);
}
