// For test_tape.py test_host: stock's track copy and paste, counted.
#pragma once
#include <opxy/types.hpp>
#define OPXY_STOCK(address) 0x##address##u
namespace probe {
inline int copied, pasted;
inline void copy(opxy::u32) { ++copied; }
inline opxy::u32 paste(opxy::u32 track) { ++pasted; return 70 + track; }
template<class F> struct Call;
template<> struct Call<void(opxy::u32)> { static constexpr auto at = copy; };
template<> struct Call<opxy::u32(opxy::u32)> { static constexpr auto at = paste; };
}
namespace opxy { namespace platform { template<class F> F* stock(unsigned) { return probe::Call<F>::at; } } }
