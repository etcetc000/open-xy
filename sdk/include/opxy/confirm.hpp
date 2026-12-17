#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace extensions {

// Asks for a second press before a gesture that destroys work goes through: the
// owner of a withholding claim calls press() in its before-stock call and
// withholds when it returns false (a first press: show what a second would do),
// letting the press through when it returns true (the same key again within the
// window). Any other key's first press replaces the waiting one; a let-through
// press resets, so the next press asks again.
class Confirm {
public:
    using Time = __UINT64_TYPE__;
    // The window, microseconds: how long a first press waits for its second.
    constexpr explicit Confirm(u32 window = 2000000) : window_(window), key_(none), at_(0) {}

    // A press of `key` at `microseconds` (Control::time). True: the second press,
    // let it through. False: a first press, withhold it.
    bool press(u32 key, Time microseconds) {
        if (key_ == key && microseconds - at_ <= window_) {
            key_ = none;
            return true;
        }
        key_ = key;
        at_ = microseconds;
        return false;
    }
    // Whether a first press of `key` is waiting for its second.
    bool waiting(u32 key) const { return key_ == key; }
    // Forget a waiting first press (for example when a held modifier is let go).
    void cancel() { key_ = none; }

private:
    static const u32 none = 0xffffffffu;
    u32 window_, key_;
    Time at_;
};

}}
