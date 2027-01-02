/// @file

// The audio snapshot registry: the selected synths' and effects' rows, which startup
// builds from their records (MachineTables.cpp); empty until then.
#include "AudioTransportNative.hpp"
/// @brief The tape service's row (tape/TapeHost.cpp).
/// @return The row, or null without a tape (kit_absent).
extern "C" const opxy::platform::telemetry::Owner* sdk_tape_owner() __asm__("sdk_tape_owner");
namespace opxy { namespace platform { namespace telemetry {
/// @brief Identity that must still match before reusing this record.
/// @param engine Firmware engine assigned by this layout.
/// @return Pointer into the storage used for cross-processor delivery of audio snapshots.
const Owner* owner(u32 engine) {
    if (engine == tape_key) return sdk_tape_owner();
    return find_owner(sdk_audio_owners, sdk_audio_owner_count, engine);
}
}}}
