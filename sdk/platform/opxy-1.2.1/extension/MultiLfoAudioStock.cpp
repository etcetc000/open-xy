// OS 1.2.1 boundary of the four LFOs' audio evaluation (MultiLfoAudio.hpp), and
// the C entry points of the hook stubs (multi_lfo_hooks.s).
#include "MultiLfoAudio.hpp"

using namespace opxy;
using namespace opxy::platform;

namespace opxy { namespace platform { namespace multi_lfo { namespace stock_lfo {
namespace {
// The audio role's track words (58 per track, 0xe8 bytes apart); stock's one
// LFO save slot per track follows them (8d518ec4, 8d518d36).
OPXY_STOCK_AT(kTrackWords, 84eab39c);
const u32 kTypes = 0x11b01dd8;  // u32 per track: the audio role's LFO type
const u32 kOn = 0x11b01e18;     // byte per track: stock's LFO on
}
void evaluate_aux(u32* phase, u32 track, i32* params) {
    stock<void(u32*, u32, i32*)>(OPXY_STOCK(8d50f3a4))(phase, track, params);
}
u32 passBits(const Settings& s) { return possiblePasses(s); }
u32 evaluate(Address state, u32 track, Address words, u32 pass) {
    return stock_whole<u32(Address, u32, Address, u32), 0x11a0446e>()(state, track, words, pass);
}
void reset(Address state, u32 track, Address words) {
    stock<void(Address, u32, Address)>(OPXY_STOCK(8d5047fe))(state, track, words);
}
void restore(u32 track) { stock<void(u32, u32)>(OPXY_STOCK(8d518d36))(kTrackWords, track); }
void telemetry(u32 track, u32 index, i32 wave, i32 amount) {
    stock<void(u32, u32, i32, i32)>(OPXY_STOCK(8d4d68b8))(track, index, wave, amount);
}
bool on(u32 track) { return track < 16 && byte(kOn + track) != 0; }
unsigned char& on_flag(u32 track) { return *at<unsigned char>(kOn + track); }
u32& type(u32 track) { return *at<u32>(kTypes + track * 4); }
i32* words(u32 track) { return at<i32>(kTrackWords + track * 0xe8); }
i32& slot_index(u32 track) { return *at<i32>(kTrackWords + 0x3e80 + track * 4); }
i32& slot_original(u32 track) { return *at<i32>(kTrackWords + 0x3ec0 + track * 4); }
}}}}

// C entry points: each stub (multi_lfo_hooks.s) passes the stock call's
// arguments; the voice passes their state (voice + 0x98).
extern "C" {
u32 sdk_multi_lfo_single(Address, u32, Address, u32) __asm__("sdk_multi_lfo_single");
u32 sdk_multi_lfo_single(Address state, u32 track, Address words, u32 pass) {
    return multi_lfo::stock_lfo::evaluate(state, track, words, pass) != 0;
}
void sdk_multi_lfo_voice0(Address, u32, Address) __asm__("sdk_multi_lfo_voice0");
u32 sdk_multi_lfo_voice1(Address, u32, Address) __asm__("sdk_multi_lfo_voice1");
void sdk_multi_lfo_voice_restore(u32, u32) __asm__("sdk_multi_lfo_voice_restore");
u32 sdk_multi_lfo_track2(Address, u32, Address) __asm__("sdk_multi_lfo_track2");
u32 sdk_multi_lfo_track3(Address, u32, Address) __asm__("sdk_multi_lfo_track3");
u32 sdk_multi_lfo_track4(Address, u32, Address) __asm__("sdk_multi_lfo_track4");
void sdk_multi_lfo_restore_before(u32, u32) __asm__("sdk_multi_lfo_restore_before");
void sdk_multi_lfo_restore_after(u32, u32) __asm__("sdk_multi_lfo_restore_after");
void sdk_multi_lfo_reset(Address, u32, Address) __asm__("sdk_multi_lfo_reset");
void sdk_multi_lfo_telemetry(u32, u32, i32, i32) __asm__("sdk_multi_lfo_telemetry");
}
void sdk_multi_lfo_voice0(Address state, u32 track, Address words) { multi_lfo::voice_pass0(state, track, words); }
u32 sdk_multi_lfo_voice1(Address state, u32 track, Address words) { return multi_lfo::voice_pass1(state, track, words); }
// Call replacements of 8d518d36(0x84eab39c, track).
void sdk_multi_lfo_voice_restore(u32, u32 track) { multi_lfo::voice_restore(track); }
u32 sdk_multi_lfo_track2(Address state, u32 track, Address words) { return multi_lfo::track_pass(state, track, words, 2); }
u32 sdk_multi_lfo_track3(Address state, u32 track, Address words) { return multi_lfo::track_pass(state, track, words, 3); }
u32 sdk_multi_lfo_track4(Address state, u32 track, Address words) { return multi_lfo::track_pass(state, track, words, 4); }
void sdk_multi_lfo_restore_before(u32, u32 track) { multi_lfo::track_restore(track, multi_lfo::track_before); }
void sdk_multi_lfo_restore_after(u32, u32 track) { multi_lfo::track_restore(track, multi_lfo::track_after); }
// Call replacement of 8d5047fe(state, track, words).
void sdk_multi_lfo_reset(Address state, u32 track, Address words) { multi_lfo::reset(state, track, words); }
// Call replacement of 8d4d68b8(track, index, wave, amount).
void sdk_multi_lfo_telemetry(u32 track, u32 index, i32 wave, i32 amount) {
    multi_lfo::telemetry(track, index, wave, amount);
}

extern "C" {
i32* sdk_lfo_aux_words(Address, u32, u32*) __asm__("sdk_lfo_aux_words");
void sdk_lfo_aux_restore(Address, u32) __asm__("sdk_lfo_aux_restore");
void sdk_lfo_aux_reset(u32) __asm__("sdk_lfo_aux_reset");
void sdk_lfo_aux_report(u32, u32, i32, i32) __asm__("sdk_lfo_aux_report");
}
#ifdef OPXY_MULTI_LFO_AUX
namespace {
i32 cv_before[4];
}
#endif
/// Run the copies before stock tests its own on flag, even if the shown slot is muted.
i32* sdk_lfo_aux_words(Address base, u32 track, u32* phase) {
    i32* params = stock<i32*(Address, u32)>(OPXY_STOCK(8d518d94))(base, track);
#ifdef OPXY_MULTI_LFO_AUX
    if (track == 11)
        for (u32 i = 0; i < 4; ++i) cv_before[i] = params[i];
#endif
    multi_lfo::aux_pass(track, phase, params);
    return params;
}
/// Restore the visible slot first, then that track's copies in reverse order.
void sdk_lfo_aux_restore(Address, u32 track) {
#ifdef OPXY_MULTI_LFO_AUX
    if (track == 11) {
        const u32 packed = multi_lfo::held_pack(cv_before, multi_lfo::stock_lfo::words(track));
        stock<u32(u32, u32)>(OPXY_STOCK(8d4d666a))(25, packed);
    }
#endif
    multi_lfo::aux_restore(track);
}
/// Reset the three background phases alongside stock's Aux reset.
void sdk_lfo_aux_reset(u32 track) { multi_lfo::aux_reset(track); }
/// Keep animation on the shown slot and preserve the shared controller's telemetry.
void sdk_lfo_aux_report(u32 track, u32 index, i32 wave, i32 amount) {
    multi_lfo::telemetry(track, index, wave, amount);
}
