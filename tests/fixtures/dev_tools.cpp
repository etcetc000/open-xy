// The dev_tools capability with stock doubles at their mapped addresses: each request's answer through
// stock's link send, malformed ones unanswered, and every other type passed to stock's dispatcher
// unchanged. Compiled by tests/test_dev_tools.py.
#include <DevTools.cpp>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)

namespace {
const u32 kHandler = 0x84140000;
// Memory the requests read, at made-up addresses unless stock fixes them.
const u32 kFrameA = 0x8c000000, kFrameB = 0x88000000, kRouter = 0x84200000, kObjects = 0x84210000;
const u32 kCatalog = 0x84280000, kProjectAt = 0x84300000, kPlayer = 0x84290000, kMethods = 0x84290100;
const u32 kTypeMethod = 0x8d590000;
const u32 kObjectBytes = kTrackValues + 32;
const u32 kCountAt = kTrackBlocks + 2 * kTrackBlockBytes + kPatternCount;
alignas(4) u8 l2[0x20000], router[4 + 8 * 0x6c], objects[16 * kObjectBytes], lists[0x2000];
alignas(4) u8 project[kCountAt + 4], player[0x200], players[64];
alignas(4) u8 router_word[4], buffers[8], pending[4], project_word[4], selected[4], screen_word[4], playing[4];
u16 frame_a[480 * 256], frame_b[480 * 256];
struct Region { u32 begin, bytes; void* host; };
const Region regions[] = {
    {0x08018000, sizeof l2, l2}, {0x840706cc, 4, router_word},
    {0x84017a60, 8, buffers}, {0x8400e6f1, 1, pending}, {0x840a0524, 4, project_word},
    {0x840a0534, 1, selected}, {0x8400b9d0, 4, screen_word}, {0x860c9b39, 2, playing},
    {0x84efc768, 64, players}, {kRouter, sizeof router, router}, {kObjects, sizeof objects, objects},
    {kCatalog, sizeof lists, lists}, {kProjectAt, sizeof project, project}, {kPlayer, sizeof player, player},
    {kFrameA, sizeof frame_a, frame_a}, {kFrameB, sizeof frame_b, frame_b},
};
void store(u8* to, u32 value) { std::memcpy(to, &value, 4); }
u8* l2_at(u32 address) { return l2 + (address - 0x08018000); }

u32 dispatched, dispatched_handler;
const unsigned char* dispatched_frame;
void fake_dispatch(u32 handler, const unsigned char* frame) {
    ++dispatched;
    dispatched_handler = handler;
    dispatched_frame = frame;
}
u32 answers, sent_link, sent_type, sent_bytes;
u8 sent[256];
void fake_send(u32 link, const u8* frame) {
    ++answers;
    sent_link = link;
    sent_type = frame[2];
    sent_bytes = frame[3];
    std::memcpy(sent, frame + 4, sent_bytes);
}

bool shift = false;
u32 fake_shift() { return shift; }
u32 fake_track(u32 track) { return kObjects + track * kObjectBytes; }
u32 fake_valid(u32 id) { return id < 40; }
const char* fake_engine(u32 id) { return id == 18 ? "prism" : id == 33 ? "a very long engine name" : ""; }
const char* fake_effect(u32 id) { return id == 5 ? "reverb" : "delay"; }
u32 fake_stored_type(u32 track) { return track == 1 ? 4 : 0; }
u32 fake_live_type(u32 object) { return object == kPlayer ? 2 : 0; }
const char* fake_player(u32 type) { return type == 2 ? "arpeggio" : type == 4 ? "hold" : ""; }
bool long_name = false;
u32 freed;
void fake_project_name(StockString* to) {
    const char* text = long_name ? "a project name of over fifteen" : "my project";
    to->length = static_cast<u32>(std::strlen(text));
    to->capacity = long_name ? 31 : 15;
    if (long_name) to->address = kCatalog + 0x1c00;
    std::strcpy(long_name ? reinterpret_cast<char*>(lists + 0x1c00) : to->text, text);
}
void fake_free(u32 block) { freed = block; }
u32 fake_pattern(u32 track) { return 0x84a01230 + track; }
u32 patched = 99, selections;
void fake_patch(u32 track) { patched = track; }
void fake_select(u32 track, u32 pattern) {
    ++selections;
    project[kScenes + project[kScene] * kSceneBytes + track] = static_cast<u8>(pattern);
}

u32 half(const u8* b) { return b[0] | b[1] << 8; }
u32 whole(const u8* b) { return half(b) | half(b + 2) << 16; }
bool is(const u8* at, const char* text) {
    return at[0] == std::strlen(text) && !std::memcmp(at + 1, text, at[0]);
}
/// Whether a request is answered, with its own type, on the handler's link.
template <u32 N> bool ask(u32 type, const u8 (&request)[N], u32 bytes = N) {
    u8 frame[N + 5] = {0x21, 9, static_cast<u8>(type), static_cast<u8>(bytes)};
    std::memcpy(frame + 4, request, N);
    const u32 before = answers;
    hookDevToolsMessage(kHandler, frame);
    return answers == before + 1 && sent_type == type && sent_link == kHandler + 4;
}
bool ask_pixels(u32 first) {
    u8 request[4];
    store(request, first);
    return ask(0xd0, request) && whole(sent) == first && half(sent + 4) == 480 && half(sent + 6) == 222;
}
u16 pixel(const u16* frame, u32 x, u32 y) { return frame[(479 - x) * 256 + y]; }
void row(u32 index, const char* name, u32 heap) {
    u8* r = lists + 0x100 + index * kRowBytes;
    store(r + 0x14, static_cast<u32>(std::strlen(name)));
    store(r + 0x18, heap ? 31 : 15);
    if (heap) store(r + 4, kCatalog + heap);
    std::strcpy(reinterpret_cast<char*>(heap ? lists + heap : r + 4), name);
}

int dispatch() {
    // Every type but the four goes to stock unchanged.
    for (u32 type : {1u, 5u, 0xcfu, 0xd4u, 0xdfu, 0xffu}) {
        const unsigned char frame[5] = {0x21, 3, static_cast<u8>(type), 0, 0};
        const u32 before = dispatched;
        hookDevToolsMessage(kHandler, frame);
        CHECK(dispatched == before + 1 && dispatched_handler == kHandler && dispatched_frame == frame && !answers);
    }
    dispatched = 0;
    return 0;
}

int screen() {
    for (u32 i = 0; i < 480 * 256; ++i) {
        frame_a[i] = static_cast<u16>(i * 7 + 3);
        frame_b[i] = static_cast<u16>(i * 5 + 1);
    }
    store(buffers, kFrameA);
    store(buffers + 4, kFrameB);
    store(l2_at(0x08035d44), kFrameB);
    // The top row from the left, as many pixels as fit in one message, of the buffer drawn last.
    CHECK(ask_pixels(0) && sent_bytes == 248);
    for (u32 i = 0; i < 120; ++i) CHECK(half(sent + 8 + 2 * i) == pixel(frame_b, i, 0));
    // Across a row's end, and the last pixels.
    CHECK(ask_pixels(470) && half(sent + 8 + 2 * 9) == pixel(frame_b, 479, 0) &&
          half(sent + 8 + 2 * 10) == pixel(frame_b, 0, 1));
    CHECK(ask_pixels(480 * 222 - 3) && sent_bytes == 8 + 6 && half(sent + 12) == pixel(frame_b, 479, 221));
    // Past the end: a header and no pixels.
    CHECK(ask_pixels(480 * 222) && sent_bytes == 8 && ask_pixels(0xffffffff) && sent_bytes == 8);
    // While a frame is pending or drawn, the other buffer is the finished one.
    pending[0] = 1;
    CHECK(ask_pixels(0) && half(sent + 8) == pixel(frame_a, 0, 0));
    store(l2_at(0x08035d44), kFrameA);
    CHECK(ask_pixels(0) && half(sent + 8) == pixel(frame_b, 0, 0));
    const u8 five[5] = {};
    CHECK(!ask(0xd0, five, 3) && !ask(0xd0, five, 5));
    return 0;
}

u32 port(u32 index, u32 offset) { return whole(router + 4 + index * 0x6c + offset); }
void add(u32 index, u32 id, u32 flags) {
    u8* record = router + 4 + index * 0x6c;
    store(record, 1);
    store(record + 4, id);
    store(record + 0x2c, flags);
}
int remote() {
    const u8 on[] = {1}, off[] = {0}, bad[] = {2, 0};
    // No router yet: nothing switched.
    CHECK(ask(0xd1, on) && sent_bytes == 1 && sent[0] == 0);
    store(router_word, kRouter);
    add(0, 0x78500000, 0x20);  // DIN
    add(2, 0xa5b00000, 0x20);  // a USB host device
    add(3, 0xb1e00007, 0x20);  // Bluetooth
    add(7, 0xa5bd0000, 0x21);  // the computer
    store(router + 4 + 5 * 0x6c + 4, 0xa5bd0000);  // a free record
    // On: bit 3 of the computer's port, every other bit and port unchanged; twice changes nothing more.
    CHECK(ask(0xd1, on) && sent[0] == 1 && ask(0xd1, on) && sent[0] == 1);
    CHECK(port(7, 0x2c) == 0x29 && port(2, 0x2c) == 0x20 && port(0, 0x2c) == 0x20 && port(3, 0x2c) == 0x20);
    CHECK(port(5, 0x2c) == 0);
    CHECK(!ask(0xd1, bad, 1) && !ask(0xd1, on, 0) && !ask(0xd1, bad) && port(7, 0x2c) == 0x29);
    CHECK(ask(0xd1, off) && sent[0] == 1 && port(7, 0x2c) == 0x21);
    return 0;
}

int state() {
    // The summary: no project, stopped.
    const u8 summary[] = {0, 0};
    *reinterpret_cast<u16*>(l2_at(0x08037bb6)) = 3 | 24 << 5;
    store(l2_at(0x080238bc), 1);
    store(l2_at(0x0801eae4), 2);
    CHECK(ask(0xd2, summary) && sent[0] == 0 && sent[1] == 0 && sent[2] == 0 && sent[3] == 0);
    CHECK(sent[4] == 1 && sent[5] == 2 && sent[6] == 0 && sent[7] == 3 && sent[8] == 24);
    CHECK(is(sent + 9, "my project") && sent[20] == 1 && whole(sent + 21) == 0 && sent_bytes == 25 && !freed);
    // Track 3 of a project, playing (either byte), Shift held, a name in a block of its own.
    store(project_word, kProjectAt);
    selected[0] = 2;
    playing[1] = 1;
    shift = long_name = true;
    CHECK(ask(0xd2, summary) && sent[2] == 2 && sent[6] == 1 && is(sent + 9, "a project name of over fifteen"));
    CHECK(sent[40] == 2 && whole(sent + 41) == 0x84a01232 && sent_bytes == 45 && freed == kCatalog + 0x1c00);
    // An auxiliary track has no pattern token.
    selected[0] = 14;
    playing[0] = 1;
    playing[1] = 0;
    CHECK(ask(0xd2, summary) && sent[2] == 14 && sent[40] == 2 && whole(sent + 41) == 0);

    // A track: engine, the live player's type, the eight values.
    store(objects + kTrackEngine, 18);
    for (u32 i = 0; i < 8; ++i) store(objects + kTrackValues + 4 * i, i == 7 ? 0xffffffffu : i * 100);
    store(players, kPlayer);
    store(player, kMethods);
    store(player + 0x108, kTypeMethod);
    const u8 first[] = {1, 0}, second[] = {1, 1}, send[] = {1, 14}, beyond[] = {1, 16};
    CHECK(ask(0xd2, first) && sent[0] == 1 && sent[1] == 0 && sent[2] == 0 && sent[3] == 18 && is(sent + 4, "prism"));
    CHECK(sent[10] == 2 && is(sent + 11, "arpeggio"));
    CHECK(whole(sent + 20) == 0 && whole(sent + 24) == 100 && whole(sent + 48) == 0xffffffffu && sent_bytes == 52);
    // A long name is cut to 15 characters, no player built gives the stored type, an unknown engine has no name.
    store(objects + kObjectBytes + kTrackEngine, 33);
    CHECK(ask(0xd2, second) && sent[4] == 15 && sent[20] == 4 && is(sent + 21, "hold"));
    store(objects + kObjectBytes + kTrackEngine, 45);
    CHECK(ask(0xd2, second) && sent[3] == 45 && sent[4] == 0);
    // A loaded mod's number has more than a byte.
    store(objects + kObjectBytes + kTrackEngine, 0x10005);
    CHECK(ask(0xd2, second) && sent[3] == 255);
    // The sends name their effect.
    store(objects + 14 * kObjectBytes + kTrackEngine, 5);
    CHECK(ask(0xd2, send) && sent[2] == 1 && sent[3] == 5 && is(sent + 4, "reverb"));
    CHECK(!ask(0xd2, beyond));

    // No list on screen, then the list screen before stock has set its catalog: no rows.
    const u8 list[] = {2, 0, 0}, later[] = {2, 4, 0};
    CHECK(ask(0xd2, list) && half(sent + 2) == 0 && half(sent + 4) == 0 && sent_bytes == 8);
    store(screen_word, 9);
    CHECK(ask(0xd2, list) && half(sent + 2) == 0 && sent_bytes == 8);
    // Six rows, the fourth highlighted (the scroller counts in steps of 2), one name in a block of its own.
    const char* names[] = {"chorus", "delay", "dist", "lofi", "phaser", "a long effect name"};
    for (u32 i = 0; i < 6; ++i) row(i, names[i], i == 5 ? 0x1800 : 0);
    store(l2_at(0x0801f0fc), kCatalog);
    store(lists + 4, kCatalog + 0x100);
    store(lists + 8, kCatalog + 0x100 + 6 * kRowBytes);
    store(l2_at(0x0801f190), 2);
    store(l2_at(0x0801f194), 6);
    CHECK(ask(0xd2, list) && half(sent + 2) == 6 && half(sent + 4) == 3 && half(sent + 6) == 0);
    CHECK(is(sent + 8, "chorus") && is(sent + 15, "delay") && is(sent + 21, "dist") && is(sent + 26, "lofi"));
    CHECK(is(sent + 31, "phaser") && is(sent + 38, "a long effect n") && sent_bytes == 38 + 16);
    CHECK(ask(0xd2, later) && half(sent + 6) == 4 && is(sent + 8, "phaser") && sent_bytes == 8 + 7 + 16);
    // More than one answer holds: it stops where the next name would not fit.
    store(lists + 8, kCatalog + 0x100 + 30 * kRowBytes);
    for (u32 i = 6; i < 30; ++i) row(i, "fifteen letters", 0);
    CHECK(ask(0xd2, list) && half(sent + 2) == 30 && sent_bytes <= 248 && sent_bytes + 16 > 248);

    // The patch: stock's own dump, queued.
    const u8 dump[] = {3, 5}, no_dump[] = {3, 16}, bad[] = {9, 0, 0};
    CHECK(ask(0xd2, dump) && sent[2] == 1 && sent_bytes == 3 && patched == 5 && !ask(0xd2, no_dump));
    const u8 long_summary[] = {0, 0, 0};
    CHECK(!ask(0xd2, bad, 1) && !ask(0xd2, bad, 2) && !ask(0xd2, bad) && !ask(0xd2, long_summary) && !ask(0xd2, list, 2));
    return 0;
}

int pattern() {
    // Track 3 of scene 2, with three patterns.
    project[kScene] = 1;
    store(project + kCountAt, 3);
    const u8 read[] = {2, 0xff}, third[] = {2, 2}, fourth[] = {2, 3}, bad[] = {16, 0, 0};
    CHECK(ask(0xd3, read) && sent[0] == 2 && sent[1] == 0 && sent[2] == 0 && sent[3] == 3 && !selections);
    CHECK(ask(0xd3, third) && sent[1] == 1 && sent[2] == 2 && sent[3] == 3 && selections == 1);
    // A pattern the track lacks: refused, the selection unchanged.
    CHECK(ask(0xd3, fourth) && sent[1] == 0 && sent[2] == 2 && selections == 1);
    CHECK(!ask(0xd3, bad, 2) && !ask(0xd3, read, 1) && !ask(0xd3, bad));
    // No project: nothing selected.
    store(project_word, 0);
    CHECK(ask(0xd3, third) && sent_bytes == 4 && sent[1] == 0 && sent[3] == 0 && selections == 1);
    return 0;
}
}

namespace opxy { namespace platform {
Address host_stock_address(Address address) {
    switch (address) {
        case 0x8d5aeb58: return reinterpret_cast<Address>(fake_dispatch);
        case 0x11a00cbc: return reinterpret_cast<Address>(fake_send);
        case 0x8d51f184: return reinterpret_cast<Address>(fake_shift);
        case 0x8d587708: return reinterpret_cast<Address>(fake_track);
        case 0x8d50534e: case 0x8d5052fc: return reinterpret_cast<Address>(fake_valid);
        case 0x8d505334: return reinterpret_cast<Address>(fake_engine);
        case 0x8d5052ac: return reinterpret_cast<Address>(fake_effect);
        case 0x8d586298: return reinterpret_cast<Address>(fake_stored_type);
        case kTypeMethod: return reinterpret_cast<Address>(fake_live_type);
        case 0x8d5bddd8: return reinterpret_cast<Address>(fake_player);
        case 0x8d4e19d8: return reinterpret_cast<Address>(fake_project_name);
        case 0x8d4d2910: return reinterpret_cast<Address>(fake_free);
        case 0x8d586014: return reinterpret_cast<Address>(fake_pattern);
        case 0x8d4df5f4: return reinterpret_cast<Address>(fake_patch);
        case 0x8d585c34: return reinterpret_cast<Address>(fake_select);
        default: break;
    }
    for (const Region& r : regions) {
        if (address >= r.begin && address < r.begin + r.bytes) {
            return reinterpret_cast<Address>(static_cast<u8*>(r.host) + (address - r.begin));
        }
    }
    return 0;
}
}}

int main() {
    for (int (*test)() : {dispatch, screen, remote, state, pattern}) {
        if (const int line = test()) {
            std::printf("line %d\n", line);
            return 1;
        }
    }
    return dispatched ? 1 : 0;  // no request above reached stock
}
