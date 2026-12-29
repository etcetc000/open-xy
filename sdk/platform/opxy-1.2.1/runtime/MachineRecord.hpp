/// @file

// A machine's record: everything the SDK's shared code needs from one machine,
// defined by that machine's own generated object (record.cpp, tooling/records.py)
// as <prefix>_record. A build lists its selected machines' records, by kind then
// ID, in sdk_machine_records: machine_records.o, the one object made for the
// selection (sdk.py assembles it; the browser builder writes it). Startup
// registers the machines from their records (startup.cpp.in) and builds the
// shared tables from them (MachineTables.cpp), so no machine's objects and no
// other shared object depend on which machines a build holds.
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace benchmark { struct Run; struct Setting; }
namespace platform {
struct SampleMachine;
struct SynthControls;
struct LfoMachine;
struct CompanionMachine;
struct ControlMachine;
struct PlayerEntry;
struct DrumMachine;
struct DrumModelEdit;
struct DrumKit;
struct DrumSendKit;
namespace track_stage { struct Stage; }
namespace telemetry { struct Owner; }

// The kinds, in the order sdk_machine_records lists them (tooling/records.py KINDS).
namespace machine_kind {
const u32 kSynth = 0, /**< Profile constant for synth in binding machine IDs to firmware layout slots. */
    kDrum = 1, /**< Profile constant for drum in binding machine IDs to firmware layout slots. */
    kSample = 2, /**< Profile constant for sample in binding machine IDs to firmware layout slots. */
    kEffect = 3, /**< Profile constant for effect in binding machine IDs to firmware layout slots. */
    kPlayer = 4; /**< Profile constant for player in binding machine IDs to firmware layout slots. */
}

/// Registration data shared by the firmware adapter and generated machine table.
struct MachineRecord {
    /// Machine category that determines the registration layout.
    u32 kind;
    // Startup and the menu (startup.cpp.in). An engine's _register or an effect's
    // _fx_register; its own screen's _screen_register (a synth's or kit's page, an
    // effect's own page, a sample engine's own screen, a player's page); its
    // readiness (_ready); an engine's name check; a sample engine's own screen's
    // readiness. Null where the machine has none.
    /// Startup and the menu (startup.cpp.in).
    int (*register_machine)();
    /// Dispatch register screen through the registration for binding machine IDs to firmware layout slots.
    int (*register_screen)();
    /// The producer has completed its update.
    int (*ready)();
    /// Dispatch name matches through the registration for binding machine IDs to firmware layout slots.
    int (*name_matches)(const void* name);
    /// Dispatch screen ready through the registration for binding machine IDs to firmware layout slots.
    int (*screen_ready)();
    /// Link-time numbers, as addresses: the engine or effect number; the page the machine owns, null for one
    ///     on a stock page (a sample engine, an effect without its own page, a player); a sample engine's
    ///     own screen page, or null.
    const char* number;
    /// Page number assigned by the active layout.
    const char* page;
    /// Page number assigned by the active layout.
    const char* screen_page;
    /// Its row in each shared table (MachineTables.cpp), or null.
    const SampleMachine* sample;
    /// The words delivered with the current callback.
    const SynthControls* controls;
    /// Reference to LFO used by binding machine IDs to firmware layout slots.
    const LfoMachine* lfo;
    /// Reference to companion used by binding machine IDs to firmware layout slots.
    const CompanionMachine* companion;
    /// Control values captured for this callback.
    const ControlMachine* control;
    /// Reference to player used by binding machine IDs to firmware layout slots.
    const PlayerEntry* player;
    /// Binding for the kit-specific path.
    const DrumMachine* drum;
    /// Reference to model edit used by binding machine IDs to firmware layout slots.
    const DrumModelEdit* model_edit;
    /// Reference to kit used by binding machine IDs to firmware layout slots.
    const DrumKit* kit;
    /// Reference to send used by binding machine IDs to firmware layout slots.
    const DrumSendKit* send;
    /// Reference to stage used by binding machine IDs to firmware layout slots.
    const track_stage::Stage* stage;
    /// Binding used on the audio processor.
    const telemetry::Owner* audio;
    /// Its diagnostic runs (Benchmark.cpp, tooling/benchmark.py): a row per run; in a sweep build, a synth's
    ///     swept settings and its controls' defaults beside them.
    const benchmark::Run* runs;
    /// Valid prefix of the adjacent registration table.
    u32 run_count;
    /// Configuration retained for the current selection.
    const benchmark::Setting* settings;
    /// Valid prefix of the adjacent registration table.
    u32 setting_count;
    /// Reference to defaults used by binding machine IDs to firmware layout slots.
    const i32* defaults;
};
/// A built-in machine's record, with what project files call the machine. The loader takes both from a mod's
/// manifest and reads MachineRecord alone, which stays as older mods have it.
struct NamedRecord : MachineRecord {
    /// Its name.
    const char* name;
    /// Its release, or null when the build doesn't know it.
    const char* version;
};

// The bytes of table rows the shared tables may copy for one record, at most: a
// synth's or a kit's (MachineTables.cpp checks it). machine_records.o reserves
// this much per selected machine, and once more for the companion table's end
// (tooling/records.py and builder/core.mjs RECORD_TABLE_BYTES, 208 on the device). Rows
// hold words and pointers, so a host test's are larger.
/// The bytes of table rows the shared tables may copy for one record, at most: a synth's or a kit's
///     (MachineTables.cpp checks it).
const u32 kRecordTableBytes = 52 * sizeof(void*);
/// The first word of a table row no machine has now, where a machine's row has its number or method table:
///     no engine or effect has this number, and no table this address. The loader hides a row with this one
///     write and never moves one, as readers on other tasks and in the audio interrupt keep no lock.
const __UINTPTR_TYPE__ kEmptyRow = 0x80000001u;
}}

extern "C" {
// machine_records.o: the selected machines' records and the space their tables take.
/// @return Linker-supplied address for binding machine IDs to firmware layout slots.
extern const opxy::platform::NamedRecord* const sdk_machine_records[] __asm__("sdk_machine_records");
/// @return Linker-supplied address for binding machine IDs to firmware layout slots.
extern const opxy::u32 sdk_machine_record_count __asm__("sdk_machine_record_count");
/// @return Linker-supplied address for binding machine IDs to firmware layout slots.
extern opxy::u8 sdk_machine_record_space[] __asm__("sdk_machine_record_space");
/// @return Linker-supplied address for binding machine IDs to firmware layout slots.
extern const opxy::u32 sdk_machine_record_space_bytes __asm__("sdk_machine_record_space_bytes");
// Builds the shared tables from the records (MachineTables.cpp), once. Startup calls it
// on both roles before registering anything, and project loads, saves and player lookups
// before they read the tables; any build writes the same bytes at the same places.
void sdk_machine_tables() __asm__("sdk_machine_tables");
/// Published after each of the loader's wanted sets. 0 keeps mixer callbacks, 1 skips them,
/// 2 also skips the stage wrapper (track_call.s).
/// @return The word's address.
extern opxy::u32 sdk_mixer_bypass __asm__("sdk_mixer_bypass");
}
