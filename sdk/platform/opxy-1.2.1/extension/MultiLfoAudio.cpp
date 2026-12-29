// The audio role's evaluation of the four LFOs (MultiLfoAudio.hpp).
#include "MultiLfoAudio.hpp"
#if defined(OPXY_MULTI_LFO_FAST) && defined(OPXY_L2_DATA)
#include "../runtime/L2Data.hpp"
#include "../runtime/CodeCache.hpp"

namespace opxy::platform::multi_lfo {
/// Validated audio pool offered by L2 startup, consumed once before the first project.
static l2_loader::data::Data* pendingPool;
}
// The loader publishes the address once in normal zero-initialized memory.
// No LFO-specific SRAM read or write is needed at startup.
extern "C" {
opxy::u32 sdk_multi_lfo_l2_base __asm__("sdk_multi_lfo_l2_base");
void sdkLfoReserve(opxy::platform::l2_loader::data::Data*) __asm__("sdk_lfo_reserve");
/// A browser selection without Multi LFO resolves this call to its no-op.
void sdkLfoReserve(opxy::platform::l2_loader::data::Data* pool)
{
    using namespace opxy::platform::multi_lfo;
    pendingPool = pool;
    if (enabled()) { // Built in. File registration comes later on a loader base.
        filesReady();
    }
}
}
#else
extern "C" void sdkLfoReserve(void*) __asm__("sdk_lfo_reserve");
/// A kit can select the L2 loader independently of the fast-memory extension.
void sdkLfoReserve(void*)
{
}
#endif

namespace opxy {
namespace platform {
namespace multi_lfo {
/// Run only at startup. An absent or refused file leaves the whole pool for sends.
/// Check the pool and publish its floor together, before any voice can own a row.
void filesReady()
{
#if defined(OPXY_MULTI_LFO_FAST) && defined(OPXY_L2_DATA)
    const InterruptsMasked masked;
    auto* const pool = pendingPool;
    pendingPool = nullptr;
    if (pool && enabled() && l2_loader::data::reserve_lfo(*pool)) {
        sdk_multi_lfo_l2_base = l2_loader::data::kFloor;
    }
#endif
}

namespace {
// Each stock LFO state (a voice's at +0x98, or a track's) has a state per
// copy, made from stock's own state the first time a copy runs there, so
// fields stock sets once per voice start from stock's values; a note start
// then resets it as stock resets its own. Voices and tracks are fixed stock
// objects, so their states keep their addresses. Each remembers the track it
// last ran for: a swap exchanges the states of that track only.
/// Fixed capacity for voice and track state addresses.
const u32 kStates = 64;
/// One stock oscillator state preserved byte for byte.
using Copy = unsigned char[state_bytes];
#if defined(OPXY_MULTI_LFO_FAST) && defined(OPXY_L2_DATA)
// Keys and ownership stay in ordinary BSS, so stale L2 data is never
// interpreted as a live voice. Populate a row only when its voice first runs.
struct alignas(4) Row {
    Copy state[copies];
};
Row fallback[kStates];
static_assert(sizeof(fallback) <= l2_loader::data::kLfoBytes, "LFO state exceeds L2 reservation");
#endif
/// Background states belonging to one stable stock state address.
struct Owned {
    /// Stock voice or track state address, zero for an unused row.
    Address key;
    /// Track that last rendered or reset the state.
    u32 track;
#if defined(OPXY_MULTI_LFO_FAST) && defined(OPXY_L2_DATA)
    Copy* state;
#else
    /// One oscillator state per background copy.
    alignas(4) Copy state[copies];
#endif
};
/// Fixed table keyed by stock oscillator address.
Owned owned[kStates];

/// Look up background state for a stock oscillator.
/// @param stockState Address of the stock oscillator.
/// @param create Allocate a row if the voice has no copies yet.
/// @param track Current owner. Reseed inactive copies too when a voice changes tracks.
/// @return Matching row, or null if absent or full.
Owned* find(Address stockState, bool create, u32 track)
{
    u32 at = static_cast<u32>(static_cast<u32>(stockState >> 2) * 2654435761u) >> 26;
    for (u32 n = 0; n < kStates; ++n, at = (at + 1) & (kStates - 1)) {
        Owned& o = owned[at];
        if (o.key && o.key != stockState) {
            continue;
        }
        if (o.key && o.track == track) {
            return &o;
        }
        if (!o.key) {
            if (!create) {
                return nullptr;
            }
#if defined(OPXY_MULTI_LFO_FAST) && defined(OPXY_L2_DATA)
            Row* rows = sdk_multi_lfo_l2_base ? platform::at<Row>(sdk_multi_lfo_l2_base) : fallback;
            o.state = rows[at].state;
#endif
            o.key = stockState;
        }
        o.track = track;
        const unsigned char* from = reinterpret_cast<const unsigned char*>(stockState);
        for (u32 c = 0; c < copies; ++c) {
            for (u32 i = 0; i < state_bytes; ++i) {
                o.state[c][i] = from[i];
            }
        }
        return &o;
    }
    return nullptr; // full: copies do not run there
}

// Same 96 saves, with a 16-bit tag for the track, scope and word.
// Only written entries below depth are ever read, including on warm boot.
/// Maximum simultaneous saves across nested instrument passes.
const u32 kDepth = 96;
static_assert(instruments == 8 && TrackAfter < 4 && sizeof(unsigned short) == 2,
              "restore tag layout");
#ifdef OPXY_MULTI_LFO_FAST
// The CPU memory map bounds both ranges beside the stock data moves.
static_assert(kDepth == OPXY_LFO_DEPTH && sizeof(i32) == 4, "L1 parameter restore layout");
inline i32& originalAt(u32 n)
{
    return at<i32>(OPXY_LFO_ORIGINALS)[n];
}
inline unsigned short& tagAt(u32 n)
{
    return at<unsigned short>(OPXY_LFO_TAGS)[n];
}
#else
/// Original parameter values when fast memory is disabled.
i32 savedOriginals[kDepth];
/// Packed parameter indices, render scopes and tracks for the saved values.
unsigned short tags[kDepth];
/// @param n Stack index.
/// @return Original parameter at that index.
inline i32& originalAt(u32 n)
{
    return savedOriginals[n];
}
/// @param n Stack index.
/// @return Owner and destination tag at that index.
inline unsigned short& tagAt(u32 n)
{
    return tags[n];
}
#endif
/// Number of outstanding parameter restores.
u32 depth;

/// Save a parameter before the next oscillator modifies it.
/// @param track Owning track.
/// @param scope Render scope responsible for restoration.
/// @param index Destination parameter index.
/// @param original Value before modulation.
/// @return False when the bounded stack is full.
bool saveWord(u32 track, u32 scope, u32 index, i32 original)
{
    if (depth == kDepth) {
        return false;
    }
    tagAt(depth) = static_cast<unsigned short>((index << 5) | (scope << 3) | track);
    originalAt(depth++) = original;
    return true;
}

/// Undo consecutive writes for a single owner in reverse order.
/// @param track Owning track.
/// @param scope Completed render scope.
void putBack(u32 track, u32 scope)
{
    const u32 owner = (scope << 3) | track;
    u32 cursor = depth;
    if (!cursor) {
        return;
    }
    u32 tag = tagAt(cursor - 1);
    if ((tag & 31u) != owner) {
        return;
    }
    i32* params = stock_lfo::words(track);
    do {
        params[tag >> 5] = originalAt(--cursor);
        if (!cursor) {
            break;
        }
        tag = tagAt(cursor - 1);
    } while ((tag & 31u) == owner);
    depth = cursor;
}

// Whether stock's LFO applied in the voice being rendered, and per track
// before and after its voices: only then does its own restore run.
/// Whether stock modulation ran for this voice.
bool stock_voice;
/// Stock restore flags for passes before voice rendering.
bool stock_before[instruments];
/// Stock restore flags for the pass following voice rendering.
bool stock_after[instruments];
// The voice being rendered pushed copies' words.
/// Whether this voice has outstanding background parameter writes.
bool copies_voice;
/// One plus the background slot. Zero selects the stock publisher.
u32 runningCopy;
/// Latest waveform and depth, one atomic word per track and background slot.
/// The bottom six bits hold the destination plus one. Zero denotes no report.
volatile u32 readings[tracks][copies];

/// Stable addresses in the stock tables and the SDK's audio settings.
/// No parameter values or caller-supplied word pointers survive a pass.
struct Bindings {
    /// Stock LFO type for this track.
    u32* type;
    /// Stock enable flag, null until first use.
    unsigned char* on;
    /// Destination and original saved by the stock evaluator.
    i32* slot;
    /// Parameter value before the last stock write.
    i32* original;
    /// Settings storage updated in place at block start.
    const Settings* row;
};

/// @param track Valid instrument track.
/// @return Audio-owned bindings for this track, initialized on its first use.
inline const Bindings& bindings(u32 track)
{
    static Bindings table[instruments];
    Bindings& b = table[track];
    if (!b.on) {
        b.type = &stock_lfo::type(track);
        b.slot = &stock_lfo::slotIndex(track);
        b.original = &stock_lfo::slotOriginal(track);
        b.row = audioRow(track);
        b.on = &stock_lfo::onFlag(track);
    }
    return b;
}

/// Borrow the visible controls for a whole pass. Each copy replaces all
/// eight words. Modulated destinations remain live until their own restore.
struct PassControls {
    /// Live control words for this track.
    i32* controls;
    /// Stock type table entry.
    u32& type;
    /// Stock enable flag.
    unsigned char& on;
    /// Type to restore before evaluating the visible oscillator.
    u32 stockType;
    /// Enable flag to restore.
    unsigned char stockOn;
    /// Visible settings before the first background call.
    i32 saved[words];

    /// @param b Stable addresses for this instrument.
    /// @param trackWords Live parameter table borrowed for this pass.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    PassControls(const Bindings& b, Address trackWords)
        : controls(reinterpret_cast<i32*>(trackWords) + first_word), type(*b.type), on(*b.on),
          stockType(type), stockOn(on)
    {
        on = 1;
        for (u32 i = 0; i < words; ++i) {
            saved[i] = controls[i];
        }
    }

    /// @param s Complete settings of the next eligible oscillator.
    void install(const Settings& s)
    {
        type = s.type;
        for (u32 i = 0; i < words; ++i) {
            controls[i] = s.words[i];
        }
    }

    /// Return the type, flag and controls to the visible oscillator.
    ~PassControls()
    {
        for (u32 i = 0; i < words; ++i) {
            controls[i] = saved[i];
        }
        type = stockType;
        on = stockOn;
    }
};

/// @param track Instrument track.
/// @param trackWords Live parameter table, including locked values.
/// @return Eligible voice passes for the visible LFO. Unknown types
/// keep both stock checks. A page edit must not be required to reroute it.
u32 visiblePasses(u32 track, Address trackWords)
{
    if (!stock_lfo::on(track)) {
        return 0;
    }
    const u32 type = stock_lfo::type(track);
    const i32* live = reinterpret_cast<const i32*>(trackWords) + first_word;
    return validType(type) ? stock_lfo::passBits(type, live) : 0x11u;
}

/// Apply background oscillators before the visible one.
/// @param state Stock oscillator state address.
/// @param track Instrument track.
/// @param trackWords Live parameter table address.
/// @param pass Stock render pass.
/// @param scope Lifetime of any saved parameters.
/// @param all Packed routes captured once for the entire pass.
/// @return Whether a copy saved a parameter.
bool evaluateCopies(Address state, u32 track, Address trackWords, u32 pass, u32 scope, u32 all)
{
    bool pushed = false;
    const u32 mask = (all >> (4 * pass)) & 7u;
    // Seed even a nonmatching first pass before stock can advance its phase.
    // A page exchange must also know this voice's current owner.
    Owned* o = (mask || (all && (pass == 0 || pass == 2))) ? find(state, true, track) : nullptr;
    if (o && mask) {
        const Bindings& b = bindings(track);
        PassControls controls(b, trackWords);
        i32& slot = *b.slot;
        i32& original = *b.original;
        const i32 stockSlot = slot;
        const i32 stockOriginal = original;
        const Settings* row = b.row;
        i32 lastSaved = -1;
        for (u32 c = 0; c < copies; ++c) {
            if (!(mask & (1u << c))) {
                continue;
            }
            controls.install(row[c]);
            slot = -1;
            runningCopy = c + 1;
            stock_lfo::evaluate(reinterpret_cast<Address>(o->state[c]), track, trackWords, pass);
            // Consecutive writes to one destination compose in place.
            // Restore only the value from before the first write. Never
            // merge saves across a pass, a track or a failed stack push.
            if (static_cast<u32>(slot) < 58 && slot != lastSaved) {
                if (saveWord(track, scope, static_cast<u32>(slot), original)) {
                    lastSaved = slot;
                    pushed = true;
                } else {
                    stock_lfo::words(track)[slot] = original;
                }
            }
        }
        runningCopy = 0;
        slot = stockSlot;
        original = stockOriginal;
    }
    return pushed;
}
} // namespace

u32 voicePass0(Address state, u32 track, Address trackWords)
{
    // A voice whose restore never ran must not leave its words modulated.
    while (depth) {
        const u32 tag = tagAt(depth - 1);
        if (((tag >> 3) & 3u) != VoiceScope) {
            break;
        }
        stock_lfo::words(tag & 7u)[tag >> 5] = originalAt(--depth);
    }
    const u32 all = track < instruments ? routes(track) : 0;
    copies_voice = evaluateCopies(state, track, trackWords, 0, VoiceScope, all);
    const u32 visible = visiblePasses(track, trackWords);
    stock_voice = (visible & 1u) && stock_lfo::evaluate(state, track, trackWords, 0);
    // The renderer uses the same flag for skipping pass 1 and restoring.
    // A successful stock call has already finished the visible oscillator.
    return (stock_voice || copies_voice) && !(all & 0x70u) && (stock_voice || !(visible & 0x10u));
}

u32 voicePass1(Address state, u32 track, Address trackWords)
{
    const u32 all = track < instruments ? routes(track) : 0;
    if (all & 0x70u) {
        const bool pushed = evaluateCopies(state, track, trackWords, 1, VoiceScope, all);
        copies_voice = copies_voice || pushed;
    }
    if (!stock_voice && (visiblePasses(track, trackWords) & 0x10u)) {
        stock_voice = stock_lfo::evaluate(state, track, trackWords, 1) != 0;
    }
    return stock_voice || copies_voice ? 1 : 0;
}

void voiceRestore(u32 track)
{
    // When all copies run per track the assembly uses stock's voice path.
    // That path calls restore only after a successful stock evaluation.
    if (track >= instruments || !(routes(track) & 0x77u) || stock_voice) {
        stock_lfo::restore(track);
    }
    putBack(track, VoiceScope);
    stock_voice = copies_voice = false;
}

void exchangeStates(u32 track, u32 slot)
{
    if (slot >= copies) {
        return;
    }
    for (u32 n = 0; n < kStates; ++n) {
        Owned& o = owned[n];
        if (!o.key || o.track != track) {
            continue;
        }
        unsigned char* stockState = reinterpret_cast<unsigned char*>(o.key);
        for (u32 i = 0; i < state_bytes; ++i) {
            const unsigned char b = stockState[i];
            stockState[i] = o.state[slot][i];
            o.state[slot][i] = b;
        }
    }
}

// Aux tracks run together before the instrument passes and restore in ascending
// order. Each needs its own small stack, independent of the 96 instrument saves.
/// One Aux track with separate phases and a local restore stack.
struct AuxState {
    /// Oscillator phase per background copy.
    u32 phase[copies];
    /// Original values in evaluation order.
    i32 original[copies];
    /// Saved destination indices.
    unsigned char index[copies];
    /// Pending restores on this Aux track.
    unsigned char count;
};
static AuxState aux[tracks - instruments];

/// @param track Validated track receiving a pattern row.
/// @param[out] out Native controls before subsequent stock edits and locks.
void readAudioFront(u32 track, Settings& out)
{
    out.type = track < instruments ? stock_lfo::type(track) : 0;
    out.on = stock_lfo::onFlag(track) ? 1 : 0;
    const i32* source = stock_lfo::words(track) + first_word;
    for (u32 i = 0; i < settingWords(track); ++i) out.words[i] = source[i];
}

void apply(u32 track, u32* auxPhase)
{
    // take writes the entire record on success. Skip clearing it on every idle audio block.
    Change change; // NOLINT(cppcoreguidelines-pro-type-member-init)
    while (take(track, change)) {
        readings[track][change.slot] = 0;
        // Recompute only on edits. Each pass has one bit for each copy.
        u32& mask = routes(track);
        mask &= ~(0x11111u << change.slot);
        if (track < instruments && change.next.on) {
            mask |= stock_lfo::passBits(change.next.type, change.next.words) << change.slot;
        }
        if (change.boundary) {
            // Stock delivers controls independently. A later type change owns
            // the whole instrument. Preserve individual newer locks and edits.
            const Settings& before = *change.boundary;
            if (track < instruments) {
                u32& type = stock_lfo::type(track);
                if (type != before.type && type != change.stock.type) continue;
                type = change.stock.type;
            }
            unsigned char& on = stock_lfo::onFlag(track);
            if ((on ? 1u : 0u) == before.on) on = change.stock.on ? 1 : 0;
            i32* target = stock_lfo::words(track) + first_word;
            for (u32 i = 0; i < settingWords(track); ++i) {
                if (target[i] == before.words[i]) target[i] = change.stock.words[i];
            }
        }
        if (!change.swap) {
            continue;
        }
        // Stock may already have delivered the new page and subsequent edits.
        // Only replace a complete old snapshot. Comparing fields separately can
        // switch a newly enabled LFO back off after a same-frame destination edit.
        u32& type = stock_lfo::type(track);
        unsigned char& on = stock_lfo::onFlag(track);
        i32* w = stock_lfo::words(track) + first_word;
        bool leaving =
            (track >= instruments || type == change.next.type) && (on ? 1u : 0u) == change.next.on;
        for (u32 i = 0; leaving && i < settingWords(track); ++i) {
            leaving = w[i] == change.next.words[i];
        }
        if (leaving) {
            if (track < instruments) {
                type = change.stock.type;
            }
            on = change.stock.on ? 1 : 0;
            for (u32 i = 0; i < settingWords(track); ++i) {
                w[i] = change.stock.words[i];
            }
        }
        if (track < instruments) {
            exchangeStates(track, change.slot);
        } else if (auxPhase) {
            u32& saved = aux[track - instruments].phase[change.slot];
            const u32 previous = *auxPhase;
            *auxPhase = saved;
            saved = previous;
        }
    }
}

void auxReset(u32 track)
{
    if (track < instruments || track >= tracks) {
        return;
    }
    for (u32& phase : aux[track - instruments].phase) {
        phase = 0;
    }
}

void auxPass(u32 track, u32* phase, i32* params)
{
    if (track < instruments || track >= tracks) {
        return;
    }
    if (pendingEdit(track)) {
        apply(track, phase);
    }
    if (!hasCopies(track)) {
        return;
    }
    AuxState& row = aux[track - instruments];
    i32& slot = stock_lfo::slotIndex(track);
    i32& original = stock_lfo::slotOriginal(track);
    const i32 previous = slot;
    const i32 previousValue = original;
    i32 held[4];
    for (u32 i = 0; i < 4; ++i) {
        held[i] = params[first_word + i];
    }
    for (u32 c = 0; c < copies; ++c) {
        const Settings& s = audio(track, c);
        if (!s.on || row.count == copies) {
            continue;
        }
        // The Aux oscillator only reads rate, depth, group and target.
        // Its speed and target lookups require nonnegative Q31 controls.
        if (s.words[0] < 0 || s.words[2] < 0 || s.words[3] < 0) {
            continue;
        }
        for (u32 i = 0; i < 4; ++i) {
            params[first_word + i] = s.words[i];
        }
        slot = -1;
        runningCopy = c + 1;
        stock_lfo::evaluateAux(&row.phase[c], track, params);
        if (static_cast<u32>(slot) < 58) {
            row.index[row.count] = static_cast<unsigned char>(slot);
            row.original[row.count++] = original;
        }
    }
    runningCopy = 0;
    for (u32 i = 0; i < 4; ++i) {
        params[first_word + i] = held[i];
    }
    slot = previous;
    original = previousValue;
}

void auxRestore(u32 track)
{
    if (track < instruments || track >= tracks) {
        return;
    }
    stock_lfo::restore(track);
    AuxState& row = aux[track - instruments];
    while (row.count) {
        const u32 i = --row.count;
        stock_lfo::words(track)[row.index[i]] = row.original[i];
    }
}

u32 trackPass(Address state, u32 track, Address trackWords, u32 pass)
{
    // Pass 2 is the first LFO site of a track's block: nothing of the track is
    // being evaluated or waits for its restore.
    if (pass == 2 && track < tracks && pendingEdit(track)) {
        apply(track);
    }
    const u32 scope = pass == 4 ? TrackAfter : TrackBefore;
    const u32 all = track < instruments ? routes(track) : 0;
    // Only filter destinations can reach pass 4. Check once here, before
    // looking up the state or installing controls. Never cache across edits.
    const bool eligible = pass == 4 ? (all & 0x70000u) && stock_lfo::lateFilterOn(track) : all;
    const bool pushed = eligible && evaluateCopies(state, track, trackWords, pass, scope, all);
    const bool applied =
        stock_lfo::on(track) && stock_lfo::evaluate(state, track, trackWords, pass);
    if (track < instruments) {
        bool& flag = scope == TrackAfter ? stock_after[track] : stock_before[track];
        flag = flag || applied;
    }
    return applied || pushed ? 1 : 0;
}

void trackRestore(u32 track, Scope scope)
{
    if (track < instruments) {
        bool& flag = scope == TrackAfter ? stock_after[track] : stock_before[track];
        if (!hasCopies(track) || flag) {
            stock_lfo::restore(track);
        }
        flag = false;
    } else {
        stock_lfo::restore(track);
    }
    putBack(track, scope);
}

void reset(Address state, u32 track, Address trackWords)
{
    stock_lfo::reset(state, track, trackWords);
    // A voice started on another track: a swap there must not take its state.
    const bool active = hasCopies(track);
    Owned* o = find(state, active, track);
    if (!o || !active) {
        return;
    }
    if (track >= instruments) {
        return;
    }
    const Bindings& b = bindings(track);
    PassControls controls(b, trackWords);
    for (u32 c = 0; c < copies; ++c) {
        const Settings& s = b.row[c];
        if (!s.on) {
            continue;
        }
        const Address own = reinterpret_cast<Address>(o->state[c]);
        controls.install(s);
        stock_lfo::reset(own, track, trackWords);
    }
}

void telemetry(u32 track, u32 index, i32 wave, i32 amount)
{
    if (!runningCopy) {
        stock_lfo::telemetry(track, index, wave, amount);
    } else if (track < tracks && index < 58) {
        // Two signed high 13-bit fractions suffice for the display. The GUI
        // computes the product. No cross-processor send in the render loop.
        readings[track][runningCopy - 1] = (static_cast<u32>(wave) & 0xfff80000u) |
                                           ((static_cast<u32>(amount) >> 13) & 0x7ffc0u) |
                                           (index + 1);
    }
}

// Called with the audio interrupt masked by the background service. Clear
// consumed readings so stopped voices cannot leave a frozen animation.
bool readAnimation(u32 track, u32* out)
{
    if (track >= tracks) {
        return false;
    }
    u32 any = 0;
    for (u32 c = 0; c < copies; ++c) {
        out[c] = readings[track][c];
        readings[track][c] = 0;
        any |= out[c];
    }
    return any != 0;
}
} // namespace multi_lfo
} // namespace platform
} // namespace opxy
