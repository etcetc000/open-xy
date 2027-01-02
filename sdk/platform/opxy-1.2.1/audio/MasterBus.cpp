/// @file

// The master bus's shared handler (service master_bus): compiled only for a collection with both
// Sample Studio and a master processor (OPXY_MASTER_SHARED, tooling/native.py), whose units then
// name their own entries apart (SampleStudioAudio.cpp, MasterFilterStock.cpp). A stock site
// has one hook, so this one runs both, in a fixed order. A collection with only one of them
// doesn't link this unit, and its build is the same as without it.
//
// A selection with only one of the two resolves the other's entries to kit_absent
// (tooling.native.service_fallbacks), which answers 0: this handler then runs stock's own code
// in its place. Audio role only.
#include "Stock.hpp"

/// Local name for `__INT32_TYPE__` in master-bus processing.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in master-bus processing.
using opxy::u32;
/// @brief Resolve stock for master-bus processing.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for master-bus processing.
using opxy::platform::stock;
/// @brief Call the firmware implementation of whole through the current profile.
/// @return Pointer into the storage used for master-bus processing.
using opxy::platform::stock_whole;

extern "C" {
void sdk_master_process(void* object, i32* left, i32* right) __asm__("sdk_master_process");
void sdk_master_receive(u32 base, u32 id, i32 value) __asm__("sdk_master_receive");
/// @brief The master processor's (MasterFilterStock.cpp): its stage in place of stock's EQ, and its
///     receiver, which takes its own numbers (128..137) and gives stock's setter the rest.
/// @param object Borrowed object supplied by the current stock callback.
/// @param left,right Independent channel state retained across blocks.
void sdk_processor_process(void* object, i32* left, i32* right) __asm__("sdk_processor_process");
/// @brief Collect processor settings arriving from the GUI board.
/// @param base Origin for relative offsets.
/// @param id Identifier used to resolve the registered entry.
/// @param value Source value in the caller's representation.
void sdk_processor_receive(u32 base, u32 id, i32 value) __asm__("sdk_processor_receive");
/// @brief Sample Studio's player's (SampleStudioAudio.cpp): its block added onto the bus, and its numbers
///     (146..160), 1 when it took one.
/// @param left,right Independent channel state retained across blocks.
void sdk_studio_master(i32* left, i32* right) __asm__("sdk_studio_master");
/// @brief Deliver a command from the sample editor to the audio board.
/// @param id Identifier used to resolve the registered entry.
/// @param value Source value in the caller's representation.
/// @return Whether the Studio receiver handled this message.
u32 sdk_studio_receive(u32 id, i32 value) __asm__("sdk_studio_receive");
/// @brief A tape machine's tap on the mix before the master processing (tape/TapeHost.cpp).
/// @param left The left sum of the block.
/// @param right The right sum of the block.
void sdk_tape_source(i32* left, i32* right) __asm__("sdk_tape_source");
/// @brief Its record tap on the master, and its playback into it.
/// @param left The left sum of the block.
/// @param right The right sum of the block.
void sdk_tape_master(i32* left, i32* right) __asm__("sdk_tape_master");
/// @brief Offer it a global parameter.
/// @param id The parameter.
/// @param value Its value.
/// @return Nonzero when it was the tape's.
u32 sdk_tape_receive(u32 id, i32 value) __asm__("sdk_tape_receive");
/// @brief Resolve kit absent for master-bus processing.
/// @return Kit absent in the representation used by master-bus processing.
int kit_absent() __asm__("kit_absent");
}

namespace {
/// Binding between a firmware location and a runtime slot.
typedef opxy::platform::Address Address;
/// The audio board's parameter setter (stock's master EQ, 8d511b80's own call, is in L1: loaded whole
///     below).
OPXY_STOCK_AT(kStockSet, 8d50eb8c);
/// The numbers stock sends it: the master EQ's. It stores by number without a bound, so one a machine or an extension
/// sent before its audio part was there would be stored over the master's own state.
const u32 stock_parameters = 4;
// Whether a selection links the master processor. The empty asm keeps the compiler from
// assuming two functions' addresses differ (as DeviceIdentity.cpp's forward).
/// @brief Whether a selection links the master processor.
/// @return Whether the processor linked check succeeded.
bool processor_linked() {
    Address processor = reinterpret_cast<Address>(&sdk_processor_process);
    Address absent = reinterpret_cast<Address>(&kit_absent);
    __asm__("" : "+r"(processor), "+r"(absent));
    return processor != absent;
}
}  // namespace

// 8d511b80, once a block after dry + FX I + FX II are summed: the master processor's stage
// (stock's EQ while it has none selected, and in its crossfades), then the studio's player adds
// its block, as it does after stock's EQ in a build without a master processor. What the studio
// plays dry is not filtered; its send returns are on the bus already, as every track's are.
/// @brief Process the master stereo block with the currently selected implementation.
/// @param object Borrowed object supplied by the current stock callback.
/// @param left,right Independent channel state retained across blocks.
void sdk_master_process(void* object, i32* left, i32* right) {
    // The tape's record source, when it records the mix before the master processing.
    sdk_tape_source(left, right);
    if (processor_linked()) sdk_processor_process(object, left, right);
    else stock_whole<void(void*, i32*, i32*), 0x11a02c10>()(object, left, right);
    sdk_studio_master(left, right);
    // The tape records the bus as it is now, then adds its own tracks.
    sdk_tape_master(left, right);
}

// 8d5b145e (after the device identity's receiver in a build with it): the player's numbers,
// then the master processor's receiver, which gives stock's setter every number it doesn't own.
// The ranges are apart, so the order changes nothing.
/// @brief 8d5b145e (after the device identity's receiver in a build with it): the player's numbers, then the
///     master processor's receiver, which gives stock's setter every number it doesn't own.
/// @param base Origin for relative offsets.
/// @param id Identifier used to resolve the registered entry.
/// @param value Source value in the caller's representation.
void sdk_master_receive(u32 base, u32 id, i32 value) {
    if (sdk_studio_receive(id, value)) return;
    if (sdk_tape_receive(id, value)) return;
    if (processor_linked()) sdk_processor_receive(base, id, value);
    else if (id < stock_parameters) stock<void(u32, u32, i32)>(kStockSet)(base, id, value);
}
