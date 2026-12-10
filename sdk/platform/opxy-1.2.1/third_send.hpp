// The third send (third_send.cpp, docs/abi-1.2.1.md#third-send): its effect list, which
// third_send_table.cpp (generated) holds, and the entry points the shared aux controller
// handlers and the send pages reach it through.
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform {
// An effect the third send can run: its effect ID (an absolute symbol for the
// collection's), whether this build has it (null for stock's, always present; a
// kit's unselected effects answer 0), its list label (1..15 printable characters)
// and its eight default controls, Q31.
struct ThirdSendEffect {
    const char* id;
    int (*ready)();
    const char* label;
    i32 defaults[8];
    u32 number() const { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(id)); }
    bool available() const { return !ready || ready() == 1; }
};
// The most effects the list holds (tooling.adapters.THIRD_SEND_LIMIT checks it).
const u32 kThirdSendLimit = 32;
// Aux 5 (stock index 12), and the track word holding each of its effect's eight
// controls (docs/abi-1.2.1.md#third-send). Its shift row is word 36, as on the sends.
const u32 kThirdSendTrack = 12;
const u8 kThirdSendWords[8] = {4, 5, 6, 37, 49, 50, 53, 54};

// What the shared handlers of the aux controller's sites, the send pages and the mixer ask the
// third send (aux_tracks.cpp, aux_menu.cpp, synth_controls.cpp, master_filter_stock.cpp). Null in a build without it; its
// startup fills it in.
struct ThirdSendHooks {
    i32 (*page)();                                  // 8c08f540: the page M1 shows on send, or -1
    u32 (*key)(u32 controller, const u32* event);   // 8c08fd30: always 0, stock goes on
    u32 (*shift_track)(u32 controller, u32 track);  // 8c08f610: 1 when it took Shift + the track key
    bool (*shift_m1)();                             // 8c08f6ec: true when it took Shift + M1
    u32 (*turn)(u32 controller, u32 encoder, u32 event);  // 8c08fa14: 1 when it took the turn
    u32 (*own)();                                   // the effect whose own page M1 shows, or 0
    const char* (*title)(u32 index);                // the stock FX page's caption at a position, or null
    // 8c093888, shared with the master processor: 1 when it took the mixer's turn
    u32 (*mixer_turn)(void* controller, u32 position, const i32* event);
};
// Aux 5 is on send (third_send.cpp), and the mixer's turn (third_send_marks.cpp).
bool third_send_on_send();
u32 third_send_mixer_turn(void* controller, u32 position, const i32* event);
}}

extern "C" {
extern const opxy::platform::ThirdSendHooks* sdk_third_send __asm__("sdk_third_send");
void sdk_third_send_startup() __asm__("sdk_third_send_startup");
extern const opxy::platform::ThirdSendEffect sdk_third_send_effects[] __asm__("sdk_third_send_effects");
extern const opxy::u32 sdk_third_send_effect_count __asm__("sdk_third_send_effect_count");
// From tooling/stock_tables.py and tooling/definitions.py: the relocated effect
// records, their size and count, and the most scratch memory an effect may ask for.
extern const opxy::u32 sdk_third_send_records __asm__("sdk_third_send_records");
extern const opxy::u32 sdk_third_send_record_bytes __asm__("sdk_third_send_record_bytes");
extern const opxy::u32 sdk_third_send_record_count __asm__("sdk_third_send_record_count");
extern const opxy::u32 sdk_third_send_buffer_limit __asm__("sdk_third_send_buffer_limit");
}
