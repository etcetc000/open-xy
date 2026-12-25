/// @file
/// @brief Which mods should run: the GUI processor's newest wanted set, and the audio processor's
/// answer to it (docs/loadable.md "Wanted set"). tests/test_loadable_wanted.py runs both sides.
#pragma once

#include "LoadContract.hpp"

namespace opxy::platform::contract {
/// A slot's state in an answer. 1-31 is the reason it was refused.
/// @var kActive
/// It runs.
/// @var kResting
/// It isn't loaded, or no longer runs.
/// @var kLeaving
/// It is on its way out of memory, so there will be another answer.
inline constexpr u32 kActive = 0, kResting = 32, kLeaving = 33;
/// A set not settled this long after it was sent is sent again (voice ticks, about 1 s).
inline constexpr u32 kRepeatTicks = 3049;

/// The newest set or answer the other processor sent: its number and a byte a slot. The board
/// receiver alone writes it. It has a higher priority than the reader, so the reader finds a
/// message whole.
template <u32 Slots> struct Newest {
    static_assert(Slots <= (kBoardBytes - kChunkHead - kTailBytes), "One chunk a message");
    volatile u32 heard; ///< Messages taken, repeats too.
    /// The set's number, 16 bits: a later one is ahead by less than 0x8000.
    volatile u32 number;
    /// How many of the rows the message had.
    volatile u32 total;
    /// A byte a slot: in a set 1 for wanted, in an answer the slot's state.
    volatile unsigned char rows[Slots];

    /// Take a message of `size` bytes, unless it is damaged or older than the one here.
    /// @param m The message: its head, a byte a slot, then its number in two bytes, low first.
    /// @param size Its bytes.
    /// @return Whether it was taken.
    bool take(const unsigned char* m, u32 size)
    {
        const u32 count = size > kChunkHead ? m[1] : 0;
        if (size != kChunkHead + count + 2 || count > Slots || m[2] || m[3] != count) {
            return false;
        }
        const u32 sent = m[size - 2] | m[size - 1] << 8;
        if (heard && ((sent - number) & 0x8000)) {
            return false;
        }
        total = count;
        for (u32 k = 0; k < count; ++k) {
            rows[k] = m[kChunkHead + k];
        }
        number = sent;
        heard = heard + 1;
        return true;
    }
};
/// Such a message's bytes in `out` (kBoardBytes).
/// @param out Where it goes.
/// @param type The message's type (kWant or kAnswer).
/// @param rows A byte a slot.
/// @param total How many slots.
/// @param number The set's number; the low 16 bits are sent.
/// @return The message's bytes, 0 when it can't be one chunk.
static u32 numbered(unsigned char* out, u32 type, const unsigned char* rows, u32 total, u32 number)
{
    const unsigned char tail[2] = {static_cast<unsigned char>(number),
                                   static_cast<unsigned char>(number >> 8)};
    return chunk(out, type, rows, total, 1, 0, tail, sizeof tail);
}

/// GUI processor: what it wants, and the set it sent last. Any task may call want; one task sends.
template <u32 Slots> struct Wanted {
    /// Whether each slot is wanted now, 0 or 1.
    volatile unsigned char wanted[Slots];
    /// `wanted` changed since `sent` was copied from it.
    volatile bool changed;
    /// The newest set has its answer, and no slot in that is leaving.
    bool settled;
    /// @var Wanted::number
    /// The newest set's number, 1-65535; 0 before the first.
    /// @var Wanted::sentAt
    /// When it was last sent, in voice ticks.
    u32 number, sentAt;
    /// The newest set as it was sent.
    unsigned char sent[Slots];

    /// Say whether a slot is wanted; only a change makes a new set.
    /// @param k The slot.
    /// @param on Whether it is wanted.
    void want(u32 k, bool on)
    {
        if (wanted[k] != on) {
            wanted[k] = on;
            changed = true;
        }
    }
    /// Whether to send `sent` now: a set that changed (the first one too), or one without its
    /// answer.
    /// @param now The time, in voice ticks.
    /// @return Whether to send it; true also starts the wait of kRepeatTicks again.
    bool due(u32 now)
    {
        if (changed || !number) {
            changed = false; // before the copy: a change during it makes another set
            for (u32 k = 0; k < Slots; ++k) {
                sent[k] = wanted[k];
            }
            number = number == 0xffff ? 1 : number + 1;
            settled = false;
        } else if (settled || now - sentAt < kRepeatTicks) {
            return false;
        }
        sentAt = now;
        return true;
    }
    /// Whether an answer is to the newest set. One that says a slot is leaving doesn't settle it.
    /// @param a The answer.
    /// @return True when it is.
    bool answered(const Newest<Slots>& a)
    {
        if (a.number != number) {
            return false;
        }
        settled = true;
        for (u32 k = 0; k < a.total; ++k) {
            settled = settled && a.rows[k] != kLeaving;
        }
        return true;
    }
};

/// Audio processor: work towards the newest set. `step(k, wanted)` brings slot k there and returns
/// its state. A newer set is looked for after every slot, and work starts again with it. Slots go
/// to rest before others start. Returns the number of the set `states` are for.
/// @param set The newest set, which the board receiver may change meanwhile.
/// @param states Receives each slot's state, a byte a slot.
/// @param slots How many slots.
/// @param step Called as above, on the worker.
/// @return That set's number.
template <u32 Slots, class Step>
static u32 work(const Newest<Slots>& set, unsigned char* states, u32 slots, const Step& step)
{
    for (;;) {
        const u32 number = set.number;
        bool same = true;
        for (u32 at = 0; same && at < 2 * slots; ++at) {
            const u32 k = at % slots;
            const bool wanted = k < set.total && set.rows[k];
            if (wanted == (at >= slots)) {
                states[k] = static_cast<unsigned char>(step(k, wanted));
            }
            same = set.number == number;
        }
        if (same) {
            return number;
        }
    }
}
} // namespace opxy::platform::contract
