/// @file

// Stock OS 1.2.1 screen objects for SDK displays: the stock object layout,
// helpers and the shared renderer shell. Stock calls every method-table entry
// with the C ABI (the object in R0). Each machine's generated screen.cpp
// includes the drawing renderer (ScreenDrawing.hpp) once, so everything here
// has internal linkage.
#pragma once
#include "opxy/types.hpp"
#include "../runtime/Stock.hpp"
#include "../synth/SynthControls.hpp"
#include "../drum/DrumMachines.hpp"
#include "../drum/DrumStorage.hpp"
#include "../drum/DrumSend.hpp"
#include "../drum/DrumHoldStrip.hpp"

namespace opxy { namespace screen { namespace {

/// @brief Resolve stock for binding the visible machine page.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for binding the visible machine page.
using platform::stock;
/// Local name for `u32` in binding the visible machine page.
typedef u32 __attribute__((may_alias)) word;

/// Stock SVG group type.
OPXY_STOCK_AT(kGroup, 840c34d0);
/// Type tag of a retained path leaf.
OPXY_STOCK_AT(kPathLeaf, 840c4d74);
/// Vtable stored by the stock text constructor 0x8d600e20.
OPXY_STOCK_AT(kTextLeaf, 840c5158);

/// A stock vector of records.
struct Vector {
    u32 begin, /**< First address in the range. */
        end, /**< Exclusive upper bound of the range. */
        capacity; /**< Maximum number of elements available before an overflow. */
};
/// @brief Check the ordered condition for binding the visible machine page.
/// @param v Read-only vector borrowed for this call.
/// @return True when `v.begin && v.end >= v.begin && v.capacity >= v.end`.
inline bool ordered(const Vector& v) { return v.begin && v.end >= v.begin && v.capacity >= v.end; }

// A stock SVG leaf: its 3x3 Q10 matrix is words a b . c d . tx ty .
/// A stock SVG leaf: its 3x3 Q10 matrix is words a b.
struct Leaf {
    u32 vtable; /**< Profile method slots in firmware order. */
    i32 matrix[9]; /**< Fixed storage for matrix in binding the visible machine page. */
};
/// A path leaf: own-SVG fill/stroke palette selectors and its command vector.
struct PathNode {
    /// Terminal node in the drawing tree.
    Leaf leaf;
    /// Uninterpreted bytes preserving the stock field offsets.
    u32 stock40[18];
    u16 fill, /**< Colour used for the filled region. */
        stroke; /**< Draw only the outline with a palette color. */
    /// Uninterpreted bytes preserving the stock field offsets.
    u32 stock116;
    /// 32-byte records: x, y, ..., type byte at +24.
    Vector commands;
};
/// Handshake record consumed across processor boundaries.
struct Command {
    i32 x, /**< Position of the retained drawing element. */
        y; /**< Position of the retained drawing element. */
    u32 stock8[4]; /**< Uninterpreted bytes preserving the stock field offsets. */
    unsigned char type, /**< Discriminator selecting the registered implementation. */
        stock25[7]; /**< Uninterpreted bytes preserving the stock field offsets. */
};
/// The loaded artwork: its fill (4-byte) and stroke (20-byte) palette records.
struct Document {
    u32 stock0[25]; /**< Uninterpreted bytes preserving the stock field offsets. */
    Vector fills; /**< Fill operations for the active artwork. */
    u32 stock112[5]; /**< Uninterpreted bytes preserving the stock field offsets. */
    Vector strokes; /**< Outline operations for the active artwork. */
};
/// The stock control parameter vector: eight Q31 words from begin (Stock.hpp).
typedef platform::TrackParameters Parameters;
static_assert(sizeof(Leaf) == 40 && __builtin_offsetof(PathNode, fill) == 112 &&
              __builtin_offsetof(PathNode, stroke) == 114 && __builtin_offsetof(PathNode, commands) == 120 &&
              sizeof(Command) == 32 && __builtin_offsetof(Command, type) == 24 &&
              __builtin_offsetof(Document, fills) == 100 && __builtin_offsetof(Document, strokes) == 132 &&
              __builtin_offsetof(Parameters, begin) == 4, "Stock 1.2.1 screen layout");

// The 76-byte stock screen object. Adapter state follows it.
/// The 76-byte stock screen object.
struct Base {
    /// Profile method slots in firmware order.
    const void* vtable;
    /// Reference to asset used by binding the visible machine page.
    const char* asset;
    /// The loaded artwork, 0 until it loads.
    const Document* svg;
    /// Page number assigned by the active layout.
    u32 page;
    /// Reference to loader used by binding the visible machine page.
    const void* loader;
    /// Uninterpreted bytes preserving the stock field offsets.
    u32 stock20;
    /// Control value and title text nodes, bound by stock.
    Leaf* values[4];
    /// Reference to titles used by binding the visible machine page.
    Leaf* titles[4];
    /// Uninterpreted bytes preserving the stock field offsets.
    u32 stock56[5];
};
static_assert(sizeof(void*) != 4 || (sizeof(Base) == 76 && __builtin_offsetof(Base, values) == 24),
              "Stock 1.2.1 screen object");

/// @brief Bind the stock object before first use.
/// @param o Live base used by binding the visible machine page.
/// @param page Assigned firmware screen number.
/// @param asset Byte range for asset.
inline void base_construct(Base* o, u32 page, const char* asset) {
    stock<void(Base*, u32, const char*)>(OPXY_STOCK(8d520844))(o, page, asset);
}
/// @brief Release the stock object after the final callback.
/// @param o Live base used by binding the visible machine page.
inline void base_destroy(Base* o) { stock<void(Base*)>(OPXY_STOCK(8d51fdb8))(o); }
/// @brief Binds child i of the template's values group to values[i] and of titles to titles[i].
/// @param o Live base used by binding the visible machine page.
inline void bind_controls(Base* o) { stock<void(Leaf**, Base*, u32)>(OPXY_STOCK(8d521704))(o->values, o, 0); }
/// @brief Resolve find for binding the visible machine page.
/// @param o Live base used by binding the visible machine page.
/// @param id Identifier used to resolve the registered entry.
/// @return Pointer into the storage used for binding the visible machine page.
inline void* find(Base* o, const char* id) { return platform::find_node(o, id); }
/// @brief Draw the current record for binding the visible machine page.
/// @param o Live base used by binding the visible machine page.
inline void draw(Base* o) { stock<void(Base*, u32)>(OPXY_STOCK(8d51fe1c))(o, 0); }
/// @brief Stock track index for this operation.
/// @return Index of the track currently selected in the UI.
inline u32 selected_track() { return platform::selected_track(); }
/// @brief On an owned drum kit's track, a held pad's strip over the page just drawn (DrumHoldStrip.hpp);
///     elapsed is the frame's, in Q10 seconds.
/// @param track Zero-based stock track index.
/// @param elapsed Time since the previous update.
inline void draw_hold_strip(u32 track, i32 elapsed) {
    if (track < platform::kTracks && sdk_drum_machine(platform::track_engine(track)))
        platform::drum_hold_strip(elapsed);
}
/// @brief Resolve parameters for binding the visible machine page.
/// @param track Zero-based stock track index.
/// @return Pointer into the storage used for binding the visible machine page.
inline const Parameters* parameters(u32 track) { return platform::track_parameters(track); }
/// @brief Update controls during binding the visible machine page.
/// @param o Live base used by binding the visible machine page.
/// @param track Zero-based stock track index.
/// @param p Read-only parameters borrowed for this call.
inline void update_controls(Base* o, u32 track, const Parameters* p) {
    stock<void(Leaf**, u32, const Parameters*)>(OPXY_STOCK(8d5466ac))(o->values, track, p);
}
/// @brief Read the track's wrapping note-start counter.
/// @param track Zero-based stock track index.
/// @return Note serial in the representation used by binding the visible machine page.
inline u32 note_serial(u32 track) { return stock<u32(u32)>(OPXY_STOCK(8d4d6c08))(track); }
/// The last loop re-hit stock's drumline voice posted to the GUI's slot 30
/// (8d4d666a): its count << 16 | track << 8 | key (render 11a07612). Only a voice
/// whose track is the selected one posts.
/// @return Latest re-hit notification.
inline u32 loop_hit() { return *platform::at<const volatile u32>(OPXY_STOCK(0803775c)); }
/// @brief Set matrix during binding the visible machine page.
/// @param node Live leaf used by binding the visible machine page.
/// @param matrix Borrowed matrix for this call.
inline void set_matrix(Leaf* node, const i32* matrix) { stock<void(Leaf*, const i32*)>(OPXY_STOCK(8d5f06a6))(node, matrix); }
/// @brief Set text during binding the visible machine page.
/// @param node Live leaf used by binding the visible machine page.
/// @param text Character input for this operation.
inline void set_text(Leaf* node, const char* text) { platform::set_text(node, text); }
// Anchors a text leaf at the middle of its x, as text-anchor="middle". Stock keeps the anchor at
// +96 (0 start, 1 middle, 2 end) and measures the shown text when it draws. The low half of +88 is
// the x adjustment of an earlier anchor, cleared as the drum page does.
/// @brief Anchors a text leaf at the middle of its x, as text-anchor="middle".
/// @param node Live leaf used by binding the visible machine page.
inline void anchor_middle(Leaf* node) {
    unsigned char* bytes = reinterpret_cast<unsigned char*>(node);
    *reinterpret_cast<word*>(bytes + 88) &= 0xffff0000u;
    *reinterpret_cast<word*>(bytes + 96) = 1;
}
/// @brief Set fill during binding the visible machine page.
/// @param node Live path node used by binding the visible machine page.
/// @param id Identifier used to resolve the registered entry.
inline void set_fill(PathNode* node, u32 id) { stock<void(PathNode*, u32)>(OPXY_STOCK(8d5fa986))(node, id); }
/// @brief Set stroke during binding the visible machine page.
/// @param node Live path node used by binding the visible machine page.
/// @param id Identifier used to resolve the registered entry.
inline void set_stroke(PathNode* node, u32 id) { stock<void(PathNode*, u32)>(OPXY_STOCK(8d5fa966))(node, id); }
/// @brief Handle invalidate during binding the visible machine page.
/// @param node Live path node used by binding the visible machine page.
inline void invalidate(PathNode* node) { stock<void(PathNode*)>(OPXY_STOCK(8d5fa9c4))(node); }

/// @brief Only stock leaves of the expected kind are ever passed to their setters.
/// @param node Retained artwork element.
/// @return Pointer into the storage used for binding the visible machine page.
inline PathNode* path_node(void* node) {
    return node && static_cast<Leaf*>(node)->vtable == kPathLeaf ? static_cast<PathNode*>(node) : 0;
}
/// @brief Resolve text node for binding the visible machine page.
/// @param node Retained artwork element.
/// @return Pointer into the storage used for binding the visible machine page.
inline Leaf* text_node(void* node) {
    return node && static_cast<Leaf*>(node)->vtable == kTextLeaf ? static_cast<Leaf*>(node) : 0;
}
/// A node stock artwork binds: a path leaf, or a group, which stock moves through
/// the same matrix setter. A group is held as a path pointer for its leading leaf
/// only: paint and outlines check for a path leaf again before use.
/// @param node Artwork node.
/// @return Transformable path or group, or null.
inline PathNode* transform_node(void* node) {
    if (PathNode* path = path_node(node)) return path;
    return node && static_cast<Leaf*>(node)->vtable == kGroup ? static_cast<PathNode*>(node) : 0;
}

/// Child i of a stock group, or 0: groups hold their children as a pointer vector
/// at +0x48 (begin) and +0x4c (end).
/// @param node Artwork node.
/// @param i Zero-based child position.
/// @return Child element, or null when missing.
inline void* child(void* node, u32 i) {
    if (!node || static_cast<Leaf*>(node)->vtable != kGroup) return 0;
    const word* group = static_cast<const word*>(node);
    const u32 begin = group[0x48 / 4], end = group[0x4c / 4];
    if (!begin || begin & 3 || end < begin || i >= (end - begin) / 4) return 0;
    return reinterpret_cast<void*>(reinterpret_cast<const word*>(begin)[i]);
}

// A donor path's positive fill/stroke selectors, packed fill | stroke << 16, or
// 0. Both are bounds-checked against the artwork's own palette vectors before
// they are cached; nothing is written.
/// @brief A donor path's positive fill/stroke selectors, packed fill | stroke << 16, or 0.
/// @param donor Borrowed donor for this call.
/// @param svg Read-only document borrowed for this call.
/// @return Palette ids with an explicit zero fallback.
inline u32 palette_ids(void* donor, const Document* svg) {
    const PathNode* node = path_node(donor);
    if (!node) return 0;
    const i32 fill = static_cast<__INT16_TYPE__>(node->fill);
    const u32 stroke = node->stroke;
    if (fill <= 0 || !stroke) return 0;
    if (!ordered(svg->fills) || svg->fills.end - svg->fills.begin < 4 * static_cast<u32>(fill)) return 0;
    if (!ordered(svg->strokes) || svg->strokes.end - svg->strokes.begin < 20 * stroke) return 0;
    return static_cast<u32>(fill) | stroke << 16;
}

// Selects packed palette IDs on a path. Unchanged selectors are skipped, fill
// 0 stays disabled as in the stock setter, and the path is invalidated once
// only when a selector changed.
/// @brief Selects packed palette IDs on a path.
/// @param raw Representation supplied by the stock adapter.
/// @param style Formatting or paint mode for the displayed value.
/// @param fill Enable the fill path for this call.
inline void paint(void* raw, u32 style, bool fill) {
    if (!style) return;
    PathNode* node = path_node(raw);
    if (!node) return;
    bool changed = false;
    if (fill && node->fill && (style & 0xffff) != node->fill) {
        set_fill(node, style & 0xffff);
        changed = true;
    }
    if (style >> 16 != node->stroke) {
        set_stroke(node, style >> 16);
        changed = true;
    }
    if (changed) invalidate(node);
}

// Replaces some of a leaf's nine matrix words through the stock setter, which
// invalidates. A request equal to the current words is skipped.
/// @brief Set words during binding the visible machine page.
/// @param node Live leaf used by binding the visible machine page.
/// @param at Current position within the bounded range.
/// @param value Source value in the caller's representation.
template <u32 N>
inline void set_words(Leaf* node, const u32 (&at)[N], const i32 (&value)[N]) {
    bool same = true;
    for (u32 i = 0; i < N; ++i) same = same && node->matrix[at[i]] == value[i];
    if (same) return;
    i32 matrix[9];
    for (u32 i = 0; i < 9; ++i) matrix[i] = node->matrix[i];
    for (u32 i = 0; i < N; ++i) matrix[at[i]] = value[i];
    set_matrix(node, matrix);
}

/// The four page positions as shown: the track, each position's parameter slot (its own, or an alternate an
///     encoder press selected) and that slot's value, and every slot's value; valid once the stock vector
///     was readable.
struct Controls {
    /// Stock track index for this operation.
    u32 track;
    /// The associated data passed its availability checks.
    bool valid;
    /// Mapping between visible controls and stored positions.
    u8 shown[page_controls];
    /// Live values in declared slot order.
    i32 values[page_controls];
    /// Fixed storage for slots in binding the visible machine page.
    i32 slots[parameter_slots];
    /// A drum kit's selected key's model; 0 otherwise.
    u32 model;
    /// A drum kit's selected canonical pad, 53..76; 0 otherwise.
    u32 pad;
    /// A drum kit's Shift page: the cells name what Shift chooses (DrumMachine::shift).
    bool choosing;
    /// An effect's page: Shift held on its shift row.
    u32 shift;
    /// That row's choices, or a drum kit's (see draw::Input::choices).
    u8 choices[4];
    i32 pan, /**< Selected pad balance from -100 through 100. */
        level; /**< Gain word in the current rendering stage. */  // a padMix kit's selected key's pan (-100..100) and level (dB, -30..0)
    /// The row the encoders (and on a padMix kit Shift) edit: 0 the first, 1 the second.
    u32 line;
    /// A padMix kit's selected key's pad fields: pad controls, FX I, FX II; 0 otherwise.
    i32 pads[platform::kDrumPadFields];
};

// Fills controls.slots and values from the stock parameter vector,
// bounds-checked; a slot beyond the vector reads 0 and shows the position's
// own. view receives the same vector with each position's shown word in its
// place, for stock's percentages.
/// @brief Fills controls.slots and values from the stock parameter vector, bounds-checked; a slot beyond the
///     vector reads 0 and shows the position's own.
/// @param p Read-only parameters borrowed for this call.
/// @param controls Live controls used by binding the visible machine page.
/// @param view Borrowed view for this call.
/// @return Whether the read shown check succeeded.
inline bool read_shown(const Parameters* p, Controls& controls, u32 (&view)[parameter_slots]) {
    if (!p || !p->begin || p->end < p->begin || p->end - p->begin < 16 || p->begin & 3) return false;
    const u32 words = (p->end - p->begin) / 4 < parameter_slots ? (p->end - p->begin) / 4 : parameter_slots;
    const i32* in = reinterpret_cast<const i32*>(p->begin);
    for (u32 i = 0; i < parameter_slots; ++i) controls.slots[i] = i < words ? in[i] : 0;
    for (u32 i = 0; i < parameter_slots; ++i) view[i] = static_cast<u32>(controls.slots[i]);
    for (u32 i = 0; i < page_controls; ++i) {
        if (controls.shown[i] >= words) controls.shown[i] = static_cast<u8>(i);
        controls.values[i] = controls.slots[controls.shown[i]];
        view[i] = static_cast<u32>(controls.values[i]);
    }
    return true;
}

/// @brief An effect's own page on send track 14 or 15: stock shows the page its record names
///     there, and names and captions nothing on it, so the page does, each frame: the effect's titles and
///     captions, or its shift row's.
/// @param o Live base used by binding the visible machine page.
/// @param controls Live controls used by binding the visible machine page.
/// @return False if `!sdk_send_view(controls.track, &view)` or a subsequent check fails.
inline bool send_controls(Base* o, Controls& controls) {
    platform::SendView view;
    if (!sdk_send_view(controls.track, &view)) return false;
    for (u32 i = 0; i < parameter_slots; ++i) controls.slots[i] = view.slots[i];
    for (u32 i = 0; i < page_controls; ++i) {
        controls.shown[i] = view.shown[i];
        controls.values[i] = view.values[i];
        set_text(o->titles[i], view.titles[i]);
        set_text(o->values[i], view.texts[i]);
    }
    controls.shift = view.shift;
    for (u32 i = 0; i < 4; ++i) controls.choices[i] = view.choices[i];
    controls.valid = true;
    return true;
}

/// @brief A Shift cell's value: a name of at most eight characters, or a signed whole number and its unit,
///     as "-6dB" or "0" (without a plus, as stock).
/// @param out Caller-owned destination.
/// @param text Character input for this operation.
inline void copy_text(char (&out)[16], const char* text) {
    u32 n = 0;
    for (; text && text[n] && n + 1 < sizeof(out); ++n) out[n] = text[n];
    out[n] = 0;
}
/// @brief Handle drum number during binding the visible machine page.
/// @param out Caller-owned destination.
/// @param value Source value in the caller's representation.
/// @param unit Byte range for unit.
inline void drum_number(char (&out)[16], i32 value, const char* unit) {
    u32 n = 0;
    if (value < 0) { out[n++] = '-'; value = -value; }
    if (value > 999) value = 999;
    if (value >= 100) out[n++] = static_cast<char>('0' + value / 100);
    if (value >= 10) out[n++] = static_cast<char>('0' + value / 10 % 10);
    out[n++] = static_cast<char>('0' + value % 10);
    for (u32 i = 0; unit[i] && n + 1 < sizeof(out); ++i) out[n++] = unit[i];
    out[n] = 0;
}

// The shared opening of every frame: once the artwork and all four value and
// title nodes exist, stock updates the control titles and percentage values of
// the shown parameters. False when there is nothing to draw yet.
/// @brief The shared opening of every frame: once the artwork and all four value and title nodes exist,
///     stock updates the control titles and percentage values of the shown parameters.
/// @param o Live base used by binding the visible machine page.
/// @param controls Live controls used by binding the visible machine page.
/// @return False if `!o->svg` or a subsequent check fails.
inline bool refresh_controls(Base* o, Controls& controls) {
    if (!o->svg) return false;
    for (u32 i = 0; i < 4; ++i)
        if (!o->values[i] || !o->titles[i]) return false;
    controls.track = selected_track();
    controls.shift = 0;
    controls.choosing = false;
    controls.model = controls.pad = 0;
    controls.pan = controls.level = 0;
    controls.line = 0;
    for (u32 i = 0; i < platform::kDrumPadFields; ++i) controls.pads[i] = 0;
    for (u32 i = 0; i < 4; ++i) controls.choices[i] = 0;
    if (send_controls(o, controls)) return true;
    sdk_synth_shown(controls.track, controls.shown);
    controls.line = controls.shown[0] >= page_controls ? 1 : 0;
    for (u32 i = 0; i < page_controls; ++i) controls.values[i] = 0;
    for (u32 i = 0; i < parameter_slots; ++i) controls.slots[i] = 0;
    const Parameters* stock_vector = parameters(controls.track);
    u32 words[parameter_slots];
    const Parameters view = {0, static_cast<u32>(reinterpret_cast<platform::Address>(words)),
                             static_cast<u32>(reinterpret_cast<platform::Address>(words + parameter_slots))};
    controls.valid = read_shown(stock_vector, controls, words);
    u8 model = 0, drum_values[8];
    const platform::DrumMachine* drum = controls.track < 8
        ? sdk_drum_machine(platform::track_engine(controls.track)) : nullptr;
    if (drum && !sdk_drum_values(controls.track, &model, drum_values)) drum = nullptr;
    controls.model = drum ? model : 0;
    if (drum) {
        const u32 choke = sdk_drum_choke_choice(controls.track);
        const u32 group = drum->group(model);
        const u32 grouped[4] = {group, model - drum->group_first(group), choke, 0}, plain[4] = {model, choke, 0, 0};
        for (u32 i = 0; i < 4; ++i) controls.choices[i] = static_cast<u8>(drum->group_count ? grouped[i] : plain[i]);
        if (drum->pad_mix) {
            controls.pan = sdk_drum_pan(controls.track);
            controls.level = sdk_drum_level(controls.track);
        }
        if (drum->pad_mix) sdk_drum_pad_values(controls.track, controls.pads);
    }
    controls.pad = drum ? sdk_drum_selected_pad(controls.track) : 0;
    if (drum) {
        // Stock's vector holds the track parameters a held step locks: show
        // the values that step plays, as the audio adapter decodes them.
        i32 offsets[parameter_slots];
        const bool whole = stock_vector && stock_vector->begin && !(stock_vector->begin & 3) &&
                           stock_vector->end >= stock_vector->begin + 4 * parameter_slots;
        for (u32 i = 0; i < parameter_slots; ++i)
            offsets[i] = whole ? reinterpret_cast<const i32*>(stock_vector->begin)[i] : 0;
        u8 stored[8];
        for (u32 i = 0; i < 8; ++i) stored[i] = drum_values[i];
        platform::drum_offset(stored, whole ? offsets : nullptr, drum_values);
        controls.valid = true;
        for (u32 i = 0; i < parameter_slots; ++i) {
            controls.slots[i] = drum_values[i] == 127 ? 0x7fffffff : static_cast<i32>(static_cast<u32>(drum_values[i]) << 24);
            words[i] = static_cast<u32>(controls.slots[i]);
        }
        for (u32 i = 0; i < page_controls; ++i) {
            controls.values[i] = controls.slots[controls.shown[i]];
            words[i] = static_cast<u32>(controls.values[i]);
        }
    }
    update_controls(o, controls.track, controls.valid ? &view : stock_vector);
    if (controls.valid) {
        // While Shift is held, each encoder names and shows what it chooses
        // for the selected key (DrumMachine::shift): the model, as on stock
        // Drumline, the group with groups and no padMix, the choke group, and with
        // padMix the key's pan and level, or on its second row the key's pad
        // fields. An encoder that chooses nothing is blank.
        const bool choosing = drum && platform::shift_held();
        controls.choosing = choosing;
        // A sample engine's own screen whose Shift gives encoders to the stock
        // sampler page sees Shift as a shift row's page does, to show what Shift edits.
        if (!drum && sdk_sample_stock_shift(controls.track) && platform::shift_held()) controls.shift = 1;
        // Filled one by one: a zeroed aggregate could become a memset call.
        const char* titles[page_controls];
        char values[page_controls][16];
        for (u32 i = 0; i < page_controls; ++i) {
            titles[i] = "";
            values[i][0] = 0;
            if (!choosing) continue;
            switch (drum->shift(i, controls.line != 0)) {
            case platform::DrumMachine::kShiftGroup:
                titles[i] = "KIT"; copy_text(values[i], drum->group_names[drum->group(model)]); break;
            case platform::DrumMachine::kShiftModel:
                // A padMix kit with groups scrolls every model, its title the
                // model's group: "TRX" over "BD". Both words do not fit a value.
                titles[i] = drum->pad_mix && drum->group_count ? drum->group_names[drum->group(model)] : "MACHINE";
                copy_text(values[i], drum->model_name(model));
                break;
            case platform::DrumMachine::kShiftChoke:
                titles[i] = "CHOKE"; copy_text(values[i], sdk_drum_choke(controls.track)); break;
            case platform::DrumMachine::kShiftPan:
                titles[i] = "PAN"; drum_number(values[i], controls.pan, ""); break;
            case platform::DrumMachine::kShiftLevel:
                titles[i] = "LEVEL"; drum_number(values[i], controls.level, "dB"); break;
            case platform::DrumMachine::kShiftNone: break;
            default: {
                // A pad field: its label, and the kit's caption or the number;
                // a send TRK or its percent.
                const u32 field = drum->shift(i, controls.line != 0) - platform::DrumMachine::kShiftPad;
                if (field >= platform::kDrumPadFields) break;
                titles[i] = drum->pad_label(field);
                const i32 value = controls.pads[field];
                if (field >= platform::kDrumKitPadFields) {
                    // A send's index (DrumSend.hpp): the key's own amount, 0..100
                    // percent of a full send, or TRK, following the track's.
                    const i32 percent = platform::drum_send_percent(static_cast<u32>(value));
                    if (percent >= 0) drum_number(values[i], percent, "");
                    else copy_text(values[i], "TRK");
                } else if (!drum->pad_text || !drum->pad_text(field, value, values[i])) {
                    drum_number(values[i], value, "");
                }
                values[i][15] = 0;
                break;
            }
            }
        }
        for (u32 i = 0; i < page_controls; ++i) {
            char text[16];
            if (sdk_synth_value(controls.track, controls.shown[i], controls.values[i], text))
                set_text(o->values[i], text);
            if (!drum) continue;
            if (choosing) {
                set_text(o->titles[i], titles[i]);
                set_text(o->values[i], values[i]);
                continue;
            }
            const u32 slot = controls.shown[i];
            set_text(o->titles[i], drum->label(model, slot));
            u32 value = drum_values[slot];
            char digits[4];
            u32 n = 0;
            if (value >= 100) { digits[n++] = '1'; value -= 100; }
            if (n || value >= 10) digits[n++] = static_cast<char>('0' + value / 10);
            digits[n++] = static_cast<char>('0' + value % 10);
            digits[n] = 0;
            set_text(o->values[i], drum->used(model, slot) ? digits : "");
        }
    }
    return true;
}

/// @brief Zeroes the adapter state after the stock object.
/// @param o Live object used by binding the visible machine page.
template <class Object> void clear(Object* o) {
    static_assert(sizeof(Object) % 4 == 0 && __builtin_offsetof(Object, base) == 0, "Word-sized renderer object");
    word* words = reinterpret_cast<word*>(o);
    for (u32 i = sizeof(Base) / 4; i < sizeof(Object) / 4; ++i) words[i] = 0;
}

/// @brief Method-table entries shared by every renderer.
/// @param o Live object used by binding the visible machine page.
/// @param page Assigned firmware screen number.
/// @param page_limit Upper bound of the visible page range.
/// @param asset Byte range for asset.
/// @param vtable Profile method slots in firmware order.
/// @return Pointer into the storage used for binding the visible machine page.
template <class Object> Object* construct(Object* o, u32 page, u32 page_limit, const char* asset, const void* vtable) {
    if (page < 1 || page >= page_limit) return 0;
    base_construct(&o->base, page, asset);
    o->base.vtable = vtable;
    return o;
}
/// @brief Release the stock object after the final callback.
/// @param o Live object used by binding the visible machine page.
template <class Object> void destroy(Object* o) {
    base_destroy(&o->base);
    o->base.loader = 0;
    clear(o);
}

/// Stock method table: destructors, a stock entry, frame, init, a stock entry.
template <class Renderer> struct VTable {
    /// Stock object prefix used by the adapter. Field order is part of the ABI.
    typedef typename Renderer::Object Object;
    /// Dispatch destroy through the registration for binding the visible machine page.
    void (*destroy)(Object*);
    /// Dispatch destroy delete through the registration for binding the visible machine page.
    void (*destroy_delete)(Object*);
    /// Uninterpreted bytes preserving the stock field offsets.
    const void* stock8;
    /// Frame callback for the active display.
    void (*frame)(Object*, i32);
    /// Dispatch init through the registration for binding the visible machine page.
    void (*init)(Object*);
    /// Uninterpreted bytes preserving the stock field offsets.
    const void* stock20;
};
/// Stock screen vtable slot +8.
OPXY_STOCK_AT(kStock8, 8d51fcd4);
/// Stock screen vtable slot +20.
OPXY_STOCK_AT(kStock20, 8c0867f0);
}}} // namespace opxy::screen::<unnamed>

/// A machine's exported screen: `<prefix>`_screen_ctor (object, page ID -> the object or 0), _screen_vtable,
///     _screen_asset, and the zero-initialized _screen_state object that screen registration constructs in
///     place.
#define OPXY_SCREEN(Renderer, PREFIX, ASSET, PAGE_LIMIT, BYTES)                                            \
    static_assert(sizeof(Renderer::Object) == (BYTES), "Renderer object differs from the declared display"); \
    extern "C" {                                                                                           \
    extern const char opxy_screen_asset[] __asm__(PREFIX "_screen_asset");                                 \
    extern const opxy::screen::VTable<Renderer> opxy_screen_vtable __asm__(PREFIX "_screen_vtable");        \
    Renderer::Object opxy_screen_state __asm__(PREFIX "_screen_state");                                    \
    Renderer::Object* opxy_screen_ctor(Renderer::Object*, opxy::u32) __asm__(PREFIX "_screen_ctor");        \
    const char opxy_screen_asset[] = ASSET;                                                                \
    const opxy::screen::VTable<Renderer> opxy_screen_vtable = {                                            \
        &opxy::screen::destroy<Renderer::Object>, &opxy::screen::destroy<Renderer::Object>,                \
        opxy::screen::kStock8.pointer(), &Renderer::frame, &Renderer::init,                                \
        opxy::screen::kStock20.pointer()};                                                                 \
    Renderer::Object* opxy_screen_ctor(Renderer::Object* o, opxy::u32 page) {                              \
        return opxy::screen::construct(o, page, PAGE_LIMIT, opxy_screen_asset, &opxy_screen_vtable);       \
    }                                                                                                      \
    }
