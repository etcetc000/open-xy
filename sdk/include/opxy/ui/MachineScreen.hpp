/// @file
/// @brief Borrow a display snapshot for one machine callback.
#pragma once
#include <opxy/core/Span.hpp>
#include <opxy/hardware/Track.hpp>
#include <opxy/parameters/NormalizedValue.hpp>
#include <opxy/sampling/SampleOverview.hpp>
#include <opxy/ui/ScreenInput.hpp>

namespace opxy {
namespace detail::abi {
struct ScreenAccess;
// Each generated page owns its history alongside its retained frame. A new track
// or a reset establishes a baseline even when the first serial is non-zero.
/// Per-page history retained only while the same track owns the display.
struct ScreenHistory {
    u32 track,  ///< Previous firmware track number.
        serial; ///< Last note-start counter on that track.
    /// The preceding snapshot can be used for comparison.
    bool initialized;

    /// @param input Snapshot now being presented.
    /// @return True on a changed note counter after the baseline frame.
    bool advance(const draw::Input& input)
    {
        const bool event = initialized && track == input.track && serial != input.note_serial;
        track = input.track;
        serial = input.note_serial;
        initialized = true;
        return event;
    }
};
} // namespace detail::abi

inline namespace v2 {
/// Audio words and the optional wide transport handshake for one frame.
struct ScreenAudio {
    /// Audio payload borrowed for the current display call.
    core::Span<const u32> words;
    u32 sequence,  ///< Read the generation of the most recent delivery.
        requested, ///< Most recent reset token submitted by the display.
        applied;   ///< Last reset token acknowledged by the producer.

    /// @return Whether this frame accepted a reset request.
    /// @param target Requested reset destination.
    bool requestReset(u32 target = 1) const
    {
        if (!reset_ || !target || (requested && requested != applied)) {
            return false;
        }
        *reset_ = target;
        return true;
    }

    /// @brief Bind the display transport without copying the audio buffer.
    /// @param raw Host record backing the borrowed view.
    /// @return Snapshot view with the declared transport options.
    template <unsigned Flags, class Raw> static ScreenAudio read(const Raw& raw)
    {
        ScreenAudio audio{};
        if constexpr (Flags & 3) {
            constexpr unsigned kCapacity = sizeof(raw.audio_words) / sizeof(u32);
            if (raw.audio_count <= kCapacity) {
                audio.words = {raw.audio_words, raw.audio_count};
            }
        }
        if constexpr (Flags & 2) {
            audio.sequence = raw.audio_sequence;
            audio.requested = raw.audio_requested_command;
            audio.applied = raw.audio_applied_command;
            audio.reset_ = raw.audio_reset_supported ? &raw.audio_reset_request : nullptr;
        }
        return audio;
    }

private:
    /// Optional writable mailbox for the requested reset.
    u32* reset_;
};

/// The four physical encoders, independent of the current parameter page.
struct ScreenEncoders {
    /// True when the host supplied this snapshot.
    bool available;
    /// One bit per physical encoder, starting with the leftmost.
    u32 mask;
    /// @return True if the specified zero-based knob was active.
    /// @param index Zero-based position within the declared capacity.
    bool active(u32 index) const
    {
        return available && index < 4 && (mask & (1u << index));
    }
};

/// Stock Q31 meter readings, zero when the host has no readings.
struct ScreenLevels {
    /// True when the host supplied this snapshot.
    bool available;
    i32 left,  ///< Latest signed Q31 meter word, without perceptual scaling.
        right, ///< Latest signed Q31 meter word, without perceptual scaling.
        input; ///< Latest signed Q31 meter word, without perceptual scaling.
};

/// The common part of each machine's display callback. Valid only during that call.
class ScreenInput {
public:
    /// Latest publication from the audio processor. Check the span before reading.
    ScreenAudio audio;
    /// Physical encoder activity before page and Shift mapping.
    ScreenEncoders encoders;
    /// Latest Q31 meter sample, valid when available is set.
    ScreenLevels levels;

    /// @return The selected track, including auxiliary tracks.
    hardware::Track track() const
    {
        return hardware::Track::fromFirmwareIndex(raw_.track).value();
    }
    /// @return True once per changed note serial on the same page and track.
    bool noteStarted() const
    {
        return started_;
    }
    /// @return Whether Shift is down.
    bool isShiftHeld() const
    {
        return raw_.shift != 0;
    }
    /// @return The host motion preference.
    bool reducedMotion() const
    {
        return raw_.reduced_motion != 0;
    }
    /// @return Elapsed seconds in Q10 units.
    i32 elapsed() const
    {
        return raw_.elapsed;
    }
    /// @return The active row.
    u32 line() const
    {
        return raw_.line;
    }
    /// @return Distinct held notes, if available.
    core::Optional<u32> heldNotes() const
    {
        return raw_.held_notes <= 128 ? core::Optional<u32>{raw_.held_notes}
                                      : core::Optional<u32>{};
    }
    /// @return The release counter, wrapping at 32 bits.
    u32 releaseSerial() const
    {
        return raw_.note_off_serial;
    }
    /// @return The note onset counter, wrapping at 32 bits.
    u32 noteSerial() const
    {
        return raw_.note_serial;
    }
    /// @return The visible parameter slot for a physical knob.
    /// @param index Zero-based position within the declared capacity.
    u32 shown(u32 index) const
    {
        return index < page_controls ? raw_.shown[index] : 0;
    }
    /// @return The raw Q31 position for a physical knob.
    /// @param index Zero-based position within the declared capacity.
    i32 position(u32 index) const
    {
        return index < page_controls ? raw_.parameters[index] : 0;
    }
    /// @return A Shift choice, or zero outside the row.
    /// @param index Zero-based position within the declared capacity.
    u32 choice(u32 index) const
    {
        return index < 4 ? raw_.choices[index] : 0;
    }
    /// @return A parameter by its generated identifier.
    /// @param id Stable saved identifier.
    template <class Id> parameters::NormalizedValue normalized(Id id) const
    {
        static_assert(__is_enum(Id), "Use a generated parameter ID");
        const u32 slot = static_cast<u32>(id);
        return parameters::NormalizedValue{slot < parameter_slots ? raw_.slots[slot] : 0};
    }
    /// @return All eight slot positions, including the currently hidden page.
    core::Span<const i32> slots() const
    {
        return raw_.slots;
    }
    /// @return The stock envelope when the host provides it.
    core::Optional<draw::Envelope> ampEnvelope() const
    {
        return draw::envelope_known(raw_.amp) ? core::Optional<draw::Envelope>{raw_.amp}
                                              : core::Optional<draw::Envelope>{};
    }

    /// @brief Construct a borrowed view from the platform's ABI 7 record.
    /// @param raw Host record backing the borrowed view.
    /// @param started Whether a note began since the last snapshot.
    /// @param snapshot Source record for this update.
    /// @param knobs Physical activity flags captured for this frame.
    /// @param meters Latest host level readings.
    ScreenInput(const draw::Input& raw, bool started, ScreenAudio snapshot, ScreenEncoders knobs,
                ScreenLevels meters)
        : audio(snapshot), encoders(knobs), levels(meters), raw_(raw), started_(started)
    {
    }

private:
    friend class KitScreenInput;
    friend struct SynthScreenInput;
    friend struct detail::abi::ScreenAccess;
    /// Backing record borrowed until this callback returns.
    const draw::Input& raw_;
    /// Note serial changed since the last frame on this track.
    bool started_;
};

/// Input for a synthesized instrument.
struct SynthScreenInput final : ScreenInput {
    using ScreenInput::ScreenInput;

    /// @return True if this frame includes the track's held pitches, even when none are down.
    bool hasHeldPitches() const
    {
        return raw_.trigger_key == 0 && raw_.trigger_controls[draw::detail::kHeldPitchWords] == 1;
    }

    /// @brief Read a gate, not the voice's release tail.
    /// @param pitch MIDI note number, 0 through 127.
    /// @return False for an unavailable snapshot or a pitch outside the MIDI range.
    bool pitchHeld(u32 pitch) const
    {
        return pitch < 128 && hasHeldPitches() &&
               (static_cast<u32>(raw_.trigger_controls[pitch / 32]) & (1u << (pitch % 32)));
    }
};
/// Input for a sample engine.
struct SampleScreenInput final : ScreenInput {
    /// @brief Read the selected sample on the GUI thread.
    /// @return A borrowed overview valid during this display callback.
    const draw::SampleOverview& sampleOverview() const
    {
        return *opxy_sample_overview();
    }

    using ScreenInput::ScreenInput;
};
/// Input for a send effect.
struct EffectScreenInput final : ScreenInput {
    using ScreenInput::ScreenInput;
};
/// Input for a note player.
struct PlayerScreenInput final : ScreenInput {
    using ScreenInput::ScreenInput;
};
/// A kit adds the selected and most recently triggered pads.
class KitScreenInput final : public ScreenInput {
public:
    using ScreenInput::ScreenInput;
    /// @return The model assigned to the selected pad.
    u32 model() const
    {
        return raw_.model;
    }
    /// @return The selected pad index from zero through 23.
    u32 selectedKey() const
    {
        return raw_.selected_key;
    }
    /// @return Balance from -100 through 100 with zero centered.
    i32 pan() const
    {
        return raw_.pan;
    }
    /// @return The selected pad's gain in whole dB.
    i32 level() const
    {
        return raw_.level;
    }
    /// @param index Index from zero through three.
    /// @return A pad control or send override at positions zero through three.
    i32 pad(u32 index) const
    {
        return index < 4 ? raw_.pad[index] : 0;
    }
    /// @return The latest hit as key 53 through 76, or zero before a hit.
    u32 triggerKey() const
    {
        return raw_.trigger_key;
    }
    /// @return The last played key's model independently of selection.
    u32 triggerModel() const
    {
        return raw_.trigger_model;
    }
    /// @return The eight words captured for the last played drum pad.
    core::Span<const i32> triggerControls() const
    {
        return raw_.trigger_controls;
    }
};
} // namespace v2

namespace synth {
/// Display snapshot passed to the synth callback.
using ScreenInput = SynthScreenInput;
} // namespace synth
namespace sample {
/// Display snapshot passed to the sample callback.
using ScreenInput = SampleScreenInput;
} // namespace sample
namespace effect {
/// Display snapshot passed to the effect callback.
using ScreenInput = EffectScreenInput;
} // namespace effect
namespace player {
/// Display snapshot passed to the player callback.
using ScreenInput = PlayerScreenInput;
} // namespace player
namespace drum {
/// Display snapshot passed to the drum callback.
using ScreenInput = KitScreenInput;
} // namespace drum

namespace detail::abi {
/// Friend bridge for adapters that still consume the wire representation.
struct ScreenAccess {
    /// @param view Machine-facing input for this frame.
    /// @return Borrowed original valid until display returns.
    static const draw::Input& snapshot(const ScreenInput& view)
    {
        return view.raw_;
    }
};

// Flags have the same values as the native and browser display extension mask.
/// @brief Adapt the wire record without copying optional sample data.
/// @param raw Platform record valid for this display call.
/// @param history Per-page note counters updated once for this frame.
/// @return Kind-specific view with the enabled input channels.
template <class Kind, unsigned Flags, class Raw>
inline Kind screen(const Raw& raw, ScreenHistory& history)
{
    ScreenEncoders knobs{};
    ScreenLevels meters{};
    if constexpr (Flags & 4) {
        knobs = {raw.encoders.available == 1, raw.encoders.mask};
    }
    if constexpr (Flags & 8) {
        const auto& level = raw.levels;
        if (level.available == 1) {
            meters = {true, level.output_left, level.output_right, level.input};
        }
    }
    return {raw, history.advance(raw), ScreenAudio::read<Flags>(raw), knobs, meters};
}
} // namespace detail::abi
} // namespace opxy
