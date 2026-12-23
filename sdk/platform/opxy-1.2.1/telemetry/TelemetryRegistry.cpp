/// @file

// The audio snapshot registry: the selected synths' and effects' rows, which startup
// builds from their records (MachineTables.cpp); empty until then.
#include "AudioTransportNative.hpp"
namespace opxy { namespace platform { namespace telemetry {
/// @brief Identity that must still match before reusing this record.
/// @param engine Firmware engine assigned by this layout.
/// @return Pointer into the storage used for cross-processor delivery of audio snapshots.
const Owner* owner(u32 engine) { return find_owner(sdk_audio_owners, sdk_audio_owner_count, engine); }
}}}
