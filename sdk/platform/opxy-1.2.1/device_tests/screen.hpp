// The screen request (opxy-dev screenshot): the computer asks for the visible pixels from a given index,
// row by row from the top left, and each answer carries as many as fit in one message.
#pragma once
#include <opxy/extension.hpp>

namespace opxy { namespace extensions { namespace opxy_dev {
const u32 screen_type = 0xd0;  // request [first: u32]; answer [first: u32][width: u16][height: u16][RGB565 pixels]
const u32 header_bytes = 8, most_pixels = (host_reply_bytes - header_bytes) / 2;

inline void put(u8* out, u32 value, u32 bytes) {
    for (u32 i = 0; i < bytes; ++i) out[i] = static_cast<u8>(value >> (8 * i));
}

// The answer to a screen request, written to out (host_reply_bytes); returns its length, or 0 for a
// malformed request. Pixel p is at row p / width, column p % width; the frame stores columns right to left.
inline u32 screen_answer(const Screen& frame, const u8* request, u32 bytes, u8* out) {
    if (bytes != 4 || !frame.pixels || !frame.width || !frame.height || frame.stride < frame.height) return 0;
    const u32 first = request[0] | request[1] << 8 | request[2] << 16 | static_cast<u32>(request[3]) << 24;
    const u32 total = frame.width * frame.height;
    const u32 count = first < total ? (total - first < most_pixels ? total - first : most_pixels) : 0;
    put(out, first, 4);
    put(out + 4, frame.width, 2);
    put(out + 6, frame.height, 2);
    for (u32 i = 0; i < count; ++i) {
        const u32 p = first + i, x = p % frame.width, y = p / frame.width;
        put(out + header_bytes + 2 * i, frame.pixels[(frame.width - 1 - x) * frame.stride + y], 2);
    }
    return header_bytes + 2 * count;
}
}}}
