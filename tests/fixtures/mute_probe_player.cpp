// A note player for the track-mute tests (tests/test_players.py PlayerTrackMute), in the two
// shapes whose notes stock never gated on a muted track:
// - free running (PROBE_RUNNING): running() keeps stock stepping it with no key held, and its
//   own clock keeps hitting the key it was given, as a physics engine keeps bouncing a ball;
// - held (otherwise): a release keeps the key's record (a latch), so stock keeps stepping it
//   while it holds that record, as an arpeggiator does with its hold on.
// Either plays the key every 4 steps (a Replace with the tone due now) and ends it 2 steps
// later (a Replace with a rest tone, whose release is stock's note-off).
#include <opxy/player.hpp>
namespace probemute {
using opxy::u32;
using opxy::u8;
const opxy::u16 kRest = 0xffff;
struct State { u32 steps; u8 key, event, emitted; };
bool press(State& s, const opxy::player::Controls&, u32 note, u32, opxy::player::Plan& plan) {
    s.event = 1;
    plan.count = 0;
    if (s.key) return true;
    s.key = static_cast<u8>(note);
    plan.count = 1;
    plan.tones[0] = opxy::player::Tone{static_cast<u8>(note), 1, kRest};  // the key's record, silent
    return true;
}
bool release(State& s, u32) {
    s.event = 1;
    return true;  // kept: the key plays on
}
// One change per step at most; the drains after a press or a release are not steps.
bool update(State& s, const opxy::player::Controls&, opxy::player::Update& u) {
    if (s.event) { s.event = 0; return false; }
    if (s.emitted) { s.emitted = 0; return false; }
    if (!s.key) return false;
    const u32 phase = ++s.steps % 4;
    if (phase != 1 && phase != 3) return false;
    u.root = s.key;
    u.mode = opxy::player::Replace;
    u.plan.count = 1;
    u.plan.tones[0] = phase == 1 ? opxy::player::Tone{s.key, 100, 0} : opxy::player::Tone{s.key, 1, kRest};
    s.emitted = 1;
    return true;
}
#ifdef PROBE_RUNNING
bool running(const State& s) { return s.key != 0; }
#endif
}  // namespace probemute
