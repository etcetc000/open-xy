/// @file

// The shared tables, built from the selected machines' records (MachineRecord.hpp)
// into the space machine_records.o reserves for them. Each table holds a copy of
// every record's row for it, in record order (by kind, then ID); the companion
// table is sorted by ID and ends with an empty row, as companions list machines.
// Startup builds them on each role before it registers a machine, and a project load
// or save and stock's player lookups before they read them, which may come first;
// the other readers each check their machine is registered and ready, so
// they find a row only after startup. The first build sets them; a build that
// overlaps it writes the same bytes at the same places, and each table's address
// is published before its count: a reader that sees the count sees the rows. Every
// machine object and every other shared object is the same whichever machines a
// build holds.
#include "MachineRecord.hpp"
#include "SampleMachines.hpp"
#include "SynthControls.hpp"
#include "Lfo.hpp"
#include "ProjectCompanion.hpp"
#include "TrackControl.hpp"
#include "Players.hpp"
#include "DrumMachines.hpp"
#include "DrumModelEdit.hpp"
#include "DrumKitControls.hpp"
#include "DrumSend.hpp"
#include "TrackStage.hpp"
#include "AudioOwner.hpp"
#include "Barrier.hpp"

static_assert(sizeof(void*) != 4 || opxy::platform::kRecordTableBytes == 208,
              "tooling/records.py RECORD_TABLE_BYTES differs");

/// Local name for `__UINT8_TYPE__` in binding machine IDs to firmware layout slots.
using opxy::u8;
/// Local name for `__UINT32_TYPE__` in binding machine IDs to firmware layout slots.
using opxy::u32;
using namespace opxy::platform;

// What a synth's or a kit's record can hold, the most of any kind, fits the space
// each record reserves (a sample engine's or an effect's rows are fewer).
static_assert(sizeof(SynthControls) + sizeof(LfoMachine) + sizeof(CompanionMachine) + sizeof(ControlMachine) +
              sizeof(track_stage::Stage) + sizeof(telemetry::Owner) <= kRecordTableBytes, "A synth's rows exceed kRecordTableBytes");
static_assert(sizeof(SynthControls) + sizeof(LfoMachine) + sizeof(CompanionMachine) + sizeof(DrumMachine) +
              sizeof(DrumModelEdit) + sizeof(DrumKit) + sizeof(DrumSendKit) <= kRecordTableBytes,
              "A kit's rows exceed kRecordTableBytes");
static_assert(sizeof(SampleMachine) + sizeof(SynthControls) + sizeof(LfoMachine) + sizeof(CompanionMachine)
              <= kRecordTableBytes, "A sample engine's rows exceed kRecordTableBytes");

/// Reference to SDK sample machines used by binding machine IDs to firmware layout slots.
const SampleMachine* sdk_sample_machines = nullptr;
/// Valid SDK sample machine entries in the adjacent storage.
u32 sdk_sample_machine_count = 0;
/// Reference to SDK synth controls used by binding machine IDs to firmware layout slots.
const SynthControls* sdk_synth_controls = nullptr;
/// Valid SDK synth control entries in the adjacent storage.
u32 sdk_synth_control_count = 0;
/// Reference to SDK LFO machines used by binding machine IDs to firmware layout slots.
const LfoMachine* sdk_lfo_machines = nullptr;
/// Valid SDK LFO machine entries in the adjacent storage.
u32 sdk_lfo_machine_count = 0;
/// Reference to SDK control machines used by binding machine IDs to firmware layout slots.
const ControlMachine* sdk_control_machines = nullptr;
/// Valid SDK control machine entries in the adjacent storage.
u32 sdk_control_machine_count = 0;
/// Holds a stopping machine's data for the project (TrackControlProject.cpp).
void (*sdk_control_stopping)(const ControlMachine&) = nullptr;
void (*sdk_control_starting)(const ControlMachine&) = nullptr;
/// Reference to SDK players used by binding machine IDs to firmware layout slots.
const PlayerEntry* sdk_players = nullptr;
/// Valid SDK player entries in the adjacent storage.
u32 sdk_player_count = 0;
/// Reference to SDK drum machines used by binding machine IDs to firmware layout slots.
const DrumMachine* sdk_drum_machines = nullptr;
/// Valid SDK drum machine entries in the adjacent storage.
u32 sdk_drum_machine_count = 0;
/// Engines the stock drum predicate asks about, marked before publishing the rows.
u8 sdk_drum_possible[256]{};
/// The same for loadable ones, by slot: the loader's table.
u8* sdk_mod_marks = nullptr;
/// How many slots it has.
u32 sdk_mod_mark_count = 0;
/// Reference to SDK drum model edits used by binding machine IDs to firmware layout slots.
const DrumModelEdit* sdk_drum_model_edits = nullptr;
/// Valid SDK drum model edit entries in the adjacent storage.
u32 sdk_drum_model_edit_count = 0;
/// Reference to SDK drum kits used by binding machine IDs to firmware layout slots.
const DrumKit* sdk_drum_kits = nullptr;
/// Valid SDK drum kit entries in the adjacent storage.
u32 sdk_drum_kit_count = 0;
/// Reference to SDK drum send kits used by binding machine IDs to firmware layout slots.
const DrumSendKit* sdk_drum_send_kits = nullptr;
/// Valid SDK drum send kit entries in the adjacent storage.
u32 sdk_drum_send_kit_count = 0;
/// Until the loader's first wanted set, or in a static build, leave all linked mixer users enabled.
u32 sdk_mixer_bypass = 0;
/// Reference to SDK track stages used by binding machine IDs to firmware layout slots.
const track_stage::Stage* sdk_track_stages = nullptr;
/// Valid SDK track stage entries in the adjacent storage.
u32 sdk_track_stage_count = 0;
/// Reference to SDK audio owners used by binding machine IDs to firmware layout slots.
const telemetry::Owner* sdk_audio_owners = nullptr;
/// Valid SDK audio owner entries in the adjacent storage.
u32 sdk_audio_owner_count = 0;
namespace {
/// The companion table before its first build: no machines.
const CompanionMachine kNoCompanions[1] = {};
}
/// Reference to SDK companion machines used by binding machine IDs to firmware layout slots.
const CompanionMachine* sdk_companion_machines = kNoCompanions;

namespace {
/// Remaining capacity used to decide whether a record fits.
struct Space {
    /// Current position in the bounded input.
    u8* at;
    /// Exclusive upper bound of the range.
    u8* end;
    /// @brief Bytes more of the reserved space, or null when it has run out (never, with the rows records
    ///     hold: the table is then left as it was).
    /// @param bytes Extent in bytes.
    /// @return Borrowed pointer, null if no matching record is available.
    u8* take(u32 bytes) {
        if (bytes > static_cast<u32>(end - at)) return nullptr;
        u8* taken = at;
        at += bytes;
        return taken;
    }
};

/// @brief Copy the current record for binding machine IDs to firmware layout slots.
/// @param to Target position for the transfer.
/// @param from Starting position or source record.
/// @param bytes Extent in bytes.
void copy(u8* to, const void* from, u32 bytes) {
    const u8* source = static_cast<const u8*>(from);
    for (u32 i = 0; i < bytes; ++i) to[i] = source[i];
}

/// @brief Resolve rows for binding machine IDs to firmware layout slots.
/// @param row Read-only  borrowed for this call.
/// @return Rows in the representation used by binding machine IDs to firmware layout slots.
template <class T>
u32 rows(const T* const MachineRecord::*row) {
    u32 count = 0;
    for (u32 i = 0; i < sdk_machine_record_count; ++i)
        if (sdk_machine_records[i]->*row) ++count;
    return count;
}

/// @brief Build the current record for binding machine IDs to firmware layout slots.
/// @param space Live space used by binding machine IDs to firmware layout slots.
/// @param row Read-only  borrowed for this call.
/// @param table Read-only t borrowed for this call.
/// @param count Number of valid elements.
template <class T>
void build(Space& space, const T* const MachineRecord::*row, const T*& table, u32& count) {
    const u32 total = rows(row);
    u8* to = space.take(total * sizeof(T));
    if (!to) return;
    u32 at = 0;
    for (u32 i = 0; i < sdk_machine_record_count; ++i)
        if (const T* entry = sdk_machine_records[i]->*row) copy(to + sizeof(T) * at++, entry, sizeof(T));
    barrier();
    table = reinterpret_cast<const T*>(to);
    barrier();
    count = total;
}

/// @brief Machine IDs in byte order, as tooling/adapters.py companion_table sorts them.
/// @param a,b Character range supplied by the caller.
/// @return Whether the before check succeeded.
bool before(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return static_cast<u8>(*a) < static_cast<u8>(*b);
}

/// @brief An engine's or effect's companion row; a player's (its ID and type, PlayerMachines.cpp) is not one.
/// @param m The record.
/// @return The row, or null.
const CompanionMachine* machine_companion(const MachineRecord& m) {
    return m.kind == machine_kind::kPlayer ? nullptr : m.companion;
}

/// @brief Each row goes straight to its place in ID order, so a later build never moves one.
/// @param space Live space used by binding machine IDs to firmware layout slots.
void build_companions(Space& space) {
    u32 total = 0;
    for (u32 i = 0; i < sdk_machine_record_count; ++i) total += machine_companion(*sdk_machine_records[i]) != nullptr;
    u8* to = space.take((total + 1) * sizeof(CompanionMachine));
    if (!to) return;
    for (u32 i = 0; i < sdk_machine_record_count; ++i) {
        const CompanionMachine* entry = machine_companion(*sdk_machine_records[i]);
        if (!entry) continue;
        u32 place = 0;
        for (u32 j = 0; j < sdk_machine_record_count; ++j) {
            const CompanionMachine* other = machine_companion(*sdk_machine_records[j]);
            if (other && before(other->id, entry->id)) ++place;
        }
        copy(to + sizeof(CompanionMachine) * place, entry, sizeof(CompanionMachine));
    }
    copy(to + sizeof(CompanionMachine) * total, &kNoCompanions[0], sizeof(CompanionMachine));
    barrier();
    sdk_companion_machines = reinterpret_cast<const CompanionMachine*>(to);
}
}

/// Set once the tables are built: later calls (the other role's startup, or a project load or save, which
///     may come first) return at once.
static volatile u32 built = 0;

/// @brief Install the registered machine records in their assigned layout slots.
void sdk_machine_tables() {
    if (built) return;
    Space space{sdk_machine_record_space, sdk_machine_record_space + sdk_machine_record_space_bytes};
    build(space, &MachineRecord::sample, sdk_sample_machines, sdk_sample_machine_count);
    build(space, &MachineRecord::controls, sdk_synth_controls, sdk_synth_control_count);
    build(space, &MachineRecord::lfo, sdk_lfo_machines, sdk_lfo_machine_count);
    build(space, &MachineRecord::control, sdk_control_machines, sdk_control_machine_count);
    build(space, &MachineRecord::player, sdk_players, sdk_player_count);
    for (u32 i = 0; i < sdk_machine_record_count; ++i)
        if (const DrumMachine* kit = sdk_machine_records[i]->drum) drum_mark_engine(kit->engine(), kDrumRow);
    build(space, &MachineRecord::drum, sdk_drum_machines, sdk_drum_machine_count);
    build(space, &MachineRecord::model_edit, sdk_drum_model_edits, sdk_drum_model_edit_count);
    build(space, &MachineRecord::kit, sdk_drum_kits, sdk_drum_kit_count);
    build(space, &MachineRecord::send, sdk_drum_send_kits, sdk_drum_send_kit_count);
    build(space, &MachineRecord::stage, sdk_track_stages, sdk_track_stage_count);
    build(space, &MachineRecord::audio, sdk_audio_owners, sdk_audio_owner_count);
    build_companions(space);
    barrier();
    built = 1;
}
