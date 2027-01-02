// Doubles of Four LFOs' switch and turns for a fixture without the state's own unit.
#include <MultiLfo.hpp>
namespace opxy { namespace platform { namespace multi_lfo {
bool testOn = true, testTaken;
u32 testTurns;
bool enabled() { return testOn; }
bool takeTurn() {
    if (testTaken) return false;
    ++testTurns;
    return testTaken = true;
}
void endTurn() { testTaken = false; }
void sleepTick() {}
} } }
