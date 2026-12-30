/// @file
/// @brief Player gestures on the serialized controller and display path.
#pragma once

#include <opxy/extension/Extension.hpp>

namespace opxy::platform::sequence {
constexpr u32 kTrackCount = 16; ///< Instrument and aux track slots.
constexpr u32 kPlayer =
    static_cast<u32>(hardware::Key::Player); ///< Physical Player key in the 1.2.1 controller.
constexpr u32 kM1 =
    static_cast<u32>(hardware::Key::M1); ///< First of the four contiguous module keys.

/// Internal commands selected after checking an enabled module binding.
enum class Command : u8 {
    Copy = 1, ///< Remember the player settings.
    Paste,    ///< Apply saved settings.
    Flatten,  ///< Render or reverse the current gesture.
};

/// @brief Identify a pattern even when the OS reuses its project buffer.
struct Target {
    u32 generation; ///< Project generation at the original press.
    u32 project;    ///< Project identity, used only for comparison.
    u32 pattern;    ///< Pattern identity, dereferenced only after revalidation.
    u32 track;      ///< Zero-based instrument or aux track.

    /// @brief Compare snapshots including all fields owned by the transaction.
    /// @param other Snapshot being compared.
    /// @return True when all relevant data agree.
    bool operator==(const Target& other) const
    {
        return generation == other.generation && project == other.project &&
               pattern == other.pattern && track == other.track;
    }
};

/// @brief Own both edges of a chord. Preserve all four words when replaying a tap.
struct Menu {
    u32 holdUs;     ///< Controller threshold in microseconds supplied by the extension.
    Target target;  ///< Target captured at the original request.
    u32 down[4];    ///< Stock input payload preserved for a short tap.
    u32 start;      ///< Time of the original press in microseconds.
    u32 serial;     ///< Nonzero gesture identity, wrapping between presses.
    u32 taken;      ///< Bit per swallowed module key until its matching release.
    bool pending;   ///< True between an admitted press and its release.
    bool used;      ///< A module action has consumed this tap.
    bool cancelled; ///< Only matching releases may still be consumed.
    bool routed;    ///< Stock has seen the press and needs its release.
    bool opening;   ///< Stock has received the opening press.
    bool entryTap;  ///< Check for missed editor entry after an opening tap.
    // Observe even an unadmitted press between ticks. Held notes are checked
    // separately against stock's accepted inputs and current key state.
    u32 onsets[kTrackCount]; ///< Wrapping press counters indexed by destination.

    /// @brief Observe live activity independently of sequenced notes.
    /// @param event Incoming controller edge borrowed until return.
    void inputKey(const extensions::InputActivity& event)
    {
        if (event.pressed && event.track < kTrackCount && event.pitch < 128) {
            ++onsets[event.track];
            if (pending && !used && event.track == target.track) {
                cancel();
            }
        }
    }

    /// @brief A new physical press gets a new identity even when the clock wraps.
    /// @return Current serial or zero after cancellation or release.
    u32 hold() const
    {
        return pending && !cancelled && !opening ? serial : 0;
    }

    /// @brief Cancel without leaking a release or accidentally toggling the player.
    void cancel()
    {
        if (pending) {
            cancelled = true;
        }
    }

    /// @brief Follow the opening press across the page change, without restarting its timer.
    /// @param here Target sampled on the current controller update.
    /// @param inEditor Whether the player screen is selected.
    /// @param now Wrapping time in microseconds.
    void observe(const Target& here, bool inEditor, u32 now)
    {
        if (!(here == target) || (!inEditor && (!opening || now - start >= holdUs))) {
            cancel();
        } else if (inEditor) {
            opening = false;
        }
    }

    /// @brief Unsigned subtraction tolerates a wrap of the microsecond timer.
    /// @param now Wrapping time in microseconds.
    /// @return True once the threshold elapsed without cancellation.
    bool visible(u32 now) const
    {
        return hold() && now - start >= holdUs;
    }

    /// @brief Return true for events kept out of stock. Module repeats never re-run an edit.
    /// @param event Incoming controller edge borrowed until return.
    /// @param here Target sampled on the current controller update.
    /// @param allowed The controller can accept a gesture in this state.
    /// @param clean No modifier or other key was down at entry.
    /// @param inEditor Whether the player screen is selected.
    /// @param now Wrapping time in microseconds.
    /// @param forward Original stock input dispatcher.
    /// @param run Called once with a zero-based module slot.
    /// @return True if the edge was consumed.
    template <class Forward, class Run>
    bool route(const u32* event, const Target& here, bool allowed, bool clean, bool inEditor,
               u32 now, Forward forward, Run run)
    {
        entryTap = false;
        const u32 key = event[0];
        const bool pressed = event[1] != 0;
        const u32 index = key - kM1;
        const u32 bit = index < 4 ? 1u << index : 0;
        if (taken & bit) {
            if (!pressed) {
                taken &= ~bit;
            }
            return true;
        }
        if (!pending) {
            if (key != kPlayer) {
                return false;
            }
            if (!pressed || routed || !clean || !allowed || taken) {
                routed = pressed;
                return false;
            }
            if (++serial == 0) {
                ++serial;
            }
            target = here;
            start = now;
            pending = true;
            used = false;
            cancelled = false;
            opening = !inEditor;
            if (opening) {
                // Let the regular router open Player now. Never replay this down event.
                routed = true;
                return false;
            }
            for (u32 i = 0; i < 4; ++i) {
                down[i] = event[i];
            }
            return true;
        }
        observe(here, inEditor, now);
        if (!allowed) {
            cancel();
        }
        if (key == kPlayer) {
            if (pressed) {
                return true;
            }
            const bool releaseToStock = routed;
            const bool tap = !cancelled && !used && now - start < holdUs;
            entryTap = routed && tap;
            pending = routed = opening = false;
            if (tap && !releaseToStock) {
                forward(down);
                forward(event);
            }
            return !releaseToStock;
        }
        if (opening && pressed) {
            cancel();
        }
        // Only swallow repeats and releases of M keys already claimed above.
        if (cancelled || opening) {
            return false;
        }
        if (pressed && bit) {
            used = true;
            const bool first = !taken;
            taken |= bit;
            if (first) {
                run(index);
            }
            return true;
        }
        if (pressed) {
            if (!used && !visible(now)) {
                pending = false;
                if (!routed) {
                    routed = true;
                    forward(down);
                }
            } else {
                cancel();
            }
        }
        return false;
    }
};

} // namespace opxy::platform::sequence
