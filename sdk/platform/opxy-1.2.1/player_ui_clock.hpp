// Frame and focus bookkeeping for a note-player UI. The GUI is the sole writer.
// This is a value type, not a cross-role publication protocol.
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform {
// The top bit records focus; the lower bits record the last frame delivered.
// A focused idle player gets a drain on a new frame, and a previously focused
// one gets a drain on focus loss. Other hidden players do not poll each frame.
// The public counter remains a full u32; only this internal stamp is truncated.
inline u32 player_ui_stamp(u32 frame, u32 focused) {
    return (frame & 0x7fffffffu) | (focused ? 0x80000000u : 0u);
}
inline bool player_ui_due(u32 seen, u32 now) {
    return seen != now && ((seen | now) & 0x80000000u) != 0;
}

struct PlayerUiSnapshot {
    u32 frame;
    u32 focus_epoch;
    bool focused;
};

// Zero-initialized storage starts unfocused, at frame and epoch zero. Both
// counters wrap modulo 2^32. The epoch identifies changes in GUI focus, not
// elapsed time; even a departure and return between reads changes it.
struct PlayerUiClock {
    u32 frame;
    u32 focus_epoch;
    u32 track_token;  // zero when unfocused, otherwise track + 1 (tracks 0..7)
    u32 player_type;

    void set_focus(bool focused, u32 track, u32 type) {
        const u32 token = focused && track < 8 ? track + 1 : 0;
        const u32 next_type = token ? type : 0;
        if (track_token != token || player_type != next_type) {
            track_token = token;
            player_type = next_type;
            ++focus_epoch;
        }
    }

    // Once per compositor frame, including while the player page is hidden.
    void advance(bool focused, u32 track, u32 type) {
        ++frame;
        set_focus(focused, track, type);
    }

    // Call on a focused track's rebuild, even if its new player has the same
    // type. The next compositor frame can establish fresh focus.
    void invalidate(u32 track) {
        if (track < 8 && track_token == track + 1)
            set_focus(false, 0, 0);
    }

    PlayerUiSnapshot read(u32 track, u32 type) const {
        return {frame, focus_epoch,
                track < 8 && track_token == track + 1 && player_type == type};
    }
};

// The compositor observes a track's build generation along with the visible
// page. It owns this bookkeeping; the factory does not mutate the clock.
struct PlayerUiPublication {
    PlayerUiClock clock;
    u32 build_generation;

    void observe(u32 frame, bool focused, u32 track, u32 type, u32 generation) {
        clock.frame = frame;
        if (focused && clock.read(track, type).focused && generation != build_generation)
            clock.invalidate(track);
        clock.set_focus(focused, track, type);
        build_generation = focused && track < 8 ? generation : 0;
    }
};

// GUI publishes one sample; the sequencer and GUI control readers take a
// bounded snapshot. These are same-processor roles on OS 1.2.1. Volatile words
// and compiler barriers prevent reordering across a preemption on that core;
// this is NOT a general multi-core C++ synchronization primitive.
struct PlayerUiMailbox {
    volatile u32 sequence;
    volatile u32 frame;
    volatile u32 focus_epoch;
    volatile u32 track_token;
    volatile u32 player_type;
    volatile u32 generation;

    void publish(const PlayerUiPublication& p) {
        ++sequence;
        __asm__ volatile("" ::: "memory");
        frame = p.clock.frame;
        focus_epoch = p.clock.focus_epoch;
        track_token = p.clock.track_token;
        player_type = p.clock.player_type;
        generation = p.build_generation;
        __asm__ volatile("" ::: "memory");
        ++sequence;
    }

    PlayerUiSnapshot read(u32 track, u32 type, u32 current_generation) const {
        const u32 before = sequence;
        __asm__ volatile("" ::: "memory");
        const u32 f = frame, e = focus_epoch, t = track_token;
        const u32 p = player_type, g = generation;
        __asm__ volatile("" ::: "memory");
        const u32 after = sequence;
        // Never wait for a preempted GUI writer. A torn sample is unfocused,
        // so a consumer must not use it to accept a pending click.
        const bool stable = before == after && !(before & 1u);
        return {f, e, stable && track < 8 && t == track + 1 &&
                      p == type && g == current_generation};
    }
};
}}
