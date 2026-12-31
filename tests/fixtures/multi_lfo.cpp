// The four LFOs on both roles, with stock's LFO code and storage as doubles:
// GUI settings reach the audio role through B3 transactions that the render
// takes at a track's block start, each copy runs through "stock's" evaluator
// with its own state and its settings swapped in, words modulated by several
// LFOs come back last in first out, stock's telemetry and restore stay stock's
// LFO's, and showing another LFO swaps it with stock's without restarting or
// doubling either.
#ifndef OPXY_TEST_LFO_FILE
#define OPXY_MULTI_LFO_ROOM // as a build with the capability built in
#endif
#include <MultiLfoState.cpp>
#include "multi_lfo_patterns.hpp"
#include <MultiLfoAudio.cpp>
#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
using namespace opxy;
using namespace opxy::platform;
namespace ml = opxy::platform::multi_lfo;

namespace {
// Stock's audio-side tables: the LFO type per track, each track's words, the
// save slot, and whether stock's own LFO is on.
u32 types[16];
i32 trackWords[16][58];
i32 slots[16] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1}, originals[16];
bool stockOn[16];
bool useLateFilter = true;
// A per-sample buffer that LFOs scale in place (buf *= 1 + lfo / 100).
i32 buffer = 1000;
u32 evaluations, stock_evaluations, restores, telemetry_calls, resets;
u32 displayed_index, flagLookups, slotLookups;
i32 displayed_delta;
Address reset_states[8];
u32 reset_count;
u32 messages;
bool drop_word;  // lose one B3 word in transit
// Stock's GUI storage of each track's LFO, and what its setters were given.
ml::Settings stock_gui[16];
u32 stock_loads;
// Stock's own messages for a load reach the audio role at once (before the
// render takes the swap) when this is set, else only when deliver() runs.
bool stock_first;
ml::Settings undelivered[16];
bool waiting[16];
// A voice's and a track's stock LFO state; stock's evaluator counts its runs
// in the state's first word, so each copy's own state is told apart.
alignas(4) unsigned char voice_state[ml::state_bytes];
alignas(4) unsigned char track_state[ml::state_bytes];

// Stock's evaluator, in miniature: type 1 (value) adds word 25 to the word that word 24
// names (a word destination, through the one save slot); type 6 (duck) scales
// the buffer by word 25 percent. Pass 0 for voices, 2 for tracks; 3 any.
// The cutoff probe supplies edges in block units. Its phase advances only
// when the voice actually runs, so missed passes shift the next edge.
constexpr i32 kSquareProbe = 0x534751;
constexpr i32 kFilterVoice = 0x60000000;
constexpr i32 kFilterTrack = 0x78000000;
u32 evaluate_double(Address state, u32 track, Address words, u32 pass) {
    ++evaluations;
    i32* w = reinterpret_cast<i32*>(words);
    u32& runs = *reinterpret_cast<u32*>(state);
    const bool square = w[ml::first_word + 7] == kSquareProbe;
    const u32 own_pass = square ? (w[ml::first_word + 2] == kFilterVoice ? 0 : 2)
                                : w[ml::first_word + 2];
    if (pass != own_pass && pass != 3) return 0;
    ++runs;
    // Stock calls its telemetry from inside the evaluator: the SDK hooks that call.
    const i32 sign = square && ((runs - 1) / w[ml::first_word + 4]) % 2 ? -1 : 1;
    const i32 delta = sign * w[ml::first_word + 1];
    ml::telemetry(track, w[ml::first_word], 0x40000000, static_cast<i32>(static_cast<u32>(delta) << 21));
    if (types[track] == 1) {
        const i32 index = w[ml::first_word];
        slots[track] = index;
        originals[track] = w[index];
        w[index] += delta;
    } else if (types[track] == 6) {
        buffer += buffer * w[ml::first_word + 1] / 100;
    }
    return 1;
}
}

namespace opxy { namespace platform { namespace multi_lfo {
void send(u32 id, i32 value) {
    ++messages;
    if (drop_word && id == message_word + 3) return;
    if (!receive(id, value)) __builtin_trap();
}
void readStock(u32 track, Settings& out) { out = stock_gui[track]; }
void deliver(u32 track);
void loadStock(u32 track, const Settings& s) {
    ++stock_loads;
    stock_gui[track] = s;
    undelivered[track] = s;
    waiting[track] = true;
    if (stock_first) deliver(track);
}
// Stock's messages for its LFO (type and on, then the words) on the audio role.
void deliver(u32 track) {
    if (!waiting[track]) return;
    waiting[track] = false;
    types[track] = undelivered[track].type;
    stockOn[track] = undelivered[track].on != 0;
    for (u32 i = 0; i < words; ++i) trackWords[track][first_word + i] = undelivered[track].words[i];
}
namespace stock_lfo {
bool lateFilterOn(u32) { return useLateFilter; }
void evaluateAux(u32* phase, u32 track, i32* params) {
    ++*phase;
    const i32 dest = params[first_word];
    slots[track] = dest;
    originals[track] = params[dest];
    params[dest] += params[first_word + 1];
    ml::telemetry(track, dest, 0x40000000, 0x20000000);
}
// The double stores its requested pass directly in word 2.
u32 passBits(u32 type, const i32* controls) {
    if (controls[7] == kSquareProbe) return possiblePasses(type, controls);
    const u32 pass = static_cast<u32>(controls[2]);
    return 0x1000u | (pass < 5 ? 1u << (pass * 4) : 0u);
}
u32 evaluate(Address state, u32 track, Address words, u32 pass) {
    if (state == reinterpret_cast<Address>(voice_state) || state == reinterpret_cast<Address>(track_state))
        ++stock_evaluations;
    return evaluate_double(state, track, words, pass);
}
void reset(Address state, u32, Address) {
    *reinterpret_cast<u32*>(state) = 0;
    if (reset_count < 8) reset_states[reset_count++] = state;
    ++resets;
}
void restore(u32 track) {
    ++restores;
    if (slots[track] >= 0) trackWords[track][slots[track]] = originals[track];
    slots[track] = -1;
}
void telemetry(u32, u32 index, i32, i32 delta) {
    ++telemetry_calls;
    displayed_index = index;
    displayed_delta = delta;
}
bool on(u32 track) { return stockOn[track]; }
unsigned char& onFlag(u32 track) { ++flagLookups; return *reinterpret_cast<unsigned char*>(&stockOn[track]); }
u32& type(u32 track) { return types[track]; }
i32* words(u32 track) { return trackWords[track]; }
i32& slotIndex(u32 track) { ++slotLookups; return slots[track]; }
i32& slotOriginal(u32 track) { return originals[track]; }
}
}}}

namespace {
Address voice() { return reinterpret_cast<Address>(voice_state); }
Address words(u32 track) { return reinterpret_cast<Address>(trackWords[track]); }
// LFO words: destination word, amount, pass.
ml::Settings lfo(u32 type, i32 destination, i32 amount, i32 pass) {
    ml::Settings s = {1, type, {destination, amount, pass, 0, 0, 0, 0, 0}};
    return s;
}
void stock_lfo_words(u32 track, i32 destination, i32 amount, i32 pass) {
    trackWords[track][24] = destination;
    trackWords[track][25] = amount;
    trackWords[track][26] = pass;
}
// The render's block start on every track: each takes its pending changes.
void blocks() {
    for (u32 t = 0; t < ml::tracks; ++t) ml::apply(t);
}
// The GUI tick until everything changed is published, then a block.
u32 publish() {
    u32 ticks = 0;
    do { ml::tick(); ++ticks; } while (ml::dirty.any() && ticks < 32);
    blocks();
    return ticks;
}
u32 runs(Address state) { return *reinterpret_cast<u32*>(state); }
bool equal(const ml::Settings& a, const ml::Settings& b) {
    if (a.on != b.on || a.type != b.type) return false;
    for (u32 i = 0; i < ml::words; ++i)
        if (a.words[i] != b.words[i]) return false;
    return true;
}
bool stock_audio_is(u32 track, const ml::Settings& s) {
    if (types[track] != s.type || stockOn[track] != (s.on != 0)) return false;
    for (u32 i = 0; i < ml::words; ++i)
        if (trackWords[track][ml::first_word + i] != s.words[i]) return false;
    return true;
}
}

// Compare each note against its own block clock, including notes struck
// half a cycle apart. The synth and the oscillator itself are test doubles.
static int cutoffEdges() {
    constexpr u32 t = 1;
    alignas(4) static u32 voices[4][ml::state_bytes / 4];
    alignas(4) static u32 shared[ml::state_bytes / 4];
    const Address track = reinterpret_cast<Address>(shared);
    const i32 rates[] = {1, 2, 7, 31, 127};
    stock_first = true;
    for (i32 half : rates) for (int perTrack = 0; perTrack < 2; ++perTrack) {
        ml::clear();
        publish();
        ml::loadStock(t, lfo(1, 3, 5, 0));
        ml::Settings square = lfo(1, 16, 30, perTrack ? kFilterTrack : kFilterVoice);
        square.words[4] = half;
        square.words[7] = kSquareProbe;
        CHECK(ml::set(t, 0, lfo(1, 5, 7, 0)));
        CHECK(ml::set(t, 1, square)); // LFO 3
        CHECK(ml::set(t, 2, lfo(1, 6, 8, 0)));
        publish();
        ml::reset(track, t, words(t));
        trackWords[t][16] = 100;
        const int starts[] = {0, half, half + 1, 2 * half + 3};
        for (int block = 0; block < 8 * half + 9; ++block) {
            if (block % 7 == 3) CHECK(ml::show(t, ml::shown(t) == 2 ? 0 : 2));
            ml::tick();
            const bool before = ml::trackPass(track, t, words(t), 2);
            CHECK(before == bool(perTrack));
            i32 last = 0;
            for (int key = 0; key < 4; ++key) {
                const int age = block - starts[key];
                if (age < 0) continue;
                const Address note = reinterpret_cast<Address>(voices[key]);
                if (!age) ml::reset(note, t, words(t));
                CHECK(ml::voicePass0(note, t, words(t)) || ml::voicePass1(note, t, words(t)));
                const int clock = perTrack ? block : age;
                const i32 expected = clock % (2 * half) < half ? 30 : -30;
                CHECK(trackWords[t][16] == 100 + expected);
                last = expected;
                // Only the selected slot uses stock telemetry.
                const bool selected = ml::shown(t) == 2;
                CHECK(displayed_index == (selected ? 16u : 3u));
                CHECK(displayed_delta == (selected ? expected : 5) * (1 << 21));
                ml::voiceRestore(t);
                if (!perTrack) CHECK(trackWords[t][16] == 100);
            }
            u32 frame[3];
            CHECK(ml::readAnimation(t, frame));
            ml::receiveAnimation(t, frame);
            CHECK(!ml::readAnimation(t, frame));
            ml::tick();
            const auto shown = [](u32 index) {
                return ml::animationAmount(t, index, displayed_index == index ? displayed_delta / 2 : 0);
            };
            CHECK(shown(16) == last * (1 << 20));
            CHECK(shown(3) == 5 * (1 << 20));
            CHECK(shown(5) == 7 * (1 << 20));
            CHECK(shown(6) == 8 * (1 << 20));
            CHECK(!ml::trackPass(track, t, words(t), 4));
            if (before) ml::trackRestore(t, ml::TrackBefore);
            CHECK(ml::depth == 0 && trackWords[t][16] == 100 && slots[t] == -1);
        }
    }
    return 0;
}

// All 625 combinations of off, voice parameter, buffer, and the two track
// passes. Every value LFO targets the same word, including across scopes.
static int passCombinations() {
    constexpr u32 t = 1;
    const Address track = reinterpret_cast<Address>(track_state);
    const ml::Settings modes[] = {{}, lfo(1, 3, 7, 0), lfo(6, 0, 10, 1),
                                  lfo(1, 3, 7, 2), lfo(1, 3, 7, 4)};
    stock_first = true;
    ml::clear();
    publish();
    for (u32 row = 0; row < 625; ++row) {
        const u32 visible = row % 5;
        ml::loadStock(t, modes[visible]);
        i32 counts[5] = {};
        ++counts[visible];
        u32 rest = row / 5;
        for (u32 c = 0; c < ml::copies; ++c, rest /= 5) {
            ++counts[rest % 5];
            CHECK(ml::set(t, c, modes[rest % 5]));
        }
        publish();
        trackWords[t][3] = 100;
        buffer = 1000;
        const bool before = ml::trackPass(track, t, words(t), 2);
        const i32 base = 100 + 7 * counts[3];
        CHECK(before == bool(counts[3]) && trackWords[t][3] == base);
        const bool voiceCopies = counts[1] + counts[2] > (visible == 1 || visible == 2);
        CHECK(bool(ml::routes(t) & 0xffu) == voiceCopies);
        const u32 calls = stock_evaluations;
        bool restore;
        if (voiceCopies) {
            const bool done = ml::voicePass0(voice(), t, words(t));
            CHECK(done == (counts[1] && !counts[2]));
            restore = done || ml::voicePass1(voice(), t, words(t));
        } else {
            restore = stockOn[t] && (ml::stock_lfo::evaluate(voice(), t, words(t), 0) ||
                                     ml::stock_lfo::evaluate(voice(), t, words(t), 1));
        }
        if (voiceCopies) {
            // The visible slot is evaluated only on its own voice pass.
            CHECK(stock_evaluations == calls + (visible == 1 || visible == 2));
        } else if (visible == 1) {
            CHECK(stock_evaluations == calls + 1);
        }
        i32 expected = 1000;
        for (i32 i = 0; i < counts[2]; ++i) expected += expected / 10;
        CHECK(buffer == expected && trackWords[t][3] == base + 7 * counts[1]);
        if (restore) ml::voiceRestore(t);
        CHECK(trackWords[t][3] == base);
        const bool after = ml::trackPass(track, t, words(t), 4);
        CHECK(after == bool(counts[4]) && trackWords[t][3] == base + 7 * counts[4]);
        if (after) ml::trackRestore(t, ml::TrackAfter);
        CHECK(trackWords[t][3] == base);
        if (before) ml::trackRestore(t, ml::TrackBefore);
        CHECK(trackWords[t][3] == 100 && slots[t] == -1 && ml::depth == 0);
        CHECK(stock_audio_is(t, modes[visible]));
    }
    // Change only the live controls between notes, like a parameter lock.
    // The visible slot moves from track to voice to buffer without a publish.
    CHECK(ml::set(t, 0, modes[1]));
    CHECK(ml::set(t, 1, modes[0]));
    CHECK(ml::set(t, 2, modes[0]));
    publish();
    const u32 calls = stock_evaluations;
    ml::loadStock(t, modes[3]);
    CHECK(ml::voicePass0(voice(), t, words(t)) && trackWords[t][3] == 107);
    ml::voiceRestore(t);
    CHECK(stock_evaluations == calls);
    trackWords[t][ml::first_word + 2] = 0;
    CHECK(ml::voicePass0(voice(), t, words(t)) && trackWords[t][3] == 114);
    ml::voiceRestore(t);
    CHECK(stock_evaluations == calls + 1);
    buffer = 1000;
    ml::loadStock(t, modes[2]);
    CHECK(!ml::voicePass0(voice(), t, words(t)) && buffer == 1000);
    CHECK(ml::voicePass1(voice(), t, words(t)) && buffer == 1100);
    ml::voiceRestore(t);
    CHECK(stock_evaluations == calls + 2 && trackWords[t][3] == 100);
    // A stock type outside the known routing table must still reach stock.
    types[t] = 99;
    CHECK(!ml::voicePass0(voice(), t, words(t)));
    CHECK(ml::voicePass1(voice(), t, words(t)));
    ml::voiceRestore(t);
    CHECK(stock_evaluations == calls + 4 && trackWords[t][3] == 100 && ml::depth == 0);
    return 0;
}

static int automationCases() {
    ml::clear();
    publish();
    auto* p = ml::testPattern[2];
    auto putLock = [&](u32 k, u32 word, u32 value) {
        ml::lockMask(p,k) |= 1u << word;
        p[0x305b] |= 1u << word;
        ml::writeHalf(ml::lockWord(p,k,word), value);
    };
    stock_gui[2] = lfo(1, 2, 17, 0);
    p[0x305c] = 32;
    p[0x2c58 + 4] = 32;
    for (u32 i = 0; i < 4; ++i) {
        if (i) CHECK(ml::show(2, i));
        stock_gui[2] = lfo(1, 2, 17 + i, 0);
        putLock(0, 1, 40 + i);
        putLock(127, 1, 100 + i);
        publish();
    }
    CHECK(ml::room->automation.size() == 6 && ml::shown(2) == 3);
    CHECK(ml::half(ml::lockWord(p, 0, 1)) == 43 && p[0x305c] == 32 && p[0x2c58 + 4] == 32);
    u32 prior = ml::frameCount;
    ml::step(2, 0);
    CHECK(ml::frameCount == prior + 1 && ml::pendingEdit(2));
    blocks();
    for (u32 c=0;c<3;++c) CHECK(ml::audio(2,c).words[1] == static_cast<i32>((40 + ml::holder(2,c)) << 16));
    ml::step(2, 480);
    blocks();
    for (u32 c=0;c<3;++c) CHECK(ml::audio(2,c).words[1] == static_cast<i32>(17 + ml::holder(2,c)));
    ml::testGate = false;
    ml::step(2, 0);
    CHECK(!ml::pendingEdit(2));
    ml::testGate = true;
    ml::step(2, 127 * 480);
    blocks();
    CHECK(ml::audio(2,0).words[1] == static_cast<i32>((100 + ml::holder(2,0)) << 16));
    ml::testPlaying = false;
    publish();
    CHECK(ml::audio(2,0).words[1] == static_cast<i32>(17 + ml::holder(2,0)));
    ml::testPlaying = true;
    unsigned char preset[ml::track_bytes] = {};
    ml::exportSound(2, preset);
    ml::soundClipboard(2, 0, false);
    ml::soundClipboard(3, 0, true);
    CHECK(ml::shown(3) == 3 && !ml::room->automation.count(3 * 16));
    ml::importSound(3, nullptr);
    CHECK(!ml::shown(3) && !ml::get(3, 0).on);
    ml::importSound(3, preset);
    CHECK(ml::shown(3) == 3);
    for (u32 c=0;c<3;++c) CHECK(ml::get(3,c).words[1] == static_cast<i32>(17 + ml::holder(3,c)));
    ml::patternClipboard(2,0,false);
    ml::patternClipboard(4,0,true);
    CHECK(ml::room->automation.count(4 * 16) == 6);
    static ml::Snapshot snap;
    CHECK(ml::capture(snap) && ml::completeBank(snap.data, snap.size, 5));
    CHECK(ml::bankVersion(snap.data, snap.size) == 5);
    CHECK(!ml::completeBank(snap.data, snap.size - 1, 5));
    CHECK(!ml::completeBank(snap.data, snap.size, 4));
    u32 masks[16] = {};
    masks[2] = 1;
    CHECK(ml::compare(snap,masks));
    CHECK(ml::set(2,0,ml::Settings{}));
    CHECK(ml::set(4,0,ml::Settings{}));
    CHECK(!ml::compare(snap,masks) && ml::canRestore(snap,masks));
    ml::recall(snap,masks);
    CHECK(ml::compare(snap,masks) && ml::get(2,0).on && !ml::get(4,0).on);
    ml::clear();
    publish();
    ml::loadBegin();
    for (u32 i = 0; i < snap.size; ++i) ml::loadByte(snap.data[i]);
    ml::loadEnd(5, true);
    publish();
    CHECK(ml::room->automation.size() == 12 && ml::shown(2) == 3);
    CHECK(ml::show(2,0));
    CHECK(ml::half(ml::lockWord(p,0,1)) == 40 && ml::half(ml::lockWord(p,127,1)) == 100);
    publish();
    // One atomic commit can wake a muted track. Truncation and invalid types
    // must leave the queue and prior settings untouched.
    unsigned char packet[ml::kFrame] = {'L',1,5,1};
    for (u32 i=0;i<4;++i) packet[4+i*ml::kUnit]=3;
    CHECK(!ml::receiveFrame(packet, sizeof(packet)-1));
    packet[4+3*ml::kUnit]=255;
    CHECK(!ml::receiveFrame(packet,sizeof(packet)) && !ml::pendingEdit(5));
    packet[4+3*ml::kUnit]=3;
    CHECK(ml::receiveFrame(packet,sizeof(packet)) && ml::pendingEdit(5));
    CHECK(!ml::hasCopies(5));
    blocks();
    CHECK(ml::gates[5].active==7 && stockOn[5] && types[5]==1);
    auto* front = packet + 4 + 3 * ml::kUnit;
    front[1] = 19;
    front[5] = 21;
    CHECK(ml::receiveFrame(packet, sizeof(packet)));
    trackWords[5][25] = 42;
    stockOn[5] = false;
    blocks();
    CHECK(!stockOn[5] && trackWords[5][24] == 19 && trackWords[5][25] == 42);
    // Back-to-back rows across ring wrap must use the latest front.
    front[1] = 22;
    CHECK(ml::receiveFrame(packet, sizeof(packet)));
    front[1] = 23;
    CHECK(ml::receiveFrame(packet, sizeof(packet)));
    blocks();
    CHECK(stockOn[5] && trackWords[5][24] == 23 && trackWords[5][25] == 21);
    ml::clear();
    publish();
    return 0;
}

static int linkedLocks() {
    ml::clear();
    constexpr u32 t = 6;
    auto& v = ml::testView;
    v.count[t] = 2;
    publish();
    // Sequence A has the default page order. Its native lock belongs to
    // oscillator 1, regardless of the linked sound's current editor page.
    auto* p = ml::patternData(t, 0);
    ml::lockMask(p, 0) = p[0x305b] = 2;
    ml::writeHalf(ml::lockWord(p, 0, 1), 40);
    ml::testLinked = true;
    v.current[t] = 1;
    v.selected[t] = 0;
    publish();
    stock_gui[t] = lfo(1, 1, 70, 0);
    CHECK(ml::show(t, 1));
    ml::deliver(t);
    publish();
    // Even with no hidden automation, stock has just applied A's native
    // value to the wrong page. The row must put it on LFO 1.
    trackWords[t][25] = 40 << 16;
    ml::step(t, 0);
    blocks();
    CHECK(ml::audio(t, 0).words[1] == 40 << 16 && trackWords[t][25] == 70);
    const ml::Field locks[] = {{1,41}, {9,42}, {17,43}};
    CHECK(ml::room->automation.replace(ml::rowId(t, 0), locks, 3));
    const u32 pages[] = {3,2,0,1};
    for (u32 page : pages) {
        CHECK(ml::show(t, page));
        ml::deliver(t);
        publish();
        trackWords[t][25] = 40 << 16;
        ml::step(t, 0);
        blocks();
        CHECK(trackWords[t][25] == static_cast<i32>((40 + page) << 16));
        for (u32 c = 0; c < 3; ++c)
            CHECK(ml::audio(t,c).words[1] == static_cast<i32>((40 + ml::holder(t,c)) << 16));
        CHECK(ml::half(ml::lockWord(p, 0, 1)) == 40);
    }
    // More rows than fit before a single audio block. A linked step
    // release must supersede the outstanding lock, including at stop.
    for (u32 i = 0; i < 6; ++i) ml::step(t, 0);
    ml::step(t, 480);
    blocks();
    CHECK(trackWords[t][25] == 70);
    for (u32 i = 0; i < 6; ++i) ml::step(t, 0);
    ml::testPlaying = false;
    publish();
    CHECK(trackWords[t][25] == 70);
    ml::testPlaying = true;
    ml::testLinked = false;
    v.current[t] = 0;
    v.count[t] = 1;
    ml::lockMask(p, 0) = p[0x305b] = 0;
    ml::clear();
    publish();
    return 0;
}

static int presetAssignments() {
    ml::clear();
    publish();
    unsigned char row[ml::track_bytes] = {};
    for (u32 front = 0; front < ml::lfos; ++front) {
        ml::resetTrack(0);
        stock_gui[0] = {};
        CHECK(ml::show(0, front));
        for (u32 mask = 0; mask < 16; ++mask) {
            ml::assignedZero[0] = static_cast<unsigned char>(mask);
            const u32 saved = ml::exportSound(0, row);
            CHECK(saved == mask);
            ml::importSound(1, row, saved);
            CHECK(ml::shown(1) == front && ml::assignedZero[1] == mask);
        }
    }
    ml::importSound(1, row);
    CHECK(!ml::assignedZero[1]);
    row[3] = 255; // Reject the first copy's type and its assignment together.
    ml::importSound(1, row, 15);
    CHECK(ml::assignedZero[1] == (15u ^ (1u << row[1])));
    row[1] = row[0]; // Duplicate logical slot invalidates the row.
    ml::importSound(1, row, 15);
    CHECK(!ml::assignedZero[1] && !ml::shown(1));
    ml::clear();
    publish();
    return 0;
}

static int clipboardLimits() {
    ml::clear();
    publish();
    const ml::Field source[] = {{1,11},{9,12}};
    const ml::Field destination[] = {{17,13}};
    CHECK(ml::set(0, 0, lfo(1, 1, 31, 0)));
    ml::assignedZero[0] = 5; // Explicit assignments for LFOs 1 and 3.
    CHECK(ml::room->automation.replace(0, source, 2));
    CHECK(ml::patternClipboard(0,0,false));
    ml::soundClipboard(0,0,false);
    ml::loadBegin();
    ml::loadEnd(0,true);
    publish();
    CHECK(ml::patternClipboard(1,0,true));
    CHECK(ml::room->automation.count(16) == 2 && ml::get(1,0).words[1] == 31);
    ml::soundClipboard(2,0,true);
    CHECK(ml::assignedZero[2] == 5);
    CHECK(ml::get(2,0).words[1] == 31 && !ml::room->automation.count(32));
    CHECK(ml::set(3,0,lfo(1,1,99,0)));
    CHECK(ml::room->automation.replace(48, destination, 1));
    stock_gui[4] = lfo(1,1,40,0);
    CHECK(ml::show(4, 1));
    auto* p = ml::patternData(4,0);
    ml::lockMask(p, 0) = p[0x305b] = 2;
    ml::writeHalf(ml::lockWord(p, 0, 1), 77);
    for (u32 i = 0; i < ml::kRowLocks; ++i)
        ml::room->scratch[i] = {static_cast<unsigned short>(32 * (i / 24) + i % 24), 99};
    for (u32 id = 80; ml::room->automation.size() < ml::lock_limit; id += 16) {
        const u32 left = ml::lock_limit - ml::room->automation.size();
        CHECK(id < 128 && ml::room->automation.replace(id, ml::room->scratch, left < ml::kRowLocks ? left : ml::kRowLocks));
    }
    CHECK(!ml::patternClipboard(3,0,true));
    CHECK(ml::get(3,0).words[1] == 99 && ml::room->automation.count(48) == 1);
    CHECK(ml::room->automation.fields[ml::room->automation.base[48]].value == 13);
    CHECK(!ml::show(4,0));
    unsigned char row[ml::track_bytes] = {};
    ml::exportSound(2, row);
    // The full lock pool keeps LFO 2 in front. Swap the bits for LFOs 1 and 2 only.
    ml::importSound(4, row, 5);
    CHECK(ml::shown(4) == 1 && ml::assignedZero[4] == 6);
    ml::importSound(4,nullptr);
    CHECK(!ml::assignedZero[4]);
    CHECK(ml::shown(4) == 1 && ml::room->automation.size() == ml::lock_limit);
    for (u32 c = 0; c < 3; ++c) CHECK(!ml::get(4,c).on);
    ml::soundClipboard(4,0,true);
    CHECK(ml::assignedZero[4] == 6);
    CHECK(ml::shown(4) == 1 && ml::get(4,0).words[1] == 31);
    CHECK(ml::half(ml::lockWord(p,0,1)) == 77 && ml::lockMask(p,0) == 2);
    ml::lockMask(p,0) = p[0x305b] = 0;
    ml::clear();
    publish();
    return 0;
}

static int patternCases() {
    ml::clear();
    auto& v = ml::testView;
    v.count[0] = v.count[15] = 2;
    publish();
    stock_gui[0] = lfo(1, 1, 23, 0);
    CHECK(ml::show(0, 2));
    CHECK(ml::set(0, 2, lfo(2, 1, 45, 0)));
    CHECK(ml::set(15, 0, lfo(0, 1, 67, 0)));
    publish();
    const u32 before = stock_loads;
    v.current[0] = 1;
    publish();
    CHECK(!ml::shown(0) && !ml::hasCopies(0) && ml::audio(15, 0).words[1] == 67);
    CHECK(ml::set(0, 1, lfo(1, 1, 99, 0)));
    // A new pattern inherits the source once, then edits diverge.
    v.count[0] = 3;
    v.current[0] = 2;
    publish();
    CHECK(ml::get(0, 1).words[1] == 99);
    CHECK(ml::set(0, 1, ml::Settings{}));
    v.current[0] = 0;
    v.current[15] = 1;
    publish();
    CHECK(ml::shown(0) == 2 && ml::holder(0, 1) == 0 && ml::audio(0, 1).words[1] == 23);
    CHECK(ml::audio(0, 2).words[1] == 45 && !ml::hasCopies(15) && stock_loads == before);
    ml::patternClipboard(0, 0, false);
    CHECK(ml::set(0, 2, lfo(2, 1, 81, 0)));
    ml::patternClipboard(1, 0, true);
    publish();
    CHECK(ml::shown(1) == 2 && ml::audio(1, 2).words[1] == 45);
    unsigned char bank[ml::save_bytes];
    const u32 length = ml::save(bank);
    CHECK(length == ml::mask_bytes + 4 * ml::track_bytes);
    auto load = [](const unsigned char* bytes, u32 size, u32 version) {
        ml::loadBegin();
        for (u32 i = 0; i < size; ++i) ml::loadByte(bytes[i]);
        ml::loadEnd(version, true);
    };
    ml::clear();
    publish();
    ml::testLoading = true;
    ml::loadBegin();
    for (u32 i = 0; i < length; ++i) ml::loadByte(bank[i]);
    ml::loadEnd(4, true, bank);
    ml::tick();
    CHECK(!ml::any());
    ml::testLoading = false;
    // The old project is still active. A failed second load cannot smear
    // its bytes over the first project's pending bank.
    ml::loadBegin();
    for (u32 i = 0; i < length; ++i) ml::loadByte(0xff);
    ml::loadEnd(4, false);
    ml::tick();
    CHECK(!ml::any());
    v.project = bank;
    v.current[0] = 1;
    publish();
    CHECK(ml::audio(0, 1).words[1] == 99 && ml::shown(1) == 2);
    v.current[0] = 0;
    v.current[15] = 0;
    publish();
    CHECK(ml::shown(0) == 2 && ml::audio(0, 2).words[1] == 81 && ml::audio(15, 0).words[1] == 67);
    // Delete the middle pattern. The old third pattern was empty.
    v.current[0] = 1;
    publish();
    v.count[0] = 2;
    publish();
    CHECK(!ml::shown(0) && !ml::hasCopies(0));
    // A link supplies the sound while Arrange copies the scene pattern.
    ml::testLinked = true;
    v.selected[0] = 1;
    v.current[0] = 0;
    publish();
    CHECK(ml::shown(0) == 2);
    v.count[0] = 3;
    v.selected[0] = 2;
    publish();
    ml::testLinked = false;
    v.current[0] = 2;
    publish();
    CHECK(!ml::shown(0) && !ml::hasCopies(0));
    load(bank, length - 1, 4);
    publish();
    CHECK(!ml::any() && !ml::save(bank));
    // A v3 track row migrates to all existing patterns, including inactive ones.
    CHECK(ml::set(0, 1, lfo(1, 1, 75, 0)));
    for (u32 t = 0; t < ml::tracks; ++t) ml::encodeRow(t, bank + t * ml::track_bytes);
    load(bank, ml::v3_bytes, 3);
    publish();
    v.current[0] = 2;
    publish();
    CHECK(ml::audio(0, 1).words[1] == 75);
    ml::clear();
    for (auto& n : v.count) n = ml::patterns;
    for (u32 i = 0; i < ml::patterns; ++i) {
        for (auto& index : v.current) index = i;
        ml::tick();
        for (u32 t = 0; t < ml::tracks; ++t) {
            CHECK(ml::set(t, 0, lfo(0, 1, 1 + i * 16 + t, 0)));
        }
    }
    CHECK(ml::save(bank) == ml::bank_bytes);
    load(bank, ml::bank_bytes, 4);
    publish();
    for (u32 i = 0; i < ml::patterns; ++i) {
        for (auto& index : v.current) index = i;
        publish();
        for (u32 t = 0; t < ml::tracks; ++t) {
            CHECK(ml::audio(t, 0).words[1] == static_cast<i32>(1 + i * 16 + t));
        }
    }
    ml::clear();
    v.project = nullptr;
    for (auto& n : v.count) n = 1;
    for (auto& i : v.current) i = 0;
    publish();
    CHECK(!ml::any());
    return 0;
}

int main() {
    // A fresh project's idle refresh cycle sends nothing.
    const u32 cycle = ml::tracks * ml::copies * ml::kRefreshTicks;
    for (u32 i = 0; i < cycle; ++i) ml::tick();
    CHECK(messages == 0);
    // GUI: settings are checked, kept and published two copies per tick, each
    // one B3 transaction of 11 messages.
    CHECK(!ml::set(16, 0, lfo(1, 3, 10, 0)) && !ml::set(0, 3, lfo(1, 3, 10, 0)));
    CHECK(!ml::set(0, 0, lfo(4, 3, 10, 0)) && !ml::any());
    CHECK(ml::set(2, 0, lfo(1, 3, 10, 0)) && ml::set(2, 1, lfo(1, 3, 20, 0)) && ml::set(2, 2, lfo(6, 0, 50, 0)));
    CHECK(ml::any() && ml::get(2, 1).words[1] == 20);
    ml::tick();
    // Received, but the render takes them only at the track's next block.
    CHECK(messages == 2 * 11 && !ml::audio(2, 0).on);
    CHECK(!ml::hasCopies(2) && ml::gates[2].produced != ml::gates[2].consumed);
    ml::apply(2);
    CHECK(ml::hasCopies(2) && ml::gates[2].active == 3 && !ml::hasCopies(1));
    CHECK(ml::gates[2].produced == ml::gates[2].consumed);
    CHECK(ml::audio(2, 0).on && ml::audio(2, 1).on && !ml::audio(2, 2).on);
    ml::tick();
    ml::apply(2);
    CHECK(messages == 3 * 11 && ml::audio(2, 2).type == 6 && ml::audio(2, 2).words[1] == 50);
    ml::tick();
    CHECK(messages == 3 * 11);  // nothing changed, nothing sent
    // Refreshes still cross the wire for used slots but never wake the
    // renderer if the last successful enqueue already holds this value.
    const u32 previous = ml::gates[2].produced;
    for (u32 i = 0; i < cycle; ++i) {
        const u32 before = messages;
        ml::tick();
        CHECK(messages - before <= 3);
    }
    CHECK(messages == 6 * 11 && ml::gates[2].produced == previous);
    // Interrupt a retry with a newer edit. No mixed or partial transaction
    // may reach the audio role, and the immediate edit must not wait.
    ml::refresh_next = 2 * ml::copies + 2;
    ml::idle_ticks = 0;
    ml::tick();
    ml::tick();
    CHECK(messages == 6 * 11 + 6 && ml::gates[2].produced == previous);
    CHECK(ml::set(2, 2, lfo(6, 0, 51, 0)));
    ml::tick();
    ml::apply(2);
    CHECK(ml::audio(2, 2).words[1] == 51 && ml::gates[2].produced == previous + 1);
    CHECK(ml::set(2, 2, lfo(6, 0, 50, 0)));
    publish();
    // An incomplete transaction changes nothing on the audio role.
    drop_word = true;
    CHECK(ml::set(2, 2, lfo(6, 0, 60, 0)));
    publish();
    CHECK(ml::audio(2, 2).words[1] == 50);
    drop_word = false;
    CHECK(ml::set(2, 2, lfo(6, 0, 61, 0)));
    publish();
    CHECK(ml::audio(2, 2).words[1] == 61);
    CHECK(ml::set(2, 2, lfo(6, 0, 50, 0)));
    publish();
    // B3 ids outside the LFOs' are not ours; a bad type or a stale commit is refused.
    // What the other services send goes past: a tape machine's are 161..222.
    for (u32 id = 0; id < 223; ++id) CHECK(!ml::receive(id, 1));
    CHECK(ml::message_begin == 223 && ml::swap_commit <= 255);
    CHECK(!ml::receive(ml::swap_commit + 1, 0) && ml::receive(ml::swap_begin, -1));
    ml::receive(ml::message_begin, 2 | 1 << 4 | 77 << 6);
    ml::receive(ml::message_flags, 1 | 4 << 1);
    for (u32 i = 0; i < 8; ++i) ml::receive(ml::message_word + i, 99);
    ml::receive(ml::message_commit, 77);
    blocks();
    CHECK(ml::audio(2, 1).words[1] == 20);
    ml::receive(ml::message_begin, 2 | 1 << 4 | 78 << 6);
    ml::receive(ml::message_flags, 1 | 1 << 1);
    for (u32 i = 0; i < 8; ++i) ml::receive(ml::message_word + i, 99);
    ml::receive(ml::message_commit, 79);
    // A swap's messages inside a copy's transaction end it.
    ml::receive(ml::message_begin, 2 | 1 << 4 | 80 << 6);
    ml::receive(ml::message_flags, 1 | 1 << 1);
    ml::receive(ml::swap_stock_word, 99);
    for (u32 i = 0; i < 8; ++i) ml::receive(ml::message_word + i, 99);
    ml::receive(ml::message_commit, 80);
    blocks();
    CHECK(ml::audio(2, 1).words[1] == 20);

    const u32 calls_before = evaluations, flags = flagLookups, saves = slotLookups;
    // Audio: a voice on track 3 with stock's LFO on, adding 5 to word 3. Two
    // copies add 10 and 20 to the same word; the third ducks the buffer.
    stockOn[2] = true;
    types[2] = 1;
    stock_lfo_words(2, 3, 5, 0);
    trackWords[2][3] = 100;
    CHECK(ml::voicePass0(voice(), 2, words(2)) == 1);
    CHECK(trackWords[2][3] == 135 && buffer == 1500);
    CHECK(ml::depth == 1); // both background writes share the first original
    // The swap put stock's own type and LFO words back.
    CHECK(types[2] == 1 && trackWords[2][24] == 3 && trackWords[2][25] == 5 && trackWords[2][26] == 0);
    // Stock's slot is stock's LFO's: index 3 with the copies' sum as its original.
    CHECK(slots[2] == 3 && originals[2] == 130);
    // Only stock's LFO reports telemetry; every copy kept its own state.
    CHECK(telemetry_calls == 1 && stock_evaluations == 1 && *reinterpret_cast<u32*>(voice_state) == 1);
    // The nonzero result skips pass 1 and still requests a restore.
    ml::voiceRestore(2);
    CHECK(trackWords[2][3] == 100 && restores == 1 && slots[2] == -1);

    // Three matching copies plus a single stock evaluation.
    CHECK(evaluations - calls_before == 4);
    CHECK(flagLookups == flags + 1 && slotLookups == saves + 1);

    // Stock's LFO off: copies still run, and stock's restore does not.
    stockOn[2] = false;
    const u32 stock_runs = stock_evaluations;
    CHECK(ml::voicePass0(voice(), 2, words(2)) == 1);
    CHECK(trackWords[2][3] == 130 && stock_evaluations == stock_runs);
    CHECK(flagLookups == flags + 1 && slotLookups == saves + 1);
    CHECK(!stockOn[2] && ml::depth == 1); // cached addresses, live enable flag
    ml::voiceRestore(2);
    CHECK(trackWords[2][3] == 100 && restores == 1);
    // A voice whose restore never ran is put back before the next voice.
    ml::voicePass0(voice(), 2, words(2));
    ml::voicePass0(voice(), 2, words(2));
    CHECK(trackWords[2][3] == 130);
    ml::voiceRestore(2);
    CHECK(trackWords[2][3] == 100);
    // No copy on and stock's LFO off: no restore needed.
    CHECK(ml::voicePass1(voice(), 5, words(5)) == 0);

    // Tracks: copies on pass 2 (before the voices) and pass 4 (after them).
    CHECK(ml::set(2, 0, lfo(1, 3, 10, 2)) && ml::set(2, 1, lfo(1, 4, 20, 4)) && ml::set(2, 2, lfo(1, 4, 0, 9)));
    publish();
    const Address tracks = reinterpret_cast<Address>(track_state);
    trackWords[2][4] = 7;
    CHECK(ml::trackPass(tracks, 2, words(2), 2) == 1 && trackWords[2][3] == 110 && trackWords[2][4] == 7);
    // A live engine change can suppress or enable the late filter pass
    // without changing any slot. The rejected pass must not borrow controls.
    useLateFilter = false;
    const u32 priorCalls = evaluations;
    CHECK(!ml::trackPass(tracks, 2, words(2), 4) && evaluations == priorCalls);
    CHECK(trackWords[2][3] == 110 && trackWords[2][4] == 7);
    useLateFilter = true;
    CHECK(ml::trackPass(tracks, 2, words(2), 4) == 1 && trackWords[2][4] == 27);
    ml::trackRestore(2, ml::TrackAfter);
    CHECK(trackWords[2][4] == 7 && trackWords[2][3] == 110 && restores == 1);
    ml::trackRestore(2, ml::TrackBefore);
    CHECK(trackWords[2][3] == 100 && restores == 1);
    // Stock's LFO on at pass 2: its restore runs for the scope it applied in.
    stockOn[2] = true;
    stock_lfo_words(2, 4, 1, 2);
    CHECK(ml::trackPass(tracks, 2, words(2), 2) == 1 && trackWords[2][3] == 110 && trackWords[2][4] == 8);
    ml::trackRestore(2, ml::TrackAfter);
    CHECK(restores == 1 && trackWords[2][4] == 8);
    ml::trackRestore(2, ml::TrackBefore);
    CHECK(restores == 2 && trackWords[2][4] == 7 && trackWords[2][3] == 100);

    // A note start resets stock's state, then each copy's own state.
    reset_count = 0;
    const u32 beforeReset = flagLookups;
    ml::reset(voice(), 2, words(2));
    CHECK(flagLookups == beforeReset); // stable addresses survive note starts
    CHECK(reset_count == 4 && reset_states[0] == voice());
    for (u32 i = 1; i < 4; ++i) CHECK(reset_states[i] != voice() && reset_states[i] != reset_states[i - 1]);
    CHECK(types[2] == 1 && trackWords[2][24] == 4);
    // Telemetry from stock's call site stays stock's.
    ml::telemetry(2, 0, 1, 1);
    CHECK(telemetry_calls == 3);

    // Showing another LFO. Stock's GUI storage holds what its audio side runs.
    stock_gui[2] = {1, 1, {4, 1, 2, 0, 0, 0, 0, 0}};
    for (u32 i = 3; i < 8; ++i) trackWords[2][ml::first_word + i] = 0;
    CHECK(stock_audio_is(2, stock_gui[2]) && ml::shown(2) == 0 && ml::holder(2, 1) == 2);
    // Every LFO state of the track: stock's and the copies' in the voice and the track.
    ml::voicePass0(voice(), 2, words(2));
    ml::voiceRestore(2);
    const Address voice_copy = reinterpret_cast<Address>(ml::find(voice(), false, 2)->state[1]);
    const Address track_copy = reinterpret_cast<Address>(ml::find(tracks, false, 2)->state[1]);
    *reinterpret_cast<u32*>(voice_state) = 111;
    *reinterpret_cast<u32*>(voice_copy) = 222;
    *reinterpret_cast<u32*>(track_state) = 333;
    *reinterpret_cast<u32*>(track_copy) = 444;
    // Show LFO 3 (slot 1): one swap transaction of 20 messages, then stock's setters.
    const ml::Settings leaving = stock_gui[2], target = ml::get(2, 1);
    u32 sent = messages;
    CHECK(ml::show(2, 2) && messages == sent + 20 && stock_loads == 1);
    CHECK(ml::shown(2) == 2 && ml::holder(2, 1) == 0 && equal(ml::get(2, 1), leaving) && equal(stock_gui[2], target));
    // Nothing changes on the audio role until the track's next block.
    CHECK(stock_audio_is(2, leaving) && equal(ml::audio(2, 1), target) && runs(voice()) == 111);
    ml::apply(2);
    CHECK(stock_audio_is(2, target) && equal(ml::audio(2, 1), leaving));
    // The two LFOs' states are exchanged: each keeps its phase.
    CHECK(runs(voice()) == 222 && runs(voice_copy) == 111 && runs(tracks) == 444 && runs(track_copy) == 333);
    // Stock's own messages for the target arrive after: nothing changes.
    ml::deliver(2);
    CHECK(stock_audio_is(2, target) && equal(ml::audio(2, 1), leaving));
    // The next tick publishes the slot once more as a copy, which changes nothing.
    sent = messages;
    ml::tick();
    ml::apply(2);
    CHECK(messages == sent + 11 && equal(ml::audio(2, 1), leaving) && stock_audio_is(2, target));
    CHECK(runs(voice()) == 222);
    // Back to LFO 1, with stock's messages first and a newer edit before the block.
    stock_first = true;
    CHECK(ml::show(2, 0) && ml::shown(2) == 0 && ml::holder(2, 1) == 2 && equal(stock_gui[2], leaving));
    CHECK(stock_audio_is(2, leaving));
    trackWords[2][ml::first_word + 1] = 77;
    ml::apply(2);
    CHECK(trackWords[2][ml::first_word + 1] == 77 && trackWords[2][ml::first_word + 2] == 2);
    CHECK(types[2] == 1 && stockOn[2] && equal(ml::audio(2, 1), target));
    CHECK(runs(voice()) == 111 && runs(voice_copy) == 222 && runs(tracks) == 333 && runs(track_copy) == 444);
    trackWords[2][ml::first_word + 1] = 1;
    stock_first = false;
    // The same LFO again changes nothing; bad numbers are refused.
    sent = messages;
    CHECK(ml::show(2, 0) && !ml::show(2, 4) && !ml::show(16, 0) && messages == sent && stock_loads == 2);
    // A stock type a copy cannot hold is refused.
    stock_gui[5] = {1, 4, {}};
    CHECK(!ml::show(5, 1) && messages == sent && ml::shown(5) == 0);
    // An LFO shown for the first time starts as a copy of the one it replaces, off.
    const ml::Settings track4 = {1, 2, {5, 6, 7, 8, 0, 0, 0, 1}};
    stock_gui[4] = track4;
    undelivered[4] = track4;
    waiting[4] = true;
    ml::deliver(4);
    CHECK(ml::show(4, 3) && ml::shown(4) == 3 && ml::holder(4, 2) == 0 && equal(ml::get(4, 2), track4));
    ml::Settings seeded = track4;
    seeded.on = 0;
    CHECK(equal(stock_gui[4], seeded));
    ml::apply(4);
    CHECK(stock_audio_is(4, seeded) && equal(ml::audio(4, 2), track4));
    publish();
    // A ring of pending changes the render never took drops the newest.
    for (i32 n = 1; n <= 9; ++n) {
        CHECK(ml::set(6, 0, lfo(1, 3, n, 0)));
        ml::tick();
    }
    ml::apply(6);
    CHECK(ml::audio(6, 0).words[1] == 8);
    // Dropping a full-ring write must not suppress its next retry.
    for (u32 i = 0; i < cycle; ++i) ml::tick();
    ml::apply(6);
    CHECK(ml::audio(6, 0).words[1] == 9);
    CHECK(ml::set(6, 0, lfo(1, 3, 10, 0)));
    publish();
    CHECK(ml::audio(6, 0).words[1] == 10);
    CHECK(ml::set(6, 0, ml::Settings{}));
    publish();

    // Saving (version 3): per track the LFO shown, then each slot's LFO, flags and words.
    unsigned char bytes[ml::v3_bytes];
    for (u32 t = 0; t < ml::tracks; ++t) ml::encodeRow(t, bytes + t * ml::track_bytes);
    const u32 at = 2 * ml::track_bytes + 1 + (3 + 4 * ml::words);
    CHECK(bytes[2 * ml::track_bytes] == 0 && bytes[at] == 2 && bytes[at + 1] == 1 && bytes[at + 2] == 1);
    CHECK(bytes[at + 3] == 4 && bytes[at + 7] == 20 && bytes[at + 11] == 4);
    const u32 four = 4 * ml::track_bytes;
    CHECK(bytes[four] == 3 && bytes[four + 1] == 1 && bytes[four + 1 + 35] == 2 && bytes[four + 1 + 70] == 0);
    CHECK(bytes[four + 72] == 1 && bytes[four + 73] == 2 && bytes[four + 74] == 5);
    // A load that failed keeps everything; one that succeeded takes its section.
    ml::loadBegin();
    for (u32 i = 0; i < ml::v3_bytes; ++i) ml::loadByte(i == at + 7 ? 33 : bytes[i]);
    ml::loadEnd(3, false);
    publish();
    CHECK(ml::get(2, 1).words[1] == 20);
    ml::loadBegin();
    for (u32 i = 0; i < ml::v3_bytes; ++i) ml::loadByte(i == at + 7 ? 33 : bytes[i]);
    ml::loadEnd(3, true);
    CHECK(publish() <= 12);  // untouched Aux slots need no clear messages
    CHECK(ml::get(2, 1).words[1] == 33 && ml::audio(2, 1).words[1] == 33 && ml::audio(2, 0).on);
    CHECK(ml::shown(4) == 3 && ml::holder(4, 2) == 0 && ml::holder(4, 0) == 1 && equal(ml::get(4, 2), track4));
    // A track whose LFO order does not add up loads with LFO 1 shown, its copies off.
    ml::loadBegin();
    for (u32 i = 0; i < ml::v3_bytes; ++i) ml::loadByte(i == four ? 1 : bytes[i]);
    ml::loadEnd(3, true);
    publish();
    CHECK(ml::shown(4) == 0 && ml::holder(4, 2) == 3 && !ml::get(4, 2).on && ml::get(2, 1).words[1] == 20);
    // Version 1 (multi-lfo-001): LFO 1 shown, slot c holding LFO c + 2.
    unsigned char v1[ml::v1_bytes] = {};
    const u32 old = (2 * ml::copies + 1) * (2 + 4 * ml::words);
    v1[old] = 1;
    v1[old + 1] = 6;
    v1[old + 2] = 9;
    ml::loadBegin();
    for (u32 i = 0; i < ml::v1_bytes; ++i) ml::loadByte(v1[i]);
    ml::loadEnd(1, true);
    publish();
    CHECK(ml::shown(4) == 0 && ml::holder(2, 1) == 2 && ml::get(2, 1).type == 6 && ml::get(2, 1).words[0] == 9);
    CHECK(ml::audio(2, 1).type == 6 && !ml::get(2, 0).on);
    // The wrong length for its version is not whole: everything clears.
    ml::loadBegin();
    for (u32 i = 0; i < ml::v1_bytes; ++i) ml::loadByte(v1[i]);
    ml::loadEnd(3, true);
    publish();
    CHECK(!ml::any());
    // A project saved without the section clears every copy.
    CHECK(ml::set(2, 0, lfo(1, 3, 10, 2)));
    publish();
    ml::loadBegin();
    ml::loadEnd(0, true);
    publish();
    CHECK(!ml::any() && !ml::audio(2, 0).on && !ml::audio(2, 1).on);

    CHECK(ml::set(6, 0, lfo(1, 1, 1, 0)));
    publish();
    CHECK(ml::hasCopies(6) && !ml::hasCopies(2) && !ml::hasCopies(8));
    // The stock-only path reaches each restore with no SDK evaluation.
    trackWords[2][3] = 100;
    types[2] = 1;
    for (u32 pass = 0; pass <= 4; pass += 2) {
        stock_lfo_words(2, 3, 5, pass);
        CHECK(evaluate_double(voice(), 2, words(2), pass) == 1);
        CHECK(trackWords[2][3] == 105);
        if (!pass) ml::voiceRestore(2);
        else ml::trackRestore(2, pass == 2 ? ml::TrackBefore : ml::TrackAfter);
        CHECK(trackWords[2][3] == 100 && slots[2] == -1);
    }

    // A configured but muted copy goes idle only when pass 2 takes the
    // change. Enabling another slot must wake the idle track on that pass.
    ml::Settings muted = lfo(1, 1, 1, 0);
    muted.on = 0;
    CHECK(ml::set(6, 0, muted));
    ml::tick();
    CHECK(ml::hasCopies(6));
    ml::trackPass(tracks, 6, words(6), 2);
    CHECK(!ml::hasCopies(6) && ml::gates[6].produced == ml::gates[6].consumed);
    CHECK(ml::set(6, 2, lfo(1, 3, 5, 2)));
    ml::tick();
    CHECK(!ml::hasCopies(6) && ml::gates[6].produced != ml::gates[6].consumed);
    CHECK(ml::trackPass(tracks, 6, words(6), 2) == 1);
    CHECK(ml::hasCopies(6) && trackWords[6][3] == 5);
    ml::trackRestore(6, ml::TrackBefore);
    CHECK(trackWords[6][3] == 0 && ml::depth == 0);
    // A lost project clear must be retried even though all GUI slots are zero.
    drop_word = true;
    ml::clear();
    publish();
    CHECK(ml::hasCopies(6));
    drop_word = false;
    for (u32 i = 0; i < cycle; ++i) ml::tick();
    ml::apply(6);
    CHECK(!ml::hasCopies(6));
    // The shared CV controller sees every affected slot, including opposite
    // signed depths and a silent visible LFO. No stale data after mute.
    for (u32 mask = 0; mask < 16; ++mask) {
        const i32 base[4] = {0x40000000, 0x40000000, 0x40000000, 0x40000000};
        i32 modulated[4];
        for (u32 i = 0; i < 4; ++i)
            modulated[i] = base[i] + ((mask & (1u << i)) ? (i % 2 ? -0x20000000 : 0x30000000) : 0);
        const u32 packet = ml::heldPack(base, modulated);
        for (u32 i = 0; i < 4; ++i) CHECK(ml::heldAmount(packet, i) == modulated[i] - base[i]);
        CHECK(!ml::heldAmount(packet, 4));
    }
    // Eight different Aux rows, including both effects. Three copies share
    // a destination, even with the visible slot off. Restore in stock order.
    u32 phase[16] = {};
    const u32 reports = telemetry_calls;
    for (u32 t = 8; t < 16; ++t) {
        for (u32 c = 0; c < 3; ++c) CHECK(ml::set(t, c, lfo(0, 1, t + c, 0)));
        trackWords[t][1] = 100;
        trackWords[t][24] = 1;
        trackWords[t][25] = 40;
        trackWords[t][28] = 91;
    }
    publish();
    for (u32 t = 8; t < 16; ++t) {
        ml::auxPass(t, &phase[t], trackWords[t]);
        CHECK(trackWords[t][1] == 103 + 3 * static_cast<i32>(t) && slots[t] == -1);
        CHECK(trackWords[t][25] == 40 && trackWords[t][28] == 91);
        CHECK(ml::depth == 0 && telemetry_calls == reports);
        u32 frame[3];
        CHECK(ml::readAnimation(t, frame));
        ml::receiveAnimation(t, frame);
        ml::tick();
        CHECK(ml::animationAmount(t, 1, 4) == 0x30000004);
        CHECK(ml::animationAmount(t, 1, -0x30000000) == 0);
        CHECK(ml::animationAmount(t, 1, 0x60000000) == 0x7fffffff);
        CHECK(ml::animationAmount(t, 2, 5) == 5);
        CHECK(ml::animationAmount(t - 1, 1, 6) == 6);
        CHECK(ml::animationAmount(t, 58, 7) == 7);
    }
    ml::testMillis += 96;
    for (u32 i = 0; i < 8; ++i) ml::tick();
    CHECK(ml::animationAmount(15, 1, 1) == 1);
    {
        u32 frame[3];
        for (u32 i = 1; i <= 3; ++i) {
            ml::runningCopy = i;
            ml::telemetry(15, 1, -0x40000000, 0x20000000);
        }
        ml::runningCopy = 0;
        CHECK(ml::readAnimation(15, frame));
        ml::receiveAnimation(15, frame);
        ml::tick();
        CHECK(ml::animationAmount(15, 1, -0x60000000) == -0x7fffffff - 1);
        auto muted = ml::get(15, 0);
        muted.on = 0;
        CHECK(ml::set(15, 0, muted));
        CHECK(ml::animationAmount(15, 1, 0) == -0x20000000);
        muted.on = 1;
        CHECK(ml::set(15, 0, muted));
    }
    for (u32 t = 8; t < 16; ++t) {
        if (t % 2) ml::stock_lfo::evaluateAux(&phase[t], t, trackWords[t]);
        CHECK(trackWords[t][1] == 103 + 3 * static_cast<i32>(t) + (t % 2 ? 40 : 0));
        ml::auxRestore(t);
        CHECK(trackWords[t][1] == 100 && slots[t] == -1 && ml::depth == 0);
    }
    // The last FX track can exchange phases and settings with slot four.
    phase[15] = 90;
    stock_gui[15] = lfo(0, 1, 40, 0);
    stockOn[15] = true;
    CHECK(ml::show(15, 3));
    CHECK(ml::animationAmount(15, 1, 2) == 2);
    ml::auxPass(15, &phase[15], trackWords[15]);
    CHECK(phase[15] == 1 && ml::aux[7].phase[2] == 91 && trackWords[15][25] == 17);
    ml::auxRestore(15);
    ml::auxReset(15);
    CHECK(!ml::aux[7].phase[2] && ml::aux[6].phase[2] == 1);
    for (u32 t = 0; t < ml::tracks; ++t) ml::encodeRow(t, bytes + t * ml::track_bytes);
    ml::clear();
    ml::loadBegin();
    for (unsigned char b : bytes) ml::loadByte(b);
    ml::loadEnd(3, true);
    publish();
    CHECK(ml::shown(15) == 3 && ml::audio(15, 2).words[1] == 40);
    // A 007 companion covers only instruments. Never inherit old Aux slots.
    ml::loadBegin();
    for (u32 i = 0; i < ml::v2_bytes; ++i) ml::loadByte(bytes[i]);
    ml::loadEnd(2, true);
    publish();
    CHECK(!ml::shown(15) && !ml::hasCopies(15) && !ml::get(8, 0).on);
    // A new track reuses an old voice while its three copies are disabled.
    // A later page swap must not resurrect the previous track's state.
    auto* previousOwner = ml::find(voice(), true, 2);
    for (auto c = 0u; c < ml::copies; ++c) {
        previousOwner->state[c][0] = 99;
        previousOwner->state[c][ml::state_bytes - 1] = 55;
    }
    voice_state[ml::state_bytes - 1] = 42;
    ml::reset(voice(), 5, words(5));
    for (auto c = 0u; c < ml::copies; ++c) {
        ml::exchangeStates(5, c);
        CHECK(!runs(voice()) && voice_state[ml::state_bytes - 1] == 42);
    }
    // Aux lookup controls are unsigned even if a companion or transaction
    // supplies a negative word. Signed depth remains legal.
    const ml::Settings safe = lfo(0, 1, -1, 0);
    for (u32 k = 0; k < 4; ++k) {
        if (k == 1) continue;
        ml::clear();
        publish();
        ml::Settings bad = safe;
        bad.words[k] = -1;
        CHECK(!ml::set(9, 0, bad) && ml::set(9, 0, safe));
        for (u32 t = 0; t < ml::tracks; ++t) ml::encodeRow(t, bytes + t * ml::track_bytes);
        bytes[9 * ml::track_bytes + 4 + 4 * k + 3] |= 0x80;
        ml::loadBegin();
        for (auto b : bytes) ml::loadByte(b);
        ml::loadEnd(3, true);
        publish();
        CHECK(!ml::get(9, 0).on && !ml::hasCopies(9));
        stock_gui[9] = safe;
        CHECK(ml::show(9, 1));
        CHECK(!stock_gui[9].on && stock_gui[9].words[k] >= 0);
        publish();
        const u32 pendingBefore = ml::gates[9].produced;
        ml::publishSwap(9, 0, safe, bad);
        ml::publishSwap(9, 0, bad, safe);
        CHECK(ml::gates[9].produced == pendingBefore);
    }
    for (u32 t = 0; t < ml::tracks; ++t) ml::encodeRow(t, bytes + t * ml::track_bytes);
    ml::loadBegin();
    for (auto b : bytes) ml::loadByte(b);
    ml::loadEnd(3, true);
    ml::clear();
    publish();
    CHECK(!ml::any() && !ml::hasCopies(9));
    // An Aux track with all slots muted must still wake for a pending edit.
    CHECK(!ml::pendingEdit(9) && !ml::hasCopies(9));
    CHECK(ml::set(9, 1, lfo(0, 1, 13, 0)));
    ml::tick();
    CHECK(ml::pendingEdit(9) && !ml::hasCopies(9));
    ml::auxPass(9, &phase[9], trackWords[9]);
    CHECK(!ml::pendingEdit(9) && ml::hasCopies(9) && trackWords[9][1] == 113);
    ml::auxRestore(9);
    CHECK(trackWords[9][1] == 100);
    CHECK(ml::set(9, 1, ml::Settings{}));
    ml::tick();
    CHECK(ml::pendingEdit(9) && ml::hasCopies(9));
    ml::auxPass(9, &phase[9], trackWords[9]);
    CHECK(!ml::pendingEdit(9) && !ml::hasCopies(9) && trackWords[9][1] == 100);
    if (const int failure = passCombinations()) return failure;
    if (const int failure = cutoffEdges()) return failure;
    if (const int failure = patternCases()) return failure;
    if (const int failure = automationCases()) return failure;
    if (const int failure = linkedLocks()) return failure;
    if (const int failure = presetAssignments()) return failure;
    return clipboardLimits();
}
