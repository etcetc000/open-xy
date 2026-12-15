// The host_message glue of the 1.2.1 adapter with stock doubles at their mapped addresses: types
// outside the extension range go to stock's dispatcher unchanged, extension types to the event, the
// reply through stock's link send, and the screen from the display task's buffers. Compiled by
// tests/test_host_message.py.
#define OPXY_HOST_MESSAGES
#include <extension_runtime.cpp>
#include <host_message.cpp>
#include <cstring>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
using namespace opxy;
using namespace opxy::platform;
using namespace opxy::extensions;

namespace {
const u32 kHandler = 0x84140000;
// The display task's state: the buffer it draws into, its two buffers and the pending flag.
alignas(4) unsigned char drawing[4], buffers[8], pending[1];
u16 frame_a[4], frame_b[4];
const u32 kFrameA = 0x8c000000, kFrameB = 0x88000000;

u32 dispatched, dispatched_handler;
const unsigned char* dispatched_frame;
void fake_dispatch(u32 handler, const unsigned char* frame) {
    ++dispatched;
    dispatched_handler = handler;
    dispatched_frame = frame;
}
u32 sent, sent_link;
unsigned char sent_frame[260];
void fake_send(u32 link, const unsigned char* frame) {
    ++sent;
    sent_link = link;
    std::memcpy(sent_frame, frame, 4 + frame[3]);
}

u32 seen;
HostMessage last;
u8 last_payload[255];
const u16* shown;
bool replied, oversized;
const u8 answer[3] = {7, 8, 9};
u8 big[256];
void on_message(const HostMessage& message, const HostServices& services) {
    ++seen;
    last = message;
    std::memcpy(last_payload, message.payload, message.bytes);
    shown = services.screen().pixels;
    const u8 nested[] = {0x21, 0, 0xd0, 0};
    sdk_extensions_host_message(kHandler + 8, nested);
    oversized = services.reply(0xd1, big, host_reply_bytes + 1);
    replied = services.reply(0xd1, answer, 3);
}
const HostServices* kept;
void keep(const HostMessage&, const HostServices& services) { kept = &services; }
const extensions::Hooks hooks = extensions::Hooks().with_host_message(on_message);
const extensions::Hooks keeper = extensions::Hooks().with_host_message(keep);
u32 claim_keys[] = {0}, action_claims[] = {0};
const __UINT64_TYPE__ claim_chords[] = {{}};
const ExtensionRegistry tables = {claim_keys, 0, action_claims, 0, claim_chords};
ExtensionEntry collection[] = {{"hosttest", 0, 0, &hooks}, {"keeper", 0, 0, &keeper}};
void put(unsigned char* to, u32 value) { std::memcpy(to, &value, 4); }
}

namespace opxy { namespace platform {
const ExtensionEntry* extension_collection(u32& count) { count = 2; return collection; }
const ExtensionRegistry& extension_registry() { return tables; }
TrackPattern extension_pattern(u32) { return {0, 0, 0, false}; }
RecordingContext extension_context(bool& playing) { playing = false; return {}; }
i32 extension_position(u32) { return 0; }
u32 extension_scaled_delta(u32, u32 delta) { return delta; }
i32 extension_collision_radius(u32) { return 0; }
bool extension_record_held() { return false; }
u32 extension_write(u32, const RecordedNote*, u32, bool) { return 0; }
void extension_notify(const char*) {}
extensions::Motion extension_motion() { return {}; }
extensions::InputMonitor extension_input_monitor() { return {}; }
bool extension_monitor_input(bool) { return false; }
const CheckpointBackend& extension_checkpoint_backend() {
    static const CheckpointBackend backend = {};
    return backend;
}
Address host_stock_address(Address address) {
    switch (address) {
        case hostmessage::kDispatch: return reinterpret_cast<Address>(fake_dispatch);
        case 0x11a00cbcu: return reinterpret_cast<Address>(fake_send);
        case hostmessage::kDrawing: return reinterpret_cast<Address>(drawing);
        case hostmessage::kBuffers: return reinterpret_cast<Address>(buffers);
        case hostmessage::kBuffers + 4: return reinterpret_cast<Address>(buffers + 4);
        case hostmessage::kPending: return reinterpret_cast<Address>(pending);
        default: break;
    }
    // The display's two buffers, at stock's addresses.
    if (address == kFrameA) return reinterpret_cast<Address>(frame_a);
    if (address == kFrameB) return reinterpret_cast<Address>(frame_b);
    return 0;
}
}}

int main() {
    put(buffers, kFrameA);
    put(buffers + 4, kFrameB);
    put(drawing, kFrameB);
    // A stock type passes to stock's dispatcher, the extensions never see it.
    const unsigned char ping[5] = {0x21, 3, 5, 0, 0};
    sdk_extensions_host_message(kHandler, ping);
    CHECK(dispatched == 1 && dispatched_handler == kHandler && dispatched_frame == ping && seen == 0);
    const unsigned char below[5] = {0x21, 3, 0xcf, 0, 0}, above[5] = {0x21, 3, 0xe0, 0, 0};
    sdk_extensions_host_message(kHandler, below);
    sdk_extensions_host_message(kHandler, above);
    CHECK(dispatched == 3 && seen == 0);
    // An extension type goes to the extensions: payload, a reply through the handler's link, and
    // the screen: the buffer drawn last while nothing is pending.
    const unsigned char request[8] = {0x21, 9, 0xd0, 3, 1, 2, 3, 0};
    sdk_extensions_host_message(kHandler, request);
    CHECK(dispatched == 3 && seen == 1 && last.type == 0xd0 && last.bytes == 3);
    CHECK(last_payload[0] == 1 && last_payload[2] == 3);
    CHECK(shown == frame_b && replied && !oversized && sent == 1 && sent_link == kHandler + 4);
    CHECK(sent_frame[0] == 0 && sent_frame[2] == 0xd1 && sent_frame[3] == 3 && sent_frame[6] == 9);
    // While a frame is pending or drawn, the other buffer is the finished one.
    pending[0] = 1;
    sdk_extensions_host_message(kHandler, request);
    CHECK(shown == frame_a);
    put(drawing, kFrameA);
    sdk_extensions_host_message(kHandler, request);
    CHECK(shown == frame_b && seen == 3);
    // Outside the callback, a reply is refused.
    CHECK(kept && !kept->reply(0xd1, answer, 3) && sent == 3);
    put(drawing, 0);
    CHECK(!hostmessage::screen().pixels);
    put(drawing, kFrameA);
    put(buffers + 4, 0);
    CHECK(!hostmessage::screen().pixels);
    return 0;
}
