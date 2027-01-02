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
/// It isn't loaded, or no longer runs. An answer leaves out the slots in this state.
/// @var kLeaving
/// It is on its way out of memory, so there will be another answer.
inline constexpr u32 kActive = 0, kResting = 64, kLeaving = 65;
/// What a set says of a slot, a bit each. It leaves out the slots it says nothing of.
/// @var kWanted
/// It should run.
/// @var kBlamed
/// It isn't wanted: the GUI processor's last crash is blamed on it, and its file had this CRC.
inline constexpr u32 kWanted = 1, kBlamed = 2;
/// A set not settled this long after it was sent is sent again (voice ticks, about 1 s).
inline constexpr u32 kRepeatTicks = 3049;

// A set or an answer names the slots it is about, a row each. It goes in as many parts as it needs,
// each [type, the set's number (2 bytes), how many rows in all (2), the first row here (2)] and
// rows of [slot (2), what it says of it, CRC-32 (4)], low bytes first.
/// @var kBoardBytes
/// The most bytes one part has.
/// @var kPartHead
/// The bytes before a part's rows.
/// @var kWantRowBytes
/// The bytes of a row.
/// @var kPartRows
/// The most rows one part has.
inline constexpr u32 kBoardBytes = 249, kPartHead = 7, kWantRowBytes = 7,
                     kPartRows = (kBoardBytes - kPartHead) / kWantRowBytes;
/// Two bytes of a message.
/// @param m Where they are.
/// @return The number.
static u32 half(const unsigned char* m)
{
    return m[0] | m[1] << 8;
}
/// Write a part's next number.
/// @param to Where it goes, moved past it.
/// @param value The number.
/// @param bytes How many of its bytes, the low ones first.
static void putBytes(unsigned char*& to, u32 value, u32 bytes)
{
    for (u32 i = 0; i < bytes; ++i) {
        *to++ = static_cast<unsigned char>(value >> (8 * i));
    }
}
/// Send a set or an answer.
/// @param type The message's type (kWant or kAnswer).
/// @param says What it says of each slot, a byte a slot.
/// @param slots How many slots there are.
/// @param silence What a slot is left out for.
/// @param number The set's number; the low 16 bits are sent.
/// @param crcOf Called with each slot in it, for the CRC of its row.
/// @param send Called with each part and its bytes, in order; at least one.
template <class Crc, class Send>
static void sendRows(u32 type, const unsigned char* says, u32 slots, u32 silence, u32 number,
                     const Crc& crcOf, const Send& send)
{
    u32 total = 0;
    for (u32 k = 0; k < slots; ++k) {
        total += says[k] != silence;
    }
    unsigned char part[kBoardBytes];
    u32 k = 0;
    for (u32 first = 0; first < total || !first; first += kPartRows) {
        unsigned char* to = part;
        putBytes(to, type, 1);
        putBytes(to, number, 2);
        putBytes(to, total, 2);
        putBytes(to, first, 2);
        for (u32 n = 0; n < kPartRows && first + n < total; ++k) {
            if (says[k] != silence) {
                putBytes(to, k, 2);
                putBytes(to, says[k], 1);
                putBytes(to, crcOf(k), 4);
                ++n;
            }
        }
        send(part, static_cast<u32>(to - part));
    }
}

/// The newest set or answer the other processor sent. The board receiver alone writes it. It has a
/// higher priority than the reader, so the reader finds a message whole.
struct Newest {
    volatile u32 heard; ///< Messages taken, repeats too.
    /// The set's number, 16 bits: a later one is ahead by less than 0x8000.
    volatile u32 number;
    volatile unsigned char* says; ///< What it says of each slot, a byte a slot.
    volatile u32* crcs;           ///< The CRC it gave for each slot.
    /// The rows of the message that is coming, with room for one a slot.
    unsigned char* coming;
    /// Whether the plan is known; before that nothing is taken, and it comes again.
    volatile bool open;
    /// How many slots those have room for.
    u32 slots;
    /// What it says of a slot it leaves out.
    u32 silence;
    /// @var Newest::sent
    /// The number of the message that is coming.
    /// @var Newest::total
    /// How many rows it has.
    /// @var Newest::got
    /// How many of them are here, without a gap.
    u32 sent, total, got;

    /// Take a part, unless it is damaged, out of order or of an older message than the one here.
    /// @param m The part.
    /// @param size Its bytes.
    /// @return Whether it made a message whole.
    bool take(const unsigned char* m, u32 size)
    {
        if (!open || size < kPartHead || size > kBoardBytes || (size - kPartHead) % kWantRowBytes) {
            return false;
        }
        const u32 n = (size - kPartHead) / kWantRowBytes;
        const u32 from = half(m + 1);
        const u32 rows = half(m + 3);
        const u32 first = half(m + 5);
        if (first + n > rows || (n < kPartRows && first + n != rows) ||
            (heard && ((from - number) & 0x8000))) {
            return false;
        }
        if (!first) {
            sent = from, total = rows, got = 0;
        } else if (from != sent || rows != total || first != got) {
            return false; // a part was lost: the message comes again
        }
        // The rows are in the slots' order, so one that finds no room is about no slot here.
        for (u32 i = 0; i < n && first + i < slots; ++i) {
            for (u32 b = 0; b < kWantRowBytes; ++b) {
                coming[(first + i) * kWantRowBytes + b] = m[kPartHead + i * kWantRowBytes + b];
            }
        }
        got += n;
        if (got != total) {
            return false;
        }
        for (u32 k = 0; k < slots; ++k) {
            says[k] = static_cast<unsigned char>(silence);
        }
        for (u32 i = 0; i < total && i < slots; ++i) {
            const unsigned char* const row =
                coming + static_cast<__UINTPTR_TYPE__>(i * kWantRowBytes);
            if (const u32 k = half(row); k < slots) {
                says[k] = row[2];
                crcs[k] = half(row + 3) | half(row + 5) << 16;
            }
        }
        number = from;
        heard = heard + 1;
        return true;
    }
};

/// GUI processor: what it wants, and the set it sent last. Any task may call want; one task sends.
struct Wanted {
    /// Whether each slot is wanted now, 0 or 1.
    volatile unsigned char* wanted;
    /// The newest set as it was sent, kWanted a slot.
    unsigned char* sent;
    /// How many slots those have room for.
    u32 slots;
    /// `wanted` changed since `sent` was copied from it.
    volatile bool changed;
    /// The newest set has its answer, and no slot in that is leaving.
    bool settled;
    /// @var Wanted::number
    /// The newest set's number, 1-65535; 0 before the first.
    /// @var Wanted::sentAt
    /// When it was last sent, in voice ticks.
    u32 number, sentAt;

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
            for (u32 k = 0; k < slots; ++k) {
                sent[k] = wanted[k] ? kWanted : 0;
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
    bool answered(const Newest& a)
    {
        if (a.number != number) {
            return false;
        }
        settled = true;
        for (u32 k = 0; k < a.slots; ++k) {
            settled = settled && a.says[k] != kLeaving;
        }
        return true;
    }
};

/// Audio processor: work towards the newest set. `step(k, wanted)` brings slot k there and returns
/// its state. A newer set is looked for after every slot, and work starts again with it. Slots go
/// to rest before others start. Returns the number of the set `states` are for.
/// @param set The newest set, which the board receiver may change meanwhile.
/// @param states Receives each slot's state, a byte a slot.
/// @param step Called as above, on the worker.
/// @return That set's number.
template <class Step> static u32 work(const Newest& set, unsigned char* states, const Step& step)
{
    for (;;) {
        const u32 number = set.number;
        bool same = true;
        for (u32 at = 0; same && at < 2 * set.slots; ++at) {
            const u32 k = at < set.slots ? at : at - set.slots;
            const bool wanted = (set.says[k] & kWanted) != 0;
            if (wanted == (at >= set.slots)) {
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
