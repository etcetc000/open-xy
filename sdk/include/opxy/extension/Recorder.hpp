/// @file
/// Experimental stereo recorder panel. Only a mix_recorder owner uses this API.
#pragma once
#include <opxy/types.hpp>

namespace opxy::recorder {
/// Commands available to the held MIX panel. The host owns recording and storage.
enum class Operation : u32 {
    Ignore,     ///< Leave playback unchanged.
    PlayPause,  ///< Start or pause at the current position.
    Stop,       ///< Close the player and rewind.
    Select,     ///< Move by one finished take in the direction of the turn.
    Seek,       ///< Move by signed seconds, at most 60 per message.
    Level,      ///< Adjust the playback percentage, clamped to 0..100.
    DeleteMenu, ///< Opt into confirmation for a two-second STOP hold while stopped.
};
/// Synthetic recorderKey event following an uninterrupted STOP hold.
constexpr u32 kHeldStop = 0x134;

/// State reported by the audio processor after a worker or transport change.
/// A mod reads a value it doesn't know as Underrun.
enum Phase : u32 {
    Ready,         ///< Idle on a normal page.
    Opening,       ///< Preparing a new take.
    Recording,     ///< Collecting output blocks.
    Finishing,     ///< Draining the recorder.
    Complete,      ///< File closed and published.
    WriteError,    ///< Storage or allocation failure.
    Overrun,       ///< Incomplete prefix retained.
    Unavailable,   ///< Output queue not armed.
    Stopped,       ///< Browsing a complete take.
    Playing,       ///< Streaming a take.
    Paused,        ///< Cursor retained.
    Buffering,     ///< Waiting for the first blocks.
    Empty,         ///< No finished takes.
    ReadError,     ///< Playback file unavailable or incomplete.
    Underrun,      ///< Playback stopped on a late read.
    DeleteFailed,  ///< Selected WAV could not be removed.
    ConfirmCancel, ///< Delete prompt with Cancel selected.
    ConfirmDelete, ///< Delete prompt with Delete selected.
    Deleting,      ///< Awaiting the disk worker.
};

/// Borrowed for one GUI callback. Do not retain, allocate, perform I/O or call from audio.
struct Panel {
    Phase phase;   ///< Last acknowledged state or pending recorder operation.
    bool expanded; ///< Full held view, otherwise a small status badge.
    u32 take;      ///< Take number 1..9999, zero when empty.
    u32 seconds;   ///< Position or recorded duration in whole seconds.
    u32 duration;  ///< Selected file length in seconds, zero when unknown.
    u32 level;     ///< Playback level in percent, 0..100.
    u32 peaks;     ///< Recording peaks, left and right in the low two bytes.
    void* context; ///< Opaque drawing destination for fill only.
    /// Draw a solid RGB565 rectangle inside 480 by 220. Invalid rectangles are ignored.
    void (*fill)(void* context, u32 x, u32 y, u32 width, u32 height, unsigned short color);
};
} // namespace opxy::recorder
