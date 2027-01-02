/// @file
// Frame and focus bookkeeping for a note-player UI. The GUI is the sole writer.
// This is a value type, not a cross-role publication protocol.
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace platform {
// The top bit records focus; the lower bits record the last frame delivered.
// A focused idle player gets a drain on a new frame, and a previously focused
// one gets a drain on focus loss. Other hidden players do not poll each frame.
// The public counter remains a full u32; only this internal stamp is truncated.
/// @return The focus bit and low frame bits for the idle update check.
/// @param frame Wrapping GUI frame number.
/// @param focused True while this page owns focus.
inline u32 playerUiStamp(u32 frame, u32 focused)
{
    return (frame & 0x7fffffffu) | (focused ? 0x80000000u : 0u);
}
/// @return True once per visible frame and on focus loss.
/// @param seen Last stamp delivered.
/// @param now Stamp available now.
inline bool playerUiDue(u32 seen, u32 now)
{
    return seen != now && ((seen | now) & 0x80000000u) != 0;
}

/// One compositor reading. Ignore pending gestures while unfocused.
struct PlayerUiSnapshot {
    u32 frame;      ///< Wrapping GUI frame number.
    u32 focusEpoch; ///< Changes when focus moves or a player is rebuilt.
    bool focused;   ///< True while this page owns focus.
};

// Zero-initialized storage starts unfocused, at frame and epoch zero. Both
// counters wrap modulo 2^32. The epoch identifies changes in GUI focus, not
// elapsed time; even a departure and return between reads changes it.
/// Frame and focus identity, owned exclusively by the GUI.
struct PlayerUiClock {
    u32 frame;      ///< Wrapping GUI frame number.
    u32 focusEpoch; ///< Changes when focus moves or a player is rebuilt.
    u32 trackToken; ///< Track plus one, or zero while hidden.
    u32 playerType; ///< Registered player type, or zero while hidden.

    /// @brief Advance the epoch when the visible page owner changes.
    /// @param focused True while this page owns focus.
    /// @param track Zero-based player track, 0 to 7.
    /// @param type Player type on that track.
    void setFocus(bool focused, u32 track, u32 type)
    {
        const u32 token = focused && track < 8 ? track + 1 : 0;
        const u32 nextType = token ? type : 0;
        if (trackToken != token || playerType != nextType) {
            trackToken = token;
            playerType = nextType;
            ++focusEpoch;
        }
    }

    // Once per compositor frame, including while the player page is hidden.
    /// @brief Step the clock and select its visible page.
    /// @param focused True while this page owns focus.
    /// @param track Zero-based player track, 0 to 7.
    /// @param type Player type on that track.
    void advance(bool focused, u32 track, u32 type)
    {
        ++frame;
        setFocus(focused, track, type);
    }

    // Call on a focused track's rebuild, even if its new player has the same
    // type. The next compositor frame can establish fresh focus.
    /// @brief Revoke the previous instance before a same-type rebuild.
    /// @param track Zero-based player track, 0 to 7.
    void invalidate(u32 track)
    {
        if (track < 8 && trackToken == track + 1) {
            setFocus(false, 0, 0);
        }
    }

    /// @return The current frame and whether the caller owns focus.
    /// @param track Zero-based player track, 0 to 7.
    /// @param type Player type on that track.
    PlayerUiSnapshot read(u32 track, u32 type) const
    {
        return {frame, focusEpoch, track < 8 && trackToken == track + 1 && playerType == type};
    }
};

// The compositor observes a track's build generation along with the visible
// page. It owns this bookkeeping; the factory does not mutate the clock.
/// Track the instance generation separately from the player type.
struct PlayerUiPublication {
    PlayerUiClock clock; ///< Last observation by the compositor.
    u32 buildGeneration; ///< Instance generation of the visible page.

    /// @brief Publish a new frame for the selected track and active instance.
    /// @param frame Wrapping GUI frame number.
    /// @param focused True while this page owns focus.
    /// @param track Zero-based player track, 0 to 7.
    /// @param type Player type on that track.
    /// @param generation Instance generation at publication.
    void observe(u32 frame, bool focused, u32 track, u32 type, u32 generation)
    {
        clock.frame = frame;
        if (focused && clock.read(track, type).focused && generation != buildGeneration) {
            clock.invalidate(track);
        }
        clock.setFocus(focused, track, type);
        buildGeneration = focused && track < 8 ? generation : 0;
    }
};

// GUI publishes one sample; the sequencer and GUI control readers take a
// bounded snapshot. These are same-processor roles on OS 1.2.1. Volatile words
// and compiler barriers prevent reordering across a preemption on that core;
// this is NOT a general multi-core C++ synchronization primitive.
/// Transfer the latest UI reading without blocking the sequencer.
struct PlayerUiMailbox {
    volatile u32 sequence;   ///< Odd during a write, even otherwise.
    volatile u32 frame;      ///< Wrapping GUI frame number.
    volatile u32 focusEpoch; ///< Changes when focus moves or a player is rebuilt.
    volatile u32 trackToken; ///< Track plus one, or zero while hidden.
    volatile u32 playerType; ///< Registered player type, or zero while hidden.
    volatile u32 generation; ///< Instance generation at publication.

    /// @brief Write the GUI snapshot between odd and even sequence numbers.
    /// @param p Last compositor observation.
    void publish(const PlayerUiPublication& p)
    {
        ++sequence;
        __asm__ volatile("" ::: "memory");
        frame = p.clock.frame;
        focusEpoch = p.clock.focusEpoch;
        trackToken = p.clock.trackToken;
        playerType = p.clock.playerType;
        generation = p.buildGeneration;
        __asm__ volatile("" ::: "memory");
        ++sequence;
    }

    /// @return The current frame and whether the caller owns focus.
    /// @param track Zero-based player track, 0 to 7.
    /// @param type Player type on that track.
    /// @param currentGeneration Most recent instance generation for this track.
    PlayerUiSnapshot read(u32 track, u32 type, u32 currentGeneration) const
    {
        const u32 before = sequence;
        __asm__ volatile("" ::: "memory");
        const u32 f = frame;
        const u32 e = focusEpoch;
        const u32 t = trackToken;
        const u32 p = playerType;
        const u32 g = generation;
        __asm__ volatile("" ::: "memory");
        const u32 after = sequence;
        // Never wait for a preempted GUI writer. A torn sample is unfocused,
        // so a consumer must not use it to accept a pending click.
        const bool stable = before == after && !(before & 1u);
        return {f, e, stable && track < 8 && t == track + 1 && p == type && g == currentGeneration};
    }
};
} // namespace platform
} // namespace opxy
