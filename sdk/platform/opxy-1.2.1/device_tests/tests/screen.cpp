// The screen request against a fake frame and fake services, as the SDK delivers host messages.
#include "extension.cpp"

#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
using namespace opxy;
using namespace opxy::extensions;

namespace {
// A 480 x 216 frame stored as the OS stores it: columns right to left, 256 pixels each.
u16 pixels[480 * 256];
u16 at(u32 x, u32 y) { return pixels[(479 - x) * 256 + y]; }
Screen frame = {pixels, 480, 216, 256};
Screen fake_screen() { return frame; }
u8 sent[300];
u32 sent_type, sent_bytes, replies;
bool fake_reply(u32 type, const void* payload, u32 bytes) {
    ++replies;
    sent_type = type;
    sent_bytes = bytes;
    for (u32 i = 0; i < bytes; ++i) sent[i] = static_cast<const u8*>(payload)[i];
    return true;
}
const HostServices services = {fake_reply, fake_screen};
u32 word(const u8* b) { return b[0] | b[1] << 8 | b[2] << 16 | static_cast<u32>(b[3]) << 24; }
u32 half(const u8* b) { return b[0] | b[1] << 8; }
bool ask(u32 type, u32 first, u32 bytes = 4) {
    const u8 request[5] = {static_cast<u8>(first), static_cast<u8>(first >> 8), static_cast<u8>(first >> 16),
                           static_cast<u8>(first >> 24), 0};
    const u32 before = replies;
    opxy_dev::hooks.host_message({type, request, bytes}, services);
    return replies != before;
}
}

int main() {
    for (u32 i = 0; i < 480 * 256; ++i) pixels[i] = static_cast<u16>(i * 7 + 3);
    // The first answer: the top row from the left, as many pixels as fit in one message.
    CHECK(ask(opxy_dev::screen_type, 0) && sent_type == opxy_dev::screen_type);
    CHECK(sent_bytes == 8 + 2 * opxy_dev::most_pixels && sent_bytes <= host_reply_bytes);
    CHECK(word(sent) == 0 && half(sent + 4) == 480 && half(sent + 6) == 216);
    for (u32 i = 0; i < opxy_dev::most_pixels; ++i) CHECK(half(sent + 8 + 2 * i) == at(i, 0));
    // Across a row's end, and the last pixels of the screen.
    CHECK(ask(opxy_dev::screen_type, 470));
    CHECK(half(sent + 8 + 2 * 9) == at(479, 0) && half(sent + 8 + 2 * 10) == at(0, 1));
    CHECK(ask(opxy_dev::screen_type, 480 * 216 - 3) && sent_bytes == 8 + 6 && half(sent + 12) == at(479, 215));
    // Past the end: a header and no pixels. Other types and malformed requests get no answer.
    CHECK(ask(opxy_dev::screen_type, 480 * 216) && sent_bytes == 8);
    CHECK(!ask(0xdf, 0) && !ask(opxy_dev::screen_type, 0, 3) && !ask(opxy_dev::screen_type, 0, 5));
    frame.pixels = nullptr;
    CHECK(!ask(opxy_dev::screen_type, 0));
    return 0;
}
