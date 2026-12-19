/// @file
#pragma once
#include <opxy/parameters/Caption.hpp>
#include <opxy/ui/PageHeader.hpp>

namespace opxy::ui {
/// Saved slots drive the captions. PageHeader owns the existing animation state.
template <const auto& Parameters> class ParameterHeader {
public:
    /// @brief Borrow animation history retained by the display.
    /// @param state Persistent history owned by the caller.
    explicit ParameterHeader(draw::PageHeader& state) : state_(state)
    {
    }
#if defined(OPXY_SDK_V2)
    /// @brief Write current captions and lay out the active page in the retained frame.
    /// @param input Snapshot borrowed for this callback.
    /// @param frame Retained display frame for this GUI update.
    /// @param args Optional header placement and Shift values.
    template <class Frame, class... Args>
    void draw(const ScreenInput& input, Frame& frame, const Args&... args) const
    {
        draw(opxy::detail::abi::ScreenAccess::snapshot(input), frame, args...);
    }
#endif
    /// @brief Copy a bounded temporary caption for one saved slot.
    /// @param id Stable saved identifier.
    /// @param value Terminated text copied into header storage.
    template <class Id> void setCaption(Id id, const char* value)
    {
        const u32 slot = static_cast<u32>(id);
        if (slot < Parameters.kCount && slot < 16) {
            draw::copy(overrides_[slot], draw::header_capacity, value);
            mask_ |= 1u << slot;
        }
    }
    /// @brief Write current captions and lay out the active page in the retained frame.
    /// @param input Snapshot borrowed for this callback.
    /// @param frame Retained display frame for this GUI update.
    /// @param firstNode First artwork index reserved for header nodes.
    template <class Frame>
    void draw(const draw::Input& input, Frame& frame, u32 firstNode = 0) const
    {
        if constexpr (Parameters.kMainCount <= 4) {
            for (u32 i = 0; i < Parameters.kMainCount; ++i) {
                write(i, input.parameters[i], frame.header[i]);
            }
        } else {
            page(input, frame, firstNode, input.slots, 0);
        }
    }
    /// @brief Write current captions and lay out the active page in the retained frame.
    /// @param input Snapshot borrowed for this callback.
    /// @param frame Retained display frame for this GUI update.
    /// @param firstNode First artwork index reserved for header nodes.
    /// @param shift Current Shift state or row.
    template <class Frame, class Row>
    void draw(const draw::Input& input, Frame& frame, u32 firstNode, const Row& shift) const
    {
        if (!shift.held) {
            draw(input, frame, firstNode);
            return;
        }
        if constexpr (Parameters.kMainCount <= 4) {
            for (u32 i = 0; i < 4; ++i) {
                if (i + 8 < Parameters.kCount) {
                    write(i + 8, shift.values[i], frame.header[i]);
                } else {
                    frame.header[i][0] = 0;
                }
            }
        } else {
            draw::Input row = input;
            for (u32 i = 0; i < 4; ++i) {
                row.shown[i] = static_cast<u8>((shift.line % 2) * 4 + i);
            }
            page(row, frame, firstNode, shift.values, 8);
        }
    }

private:
    /// @brief Prefer a per-draw override, otherwise format the descriptor value.
    /// @param slot Saved parameter position.
    /// @param word 32-bit value in the host representation.
    /// @param out Caller-owned destination.
    void write(u32 slot, i32 word, char* out) const
    {
        if (mask_ & (1u << slot)) {
            draw::copy(out, draw::header_capacity, overrides_[slot]);
        } else {
            parameters::caption(Parameters[slot], word, out, draw::header_capacity);
        }
    }
    /// @brief Assemble the title, slot and caption arrays for a two-row header.
    /// @param input Snapshot borrowed for this callback.
    /// @param frame Retained display frame for this GUI update.
    /// @param firstNode First artwork index reserved for header nodes.
    /// @param words Contiguous host-owned words.
    /// @param offset Displacement from the beginning.
    template <class Frame>
    void page(const draw::Input& input, Frame& frame, u32 firstNode, const i32* words,
              u32 offset) const
    {
        const char* titles[8] = {"", "", "", "", "", "", "", ""};
        char values[8][draw::header_capacity] = {};
        u8 slots[2][4] = {{0, 1, 2, 3}, {0, 1, 2, 3}};
        if (offset == 8) {
            // An absent Shift slot is blank. Main controls can repeat across pages.
            for (u32 i = 0; i < 4; ++i) {
                slots[1][i] = static_cast<u8>(4 + i);
            }
        }
        // Padding before Shift is storage only. It must not replace a main alternate.
        const u32 limit = offset == 0 ? Parameters.kMainCount : Parameters.kCount;
        for (u32 i = 0; i < 8 && i + offset < limit; ++i) {
            const auto& p = Parameters[i + offset];
            titles[i] = p.label;
            write(i + offset, words[i], values[i]);
            if (i >= 4 && p.position < 4) {
                slots[1][p.position] = static_cast<u8>(i);
            }
        }
        draw::page_header(state_, input, frame, titles, values, firstNode, slots);
    }
    /// Page animation history retained between draws.
    draw::PageHeader& state_;
    /// Bounded replacement captions indexed by saved slot.
    char overrides_[16][draw::header_capacity] = {};
    /// One bit per slot with a custom caption for this draw.
    u32 mask_ = 0;
};
} // namespace opxy::ui
