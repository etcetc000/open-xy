/// @file

// What each player type number of this build means, by machine ID: the project companion
// (ProjectCompanion.cpp) writes it with every save, open-xy.player-types, and translates a saved
// project's types by it (docs/projects.md). Linked with the players service; a build without
// players resolves sdk_player_machine to kit_absent (tooling/native/services.py), which answers null.
// A built-in player's ID is its record's companion row (tooling/adapters/controls.py companion_row),
// which the machine tables keep out of the engines' and effects' (MachineTables.cpp); a loaded
// player's, its slot's, which the loader gives for a player whose file is off, refused or missing too
// (LoadRooms.hpp), or kit_absent in a build without the loader.
#include "Players.hpp"
#include "MachineRecord.hpp"
#include "ProjectCompanion.hpp"

extern "C" {
/// @brief The machine ID of this build's index-th player that has one, and its type, or null past the last.
/// @param index Zero-based position among the players with a machine ID, in the player table's order.
/// @param type Set to the player's type.
/// @return The machine ID, or null.
const char* sdk_player_machine(opxy::u32 index, opxy::u32* type) __asm__("sdk_player_machine");
}

namespace {
using opxy::u32;
using opxy::platform::MachineRecord;

/// @brief The word a link-time symbol stands for.
/// @param symbol The symbol.
/// @return Its value.
u32 symbol_value(const char* symbol) { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(symbol)); }

/// @brief The machine ID of the player of `type`: a built-in one's, from its record's companion row, else the loader's.
/// @param type The player's type.
/// @return The machine ID, or null.
const char* machine_id(u32 type) {
    for (u32 i = 0; i < sdk_machine_record_count; ++i) {
        const MachineRecord& m = *sdk_machine_records[i];
        if (m.kind == opxy::platform::machine_kind::kPlayer && m.companion && m.companion->id &&
            symbol_value(m.companion->number) == type)
            return m.companion->id;
    }
    return sdk_loader_player_id(type);
}
}

/// @brief The machine ID of this build's index-th player that has one, and its type, or null past the last.
/// @param index Zero-based position among the players with a machine ID, in the player table's order.
/// @param type Set to the player's type.
/// @return The machine ID, or null.
const char* sdk_player_machine(u32 index, u32* type) {
    sdk_machine_tables();
    for (u32 i = 0, n = 0; i < sdk_player_count; ++i) {
        const opxy::platform::Player* p = sdk_players[i].player();
        const u32 here = p ? p->type() : 0;
        const char* id = here ? machine_id(here) : nullptr;
        if (!id) continue;
        if (n++ == index) {
            *type = here;
            return id;
        }
    }
    return nullptr;
}
