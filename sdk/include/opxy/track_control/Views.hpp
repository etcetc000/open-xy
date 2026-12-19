/// @file
/// @brief Typed track reads and overlay writes for a single control tick.
#pragma once
#include <opxy/core/Span.hpp>
#include <opxy/track_control/track_control.hpp>

namespace opxy {
namespace detail::abi {
using TrackInput = control::Input;
using TrackOverlay = control::Overlay;
} // namespace detail::abi

inline namespace v2 {
namespace track_control {
/// Borrows the current tick. Saved values may be unavailable during a project change.
class Input {
public:
    explicit Input(const detail::abi::TrackInput& raw) : raw_(raw)
    {
    }
    hardware::Track track() const
    {
        return hardware::Track::fromFirmwareIndex(raw_.track).value();
    }
    bool isShiftHeld() const
    {
        return raw_.shift != 0;
    }
    bool isMuted() const
    {
        return raw_.muted != 0;
    }
    bool notesOverflowed() const
    {
        return raw_.note_overflow != 0;
    }
    u32 elapsedMicroseconds() const
    {
        return raw_.elapsed_us;
    }
    u32 pageKey() const
    {
        return raw_.page_key;
    }
    const Transport& transport() const
    {
        return raw_.transport;
    }
    i32 value(hardware::Track source, hardware::TrackWord parameter) const
    {
        return raw_.values[source.firmwareIndex()][parameter.index()];
    }
    core::Optional<i32> stored(hardware::InstrumentTrack source,
                               hardware::TrackWord parameter) const
    {
        i32 word = 0;
        if (raw_.read_stored && raw_.read_stored(source.number() - 1, parameter.index(), word)) {
            return core::Optional<i32>{word};
        }
        return {};
    }
    core::Span<const control::Turn> turns() const
    {
        return {raw_.turns, raw_.turn_count <= control::turn_capacity ? raw_.turn_count : 0};
    }
    core::Span<const control::InputNote> notes() const
    {
        return {raw_.notes, raw_.note_count <= control::input_note_capacity ? raw_.note_count : 0};
    }

private:
    const detail::abi::TrackInput& raw_;
};

/// Only instrument tracks can receive changes and notes. The adapter owns the storage.
class Overlay {
public:
    explicit Overlay(detail::abi::TrackOverlay& raw) : raw_(raw)
    {
    }
    void add(hardware::InstrumentTrack track, hardware::TrackWord parameter, i32 word)
    {
        control::add(raw_, track.number() - 1, parameter.index(), word);
    }
    bool store(hardware::InstrumentTrack track, hardware::TrackWord parameter, i32 word)
    {
        return control::store(raw_, track.number() - 1, parameter.index(), word);
    }
    void play(hardware::InstrumentTrack track, u32 pitch, u32 velocity, u32 microseconds)
    {
        control::play(raw_, track.number() - 1, pitch, velocity, microseconds);
    }
    void route(hardware::InstrumentTrack track)
    {
        raw_.input_route = track.number();
    }
    void clearRoute()
    {
        raw_.input_route = 0;
    }
    void captureTurns(bool capture)
    {
        raw_.own_turns = capture;
    }
    core::Span<i32> display()
    {
        return raw_.display;
    }

private:
    detail::abi::TrackOverlay& raw_;
};
} // namespace track_control
} // namespace v2
} // namespace opxy
