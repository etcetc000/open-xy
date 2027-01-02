// The telemetry interrupt only publishes a bounded packet. A GUI frame or
// audio service tick consumes it. PCM never leaves the audio role.
#include "PerformanceRuntime.hpp"
namespace opxy::platform::performance {
namespace transport = opxy_transport::telemetry;
namespace {
constexpr u32 kChannel = 0x4d54;
constexpr u32 kCommand = 0x4d430001;
constexpr u32 kReport = 0x4d520001;
constexpr u32 kExpiry = 400;
struct Inbox {
    Message value;
    volatile bool full;
    u32 received;
    u32 sent;
    bool started;
};
Inbox inbox;
} // namespace
bool receive(bool gui, const transport::Header& h, const u8* b, u32 length)
{
    if (h.key.engine != kChannel) {
        return false;
    }
    if (h.kind != transport::Kind::Snapshot || h.key.track || !h.key.generation || !h.sequence ||
        h.mode != transport::Mode::Persistent || h.command != (gui ? kReport : kCommand) ||
        h.offset || h.count != h.total || !h.count || h.count > 45 ||
        length != transport::header_bytes + 4 * h.count) {
        return true;
    }
    auto critical = transport::xy_critical();
    transport::Guard guard(critical);
    auto& m = inbox.value;
    if (m.generation == h.key.generation &&
        (!u32(h.sequence - m.sequence) || u32(h.sequence - m.sequence) >= 0x80000000u)) {
        return true;
    }
    m.generation = h.key.generation;
    m.sequence = h.sequence;
    m.count = h.count;
    __builtin_memcpy(m.words, b + transport::header_bytes, 4 * h.count);
    inbox.received = transport::xy_now_ms();
    inbox.full = true;
    return true;
}
bool microphoneWork()
{
    return inbox.full || (inbox.started && u32(transport::xy_now_ms() - inbox.received) < kExpiry);
}
void exchange(bool gui)
{
    auto owner = microphone();
    if (!owner) {
        return;
    }
    const auto& api = owner();
    const u32 now = transport::xy_now_ms();
    Message m{};
    if (inbox.full) {
        auto critical = transport::xy_critical();
        transport::Guard guard(critical);
        if (u32(transport::xy_now_ms() - inbox.received) < 40) {
            m = inbox.value;
        }
        inbox.full = false;
        inbox.started = true;
    }
    // Serialize the detector with the sample ISR. Never call the queue with interrupts masked.
    const auto incoming = gui ? api.report : api.command;
    auto publish = gui ? api.configure : api.publish;
    auto prepare = [&]() {
        if (m.count && incoming) {
            incoming(m, now);
        }
        if (!publish || u32(now - inbox.sent) < 10) {
            return false;
        }
        m = {};
        return publish(m, now);
    };
    if (gui) {
        if (!prepare()) {
            return;
        }
    } else {
        auto critical = transport::xy_critical();
        transport::Guard guard(critical);
        if (!prepare()) {
            return;
        }
    }
    if (!m.sequence || !m.generation || !m.count || m.count > 45) {
        return;
    }
    transport::Packet packet{};
    u8 n = static_cast<u8>(m.count);
    transport::Header h{transport::Kind::Snapshot,
                        transport::Mode::Persistent,
                        {kChannel, 0, m.generation},
                        m.sequence,
                        gui ? kCommand : kReport,
                        n,
                        0,
                        n};
    transport::XYQueue queue;
    if (transport::encode(h, m.words, packet) && transport::xy_send(&queue, packet)) {
        inbox.sent = now;
    }
}
void pollMicrophone()
{
    if (gui_role()) {
        exchange(true);
    }
}
} // namespace opxy::platform::performance
