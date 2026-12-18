#pragma once
#if defined(__bfin__)
#include <opxy/detail/target/blackfin/device_identity.hpp>
#else
#include <opxy/detail/target/host/device_identity.hpp>
#endif
