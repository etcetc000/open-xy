/// @file

// Project companions (docs/projects.md): what a saved project's machine numbers meant.
#pragma once
#include <opxy/detail/abi/SendChain.hpp>
#include <opxy/types.hpp>

namespace opxy { namespace platform {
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
}}

// The selected machines, sorted by ID and ending with a null ID: the table startup builds
// from their records (MachineTables.cpp).
/// @return Linker-supplied address for project companion serialization.
extern "C" const opxy::platform::CompanionMachine* sdk_companion_machines __asm__("sdk_companion_machines");

/// @brief What track control machines keep, written into the open companion: generated in startup.cpp, which
///     reaches the control service (TrackControlProject.cpp) when the collection links it.
/// @param file Open stream owned by the caller.
/// @return Whether the project still has state to persist.
extern "C" opxy::u32 sdk_project_kept(void* file) __asm__("sdk_project_kept");
// The bytes the companion being written gives open-xy.locks, after open-xy.control:
// set by the companion writer (ProjectCompanion.cpp) while it writes, 0 otherwise.
/// @return Linker-supplied address for project companion serialization.
extern "C" opxy::u32 sdk_companion_reserved __asm__("sdk_companion_reserved");
// What the last project load made of its companion (ProjectCompanion.cpp apply_companion), for the machine
// loader's log. All but 4 leave the machine numbers as saved.
/// @return 0 none, 1 ignored (invalid, or nothing in it for this firmware), 2 stale (the project was saved since
///     without it, by stock or another tool), 3 matched but its machines section is for other firmware, 4 applied.
extern "C" opxy::u32 sdk_companion_outcome __asm__("sdk_companion_outcome");
