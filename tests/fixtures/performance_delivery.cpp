#define OPXY_PANEL 1
#define OPXY_ROUTE 1
#define OPXY_MICROPHONE 1
// Redirect only the stock boundary. Exercise the same post-player gates and gain code as firmware.
#include <cassert>
#include <cstdlib>
#include "Stock.hpp"
#include "PerformanceRuntime.hpp"
using namespace opxy;
using namespace opxy::platform;
extern "C" opxy::u32 sdk_voice_ticks() { return 12; }
using Wide = __UINT64_TYPE__;
constexpr u32 kController = 0x860c6adc;
constexpr u32 kInputEnabled = 0x08023c48;
#include "PerformanceGain.inc"
#include "PerformanceStock.inc"

namespace opxy::platform::performance {
static u32 calls, recorded, routedCount, canceled, lastType, selectedPage;
static Gate last;
static bool playerOn;
static u32 playerDown, playerUp;
static u32 sender(void*, u32 type, const u8*, u32, u32, u32, u32) {
    ++calls;
    lastType = type;
    return 17;
}
static void receive(const Frame&, const Gate* g) {
    if (!g) return;
    ++recorded;
    last = *g;
    assert(!terminal.send(*g));
}
static bool replace(const Frame&, const Gate* g, const ::opxy::performance::Output& out) {
    if (!g || g->kind == Kind::Clear || g->track != 2 || g->key > 115) return false;
    ++routedCount;
    auto generated = *g;
    generated.track = 3;
    generated.key += 12;
    return out.send(generated);
}
Route route() { return replace; }
Observe observe() { return receive; }
MicrophoneProvider microphone() { return nullptr; }
void pollMicrophone() {}
static Claim handler(const Input& input) {
    if (input.action == Action::Cancel) ++canceled;
    else selectedPage = input.page;
    return Claim::Focus;
}
Panel panel(u32 i) { return i ? nullptr : handler; }
static void timeValue(Wide* v) { *v = 50; }
static u32 zero() { return 0; }
static u32 hasPlayer(u32) { return playerOn; }
static Wide stamp(u32) { return 0; }
static void down(u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,const void*) { ++playerDown; }
static void up(u32,u32,u32,u32,u32,const void*) { ++playerUp; }

void exercise() {
    project = 43;
    state.generation = 5;
    u8 note[8] = {2,53,85,1,2,3,1,2};
    assert(!hold(2,53,95));
    assert(!dispatch(attack,{queue(),attack,note,8,0,0,0}));
    assert(recorded == 1 && last.source == Source::Generated && last.track == 3 && last.key == 65);
    assert(last.expression == 0x03020155 && last.manual == 1 && last.fifth == 2);
    assert(calls == 1 && routedCount == 1);
    assert(!dispatch(release,{queue(),release,note,3,0,0,0}));
    assert(recorded == 2 && last.kind == Kind::Release && lastType == release);
    assert(dispatch(attack,{queue(),attack,note,7,0,0,0}) == 17);
    assert(calls == 3 && recorded == 2);
    note[0] = 4;
    assert(dispatch(attack,{queue(),attack,note,8,0,0,0}) == 17);
    assert(recorded == 3 && last.source == Source::Unknown && last.key == 53);
    assert(dispatch(release,{queue(),release,note,3,0,0,0}) == 17);
    {
        Guard editorGuard(Scope::Audition);
        Gate g{};
        g.kind = Kind::Attack;
        g.key = 53; g.velocity = 77;
        assert(audition(g) && !audition(g));
        g.kind = Kind::Release;
        assert(audition(g) && !audition(g));
        assert(recorded == 4 && calls == 7);
    }
    {
        Guard inputGuard(Scope::Input);
        state.muted = 4;
        assert(!hold(2,60,92));
        state.muted = 0;
        assert(hold(2,60,92) && !hold(2,60,92));
        assert(hold(2,60,0) && hold(2,64,92));
        assert(last.key == 76 && last.track == 3 && last.kind == Kind::Attack);
        releaseInput(2);
        assert(!count && last.key == 76 && last.kind == Kind::Release);
        playerOn = true;
        assert(hold(2,53,80));
        playerOn = false;
        assert(hold(2,53,0));
        assert(playerDown == 1 && playerUp == 1 && !count);
    }
    const u32 press[] = {7,1}, off[] = {7,0};
    assert(key(press,true) && focused && selectedPage == 3);
    cancel();
    assert(!focused && canceled == 1 && key(off,true) && !key(off,true));
    assert(key(press,true) && key(off,true));
    tick(0, true, false);
    assert(!focused && canceled == 2 && !valid());
    i32 buf[128];
    for (auto& sample : buf) sample = 1000000000;
    gain::Block g{{17,2,3,1,0},22050,false};
    g.apply(buf);
    assert(buf[0] > 499000000 && buf[0] < 501000000 && buf[0] == buf[1] && buf[126] < buf[0]);
    g.elapsed = 44100;
    g.apply(buf);
    for (auto sample : buf) assert(!sample);
}
} // namespace opxy::platform::performance

opxy::platform::Address opxy::platform::host_stock_address(Address address) {
    using namespace opxy::platform::performance;
    static u32 id = 43, generation = 5, idle = 0, page = 2;
    switch(address) {
        case 0x840a0524: return Address(&id);
        case 0x840a0538: return Address(&generation);
        case 0x840a0528: case 0x860c9b24: case 0x841460b4: return Address(&idle);
        case 0x080238bc: return Address(&page);
        case 0x11a00ec0: return Address(&sender);
        case 0x8d586150: return Address(&hasPlayer);
        case 0x8d59357c: return Address(&stamp);
        case 0x8d595738: return Address(&down);
        case 0x8d595420: return Address(&up);
        case 0x8d4d6f14: case 0x8d51f184: return Address(&zero);
        case 0x8d5be3a0: return Address(&timeValue);
        default: std::abort();
    }
}
int main() { opxy::platform::performance::exercise(); }
