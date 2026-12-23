/// @file
/// @brief Share state between a machine and a companion extension in one callback context.
#pragma once
#include <opxy/core/Span.hpp>
#include <opxy/detail/abi/Companion.hpp>

namespace opxy {
/// Each channel has a single writer. All access must be on the same thread.
enum class CompanionChannel : u32 {
    Audio,   ///< Audio processor to a machine track stage.
    Display, ///< Extension UI to a machine display.
    Reply,   ///< Machine display to the extension UI.
};

/// @brief Borrow 16 words on this processor. No synchronization or cross-board transfer occurs.
/// @param channel Select the writer and execution context.
/// @param protocol Use the same nonzero format identifier in both packages.
/// @return Zero-initialized on first use. Empty on invalid input or a protocol conflict.
inline core::Span<u32> companionWords(CompanionChannel channel, u32 protocol)
{
    const auto index = static_cast<u32>(channel);
#if defined(__bfin__)
    auto* words = opxy_companion_words(index, protocol);
#else
    static detail::CompanionSlot slots[3]{};
    auto* words = index < 3 ? detail::bindCompanion(slots[index], protocol) : nullptr;
#endif
    return {words, words ? 16u : 0u};
}
} // namespace opxy
