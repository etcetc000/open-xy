// The synth voice pool every synth adapter shares: a built-in synth's (voice.cpp.in, its
// engine's callbacks inlined) and the loader's for a synth from a machine file
// (loadable.cpp.in, its callbacks through the file's entry table), so a fix here reaches
// both, and a loaded synth with no rebuild.
//
// Stock creates one machine object per voice index, 0..255, and calls it through an
// 11-entry method table, never checking for a missing one. Each index gets a small
// handle, and the machine's voiceCapacity voices go to handles as their notes start.
// Stock never calls destroy for a note: it renders an index each block while its note
// sounds and stops once the note has ended or stock has taken the index's voice. So a
// voice whose index missed two blocks of renders, or a long pause, is free again, and
// a new note takes a free voice, else one stock has stopped rendering. One spare voice
// covers a note that ended just before another starts, and the pool never exceeds
// stock's 27 voice slots plus that spare. Only when more notes sound than that (a small
// capacity, or several tracks) does a note take a sounding voice; as stock does with a
// voice it takes, that note fades out over one block and the new note starts in the
// voice from the next. When stock takes a voice at its own limit it fades that note,
// then restarts the same index, whose factory call frees the voice. A note the
// adapter took renders silence; any other note stock renders without a voice (its
// voice was freed as ended, but stock still renders it) takes a free one again.
// The pool maps those calls onto the machine's initialize/start/destroy/render
// callbacks.
//
// Policy P (an object in the pool, empty for a built-in synth) answers:
//   Slot                       a voice's bookkeeping: owner, since, next, born (and its own)
//   kMaxVoices                 the slot array's length
//   u32 count()                the voices in use (at most kMaxVoices, 32)
//   bool startable()           whether a note may start at all (a heap arena may be missing)
//   void begin(Slot&, u32 id)  a voice's new note: storage zeroed, then initialize, start
//   void restart(Slot&, u32 id) a held voice's note again: start
//   void destroy(Slot&, u32 owner)
//   void release(Slot&, u32 owner), and kRelease: whether the machine has the callback
//   void render(Slot&, u32 owner, i32* output, const i32* parameters, u32 voice)
//   u32 outputs()              words a block's output holds (64 mono, 128 stereo)
//   bool stereo()
// Stock fixes Handle (it reads its first word as the method table); the interface version
// (sdk/abi/exports.json) covers the pool's behaviour, not its layout: only the runtime and generated adapters see a Pool.
#pragma once
#include <opxy/types.hpp>
#include <opxy/audio.hpp>
#include <opxy/q31.hpp>

extern "C" opxy::u32 sdk_voice_ticks() __asm__("sdk_voice_ticks");

namespace opxy { namespace platform { namespace pool {
// Stock's voice indices; every one gets a handle.
const u32 kVoiceIndices = 256;
// Stock sounds at most 27 notes at once, in its 27 voice slots (8d51c994), so a larger
// pool would never be used. One voice beyond that or the capacity serves a note that
// ended just before another starts.
const u32 kStockVoices = 27;
constexpr u32 voices_for(u32 capacity) { return (capacity < kStockVoices ? capacity : kStockVoices) + 1; }
const u32 kYoung = 8;     // blocks stock spares a new voice for
const u32 kSilent = 60;   // ticks, about 20 ms of CPU, without a counted block: every note has ended

// One per stock index, 12 bytes: the method table first, as stock reads it.
// seen: the block it last rendered in; asked: the block its note began to wait
// for a voice; slot: its voice plus one, or 0; wants: its note started but lost
// its wait for a voice; released: its note was released before it had a voice.
struct Handle { const void* const* vtable; u16 seen, asked; u8 slot, wants, released; };
static_assert(sizeof(void*) != 4 || sizeof(Handle) == 12, "Handle layout");
// owner: a voice ID, or 0 when free. born: the block its note started in,
// since: the tick. next: the voice ID of a note waiting while this one fades.
struct SlotBase { u32 owner, since, next; u16 born; };
// The lowest set bit's index from its de Bruijn product (acquire).
static const unsigned char kLowestBit[32] = {0, 1, 28, 2, 29, 14, 24, 3, 30, 22, 20, 15, 25, 17, 4, 8,
                                             31, 27, 13, 23, 21, 19, 16, 7, 26, 12, 18, 6, 11, 5, 10, 9};

template <class P> struct Pool {
    typedef typename P::Slot Slot;
    P policy;
    Handle handles[kVoiceIndices];
    Slot voices[P::kMaxVoices];
    // Counts stock blocks: stock renders each sounding index once per block, so an
    // index rendering a second time starts the next one. The count stands still
    // while nothing of the machine renders; the CPU cycle clock (voice_clock.s,
    // ticks of 2^17 cycles, about 0.33 ms, read once per counted block) then tells
    // that every note has ended. A sounding machine counts a block every 1.45 ms,
    // about 4.4 ticks; the threshold leaves room for stock rendering several
    // blocks per audio interrupt, and an idle core only slows the clock.
    // The block count less one, so a zeroed pool (a built-in synth's, in .bss) starts at
    // block 1, past every handle's zero stamp. Block stamps wrap; only short ages matter.
    u16 block_count;
    u16 blocks() const { return static_cast<u16>(block_count + 1); }
    u32 counted;    // the tick of the last counted block
    // The pool in bits, so a block's sweep asks only voices it could free: owned has
    // bit i set while voices[i] has an owner; rendered, the voices their notes'
    // indices rendered since the last counted block; waits, whether a note may be
    // waiting for a voice (set when one starts to, recomputed by each full sweep).
    u32 owned_bits, rendered_bits;
    bool waits;
    static_assert(P::kMaxVoices <= 32, "One bit per voice");

    // Blocks since a stamp.
    u32 age(u16 stamp) const { return static_cast<u16>(blocks() - stamp); }
    // A stable nonzero voice ID: the stock voice index plus one.
    u32 owner(const Handle* handle) const { return static_cast<u32>(handle - handles) + 1; }
    u32 index_of(const Slot& slot) const { return static_cast<u32>(&slot - voices); }
    // The voice a handle still holds, or none if its voice went to another note.
    Slot* held(const Handle* handle);
    // Whether stock may still sound a voice's note: its index rendered, or its note
    // started, within the last two counted blocks, unless the machine has stopped
    // rendering and the note did not just start. A block is counted at the first
    // second render, so an index rendered earlier in that same block still carries
    // the previous count.
    bool sounding(const Slot& slot, u32 now) const;
    // Gives a voice to a note: zeroed, initialized and started.
    void begin(Slot& slot, Handle* handle, u32 now);
    // Ends a voice's note; a note waiting for the voice starts in it.
    void release(Slot& slot, u32 now);
    // The voice a handle's note waits for while that voice's note fades, if any.
    Slot* pending(const Handle* handle);
    // Forgets a note waiting for a voice once stock no longer renders it.
    void forget(Slot& slot);
    // Whether an owned voice's note has ended: no note waits for it (a waiting
    // note stock no longer renders is forgotten first) and stock no longer sounds it.
    bool ended(Slot& voice, u32 now);
    // Releases the voices of notes stock has stopped rendering, once per block, so
    // destroy runs soon after a note ends while the machine still renders.
    void sweep(u32 now);
    // The sweep for the voices in `bits` only, in the sweep's order. With no note
    // waiting, a voice whose index rendered since the last counted block is still
    // sounding (its index's stamp is this block's or the one before, and the sweep
    // runs at that block's tick) and has no waiter to forget: the full sweep would
    // leave it as it is. So a counted block asks only the others.
    void sweep_some(u32 bits, u32 now);
    // Which sounding voice a note takes first: one no other note waits for, then
    // one past its first 8 blocks, then the one rendered least recently, then the
    // one whose note started first.
    bool before(const Slot& a, const Slot& b) const;
    // Finds a note a voice: a free one, else one stock no longer renders, else, if
    // it may steal, a sounding one (see before), whose note fades out over its
    // next block while this one waits. Should every voice already fade for a
    // waiting note, this note waits in place of that one, which has not yet
    // sounded and asks again for a free voice as it renders.
    void acquire(Handle* handle, u32 now, bool steal);
    // What a render does for an index that does not hold its voice: a waiting note
    // takes its voice once stock has stopped rendering the note there, which would
    // otherwise fade itself out on its next render, and a note that lost its wait
    // takes a voice once one is free. So does a note whose voice was freed as ended
    // while stock still renders it (its index missed renders, or the clock jumped
    // during an audio stall): stock rendering the index means its note sounds, so
    // it restarts in a free voice rather than staying silent until its next note.
    // An index that holds its voice does none of these.
    void settle(Handle* handle);
    // A note keeps its handle's voice or takes one (see acquire).
    void start(Handle* handle);
    // A note that ends or restarts gives up its voice, or its wait for one.
    void end(Handle* handle);
    // A note's release: the engine's own, or remembered until it has a voice.
    void note_release(Handle* handle);
    // Stock asks for an index's object again before each note it starts there: a
    // voice the index still holds belongs to a note that has ended.
    Handle* factory(u32 index, const void* const* vtable);
    void render(Handle* handle, i32* output, const i32* parameters);
};
// Defined outside the class, so not implicitly inline: the compiler weighs each as it
// does a plain function (the adapter these came from had them as static functions).
template <class P> typename Pool<P>::Slot* Pool<P>::held(const Handle* handle) {
    return handle->slot && voices[handle->slot - 1].owner == owner(handle) ? &voices[handle->slot - 1] : nullptr;
}
template <class P> bool Pool<P>::sounding(const Slot& slot, u32 now) const {
    if (now - counted > kSilent && now - slot.since > kSilent) return false;
    return age(handles[slot.owner - 1].seen) <= 2 || age(slot.born) <= 2;
}
template <class P> void Pool<P>::begin(Slot& slot, Handle* handle, u32 now) {
    const u32 id = owner(handle);
    slot.owner = id;
    slot.next = 0;
    slot.born = blocks();
    slot.since = now;
    handle->slot = static_cast<u8>(index_of(slot) + 1);
    handle->wants = 0;
    owned_bits |= 1u << index_of(slot);
    policy.begin(slot, id);
    if (P::kRelease && handle->released) policy.release(slot, id);
}
template <class P> void Pool<P>::release(Slot& slot, u32 now) {
    policy.destroy(slot, slot.owner);
    // A note whose voice goes to a waiting note was taken: it forgets the voice, so it
    // stays silent and never asks for one again, wherever the hand-over happens.
    if (slot.next && handles[slot.owner - 1].slot == index_of(slot) + 1) handles[slot.owner - 1].slot = 0;
    slot.owner = 0;
    owned_bits &= ~(1u << index_of(slot));
    if (slot.next) begin(slot, &handles[slot.next - 1], now);
}
template <class P> typename Pool<P>::Slot* Pool<P>::pending(const Handle* handle) {
    Slot* slot = handle->slot ? &voices[handle->slot - 1] : nullptr;
    return slot && slot->owner && slot->next == owner(handle) ? slot : nullptr;
}
template <class P> void Pool<P>::forget(Slot& slot) {
    if (!slot.next) return;
    const Handle& waiter = handles[slot.next - 1];
    if (age(waiter.seen) > 2 && age(waiter.asked) > 2) slot.next = 0;
}
template <class P> bool Pool<P>::ended(Slot& voice, u32 now) {
    forget(voice);
    return !voice.next && !sounding(voice, now);
}
template <class P> void Pool<P>::sweep(u32 now) {
    const u32 n = policy.count();
    for (u32 i = 0; i < n; ++i)
        if (voices[i].owner && ended(voices[i], now)) release(voices[i], now);
    waits = false;
    for (u32 i = 0; i < n; ++i)
        if (voices[i].owner && voices[i].next) waits = true;
}
template <class P> void Pool<P>::sweep_some(u32 bits, u32 now) {
    for (u32 i = 0; bits; ++i, bits >>= 1)
        if ((bits & 1) && voices[i].owner && ended(voices[i], now)) release(voices[i], now);
}
template <class P> bool Pool<P>::before(const Slot& a, const Slot& b) const {
    if (!a.next != !b.next) return !a.next;
    const bool a_young = age(a.born) < kYoung, b_young = age(b.born) < kYoung;
    if (a_young != b_young) return !a_young;
    const u32 a_quiet = age(handles[a.owner - 1].seen), b_quiet = age(handles[b.owner - 1].seen);
    if (a_quiet != b_quiet) return a_quiet > b_quiet;
    return age(a.born) > age(b.born);
}
template <class P> void Pool<P>::acquire(Handle* handle, u32 now, bool steal) {
    const u32 n = policy.count();
    // A free voice first: the scan below would ask each owned voice before it
    // whether its note ended, which the last counted block's sweep (or the
    // start's, after a pause) has already settled, and then take that one.
    // The lowest free voice in one step: its bit's index (a de Bruijn multiply).
    if (const u32 free_bits = ~owned_bits & (0xffffffffu >> (32 - n))) {
        begin(voices[kLowestBit[((free_bits & (0u - free_bits)) * 0x077cb531u) >> 27]], handle, now);
        return;
    }
    Slot* open = nullptr;
    Slot* chosen = nullptr;
    for (u32 i = 0; i < n; ++i) {
        Slot& voice = voices[i];
        if (!voice.owner) { open = &voice; break; }
        if (ended(voice, now)) {
            if (!open) open = &voice;
        } else if (steal && (!chosen || before(voice, *chosen))) {
            chosen = &voice;
        }
    }
    if (open) {
        if (open->owner) release(*open, now);  // its note has ended
        begin(*open, handle, now);
        return;
    }
    handle->slot = 0;
    handle->wants = 1;
    if (!steal) return;
    if (chosen->next) {
        Handle& displaced = handles[chosen->next - 1];
        displaced.slot = 0;
        displaced.wants = 1;
    }
    chosen->next = owner(handle);
    waits = true;
    handle->slot = static_cast<u8>(index_of(*chosen) + 1);
    handle->asked = blocks();
    handle->wants = 0;
}
template <class P> void Pool<P>::settle(Handle* handle) {
    const u32 now = counted;
    if (Slot* slot = pending(handle))
        if (!sounding(*slot, now)) release(*slot, now);
    if (!held(handle) && !pending(handle)) acquire(handle, now, false);
}
template <class P> void Pool<P>::start(Handle* handle) {
    if (!policy.startable()) return;  // no storage: the note stays silent
    if (P::kRelease) handle->released = 0;
    const u32 now = sdk_voice_ticks();
    // Once the machine has stopped rendering, no block counts and sweep has not
    // run: release every ended voice before the new note takes one.
    if (now - counted > kSilent) sweep(now);
    if (pending(handle)) return;  // it starts once the voice it waits for is free
    // Stock calls the factory before each note, which frees a held voice; a
    // start without it restarts the note in place.
    if (Slot* slot = held(handle)) {
        if (!slot->next) {
            slot->born = blocks();
            slot->since = now;
            policy.restart(*slot, owner(handle));
            return;
        }
        release(*slot, now);  // its voice is fading for another note: find another
    }
    acquire(handle, now, true);
}
template <class P> void Pool<P>::end(Handle* handle) {
    if (P::kRelease) handle->released = 0;
    if (Slot* slot = held(handle)) {
        release(*slot, sdk_voice_ticks());  // a note waiting for the voice starts in it
    } else if (Slot* slot = pending(handle)) {
        slot->next = 0;
    }
    handle->slot = 0;
    handle->wants = 0;
}
template <class P> void Pool<P>::note_release(Handle* handle) {
    // Remembered either way: a note that waits, or whose voice is freed while stock still
    // renders it, gets its release when it takes a voice (begin).
    if (Slot* slot = held(handle)) policy.release(*slot, slot->owner);
    handle->released = 1;
}
template <class P> Handle* Pool<P>::factory(u32 index, const void* const* vtable) {
    if (index >= kVoiceIndices) return nullptr;
    Handle* handle = &handles[index];
    end(handle);
    handle->vtable = vtable;
    return handle;
}
template <class P> void Pool<P>::render(Handle* handle, i32* output, const i32* parameters) {
    if (__builtin_expect(handle->seen == blocks(), 0)) {
        ++block_count;
        counted = sdk_voice_ticks();
        if (__builtin_expect(waits, 0)) sweep(counted);
        else if (const u32 quiet = owned_bits & ~rendered_bits) sweep_some(quiet, counted);
        rendered_bits = 0;
    }
    handle->seen = blocks();
    const u32 now = counted;
    if (__builtin_expect(!held(handle) && (handle->slot | handle->wants), 0)) settle(handle);
    if (Slot* slot = held(handle)) {
        rendered_bits |= 1u << index_of(*slot);
        policy.render(*slot, slot->owner, output, parameters, index_of(*slot));
        // A taken note's last block fades linearly to silence, as stock fades one.
        if (slot->next) {
            const i32 frames = static_cast<i32>(block_frames), step = 0x7fffffff / (frames - 1);
            if (policy.stereo()) {
                for (i32 i = 0; i < frames; ++i)
                    for (i32 channel = 0; channel < 2; ++channel)
                        output[2 * i + channel] = q31::multiply(output[2 * i + channel], step * (frames - 1 - i));
            } else {
                for (i32 i = 0; i < frames; ++i) output[i] = q31::multiply(output[i], step * (frames - 1 - i));
            }
            release(*slot, now);
        }
    } else {
        for (u32 i = 0, n = policy.outputs(); i < n; ++i) output[i] = 0;
    }
}

// Zeroes a voice's leading `bytes` for a new owner, in whole words when it can: the
// loader's pool (a built-in synth's adapter uses voice_zero.hpp, typed).
inline void zero_bytes(void* voice, u32 bytes) {
    if (!(reinterpret_cast<unsigned long>(voice) & 3) && !(bytes & 3)) {
        typedef u32 __attribute__((may_alias)) Word;
        Word* words = static_cast<Word*>(voice);
        for (u32 i = 0; i < bytes / 4; ++i) words[i] = 0;
    } else {
        unsigned char* p = static_cast<unsigned char*>(voice);
        for (u32 i = 0; i < bytes; ++i) p[i] = 0;
    }
}
}}}
