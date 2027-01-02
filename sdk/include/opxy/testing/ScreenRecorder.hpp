/// @file
/// @brief Record a retained display on the host for a JSON snapshot test.
#pragma once

#include <opxy/ui/ExtendedFrame.hpp>

namespace opxy::testing {
/// Writes semantic frame fields in slot order, without padding or unused text bytes.
/// The caller owns the buffer and display state across calls. No global state or allocation.
class ScreenRecorder {
public:
    /// @param storage Output buffer, including space for the final zero.
    template <unsigned Capacity>
    explicit ScreenRecorder(char (&storage)[Capacity]) : bytes_(storage), capacity_(Capacity)
    {
        bytes_[0] = '\0';
    }

    /// @return The last complete snapshot, or an empty string after a failure.
    const char* json() const
    {
        return bytes_;
    }

    /// Compare the last successful capture with a complete, canonical golden frame.
    /// @see gem for retained display paths.
    /// @param expected Reference value for comparison.
    /// @return True for an exact match with a complete recording.
    bool matches(const char* expected) const
    {
        if (!expected || !bytes_[0]) {
            return false;
        }
        for (u32 i = 0; i < capacity_; ++i) {
            if (bytes_[i] != expected[i]) {
                return false;
            }
            if (!bytes_[i]) {
                return true;
            }
        }
        return false;
    }

    /// @brief Call a display with an existing state and a clean frame, then record it.
    /// @param display Machine callback.
    /// @param state Initialized display state, retained between frames.
    /// @param input Values to draw.
    /// @param frame Caller-owned output frame, also available for direct assertions.
    /// @return False if the frame cannot be recorded.
    template <class Display, class State, class Input, class Frame>
    bool render(Display display, State& state, const Input& input, Frame& frame)
    {
        frame = Frame{};
        display(state, input, frame);
        return capture(frame);
    }

    /// @param frame Existing basic or extended retained frame.
    /// @return False for insufficient space, unterminated text or a path count beyond capacity.
    template <class Frame> bool capture(const Frame& frame)
    {
        used_ = 0;
        valid_ = true;
        write("{\"nodes\":[");
        for (u32 i = 0; i < Frame::node_count; ++i) {
            comma(i);
            node(frame.nodes[i]);
        }
        write("],\"texts\":[");
        for (u32 i = 0; i < Frame::text_count; ++i) {
            comma(i);
            const auto& text = frame.texts[i];
            put('[');
            numbers(text.x, text.y, text.scale);
            put(',');
            quoted(text.chars);
            put(']');
        }
        write("],\"header\":[");
        for (u32 i = 0; i < page_controls; ++i) {
            comma(i);
            quoted(frame.header[i]);
        }
        write("],\"paths\":[");
        if constexpr (Frame::path_count > 0) {
            for (u32 i = 0; i < Frame::path_count; ++i) {
                comma(i);
                path(frame.paths[i]);
            }
        }
        put(']');
        glyphs(frame);
        put('}');
        bytes_[valid_ ? used_ : 0] = '\0';
        return valid_;
    }

private:
    /// @brief Serialize put into the bounded frame capture, preserving write failure.
    /// @param byte Character to append.
    void put(char byte)
    {
        if (used_ < capacity_ - 1) {
            bytes_[used_++] = byte;
        } else {
            valid_ = false;
        }
    }

    /// @brief Serialize write into the bounded frame capture, preserving write failure.
    /// @param text Terminated text to read.
    void write(const char* text)
    {
        while (*text) {
            put(*text++);
        }
    }

    /// @brief Serialize comma into the bounded frame capture, preserving write failure.
    /// @param index Zero-based position within the declared capacity.
    void comma(u32 index)
    {
        if (index) {
            put(',');
        }
    }

    /// @brief Serialize number into the bounded frame capture, preserving write failure.
    /// @param value Source word before conversion.
    void number(i64 value)
    {
        // Inputs are at most 32 bits. Widen before negating the most negative position.
        if (value < 0) {
            put('-');
            value = -value;
        }
        constexpr unsigned kDigits = 10;
        char digits[kDigits] = {};
        unsigned count = 0;
        do {
            digits[count++] = static_cast<char>('0' + value % kDigits);
            value /= kDigits;
        } while (value);
        while (count) {
            put(digits[--count]);
        }
    }

    /// @brief Serialize numbers into the bounded frame capture, preserving write failure.
    /// @param first Start of the active range.
    /// @param rest Unprocessed part of the input.
    template <class... Rest> void numbers(i64 first, Rest... rest)
    {
        number(first);
        ((put(','), number(rest)), ...);
    }

    /// @brief Serialize quoted into the bounded frame capture, preserving write failure.
    /// @param text Terminated text to read.
    template <unsigned Size> void quoted(const char (&text)[Size])
    {
        constexpr char kHex[] = "0123456789abcdef";
        constexpr u8 kSpace = 32;
        constexpr u8 kDelete = 127;
        constexpr u8 kMask = 15;
        put('"');
        for (char c : text) {
            if (!c) {
                put('"');
                return;
            }
            const auto byte = static_cast<u8>(c);
            if (byte < kSpace || byte >= kDelete) {
                write("\\u00");
                put(kHex[byte >> 4]);
                put(kHex[byte & kMask]);
            } else {
                if (c == '"' || c == '\\') {
                    put('\\');
                }
                put(c);
            }
        }
        valid_ = false;
    }

    /// @brief Serialize node into the bounded frame capture, preserving write failure.
    /// @param item Record to inspect.
    void node(const draw::Node& item)
    {
        put('[');
        numbers(item.x, item.y, item.scale, item.cos, item.sin, item.shade,
                static_cast<u32>(item.paint));
        put(']');
    }

    /// @brief Serialize node into the bounded frame capture, preserving write failure.
    /// @param item Record to inspect.
    void node(const draw::AffineNode& item)
    {
        put('[');
        numbers(item.a, item.b, item.c, item.d, item.x, item.y, item.shade,
                static_cast<u32>(item.paint));
        put(']');
    }

    /// @brief Serialize points into the bounded frame capture, preserving write failure.
    /// @param key Key reported by the host.
    /// @param items Contiguous source elements.
    /// @param count Number of valid elements.
    template <u32 Size> void points(u32 key, const draw::Point (&items)[Size], u32 count)
    {
        if (count > Size) {
            valid_ = false;
            return;
        }
        put('[');
        number(key);
        for (u32 i = 0; i < count; ++i) {
            put(',');
            numbers(items[i].x, items[i].y);
        }
        put(']');
    }

    /// @brief Serialize path into the bounded frame capture, preserving write failure.
    /// @param item Record to inspect.
    template <u32 Size> void path(const draw::Path<Size>& item)
    {
        points(item.key, item.points, Size);
    }

    /// @brief Serialize path into the bounded frame capture, preserving write failure.
    /// @param item Record to inspect.
    template <u32 Size> void path(const draw::CountedPath<Size>& item)
    {
        points(item.key, item.points, item.count);
    }

    /// @brief Serialize path into the bounded frame capture, preserving write failure.
    /// @param item Record to inspect.
    template <u32 Size> void path(const draw::QuadraticPath<Size>& item)
    {
        if (item.count > Size) {
            valid_ = false;
            return;
        }
        put('[');
        number(item.key);
        for (u32 i = 0; i < item.count; ++i) {
            const auto& cmd = item.commands[i];
            put(',');
            numbers(static_cast<u32>(cmd.kind), cmd.control.x, cmd.control.y, cmd.end.x, cmd.end.y);
        }
        put(']');
    }

    /// @brief Serialize glyphs into the bounded frame capture, preserving write failure.
    template <class Frame> void glyphs(const Frame&)
    {
    }

    /// @brief Serialize glyphs into the bounded frame capture, preserving write failure.
    /// @param frame Retained display frame for this GUI update.
    template <class Base, u32 Count, u32 Definitions, u32 Start>
    void glyphs(const draw::GlyphFrame<Base, Count, Definitions, Start>& frame)
    {
        write(",\"glyphs\":[");
        for (u32 i = 0; i < Count; ++i) {
            comma(i);
            number(frame.glyphs[i]);
        }
        put(']');
    }

    /// Caller-owned contiguous storage.
    char* bytes_;
    /// Writable extent of the borrowed buffer.
    unsigned capacity_;
    /// Bytes already occupied by the formatted prefix.
    unsigned used_ = 0;
    /// False after the first failed write.
    bool valid_ = true;
};

} // namespace opxy::testing
