/// @file
/// @brief Which mods should run: the GUI processor's newest wanted set, and the audio processor's
/// answer to it (docs/loadable.md "Wanted set"). tests/test_loadable_wanted.py runs both sides.
#pragma once

#include "LoadContract.hpp"

namespace opxy::platform::contract {
/// A slot's state in an answer. 1-63 is the reason it was refused.
/// @var kActive
/// It runs.
/// @var kResting
/// It isn't loaded, or no longer runs.
/// @var kLeaving
/// It is on its way out of memory, so there will be another answer.
inline constexpr u32 kActive = 0, kResting = 64, kLeaving = 65;
/// A set not settled this long after it was sent is sent again (voice ticks, about 1 s).
inline constexpr u32 kRepeatTicks = 3049;

// Keep sets and answers atomic. The header is type, count (little endian), payload bytes.
// Only large plans need packing: every allowed state fits in seven bits.
/// @var kSetHead
/// Bytes for the message type, slot count and payload length.
/// @var kSetTail
/// Bytes for the set number after the payload.
/// @var kSetRoom
/// Payload bytes available in one board message.
inline constexpr u32 kSetHead = 4, kSetTail = 2, kSetRoom = kBoardBytes - kSetHead - kSetTail;
/// @param count Slots in a set or answer.
/// @return Payload bytes, without the header and set number.
constexpr u32 setBytes(u32 count)
{
    return count <= kSetRoom ? count : (count * 7 + 7) / 8;
}

/// The newest set or answer the other processor sent: its number and a byte a slot. The board
/// receiver alone writes it. It has a higher priority than the reader, so the reader finds a
/// message whole.
template <u32 Slots> struct Newest {
    static_assert(setBytes(Slots) <= kSetRoom && kLeaving < 128, "One chunk a message");
    volatile u32 heard; ///< Messages taken, repeats too.
    /// The set's number, 16 bits: a later one is ahead by less than 0x8000.
    volatile u32 number;
    /// How many of the rows the message had.
    volatile u32 total;
    /// A byte a slot: in a set 1 for wanted, in an answer the slot's state.
    volatile unsigned char rows[Slots];

    /// Take a message of `size` bytes, unless it is damaged or older than the one here.
    /// @param m The message: its head, the states, then its number in two bytes, low first.
    /// @param size Its bytes.
    /// @return Whether it was taken.
    bool take(const unsigned char* m, u32 size)
    {
        if (size < kSetHead + kSetTail || size > kBoardBytes) {
            return false;
        }
        const u32 count = m[1] | m[2] << 8;
        if (count > Slots || m[3] != setBytes(count) || size != kSetHead + m[3] + kSetTail) {
            return false;
        }
        const u32 sent = m[size - 2] | m[size - 1] << 8;
        if (heard && ((sent - number) & 0x8000)) {
            return false;
        }
        total = count;
        const unsigned char* payload = m + kSetHead;
        if (count <= kSetRoom) {
            for (u32 k = 0; k < count; ++k) {
                rows[k] = payload[k];
            }
        } else {
            for (u32 k = 0; k < count; ++k) {
                const u32 bit = 7 * k;
                const unsigned char* p = payload + bit / 8;
                // The number follows the payload, so even the last pair is in bounds.
                rows[k] = static_cast<unsigned char>(((p[0] | p[1] << 8) >> (bit % 8)) & 127);
            }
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
    if (total > kSetRoom * 8 / 7) {
        return 0;
    }
    out[0] = static_cast<unsigned char>(type);
    out[1] = static_cast<unsigned char>(total);
    out[2] = static_cast<unsigned char>(total >> 8);
    out[3] = static_cast<unsigned char>(setBytes(total));
    u32 at = kSetHead;
    if (total <= kSetRoom) {
        for (u32 k = 0; k < total; ++k) {
            out[at++] = rows[k];
        }
    } else {
        u32 bits = 0, used = 0;
        for (u32 k = 0; k < total; ++k) {
            bits |= (rows[k] & 127u) << used;
            used += 7;
            if (used >= 8) {
                out[at++] = static_cast<unsigned char>(bits);
                bits >>= 8;
                used -= 8;
            }
        }
        if (used) {
            out[at++] = static_cast<unsigned char>(bits);
        }
    }
    out[at++] = static_cast<unsigned char>(number);
    out[at++] = static_cast<unsigned char>(number >> 8);
    return at;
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
