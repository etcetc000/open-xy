/// @file
/// @brief Validated MIDI note numbers with middle C at C4.
#pragma once

#include <opxy/core/Optional.hpp>
#include <opxy/core/Types.hpp>

namespace opxy::music {
/// A MIDI key in the inclusive range 0 through 127.
/// @see scales and euclid_arp for pitch classes and displayed octaves.
class MidiNote {
public:
    /// @param number MIDI key number. Out-of-range inputs return an empty optional.
    /// @return Checked key or an empty optional outside 0 through 127.
    static constexpr core::Optional<MidiNote> fromNumber(u32 number)
    {
        if (number > kHighestNote) {
            return {};
        }
        return core::Optional<MidiNote>{MidiNote{static_cast<u8>(number)}};
    }

    /// @return The original MIDI key number.
    constexpr u32 number() const
    {
        return number_;
    }

    /// @return The pitch class from C (0) through B (11).
    constexpr u32 pitchClass() const
    {
        return number_ % kOctave;
    }

    /// @return The signed octave, from -1 at MIDI 0 to 9 at MIDI 127.
    constexpr i32 octave() const
    {
        return static_cast<i32>(number_ / kOctave) - 1;
    }

private:
    /// Largest MIDI note number accepted by the checked factory.
    static constexpr u32 kHighestNote = 127;
    /// Semitones per octave.
    static constexpr u32 kOctave = 12;
    /// @brief Note-on received from a MIDI input.
    /// @param number Numeric input to validate.
    constexpr explicit MidiNote(u8 number) : number_(number)
    {
    }
    /// Validated MIDI number from zero through 127.
    u8 number_;
};
} // namespace opxy::music
