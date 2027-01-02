// Run the native background service on a clock controlled by this test.
#define main run_lfo_cases
#include "multi_lfo.cpp"
#undef main
#include <Protocol.cpp>

namespace opxy_transport { namespace telemetry {
struct XYQueue {};
u32 now, sent, guards;
bool full;
Packet last;
u32 xy_enter(void*) { return ++guards; }
void xy_leave(void*, u32) { --guards; }
Critical xy_critical() { return {nullptr, xy_enter, xy_leave}; }
u32 xy_now_ms() { return now; }
bool xy_send(void*, const Packet& p) {
    if (guards) __builtin_trap();
    if (full) return false;
    last = p;
    ++sent;
    return true;
}
}}

namespace opxy { namespace platform { namespace telemetry {
namespace wire = opxy_transport::telemetry;
const u32 service_key = 0x4000, effect_key = 0x8000;
struct Snapshot { u32 count, sequence, requested, applied; };
const u32 audio_transport_capacity = 256;
u32 enter();
void leave(u32);
bool onGui;
bool gui_role() { return onGui; }
u32 selected;
u32 word(u32) { return selected; }
wire::Bank* resolve_bank(void*, wire::u16, wire::u8) { return nullptr; }
bool audio_owner(u32, u32) { return false; }
wire::u16 packet_key(u32 engine) { return static_cast<wire::u16>(engine); }
u32 full_key(wire::u16 key) { return key; }
u32 wire_track(u32, u32 track) { return track; }
bool configuration(u32 key, u32& words, u32& mode, bool& reset, u32& prefix) {
    words = 3; mode = prefix = 0; reset = false;
    return key == 9;
}
}}}
#undef OPXY_STOCK_AT
#define OPXY_STOCK_AT(name, address) const u32 name = 0
#define OPXY_MULTI_LFO 1
#include <TelemetryNative.cpp>

int main() {
    namespace service = opxy::platform::telemetry;
    namespace wire = opxy_transport::telemetry;
    service::selected = 15;
    CHECK(ml::set(15, 0, lfo(0, 1, 50, 0)));
    publish();
    const auto render = [](i32 wave) {
        ml::runningCopy = 1;
        ml::telemetry(15, 1, wave, 0x40000000);
        ml::runningCopy = 0;
    };
    for (wire::now = 1; wire::now <= 32; ++wire::now) {
        render(0x20000000);
        service::audio_service();
        CHECK(wire::sent == wire::now / 32);
    }
    CHECK(wire::last.size == 42);
    const auto first = wire::last;
    wire::now = 64;
    service::audio_service();
    CHECK(wire::sent == 1); // No fresh reading.
    wire::now = 96;
    render(0x20000000);
    wire::full = true;
    service::audio_service();
    wire::full = false;
    CHECK(wire::sent == 1 && !wire::guards);
    wire::now = 128;
    render(-0x20000000);
    service::audio_service();
    CHECK(wire::sent == 2);
    const auto& packet = wire::last;
    CHECK(service::receive(packet.bytes, packet.size)); // Wrong processor.
    service::onGui = true;
    CHECK(service::receive(packet.bytes, packet.size - 1));
    ml::tick();
    CHECK(!ml::animationAmount(15, 1, 0));
    CHECK(service::receive(packet.bytes, packet.size));
    CHECK(service::receive(first.bytes, first.size)); // Stale.
    ml::tick();
    CHECK(ml::animationAmount(15, 1, 0) == -0x10000000);
    CHECK(!service::current_inbox().write);
    // An interrupt between tick and draw must not blank any of the three
    // background knob offsets or mix two packets during one draw.
    const auto matches = [](u32 track, const u32* frame) {
        if (ml::displayTrack != track) return false;
        for (u32 c = 0; c < ml::copies; ++c) {
            const i32 wave = static_cast<i32>(frame[c]) >> 19;
            const i32 depth = static_cast<i32>(frame[c] << 13) >> 19;
            if (ml::destinations[c] != (frame[c] & 63u) - 1 ||
                ml::offsets[c] != wave * depth * 16) return false;
        }
        return true;
    };
    const u32 a[] = {0x12340001, 0x80020002, 0x11110003};
    const u32 b[] = {0x56780001, 0, 0x33330003};
    ml::receiveAnimation(15, a);
    ml::tick();
    CHECK(matches(15, a));
    ml::receiveAnimation(15, b);
    CHECK(matches(15, a));
    ml::tick();
    CHECK(matches(15, b));
    ml::testMillis = 0xfffffff0u;
    ml::receiveAnimation(7, a);
    CHECK(matches(15, b));
    ml::tick();
    CHECK(matches(7, a));
    // Fast controller ticks must not expire knob offsets before the next
    // 32 ms packet, even across clock wrap or with dropped packets.
    for (u32 ms = 1; ms < 96; ++ms) {
        ++ml::testMillis;
        for (u32 i = 0; i < 8; ++i) ml::tick();
        CHECK(matches(7, a));
    }
    ++ml::testMillis;
    for (u32 i = 0; i < 8; ++i) ml::tick();
    CHECK(ml::displayTrack == ml::tracks);
    wire::Packet machine = first;
    machine.bytes[8] = 9;
    machine.bytes[9] = 0;
    CHECK(service::receive(machine.bytes, machine.size));
    CHECK(service::current_inbox().write == 1 && !wire::guards);
    // A pending reading for a stopped voice cannot get a fresh timestamp
    // when selecting its track again.
    service::onGui = false;
    render(0x20000000);
    service::selected = 1;
    wire::now += 32;
    service::audio_service();
    service::selected = 15;
    wire::now += 32;
    service::audio_service();
    CHECK(wire::sent == 2);
    render(0x20000000);
    wire::now += 32;
    service::audio_service();
    CHECK(wire::sent == 3);
    return 0;
}
