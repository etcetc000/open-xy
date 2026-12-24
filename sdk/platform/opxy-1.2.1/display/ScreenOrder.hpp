/// @file

// The stock GUI compositor's traversal of the screen slots. Stock paints the
// slots in ascending page order once per frame, so page numbers are layer
// order and an SDK page (numbered after stock's) would cover stock overlays
// such as the octave indicator. An owned SDK page that is selected is painted
// right after slot 0 instead. A sample engine's own screen, while its stock
// sample page is selected, is painted right after that page, which it covers.
// Every other slot keeps its relative order.
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform {
/// The compositor's loop state: the page just painted and the address of the slot after it (stock's
///     post-incremented slot pointer).
struct ScreenCursor {
    u32 page; /**< Page number assigned by the active layout. */
    u32 slot; /**< Zero-based position in the owning table. */
};

/// Track and page history used to decide when to reset display state.
struct ScreenActivation {
    u32 page, /**< Page number assigned by the active layout. */
        track, /**< Stock track index for this operation. */
        serial, /**< Wrapping event counter used to distinguish updates. */
        observed; /**< Last transition observed during screen dispatch. */
    /// @brief Zero denotes an inactive page, including when the serial wraps.
    void advance_serial() { if (!++serial) ++serial; }
    /// @brief Select the current record for binding the visible machine page.
    /// @param next Next candidate to inspect.
    void select(u32 next) {
        if (page != next) { page = next; observed = 0; advance_serial(); }
    }
    /// @brief Identity used to match the reply to its request.
    /// @param requested Operation requested by the producer.
    /// @param selected_track Stock track index for this operation.
    /// @return Token with an explicit zero fallback.
    u32 token(u32 requested, u32 selected_track) {
        // Background renderers must not consume the selected track's change.
        if (!page || page != requested) return 0;
        if (!observed || track != selected_track) {
            track = selected_track; observed = 1; advance_serial();
        }
        return serial;
    }
};

/// Table controlling the sequence of registered pages.
template <u32 Slots> struct ScreenOrder {
    /// This frame's page painted out of order, or 0.
    u32 promoted;
    /// The page it follows: 0, or the stock sample page a sample screen covers.
    u32 after;
    /// This frame's slot table.
    u32 base;
    u32 from, /**< Previously active screen. */
        to; /**< Destination screen. */  // this frame's substitution: page `from` paints slot `to`, or 0

    /// @brief A sample engine's own screen this frame, or 0.
    /// @return The encoded result `after ? promoted : 0`.
    u32 sample_screen() const { return after ? promoted : 0; }

    // Moves the cursor to the next page to paint; false once every slot has
    // been visited. owned(page) == 1 admits the selected page; sample(page)
    // names the own screen drawn over a selected stock sample page, or 0.
    // Both are asked once per frame, when the frame's first slot has been
    // painted, as is the substitute (a page, or 0) for the selected page.
    /// @brief Moves the cursor to the next page to paint; false once every slot has been visited.
    /// @return The fixed value `0` in this implementation.
    static u32 no_sample(u32) { return 0; }
    /// @brief Advance binding the visible machine page for one service pass.
    /// @param cursor Live screen cursor used by binding the visible machine page.
    /// @param selected Current selection observed by the host.
    /// @param owned Whether the SDK registered this object.
    /// @return True when `advance(cursor, selected, 0, owned, no_sample)`.
    template <class Owned> bool advance(ScreenCursor& cursor, u32 selected, Owned owned) {
        return advance(cursor, selected, 0, owned, no_sample);
    }
    /// @brief Advance binding the visible machine page for one service pass.
    /// @param cursor Live screen cursor used by binding the visible machine page.
    /// @param selected Current selection observed by the host.
    /// @param substitute Replacement if the requested value is unavailable.
    /// @param owned Whether the SDK registered this object.
    /// @return True when `advance(cursor, selected, substitute, owned, no_sample)`.
    template <class Owned> bool advance(ScreenCursor& cursor, u32 selected, u32 substitute, Owned owned) {
        return advance(cursor, selected, substitute, owned, no_sample);
    }
    /// @brief Advance binding the visible machine page for one service pass.
    /// @param cursor Live screen cursor used by binding the visible machine page.
    /// @param selected Current selection observed by the host.
    /// @param substitute Replacement if the requested value is unavailable.
    /// @param owned Whether the SDK registered this object.
    /// @param sample Assigned source material.
    /// @param instrument Replace the selected page at its normal instrument layer.
    /// @return True while there are still slots to paint.
    template <class Owned, class Sample> bool advance(ScreenCursor& cursor, u32 selected, u32 substitute,
                                                      Owned owned, Sample sample, bool instrument = false) {
        const u32 painted = cursor.page;
        if (painted == 0) {
            base = cursor.slot - 4;
            const bool valid = selected > 1 && selected < Slots;
            const bool replaceable = valid || (instrument && selected == 1);
            from = replaceable && substitute > 1 && substitute < Slots && substitute != selected ? selected : 0;
            to = from ? substitute : 0;
            promoted = after = 0;
            if (valid && (!from || instrument)) {
                if (owned(selected) == 1) {
                    promoted = selected;
                } else if (!from) {
                    const u32 own = sample(selected);
                    if (own > selected && own < Slots) { promoted = own; after = selected; }
                }
            }
        }
        return nextSlot(cursor);
    }

    /// @brief Continue a frame without polling any providers again.
    /// @param cursor Post-incremented cursor from the slot just drawn.
    /// @return True while the frame has another slot.
    bool nextSlot(ScreenCursor& cursor) const {
        const u32 painted = cursor.page;
        u32 next = painted + 1;
        if (promoted) {
            if (painted == after) next = promoted;
            else if (painted == promoted) next = after + 1;
            else if (next == promoted) next = promoted + 1;
        }
        if (to && next == to) {
            ++next;
            // An adjacent promoted source was already painted at the beginning.
            if (promoted && next == promoted) ++next;
        }
        cursor.page = next;
        cursor.slot = base + 4 * (from && next == from ? to : next);
        return next < Slots;
    }
};
}}
