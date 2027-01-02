// Track mute for SDK players (Players.hpp player_mute_gate), through the player's generated
// adapter (player_object.cpp.in), the SDK's own chord-record edits and the gate's whole decision
// (PlayerPlans.hpp player_store, player_mute_gate_at), over a model of stock's Maestro step
// and release (OS 1.2.1):
// - step (8d57d8cc, each record through 8d57d5e8): a tone whose delay is 0 starts (note start
//   8d595738), and every tone's delay counts down by one; a record left with no tones goes;
// - release (8d57d744, each record of the root through 8d57d6d0): every tone at or below 0
//   ends (8d595420), and the record is emptied.
// Only stock's getter of the track's scene flags (8d584474) is the fixture's: flags[track].
// The test player (mute_probe_player.cpp) plays its first key every 4 steps. Its second
// key plays a chord. Stock passes the input source in the fourth argument of method 5;
// the player itself does not request noteSource.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include "player_object_probemute.cpp"
#include <PlayerPlans.hpp>
#define require(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::abort(); } } while(0)
using opxy::u32;
using opxy::u8;
using opxy::i32;
using opxy::platform::PlayerChord;
namespace {
const u32 kTrack = 2, kTicks = 64, kKey = 60, kExtra = 64, kFifth = 71;
const u32 kSequenced = 0, kLive = 1;
alignas(8) char slot[0x1100];
u32 flags[8];                       // the current scene's flags per track; 2 is muted
int sounding[128];
u8 ons[kTicks][128], offs[kTicks][128];  // per tick and pitch, the note starts and ends
u32 tick;
opxy::player::Controls controls;
PlayerChord* records() { return reinterpret_cast<PlayerChord*>(slot + opxy::platform::kPlayerRecordsAt); }
volatile u32& held() { return *reinterpret_cast<volatile u32*>(slot + opxy::platform::kPlayerHeldAt); }
void note_on(u32 pitch) { require(pitch < 128 && sounding[pitch] == 0); ++sounding[pitch]; ++ons[tick][pitch]; }
void note_off(u32 pitch) { require(pitch < 128 && sounding[pitch] == 1); --sounding[pitch]; ++offs[tick][pitch]; }
void release_stock(void* object, u32 root) {
    require(object == slot);
    for (u32 i = 0; i < held(); ++i) {
        PlayerChord& r = records()[i];
        if (r.root != root) continue;
        for (u32 j = 0; j < r.count; ++j)
            if (r.tones[j].delay <= 0) note_off(r.tones[j].pitch);
        r.count = 0;
    }
}
void step_stock(void* object) {
    require(object == slot);
    for (u32 i = 0; i < held();) {
        PlayerChord& r = records()[i];
        for (u32 j = 0; j < r.count; ++j) {
            if (r.tones[j].delay == 0) note_on(r.tones[j].pitch);
            r.tones[j].delay = r.tones[j].delay - 1;
        }
        if (r.count) { ++i; continue; }
        for (u32 k = i; k + 1 < held(); ++k) records()[k] = records()[k + 1];
        held() = held() - 1;
    }
}
u32 active_stock(void*) { return held() != 0; }
void reset_stock(void*) { require(false); }
void all_off_stock(void*) { require(false); }
}  // namespace
bool fake_gui = false;
const void* stock_address(u32 address) {
    using namespace opxy::platform;
    if (address == kMaestroActive) return reinterpret_cast<const void*>(&active_stock);
    if (address == kMaestroReset) return reinterpret_cast<const void*>(&reset_stock);
    if (address == kMaestroAllOff) return reinterpret_cast<const void*>(&all_off_stock);
    if (address == kMaestroStep) return reinterpret_cast<const void*>(&step_stock);
    require(address == kMaestroRelease);
    return reinterpret_cast<const void*>(&release_stock);
}
namespace opxy { namespace platform {
void* player_state(void* object) { return static_cast<char*>(object) + 0x800; }
player::Controls player_controls(void*) { return controls; }
void player_keep_state(void*, u32) {}
void play_plan(void* object, u32 root, const player::Plan& plan) {
    if (!plan.count) return;
    player_store(records(), held(), root, plan, false, false, [object](u32 note) { release_stock(object, note); });
}
void update_plan(void* object, const player::Update& u) {
    player_store(records(), held(), u.root, u.plan, true, u.mode == player::Add,
                 [object](u32 note) { release_stock(object, note); });
}
// Players.cpp's gate, with the fixture's flags for stock's getter.
void player_mute_gate(void* object) {
    player_mute_gate_at(object, [](u32 track) { require(track == kTrack); return flags[track]; });
}
}}
extern "C" u32 sdk_life_routing(void*) { return 0; }
extern "C" const char probemute_player_id[] = "";

namespace {
const void* const* vt = probemute_player_vtable;
const auto on = reinterpret_cast<u32(*)(void*, u32, u32, u32, u32)>(const_cast<void*>(vt[5]));
const auto off = reinterpret_cast<void(*)(void*, u32)>(const_cast<void*>(vt[6]));
const auto is_active = reinterpret_cast<u32(*)(void*)>(const_cast<void*>(vt[11]));
const auto step = reinterpret_cast<void(*)(void*)>(const_cast<void*>(vt[13]));

// The track's flags are `scene` from tick `from` to `to`, and `later` from `change` on within
// that; the first key is pressed at tick 0 and released at 2; the second (if `extra_on` is
// below kTicks) is pressed at extra_on and released at extra_off; encoder 1 moves at add_at.
struct Script {
    u32 from = kTicks, to = kTicks, scene = 2, change = kTicks, later = 0;
    u32 extra_on = kTicks, extra_off = kTicks, add_at = kTicks;
    u32 key_source = kSequenced;
};
struct Run { u8 ons[kTicks][128], offs[kTicks][128]; u32 steps; };
void start_run() {
    std::memset(slot, 0, sizeof slot);
    std::memset(sounding, 0, sizeof sounding);
    std::memset(ons, 0, sizeof ons);
    std::memset(offs, 0, sizeof offs);
    controls = opxy::player::Controls{};
    *reinterpret_cast<u32*>(slot + opxy::platform::kPlayerTrackAt) = kTrack;
    flags[kTrack + 1] = 2;  // another track's mute is not this one's
}
Run run(const Script& s) {
    start_run();
    static Run r;
    for (tick = 0; tick < kTicks; ++tick) {
        flags[kTrack] = tick >= s.from && tick < s.to ? (tick >= s.change ? s.later : s.scene) : 0;
        if (tick == 0) require(on(slot, kKey, 0, s.key_source, 100) == 1);
        if (tick == 2) off(slot, kKey);
        if (tick == s.extra_on) require(on(slot, kExtra, 0, kSequenced, 90) == 1);
        if (tick == s.extra_off) off(slot, kExtra);
        if (tick == s.add_at) controls.value[0] = 1;
        if (is_active(slot)) step(slot);
    }
    std::memcpy(r.ons, ons, sizeof ons);
    std::memcpy(r.offs, offs, sizeof offs);
    r.steps = reinterpret_cast<probemute::State*>(slot + 0x800)->steps;
    return r;
}
u32 total(const u8 (&a)[kTicks][128], u32 pitch, u32 from = 0, u32 to = kTicks) {
    u32 n = 0;
    for (u32 t = from; t < to; ++t) n += a[t][pitch];
    return n;
}
// The sequenced pulse and the live chord are due on the same steps. A live press with
// an empty plan cannot take over the pulse. A new chord on the same root *does* replace
// its source. Finally reuse the released chord's slot before stock can compact it.
void mixed_sources(bool muted) {
    const u32 octave = kExtra + 12, reused = kExtra + 32;
    start_run();
    controls.value[1] = 1;
    flags[kTrack] = muted ? 2 : 0;
    for (tick = 0; tick < 16; ++tick) {
        if (tick == 0) require(on(slot, kKey, 0, kSequenced, 100) == 1);
        if (tick == 0 || tick == 8) require(on(slot, kExtra, 0, kLive, 90) == 1);
        if (tick == 1) require(on(slot, kKey, 0, kLive, 100) == 1);  // silent duplicate
        if (tick == 4) require(on(slot, kExtra, 0, kSequenced, 90) == 1);
        if (tick == 11) {
            off(slot, kExtra);
            require(on(slot, reused, 0, kSequenced, 90) == 1);
        }
        if (tick == 14) off(slot, reused);
        require(is_active(slot));
        step(slot);
    }
    require(total(ons, kKey) == (muted ? 0u : 4u));
    for (u32 pitch : {kExtra, kFifth, octave}) {
        const u32 delay = pitch == octave ? 2 : 0;
        require(ons[delay][pitch] == 1 && offs[4][pitch] == 1);
        require(ons[4 + delay][pitch] == !muted && offs[8][pitch] == !muted);
        require(ons[8 + delay][pitch] == 1 && offs[11][pitch] == 1);
        require(total(ons, pitch) == (muted ? 2u : 3u));
        const u32 next = reused + (pitch - kExtra);
        require(total(ons, next) == (muted ? 0u : 1u));
        require(ons[11 + delay][next] == !muted && offs[14][next] == !muted);
    }
    for (int count : sounding) require(count == 0);
}
}  // namespace

int main() {
    static Run plain;
    plain = run(Script{});
    // Never muted: the key sounds every 4 steps and ends 2 steps after each start.
    u32 first = 0;
    while (!plain.ons[first][kKey]) ++first;
    require(total(plain.ons, kKey) >= 12);
    for (u32 t = first; t < kTicks; ++t) {
        require(plain.ons[t][kKey] == ((t - first) % 4 == 0 ? 1u : 0u));
        require(plain.offs[t][kKey] == (t >= first + 2 && (t - first - 2) % 4 == 0 ? 1u : 0u));
    }
    // Muted from the tick after a start (the key sounding) until 5 starts later.
    Script mute;
    mute.from = first + 8 + 1;
    mute.to = mute.from + 20;
    static Run muted;
    muted = run(mute);
    for (u32 t = 0; t < kTicks; ++t) {
        // No note starts while muted; outside the mute every start is where it is unmuted, so
        // the player kept its time and resumes on its own grid with the first tone due after.
        require(muted.ons[t][kKey] == (t >= mute.from && t < mute.to ? 0u : plain.ons[t][kKey]));
        // The note sounding when the mute came ends at its own release, as it does unmuted; a
        // dropped note (due 2 ticks before its release) is never ended: note_off requires a
        // sounding pitch.
        const bool dropped = t >= 2 && t - 2 >= mute.from && t - 2 < mute.to;
        require(muted.offs[t][kKey] == (dropped ? 0u : plain.offs[t][kKey]));
    }
    require(muted.offs[mute.from + 1][kKey] == 1);
    require(muted.steps == plain.steps);  // the player ran through the mute
    // Stock's muted is the flag byte at 2 exactly (8d584474 compared with 2): other flags play.
    for (u32 other : {0u, 1u, 3u, 6u, 0x82u}) {
        Script s = mute;
        s.scene = other;
        static Run r;
        r = run(s);
        require(std::memcmp(r.ons, plain.ons, sizeof r.ons) == 0 && std::memcmp(r.offs, plain.offs, sizeof r.offs) == 0);
    }
    // A scene change in the middle of the mute to a scene whose flags for the track are not 2:
    // from that tick on, every start is where it is unmuted.
    {
        Script s = mute;
        s.change = mute.from + 10;
        s.later = 3;
        static Run r;
        r = run(s);
        for (u32 t = 0; t < kTicks; ++t)
            require(r.ons[t][kKey] == (t >= mute.from && t < s.change ? 0u : plain.ons[t][kKey]));
        require(total(r.ons, kKey, s.change, mute.to) > 0);
    }
    // A press on the tick the mute starts: its chord (two tones due at once, its own record)
    // never starts, and its release (stock's, release() answering false) ends nothing.
    {
        Script s = mute;
        s.extra_on = mute.from;
        s.extra_off = mute.from + 3;
        Script open = s;
        open.from = open.to = kTicks;
        static Run heard, r;
        heard = run(open);
        require(heard.ons[s.extra_on][kExtra] == 1 && heard.ons[s.extra_on][kFifth] == 1);
        require(heard.offs[s.extra_off][kExtra] == 1 && heard.offs[s.extra_off][kFifth] == 1);
        r = run(s);
        require(total(r.ons, kExtra) == 0 && total(r.ons, kFifth) == 0);
        require(total(r.offs, kExtra) == 0 && total(r.offs, kFifth) == 0);
        for (u32 t = 0; t < kTicks; ++t) require(r.ons[t][kKey] == muted.ons[t][kKey]);
    }
    // An Add after the unmute asks again for a pitch the mute dropped: it starts at that step,
    // the chord's other dropped tone stays silent, and the release ends only what sounded.
    // Unmuted, the same Add finds the pitch sounding and adds nothing.
    {
        Script s = mute;
        s.extra_on = mute.from + 1;
        s.add_at = mute.to + 1;
        s.extra_off = kTicks - 2;
        Script open = s;
        open.from = open.to = kTicks;
        static Run heard, r;
        heard = run(open);
        require(total(heard.ons, kExtra) == 1 && heard.ons[s.extra_on][kExtra] == 1);
        r = run(s);
        require(total(r.ons, kExtra, 0, s.add_at) == 0 && total(r.ons, kExtra) == 1);
        require(total(r.ons, kFifth) == 0 && total(r.offs, kFifth) == 0);
        u32 at = s.add_at;
        while (!r.ons[at][kExtra]) ++at;
        require(at < s.add_at + 4 && r.offs[s.extra_off][kExtra] == 1);
        for (u32 t = 0; t < kTicks; ++t) require(r.ons[t][kKey] == muted.ons[t][kKey]);
    }
    // Muted for the whole run, from a sequenced press: nothing sounds and nothing ends,
    // and the player still steps.
    {
        Script s;
        s.from = 0;
        s.extra_on = 5;
        s.extra_off = 9;
        static Run r;
        r = run(s);
        for (u32 p = 0; p < 128; ++p) require(total(r.ons, p) == 0 && total(r.offs, p) == 0);
        require(r.steps == plain.steps);
    }
    mixed_sources(false);
    mixed_sources(true);
    // A live root's first Replace sounds. The player consumes its release at tick 2
    // and keeps replacing the record, but those autonomous starts are no longer live.
    {
        Script s;
        s.from = 0;
        s.key_source = kLive;
        static Run r;
        r = run(s);
        require(r.steps == plain.steps);
        require(total(r.ons, kKey) == 1 && r.ons[0][kKey] == 1);
        require(total(r.offs, kKey) == 1 && r.offs[2][kKey] == 1);
        require(sounding[kKey] == 0);
    }
    std::puts("mute passes live chords, drops sequenced and autonomous starts, and keeps time");
}
