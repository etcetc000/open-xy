/// @file
/// Four LFOs on the GUI and audio roles, linked only with multi_lfo.
#include "../runtime/Barrier.hpp"
#include "MultiLfo.hpp"

namespace opxy {
namespace platform {
namespace multi_lfo {
// Audio role only. The assembly gates read one row per stock track.
// Only the receiver advances
// produced. Only the renderer changes active and consumed at block start.
/// Per-track audio state shared by the message receiver and assembly gates.
struct alignas(16) AudioGate {
    /// Mask of copies enabled for the current audio block.
    u32 active;
    /// Number of complete updates published by the receiver.
    volatile u32 produced;
    /// Number of updates adopted by the renderer.
    volatile u32 consumed;
    /// Mask of eligible copies for each pass, four bits per pass.
    u32 routes; // one bit per copy in each pass's nibble
};
static_assert(sizeof(AudioGate) == 16 && __builtin_offsetof(AudioGate, produced) == 4 &&
                  __builtin_offsetof(AudioGate, consumed) == 8 &&
                  __builtin_offsetof(AudioGate, routes) == 12,
              "multi_lfo_hooks.s gate layout");
/// @return Gate array shared by the assembly entry points and the renderer.
AudioGate gates[tracks] __asm__("sdk_multi_lfo_gates");

namespace {
// GUI role.
/// Background settings for each track on the GUI processor.
Settings slots_gui[tracks][copies];
// The LFO stock's storage holds, and the LFO each slot holds.
/// Logical LFO number occupying the stock page on each track.
unsigned char visible[tracks];
/// Initial logical numbers assigned to the three background copies.
const unsigned char kHolders[copies] = {1, 2, 3};
/// Logical LFO numbers currently held in the background.
unsigned char holders[tracks][copies] = {
    {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3},
    {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3},
};
// One set per bank of eight. No 64-bit shifts or helper calls on the DSP.
/// Bit set of copy indices across instrument and Aux tracks.
struct Slots {
    /// One 24-bit mask per group of eight tracks.
    u32 bank[2];
    /// Mark a copy for publication.
    /// @param t Track number.
    /// @param c Background copy index.
    void mark(u32 t, u32 c)
    {
        bank[t / 8] |= 1u << ((t % 8) * copies + c);
    }
    /// @param i Flat copy index.
    /// @return Whether the copy is marked.
    bool has(u32 i) const
    {
        return bank[i / 24] & (1u << (i % 24));
    }
    /// @return Whether either bank contains a marked copy.
    bool any() const
    {
        return bank[0] || bank[1];
    }
    /// Clear a published copy.
    /// @param i Flat copy index.
    void remove(u32 i)
    {
        bank[i / 24] &= ~(1u << (i % 24));
    }
};
/// Pending GUI edits for the next tick.
Slots dirty;
/// Most recent outgoing transaction identifier.
u32 sequence;
// Both roles start with zero copies. Once a slot has carried settings, keep
// retrying it even after a mute or project clear: the last edit can be lost.
// Never-used slots need no idle traffic. Each slot still gets its turn within
// tracks * copies * kRefreshTicks idle ticks.
/// Copies that have been used and need periodic retransmission.
Slots refresh_mask;
/// Idle ticks between retry opportunities.
const u32 kRefreshTicks = 4;
/// Ticks since the previous idle retry.
u32 idle_ticks;
/// Flat copy index for the next idle refresh.
u32 refresh_next;
// The last load's section. Stock loads every project into one buffer, so a
// load is told apart by its count, not by the project's address.
/// Bounded project section buffer for the current and previous formats.
unsigned char loaded_bytes[save_bytes > v1_bytes ? save_bytes : v1_bytes];
/// Number of companion bytes received.
u32 loaded_count;
/// Companion version supplied at the end of a load.
u32 loaded_version;
/// True between the first and last project load callbacks.
bool loading;
/// Number of completed project loads.
u32 loads;
/// Last load adopted by the GUI thread.
u32 adopted;

// Audio role: the copies the render runs, and each track's pending changes.
// The B3 receiver (the audio role's message task) adds them, the render takes
// them: one writer and one reader per ring.
/// Settings in use by the audio block.
Settings copies_audio[tracks][copies];
// Receiver only. The last successful enqueue is also the eventual value
// after the FIFO drains. Never inspect the renderer's live copy here.
/// Latest accepted updates used by the receiver to suppress duplicate messages.
Settings queued[tracks][copies];
/// Maximum queued updates for one track.
const u32 kPending = 8;
/// Single producer and single consumer queue per track.
Change pending[tracks][kPending];
// The transaction being received.
/// Transaction under construction in the message receiver.
Change staged;
/// Destination track for the incoming transaction.
u32 staged_track;
/// Identifier for the pending commit.
u32 staged_sequence;
/// Fields already received.
u32 staged_mask;
/// All fields required for this transaction.
u32 staged_full;
/// True while accepting fields for a transaction.
bool staging;

// This mailbox is local to the GUI processor. The receive interrupt publishes
// the serial last. A tick interrupted by a new report waits for the next tick.
/// Most recently received readings in background slot order.
volatile u32 incoming[copies];
/// Track associated with the most recent complete frame.
volatile u32 incomingTrack;
/// Even serials identify complete packets. An odd serial means a write is in progress.
volatile u32 serial;
/// Last frame adopted or discarded by the GUI thread.
u32 seenSerial;
/// The track whose display can use the current frame.
u32 displayTrack = tracks;
/// Expire the display if the producer or its transport stops.
u32 remainingTicks;
/// Parameters affected in the current GUI frame.
u32 destinations[copies];
/// Per-copy offsets in Q28 for summation without overflow.
i32 offsets[copies];

/// Discard queued feedback on page changes and project loads.
void forgetDisplay()
{
    displayTrack = tracks;
    seenSerial = serial;
}

/// Adopt at most one coherent frame. Keep screen drawing free of queue access.
void refreshDisplay()
{
    if (remainingTicks) {
        --remainingTicks;
        if (!remainingTicks) {
            displayTrack = tracks;
        }
    }
    const u32 start = serial;
    if (start == seenSerial || (start & 1)) {
        return;
    }
    const u32 t = incomingTrack;
    u32 frame[copies];
    for (u32 c = 0; c < copies; ++c) {
        frame[c] = incoming[c];
    }
    if (start != serial) {
        return;
    }
    seenSerial = start;
    displayTrack = t;
    remainingTicks = 8;
    for (u32 c = 0; c < copies; ++c) {
        const u32 v = frame[c];
        destinations[c] = (v & 63u) - 1;
        // Signed Q12 times Q12 yields Q24. Keep room for four additions.
        const i32 wave = static_cast<i32>(v) >> 19;
        const i32 depth = static_cast<i32>(v << 13) >> 19;
        offsets[c] = wave * depth * 16;
    }
}

/// Empty settings for invalid requests and cleared copies.
const Settings kOff = {};
/// @param track Track number.
/// @param slot Background copy index.
/// @return Whether both indices are valid.
bool inRange(u32 track, u32 slot)
{
    return track < tracks && slot < copies;
}
/// @param track Destination track.
/// @param s Settings to display or send to the evaluator.
/// @return Whether stock can use the type and all Aux lookup controls.
bool validSettings(u32 track, const Settings& s)
{
    return validType(s.type) &&
           (track < instruments || (s.words[0] >= 0 && s.words[2] >= 0 && s.words[3] >= 0));
}
/// @param a First snapshot.
/// @param b Second snapshot.
/// @return Whether every stored field agrees.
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
/// @param p Start of a little-endian control word.
/// @return Unsigned control bits.
u32 readWord(const unsigned char* p)
{
    return static_cast<u32>(p[0]) | static_cast<u32>(p[1]) << 8 | static_cast<u32>(p[2]) << 16 |
           static_cast<u32>(p[3]) << 24;
}
/// Decode one saved slot.
/// @param p Start of the stored enable flag.
/// @param[out] s Decoded settings.
/// @return First byte after the snapshot.
const unsigned char* readSettings(const unsigned char* p, Settings& s)
{
    s.on = p[0] ? 1 : 0;
    s.type = p[1];
    for (u32 i = 0; i < words; ++i) {
        s.words[i] = static_cast<i32>(readWord(p + 2 + sizeof(i32) * i));
    }
    return p + 2 + sizeof(i32) * words;
}
/// @param s Settings to send.
/// @return Packed enable bit and oscillator type.
u32 flags(const Settings& s)
{
    return (s.on ? 1u : 0u) | s.type << 1;
}
/// @return Next transaction identifier within the audio message field.
u32 nextSequence()
{
    return sequence = (sequence + 1) & 0x1fffffu;
}
// Edits send all words immediately. For retries, keep a single transaction
// open across quiet ticks. Any edit or swap starts a new transaction, so
// the receiver discards the unfinished one and never applies a partial copy.
/// Publish a whole copy or one contiguous part of an idle retry.
/// @param track Destination track.
/// @param slot Copy to send.
/// @param first First control to include.
/// @param end Exclusive upper control index.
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
/// Send both halves of a page swap in one transaction.
/// @param track Destination track.
/// @param slot Copy exchanging places with the stock page.
/// @param next Settings leaving the page.
/// @param stock Settings arriving on the page.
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
/// @param s Background snapshot.
/// @return Whether the snapshot matches an unused slot.
bool pristine(const Settings& s)
{
    return same(s, kOff);
}
/// Clear the copies and restore the original logical order.
/// @param t Track number.
void resetTrack(u32 t)
{
    for (u32 c = 0; c < copies; ++c) {
        slots_gui[t][c] = kOff;
        holders[t][c] = kHolders[c];
    }
    visible[t] = 0;
}
// A version-2 track: the LFO shown and the three slots' LFOs, each once.
/// @param p Start of one track in the companion.
/// @return Whether each logical LFO occurs exactly once.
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

/// @param type Stock oscillator number.
/// @return Whether the instrument oscillator is supported.
bool validType(u32 type)
{
    return type == 0 || type == 1 || type == 2 || type == 3 || type == 6;
}

/// @param track Track number.
/// @return Logical number of the visible LFO, starting at zero.
u32 shown(u32 track)
{
    return track < tracks ? visible[track] : 0;
}
/// @param track Track number.
/// @param slot Background copy index.
/// @return Logical number assigned to the copy.
u32 holder(u32 track, u32 slot)
{
    return inRange(track, slot) ? holders[track][slot] : 0;
}
/// @param track Track number.
/// @param slot Background copy index.
/// @return GUI settings, or an empty snapshot for invalid indices.
const Settings& get(u32 track, u32 slot)
{
    return inRange(track, slot) ? slots_gui[track][slot] : kOff;
}

/// @param track Track number.
/// @param slot Background copy index.
/// @param settings New background controls.
/// @return Whether the settings and indices are valid.
bool set(u32 track, u32 slot, const Settings& settings)
{
    if (!inRange(track, slot) || !validSettings(track, settings)) {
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

/// @param track Track number.
/// @param lfo Logical number to load into the stock page.
/// @return Whether the requested oscillator is now visible.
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
    if (!validSettings(track, leaving) || !validSettings(track, slots_gui[track][slot])) {
        return false;
    }
    Settings target = slots_gui[track][slot];
    if (pristine(target)) {
        target = leaving;
        target.on = 0;
    }
    // The swap goes first: stock's messages for the target follow it in the
    // same queue, and the audio role sets each value only once.
    forgetDisplay();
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

/// Reset every slot and schedule the changes for publication.
void clear()
{
    // A new project supersedes a completed load still waiting for a GUI tick.
    adopted = loads;
    loading = false;
    forgetDisplay();
    for (u32 t = 0; t < tracks; ++t) {
        resetTrack(t);
    }
    // Never-used slots are already silent on both processors. Do not fill
    // the queue with 48 empty transactions as the first project opens.
    dirty = refresh_mask;
}

/// Begin collecting the next project companion section.
void loadBegin()
{
    loading = true;
    loaded_count = 0;
}
/// @param byte Next byte of the project companion section.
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
/// @param version Format number, or zero for a missing section.
/// @param loaded Whether stock completed the project load.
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

/// Adopt a pending load and publish changed controls within the GUI tick budget.
void tick()
{
    refreshDisplay();
    if (adopted != loads) {
        clear();
        const unsigned char* p = loaded_bytes;
        if (loaded_version == 1) {
            // Saved by multi-lfo-001: LFO 1 in stock's storage, slot c holding LFO c + 2.
            for (u32 t = 0; t < instruments; ++t) {
                for (u32 c = 0; c < copies; ++c) {
                    Settings s = {};
                    p = readSettings(p, s);
                    // An unknown type keeps that copy off.
                    set(t, c, s);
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
                    set(t, c, s);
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

/// @return True for a linked Four LFOs implementation.
bool enabled()
{
    return true;
}

/// @return Whether the project needs a companion section for its LFOs.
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

/// @param[out] out Destination buffer with room for save_bytes bytes.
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

/// @param id Virtual parameter number.
/// @param value Encoded field.
/// @return Whether this receiver owns the message.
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
        if (value >= 0 && word == staged_sequence && staged_mask == staged_full &&
            validSettings(staged_track, staged.next) &&
            (!staged.swap || validSettings(staged_track, staged.stock))) {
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

/// @param track Track number.
/// @param[out] out Complete change on success.
/// @return Whether the renderer consumed a pending update.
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

/// @param track Track number.
/// @param slot Background copy index.
/// @return Settings used by the renderer for this block.
const Settings& audio(u32 track, u32 slot)
{
    return inRange(track, slot) ? copies_audio[track][slot] : kOff;
}
/// @param track Validated track with at least one matching background LFO.
/// @return All three settings in slot order, stable until the next block.
const Settings* audioRow(u32 track)
{
    return copies_audio[track];
}
/// Receive a validated display packet on the GUI processor.
/// @param track Track selected when the sample was taken.
/// @param values Three packed oscillator readings in copy order.
void receiveAnimation(u32 track, const u32* values)
{
    if (track >= tracks) {
        return;
    }
    serial = serial + 1;
    incomingTrack = track;
    for (u32 c = 0; c < copies; ++c) {
        incoming[c] = values[c];
    }
    serial = serial + 1;
}

/// @param track Track whose page is being drawn.
/// @param index Parameter being displayed.
/// @param stock Offset for the oscillator in the stock editor.
/// @return Combined offset, saturated once after summing all matches.
i32 animationAmount(u32 track, u32 index, i32 stock)
{
    if (track != displayTrack || track >= tracks || index >= 58) {
        return stock;
    }
    i32 extra = 0;
    for (u32 c = 0; c < copies; ++c) {
        if (destinations[c] == index && slots_gui[track][c].on) {
            extra += offsets[c];
        }
    }
    if (!extra) {
        return stock;
    }
    const i32 sum = (stock >> 3) + extra;
    if (sum >= 0x10000000) {
        return 0x7fffffff;
    }
    if (sum < -0x10000000) {
        return -0x7fffffff - 1;
    }
    return sum * 8 + (stock & 7);
}

/// @param track Track number.
/// @return Whether any background oscillator is active.
bool hasCopies(u32 track)
{
    return track < tracks && gates[track].active != 0;
}
/// @param track Track number.
/// @return Packed per-pass masks for the renderer.
u32& routes(u32 track)
{
    return gates[track].routes;
}
} // namespace multi_lfo
} // namespace platform
} // namespace opxy
