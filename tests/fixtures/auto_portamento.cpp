#include <AutoPortamento.cpp>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace {
constexpr u32 manager = 0x1234;
constexpr u32 reed = 46, other = 47, drum = 4;
constexpr i32 full = 0x7fffffff;
// Deliberately use the real DSP boundaries, not small ordinal values as words.
constexpr i32 poly_word = 0x2aaaaaff, mono_word = 0x2aaaab00, legato_word = 0x55555600;
constexpr u32 deferred = KDeferredStart, immediate = KImmediateStart, forced = KForcedRefresh;
constexpr u32 word_count = 58, stride = 12, lanes = 16, slot_count = 27;
constexpr u32 guest_keys = 0x10010000;
constexpr u32 stage_byte = 0x24, queued_byte = 0x4c, first_byte = 0x4d, drum_byte = 0x4e;
constexpr u32 note_byte = 0x50, gate_byte = 0x51, track_byte = 0x55, source_byte = 0x56;
constexpr u32 queued_track = 0x65, queued_source = 0x66;
constexpr i32 a4 = 42852281, a5 = 85704562;

struct StockVoice {
    u8 prefix[0x74];
    Pitch pitch;
    u8 padding[0x114 - 0x74 - sizeof(Pitch)];
    u32 loaded_engine, lane, loaded_token, queued_token, starts, releases;
    i32 setup_amount, first_output, bend;
    bool queued;
};
static_assert(offsetof(StockVoice, pitch) == 0x74, "stock's pitch record is nested in its voice");
static_assert(offsetof(StockVoice, loaded_engine) == 0x114, "stock's cached sounding engine");
StockVoice stock_voices[slot_count];
StockVoice* steal_next;
u32 engine[8], role;
i32 controls[8][word_count], history[lanes];
u32 history_owner[lanes], vectors[lanes][4], notes[lanes][8][3];
u32 note_mode, release_mode, fallback;

u32 ident(const void* p) { return static_cast<u32>(reinterpret_cast<Address>(p)); }
u32 lane_id(u32 track, u32 source) { return 2 * track + source; }
u32 lane_word(u32 track, u32 source) { return 2 * track + (source == 0); }
u32 key_address(u32 index) { return guest_keys + index * sizeof(notes[0]); }
StockVoice& slot(u32 track, u32 source) { return stock_voices[lane_id(track, source)]; }
i32 increment(u32 key) { return static_cast<i32>(a4 * std::exp2((int(key) - 69) / 12.0)); }
u32 setup(StockVoice& voice, i32 target, u32 origin);

u32 manager_mode(u32 track) {
    // Stock dispatch at 8d50e8e8 (on) and 8d50e9ae (off) uses DSP word 12,
    // except the drum engine class 8d5b79f0 identifies as IDs 3 and 4.
    return engine[track] == 3 || engine[track] == 4 ? 0 : (3 * (controls[track][12] >> 8)) >> 23;
}

StockVoice* live_note(u32 track, u32 source, u32 key) {
    for (auto& voice : stock_voices)
        if (voice.prefix[queued_track] == track && voice.prefix[queued_source] == source &&
            voice.prefix[gate_byte] && voice.prefix[note_byte] == key) return &voice;
    return nullptr;
}
u32 manager_find(u32 m, u32 track, u32 source, u32 key, u32 tag) {
    assert(m == manager && tag == 0); // Untagged stock exact lookup never skips the gate or source.
    const StockVoice* voice = live_note(track, source, key);
    return voice ? ident(voice) : 0;
}

const SynthControls normal_controls = [] {
    SynthControls layout{};
    layout.auto_portamento = 4;
    return layout;
}();
const MachineRecord opt_in = [] {
    MachineRecord record{};
    record.number = reinterpret_cast<const char*>(reed);
    record.controls = &normal_controls;
    return record;
}();
const SynthShift shifted_row = {8, {0, 0, 0, 0, 5}, {0, 0, 0, 0, 2, 50, 0, 0}, nullptr};
const SynthControls shifted_controls = [] {
    SynthControls layout{};
    layout.synth_shift = &shifted_row;
    layout.priority_slot = 13;
    layout.auto_portamento = 14;
    return layout;
}();
const MachineRecord shifted = [] {
    MachineRecord record{};
    record.number = reinterpret_cast<const char*>(48);
    record.controls = &shifted_controls;
    return record;
}();
const MachineRecord not_opted = [] {
    MachineRecord record{};
    record.number = reinterpret_cast<const char*>(other);
    return record;
}();

void fresh(i32 mode_word = mono_word) {
    role = 0;
    sdkAutoPortamentoReset(255);
    std::memset(stock_voices, 0, sizeof(stock_voices));
    steal_next = nullptr;
    for (u32 i = 0; i < slot_count; ++i) {
        stock_voices[i].prefix[0] = i;
        stock_voices[i].prefix[note_byte] = 0xff;
        stock_voices[i].lane = i;
    }
    for (u32 i = 0; i < lanes; ++i) {
        history[i] = 0;
        history_owner[i] = 0;
        vectors[i][1] = vectors[i][2] = key_address(i);
    }
    for (u32 t = 0; t < 8; ++t) {
        engine[t] = t < 2 ? reed : other;
        controls[t][3] = full;
        controls[t][12] = mode_word;
        controls[t][13] = full;  // stock M2 amount must not govern AUTO
        controls[t][49] = 0x40000000;  // stock pitch smoother type 1
    }
    engine[3] = drum;
    fallback = 0;
}

// Mode 0 looks up the exact gated note and takes another slot when needed.
// Modes 1/2 look up the first slot in the lane; only mode 2 can keep its gate.
void manager_on(u32 m, u32 track, u32 key, u32 velocity, u32 mode, u32 source, u32 throttle, u32 token) {
    assert(m == manager && velocity == 0x23 && (throttle == 0x45 || throttle == 0));
    note_mode = mode;
    const u32 i = lane_id(track, source);
    u32 count = (vectors[i][2] - vectors[i][1]) / stride;
    bool existing = false;
    for (u32 index = 0; index < count; ++index) existing |= notes[i][index][0] == key;
    if (!existing) {
        assert(count < 8);
        notes[i][count][0] = key;
        notes[i][count][1] = velocity;
        notes[i][count][2] = token;
        vectors[i][2] += stride;
    }
    StockVoice& first = slot(track, source);
    StockVoice* found = mode ? &first : live_note(track, source, key);
    if (!found && steal_next) {
        found = steal_next;
        steal_next = nullptr;
    }
    if (!found && !first.prefix[gate_byte]) found = &first;
    if (!found) {
        for (u32 j = lanes; j < slot_count; ++j) {
            if (!stock_voices[j].prefix[gate_byte]) {
                found = &stock_voices[j];
                break;
            }
        }
        assert(found);
    }
    StockVoice& voice = *found;
    voice.lane = i;
    sdkAutoPortamentoPrepare(ident(&voice), track, source, key);
    const u32 effective_token = token ? token : voice.loaded_token;
    if (mode == 2 && !voice.prefix[drum_byte] && voice.prefix[gate_byte] &&
        voice.loaded_engine == engine[track] && voice.loaded_token == effective_token) {
        setup(voice, increment(key), immediate);  // 8d51adf6, before publishing the new note
    } else {
        voice.queued = true;
        voice.queued_token = effective_token;
        if (voice.prefix[note_byte] == 0xff) voice.prefix[queued_byte] = 1;
        else voice.prefix[stage_byte] = 6;
    }
    voice.prefix[note_byte] = key;
    voice.prefix[gate_byte] = 1;
    voice.prefix[queued_track] = track;
    voice.prefix[queued_source] = source;
}

void on(u32 track, u32 source, u32 key, u32 token = 0x67) {
    sdkAutoPortamentoNoteOn(manager, track, key, 0x23, manager_mode(track), source, 0x45, token);
}
void off(u32 track, u32 source, u32 key) {
    sdkAutoPortamentoRelease(manager, track, key, manager_mode(track), source);
}

u32 setup(StockVoice& voice, i32 target, u32 origin) {
    const u32 track = voice.lane / 2, source = voice.lane % 2;
    Pitch& pitch = voice.pitch;
    const u32 policy = sdkAutoPortamentoSetup(&pitch, track, source, target, origin);
    const u32 hist = lane_word(track, source);
    const i32 amount = policy ? policy & ~1u : origin == forced ? 0 : controls[track][13];
    voice.setup_amount = amount;
    if (!history[hist] || amount < 0x0147ae14) history[hist] = target;
    pitch.current = history[hist];
    pitch.output = pitch.current;
    pitch.target = target;
    pitch.type = policy ? 1 : static_cast<u32>(controls[track][49]) >> 30;
    pitch.track = track;
    pitch.lane = source == 0;
    pitch.step = target >= pitch.current ? 123 : -123;
    history_owner[hist] = ident(&pitch);
    return policy;
}
u32 setup(u32 track, u32 source, i32 target, u32 origin) {
    return setup(slot(track, source), target, origin);
}

void legacy_repitch(StockVoice& voice, u32 key) {
    sdkAutoPortamentoPrepare(ident(&voice), voice.lane / 2, voice.lane % 2, key);
    setup(voice, increment(key), immediate);
    voice.prefix[note_byte] = key;
}

u32 start(StockVoice& voice) {
    assert(voice.queued && voice.prefix[gate_byte]);
    voice.queued = false;
    voice.prefix[track_byte] = voice.lane / 2;
    voice.prefix[source_byte] = voice.lane % 2;
    voice.prefix[queued_byte] = 0;
    voice.prefix[first_byte] = 1;
    voice.prefix[stage_byte] = 1;
    voice.loaded_engine = engine[voice.lane / 2];
    voice.loaded_token = voice.queued_token;
    voice.prefix[drum_byte] = voice.loaded_engine == drum;
    ++voice.starts;
    return setup(voice, increment(voice.prefix[note_byte]), deferred);
}
u32 start(u32 track, u32 source) { return start(slot(track, source)); }
i32 render(StockVoice& voice) {
    const u32 track = voice.prefix[track_byte], source = voice.prefix[source_byte];
    Pitch& pitch = voice.pitch;
    const u32 hist = lane_word(track, source);
    voice.prefix[first_byte] = 0;  // 11a09f42, before the stock smoother.
    sdkAutoPortamentoStep(&pitch, controls[track]);
    voice.first_output = pitch.output;
    const i64 next = static_cast<i64>(pitch.step) + pitch.current;
    pitch.current = pitch.step <= 0 ? std::max<i64>(pitch.target, next) : std::min<i64>(pitch.target, next);
    pitch.output = pitch.current + voice.bend;
    if (history_owner[hist] == ident(&pitch)) history[hist] = pitch.current;
    return pitch.current;
}
i32 render(u32 track, u32 source) { return render(slot(track, source)); }
double cents(i32 frequency, i32 reference) { return std::abs(1200 * std::log2(double(frequency) / reference)); }

void detached_overlap_and_return(i32 mode_word) {
    fresh(mode_word);
    constexpr u32 t = 0, s = 1;
    const StockVoice& voice = slot(t, s);
    history[lane_word(t, s)] = a5;
    on(t, s, 69);
    assert(note_mode == 1 && start(t, s) == 1 && render(t, s) == a4);
    on(t, s, 69);
    assert(note_mode == 2 && !voice.queued && render(t, s) == a4);
    off(t, s, 83);
    assert(release_mode == 1 && fallback == 0 && voice.releases == 0);

    controls[t][13] = 0;
    on(t, s, 57);
    on(t, s, 81);
    assert(note_mode == 2 && !voice.queued && voice.starts == 1);
    const i32 advanced = render(t, s);
    assert(advanced > a4 && advanced < a5);
    off(t, s, 81);
    // Highest remaining note (69), not the most recently pressed note (57).
    assert(release_mode == 2 && fallback == 1 && voice.prefix[note_byte] == 69 && !voice.queued);
    const i32 returned = render(t, s);
    assert(returned < advanced && returned > a4);
    off(t, s, 57);
    assert(release_mode == 2 && fallback == 1 && voice.releases == 0);
    off(t, s, 69);
    assert(release_mode == 1 && fallback == 1 && voice.releases == 1 && !voice.prefix[gate_byte]);
    // Detached even in the same tick as key-up, over the old gliding release tail.
    on(t, s, 81);
    assert(note_mode == 1 && start(t, s) == 1 && render(t, s) == a5 && voice.starts == 2);
}

void shifted_glide(i32 mode) {
    // Normal word 3 is Noise. Word 13 is stock M2 glide, not Shift entry 5.
    for (const i32 packed : {0, synth_shift::kMark | (50 << 7), synth_shift::kMark | 99}) {
        fresh(mode);
        engine[0] = 48;
        const bool snap = packed == (synth_shift::kMark | 99);
        controls[0][3] = controls[0][13] = snap ? full : 0;
        controls[0][37] = packed;
        on(0, 1, 69);
        StockVoice& low = *live_note(0, 1, 69);
        start(low);
        assert(render(low) == a4);
        on(0, 1, 81);
        StockVoice& high = *live_note(0, 1, 81);
        if (mode == poly_word) start(high);
        const i32 first = render(high);
        if (snap) {
            assert(first == a5);
            continue;
        }
        assert(first > a4 && first < a5);
        controls[0][37] = synth_shift::kMark | (100 << 7);
        const i32 second = render(high);
        assert(second > first && second - first < (first - a4) / 2);
        controls[0][37] = 17; // transient lock handle must not restore 50%
        const i32 third = render(high);
        assert(third > second && third - second < (first - a4) / 2);
        controls[0][37] = synth_shift::kMark;
        assert(render(high) == a5);
    }
}

void key_priority(i32 mode) {
    constexpr u32 t = 0, s = 1;
    const u32 expected[][3] = {{72, 67, 60}, {60, 67, 72}, {67, 60, 72}};
    for (u32 priority = 0; priority < 5; ++priority) {
        fresh(mode);
        engine[t] = 48;
        controls[t][37] = synth_shift::kMark | priority;
        on(t, s, 72);
        start(t, s);
        assert(render(t, s) == increment(72));
        on(t, s, 60);
        assert(render(t, s) == increment(priority == 0 ? 72 : 60));
        on(t, s, 67);
        off(t, s, 57); // stale release
        const auto& voice = slot(t, s);
        for (u32 key : expected[priority > 2 ? 2 : priority]) {
            assert(voice.prefix[note_byte] == key && render(t, s) == increment(key));
            assert(voice.starts == 1 && !voice.queued && !voice.releases);
            off(t, s, key);
        }
        assert(voice.releases == 1 && held(t, s).empty());
    }
    fresh(mode);
    engine[t] = 48;
    controls[t][37] = synth_shift::kMark;
    on(t, s, 72);
    on(t, s, 60); // Same tick, before the first voice start.
    start(t, s);
    assert(render(t, s) == increment(72));
    off(t, s, 60);
    assert(render(t, s) == increment(72));
    on(t, 0, 48);
    start(t, 0);
    assert(render(t, 0) == increment(48));
    off(t, s, 72);
    assert(slot(t, s).releases == 1 && !slot(t, 0).releases);
    off(t, 0, 48);
}

void priority_does_not_filter_poly() {
    for (const u32 priority : {0u, 1u}) {
        fresh(poly_word);
        engine[0] = 48;
        controls[0][37] = synth_shift::kMark | priority;
        on(0, 1, 67);
        start(*live_note(0, 1, 67));
        const u32 second = priority == 0 ? 60 : 72;
        on(0, 1, second);
        StockVoice* other_voice = live_note(0, 1, second);
        assert(other_voice && other_voice != live_note(0, 1, 67));
        start(*other_voice);
        assert(render(*other_voice) == increment(second));
        off(0, 1, second);
        assert(render(*live_note(0, 1, 67)) == increment(67));
        off(0, 1, 67);
        assert(held(0, 1).empty());
    }
}

void lane_isolation_and_live_amount(i32 mode_word) {
    fresh(mode_word);
    on(0, 0, 69);
    assert(start(0, 0) == 1);
    on(0, 1, 81);
    assert(note_mode == 1 && start(0, 1) == 1);  // a held sequencer note is not a live key
    on(1, 0, 45);
    assert(note_mode == 1 && start(1, 0) == 1);  // same registered synth, different track
    on(0, 0, 81);
    on(1, 0, 57);
    assert(!slot(0, 0).queued && !slot(1, 0).queued);
    controls[0][3] = 0;
    assert(render(0, 0) == a5 && render(0, 1) == a5);
    i32 track1 = render(1, 0);
    assert(track1 > a4 / 4 && track1 < a4 / 2);
    sdkAutoPortamentoReset(0);  // repatching one owner must not clear its sibling track
    assert(render(1, 0) > track1);
    controls[1][3] = 0;
    assert(render(1, 0) == a4 / 2);  // zero during an already-moving glide
    controls[1][3] = full;
    assert(render(1, 0) == a4 / 2);  // turning it back cannot resurrect an onset
    off(0, 1, 81);
    assert(release_mode == 1 && fallback == 0 && slot(0, 1).releases == 1);
    assert(slot(0, 0).prefix[gate_byte] && slot(0, 0).releases == 0); // don't return or release across lanes

    // Portamento at zero changes pitch immediately, not the held envelope.
    on(0, 0, 57);
    assert(note_mode == 2 && slot(0, 0).starts == 1 && !slot(0, 0).queued && render(0, 0) == a4 / 2);
    off(0, 0, 57);
    assert(release_mode == 2 && fallback == 1 && !slot(0, 0).queued && render(0, 0) == a5);
}

void deferred_release_and_repatch() {
    fresh();
    const u32 t = 0, s = 1;
    history[lane_word(t, s)] = a4 / 4;
    on(t, s, 69);
    on(t, s, 81);
    // Both events preceded the first rendered note; no old phrase may seed this one.
    assert(note_mode == 2 && start(t, s) == 1 && render(t, s) == a5);
    on(t, s, 69, 0x68); // A token mismatch takes stock's deferred start.
    assert(note_mode == 2 && slot(t, s).queued);
    off(t, s, 81);
    assert(release_mode == 2 && fallback == 0); // 81 was buried by the published 69.
    assert(start(t, s) > 0x0147ae14 && render(t, s) > a4);
    on(t, s, 81);
    sdkAutoPortamentoReset(t);
    assert(start(t, s) == 1 && render(t, s) == a5);
    on(t, s, 69, 0x68);
    sdkAutoPortamentoReset(static_cast<u32>(-1));
    assert(start(t, s) == 1 && render(t, s) == a4);

    fresh();
    on(t, s, 69);
    on(t, s, 81);
    off(t, s, 81);  // The held return can likewise precede the first start.
    assert(release_mode == 2 && fallback == 1 && slot(t, s).queued);
    assert(start(t, s) == 1 && render(t, s) == a4);

    fresh();
    on(t, s, 69);
    off(t, s, 69);
    assert(release_mode == 1 && !slot(t, s).queued && slot(t, s).releases == 0);
}

void sole_repeat_during_glide() {
    constexpr u32 t = 0, s = 1;
    enum { SameTarget, ChangedTarget, LostHistory, DifferentKey };
    for (const int change : {SameTarget, ChangedTarget, LostHistory, DifferentKey}) {
        fresh();
        StockVoice& voice = slot(t, s);
        on(t, s, 69);
        start(t, s);
        on(t, s, 81);
        const i32 first = render(t, s);
        off(t, s, 69);  // Buried key-up does not interrupt the glide.
        assert(release_mode == 2 && fallback == 0 && voice.releases == 0);
        off(t, s, 69);  // The repeated, now stale key-up leaves the active note alone.
        assert(release_mode == 1 && fallback == 0 && voice.releases == 0);
        const i32 before = render(t, s);
        assert(first > a4 && before > first && before < a5);

        if (change == ChangedTarget) setup(t, s, a5 + 4096, immediate);
        if (change == LostHistory) history_owner[lane_word(t, s)] = ident(&slot(t, 0).pitch);
        // A different live identity can have the same increment under a stock scale.
        if (change == DifferentKey) voice.prefix[note_byte] = 80;
        on(t, s, 81);
        assert(note_mode == 2 && voice.starts == 1 && !voice.queued);
        if (change == SameTarget) {
            assert(voice.pitch.current == before);
            const i32 after = render(t, s);
            assert(after > before && after < a5);
        } else {
            assert(render(t, s) == a5);
        }
    }
}

void stale_release_of_live_note() {
    fresh();
    constexpr u32 t = 0, s = 1;
    on(t, s, 69);
    start(t, s);
    on(t, s, 81);
    // The active voice still matches, but the queue no longer lists this key.
    vectors[lane_id(t, s)][2] -= stride;
    off(t, s, 81);
    assert(release_mode == 1 && fallback == 0 && slot(t, s).releases == 1);
}

void forced_refresh_and_retune() {
    fresh();
    const u32 t = 0, s = 0;
    on(t, s, 69);
    start(t, s);
    on(t, s, 81, 0x68);
    // A renderer's forced zero (amount slot untouched) cannot consume an onset.
    assert(setup(t, s, a4, forced) == 1);
    assert(start(t, s) > 0x0147ae14);
    const i32 first = render(t, s);
    assert(first > a4 && first < a5);
    assert(setup(t, s, a5, forced) > 0x0147ae14);  // identical refresh, not a new curve
    assert(slot(t, s).pitch.current == first);
    const i32 second = render(t, s);
    // Immediate pitch setup by c986 is not a normal admission. Retarget the
    // running curve at its actual pitch, not the old destination, and continue.
    assert(setup(t, s, a5 + 4096, immediate) > 0x0147ae14);
    assert(slot(t, s).pitch.current == second);
    assert(render(t, s) > second);
    assert(setup(t, s, a5 + 8192, forced) == 1);
    assert(render(t, s) == a5 + 8192);
}

void rc_in_cents() {
    for (const i32 amount : {full, 0x40000000, 0x28923456}) {
        for (const bool upward : {true, false}) {
            fresh();
            const i32 from = upward ? a4 : a5, to = upward ? a5 : a4;
            const u32 key = upward ? 69 : 81, next = upward ? 81 : 69;
            controls[0][3] = amount;
            on(0, 1, key);
            start(0, 1);
            on(0, 1, next);
            const double x = amount / 2147483648.0;
            const double tau = 0.66 * x * x;
            const int one_tau = std::lround(44100 * tau / 64);
            i32 hz = from;
            for (int block = 0; block < one_tau; ++block) hz = render(0, 1);
            const double wanted = 1200 * std::exp(-(64.0 * one_tau / 44100) / tau);
            assert(std::abs(cents(hz, to) - wanted) < 3.0);
            int blocks = one_tau;
            while (hz != to && blocks < 11 * one_tau) {
                const i32 last = hz;
                hz = render(0, 1);
                assert(upward ? hz > last && hz <= to : hz < last && hz >= to);
                if (hz == to) assert(cents(last, to) <= 0.1001);
                ++blocks;
            }
            assert(hz == to);
        }
    }
}

void poly_simultaneous_glides_from_current_pitch() {
    fresh(poly_word);
    constexpr u32 t = 0, s = 1;
    on(t, s, 69);
    StockVoice& first = *live_note(t, s, 69);
    start(first);
    assert(render(first) == a4);
    on(t, s, 81);
    StockVoice& second = *live_note(t, s, 81);
    start(second);
    second.bend = a4 / 2;
    const i32 at_admission = render(second);
    assert(second.first_output == a4 && at_admission > a4 && at_admission < a5);

    on(t, s, 57);
    StockVoice& third = *live_note(t, s, 57);
    for (int block = 0; block < 16; ++block) render(second);
    assert(second.pitch.current > at_admission);
    start(third);
    const i32 later_second = second.pitch.current;
    const i32 next_second = render(second); // Third now owns the shared history.
    const i32 next_third = render(third);
    assert(third.first_output == at_admission && next_third < at_admission && next_third > a4 / 2);
    assert(next_second > later_second && next_second < a5 && render(first) == a4);
    assert(note_mode == 0 && first.starts == 1 && second.starts == 1 && third.starts == 1);

    const i32 previous_output = second.pitch.output;
    setup(second, a5, forced);
    const i32 resumed = render(second);
    assert(resumed > next_second && resumed < a5 && second.first_output == previous_output);
    assert(render(third) < next_third);
    setup(third, a4 / 2 + 4096, immediate); // Older stock repitch is not another note admission.
    assert(render(third) == a4 / 2 + 4096 && third.starts == 1);

    off(t, s, 57);
    legacy_repitch(second, 81);
    setup(second, a5, forced);  // Repeated same-target refreshes before render must not replace the snapshot.
    on(t, s, 45);
    StockVoice& fourth = *live_note(t, s, 45);
    start(fourth);
    assert(render(fourth) < resumed && fourth.first_output == resumed);
    assert(render(second) > resumed);
}

void poly_release_fallback_and_tail() {
    fresh(poly_word);
    constexpr u32 t = 0, s = 1;
    controls[t][3] = 0;
    for (const u32 key : {81, 57, 69}) {
        on(t, s, key);
        StockVoice& voice = *live_note(t, s, key);
        start(voice);
        assert(render(voice) == increment(key));
    }
    StockVoice& last = *live_note(t, s, 69);
    StockVoice& previous = *live_note(t, s, 57);
    off(t, s, 69);
    assert(release_mode == 0 && fallback == 0 && last.releases == 1 && !last.prefix[gate_byte]);
    controls[t][3] = full;
    on(t, s, 93);
    StockVoice& next = *live_note(t, s, 93);
    start(next);
    assert(render(next) > a4 / 2 && next.first_output == a4 / 2); // 57, not highest-held 81 or the 69 tail.
    assert(previous.starts == 1 && previous.releases == 0);
    off(t, s, 93);
    off(t, s, 81);
    off(t, s, 57);
    on(t, s, 69);
    StockVoice& detached = *live_note(t, s, 69);
    start(detached);
    assert(render(detached) == a4 && detached.first_output == a4);
    assert(release_mode == 0 && previous.releases == 1 && fallback == 0);
}

void poly_same_tick_and_delayed_start() {
    fresh(poly_word);
    constexpr u32 t = 0, s = 1;
    history[lane_word(t, s)] = a4 / 4;
    on(t, s, 69);
    StockVoice& first = *live_note(t, s, 69);
    on(t, s, 81);  // Both admissions before either starts.
    start(first);
    on(t, s, 57);  // First has called start, but not rendered.
    for (const u32 key : {69, 81, 57}) {
        StockVoice& voice = *live_note(t, s, key);
        if (voice.queued) start(voice);
        assert(render(voice) == increment(key) && voice.starts == 1);
    }
    off(t, s, 81);
    off(t, s, 69);
    on(t, s, 93);
    StockVoice& next = *live_note(t, s, 93);
    off(t, s, 57);  // Loss of the source after admission cannot change the captured pitch.
    setup(next, a4, forced);  // Refresh during the stock fade must not consume the admission.
    start(next);
    assert(render(next) > a4 / 2 && next.first_output == a4 / 2);
}

void poly_lanes_zero_and_reset() {
    fresh(poly_word);
    const u32 keys[] = {69, 57, 81};
    StockVoice* moved[3];
    for (u32 i = 0; i < 3; ++i) {
        on(i / 2, i % 2, keys[i]);
        StockVoice& voice = *live_note(i / 2, i % 2, keys[i]);
        start(voice);
        assert(render(voice) == increment(keys[i]));
    }
    for (u32 i = 0; i < 3; ++i) {
        const u32 key = keys[i] + 12;
        on(i / 2, i % 2, key);
        moved[i] = live_note(i / 2, i % 2, key);
        start(*moved[i]);
        const i32 base = render(*moved[i]);
        assert(base > increment(keys[i]) && base < increment(key));
        assert(moved[i]->first_output == increment(keys[i]));
    }
    controls[0][3] = 0;
    assert(render(*moved[0]) == a5 && render(*moved[1]) == a4);
    controls[0][3] = full;
    assert(render(*moved[0]) == a5 && render(*moved[1]) == a4);
    off(0, 1, 69);
    assert(moved[1]->releases == 1 && moved[1]->starts == 1 && live_note(0, 1, 57));
    assert(moved[0]->releases == 0 && moved[0]->starts == 1 && live_note(0, 0, 69));

    on(0, 0, 57);
    StockVoice& pending = *live_note(0, 0, 57);
    sdkAutoPortamentoReset(0);
    start(pending);
    assert(render(pending) == a4 / 2);
    const i32 other = render(*moved[2]);
    assert(other > a5 && other < increment(93));
    sdkAutoPortamentoReset(1);
    assert(render(*moved[2]) == increment(93) && moved[2]->starts == 1 && moved[2]->releases == 0);
}

void poly_canceled_and_stolen_admissions() {
    fresh(poly_word);
    constexpr u32 t = 0, s = 1;
    on(t, s, 69);
    StockVoice& first = *live_note(t, s, 69);
    start(first);
    render(first);
    on(t, s, 81);
    StockVoice& canceled = *live_note(t, s, 81);
    off(t, s, 81);
    assert(!canceled.queued && canceled.starts == 0 && canceled.releases == 0);

    on(t, s, 81);
    StockVoice& stolen = *live_note(t, s, 81);
    steal_next = &stolen;
    on(1, s, 81); // Stock reuses the same physical slot and key for a different lane.
    assert(live_note(1, s, 81) == &stolen && !live_note(t, s, 81));
    start(stolen);
    assert(render(stolen) == a5 && stolen.starts == 1);
    on(t, s, 57); // The stolen 81 held-record still exists, but cannot seed this onset.
    StockVoice& low = *live_note(t, s, 57);
    start(low);
    assert(render(low) < a4 && low.first_output == a4);

    fresh(poly_word);
    on(t, s, 69);
    start(first);
    render(first);
    steal_next = &first;
    on(t, s, 81);
    assert(live_note(t, s, 81) == &first && first.queued && !live_note(t, s, 69));
    on(t, s, 57); // Same-lane victim is still fading; new 81 has not rendered.
    StockVoice& new_voice = *live_note(t, s, 57);
    start(new_voice);
    assert(render(new_voice) == a4 / 2);
    start(first);
    assert(render(first) > a4 && first.first_output == a4 && first.starts == 2);

    steal_next = &first;
    on(t, s, 93);
    assert(live_note(t, s, 93) == &first && first.queued);
    legacy_repitch(first, 95);
    legacy_repitch(first, 93);
    start(first);
    assert(render(first) == increment(93) && first.starts == 3);  // The superseded pending seed cannot reappear.
}

void poly_no_glide_after_zero_or_untagged_refresh() {
    fresh(poly_word);
    constexpr u32 t = 0, s = 1;
    on(t, s, 69);
    StockVoice& low = *live_note(t, s, 69);
    start(low);
    render(low);
    controls[t][3] = 0;
    on(t, s, 81);
    StockVoice& high = *live_note(t, s, 81);
    controls[t][3] = full;
    start(high);
    assert(render(high) == a5 && high.first_output == a5);
    on(t, s, 93);
    StockVoice& highest = *live_note(t, s, 93);
    controls[t][3] = 0;
    start(highest);
    assert(render(highest) == increment(93));
    controls[t][3] = full;
    setup(low, a4 + 4096, immediate);
    assert(render(low) == a4 + 4096 && low.starts == 1 && low.releases == 0);
}

void switch_with_pending_start() {
    constexpr u32 t = 0, s = 1;
    fresh();
    on(t, s, 69);
    start(t, s);
    on(t, s, 81, 0x68);
    assert(slot(t, s).queued);
    // M2 changes after stock admission but before the queued pitch setup.
    controls[t][12] = poly_word;
    start(t, s);
    assert(render(t, s) == a5 && slot(t, s).starts == 2);

    controls[t][12] = legato_word;
    on(t, s, 69, 0x68);
    assert(!slot(t, s).queued && render(t, s) == a4);
    on(t, s, 81, 0x68);
    const i32 resumed = render(t, s);
    assert(resumed > a4 && resumed < a5);

    // Stock reuses the same queued slot and key for a Poly retrigger. Even
    // if M2 is back in Mono before the actual start, that old admission died.
    fresh(legato_word);
    on(t, s, 69);
    start(t, s);
    on(t, s, 81, 0x68);
    assert(slot(t, s).queued);
    controls[t][12] = poly_word;
    on(t, s, 81, 0x69);
    assert(note_mode == 0 && live_note(t, s, 81) == &slot(t, s));
    controls[t][12] = mono_word;
    start(t, s);
    assert(slot(t, s).starts == 2 && render(t, s) == a5);

    fresh(poly_word);
    on(t, s, 69);
    start(t, s);
    render(t, s);
    on(t, s, 81);
    StockVoice& queued = *live_note(t, s, 81);
    controls[t][12] = mono_word;
    start(queued);
    assert(render(queued) == a5 && queued.starts == 1);
}

void switch_with_active_glide() {
    fresh(legato_word);
    for (const u32 lane : {0, 1, 2}) {
        on(lane / 2, lane % 2, 69);
        start(lane / 2, lane % 2);
        on(lane / 2, lane % 2, 81);
        const i32 first = render(lane / 2, lane % 2);
        assert(first > a4 && first < a5);
    }
    controls[0][12] = poly_word;
    // No MIDI or setup: render must not let stock keep stepping the old RC.
    assert(render(0, 0) == a5 && render(0, 1) == a5);
    const i32 other_track = render(1, 0);
    assert(other_track > a4 && other_track < a5);
    controls[0][12] = mono_word;
    on(0, 0, 69);
    assert(!slot(0, 0).queued && render(0, 0) == a4);
    on(0, 0, 81);
    assert(render(0, 0) > a4 && render(1, 0) > other_track);

    // Same physical record and held key. The only other logical held note is
    // buried in Mono's former single gate, so stock retriggers without a seed.
    controls[0][12] = poly_word;
    on(0, 0, 81);
    assert(note_mode == 0 && live_note(0, 0, 81) == &slot(0, 0));
    start(0, 0);
    assert(render(0, 0) == a5 && slot(0, 0).starts == 2);
}

void poly_mode_change_finishes_only_the_old_track() {
    fresh(poly_word);
    StockVoice* slides[2];
    for (u32 t = 0; t < 2; ++t) {
        on(t, 1, 69);
        start(t, 1);
        render(t, 1);
        on(t, 1, 81);
        slides[t] = live_note(t, 1, 81);
        start(*slides[t]);
        assert(render(*slides[t]) < a5);
    }
    controls[0][12] = legato_word;
    assert(render(*slides[0]) == a5 && slides[0]->starts == 1 && slides[0]->releases == 0);
    assert(render(*slides[1]) < a5);
}

void old_poly_refresh_cannot_seed_mono() {
    fresh(poly_word);
    constexpr u32 t = 0, s = 1;
    controls[t][13] = 0;
    on(t, s, 69);
    start(t, s);
    on(t, s, 81);
    StockVoice* old_poly = live_note(t, s, 81);
    assert(old_poly && old_poly != &slot(t, s));
    start(*old_poly);

    controls[t][12] = mono_word;
    on(t, s, 57);
    assert(render(t, s) == a4 / 2);
    // A render-side forced refresh can register an old voice as stock's
    // history owner after a new mono voice has already played.
    setup(*old_poly, a5, forced);
    on(t, s, 69);
    assert(render(t, s) == a4);
    on(t, s, 81);
    const i32 resumed = render(t, s);
    assert(resumed > a4 && resumed < a5);
}

void unowned_poly_and_old_engine_tail_keep_stock_pitch() {
    fresh(poly_word);
    constexpr u32 t = 0, s = 1;
    engine[t] = other;
    on(t, s, 69);
    StockVoice& low = *live_note(t, s, 69);
    start(low);
    assert(render(low) == a4);
    on(t, s, 81);
    StockVoice& tail = *live_note(t, s, 81);
    start(tail);
    assert(render(tail) == a4 + 123);  // Unowned Poly uses its original stock amount and rate.
    off(t, s, 69);
    off(t, s, 81);
    engine[t] = reed;
    on(t, s, 93);
    start(*live_note(t, s, 93));
    // Stock reassigned the track, not a lingering voice's engine record.
    assert(setup(tail, a5, immediate) == 0 && render(tail) == increment(93) - 123);
}

void unowned_isolation() {
    fresh(legato_word);
    on(2, 1, 69);
    assert(note_mode == 2 && start(2, 1) == 0 && slot(2, 1).setup_amount == full);
    on(2, 1, 81);
    assert(note_mode == 2 && !slot(2, 1).queued && render(2, 1) == a4 + 123);
    off(2, 1, 81);
    assert(release_mode == 2 && fallback == 1 && slot(2, 1).prefix[note_byte] == 69 &&
           slot(2, 1).releases == 0 && !slot(2, 1).queued);
    on(3, 1, 69);
    assert(note_mode == 0 && start(3, 1) == 0);
    on(3, 1, 81);
    StockVoice* drum_hit = live_note(3, 1, 81);
    assert(note_mode == 0 && drum_hit && start(*drum_hit) == 0);
    off(3, 1, 81);
    assert(release_mode == 0 && fallback == 1 && drum_hit->releases == 1);
    role = 1;
    on(0, 1, 69);
    assert(note_mode == 2 && start(0, 1) == 0);
}

void set_target(Pitch* pitch, u32 track, u32 source, i32 target, i32 amount, u32 type) {
    assert(track == 0 && source == 1 && type == 1 && amount == 0);
    pitch->target = target;
}

u32 key_pitch_stock(void* voice, u32 key, u32 flag) {
    assert(key == 69 && !flag);
    sdkAutoPortamentoTarget(&static_cast<StockVoice*>(voice)->pitch, 0, 1, a4, 123, 3);
    return 9;
}

void player_and_glide() {
    fresh();
    ToneAudio& audio = *sdkToneAudio();
    audio.pending[0] = 12;
    on(0, 1, 69);
    StockVoice& voice = slot(0, 1);
    voice.prefix[note_byte] = 69;
    assert(sdkAutoPortamentoStart(&voice, 69, 0) == 9);
    assert(voice.pitch.target == a5 && audio.key == 0 && audio.pending[0] == 0);
    audio.offsets[0][69] = 0;
    sdkAutoPortamentoTarget(&voice.pitch, 0, 1, a4, 123, 3);
    assert(voice.pitch.target == a5);
    audio = {};
}
} // namespace

extern "C" {
const MachineRecord* const sdk_machine_records[] = {&opt_in, &not_opted, &shifted};
const u32 sdk_machine_record_count = 3;

void sdkAutoPortamentoReleaseStock(u32 m, u32 track, u32 key, u32 mode, u32 source) {
    assert(m == manager);
    release_mode = mode;
    const u32 i = lane_id(track, source);
    u32 count = (vectors[i][2] - vectors[i][1]) / stride;
    for (u32 n = 0; n < count; ++n) {
        if (notes[i][n][0] != key) continue;
        if (n + 1 < count) std::memmove(notes[i][n], notes[i][n + 1], (count - n - 1) * stride);
        --count;
        vectors[i][2] -= stride;
        break;
    }
    StockVoice* voice = live_note(track, source, key);
    if (!voice) return;
    // Stock erases first; only the releasing normal synth in mode 1/2 scans.
    if (count && (mode == 1 || mode == 2) && !voice->prefix[drum_byte] && sdkAutoPortamentoReturns(m, track, source)) {
        const u32* highest = notes[i][0];
        for (u32 n = 1; n < count; ++n)
            if (notes[i][n][0] > highest[0]) highest = notes[i][n];
        ++fallback;
        manager_on(m, track, highest[0], highest[1], mode, source, 0, highest[2]);
    } else {
        if (voice->loaded_engine) ++voice->releases;
        voice->queued = false;
        voice->prefix[gate_byte] = 0;
    }
}
}

Address opxy::platform::host_stock_address(Address address) {
    if (address == 0x8d51aa70) return reinterpret_cast<Address>(&key_pitch_stock);
    if (address == 0x8d51a6d2) return reinterpret_cast<Address>(&set_target);
    if (address == 0x8d51ddc4) return reinterpret_cast<Address>(&manager_on);
    if (address == 0x8d51c8ae) return reinterpret_cast<Address>(&manager_find);
    if (address == 0x86c05ca4) return reinterpret_cast<Address>(&role);
    if (address >= 0x11b01d48 && address < 0x11b01d48 + sizeof(engine)) return reinterpret_cast<Address>(engine) + address - 0x11b01d48;
    if (address >= 0x84eab39c && address < 0x84eab39c + sizeof(controls)) return reinterpret_cast<Address>(controls) + address - 0x84eab39c;
    if (address >= 0x0803b9cc && address < 0x0803b9cc + sizeof(history)) return reinterpret_cast<Address>(history) + address - 0x0803b9cc;
    if (address >= 0x0803ba0c && address < 0x0803ba0c + sizeof(history_owner)) return reinterpret_cast<Address>(history_owner) + address - 0x0803ba0c;
    if (address >= 0x0803ba88 && address < 0x0803ba88 + sizeof(vectors)) return reinterpret_cast<Address>(vectors) + address - 0x0803ba88;
    if (address >= guest_keys && address < guest_keys + sizeof(notes)) return reinterpret_cast<Address>(notes) + address - guest_keys;
    // Stock pointers are 32-bit on the target. For a real host pitch object,
    // map its truncated address back to the same host object for byte reads.
    if (address >= ident(stock_voices) && address < ident(stock_voices) + sizeof(stock_voices))
        return reinterpret_cast<Address>(stock_voices) + address - ident(stock_voices);
    assert(false && "unexpected read of a stock address");
    return 0;
}

int main() {
    player_and_glide();
    priority_does_not_filter_poly();
    for (const i32 mode : {mono_word, legato_word, poly_word}) shifted_glide(mode);
    for (const i32 mode : {mono_word, legato_word}) {
        key_priority(mode);
        detached_overlap_and_return(mode);
        lane_isolation_and_live_amount(mode);
    }
    deferred_release_and_repatch();
    sole_repeat_during_glide();
    stale_release_of_live_note();
    forced_refresh_and_retune();
    rc_in_cents();
    poly_simultaneous_glides_from_current_pitch();
    poly_release_fallback_and_tail();
    poly_same_tick_and_delayed_start();
    poly_lanes_zero_and_reset();
    poly_canceled_and_stolen_admissions();
    poly_no_glide_after_zero_or_untagged_refresh();
    switch_with_pending_start();
    switch_with_active_glide();
    poly_mode_change_finishes_only_the_old_track();
    old_poly_refresh_cannot_seed_mono();
    unowned_poly_and_old_engine_tail_keep_stock_pitch();
    unowned_isolation();
}
