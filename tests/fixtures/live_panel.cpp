#include <LivePanelStock.hpp>
#include <initializer_list>
#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)

using namespace opxy;
using namespace opxy::platform;
namespace {
u32 top = 0x8400dff8, page, aux, step, shift, selected = 2, engine = 37, playing = 1, ticks = 42, generation = 9;
u16 tempo = 1234;
live_input::PanelState state{};
i32 detents;
u32 turns;
bool enabled = true;
const CompanionMachine machines[] = {
    {"other", reinterpret_cast<const char*>(37), nullptr, true},
    {"probe", reinterpret_cast<const char*>(37), nullptr, false},
    {"probe2", reinterpret_cast<const char*>(38), nullptr, false}, {}
};
}
const CompanionMachine* sdk_companion_machines = machines;
const volatile u32 stock_audio_tempo[] = {0x42f00000};
bool (*sdk_panel_turn)(u32, u32, const i32*) = nullptr;
void opxy::platform::extension_notify(const char*) {}
const live_input::Panel* sdkLivePanel() {
    static constexpr live_input::Panel panel{"probe",
        [](const live_input::PanelState& current) { state = current; },
        [](u32 track, u32 index, i32 steps) { ++turns; detents = steps; return track == 2 && index == 1; }};
    return enabled ? &panel : nullptr;
}
Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case 0x840a0534: return reinterpret_cast<Address>(&selected);
    case 0x080238bc: return reinterpret_cast<Address>(&page);
    case 0x0801eae4: return reinterpret_cast<Address>(&aux);
    case 0x860c9b39: return reinterpret_cast<Address>(&playing);
    case 0x860c9b3a: return reinterpret_cast<Address>(&playing) + 1;
    case 0x86bd0080: return reinterpret_cast<Address>(&ticks);
    case 0x840a0538: return reinterpret_cast<Address>(&generation);
    case 0x8d5be3a0: return reinterpret_cast<Address>(+[](u32* time) { time[0] = 27000; });
    case 0x8d584210: return reinterpret_cast<Address>(+[]() -> const volatile u16* { return &tempo; });
    case 0x8c0944b0: return reinterpret_cast<Address>(+[]() -> const u32* { return &top; });
    case 0x8d58781c: return reinterpret_cast<Address>(+[](u32) { return engine; });
    case 0x8d5b7e34: return reinterpret_cast<Address>(+[] { return step; });
    case 0x8d51f184: return reinterpret_cast<Address>(+[] { return shift; });
    case 0x8d5b7d7c: return reinterpret_cast<Address>(+[](u32 button) -> u32 { return button == 13; });
    default: return 0;
    }
}
int main() {
    live_panel::update(false);
    CHECK(state.companion && !state.input && state.held == 8 && !state.notify && state.track == 2);
    CHECK(state.milliseconds == 27 && state.generation == 9 && state.transport.bpm_x10 == 1234);
    CHECK(state.transport.playing && state.transport.ticks96 == 42 && audio_transport().bpm_x10 == 1200);
    i32 event[] = {-1, -2147483647 - 1, 0};
    CHECK(sdk_panel_turn(2, 1, event) && detents == -8);
    event[0] = 1;
    event[1] = 0;
    CHECK(sdk_panel_turn(2, 1, event) && detents == 1);
    CHECK(!sdk_panel_turn(2, 4, event) && !sdk_panel_turn(3, 1, event) && !sdk_panel_turn(2, 1, nullptr));
    engine = 38;
    CHECK(!sdk_panel_turn(2, 1, event));
    engine = 37;
    for (auto* flag : {&page, &shift, &step}) {
        *flag = 1;
        CHECK(!sdk_panel_turn(2, 1, event));
        *flag = 0;
    }
    top = 0x0803fb6c;
    CHECK(!sdk_panel_turn(2, 1, event) && turns == 2);
    selected = 12;
    live_panel::update(true);
    CHECK(!state.companion && state.input && state.notify && state.held == 8);
    aux = 1;
    live_panel::update(false);
    CHECK(!state.input && !state.held);
    enabled = false;
    live_panel::update(true);
    CHECK(!sdk_panel_turn && !state.notify);
    return 0;
}
