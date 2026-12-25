/// @file
/// @brief A file's DESC section: the display record, the voice's shape, the captions and the other
/// records in it.
#pragma once

#include <opxy/parameters/Caption.hpp>

#include "../display/ExtendedRetained.hpp"
#include "LoadBytes.hpp"
#include "LoadLog.hpp"
#include "LoadPart.hpp"
#include "LoadStock.hpp"
#include "LoadedVoices.hpp"

namespace {
// The display record's flags and runtime frame layout (tooling/loadable/descriptors.py
// displayBudget, tooling/adapters/display.py drawing_layout). The points word holds command
// capacity for quadratics.
/// @var kPercentSends
/// The display record's flag for send levels given as percent + 1.
/// @var kAffine
/// The flag for nodes that each have a whole 2 x 3 matrix.
/// @var kCounted
/// The flag for paths that each give their own number of points.
/// @var kQuadratic
/// The flag for paths made of line and quadratic commands.
/// @var kFullCanvas
/// The flag for a page without the header of four controls.
const u32 kPercentSends = 1, kAffine = 2, kCounted = 4, kQuadratic = 8, kFullCanvas = 16;
/// Every flag this runtime knows; a record with another is refused.
const u32 kDisplayFlags = kPercentSends | kAffine | kCounted | kQuadratic | kFullCanvas;
/// Where everything is in the frame a GUI part renders (draw::Frame), in bytes, for a display
/// record.
struct FrameAt {
    /// @var pathData
    /// Where a path's data starts in it, after its key and any count.
    /// @var pathBytes
    /// The bytes of one path.
    /// @var nodeBytes
    /// The bytes of one node.
    /// @var nodes
    /// Where the nodes start.
    /// @var texts
    /// Where the texts start.
    /// @var header
    /// Where the header's values start.
    /// @var end
    /// The frame's bytes.
    u32 pathData, pathBytes, nodeBytes, nodes, texts, header, end;
    /// Lay out the frame.
    /// @param r The display record.
    explicit FrameAt(const DisplayRecord& r)
        : pathData(r.flags & (kCounted | kQuadratic) ? 8 : 4),
          pathBytes(pathData + (r.flags & kQuadratic ? sizeof(opxy::draw::QuadraticCommand)
                                                     : sizeof(opxy::draw::Point)) *
                                   r.points),
          nodeBytes(r.flags & kAffine ? sizeof(opxy::draw::AffineNode) : sizeof(opxy::draw::Node)),
          nodes((r.paths ? r.paths : 1) * pathBytes), texts(nodes + nodeBytes * r.nodes),
          header(texts + sizeof(opxy::draw::Text) * (r.texts ? r.texts : 1)),
          end(header + opxy::page_controls * opxy::draw::header_capacity)
    {
    }
};
/// The renderer's bytes for each node's authored visibility.
/// @param r The display record.
/// @return A byte a node, rounded up to 4, with affine nodes; else 0.
u32 visibilityBytes(const DisplayRecord& r)
{
    return r.flags & kAffine ? alignUp(r.nodes, 4) : 0;
}
/// The renderer's memory for one page, without the frame (displayLayout).
/// @param r The display record.
/// @return Bytes.
u32 rendererBytes(const DisplayRecord& r)
{
    return 4 * r.nodes + visibilityBytes(r) + 28 * r.texts + 4 * r.palette + 8 * r.paths;
}
/// Whether a display record's counts and flags are within what the renderer draws.
/// @param r The display record.
/// @return True when they are.
bool displayBudget(const DisplayRecord& r)
{
    const bool affine = r.flags & kAffine;
    const bool counted = r.flags & kCounted;
    const bool quadratic = r.flags & kQuadratic;
    if (r.flags & ~kDisplayFlags || !r.nodes || r.nodes > 512 || r.paths > r.nodes ||
        r.texts > 32 || r.palette > 16 || (!affine && !r.palette) ||
        (r.paths ? r.points < 2 : r.points != 0) ||
        ((counted || quadratic || (r.flags & kFullCanvas)) && !affine) || (counted && quadratic)) {
        return false;
    }
    if (!affine) {
        return r.paths <= 4 && r.points <= 64;
    }
    if (r.paths > opxy::draw::extended_paths || r.points > opxy::draw::extended_points ||
        ((counted || quadratic) && !r.paths)) {
        return false;
    }
    if (quadratic) {
        return r.points <= 128 && r.paths * r.points * 2 <= opxy::draw::extended_points;
    }
    if (counted) {
        return r.paths * (8 + 8 * r.points) <= opxy::draw::counted_path_bytes;
    }
    return r.paths * r.points <= opxy::draw::extended_points;
}
/// Whether text is an artwork ID: a lowercase letter, then lowercase letters, digits or
/// underscores, 31 characters at most.
/// @param s A field of 32 bytes.
/// @return True when it is one and ends in a NUL.
bool artworkId(const char* s)
{
    if (s[0] < 'a' || s[0] > 'z') {
        return false;
    }
    for (u32 i = 1; i < 32; ++i) {
        const char c = s[i];
        if (!c) {
            return true;
        }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return false;
}
/// The descriptor's display record (tooling/loadable/descriptors.py display_of): 0 and the record,
/// else 2 or 3.
/// @param d The descriptor.
/// @param bytes The descriptor's bytes.
/// @param out Receives the record, which stays in the descriptor.
/// @return 0; 2 for a missing or malformed record; 3 for one over the budget.
u32 displayRecord(const unsigned char* d, u32 bytes, const DisplayRecord*& out)
{
    const u32 head = get32(d + 20);
    const u32 at = head >= 40 ? get32(d + 32) : 0;
    const u32 size = head >= 40 ? get32(d + 36) : 0;
    if (!size || at % 4 || at < head || size < sizeof(DisplayRecord) || at > bytes ||
        size > bytes - at) {
        return 2;
    }
    const DisplayRecord& r = *reinterpret_cast<const DisplayRecord*>(d + at);
    if (r.bytes < sizeof(DisplayRecord) || r.bytes % 4 || !artworkId(r.stem) || !r.asset[0]) {
        return 2;
    }
    u32 n = 0;
    while (n < 32 && r.asset[n]) {
        ++n;
    }
    if (n == 32) {
        return 2;
    }
    if (!displayBudget(r) || r.frame != FrameAt(r).end) {
        return 3;
    }
    out = &r;
    return 0;
}

// DESC's records (tooling/loadable/descriptors.py DESC_MORE): the track control record (0) or the
// Shift row record (1) (1.3), the voice record (2, 1.4) or the captions (3, 1.5) in a
// descriptor of `bytes`, or null.
/// @var kControlBytes
/// The fewest bytes of the track control record.
/// @var kShiftBytes
/// The fewest bytes of the Shift row record.
/// @var kVoiceBytes
/// The fewest bytes of the voice record.
const u32 kControlBytes = 52, kShiftBytes = 148, kVoiceBytes = 28;
/// One of the descriptor's optional records.
/// @param d The descriptor.
/// @param bytes The descriptor's bytes.
/// @param which 0 the track control, 1 the Shift row, 2 the voice, 3 the captions.
/// @param size The fewest bytes it must have.
/// @return The record, or null when it is missing or out of bounds.
const unsigned char* descRecord(const unsigned char* d, u32 bytes, u32 which, u32 size)
{
    const bool there = get32(d + 20) >= 48 + 8 * which;
    const u32 head = get32(d + 20);
    const u32 at = there ? get32(d + 40 + static_cast<Address>(8 * which)) : 0;
    const u32 n = there ? get32(d + 44 + static_cast<Address>(8 * which)) : 0;
    return at && n >= size && at % 4 == 0 && at >= head && at <= bytes && n <= bytes - at ? d + at
                                                                                          : nullptr;
}
/// Read and check the voice record.
/// @param d The descriptor.
/// @param bytes The descriptor's bytes.
/// @param shape Receives what the voice pool holds.
/// @return False when it is missing or not valid.
bool voiceShape(const unsigned char* d, u32 bytes, loaded::Shape& shape)
{
    const unsigned char* r = descRecord(d, bytes, 2, kVoiceBytes);
    if (!r) {
        return false;
    }
    shape = {get32(r),      get32(r + 4),  get32(r + 8), get32(r + 12),
             get32(r + 16), get32(r + 20), get32(r + 24)};
    return loaded::valid(shape);
}

// BEGIN captions
// The captions (tooling/loadable/descriptors.py CAPTION): a row per saved slot, then their 32-bit
// values.
/// How a caption row shows its value (tooling/loadable/descriptors.py STOCK and on).
enum CaptionStyle : u32 {
    /// Stock's own text.
    CaptionStock,
    /// A label from the descriptor's pool of choices.
    CaptionChoice,
    /// A musical division.
    CaptionDivision,
    /// A ratio, from the row's values.
    CaptionRatio,
    /// An amount.
    CaptionAmount,
    /// A number from 00 to 99, as stock shows one.
    CaptionNumber,
    /// A number from the row's values.
    CaptionValue,
    /// The same, with the row's unit after it.
    CaptionValueWithUnit,
};
/// How one saved slot's value is shown.
struct CaptionRow {
    /// @var style
    /// How the value is shown, a CaptionStyle.
    /// @var places
    /// The decimal places, 0-9.
    /// @var flags
    /// kAlwaysSign or 0.
    /// @var zero
    /// Not used; written as 0.
    u8 style, places, flags, zero;
    /// @var count
    /// How many choices or values the row has.
    /// @var first
    /// The index of its first one, in the pool of choices or in the values after the rows.
    opxy::u16 count, first;
    /// The unit's text, which ends in a NUL.
    char suffix[8];
};
/// @var kCaptions
/// How many rows there are, one for each saved slot.
/// @var kCaptionBytes
/// The bytes of all rows.
/// @var kAlwaysSign
/// The row flag that shows a plus sign too.
const u32 kCaptions = 16, kCaptionBytes = kCaptions * sizeof(CaptionRow), kAlwaysSign = 1;
static_assert(sizeof(CaptionRow) == 16, "DESC caption row");
/// A known style in every row, its choices in the pool or its values after the rows, and the unit's
/// text ended.
/// @param d The descriptor.
/// @param bytes The descriptor's bytes.
/// @return True when all of it holds.
bool captionsValid(const unsigned char* d, u32 bytes)
{
    const unsigned char* const at = descRecord(d, bytes, 3, kCaptionBytes);
    if (!at) {
        return false;
    }
    const CaptionRow* const rows = reinterpret_cast<const CaptionRow*>(at);
    const u32 values = (get32(d + 68) - kCaptionBytes) / 4;
    for (u32 i = 0; i < kCaptions; ++i) {
        const CaptionRow& r = rows[i];
        const bool choice = r.style == CaptionChoice;
        if (r.style > CaptionValueWithUnit || r.places > 9 || r.suffix[7]) {
            return false;
        }
        if ((choice || r.style == CaptionRatio || r.style >= CaptionValue) &&
            (r.count < (choice ? 1u : 2u) ||
             r.first + static_cast<u32>(r.count) > (choice ? get32(d + 28) : values))) {
            return false;
        }
    }
    return true;
}
/// A saved slot's value (its eight parameters, then its Shift entries) as its page and the stock
/// header show it, from its caption row, by the formatters a built-in synth's captions use
/// (adapters.captions); false leaves it to stock.
/// @param d The descriptor.
/// @param bytes The descriptor's bytes.
/// @param slot The saved slot, 0-15.
/// @param value The slot's value, Q31.
/// @param text Receives 16 characters, the NUL included.
/// @return True when `text` is written.
bool captionOf(const unsigned char* d, u32 bytes, u32 slot, opxy::i32 value, char* text)
{
    using opxy::platform::LegacyStyle;
    const unsigned char* const at =
        slot < kCaptions ? descRecord(d, bytes, 3, kCaptionBytes) : nullptr;
    if (!at) {
        return false;
    }
    const CaptionRow& r = reinterpret_cast<const CaptionRow*>(at)[slot];
    const u32* const values = reinterpret_cast<const u32*>(at + kCaptionBytes) + r.first;
    if (r.style == CaptionChoice) {
        const u32 choice =
            opxy::platform::control_choice(value, r.count); // below count: the word is Q31
        const unsigned char* const label = d + get32(d + 20) +
                                           static_cast<Address>(get32(d + 24) * get32(d + 16)) +
                                           static_cast<Address>(16 * (r.first + choice));
        for (u32 i = 0; i < 16; ++i) {
            text[i] = static_cast<char>(label[i]);
        }
        return true;
    }
    if (r.style < CaptionNumber) {
        const LegacyStyle style = r.style == CaptionDivision ? LegacyStyle::Division
                                  : r.style == CaptionRatio  ? LegacyStyle::Ratio
                                  : r.style == CaptionAmount ? LegacyStyle::Amount
                                                             : LegacyStyle::Stock;
        return opxy::platform::legacyCaption({style, r.count, values}, value, text);
    }
    opxy::parameters::ParameterDescriptor item = {};
    item.suffix = r.suffix;
    item.samples = reinterpret_cast<const opxy::i32*>(values);
    item.count = r.count;
    item.caption = r.style == CaptionNumber  ? opxy::parameters::Caption::Stock00to99
                   : r.style == CaptionValue ? opxy::parameters::Caption::Value
                                             : opxy::parameters::Caption::ValueWithUnit;
    item.precision = r.places;
    item.alwaysSign = r.flags & kAlwaysSign;
    return opxy::parameters::caption(item, value, text, 16);
}

// END captions
} // namespace
