/// @file
/// Four LFOs on the GUI and audio roles, linked only with multi_lfo.
#include "../runtime/Barrier.hpp"
#include "../runtime/CodeCache.hpp"
#include "MultiLfoInternal.hpp"

namespace opxy {
namespace platform {
namespace multi_lfo {
/// Per-track storage shared by the assembly gates and the audio renderer.
AudioGate gates[tracks];

#ifdef OPXY_MULTI_LFO_ROOM
/// The memory of a build with the capability built in, where Four LFOs is always on.
Room own_room;
Room* room = &own_room;
bool on = true;
#else
/// Null until an extension's file turns Four LFOs on, before stock reads the first project. Always
/// null on the audio processor.
Room* room;
/// Whether one did, on either processor.
bool on;
/// The file that did.
const void* turned_on_by;
/// While off, a project's section as it was read, for its next save.
struct Kept {
    const void* project; ///< The buffer it was loaded for.
    u32 size;            ///< Bytes of data in use.
    u32 version;         ///< The format they are in.
    unsigned char data[save_bytes]; ///< The section as it was read.
    Pool pool; ///< Keep assignment metadata while the file is disabled.
};
/// The last load's.
Kept* kept;
/// The one before: stock can still refuse a project it has read, and the one that was open stays open.
Kept* kept_before;
/// The one being read.
Kept* reading;
/// A companion is being written from `kept`. Saves and loads are one task's, the file worker's, so
/// only a clear can come between.
bool writing;
/// It was cleared meanwhile.
bool cleared;
/// Give a kept section back.
/// @param[in,out] k The block, or null. Null afterwards.
void drop(Kept*& k)
{
    if (k) {
        giveBlock(k);
        k = nullptr;
    }
}
#endif
u32 copiedCount;

// GUI role.
/// Background settings for each track on the GUI processor.
Settings slots_gui[tracks][copies];
// The LFO stock's storage holds, and the LFO each slot holds.
/// Logical LFO number occupying the stock page on each track.
unsigned char visible[tracks];
/// Slots explicitly present even if every stock control and the on flag are zero.
unsigned char assignedZero[tracks];
/// Logical LFO numbers currently held in the background.
unsigned char holders[tracks][copies] = {
    {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3},
    {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3}, {1, 2, 3},
};
/// Rows awaiting one indivisible board packet.
u32 boundaries;
/// Pattern switches whose native controls can be read on the GUI tick.
u32 switched;
/// Tracks whose background controls currently have step overrides.
u32 locked;
/// Last step overrode the linked sound's native controls. Restore on release.
u32 linkedFront;
/// Latest step settings, used for the same loss recovery as manual edits.
Settings effective[tracks][copies];
/// Last snapshot synchronized with the GUI.
PatternView view;
/// Mirrors the full-pattern clipboard independently of subsequent edits.
PatternRow clipboard;
/// Sound clipboard excludes step locks.
PatternRow sound;
/// Source track group, invalid until the first sound copy.
u32 soundSource = tracks;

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
/// Index of the completed section.
u32 completed;
/// Stock must publish this buffer before the GUI can consume its patterns.
const void* loaded_project;
/// Number of companion bytes received.
u32 loaded_count;
/// Size of the last successfully completed load.
u32 completed_count;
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
/// Timestamp of the last complete frame, in milliseconds.
u32 displayTime;
/// Throttle clock reads in the controller loop. Ticks are not video frames.
u32 checkIn;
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
    const u32 start = serial;
    if (start == seenSerial || (start & 1)) {
        // The controller can run many times between 32 ms reports.
        // Bridge two missed reports, then release stale knob offsets.
        if (displayTrack != tracks && !--checkIn) {
            checkIn = 8;
            if (displayMillis() - displayTime >= 96) displayTrack = tracks;
        }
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
    displayTime = displayMillis();
    checkIn = 8;
    displayTrack = t;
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
    const Settings& s = (locked & (1u << track)) ? effective[track][slot] : slots_gui[track][slot];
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
    assignedZero[t] = 0;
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
/// @param t Track index.
/// @return Whether the live row differs from a fresh pattern.
bool used(u32 t)
{
    for (u32 c = 0; c < copies; ++c) {
        if (holders[t][c] != kHolders[c] || !pristine(slots_gui[t][c])) {
            return true;
        }
    }
    return visible[t] != 0 || assignedZero[t] != 0;
}

/// @param t Track index.
/// @param[out] out One complete row, as in versions 2 and 3.
void encodeRow(u32 t, unsigned char* out)
{
    *out++ = visible[t];
    for (u32 c = 0; c < copies; ++c) {
        const Settings& s = slots_gui[t][c];
        *out++ = holders[t][c];
        *out++ = static_cast<unsigned char>(s.on);
        *out++ = static_cast<unsigned char>(s.type);
        for (i32 value : s.words) {
            for (u32 b = 0; b < 4; ++b) {
                *out++ = static_cast<unsigned char>(static_cast<u32>(value) >> (8 * b));
            }
        }
    }
}

/// @param t Track whose live controls belong to the outgoing pattern.
void remember(u32 t)
{
    PatternRow& row = room->rows[t][view.current[t]];
    if (used(t)) {
        encodeRow(t, row.data);
        row.zero = assignedZero[t];
    } else {
        row = PatternRow{};
    }
}

/// @param t Track index.
/// @param p Incoming row. Stock already selected the visible oscillator.
/// @param zero Explicit assignments for otherwise empty settings.
void restore(u32 t, const unsigned char* p, u32 zero)
{
    const bool valid = validOrder(p);
    if (locked & (1u << t)) {
        locked &= ~(1u << t);
        boundaries |= 1u << t;
    }
    visible[t] = valid ? *p : 0;
    assignedZero[t] = valid ? static_cast<unsigned char>(zero & 15) : 0;
    ++p;
    for (u32 c = 0; c < copies; ++c) {
        Settings s = {};
        holders[t][c] = valid ? *p : kHolders[c];
        p = readSettings(p + 1, s);
        const Settings& next = valid && validSettings(t, s) ? s : kOff;
        if (!same(slots_gui[t][c], next)) boundaries |= 1u << t;
        set(t, c, next);
    }
}

/// Import an entire project only once stock has switched its active buffer.
/// @param next Pattern counts and selections in the incoming project.
void adopt(const PatternView& next)
{
    wipe();
    view = next;
    const unsigned char* loaded_bytes = room->sections[completed];
    const unsigned char* p = loaded_bytes;
    if (loaded_version >= 4) {
        p += mask_bytes;
        for (u32 t = 0; t < tracks; ++t) {
            for (u32 i = 0; i < patterns; ++i) {
                if (loaded_bytes[2 * t + i / 8] & (1u << (i % 8))) {
                    if (i < view.count[t]) {
                        room->rows[t][i].zero = static_cast<unsigned char>(room->pools[completed].get(rowId(t, i)));
                        for (unsigned char& b : room->rows[t][i].data) {
                            b = *p++;
                        }
                    } else {
                        p += track_bytes;
                    }
                }
            }
            const PatternRow& row = room->rows[t][view.current[t]];
            restore(t, row.data, row.zero);
        }
        while (p < loaded_bytes + completed_count) {
            const u32 id = *p++, n = half(p);
            p += 2;
            if (id % patterns < view.count[id / patterns]) {
                decodeFields(p, n);
                room->automation.replace(id, room->scratch, n);
            }
            p += n * 4;
        }
    } else if (loaded_version) {
        // Older projects shared one row across every pattern on the track.
        const u32 count = loaded_version == 3 ? tracks : instruments;
        for (u32 t = 0; t < count; ++t) {
            if (loaded_version == 1) {
                for (u32 c = 0; c < copies; ++c) {
                    Settings s = {};
                    p = readSettings(p, s);
                    set(t, c, s);
                }
            } else {
                restore(t, p);
                p += track_bytes;
            }
            remember(t);
            for (u32 i = 0; i < view.count[t]; ++i) {
                room->rows[t][i] = room->rows[t][view.current[t]];
            }
        }
    }
}

/// Follow manual changes, scene changes and temporary pattern overrides.
/// @return False while the stock project is unavailable.
bool synchronize()
{
    PatternView next;
    if (!room || loading || !patternView(next)) {
        return false;
    }
    if (adopted != loads) {
        if (loaded_project && next.project != loaded_project) {
            return false;
        }
        adopt(next);
        return true;
    }
    for (u32 t = 0; t < tracks; ++t) {
        const u32 old = view.current[t];
        const u32 count = view.count[t];
        if (view.selected[t] != next.selected[t] && (locked & (1u << t))) {
            locked &= ~(1u << t);
            boundaries |= 1u << t;
        }
        if (old == next.current[t] && count == next.count[t]) {
            continue;
        }
        remember(t);
        // Arrange edits the scene pattern even when another supplies its sound.
        const u32 selected = view.selected[t];
        for (u32 i = count; count && i < next.count[t]; ++i) {
            room->rows[t][i] = room->rows[t][selected];
            // New patterns inherit the sound but start without sequencer events.
            room->automation.replace(rowId(t, i), nullptr, 0);
        }
        if (next.count[t] < count) {
            // Stock compacts later records over the deleted scene pattern.
            const u32 removed = count - next.count[t];
            for (u32 i = selected; i < next.count[t]; ++i) {
                room->rows[t][i] = room->rows[t][i + removed];
                const u32 from = rowId(t, i + removed);
                const u32 n = room->automation.count(from);
                for (u32 j = 0; j < n; ++j) room->scratch[j] = room->automation.fields[room->automation.base[from] + j];
                room->automation.replace(from, nullptr, 0);
                room->automation.replace(rowId(t, i), room->scratch, n);
            }
        }
        for (u32 i = next.count[t]; i < count; ++i) {
            room->rows[t][i] = PatternRow{};
            room->automation.replace(rowId(t, i), nullptr, 0);
        }
        if (old != next.current[t] || next.count[t] < count) {
            forgetDisplay();
            const PatternRow& row = room->rows[t][next.current[t]];
            restore(t, row.data, row.zero);
            switched |= boundaries & (1u << t);
        }
    }
    view = next;
    return true;
}

/// @param track Track number.
/// @return Logical number of the visible LFO, starting at zero.
u32 shown(u32 track)
{
    synchronize();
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
    if (track >= tracks || lfo >= lfos || !synchronize() || !view.count[track]) {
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
    if (pristine(target) && !(assignedZero[track] & (1u << lfo))) {
        target = leaving;
        target.on = 0;
    }
    if (!exchangeLocks(track, view.current[track], slot)) return false;
    if (locked & (1u << track)) {
        locked &= ~(1u << track);
        boundaries |= 1u << track;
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

volatile bool missedPattern;
volatile bool missedSound;

/// Mirror a complete stock pattern copy or paste. A partial cross-family
/// paste leaves the destination sound in place.
/// @param track Source or destination track.
/// @param pattern Actual pattern addressed by the stock copy.
/// @param paste True for clipboard to pattern.
/// @return Whether stock may copy the corresponding pattern bytes.
bool patternClipboard(u32 track, u32 pattern, bool paste)
{
    if (!paste || missedPattern) {
        missedPattern = false;
        copiedCount = 0;
        clipboard = PatternRow{};
    }
    if (track >= tracks || !synchronize() || pattern >= view.count[track]) {
        return false;
    }
    PatternRow& row = room->rows[track][pattern];
    const u32 id = rowId(track, pattern);
    if (paste) {
        if (!room->automation.replace(id, room->copiedFields, copiedCount)) return false;
        row = clipboard;
        if (pattern == view.current[track]) {
            forgetDisplay();
            restore(track, row.data, row.zero);
        }
    } else {
        remember(track);
        clipboard = row;
        copiedCount = room->automation.count(id);
        for (u32 i = 0; i < copiedCount; ++i) room->copiedFields[i] = room->automation.fields[room->automation.base[id] + i];
    }
    return true;
}

/// Reset every slot and schedule the changes for publication.
void wipe()
{
    // A new project supersedes a completed load still waiting for a GUI tick.
    linkedFront = locked = boundaries = switched = 0;
    adopted = loads;
    loading = false;
    forgetDisplay();
    idle_ticks = 0;
    // Stock carries the clipboard across project loads. The independent
    // pattern and sound copies contain values only, never project pointers.
    for (u32& offset : room->automation.base) offset = 0;
    view = PatternView{};
    for (u32 t = 0; t < tracks; ++t) {
        for (PatternRow& row : room->rows[t]) {
            row = PatternRow{};
        }
        resetTrack(t);
    }
    // Never-used slots are already silent on both processors. Do not fill
    // the queue with 48 empty transactions as the first project opens.
    dirty = refresh_mask;
}

/// A new project: every LFO is as it starts, and nothing is kept of the one before.
void clear()
{
    const Turn turn(Turn::Always);
    if (room) {
        wipe();
    }
#ifndef OPXY_MULTI_LFO_ROOM
    drop(kept_before);
    if (writing) {
        cleared = true;
    } else {
        drop(kept);
    }
#endif
}

/// Whether a task has the state (Turn).
volatile u32 taken;
/// The tracks whose step the sequencer reached while another task had it.
volatile u32 late;
/// Where each of them was, in stock ticks.
u32 lateAt[tracks];
/// The tracks it asked to refresh then.
volatile u32 lateRefresh;

bool takeTurn()
{
    const InterruptsMasked masked;
    if (taken) {
        return false;
    }
    taken = 1;
    return true;
}

void endTurn()
{
    for (;;) {
        u32 t = 0;
        u32 position = 0;
        bool stepped;
        {
            const InterruptsMasked masked;
            const u32 waiting = lateRefresh ? lateRefresh : late;
            if (!waiting) {
                barrier();
                taken = 0;
                return;
            }
            while (!(waiting & (1u << t))) {
                ++t;
            }
            stepped = !lateRefresh;
            if (stepped) {
                late = late & ~(1u << t);
                position = lateAt[t];
            } else {
                lateRefresh = lateRefresh & ~(1u << t);
            }
        }
        if (stepped) {
            stepNow(t, position);
        } else {
            refreshNow(t);
        }
    }
}

/// Begin collecting the next project companion section.
void loadBegin()
{
    loading = room != nullptr;
    loaded_count = 0;
}
/// @param byte Next byte of the project companion section.
void loadByte(u32 byte)
{
    if (loaded_count < save_bytes) {
        if (loading) {
            room->sections[1 - completed][loaded_count] = static_cast<unsigned char>(byte);
        }
#ifndef OPXY_MULTI_LFO_ROOM
        if (!room && !reading) {
            reading = static_cast<Kept*>(keepBlock(sizeof(Kept)));
        }
        if (!room && reading) {
            reading->data[loaded_count] = static_cast<unsigned char>(byte);
        }
#endif
    }
    ++loaded_count;
}
/// @param data A section of loaded_count bytes.
/// @param version The number it was saved with.
/// @return That number, or 0 when the bytes are not whole for it.
static u32 wholeVersion(const unsigned char* data, u32 version)
{
    return (version == 1 && loaded_count == v1_bytes) ||
                   (version == 2 && loaded_count == v2_bytes) ||
                   (version == 3 && loaded_count == v3_bytes) ||
                   ((version == 4 || version == save_version) &&
                    completeBank(data, loaded_count, version))
               ? version
               : 0;
}
/// @param version Format number, or zero for a missing section.
/// @param loaded Whether stock completed the project load.
/// @param project Buffer that stock will publish after deserialization.
/// @param pool Optional assignments staged with this project's copies.
void loadEnd(u32 version, bool loaded, const void* project, const Pool* pool)
{
    const Turn turn(Turn::Always); // the main loop may be adopting the load before this one, or clearing
#ifndef OPXY_MULTI_LFO_ROOM
    if (!room) {
        if (loaded) {
            // The buffer it is loaded in has no other section now.
            if (kept_before && kept_before->project == project) {
                drop(kept_before);
            }
            if (kept && kept->project != project) {
                drop(kept_before);
                kept_before = kept;
                kept = nullptr;
            }
            drop(kept);
            const u32 whole = reading ? wholeVersion(reading->data, version) : 0;
            if (whole) {
                reading->project = project;
                reading->size = loaded_count;
                reading->version = whole;
                reading->pool = whole >= 4 && pool ? *pool : Pool{};
                kept = reading;
                reading = nullptr;
            }
        }
        drop(reading);
        return;
    }
#endif
    if (!loading) {
        return;
    }
    loading = false;
    if (!loaded) {
        return;
    }
    loaded_project = project;
    loaded_version = wholeVersion(room->sections[1 - completed], version);
    room->pools[1 - completed] = loaded_version >= 4 && pool ? *pool : Pool{};
    completed_count = loaded_count;
    completed = 1 - completed;
    ++loads;
}


/// Adopt a pending load and publish changed controls within the GUI tick budget.
void tick()
{
    if (!room) {
        return;
    }
    const Turn turn(Turn::Never); // the next pass of the main loop is soon enough
    if (!turn || !synchronize()) {
        return;
    }
    refreshDisplay();
    if (locked && !playing()) {
        boundaries |= locked;
        locked = 0;
    }
    if (boundaries) {
        for (u32 t = 0; t < tracks; ++t) {
            if (boundaries & (1u << t)) dispatchRow(t, view.count[t] && (switched & (1u << t)));
        }
        return;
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

/// @return Whether Four LFOs is on, on either processor.
bool enabled()
{
    return on;
}

/// @param owner The extension that turns it on.
/// @param memory On the GUI processor, lfo_room_bytes of zeroed, word-aligned memory. Null on the
///     audio processor.
/// @return False when it is on already.
bool turnOn(const void* owner, void* memory)
{
#ifndef OPXY_MULTI_LFO_ROOM
    if (!on) {
        turned_on_by = owner;
        room = static_cast<Room*>(memory);
        on = true;
        return true;
    }
#endif
    (void)owner;
    (void)memory;
    return false;
}

/// @param owner The extension being given back. Nothing happens unless it turned Four LFOs on.
void turnOff(const void* owner)
{
#ifndef OPXY_MULTI_LFO_ROOM
    if (on && owner == turned_on_by) {
        const Turn turn(Turn::Always);
        on = loading = false;
        room = nullptr;
    }
#endif
    (void)owner;
}

/// @param project The project being saved, whose buffer is the open one.
/// @return Where its section is or goes, until saveDone, or null when it has none.
unsigned char* saveBuffer(const void* project)
{
#ifndef OPXY_MULTI_LFO_ROOM
    if (!room) {
        const Turn turn(Turn::Always);
        if (kept_before && kept_before->project == project) { // stock refused the last load
            drop(kept);
            kept = kept_before;
            kept_before = nullptr;
        }
        drop(kept_before);
        if (!kept) {
            return nullptr;
        }
        writing = true;
        return kept->data;
    }
#endif
    (void)project;
    return room->saved;
}

/// The companion is written.
void saveDone()
{
#ifndef OPXY_MULTI_LFO_ROOM
    if (writing) {
        const Turn turn(Turn::Always);
        writing = false;
        if (cleared) {
            cleared = false;
            drop(kept);
        }
    }
#endif
}

/// @param index A snapshot of the checkpoint service.
/// @return Its memory, or null while off.
Snapshot* checkpoint(u32 index)
{
    return room && index < 3 ? &room->checkpoints[index] : nullptr;
}

/// @param[out] out saveBuffer, save_bytes bytes.
/// @return Encoded length, or zero when no pattern needs extra settings. While off, what the
///     project was loaded with.
/// @param[out] pool Optional masks, captured under the same turn as the settings.
u32 save(unsigned char* out, Pool* pool)
{
#ifndef OPXY_MULTI_LFO_ROOM
    if (!room) {
        if (!writing || out != kept->data) return 0;
        if (pool) *pool = kept->pool;
        return kept->size;
    }
#endif
    const Turn turn(Turn::Always);
    return encodeBank(out, pool);
}

/// @param data What `save` wrote.
/// @param size Its length.
/// @return The section's version.
u32 sectionVersion(const unsigned char* data, u32 size)
{
#ifndef OPXY_MULTI_LFO_ROOM
    if (!room && writing) {
        return kept->version;
    }
#endif
    return bankVersion(data, size);
}

/// save, for a caller that has the state.
/// @param[out] out save_bytes bytes.
/// @return Encoded length, or zero when no pattern needs extra settings.
/// @param[out] pool Explicit assignments for the same pattern rows.
u32 encodeBank(unsigned char* out, Pool* pool)
{
    if (pool) *pool = Pool{};
    synchronize();
    for (u32 i = 0; i < mask_bytes; ++i) {
        out[i] = 0;
    }
    u32 size = mask_bytes;
    for (u32 t = 0; t < tracks; ++t) {
        remember(t);
        for (u32 i = 0; i < patterns; ++i) {
            const PatternRow& row = room->rows[t][i];
            if (validOrder(row.data)) {
                if (pool) pool->set(rowId(t, i), row.zero);
                out[2 * t + i / 8] |= 1u << (i % 8);
                for (unsigned char b : row.data) {
                    out[size++] = b;
                }
            }
        }
    }
    size = writeFields(out, size);
    return size == mask_bytes ? 0 : size;
}

/// @return Whether a project's section is kept while off.
static bool hasKept()
{
#ifndef OPXY_MULTI_LFO_ROOM
    return kept != nullptr;
#else
    return false;
#endif
}

/// @return Whether any active or inactive pattern has extra settings.
bool any()
{
    if (!room) {
        return hasKept();
    }
    if (room->automation.size()) return true;
    for (u32 t = 0; t < tracks; ++t) {
        if (used(t)) {
            return true;
        }
        for (u32 i = 0; i < view.count[t]; ++i) {
            if (i != view.current[t] && validOrder(room->rows[t][i].data)) {
                return true;
            }
        }
    }
    return false;
}


/// @param id Virtual parameter number.
/// @param value Encoded field.
/// @return Whether this receiver owns the message.
bool receive(u32 id, i32 value)
{
    if (!on || id < message_begin || id > swap_commit) {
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
            // Reserve a complete row for step releases. Beyond this limit
            // the tail is always a full row and can be superseded as a unit.
            if (at - gate.consumed < kEditLimit && (staged.swap || !same(last, staged.next))) {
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
    if (out.boundary) {
        // Two complete rows can arrive before one block. Only compare the
        // newest against stock, otherwise our own first write looks like an edit.
        const u32 end = gate.produced;
        barrier();
        for (u32 i = at + copies; i != end; ++i) {
            const Change& later = pending[track][i % kPending];
            if (later.swap) break;
            if (later.boundary) {
                out.boundary = nullptr;
                break;
            }
        }
    }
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

} // namespace multi_lfo
} // namespace platform
} // namespace opxy
