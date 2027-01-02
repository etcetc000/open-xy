/// @file
/// @brief Typed track reads and overlay writes for a single control tick.
#pragma once
#include <opxy/core/Span.hpp>
#include <opxy/track_control/TrackControl.hpp>

namespace opxy {
namespace detail::abi {
/// Pre-overlay words supplied by the control adapter.
using TrackInput = control::Input;
/// Fixed-capacity queue collected after the callback returns.
using TrackOverlay = control::Overlay;
} // namespace detail::abi

inline namespace v2 {
namespace track_control {
/// Borrows the current tick. Saved values may be unavailable during a project change.
class Input {
public:
    /// @brief Borrow the pre-overlay track snapshot for this GUI callback.
    /// @param raw Host record backing the borrowed view.
    explicit Input(const detail::abi::TrackInput& raw) : raw_(raw)
    {
    }
    /// @return The auxiliary track currently hosting this controller.
    hardware::Track track() const
    {
        return hardware::Track::fromFirmwareIndex(raw_.track).value();
    }
    /// @brief Read the Shift modifier captured with the controls.
    /// @return True when the Shift modifier was held.
    bool isShiftHeld() const
    {
        return raw_.shift != 0;
    }
    /// @brief Test the host mute state for this track.
    /// @return True when stock has muted this track.
    bool isMuted() const
    {
        return raw_.muted != 0;
    }
    /// @brief Check whether more note events arrived than the snapshot can hold.
    /// @return True when a bounded queue dropped events.
    bool notesOverflowed() const
    {
        return raw_.note_overflow != 0;
    }
    /// @return Time since the previous tick, capped at one second.
    u32 elapsedMicroseconds() const
    {
        return raw_.elapsed_us;
    }
    /// @return The delivered module key, zero when no key reached this tick.
    u32 pageKey() const
    {
        return raw_.page_key;
    }
    /// @return The latest sequencer clock and tempo.
    const Transport& transport() const
    {
        return raw_.transport;
    }
    /// @param source Track whose live or stored parameter is read.
    /// @param parameter Target word within the track.
    /// @return A live parameter before any controller writes for this tick.
    i32 value(hardware::Track source, hardware::TrackWord parameter) const
    {
        return raw_.values[source.firmwareIndex()][parameter.index()];
    }
    /// @brief Read the saved pattern word if the host can access the pattern.
    /// @param source Track whose live or stored parameter is read.
    /// @param parameter Target word within the track.
    /// @return Saved word, absent during an unavailable pattern read.
    core::Optional<i32> stored(hardware::InstrumentTrack source,
                               hardware::TrackWord parameter) const
    {
        i32 word = 0;
        if (raw_.read_stored && raw_.read_stored(source.number() - 1, parameter.index(), word)) {
            return core::Optional<i32>{word};
        }
        return {};
    }
    /// @return The captured encoder events until control returns.
    core::Span<const control::Turn> turns() const
    {
        return {raw_.turns, raw_.turn_count <= control::turn_capacity ? raw_.turn_count : 0};
    }
    /// @return Just the valid input-note prefix for this tick.
    core::Span<const control::InputNote> notes() const
    {
        return {raw_.notes, raw_.note_count <= control::input_note_capacity ? raw_.note_count : 0};
    }

private:
    /// Backing record borrowed until this callback returns.
    const detail::abi::TrackInput& raw_;
};

/// Only instrument tracks can receive changes and notes. The adapter owns the storage.
class Overlay {
public:
    /// Host grants for one callback. Missing grants leave the corresponding queue empty.
    struct Permissions {
        bool modulate; ///< Temporary parameter overlays.
        bool play;     ///< Live notes and routing.
        bool store;    ///< Parameter edits saved with the pattern.
    };

    /// @brief Borrow the queue of edits for this control tick.
    /// @param raw Host record backing the borrowed view.
    /// @param permissions Operations declared by this controller.
    /// @param offer Optional screen service supplied by an experimental v2 adapter.
    /// @param inputEnabled True only in an adapter that opted into instrumentInput.
    /// @param mappingEnabled True only when the adapter also opted into instrumentMapping.
    /// @param edits Optional factory provided only to guardedEdits controllers.
    /// @param performance Optional factory for the performanceSources opt-in.
    /// @param presets Optional factory for the presetStorage opt-in.
    explicit Overlay(detail::abi::TrackOverlay& raw, Permissions permissions,
                     void (*offer)(const InstrumentScreen&) = nullptr, bool inputEnabled = false,
                     bool mappingEnabled = false, GuardedEdits (*edits)() = nullptr,
                     PerformanceSources (*performance)() = nullptr,
                     PresetStorage (*presets)() = nullptr)
        : raw_(raw), permissions_(permissions), offer_(offer), inputEnabled_(inputEnabled), mappingEnabled_(mappingEnabled),
          edits_(edits), performance_(performance), presets_(presets)
    {
    }
    /// @return Preset operations for this callback. Empty without presetStorage.
    [[nodiscard]] PresetStorage presets() const
    {
        return presets_ ? presets_() : PresetStorage{};
    }

    /// @return The callback-scoped performance inputs, empty without performanceSources.
    [[nodiscard]] PerformanceSources performance() const
    {
        return performance_ ? performance_() : PerformanceSources{};
    }

    /// @return The guarded editor for this callback. Empty without the guardedEdits opt-in.
    [[nodiscard]] GuardedEdits edits() const
    {
        auto result = permissions_.store && edits_ ? edits_() : GuardedEdits{};
        if (!mappingEnabled_) {
            result.layout_ = nullptr;
        }
        return result;
    }

    /// @brief Queue an instrument word overlay for the current tick.
    /// @param track Track receiving this operation.
    /// @param parameter Target word within the track.
    /// @param word 32-bit value in the host representation.
    void add(hardware::InstrumentTrack track, hardware::TrackWord parameter, i32 word)
    {
        if (permissions_.modulate) {
            control::add(raw_, track.number() - 1, parameter.index(), word);
        }
    }
    /// @brief Request a persistent edit to one track word.
    /// @param track Track receiving this operation.
    /// @param parameter Target word within the track.
    /// @param word 32-bit value in the host representation.
    /// @return True if the write fit the queue and the target was accepted.
    bool store(hardware::InstrumentTrack track, hardware::TrackWord parameter, i32 word)
    {
        return permissions_.store &&
               control::store(raw_, track.number() - 1, parameter.index(), word);
    }
    /// @brief Schedule a bounded note on the target instrument.
    /// @param track Track receiving this operation.
    /// @param pitch Note number to trigger.
    /// @param velocity Note intensity.
    /// @param microseconds Requested duration in microseconds.
    void play(hardware::InstrumentTrack track, u32 pitch, u32 velocity, u32 microseconds)
    {
        if (permissions_.play) {
            control::play(raw_, track.number() - 1, pitch, velocity, microseconds);
        }
    }
    /// @brief Forward live notes to the selected instrument.
    /// @param track Track receiving this operation.
    void route(hardware::InstrumentTrack track)
    {
        if (permissions_.play) {
            raw_.input_route = track.number();
        }
    }
    /// @brief Stop forwarding live input to another instrument.
    void clearRoute()
    {
        raw_.input_route = 0;
    }
    /// @brief Choose whether the controller takes the machine's encoder turns.
    /// @param capture Whether the controller should take encoder turns.
    void captureTurns(bool capture)
    {
        raw_.own_turns = capture;
    }
    /// @brief Renew an AUX display request for one GUI tick. This grants no input rights.
    /// @param request Decide whether to offer this machine's own page on an instrument frame.
    /// @param selected Receive the decision and clear display state on withdrawal.
    /// @return False for missing callbacks or a controller without the instrumentScreen opt-in.
    /// @note Registration can lose to a lower AUX track. Only selected reports visibility.
    [[nodiscard]] bool offerInstrumentScreen(InstrumentScreen::Request request,
                                             InstrumentScreen::Selected selected)
    {
        if (!offer_ || !request || !selected) {
            return false;
        }
        offer_({request, selected});
        return true;
    }
    /// @brief Renew display and panel callbacks together for this GUI tick.
    /// @param request Offer the registered display on an eligible frame.
    /// @param selected Receive the final visibility decision.
    /// @param input Claim individual controls after selection. Callbacks live until withdrawal.
    /// @return False without required opt-ins and callbacks or for an invalid bank button.
    [[nodiscard]] bool offerInstrumentScreen(InstrumentScreen::Request request,
                                             InstrumentScreen::Selected selected,
                                             const InstrumentInput& input)
    {
        if (!inputEnabled_ || !offer_ || !request || !selected || !input.claim || !input.receive ||
            !input.cancel || (input.layout && !mappingEnabled_) ||
            (input.bankButton &&
             (!input.layout || static_cast<u32>(input.bankButton.value()) >= 4))) {
            return false;
        }
        offer_({request, selected, input});
        return true;
    }
    /// @return The writable words shared with the controller display.
    core::Span<i32> display()
    {
        return raw_.display;
    }

private:
    /// Backing record borrowed until this callback returns.
    detail::abi::TrackOverlay& raw_;
    /// Operations this controller can request during this callback.
    const Permissions permissions_;
    /// GUI submission function for this adapter, null for ordinary controllers.
    void (*offer_)(const InstrumentScreen&);
    /// Permission for the input overload, independent of other machines in this build.
    bool inputEnabled_;
    /// Permission for the optional layout and bank controls.
    bool mappingEnabled_;
    /// Optional GUI factory. No raw pattern address crosses this boundary.
    GuardedEdits (*edits_)();
    /// Optional factory for GUI-side performance inputs.
    PerformanceSources (*performance_)();
    /// Optional factory for GUI-side preset pairs.
    PresetStorage (*presets_)();
};
} // namespace track_control
} // namespace v2
} // namespace opxy
