#pragma once
#if defined(__bfin__)
#include <opxy/detail/target/blackfin/Q31.hpp>
#elif defined(__wasm__)
#include <opxy/detail/target/wasm/Q31.hpp>
#else
#include <opxy/detail/target/host/Q31.hpp>
#endif
