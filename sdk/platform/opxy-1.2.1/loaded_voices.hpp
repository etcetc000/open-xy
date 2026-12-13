// A synth from a machine file (interface 0.1): the base's voice pool (voice_pool.hpp, the one
// every built-in synth's adapter inlines) around the file's engine callbacks. The file
// holds only its engine and a table of five small callbacks with fixed C signatures
// (Audio below; its part's one entry, tooling/loadable.py ENTRIES, loaded_voice.cpp.in),
// which the base reads at each call, so the on-chip loader may re-point its render word
// at a copy in L2 (tooling/l2_hot.py LOADED_VTABLE). The base owns everything between
// stock and them: the handles, the method table, the pool, voice zeroing, the fade of a
// taken note, the Shift row's words and the pitch increments. A fix here reaches every
// loaded synth with a new base, without rebuilding its file.
//
// One block per synth holds its Machine, then its voices (DESC's voice record: bytes,
// alignment, the zeroed prefix, the capacity), then its shared state. A handle's method
// table is the slot's Methods row, a fixed place in the base (loadable.cpp.in sdk_loaded_vtables)
// whose word 11 names the Machine, so a method finds its machine from the handle. Every
// row's methods are the same functions, so the on-chip loader serves them as one blob
// (tooling/l2_hot.py POOL_VTABLES): it re-points each row's render word, never written here.
#pragma once
#include "voice_pool.hpp"
#include "synth_shift.hpp"

namespace opxy { namespace platform { namespace loaded {
// The audio part's callback table, in order: initialize, start, destroy, render, release.
// `voice` and `shared` are the base's storage of the engine's Voice and Shared; `controls`
// the eight parameter words, then the Shift row's eight for a synth with one; `increments`
// stock's 64 per-sample phase increments of the voice rendered.
typedef void (*Note)(void* voice, void* shared, u32 owner);
typedef void (*Render)(void* voice, void* shared, u32 owner, i32* output, const i32* controls, const u32* increments);
struct Audio { Note initialize, start, destroy; Render render; Note release; };  // release: null without one
// DESC's voice record (tooling/loadable.py VOICE), as the base checked it.
struct Shape { u32 voice_bytes, voice_align, zeroed, capacity, shared_bytes, shared_align; };
// The Shift row's tables (synth_shift.hpp play), from DESC's Shift record.
struct Row { u8 defaults[8], tops[8]; u32 buckets[8]; };

struct Slot : pool::SlotBase {
    void* storage;   // its voice in the block
    i32 kept[2];     // the Shift row words it last played (synth_shift.hpp play)
};
struct Voices {
    typedef loaded::Slot Slot;
    static const u32 kMaxVoices = pool::kStockVoices + 1;
    static const bool kRelease = true;
    const Audio* audio;   // in the file's part
    void* shared;
    const u32* increments;
    u32 voices, zeroed, frames;
    bool two, shifted;
    Row row;
    u32 count() const { return voices; }
    u32 outputs() const { return frames; }
    bool stereo() const { return two; }
    bool startable() const { return true; }
    void begin(Slot& slot, u32 id) {
        pool::zero_bytes(slot.storage, zeroed);
        audio->initialize(slot.storage, shared, id);
        audio->start(slot.storage, shared, id);
    }
    void restart(Slot& slot, u32 id) { audio->start(slot.storage, shared, id); }
    void destroy(Slot& slot, u32 owner) { audio->destroy(slot.storage, shared, owner); }
    void release(Slot& slot, u32 owner) {
        if (audio->release) audio->release(slot.storage, shared, owner);
    }
    void render(Slot& slot, u32 owner, i32* output, const i32* parameters, u32) {
        if (!shifted) {
            audio->render(slot.storage, shared, owner, output, parameters, increments);
            return;
        }
        i32 controls[2 * parameter_slots];
        for (u32 i = 0; i < parameter_slots; ++i) controls[i] = parameters[i];
        synth_shift::play(parameters, controls + parameter_slots, slot.kept, row.defaults, row.tops, row.buckets);
        audio->render(slot.storage, shared, owner, output, controls, increments);
    }
};

// A slot's method table: stock's 11 words, then the Machine (word 11); 16 words, so row k's
// render word sits at 64 k + 8.
const u32 kRowWords = 16, kRowMachine = 11;
typedef const void* Methods[kRowWords];
struct Machine {
    const void* const* vtable;   // its Methods row
    pool::Pool<Voices> pool;
};
inline Machine& machine_of(void* self) {
    return *static_cast<Machine*>(const_cast<void*>(static_cast<pool::Handle*>(self)->vtable[kRowMachine]));
}
inline pool::Handle* handle_of(void* self) { return static_cast<pool::Handle*>(self); }
inline int destroy(void* self) {
    machine_of(self).pool.end(handle_of(self));
    return 0;
}
inline int start(void* self) {
    machine_of(self).pool.start(handle_of(self));
    return 0;
}
inline int render(void* self, i32* output, const i32* parameters) {
    machine_of(self).pool.render(handle_of(self), output, parameters);
    return 0;
}
inline int release(void* self) {
    machine_of(self).pool.note_release(handle_of(self));
    return 0;
}
inline int stereo() { return 1; }
inline int zero() { return 0; }
inline void noop() {}
// A handle for stock's voice index (the slot's factory).
inline void* factory(Machine& m, u32 index) { return m.pool.factory(index, m.vtable); }

inline u32 align_up(u32 value, u32 align) { return (value + align - 1) & ~(align - 1); }
inline u32 voices_of(const Shape& s) { return pool::voices_for(s.capacity); }
inline u32 stride_of(const Shape& s) { return align_up(s.voice_bytes, s.voice_align); }
// Where the voices and shared state start in the block, and its bytes.
inline u32 arena_at(const Shape& s) { return align_up(sizeof(Machine), s.voice_align); }
inline u32 shared_at(const Shape& s) { return align_up(arena_at(s) + voices_of(s) * stride_of(s), s.shared_align); }
inline u32 block_bytes(const Shape& s) { return shared_at(s) + (s.shared_bytes ? s.shared_bytes : 4); }
inline u32 block_align(const Shape& s) {
    const u32 a = s.voice_align > s.shared_align ? s.voice_align : s.shared_align;
    return a > 4 ? a : 4;
}
// Whether a voice record is one the base can hold: powers of two up to 4 KiB, whole
// words, a zeroed prefix within the voice and a capacity of at least one voice.
inline bool power_of_two(u32 v) { return v >= 1 && v <= 4096 && !(v & (v - 1)); }
inline bool valid(const Shape& s) {
    return power_of_two(s.voice_align) && power_of_two(s.shared_align) && s.voice_bytes && s.voice_bytes % 4 == 0 &&
           s.voice_bytes < (1u << 20) && s.zeroed <= s.voice_bytes && s.capacity >= 1 && s.capacity <= 256 &&
           s.shared_bytes < (1u << 24);
}

// A row as the base initializes it, before build: the methods every loaded synth shares and
// stock's default method (a static initializer, so the on-chip loader's plan reads its words).
#define OPXY_LOADED_ROW(default_method)                                                                         \
    {reinterpret_cast<const void*>(&opxy::platform::loaded::destroy),                                            \
     reinterpret_cast<const void*>(&opxy::platform::loaded::destroy),                                            \
     reinterpret_cast<const void*>(&opxy::platform::loaded::render),                                             \
     reinterpret_cast<const void*>(&opxy::platform::loaded::noop),                                               \
     reinterpret_cast<const void*>(&opxy::platform::loaded::start),                                              \
     reinterpret_cast<const void*>(&opxy::platform::loaded::noop),                                               \
     reinterpret_cast<const void*>(&opxy::platform::loaded::zero),                                               \
     reinterpret_cast<const void*>(&opxy::platform::loaded::noop),                                               \
     reinterpret_cast<const void*>(&opxy::platform::loaded::zero),                                               \
     reinterpret_cast<const void*>(&opxy::platform::loaded::zero), (default_method), nullptr, nullptr, nullptr,   \
     nullptr, nullptr}
// Builds a machine in a block of block_bytes(shape) at `at`, aligned to block_align(shape):
// all of it zeroed (storage begins zeroed), each voice's place; then the row's words for it. `shift`:
// the Shift row's choices and defaults (SynthShift), or null without a row.
inline Machine* build(void* at, Methods& row, const Shape& shape, const Audio* audio, bool two, const u8* choices,
                      const u8* defaults, const u32* increments) {
    pool::zero_bytes(at, block_bytes(shape));
    unsigned char* const block = static_cast<unsigned char*>(at);
    Machine* const m = reinterpret_cast<Machine*>(block);
    Voices& v = m->pool.policy;
    v.audio = audio;
    v.shared = block + shared_at(shape);
    v.increments = increments;
    v.voices = voices_of(shape);
    v.zeroed = shape.zeroed;
    v.two = two;
    v.frames = two ? 2 * block_frames : block_frames;
    for (u32 i = 0; i < v.voices; ++i) m->pool.voices[i].storage = block + arena_at(shape) + i * stride_of(shape);
    v.shifted = choices != nullptr;
    for (u32 i = 0; choices && i < synth_shift::kEntries; ++i) {
        const u8 n = choices[i];
        v.row.defaults[i] = defaults[i];
        v.row.tops[i] = static_cast<u8>(synth_shift::top(n));
        v.row.buckets[i] = n >= 2 ? 0x7fffffffu / n : 0;
    }
    // The row's machine-specific words; the others are the row's from its initializer (OPXY_LOADED_ROW).
    row[7] = audio->release ? reinterpret_cast<const void*>(&release) : reinterpret_cast<const void*>(&noop);
    row[8] = two ? reinterpret_cast<const void*>(&stereo) : reinterpret_cast<const void*>(&zero);
    row[kRowMachine] = m;
    m->vtable = row;
    return m;
}
}}}
