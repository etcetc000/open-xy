// Queue a tap one sixteenth ahead on a 240 PPQN sequencer.
#include <opxy/player.hpp>
namespace probelife {
using opxy::u32;
struct State {
    u32 updates, keep, run;
    opxy::i32 shift[3];
    u32 elapsed, attack, release_at, off;
};
bool press(State& s, const opxy::player::Controls&, u32, u32, opxy::player::Plan& plan) {
    s = {};
    s.run = 1;
    plan.count = 0;
    return true;
}
bool release(State& s, u32) { s.release_at = s.elapsed + 60; return true; }
bool running(const State& s) { return s.run != 0; }
void step(State& s) {
    if (!s.run) return;
    if (++s.elapsed == 60) ++s.attack;
    if (s.elapsed == s.release_at) { ++s.off; s.run = 0; }
}
void reset(State& s) { s = {}; }
#if OPXY_PLAYER_PROJECT_STATE
u32 save(const State& s, opxy::u8* out, u32 capacity) {
    if (capacity) out[0] = static_cast<opxy::u8>(s.elapsed);
    return 1;
}
bool load(State& s, const opxy::u8* in, u32 size) {
    if (size != 1) return false;
    s.elapsed = in[0];
    return true;
}
#endif
}
