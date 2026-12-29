// SDK test fixture: one generated synth voice adapter (voice.cpp) driven by
// seeded random call streams. It prints, per stream, a hash of every engine
// callback the adapter makes (which voice, which owner) and of every word it
// renders, so two adapters built from different templates can be compared
// stream by stream (tests/test_voice_pick.py). After every call it also hashes
// the adapter's whole state that both templates share: every voice (owner,
// since, next, born and the machine's voice words), the called handle (seen,
// asked, slot, wants, released), the block count and its tick; and every handle at the
// end of a segment. It counts the calls made while an owned voice below the
// lowest free one held a note waiting for it that a check would forget: the
// one case where the full scan, which asks those voices first, could act
// differently from taking the free voice first (the test expects none). Three kinds of stream:
// - stock: up to 27 voice wrappers on fixed indices, as stock plays a machine:
//   a fresh object before each note, renders once a block while a note sounds
//   or releases, a one-block fade and a restart on the same index when stock
//   takes a voice, releases, restarts in place and pauses of the clock;
// - moved: the same, with each note on a random index of 0..255;
// - any: calls in any order on any index, including ones stock never makes
//   (destroy, a start without a factory call, two renders in one block).
// Arguments: the number of segments (each one kind of stream) and the seed.
#include <cstdio>
#include <cstdlib>

static unsigned hash = 2166136261u, events;
static void mix(unsigned word) {
    for (int k = 0; k < 4; ++k) { hash ^= (word >> (8 * k)) & 0xffu; hash *= 16777619u; }
}
#include "voice.cpp"
// The pool's block count, tick, handles and ages: the template's pool (VoicePool.hpp), or the
// reference's globals (voice_scan.cpp.in, built with OPXY_REFERENCE_POOL).
#ifdef OPXY_REFERENCE_POOL
#define POOL_BLOCKS blocks
#define POOL_COUNTED counted
#define POOL_HANDLES handles
#define POOL_AGE age
#else
#define POOL_BLOCKS sdk_pool.blocks()
#define POOL_COUNTED sdk_pool.counted
#define POOL_HANDLES sdk_pool.handles
#define POOL_AGE sdk_pool.age
#endif
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index + 4; }
opxy::u32 ticks;
opxy::u32 sdk_voice_ticks() { return ticks; }
int slot_of(const void* voice) {
    for (unsigned i = 0; i < kVoices; ++i)
        if (voice == &voices[i].voice) return static_cast<int>(i);
    return -1;
}
// Every byte of a handle after its method table (seen, asked, slot, wants and,
// with the release callback, released); the table's address differs by build.
void handle_state(const Handle& h) {
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(&h);
    for (unsigned k = sizeof(void*); k < sizeof(Handle); ++k) mix(bytes[k]);
}
// The shared state after a call on `handle` (null: every handle).
void state(const void* handle) {
    mix(POOL_BLOCKS); mix(POOL_COUNTED);
    for (unsigned i = 0; i < kVoices; ++i) {
        const Slot& v = voices[i];
        mix(v.owner); mix(v.since); mix(v.next); mix(v.born);
        const opxy::u32* words = reinterpret_cast<const opxy::u32*>(&v.voice);
        for (unsigned k = 0; k < sizeof(v.voice) / 4; ++k) mix(words[k]);
    }
    if (handle) handle_state(*static_cast<const Handle*>(handle));
    else for (const Handle& h : POOL_HANDLES) handle_state(h);
}
// A call made while an owned voice below the lowest free one has a waiting
// note that a check would forget (forget(): the waiter missed two blocks).
unsigned stale;
void count_stale() {
    for (unsigned i = 0; i < kVoices; ++i) {
        const Slot& v = voices[i];
        if (!v.owner) return;  // the lowest free voice: none below it qualified
        if (v.next && POOL_AGE(POOL_HANDLES[v.next - 1].seen) > 2 && POOL_AGE(POOL_HANDLES[v.next - 1].asked) > 2) {
            ++stale;
            return;
        }
    }
}
void trace(unsigned what, const void* voice, opxy::u32 owner) {
    ++events;
    mix(what);
    mix(static_cast<unsigned>(slot_of(voice)));
    mix(owner);
}

namespace {
unsigned seed;
unsigned random(unsigned range) {
    seed = seed * 1103515245u + 12345u;
    return ((seed >> 8) & 0xffffffu) % range;
}
bool chance(unsigned percent) { return random(100) < percent; }
typedef int (*Method)(void*);
typedef int (*Render)(void*, opxy::i32*, const opxy::i32*);
int call(void* handle, unsigned entry) {
    count_stale();
    const void* const* table = *static_cast<const void* const* const*>(handle);
    using Start = int (*)(void*, opxy::u32, opxy::u32);
    const int result = entry == 4
        ? reinterpret_cast<Start>(const_cast<void*>(table[entry]))(handle, 60, 127)
        : reinterpret_cast<Method>(const_cast<void*>(table[entry]))(handle);
    state(handle);
    return result;
}
void render(void* handle) {
    const void* const* table = *static_cast<const void* const* const*>(handle);
    opxy::i32 output[2 * opxy::block_frames], parameters[64] = {};
    count_stale();
    reinterpret_cast<Render>(const_cast<void*>(table[2]))(handle, output, parameters);
    state(handle);
    mix(0x52454e44u);
    for (unsigned i = 0; i < opxy::block_frames; ++i) mix(static_cast<unsigned>(output[i]));
}
void* object(unsigned index) {
    count_stale();
    void* handle = probe_factory(index);
    if (!handle) std::exit(3);
    state(handle);
    return handle;
}
// A block's worth of the adapter's clock (ticks of 2^17 cycles, 580,352 a
// block), now and then a pause long enough for every note to count as ended.
void pass() {
    ticks += 4 + (random(9) < 4);
    if (chance(2)) ticks += 30 + random(120);
}

// Stock's voice wrappers: idle, sounding, releasing (blocks left) or fading
// for a note that restarts the same index after this block.
enum State { kIdle, kSounding, kReleasing, kFading };
struct Wrapper { State state; unsigned index, left; void* handle; };

void stock(unsigned blocks, bool moved) {
    Wrapper wrappers[27];
    const unsigned count = 1 + random(27);
    for (unsigned i = 0; i < count; ++i) wrappers[i] = Wrapper{kIdle, i, 0, nullptr};
    const unsigned busy = random(60);  // percent chance of a note each block
    for (unsigned b = 0; b < blocks; ++b) {
        for (unsigned n = chance(busy) ? 1 + random(3) : 0; n; --n) {
            unsigned w = random(count);
            for (unsigned k = 0; k < count && wrappers[w].state != kIdle; ++k) w = (w + 1) % count;
            Wrapper& wrapper = wrappers[w];
            if (wrapper.state == kIdle) {
                if (moved) wrapper.index = random(256);
                wrapper.handle = object(wrapper.index);
                call(wrapper.handle, 4);
                wrapper.state = kSounding;
            } else if (wrapper.state != kFading) {
                wrapper.state = kFading;  // stock takes the voice: one block's fade, then the new note
            }
        }
        for (unsigned i = 0; i < count; ++i) {
            Wrapper& wrapper = wrappers[i];
            if (wrapper.state == kSounding && chance(4)) {
                call(wrapper.handle, 7);  // stock's release
                wrapper.state = kReleasing;
                wrapper.left = random(12);
            } else if (wrapper.state == kSounding && chance(1)) {
                call(wrapper.handle, 4);  // a restart in place
            }
        }
        if (chance(1)) { pass(); ticks += 61; continue; }  // nothing renders for a while
        for (unsigned j = 0; j < count; ++j) {
            Wrapper& wrapper = wrappers[(j + b) % count];
            if (wrapper.state == kIdle) continue;
            render(wrapper.handle);
            if (wrapper.state == kReleasing && !wrapper.left--) {
                wrapper.state = kIdle;
            } else if (wrapper.state == kFading) {
                if (moved) wrapper.index = random(256);
                wrapper.handle = object(wrapper.index);
                call(wrapper.handle, 4);
                wrapper.state = kSounding;
            }
        }
        pass();
    }
}

void any(unsigned steps) {
    void* handles[256] = {};
    const unsigned span = 1 + random(256);
    for (unsigned s = 0; s < steps; ++s) {
        const unsigned index = random(span), what = random(100);
        void*& handle = handles[index];
        if (!handle || what < 12) {
            handle = object(index);
        } else if (what < 30) {
            call(handle, 4);
        } else if (what < 85) {
            render(handle);
        } else if (what < 88) {
            call(handle, 0);  // destroy
        } else if (what < 93) {
            call(handle, 7);  // release, or a no-op without the callback
        } else {
            pass();
        }
    }
}
}

int main(int argc, char** argv) {
    // Segments run one after another on the same adapter, so each starts from
    // whatever voices the ones before left; the hash runs on across them.
    const unsigned segments = argc > 1 ? static_cast<unsigned>(std::atoi(argv[1])) : 100;
    seed = argc > 2 ? static_cast<unsigned>(std::atoi(argv[2])) : 1;
    ticks = random(0x10000) << 15;  // the clock wraps
    for (unsigned segment = 0; segment < segments; ++segment) {
        const unsigned kind = random(3);
        if (kind == 0) stock(50 + random(400), false);
        else if (kind == 1) stock(50 + random(400), true);
        else any(500 + random(4000));
        state(nullptr);
        std::printf("%u %u %08x %u %u\n", segment, kind, hash, events, stale);
    }
    return 0;
}
