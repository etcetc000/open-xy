/// @file

// Stock OS 1.2.1 USB MIDI command handler: the host_message event, its reply and the screen
// (docs/abi-1.2.1.md, "Host messages and the screen"). The handler's update (8d5774b8) takes each
// te-serial frame off its queue and passes every type it does not switch on itself to the common
// dispatcher (8d5aeb58). The hook replaces that call: a frame with an extension type goes to the
// extensions, every other frame to stock as before.
#include "../../common/extension/ExtensionRuntime.hpp"
#include "../runtime/Stock.hpp"

extern "C" {
/// @brief Deliver an extension type to the extensions and any other type to stock's dispatcher.
/// @param handler Stock's MIDI command handler.
/// @param frame Received frame: route, number, type, length, payload.
void hookHostMessage(opxy::u32 handler,
                     const unsigned char* frame) __asm__("sdk_extensions_host_message");
}

namespace opxy {
namespace platform {
namespace hostmessage {
/// (handler, frame): the common dispatcher.
OPXY_STOCK_AT(kDispatch, 8d5aeb58);
/// Offset of the handler's link, as stock's own replies pass it.
const u32 kLink = 4;
// The display task (8c0b5888) draws each frame into the buffer it names at kDrawing, alternating
// between the two at kBuffer, presents it, then clears kPending; a vsync callback (8c0b5994)
// sets kPending and wakes it.
/// The buffer drawn last or being drawn.
const u32 kDrawing = 0x08035d44;
/// Address of the first frame buffer.
OPXY_STOCK_AT(kBuffer, 84017a60);
/// Address of the second frame buffer.
OPXY_STOCK_AT(kOtherBuffer, 84017a64);
/// Byte: a frame is waiting or being drawn.
OPXY_STOCK_AT(kPending, 8400e6f1);
/// Columns of a frame.
const u32 kWidth = 480;
/// Visible pixels of a column.
const u32 kHeight = 222;
/// Stored pixels of a column.
const u32 kStride = 256;

/// One frame as the link sends it.
struct Frame {
    /// 0: the link fills in its reply route.
    u8 route;
    /// The link counts it.
    u8 number;
    /// Message type.
    u8 type;
    /// Payload length.
    u8 bytes;
    /// Message content.
    u8 payload[extensions::host_reply_bytes];
};
/// The reply being sent.
Frame out;
/// The handler while a host_message callback runs, otherwise 0.
u32 replying;

/// @brief Send one message to the computer whose message is being handled.
/// @param type Message type, up to 0xff.
/// @param payload Message content.
/// @param bytes Payload length, up to host_reply_bytes.
/// @return False outside a callback or for a message the link cannot carry.
bool reply(u32 type, const void* payload, u32 bytes)
{
    if (!replying || type > 0xff || bytes > sizeof out.payload || (bytes && !payload)) {
        return false;
    }
    out.route = 0;
    out.number = 0;
    out.type = static_cast<u8>(type);
    out.bytes = static_cast<u8>(bytes);
    for (u32 i = 0; i < bytes; ++i) {
        out.payload[i] = static_cast<const u8*>(payload)[i];
    }
    // 0x11a00cbc(link, frame), in L1: numbers and routes a frame and sends it on the link.
    stock_whole<void(u32, Frame*), 0x11a00cbcu>()(replying + kLink, &out);
    return true;
}

/// @brief Find the last finished frame. While one is pending, kDrawing may already name the buffer
///     being drawn, so the other one is finished.
/// @return The frame's pixels and layout.
extensions::Screen screen()
{
    const u32 drawing = word(kDrawing);
    u32 shown = drawing;
    if (byte(kPending)) {
        shown = drawing == word(kBuffer) ? word(kOtherBuffer) : word(kBuffer);
    }
    return {at<const u16>(shown), kWidth, kHeight, kStride};
}
} // namespace hostmessage
} // namespace platform
} // namespace opxy

using namespace opxy;
using namespace opxy::platform;

void hookHostMessage(u32 handler, const unsigned char* frame)
{
    const u32 type = frame[2];
    if (type < extensions::host_first_type || type > extensions::host_last_type) {
        stock<void(u32, const unsigned char*)>(hostmessage::kDispatch)(handler, frame);
        return;
    }
    const extensions::HostMessage message = {type, frame + 4, frame[3]};
    static const extensions::HostServices services = {hostmessage::reply, hostmessage::screen};
    hostmessage::replying = handler;
    extensions_host_message(message, services);
    hostmessage::replying = 0;
}
