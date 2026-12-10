/// @file
#pragma once
#include <opxy/core/Types.hpp>

// The third send's capability (docs/extensions.md#third-send): Aux 5's Input gains a send
// position, above main out, on which the track runs every track's aux send through a send
// effect, as FX I and II run theirs. The SDK owns every firmware site: the audio path, the
// effect host, the effect's controls and saved choice, and stock's FX and Input pages on Aux 5.
// One extension per build supplies its controls: what Aux 5's gestures do while its Input is on
// send. On send the keyboard and the octave keys play the last instrument track, as they do
// on FX I and II. The send is always FX III: its list's title and FX page badge are the SDK's.
// Experimental and source-level, as the other extension interfaces.
namespace opxy {
namespace third_send {

/// Shift + M1, on any of Aux 5's pages while on send.
constexpr u32 kShiftM1 = 0;
/// Shift + Aux 5's track key while on send.
constexpr u32 kShiftTrackKey = 1;
/// M1 while M1's page is already up (arriving on it shows the effect).
constexpr u32 kM1Again = 2;
/// Encoder 1's press while the Input page is up.
constexpr u32 kEncoder1Press = 3;
/// Aux 5's track key while Aux 5 is selected and M1's page is up.
constexpr u32 kTrackKeyAgain = 4;
/// Total number of third-send gestures.
constexpr u32 kGestureCount = kTrackKeyAgain + 1;

/// M1 page index for the chosen effect's page (its own page, or stock's FX page).
constexpr u32 kEffectPage = 0;
/// M1 page index for stock's Input page, whose first encoder leaves send.
constexpr u32 kInputPage = 1;

/// Gesture callbacks supplied by the `third_send` extension.
struct Controls {
    /// Called on a gesture (`kShiftM1`..`kTrackKeyAgain`); return true when handled.
    /// An unhandled gesture continues to stock or the SDK's other owners on Aux 5.
    bool (*gesture)(u32 gesture);
};

/// @brief Number of effects this build lists: stock's send effects, then the collection's.
/// @return Effect count in list order.
u32 effectCount();

/// @brief List label for an effect at `index`, as FX I and II's list names it.
/// @param index Zero-based index into the effect list.
/// @return Null-terminated label, or null past `effectCount()`.
const char* effectLabel(u32 index);

/// @brief Currently chosen effect index (0, stock's delay, until one is chosen).
/// @return Zero-based effect index.
u32 chosen();

/// @brief Choose an effect by index, resetting its controls to defaults and saving it.
/// @param index Zero-based effect index.
/// @return True if `index` is valid and available in this build.
bool choose(u32 index);

/// @brief Open stock's list of effects titled "fx III"; a pick chooses it and shows `kEffectPage`.
/// @return True if the list was opened.
bool openList();

/// @brief Whether the third send is bypassed (returning silence).
/// @return True if bypassed.
bool bypassed();

/// @brief Set the third send bypass state, saved with the project beside the choice.
/// @param on True to bypass, false to enable.
void bypass(bool on);

/// @brief Currently selected M1 page on send (`kEffectPage` or `kInputPage`).
/// @return Active page index.
u32 page();

/// @brief Set M1's page on send (`kEffectPage` or `kInputPage`) from the next frame.
/// @param targetPage Target page index.
void show(u32 targetPage);

} // namespace third_send
} // namespace opxy
