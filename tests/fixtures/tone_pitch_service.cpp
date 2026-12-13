// Execute the tone pitch service (tone_pitch.cpp, linked with the tone_pitch service) with
// stock's calls replaced by models, as a player declaring resources.tonePitch compiles it
// (OPXY_PLAYER_TONE_PITCH). The test puts its own stock.hpp first on the include path.
//
// GUI: a press's and an update's plan stored as players.cpp stores them (play_plan and
// update_plan below run player_plans.hpp's player_store, as players.cpp does), each new
// tone's offset kept in its record's spare byte (Replace, Add keeping a tone already there,
// Add re-arming a parked tone); stock's step modelled as Maestro's (8d57d8cc calling
// 8d57d5e8 per record: each tone whose delay is 0 starts through note start, then every
// delay counts down), with the start hook's decision (tone_pitch_hooks.s: only while a
// declaring player's step runs, only a tone whose spare byte is not 0) in front of it: the
// offset's message before that note start and its end after, nothing for any other tone.
//
// Audio: the messages taken by the receiver's no-handler exit, the voice manager's note-on
// recording the offset for that key, and stock's pitch of a voice moved by its key's offset
// at all three calls, every other argument passed through; a note-on without a message
// before it plays its key unmoved. A kit voice's phase (tests/fixtures/machines/probekit23)
// advances by the moved pitch as stock's drum renderer publishes it (its increment's top
// half, which the SDK's drum adapter expands, drum_voice.cpp.in).
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "tone_pitch_under_test.cpp"
#include "tone_voices_under_test.cpp"
#include "engine.cpp"
#include "kit_tone_engine.hpp"  // tests/fixtures/machines/probekittone/engine.cpp
#define require(x) do { if (!(x)) { std::fprintf(stderr, "line %d\n", __LINE__); std::abort(); } } while (0)
using namespace opxy;
using platform::PlayerChord;

namespace {
struct Event { char what; u32 a, b, c; };
std::vector<Event> events;
alignas(8) unsigned char object[0x400];
PlayerChord* records() { return reinterpret_cast<PlayerChord*>(object + platform::kPlayerRecordsAt); }
volatile u32& held() { return *reinterpret_cast<volatile u32*>(object + platform::kPlayerHeldAt); }
// Stock Maestro's release (8d57d744): note-off for each sounded tone of the root's record, which it empties.
void release_root(u32 root) {
    for (u32 i = 0; i < held(); ++i)
        if (records()[i].count && records()[i].root == root) {
            for (u32 j = 0; j < records()[i].count; ++j)
                if (records()[i].tones[j].delay <= 0) events.push_back({'r', records()[i].tones[j].pitch, 0, 0});
            records()[i].count = 0;
        }
}
// The sender (11a00ec0) to stock's note-message channel.
u32 send(u32 channel, u32 kind, const void* payload, u32 bytes, u32 a, u32 b, u32 c) {
    require(channel == 0x841460b4u && kind == 0x9a && bytes == 2 && a == 0 && b == 255 && c == 255);
    const u8* p = static_cast<const u8*>(payload);
    events.push_back({'m', p[0], static_cast<u32>(static_cast<i8>(p[1])), 0});
    return 0;
}
// Note start (8d595738), as the step calls it: the track, pitch and velocity, the flags it passes.
void note_start(u32 controller, u32 track, u32 pitch, u32 a3, u32 a4, u32 velocity, u32 a6, u32 source,
                u32 low, u32 high, u32 flags, const void* event) {
    require(controller == 0x860c6adc && a3 == 0xffffffffu && a4 == 0xffffffffu && a6 == 0 && low == 11 &&
            high == 22 && flags == 0x60 && event == nullptr && source == 0);
    events.push_back({'n', track, pitch, velocity});
}
// Stock's step (8d57d8cc) and Maestro's tone start (8d57d5e8), with the start hook in front of
// note start at 8d57d6c8: P5 is the tone's pitch byte, its spare byte two after it.
void maestro_step(void* self) {
    require(self == object);
    const u32 track = *reinterpret_cast<const u32*>(object + platform::kPlayerTrackAt);
    for (u32 i = 0; i < held(); ++i)
        for (u32 j = 0; j < records()[i].count; ++j) {
            platform::PlayerTone& tone = records()[i].tones[j];
            const bool due = tone.delay == 0;
            --tone.delay;
            if (!due) continue;
            const u8* p5 = &tone.pitch;
            if (sdk_tone_stepping && static_cast<i8>(p5[2])) {
                sdk_tone_due = static_cast<i8>(p5[2]);
                sdk_tone_start(0x860c6adc, track, tone.pitch, 0xffffffffu, 0xffffffffu, tone.velocity, 0, 0, 11, 22, 0x60, nullptr);
            } else {
                note_start(0x860c6adc, track, tone.pitch, 0xffffffffu, 0xffffffffu, tone.velocity, 0, 0, 11, 22, 0x60, nullptr);
            }
        }
}
// The voice manager's note-on (8d51ddc4) and a voice's pitch (8d51a6d2): every argument as stock passed it.
u32 last_note_on[8];
void voice_note_on(void* voices, u32 track, u32 key, u32 packed, u32 kind, u32 manual, u32 fifth, u32 word) {
    const u32 got[8] = {static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(voices)), track, key, packed, kind, manual, fifth, word};
    std::memcpy(last_note_on, got, sizeof got);
}
void* pitch_state; u32 pitch_track, pitch_flag, pitch_shape; i32 pitch_increment, pitch_glide;
void voice_pitch(void* state, u32 track, u32 flag, i32 increment, i32 glide, u32 shape) {
    pitch_state = state; pitch_track = track; pitch_flag = flag; pitch_increment = increment;
    pitch_glide = glide; pitch_shape = shape;
}
// A voice wrapper: its key byte at +0x50, its pitch state at +0x74.
alignas(4) unsigned char wrapper[0x140];  // voice number 0 (its byte 0)
// A voice's pitch for a key (8d51aa70): it computes the increment (here `base`, track 5) and
// hands it to the target setter through one of the three hooked calls.
u32 voice_key_pitch(void* voice, u32 key, u32 flag) {
    require(voice == wrapper && key < 128 && flag < 2);
    sdk_tone_target(wrapper + 0x74, 5, flag, 0x00a3d70a, 0x1234, 7);
    return 0x77;
}
i32 pitched(u32 track, u32 key, i32 increment) {
    wrapper[0x50] = static_cast<unsigned char>(key);
    sdk_tone_target(wrapper + 0x74, track, 1, increment, 0x1234, 7);
    require(pitch_state == wrapper + 0x74 && pitch_track == track && pitch_flag == 1 && pitch_glide == 0x1234 &&
            pitch_shape == 7);
    return pitch_increment;
}
void message(u32 track, i32 offset) {
    const u8 bytes[6] = {0, 0, 0x9a, 2, static_cast<u8>(track), static_cast<u8>(static_cast<i8>(offset))};
    sdk_tone_receive(bytes);
}
void note_on(u32 track, u32 key) {
    sdk_tone_note_on(reinterpret_cast<void*>(0x1000), track, key, 0x7f, 2, 1, 0, 0x55);
    require(last_note_on[0] == 0x1000 && last_note_on[1] == track && last_note_on[2] == key && last_note_on[3] == 0x7f &&
            last_note_on[4] == 2 && last_note_on[5] == 1 && last_note_on[6] == 0 && last_note_on[7] == 0x55);
}
player::Plan plan_of(std::initializer_list<std::pair<u32, i32>> tones, u16 delay = 0) {
    player::Plan plan{};
    for (const auto& t : tones) {
        plan.tones[plan.count] = {static_cast<u8>(t.first), 100, delay};
        plan.offset[plan.count++] = static_cast<i8>(t.second);
    }
    return plan;
}
i8 offset_of(u32 root, u32 pitch) {
    for (u32 i = 0; i < held(); ++i)
        if (records()[i].count && records()[i].root == root)
            for (u32 j = 0; j < records()[i].count; ++j)
                if (records()[i].tones[j].pitch == pitch) return static_cast<i8>(records()[i].tones[j].unused[0]);
    require(false);
    return 0;
}
}

// players.cpp's play_plan and update_plan, as it defines them.
namespace opxy { namespace platform {
void play_plan(void* self, u32 root, const player::Plan& plan) {
    if (!plan.count) return;
    player_store(reinterpret_cast<PlayerChord*>(static_cast<char*>(self) + kPlayerRecordsAt), ::held(), root, plan,
                 false, false, ::release_root);
}
void update_plan(void* self, const player::Update& update) {
    if (update.mode != player::Replace && update.mode != player::Add) return;
    player_store(reinterpret_cast<PlayerChord*>(static_cast<char*>(self) + kPlayerRecordsAt), ::held(), update.root,
                 update.plan, true, update.mode == player::Add, ::release_root);
}
}}

// Stock's note-message channel (841460b4) naming its queue object (84185824) at + 0x3f4f8,
// and the queue: its vtable, and its per-kind bitmap at + 0x38.
alignas(4) unsigned char channel[0x3f500];
alignas(4) unsigned char queue[0x60];
void plain_queue() {
    const u32 pointer = 0x84185824u, vtable = 0x0803f134u;
    std::memcpy(channel + 0x3f4f8, &pointer, 4);
    std::memset(queue, 0, sizeof queue);
    std::memcpy(queue, &vtable, 4);
}
const void* stock_address(u32 address) {
    switch (address) {
    case 0x841460b4: return channel;
    case 0x84185824: return queue;
    case 0x11a00ec0: return reinterpret_cast<const void*>(&send);
    case 0x8d595738: return reinterpret_cast<const void*>(&note_start);
    case 0x8d57d8cc: return reinterpret_cast<const void*>(&maestro_step);
    case 0x8d51ddc4: return reinterpret_cast<const void*>(&voice_note_on);
    case 0x8d51a6d2: return reinterpret_cast<const void*>(&voice_pitch);
    case 0x8d51aa70: return reinterpret_cast<const void*>(&voice_key_pitch);
    }
    require(false);
    return nullptr;
}

static_assert(sizeof(player::Plan) == 4 + 8 * 4 + 8, "Plan.offset follows the tones");
static_assert(offsetof(platform::PlayerTone, unused) == 6, "a tone's spare bytes follow its velocity");

int main() {
    // The scaling: exact octaves, each semitone within a part in 2^28 of 2^(k/12), saturating.
    require(platform::tone_scaled(0x01000000, 12) == 0x02000000 && platform::tone_scaled(0x01000000, -12) == 0x00800000);
    require(platform::tone_scaled(0x01000000, 0) == 0x01000000 && platform::tone_scaled(0x40000000, 24) == 0x7fffffff);
    require(platform::tone_scaled(0, 7) == 0 && platform::tone_scaled(-5, 7) == -5);
    for (i32 k = -48; k <= 48; ++k) {
        const double exact = 0x00a3d70a * std::pow(2.0, k / 12.0);
        require(std::fabs(platform::tone_scaled(0x00a3d70a, k) - exact) <= 1.0 + exact / (1 << 28));
    }
    require(platform::tone_clamped(-100) == -48 && platform::tone_clamped(100) == 48 && platform::tone_clamped(-3) == -3);

    plain_queue();
    // GUI: a press's plan keeps each tone's offset in its record.
    *reinterpret_cast<u32*>(object + platform::kPlayerTrackAt) = 5;
    platform::tone_play(object, 60, plan_of({{60, 7}, {64, -5}, {67, 0}}));
    require(held() == 1 && records()[0].count == 3);
    require(offset_of(60, 60) == 7 && offset_of(60, 64) == -5 && offset_of(60, 67) == 0);
    // An offset past the most is held to it.
    platform::tone_play(object, 50, plan_of({{50, 100}, {51, -100}}));
    require(offset_of(50, 50) == 48 && offset_of(50, 51) == -48);
    // Replace: every tone is new, its offset the plan's.
    player::Update update{};
    update.root = 60; update.mode = player::Replace; update.plan = plan_of({{60, 2}, {72, 12}});
    platform::tone_update(object, update);
    require(offset_of(60, 60) == 2 && offset_of(60, 72) == 12);
    // Add: a pitch already in the chord keeps its offset (and its timing); a new one takes its own.
    update.mode = player::Add; update.plan = plan_of({{60, -9}, {48, -1}}, 3);
    platform::tone_update(object, update);
    require(offset_of(60, 60) == 2 && offset_of(60, 48) == -1);
    // A tone a mute parked never sounded: an Add re-arms it with the plan's offset.
    records()[0].tones[0].delay = platform::kPlayerParked;
    update.plan = plan_of({{60, -9}});
    platform::tone_update(object, update);
    require(offset_of(60, 60) == -9 && records()[0].tones[0].delay == 0);
    // An update of a root not held changes nothing, an invalid plan neither.
    update.root = 61; update.plan = plan_of({{61, 4}});
    platform::tone_update(object, update);
    update.root = 60; update.plan = plan_of({{60, 4}, {200, 4}});
    platform::tone_update(object, update);
    require(offset_of(60, 60) == -9);

    // The step: a tone with an offset starts between its offset's message and its end; any
    // other starts as stock starts it; outside the declaring player's step nothing is read.
    held() = 0;
    events.clear();
    platform::tone_play(object, 40, plan_of({{40, 5}, {43, 0}}));
    platform::tone_play(object, 41, plan_of({{41, -3}}, 1));
    require(sdk_tone_stepping == nullptr);
    platform::tone_step(object);
    require(sdk_tone_stepping == nullptr);
    require(events.size() == 4);
    require(events[0].what == 'm' && events[0].a == 5 && static_cast<i32>(events[0].b) == 5);
    require(events[1].what == 'n' && events[1].a == 5 && events[1].b == 40 && events[1].c == 100);
    require(events[2].what == 'm' && events[2].a == 5 && events[2].b == 0);
    require(events[3].what == 'n' && events[3].b == 43);
    events.clear();
    platform::tone_step(object);  // the queued tone, one step later
    require(events.size() == 3 && events[0].what == 'm' && static_cast<i32>(events[0].b) == -3 &&
            events[1].what == 'n' && events[1].b == 41 && events[2].what == 'm' && events[2].b == 0);
    // A queue that would send the service's kind another way (its bit set), or another queue
    // object: no message, and the tone starts unmoved, as stock starts it.
    for (int how = 0; how < 4; ++how) {
        held() = 0;
        events.clear();
        plain_queue();
        if (how == 0) queue[0x38 + (0x9a >> 3)] |= 1u << (0x9a & 7);
        if (how == 1) queue[0] ^= 1;
        if (how == 2) channel[0x3f4f8] ^= 4;
        if (how == 3) queue[0x38 + (0x98 >> 3)] |= 1u << (0x98 & 7);  // stock's note-on sent another way
        platform::tone_play(object, 40, plan_of({{40, 5}}));
        platform::tone_step(object);
        require(events.size() == 1 && events[0].what == 'n' && events[0].b == 40);
    }
    plain_queue();
    // Stock's step of any other player (not through tone_step) reads no spare byte.
    records()[0].tones[0].delay = 0;
    events.clear();
    maestro_step(object);
    require(events.size() == 1 && events[0].what == 'n' && events[0].b == 40);

    // Audio: an offset reaches the note-on that follows its message, for that track and key alone.
    message(5, 7);
    note_on(5, 60);
    message(5, 0);
    note_on(5, 62);
    const i32 base = 0x00a3d70a;
    require(pitched(5, 60, base) == platform::tone_scaled(base, 7));
    require(pitched(5, 62, base) == base && pitched(4, 60, base) == base);
    // The same voice's pitch computed again for the same key keeps it.
    require(pitched(5, 60, base / 2) == platform::tone_scaled(base / 2, 7));
    // The key's next note-on without a message plays it unmoved.
    note_on(5, 60);
    require(pitched(5, 60, base) == base);
    // Negative offsets, other tracks, and keys or tracks out of range.
    message(2, -12);
    note_on(2, 36);
    require(pitched(2, 36, base) == base / 2);
    message(9, 5);   // no instrument track: ignored
    note_on(9, 36);
    require(pitched(9, 36, base) == base);
    const u8 other[6] = {0, 0, 0x9b, 2, 2, 7};  // another kind, or another size, is not the service's
    sdk_tone_receive(other);
    const u8 longer[7] = {0, 0, 0x9a, 3, 2, 7, 0};
    sdk_tone_receive(longer);
    note_on(2, 37);  // the last accepted message's offset went with note 36's note-on
    require(pitched(2, 37, base) == base);
    // A lost end message moves the next note-on alone.
    message(3, 5);
    note_on(3, 40);
    note_on(3, 41);
    require(pitched(3, 40, base) == platform::tone_scaled(base, 5) && pitched(3, 41, base) == base);

    // Stock's pitch of a voice for a key (8d51aa70), as a voice's start and a legato retune call
    // it: the target setter's hook takes the key being computed, not the key the voice holds,
    // which a retune changes only after (8d51adf2, then 8d51ada4..8d51adae).
    message(5, 7);
    note_on(5, 60);
    wrapper[0x50] = 62;  // the voice still holds 62, unmoved
    require(sdk_tone_pitch(wrapper, 60, 1) == 0x77 && pitch_increment == platform::tone_scaled(base, 7));
    wrapper[0x50] = 60;  // and back to 62 from the moved 60
    require(sdk_tone_pitch(wrapper, 62, 0) == 0x77 && pitch_increment == base);
    // Outside those calls the voice's own key is read; and inside them, for any other voice.
    sdk_tone_target(wrapper + 0x74, 5, 1, base, 0x1234, 7);
    require(pitch_increment == platform::tone_scaled(base, 7));
    alignas(4) static unsigned char other_voice[0x140];
    other_voice[0] = 1;  // another voice number
    other_voice[0x50] = 62;
    platform::audio.voice = wrapper + 0x74;
    platform::audio.key = 60 + 1;
    sdk_tone_target(other_voice + 0x74, 5, 1, base, 0x1234, 7);
    require(pitch_increment == base);
    platform::audio.key = 0;

    // A sounding voice keeps the offset it started with when stock's renderer recomputes its
    // pitch (11a09f1e, the key it holds), whatever later note-ons of that key record: a pad
    // rolled with a rising offset leaves each earlier hit where it was.
    message(5, 7);
    note_on(5, 64);
    wrapper[0x50] = 64;
    require(sdk_tone_pitch(wrapper, 64, 0) == 0x77 && pitch_increment == platform::tone_scaled(base, 7));
    note_on(5, 64);  // the next hit of the key, unmoved
    other_voice[0x50] = 64;
    platform::audio.voice = other_voice + 0x74;
    platform::audio.key = 64 + 1;
    sdk_tone_target(other_voice + 0x74, 5, 1, base, 0x1234, 7);  // the new voice's start
    platform::audio.key = 0;
    require(pitch_increment == base);
    sdk_tone_target(wrapper + 0x74, 5, 1, base, 0x1234, 7);      // the renderer's recompute
    require(pitch_increment == platform::tone_scaled(base, 7));
    sdk_tone_target(other_voice + 0x74, 5, 1, base, 0x1234, 7);
    require(pitch_increment == base);
    // A legato retune moves the voice's entry to its new key and offset.
    require(sdk_tone_pitch(wrapper, 62, 0) == 0x77 && pitch_increment == base);
    wrapper[0x50] = 62;
    sdk_tone_target(wrapper + 0x74, 5, 1, base, 0x1234, 7);
    require(pitch_increment == base);
    // Every one of stock's 27 voices (numbered 0..26 in its byte 0) keeps its own: started on one
    // key at -5, then the key's next note-on records +3, and each recompute still reads -5. A
    // wrapper numbered past the table reads its key's latest offset.
    static unsigned char many[28][0x140];
    message(6, -5);
    note_on(6, 30);
    for (u32 i = 0; i < 28; ++i) {
        many[i][0] = static_cast<unsigned char>(i < 27 ? i : 40);
        many[i][0x50] = 30;
        platform::audio.voice = many[i] + 0x74;
        platform::audio.key = 30 + 1;
        sdk_tone_target(many[i] + 0x74, 6, 1, base, 0x1234, 7);
        platform::audio.key = 0;
        require(pitch_increment == platform::tone_scaled(base, -5));
    }
    message(6, 3);
    note_on(6, 30);
    for (u32 i = 0; i < 28; ++i) {
        sdk_tone_target(many[i] + 0x74, 6, 1, base, 0x1234, 7);
        require(pitch_increment == platform::tone_scaled(base, i < 27 ? -5 : 3));
    }
    // A wrapper reused on another track without a pitch computed at its start (stock's start
    // returns early when the engine factory gives no object) does not take its old entry.
    many[0][0x50] = 30;
    sdk_tone_target(many[0] + 0x74, 7, 1, base, 0x1234, 7);  // track 7: key 30 never moved there
    require(pitch_increment == base);

    // A kit voice: stock's drum renderer publishes the increment's top half (8d51b440), which
    // the drum adapter expands to Pitch (drum_voice.cpp.in); the phase follows the moved pitch.
    const i32 increment = 0x01234567;
    for (i32 k : {-12, -5, 0, 7, 12}) {
        opxy::u32 pitch[block_frames];
        const u32 published = static_cast<u32>(platform::tone_scaled(increment, k)) >> 16;
        for (u32 i = 0; i < block_frames; ++i) pitch[i] = published << 16;
        probekit23::Voice voice{};
        probekit23::Shared shared;
        i32 output[block_frames];
        const i32 parameters[8] = {0, 0, 0x7fffffff, 0, 0, 0, 0, 0};
        probekit23::render(voice, shared, 1, output, parameters, pitch);
        const double expected = block_frames * static_cast<double>(increment) * std::pow(2.0, k / 12.0);
        require(std::fabs(static_cast<double>(voice.phase) - expected) <= block_frames * 65536.0);
    }
    // A kit declaring tonePitch (probekittone) runs at its own rate, ignoring `pitch`, and reads
    // the offset its voice's note took (opxy/tone.hpp): its owner is the stock voice index plus
    // one, which is the wrapper's number.
    for (i32 k = -48; k <= 48; ++k) {
        const double exact = 65536.0 * std::pow(2.0, k / 12.0);
        require(std::fabs(opxy::tone_ratio_q16(k) - exact) <= 1.0 + exact * 1e-5);  // the table's rounding
    }
    require(opxy::tone_ratio_q16(-100) == 4096 && opxy::tone_ratio_q16(100) == 1048576);
    // On the host the header's offset comes from the source a test supplies: the service's here.
    require(opxy::tone_offset(4) == 0);
    opxy::configure_preview_tone_offset([](u32 owner) { return sdk_tone_voice_offset(owner); });
    struct Hit { u32 number, key; i32 offset; bool message; };
    const Hit hits[] = {{3, 50, 7, true}, {4, 52, 0, false}, {5, 53, -12, true}};
    for (const Hit& hit : hits) {
        if (hit.message) message(4, hit.offset);
        note_on(4, hit.key);
        many[hit.number][0x50] = static_cast<unsigned char>(hit.key);
        platform::audio.voice = many[hit.number] + 0x74;  // the voice's start computing its pitch
        platform::audio.key = hit.key + 1;
        sdk_tone_target(many[hit.number] + 0x74, 4, 1, base, 0x1234, 7);
        platform::audio.key = 0;
    }
    for (const Hit& hit : hits) {
        probekittone::Voice voice{};
        probekittone::Shared shared;
        i32 output[block_frames];
        u32 pitch[block_frames] = {};
        const i32 parameters[8] = {0, 0, 0x7fffffff, 0, 0, 0, 0, 0};
        probekittone::render(voice, shared, hit.number + 1, output, parameters, pitch);
        require(sdk_tone_voice_offset(hit.number + 1) == hit.offset);
        require(voice.ratio == opxy::tone_ratio_q16(hit.offset));
        const double expected = block_frames * static_cast<double>(probekittone::kOwnRate) * std::pow(2.0, hit.offset / 12.0);
        require(std::fabs(static_cast<double>(voice.phase) - expected) <= block_frames * 2.0 + expected / 4096);
    }
    // A voice the service never saw start, and owners outside stock's voices, read 0 (ratio 1.0).
    for (u32 owner : {31u, 0u, 33u, 300u}) require(sdk_tone_voice_offset(owner) == 0);
    std::puts("tone pitch service passed");
    return 0;
}
