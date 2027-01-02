#include <cstdlib>
#include "DrumMachines.hpp"

namespace {
int state = 1;
int ready() { return state; }
void defaults(opxy::u32, opxy::u8*, opxy::u8*) {}
const char* label(opxy::u32, opxy::u32) { return ""; }
const char* name(opxy::u32) { return ""; }
opxy::u32 count(opxy::u32) { return 8; }
void require(bool ok) { if (!ok) std::abort(); }
}

extern "C" {
static const opxy::platform::DrumMachine sdk_drum_machines_rows[] = {
    {reinterpret_cast<const char*>(34), ready, 12, defaults, label, name, count},
    {reinterpret_cast<const char*>(35), ready, 0, defaults, label, name, count},
    {reinterpret_cast<const char*>(36), ready, 65, defaults, label, name, count}
};
const opxy::platform::DrumMachine* sdk_drum_machines = sdk_drum_machines_rows;
opxy::u32 sdk_drum_machine_count = 3;
opxy::u8 sdk_drum_possible[256] = {};
opxy::u8* sdk_mod_marks = nullptr;
opxy::u32 sdk_mod_mark_count = 0;
}

int main() {
    require(sdk_drum_machine(34) == sdk_drum_machines);
    require(sdk_drum_alias(34) == 4);
    require(sdk_drum_alias(4) == 4 && !sdk_drum_machine(4));
    require(sdk_drum_alias(35) == 35 && sdk_drum_alias(36) == 36);
    require(sdk_drum_alias(99) == 99);
    state = 0;
    require(!sdk_drum_machine(34) && sdk_drum_alias(34) == 34);
    state = -2;  // Conflicting registration is never considered owned.
    require(!sdk_drum_machine(34) && sdk_drum_alias(34) == 34);
    state = 2;
    require(!sdk_drum_machine(34));
    // A loadable kit is a kit by its number alone, with no row or one that isn't ready: its pads are read as
    // Drumline's, and a padMix kit's lock words get their base at project load. It has no callbacks to give.
    using namespace opxy::platform;
    drum_mark_engine(34, kDrumRow);
    require(sdk_drum_alias(34) == 34);
    drum_mark_engine(34, kDrumKnown);
    drum_mark_engine(200, kDrumKnown | kDrumPadMix);
    require(sdk_drum_alias(34) == 4 && sdk_drum_alias(200) == 4 && sdk_drum_kit_engine(200) && !sdk_drum_machine(200));
    require(sdk_drum_alias(200 + 256) == 200 + 256 && sdk_drum_alias(0xffffffffu) == 0xffffffffu && !sdk_drum_kit_engine(4));
    require(sdk_drum_load_engine(200, 0) == 4 && sdk_drum_load_engine(99, 0) == 99);
    // A mod's number is its slot's alone, however many there are.
    static opxy::u8 marks[400];
    sdk_mod_marks = marks, sdk_mod_mark_count = 400;
    drum_mark_engine(kFirstModNumber + 300, kDrumKnown);
    require(sdk_drum_alias(kFirstModNumber + 300) == 4 && sdk_drum_alias(kFirstModNumber + 44) == kFirstModNumber + 44);
    require(sdk_drum_alias(kFirstModNumber + 400) == kFirstModNumber + 400 && sdk_drum_alias(300) == 300);
    return 0;
}
