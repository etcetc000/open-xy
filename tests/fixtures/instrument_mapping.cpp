// Real synth and GUI adapters at the stock-address boundary. One owner edits a
// local scene. A second edit through the stock path would hit hostTurn.
#include <cstdio>
#include <cstdlib>
#define OPXY_INSTRUMENT_INPUT 1
#define OPXY_INSTRUMENT_MAPPING 1
#include <SynthControls.cpp>
#include <InstrumentPanel.hpp>

opxy::platform::PanelDispatch sdk_instrument_input{};
bool sdk_drum_kit_engine(opxy::u32) { return false; }
void sdk_drum_pad_values(opxy::u32, opxy::i32*) { std::abort(); }
const void* sdk_drumline_get() { return nullptr; }
extern "C" opxy::u32 sdk_project_locks_held_value(opxy::u32, opxy::u32, opxy::u32, opxy::i32*) { std::abort(); }
extern "C" opxy::u32 sdk_project_locks_held_set(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::i32) { std::abort(); }
extern "C" void sdk_project_locks_frame() {}

namespace {
using namespace opxy;
using namespace opxy::platform;
using namespace opxy::track_control;
using Kind = EngineTarget::Kind;
using Encoder = hardware::Encoder;
constexpr auto k1 = Encoder::DarkGray;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
int ready() { return 1; }
int unready() { return 0; }
u32 engine = 40, selected = 2, page, shift, filter = 7, project = 0x90000000, block = 0x91000000;
u32 controller = kInstrumentController, nativeTurns, lastNative, writes;
u8 enabled = 1, scene;
i32 motion[3] = {23, 1, 0};
u32 hostTrack() { return selected; }
u32 hostEngine(u32 t) { CHECK(t == selected); return engine; }
u32 hostBlock(u32 t) { CHECK(t == selected); return block; }
u32 hostShift() { return shift; }
const u32* hostTop() { return &controller; }
u32 none() { return 0; }
u32 keyState(u32) { return 0; }
u32 hostTurn(u32, u32, u32 slot, u32) { lastNative = slot; ++nativeTurns; return 73; }
u32 hostSet(u32, u32, u32, i32) { return ++writes; }
i32 hostRandom(u32, u32) { return 7; }
u32 padCount(u32 model) { CHECK(model < 2); return model ? 3 : 6; }
const char* padName(u32, u32 slot) { return slot == 1 ? "" : "named"; }
u8 padModel{};
const DrumMachine kit{reinterpret_cast<const char*>(44), ready, 2, nullptr, padName, nullptr, padCount};
const SynthShift shifted{7, {3, 1, 0, 0, 5, 0, 1, 1}, {2, 0, 35, 101, 2, 60, 0, 0}, nullptr};
InstrumentPanel panel{};
InstrumentLayout shown{};
u32 reports, cancelled, received, turns, blanks, shiftedTurns;
i32 edits[8]{};
bool accept = true;
bool claim(const PanelEvent& e) { return accept && e.target.kind != Kind::Native; }
void receive(core::Span<const PanelEvent> batch) {
    for (const auto& event : batch) {
        ++received;
        if (event.kind != PanelEvent::Kind::Turn) continue;
        ++turns;
        const auto& t = event.target;
        if (t.kind == Kind::Word) {
            CHECK(t.word && t.word.value().index() < 8);
            edits[t.word.value().index()] += event.detents;
        } else if (t.kind == Kind::Shift) {
            CHECK(!t.word && t.field == 4 && t.choices == 5 && t.defaultValue == 2);
            ++shiftedTurns;
        } else {
            CHECK(!t.word && t.kind == Kind::Empty);
            ++blanks;
        }
    }
}
void cancelInput() { ++cancelled; }
void observe(const InstrumentLayout& layout) { ++reports; shown = layout; }
InstrumentInput input{claim, receive, cancelInput, nullptr, observe, core::Optional<Encoder>{k1}};
bool edge(u32 code, bool down) {
    return panel.key(code, down, true, true, input, 0, 100) ||
           panel.key(code, down, false, true, input, 0, 100);
}
void click() { CHECK(edge(10, true) && edge(10, true) && edge(10, false)); }
void turn(u32 index) { CHECK(sdk_synth_turn(kProject, selected, index, 99) == 1); }
u32 visible(u32 i) {
    CHECK(shown.positions[i].visible);
    return shown.positions[i].visible.value().index();
}
}

const opxy::platform::DrumMachine* sdk_drum_machine(opxy::u32 id) { return id == 44 ? &kit : nullptr; }
bool sdk_drum_values(opxy::u32, opxy::u8* model, opxy::u8*) { *model = padModel; return true; }
extern "C" {
static const opxy::platform::SynthControls rows[] = {
    // K1 cycles 0,6,7. K2 goes to an explicit blank. K3 and K4 are shared.
    {reinterpret_cast<const char*>(40), ready, {6, 4, 2, 3, 1, 5, 7, 0}, 0, {3, 0, 0, 0, 4, 0, 17, 7},
     nullptr, false, false, 0, 0x10, 0, {}, nullptr, {}, &shifted},
    {reinterpret_cast<const char*>(41), ready, {4, 5, 6, 7, 0, 1, 2, 3}, 0, {}, nullptr, false, true, 0, 0x41},
    {reinterpret_cast<const char*>(42), unready, {4, 5, 6, 7, 0, 1, 2, 3}, 0, {}, nullptr, false, true},
    {reinterpret_cast<const char*>(43), ready, {0, 1, 2, 3, 4, 5, 6, 7}, 0, {}, nullptr, false, false,
     0, 0, 0, {}, nullptr, {5, 0, 0, 0}},
    {reinterpret_cast<const char*>(44), ready, {4, 5, 6, 7, 0, 1, 2, 3}, 0, {}, nullptr, false, true}};
const opxy::platform::SynthControls* sdk_synth_controls = rows;
opxy::u32 sdk_synth_control_count = sizeof(rows) / sizeof(rows[0]);
}

opxy::platform::Address opxy::platform::host_stock_address(opxy::platform::Address a) {
    switch (a) {
    case 99: return reinterpret_cast<Address>(motion);
    case 0x840a0524: return reinterpret_cast<Address>(&project);
    case 0x90000006: return reinterpret_cast<Address>(&scene);
    case 0x91000028: return reinterpret_cast<Address>(&filter);
    case 0x080238bc: return reinterpret_cast<Address>(&page);
    case 0x08023c48: return reinterpret_cast<Address>(&enabled);
    case 0x8d4d6f14: return reinterpret_cast<Address>(&hostTrack);
    case 0x8d587708: return reinterpret_cast<Address>(&hostBlock);
    case 0x8d58781c: return reinterpret_cast<Address>(&hostEngine);
    case 0x8c0944b0: return reinterpret_cast<Address>(&hostTop);
    case 0x8d51f184: return reinterpret_cast<Address>(&hostShift);
    case 0x8d5b7d7c: return reinterpret_cast<Address>(&keyState);
    case 0x8d5b7e34: return reinterpret_cast<Address>(&none);
    case 0x8d5ad5bc: return reinterpret_cast<Address>(&hostTurn);
    case 0x8d5acf28: return reinterpret_cast<Address>(&hostSet);
    case 0x8c0b5230: return reinterpret_cast<Address>(&hostRandom);
    }
    std::fprintf(stderr, "unexpected stock address %lx\n", static_cast<unsigned long>(a));
    std::abort();
}

int main() {
    sdk_instrument_input.turn = [](u32 t, u32 i, const i32* v, bool physical) {
        return panel.turn(t, i, v, physical, true);
    };
    CHECK(!edge(10, true) && !edge(10, false));
    panel.select(input);
    CHECK(shown.track.number() == 3 && shown.engine == 40 && shown.filter == 7 && !shown.scramble);
    CHECK(shown.registered && shown.hasAlternates && !shown.secondBank && visible(0) == 0);
    CHECK(shown.positions[0].alternate.value().index() == 6 && !shown.positions[1].alternate);
    CHECK(shown.choices[0] == 3 && !shown.choices[4] && shown.choices[6] == 17);
    CHECK(shown.shiftCount == 7 && !shown.shift[1] && shown.shift[3].value().defaultValue == 100);
    CHECK(shown.target(k1, true).choices == 3 && shown.target(Encoder::MidGray, true).kind == Kind::Empty);
    CHECK(shown.target(Encoder::LightGray, true).defaultValue == 35);

    // Two turns with one bank click, all before the same delivery.
    turn(0);
    click();
    CHECK(reports == 2 && shown.secondBank && visible(0) == 6 && !shown.positions[1].visible);
    CHECK(visible(2) == 2 && visible(3) == 3 && shown.target(Encoder::White, true).kind == Kind::Empty);
    motion[1] = -1;
    turn(0);
    turn(1);
    shift = 1;
    turn(4);
    turn(6);
    click();
    shift = 0;
    panel.select(input);
    panel.deliver(true);
    panel.deliver(true);
    CHECK(received == 9 && turns == 5 && shiftedTurns == 1 && blanks == 2);
    CHECK(edits[0] == 1 && edits[6] == -1 && !nativeTurns && !writes);
    for (u32 i = 1; i < 8; ++i) if (i != 6) CHECK(!edits[i]);
    CHECK(shown.secondBank);
    u8 slots[4]{};
    sdk_synth_shown(selected, slots);
    CHECK(slots[0] == 6 && slots[1] == 4 && slots[2] == 2);
    // A native independent cycle can go further than the first alternate.
    tracks[selected].slots[0] = 7;
    panel.select(input);
    CHECK(visible(0) == 7 && shown.positions[0].alternate.value().index() == 6);
    accept = false;
    CHECK(sdk_synth_turn(kProject, selected, 0, 99) == 73 && lastNative == 7 && nativeTurns == 1);
    CHECK(!edge(10, true) && !edge(10, false));
    accept = true;
    // A turn between detents and a chord each suppress the click.
    CHECK(edge(10, true));
    motion[1] = 0;
    turn(0);
    CHECK(edge(10, false) && edge(10, true) && edge(11, true) && edge(11, false) && edge(10, false));
    CHECK(shown.secondBank);
    click();
    panel.deliver(true);
    CHECK(!shown.secondBank && visible(0) == 0 && !edits[7]);

    // Revalidate the pattern, filter, engine and scramble before accepting stale input.
    motion[1] = 1;
    turn(0);
    ++filter;
    panel.deliver(true);
    CHECK(cancelled == 1 && edits[0] == 1);
    panel.select(input);
    CHECK(shown.filter == 8);
    turn(0);
    CHECK(sdk_synth_scramble(kProject, selected, 13, 33) == 1);
    panel.select(input);
    panel.deliver(true);
    CHECK(cancelled == 2 && shown.scramble == 1 && !instrumentScramble(0) && edits[0] == 1);
    CHECK(edge(10, true));
    engine = 41;
    panel.select(input);
    CHECK(edge(10, false) && cancelled == 3 && !shown.secondBank && shown.engine == 41);
    CHECK(!shown.positions[0].primary && shown.target(k1, false).kind == Kind::Empty);
    click();
    CHECK(shown.secondBank && visible(0) == 4 && !shown.positions[2].visible && !shown.shiftCount);
    CHECK(shown.target(k1, true).word.value().index() == 4);
    panel.deliver(true);
    engine = 42;
    panel.select(input);
    CHECK(!shown.registered && !shown.hasAlternates && visible(0) == 0);
    engine = 1;
    panel.select(input);
    click();
    CHECK(!shown.registered && !shown.secondBank && visible(3) == 3 && !shown.choices[0]);
    engine = 43;
    panel.select(input);
    CHECK(shown.target(k1, true).kind == Kind::Native && shown.target(Encoder::White, true).kind == Kind::Word);
    shift = 1;
    CHECK(!panel.turn(selected, 0, motion, true, true));
    shift = 0;
    CHECK(panel.turn(selected, 0, motion, true, true));
    panel.deliver(true);
    CHECK(edits[0] == 2);

    engine = 44;
    panel.select(input);
    CHECK(shown.hasAlternates && !shown.positions[1].primary && shown.nativeShift == 15);
    click();
    CHECK(visible(0) == 4 && !shown.positions[2].visible);
    padModel = 1;
    panel.select(input);
    CHECK(!shown.hasAlternates && !shown.secondBank && visible(0) == 0);
    const auto prior = reports;
    page = 1;
    panel.select(input);
    click();
    CHECK(reports == prior);
    page = 0;
    engine = 40;
    panel.select(input);
    for (u32 i = 0; i < kPanelCapacity - 1; ++i) turn(0);
    click();
    panel.select(input);
    panel.deliver(true);
    CHECK(!shown.secondBank && edits[0] == 2);
    CHECK(edge(10, true));
    panel.withdraw();
    CHECK(edge(10, false));
    panel.select(input);
    CHECK(!shown.secondBank);
    std::puts("M1 mapping ok");
    return 0;
}
