/// @file

// Stock OS 1.2.1 drum-page projection. The machine's panel callback supplies
// values and captions; this file shows them on the stock page and restores the
// page before every repaint. GUI role only. Hooks replace CALLs to the stock
// functions they forward to; the fade hook arrives through drum_page.s.
#include "SampleMachines.hpp"
#include "StockSample.hpp"
#include "Stock.hpp"

extern "C" {
/// @brief Resolve the machine currently shown on the sampler page.
/// @return Layout identifier for this selection.
opxy::u32 sdk_sample_selected_engine() __asm__("sdk_sample_selected_engine");
/// @brief Borrow the assigned PCM and playback metadata for the selected pad.
/// @param raw Representation supplied by the stock adapter.
/// @param shadow Borrowed shadow for this call.
/// @param parameters Borrowed parameters for this call.
/// @return Borrowed pointer, null if no matching record is available.
const opxy::DrumPanel* sdk_sample_drum_view(const void*, void*, const opxy::i32*) __asm__("sdk_sample_drum_view");
int sdk_sample_drum_owned() __asm__("sdk_sample_drum_owned");
opxy::i32 sdk_sample_drum_fade_word(const void*) __asm__("sdk_sample_drum_fade_word");
/// @brief Determine the available playback interval on the drum page.
/// @return Whether the region or sample header provided usable bounds.
opxy::u32 sdk_sample_drum_range(const opxy::i32*, void*, void*) __asm__("sdk_sample_drum_range");
/// @brief Populate the selected key's drum page from the machine.
void sdk_sample_drum_display(unsigned char*, const void*, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_sample_drum_display");
}

namespace {
/// Local name for `__INT32_TYPE__` in selection and editing of individual kit pads.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in selection and editing of individual kit pads.
using opxy::u32;
using namespace opxy::platform;
/// Retained SVG element bound to an authored slot.
typedef unsigned char Node;
/// @brief Index in the current control record.
/// @param node Live node used by selection and editing of individual kit pads.
/// @param offset Displacement relative to the supplied base.
/// @return The encoded result `*reinterpret_cast<u32*>(node + offset)`.
u32& field(Node* node, u32 offset) { return *reinterpret_cast<u32*>(node + offset); }
/// @brief Resolve child for selection and editing of individual kit pads.
/// @param node Live node used by selection and editing of individual kit pads.
/// @param offset Displacement relative to the supplied base.
/// @return Pointer into the storage used for selection and editing of individual kit pads.
Node* child(Node* node, u32 offset) { return reinterpret_cast<Node*>(field(node, offset)); }
/// Stock address for text vtable in this firmware profile.
OPXY_STOCK_AT(kTextVtable, 840c5158);
/// @brief Test whether the current selection is text.
/// @param node Live node used by selection and editing of individual kit pads.
/// @return True when `node && field(node, 0) == kTextVtable`.
bool is_text(Node* node) { return node && field(node, 0) == kTextVtable; }
/// @brief Resolve spacing for selection and editing of individual kit pads.
/// @param node Live node used by selection and editing of individual kit pads.
/// @return Spacing in the representation used by selection and editing of individual kit pads.
i32 spacing(Node* node) { return static_cast<signed char>(node[156]); }

// Changes made to the last painted page, undone before its next repaint.
// Six common nodes plus the group, second label and status caption.
/// Changes made to the last painted page, undone before its next repaint.
struct Visibility {
    Node* node; /**< Bound element in the stock artwork. */
    u32 shown; /**< Mapping between visible controls and stored positions. */
};
/// Bounded text rendered in place of a stock value.
struct Caption {
    Node* node; /**< Bound element in the stock artwork. */
    u32 x, /**< Position of the retained drawing element. */
        style, /**< Appearance chosen for the current control. */
        mode, /**< Active encoding or dispatch policy. */
        spacing; /**< Retained spacing for selection and editing of individual kit pads. */
};
/// Original page kept for restoration.
Node* saved_page;
/// Bit mask controlling the optional paths in this record.
Visibility flags[9];
/// Valid flag entries in the adjacent storage.
u32 flag_count;
/// Fixed storage for captions in selection and editing of individual kit pads.
Caption captions[2];
/// Valid caption entries in the adjacent storage.
u32 caption_count;

// Stock GUI vector: allocator, begin, end, capacity. Audio uses Q31; the
// GUI getter supplies the same eight live values as IEEE float words.
/// Stock GUI vector: allocator, begin, end, capacity.
struct Parameters {
    u32 allocator; /**< Stock allocator used for the lifetime of the associated objects. */
    const u32 *begin, /**< First address in the range. */
        *end, /**< Exclusive upper bound of the range. */
        *capacity; /**< Maximum number of elements available before an overflow. */
};
static_assert(sizeof(Parameters) == 16, "Stock GUI parameter vector layout changed");

/// @brief Whether this artwork element currently participates in drawing.
/// @param node Live node used by selection and editing of individual kit pads.
/// @param shown Mapping between visible controls and stored positions.
void visible(Node* node, u32 shown) {
    if (!node || flag_count >= sizeof(flags) / sizeof(flags[0])) return;
    flags[flag_count++] = Visibility{node, node[92]};
    node[92] = static_cast<unsigned char>(shown);
}
/// @brief Center a caption on an encoder column, keeping its baseline and font, and tighten its spacing
///     until stock's own width measure fits 110 px.
/// @param node Live node used by selection and editing of individual kit pads.
/// @param center Reference position before applying the offset.
/// @param text Character input for this operation.
void caption(Node* node, u32 center, const char* text) {
    visible(node, 1);
    if (caption_count >= 2) return;
    captions[caption_count++] = Caption{node, field(node, 28), field(node, 88), field(node, 96), node[156]};
    field(node, 88) &= 0xffff0000u;
    field(node, 96) = 1;
    field(node, 28) = center << 10;
    set_text(node, text);
    while (stock<i32(u32, Node*, i32)>(OPXY_STOCK(8d5ffe74))(field(node, 100), node + 112, spacing(node)) > 110 &&
           spacing(node) > -6)
        node[156] = static_cast<unsigned char>(spacing(node) - 1);
}
/// @brief Restore the current record for selection and editing of individual kit pads.
/// @param page Live node used by selection and editing of individual kit pads.
void restore(Node* page) {
    if (page == saved_page) {
        for (u32 i = 0; i < flag_count; ++i) flags[i].node[92] = static_cast<unsigned char>(flags[i].shown);
        for (u32 i = 0; i < caption_count; ++i) {
            Node* node = captions[i].node;
            field(node, 28) = captions[i].x;
            field(node, 88) = captions[i].style;
            field(node, 96) = captions[i].mode;
            node[156] = static_cast<unsigned char>(captions[i].spacing);
        }
        // Stock never rewrites its two literal pan letters.
        set_text(child(page, 104), "L");
        set_text(child(page, 108), "R");
    }
    saved_page = nullptr;
    flag_count = caption_count = 0;
}
}

/// @brief Check whether the stock drum pad belongs to a registered engine.
/// @return Value of `drum_controls(sdk_sample_selected_engine())` on completion.
int sdk_sample_drum_owned() { return drum_controls(sdk_sample_selected_engine()); }

// 8d5355ac (through drum_page.s): the painter's fade, the record's fade word
// >> 8. A machine with pad settings keeps them there, so it paints no fade.
/// @brief 8d5355ac (through drum_page.s): the painter's fade, the record's fade word >> 8.
/// @param region Playback bounds for the assigned sample.
/// @return Zero for a machine with its own pad settings, otherwise the pad fade value.
i32 sdk_sample_drum_fade_word(const void* region) {
    return pad_settings(sdk_sample_selected_engine()) ? 0 : static_cast<i32>(pad_word(region, pad_record::kFade)) >> 8;
}

// 8d535222: stock 8d4d6f34(region, &start, &end) normalizes the trim markers.
// An owned page shows the outer markers, which playback follows, instead of
// the inner loop markers.
/// @brief 8d535222: stock 8d4d6f34(region, &start, &end) normalizes the trim markers.
/// @param region Playback bounds for the assigned sample.
/// @param start Beginning of the active interval.
/// @param end Boundary of the selected range.
/// @return Whether the region or sample header provided usable bounds.
u32 sdk_sample_drum_range(const i32* region, void* start, void* end) {
    u32 (*const range)(const i32*, void*, void*) = stock<u32(const i32*, void*, void*)>(OPXY_STOCK(8d4d6f34));
    if (!sdk_sample_drum_owned() || !region || region[pad_record::kFrames] <= 0) return range(region, start, end);
    const opxy::SampleRegion outer = sample_gui_region(region);
    const i32 header[3] = {region[pad_record::kFrames], i32(outer.begin), i32(outer.end)};
    return range(header, start, end);
}

// 8d5353a6: stock 8d534000 paints the drum page. An owned page paints the
// machine's panel; with Shift held, its two captions replace the pan row.
/// @brief 8d5353a6: stock 8d534000 paints the drum page.
/// @param page Live node used by selection and editing of individual kit pads.
/// @param region Playback bounds for the assigned sample.
/// @param third,fourth,fifth Additional field in the stock calling convention.
void sdk_sample_drum_display(Node* page, const void* region, u32 third, u32 fourth, u32 fifth) {
    restore(page);
    bool owned = sdk_sample_drum_owned() == 1;
    u32 shadow[8];
    u32 values[8];
    i32 parameters[8];
    Parameters projected;
    const opxy::DrumPanel* view = nullptr;
    const void* painted = region;
    if (owned && region) {
        const Parameters* live = reinterpret_cast<const Parameters*>(third);
        if (live && live->begin && reinterpret_cast<u32>(live->end) - reinterpret_cast<u32>(live->begin) == 32) {
            for (u32 i = 0; i < 8; ++i) {
                values[i] = live->begin[i];
                // Bound malformed float inputs before conversion (negative,
                // infinity and NaN cannot enter an authored callback).
                if (values[i] & 0x80000000u) values[i] = 0;
                else if (values[i] > 0x3f800000u) values[i] = 0x3f800000u;
                parameters[i] = values[i] == 0x3f800000u ? 0x7fffffff :
                    stock<i32(u32)>(0x040212cc)(values[i]);
            }
            view = sdk_sample_drum_view(region, shadow, parameters);
        }
        if (view) {
            painted = shadow;
            // The callback has already combined saved and live pitch/mode.
            // Avoid adding pitch twice or replacing its resolved play mode.
            // The caller's original vector still drives stock waveform trims.
            values[0] = 0x3f000000u;
            values[3] = view->repeat ? 0x3f000000u : 0x3e800000u;
            projected = Parameters{0, values, values + 8, values + 8};
            third = reinterpret_cast<u32>(&projected);
            // The shadow record already carries the panel's direction; scale
            // the saved volume (a float) by the panel's level.
            fourth = stock<u32(u32, u32)>(0x04021ac0)(fourth, q31_float_bits(view->level));
        }
        else owned = false;
    }
    stock<void(Node*, const void*, u32, u32, u32)>(OPXY_STOCK(8d534000))(page, painted, third, fourth, fifth);
    if (!view) return;
    const bool shift = shift_held();
    if (!shift && !view->main[0]) return;
    Node* shifted = static_cast<Node*>(find_node(page, "shifted"));
    if (!shifted || !is_text(child(page, 104)) || !is_text(child(page, 156))) return;
    Node* group = child(page, 96);
    if (!group) return;
    const u32 begin = field(group, 72), end = field(group, 76);
    if (end < begin || end - begin != 16) return;
    const u32* row = reinterpret_cast<const u32*>(begin);  // the pan row's four nodes
    if (row[1] != field(page, 104) || row[2] != field(page, 108)) return;
    saved_page = page;
    visible(shifted, 1);
    visible(reinterpret_cast<Node*>(row[0]), 0);
    visible(reinterpret_cast<Node*>(row[3]), 0);
    visible(child(page, 108), 0);
    visible(child(page, 148), 0);
    visible(child(page, 152), 0);
    if (!shift) {
        // Stock hides the pan group outside Shift. Show only the centered label.
        visible(group, 1);
        visible(child(page, 156), 0);
        caption(child(page, 104), 240, view->main);
        return;
    }
    caption(child(page, 104), 180, view->shifted[0]);
    caption(child(page, 156), 300, view->shifted[1]);
}
