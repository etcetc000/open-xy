/// @file

// FX chain: a second effect on each send, after or beside the one stock runs there. Audio thread,
// once per send per block. It is the same object the SDK builds for stock's slot, kept in storage
// of its own.
#include "FxChainAudio.hpp"

#include "FxChainLink.hpp"
#include "FxChainUse.hpp"

using opxy::i32;
using opxy::u32;
namespace fx_chain = opxy::platform::fx_chain;

// FxChainStock.cpp.
extern "C" u32 sdkFxChainSend(const void* object) __asm__("sdk_fx_chain_send");
extern "C" bool sdkFxChainStale(u32 send) __asm__("sdk_fx_chain_stale");
/// An effect's factory from stock's table, or null for a number this build has no effect for.
extern "C" void* (*sdkFxChainFactory(u32 effect))(void*)__asm__("sdk_fx_chain_factory");
extern "C" u32 sdkFxChainStart(u32 send, void* object) __asm__("sdk_fx_chain_start");
extern "C" volatile i32* sdkFxChainHeard(u32 send) __asm__("sdk_fx_chain_heard");
extern "C" u32 sdkFxChainHold(u32 send) __asm__("sdk_fx_chain_hold");
extern "C" bool sdkFxChainTake(u32 id, i32 value) __asm__("sdk_fx_chain_take");
extern "C" void sdkFxChainProcess(void* object, i32* left, i32* right,
                                  const i32* parameters) __asm__("sdk_fx_chain_process");

namespace {
/// An effect's process method.
using Process = void (*)(void* object, i32* left, i32* right, const i32* parameters);
/// An effect's dry level, from its settings.
using Dry = i32 (*)(void* object, const i32* parameters);
/// @brief An effect object's method table (fx_object.cpp.in): +0x10 process, +0x1c dry level.
/// @param object The effect object.
/// @param index Entry of the table.
/// @return The method.
template <class Method> Method method(void* object, u32 index)
{
    return (*static_cast<const Method* const*>(object))[index];
}

/// Finishes earlier stores before later ones, as the SDK's platform barrier does.
struct Barrier {
    /// @brief Completes them.
    void operator()() const
    {
        __atomic_signal_fence(__ATOMIC_SEQ_CST);
#ifdef __bfin__
        __builtin_bfin_ssync();
#endif
        __atomic_signal_fence(__ATOMIC_SEQ_CST);
    }
};
/// What the controller sends.
fx_chain::Mailbox<Barrier> mailbox;

/// Stock's effect slot size, which the SDK holds every effect to.
const u32 kObjectBytes = 480;
/// One send's second slot.
struct Second {
    fx_chain::Slot now;  ///< What runs.
    fx_chain::Slot next; ///< What the controller last asked for.
    void* object;        ///< Null while the slot is empty.
    u32 hold;            ///< Its own tail, in blocks.
    u32 level;           ///< Its fade, 0 to fade_blocks.
    u32 blend;           ///< 0 in series, fade_blocks in parallel, and between them while it moves.
    bool ready;          ///< Set once now and next hold a slot.
    bool waits;          ///< Empty only until the loader has the effect of now.
    alignas(8) unsigned char storage[kObjectBytes]; ///< The effect object.
};
/// FX I's and FX II's.
Second seconds[2];

/// @brief Puts next in the slot as stock builds a first effect: cleared storage, factory, init.
/// @param send 0 for FX I, 1 for FX II.
/// @param second The send's second slot.
void build(u32 send, Second& second)
{
    second.now = second.next;
    second.blend = second.now.parallel ? fx_chain::fade_blocks : 0;
    second.object = nullptr;
    second.hold = 0;
    second.waits = sdkLoadEffectWaits(second.now.effect);
    void* (*const factory)(void*) = sdkFxChainFactory(second.now.effect);
    if (!factory || second.waits) { // the loader's stand-in is made for the first position
        return;
    }
    u32* const words = reinterpret_cast<u32*>(second.storage);
    for (u32 i = 0; i < kObjectBytes / 4; ++i) {
        words[i] = 0;
    }
    second.object = factory(second.storage);
    second.hold = sdkFxChainStart(send, second.object);
}
/// @brief Whether the slot is to become another effect, or to start afresh, or has an effect that
/// the loader has brought since.
/// @param second The send's second slot.
/// @return True until the new effect is built.
bool changing(const Second& second)
{
    return second.now.effect != second.next.effect || second.now.epoch != second.next.epoch ||
           (second.waits && !sdkLoadEffectWaits(second.now.effect));
}
/// @brief Takes the controller's last request.
/// @param send 0 for FX I, 1 for FX II.
/// @param second The send's second slot.
void refresh(u32 send, Second& second)
{
    if (!second.ready) {
        second.now = second.next = fx_chain::initialSlot();
        second.ready = true;
    }
    if (mailbox.read(send, second.next) && !changing(second)) {
        second.now = second.next;
    }
}
} // namespace

/// @brief The audio processor's receiver: whether a global parameter message was the link's.
/// @param id Stock's message ID.
/// @param value The message's value.
/// @return True for a message of the link, which stock must not see.
bool sdkFxChainTake(u32 id, i32 value)
{
    return mailbox.receive(id, value);
}

u32 sdkFxChainUses(u32 effect)
{
    u32 use = fx_chain::Unused;
    for (const Second& second : seconds) {
        if (second.object && second.now.effect == effect) {
            return fx_chain::Built;
        }
        if (second.ready && second.next.effect == effect) {
            use = fx_chain::Requested;
        }
    }
    return use;
}

/// @brief Before each send's block, in a build whose sends idle (SendFx.cpp): takes the
/// controller's last request.
/// @param send 0 for FX I, 1 for FX II.
/// @return How long the second effect's tail lasts, 0 without one: a change is due in a block, so
/// the send must not idle until then.
u32 sdkFxChainHold(u32 send)
{
    Second& second = seconds[send];
    refresh(send, second);
    return changing(second) ? fx_chain::endless : second.hold;
}

/// @brief Stands in for stock's call of a send effect's process: makes it, then runs the send's
/// second effect. In series that one runs over the first one's output. Effects return wet audio
/// only, so the first one's output is added back at the second's Dry. In parallel it runs over the
/// bus as the first one received it, and both outputs are added.
/// @param object The object stock runs: a first effect, or any other.
/// @param left The bus, left, one block, changed in place.
/// @param right The bus, right.
/// @param parameters The first effect's settings.
void sdkFxChainProcess(void* object, i32* left, i32* right, const i32* parameters)
{
    const u32 send = sdkFxChainSend(object);
    if (send >= 2) {
        method<Process>(object, 4)(object, left, right, parameters);
        return;
    }
    Second& second = seconds[send];
#ifndef OPXY_FX_CHAIN_IDLE
    refresh(send, second); // no send idles, so nothing asked for its hold
#endif
    static i32 busLeft[opxy::block_frames];
    static i32 busRight[opxy::block_frames];
    if (second.blend || second.now.parallel || second.next.parallel) {
        fx_chain::copy(left, busLeft);
        fx_chain::copy(right, busRight);
    }
    method<Process>(object, 4)(object, left, right, parameters);
    if (!second.ready) {
        return;
    }
    if (sdkFxChainStale(send)) { // stock faded the output out for its reset
        build(send, second);
        second.level = fx_chain::fade_blocks;
    } else if (changing(second) && (!second.object || !second.level)) {
        build(send, second);
        second.level = 0;
    }
    if (!second.object) {
        return;
    }
    const u32 from = second.level;
    if (changing(second)) {
        --second.level;
    } else if (from < fx_chain::fade_blocks) {
        ++second.level;
    }
    const u32 blend = second.blend;
    if (second.now.parallel && blend < fx_chain::fade_blocks) {
        ++second.blend;
    } else if (!second.now.parallel && blend) {
        --second.blend;
    }

    const i32* const own = second.now.values;
    static i32 inLeft[opxy::block_frames];
    static i32 inRight[opxy::block_frames];
    fx_chain::copy(left, inLeft);
    fx_chain::copy(right, inRight);
    if (blend != second.blend) {
        fx_chain::fade(left, busLeft, blend, second.blend);
        fx_chain::fade(right, busRight, blend, second.blend);
    }
    if (blend || second.blend) {
        fx_chain::copy(busLeft, left);
        fx_chain::copy(busRight, right);
    }
    const i32 dry = method<Dry>(second.object, 7)(second.object, own);
    // An effect reads its shift row from the send track's word 36, which is the first effect's:
    // this one's own word stands in for the call. A new choice for the first effect that arrives
    // meanwhile is kept.
    volatile i32* const words = sdkFxChainHeard(send);
    const i32 firstRow = words[fx_chain::kFirstRow];
    const i32 ownRow = words[fx_chain::kSecondRow];
    words[fx_chain::kFirstRow] = ownRow;
    method<Process>(second.object, 4)(second.object, left, right, own);
    if (words[fx_chain::kFirstRow] == ownRow) {
        words[fx_chain::kFirstRow] = firstRow;
    }
    const i32 before = fx_chain::firstLevel(dry, blend);
    const i32 after = fx_chain::firstLevel(dry, second.blend);
    if (blend == second.blend) {
        fx_chain::mix(inLeft, left, after);
        fx_chain::mix(inRight, right, after);
    } else {
        fx_chain::mixRamp(inLeft, left, before, after);
        fx_chain::mixRamp(inRight, right, before, after);
    }
    if (from == second.level) {
        return;
    }
    fx_chain::fade(inLeft, left, from, second.level);
    fx_chain::fade(inRight, right, from, second.level);
}
