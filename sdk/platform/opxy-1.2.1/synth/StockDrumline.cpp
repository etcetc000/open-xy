/// @file
// Drum Synth supplies a patch shared by all keys. The instrument pitch path
// drives the stock OS 1.2.1 Drumline renderer for each note. Only the extension
// links this adapter. See docs/abi-1.2.1.md, Drum Synth.
#include "DrumlineVoice.hpp"
#include "Stock.hpp"
#include "StockVoice.hpp"
#include "opxy/q31.hpp"

using opxy::i32;
using opxy::u32;
using opxy::platform::stock;
using opxy::platform::stock_whole;
using opxy::stock_drumline::Patch;
using opxy::stock_drumline::Voice;

// The native build includes the extension definitions before this adapter.
// The declarations also let the SDK compile this file alone for stock-load checks.
// Playback holds no firmware pointers. Only the adapter reads the stock voice.
namespace drumsynth {
/// Reset the timing and release state before a new hit.
void restart(Playback*);
/// Test the gate.
/// @return True when the release ramp has finished.
bool releasedOut(const Playback*);
/// Test the quiet tail.
/// @return True while the tail is active.
bool holding(const Playback*);
/// Add the remaining quiet tail to the output.
void addHold(Playback*, i32*);
/// Schedule a repeat. A null hit leaves tempo sync.
/// @return Q8 restart position, or -1 to leave the hit playing.
i32 schedule(Playback*, const Hit*);
/// Align the outgoing and incoming hits across the block boundary.
void finishBlock(Playback*, i32*, bool, i32);
/// Apply the release ramp and optional quiet tail.
void applyGate(Playback*, i32*, i32);
} // namespace drumsynth

namespace {
/// Stock restarts a looping voice when both levels fall below the threshold.
/// For the shaker the third word must also be at full scale.
const u32 kLevelWordA = 0x08 / 4;
/// Second envelope level index.
const u32 kLevelWordB = 0x40 / 4;
/// Shaker readiness word.
const u32 kShakerWord = 0x0c / 4;
/// Stock shaker family.
const u32 kShaker = 3;
/// Stock's drumline voice: the constructor its factory (0x8d513d1c) calls on
/// each static voice, and the method table it installs.
OPXY_STOCK_AT(kConstruct, 8d513a58);
/// Expected method table after construction.
OPXY_STOCK_AT(kVtable, 8404ce3c);
/// Method-table entries: +16 note start, +12 the alternate renderer's block call
/// (stock's +8 asserts). +28, note release, is never called: at note-off the
/// binding leaves loop mode, fades the hit out by the gate's release ramp
/// (sdkDrumlineRender) and keeps stock's amp envelope out of release (kAmpNoteOff).
OPXY_STOCK_AT(kStart, 8d513bea); // render, 0x11a06d28, is in L1: called whole below
/// Voice words the alternate renderer's note start (+20) sets before start: the
/// key, and a Q31 offset its length control adds (0.5 adds nothing).
const u32 kKeyWord = 0x34 / 4;
/// Length modulation word.
const u32 kLengthOffsetWord = 0x60 / 4;
/// Note start (+16) draws a per-hit random value for each of the four controls
/// at voice words 0x50..0x5c, which render scales by random and adds; the first
/// is the pitch control's.
const u32 kPitchRandomWord = 0x50 / 4;
/// The voice's attack ramp (+0x13c), which render's loop re-hit sets to exactly
/// kRehitRamp after its note start (a first start sets 0x20c49c); render raises it
/// each sample, so the value means a re-hit at the end of the block just rendered.
const u32 kRampWord = 0x13c / 4;
/// Ramp seed after a loop restart.
const u32 kRehitRamp = 0x0147ae14;
static_assert(sizeof(Voice::words) == 560, "Stock 1.2.1 drumline voice object");

/// The patch block word 0: stock's 66 models (family * 6 + variant) as the
/// centre of each 1/66 of the Q31 range; render reads (word >> 8) * 66 >> 23.
const u32 kModelStep = 0x01f07c1f;
/// Centre of the first model bucket.
const u32 kModelCentre = 0x00f83e0f;
/// pan centre; track offsets 0.5 add nothing
const i32 kCentre = 0x40000000; // pan centre; track offsets 0.5 add nothing
/// stock's 0 dB per-key gain word
const i32 kUnityGain = 0x08000000; // stock's 0 dB per-key gain word
/// the key stock records for the voice
const u32 kKey = 60; // the key stock records for the voice
/// render reads track words 0..11
const u32 kTrackWords = 16; // render reads track words 0..11
/// The track's four envelope words as this voice plays them, M2's knobs 1 to 4:
/// loop, attack, gate and length; and drumline's own words for attack and length.
const u32 kLoop = 8;
/// Attack word index.
const u32 kAttack = 9;
/// Release control index.
const u32 kGate = 10;
/// Length word index.
const u32 kLength = 11;
/// Track offsets read by the stock engine.
const u32 kDrumlineAttack = 9;
/// Stock length word index.
const u32 kDrumlineLength = 11;
/// Stock's play modes per model: render re-hits a voice in loop mode once it has
/// fallen to about -30 dB, and 0 is gate, whose fade only +28 starts.
const u32 kPlainMode = 0;
/// Free repeat mode.
const u32 kLoopMode = 3;
/// Voice word render zeroes when a hit has died away; note start sets it again.
const u32 kSoundingWord = 0x4c / 4;

/// The synth renderer's voice slot: its handle at +0x94, and its amp envelope's
/// level at +0x18 and state at +0x24 (3 sustain, 4 release). In release, a level
/// under about -66 dB moves it to 0, and stock stops rendering the note. The
/// renderer keeps its slot at +8 in its frame.
const u32 kSlotHandle = 0x94;
/// Amp level offset in bytes.
const u32 kAmpLevel = 0x18;
/// Envelope state offset in bytes.
const u32 kAmpState = 0x24;
/// Slot pointer offset in the render frame.
const u32 kFrameSlot = 8;
/// Envelope states handled during note ownership.
const i32 kAmpAttack = 1;
/// Holding state.
const i32 kAmpSustain = 3;
/// Releasing state.
const i32 kAmpRelease = 4;
/// Voice reassignment state.
const i32 kAmpTaken = 6;
/// Unity envelope level in Q31.
const u32 kFullLevel = 0x7fffffff;
/// Stock's note-off (0x8d51a928) sets this byte, the amp envelope's note-off flag,
/// before it calls the voice's +28. The envelope's next update (0x8d50e110) then
/// enters release at a rate read from track word 11, which this voice plays as
/// its length: a long length is a short release, which can end the note within a
/// block, before keepNote holds it. Cleared at note-off, the note plays on as if
/// the key were held, and keepNote ends it once the hit has died.
const u32 kAmpNoteOff = 0x29;
/// The voice's track word, and the slot byte stock's synth path sets it from (8d51aefc).
const u32 kTrackWord = 0x1b4 / 4;
/// Owner track offset in bytes.
const u32 kSlotTrack = 0x55;
/// Validated slot for the current render or null.
unsigned char* renderSlot;
/// Identity passed to the synth render callback.
const void* renderHandle;

/// The note's life follows the hit rather than the words stock reads as its
/// envelope: its amp envelope stays open while the hit sounds or the quiet hold
/// plays, then ends at once.
/// Only attack, decay and sustain (1..3) are this voice's to hold: when stock takes
/// the slot for another note (8d51ad04) it sets state 6, a short fade, and starts
/// the new note once that ends, so a fading or finished envelope is left alone.
/// @param sounding Keep the owned note open for this block.
void keepNote(bool sounding)
{
    if (!renderSlot) {
        return;
    }
    i32* state = reinterpret_cast<i32*>(renderSlot + kAmpState);
    if (*state < kAmpAttack || *state > kAmpSustain) {
        return;
    }
    *state = sounding ? kAmpSustain : kAmpRelease;
    *reinterpret_cast<u32*>(renderSlot + kAmpLevel) = sounding ? kFullLevel : 0;
}

/// Drumline reads the per-sample pitch buffer as stock's alternate renderer fills
/// it: phase increment >> 16, so that 0x800 is the model's own tuning. The synth
/// path holds full increments; C4 (25480119 at 44.1 kHz) maps to 0x800, as the
/// Q31 product increment * (0x800 << 31 / 25480119).
const u32 kPitch = 0x11902c00;
/// Scale C4 to the native pitch code 0x800.
const i32 kC4Scale = 172607;

/// Level, as stock plays drumline. Render scales each sample by the per-voice
/// gain the alternate renderer fills at 0x11903400 and shifts it left by 7,
/// saturating. The synth path applies volume and velocity after the voice, so the
/// binding renders at full gain, and the synth path scales the voice by its
/// engine's level method +40 (a synth's default gives about 1/32), so the
/// instrument's +40 returns drumline's own level. Measured on the device, a kick so
/// rendered peaks within 0.1 dB of stock drumline's at the same track volume,
/// with no saturation at this or any lower gain.
const u32 kGain = 0x11903400;
/// Unity Q31 gain before the synth path applies velocity.
const u32 kFullGain = 0x7fffffff;
/// Stock output level callback.
OPXY_STOCK_AT(kLevel, 8d513a08);

/// Check the stock object before calling its methods.
/// @param voice Per-note state owned by the audio callback.
/// @return True after a successful stock constructor call.
bool ready(const Voice* voice)
{
    return voice->words[0] == kVtable;
}

// The per-sample passes below are kept out of line (noinline): inlined into
// sdkDrumlineRender, whose other work leaves few registers free, the compiler
// built them as branching loops that pass samples through pointer registers; on
// their own each is a zero-overhead hardware loop.

/// Keeps the synth path's increments in `saved` and writes drumline's pitch for each
/// to the pitch buffer: tuned by the patch, then scaled so that C4 is 0x800. The
/// tuning saturates through a minimum, with no branch: where tuned() gives 0x7fffffff
/// this gives 0x7ffffffe, and the scaling multiply truncates both to the same pitch
/// (checked on the host against tuned() for every increment and model tuning).
/// @param increments Phase increments for this block.
/// @param saved Storage for the original phase increments.
/// @param pitch Shared pitch buffer for one block.
/// @param tuning Nonnegative pitch ratio in Q30.
__attribute__((noinline)) void tunePitch(const u32* increments, u32* saved, u32* pitch, i32 tuning)
{
    for (u32 i = 0; i < opxy::block_frames; ++i) {
        const u32 increment = increments[i];
        saved[i] = increment;
        i32 half = opxy::q31::multiply(static_cast<i32>(increment), tuning);
        half = half < 0x3fffffff ? half : 0x3fffffff;
        pitch[i] = static_cast<u32>(
            opxy::q31::multiply(static_cast<i32>(static_cast<u32>(half) << 1), kC4Scale));
    }
}
/// Restore the synth pitch block after rendering.
/// @param pitch Shared pitch buffer for one block.
/// @param saved Storage for the original phase increments.
__attribute__((noinline)) void restorePitch(u32* pitch, const u32* saved)
{
    for (u32 i = 0; i < opxy::block_frames; ++i) {
        pitch[i] = saved[i];
    }
}

/// The eight-word patch block stock's render reads (docs/abi-1.2.1.md, "Drum Synth"):
/// the model and play mode, the four controls, pan, random and unity gain.
/// @param patch Current model and tuning.
/// @param mode Stock play mode within the selected family.
/// @param out Eight-word destination for stock controls.
void block(const Patch& patch, u32 mode, i32 (&out)[8])
{
    const u32 model = patch.model < opxy::stock_drumline::models ? patch.model : 0;
    out[0] = static_cast<i32>((model * 6 + mode) * kModelStep + kModelCentre);
    for (u32 i = 0; i < 4; ++i) {
        out[1 + i] = patch.controls[i] < 0 ? 0 : patch.controls[i];
    }
    out[5] = kCentre;
    out[6] = patch.random < 0 ? 0 : patch.random;
    out[7] = kUnityGain;
}

/// Stock's re-hit: +0x30 counts blocks since the hit, the ramp word marks a re-hit
/// (kRehitRamp), and a re-hit of the selected track's voice posts slot 30 with
/// count << 16 | track << 8 | key, its count from 0x8404ce0c.
const u32 kHitBlocksWord = 0x30 / 4;
/// Stock re-hit key index.
const u32 kRehitKeyWord = 0x34 / 4;
/// Stock re-hit notification counter.
OPXY_STOCK_AT(kRehitCount, 8404ce0c);
/// Stock helper to resolve the selected track.
OPXY_STOCK_AT(kSelectedVoiceTrack, 8d4d6644);
/// Stock event dispatcher for re-hit notifications.
OPXY_STOCK_AT(kPost, 8d4d666a);
/// GUI mailbox slot used for repeat animation.
const u32 kLoopHitSlot = 30;

/// Restarts the hit as stock's loop does: note start, then the re-hit's own marks
/// and, for the selected track's voice, the post the M1 animation follows.
/// @param voice Per-note state owned by the audio callback.
void rehit(Voice* voice)
{
    stock<void(Voice*)>(kStart)(voice);
    voice->words[kHitBlocksWord] = 1;
    voice->words[kRampWord] = kRehitRamp;
    if (stock<u32()>(kSelectedVoiceTrack)() != voice->words[kTrackWord]) {
        return;
    }
    volatile u32* count = opxy::platform::at<volatile u32>(kRehitCount);
    const u32 n = *count + 1;
    *count = n;
    stock<void(u32, u32)>(kPost)(kLoopHitSlot, n << 16 | voice->words[kTrackWord] << 8 |
                                                   (voice->words[kRehitKeyWord] & 0xff));
}
} // namespace

extern "C" {
// Called by the adapter just before a voice renders, with the handle stock is
// rendering and the adapter's own frame, whose first word links to stock's. A slot
// that doesn't name the handle isn't kept: stock's own envelope then ends the note.
void sdkDrumlineCaller(const void* handle, const void* frame) __asm__("sdk_drumline_caller");
/// Validate the outer render caller before using its voice slot.
/// @param handle Synth voice identity supplied by the caller.
/// @param frame Frame of the outer render entry point.
void sdkDrumlineCaller(const void* handle, const void* frame)
{
    renderSlot = nullptr;
    renderHandle = handle;
    if (!frame) {
        return;
    }
    const unsigned char* stockFrame = *static_cast<const unsigned char* const*>(frame);
    if (!stockFrame) {
        return;
    }
    const u32 slot = *reinterpret_cast<const u32*>(stockFrame + kFrameSlot);
    // Stock allocates its voice slots at run time, so only rule out what can't be
    // one: a slot is word aligned, in external RAM (0x80000000..0x8fffffff) or
    // on-chip memory (0x08000000..0x0fffffff, 0x11800000..0x11bfffff). The handle
    // check below is what identifies the voice's own slot.
    if (slot & 3) {
        return;
    }
    if (!(slot >> 28 == 8 || slot >> 27 == 1 || (slot >= 0x11800000 && slot < 0x11c00000))) {
        return;
    }
    unsigned char* candidate = reinterpret_cast<unsigned char*>(slot);
    if (*reinterpret_cast<const void* const*>(candidate + kSlotHandle) == handle) {
        renderSlot = candidate;
    }
}

// The stock-voice synth's method +40 (voice.cpp.in names it).
i32 sdkDrumlineLevel(const void*) __asm__("sdk_drumline_level");
/// Read Drumline's output trim for the synth level method.
/// @return Stock output level.
i32 sdkDrumlineLevel(const void*)
{
    return stock<i32(const void*)>(kLevel)(nullptr);
}

/// The machine's initialize calls this on storage that is already zero (voice.cpp.in
/// zeroes a voice as a note takes it), so stock's object is not cleared again here;
/// the binding's own fields are set explicitly.
/// @param voice Per-note state owned by the audio callback.
void sdkDrumlineConstruct(Voice* voice)
{
    voice->held = 0;
    voice->slot = nullptr;
    voice->handle = nullptr;
    restart(&voice->playback);
    stock<void(Voice*)>(kConstruct)(voice);
}

/// Trigger the stock model and reset per-hit state.
/// @param voice Per-note state owned by the audio callback.
void sdkDrumlineStart(Voice* voice)
{
    if (!ready(voice)) {
        return;
    }
    voice->held = 1;
    restart(&voice->playback);
    voice->words[kKeyWord] = kKey;
    voice->words[kLengthOffsetWord] = kCentre;
    stock<void(Voice*)>(kStart)(voice);
}

/// Release the gate and suppress stock ADSR handling for the owned note.
/// @param voice Per-note state owned by the audio callback.
void sdkDrumlineNoteOff(Voice* voice)
{
    voice->held = 0;
    // The slot this voice last rendered in, if it still plays this voice's handle.
    unsigned char* slot = static_cast<unsigned char*>(voice->slot);
    if (slot && *reinterpret_cast<const void* const*>(slot + kSlotHandle) == voice->handle) {
        slot[kAmpNoteOff] = 0;
    }
}

/// The voice is given up: the slot it last rendered in, while it still plays this
/// voice's handle and keepNote holds it in sustain, goes to release at level 0, so
/// stock ends the note. A slot stock is fading or has restarted for another note is
/// in another state and stays as it is.
/// @param voice Per-note state owned by the audio callback.
void sdkDrumlineEnd(Voice* voice)
{
    unsigned char* slot = static_cast<unsigned char*>(voice->slot);
    if (!slot || *reinterpret_cast<const void* const*>(slot + kSlotHandle) != voice->handle) {
        return;
    }
    i32* state = reinterpret_cast<i32*>(slot + kAmpState);
    if (*state != kAmpSustain) {
        return;
    }
    *state = kAmpRelease;
    *reinterpret_cast<u32*>(slot + kAmpLevel) = 0;
}

/// Apply the patch, render one block and update the gate.
/// @param voice Per-note state owned by the audio callback.
/// @param patch Current model and tuning.
/// @param output One block of mono Q31 samples.
/// @param parameters Live synth and envelope words through index 11.
/// @param increments Phase increments for this block.
void sdkDrumlineRender(Voice* voice, const Patch* patch, i32* output, const i32* parameters,
                       const u32* increments)
{
    if (!ready(voice)) {
        for (u32 i = 0; i < opxy::block_frames; ++i) {
            output[i] = 0;
        }
        return;
    }
    voice->slot = renderSlot;
    voice->handle = renderHandle;
    // The voice's track, as stock's synth path sets it before render (8d51aefc, from
    // slot byte 0x55): render posts a loop re-hit to the GUI only for the selected
    // track's voice, and the screen re-triggers on it (screen.hpp loop_hit).
    if (renderSlot) {
        voice->words[kTrackWord] = renderSlot[kSlotTrack];
    }
    const bool loop = voice->held && opxy::stock_drumline::looping(parameters[kLoop]);
    // A hit that has died away or faded out, with nothing to start another: stock has
    // nothing to add.
    if (!loop && (voice->words[kSoundingWord] == 0 || releasedOut(&voice->playback))) {
        // A hit the gate released plays out the quiet hold before
        // it falls silent, at full gain from the renderer unless stock is taking the
        // slot, whose fade stays; the note stays open meanwhile.
        if (holding(&voice->playback)) {
            for (u32 i = 0; i < opxy::block_frames; ++i) {
                output[i] = 0;
            }
            addHold(&voice->playback, output);
            if (!(renderSlot &&
                  *reinterpret_cast<const i32*>(renderSlot + kAmpState) >= kAmpTaken)) {
                u32* gain = reinterpret_cast<u32*>(kGain);
                for (u32 i = 0; i < opxy::block_frames; ++i) {
                    gain[i] = kFullGain;
                }
            }
            keepNote(true);
            return;
        }
        for (u32 i = 0; i < opxy::block_frames; ++i) {
            output[i] = 0;
        }
        keepNote(false);
        return;
    }
    // The scheduler restarts synced hits. With no tempo, stock loops freely.
    const u32 bpmX10 = loop && opxy::stock_drumline::tempoSynced(parameters[kLoop])
                           ? opxy::platform::audio_bpm_x10()
                           : 0;
    i32 words[8];
    block(*patch, loop && !bpmX10 ? kLoopMode : kPlainMode, words);
    if (patch->keepPitch) {
        voice->words[kPitchRandomWord] = 0;
    }
    // Track words 0..7 offset the controls about 0.5: neutral, so the extension's
    // patch sets them. Words 8..11 are a synth's amp envelope; on a drumline track
    // they are its funk, attack, random and length, which render reads as its
    // attack (9), random added squared (10) and a length offset about 0.5 (11).
    // This voice plays them as loop, attack, gate and length: attack and length are
    // drumline's own, with its ranges, gate fades the hit once the key is up (below),
    // and funk and the added random stay off.
    // Scratch written and read every block lives on the stack, in fast memory, not in
    // statics, which sit in external memory: the track words and the saved pitch
    // (320 bytes). stockGain is used only in a block stock is taking the voice, so it
    // is a static, copied only then (below).
    i32 track[kTrackWords];
    u32 saved[opxy::block_frames];
    static u32 stockGain[opxy::block_frames];
    for (u32 i = 0; i < 8; ++i) {
        track[i] = kCentre;
    }
    for (u32 i = 8; i < kTrackWords; ++i) {
        track[i] = 0;
    }
    track[kDrumlineAttack] = parameters[kAttack];
    track[kDrumlineLength] = parameters[kLength];
    u32* pitch = reinterpret_cast<u32*>(kPitch);
    u32* gain = reinterpret_cast<u32*>(kGain);
    // Stock filled the gain buffer from its amp envelope, which reads these words
    // as attack, decay, sustain and release, and applies it after the voice. So the
    // binding leaves full gain there: the voice's own decay shapes the note. The
    // buffer is refilled for each voice. The pitch buffer holds the synth path's
    // increments (`increments` is the same buffer): kept for after the voice, then
    // each tuned by the patch and scaled to drumline's form. Plain loops, one job
    // each, so each compiles to a few instructions a sample.
    // Stock takes the slot for another note (8d51ad04, state 6) before the block
    // renders, and the voice doesn't change the state, so whether the gain stock
    // filled will be needed again (below) is known now.
    const bool taken =
        renderSlot && *reinterpret_cast<const i32*>(renderSlot + kAmpState) >= kAmpTaken;
    if (taken) {
        for (u32 i = 0; i < opxy::block_frames; ++i) {
            stockGain[i] = gain[i];
        }
    }
    for (u32 i = 0; i < opxy::block_frames; ++i) {
        gain[i] = kFullGain;
    }
    tunePitch(increments, saved, pitch, patch->tuning);
    stock_whole<void(Voice*, i32*, const i32*, const i32*), 0x11a06d28>()(voice, output, words,
                                                                          track);
    restorePitch(pitch, saved);
    // Inspect the model envelopes only for a synced repeat. The extension
    // decides when to restart, and the adapter performs the stock note start.
    i32 offset = -1;
    if (bpmX10) {
        const i32 a = static_cast<i32>(voice->words[kLevelWordA]);
        const i32 b = static_cast<i32>(voice->words[kLevelWordB]);
        const bool canRepeat = patch->model != kShaker || voice->words[kShakerWord] == 0x7fffffffu;
        const auto* draws = &voice->words[kPitchRandomWord];
        const drumsynth::Hit hit{bpmX10,
                                 static_cast<u32>(words[0]),
                                 words[3],
                                 words[4],
                                 parameters[kAttack],
                                 parameters[kLength],
                                 words[6],
                                 {draws[0], draws[1], draws[2], draws[3]},
                                 a > b ? a : b,
                                 canRepeat,
                                 saved[opxy::block_frames - 1]};
        offset = schedule(&voice->playback, &hit);
        if (offset >= 0) {
            rehit(voice);
        }
    } else {
        schedule(&voice->playback, nullptr);
    }
    const bool restarted = loop && voice->words[kRampWord] == kRehitRamp;
    finishBlock(&voice->playback, output, restarted, offset);
    // When stock takes the slot for another note (8d51ad04, state 6) its envelope
    // fades over this block, as on any synth (docs/abi-1.2.1.md, Synth voices): the
    // gain stock filled goes back, so the renderer's multiply after the voice applies
    // that fade instead of cutting the note at the restart.
    if (taken) {
        for (u32 i = 0; i < opxy::block_frames; ++i) {
            gain[i] = stockGain[i];
        }
    }
    applyGate(&voice->playback, output, voice->held ? 0 : parameters[kGate]);
    keepNote(loop || (voice->words[kSoundingWord] != 0 && !releasedOut(&voice->playback)) ||
             holding(&voice->playback));
}
}
