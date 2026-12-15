// The pattern request against a fake project, as the SDK delivers host messages.
#include "extension.cpp"

#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
using namespace opxy;
using namespace opxy::extensions;

namespace {
u8 sent[16];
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
bool ask(u8 track, u8 pattern) {
    const u8 request[] = {track, pattern};
    const u32 before = replies;
    opxy_dev::hooks.host_message({opxy_dev::pattern_type, request, 2}, services);
    return replies != before && sent_type == opxy_dev::pattern_type && sent_bytes == 4 && sent[0] == track;
}

// The project at address 0x1000: scene 1, track 2 with 3 patterns.
const u32 kProject = 0x1000;
const u32 kCount = opxy_dev::project_tracks + 2 * opxy_dev::project_track_bytes + opxy_dev::track_pattern_count;
u8 arena[kCount + 4];
u32 project = 0;
const u8* at(u32 address) { return arena + (address - kProject); }
u8& scene_pattern(u32 t) {
    return arena[opxy_dev::project_scenes + arena[opxy_dev::project_scene] * opxy_dev::scene_bytes + t];
}
u32 calls = 0;
void select_pattern(u32 t, u32 p) {
    ++calls;
    scene_pattern(t) = static_cast<u8>(p);
}
}

int main() {
    using opxy_dev::stock;
    stock.project = &project;
    stock.at = at;
    stock.select_pattern = select_pattern;

    // No project: refused, nothing selected.
    CHECK(ask(2, 1) && sent[1] == 0 && sent[3] == 0 && calls == 0);
    project = kProject;
    arena[opxy_dev::project_scene] = 1;
    arena[kCount] = 3;
    // A read: the selection and the count, nothing selected.
    CHECK(ask(2, opxy_dev::read_only) && sent[1] == 0 && sent[2] == 0 && sent[3] == 3 && calls == 0);
    // A pattern the track has: stock's setter, then the new selection.
    CHECK(ask(2, 2) && sent[1] == 1 && sent[2] == 2 && sent[3] == 3 && calls == 1);
    // One it does not have: refused, the selection unchanged.
    CHECK(ask(2, 3) && sent[1] == 0 && sent[2] == 2 && calls == 1);
    // A malformed request: no answer.
    const u32 before = replies;
    const u8 bad[] = {16, 0};
    opxy_dev::hooks.host_message({opxy_dev::pattern_type, bad, 2}, services);
    CHECK(replies == before);
    return 0;
}
