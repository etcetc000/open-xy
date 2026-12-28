/// @file Four LFOs on the GUI and audio roles, linked only with multi_lfo.
#include "../runtime/Barrier.hpp"
#include "MultiLfo.hpp"

namespace opxy {
namespace platform {
namespace multi_lfo {
// Audio role only. The assembly gates read one row per stock track.
// Only the receiver advances
// produced. Only the renderer changes active and consumed at block start.
struct alignas(16) AudioGate {
    u32 active;
    volatile u32 produced;
    volatile u32 consumed;
    u32 routes; // one bit per copy in each pass's nibble
};
static_assert(sizeof(AudioGate) == 16 && __builtin_offsetof(AudioGate, produced) == 4 &&
                  __builtin_offsetof(AudioGate, consumed) == 8,
              "multi_lfo_hooks.s gate layout");
AudioGate gates[tracks] __asm__("sdk_multi_lfo_gates");

namespace {
// GUI role.
Settings slots_gui[tracks][copies];
// The LFO stock's storage holds, and the LFO each slot holds.
unsigned char visible[tracks];
const unsigned char kHolders[copies] = {1, 2, 3};
unsigned char holders[tracks][copies] = {
    {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3},
    {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3},
};
// One set per bank of eight. No 64-bit shifts or helper calls on the DSP.
struct Slots {
    u32 bank[2];
    void mark(u32 t, u32 c)
    {
        bank[t / 8] |= 1u << ((t % 8) * copies + c);
    }
    bool has(u32 i) const
    {
        return bank[i / 24] & (1u << (i % 24));
    }
    bool any() const
    {
        return bank[0] || bank[1];
    }
    void remove(u32 i)
    {
        bank[i / 24] &= ~(1u << (i % 24));
    }
};
Slots dirty;
u32 sequence;
// Both roles start with zero copies. Once a slot has carried settings, keep
// retrying it even after a mute or project clear: the last edit can be lost.
// Never-used slots need no idle traffic. Each slot still gets its turn within
// tracks * copies * kRefreshTicks idle ticks.
Slots refresh_mask;
const u32 kRefreshTicks = 4;
u32 idle_ticks, refresh_next;
// The last load's section. Stock loads every project into one buffer, so a
// load is told apart by its count, not by the project's address.
unsigned char loaded_bytes[save_bytes > v1_bytes ? save_bytes : v1_bytes];
u32 loaded_count, loaded_version;
bool loading;
u32 loads, adopted;

// Audio role: the copies the render runs, and each track's pending changes.
// The B3 receiver (the audio role's message task) adds them, the render takes
// them: one writer and one reader per ring.
Settings copies_audio[tracks][copies];
// Receiver only. The last successful enqueue is also the eventual value
// after the FIFO drains. Never inspect the renderer's live copy here.
Settings queued[tracks][copies];
const u32 kPending = 8;
Change pending[tracks][kPending];
// The transaction being received.
Change staged;
u32 staged_track, staged_sequence, staged_mask, staged_full;
bool staging;

const Settings kOff = {};
bool inRange(u32 track, u32 slot)
{
    return track < tracks && slot < copies;
}
bool same(const Settings& a, const Settings& b)
{
    if (a.on != b.on || a.type != b.type) {
        return false;
    }
    for (u32 i = 0; i < words; ++i) {
        if (a.words[i] != b.words[i]) {
            return false;
        }
    }
    return true;
}
u32 readWord(const unsigned char* p)
{
    return static_cast<u32>(p[0]) | static_cast<u32>(p[1]) << 8 | static_cast<u32>(p[2]) << 16 |
           static_cast<u32>(p[3]) << 24;
}
const unsigned char* readSettings(const unsigned char* p, Settings& s)
{
    s.on = p[0] ? 1 : 0;
    s.type = p[1];
    for (u32 i = 0; i < words; ++i) {
        s.words[i] = static_cast<i32>(readWord(p + 2 + sizeof(i32) * i));
    }
    return p + 2 + sizeof(i32) * words;
}
u32 flags(const Settings& s)
{
    return (s.on ? 1u : 0u) | s.type << 1;
}
u32 nextSequence()
{
    return sequence = (sequence + 1) & 0x1fffffu;
}
// Edits send all words immediately. For retries, keep a single transaction
// open across quiet ticks. Any edit or swap starts a new transaction, so
// the receiver discards the unfinished one and never applies a partial copy.
void publish(u32 track, u32 slot, u32 first = 0, u32 end = words)
{
    const Settings& s = slots_gui[track][slot];
    if (first == 0) {
        if (!same(s, kOff)) {
            refresh_mask.mark(track, slot);
        }
        const u32 n = nextSequence();
        send(message_begin, static_cast<i32>(track | slot << 4 | n << 6));
        send(message_flags, static_cast<i32>(flags(s)));
    }
    for (u32 i = first; i < end; ++i) {
        send(message_word + i, s.words[i]);
    }
    if (end == words) {
        send(message_commit, static_cast<i32>(sequence));
    }
}
void publishSwap(u32 track, u32 slot, const Settings& next, const Settings& stock)
{
    refresh_mask.mark(track, slot);
    const u32 n = nextSequence();
    send(swap_begin, static_cast<i32>(track | slot << 4 | n << 6));
    send(swap_slot_flags, static_cast<i32>(flags(next)));
    for (u32 i = 0; i < words; ++i) {
        send(swap_slot_word + i, next.words[i]);
    }
    send(swap_stock_flags, static_cast<i32>(flags(stock)));
    for (u32 i = 0; i < words; ++i) {
        send(swap_stock_word + i, stock.words[i]);
    }
    send(swap_commit, static_cast<i32>(n));
}
bool pristine(const Settings& s)
{
    return same(s, kOff);
}
void resetTrack(u32 t)
{
    for (u32 c = 0; c < copies; ++c) {
        slots_gui[t][c] = kOff;
        holders[t][c] = kHolders[c];
    }
    visible[t] = 0;
}
// A version-2 track: the LFO shown and the three slots' LFOs, each once.
bool validOrder(const unsigned char* p)
{
    if (p[0] >= lfos) {
        return false;
    }
    u32 seen = 1u << p[0];
    for (u32 c = 0; c < copies; ++c) {
        const u32 lfo = p[1 + c * (3 + 4 * words)];
        if (lfo >= lfos || (seen & (1u << lfo))) {
            return false;
        }
        seen |= 1u << lfo;
    }
    return true;
}
} // namespace

bool validType(u32 type)
{
    return type == 0 || type == 1 || type == 2 || type == 3 || type == 6;
}

u32 shown(u32 track)
{
    return track < tracks ? visible[track] : 0;
}
u32 holder(u32 track, u32 slot)
{
    return inRange(track, slot) ? holders[track][slot] : 0;
}
const Settings& get(u32 track, u32 slot)
{
    return inRange(track, slot) ? slots_gui[track][slot] : kOff;
}

bool set(u32 track, u32 slot, const Settings& settings)
{
    if (!inRange(track, slot) || !validType(settings.type)) {
        return false;
    }
    Settings next = settings;
    next.on = settings.on ? 1 : 0;
    Settings& s = slots_gui[track][slot];
    if (same(s, next)) {
        return true;
    }
    s = next;
    dirty.mark(track, slot);
    return true;
}

bool show(u32 track, u32 lfo)
{
    if (track >= tracks || lfo >= lfos) {
        return false;
    }
    if (visible[track] == lfo) {
        return true;
    }
    u32 slot = 0;
    while (slot < copies && holders[track][slot] != lfo) {
        ++slot;
    }
    if (slot == copies) {
        return false;
    }
    Settings leaving = {};
    readStock(track, leaving);
    leaving.on = leaving.on ? 1 : 0;
    // A slot holds only stock's own types.
    if (!validType(leaving.type)) {
        return false;
    }
    Settings target = slots_gui[track][slot];
    if (pristine(target)) {
        target = leaving;
        target.on = 0;
    }
    // The swap goes first: stock's messages for the target follow it in the
    // same queue, and the audio role sets each value only once.
    publishSwap(track, slot, leaving, target);
    slots_gui[track][slot] = leaving;
    // The slot is published again as a copy on the next tick: the same value if
    // the swap arrived, and the slot's right LFO if a full queue lost it. The
    // refresh then starts at this slot, so it goes once more a few ticks later,
    // in a quieter frame.
    dirty.mark(track, slot);
    refresh_next = track * copies + slot;
    holders[track][slot] = static_cast<unsigned char>(visible[track]);
    visible[track] = static_cast<unsigned char>(lfo);
    loadStock(track, target);
    return true;
}

void clear()
{
    for (u32 t = 0; t < tracks; ++t) {
        resetTrack(t);
    }
    // Never-used slots are already silent on both processors. Do not fill
    // the queue with 48 empty transactions as the first project opens.
    dirty = refresh_mask;
}

void loadBegin()
{
    loading = true;
    loaded_count = 0;
}
void loadByte(u32 byte)
{
    if (!loading) {
        return;
    }
    if (loaded_count < sizeof(loaded_bytes)) {
        loaded_bytes[loaded_count] = static_cast<unsigned char>(byte);
    }
    ++loaded_count;
}
void loadEnd(u32 version, bool loaded)
{
    if (!loading) {
        return;
    }
    loading = false;
    if (!loaded) {
        return;
    }
    loaded_version = (version == 1 && loaded_count == v1_bytes) ||
                             (version == 2 && loaded_count == v2_bytes) ||
                             (version == save_version && loaded_count == save_bytes)
                         ? version
                         : 0;
    ++loads;
}

void tick()
{
    if (adopted != loads) {
        adopted = loads;
        clear();
        const unsigned char* p = loaded_bytes;
        if (loaded_version == 1) {
            // Saved by multi-lfo-001: LFO 1 in stock's storage, slot c holding LFO c + 2.
            for (u32 t = 0; t < instruments; ++t) {
                for (u32 c = 0; c < copies; ++c) {
                    Settings s = {};
                    p = readSettings(p, s);
                    // An unknown type keeps that copy off.
                    if (validType(s.type)) {
                        set(t, c, s);
                    }
                }
            }
        } else if (loaded_version == 2 || loaded_version == save_version) {
            const u32 count = loaded_version == 2 ? instruments : tracks;
            for (u32 t = 0; t < count; ++t, p += track_bytes) {
                // A track whose LFO order does not add up keeps LFO 1 shown, its copies off.
                if (!validOrder(p)) {
                    continue;
                }
                visible[t] = p[0];
                const unsigned char* q = p + 1;
                for (u32 c = 0; c < copies; ++c) {
                    holders[t][c] = q[0];
                    Settings s = {};
                    q = readSettings(q + 1, s);
                    if (validType(s.type)) {
                        set(t, c, s);
                    }
                }
            }
        }
    }
    if (dirty.any()) {
        idle_ticks = 0;
        for (u32 sent = 0; dirty.any() && sent < 2; ++sent) {
            u32 i = 0;
            while (!dirty.has(i)) {
                ++i;
            }
            dirty.remove(i);
            publish(i / copies, i % copies);
        }
        return;
    }
    // Eleven messages in groups of 3, 3, 3 and 2. Include begin and flags
    // on the first tick and commit on the last. Keep the same retry period.
    const u32 boundary[kRefreshTicks + 1] = {0, 1, 4, 7, words};
    if (refresh_mask.has(refresh_next)) {
        publish(refresh_next / copies, refresh_next % copies, boundary[idle_ticks],
                boundary[idle_ticks + 1]);
    }
    if (++idle_ticks < kRefreshTicks) {
        return;
    }
    idle_ticks = 0;
    refresh_next = (refresh_next + 1) % (tracks * copies);
}

bool enabled()
{
    return true;
}

bool any()
{
    for (u32 t = 0; t < tracks; ++t) {
        if (visible[t]) {
            return true;
        }
        for (u32 c = 0; c < copies; ++c) {
            if (!same(slots_gui[t][c], kOff)) {
                return true;
            }
        }
    }
    return false;
}

void save(unsigned char* out)
{
    for (u32 t = 0; t < tracks; ++t) {
        *out++ = visible[t];
        for (u32 c = 0; c < copies; ++c) {
            const Settings& s = slots_gui[t][c];
            *out++ = holders[t][c];
            *out++ = static_cast<unsigned char>(s.on ? 1 : 0);
            *out++ = static_cast<unsigned char>(s.type);
            for (u32 i = 0; i < words; ++i) {
                const u32 w = static_cast<u32>(s.words[i]);
                for (u32 b = 0; b < 4; ++b) {
                    *out++ = static_cast<unsigned char>(w >> (8 * b));
                }
            }
        }
    }
}

bool receive(u32 id, i32 value)
{
    if (id < message_begin || id > swap_commit) {
        return false;
    }
    const u32 word = static_cast<u32>(value);
    if (id == message_begin || id == swap_begin) {
        staged = Change{};
        staged.swap = id == swap_begin;
        staged_track = word & 15u;
        staged.slot = (word >> 4) & 3u;
        staged_sequence = word >> 6;
        staged_mask = 0;
        // A copy: its flags and eight words. A swap: both settings' flags and words.
        staged_full = staged.swap ? 0x3ffffu : 0x1ffu;
        staging = value >= 0 && inRange(staged_track, staged.slot);
        return true;
    }
    if (!staging) {
        return true;
    }
    const bool swapMessage = id > message_commit;
    if (swapMessage != staged.swap) {
        staging = false;
        return true;
    }
    Settings& target = id >= swap_stock_flags && id < swap_commit ? staged.stock : staged.next;
    const u32 first = id >= swap_stock_flags ? swap_stock_flags
                      : swapMessage          ? swap_slot_flags
                                             : message_flags;
    const u32 commit = swapMessage ? swap_commit : message_commit;
    // Mask bits: the slot's flags and words 0-8, stock's 9-17.
    const u32 base = id >= swap_stock_flags ? 9 : 0;
    if (id == commit) {
        if (value >= 0 && word == staged_sequence && staged_mask == staged_full) {
            AudioGate& gate = gates[staged_track];
            const u32 at = gate.produced;
            Settings& last = queued[staged_track][staged.slot];
            // Identical refreshes need no render work. Swaps always exchange
            // state, even when the two LFOs have identical settings.
            // A full ring (the render has not run for 8 changes) drops the newest.
            if (at - gate.consumed < kPending && (staged.swap || !same(last, staged.next))) {
                pending[staged_track][at % kPending] = staged;
                last = staged.next;
                barrier(); // Publish only after the complete change is visible.
                gate.produced = at + 1;
            }
        }
        staging = false;
    } else if (id == first) {
        target.on = word & 1u;
        target.type = word >> 1;
        staged_mask |= 1u << base;
        if (!validType(word >> 1)) {
            staging = false;
        }
    } else {
        target.words[id - first - 1] = value;
        staged_mask |= 1u << (base + id - first);
    }
    return true;
}

bool take(u32 track, Change& out)
{
    if (track >= tracks) {
        return false;
    }
    AudioGate& gate = gates[track];
    const u32 at = gate.consumed;
    if (at == gate.produced) {
        return false;
    }
    barrier();
    out = pending[track][at % kPending];
    copies_audio[track][out.slot] = out.next;
    const u32 mask = 1u << out.slot;
    gate.active = out.next.on ? gate.active | mask : gate.active & ~mask;
    barrier(); // Finish reading before the writer can reuse this slot.
    gate.consumed = at + 1;
    return true;
}

const Settings& audio(u32 track, u32 slot)
{
    return inRange(track, slot) ? copies_audio[track][slot] : kOff;
}
bool hasCopies(u32 track)
{
    return track < tracks && gates[track].active != 0;
}
u32& routes(u32 track)
{
    return gates[track].routes;
}
} // namespace multi_lfo
} // namespace platform
} // namespace opxy
