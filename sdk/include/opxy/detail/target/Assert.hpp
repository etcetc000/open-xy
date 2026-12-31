/// @file
/// @brief Check host and preview preconditions without adding device branches.
#pragma once

// No audio-path check on Blackfin. Host and preview trap even with NDEBUG.
#if defined(__bfin__)
/// @brief Omit the condition entirely on the audio target.
#define OPXY_ASSERT(condition) ((void)0)
#else
/// @brief Stop on a violated precondition.
/// @param condition Required invariant, free of side effects.
#define OPXY_ASSERT(condition) ((condition) ? (void)0 : __builtin_trap())
#endif
