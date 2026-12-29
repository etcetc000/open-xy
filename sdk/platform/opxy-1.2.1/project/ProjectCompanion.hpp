/// @file

// The mods a project can hold a number of.
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace platform {
/// A machine's ID and the absolute symbols holding its engine or effect number and page.
struct CompanionMachine {
    /// Stable lookup key within the owning registry.
    const char* id;
    /// Linker symbol for the current engine or effect number.
    const char* number;
    /// Linker symbol for the assigned screen number.
    const char* page;
    /// Select the effect number pool during remapping.
    bool effect;
};
} // namespace platform
} // namespace opxy

// The selected machines, sorted by ID and ending with a null ID: the table startup builds
// from their records (MachineTables.cpp).
/// @return Linker-supplied address for project companion serialization.
extern "C" const opxy::platform::CompanionMachine*
    sdk_companion_machines __asm__("sdk_companion_machines");

/// What the numbers in the project loaded last meant, for the machine loader's log: 0 as saved, for
/// no file says what they are; 1 as saved, for they are another OS version's; 2 translated.
/// @return Linker-supplied address of it.
extern "C" opxy::u32 sdk_companion_outcome __asm__("sdk_companion_outcome");

// The machine loader's answers (loadable/LoadMissing.hpp), on the GUI role's worker; kit_absent,
// which answers 0, in a build without it. `pool` is 0 for an engine, 1 for an effect and 2 for a
// player.
/// This session's number for a mod from a file. One that isn't here (it is off, was removed or was
/// never installed) gets one, the same until the restart: it is silent, and keeps what the project
/// has for it.
/// @param pool What the number is.
/// @param id The mod's ID, ended by a NUL.
/// @param name What the project calls it, or null. The loader keeps it, for a project that gets the
/// mod's data without it (sdkLoaderMod).
/// @param version The version the project has for it, or null. It is kept too.
/// @return The number, or 0 when there is no room for another.
extern "C" opxy::u32 sdkLoaderNumber(opxy::u32 pool, const char* id, const char* name,
                                     const char* version) __asm__("sdk_loader_number");
/// This session's number for one below 256 that an old project holds without saying whose. It is
/// the mod's that state.json has it for.
/// @param pool What the number is.
/// @param number The number as saved.
/// @return The number, or 0 when none here had it.
extern "C" opxy::u32 sdkLoaderUnlisted(opxy::u32 pool,
                                       opxy::u32 number) __asm__("sdk_loader_unlisted");
