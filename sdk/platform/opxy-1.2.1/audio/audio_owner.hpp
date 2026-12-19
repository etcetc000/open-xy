/// @file

// A synth's or an effect's row in the audio snapshot registry (audio_transport_native.hpp
// owner): its record names it (machine_record.hpp, tooling/audio_telemetry.py owner_row),
// and startup builds the registry from the selected machines' records (machine_tables.cpp).
#pragma once
#include <opxy/types.hpp>

namespace opxy_transport { namespace telemetry { struct Bank; } }
namespace opxy { namespace platform { namespace telemetry {
/// Its number is a link-time symbol's value (its engine or effect number); its bank accessor is the machine
///     adapter's, and the rest is its declared shape.
struct Owner {
    /// Pointers first: 16 bytes on the device, which a synth's record space counts.
    const char* number;
    /// Storage for the current set of published words.
    opxy_transport::telemetry::Bank* (*bank)(u32 slot);
    /// 32-bit storage in the order expected by the adapter.
    u16 words;
    /// Active encoding or dispatch policy.
    u8 mode;
    /// Reset the state before the next activation.
    bool reset;
    /// Leading elements handled separately.
    u8 prefix;
    /// Tracks whether effect applies during voice ownership across audio callbacks.
    bool effect;
};
}}}

extern "C" {
// The selected machines' rows, built at startup from their records (machine_tables.cpp).
/// @return Linker-supplied address for voice ownership across audio callbacks.
extern const opxy::platform::telemetry::Owner* sdk_audio_owners __asm__("sdk_audio_owners");
/// @return Linker-supplied address for voice ownership across audio callbacks.
extern opxy::u32 sdk_audio_owner_count __asm__("sdk_audio_owner_count");
}
