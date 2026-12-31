// OS 1.2.1 boundary of the four LFOs' audio evaluation (MultiLfoAudio.hpp), and
// the C entry points of the hook stubs (multi_lfo_hooks.s).
#include "MultiLfoAudio.hpp"

using namespace opxy;
using namespace opxy::platform;

namespace opxy {
namespace platform {
namespace multi_lfo {
namespace stock_lfo {
namespace {
// The audio role's track words (58 per track, 0xe8 bytes apart); stock's one
// LFO save slot per track follows them (8d518ec4, 8d518d36).
/// Base of the audio parameter table for all tracks.
OPXY_STOCK_AT(kTrackWords, 84eab39c);
/// Stock audio oscillator types indexed by track.
const u32 kTypes = 0x11b01dd8; // u32 per track: the audio role's LFO type
/// Stock audio enable flags indexed by track.
const u32 kOn = 0x11b01e18; // byte per track: stock's LFO on
} // namespace
bool lateFilterOn(u32 track)
{
    // Read the same audio-side engine and filter as the stock pass helpers.
    return lateFilter(word(OPXY_STOCK(11b01d48) + 4 * track),
                      word(OPXY_STOCK(84042700) + 4 * track));
}
void evaluateAux(u32* phase, u32 track, i32* params)
{
    stock<void(u32*, u32, i32*)>(OPXY_STOCK(8d50f3a4))(phase, track, params);
}
u32 passBits(u32 type, const i32* controls)
{
    return possiblePasses(type, controls);
}
u32 evaluate(Address state, u32 track, Address words, u32 pass)
{
    return stock_whole<u32(Address, u32, Address, u32), 0x11a0446e>()(state, track, words, pass);
}
void reset(Address state, u32 track, Address words)
{
    stock<void(Address, u32, Address)>(OPXY_STOCK(8d5047fe))(state, track, words);
}
void restore(u32 track)
{
    stock<void(u32, u32)>(OPXY_STOCK(8d518d36))(kTrackWords, track);
}
void telemetry(u32 track, u32 index, i32 wave, i32 amount)
{
    stock<void(u32, u32, i32, i32)>(OPXY_STOCK(8d4d68b8))(track, index, wave, amount);
}
bool on(u32 track)
{
    return track < 16 && byte(kOn + track) != 0;
}
unsigned char& onFlag(u32 track)
{
    return *at<unsigned char>(kOn + track);
}
u32& type(u32 track)
{
    return *at<u32>(kTypes + static_cast<Address>(track) * 4);
}
i32* words(u32 track)
{
    return at<i32>(kTrackWords + static_cast<Address>(track) * 0xe8);
}
i32& slotIndex(u32 track)
{
    return *at<i32>(kTrackWords + 0x3e80 + static_cast<Address>(track) * 4);
}
i32& slotOriginal(u32 track)
{
    return *at<i32>(kTrackWords + 0x3ec0 + static_cast<Address>(track) * 4);
}
} // namespace stock_lfo
} // namespace multi_lfo
} // namespace platform
} // namespace opxy

// C entry points: each stub (multi_lfo_hooks.s) passes the stock call's
// arguments; the voice passes their state (voice + 0x98).
extern "C" {
u32 sdkMultiLfoSingle(Address, u32, Address, u32) __asm__("sdk_multi_lfo_single");
u32 sdkMultiLfoSingle(Address state, u32 track, Address words, u32 pass)
{
    return multi_lfo::stock_lfo::evaluate(state, track, words, pass) != 0;
}
u32 sdkMultiLfoVoice0(Address, u32, Address) __asm__("sdk_multi_lfo_voice0");
u32 sdkMultiLfoVoice1(Address, u32, Address) __asm__("sdk_multi_lfo_voice1");
void sdkMultiLfoVoiceRestore(u32, u32) __asm__("sdk_multi_lfo_voice_restore");
u32 sdkMultiLfoTrack2(Address, u32, Address) __asm__("sdk_multi_lfo_track2");
u32 sdkMultiLfoTrack3(Address, u32, Address) __asm__("sdk_multi_lfo_track3");
u32 sdkMultiLfoTrack4(Address, u32, Address) __asm__("sdk_multi_lfo_track4");
void sdkMultiLfoRestoreBefore(u32, u32) __asm__("sdk_multi_lfo_restore_before");
void sdkMultiLfoRestoreAfter(u32, u32) __asm__("sdk_multi_lfo_restore_after");
void sdkMultiLfoReset(Address, u32, Address) __asm__("sdk_multi_lfo_reset");
void sdkMultiLfoTelemetry(u32, u32, i32, i32) __asm__("sdk_multi_lfo_telemetry");
}
u32 sdkMultiLfoVoice0(Address state, u32 track, Address words)
{
    return multi_lfo::voicePass0(state, track, words);
}
u32 sdkMultiLfoVoice1(Address state, u32 track, Address words)
{
    return multi_lfo::voicePass1(state, track, words);
}
// Call replacements of 8d518d36(0x84eab39c, track).
void sdkMultiLfoVoiceRestore(u32, u32 track)
{
    multi_lfo::voiceRestore(track);
}
u32 sdkMultiLfoTrack2(Address state, u32 track, Address words)
{
    return multi_lfo::trackPass(state, track, words, 2);
}
u32 sdkMultiLfoTrack3(Address state, u32 track, Address words)
{
    return multi_lfo::trackPass(state, track, words, 3);
}
u32 sdkMultiLfoTrack4(Address state, u32 track, Address words)
{
    return multi_lfo::trackPass(state, track, words, 4);
}
void sdkMultiLfoRestoreBefore(u32, u32 track)
{
    multi_lfo::trackRestore(track, multi_lfo::TrackBefore);
}
void sdkMultiLfoRestoreAfter(u32, u32 track)
{
    multi_lfo::trackRestore(track, multi_lfo::TrackAfter);
}
// Call replacement of 8d5047fe(state, track, words).
void sdkMultiLfoReset(Address state, u32 track, Address words)
{
    multi_lfo::reset(state, track, words);
}
// Call replacement of 8d4d68b8(track, index, wave, amount).
void sdkMultiLfoTelemetry(u32 track, u32 index, i32 wave, i32 amount)
{
    multi_lfo::telemetry(track, index, wave, amount);
}

extern "C" {
i32* sdkLfoAuxWords(Address, u32, u32*) __asm__("sdk_lfo_aux_words");
void sdkLfoAuxRestore(Address, u32) __asm__("sdk_lfo_aux_restore");
void sdkLfoAuxReset(u32) __asm__("sdk_lfo_aux_reset");
void sdkLfoAuxReport(u32, u32, i32, i32) __asm__("sdk_lfo_aux_report");
#ifdef OPXY_MULTI_LFO_AUX
void sdk_lfo_aux_publish(u32, u32, i32, i32) __asm__("sdk_lfo_aux_publish");
#endif
}
#ifdef OPXY_MULTI_LFO_AUX
namespace {
i32 cv_before[4];
}
#endif
/// Run the copies before stock tests its own on flag, even if the shown slot is muted.
i32* sdkLfoAuxWords(Address base, u32 track, u32* phase)
{
    i32* params = stock<i32*(Address, u32)>(OPXY_STOCK(8d518d94))(base, track);
#ifdef OPXY_MULTI_LFO_AUX
    if (track == 11 && multi_lfo::enabled()) {
        for (u32 i = 0; i < 4; ++i) {
            cv_before[i] = params[i];
        }
    }
#endif
    // Keep CV sampling above even on a quiet block. Pending swaps must wake
    // the pass even when all three background slots were muted.
    if (track >= multi_lfo::instruments && track < multi_lfo::tracks &&
        (multi_lfo::hasCopies(track) || multi_lfo::pendingEdit(track))) {
        multi_lfo::auxPass(track, phase, params);
    }
    return params;
}
/// Restore the visible slot first, then that track's copies in reverse order.
void sdkLfoAuxRestore(Address, u32 track)
{
#ifdef OPXY_MULTI_LFO_AUX
    if (track == 11 && multi_lfo::enabled()) {
        const u32 packed = multi_lfo::heldPack(cv_before, multi_lfo::stock_lfo::words(track));
        stock<u32(u32, u32)>(OPXY_STOCK(8d4d666a))(25, packed);
    }
#endif
    if (multi_lfo::hasCopies(track)) {
        multi_lfo::auxRestore(track);
    } else {
        multi_lfo::stock_lfo::restore(track);
    }
}
/// Reset the three background phases alongside stock's Aux reset.
void sdkLfoAuxReset(u32 track)
{
    multi_lfo::auxReset(track);
}
/// Route each Aux reading to stock or the background display service. While Four LFOs is off, to
/// what the Aux service publishes without it.
void sdkLfoAuxReport(u32 track, u32 index, i32 wave, i32 amount)
{
#ifdef OPXY_MULTI_LFO_AUX
    if (!multi_lfo::enabled()) {
        sdk_lfo_aux_publish(track, index, wave, amount);
        return;
    }
#endif
    multi_lfo::telemetry(track, index, wave, amount);
}
