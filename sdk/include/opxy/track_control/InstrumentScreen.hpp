/// @file
/// @brief Experimental GUI callbacks for a registered AUX display.
#pragma once

#include <opxy/track_control/InstrumentInput.hpp>

namespace opxy {
inline namespace v2 {
namespace track_control {
/// Borrowed during a request. Only instrument modules M1 through M3 are eligible.
struct InstrumentFrame {
    hardware::InstrumentTrack track; ///< Selected instrument, numbered 1 to 8.
    hardware::Module module;         ///< Engine, envelopes or filter.
    u32 page;        ///< Source page for this frame, valid only in the current layout.
    u32 heldTracks;  ///< Bit zero is track 1. Several track buttons may be down.
    bool shift;      ///< Physical Shift state.
    bool tempo;      ///< Physical Tempo state.
    bool instrument; ///< Physical Instrument state.
};

/// A pair of GUI callbacks. Keep both bounded and allocation-free.
struct InstrumentScreen {
    /// Return true to offer the controller's registered page for this frame.
    using Request = bool (*)(const InstrumentFrame&);
    /// Report the decision before drawing. An empty track with false clears any claim.
    using Selected = void (*)(core::Optional<hardware::InstrumentTrack>, bool);
    Request request{};       ///< Called at most once per eligible GUI frame.
    Selected selected{};     ///< Called even when another page wins, and on withdrawal.
    InstrumentInput input{}; ///< Empty for a display-only registration.
};
} // namespace track_control
} // namespace v2
} // namespace opxy
