// Remote mode (opxy-dev key): stock's own MIDI remote mode on the OS's USB MIDI port, switched by the
// dev mod. Stock's SysEx for it (F0 00 20 76 21 70 [0|1] F7) sets the same bit, but it works only with
// the developer flag that /yaffs2/op1.dev turns on at start-up, and it also makes the OS send the
// computer a track's patch.
#pragma once
#include "stock.hpp"

namespace opxy { namespace extensions { namespace opxy_dev {
const u32 remote_type = 0xd1;  // request [0|1]; answer [1 if the port was found, else 0]

// Sets or clears remote mode on the computer's USB MIDI port and writes the answer to out; returns its length,
// or 0 for a malformed request.
inline u32 remote_answer(const u8* request, u32 bytes, u8* out) {
    if (bytes != 1 || request[0] > 1) return 0;
    u32 count = 0;
    volatile u8* const ports = *stock.midi;
    for (u32 i = 0; ports && i < midi_ports; ++i) {
        volatile u8* const port = ports + midi_port_first + i * midi_port_bytes;
        volatile u32* const words = reinterpret_cast<volatile u32*>(port);
        if (!words[0] || words[1] != usb_port) continue;
        volatile u32* const flags = reinterpret_cast<volatile u32*>(port + midi_port_flags);
        *flags = request[0] ? (*flags | remote_bit) : (*flags & ~remote_bit);
        ++count;
    }
    out[0] = static_cast<u8>(count);
    return 1;
}
}}}
