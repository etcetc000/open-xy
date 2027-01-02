/// @file
/// @brief The synth voice pool every synth adapter shares.
///
/// A built-in synth's adapter (voice.cpp.in) has its engine's callbacks inlined; the startup
/// loader's (LoadedVoices.hpp) reaches a loaded synth's through the file's entry table. A fix
/// here reaches both, and a loaded synth with no rebuild.
///
/// Stock creates one machine object per voice index, 0..255, and calls it through an 11-entry
/// method table, never checking for a missing one. Each index gets a small handle, and the
/// machine's voiceCapacity voices go to handles as their notes start. Stock never calls destroy
/// for a note: it renders an index each block while its note sounds and stops once the note has
/// ended or stock has taken the index's voice. So a voice whose index missed two blocks of
/// renders, or a long pause, is free again, and a new note takes a free voice, else one stock has
/// stopped rendering. One spare voice covers a note that ended just before another starts, and the
/// pool never exceeds stock's 27 voice slots plus that spare. Only when more notes sound than that
/// (a small capacity, or several tracks) does a note take a sounding voice; as stock does with a
/// voice it takes, that note fades out over one block and the new note starts in the voice from
/// the next. When stock takes a voice at its own limit it fades that note, then restarts the same
/// index, whose factory call frees the voice. A note the adapter took renders silence; any other
/// note stock renders without a voice (its voice was freed as ended, but stock still renders it)
/// takes a free one again.
#pragma once

#include <opxy/audio.hpp>
#include <opxy/q31.hpp>
#include <opxy/types.hpp>

/// @return The adapter's clock (voice_clock.s): ticks of 2^17 CPU cycles, about 0.33 ms.
// NOLINTNEXTLINE(readability-identifier-naming) Named as its assembly symbol.
extern "C" opxy::u32 sdk_voice_ticks() __asm__("sdk_voice_ticks");

namespace opxy::platform::pool {
/// Stock's voice indices; every one gets a handle.
constexpr u32 kVoiceIndices = 256;
/// Stock sounds at most 27 notes at once, in its 27 voice slots (8d51c994), so a larger pool
/// would never be used.
constexpr u32 kStockVoices = 27;
/// Blocks stock spares a new voice for.
constexpr u32 kYoungBlocks = 8;
/// Ticks, about 20 ms of CPU, without a counted block: every note has ended.
constexpr u32 kSilentTicks = 60;
/// Blocks a stamp may lag while its note still sounds.
constexpr u32 kSoundingBlocks = 2;

/// @brief The voices a machine's pool holds.
/// @param capacity The machine's voiceCapacity.
/// @return The capacity up to stock's 27, plus one voice for a note that ended just before
/// another starts.
constexpr u32 voicesFor(u32 capacity)
{
    return (capacity < kStockVoices ? capacity : kStockVoices) + 1;
}

/// The object stock holds per voice index, 12 bytes: the method table first, as stock reads it.
struct Handle {
    /// The machine's 11 stock methods.
    const void* const* vtable;
    /// The block it last rendered in.
    u16 seen;
    /// The block its note began to wait for a voice.
    u16 asked;
    /// Its voice plus one, or 0.
    u8 slot;
    /// Its note started but lost its wait for a voice.
    u8 wants : 1;
    /// Its note was released before it had a voice.
    u8 released : 1;
    /// The pending or most recent strike, 1..127, retained across waits.
    u8 velocity;
    /// Its place in Pool::handles, for a loaded synth's methods (LoadedVoices.hpp machineOf).
    u8 index;
};
static_assert(sizeof(void*) != 4 || sizeof(Handle) == 12, "Handle layout");

/// A voice's bookkeeping, which a policy's Slot extends.
struct SlotBase {
    /// The voice ID it plays, or 0 when free.
    u32 owner;
    /// The tick its note started at.
    u32 since;
    /// The voice ID of a note waiting while this one fades, or 0.
    u32 next;
    /// The block its note started in.
    u16 born;
};

/// The lowest set bit's index from its de Bruijn product (Pool::acquire). Each unit has its own
/// copy: an inline one is a global, which two synths in one build would both define.
constexpr u8 kLowestBit[32] = {0,  1,  28, 2,  29, 14, 24, 3, 30, 22, 20, 15, 25, 17, 4,  8,
                               31, 27, 13, 23, 21, 19, 16, 7, 26, 12, 18, 6,  11, 5,  10, 9};

/// @brief Stock's calls on a machine's handles, mapped onto its engine's callbacks.
///
/// The interface version (sdk/abi/exports.json) covers the pool's behaviour, not its layout: only
/// the runtime and generated adapters see a Pool. All of it may start as zeroes.
///
/// @tparam Policy The machine's side, an object in the pool (empty for a built-in synth):
///   - `Slot`: a voice's bookkeeping, a SlotBase and the policy's own;
///   - `kMaxVoices`: the slot array's length, at most 32;
///   - `kRelease`: whether the machine can have a release callback;
///   - `u32 count()`: the voices in use, at most kMaxVoices;
///   - `u32 outputs()`: words a block's output holds, 64 mono and 128 stereo;
///   - `bool stereo()`;
///   - `bool startable()`: whether a note may start at all (a heap arena may be missing);
///   - `begin(Slot&, u32 id, u32 velocity)`: a voice's new note (storage zeroed, then initialize, start);
///   - `restart(Slot&, u32 id, u32 velocity)`: a held voice's note again (start);
///   - `destroy(Slot&, u32 owner)` and `release(Slot&, u32 owner)`;
///   - `render(Slot&, u32 owner, i32* output, const i32* parameters, u32 voice)`.
template <class Policy> struct Pool {
    /// A voice's bookkeeping.
    using Slot = typename Policy::Slot;
    static_assert(Policy::kMaxVoices <= 32, "One bit per voice");

    /// The machine's storage and callbacks.
    Policy policy;
    /// One per stock voice index.
    Handle handles[kVoiceIndices];
    /// The machine's voices; the first Policy::count() are used.
    Slot voices[Policy::kMaxVoices];
    /// @brief Stock blocks counted, less one, so a zeroed pool starts at block 1, past every
    /// handle's zero stamp.
    ///
    /// Stock renders each sounding index once per block, so an index rendering a second time
    /// starts the next one. The count stands still while nothing of the machine renders; the CPU
    /// clock (read once per counted block) then tells that every note has ended. A sounding
    /// machine counts a block every 1.45 ms, about 4.4 ticks; the threshold leaves room for stock
    /// rendering several blocks per audio interrupt, and an idle core only slows the clock. Block
    /// stamps wrap; only short ages matter.
    u16 blockCount;
    /// The tick of the last counted block.
    u32 counted;
    /// Bit i is set while voices[i] has an owner, so a block's sweep asks only voices it could
    /// free.
    u32 ownedBits;
    /// The voices their notes' indices rendered since the last counted block.
    u32 renderedBits;
    /// Whether a note may be waiting for a voice: set when one starts to, recomputed by each full
    /// sweep.
    bool waits;

    /// @return The current block's stamp.
    u16 blocks() const
    {
        return static_cast<u16>(blockCount + 1);
    }
    /// @param stamp An earlier block's stamp.
    /// @return Blocks since it.
    u32 age(u16 stamp) const
    {
        return static_cast<u16>(blocks() - stamp);
    }
    /// @param handle One of the pool's handles.
    /// @return Its stable nonzero voice ID: the stock voice index plus one.
    u32 owner(const Handle* handle) const
    {
        return static_cast<u32>(handle - handles) + 1;
    }
    /// @param slot One of the pool's voices.
    /// @return Its index.
    u32 indexOf(const Slot& slot) const
    {
        return static_cast<u32>(&slot - voices);
    }
    /// @param handle One of the pool's handles.
    /// @return The voice it still holds, or null if its voice went to another note.
    Slot* held(const Handle* handle);
    /// @brief Whether stock may still sound a voice's note.
    ///
    /// Its index rendered, or its note started, within the last two counted blocks, unless the
    /// machine has stopped rendering and the note did not just start. A block is counted at the
    /// first second render, so an index rendered earlier in that same block still carries the
    /// previous count.
    /// @param slot An owned voice.
    /// @param now The current tick.
    /// @return Whether it may.
    bool sounding(const Slot& slot, u32 now) const;
    /// @brief Gives a voice to a note: zeroed, initialized and started.
    /// @param slot A free voice.
    /// @param handle The note's handle.
    /// @param now The current tick.
    void begin(Slot& slot, Handle* handle, u32 now);
    /// @brief Ends a voice's note; a note waiting for the voice starts in it.
    /// @param slot An owned voice.
    /// @param now The current tick.
    void release(Slot& slot, u32 now);
    /// @param handle One of the pool's handles.
    /// @return The voice its note waits for while that voice's note fades, or null.
    Slot* pending(const Handle* handle);
    /// @brief Forgets a note waiting for a voice once stock no longer renders it.
    /// @param slot The voice waited for.
    void forget(Slot& slot);
    /// @brief Whether an owned voice's note has ended: no note waits for it (a waiting note stock
    /// no longer renders is forgotten first) and stock no longer sounds it.
    /// @param voice An owned voice.
    /// @param now The current tick.
    /// @return Whether it has.
    bool ended(Slot& voice, u32 now);
    /// @brief Releases the voices of notes stock has stopped rendering, once per block, so destroy
    /// runs soon after a note ends while the machine still renders.
    /// @param now The current tick.
    void sweep(u32 now);
    /// @brief The sweep for some voices only, in the sweep's order.
    ///
    /// With no note waiting, a voice whose index rendered since the last counted block is still
    /// sounding (its index's stamp is this block's or the one before, and the sweep runs at that
    /// block's tick) and has no waiter to forget: the full sweep would leave it as it is. So a
    /// counted block asks only the others.
    /// @param bits The voices to ask, a bit each.
    /// @param now The current tick.
    void sweepSome(u32 bits, u32 now);
    /// @brief Which sounding voice a note takes first: one no other note waits for, then one past
    /// its first 8 blocks, then the one rendered least recently, then the one whose note started
    /// first.
    /// @param a A sounding voice.
    /// @param b Another.
    /// @return Whether `a` goes before `b`.
    bool before(const Slot& a, const Slot& b) const;
    /// @brief Finds a note a voice: a free one, else one stock no longer renders, else, if it may
    /// steal, a sounding one (see before), whose note fades out over its next block while this one
    /// waits.
    ///
    /// Should every voice already fade for a waiting note, this note waits in place of that one,
    /// which has not yet sounded and asks again for a free voice as it renders.
    /// @param handle The note's handle.
    /// @param now The current tick.
    /// @param steal Whether it may take a sounding voice.
    void acquire(Handle* handle, u32 now, bool steal);
    /// @brief What a render does for an index that does not hold its voice.
    ///
    /// A waiting note takes its voice once stock has stopped rendering the note there, which would
    /// otherwise fade itself out on its next render, and a note that lost its wait takes a voice
    /// once one is free. So does a note whose voice was freed as ended while stock still renders it
    /// (its index missed renders, or the clock jumped during an audio stall): stock rendering the
    /// index means its note sounds, so it restarts in a free voice rather than staying silent until
    /// its next note. An index that holds its voice does none of these.
    /// @param handle The index's handle.
    void settle(Handle* handle);
    /// @brief Stock starts a note: it keeps its handle's voice or takes one (see acquire).
    /// @param handle The note's handle.
    void start(Handle* handle);
    /// @brief A note that ends or restarts gives up its voice, or its wait for one.
    /// @param handle The note's handle.
    void end(Handle* handle);
    /// @brief A note's release: the engine's own, or remembered until it has a voice.
    /// @param handle The note's handle.
    void noteRelease(Handle* handle);
    /// @brief Stock asks for an index's object again before each note it starts there: a voice the
    /// index still holds belongs to a note that has ended.
    /// @param index Stock's voice index.
    /// @param vtable The machine's method table.
    /// @return The index's handle, or null for one stock never uses.
    Handle* factory(u32 index, const void* const* vtable);
    /// @brief Renders one block of an index's note, or silence without a voice.
    /// @param handle The index's handle.
    /// @param output The block, Policy::outputs() words.
    /// @param parameters The track record stock renders the voice with.
    void render(Handle* handle, i32* output, const i32* parameters);
};

// Defined outside the class, so not implicitly inline: the compiler weighs each as it does a plain
// function.
template <class Policy> typename Pool<Policy>::Slot* Pool<Policy>::held(const Handle* handle)
{
    if (!handle->slot) {
        return nullptr;
    }
    Slot& slot = voices[handle->slot - 1];
    return slot.owner && &handles[slot.owner - 1] == handle ? &slot : nullptr;
}

template <class Policy> bool Pool<Policy>::sounding(const Slot& slot, u32 now) const
{
    if (now - counted > kSilentTicks && now - slot.since > kSilentTicks) {
        return false;
    }
    return age(handles[slot.owner - 1].seen) <= kSoundingBlocks ||
           age(slot.born) <= kSoundingBlocks;
}

template <class Policy> void Pool<Policy>::begin(Slot& slot, Handle* handle, u32 now)
{
    const u32 id = owner(handle);
    slot.owner = id;
    slot.next = 0;
    slot.born = blocks();
    slot.since = now;
    handle->slot = static_cast<u8>(indexOf(slot) + 1);
    handle->wants = 0;
    ownedBits |= 1u << indexOf(slot);
    policy.begin(slot, id, handle->velocity);
    if (Policy::kRelease && handle->released) {
        policy.release(slot, id);
    }
}

template <class Policy> void Pool<Policy>::release(Slot& slot, u32 now)
{
    policy.destroy(slot, slot.owner);
    // A note whose voice goes to a waiting note was taken: it forgets the voice, so it stays silent
    // and never asks for one again, wherever the hand-over happens.
    if (slot.next && handles[slot.owner - 1].slot == indexOf(slot) + 1) {
        handles[slot.owner - 1].slot = 0;
    }
    slot.owner = 0;
    ownedBits &= ~(1u << indexOf(slot));
    if (slot.next) {
        begin(slot, &handles[slot.next - 1], now);
    }
}

template <class Policy> typename Pool<Policy>::Slot* Pool<Policy>::pending(const Handle* handle)
{
    Slot* slot = handle->slot ? &voices[handle->slot - 1] : nullptr;
    return slot && slot->owner && slot->next == owner(handle) ? slot : nullptr;
}

template <class Policy> void Pool<Policy>::forget(Slot& slot)
{
    if (!slot.next) {
        return;
    }
    const Handle& waiter = handles[slot.next - 1];
    if (age(waiter.seen) > kSoundingBlocks && age(waiter.asked) > kSoundingBlocks) {
        slot.next = 0;
    }
}

template <class Policy> bool Pool<Policy>::ended(Slot& voice, u32 now)
{
    forget(voice);
    return !voice.next && !sounding(voice, now);
}

template <class Policy> void Pool<Policy>::sweep(u32 now)
{
    const u32 count = policy.count();
    for (u32 i = 0; i < count; ++i) {
        if (voices[i].owner && ended(voices[i], now)) {
            release(voices[i], now);
        }
    }
    waits = false;
    for (u32 i = 0; i < count; ++i) {
        if (voices[i].owner && voices[i].next) {
            waits = true;
        }
    }
}

template <class Policy> void Pool<Policy>::sweepSome(u32 bits, u32 now)
{
    for (u32 i = 0; bits; ++i, bits >>= 1) {
        if ((bits & 1) && voices[i].owner && ended(voices[i], now)) {
            release(voices[i], now);
        }
    }
}

template <class Policy> bool Pool<Policy>::before(const Slot& a, const Slot& b) const
{
    if (!a.next != !b.next) {
        return !a.next;
    }
    const bool aYoung = age(a.born) < kYoungBlocks;
    const bool bYoung = age(b.born) < kYoungBlocks;
    if (aYoung != bYoung) {
        return !aYoung;
    }
    const u32 aQuiet = age(handles[a.owner - 1].seen);
    const u32 bQuiet = age(handles[b.owner - 1].seen);
    if (aQuiet != bQuiet) {
        return aQuiet > bQuiet;
    }
    return age(a.born) > age(b.born);
}

template <class Policy> void Pool<Policy>::acquire(Handle* handle, u32 now, bool steal)
{
    const u32 count = policy.count();
    // A free voice first: the scan below would ask each owned voice before it whether its note
    // ended, which the last counted block's sweep (or the start's, after a pause) has already
    // settled, and then take that one. The lowest free voice in one step: its bit's index (a
    // de Bruijn multiply).
    if (const u32 freeBits = ~ownedBits & (0xffffffffu >> (32 - count))) {
        begin(voices[kLowestBit[((freeBits & (0u - freeBits)) * 0x077cb531u) >> 27]], handle, now);
        return;
    }
    Slot* open = nullptr;
    Slot* chosen = nullptr;
    for (u32 i = 0; i < count; ++i) {
        Slot& voice = voices[i];
        if (!voice.owner) {
            open = &voice;
            break;
        }
        if (ended(voice, now)) {
            if (!open) {
                open = &voice;
            }
        } else if (steal && (!chosen || before(voice, *chosen))) {
            chosen = &voice;
        }
    }
    if (open) {
        if (open->owner) {
            release(*open, now); // its note has ended
        }
        begin(*open, handle, now);
        return;
    }
    handle->slot = 0;
    handle->wants = 1;
    if (!steal) {
        return;
    }
    if (chosen->next) {
        Handle& displaced = handles[chosen->next - 1];
        displaced.slot = 0;
        displaced.wants = 1;
    }
    chosen->next = owner(handle);
    waits = true;
    handle->slot = static_cast<u8>(indexOf(*chosen) + 1);
    handle->asked = blocks();
    handle->wants = 0;
}

template <class Policy> void Pool<Policy>::settle(Handle* handle)
{
    const u32 now = counted;
    if (Slot* slot = pending(handle)) {
        if (!sounding(*slot, now)) {
            release(*slot, now);
        }
    }
    if (!held(handle) && !pending(handle)) {
        acquire(handle, now, false);
    }
}

template <class Policy> void Pool<Policy>::start(Handle* handle)
{
    if (!policy.startable()) {
        return; // no storage: the note stays silent
    }
    if (Policy::kRelease) {
        handle->released = 0;
    }
    const u32 now = sdk_voice_ticks();
    // Once the machine has stopped rendering, no block counts and sweep has not run: release every
    // ended voice before the new note takes one.
    if (now - counted > kSilentTicks) {
        sweep(now);
    }
    if (pending(handle)) {
        return; // it starts once the voice it waits for is free
    }
    // Stock calls the factory before each note, which frees a held voice; a start without it
    // restarts the note in place.
    if (Slot* slot = held(handle)) {
        if (!slot->next) {
            slot->born = blocks();
            slot->since = now;
            policy.restart(*slot, owner(handle), handle->velocity);
            return;
        }
        release(*slot, now); // its voice is fading for another note: find another
    }
    acquire(handle, now, true);
}

template <class Policy> void Pool<Policy>::end(Handle* handle)
{
    if (Policy::kRelease) {
        handle->released = 0;
    }
    if (Slot* slot = held(handle)) {
        release(*slot, sdk_voice_ticks()); // a note waiting for the voice starts in it
    } else if (Slot* waited = pending(handle)) {
        waited->next = 0;
    }
    handle->slot = 0;
    handle->wants = 0;
}

template <class Policy> void Pool<Policy>::noteRelease(Handle* handle)
{
    // Remembered either way: a note that waits, or whose voice is freed while stock still renders
    // it, gets its release when it takes a voice (begin).
    if (Slot* slot = held(handle)) {
        policy.release(*slot, slot->owner);
    }
    handle->released = 1;
}

template <class Policy> Handle* Pool<Policy>::factory(u32 index, const void* const* vtable)
{
    if (index >= kVoiceIndices) {
        return nullptr;
    }
    Handle* handle = &handles[index];
    end(handle);
    handle->vtable = vtable;
    handle->velocity = 127;
    return handle;
}

// L2 copies the render entry. Inline its loop so it stays on chip even when GCC
// would call a separate template instantiation by its absolute address in DDR.
template <class Policy>
[[gnu::always_inline]] inline void Pool<Policy>::render(Handle* handle, i32* output,
                                                        const i32* parameters)
{
    if (__builtin_expect(handle->seen == blocks(), 0)) {
        ++blockCount;
        counted = sdk_voice_ticks();
        if (__builtin_expect(waits, 0)) {
            sweep(counted);
        } else if (const u32 quiet = ownedBits & ~renderedBits) {
            sweepSome(quiet, counted);
        }
        renderedBits = 0;
    }
    handle->seen = blocks();
    const u32 now = counted;
    Slot* slot = held(handle);
    if (__builtin_expect(!slot && (handle->slot | handle->wants), 0)) {
        settle(handle);
        slot = held(handle);
    }
    if (!slot) {
        const u32 words = policy.outputs();
        for (u32 i = 0; i < words; ++i) {
            output[i] = 0;
        }
        return;
    }
    const u32 index = handle->slot - 1;
    renderedBits |= 1u << index;
    policy.render(*slot, slot->owner, output, parameters, index);
    if (!slot->next) {
        return;
    }
    // A taken note's last block fades linearly to silence, as stock fades one.
    const i32 frames = static_cast<i32>(block_frames);
    const i32 step = 0x7fffffff / (frames - 1);
    if (policy.stereo()) {
        for (i32 i = 0; i < frames; ++i) {
            for (i32 channel = 0; channel < 2; ++channel) {
                output[2 * i + channel] =
                    q31::multiply(output[2 * i + channel], step * (frames - 1 - i));
            }
        }
    } else {
        for (i32 i = 0; i < frames; ++i) {
            output[i] = q31::multiply(output[i], step * (frames - 1 - i));
        }
    }
    release(*slot, now);
}

/// @brief Zeroes storage the loader holds by size, in whole words when it can (a built-in synth's
/// adapter uses VoiceZero.hpp, typed).
/// @param storage The storage.
/// @param bytes Its leading bytes to clear.
inline void zeroBytes(void* storage, u32 bytes)
{
    if (!(reinterpret_cast<__UINTPTR_TYPE__>(storage) & 3) && !(bytes & 3)) {
        using Word = u32 __attribute__((may_alias));
        Word* words = static_cast<Word*>(storage);
        for (u32 i = 0; i < bytes / 4; ++i) {
            words[i] = 0;
        }
        return;
    }
    u8* out = static_cast<u8*>(storage);
    for (u32 i = 0; i < bytes; ++i) {
        out[i] = 0;
    }
}
} // namespace opxy::platform::pool
