/// @file

// A drumline_page extension's page as the SDK reads it: the table
// tooling/extensions.py generates from its extension.json into the extension's
// own object, behind sdk_drumline_page_extension (drumline.hpp).
#pragma once
#include <opxy/drumline_page.hpp>

namespace opxy { namespace platform {
/// What a parameter is for: the extension's own (its processor reads it), or a key's FX I or FX II send,
///     which the SDK mixes (drum_send.hpp).
enum DrumlineRole {
    kDrumlineOwn = 0, /**< Select drumline own for drumline page. */
        kDrumlineSend1 = 1, /**< Select drumline send1 for drumline page. */
        kDrumlineSend2 = 2  /**< Select drumline send2 for drumline page. */
};

/// Secondary Drumline controls contributed by an extension.
struct DrumlinePageParameter {
    /// The title, 1..7 characters.
    const char* label;
    /// Count captions, 1..7 characters each.
    const char* const* choices;
    /// 2..32 choices.
    u32 count;
    /// The default choice, which stores and carries as 0.
    u32 neutral;
    /// DrumlineRole; a send has 8 choices, TRK first, neutral 0.
    u32 role;
    u32 shift, /**< Alternate bank or modifier state captured by the controller. */
        bits; /**< Retained bits for drumline page. */             // the code's place among the page's 16 code bits
};

/// Secondary Drumline controls contributed by an extension.
struct DrumlinePage {
    /// The owner tag, 1..0xffff.
    u32 tag;
    /// Registered implementation selected for the audio block.
    const drumline::Processor* processor;
    /// Reference to parameters used by drumline page.
    const DrumlinePageParameter* parameters;
    /// Number of elements accounted for by this operation.
    u32 count;                              // 1..4
};
}} // namespace opxy::platform
