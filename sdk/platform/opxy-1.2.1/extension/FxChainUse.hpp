/// @file
/// FX chain: what it and the loaders ask each other about a second effect's number. Stock's own
/// words name only the first effect of each send. Audio processor only.
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace platform {
namespace fx_chain {
/// How a send's second position uses an effect.
enum Use : u32 {
    Unused,    ///< Not at all.
    Requested, ///< The controller asked for it, and it is not built.
    Built,     ///< Its object is there, and may play.
};
} // namespace fx_chain
} // namespace platform
} // namespace opxy

/// @brief How the second positions use an effect.
/// @param effect An effect number of this build.
/// @return An fx_chain::Use, the strongest of the two sends; 0 in a selection without FX chain.
extern "C" opxy::u32 sdkFxChainUses(opxy::u32 effect) __asm__("sdk_fx_chain_uses");
/// @brief Whether an effect comes from a file and is not running yet, so only its stand-in could be
/// built.
/// @param effect An effect number of this build.
/// @return False for a stock or built-in effect, and in a build without the startup loader.
extern "C" bool sdkLoadEffectWaits(opxy::u32 effect) __asm__("sdk_load_effect_waits");
