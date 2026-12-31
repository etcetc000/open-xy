// Exercise the actual store, restore and recovery transaction with Four LFOs.
#define OPXY_MULTI_LFO 1
#define OPXY_MULTI_LFO_ROOM
#include <MultiLfoState.cpp>
#include "multi_lfo_patterns.hpp"
void opxy::platform::multi_lfo::readAudioFront(opxy::u32, Settings& out) { out = {}; }
namespace opxy { namespace platform { namespace multi_lfo {
void send(u32, i32) {}
void readStock(u32, Settings& out) { out = {}; }
void loadStock(u32, const Settings&) {}
}}}
namespace ml = opxy::platform::multi_lfo;
#include "checkpoint.cpp"
