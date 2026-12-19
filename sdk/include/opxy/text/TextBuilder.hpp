/// @file
#pragma once
#include <opxy/detail/text/note_names.hpp>
#include <opxy/music/Division.hpp>
#include <opxy/music/MidiNote.hpp>

namespace opxy::text {
/// Accidental to use when spelling chromatic pitches.
enum class NoteStyle : u8 {
    Sharp, ///< Use sharps for the black keys.
    Flat,  ///< Use flats for the black keys.
};

/// A bounded ASCII writer. Overflow retains the longest prefix and a trailing zero.
class TextBuilder {
public:
    /// @brief Start an empty, bounded string in caller storage.
    /// @param out Caller-owned destination.
    /// @param capacity Storage available to the caller, including any terminator.
    constexpr TextBuilder(char* out, u32 capacity) : data_(out), capacity_(capacity)
    {
        if (capacity_) {
            data_[0] = 0;
        }
    }
    /// @brief Start an empty, bounded string in caller storage.
    /// @param out Caller-owned destination.
    template <unsigned N> constexpr explicit TextBuilder(char (&out)[N]) : TextBuilder(out, N)
    {
    }

    /// @brief Check whether a write exceeded the supplied storage.
    /// @return True if any previous write exceeded capacity.
    constexpr bool truncated() const
    {
        return truncated_;
    }
    /// @brief Copy characters while retaining room for the terminator.
    /// @param value Source word before conversion.
    /// @return This builder, including any truncation status.
    constexpr TextBuilder& append(const char* value)
    {
        while (*value && !truncated_) {
            put(*value++);
        }
        return *this;
    }
    /// @brief Write unsigned decimal digits without allocation.
    /// @param value Source word before conversion.
    /// @return This builder, including any truncation status.
    constexpr TextBuilder& appendInteger(i32 value)
    {
        return appendDecimal(value, 0);
    }
    /// @brief Write decimal digits and the applicable sign.
    /// @param value Source word before conversion.
    /// @return This builder, including any truncation status.
    constexpr TextBuilder& appendSigned(i32 value)
    {
        return appendDecimal(value, 0, true);
    }

    /// Value is an integer in units of 10^-places. Handles INT_MIN without negating it.
    /// @param value Source word before conversion.
    /// @param places Digits after the decimal point.
    /// @param always Whether to show an explicit sign.
    /// @return This builder, including any truncation status.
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
    /// @brief Append two digits for the stock normalized control scale.
    /// @param value Source word before conversion.
    /// @return This builder, including any truncation status.
    constexpr TextBuilder& append00to99(u32 value)
    {
        if (value > kStockMaximum) {
            value = kStockMaximum;
        }
        put(static_cast<char>('0' + value / kBase));
        put(static_cast<char>('0' + value % kBase));
        return *this;
    }
    /// @brief Format a proportion for the display.
    /// @param n Quantity to format or convert.
    /// @return This builder, including any truncation status.
    constexpr TextBuilder& appendPercent(i32 n)
    {
        return appendInteger(n).append("%");
    }
    /// @brief Format frequency in cycles per second.
    /// @param n Quantity to format or convert.
    /// @return This builder, including any truncation status.
    constexpr TextBuilder& appendHz(i32 n)
    {
        return appendInteger(n).append(" Hz");
    }
    /// @brief Format a duration in milliseconds.
    /// @param n Quantity to format or convert.
    /// @return This builder, including any truncation status.
    constexpr TextBuilder& appendMilliseconds(i32 n)
    {
        return appendInteger(n).append(" ms");
    }
    /// @brief Format a level with its dB suffix.
    /// @param n Quantity to format or convert.
    /// @return This builder, including any truncation status.
    constexpr TextBuilder& appendDecibels(i32 n)
    {
        return appendInteger(n).append(" dB");
    }
    /// @brief Format pitch deviation in hundredths of a semitone.
    /// @param n Quantity to format or convert.
    /// @return This builder, including any truncation status.
    constexpr TextBuilder& appendCents(i32 n)
    {
        return appendInteger(n).append("c");
    }
    /// Append a validated key using scientific pitch notation, with middle C at C4.
    /// @see euclid_arp and chained_arp for note readouts.
    /// @param note MIDI key number.
    /// @param style Accidental convention for black keys.
    /// @return This builder, including any truncation status.
    TextBuilder& appendNoteName(music::MidiNote note, NoteStyle style = NoteStyle::Sharp)
    {
        return append(note_names[style == NoteStyle::Sharp ? 0 : 1][note.pitchClass()])
            .appendInteger(note.octave());
    }
    /// Append a raw MIDI key or a question mark if the key is out of range.
    /// @param note MIDI key number.
    /// @param style Accidental convention for black keys.
    /// @return This builder, including any truncation status.
    TextBuilder& appendNoteName(u32 note, NoteStyle style = NoteStyle::Sharp)
    {
        const auto key = music::MidiNote::fromNumber(note);
        return key ? appendNoteName(key.value(), style) : append("?");
    }
    /// @brief Append the label of a musical time division.
    /// @param id Stable saved identifier.
    /// @return This builder, including any truncation status.
    TextBuilder& appendDivision(music::Division id)
    {
        const char* const names[] = {
#include <opxy/music/division_labels.inc>
        };
        const auto i = static_cast<u32>(id);
        return append(i < 8 ? names[i] : "?");
    }

private:
    /// Decimal radix used by the fixed-buffer formatter.
    static constexpr u32 kBase = 10;
    /// Digits reserved for integer formatting.
    static constexpr u32 kDigits = 10;
    /// Upper end of the two-digit stock caption scale.
    static constexpr u32 kStockMaximum = 99;
    /// @brief Append one byte while keeping a terminated prefix.
    /// @param c Character to append.
    constexpr void put(char c)
    {
        if (used_ + 1 >= capacity_) {
            truncated_ = true;
            return;
        }
        data_[used_++] = c;
        data_[used_] = 0;
    }
    /// Caller-owned contiguous storage.
    char* data_;
    /// Writable extent of the borrowed buffer.
    u32 capacity_;
    /// Bytes already occupied by the formatted prefix.
    u32 used_ = 0;
    /// Sticky overflow indication retained across append calls.
    bool truncated_ = false;
};
} // namespace opxy::text
