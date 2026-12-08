#pragma once
#include "types.hpp"

namespace opxy { namespace cache {
// SDK-owned platform boundary. Engine source always calls the same operation.
//
// The device's data cache line: 32 bytes, eight words.
const u32 line_bytes = 32;

// Starts filling the data cache line holding `address` and returns without
// waiting for it, so that a read of that line later in the block finds it in
// the cache instead of stalling. A line already in the cache, or a request made
// while another fill is under way, is left alone. It changes no value: output is
// the same with or without it. Use it only for memory the machine may read (its
// state, its buffers); it is not a read. Host builds and browser previews have
// nothing to fill and do nothing. Whether it saves cycles depends on the access
// pattern and is shown only by a device measurement: the simulator and host
// estimates have no cache model, so there it costs a few instructions and saves none.
inline void prefetch(const void* address) {
#if defined(__bfin__)
    __asm__ __volatile__("PREFETCH[%0];" : : "a"(address));
#else
    (void)address;
#endif
}
}} // namespace opxy::cache
