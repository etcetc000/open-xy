/// @file
/// @brief What the audio callbacks skip while no slot needs it.
#pragma once

#include "../drum/DrumSend.hpp"
#include "../player/Players.hpp"
#include "../runtime/Barrier.hpp"
#include "../synth/TrackStage.hpp"
#include "LoadActivate.hpp"
#include "LoadBytes.hpp"
#include "LoadExtensions.hpp"
#include "LoadFile.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadOnChip.hpp"
#include "LoadSlots.hpp"
#include "LoadStandIns.hpp"
#include "LoadStock.hpp"

namespace {
/// Whether this base links the extensions' runtime; without it their parts are kitAbsent's address.
/// @return True when it does.
bool extensionsLinked()
{
    Address running = reinterpret_cast<Address>(&sdkExtensionsRunning);
    Address absent = reinterpret_cast<Address>(&kitAbsent);
    // Keeps the compiler from taking two functions' addresses to differ (as MasterBus.cpp).
    __asm__("" : "+r"(running), "+r"(absent));
    return running != absent;
}
/// What the track call and stock's mixer skip (track_call.s, mixer_hooks.s): 0 nothing, as a kit
/// with sends, a Drumline page or Sample Studio is active, 1 the mixer's callbacks, 2 the track
/// stages too, as there are none. Call it after a change to any of them (audio role).
void setMixerBypass()
{
    opxy::platform::barrier();
    const bool mixes =
        sdk_drum_send_kit_count ||
        (extensionsLinked() && (sdk_extension_parts.page || sdk_extension_parts.player));
    sdk_mixer_bypass = mixes ? 0 : sdk_track_stage_count ? 1 : 2;
}
} // namespace
