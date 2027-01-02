/// @file

#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform { namespace input_monitor {
// Last LIVE word of external-audio track 12. Never written to stored controls.
/// Last LIVE word of external-audio track 12.
const u32 mark = 0x20000000u;
/// Bits selected for the current update.
const u32 mask = 0xe0000000u;
/// Whether the input has been relinquished.
const u32 released = 0x60000000u;
/// Position of the monitored sample in the input buffer.
const u32 word_index = 57;
/// Frames over which monitoring reaches full gain.
const u32 fade_in_frames = 2205;   // 50 ms at 44.1 kHz
/// Frames over which monitoring returns to silence.
const u32 fade_out_frames = 8820;  // 200 ms
/// Fade plus more than two audio blocks.
const u32 release_us = 205000;

/// Audio-role envelope, separate from the GUI's preference and lease state.
class Envelope {
    u32 token_ = 0, /**< Identity used to match the reply to its request. */
        missing_ = 0, /**< Retained missing for live input monitoring. */
        remaining_ = 0; /**< Amount still to process before completing the operation. */
    i32 gain_ = 0, /**< Current gain of the monitored audio. */
        target_ = 0, /**< Desired endpoint of the current operation. */
        step_ = 0, /**< Increment, fractional error or direction of the gain ramp. */
        remainder_ = 0, /**< Increment, fractional error or direction of the gain ramp. */
        error_ = 0, /**< Failure carried forward to the caller. */
        sign_ = 0; /**< Increment, fractional error or direction of the gain ramp. */
    /// Length of the transition in processing steps.
    u32 duration_ = 1;
    /// @brief Desired endpoint of the current operation.
    /// @param value Source value in the caller's representation.
    /// @param frames Frame count, independent of channel count.
    void target(i32 value, u32 frames) {
        target_ = value; duration_ = remaining_ = frames; error_ = 0;
        const i32 difference = value - gain_;
        step_ = difference / static_cast<i32>(frames);
        const i32 rest = difference % static_cast<i32>(frames);
        sign_ = rest < 0 ? -1 : 1;
        remainder_ = rest < 0 ? -rest : rest;
    }
public:
    /// @brief False: stock/manual monitoring, unity and no extra work on its buffer.
    /// @param marker Sentinel used to validate the record before use.
    /// @return Whether the begin check succeeded.
    bool begin(u32 marker) {
        if (marker == released) {
            token_ = missing_ = 0; gain_ = target_ = 0; remaining_ = 0;
            return false;
        }
        if ((marker & mask) != mark) {
            if (token_ && ++missing_ <= 12) return true; // transient live-value reset
            token_ = missing_ = 0; gain_ = target_ = 0; remaining_ = 0;
            return false;
        }
        missing_ = 0;
        const u32 token = marker & ~1u;
        if (token != token_) { token_ = token; gain_ = target_ = 0; remaining_ = 0; }
        const i32 desired = marker & 1u ? 0x7fffffff : 0;
        if (desired != target_) target(desired, desired ? fade_in_frames : fade_out_frames);
        return true;
    }
    /// @brief Next candidate to inspect.
    /// @return Next in the representation used by live input monitoring.
    i32 next() {
        if (remaining_) {
            gain_ += step_; error_ += remainder_;
            if (error_ >= static_cast<i32>(duration_)) { gain_ += sign_; error_ -= static_cast<i32>(duration_); }
            if (!--remaining_) gain_ = target_;
        }
        return gain_;
    }
};
}}}

extern "C" {
void sdk_input_monitor_startup() __asm__("sdk_input_monitor_startup");
bool sdk_input_monitor_menu() __asm__("sdk_input_monitor_menu");
bool sdk_input_monitor_shift_visible() __asm__("sdk_input_monitor_shift_visible");
opxy::u32 sdk_input_monitor_choice() __asm__("sdk_input_monitor_choice");
/// @brief Offer a knob turn to the input overlay before the stock page.
/// @return Whether the gesture was handled by this path.
bool sdk_input_monitor_turn(opxy::u32, const opxy::i32*) __asm__("sdk_input_monitor_turn");
void sdk_input_monitor_frame(opxy::u32, opxy::u32) __asm__("sdk_input_monitor_frame");
void sdk_input_monitor_audio() __asm__("sdk_input_monitor_audio");
}
