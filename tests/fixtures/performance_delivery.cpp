#define OPXY_PANEL 1
#define OPXY_EDITOR 1
#define OPXY_ROUTE 1
#define OPXY_MICROPHONE 1
// Redirect only the stock boundary. Exercise the same post-player gates and gain code as firmware.
#include "PerformanceRuntime.hpp"
#include "Stock.hpp"

#include <cassert>
#include <cstdlib>
using namespace opxy;
using namespace opxy::platform;
extern "C" opxy::u32 sdk_voice_ticks()
{
    return 12;
}
using Wide = __UINT64_TYPE__;
constexpr u32 kController = 0x860c6adc;
OPXY_STOCK_AT(kInputEnabled, 08023c48);
#include "NoteContainer.hpp"
#include "PerformanceCopies.inc"
#include "PerformanceGain.inc"
static u32 replayed;
extern "C" void sdk_extensions_key(const u32* e)
{
    assert(e[0] == 1 && e[1] && e[2] == 17 && e[3] == 81);
    ++replayed;
}
#include "PerformanceStock.inc"

namespace opxy::platform::performance {
static u32 calls, recorded, routedCount, canceled, lastType, selectedPage;
static Gate last;
static bool playerOn;
static u32 playerDown, playerUp;
static u32 sender(void*, u32 type, const u8*, u32, u32, u32, u32)
{
    ++calls;
    lastType = type;
    return 17;
}
static void receive(const Frame&, const Gate* g)
{
    if (!g) {
        return;
    }
    ++recorded;
    last = *g;
    assert(!terminal.send(*g));
}
static bool replace(const Frame&, const Gate* g, const ::opxy::performance::Output& out)
{
    if (!g || g->kind == Kind::Clear || g->track != 2 || g->key > 115) {
        return false;
    }
    ++routedCount;
    auto generated = *g;
    generated.track = 3;
    generated.key += 12;
    return out.send(generated);
}
Route route()
{
    return replace;
}
Observe observe()
{
    return receive;
}
MicrophoneProvider microphone()
{
    return nullptr;
}
void pollMicrophone()
{
}
Editor editor()
{
    return nullptr;
}
static u32 begun, tempoHolds, aborted, savedInputs;
static bool injectTurn;
static Claim handler(const Input& input)
{
    if (injectTurn && input.action == Action::Turn) {
        injectTurn = false;
        const i32 move[] = {1, 0};
        assert(instrumentTurn(1, move));
    }
    if (input.index == 11 && input.action == Action::Key) {
        savedInputs = savedInputs * 10 + (input.pressed ? 1 : 3);
    }
    if (input.index == 1 && input.action == Action::Turn) {
        savedInputs = savedInputs * 10 + 2;
    }
    if (input.action == Action::TransportStop) {
        return Claim::Pass;
    }
    if (input.action == Action::TempoBegin) {
        ++begun;
        return Claim::Consume;
    }
    if (input.action == Action::TempoHold) {
        ++tempoHolds;
        return Claim::Focus;
    }
    if (input.action == Action::TempoCancel) {
        ++aborted;
        return Claim::Pass;
    }
    if (input.action == Action::Cancel) {
        ++canceled;
    } else {
        selectedPage = input.page;
    }
    return Claim::FocusControls;
}
Panel panel(u32 i)
{
    return i ? nullptr : handler;
}
static u32 enabled = 1, elapsed = 50;
static void timeValue(Wide* v)
{
    *v = elapsed;
}
static u32 zero()
{
    return 0;
}
static u32 hasPlayer(u32)
{
    return playerOn;
}
static Wide stamp(u32)
{
    return 0;
}
static void down(u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, const void*)
{
    ++playerDown;
}
static void up(u32, u32, u32, u32, u32, const void*)
{
    ++playerUp;
}

void exercise()
{
    {
        retained::Tile icon{};
        static u16 frame[480 * 256 + 1];
        const u8 source[] = {0x0f, 0x88, 0xf0};
        assert(!icon.copy(479, 217, 2, 3, source, 3));
        assert(!icon.copy(478, 218, 2, 3, source, 3));
        assert(!icon.copy(0, 0, 480, 220, source, 3));
        assert(!icon.copy(0, 0, 2, 3, source, 2));
        assert(!icon.copy(0, 0, ~0u, 2, source, 3));
        assert(icon.copy(478, 217, 2, 3, source, 3));
        assert(!icon.copy(0, 0, 2, 3, source, 3));
        icon.paint(frame);
        assert(frame[217] == 65535 && !frame[218] && frame[219] == 0x8c51);
        assert(frame[473] == 0x8c51 && !frame[474] && frame[475] == 65535);
        assert(!frame[216] && !frame[220] && !frame[476] && !frame[480 * 256]);
        icon.accented = true;
        icon.paint(frame);
        assert(frame[217] == 61799 && !frame[218] && frame[219] == 32963);
        icon.accented = false;
        icon.width = 0;
        assert(icon.copy(0, 0, 2, 3, source, 3));
        icon.paint(frame);
        assert(frame[478 * 256] == 65535 && frame[479 * 256 + 2] == 65535 && !frame[480 * 256]);
    }
    project = 43;
    state.generation = 5;
    u8 note[8] = {2, 53, 85, 1, 2, 3, 1, 2};
    assert(!hold(2, 53, 95));
    assert(!piano(9, 53, 95));
    assert(!availableKey(2, 53));
    assert(!settings(0, nullptr, 157, true));
    assert(!dispatch(attack, {queue(), attack, note, 8, 0, 0, 0}));
    assert(recorded == 1 && last.source == Source::Generated && last.track == 3 && last.key == 65);
    assert(last.expression == 0x03020155 && last.manual == 1 && last.fifth == 2);
    assert(calls == 1 && routedCount == 1);
    assert(!dispatch(release, {queue(), release, note, 3, 0, 0, 0}));
    assert(recorded == 2 && last.kind == Kind::Release && lastType == release);
    assert(dispatch(attack, {queue(), attack, note, 7, 0, 0, 0}) == 17);
    assert(calls == 3 && recorded == 2);
    note[0] = 4;
    assert(dispatch(attack, {queue(), attack, note, 8, 0, 0, 0}) == 17);
    assert(recorded == 3 && last.source == Source::Unknown && last.key == 53);
    assert(dispatch(release, {queue(), release, note, 3, 0, 0, 0}) == 17);
    {
        Guard editorGuard(Scope::Audition);
        Gate g{};
        g.kind = Kind::Attack;
        g.key = 53;
        g.velocity = 77;
        assert(audition(g) && !audition(g));
        g.kind = Kind::Release;
        assert(audition(g) && !audition(g));
        assert(recorded == 4 && calls == 7);
    }
    {
        Guard inputGuard(Scope::Input);
        state.muted = 4;
        assert(!hold(2, 60, 92));
        state.muted = 0;
        assert(hold(2, 60, 92) && !hold(2, 60, 92));
        assert(hold(2, 60, 0) && hold(2, 64, 92));
        assert(last.key == 76 && last.track == 3 && last.kind == Kind::Attack);
        assert(!moveKey(2, 64, 64, 90));
        assert(moveKey(2, 64, 62, 90) && last.key == 74 && !state.moveTrack);
        assert(moveKey(2, 62, 64, 90));
        releaseInput(2);
        assert(!count && last.key == 76 && last.kind == Kind::Release);
        playerOn = true;
        assert(hold(2, 53, 80));
        playerOn = false;
        assert(hold(2, 53, 0));
        assert(playerDown == 1 && playerUp == 1 && !count);
    }
    // A spectator must leave both edges with stock. Only an unmodified,
    // short tap of the current track earns a notification after menu return.
    const u32 a[] = {14, 1}, b[] = {14, 0}, other[] = {15, 1};
    tap.input(a, true, true);
    elapsed += 55000;
    tap.input(b, false, true);
    assert(tap.ready && tap.page == 3 && tap.track == 0);
    tap.input(a, true, true);
    elapsed += 150000;
    tap.input(b, true, true);
    assert(!tap.ready);
    tap.input(a, true, true);
    tap.input(other, true, true);
    tap.input(b, true, true);
    assert(!tap.ready);
    tap.input(a, true, false);
    tap.input(b, true, false);
    assert(!tap.ready);
    elapsed = 0xfffff000u;
    tap.input(a, true, true);
    elapsed += 55000;
    tap.input(b, true, true);
    assert(tap.ready && tap.track == 0);
    tap = {};
    const u32 tempoPress[] = {1, 1, 17, 81}, tempoUp[] = {1, 0, 0, 0};
    assert(key(tempoPress, true) && !focused);
    elapsed += 70000;
    assert(!key(tempoUp, true) && !focused);
    assert(begun == 1 && !tempoHolds && aborted == 1 && replayed == 1);
    elapsed = 0xfffff000u;
    assert(key(tempoPress, true) && !focused);
    elapsed += 999999;
    tempo.advance(elapsed);
    assert(!focused);
    ++elapsed;
    tempo.advance(elapsed);
    assert(tempoHolds == 1 && focused && key(tempoUp, true) && !swallowed[1]);
    assert(begun == 2 && aborted == 1 && replayed == 1);
    cancel();
    assert(!focused);
    assert(key(tempoPress, true));
    cancel();
    assert(key(tempoUp, true) && !tempo.owner && !focused);
    assert(begun == 3 && tempoHolds == 1 && aborted == 2 && replayed == 1);
    canceled = 0;
    const u32 press[] = {7, 1}, off[] = {7, 0};
    assert(key(press, true) && focused && selectedPage == 3);
    const i32 move[2] = {100, 3};
    const i32 still[2]{};
    assert(!instrumentTurn(1, still) && !instrumentTurn(1, nullptr) && !instrumentTurn(8, move));
    const u32 click[] = {11, 1}, releaseKey[] = {11, 0}, play[] = {51, 1};
    changing = drawing = true;
    assert(key(click, true) && key(click, true) && instrumentTurn(1, move));
    assert(key(releaseKey, true) && !key(play, true) && deferred.write == 3);
    assert(!savedInputs);
    changing = drawing = false;
    flushInputs();
    assert(savedInputs == 123 && !deferred.pending() && !paired[11]);
    // Inject an encoder event while consuming the last queued event.
    // It must survive to the next tick, even across ring wrap.
    for (unsigned repeat = 0; repeat < 32; repeat++) {
        drawing = true;
        savedInputs = 0;
        assert(instrumentTurn(1, move));
        drawing = false;
        injectTurn = true;
        flushInputs();
        assert(savedInputs == 2 && deferred.pending());
        flushInputs();
        assert(savedInputs == 22 && !deferred.pending());
    }
    assert(instrumentTurn(1, move) && focused);
    assert(!turn(1, 0, move, false) && focused);
    assert(turn(0, 0, move, false) && focused);
    enabled = 0;
    assert(!turn(0, 0, move, false) && !instrumentTurn(1, move));
    enabled = 1;
    cancel();
    assert(!focused && canceled == 1 && key(off, true) && !key(off, true));
    assert(key(press, true) && key(off, true));
    tick(0, true, false);
    assert(!focused && canceled == 2 && !valid());
    i32 buf[128];
    for (auto& sample : buf) {
        sample = 1000000000;
    }
    gain::Block g{{17, 2, 3, 1, 0}, 22050, false};
    g.apply(buf);
    assert(buf[0] > 499000000 && buf[0] < 501000000 && buf[0] == buf[1] && buf[126] < buf[0]);
    g.elapsed = 44100;
    g.apply(buf);
    for (auto sample : buf) {
        assert(!sample);
    }
}
} // namespace opxy::platform::performance

opxy::platform::Address opxy::platform::host_stock_address(Address address)
{
    using namespace opxy::platform::performance;
    static u32 id = 43, generation = 5, idle = 0, page = 2;
    switch (address) {
        case 0x840a0524:
            return Address(&id);
        case 0x840a0538:
            return Address(&generation);
        case 0x840a0534:
        case 0x8400b9d0:
        case 0x840a0528:
        case 0x860c9b24:
        case 0x841460b4:
            return Address(&idle);
        case 0x08023c48:
            return Address(&enabled);
        case 0x080238bc:
            return Address(&page);
        case 0x11a00ec0:
            return Address(&sender);
        case 0x8d586150:
            return Address(&hasPlayer);
        case 0x8d59357c:
            return Address(&stamp);
        case 0x8d595738:
            return Address(&down);
        case 0x8d595420:
            return Address(&up);
        case 0x8d4d6f14:
        case 0x8d51f184:
            return Address(&zero);
        case 0x8d5be3a0:
            return Address(&timeValue);
        default:
            std::abort();
    }
}
extern "C" int sdk_register_screen(const opxy::platform::Record*, const opxy::platform::Screen*)
{
    return 0;
}
extern "C" int sdk_screen_ready(const opxy::platform::Record*, const opxy::platform::Screen*)
{
    return 0;
}
int main()
{
    opxy::platform::performance::exercise();
}
