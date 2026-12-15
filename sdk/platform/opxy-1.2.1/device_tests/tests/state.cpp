// The state request against fake stock state, as the SDK delivers host messages.
#include "extension.cpp"

#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
using namespace opxy;
using namespace opxy::extensions;

namespace {
u8 sent[300];
u32 sent_type, sent_bytes, replies;
bool fake_reply(u32 type, const void* payload, u32 bytes) {
    ++replies;
    sent_type = type;
    sent_bytes = bytes;
    for (u32 i = 0; i < bytes; ++i) sent[i] = static_cast<const u8*>(payload)[i];
    return true;
}
Screen no_screen() { return {nullptr, 0, 0, 0}; }
const HostServices services = {fake_reply, no_screen};
bool ask(const u8* request, u32 bytes) {
    const u32 before = replies;
    opxy_dev::hooks.host_message({opxy_dev::state_type, request, bytes}, services);
    return replies != before && sent_type == opxy_dev::state_type;
}
u32 half(const u8* b) { return b[0] | b[1] << 8; }
u32 word(const u8* b) { return half(b) | half(b + 2) << 16; }
void store(u8* at, u32 value) { for (u32 i = 0; i < 4; ++i) at[i] = static_cast<u8>(value >> (8 * i)); }
bool is(const u8* at, const char* text) {
    u32 n = 0;
    while (text[n]) ++n;
    if (at[0] != n) return false;
    for (u32 i = 0; i < n; ++i) if (at[1 + i] != static_cast<u8>(text[i])) return false;
    return true;
}

u8 selected = 2, shift = 0;
u32 screen = 0, instrument_page = 1, aux_page = 0;
u16 voices = 3 | 24 << 5;
u8 objects[opxy_dev::tracks][opxy_dev::track_values + 32];
const u8* track(u32 t) { return objects[t]; }
u32 valid(u32 id) { return id < 40; }
const char* engine_name(u32 id) { return id == 18 ? "prism" : id == 33 ? "a very long engine name" : ""; }
const char* effect_name(u32 id) { return id == 5 ? "reverb" : "delay"; }
u32 player_type(u32 t) { return t == 0 ? 2 : 0; }
const char* player_name(u32 type) { return type == 2 ? "arpeggio" : ""; }
u32 project_name(char* out, u32 most) {
    const char name[] = "my project";
    u32 n = 0;
    for (; n < most && name[n]; ++n) out[n] = name[n];
    return n;
}
// The OS's 32-bit addresses: from 0x1000, into this arena.
u8 arena[0x2000];
const u8* at(u32 address) { return arena + (address - 0x1000); }
u8* put_at(u32 address) { return arena + (address - 0x1000); }
u8 browser[0x100];
u32 patched = 99;
void patch(u32 t) { patched = t; }

void row(u32 index, const char* name, u32 heap) {
    u8* r = put_at(0x1100 + index * opxy_dev::row_bytes);
    u32 n = 0;
    while (name[n]) ++n;
    store(r + 0x14, n);
    if (heap) {
        store(r + 0x18, 31);
        store(r + 4, heap);
        for (u32 i = 0; i <= n; ++i) put_at(heap)[i] = static_cast<u8>(name[i]);
    } else {
        store(r + 0x18, 15);
        for (u32 i = 0; i <= n; ++i) r[4 + i] = static_cast<u8>(name[i]);
    }
}
}

int main() {
    using opxy_dev::stock;
    u32 project = 1;
    stock.project = &project;
    stock.selected_track = &selected;
    stock.screen = &screen;
    stock.instrument_page = &instrument_page;
    stock.aux_page = &aux_page;
    stock.shift = &shift;
    stock.voices = &voices;
    stock.track = track;
    stock.engine_valid = stock.effect_valid = valid;
    stock.engine_name = engine_name;
    stock.effect_name = effect_name;
    stock.player_type = player_type;
    stock.player_name = player_name;
    stock.project_name = project_name;
    stock.browser = browser;
    stock.at = at;
    stock.patch = patch;

    // The summary.
    const u8 summary[] = {0, 0};
    CHECK(ask(summary, 2) && sent[0] == 0 && sent[1] == 0);
    CHECK(sent[2] == 2 && sent[3] == 0 && sent[4] == 1 && sent[5] == 0 && sent[6] == 0);
    CHECK(sent[7] == 3 && sent[8] == 24 && is(sent + 9, "my project") && sent[20] == 0 && sent_bytes == 9 + 11 + 5);
    // After a context event: playing, and the pattern's token.
    Context playing = {};
    playing.playing = true;
    playing.recording.pattern = 0x84a01234;
    opxy_dev::hooks.context(playing);
    CHECK(ask(summary, 2) && sent[20] == 2 && word(sent + 21) == 0x84a01234);
    playing.playing = false;
    opxy_dev::hooks.context(playing);
    CHECK(ask(summary, 2) && sent[20] == 1);

    // A track: engine, player, the eight values.
    store(objects[0] + opxy_dev::track_engine, 18);
    for (u32 i = 0; i < 8; ++i) store(objects[0] + opxy_dev::track_values + 4 * i, i == 7 ? 0xffffffffu : i * 100);
    const u8 first[] = {1, 0};
    CHECK(ask(first, 2) && sent[0] == 1 && sent[1] == 0 && sent[2] == 0 && sent[3] == 18 && is(sent + 4, "prism"));
    CHECK(sent[10] == 2 && is(sent + 11, "arpeggio"));
    CHECK(word(sent + 20) == 0 && word(sent + 24) == 100 && word(sent + 48) == 0xffffffffu && sent_bytes == 52);
    // A long name is cut to 15 characters; an engine stock does not know has none.
    store(objects[3] + opxy_dev::track_engine, 33);
    const u8 fourth[] = {1, 3};
    CHECK(ask(fourth, 2) && sent[4] == 15 && sent[20] == 0 && sent[21] == 0);
    store(objects[3] + opxy_dev::track_engine, 45);
    CHECK(ask(fourth, 2) && sent[3] == 45 && sent[4] == 0);
    // The sends name their effect.
    store(objects[14] + opxy_dev::track_engine, 5);
    const u8 send[] = {1, 14};
    CHECK(ask(send, 2) && sent[2] == 1 && sent[3] == 5 && is(sent + 4, "reverb"));
    const u8 beyond[] = {1, 16};
    CHECK(!ask(beyond, 2));

    // No list on screen: no rows.
    const u8 list[] = {2, 0, 0};
    CHECK(ask(list, 3) && half(sent + 2) == 0 && half(sent + 4) == 0 && sent_bytes == 8);
    // The list screen before stock has set its catalog: no rows.
    screen = opxy_dev::list_screen;
    CHECK(ask(list, 3) && half(sent + 2) == 0 && sent_bytes == 8);
    screen = 0;
    // A list of six, the fourth highlighted (the scroller counts in steps of 2), one name on the heap.
    const char* names[] = {"chorus", "delay", "dist", "lofi", "phaser", "a long effect name"};
    for (u32 i = 0; i < 6; ++i) row(i, names[i], i == 5 ? 0x1800 : 0);
    store(browser + opxy_dev::browser_catalog, 0x1000);
    store(put_at(0x1000) + 4, 0x1100);
    store(put_at(0x1000) + 8, 0x1100 + 6 * opxy_dev::row_bytes);
    store(browser + opxy_dev::browser_step, 2);
    store(browser + opxy_dev::browser_position, 6);
    screen = opxy_dev::list_screen;
    CHECK(ask(list, 3) && half(sent + 2) == 6 && half(sent + 4) == 3 && half(sent + 6) == 0);
    CHECK(is(sent + 8, "chorus") && is(sent + 15, "delay") && is(sent + 21, "dist") && is(sent + 26, "lofi"));
    CHECK(is(sent + 31, "phaser") && is(sent + 38, "a long effect n") && sent_bytes == 38 + 16);
    // From the fifth.
    const u8 later[] = {2, 4, 0};
    CHECK(ask(later, 3) && half(sent + 6) == 4 && is(sent + 8, "phaser") && sent_bytes == 8 + 7 + 16);
    // A list longer than one answer stops where the next name would not fit.
    store(put_at(0x1000) + 8, 0x1100 + 30 * opxy_dev::row_bytes);
    for (u32 i = 6; i < 30; ++i) row(i, "fifteen letters", 0);
    CHECK(ask(list, 3) && half(sent + 2) == 30 && sent_bytes <= host_reply_bytes && sent_bytes + 16 > host_reply_bytes);

    // The patch: stock's own dump, queued.
    const u8 dump[] = {3, 5};
    // A request can arrive between projects. Never invoke stock's project routines then.
    project = 0;
    CHECK(!ask(summary, 2) && !ask(first, 2) && !ask(dump, 2) && patched == 99);
    project = 1;
    CHECK(ask(dump, 2) && sent[2] == 1 && sent_bytes == 3 && patched == 5);
    const u8 no_dump[] = {3, 16};
    CHECK(!ask(no_dump, 2));

    // Malformed requests get no answer.
    const u8 bad[] = {9, 0, 0};
    CHECK(!ask(bad, 1) && !ask(bad, 2) && !ask(summary, 3) && !ask(list, 2));
    return 0;
}
