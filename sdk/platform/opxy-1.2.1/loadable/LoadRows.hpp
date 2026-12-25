/// @file
/// @brief The rows of loaded machines in stock's and the SDK's tables: synth controls, LFO, track
/// control, companions and pages.
#pragma once

#include "../audio/AudioOwner.hpp"
#include "../display/Screen.hpp"
#include "../drum/DrumKitControls.hpp"
#include "../drum/DrumModelEdit.hpp"
#include "../drum/DrumSend.hpp"
#include "../player/Players.hpp"
#include "../project/ProjectCompanion.hpp"
#include "../runtime/Barrier.hpp"
#include "../runtime/MachineRecord.hpp"
#include "../runtime/Registration.hpp"
#include "../sample/SampleMachines.hpp"
#include "../synth/Lfo.hpp"
#include "../synth/SynthControls.hpp"
#include "../synth/TrackStage.hpp"
#include "../track/TrackControl.hpp"
#include "LoadBytes.hpp"
#include "LoadDescriptor.hpp"
#include "LoadFile.hpp"
#include "LoadLog.hpp"
#include "LoadOnChip.hpp"
#include "LoadPart.hpp"
#include "LoadPlan.hpp"
#include "LoadSlots.hpp"
#include "LoadStandIns.hpp"
#include "LoadStock.hpp"

namespace {
// ---- The searched tables (MachineTables.cpp) ----
// Startup builds the tables the SDK searches per engine from the built-in machines'
// records (sdk_machine_tables). Once a role's plan is known (slotsTake), the runtime copies
// their rows into its own tables in the slot block, which have room for one more row per
// slot, and points the SDK's there; a slot then adds its rows as it registers: synth
// controls (GUI), LFO destinations (both roles: the audio role routes by them), project
// companions (both). A row is in place before the count (or, for a companion, its ID) that
// shows it. A start with no slots keeps startup's tables.
using opxy::platform::CompanionMachine;
using opxy::platform::ControlMachine;
using opxy::platform::LfoMachine;
using opxy::platform::SynthControls;
using opxy::platform::SynthShift;
static_assert(sizeof(void*) != 4 ||
                  (sizeof(SynthControls) == 56 && sizeof(LfoMachine) == 20 &&
                   sizeof(ControlMachine) == 80 && sizeof(CompanionMachine) == 16),
              "tooling/loadable/loader_source.py LOADER_ROW_BYTES");
/// The places in each table the runtime sized for this start; 0 while startup's tables stay.
u32 runtime_rows;
/// The slots' copy of the SDK's synth control table, in the slot block.
SynthControls* runtime_controls;
/// The slots' copy of the SDK's LFO machine table, in the slot block.
LfoMachine* runtime_lfo;
/// The track control table, once this start has its own. GUI only.
ControlMachine* runtime_control; // GUI only: the track control table (TrackControl.hpp)
/// The companions' table, once this start has its own; an empty row ends it.
CompanionMachine* runtime_companions; // ends with an empty row, as companions list machines
/// How many companion rows there are, the built-in machines' included.
u32 companion_count;
/// Bytes one place takes in the four tables every loaded synth may need.
const u32 kRowBytes =
    sizeof(SynthControls) + sizeof(LfoMachine) + sizeof(ControlMachine) + sizeof(CompanionMachine);

// BEGIN machine rows
/// Move a startup table into zeroed slot storage before publishing any new rows.
/// Each reader can see the old count throughout the move.
/// @tparam T The table's row.
/// @param at Where the new table goes; moved past it.
/// @param table The SDK's pointer to the table, pointed at the new one.
/// @param count How many rows it has; cut to `capacity` when there are more.
/// @param capacity How many places the new table has.
/// @return The new table.
template <class T> T* extend(u8*& at, const T*& table, u32& count, u32 capacity)
{
    const u32 used = count < capacity ? count : capacity;
    T* const rows = reinterpret_cast<T*>(at);
    for (u32 i = 0; i < used; ++i) {
        rows[i] = table[i];
    }
    count = used;
    opxy::platform::barrier();
    table = rows;
    opxy::platform::barrier();
    at += capacity * sizeof(T);
    return rows;
}
/// @def OPXY_LOAD_MACHINE_TABLES(use)
/// Every shared table only a machine's MachineRecord adds to.
/// @param use A macro called for each with the MachineRecord member, the table and its count.
/// @def OPXY_LOAD_APPEND(row, table, count)
/// Adds the machine's row to one table.
/// @param row The MachineRecord member that points to the row.
/// @param table The SDK's pointer to the table.
/// @param count The SDK's count of its rows.
/// @def OPXY_LOAD_REMOVE(row, table, count)
/// Takes the machine's row out of one table.
/// @param row The MachineRecord member that points to the row.
/// @param table The SDK's pointer to the table.
/// @param count The SDK's count of its rows.
/// @def OPXY_LOAD_BYTES(row, table, count)
/// Adds the bytes of one table, with `more` rows to spare, to `bytes`.
/// @param row The MachineRecord member that points to the row.
/// @param table The SDK's pointer to the table.
/// @param count The SDK's count of its rows.
/// @def OPXY_LOAD_EXTEND(row, table, count)
/// Moves one table to `at`, with `more` rows to spare.
/// @param row The MachineRecord member that points to the row.
/// @param table The SDK's pointer to the table.
/// @param count The SDK's count of its rows.
#define OPXY_LOAD_MACHINE_TABLES(use)                                                              \
    use(sample, sdk_sample_machines, sdk_sample_machine_count)                                     \
        use(player, sdk_players, sdk_player_count)                                                 \
            use(drum, sdk_drum_machines, sdk_drum_machine_count)                                   \
                use(model_edit, sdk_drum_model_edits, sdk_drum_model_edit_count)                   \
                    use(kit, sdk_drum_kits, sdk_drum_kit_count)                                    \
                        use(send, sdk_drum_send_kits, sdk_drum_send_kit_count)                     \
                            use(stage, sdk_track_stages, sdk_track_stage_count)                    \
                                use(audio, sdk_audio_owners, sdk_audio_owner_count)
/// Whether the tables above are copies with room for the slots' rows.
bool machine_tables; // they have the room
/// What the tables only whole machines and players need take in the slot block, the players'
/// included.
/// @param more How many whole machines and players the plan has.
/// @return Bytes; 0 when it has none.
u32 machineTableBytes(u32 more)
{
    if (!more) {
        return 0;
    }
    u32 bytes = 0;
#define OPXY_LOAD_BYTES(row, table, count) bytes += ((count) + more) * sizeof *(table);
    OPXY_LOAD_MACHINE_TABLES(OPXY_LOAD_BYTES)
#undef OPXY_LOAD_BYTES
    return bytes;
}
/// Moves the whole machines' tables and the players' to the slot block, once a start.
/// @param at The machineTableBytes for the same `more`.
/// @param more How many whole machines and players the plan has; with none the tables stay.
void machineTablesStart(u8* at, u32 more)
{
    if (!more) {
        return;
    }
#define OPXY_LOAD_EXTEND(row, table, count) extend(at, (table), (count), (count) + more);
    OPXY_LOAD_MACHINE_TABLES(OPXY_LOAD_EXTEND)
#undef OPXY_LOAD_EXTEND
    machine_tables = true;
}
/// One row, in place before the count that shows it.
/// @tparam T The table's row.
/// @param row The row, or null for none.
/// @param table The table, which has room for it.
/// @param count Its rows, one more afterwards.
template <class T> void append(const T* row, const T* table, u32& count)
{
    if (!row) {
        return;
    }
    const_cast<T*>(table)[count] = *row;
    opxy::platform::barrier();
    ++count;
}
/// Takes a row's copy out again: the last one takes its place, then the count hides that one.
/// @tparam T The table's row.
/// @param row The row as it was added, or null for none.
/// @param table The table.
/// @param count Its rows, one fewer when the row was there.
template <class T> void remove(const T* row, const T* table, u32& count)
{
    if (!row) {
        return;
    }
    const u8* const want = reinterpret_cast<const u8*>(row);
    for (u32 i = count; i--;) {
        const u8* const have = reinterpret_cast<const u8*>(&table[i]);
        u32 n = 0;
        while (n < sizeof(T) && have[n] == want[n]) {
            ++n;
        }
        if (n < sizeof(T)) {
            continue;
        }
        const_cast<T*>(table)[i] = table[count - 1];
        opxy::platform::barrier();
        --count;
        return;
    }
}
/// A machine's rows (showRows). They point into its part, so they go before it does (hideRows).
/// @param m The machine's record.
void addMachineRows(const opxy::platform::MachineRecord& m)
{
    if (runtime_rows) {
        append(m.controls, sdk_synth_controls, sdk_synth_control_count);
        append(m.lfo, sdk_lfo_machines, sdk_lfo_machine_count);
        append(m.control, sdk_control_machines, sdk_control_machine_count);
    }
    if (!machine_tables) {
        return;
    }
    // A removed row can leave a harmless candidate. Only the registered table gives a positive
    // answer.
    if (m.drum) {
        sdk_drum_possible[m.drum->engine() & 255] = 1;
    }
#define OPXY_LOAD_APPEND(row, table, count) append(m.row, table, count);
    OPXY_LOAD_MACHINE_TABLES(OPXY_LOAD_APPEND)
#undef OPXY_LOAD_APPEND
}
/// Takes a machine's rows out again, before its part goes.
/// @param m Its record.
void removeMachineRows(const opxy::platform::MachineRecord& m)
{
    if (runtime_rows) {
        remove(m.controls, sdk_synth_controls, sdk_synth_control_count);
        remove(m.lfo, sdk_lfo_machines, sdk_lfo_machine_count);
        remove(m.control, sdk_control_machines, sdk_control_machine_count);
    }
    if (!machine_tables) {
        return;
    }
#define OPXY_LOAD_REMOVE(row, table, count) remove(m.row, table, count);
    OPXY_LOAD_MACHINE_TABLES(OPXY_LOAD_REMOVE)
#undef OPXY_LOAD_REMOVE
}

// END machine rows
// The tables' rows for `slots` slots: the built-in machines' (sdk_loader_table_rows) and one a
// slot.
/// How many places the tables every synth may need get.
/// @param count The start's slots.
/// @return The built-in machines' rows and one a slot; 0, to keep startup's tables, when the
/// build's records don't match these row sizes.
u32 tableRows(u32 count)
{
    const u32 built =
        static_cast<Address>(sdk_loader_table_rows) * kRowBytes + sizeof(CompanionMachine) ==
                sdk_loader_table_space_bytes
            ? sdk_loader_table_rows
            : 0;
    return built ? built + count : 0;
}
// Split synths can publish individual rows. Whole machines append their records to these same
// tables.
/// Moves the tables every synth may need to the slot block.
/// @param at Where they go: zeroed, with room for `rows` places in each.
/// @param rows What tableRows gave.
void tablesStart(u8* at, u32 rows)
{
    runtime_rows = rows;
    runtime_controls = extend(at, sdk_synth_controls, sdk_synth_control_count, rows);
    runtime_lfo = extend(at, sdk_lfo_machines, sdk_lfo_machine_count, rows);
    runtime_control = extend(at, sdk_control_machines, sdk_control_machine_count, rows);
    while (companion_count < rows && sdk_companion_machines[companion_count].id) {
        ++companion_count;
    }
    // The zeroed slot block has an extra empty row terminating the companion list.
    runtime_companions = extend(at, sdk_companion_machines, companion_count, rows);
}

// Per slot: its Shift row and titles (SynthShift), and its track control callbacks (the GUI part's
// entries 2..5).
/// Each slot's Shift row, which its synth controls' row points to.
SynthShift* shift_rows;
/// Each slot's eight Shift titles, NUL-ended.
char (*shift_titles)[8][16];
/// Pointers to those titles, as a SynthShift holds them.
const char* (*shift_title_of)[8];
/// The bytes in each slot's descriptor (descs).
u32* desc_bytes;

// BEGIN control entries
/// ControlMachine::reset: makes one copy's state new.
using ControlReset = void (*)(u32);
/// ControlMachine::control: runs one copy for a GUI tick, from its input to its overlay.
using ControlRun = void (*)(u32, const opxy::control::Input*, opxy::control::Overlay*);
/// ControlMachine::save: writes what goes with the project and returns its bytes.
using ControlSave = u32 (*)(unsigned char*);
/// ControlMachine::load: takes what a project kept, and its bytes.
using ControlLoad = void (*)(const unsigned char*, u32);
/// A loaded synth's track control: the part's callbacks on a state the base holds (a copy per
/// track, or one for a unique machine, in the part's control state block), behind per-slot
/// functions with the track control table's signatures. The base bounds what a save may keep.
struct LoadedControl {
    /// The part's entry 2: makes a state new.
    void (*reset)(void* state);
    /// The part's entry 3: runs a state for a GUI tick. Null while the slot has no controller here.
    void (*control)(void* state, const opxy::control::Input*, opxy::control::Overlay*);
    /// The part's entry 4: writes at most `most` bytes and returns how many. Null when it saves
    /// nothing.
    u32 (*save)(void* state, unsigned char* data, u32 most);
    /// The part's entry 5: takes what a project kept. Null when it saves nothing.
    void (*load)(void* state, const unsigned char* data, u32 bytes);
    /// The copies' states, one after the other, in the part's block.
    unsigned char* states;
    /// @var LoadedControl::stride
    /// Bytes from one copy's state to the next.
    /// @var LoadedControl::saved
    /// The most bytes a save may keep, up to 8192; 0 for none.
    u32 stride, saved;
};
/// Each slot's track control. GUI only; written by addControl and cleared by stopControl.
LoadedControl* loaded_controls;
// Only the slot index varies. Keep the state lookup and callback call out of the 144 thunks.
/// Resets one copy of a slot's controller.
/// @param k The slot.
/// @param copy The copy: the track, or 0 for a unique machine.
void controlResetFor(u32 k, u32 copy)
{
    const LoadedControl& c = loaded_controls[k];
    c.reset(c.states + static_cast<Address>(c.stride * copy));
}
/// The reset callback in slot K's row.
/// @tparam K The slot.
/// @param copy The copy.
template <u32 K> void controlResetAt(u32 copy)
{
    return controlResetFor(K, copy);
}
/// Runs one copy of a slot's controller for a GUI tick.
/// @param k The slot.
/// @param copy The copy: the track, or 0 for a unique machine.
/// @param input What it reads.
/// @param overlay What it writes.
void controlFor(u32 k, u32 copy, const opxy::control::Input* input, opxy::control::Overlay* overlay)
{
    const LoadedControl& c = loaded_controls[k];
    c.control(c.states + static_cast<Address>(c.stride * copy), input, overlay);
}
/// The control callback in slot K's row.
/// @tparam K The slot.
/// @param copy The copy.
/// @param input What it reads.
/// @param overlay What it writes.
template <u32 K>
void controlAt(u32 copy, const opxy::control::Input* input, opxy::control::Overlay* overlay)
{
    return controlFor(K, copy, input, overlay);
}
/// Asks a slot's controller for what goes with the project.
/// @param k The slot.
/// @param data Receives it.
/// @return The bytes; 0 for nothing, and when a part says it wrote more than it may.
u32 controlSaveFor(u32 k, unsigned char* data)
{
    const LoadedControl& c = loaded_controls[k];
    const u32 bytes = c.save(c.states, data, c.saved);
    return bytes <= c.saved ? bytes : 0;
}
/// The save callback in slot K's row.
/// @tparam K The slot.
/// @param data Receives what goes with the project.
/// @return Its bytes.
template <u32 K> u32 controlSaveAt(unsigned char* data)
{
    return controlSaveFor(K, data);
}
/// Gives a slot's controller what a project kept for it.
/// @param k The slot.
/// @param data What it kept.
/// @param bytes How much.
void controlLoadFor(u32 k, const unsigned char* data, u32 bytes)
{
    const LoadedControl& c = loaded_controls[k];
    c.load(c.states, data, bytes);
}
/// The load callback in slot K's row.
/// @tparam K The slot.
/// @param data What the project kept.
/// @param bytes How much.
template <u32 K> void controlLoadAt(const unsigned char* data, u32 bytes)
{
    return controlLoadFor(K, data, bytes);
}

// END control entries

// The GUI role's view of a slot: its descriptor (in this role's area) and its page.
/// A slot's screen object, which stock's page table points to. GUI only.
struct Page {
    /// Stock's base object; there is nothing after it.
    opxy::screen::Base base;
};
// Only the visible generic page owns text leaves. Rebind all of them on each SVG load.
/// @struct GenericText
/// The generic page's texts: the leaves, and what each shows.
/// @var generic_text
/// Those of the generic page that has its artwork now.
struct GenericText {
    /// The text leaves; null where the artwork has none by that name.
    opxy::screen::Leaf* texts[10]; // xymod_name, xymod_status, xymod_row_0..7
                                   // (tooling/loadable/loader_source.py PAGE_TEXTS)
    /// What each leaf shows, NUL-ended, so that only a change is written.
    char shown[10][40]; // a status line: a machine's ID, ": " and the longest message
} generic_text;
/// Each slot's descriptor, in its heap block, or null before its file was placed. GUI only.
const unsigned char** descs;
/// Each slot's screen object. GUI only.
Page* pages;
/// What registers each slot's page: its object, size, method table, artwork and constructor. GUI
/// only.
opxy::platform::Screen* screens;
/// The generic page's artwork file, which the base itself holds.
const char kAsset[] = OPXY_LOAD_ASSET;
/// What a page says for each reason a mod can't run (tooling/loadable/xymod.py MESSAGES).
const char* const kMessages[32] = {OPXY_LOAD_MESSAGES};
/// Each reason's name in the status files' "why".
const char* const kWhy[32] = {
    OPXY_LOAD_WHY}; // tooling/loadable/xymod.py WHY: the status files' reason names
/// Why a slot shows the generic page instead of its own, by Placed::display, for the log.
const char* const kDisplayReasons[32] = {
    OPXY_LOAD_DISPLAY_REASONS}; // tooling/loadable/xymod.py DISPLAY_REASONS

/// A parameter's record in a slot's descriptor.
/// @param k The slot.
/// @param i The parameter.
/// @return The record, its name first; null without a descriptor or past its last parameter.
const unsigned char* parameter(u32 k, u32 i)
{
    const unsigned char* d = k < slot_count ? descs[k] : nullptr;
    return d && i < get32(d + 16) ? d + get32(d + 20) + static_cast<Address>(get32(d + 24) * i)
                                  : nullptr;
}
/// Whether a slot is a synth's in parts, by its package's kind or, with none, its number's pool.
/// @param s The slot.
/// @return True for a synth in parts.
bool inParts(const Slot& s)
{
    return s.kind ? s.kind->code == contract::kSynth : s.pool == contract::Engines;
}
/// Whether a slot is a drum kit's.
/// @param s The slot.
/// @return Whether its package's kind is a kit.
bool isKit(const Slot& s)
{
    return s.kind && s.kind->code == opxy::platform::machine_kind::kDrum;
}
/// Stock's registry of each pool's numbers: the SDK's checked registration and check, and stock's
/// records.
struct Registrar {
    /// Registers a record: 1 added, 2 already there, less than 1 refused.
    int (*add)(const Record*);
    /// Whether the record, and its page when a screen is given, are in place: 1 when they are.
    int (*ready)(const Record*, const opxy::platform::Screen*);
    /// Stock's records, 48 bytes each, by number; null for players, which have none.
    char* records;
};
/// A player has no stock record: its row (addPlayers) and its page are all of it.
/// @return 1.
int registerPlayer(const Record*)
{
    return 1;
}
/// A player's stock record never keeps it from being ready.
/// @return 1.
int playerReady(const Record*, const opxy::platform::Screen*)
{
    return 1;
}
/// Each pool's Registrar, by contract::Pools; pages and extensions have none.
const Registrar kRegistrars[contract::Extensions + 1] = {
    {&sdk_register_engine, &sdk_engine_ready, stock_engine_records},
    {&sdk_register_effect, &sdk_effect_ready, stock_effect_records},
    {&registerPlayer, &playerReady, nullptr}};
/// Registers a slot's record with stock.
/// @param s The slot.
/// @return What Registrar::add gives; 0 for a pool without one.
int registerRecord(const Slot& s)
{
    return kRegistrars[s.pool].add ? kRegistrars[s.pool].add(&s.record) : 0;
}
/// Asks whether a slot's record is in place.
/// @param s The slot.
/// @param screen Its screen, to ask about its page too, or null.
/// @return What Registrar::ready gives; 0 for a pool without one.
int recordReady(const Slot& s, const opxy::platform::Screen* screen)
{
    return kRegistrars[s.pool].ready ? kRegistrars[s.pool].ready(&s.record, screen) : 0;
}
/// The object stock's page table holds for a slot's page.
/// @param k The slot.
/// @return The object, or null.
opxy::screen::Base* pageObject(u32 k)
{ // none for an extension
    return slots[k].page ? stock_screen_slots[slots[k].page] : nullptr;
}
/// Whether a slot's record and page are in place. A page's artwork is there only while it shows
/// (showPage), so it is no part of this.
/// @param k The slot.
/// @return 1 when they are, else 0. The audio processor has no pages, so there the record is
/// enough.
int readyOf(u32 k)
{
    if (k >= slot_count) {
        return 0;
    }
    const Slot& s = slots[k];
    return recordReady(s, nullptr) == 1 && (audio_role || pageObject(k));
}
/// Whether a slot's record is in place, whatever its page.
/// @param k The slot.
/// @return 1 when it is.
int recordReadyOf(u32 k)
{
    return k < slot_count ? recordReady(slots[k], nullptr) : 0;
}
/// The name of a slot's parameter.
/// @param k The slot.
/// @param i The parameter, 0-7.
/// @return Its name, empty past the last.
const char* nameOf(u32 k, u32 i)
{
    if (audio_role || (k < slot_count && !inParts(slots[k]))) {
        return k < slot_count && i < 8 ? labels[k][i] : "";
    }
    const unsigned char* r = parameter(k, i);
    return r ? reinterpret_cast<const char*>(r) : "";
}
/// A saved value as the slot's descriptor has it shown.
/// @param k The slot.
/// @param slot Which saved value: the eight parameters, then the Shift entries.
/// @param value The value.
/// @param text Receives the caption.
/// @return False to leave it to stock.
bool formatOf(u32 k, u32 slot, opxy::i32 value, char* text)
{
    const unsigned char* const d = k < slot_count ? descs[k] : nullptr;
    return d && captionOf(d, desc_bytes[k], slot, value, text);
}
/// readyOf for slot K, as a table's callback.
/// @tparam K The slot.
/// @return 1 when its record and page are in place.
template <u32 K> int slotReady()
{
    return readyOf(K);
}
/// recordReadyOf for slot K, as a table's callback.
/// @tparam K The slot.
/// @return 1 when its record is in place.
template <u32 K> int slotRecordReady()
{
    return recordReadyOf(K);
}
/// nameOf for slot K, as its record's callback.
/// @tparam K The slot.
/// @param i The parameter, 0-7.
/// @return Its name.
template <u32 K> const char* slotName(u32 i)
{
    return nameOf(K, i);
}
/// formatOf for slot K, as its synth controls' callback.
/// @tparam K The slot.
/// @param slot Which saved value.
/// @param value The value.
/// @param text Receives the caption.
/// @return False to leave it to stock.
template <u32 K> bool slotFormat(u32 slot, opxy::i32 value, char* text)
{
    return formatOf(K, slot, value, text);
}
/// Each slot's slotReady.
int (*const kReady[kSlots])() = OPXY_LOAD_EACH(slotReady);
/// Each slot's slotRecordReady, for the LFO row, which the audio processor reads too.
int (*const kRecordReady[kSlots])() = OPXY_LOAD_EACH(slotRecordReady);
/// Each slot's slotName.
const char* (*const kNames[kSlots])(u32) = OPXY_LOAD_EACH(slotName);
/// Each slot's slotFormat.
bool (*const kFormats[kSlots])(u32, opxy::i32, char*) = OPXY_LOAD_EACH(slotFormat);

// BEGIN control rows
/// Each slot's controlResetAt.
const ControlReset kControlResets[kSlots] = OPXY_LOAD_EACH(controlResetAt);
/// Each slot's controlAt.
const ControlRun kControls[kSlots] = OPXY_LOAD_EACH(controlAt);
/// Each slot's controlSaveAt.
const ControlSave kControlSaves[kSlots] = OPXY_LOAD_EACH(controlSaveAt);
/// Each slot's controlLoadAt.
const ControlLoad kControlLoads[kSlots] = OPXY_LOAD_EACH(controlLoadAt);
/// A slot with track control, on the GUI role, once its GUI part is placed: its row in the track
/// control table, as adapters.track_control_row writes a built-in one's. Without its part it
/// does not control (its page says why).
/// @param k The slot.
/// @param o Its placed file.
void addControl(u32 k, const Placed& o)
{
    const unsigned char* d = descs[k];
    const unsigned char* r = d ? descRecord(d, desc_bytes[k], 0, kControlBytes) : nullptr;
    if (!r || o.display || !o.gui.entries[3] || sdk_control_machine_count >= runtime_rows) {
        return;
    }
    const Slot& s = slots[k];
    const u32 saved = get32(r);
    const u32 flags = get32(r + 8);
    const u32 stateBytes = get32(r + 44);
    const u32 stateAlign = get32(r + 48);
    if (saved && (!o.gui.entries[4] || !o.gui.entries[5] || saved > 8192)) {
        return;
    }
    // Its states: a copy per track (16, aux tracks included), or one for a unique machine.
    if (!powerOfTwo(stateAlign, 4, 4096) || stateBytes > 1u << 20) {
        return;
    }
    const u32 stride = (stateBytes + stateAlign - 1) & ~(stateAlign - 1);
    const u32 copies = flags & 1 ? 1 : 16;
    if (!o.controlState || o.controlState % stateAlign || copies * stride > o.controlBytes) {
        return;
    }
    LoadedControl& c = loaded_controls[k];
    c.reset = reinterpret_cast<void (*)(void*)>(static_cast<Address>(o.gui.entries[2]));
    c.control =
        reinterpret_cast<void (*)(void*, const opxy::control::Input*, opxy::control::Overlay*)>(
            static_cast<Address>(o.gui.entries[3]));
    c.save = saved ? reinterpret_cast<u32 (*)(void*, unsigned char*, u32)>(
                         static_cast<Address>(o.gui.entries[4]))
                   : nullptr;
    c.load = saved ? reinterpret_cast<void (*)(void*, const unsigned char*, u32)>(
                         static_cast<Address>(o.gui.entries[5]))
                   : nullptr;
    c.states = atAddress(o.controlState);
    c.stride = stride;
    c.saved = saved;
    ControlMachine& m = runtime_control[sdk_control_machine_count];
    m = ControlMachine();
    m.id = reinterpret_cast<const char*>(static_cast<Address>(s.number));
    m.ready = kReady[k];
    m.reset = kControlResets[k];
    m.control = kControls[k];
    m.name = s.id;
    m.saved_bytes = saved;
    m.save = saved ? kControlSaves[k] : nullptr;
    m.load = saved ? kControlLoads[k] : nullptr;
    m.unique = (flags & 1) != 0;
    m.aux = get32(r + 4);
    m.page = reinterpret_cast<const char*>(static_cast<Address>(s.page));
    for (u32 i = 0; i < 8; ++i) {
        m.defaults[i] = static_cast<opxy::i32>(get32(r + 12 + static_cast<Address>(4 * i)));
    }
    m.shared_lfo = (flags & 2) != 0;
    m.input_notes = (flags & 4) != 0;
    opxy::platform::barrier();
    ++sdk_control_machine_count;
}
// A slot turned off after its row was added (followAudio): its callbacks are the GUI part's code,
// about to be given back, so the project holds what it kept and its row is never ready again. Its
// page stays ready, to say why.
/// The ready callback of a row whose controller isn't in memory.
/// @return 0.
int controlOff()
{
    return 0;
}
/// Turns off a slot's control row, whose callbacks are in the part about to go.
/// @param k The slot.
void stopControl(u32 k)
{
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        if (runtime_control[i].name == slots[k].id) {
            if (sdk_control_stopping) {
                sdk_control_stopping(runtime_control[i]);
            }
            runtime_control[i].ready = &controlOff;
        }
    }
    opxy::platform::barrier();
}

// END control rows

/// Every player's slot in the shared player table, once the plan is read (waiting_players).
void addPlayers()
{
    waiting_count = 0;
    for (u32 k = 0; k < slot_count; ++k) {
        if (slots[k].pool != contract::Players || waiting_count == kPlayerNumbers) {
            continue;
        }
        waitForPlayer(waiting_players[waiting_count], k, kReady[k]);
        opxy::platform::barrier();
        append(&kPlayerRows[waiting_count++], sdk_players, sdk_player_count);
    }
}

/// A registered slot's rows. A slot that did not load keeps its companion row (its numbers)
/// and, on the GUI, its control row (its page explains why).
/// @param k The slot.
/// @param o Its placed file.
/// @param registered Whether its record is registered; nothing is added otherwise.
void addRows(u32 k, const Placed& o, bool registered)
{
    if (!registered || slots[k].pool == contract::Players) {
        return; // a player has its row, and none in a companion
    }
    const Slot& s = slots[k];
    if (!audio_role && inParts(s)) {
        addControl(k, o);
    }
    const char* engine = reinterpret_cast<const char*>(static_cast<Address>(s.number));
    if (companion_count < runtime_rows) {
        CompanionMachine& m = runtime_companions[companion_count++];
        m.number = engine;
        m.page = reinterpret_cast<const char*>(static_cast<Address>(s.page));
        m.effect = s.pool == contract::Effects;
        opxy::platform::barrier();
        m.id = s.id;
    }
    if (!inParts(s)) {
        return; // a machine's come with its record (activateMachine)
    }
    if (o.parameters > opxy::page_controls && sdk_lfo_machine_count < runtime_rows) {
        LfoMachine& l = runtime_lfo[sdk_lfo_machine_count];
        l.id = engine;
        l.ready = kRecordReady[k];
        l.parameters = o.parameters;
        for (u32 i = 0; i < opxy::parameter_slots; ++i) {
            l.controls[i] = i < o.parameters ? o.lfo[i] : 0;
        }
        opxy::platform::barrier();
        ++sdk_lfo_machine_count;
    }
    if (audio_role || sdk_synth_control_count >= runtime_rows) {
        return;
    }
    SynthControls& c = runtime_controls[sdk_synth_control_count];
    c = SynthControls();
    c.id = engine;
    c.ready = kReady[k];
    c.format = kFormats[k];
    const unsigned char* d = descs[k];
    if (d) {
        c.page = (get32(d + 8) & 8) != 0;
        c.hidden_pages = static_cast<u8>(get32(d + 12));
        if (const unsigned char* r =
                descRecord(d, desc_bytes[k], 1, kShiftBytes)) { // a Shift row (SDK 1.13)
            SynthShift& row = shift_rows[k];
            row.count = r[0] <= 8 ? r[0] : 8;
            for (u32 i = 0; i < 8; ++i) {
                row.choices[i] = r[1 + i];
                row.defaults[i] = r[9 + i];
                for (u32 j = 0; j < 15; ++j) {
                    shift_titles[k][i][j] = static_cast<char>(r[20 + 16 * i + j]);
                }
                shift_titles[k][i][15] = 0;
                shift_title_of[k][i] = shift_titles[k][i];
            }
            row.titles = shift_title_of[k];
            c.synth_shift = &row;
        }
    }
    for (u32 i = 0; i < opxy::parameter_slots; ++i) {
        const unsigned char* r = parameter(k, i);
        c.next[i] = static_cast<u8>(r ? r[16] : i);
        c.steps[i] = r ? r[17] : 0;
        if (r && (r[19] & 1)) {
            c.continuous |= 1u << i;
        }
        if (r && (r[19] & 2)) {
            c.absent = static_cast<u8>(c.absent | 1u << i);
        }
    }
    opxy::platform::barrier();
    ++sdk_synth_control_count;
}

/// A machine's own record takes the slot's numbers, name and factory (so its checks find what stock
/// holds) and its rows appear. On the GUI role that is at registration, as a synth's rows do: stock
/// loads the project before the audio role answers, and a kit must be known as one there, or its
/// pads' step locks are dropped. On the audio role it is at activation. A refused machine's rows go
/// again.
/// @param s The machine's slot.
void showRows(Slot& s)
{
    *s.own = s.record;
    if (!s.rows) {
        addMachineRows(*s.made);
    }
    s.rows = true;
}
/// Any slot's rows, before its part goes.
/// @param s The slot.
void hideRows(Slot& s)
{
    if (s.rows) {
        removeMachineRows(*s.made);
    }
    s.rows = false;
    opxy::platform::barrier();
}
/// Both roles: a machine takes its slot's place: its record and rows, and the slot's factory gives
/// its objects. A machine on one of stock's pages shows that one from here on.
/// @param s The slot, whose part is placed.
void activateMachine(Slot& s)
{
    if (s.pool == contract::Players) { // its row gives the part's player from here on
        opxy::platform::barrier();
        s.running = true;
        return;
    }
    if (s.ownPage != s.record.page) {
        s.record.page = s.ownPage;
        reinterpret_cast<u32*>(kRegistrars[s.pool].records +
                               static_cast<Address>(48 * s.number))[3] = value(s.ownPage);
        for (u32 i = 0; i < companion_count; ++i) {
            if (runtime_companions[i].id == s.id) {
                runtime_companions[i].page = s.ownPage;
            }
        }
    }
    showRows(s);
    opxy::platform::barrier();
    s.running = true;
}

/// Both roles publish the same stable record. Temporary relocation data dies with the caller's
/// Placed, before the next slot is read. An off or missing slot keeps its ID as its name.
/// @param k The slot.
/// @param o Set to what was placed.
/// @param ticks Set to the voice ticks it took, 0 for one that is off.
/// @return 0, or the reason it can't run.
u32 prepareSlot(u32 k, Placed& o, u32& ticks)
{
    Slot& s = slots[k];
    const u32 started = sdk_voice_ticks();
    stagesStart();
    u32 reason = s.off;
    if (!reason) {
        Path path;
        modulePath(s.id, path);
        File* file = fileOpen(path, "rb");
        reason = file ? place(s, file, o) : 1;
        if (file) {
            fileClose(file);
        }
    }
    ticks = sdk_voice_ticks() - started;
    if (!reason) {
        __builtin_memcpy(s.name, o.name, sizeof s.name);
        __builtin_memcpy(labels[k], o.labels, sizeof o.labels);
    }
    __builtin_memcpy(s.need, o.need, sizeof s.need);
    s.record.factory = reinterpret_cast<const char*>(kFactories[k]);
    s.record.parameter_name = reinterpret_cast<const char*>(kNames[k]);
    s.record.name = s.name;
    s.record.id = reinterpret_cast<const char*>(static_cast<Address>(s.number));
    s.record.page = reinterpret_cast<const char*>(static_cast<Address>(s.page));
    s.record.flag = reason ? 0 : o.flag;
    return reason;
}

/// GUI publishes the page before the record. Keep failed slots registered so projects keep their
/// IDs.
/// @param k The slot, whose reason and place are set.
/// @param o What preparing it found.
/// @param reason Why it can't run, or 0.
/// @param page Whether its page registered: 1 when it did or has none here.
/// @return The registration's result, at least 1 when stock took it; 0 for an extension; -6 without
/// its page.
int publishSlot(u32 k, const Placed& o, u32 reason, int page = 1)
{
    Slot& s = slots[k];
    if (s.pool == contract::Extensions) { // nothing in stock's tables, on either role
        s.reason = reason;
        return 0;
    }
    const int result = page == 1 ? registerRecord(s) : -6;
    s.registered = result >= 1;
    s.reason = !reason && !s.registered ? 18 : reason;
    if (audio_role && s.reason && s.taken) {
        giveBack(s);
    }
    if (!audio_role && s.made && !s.reason && s.pool != contract::Players) {
        showRows(s);
    }
    addRows(k, o, s.registered);
    return result;
}

/// At a start: prepare and register one slot, log it, and free the part of one that is refused.
/// @param k The slot.
void registerSlot(u32 k)
{
    Slot& s = slots[k];
    Placed o = {};
    u32 ticks;
    const u32 preparedReason = prepareSlot(k, o, ticks);
    const int result = publishSlot(k, o, preparedReason);
    const u32 reason = s.reason;
    u32 at =
        put(put(put(put(put(put(0, "slot ", k), " "), s.id), " "), contract::kPoolNames[s.pool]),
            "=", s.number);
    at = put(at, " page=", s.page);
    if (!reason) {
        at = put(put(put(put(at, " ready ms=", ticks * 328 / 1000), " name="), s.name),
                 " heap=", s.heap);
        at = put(put(put(hex(at, " at=", o.audio.at), " file=", o.fileBytes),
                     " fixups=", o.audio.fixups),
                 " veneers=", o.audio.veneers);
        if (!l2Enabled()) {
            at = put(at, " l2=off"); // the build has no on-chip loader: it runs from RAM
        } else {
            at = s.l2 ? put(at,
                            " l2-bytes=", reinterpret_cast<const ll::Blob*>(atAddress(s.l2))->bytes)
                      : put(at, " l2-none=", s.l2Why);
        }
        at = putStages(at, o.fileBytes);
    } else {
        at = put(at, " failed reason=", reason);
        if (reason == 21 || reason == 27) {
            at = put(put(at, " needs="), o.need);
        }
        if (reason == contract::kConflict) {
            at = put(put(at, " by="), o.need);
        }
        if (reason == kOverBudget) {
            at = put(put(at, " heap="), kHeapNames[budget_over]);
        }
    }
    emit(put(at, result < 0 ? " registered=-" : " registered=",
             result < 0 ? static_cast<u32>(-result) : result));
}

/// The heap the slots hold, for the log's summary line.
/// @return Bytes, on this processor.
u32 heapUsed()
{
    u32 n = 0;
    for (u32 k = 0; k < slot_count; ++k) {
        n += slots[k].heap;
    }
    return n;
}
} // namespace
