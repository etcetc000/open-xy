/// @file
/// @brief One dry loop in pattern ticks. No input, audio, component or modulation dispatch.
#pragma once
#include <opxy/extension/PlayerEditor.hpp>

namespace opxy::platform::sequence {
using extensions::player_editor::Result;
constexpr u32 kCapacity = 120;    ///< Maximum number of stored notes.
constexpr u32 kDefaultGate = 240; ///< Gate value that triggers BAR substitution.
constexpr u32 kArpeggio = 2;      ///< Stock arpeggiator ID.
constexpr u32 kHold = 3;          ///< Stock Hold ID.
constexpr u32 kMaestro = 4;       ///< Stock Maestro ID.

/// Fixed control snapshot for a stock or registered player.
struct PlayerSettings {
    u32 type;     ///< Stock type ID or registered player number.
    u32 enabled;  ///< Stored on/off flag.
    u32 words[8]; ///< Eight control words in player order.
    u32 chord[8]; ///< Packed Maestro intervals and velocities.
    u32 count;    ///< Number of valid entries in the associated fixed array.
    i32 shift[8]; ///< Normalized controls from the separate Shift row.

    bool missingShift; ///< True when an expected row could not be sampled.

    /// @brief Identify a non-stock registration.
    /// @return True for types 6 through 31.
    bool custom() const
    {
        return type >= 6 && type <= 31;
    }
    /// @brief Check the type, flags, control ranges and chord capacity.
    /// @return True when the stored settings are structurally valid.
    bool supported() const
    {
        for (u32 word : words) {
            if (word > 0x7fffffffu) {
                return false;
            }
        }
        return ((type >= kArpeggio && type <= kMaestro) || custom()) && enabled <= 1 &&
               (type != kMaestro || count <= 8);
    }

    /// @brief Compare snapshots including all fields owned by the transaction.
    /// @param p Pattern or control snapshot for this operation.
    /// @return True when all relevant data agree.
    bool operator==(const PlayerSettings& p) const
    {
        if (type != p.type || enabled != p.enabled || count != p.count ||
            missingShift != p.missingShift) {
            return false;
        }
        for (u32 i = 0; i < 8; ++i) {
            if (words[i] != p.words[i] || chord[i] != p.chord[i] || shift[i] != p.shift[i]) {
                return false;
            }
        }
        return true;
    }
};

/// One note in the sequencer's time domain.
struct Event {
    i32 position; ///< Signed onset in track ticks, including pickup.
    u32 length;   ///< Duration in track ticks.
    u8 pitch;     ///< MIDI key number.
    u8 velocity;  ///< MIDI note-on intensity.
    u8 flags;     ///< Stock tie and articulation bits.
    u8 reserved;  ///< Unused byte cleared on insertion.
};

/// Stable, bounded sequence of at most 120 notes.
struct Phrase {
    u32 count;              ///< Number of occupied note slots.
    Event notes[kCapacity]; ///< Events in stable onset order.

    /// @brief Insert one source note in time order.
    /// @param note Note to insert, with a nonzero gate.
    /// @param retrigger Shorten a previous same-pitch gate at this onset.
    /// @param coalesce Combine coincident hits using the greater velocity.
    /// @return Pending on success, otherwise the first refusal reason.
    Result add(Event note, bool retrigger, bool coalesce = false)
    {
        return insert(note, retrigger, coalesce, Result::Unreadable);
    }

    /// @brief A rejected player voice must never imply that the stored sequence is corrupt.
    /// @param note Note to insert, with a nonzero gate.
    /// @return Pending on success, otherwise the first refusal reason.
    Result addGenerated(Event note)
    {
        return insert(note, true, false, Result::InvalidPlayer);
    }

private:
    /// @brief Stable chronological insertion. A retrigger ends a previous same-pitch note.
    /// @param note Note to insert, with a nonzero gate.
    /// @param retrigger Shorten a previous same-pitch gate at this onset.
    /// @param coalesce Combine coincident hits using the greater velocity.
    /// @param invalid Refusal returned on invalid note data.
    /// @return Pending on success, otherwise the first refusal reason.
    Result insert(Event note, bool retrigger, bool coalesce, Result invalid)
    {
        if (note.pitch >= 128 || !note.velocity || note.velocity > 127 || !note.length) {
            return invalid;
        }
        u32 at = count;
        while (at && notes[at - 1].position > note.position) {
            --at;
        }
        if (retrigger || coalesce) {
            for (u32 j = at; j > 0; --j) {
                auto& last = notes[j - 1];
                if (last.pitch != note.pitch) {
                    continue;
                }
                const u32 gap = static_cast<u32>(note.position - last.position);
                if (!gap) {
                    if (note.length > last.length) {
                        last.length = note.length;
                    }
                    // Voices finish in release order. A later release cannot
                    // lengthen a merged voice through an existing retrigger.
                    if (retrigger) {
                        for (u32 k = at; k < count; ++k) {
                            if (notes[k].pitch == note.pitch) {
                                const u32 limit =
                                    static_cast<u32>(notes[k].position - last.position);
                                if (last.length > limit) {
                                    last.length = limit;
                                }
                                break;
                            }
                        }
                    }
                    if (coalesce && note.velocity > last.velocity) {
                        last.velocity = note.velocity;
                    }
                    return Result::Pending;
                }
                if (retrigger && last.length > gap) {
                    last.length = gap;
                }
                break;
            }
            for (u32 j = at; retrigger && j < count; ++j) {
                if (notes[j].pitch == note.pitch) {
                    const u32 gap = static_cast<u32>(notes[j].position - note.position);
                    if (note.length > gap) {
                        note.length = gap;
                    }
                    break;
                }
            }
        }
        if (count == kCapacity) {
            return Result::Capacity;
        }
        for (u32 j = count; j > at; --j) {
            notes[j] = notes[j - 1];
        }
        notes[at] = note;
        ++count;
        return Result::Pending;
    }

public:
    /// @brief Bound each note by the next onset of its pitch, including loop zero.
    /// Requires a sorted, validated phrase. One-based indices leave zero for unseen pitches.
    /// @param loop Duration of one pattern in track ticks.
    void resolveRetriggers(u32 loop)
    {
        static_assert(kCapacity <= 255);
        u8 last[128]{};
        u32 kept = 0;
        for (u32 i = 0; i < count; ++i) {
            const auto& note = notes[i];
            auto& slot = last[note.pitch];
            if (slot) {
                auto& prior = notes[slot - 1];
                const u32 gap = note.position - prior.position;
                if (!gap) {
                    if (note.velocity > prior.velocity) {
                        prior.velocity = note.velocity;
                    }
                    if (note.length > prior.length) {
                        prior.length = note.length;
                    }
                    continue;
                }
                if (prior.length > gap) {
                    prior.length = gap;
                }
            }
            notes[kept++] = note;
            slot = static_cast<u8>(kept);
        }
        count = kept;

        // Only the first occurrence of each pitch can cut its tail from the previous loop.
        for (u32 i = 0; i < kept; ++i) {
            const auto& note = notes[i];
            auto& slot = last[note.pitch];
            if (slot) {
                auto& tail = notes[slot - 1];
                const u32 gap = loop + note.position - tail.position;
                if (tail.length > gap) {
                    tail.length = gap;
                }
                slot = 0;
            }
        }
    }

    /// @brief Compare snapshots including all fields owned by the transaction.
    /// @param p Pattern or control snapshot for this operation.
    /// @return True when all relevant data agree.
    bool operator==(const Phrase& p) const
    {
        if (p.count != count) {
            return false;
        }
        for (u32 i = 0; i < count; ++i) {
            const auto& a = notes[i];
            const auto& b = p.notes[i];
            if (a.position != b.position || a.length != b.length || a.pitch != b.pitch ||
                a.velocity != b.velocity || a.flags != b.flags) {
                return false;
            }
        }
        return true;
    }
};

/// @brief The instrument control lives with the pattern, outside the player clipboard.
/// Snapshot its base value, never a randomized live value or a step lock.
struct ArpGlide {
    u32 engine;     ///< Index of the selected instrument engine.
    u32 value;      ///< Saved base glide word.
    bool available; ///< True if the selected sound exposes this parameter.

    /// @brief Compare snapshots including all fields owned by the transaction.
    /// @param other Snapshot being compared.
    /// @return True when all relevant data agree.
    bool operator==(const ArpGlide& other) const
    {
        return available == other.available && engine == other.engine && value == other.value;
    }
};

/// The subset of a selected pattern owned by a transaction.
struct Pattern {
    PlayerSettings player; ///< Snapshot of the current player controls.
    u32 loop;              ///< Duration of one pattern in track ticks.
    u32 scale;             ///< Sequencer clock scale index.
    u32 quantize;          ///< BAR quantization amount from 0 through 255.
    u32 length;            ///< BAR length in track ticks.
    Phrase phrase;         ///< Stored notes before any component or external modulation.
    ArpGlide glide;        ///< Instrument parameter snapshot separate from player settings.

    /// @brief Compare snapshots including all fields owned by the transaction.
    /// @param other Snapshot being compared.
    /// @return True when all relevant data agree.
    bool operator==(const Pattern& other) const
    {
        return loop == other.loop && scale == other.scale && quantize == other.quantize &&
               length == other.length && player == other.player && glide == other.glide &&
               phrase == other.phrase;
    }
};

/// @brief One player interval is numerator/denominator pattern ticks. Avoid cumulative rounding.
struct Grid {
    u32 numerator;   ///< Scaled ticks in the interval numerator.
    u32 denominator; ///< Positive clock divisor.

    /// @brief Convert a clock index without accumulating rounding error.
    /// @param index Zero-based position in the relevant sequence.
    /// @return Rounded position in track ticks.
    u32 position(u32 index) const
    {
        return (index * numerator + denominator / 2) / denominator;
    }

    /// @brief Read the next player event.
    /// @param tick Track position in pattern ticks.
    /// @return Next clock index at or after the requested tick.
    u32 next(u32 tick) const
    {
        return tick ? (tick * denominator - denominator / 2 + numerator - 1) / numerator : 0;
    }
};

} // namespace opxy::platform::sequence
