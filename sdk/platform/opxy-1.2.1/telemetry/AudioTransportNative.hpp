/// @file

#pragma once
#include <opxy/audio_transport.hpp>
#include "../audio/AudioOwner.hpp"
#include "../runtime/ModNumbers.hpp"
#include "AudioTelemetry.hpp"
#include "../telemetry/Protocol.hpp"
namespace opxy { namespace platform { namespace telemetry {
namespace wire = opxy_transport::telemetry;
/// @brief The engine on a track as the audio processor renders it.
/// @param track Zero-based stock track index.
/// @return The encoded result `word(0x11b01d48u + track * 4)`.
inline u32 audio_track_engine(u32 track) { return word(OPXY_STOCK(11b01d48) + track * 4); }
u32 enter();
void leave(u32 token);
wire::Bank* construct_bank(void* storage, volatile u32* words, u32 count, u32 mode, bool reset, u32 prefix);
/// Coherent copy retained for comparison or restoration.
struct Snapshot {
    u32 count, /**< Number of elements accounted for by this operation. */
        sequence, /**< Wrapping counter used to distinguish successive publications. */
        requested, /**< Last configuration requested by the GUI. */
        applied; /**< Configuration currently in effect on the audio side. */
};
Snapshot capture(u32 engine, u32 track, u32* output, u32 capacity);
void frame_end(u32 engine, u32 track, u32 reset);
void reset_screen(u32 engine);

/// An effect's wire key: its effect number with this bit, never a synth engine's number (both are below it);
///     its wire track is its send, 0 or 1 (tooling/audio_telemetry.py EFFECT_KEY).
const u32 effect_key = 0x8000;
/// An SDK service's wire key: this bit and the service's number, never an engine's or an effect's. A service has
/// one bank, on wire track 0. The tape (tape/TapeHost.cpp) is the first.
const u32 service_key = 0x4000;
const u32 tape_key = service_key | 1; ///< The tape's.
/// In a packet, whose keys have 16 bits, the bit of a loaded mod's number (ModNumbers.hpp) stands here.
const u32 mod_key = 0x2000;
/// @brief A machine's key as packets have it.
/// @param engine Its number, with effect_key for an effect's.
/// @return The 16-bit key.
inline wire::u16 packet_key(u32 engine) {
    return static_cast<wire::u16>((engine & kFirstModNumber ? mod_key : 0) | (engine & 0xffff));
}
/// @brief The key a packet's stands for.
/// @param key As packet_key gives it.
/// @return The machine's number, with effect_key for an effect's.
inline u32 full_key(wire::u16 key) { return key & mod_key ? kFirstModNumber | (key & ~mod_key) : key; }
const u32 effect_first_send = 14, /**< Track index of the first send. */
    effect_sends = 2; /**< Number of effect sends. */
/// @brief Stock's effect object per track on the audio processor; 14 and 15 are the sends.
/// @param track Zero-based stock track index.
/// @return The encoded result `*at<const void* const volatile>(0x11b01d88u + track * 4)`.
inline const void* effect_object(u32 track) { return *at<const void* const volatile>(OPXY_STOCK(11b01d88) + track * 4); }
/// @brief The send whose slot holds this object: 0, 1, or effect_sends for neither (a call stock makes
///     outside the sends, or a benchmark).
/// @param object Borrowed object supplied by the current stock callback.
/// @return Effect send in the representation used by cross-processor delivery of audio snapshots.
inline u32 effect_send(const void* object) {
    return effect_object(effect_first_send) == object ? 0 : effect_object(effect_first_send + 1) == object ? 1 : effect_sends;
}
/// @brief Whether the send's slot holds an object of this method table now.
/// @param send Selected effect bus.
/// @param vtable Profile method slots in firmware order.
/// @return Whether the effect owns check succeeded.
inline bool effect_owns(u32 send, const void* vtable) {
    if (send >= effect_sends) return false;
    const void* object = effect_object(effect_first_send + send);
    return object && *static_cast<const void* const volatile*>(object) == vtable;
}

namespace {
/// One per declaring machine, in its own adapter alone (internal linkage): a synth's eight tracks, or an
///     effect's two sends.
template <u32 Words, u32 Mode, bool Reset, u32 Prefix = 1, u32 Slots = 8> struct NativeBank {
    static_assert(Words > 0 && Words <= 256 && Mode <= 2 && (Mode != 1 || Words == 1) && (Mode != 2 || (Prefix >= 1 && Prefix <= 24 && Words > Prefix)),
                  "Invalid native telemetry contract");
    static_assert(Slots >= 1 && Slots <= 8, "A bank serves at most eight slots");
    /// 32-bit storage in the order expected by the adapter.
    volatile u32 words[Slots][Words];
    /// Bookkeeping retained between invocations.
    alignas(wire::Bank) unsigned char state[Slots][sizeof(wire::Bank)];
    /// The producer has completed its update.
    u32 ready;
    /// @brief Resolve the current record for cross-processor delivery of audio snapshots.
    /// @param slot Slot within the owning table.
    /// @return Borrowed pointer, null if no matching record is available.
    wire::Bank* resolve(u32 slot) {
        if (slot >= Slots) return nullptr;
        const u32 token = enter();
        if (!(ready & (1u << slot))) {
            construct_bank(state[slot], words[slot], Words, Mode, Reset, Prefix);
            ready |= 1u << slot;
        }
        leave(token);
        return reinterpret_cast<wire::Bank*>(state[slot]);
    }
    /// @brief Track: the stock track the words belong to (a send's is 14 or 15).
    /// @param track Zero-based stock track index.
    /// @param bank Live bank used by cross-processor delivery of audio snapshots.
    /// @param amplitude Borrowed amplitude for this call.
    /// @return Computed audio context for this operation.
    static AudioContext context(u32 track, wire::Bank* bank, const i32* amplitude = nullptr) {
        return bank ? AudioContext(track, bank->words, bank->count,
            Reset ? &bank->requested_command : nullptr, Reset ? &bank->applied_command : nullptr, Reset ? &bank->requested_target : nullptr, audio_frame_index(), true, amplitude)
            : AudioContext(8, nullptr, 0);
    }
    /// @brief First address in the range.
    /// @param bank Live bank used by cross-processor delivery of audio snapshots.
    static void begin(wire::Bank* bank) { if (bank) bank->begin_update(); }
    /// @brief Exclusive upper bound of the range.
    /// @param bank Live bank used by cross-processor delivery of audio snapshots.
    static void end(wire::Bank* bank) { if (bank) bank->end_update(); }
    // The slot's words read zero until its owner publishes again: an effect's, when
    // stock places it in a send or resets it. Interrupts stay off across the clear, so
    // no block's update can end it part way, wherever stock calls this from.
    /// @brief The slot's words read zero until its owner publishes again: an effect's, when stock places it
    ///     in a send or resets it.
    /// @param slot Slot within the owning table.
    void clear(u32 slot) {
        wire::Bank* bank = resolve(slot);
        if (!bank) return;
        const u32 token = enter();
        bank->clear();
        leave(token);
    }
};
}
/// @brief Resolve link number for cross-processor delivery of audio snapshots.
/// @param symbol Byte range for symbol.
/// @return Link number in the representation used by cross-processor delivery of audio snapshots.
inline u32 link_number(const char* symbol) {
    Address number = reinterpret_cast<Address>(symbol);
    // A symbol of 0 matches no key: hide the value so the compiler cannot assume a
    // declared object's address is never null and drop the test below.
    __asm__("" : "+r"(number));
    return static_cast<u32>(number);
}
/// @brief The owner of a wire key among owners (AudioOwner.hpp): a synth's engine number, or an effect's
///     number with effect_key.
/// @param owners Read-only owner borrowed for this call.
/// @param count Number of valid elements.
/// @param engine Firmware engine assigned by this layout.
/// @return Borrowed pointer, null if no matching record is available.
inline const Owner* find_owner(const Owner* owners, u32 count, u32 engine) {
    for (u32 i = 0; i < count; ++i) {
        const u32 number = link_number(owners[i].number);
        if (number && (owners[i].effect ? effect_key | number : number) == engine) return &owners[i];
    }
    return nullptr;
}
// The registry's owner of a wire key, or null (TelemetryRegistry.cpp).
const Owner* owner(u32 engine);
// Only a listed synth matching the current audio track owner, or a listed effect its
// send holds, resolves to a role-local bank. No author-provided pointers.
/// @brief Only a listed synth matching the current audio track owner, or a listed effect its send holds,
///     resolves to a role-local bank.
/// @param key The machine's key, as packets have it.
/// @param track Zero-based stock track index.
/// @return Borrowed pointer, null if no matching record is available.
inline wire::Bank* resolve_bank(void*, wire::u16 key, wire::u8 track) {
    const u32 engine = full_key(key);
    const Owner* o = owner(engine);
    if (!o) return nullptr;
    if (engine & service_key) return track == 0 ? o->bank(0) : nullptr;
    if (o->effect) return track < effect_sends ? o->bank(track) : nullptr;
    return track < 8 && audio_track_engine(track) == engine ? o->bank(track) : nullptr;
}
/// @brief Check the configuration condition for cross-processor delivery of audio snapshots.
/// @param engine Firmware engine assigned by this layout.
/// @param words Contiguous words in firmware order.
/// @param mode Encoding or operating mode.
/// @param reset Reset the state before the next activation.
/// @param prefix Number of initial entries handled separately.
/// @return False if `!o` or a subsequent check fails.
inline bool configuration(u32 engine, u32& words, u32& mode, bool& reset, u32& prefix) {
    const Owner* o = owner(engine);
    if (!o) return false;
    words = o->words; mode = o->mode; reset = o->reset; prefix = o->prefix;
    return true;
}

/// @brief The wire track of a screen's track: a synth's own (0..7, while it is the track's engine), or an
///     effect's send (14, 15 -> 0, 1); 8 when the screen has none.
/// @param owner Identity used to validate continued ownership.
/// @param track Zero-based stock track index.
/// @return Wire track in the representation used by cross-processor delivery of audio snapshots.
inline u32 wire_track(u32 owner, u32 track) {
    if (owner & service_key) return track == 0 ? 0 : 8;
    if (owner & effect_key) return track - effect_first_send < effect_sends ? track - effect_first_send : 8;
    return track < 8 && track_engine(track) == owner ? track : 8;
}
/// @brief Whether the audio processor still renders the selection: the track's engine, or the effect its
///     send holds.
/// @param owner Identity used to validate continued ownership.
/// @param track Zero-based stock track index.
/// @return Whether the audio owner check succeeded.
inline bool audio_owner(u32 owner, u32 track) {
    if (owner & (effect_key | service_key)) return resolve_bank(nullptr, packet_key(owner), static_cast<wire::u8>(track)) != nullptr;
    return track < 8 && audio_track_engine(track) == owner;
}
}}}
