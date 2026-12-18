#pragma once
#include <opxy/music/Division.hpp>
#include <opxy/music/MidiNote.hpp>

namespace opxy::text {
enum class NoteStyle : u8 {
    Sharp,
    Flat,
};

/// A bounded ASCII writer. Overflow retains the longest prefix and a trailing zero.
class TextBuilder {
public:
    constexpr TextBuilder(char* out, u32 capacity) : data_(out), capacity_(capacity)
    {
        if (capacity_) {
            data_[0] = 0;
        }
    }
    template <unsigned N> constexpr explicit TextBuilder(char (&out)[N]) : TextBuilder(out, N)
    {
    }

    constexpr bool truncated() const
    {
        return truncated_;
    }
    constexpr TextBuilder& append(const char* value)
    {
        while (*value && !truncated_) {
            put(*value++);
        }
        return *this;
    }
    constexpr TextBuilder& appendInteger(i32 value)
    {
        return appendDecimal(value, 0);
    }
    constexpr TextBuilder& appendSigned(i32 value)
    {
        return appendDecimal(value, 0, true);
    }

    /// Value is an integer in units of 10^-places. Handles INT_MIN without negating it.
    constexpr TextBuilder& appendDecimal(i32 value, u32 places, bool always = false)
    {
        if (places >= kDigits) {
            truncated_ = true;
            return *this;
        }
        if (value < 0) {
            put('-');
        } else if (always) {
            put('+');
        }
        u32 n = value < 0 ? 0u - static_cast<u32>(value) : static_cast<u32>(value);
        char digits[kDigits] = {};
        u32 count = 0;
        do {
            digits[count++] = static_cast<char>('0' + n % kBase);
            n /= kBase;
        } while (n || count <= places);
        while (count) {
            if (count == places) {
                put('.');
            }
            put(digits[--count]);
        }
        return *this;
    }
    constexpr TextBuilder& append00to99(u32 value)
    {
        if (value > kStockMaximum) {
            value = kStockMaximum;
        }
        put(static_cast<char>('0' + value / kBase));
        put(static_cast<char>('0' + value % kBase));
        return *this;
    }
    constexpr TextBuilder& appendPercent(i32 n)
    {
        return appendInteger(n).append("%");
    }
    constexpr TextBuilder& appendHz(i32 n)
    {
        return appendInteger(n).append(" Hz");
    }
    constexpr TextBuilder& appendMilliseconds(i32 n)
    {
        return appendInteger(n).append(" ms");
    }
    constexpr TextBuilder& appendDecibels(i32 n)
    {
        return appendInteger(n).append(" dB");
    }
    constexpr TextBuilder& appendCents(i32 n)
    {
        return appendInteger(n).append("c");
    }
    /// Append a validated key using scientific pitch notation, with middle C at C4.
    /// @see euclid_arp and chained_arp for note readouts.
    TextBuilder& appendNoteName(music::MidiNote note, NoteStyle style = NoteStyle::Sharp)
    {
        const char* const sharp[] = {"C",  "C#", "D",  "D#", "E",  "F",
                                     "F#", "G",  "G#", "A",  "A#", "B"};
        const char* const flat[] = {"C",  "Db", "D",  "Eb", "E",  "F",
                                    "Gb", "G",  "Ab", "A",  "Bb", "B"};
        return append((style == NoteStyle::Sharp ? sharp : flat)[note.pitchClass()])
            .appendInteger(note.octave());
    }
    /// Append a raw MIDI key or a question mark if the key is out of range.
    TextBuilder& appendNoteName(u32 note, NoteStyle style = NoteStyle::Sharp)
    {
        const auto key = music::MidiNote::fromNumber(note);
        return key ? appendNoteName(key.value(), style) : append("?");
    }
    TextBuilder& appendDivision(music::Division id)
    {
        const char* const names[] = {
#include <opxy/music/division_labels.inc>
        };
        const auto i = static_cast<u32>(id);
        return append(i < 8 ? names[i] : "?");
    }

private:
    static constexpr u32 kBase = 10;
    static constexpr u32 kDigits = 10;
    static constexpr u32 kStockMaximum = 99;
    constexpr void put(char c)
    {
        if (used_ + 1 >= capacity_) {
            truncated_ = true;
            return;
        }
        data_[used_++] = c;
        data_[used_] = 0;
    }
    char* data_;
    u32 capacity_;
    u32 used_ = 0;
    bool truncated_ = false;
};
} // namespace opxy::text
