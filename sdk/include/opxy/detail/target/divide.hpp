#pragma once
#if defined(__bfin__)
#include <opxy/detail/target/blackfin/divide.hpp>
#elif defined(__wasm__)
#include <opxy/detail/target/wasm/divide.hpp>
#else
#include <opxy/detail/target/host/divide.hpp>
#endif
