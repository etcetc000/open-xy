/// @file

// Idle cut on the DSP board (IdleCut.hpp): the project's idle threshold for voices
// stock's envelope floor does not reach. One call replaced by a call:
//
// - 8d51c7a6, in the track's voice loop (8d51c708), its CALL 8d51bbaa: the
//   renderer chooser (the normal renderer 11a09308, or the drum renderer 8d51b274
//   for a voice whose drum byte +0x4e is set). sdk_idle_render runs it, then, for
//   a voice it did not finish, asks whether nothing can make the voice louder
//   again and it has fallen below the threshold; if so, stock's own kill
//   (8d51a998: gate off, amp and filter envelopes to stage 6) fades it over its
//   next block and the loop retires it after that (stage 7, gate off, at 8d51b1ec),
//   as stock does a choke.
//
// Voices it asks about:
// - Stock's drum sampler (engine 3, method table 8404d648): its sample's table
//   (IdleCut.hpp), while the note is not held.
// - SDK synths whose engine has a `settled` hook (voice.cpp.in), once the note is
//   released (gate +0x51 off): the adapter's own follower.
// SDK drum kits cut their own voices (drum_voice.cpp.in, the same hook and a choke
// fade). Stock's normal renderer's released notes keep stock's floor. Stock
// Drumline (engine 4) is not cut: its eleven synthesis routines give no quantity
// that can only fall (docs/abi-1.2.1.md "Idle cut").
//
// The threshold is the release_floor setting's: probed once from stock's envelope
// routine (IdleCut.hpp, probe_floor). Without the setting nothing here acts
// beyond a compare a voice.
#include "IdleCut.hpp"
#include "Stock.hpp"

using namespace opxy;
using namespace opxy::platform;
namespace cut = opxy::platform::idle_cut;

extern "C" {
int sdk_idle_render(unsigned char* voice, i32* output) __asm__("sdk_idle_render");
i32 sdk_idle_floor() __asm__("sdk_idle_floor");
bool sdk_idle_register(const void* methods, int (*settled)(void*)) __asm__("sdk_idle_register");
}

namespace {
// Stock voice fields (docs/abi-1.2.1.md "Stock voice allocation", "Synthesis drum transport").
const u32 kRegion = 0x10, /**< Profile layout value for region in retiring silent voices. */
    kStage = 0x24, /**< Profile layout value for stage in retiring silent voices. */
    kDrum = 0x4e, /**< Profile layout value for drum in retiring silent voices. */
    kNote = 0x50, /**< Profile layout value for note in retiring silent voices. */
    kGate = 0x51, /**< Profile layout value for gate in retiring silent voices. */
    kTrack = 0x55, /**< Profile layout value for track in retiring silent voices. */
    kHandle = 0x94; /**< Profile layout value for handle in retiring silent voices. */
/// Profile layout value for free note in retiring silent voices.
const u32 kFreeNote = 0xff;
/// Stock's drum sampler (its method table, and its object's fields, 11a07c2c).
OPXY_STOCK_AT(kSamplerMethods, 8404d648);
const u32 kSample = 0x04, /**< Profile layout value for sample in retiring silent voices. */
    kPosition = 0x18, /**< Profile layout value for position in retiring silent voices. */
    kStart = 0x20, /**< Profile layout value for start in retiring silent voices. */
    kLevel = 0x34, /**< Profile layout value for level in retiring silent voices. */
    kState = 0x3c, /**< Profile layout value for state in retiring silent voices. */
          kCount = 0x40, /**< Profile layout value for count in retiring silent voices. */
              kReverse = 0x45; /**< Profile layout value for reverse in retiring silent voices. */
// Its sample object: PCM, frames, stereo.
const u32 kPcm = 0x08, /**< Profile layout value for PCM in retiring silent voices. */
    kFrames = 0x30, /**< Profile layout value for frames in retiring silent voices. */
    kStereo = 0x3c; /**< Profile layout value for stereo in retiring silent voices. */
// The pad's words: play mode 3, level 7 (Q27); the track's play mode, word 3.
const u32 kModeWord = 0xc, /**< Profile layout value for mode word in retiring silent voices. */
    kPadLevel = 0x1c; /**< Profile layout value for pad level in retiring silent voices. */
/// U16, counts audio blocks (Stock.hpp).
OPXY_STOCK_AT(kFrameIndex, 84a50b98);

/// Floor in signed fractional units.
i32 floor_q31 = -1;  // -1 until probed
u32 last_block = 0x10000, /**< Most recent audio block observed by this instance. */
    budget, /**< Maximum work or storage available to this pass. */
    now; /**< Current block time used to evaluate silence. */

/// @brief Index in the current control record.
/// @param p Character range supplied by the caller.
/// @param offset Displacement relative to the supplied base.
/// @return The encoded result `*reinterpret_cast<const u32*>(p + offset)`.
u32 field(const unsigned char* p, u32 offset) { return *reinterpret_cast<const u32*>(p + offset); }

/// @brief Resolve floor now for retiring silent voices.
/// @return Floor now in the representation used by retiring silent voices.
i32 floor_now() {
    if (floor_q31 < 0) {
        floor_q31 = cut::probe_floor([](i32 level) {
            u32 envelope[8] = {0, static_cast<u32>(level), 0, 0, 4, 0, 0, 0};
            stock<void(u32*, u32, u32, i32, u32)>(OPXY_STOCK(8d50e110))(envelope, 0, 0, 0, 0);
            return envelope[4];
        });
    }
    return floor_q31;
}

/// @brief Handle kill during retiring silent voices.
/// @param voice Currently assigned voice instance.
void kill(unsigned char* voice) { stock<void(unsigned char*)>(OPXY_STOCK(8d51a998))(voice); }

/// --- Stock's drum sampler ---.
cut::Table tables[cut::kSlots];
/// What the cut follows per voice, by the voice's address.
struct Followed {
    unsigned char* voice; /**< Reference to voice used by retiring silent voices. */
    cut::Track track; /**< Stock track index for this operation. */
};
/// Profile constant for followed in retiring silent voices.
const u32 kFollowed = 64;
/// Fixed storage for followed in retiring silent voices.
Followed followed[kFollowed];

/// @brief Resolve the track associated with the current selection.
/// @param voice Currently assigned voice instance.
/// @return Borrowed pointer, null if no matching record is available.
cut::Track* track_for(unsigned char* voice) {
    const u32 home = static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(voice) >> 4) % kFollowed;
    for (u32 i = 0; i < kFollowed; ++i) {
        Followed& f = followed[(home + i) % kFollowed];
        if (f.voice == voice) return &f.track;
        if (!f.voice) {
            f.voice = voice;
            f.track = cut::Track();
            return &f.track;
        }
    }
    return nullptr;
}

/// @brief Resolve the table associated with the current selection.
/// @param pcm Interleaved source samples.
/// @param frames Frame count, independent of channel count.
/// @param stereo Whether the buffer is interleaved left and right.
/// @param note_start Enable the note start path for this call.
/// @return Pointer into the storage used for retiring silent voices.
cut::Table* table_for(const i16* pcm, u32 frames, u32 stereo, bool note_start) {
    cut::Table* oldest = &tables[0];
    for (u32 i = 0; i < cut::kSlots; ++i) {
        cut::Table& t = tables[i];
        if (t.pcm && cut::matches(t, pcm, frames, stereo)) {
            // Another sample loaded where this one was, as long: scan it again.
            if (note_start && t.signature != cut::signature(pcm, frames, stereo)) cut::begin(t, pcm, frames, stereo, now);
            t.used = now;
            return &t;
        }
        if (!t.pcm || now - t.used > now - oldest->used) oldest = &t;
    }
    cut::begin(*oldest, pcm, frames, stereo, now);
    return oldest;
}

/// @brief Check the sampler idle condition for retiring silent voices.
/// @param voice Currently assigned voice instance.
/// @param sampler Byte range for sampler.
/// @param floor Lower bound used for this comparison.
/// @return Whether the sampler idle check succeeded.
bool sampler_idle(unsigned char* voice, unsigned char* sampler, i32 floor) {
    const u32 sample = field(sampler, kSample);
    if (!sample) return false;
    const unsigned char* s = at<const unsigned char>(sample);
    const u32 pcm = field(s, kPcm), frames = field(s, kFrames);
    if (!pcm || !frames) return false;
    cut::Track* k = track_for(voice);
    if (!k) return false;
    cut::Sampler v;
    v.state = field(sampler, kState);
    v.count = field(sampler, kCount);
    v.reverse = sampler[kReverse] != 0;
    v.position = field(sampler, kPosition) >> 11;
    v.start = field(sampler, kStart) >> 11;
    const unsigned char* region = field(voice, kRegion) ? at<const unsigned char>(field(voice, kRegion)) : nullptr;
    v.mode = 3;  // without its pad, as if it may loop
    if (region) {
        const unsigned char* track = stock<unsigned char*(u32, u32)>(OPXY_STOCK(8d518d94))(OPXY_STOCK(84eab39c), voice[kTrack]);
        v.mode = cut::sampler_mode(track ? static_cast<i32>(field(track, kModeWord)) : 0x40000000,
                                   static_cast<i32>(field(region, kModeWord)));
    }
    cut::Table* t = table_for(at<const i16>(pcm), frames, s[kStereo], cut::new_note(*k, v));
    if (!t->complete && budget) budget = cut::scan(*t, budget);
    if (!region) return false;
    v.level = static_cast<i32>(field(sampler, kLevel));
    v.pad_level = static_cast<i32>(field(region, kPadLevel));
    return cut::sampler_cut(*k, v, *t, floor);
}

/// --- SDK synths with a settled hook ---.
struct Settles {
    const void* methods; /**< Dispatch table associated with this engine. */
    int (*settled)(void*); /**< True when the voice can no longer become louder. */
};
/// Profile constant for settles in retiring silent voices.
const u32 kSettles = 16;
/// Fixed storage for settles in retiring silent voices.
Settles settles[kSettles];
/// Voices known to the silence detector.
u32 registered;
}

/// @brief Read the level below which a voice can qualify for idle retirement.
/// @return Value of `floor_now()` on completion.
i32 sdk_idle_floor() { return floor_now(); }

/// @brief Bind an optional settled predicate to a voice method table.
/// @param methods Dispatch table associated with this engine.
/// @param settled Borrowed settled for this call.
/// @return False if `registered == kSettles` or a subsequent check fails.
bool sdk_idle_register(const void* methods, int (*settled)(void*)) {
    for (u32 i = 0; i < registered; ++i)
        if (settles[i].methods == methods) return true;
    if (registered == kSettles) return false;
    settles[registered++] = {methods, settled};
    return true;
}

/// @brief Check whether a silent voice can skip further synthesis.
/// @param voice Currently assigned voice instance.
/// @param output Caller-owned destination.
/// @return Whether the idle path has already handled this block.
int sdk_idle_render(unsigned char* voice, i32* output) {
    const int done = stock<int(unsigned char*, i32*)>(OPXY_STOCK(8d51bbaa))(voice, output);
    if (done) return done;
    const i32 floor = floor_now();
    if (!floor) return 0;
    const u32 block = *at<const volatile u16>(kFrameIndex);
    if (block != last_block) {
        last_block = block;
        budget = cut::kScanBudget;
        ++now;
    }
    const u32 stage = field(voice, kStage);
    if (stage == 0 || stage == 6 || stage == 7 || voice[kNote] == kFreeNote) return 0;
    const u32 handle = field(voice, kHandle);
    if (!handle) return 0;
    unsigned char* object = at<unsigned char>(handle);
    const u32 methods = field(object, 0);
    if (voice[kDrum]) {
        if (methods == kSamplerMethods && sampler_idle(voice, object, floor)) kill(voice);
        return 0;
    }
    if (voice[kGate]) return 0;  // a held synth note is never cut
    for (u32 i = 0; i < registered; ++i)
        if (reinterpret_cast<__UINTPTR_TYPE__>(settles[i].methods) == static_cast<__UINTPTR_TYPE__>(methods)) {
            if (settles[i].settled(object)) kill(voice);
            break;
        }
    return 0;
}
