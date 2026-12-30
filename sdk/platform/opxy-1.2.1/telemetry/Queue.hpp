/// @file

#pragma once
#include "Protocol.hpp"

namespace opxy_transport { namespace telemetry {
/// Read and write cursors shared by the producer and consumer.
struct QueueState {
    /// Profile method slots in firmware order.
    u32 vtable;
    /// Cursor used for the next transfer.
    u32 read;
    /// Cursor used for the next transfer.
    u32 write;
    /// Maximum number of elements available before an overflow.
    u32 capacity;
    /// Retained batch for bounded message delivery.
    u8 batch;
    /// Tracks whether initialized applies during bounded message delivery.
    bool initialized;
    /// Tracks whether normal opcode applies during bounded message delivery.
    bool normal_opcode;
    /// Tracks whether routes valid applies during bounded message delivery.
    bool routes_valid;
};
// Port contract: every operation except flush occurs under the local IRQ guard.
// snapshot() validates/caches the role-local object pointer; send() must use the
// authenticated stock normal packet path. No bank lock may enclose try_send().
/// @brief Port contract: every operation except flush occurs under the local IRQ guard.
/// @param port Live port used by bounded message delivery.
/// @param packet Read-only packet borrowed for this call.
/// @return Whether the try send check succeeded.
template <class Port> bool try_send(Port& port, const Packet& packet) {
    Header h;
    if (!decode(packet.bytes, packet.size, h)) return false;
    u32 token = port.enter();
    QueueState s = port.snapshot();
    if (s.vtable != 0x0803f134u || !s.initialized || !s.normal_opcode || !s.routes_valid ||
        s.capacity != 0x8000u || s.read >= s.capacity || s.write >= s.capacity) {
        port.leave(token); return false;
    }
    u32 used = (s.write - s.read) & (s.capacity - 1);
    if (used + 256u >= s.capacity) { port.leave(token); return false; }
    port.batch(1);
    port.send(packet);
    u32 after = port.write_position();
    port.batch(s.batch);
    port.leave(token);
    bool queued = after != s.write;
    if (queued && !s.batch) port.flush();
    return queued;
}
}}
