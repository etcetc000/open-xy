/// @file
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace studio {
/// Stock engine discriminator used by the library.
const u32 engine_sampler = static_cast<u32>(hardware::StockEngine::Sampler);
/// Stock engine discriminator used by the library.
const u32 engine_drum = static_cast<u32>(hardware::StockEngine::DrumSampler);
/// Stock engine discriminator used by the library.
const u32 engine_multisampler = static_cast<u32>(hardware::StockEngine::Multisampler);
} // namespace studio
} // namespace opxy
