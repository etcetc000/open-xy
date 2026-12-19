/// @file
#pragma once
#ifndef OPXY_ALWAYS_INLINE
#define OPXY_ALWAYS_INLINE __attribute__((always_inline)) inline
#endif
/// Mark non-overlapping buffers in audio callbacks.
#define OPXY_RESTRICT __restrict
