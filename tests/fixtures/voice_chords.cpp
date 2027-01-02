// SDK test fixture: one generated synth voice adapter (voice.cpp) played the way
// stock plays chords, checking that every block stock renders a sounding or
// releasing note carries the machine's audio (tests/test_voice_chords.py).
//
// Stock's flow, as decoded from OS 1.2.1 (docs/abi-1.2.1.md, "Synth voices"):
// 27 voice wrappers on fixed indices 0..26, each track limited to `limit` notes.
// A note-on marks a wrapper; its track's voice loop then asks the factory for the
// index's object, starts it and renders it, once a block, until the note's
// release ends. At the limit a note takes the quietest released voice on the
// track (else the quietest past its first 8 blocks, else the oldest); that voice
// fades over one block, then the same index is asked for again and restarted.
// A note-on for a note still sounding retriggers it: in place (start only) or,
// as stock usually does, by the same fade and restart.
//
// Chords of 2 to 6 notes arrive over one or two blocks, are held, released, and
// the next chord comes during or after the release tails, often sharing notes.
// Modes:
//   0  stock's flow alone;
//   1  an audio stall: now and then, while notes still sound, the cycle clock
//      runs on past the adapter's 60-tick pause with no render before the next
//      chord's first note-on;
//   2  a restarted index renders a second time in the block it restarted in.
// Modes 1 and 2 make the adapter free voices whose notes still sound; it must
// give them a voice again at their next render. A pool smaller than the notes
// sounding makes the adapter take voices itself: a note it took fades and must
// stay silent, never heard again. The machine marks its output once its voice
// has had the release callback, so a releasing note must sound released.
// Arguments: mode, seed, chords, limit, moved (each note on a random unused index
// of 0..255 instead), release (the adapter has the release callback).
// Prints: notes, silent notes, silent blocks, the longest silent run, notes heard
// again after the adapter took their voice, releasing blocks heard without their
// release, and the adapter's fades.
#include <cstdio>
#include <cstdlib>
#include "voice.cpp"
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index + 4; }
opxy::u32 ticks;
opxy::u32 sdk_voice_ticks() { return ticks; }

namespace {
unsigned seed;
unsigned random(unsigned range) {
    seed = seed * 1103515245u + 12345u;
    return ((seed >> 8) & 0xffffffu) % range;
}
bool chance(unsigned percent) { return random(100) < percent; }
typedef int (*Method)(void*);
typedef int (*Render)(void*, opxy::i32*, const opxy::i32*);
void call(void* handle, unsigned entry) {
    const void* const* table = *static_cast<const void* const* const*>(handle);
    if (entry == 4) {
        using Start = int (*)(void*, opxy::u32, opxy::u32);
        reinterpret_cast<Start>(const_cast<void*>(table[entry]))(handle, 60, 127);
        return;
    }
    reinterpret_cast<Method>(const_cast<void*>(table[entry]))(handle);
}
// What a render carried: 0 silence, 1 the machine's audio, 2 its audio after
// the voice's release callback, which the machine marks negative
// (tests/test_voice_chords.py ENGINE); plus kFaded when the adapter faded it out
// for a note that took its voice (the block ends at zero).
const unsigned kFaded = 4;
unsigned render(void* handle) {
    const void* const* table = *static_cast<const void* const* const*>(handle);
    opxy::i32 output[2 * opxy::block_frames], parameters[64] = {};
    reinterpret_cast<Render>(const_cast<void*>(table[2]))(handle, output, parameters);
    if (!output[0]) return 0;
    return (output[0] < 0 ? 2 : 1) | (output[opxy::block_frames - 1] ? 0 : kFaded);
}

enum State { kIdle, kSounding, kReleasing, kFading };
struct Wrapper {
    State state;
    unsigned index, age, left, total;
    int note, next;
    void* handle;
    unsigned silent, run, rendered;
    bool taken;  // the adapter faded the note out for another
};
const unsigned kWrappers = 27;
Wrapper wrappers[kWrappers];
unsigned mode, limit, moved, released;
unsigned notes, silent_notes, silent_blocks, longest, revived, unreleased, fades;

void finish(Wrapper& w) {
    ++notes;
    if (w.silent) { ++silent_notes; silent_blocks += w.silent; }
    w.silent = w.run = w.rendered = 0;
    w.taken = false;
}
// Counts one render of a sounding or releasing note.
void tally(Wrapper& w, unsigned heard) {
    ++w.rendered;
    if (heard) {
        if (w.taken) { ++revived; w.taken = false; }
        if (heard & kFaded) { w.taken = true; ++fades; }
        w.run = 0;
        if (released && w.state == kReleasing && (heard & 3) != 2) ++unreleased;
    } else {
        ++w.silent;
        if (++w.run > longest) longest = w.run;
    }
}
void begin(Wrapper& w, int note) {
    if (moved) {
        for (;;) {
            const unsigned index = random(256);
            bool used = false;
            for (const Wrapper& other : wrappers)
                if (&other != &w && other.state != kIdle && other.index == index) used = true;
            if (!used) { w.index = index; break; }
        }
    }
    w.handle = probe_factory(w.index);
    if (!w.handle) std::exit(3);
    call(w.handle, 4);
    w.state = kSounding;
    w.note = note;
    w.age = 0;
}
// A released voice's level falls over its release; held ones are loudest.
long long level(const Wrapper& w) {
    return w.state == kReleasing ? (long long)w.left * 1000 / (long long)(w.total + 1) : 1000;
}
void note_on(int note) {
    for (Wrapper& w : wrappers)
        if ((w.state == kSounding || w.state == kReleasing) && w.note == note) {
            if (chance(25)) {  // in place
                finish(w);
                call(w.handle, 4);
                w.state = kSounding;
                w.age = 0;
            } else {
                w.state = kFading;
                w.next = note;
            }
            return;
        }
    unsigned active = 0;
    for (const Wrapper& w : wrappers) active += w.state != kIdle;
    if (active < limit)
        for (Wrapper& w : wrappers)
            if (w.state == kIdle) { w.state = kFading; w.next = note; w.age = 0; return; }
    Wrapper* best = nullptr;
    long long best_score = 0;
    for (Wrapper& w : wrappers) {
        if (w.state == kIdle || w.state == kFading) continue;
        const long long score = (w.state == kReleasing ? 0 : 1LL << 40) + (w.age < 8 ? 1LL << 32 : level(w));
        if (!best || score < best_score || (score == best_score && w.age > best->age)) {
            best = &w;
            best_score = score;
        }
    }
    if (best) { best->state = kFading; best->next = note; }
}
void note_off(int note, unsigned release) {
    for (Wrapper& w : wrappers)
        if (w.state == kSounding && w.note == note) {
            call(w.handle, 7);
            w.state = kReleasing;
            w.left = w.total = release;
        }
}
struct Event { bool on; int note; unsigned release; };
// One block: the events at a random point of the voice loop, then every
// wrapper's render; an idle wrapper marked for a note (kFading with no handle)
// starts its note in the loop, before its first render.
void block(const Event* events, unsigned count) {
    const unsigned at = random(kWrappers + 1);
    for (unsigned j = 0; j <= kWrappers; ++j) {
        if (j == at)
            for (unsigned e = 0; e < count; ++e)
                events[e].on ? note_on(events[e].note) : note_off(events[e].note, events[e].release);
        if (j == kWrappers) break;
        Wrapper& w = wrappers[j];
        if (w.state == kIdle) continue;
        if (w.state == kFading && !w.handle) { begin(w, w.next); }
        const bool fading = w.state == kFading;
        const unsigned heard = render(w.handle);
        ++w.age;
        if (!fading) tally(w, heard);
        if (w.state == kReleasing && !w.left--) {
            finish(w);
            w.state = kIdle;
            w.handle = nullptr;
        } else if (fading) {
            finish(w);
            begin(w, w.next);
            if (mode == 2) tally(w, render(w.handle));  // the restarted index renders again in this block
        }
    }
    ticks += 4 + (random(9) < 4);
}
}

int main(int argc, char** argv) {
    mode = argc > 1 ? static_cast<unsigned>(std::atoi(argv[1])) : 0;
    seed = argc > 2 ? static_cast<unsigned>(std::atoi(argv[2])) : 1;
    const unsigned chords = argc > 3 ? static_cast<unsigned>(std::atoi(argv[3])) : 500;
    limit = argc > 4 ? static_cast<unsigned>(std::atoi(argv[4])) : 8;
    moved = argc > 5 ? static_cast<unsigned>(std::atoi(argv[5])) : 0;
    released = argc > 6 ? static_cast<unsigned>(std::atoi(argv[6])) : 0;
    ticks = random(0x10000) << 15;  // the clock wraps
    for (unsigned i = 0; i < kWrappers; ++i) wrappers[i] = Wrapper{kIdle, i, 0, 0, 0, -1, -1, nullptr, 0, 0, 0, false};
    int previous[6] = {};
    unsigned previous_count = 0;
    for (unsigned c = 0; c < chords; ++c) {
        const unsigned size = 2 + random(5);
        int chord[6];
        for (unsigned i = 0; i < size; ++i)
            chord[i] = previous_count && chance(40) ? previous[random(previous_count)]
                                                    : 48 + static_cast<int>(random(24));
        const unsigned hold = 5 + random(300), release = random(800), gap = random(release + 60);
        bool sounding = false;
        for (const Wrapper& w : wrappers) sounding |= w.state != kIdle;
        if (sounding && mode == 1 && chance(30)) ticks += 61 + random(300);  // a stall before the chord
        else if (!sounding && chance(30)) ticks += 61 + random(500);       // a pause with nothing sounding
        Event on[6], off[6];
        for (unsigned i = 0; i < size; ++i) {
            on[i] = Event{true, chord[i], 0};
            off[i] = Event{false, chord[i], release};
        }
        if (chance(50)) {
            block(on, size);
        } else {
            const unsigned first = 1 + random(size - 1);
            block(on, first);
            block(on + first, size - first);
        }
        for (unsigned b = 0; b < hold; ++b) block(nullptr, 0);
        block(off, size);
        for (unsigned b = 0; b < gap; ++b) block(nullptr, 0);
        for (unsigned i = 0; i < size; ++i) previous[i] = chord[i];
        previous_count = size;
    }
    std::printf("%u %u %u %u %u %u %u\n", notes, silent_notes, silent_blocks, longest, revived, unreleased, fades);
    return 0;
}
