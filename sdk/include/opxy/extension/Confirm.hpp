/// @file
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace extensions {

// Asks for a second press before a gesture that destroys work goes through: the
// owner of a withholding claim calls press() in its before-stock call and
// withholds when it returns false (a first press: show what a second would do),
// letting the press through when it returns true (the same key again within the
// window). Any other key's first press replaces the waiting one; a let-through
// press resets, so the next press asks again.
/// Require a second press within a time window before acting.
class Confirm {
public:
    /// Controller time used to compare input events.
    using Time = __UINT64_TYPE__;
    /// @brief Start idle with no waiting first press.
    /// @param window How long a first press waits for its second, in microseconds.
    constexpr explicit Confirm(u32 window = kDefaultWindowUs) : window_(window), key_(kNone), at_(0)
    {
    }

    /// @brief Record a press of `key` at `microseconds` (`Control::time`).
    /// @param key Physical key code.
    /// @param microseconds Controller time in microseconds.
    /// @return True on the second press within the window; false on a first press.
    bool press(u32 key, Time microseconds)
    {
        if (key_ == key && microseconds - at_ <= window_) {
            key_ = kNone;
            return true;
        }
        key_ = key;
        at_ = microseconds;
        return false;
    }

    /// @brief Whether a first press of `key` is waiting for its second.
    /// @param key Physical key code.
    /// @return True if `key` is the currently waiting key.
    bool waiting(u32 key) const
    {
        return key_ == key;
    }

    /// @brief Forget a waiting first press (for example when a held modifier is let go).
    void cancel()
    {
        key_ = kNone;
    }

private:
    /// Default confirmation window in microseconds (2 seconds).
    static const u32 kDefaultWindowUs = 2000000;
    /// Sentinel for no waiting key.
    static const u32 kNone = 0xffffffffu;
    u32 window_, ///< Confirmation window in microseconds.
        key_;    ///< Key waiting for its second press, or `kNone`.
    Time at_;    ///< Timestamp of the waiting first press in microseconds.
};

} // namespace extensions
} // namespace opxy
