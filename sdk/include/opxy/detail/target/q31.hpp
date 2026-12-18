#pragma once
#if defined(__bfin__)
#include <opxy/detail/target/blackfin/q31.hpp>
#elif defined(__wasm__)
#include <opxy/detail/target/wasm/q31.hpp>
#else
#include <opxy/detail/target/host/q31.hpp>
#endif
