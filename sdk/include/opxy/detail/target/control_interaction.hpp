#pragma once
#if defined(__bfin__)
#include <opxy/detail/target/blackfin/control_interaction.hpp>
#else
#include <opxy/detail/target/host/control_interaction.hpp>
#endif
