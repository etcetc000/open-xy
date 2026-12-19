/// @file
/// @brief Borrow a display snapshot for one machine callback.
#pragma once
#include <opxy/core/Span.hpp>
#include <opxy/hardware/Track.hpp>
#include <opxy/parameters/NormalizedValue.hpp>
#include <opxy/ui/ScreenInput.hpp>

namespace opxy {
namespace detail::abi {
struct ScreenAccess;
// Each generated page owns its history alongside its retained frame. A new track
// or a reset establishes a baseline even when the first serial is non-zero.
struct ScreenHistory {
    u32 track, serial;
    bool initialized;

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
    core::Span<const u32> words;
    u32 sequence, requested, applied;

    /// @return Whether this frame accepted a reset request.
    bool requestReset(u32 target = 1) const
    {
        if (!reset_ || !target || (requested && requested != applied)) {
            return false;
        }
        *reset_ = target;
        return true;
    }

    /// @brief Bind the display transport without copying the audio buffer.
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
    u32* reset_;
};

/// The four physical encoders, independent of the current parameter page.
struct ScreenEncoders {
    bool available;
    u32 mask;
    /// @return True if the specified zero-based knob was active.
    bool active(u32 index) const
    {
        return available && index < 4 && (mask & (1u << index));
    }
};

/// Stock Q31 meter readings, zero when the host has no readings.
struct ScreenLevels {
    bool available;
    i32 left, right, input;
};

/// The common part of each machine's display callback. Valid only during that call.
class ScreenInput {
public:
    ScreenAudio audio;
    ScreenEncoders encoders;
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
    u32 shown(u32 index) const
    {
        return index < page_controls ? raw_.shown[index] : 0;
    }
    /// @return The raw Q31 position for a physical knob.
    i32 position(u32 index) const
    {
        return index < page_controls ? raw_.parameters[index] : 0;
    }
    /// @return A Shift choice, or zero outside the row.
    u32 choice(u32 index) const
    {
        return index < 4 ? raw_.choices[index] : 0;
    }
    /// @return A parameter by its generated identifier.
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
    ScreenInput(const draw::Input& raw, bool started, ScreenAudio snapshot, ScreenEncoders knobs,
                ScreenLevels meters)
        : audio(snapshot), encoders(knobs), levels(meters), raw_(raw), started_(started)
    {
    }

private:
    friend class KitScreenInput;
    friend struct detail::abi::ScreenAccess;
    const draw::Input& raw_;
    bool started_;
};

/// Input for a synthesized instrument.
struct SynthScreenInput final : ScreenInput {
    using ScreenInput::ScreenInput;
};
/// Input for a sample engine.
struct SampleScreenInput final : ScreenInput {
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
    u32 model() const
    {
        return raw_.model;
    }
    u32 selectedKey() const
    {
        return raw_.selected_key;
    }
    i32 pan() const
    {
        return raw_.pan;
    }
    i32 level() const
    {
        return raw_.level;
    }
    i32 pad(u32 index) const
    {
        return index < 4 ? raw_.pad[index] : 0;
    }
    u32 triggerKey() const
    {
        return raw_.trigger_key;
    }
    u32 triggerModel() const
    {
        return raw_.trigger_model;
    }
    core::Span<const i32> triggerControls() const
    {
        return raw_.trigger_controls;
    }
};
} // namespace v2

namespace synth {
using ScreenInput = SynthScreenInput;
}
namespace sample {
using ScreenInput = SampleScreenInput;
}
namespace effect {
using ScreenInput = EffectScreenInput;
}
namespace player {
using ScreenInput = PlayerScreenInput;
}
namespace drum {
using ScreenInput = KitScreenInput;
}

namespace detail::abi {
struct ScreenAccess {
    static const draw::Input& snapshot(const ScreenInput& view)
    {
        return view.raw_;
    }
};

// Flags have the same values as the native and browser display extension mask.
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
