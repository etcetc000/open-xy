/// @file
/// @brief Experimental GUI input for the selected instrument display.
#pragma once

#include <opxy/core/Span.hpp>
#include <opxy/track_control/InstrumentLayout.hpp>

namespace opxy {
inline namespace v2 {
namespace track_control {
/// One physical edge or movement. The host samples modifiers at dispatch.
struct PanelEvent {
    /// Releases belong to the controller that claimed the corresponding press.
    enum class Kind : u8 {
        Press,   ///< First down edge, excluding repeats.
        Release, ///< Matching up edge.
        Turn,    ///< Signed movement, including motion between detents.
    };

    Kind kind{};                                                     ///< Physical action.
    hardware::InstrumentTrack track{hardware::InstrumentId::Track1}; ///< Instrument at dispatch.
    hardware::Module module{hardware::Module::M1};                   ///< M1, M2 or M3.
    hardware::Key key{hardware::Key::None};      ///< M1 to M4 or encoder button. None for turns.
    core::Optional<hardware::Encoder> encoder{}; ///< Physical encoder on turns and clicks.
    i32 movement{};        ///< Signed continuous displacement in native units, zero for keys.
    i32 detents{};         ///< Signed whole steps, zero between steps and on keys.
    u8 heldTracks{};       ///< Bit zero is track 1.
    u8 heldEncoders{};     ///< K1 to K4 in the low four bits, after this edge.
    bool shift{};          ///< Shift was down at dispatch.
    bool tempo{};          ///< Tempo was down at dispatch.
    bool instrument{};     ///< Instrument was down at dispatch.
    EngineTarget target{}; ///< M1 turn destination fixed before queueing.
};

/// Fixed upper bound on the ordered batch delivered per GUI tick.
constexpr u32 kPanelCapacity = 16;

/// GUI callbacks for a winning display. All callbacks must be bounded and allocation-free.
struct InstrumentInput {
    /// Inspect a new press or turn. Return true to consume it. Keep this predicate free of side
    /// effects.
    using Claim = bool (*)(const PanelEvent&);
    /// Process one nonempty ordered batch after renewal. The span expires on return.
    using Receive = void (*)(core::Span<const PanelEvent>);
    /// Drop any ongoing gesture on overflow or loss of the current selection.
    using Cancel = void (*)();
    /// Return true to omit the held track menu's drawing while the display wins.
    using HideMenu = bool (*)();
    /// Observe the winning M1 layout before drawing and after a bank switch. Copy before returning.
    using Layout = void (*)(const InstrumentLayout&);

    Claim claim{};            ///< Required predicate. A paired release needs no second decision.
    Receive receive{};        ///< Required batch callback.
    Cancel cancel{};          ///< Required reset callback. Never commit a partial gesture here.
    HideMenu hideTrackMenu{}; ///< Optional paint decision. Menu actions still go to stock.
    Layout layout{};          ///< Request mapping and per-turn targets with instrumentMapping.
    core::Optional<hardware::Encoder>
        bankButton{}; ///< Optional unshifted click to switch both banks.
    Cancel dismiss{}; ///< Clear the latch without requesting a screen.
    /// Optional GUI observer for an unmodified tap on the already selected track.
    /// Both edges still go to stock. Only transient display state may change here.
    /// The module is sampled on key down, before stock can select M1.
    using ActiveTrackTap = void (*)(hardware::InstrumentTrack, hardware::Module);
    ActiveTrackTap activeTrackTap{}; ///< Notify after a clean tap and any stock menu return.
    /// Transient tap state. A controller can prime a display on Down without consuming the key.
    enum class TapStage : u8 {
        Held = 1, ///< Another track is held.
        Off,      ///< Input is unavailable.
        Busy,     ///< A chord prevented the tap.
        Page,     ///< This module cannot arm a tap.
        Select,   ///< A different instrument was selected.
        Down,     ///< Active track alone went down.
        Cancel,   ///< The pending tap was withdrawn.
        Wait,     ///< Await one stock menu return.
        Return,   ///< The stock menu did not return in time.
        Up,       ///< The active track tap completed.
    };
    /// Callback for a transient change in tap state.
    using StageObserver = void (*)(TapStage);
    StageObserver tapStage{}; ///< Optional GUI notification. Never changes ownership.
};
} // namespace track_control
} // namespace v2
} // namespace opxy
