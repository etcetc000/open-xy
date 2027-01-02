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
/// @brief Require a second press of the same key within a fixed time.
class Confirm {
public:
    /// @brief Default confirmation window in microseconds.
    static constexpr u32 kDefaultWindow = 2000000;
    /// @brief Microsecond timestamps from Control.
    using Time = __UINT64_TYPE__;
    // The window, microseconds: how long a first press waits for its second.
    /// @brief Set the confirmation window.
    /// @param window Maximum interval in microseconds.
    constexpr explicit Confirm(u32 window = kDefaultWindow) : window_(window), key_(none), at_(0)
    {
    }

    // A press of `key` at `microseconds` (Control::time). True: the second press,
    // let it through. False: a first press, withhold it.
    /// @brief Record a press and consume any matching confirmation.
    /// @param key Physical key code.
    /// @param microseconds Timestamp of this press.
    /// @return True for a matching second press within the window.
    bool press(u32 key, Time microseconds)
    {
        if (key_ == key && microseconds - at_ <= window_) {
            key_ = none;
            return true;
        }
        key_ = key;
        at_ = microseconds;
        return false;
    }
    // Whether a first press of `key` is waiting for its second.
    /// @brief Check which key was pressed first without checking elapsed time.
    /// @param key Physical key code.
    /// @return True if this key is pending.
    bool waiting(u32 key) const
    {
        return key_ == key;
    }
    // Forget a waiting first press (for example when a held modifier is let go).
    /// @brief Forget the pending press.
    void cancel()
    {
        key_ = none;
    }

private:
    /// @brief Sentinel for no pending press.
    static const u32 none = 0xffffffffu;
    /// @brief Maximum time between presses in microseconds.
    u32 window_;
    /// @brief Key awaiting confirmation.
    u32 key_;
    /// @brief Time of the first press.
    Time at_;
};

} // namespace extensions
} // namespace opxy
