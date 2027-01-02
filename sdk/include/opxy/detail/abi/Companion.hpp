/// @file
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy::detail {
/// One board-local mailbox for a single producer and its synchronous readers.
struct CompanionSlot {
    /// Nonzero protocol identifier of the first client.
    u32 owner;
    /// Latest payload in the format agreed by the two packages.
    u32 words[16];
};

/// @brief Bind one channel for the lifetime of this image.
/// @param slot Zero-initialized storage owned by the SDK.
/// @param protocol Nonzero identifier shared by both clients.
/// @return The payload or null for a missing or conflicting identifier.
inline u32* bindCompanion(CompanionSlot& slot, u32 protocol)
{
    if (!protocol || (slot.owner && slot.owner != protocol)) {
        return nullptr;
    }
    slot.owner = protocol;
    return slot.words;
}
} // namespace opxy::detail

#if defined(__bfin__)
/// @param channel Zero-based channel number.
/// @param protocol Nonzero identifier shared by both clients.
/// @return Board-local storage or null when unavailable.
extern "C" opxy::u32* opxy_companion_words(opxy::u32 channel, opxy::u32 protocol);
#endif

namespace opxy::detail {
/// @param index Zero-based channel number.
/// @param protocol Nonzero identifier shared by both clients.
/// @return The processor-local payload, or null on conflict.
inline u32* companionStorage(u32 index, u32 protocol)
{
#if defined(__bfin__)
    return opxy_companion_words(index, protocol);
#else
    static CompanionSlot slots[3]{};
    return index < 3 ? bindCompanion(slots[index], protocol) : nullptr;
#endif
}
} // namespace opxy::detail
