/// @file
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace extensions {

// Recognizes a double-tap on one key from its queued presses and releases,
// without delaying or suppressing stock's own actions. It fires only after two
// short, unmodified, completed taps; holds, repeats and chords cancel it.
/// Start idle with no pending tap.
class DoubleTap {
public:
    /// Controller time used to compare input events.
    using Time = __UINT64_TYPE__;
    /// @brief Start idle with no pending tap.
    constexpr DoubleTap()
        : pressed_at_(0), released_at_(0), down_(false), clean_(false), pending_(false),
          second_(false)
    {
    }

    // True starts a fresh pair: the caller can anchor its history snapshot now,
    // rather than moving the capture window while the user completes both taps.
    /// @brief Record a physical down event and reject key repeats.
    /// @param microseconds Time in millionths of a second.
    /// @param unmodified Whether the key was pressed without a chord.
    /// @return True for the start of a fresh tap pair.
    bool press(Time microseconds, bool unmodified)
    {
        if (down_) {
            cancel();
            return false;
        } // A repeat is not another tap.
        second_ = pending_ && microseconds - released_at_ <= interval;
        pending_ = false;
        pressed_at_ = microseconds;
        down_ = true;
        clean_ = unmodified;
        return clean_ && !second_;
    }

    /// @brief Finish the current press and report a completed double tap.
    /// @param microseconds Time in millionths of a second.
    /// @return True only after two short unmodified taps.
    bool release(Time microseconds)
    {
        if (!down_) {
            cancel();
            return false;
        }
        down_ = false;
        if (!clean_ || microseconds - pressed_at_ > hold_limit) {
            cancel();
            return false;
        }
        const bool capture = second_;
        second_ = false;
        pending_ = !capture;
        released_at_ = microseconds;
        return capture;
    }

    // Called for another control, live playing while holding Record, changes
    // of recording context, or leaving the supported instrument screen.
    // Keep down_ so a cancelled held Record cannot be mistaken for a new tap.
    /// @brief Discard an incomplete gesture.
    void cancel()
    {
        clean_ = pending_ = second_ = false;
    }

private:
    /// Maximum delay between taps in microseconds.
    static const u32 interval = 350000;
    /// Longest eligible press in microseconds.
    static const u32 hold_limit = 250000;
    Time pressed_at_, ///< Controller timestamp in microseconds used to reject long gestures.
        released_at_; ///< Controller timestamp in microseconds used to reject long gestures.
    bool down_,       ///< A press has not yet been released.
        clean_,       ///< No chord or repeat has invalidated this gesture.
        pending_,     ///< A completed first tap can still match the next press.
        second_;      ///< Current down event belongs to a candidate pair.
};

} // namespace extensions
} // namespace opxy
