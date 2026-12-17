#pragma once
#if defined(__bfin__)
#include <opxy/detail/target/blackfin/q15.hpp>
#elif defined(__wasm__)
#include <opxy/detail/target/wasm/q15.hpp>
#else
#include <opxy/detail/target/host/q15.hpp>
#endif
