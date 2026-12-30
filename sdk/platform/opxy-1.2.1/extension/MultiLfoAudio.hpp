// The audio role's evaluation of the four LFOs (MultiLfo.hpp): stock's LFO
// (the one its page shows) and the three copies.
//
// Stock evaluates its LFO with 11a0446e(state, track, words, pass) at seven
// sites: per voice in both voice renderers (pass 0 before the voice's
// envelope reads its words, pass 1 after its per-sample buffers fill), and per
// track in the audio loop (pass 2 before the voices, pass 4 after them, and
// pass 3, which matches any pass, for the selected track when nothing else
// ran). The evaluator returns at once unless the pass is the LFO's own.
//
// Around each of those calls the SDK runs every copy that is on first, with
// its own state and its own settings swapped into stock's (the type table and
// the track's LFO words 24-31), then stock's LFO when it is on. Destinations:
// - Words (engine, envelope, filter): stock's 8d518ec4 adds into the track's
//   audio words and keeps the original in ONE slot per track, which its
//   restore puts back after the voice (or the track). A copy's slot is taken
//   out before stock's LFO runs and kept on the SDK's stack, which restores
//   it after stock's own restore: last in, first out.
// - Per-sample buffers (pitch, amplitude, pan): stock scales them in place,
//   buf *= 1 + lfo, so copies and stock's LFO compose.
// The visible slot keeps stock telemetry. The other slots leave a reading
// for the background display service without sending from the renderer.
//
// A swap (showing another LFO on the page) arrives as a pending change; pass 2,
// the first LFO site of a track's block, takes the track's pending changes
// before anything evaluates: the slot gets the LFO stock ran, stock's
// audio-side type, on flag and words 24-31 get the slot's LFO only if the
// entire leaving snapshot still matches. Stock's LFO state
// and the slot's are exchanged in every voice and track state of the track,
// so both LFOs keep their phase.
#pragma once
#include "../synth/LfoAmp.hpp"
#include "MultiLfo.hpp"
#include "Stock.hpp"

namespace opxy {
namespace platform {
namespace multi_lfo {
// Scopes of the save stack: a voice, a track before its voices (passes 2 and
// 3) and a track after them (pass 4).
enum Scope : u32 {
    VoiceScope = 0,
    TrackBefore = 1,
    TrackAfter = 2,
};

// Return 1 to skip the buffer pass and request restoration. Otherwise
// pass 1 runs and returns the combined restore flag for both passes.
u32 voicePass0(Address state, u32 track, Address words);
u32 voicePass1(Address state, u32 track, Address words);
// After the voice: stock's restore when its LFO applied, then the copies'.
void voiceRestore(u32 track);
// A track's pass (2, 3 or 4): whether it needs its restore.
u32 trackPass(Address state, u32 track, Address words, u32 pass);
// After the track's voices (after), or at its end (before).
void trackRestore(u32 track, Scope scope);
// A note start: stock's reset of its LFO state, then each copy's.
void reset(Address state, u32 track, Address words);
// Stock's selected-track telemetry, only for stock's own LFO.
void telemetry(u32 track, u32 index, i32 wave, i32 amount);

// The stock boundary (MultiLfoAudioStock.cpp, or a test's doubles).
// Stock pass helpers (floor_hooks.s). Keep all possible engine-dependent
// outcomes because an engine can change without a new LFO edit. Pass 3
// always matches. A bit in each nibble lets apply() combine the three copies.
inline u32 possiblePasses(u32 type, const i32* controls)
{
    const u32 any = 0x1000u;
    if (type == 0 || type == 6) {
        return any | 0x10u;
    }
    i32 range;
    bool voice;
    if (type == 3) {
        // Signed 9-bit extract at bit 21 after arithmetic shift right by 8.
        voice = (controls[0] >> 29) == 2;
        range = controls[2] >> 29;
        if (range == 3) {
            range = (controls[3] >> 29) + 3;
        }
    } else {
        if (lfo_amp::selected(controls[2])) {
            return any | 0x10u;
        }
        const i32 x = (controls[2] >> 8) * 6;
        voice = !(x & 0x800000);
        range = x >> 24;
    }
    if (range >= 3) {
        return any | 0x10u;
    }
    u32 bits = any | (voice ? 1u : 0x100u);
    if (range == 0 && (controls[type == 2 ? 7 : 3] >> 29) == 3) {
        bits |= 0x100u;
    }
    if (range == 2) {
        bits |= 0x10000u;
    }
    return bits;
}
// Aux uses one phase word and the separate stock Aux evaluator per slot.
void auxPass(u32 track, u32* phase, i32* params);
void auxRestore(u32 track);
void auxReset(u32 track);
namespace stock_lfo {
/// @param engine Current audio engine number.
/// @param filter Current track filter number.
/// @return Whether stock routes filter destinations to its post-voice pass.
/// See the OS 1.2.1 ABI, LFO pass check.
inline bool lateFilter(u32 engine, u32 filter)
{
    return engine == 3 || engine == 4 || filter == 0x12;
}
/// @param track Valid instrument track.
/// @return Live pass decision for filter destinations, including engine changes.
bool lateFilterOn(u32 track);
void evaluateAux(u32* phase, u32 track, i32* params);
u32 passBits(u32 type, const i32* controls);
u32 evaluate(Address state, u32 track, Address words, u32 pass);
void reset(Address state, u32 track, Address words);
void restore(u32 track);
void telemetry(u32 track, u32 index, i32 wave, i32 amount);
bool on(u32 track);
// Stock's audio-side LFO on flag and type table, the track's words and its save slot.
unsigned char& onFlag(u32 track);
u32& type(u32 track);
i32* words(u32 track);
i32& slotIndex(u32 track);
i32& slotOriginal(u32 track);
} // namespace stock_lfo
} // namespace multi_lfo
} // namespace platform
} // namespace opxy
