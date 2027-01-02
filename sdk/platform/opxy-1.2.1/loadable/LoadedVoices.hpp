/// @file
/// @brief A synth from a machine file: the base's voice pool around the file's engine callbacks.
///
/// The file holds only its engine and a table of five small callbacks with fixed C signatures
/// (Audio; its part's one entry, loaded_voice.cpp.in), which the base reads at each call, so the
/// on-chip loader may re-point its render word at a copy in L2 (tooling/l2_hot.py LOADED_VTABLE).
/// The base owns everything between stock and them: the handles, the method table, the pool
/// (VoicePool.hpp, the one every built-in synth's adapter inlines), voice zeroing, the fade of a
/// taken note, the output level, the Shift row's words and the pitch increments. A fix here
/// reaches every loaded synth with a new base, without rebuilding its file.
///
/// The handle identifies its synth by slot. The eight combinations of release, stereo and
/// gain share method tables, so the on-chip loader redirects only eight render words.
#pragma once

#include "../audio/VoicePool.hpp"
#include <opxy/synth/VoiceNote.hpp>
#include "../synth/SynthShift.hpp"

namespace opxy::platform::loaded {
/// An engine callback on a voice's note: the engine's Voice and Shared in the base's storage, and
/// the note's voice ID.
using Note = void (*)(void* voice, void* shared, u32 owner);
/// The engine's render: `controls` are the eight parameter words, then the Shift row's eight for a
/// synth with one; `increments` stock's 64 per-sample phase increments of the voice rendered.
using Render = void (*)(void* voice, void* shared, u32 owner, i32* output, const i32* controls,
                        const u32* increments);

/// The audio part's callback table.
struct Audio {
    /// Prepares a zeroed voice.
    Note initialize;
    /// Starts a note. With synth.velocity the high half holds the strike.
    Note start;
    /// Ends one.
    Note destroy;
    /// Renders a block.
    Render render;
    /// The note's key was released; null without one.
    Note release;
};

/// DESC's voice record (tooling/loadable/descriptors.py VOICE), as the base checked it (valid).
struct Shape {
    /// sizeof(Voice).
    u32 voiceBytes{};
    /// alignof(Voice).
    u32 voiceAlign{};
    /// The voice's leading bytes zeroed for a new note.
    u32 zeroed{};
    /// The machine's voiceCapacity.
    u32 capacity{};
    /// sizeof(Shared), 0 when empty.
    u32 sharedBytes{};
    /// alignof(Shared).
    u32 sharedAlign{};
    /// The Q31 level stock gives each voice after its render, for a synth with an output gain
    /// (resources.outputGainDb); 0 keeps stock's own method.
    u32 level{};
};

/// The Shift row's tables (SynthShift.hpp play), from DESC's Shift record.
struct Row {
    /// Each entry's default field.
    u8 defaults[synth_shift::kEntries]{};
    /// Each entry's highest field.
    u8 tops[synth_shift::kEntries]{};
    /// Each choice's bucket, 0 for an amount.
    u32 buckets[synth_shift::kEntries]{};
};

/// A loaded synth's voice.
// NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init) build zeroes the block it sits in.
struct Slot : pool::SlotBase {
    /// The engine's Voice in the block.
    void* storage{};
    /// The Shift row words it last played (SynthShift.hpp play).
    i32 kept[2]{};
};

/// The pool's policy for a loaded synth: its block's storage and its file's callbacks.
struct Voices {
    /// A voice's bookkeeping.
    using Slot = loaded::Slot;
    /// Room for any capacity.
    static constexpr u32 kMaxVoices = pool::kStockVoices + 1;
    /// A loaded synth may have the callback.
    static constexpr bool kRelease = true;

    /// The callbacks, in the file's part.
    const Audio* audio{};
    /// The engine's Shared in the block.
    void* shared{};
    /// Stock's pitch increments.
    const u32* increments{};
    /// The voices in use.
    u32 voices{};
    /// Bytes of a voice zeroed for a new note.
    u32 zeroed{};
    /// Words a block's output holds.
    u32 frames{};
    /// The Q31 output level (Shape::level).
    u32 level{};
    /// Whether the synth renders stereo.
    bool two{};
    /// Whether it has a Shift row.
    bool shifted{};
    /// The file requests velocity in the upper half of the start argument.
    bool strike{};
    /// The Shift row's tables.
    Row row{};

    /// @return The voices in use.
    u32 count() const
    {
        return voices;
    }
    /// @return Words a block's output holds.
    u32 outputs() const
    {
        return frames;
    }
    /// @return Whether the synth renders stereo.
    bool stereo() const
    {
        return two;
    }
    /// @return True: a built machine always has its voices.
    bool startable() const
    {
        return true;
    }
    /// @brief A voice's new note.
    /// @param slot The voice.
    /// @param id The note's voice ID.
    /// @param velocity The incoming strike, 1..127.
    void begin(Slot& slot, u32 id, u32 velocity)
    {
        pool::zeroBytes(slot.storage, zeroed);
        audio->initialize(slot.storage, shared, id);
        restart(slot, id, velocity);
    }
    /// @brief A held voice's note again.
    /// @param slot The voice.
    /// @param id The note's voice ID.
    /// @param velocity The incoming strike, 1..127.
    void restart(Slot& slot, u32 id, u32 velocity)
    {
        audio->start(slot.storage, shared, strike ? id | (velocity << 16) : id);
    }
    /// @brief A voice's note has ended.
    /// @param slot The voice.
    /// @param owner The note's voice ID.
    void destroy(Slot& slot, u32 owner)
    {
        audio->destroy(slot.storage, shared, owner);
    }
    /// @brief A note's key was released.
    /// @param slot The voice.
    /// @param owner The note's voice ID.
    void release(Slot& slot, u32 owner)
    {
        if (audio->release) {
            audio->release(slot.storage, shared, owner);
        }
    }
    /// @brief Renders a voice's block, with the Shift row's words after the controls.
    /// @param slot The voice.
    /// @param owner The note's voice ID.
    /// @param output The block.
    /// @param parameters The track record stock renders the voice with.
    void render(Slot& slot, u32 owner, i32* output, const i32* parameters, u32 /*voice*/)
    {
        if (!shifted) {
            audio->render(slot.storage, shared, owner, output, parameters, increments);
            return;
        }
        i32 controls[2 * parameter_slots];
        for (u32 i = 0; i < parameter_slots; ++i) {
            controls[i] = parameters[i];
        }
        synth_shift::play(parameters, controls + parameter_slots, slot.kept, row.defaults, row.tops,
                          row.buckets);
        audio->render(slot.storage, shared, owner, output, controls, increments);
    }
};

/// Stock calls eleven methods per voice. Only three entries vary between synths.
constexpr u32 kRowWords = 11;
constexpr u32 kRowRelease = 7; ///< Key release.
constexpr u32 kRowStereo = 8;  ///< Stereo output.
constexpr u32 kRowLevel = 10;  ///< Output level.
constexpr u32 kVariants = 8;   ///< One row per combination of these methods.
/// One synth's row of voice methods, as stock calls them.
using Methods = const void* [kRowWords];

/// A loaded synth's audio side, first in its block.
struct Machine {
    /// Its Methods row.
    const void* const* vtable{};
    /// Its voices.
    pool::Pool<Voices> pool{};
};

// A voice's record extends the pool's, for which the compiler calls offsetof only conditionally
// supported; every one the SDK builds with supports it.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
/// Where a machine's handles start.
constexpr u32 kHandlesAt = __builtin_offsetof(Machine, pool.handles);
#pragma GCC diagnostic pop
/// @param self A handle, as stock passes it to a method.
/// @return The handle.
inline pool::Handle* handleOf(void* self)
{
    return static_cast<pool::Handle*>(self);
}
/// @param self A handle, as stock passes it to a method.
/// @return Its machine.
inline Machine& machineOf(void* self)
{
    pool::Handle* const handle = handleOf(self);
    u8* const first = reinterpret_cast<u8*>(handle - handle->index);
    return *reinterpret_cast<Machine*>(first - kHandlesAt);
}
/// @brief Stock's destroy method.
/// @param self The handle.
/// @return 0.
inline int destroy(void* self)
{
    machineOf(self).pool.end(handleOf(self));
    return 0;
}
/// @brief Stock's start method.
/// @param self The handle.
/// @param velocity Raw strike, clamped to 1..127 for synths that request it.
/// @return 0.
inline int start(void* self, u32 /*key*/, u32 velocity)
{
    auto& pool = machineOf(self).pool;
    if (pool.policy.strike) {
        handleOf(self)->velocity = static_cast<u8>(sdk_voice_note::clampVelocity(velocity));
    }
    pool.start(handleOf(self));
    return 0;
}
/// @brief Stock's render method.
/// @param self The handle.
/// @param output The block.
/// @param parameters The track record stock renders the voice with.
/// @return 0.
inline int render(void* self, i32* output, const i32* parameters)
{
    machineOf(self).pool.render(handleOf(self), output, parameters);
    return 0;
}
/// @brief Stock's release method, for a synth with the callback.
/// @param self The handle.
/// @return 0.
inline int release(void* self)
{
    machineOf(self).pool.noteRelease(handleOf(self));
    return 0;
}
/// @brief Stock's level method, for a synth with an output gain. Stock asks once a block.
/// @param self The handle.
/// @return The Q31 level stock multiplies the voice by after its render.
inline i32 level(void* self)
{
    return static_cast<i32>(machineOf(self).pool.policy.level);
}
/// @brief Stock's stereo method, for a synth that renders stereo.
/// @return 1.
inline int stereo()
{
    return 1;
}
/// @brief A stock method that answers no.
/// @return 0.
inline int zero()
{
    return 0;
}
/// A stock method that does nothing.
inline void noop()
{
}
/// @brief A handle for one of stock's voice indices (the slot's factory).
/// @param machine The slot's machine.
/// @param index Stock's voice index.
/// @return The handle, or null for an index stock never uses.
inline void* factory(Machine& machine, u32 index)
{
    pool::Handle* handle = machine.pool.factory(index, machine.vtable);
    if (handle) {
        handle->index = static_cast<u8>(index);
    }
    return handle;
}

/// @param value An offset or size.
/// @param align A power of two.
/// @return The value rounded up to it.
inline u32 alignUp(u32 value, u32 align)
{
    return (value + align - 1) & ~(align - 1);
}
/// @param shape A voice record.
/// @return The voices its pool holds.
inline u32 voicesOf(const Shape& shape)
{
    return pool::voicesFor(shape.capacity);
}
/// @param shape A voice record.
/// @return Bytes from one voice to the next.
inline u32 strideOf(const Shape& shape)
{
    return alignUp(shape.voiceBytes, shape.voiceAlign);
}
/// @param shape A voice record.
/// @return Where the voices start in the block.
inline u32 arenaAt(const Shape& shape)
{
    return alignUp(sizeof(Machine), shape.voiceAlign);
}
/// @param shape A voice record.
/// @return Where the shared state starts in the block.
inline u32 sharedAt(const Shape& shape)
{
    return alignUp(arenaAt(shape) + voicesOf(shape) * strideOf(shape), shape.sharedAlign);
}
/// @param shape A voice record.
/// @return The block's bytes (tooling/loadable/budgets.py pool_bytes).
inline u32 blockBytes(const Shape& shape)
{
    return sharedAt(shape) + (shape.sharedBytes ? shape.sharedBytes : 4);
}
/// @param shape A voice record.
/// @return The block's alignment.
inline u32 blockAlign(const Shape& shape)
{
    const u32 align = shape.voiceAlign > shape.sharedAlign ? shape.voiceAlign : shape.sharedAlign;
    return align > 4 ? align : 4;
}
/// @param value An alignment.
/// @return Whether it is a power of two up to 4 KiB.
inline bool powerOfTwo(u32 value)
{
    return value >= 1 && value <= 4096 && !(value & (value - 1));
}
/// @brief Whether a voice record is one the base can hold: whole words, a zeroed prefix within the
/// voice, a capacity of at least one voice and a level that is not negative.
/// @param shape A voice record.
/// @return Whether it is.
inline bool valid(const Shape& shape)
{
    constexpr u32 kMostVoiceBytes = 1u << 20;
    constexpr u32 kMostSharedBytes = 1u << 24;
    return powerOfTwo(shape.voiceAlign) && powerOfTwo(shape.sharedAlign) && shape.voiceBytes &&
           shape.voiceBytes % 4 == 0 && shape.voiceBytes < kMostVoiceBytes &&
           shape.zeroed <= shape.voiceBytes && shape.capacity >= 1 && shape.capacity <= 256 &&
           shape.sharedBytes < kMostSharedBytes && shape.level <= 0x7fffffffu;
}

/// Static method addresses let the L2 planner find every render word before linking.
#define OPXY_LOADED_ROW(flags, default_method)                                                     \
    {reinterpret_cast<const void*>(&opxy::platform::loaded::destroy),                              \
     reinterpret_cast<const void*>(&opxy::platform::loaded::destroy),                              \
     reinterpret_cast<const void*>(&opxy::platform::loaded::render),                               \
     reinterpret_cast<const void*>(&opxy::platform::loaded::noop),                                 \
     reinterpret_cast<const void*>(&opxy::platform::loaded::start),                                \
     reinterpret_cast<const void*>(&opxy::platform::loaded::noop),                                 \
     reinterpret_cast<const void*>(&opxy::platform::loaded::zero),                                 \
     ((flags) & 1 ? reinterpret_cast<const void*>(&opxy::platform::loaded::release)                \
                  : reinterpret_cast<const void*>(&opxy::platform::loaded::noop)),                 \
     ((flags) & 2 ? reinterpret_cast<const void*>(&opxy::platform::loaded::stereo)                 \
                  : reinterpret_cast<const void*>(&opxy::platform::loaded::zero)),                 \
     reinterpret_cast<const void*>(&opxy::platform::loaded::zero),                                 \
     ((flags) & 4 ? reinterpret_cast<const void*>(&opxy::platform::loaded::level)                  \
                  : (default_method))}

/// @brief Builds a machine in a block, all of it zeroed, with each voice's place; then the row's
/// shared methods are selected once, before any voice is started.
/// @param at A block of blockBytes(shape), aligned to blockAlign(shape).
/// @param rows The shared method tables, indexed by release, stereo and gain flags.
/// @param shape The voice record.
/// @param audio The file's callbacks.
/// @param two Whether the synth renders stereo.
/// @param choices The Shift row's choices (SynthShift), or null without a row.
/// @param defaults The Shift row's defaults.
/// @param increments Stock's pitch increments.
/// @param strike Whether the file accepts a packed strike at start.
/// @return The machine.
inline Machine* build(void* at, Methods (&rows)[kVariants], const Shape& shape,
                      const Audio* audio, bool two, const u8* choices, const u8* defaults,
                      const u32* increments, bool strike = false)
{
    pool::zeroBytes(at, blockBytes(shape));
    u8* const block = static_cast<u8*>(at);
    Machine* const machine = reinterpret_cast<Machine*>(block);
    Voices& voices = machine->pool.policy;
    voices.audio = audio;
    voices.shared = block + sharedAt(shape);
    voices.increments = increments;
    voices.voices = voicesOf(shape);
    voices.zeroed = shape.zeroed;
    voices.level = shape.level;
    voices.two = two;
    voices.frames = two ? 2 * block_frames : block_frames;
    for (u32 i = 0; i < voices.voices; ++i) {
        const u32 at = arenaAt(shape) + i * strideOf(shape);
        machine->pool.voices[i].storage = block + at;
    }
    voices.shifted = choices != nullptr;
    for (u32 i = 0; choices && i < synth_shift::kEntries; ++i) {
        const u8 count = choices[i];
        voices.row.defaults[i] = defaults[i];
        voices.row.tops[i] = static_cast<u8>(synth_shift::top(count));
        voices.row.buckets[i] = count >= 2 ? 0x7fffffffu / count : 0;
    }
    voices.strike = strike;
    machine->vtable = rows[(audio->release ? 1 : 0) | (two ? 2 : 0) | (shape.level ? 4 : 0)];
    return machine;
}
} // namespace opxy::platform::loaded
