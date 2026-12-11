#pragma once
#include <opxy/audio_transport.hpp>
namespace probefxpage {
struct DisplayState { opxy::u32 serial; };
using Frame = opxy::draw::ExtendedFrame<1, 2, 1, 0, 0, true>;
}
