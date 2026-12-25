/// @file
/// @brief What stock holds for a slot that isn't running: silent voices, and an effect that passes
/// the send on.
#pragma once

#include "../player/Players.hpp"
#include "../runtime/Barrier.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// The object in a send whose effect is not activated (abi-1.2.1.md, send effects), in stock's
// 480-byte slot: it leaves the send bus as it is and the dry level full, as stock does for a send
// without one. Stock builds a send's object once, so when the effect is activated this one's own
// process call builds the effect's in its place, between two blocks, as stock would have.

// BEGIN waiting effect
/// The object a send holds while its effect is not activated (audio role), built in stock's
/// 480-byte slot.
struct WaitingEffect {
    /// Its method table, waiting_vtable, where stock expects an effect's.
    const void* const* vtable;
    /// @var k
    /// The effect's slot.
    /// @var send
    /// What stock's init call gave, handed on to the effect's own init.
    u32 k, send;
};
/// Methods 0 and 1: return the object and do nothing.
/// @param self The waiting effect.
/// @return `self`.
void* waitingSelf(void* self)
{
    return self;
}
/// Methods 2, 3 and 6: do nothing.
/// @return 0.
int waitingNothing()
{
    return 0;
}
/// Method 5, stock's init: keep the send for the effect that takes over.
/// @param self The waiting effect.
/// @param send The value stock gives, passed on unchanged.
void waitingInit(void* self, u32 send)
{
    static_cast<WaitingEffect*>(self)->send = send;
}
/// Method 7, the dry level: full, as for a send without an effect.
/// @return The most positive Q31 value.
opxy::i32 waitingDry(void*, const opxy::i32*)
{
    return 0x7fffffff;
}
/// Method 4, a block: leave the bus as it is or, once the effect runs, build its object in this
/// one's place, then init it and process this block with it.
/// @param self The waiting effect.
/// @param left The bus's left samples.
/// @param right The bus's right samples.
/// @param parameters The effect's parameters, handed to its own process call.
void waitingProcess(void* self, opxy::i32* left, opxy::i32* right, const opxy::i32* parameters)
{
    const WaitingEffect was = *static_cast<WaitingEffect*>(self);
    if (was.k >= slot_count || !slots[was.k].running) {
        return;
    }
    void* const own = slots[was.k].ownFactory(reinterpret_cast<Address>(self), 0);
    const void* const* const vtable = *static_cast<const void* const* const*>(own);
    function<void (*)(void*, u32)>(vtable[5])(own, was.send);
    function<void (*)(void*, opxy::i32*, opxy::i32*, const opxy::i32*)>(vtable[4])(own, left, right,
                                                                                   parameters);
}
/// The waiting effect's method table, in the order of stock's effects.
const void* const waiting_vtable[8] = {
    reinterpret_cast<const void*>(&waitingSelf),    reinterpret_cast<const void*>(&waitingSelf),
    reinterpret_cast<const void*>(&waitingNothing), reinterpret_cast<const void*>(&waitingNothing),
    reinterpret_cast<const void*>(&waitingProcess), reinterpret_cast<const void*>(&waitingInit),
    reinterpret_cast<const void*>(&waitingNothing), reinterpret_cast<const void*>(&waitingDry)};
/// Build a waiting effect.
/// @param k The effect's slot.
/// @param storage The address of stock's storage for the send, or 0.
/// @return The object, or null without storage.
void* waitingEffect(u32 k, Address storage)
{
    if (!storage) {
        return nullptr;
    }
    WaitingEffect* const o = reinterpret_cast<WaitingEffect*>(storage);
    o->k = k;
    o->send = 0;
    o->vtable = waiting_vtable;
    return o;
}

// END waiting effect

// A slot's factory (audio role). An activated slot gives the part's own voice objects, as a
// built-in synth's factory does: nothing is ever released, so stock never holds an object
// whose memory goes away. A slot that is not active (refused, turned off, or not agreed yet)
// gives the silent object for the voice index: render writes zeros, every other method does
// nothing. Stock keeps one object per voice index (0-255) and asks the factory again before
// each note there (abi-1.2.1.md, synth voices), so one silent object per index, of the
// silent object's size (stock may own its other words).

// BEGIN silent voices
/// The object a voice gets for a slot that isn't active (audio role): it renders silence.
struct Silent {
    /// silent_vtable or silent_kit_vtable.
    const void* const* vtable;
    /// Not used by the loader; stock may write these words.
    u32 unused[2];
};
/// One silent object for each of stock's voice indexes, 0-255.
Silent silent[256];
/// Every method but the render: does nothing.
/// @return 0.
int silentMethod(void*, u32, u32)
{
    return 0;
}
/// The render: a block of silence.
/// @param output Receives block_frames zeros.
/// @return 0.
int silentRender(void*, opxy::i32* output, const opxy::i32*)
{
    for (u32 n = 0; n < opxy::block_frames; ++n) {
        output[n] = 0;
    }
    return 0;
}
/// A silent synth or sample engine voice's methods: method 2 renders.
const void* const silent_vtable[11] = {
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentRender), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    opxy::platform::kVoiceDefaultMethod.pointer()};
/// A kit's: the drum renderer renders with method 3, (self, output, region, parameters), once the
/// kit's row is in, also for a voice made before it was.
const void* const silent_kit_vtable[11] = {
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentRender), reinterpret_cast<const void*>(&silentRender),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    opxy::platform::kVoiceDefaultMethod.pointer()};
/// Whether a slot's mod is a drum kit.
/// @param s The slot.
/// @return True for a kit.
bool isKit(const Slot& s);
/// The object stock gets for a slot (audio role): the machine's own when active, else a waiting
/// effect or a silent voice.
/// @param k The slot.
/// @param index The voice index or, for an effect, the address of the send's storage.
/// @param track The note's track, which only a whole machine's factory gets.
/// @return The object.
void* factoryOf(u32 k, u32 index, u32 track)
{
    if (loaded::Machine* const m = k < slot_count ? slots[k].active : nullptr) {
        return loaded::factory(*m, index);
    }
    if (k < slot_count && slots[k].running) {
        return slots[k].ownFactory(index, track);
    }
    if (k < slot_count && slots[k].effect) {
        return waitingEffect(k, index);
    }
    Silent& o = silent[index & 255];
    o.vtable = k < slot_count && isKit(slots[k]) ? silent_kit_vtable : silent_vtable;
    return &o;
}

// END silent voices
/// A slot's factory as stock calls it, with the slot in its type.
/// @tparam K The slot.
/// @param index As factoryOf.
/// @param track As factoryOf.
/// @return As factoryOf.
template <u32 K> void* slotFactory(u32 index, u32 track)
{
    return factoryOf(K, index, track);
}
/// Each slot's factory, for its engine or effect record.
const Factory kFactories[] = OPXY_LOAD_EACH(slotFactory);
static_assert(sizeof kFactories / sizeof kFactories[0] == kSlots, "One factory per slot");
} // namespace
