/// @file

#include "DrumMachines.hpp"
#include "DrumStorage.hpp"
#include "DrumLockStore.hpp"
#include "Stock.hpp"

/// @brief Look up registered drum callbacks by assigned engine.
/// @param engine Firmware engine assigned by this layout.
/// @return Borrowed pointer, null if no matching record is available.
const opxy::platform::DrumMachine* sdk_drum_machine(opxy::u32 engine) {
    for (opxy::u32 i = 0; i < sdk_drum_machine_count; ++i) {
        const opxy::platform::DrumMachine& machine = sdk_drum_machines[i];
        if (machine.engine() == engine)
            return machine.ready() == 1 && machine.model_count && machine.model_count <= opxy::platform::kDrumModelLimit ? &machine : nullptr;
    }
    return nullptr;
}

bool sdk_drum_kit_engine(opxy::u32 engine) { return opxy::platform::drum_known(engine) || sdk_drum_machine(engine); }

/// @brief Resolve the stock-facing engine identity of a kit.
/// @param engine Firmware engine assigned by this layout.
/// @return The encoded result `sdk_drum_kit_engine(engine) ? 4 : engine`.
opxy::u32 sdk_drum_alias(opxy::u32 engine) { return sdk_drum_kit_engine(engine) ? 4 : engine; }

// Project load's check of each pattern's track object (drum_hooks.s, 8d588ec8):
// the engine's alias, after a padMix kit's per-hit lock words get their base
// with no lock in the object's stored words (+0x3864, DrumLockStore.hpp), as
// stock gives a Drumline track's eight neutral words just after (8d588dfe).
/// @brief Resolve the requested kit while loading a saved assignment.
/// @param engine Firmware engine assigned by this layout.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Layout identifier for this selection.
opxy::u32 sdk_drum_load_engine(opxy::u32 engine, opxy::u32 object) {
    using namespace opxy::platform;
    const opxy::u32 known = drum_known(engine);
    const DrumMachine* machine = known ? nullptr : sdk_drum_machine(engine);
    if ((known & kDrumPadMix || (machine && machine->pad_mix)) && object)
        drum_lock_store_neutral_words(at<volatile opxy::i32>(object + kDrumLockBase));
    return known || machine ? 4 : engine;
}
