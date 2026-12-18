#pragma once
#include <opxy/ui/ControlEvent.hpp>

namespace opxy {
namespace control_interaction {
namespace detail {
struct Record {
    u32 engine;
    Event event;
};
struct Bank {
    u32 serial, available;
    Record tracks[8];
    OPXY_ALWAYS_INLINE bool publish(u32 engine, u32 track, u32 physical, u32 parameter, i32 value)
    {
        if (!engine || track >= 8 || physical >= 4 || parameter >= 8 || value < 0) {
            return false;
        }
        ++serial;
        if (!serial) {
            ++serial;
        }
        tracks[track] = Record{engine, Event{1, serial, track, physical, parameter, value}};
        return true;
    }
    OPXY_ALWAYS_INLINE Event read(u32 engine, u32 track) const
    {
        if (!available || !engine || track >= 8) {
            return Event{};
        }
        if (tracks[track].engine != engine) {
            return Event{1, 0, track, 0, 0, 0};
        }
        return tracks[track].event;
    }
};
Event native_latest(u32 track);
#if !defined(__bfin__)
inline Bank& preview_bank()
{
    static Bank bank = {};
    return bank;
}
#endif
} // namespace detail
} // namespace control_interaction
} // namespace opxy
