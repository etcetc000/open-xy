#pragma once
#if defined(__bfin__)
#include <opxy/detail/target/blackfin/Divide.hpp>
#elif defined(__wasm__)
#include <opxy/detail/target/wasm/Divide.hpp>
#else
#include <opxy/detail/target/host/Divide.hpp>
#endif
