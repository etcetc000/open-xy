/// @file
/// Experimental: further effects on the send tracks, kept with a project (docs/projects.md).
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform {
/// Send tracks, and the positions after stock's own effect a project can keep for each.
const u32 kSendChainSends = 2, kSendChainSlots = 2;
/// One further effect on a send. All zero is an empty position.
struct SendChainSlot {
    /// Nonzero when the position holds an effect.
    u32 used;
    /// Its effect number in this build.
    u32 effect;
    /// Its eight settings, normalized Q31.
    i32 values[8];
};
/// Every further effect of a project, by send (track 14, then 15) and position.
struct SendChain {
    SendChainSlot slots[kSendChainSends][kSendChainSlots];
};
}}

// Further effects on the sends (open-xy.send-chain), for the extension that runs them. A build without
// one neither writes the section nor uses what it read. GUI processor only.
/// The extension's current state, which a save writes while sdk_send_chain_live is nonzero.
extern "C" opxy::platform::SendChain sdk_send_chain __asm__("sdk_send_chain");
extern "C" opxy::u32 sdk_send_chain_live __asm__("sdk_send_chain_live");
/// What the last project load read, and that project, or 0 when there is nothing to take. The extension takes it
/// when that project is the open one, then sets the project to 0; an open project it does not name has no chain.
extern "C" opxy::platform::SendChain sdk_send_chain_loaded __asm__("sdk_send_chain_loaded");
extern "C" opxy::u32 sdk_send_chain_project __asm__("sdk_send_chain_project");
