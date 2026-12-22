#pragma once
#if defined(__bfin__)
#include <opxy/detail/target/blackfin/Q15.hpp>
#elif defined(__wasm__)
#include <opxy/detail/target/wasm/Q15.hpp>
#else
#include <opxy/detail/target/host/Q15.hpp>
#endif
