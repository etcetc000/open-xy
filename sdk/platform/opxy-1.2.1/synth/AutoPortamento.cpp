// Stock 1.2.1 glide for an opted-in synth. Stock owns the held keys, voice
// manager and bend. This unit supplies the onset policy and the signed step
// to stock's clamp; in Poly each voice advances from its own pitch record.
#include <opxy/q31.hpp>

#include "MachineRecord.hpp"
#include "Stock.hpp"
#include "SynthControls.hpp"
#include "SynthShift.hpp"
#include "TonePitch.hpp"

using namespace opxy;
using namespace opxy::platform;

namespace {
// DSP manager 8d51ddc4 and release 8d51e268 share two vectors per track.
// Begin/end are +4/+8; records are unique by their first byte (pitch).
const u32 kNotes = 0x0803ba88, kNoteBytes = 12;
const u32 kAudioEngines = 0x11b01d48, kTrackBytes = 0xe8;
OPXY_STOCK_AT(kAudioWords, 84eab39c);
const u32 kHistory = 0x0803b9cc, kHistoryOwners = 0x0803ba0c;
const u32 kVoices = 27, kVoicePitch = 0x74, kVoiceEngine = 0x114;
const u32 kVoiceStage = 0x24, kNeedsStart = 0x4c, kFirstRender = 0x4d;
const u32 kRestartStage = 6;
const u32 kVoiceNote = 0x50, kVoiceGate = 0x51, kVoiceTrack = 0x55, kVoiceSource = 0x56;
const u32 kPoly = 0, kMono = 1, kLegato = 2; // Note manager modes, not pitch smoother types.
const u32 kPlayModeWord = 12;
// 8d50e8f0..8d50e934 and 8d50e9ae..8d50e9d0 decode DSP word 12
// as (3 * (word >> 8)) >> 23. This is the first word that gives mode 1;
// mode 2 is the rest of the signed Q31 range above mode 1.
const i32 kFirstMonoWord = 0x2aaaab00;
const u32 kStepType = 1;
// 8d51a6d2 retains an initialized history word for amount >= 0x0147ae14.
// This fixed setup seed is NOT a glide rate; its stock step is replaced.
const u32 kSeed = 0x02000000;
enum Origin : u32 {
    KForcedRefresh,
    KImmediateStart,
    KDeferredStart,
};
Origin pitch_origin;

struct Pitch {
    i32 target, current, step, output; // +0xc is the previous, bent interpolation origin.
    u8 type, track, lane;
};

struct Event {
    u32 manager, engine, track, source, pitch;
    i32 from;
    bool poly, release, overlaps, soleRepeat;
};
struct Pending {
    u32 engine;
    i32 from;
    u8 track, source, pitch;
    bool valid, overlaps;
};
struct Glide {
    Pitch* pitch;
    u32 engine;
    i32 refreshCurrent, refreshOutput;
    const MachineRecord* machine;
    u8 track, lane;
};
struct Voice {
    Pending pending;
    Glide glide;
};
Voice voices[kVoices];
// Only an admitted AUTO onset can prime a lane. A stock refresh of another
// voice (e.g. a Poly voice still releasing) can replace its history owner.
u32 primed_owners[kTracks][2];
u32 auto_tracks, poly_tracks;
const Event* event;

// Shift words can briefly contain a lock handle. As in the voice adapter,
// retain the last marked word for this owner, but let zero restore defaults.
struct ShiftState {
    const MachineRecord* owner;
    i32 packed[2];
};
ShiftState shift_states[kTracks];

// Only the winner goes to the mono voice manager. Retain the other keys in
// press order, including their original velocity and stock voice token.
struct PriorityKeys {
    u8 order[128], velocity[128];
    u32 token[128];
    u32 count, sounding;

    bool remove(u32 pitch)
    {
        for (u32 i = 0; i < count; ++i) {
            if (order[i] != pitch) {
                continue;
            }
            --count;
            for (; i < count; ++i) {
                order[i] = order[i + 1];
            }
            return true;
        }
        return false;
    }
    u32 winner(u32 priority) const
    {
        u32 key = order[count - 1];
        if (priority >= 2) {
            return key;
        }
        for (u32 i = 0; i + 1 < count; ++i) {
            if (priority == 0 ? order[i] > key : order[i] < key) {
                key = order[i];
            }
        }
        return key;
    }
};
PriorityKeys priority_keys[kTracks][2];

struct Held {
    u32 begin, end;
    bool empty() const
    {
        return begin == end;
    }
    bool another(u32 pitch) const
    {
        return end - begin > kNoteBytes || (!empty() && byte(begin) != pitch);
    }
    bool contains(u32 pitch) const
    {
        for (u32 p = begin; p != end; p += kNoteBytes) {
            if (byte(p) == pitch) {
                return true;
            }
        }
        return false;
    }
};
Held held(u32 track, u32 source)
{
    const u32 vector = kNotes + track * 0x20 + source * 0x10;
    return Held{word(vector + 4), word(vector + 8)};
}

i32 soundingAnchor(const Held& keys, u32 manager, u32 engine, u32 track, u32 source, u32 incoming)
{
    const auto find = stock<u32(u32, u32, u32, u32, u32)>(OPXY_STOCK(8d51c8ae));
    // Stock appends new held identities and erases without reordering. Its
    // exact-pitch, tag=0 lookup checks the queued lane and the live gate.
    for (u32 p = keys.end; p != keys.begin;) {
        p -= kNoteBytes;
        const u32 key = byte(p);
        if (key == incoming) {
            continue;
        }
        const u32 voice = find(manager, track, source, key, 0);
        // A queued key can already have an open gate and still carry the
        // previous note's pitch. Require the active lane and a rendered start.
        if (!voice || byte(voice + kVoiceTrack) != track || byte(voice + kVoiceSource) != source ||
            byte(voice + kNeedsStart) || byte(voice + kFirstRender) ||
            word(voice + kVoiceStage) >= kRestartStage || word(voice + kVoiceEngine) != engine) {
            continue;
        }
        const u32 slot = byte(voice);
        if (slot < kVoices) {
            const Glide& glide = voices[slot].glide;
            // A stock retune can run between admissions and the next render.
            if (glide.refreshCurrent && glide.engine == engine && glide.track == track &&
                glide.lane == 1 - source &&
                static_cast<u32>(reinterpret_cast<Address>(glide.pitch)) == voice + kVoicePitch) {
                return glide.refreshCurrent;
            }
        }
        const i32 current = static_cast<i32>(word(voice + kVoicePitch + 4));
        if (current > 0) {
            return current;
        }
    }
    return 0;
}

u32 audioEngine(u32 track)
{
    return word(kAudioEngines + track * 4);
}
const MachineRecord* owner(u32 engine)
{
    for (u32 i = 0; i < sdk_machine_record_count; ++i) {
        const MachineRecord* record = sdk_machine_records[i];
        if (record->kind == machine_kind::kSynth && record->controls &&
            record->controls->auto_portamento &&
            reinterpret_cast<Address>(record->number) == engine) {
            return record;
        }
    }
    return nullptr;
}
bool audioLane(u32 track, u32 source)
{
    return track < kTracks && source < 2 && !gui_role();
}
u32 trackBit(u32 track)
{
    return 1u << track;
}
u32 trackWord(u32 track, u32 index)
{
    return static_cast<u32>(kAudioWords) + track * kTrackBytes + 4 * index;
}
u32 laneOffset(u32 track, u32 lane)
{
    return track * 8 + lane * 4;
}

u32 shiftField(const MachineRecord* machine, u32 track, const volatile i32* words, u32 entry)
{
    ShiftState& state = shift_states[track];
    if (state.owner != machine) {
        state = ShiftState{machine, {}};
    }
    i32& kept = state.packed[entry / synth_shift::kPerWord];
    const i32 packed = words[synth_shift::word_of(entry)];
    if (!packed || (packed & synth_shift::kMark)) {
        kept = packed;
    }
    return synth_shift::field(kept, entry, machine->controls->synth_shift->defaults);
}

i32 glideAmount(const MachineRecord* machine, u32 track, const volatile i32* words)
{
    const u32 slot = machine->controls->auto_portamento - 1;
    if (slot < parameter_slots) {
        return words[slot];
    }
    return synth_shift::amount(shiftField(machine, track, words, slot - parameter_slots));
}

bool glideEnabled(const MachineRecord* machine, u32 track)
{
    return glideAmount(machine, track, at<const volatile i32>(trackWord(track, 0))) > 0;
}

bool matches(const Event& e, u32 track, u32 source, u32 pitch)
{
    return e.track == track && e.source == source &&
           (e.release ? e.pitch != pitch : e.pitch == pitch);
}
bool matches(const Glide& glide, const Pitch* pitch, u32 track, u32 lane)
{
    return glide.pitch == pitch && glide.track == track && glide.lane == lane;
}

u32 arm(Glide& glide, Pitch* pitch, u32 engine, const MachineRecord* machine, u32 track, u32 lane)
{
    glide = Glide{pitch, engine, 0, 0, machine, static_cast<u8>(track), static_cast<u8>(lane)};
    return kStepType | kSeed;
}

void clearAuto(u32 track)
{
    const bool all = track == kTracks;
    for (u32 t = all ? 0 : track; t < (all ? kTracks : track + 1); ++t) {
        shift_states[t].owner = nullptr;
        priority_keys[t][0].count = priority_keys[t][1].count = 0;
    }
    if (!auto_tracks || (!all && !(auto_tracks & trackBit(track)))) {
        return;
    }
    if (all) {
        auto_tracks = poly_tracks = 0;
        for (auto& sources : primed_owners) {
            sources[0] = sources[1] = 0;
        }
    } else {
        auto_tracks &= ~trackBit(track);
        poly_tracks &= ~trackBit(track);
        primed_owners[track][0] = primed_owners[track][1] = 0;
    }
    for (Voice& voice : voices) {
        if (all || voice.pending.track == track) {
            voice.pending.valid = false;
        }
        Glide& glide = voice.glide;
        Pitch* pitch = glide.pitch;
        if (!pitch || (!all && glide.track != track)) {
            continue;
        }
        // Stock runs its signed clamp after us. Finish the owned curve there
        // rather than leaving its last incremental step ticking across modes.
        if (pitch->track == glide.track && pitch->lane == glide.lane && pitch->type == kStepType &&
            glide.engine == audioEngine(glide.track)) {
            pitch->step = q31::subtract(pitch->target, pitch->current);
        }
        glide.pitch = nullptr;
    }
}

bool modeChanged(u32 track, bool poly)
{
    return (auto_tracks & trackBit(track)) && (((poly_tracks & trackBit(track)) != 0) != poly);
}

const MachineRecord* autoEvent(u32 track, u32 source, u32 mode)
{
    if (!audioLane(track, source) || mode > kLegato) {
        return nullptr;
    }
    const MachineRecord* record = owner(audioEngine(track));
    if (record && modeChanged(track, mode == kPoly)) {
        clearAuto(track);
    }
    return record;
}

void cancelPending(u32 track, u32 source, u32 pitch)
{
    for (Voice& voice : voices) {
        Pending& p = voice.pending;
        if (p.valid && p.track == track && p.source == source && p.pitch == pitch) {
            p.valid = false;
        }
    }
}

// 11a09398 runs once per voice in each 64-frame/44.1 kHz audio block.
// Q24 alpha[i] = round(2^24 * -expm1(-(64/44100)/(0.66*(i/256)^2))).
// Interpolate adjacent entries; zero M1 bypasses the RC entirely.
const u32 kRateQ24[] = {
    16777216, 16777216, 16777216, 16777214, 16775159, 16724570, 16470821, 15891080, 15011794,
    13945297, 12806377, 11678055, 10609698, 9625640,  8734273,  7934823,  7221746,  6587383,
    6023461,  5521901,  5075206,  4676625,  4320184,  4000651,  3713476,  3454712,  3220941,
    3009208,  2816951,  2641949,  2482275,  2336248,  2202405,  2079465,  1966308,  1861946,
    1765513,  1676242,  1593456,  1516552,  1444996,  1378312,  1316074,  1257901,  1203453,
    1152421,  1104529,  1059529,  1017195,  977321,   939725,   904236,   870702,   838983,
    808952,   780492,   753496,   727867,   703514,   680354,   658312,   637317,   617304,
    598213,   579989,   562581,   545941,   530024,   514790,   500199,   486218,   472811,
    459949,   447603,   435745,   424349,   413394,   402855,   392713,   382947,   373540,
    364474,   355733,   347302,   339165,   331311,   323725,   316396,   309312,   302463,
    295839,   289428,   283224,   277216,   271397,   265759,   260294,   254995,   249857,
    244871,   240033,   235337,   230777,   226348,   222045,   217863,   213798,   209845,
    206001,   202261,   198622,   195081,   191632,   188275,   185004,   181818,   178714,
    175688,   172738,   169862,   167057,   164320,   161650,   159045,   156502,   154020,
    151596,   149228,   146916,   144657,   142449,   140292,   138183,   136121,   134105,
    132134,   130205,   128319,   126473,   124666,   122898,   121167,   119473,   117814,
    116189,   114597,   113038,   111510,   110014,   108547,   107109,   105699,   104317,
    102962,   101634,   100330,   99052,    97798,    96567,    95360,    94175,    93012,
    91870,    90750,    89649,    88569,    87508,    86465,    85442,    84436,    83448,
    82477,    81524,    80586,    79665,    78759,    77869,    76993,    76132,    75286,
    74454,    73635,    72830,    72038,    71259,    70492,    69738,    68995,    68265,
    67546,    66838,    66141,    65456,    64780,    64115,    63461,    62816,    62181,
    61556,    60940,    60333,    59735,    59146,    58566,    57994,    57431,    56876,
    56328,    55789,    55257,    54733,    54216,    53707,    53205,    52709,    52221,
    51739,    51264,    50796,    50333,    49878,    49428,    48984,    48547,    48115,
    47689,    47268,    46853,    46444,    46039,    45640,    45247,    44858,    44474,
    44095,    43721,    43352,    42988,    42628,    42272,    41921,    41574,    41232,
    40894,    40559,    40229,    39903,    39581,    39263,    38949,    38638,    38331,
    38028,    37728,    37432,    37139,    36850,
};

// round(2^24 * log2(1 + i/64)) and round(2^30 * exp2(i/64)).
// Recover only the *ratio* of the next step from exp2, not exp2(log2(current));
// an absolute round trip could bias (or stall) the slow RC near its target.
const u32 kLogQ24[] = {
    0,        375270,   744810,   1108793,  1467383,  1820738,  2169009,  2512340,  2850868,
    3184728,  3514044,  3838941,  4159533,  4475935,  4788255,  5096595,  5401057,  5701737,
    5998727,  6292118,  6581994,  6868440,  7151536,  7431359,  7707984,  7981483,  8251926,
    8519380,  8783912,  9045584,  9304457,  9560591,  9814042,  10064867, 10313120, 10558852,
    10802114, 11042956, 11281425, 11517568, 11751428, 11983051, 12212479, 12439752, 12664911,
    12887994, 13109041, 13328087, 13545168, 13760320, 13973576, 14184969, 14394532, 14602297,
    14808293, 15012551, 15215099, 15415967, 15615181, 15812769, 16008758, 16203172, 16396036,
    16587377, 16777216,
};
const u32 kExpQ30[] = {
    1073741824,  1085434106, 1097253708, 1109202018, 1121280436, 1133490379, 1145833280, 1158310587,
    1170923762,  1183674286, 1196563654, 1209593378, 1222764986, 1236080024, 1249540052, 1263146652,
    1276901417,  1290805962, 1304861917, 1319070932, 1333434672, 1347954824, 1362633090, 1377471191,
    1392470869,  1407633882, 1422962010, 1438457051, 1454120821, 1469955159, 1485961921, 1502142985,
    1518500250,  1535035634, 1551751076, 1568648537, 1585730000, 1602997467, 1620452965, 1638098541,
    1655936265,  1673968228, 1692196547, 1710623359, 1729250827, 1748081133, 1767116489, 1786359126,
    1805811301,  1825475297, 1845353420, 1865448001, 1885761398, 1906295993, 1927054196, 1948038440,
    1969251188,  1990694927, 2012372174, 2034285470, 2056437387, 2078830522, 2101467502, 2124350982,
    2147483648u,
};

const u32 kOneQ24 = 1u << 24;
template <u32 Bits> u32 scale(u32 quantity, u32 fraction)
{
    return static_cast<u32>((q31::wide(quantity, fraction) + (1 << (Bits - 1))) >> Bits);
}

i32 logPitch(u32 pitch)
{
#if defined(__bfin__)
    u32 redundant;
    __asm__("%0.L = SIGNBITS %1;" : "=d"(redundant) : "d"(pitch));
    const u32 exponent = 30 - static_cast<u16>(redundant);
#else
    const u32 exponent = 31 - __builtin_clz(pitch);
#endif
    const u32 mantissa = (pitch << (30 - exponent)) & 0x3fffffffu;
    const u32 i = mantissa >> 24;
    return (exponent << 24) + kLogQ24[i] +
           scale<24>(kLogQ24[i + 1] - kLogQ24[i], mantissa & 0xffffffu);
}

u32 applyRatio(i32 pitch, i32 octaves)
{
    const u32 fraction = static_cast<u32>(octaves) & (kOneQ24 - 1);
    const u32 i = fraction >> 18;
    const u32 factor = kExpQ30[i] + scale<18>(kExpQ30[i + 1] - kExpQ30[i], fraction & 0x3ffffu);
    const i64 product = q31::wide(pitch, factor);
    const u32 shift = 30 - q31::shift_right(octaves, 24);
    // Round the positive 64-bit product without a target runtime shift helper.
    const u32 hi = static_cast<u32>(product >> 32);
    const u32 lo = static_cast<u32>(product);
    if (shift > 32) {
        return ((hi >> (shift - 33)) + 1) >> 1;
    }
    if (shift == 32) {
        return hi + (lo >> 31);
    }
    if (!shift) {
        return lo;
    }
    return (hi << (32 - shift)) + (lo >> shift) + ((lo >> (shift - 1)) & 1);
}

i32 nextPitch(i32 current, i32 target, i32 amount)
{
    if (amount <= 0 || current <= 0 || target <= 0 || current == target) {
        return target;
    }
    const bool up = target > current;
    const u32 error = up ? target - current : current - target;
    // floor(2^31 * (2^(0.1/1200) - 1)); never snap outside 0.1 cent.
    if (error <= static_cast<u32>(q31::wide(up ? current : target, 124047) >> 31)) {
        return target;
    }
    const u32 i = static_cast<u32>(amount) >> 23;
    const u32 alpha = kRateQ24[i] - scale<23>(kRateQ24[i] - kRateQ24[i + 1], amount & 0x7fffff);
    if (alpha == kOneQ24) {
        return target;
    }
    const i32 currentLog = logPitch(current);
    const i32 targetLog = logPitch(target);
    const i32 movement = scale<24>(up ? targetLog - currentLog : currentLog - targetLog, alpha);
    const u32 next = applyRatio(current, up ? movement : -movement);
    // Advance at least one increment unit until the near-target snap. Use
    // directional bounds here as well as stock's signed clamp, on both slopes.
    if (up) {
        return next >= static_cast<u32>(target)    ? target
               : next <= static_cast<u32>(current) ? current + 1
                                                   : static_cast<i32>(next);
    }
    return next <= static_cast<u32>(target)    ? target
           : next >= static_cast<u32>(current) ? current - 1
                                               : static_cast<i32>(next);
}
} // namespace

extern "C" {
ToneAudio* sdkToneAudio() __asm__("sdk_tone_audio");
void sdkToneAdjust(void*, u32, i32*) __asm__("sdk_tone_adjust");
u32 sdkAutoPortamentoRetune(void*, u32, u32) __asm__("sdk_auto_portamento_retune");
u32 sdkAutoPortamentoStart(void*, u32, u32) __asm__("sdk_auto_portamento_start");
void sdkAutoPortamentoTarget(Pitch*, u32, u32, i32, i32, u32) __asm__("sdk_auto_portamento_target");
void sdkAutoPortamentoNoteOn(u32, u32, u32, u32, u32, u32, u32,
                             u32) __asm__("sdk_auto_portamento_note_on");
void sdkAutoPortamentoRelease(u32, u32, u32, u32, u32) __asm__("sdk_auto_portamento_release");
// Entry trampoline: resume 8d51e268 after replaying its displaced prologue.
void sdkAutoPortamentoReleaseStock(u32, u32, u32, u32,
                                   u32) __asm__("sdk_auto_portamento_release_stock");
u32 sdkAutoPortamentoReturns(u32, u32, u32) __asm__("sdk_auto_portamento_returns");
void sdkAutoPortamentoPrepare(u32, u32, u32, u32) __asm__("sdk_auto_portamento_prepare");
u32 sdkAutoPortamentoSetup(Pitch*, u32, u32, i32, u32) __asm__("sdk_auto_portamento_setup");
void sdkAutoPortamentoStep(Pitch*, const i32*) __asm__("sdk_auto_portamento_step");
void sdkAutoPortamentoReset(u32) __asm__("sdk_auto_portamento_reset");
}

static void admit(const MachineRecord* record, u32 manager, u32 track, u32 pitch, u32 velocity,
                  u32 mode, u32 source, u32 throttle, u32 token)
{
    const auto on = stock<void(u32, u32, u32, u32, u32, u32, u32, u32)>(OPXY_STOCK(8d51ddc4));
    if (!record) {
        on(manager, track, pitch, velocity, mode, source, throttle, token);
        return;
    }
    const u32 engine = static_cast<u32>(reinterpret_cast<Address>(record->number));
    const auto keys = held(track, source);
    const bool poly = mode == kPoly;
    // Stock can keep the gate open whenever this lane was held. A repeat
    // of its sole key is not a new pitch transition, or a new phrase.
    const bool continuing = !poly && !keys.empty();
    const bool overlap = !poly && keys.another(pitch);
    if (!poly && !continuing) {
        primed_owners[track][source] = 0;
    }
    const i32 from = poly && !keys.empty() && glideEnabled(record, track)
                         ? soundingAnchor(keys, manager, engine, track, source, pitch)
                         : 0;
    const Event admission{manager, engine, track, source,  pitch,
                          from,    poly,   false, overlap, continuing && !overlap};
    const Event* previous = event;
    event = &admission;
    on(manager, track, pitch, velocity,
       poly         ? kPoly
       : continuing ? kLegato
                    : kMono,
       source, throttle, token);
    event = previous;
}

static bool priorityEvent(const MachineRecord* record, u32 manager, u32 track, u32 source,
                          u32 pitch, bool down, u32 velocity, u32 throttle, u32 token)
{
    if (!record->controls->priority_slot || pitch >= 128) {
        return false;
    }
    PriorityKeys& keys = priority_keys[track][source];
    // Do not take over a phrase still owned by Poly after a play-mode change.
    if (held(track, source).empty()) {
        keys.count = 0;
    } else if (!keys.count) {
        return false;
    }
    const bool continuing = keys.count != 0;
    const bool known = keys.remove(pitch);
    if (down) {
        keys.order[keys.count++] = static_cast<u8>(pitch);
        keys.velocity[pitch] = static_cast<u8>(velocity);
        keys.token[pitch] = token;
    } else {
        if (!known) {
            return continuing;
        }
        if (!keys.count) {
            return false; // The last release follows the normal AUTO path.
        }
    }
    const u32 priority = shiftField(record, track, at<const volatile i32>(trackWord(track, 0)),
                                    record->controls->priority_slot - parameter_slots - 1);
    const u32 next = keys.winner(priority);
    const u32 prior = keys.sounding;
    if (continuing && next == prior) {
        return true;
    }
    keys.sounding = next;
    // Retarget before removing the old identity. The open gate supplies the
    // glide origin; stock's exact-key release then only erases the old key.
    admit(record, manager, track, next, keys.velocity[next], kLegato, source,
          down && next == pitch ? throttle : 0, keys.token[next]);
    if (continuing) {
        sdkAutoPortamentoReleaseStock(manager, track, prior, kLegato, source);
    }
    return true;
}

extern "C" void sdkAutoPortamentoNoteOn(u32 manager, u32 track, u32 pitch, u32 velocity, u32 mode,
                                        u32 source, u32 throttle, u32 token)
{
    if (ToneAudio* audio = sdkToneAudio()) {
        tone_note_on(*audio, track, pitch);
    }
    const MachineRecord* record = autoEvent(track, source, mode);
    if (record && mode != kPoly &&
        priorityEvent(record, manager, track, source, pitch, true, velocity, throttle, token)) {
        return;
    }
    admit(record, manager, track, pitch, velocity, mode, source, throttle, token);
}

extern "C" void sdkAutoPortamentoRelease(u32 manager, u32 track, u32 pitch, u32 mode, u32 source)
{
    const MachineRecord* record = autoEvent(track, source, mode);
    if (!record || mode == kPoly) {
        if (record && (poly_tracks & trackBit(track))) {
            cancelPending(track, source, pitch);
        }
        sdkAutoPortamentoReleaseStock(manager, track, pitch, mode, source);
        return;
    }
    if (priorityEvent(record, manager, track, source, pitch, false, 0, 0, 0)) {
        return;
    }
    const auto keys = held(track, source);
    const bool actual = keys.contains(pitch);
    const u32 engine = static_cast<u32>(reinterpret_cast<Address>(record->number));
    const Event release{
        manager, engine, track, source, pitch, 0, false, true, actual && keys.another(pitch),
        false};
    if (actual) {
        if (!release.overlaps) {
            primed_owners[track][source] = 0;
        }
        cancelPending(track, source, pitch);
    }
    const Event* previous = event;
    event = &release;
    sdkAutoPortamentoReleaseStock(manager, track, pitch, release.overlaps ? kLegato : kMono,
                                  source);
    event = previous;
}

extern "C" u32 sdkAutoPortamentoReturns(u32 manager, u32 track, u32 source)
{
    // The veneer has already handled stock's drum exclusion. Only a
    // matching AUTO release scope may override the normal synth scan.
    if (!event || !event->release || event->manager != manager || event->track != track ||
        event->source != source) {
        return 1;
    }
    return event->overlaps;
}

extern "C" void sdkAutoPortamentoPrepare(u32 voice, u32 track, u32 source, u32 pitch)
{
    const Event* e = event;
    if (!e || !matches(*e, track, source, pitch) || (e->release && !e->overlaps)) {
        if (track >= kTracks || !(poly_tracks & trackBit(track)) || gui_role()) {
            return;
        }
        const u32 slot = byte(voice);
        if (slot >= kVoices) {
            return;
        }
        Pending& p = voices[slot].pending;
        // Unscoped stock repitch can replace a queued identity, but a refresh
        // of the same key cannot consume the actual deferred admission.
        if (p.valid && (poly_tracks & trackBit(p.track)) &&
            (p.track != track || p.source != source || p.pitch != pitch ||
             p.engine != audioEngine(track))) {
            p.valid = false;
        }
        return;
    }
    const u32 slot = byte(voice);
    if (slot >= kVoices) {
        return;
    }
    if (e->poly && e->from <= 0) {
        voices[slot].pending.valid = false;
        return;
    }
    const u32 bit = trackBit(track);
    auto_tracks |= bit;
    if (e->poly) {
        poly_tracks |= bit;
    }
    voices[slot].pending = Pending{e->engine,
                                   e->from,
                                   static_cast<u8>(track),
                                   static_cast<u8>(source),
                                   static_cast<u8>(pitch),
                                   true,
                                   e->overlaps};
}

// Result 0 preserves both original stack arguments. Otherwise bit 0 selects
// stock type 1, and all remaining bits are the amount to pass to 8d51a6d2.
extern "C" u32 sdkAutoPortamentoSetup(Pitch* pitch, u32 track, u32 source, i32 target, u32 origin)
{
    if (!audioLane(track, source)) {
        return 0;
    }
    const u32 engine = audioEngine(track);
    const MachineRecord* record = owner(engine);
    if (!record && !auto_tracks) {
        return 0;
    }
    const u32 address = static_cast<u32>(reinterpret_cast<Address>(pitch));
    const u32 voice = address - kVoicePitch;
    const u32 slot = byte(voice);
    if (!record) {
        clearAuto(track);
        // This stock setup may also reuse a physical slot from another lane
        // or track. Its new pitch belongs entirely to stock.
        if (slot < kVoices) {
            voices[slot].pending.valid = false;
            voices[slot].glide.pitch = nullptr;
        }
        return 0;
    }
    const bool poly = static_cast<i32>(word(trackWord(track, kPlayModeWord))) < kFirstMonoWord;
    if (modeChanged(track, poly)) {
        clearAuto(track);
    }
    // A tune refresh may still visit a different engine's release tail after
    // this track was reassigned. It is not the opted-in instrument.
    if (poly && word(voice + kVoiceEngine) != engine) {
        return 0;
    }
    if (slot >= kVoices) {
        return kStepType;
    }
    Pending& p = voices[slot].pending;
    Glide& glide = voices[slot].glide;
    const u32 lane = 1 - source; // 8d51a6d2 stores (source == 0).
    const u32 offset = laneOffset(track, lane);
    const bool immediate = origin == KImmediateStart;
    const bool admitted = p.valid && p.engine == engine && p.track == track && p.source == source &&
                          ((origin == KDeferredStart && byte(voice + kVoiceNote) == p.pitch) ||
                           (immediate && event && matches(*event, track, source, p.pitch) &&
                            (!event->release || event->overlaps)));
    if (poly) {
        if (origin == KDeferredStart) {
            const i32 from = admitted && byte(voice + kVoiceGate) ? p.from : 0;
            p.valid = false;
            glide.pitch = nullptr;
            if (from > 0 && from != target && held(track, source).contains(p.pitch) &&
                glideEnabled(record, track)) {
                // This stock initializer immediately consumes the seed into
                // both +4 and +0xc, then registers its own lane history owner.
                // No other voice's pitch record is written.
                const u32 policy = arm(glide, pitch, engine, record, track, lane);
                *at<volatile i32>(kHistory + offset) = from;
                return policy;
            }
        } else if ((immediate || origin == KForcedRefresh) && matches(glide, pitch, track, lane) &&
                   glide.engine == engine && pitch->type == kStepType && pitch->track == track &&
                   pitch->lane == lane && pitch->target == target) {
            // Let stock run the normal refresh. Restore this voice's base and
            // interpolation origin at render, never borrow the lane's history.
            if (!glide.refreshCurrent) {
                glide.refreshCurrent = pitch->current;
                glide.refreshOutput = pitch->output;
            }
        } else {
            glide.pitch = nullptr;
        }
        return kStepType; // No parallel stock glide, including on an old retune.
    }
    if (admitted) {
        p.valid = false;
        u32& primed = primed_owners[track][source];
        const bool repeat = immediate && event->soleRepeat;
        const bool seed = (p.overlaps || repeat) && primed &&
                          word(kHistoryOwners + offset) == primed && glideEnabled(record, track) &&
                          word(kHistory + offset) != 0;
        primed = address;
        if (seed && p.overlaps) {
            return arm(glide, pitch, engine, record, track, lane);
        }
        // Stock's immediate path still publishes the old gate's note here.
        // A sole-key repeat can keep its own running curve, but can't seed one.
        if (seed && repeat && target == pitch->target && byte(voice + kVoiceNote) == p.pitch &&
            matches(glide, pitch, track, lane) && pitch->type == kStepType &&
            pitch->track == track && pitch->lane == lane && glide.engine == engine &&
            word(kHistoryOwners + offset) == address) {
            return kStepType | kSeed;
        }
        glide.pitch = nullptr;
        return kStepType;
    }
    // A deferred start with no matching admission has reused the slot. A
    // live retune must not consume its queued note or truncate its own RC.
    if (origin == KDeferredStart) {
        p.valid = false;
    } else if (matches(glide, pitch, track, lane) && glide.engine == engine &&
               pitch->type == kStepType && pitch->track == track && pitch->lane == lane &&
               word(kHistoryOwners + offset) == address &&
               (origin != KForcedRefresh || target == pitch->target)) {
        return kStepType | kSeed;
    }
    glide.pitch = nullptr;
    return kStepType;
}

// Stock computes the new key before a legato voice stores it. Carry that key
// and the start kind through the synchronous call, not through a saved PC:
// a player can also change the increment, and a renderer refresh has no key.
static u32 keyPitch(void* voice, u32 key, u32 flag, Origin origin)
{
    ToneAudio* audio = sdkToneAudio();
    if (audio) {
        audio->voice = static_cast<u8*>(voice) + kVoicePitch;
        audio->key = (key & 0xff) + 1;
    }
    pitch_origin = flag ? KForcedRefresh : origin;
    const u32 result = stock<u32(void*, u32, u32)>(OPXY_STOCK(8d51aa70))(voice, key, flag);
    pitch_origin = KForcedRefresh;
    if (audio) {
        audio->key = 0;
    }
    return result;
}

u32 sdkAutoPortamentoRetune(void* voice, u32 key, u32 flag)
{
    return keyPitch(voice, key, flag, KImmediateStart);
}

u32 sdkAutoPortamentoStart(void* voice, u32 key, u32 flag)
{
    return keyPitch(voice, key, flag, KDeferredStart);
}

void sdkAutoPortamentoTarget(Pitch* pitch, u32 track, u32 source, i32 target, i32 amount, u32 type)
{
    sdkToneAdjust(pitch, track, &target);
    const u32 policy = sdkAutoPortamentoSetup(pitch, track, source, target, pitch_origin);
    if (policy) {
        amount = policy & ~kStepType;
        type = kStepType;
    }
    stock<void(Pitch*, u32, u32, i32, i32, u32)>(OPXY_STOCK(8d51a6d2))(pitch, track, source, target,
                                                                       amount, type);
}

extern "C" void sdkAutoPortamentoStep(Pitch* pitch, const i32* controls)
{
    if (!auto_tracks) {
        return;
    }
    const u32 voice = static_cast<u32>(reinterpret_cast<Address>(pitch)) - kVoicePitch;
    // The renderer gets these DSP words using B[voice + 0x55] at 11a0934e.
    const u32 track = byte(voice + kVoiceTrack);
    if (track >= kTracks || !(auto_tracks & trackBit(track))) {
        return;
    }
    if (modeChanged(track, controls[kPlayModeWord] < kFirstMonoWord)) {
        clearAuto(track);
        return;
    }
    const u32 slot = byte(voice);
    if (slot >= kVoices) {
        return;
    }
    Glide& glide = voices[slot].glide;
    if (!matches(glide, pitch, track, pitch->lane) || pitch->track != track ||
        pitch->type != kStepType || glide.engine != audioEngine(track)) {
        return;
    }
    if (glide.refreshCurrent) {
        pitch->current = glide.refreshCurrent;
        pitch->output = glide.refreshOutput;
        glide.refreshCurrent = 0;
    }
    const i32 next =
        nextPitch(pitch->current, pitch->target, glideAmount(glide.machine, track, controls));
    pitch->step = q31::subtract(next, pitch->current);
    if (next == pitch->target) {
        glide.pitch = nullptr;
    }
}

extern "C" void sdkAutoPortamentoReset(u32 track)
{
    if (gui_role()) {
        return;
    }
    const bool all = track == 255 || track == static_cast<u32>(-1);
    if (!all && track >= kTracks) {
        return;
    }
    clearAuto(all ? kTracks : track);
}
