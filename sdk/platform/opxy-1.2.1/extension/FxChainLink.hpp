/// @file
// The control link: one send's second effect and its settings, from the controller to the audio
// processor, as ten of stock's global parameter messages (8d4dc84c). Stock uses IDs 0-3 and the SDK
// 128-160 and 200-230.
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace platform {
namespace fx_chain {
using opxy::i32;
using opxy::u32;
/// The track word that holds the shift row of a send's first effect; stock delivers it to the audio
/// side, and the next one too.
constexpr u32 kFirstRow = 36;
/// The word that holds the second effect's.
constexpr u32 kSecondRow = 47;
/// Effect numbers are stock's, below its table's limit; 0 is the delay.
const u32 effect_limit = 63;
/// The number of an empty slot: stock's "none", which no effect ever has.
const u32 empty = 33;
/// Effects on a send, stock's first one included.
const u32 positions = 2;
/// Stock's message ID for a group's header; its eight settings follow.
const u32 first_id = 240;
/// The ID for the header again, which commits the group.
const u32 commit_id = first_id + 9;

/// What one second slot holds.
struct Slot {
    u32 effect;    ///< Its number, or empty.
    u32 epoch;     ///< Changes when the effect must start afresh.
    i32 values[8]; ///< The effect's settings, Q31.
    bool parallel; ///< It hears the send itself, not the first effect.
};
/// @brief What both second slots hold at start-up, on both processors.
/// @return An empty slot.
constexpr Slot initialSlot()
{
    return {empty, 0, {}, false};
}

/// @brief Sends a slot: a header, its eight settings, and the header again to commit it.
/// @param sendWord Sends one message: its ID and its value.
/// @param send 0 for FX I, 1 for FX II.
/// @param slot What the second slot is to hold.
/// @param sequence A count that differs from the last group's.
template <class Send> void publish(Send sendWord, u32 send, const Slot& slot, u32 sequence)
{
    const i32 header =
        static_cast<i32>(send | (slot.effect & 63) << 1 | (slot.epoch & 255) << 7 |
                         static_cast<u32>(slot.parallel) << 15 | (sequence & 0x7fff) << 16);
    sendWord(first_id, header);
    for (u32 i = 0; i < 8; ++i) {
        sendWord(first_id + 1 + i, slot.values[i]);
    }
    sendWord(commit_id, header);
}

/// The audio processor's end. receive() may interrupt read(), never the reverse.
template <class Barrier> class Mailbox {
public:
    /// @brief Takes one message.
    /// @param id Stock's message ID.
    /// @param value The message's value.
    /// @return Whether the message was the link's. An incomplete or invalid group changes nothing.
    bool receive(u32 id, i32 value)
    {
        if (id < first_id || id > commit_id) {
            return false;
        }
        if (id == first_id) {
            const u32 word = static_cast<u32>(value);
            header_ = value, mask_ = 0;
            staged_.effect = word >> 1 & 63, staged_.epoch = word >> 7 & 255;
            staged_.parallel = word >> 15 & 1;
            staging_ = value >= 0 && staged_.effect < effect_limit;
        } else if (id < commit_id) {
            if (value < 0) {
                staging_ = false;
            }
            staged_.values[id - first_id - 1] = value;
            mask_ |= 1u << (id - first_id - 1);
        } else {
            if (staging_ && value == header_ && mask_ == 255) {
                Box& box = boxes_[header_ & 1];
                const u32 next = box.generation + 1;
                box.slots[next & 1] = staged_;
                Barrier()();
                box.generation = next;
            }
            staging_ = false;
        }
        return true;
    }
    /// @brief Gives a slot that changed since the last call.
    /// @param send 0 for FX I, 1 for FX II.
    /// @param out Receives the slot when there is a new one.
    /// @return Whether out holds a slot newer than the last one read. A read overtaken by two
    /// groups waits a block.
    bool read(u32 send, Slot& out)
    {
        Box& box = boxes_[send];
        const u32 now = box.generation;
        if (now == box.seen) {
            return false;
        }
        Barrier()();
        const Slot copy = box.slots[now & 1];
        Barrier()();
        if (box.generation != now) {
            return false;
        }
        box.seen = now;
        out = copy;
        return true;
    }

private:
    /// One send's last two committed groups.
    struct Box {
        Slot slots[2];           ///< The last group is in slots[generation & 1].
        volatile u32 generation; ///< Groups committed so far.
        u32 seen;                ///< The generation read() last gave.
    };
    Box boxes_[2]; ///< FX I and FX II.
    Slot staged_;  ///< The group being received.
    i32 header_;   ///< Its header.
    u32 mask_;     ///< Bit n is set once setting n arrived.
    bool staging_; ///< Whether the group is still valid.
};
} // namespace fx_chain
} // namespace platform
} // namespace opxy
