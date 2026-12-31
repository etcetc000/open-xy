/// @file
/// @brief Isolated copies of built-in player state. Included only in the controller unit.
#pragma once
#include "PlayerPlayback.hpp"

namespace opxy::platform::player_edit {
/// @brief Use the registered SDK type. Never select a player by its position in a menu.
/// @param type Stock or registered player number.
/// @return Registration or null for an absent or unrecognized type.
static const Player* lookup(u32 type)
{
    if (type < sequence::api::kFirstLinked || type > sequence::api::kLastLinked) {
        return nullptr;
    }
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const auto* p = sdk_players[i].player();
        if (p && p->type() == type) {
            return p;
        }
    }
    return nullptr;
}

/// @brief Check stock registration identity against the built-in policy table.
/// @param type Stock or registered player number.
/// @return True for a supported built-in registration.
inline bool known(u32 type)
{
    return sequence::policy(lookup(type)) != nullptr;
}

/// @brief An extra state bank exists per instrument only. Never alias the save bank on aux.
/// @param track Zero-based destination track.
/// @param type Stock or registered player number.
/// @return True if the destination has any required state bank.
inline bool supportsTrack(u32 track, u32 type)
{
    const auto* p = lookup(type);
    const auto* capabilities = sequence::policy(p);
    return capabilities && track < 16 && (track < kTracks || !capabilities->instrumentOnly);
}

/// @brief Require an exact registration match before accessing a live SDK object.
/// @param p Registered player descriptor.
/// @param track Zero-based destination track.
/// @return Matching live object or null.
static u8* instance(const Player* p, u32 track)
{
    if (!p || track >= 16) {
        return nullptr;
    }
    auto* obj = reinterpret_cast<u8*>(word(OPXY_STOCK(84efc768) + static_cast<Address>(track) * 4));
    return obj && *reinterpret_cast<const void* const* const*>(obj) == p->vtable ? obj : nullptr;
}

/// @brief Collect separately stored Shift controls when required.
/// @param track Zero-based destination track.
/// @param type Stock or registered player number.
/// @param dest Output for up to eight control words.
/// @return True if all required controls are available.
inline bool readShift(u32 track, u32 type, i32* dest)
{
    const auto* p = lookup(type);
    const auto* capabilities = sequence::policy(p);
    if (!capabilities) {
        return false;
    }
    if (!p->shift || capabilities->patternShift) {
        return true;
    }
    auto* obj = instance(p, track);
    if (!obj || p->shift->count > 8) {
        return false;
    }
    const auto* input = reinterpret_cast<const volatile PlayerInput*>(obj + 0x1000);
    for (u32 i = 0; i < p->shift->count; ++i) {
        dest[i] = input->shift_value[i];
    }
    return true;
}

/// @brief Update Shift controls only on the selected instance.
/// @param track Zero-based destination track.
/// @param type Stock or registered player number.
/// @param src Saved control values in encoder order.
/// @return True when all required control words were published.
inline bool writeShift(u32 track, u32 type, const i32* src)
{
    const auto* p = lookup(type);
    const auto* capabilities = sequence::policy(p);
    if (!capabilities) {
        return false;
    }
    if (!p->shift || capabilities->patternShift) {
        return true;
    }
    auto* obj = instance(p, track);
    if (!obj || p->shift->count > 8) {
        return false;
    }
    auto* input = reinterpret_cast<volatile PlayerInput*>(obj + 0x1000);
    for (u32 i = 0; i < p->shift->count && i < 8; ++i) {
        input->shift_value[i] = src[i];
    }
    return true;
}

/// @brief One scratch player for a render. Its scheduled notes never reach a live slot.
alignas(8) static u8 shadow[0x1080 + sizeof(PlayerLife)];
static_assert(kPlayerLifeOffset == 0x1080 && player::state_bytes == 2048);

/// Synchronous sink for the current private plan.
static Receive receive;
/// Context borrowed for the lifetime of the dry render.
static void* listener;
/// Deliver the first loop callback at the next onset.
static bool loopPending;
/// Pass the start flag to the initial loop callback.
static bool transportStart;
/// Registration of the player under simulation.
static const Player* owner;
/// Root awaiting a release decision from the player.
static u32 releasing;
/// @brief Locate the scratch release marker.
/// @return Private inert chord record.
static PlayerChord& marker()
{
    return *reinterpret_cast<PlayerChord*>(shadow + 0x10c);
}
/// @brief Read the private record count.
/// @return Reference to the private record count.
static u32& queued()
{
    return *reinterpret_cast<u32*>(shadow + 0x34c);
}

/// @brief A stock release clears the inert marker. Player-consumed releases leave it alone.
static void observeRelease()
{
    if (queued() && !marker().count) {
        queued() = 0;
        receive(listener, releasing, nullptr, false, false);
    }
}

/// @brief The private copy sends plans to our renderer. Live objects retain the SDK path.
/// @param object Player object borrowed from the plan callback.
/// @param key Root owning the plan.
/// @param plan Synchronous plan supplied by the player.
/// @param update True for an update of an existing root.
/// @param add True when appending tones.
/// @return False for live objects, true for the current private copy.
inline bool capturePlan(void* object, u32 key, const player::Plan& plan, bool update, bool add)
{
    if (object != shadow) {
        return false;
    }
    observeRelease();
    receive(listener, key, &plan, update, add);
    return true;
}

/// @brief Validate and reset an isolated copy before any simulation.
/// @param track Zero-based destination track.
/// @param type Stock or registered player number.
/// @param context Borrowed sink context valid until the pass ends.
/// @param callback Dry plan receiver.
/// @return Ok when the isolated player is ready, otherwise the refusal.
inline Status bind(u32 track, u32 type, void* context, Receive callback)
{
    owner = lookup(type);
    auto* live = instance(owner, track);
    const auto* capabilities = sequence::policy(owner);
    if (!capabilities || !capabilities->renderable) {
        return Status::Unsupported;
    }
    if (!live) {
        return Status::Unsupported;
    }
    const auto* life = player_life(live);
    const u32 serial = life->writing;
    if (owner->saved && (serial & 1)) {
        return Status::Interrupted;
    }
    __builtin_memset(shadow, 0, 0x800);
    *reinterpret_cast<const void* const**>(shadow) = owner->vtable;
    // Volatile reads keep the SDK writer counter around the complete snapshot.
    const volatile u32* from = reinterpret_cast<const volatile u32*>(live);
    auto* to = reinterpret_cast<u32*>(shadow);
    for (u32 i = 0x800 / 4; i < sizeof(shadow) / 4; ++i) {
        to[i] = from[i];
    }
    // Check the copy even for a player that has no SDK writer serial.
    for (u32 i = 0x800 / 4; i < sizeof(shadow) / 4; ++i) {
        if (from[i] != to[i]) {
            return Status::Interrupted;
        }
    }
    if (instance(owner, track) != live || (owner->saved && serial != life->writing)) {
        return Status::Interrupted;
    }
    // Invoke the SDK reset on the copy only. Its Maestro records are empty.
    // During reset use a non-slot track so player_keep_state cannot publish
    // this scratch object into the SDK's 16 live/kept slots. Restore the
    // destination before reading any controls or starting the pattern.
    auto& slot = *reinterpret_cast<u32*>(shadow + 4);
    slot = 16;
    using Reset = void (*)(void*);
    reinterpret_cast<Reset>(reinterpret_cast<Address>(owner->vtable[7]))(shadow);
    slot = track;
    listener = context;
    receive = callback;
    // The SDK announces a pass only on the first sequenced onset of an instrument.
    loopPending = track < kTracks && owner->loop;
    transportStart = loopPending && !playing();
    return Status::Ok;
}

/// @brief Dispatch a root on the copy after its optional loop callback.
/// @param pitch MIDI key number.
/// @param velocity MIDI note-on velocity.
/// @return True if the private player consumed the note.
inline bool customPress(u32 pitch, u32 velocity)
{
    if (loopPending) {
        loopPending = false;
        owner->loop(shadow, transportStart);
    }
    using Press = u32 (*)(void*, u32, u32, u32, u32);
    return reinterpret_cast<Press>(reinterpret_cast<Address>(owner->vtable[5]))(shadow, pitch, 0, 0,
                                                                                velocity) != 0;
}

/// @brief Release an input on the copy with only a silent marker scheduled.
/// @param pitch MIDI key number.
inline void customRelease(u32 pitch)
{
    // The SDK release wrapper can consume a modifier. Its fallback only dispatches
    // note-offs for delays <= 0. This single parked marker can never sound or stop a note.
    releasing = pitch;
    marker().root = pitch;
    marker().count = 1;
    marker().tones[0].delay = 0x7fffffff;
    queued() = 1;
    using Release = void (*)(void*, u32);
    reinterpret_cast<Release>(reinterpret_cast<Address>(owner->vtable[6]))(shadow, pitch);
    observeRelease();
    queued() = 0;
}

/// @brief Advance the private transport by one player clock.
/// @param busy Whether any root has scheduled voices.
/// @return False if the player queued a live chord on the scratch object.
inline bool customStep(bool busy)
{
    using Active = u32 (*)(void*);
    using Step = void (*)(void*);
    if (queued()) {
        return false;
    }
    if (busy || reinterpret_cast<Active>(reinterpret_cast<Address>(owner->vtable[11]))(shadow)) {
        // The stock step sees zero records. All actual tones are in the dry queue.
        reinterpret_cast<Step>(reinterpret_cast<Address>(owner->vtable[13]))(shadow);
    }
    return !queued();
}
} // namespace opxy::platform::player_edit
