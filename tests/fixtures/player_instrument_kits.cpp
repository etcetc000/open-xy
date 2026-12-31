// The track instrument (TrackInstrument.cpp, linked with the track_instrument service) over
// the SDK's own drum-kit registry (DrumMachines.cpp, with the callbacks the build generates for
// four fixture kits: tests/fixtures/machines/probekit16, probekit21, probekit23, probekit25),
// compiled as a player declaring resources.trackInstrument compiles its own units. Stock's
// drum predicate (8d5b79f0) is modelled as the drums service's hook leaves it: the engine
// aliased by sdk_drum_alias (drum_hooks.s), then 1 for engine 3 or 4. So Controls.instrument
// reads DrumInstrument on a track of the drum sampler (3), the drum synth (4) and each SDK kit
// (its engine, the address of its id), and OtherInstrument on a synth's and a sample
// engine's, as a player declaring noteSource or tonePitch on any of them sees it.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "Players.hpp"
#include "ScreenOrder.hpp"
#include "DrumMachines.hpp"
#define require(x) do { if (!(x)) { std::fprintf(stderr, "line %d\n", __LINE__); std::abort(); } } while (0)
using namespace opxy;
u32 fake_track = 0;
bool fake_shift = false;
int fake_register = 0;
volatile i32 sdk_track_octaves[8] = {};
extern "C" {
opxy::u8 sdk_drum_possible[256] = {};
opxy::u32 sdk_drum_mark_count = 0;
u32 sdk_instrument_next(platform::ScreenCursor* cursor, u32 selected) __asm__("sdk_instrument_next");
u32 sdk_screen_next(platform::ScreenCursor*, u32) __asm__("sdk_screen_next");
#define KIT(prefix)                                                                                             \
    extern const char prefix##_engine_id[] __asm__(#prefix "_engine_id");                                        \
    int prefix##_record_ready() __asm__(#prefix "_record_ready");                                                \
    void prefix##_drum_defaults(u32, u8*, u8*) __asm__(#prefix "_drum_defaults");                                \
    const char* prefix##_drum_label(u32, u32) __asm__(#prefix "_drum_label");                                    \
    const char* prefix##_drum_model_name(u32) __asm__(#prefix "_drum_model_name");                               \
    u32 prefix##_drum_count(u32) __asm__(#prefix "_drum_count");                                                 \
    void prefix##_drum_scramble_range(u32, u32, u8*, u8*) __asm__(#prefix "_drum_scramble_range");               \
    const char prefix##_engine_id[] = #prefix;                                                                   \
    int prefix##_record_ready() { return 1; }                                                                    \
    void prefix##_drum_defaults(u32, u8*, u8*) {}                                                                \
    const char* prefix##_drum_label(u32, u32) { return ""; }                                                     \
    const char* prefix##_drum_model_name(u32) { return ""; }                                                     \
    u32 prefix##_drum_count(u32) { return 8; }                                                                   \
    void prefix##_drum_scramble_range(u32, u32, u8*, u8*) {}
KIT(probekit16)
KIT(probekit21)
KIT(probekit23)
KIT(probekit25)
u32 probekit25_drum_edit_model(u32, u32, u32, i32, u32) __asm__("probekit25_drum_edit_model");
u32 probekit25_drum_edit_model(u32, u32, u32, i32, u32) { return 0; }
static const platform::PlayerEntry sdk_players_rows[] = {{nullptr}};
const platform::PlayerEntry* sdk_players = sdk_players_rows;
u32 sdk_player_count = 0;
u32 (*sdk_screen_substitute)(u32) __asm__("sdk_screen_substitute") = nullptr;
void (*sdk_player_press)(u32) __asm__("sdk_player_press") = nullptr;
void sdk_player_global_frame() __asm__("sdk_player_global_frame");
void sdk_project_notice_frame() __asm__("sdk_project_notice_frame");
void sdk_machine_tables() __asm__("sdk_machine_tables");
void sdk_machine_tables() {}
u32 sdk_screen_next(platform::ScreenCursor*, u32) { return 7; }
void sdk_player_global_frame() {}
void sdk_project_notice_frame() {}
}
namespace {
// Tracks 0..7: the drum sampler, the drum synth, the four kits, a synth, a sample engine.
u32 engines[8];
u32 engine_of(u32 track) { require(track < 8); return engines[track]; }
u32 drum_predicate(u32 engine) {
    engine = sdk_drum_alias(engine);
    return engine == 3 || engine == 4 ? 1 : 0;
}
i32 values[8] = {};
const i32* parameters(u32) { return values; }
u32 selected_type() { return 6; }
alignas(8) char slot[0x800 + player::state_bytes + sizeof(platform::PlayerInput)];
u32 kind(u32 track) {
    std::memcpy(slot + 4, &track, 4);
    return platform::player_controls(slot).instrument;
}
}
const void* stock_address(u32 address) {
    if (address == 0x8d58781c) return reinterpret_cast<const void*>(&engine_of);
    if (address == 0x8d5b79f0) return reinterpret_cast<const void*>(&drum_predicate);
    if (address == 0x8d5863d8) return reinterpret_cast<const void*>(&parameters);
    require(address == 0x8d57efb8);
    return reinterpret_cast<const void*>(&selected_type);
}
int main() {
    require(sdk_drum_machine_count == 4);
    engines[0] = 3;
    engines[1] = 4;
    for (u32 i = 0; i < 4; ++i) {
        engines[2 + i] = sdk_drum_machines[i].engine();
        require(engines[2 + i] > 4 && sdk_drum_alias(engines[2 + i]) == 4);
    }
    engines[6] = 20;  // a synth
    engines[7] = 50;  // a sample engine
    platform::ScreenCursor first = {0, 0};
    require(sdk_instrument_next(&first, 10) == 7);
    const u32 expected[8] = {player::DrumInstrument, player::DrumInstrument, player::DrumInstrument,
                             player::DrumInstrument, player::DrumInstrument, player::DrumInstrument,
                             player::OtherInstrument, player::OtherInstrument};
    for (u32 t = 0; t < 8; ++t) require(kind(t) == expected[t]);
    std::puts("player instrument kind of fixture kits passed");
    return 0;
}
