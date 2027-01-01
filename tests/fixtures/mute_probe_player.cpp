// A note player for the track-mute tests (tests/test_players.py PlayerTrackMute), in the two
// shapes whose notes stock never gated on a muted track:
// - free running (PROBE_RUNNING): running() keeps stock stepping it with no key held, and its
//   own clock keeps hitting the key it was given, as a physics engine keeps bouncing a ball;
// - held (otherwise): a release keeps the key's record (a latch), so stock keeps stepping it
//   while it holds that record, as an arpeggiator does with its hold on.
// Either plays its first key every 4 steps (a Replace with the tone due now) and ends it 2
// steps later (a Replace with a rest tone, whose release is stock's note-off). A second key
// is a chord of two tones due at once (the key and a fifth up), with an octave two steps
// later if encoder 2 is on. Pressing it again replaces its chord; repeating the first key
// produces an empty plan. Stock ends the second key's chord (release() answers false).
// A change of encoder 1 asks, at the next step whose count is 2 past a multiple of 4, for
// the second key's pitch again (an Add).
#include <opxy/player.hpp>
namespace probemute {
using opxy::u32;
using opxy::u8;
const opxy::u16 kRest = 0xffff;
struct State { u32 steps; opxy::i32 add_seen; u8 key, extra, event, emitted, add_due; };
bool press(State& s, const opxy::player::Controls& c, u32 note, u32, opxy::player::Plan& plan) {
    s.event = 1;
    plan.count = 0;
    if (!s.key) {
        s.key = static_cast<u8>(note);
        plan.count = 1;
        plan.tones[0] = opxy::player::Tone{static_cast<u8>(note), 1, kRest};  // the key's record, silent
    } else if (note != s.key && (!s.extra || note == s.extra)) {
        s.extra = static_cast<u8>(note);
        plan.count = 2;
        plan.tones[0] = opxy::player::Tone{static_cast<u8>(note), 90, 0};
        plan.tones[1] = opxy::player::Tone{static_cast<u8>(note + 7), 90, 0};
        if (c.value[1]) {
            plan.count = 3;
            plan.tones[2] = opxy::player::Tone{static_cast<u8>(note + 12), 90, 2};
        }
    }
    return true;
}
bool release(State& s, u32 note) {
    s.event = 1;
    if (note == s.extra) { s.extra = 0; return false; }  // stock ends its chord
    return true;                                          // the first key plays on
}
// One change per step at most; the drains after a press or a release are not steps.
bool update(State& s, const opxy::player::Controls& c, opxy::player::Update& u) {
    if (c.value[0] != s.add_seen) { s.add_seen = c.value[0]; s.add_due = 1; }
    if (s.event) { s.event = 0; return false; }
    if (s.emitted) { s.emitted = 0; return false; }
    if (!s.key) return false;
    const u32 phase = ++s.steps % 4;
    if (phase == 2 && s.add_due && s.extra) {
        s.add_due = 0;
        u.root = s.extra;
        u.mode = opxy::player::Add;
        u.plan.count = 1;
        u.plan.tones[0] = opxy::player::Tone{s.extra, 99, 0};
        s.emitted = 1;
        return true;
    }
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
