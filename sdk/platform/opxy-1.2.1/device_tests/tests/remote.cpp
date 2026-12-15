// Remote mode against a fake MIDI router, as the SDK delivers host messages.
#include "extension.cpp"

#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
using namespace opxy;
using namespace opxy::extensions;

namespace {
u8 sent[8];
u32 sent_type, sent_bytes, replies;
bool fake_reply(u32 type, const void* payload, u32 bytes) {
    ++replies;
    sent_type = type;
    sent_bytes = bytes;
    for (u32 i = 0; i < bytes && i < sizeof sent; ++i) sent[i] = static_cast<const u8*>(payload)[i];
    return true;
}
Screen no_screen() { return {nullptr, 0, 0, 0}; }
const HostServices services = {fake_reply, no_screen};
bool ask(const u8* request, u32 bytes) {
    const u32 before = replies;
    opxy_dev::hooks.host_message({opxy_dev::remote_type, request, bytes}, services);
    return replies != before;
}
// The router: port records from +4, 0x6c bytes each.
u32 router[(4 + 8 * 0x6c) / 4];
volatile u8* router_pointer;
u32& word(u32 port, u32 offset) { return router[(4 + port * 0x6c + offset) / 4]; }
void add(u32 port, u32 id, u32 flags) { word(port, 0) = 1; word(port, 4) = id; word(port, 0x2c) = flags; }
}

int main() {
    const u8 on[] = {1}, off[] = {0}, bad[] = {2, 0};
    // No router yet: nothing switched.
    opxy_dev::stock.midi = &router_pointer;
    CHECK(ask(on, 1) && sent_type == opxy_dev::remote_type && sent_bytes == 1 && sent[0] == 0);
    router_pointer = reinterpret_cast<volatile u8*>(router);
    add(0, 0x78500000, 0x20);  // DIN
    add(2, 0xa5b00000, 0x20);  // a USB host device
    add(3, 0xb1e00007, 0x20);  // Bluetooth
    add(7, 0xa5bd0000, 0x21);  // the computer
    word(5, 4) = 0xa5bd0000;   // a free record
    // On: bit 3 on the computer's port, every other bit and port unchanged; twice changes nothing more.
    CHECK(ask(on, 1) && sent[0] == 1 && ask(on, 1) && sent[0] == 1);
    CHECK(word(7, 0x2c) == 0x29 && word(2, 0x2c) == 0x20 && word(0, 0x2c) == 0x20 && word(3, 0x2c) == 0x20);
    CHECK(word(5, 0x2c) == 0);
    // Off clears it again.
    CHECK(ask(off, 1) && sent[0] == 1 && word(7, 0x2c) == 0x21);
    // Malformed requests change nothing and get no answer.
    CHECK(!ask(bad, 1) && !ask(on, 0) && !ask(bad, 2) && word(7, 0x2c) == 0x21);
    return 0;
}
