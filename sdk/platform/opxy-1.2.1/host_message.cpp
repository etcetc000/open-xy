// Stock OS 1.2.1 USB MIDI command handler: the host_message event, its reply and the screen
// (docs/abi-1.2.1.md, "Host messages"). The handler's update (8d5774b8) takes each te-serial
// frame off its queue and passes every type it does not switch on itself to the common
// command dispatcher (8d5aeb58). The hook replaces that call: a frame with an extension type
// goes to the extensions instead, every other frame to stock as before.
#include "../extension_runtime.hpp"
#include "stock.hpp"

extern "C" {
void sdk_extensions_host_message(opxy::u32 handler, const unsigned char* frame)
    __asm__("sdk_extensions_host_message");
}

namespace opxy { namespace platform {
namespace hostmessage {
const u32 kDispatch = 0x8d5aeb58;   // (handler, frame): the common command dispatcher
const u32 kLink = 4;                // the handler's link, as stock's own replies pass it
// The display task (8c0b5888) draws each frame into the buffer it names at kDrawing, alternating
// between the two at kBuffers, presents it, then clears kPending; a vsync callback (8c0b5994)
// sets kPending and wakes it.
const u32 kDrawing = 0x08035d44, kBuffers = 0x84017a60, kPending = 0x8400e6f1;
const u32 kWidth = 480, kHeight = 216, kStride = 256;

// One frame as the link sends it: route (0: the link's reply route), number, type, length, payload.
struct Frame { u8 route, number, type, bytes, payload[extensions::host_reply_bytes]; };
Frame out;
u32 replying;  // the handler while a host_message callback runs

bool reply(u32 type, const void* payload, u32 bytes) {
    if (!replying || type > 0xff || bytes > sizeof out.payload || (bytes && !payload)) return false;
    out.route = 0;
    out.number = 0;
    out.type = static_cast<u8>(type);
    out.bytes = static_cast<u8>(bytes);
    for (u32 i = 0; i < bytes; ++i) out.payload[i] = static_cast<const u8*>(payload)[i];
    // 0x11a00cbc(link, frame), in L1: numbers and routes a frame and sends it on the link.
    stock_whole<void(u32, Frame*), 0x11a00cbcu>()(replying + kLink, &out);
    return true;
}

// While a frame is pending or being drawn, kDrawing may already name the buffer being drawn,
// so the other one is the last finished frame.
extensions::Screen screen() {
    const u32 drawing = word(kDrawing);
    const u32 a = word(kBuffers), b = word(kBuffers + 4);
    if (!drawing || (drawing != a && drawing != b)) return {};
    const u32 shown = byte(kPending) ? (drawing == a ? b : a) : drawing;
    if (!shown) return {};
    return {at<const u16>(shown), kWidth, kHeight, kStride};
}
}
}}

using namespace opxy;
using namespace opxy::platform;

void sdk_extensions_host_message(u32 handler, const unsigned char* frame) {
    const u32 type = frame[2];
    if (type < extensions::host_first_type || type > extensions::host_last_type) {
        stock<void(u32, const unsigned char*)>(hostmessage::kDispatch)(handler, frame);
        return;
    }
    const extensions::HostMessage message = {type, frame + 4, frame[3]};
    static const extensions::HostServices services = {hostmessage::reply, hostmessage::screen};
    // A nested dispatch is suppressed by the runtime. Keep the outer reply route intact.
    if (hostmessage::replying) return;
    hostmessage::replying = handler;
    extensions_host_message(message, services);
    hostmessage::replying = 0;
}
