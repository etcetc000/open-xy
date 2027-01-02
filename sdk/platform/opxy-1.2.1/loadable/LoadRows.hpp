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
#include "../runtime/CodeCache.hpp"
#include "../runtime/MachineRecord.hpp"
#include "../runtime/ModNumbers.hpp"
#include "../runtime/Registration.hpp"
#include "../sample/SampleMachines.hpp"
#include "../synth/Lfo.hpp"
#include "../synth/SynthControls.hpp"
#include "../synth/TrackStage.hpp"
#include "../track/TrackControl.hpp"
#include "LoadBytes.hpp"
#include "LoadDescriptor.hpp"
#include "LoadPart.hpp"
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
// companions (both). A start with no slots keeps startup's tables.
//
// Readers on other tasks and in the audio interrupt take no lock, so a row never moves. A new one
// takes the first free place, or one at the end, and is in place before its first word (its number
// or method table) shows it. One that goes has that word made kEmptyRow, which matches nothing
// (hideRows). Its other words stay, for a reader that had found it, until no reader can be at it:
// only then is its place free (freeRows), and the count goes down past the free places at the end,
// so a search is as long as what is loaded. The rows for players, controllers and companions are
// for good: others keep pointers to them or their places.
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
/// A table whose rows come and go. An owner for each place follows the rows.
struct RowTable {
    /// The SDK's pointer to the table.
    const void** rows;
    /// The SDK's count of its rows, hidden and free places included.
    u32* count;
    /// @var RowTable::bytes
    /// The bytes in one row.
    /// @var RowTable::member
    /// The offset in a MachineRecord of the pointer to the machine's row for this table.
    u32 bytes, member; // a row's; where a MachineRecord points to its machine's
    /// The places it has in the slot block; 0 while it is startup's own, which no row is added to.
    u32 room; // the places it has here; 0 while it is startup's
};
/// One RowTable, from the names of the MachineRecord member, the SDK's table and its count.
/// @param row The MachineRecord member that points to a machine's row.
/// @param table The SDK's pointer to the table.
/// @param count The SDK's count of its rows.
#define OPXY_LOAD_TABLE(row, table, count)                                                         \
    {reinterpret_cast<const void**>(&(table)), &(count), sizeof *(table),                          \
     __builtin_offsetof(opxy::platform::MachineRecord, row), 0}
/// Every table whose rows come and go. The two any synth has come first.
RowTable row_tables[] = {
    OPXY_LOAD_TABLE(controls, sdk_synth_controls, sdk_synth_control_count),
    OPXY_LOAD_TABLE(lfo, sdk_lfo_machines, sdk_lfo_machine_count),
    OPXY_LOAD_TABLE(sample, sdk_sample_machines, sdk_sample_machine_count),
    OPXY_LOAD_TABLE(drum, sdk_drum_machines, sdk_drum_machine_count),
    OPXY_LOAD_TABLE(model_edit, sdk_drum_model_edits, sdk_drum_model_edit_count),
    OPXY_LOAD_TABLE(kit, sdk_drum_kits, sdk_drum_kit_count),
    OPXY_LOAD_TABLE(send, sdk_drum_send_kits, sdk_drum_send_kit_count),
    OPXY_LOAD_TABLE(stage, sdk_track_stages, sdk_track_stage_count),
    OPXY_LOAD_TABLE(audio, sdk_audio_owners, sdk_audio_owner_count)};
#undef OPXY_LOAD_TABLE
// A row's key is its first word.
static_assert(!(__builtin_offsetof(SynthControls, id) | __builtin_offsetof(LfoMachine, id) |
                __builtin_offsetof(opxy::platform::SampleMachine, engine_id) |
                __builtin_offsetof(opxy::platform::DrumMachine, id) |
                __builtin_offsetof(opxy::platform::DrumModelEdit, id) |
                __builtin_offsetof(opxy::platform::DrumKit, id) |
                __builtin_offsetof(opxy::platform::DrumSendKit, vtable) |
                __builtin_offsetof(opxy::platform::track_stage::Stage, engine) |
                __builtin_offsetof(opxy::platform::telemetry::Owner, number)),
              "row_key");
/// @var kControlsTable
/// The synth controls' place in row_tables.
/// @var kLfoTable
/// The LFO destinations' place in it.
/// @var kSynthTables
/// How many tables any synth has rows in.
const u32 kControlsTable = 0, kLfoTable = 1,
          kSynthTables = 2; // any synth's; the others are for whole machines
/// A row's address.
/// @param t The table.
/// @param i Its place; one past the last gives the table's end.
/// @return Where it is.
u8* rowAt(const RowTable& t, u32 i)
{
    return static_cast<u8*>(const_cast<void*>(*t.rows)) + static_cast<Address>(t.bytes * i);
}
/// Slot plus one. Zero marks a place with no loader owner.
using RowOwner = opxy::u16;
/// The owners after a table's rows, one per place.
/// @param t A table in the slot block.
/// @return The first of them.
RowOwner* rowOwners(const RowTable& t)
{
    return reinterpret_cast<RowOwner*>(rowAt(t, t.room));
}
/// A row's first word, by which a search finds it.
/// @param t The table.
/// @param i The row's place.
/// @return The word, to read or write.
Address& rowKey(const RowTable& t, u32 i)
{
    return *reinterpret_cast<Address*>(rowAt(t, i));
}
/// What a table takes in the slot block: rows, owners and what aligns the end.
/// @param t The table.
/// @param room How many places it is to have.
/// @return Bytes, a multiple of 8.
u32 tableBytes(const RowTable& t, u32 room)
{
    return alignUp((t.bytes + sizeof(RowOwner)) * room, 8);
}
// The room for `more` whole machines' rows, players' included; the tables, moved there.
/// What the tables only whole machines and players need take in the slot block, the players'
/// included.
/// @param more How many whole machines and players the plan has.
/// @return Bytes; 0 when it has none.
u32 machineTableBytes(u32 more)
{
    if (!more) {
        return 0;
    }
    u32 bytes = (sdk_player_count + more) * sizeof *sdk_players;
    for (u32 i = kSynthTables; i < sizeof row_tables / sizeof *row_tables; ++i) {
        bytes += tableBytes(row_tables[i], *row_tables[i].count + more);
    }
    return bytes;
}
/// Moves a table that tracks owners into zeroed slot storage and publishes it there.
/// @param at Where it goes; moved past it.
/// @param t The table.
/// @param room How many places it is to have; at least its rows.
void extend(u8*& at, RowTable& t, u32 room)
{
    __builtin_memcpy(at, *t.rows, static_cast<Address>(t.bytes) * *t.count);
    opxy::platform::barrier();
    *t.rows = at;
    t.room = room;
    opxy::platform::barrier();
    at += tableBytes(t, room);
}
/// Moves the whole machines' tables and the players' to the slot block, once a start.
/// @param at The machineTableBytes for the same `more`.
/// @param more How many whole machines and players the plan has; with none the tables stay.
void machineTablesStart(u8* at, u32 more)
{
    if (!more) {
        return;
    }
    for (u32 i = kSynthTables; i < sizeof row_tables / sizeof *row_tables; ++i) {
        extend(at, row_tables[i], *row_tables[i].count + more);
    }
    extend(at, sdk_players, sdk_player_count, sdk_player_count + more);
}
/// Puts a row in a table's first free place, its first word last, so a search finds it whole.
/// Without a free place it is left out.
/// @param t The table.
/// @param k The slot whose row it is.
/// @param row The row, copied; null for none.
void addRow(const RowTable& t, u32 k, const void* row)
{
    if (!row || !t.room) {
        return;
    }
    u32 i = 0;
    while (i < *t.count && (rowOwners(t)[i] || rowKey(t, i) != opxy::platform::kEmptyRow)) {
        ++i;
    }
    if (i >= t.room) {
        return;
    }
    __builtin_memcpy(rowAt(t, i) + sizeof(Address), static_cast<const u8*>(row) + sizeof(Address),
                     t.bytes - sizeof(Address));
    rowOwners(t)[i] = static_cast<RowOwner>(k + 1);
    opxy::platform::barrier();
    rowKey(t, i) = *static_cast<const Address*>(row);
    opxy::platform::barrier();
    if (i == *t.count) {
        ++*t.count;
    }
}
/// Makes a slot's rows match nothing. Their places stay taken, for a reader that had found one.
/// @param k The slot.
void hideRows(u32 k)
{
    for (const RowTable& t : row_tables) {
        for (u32 i = 0; t.room && i < *t.count; ++i) {
            if (rowOwners(t)[i] == k + 1) {
                rowKey(t, i) = opxy::platform::kEmptyRow;
            }
        }
    }
    opxy::platform::barrier();
}
/// Frees the places of a slot's hidden rows, once no reader can be at them, and shortens each
/// table.
/// @param k The slot.
void freeRows(u32 k)
{
    for (const RowTable& t : row_tables) {
        if (!t.room) {
            continue;
        }
        for (u32 i = 0; i < *t.count; ++i) {
            if (rowOwners(t)[i] == k + 1) {
                rowOwners(t)[i] = 0;
            }
        }
        while (*t.count && !rowOwners(t)[*t.count - 1] &&
               rowKey(t, *t.count - 1) == opxy::platform::kEmptyRow) {
            --*t.count;
        }
    }
}
/// A whole machine's rows, from its record. They point into its part.
/// @param k The machine's slot.
/// @param m Its record.
void addMachineRows(u32 k, const opxy::platform::MachineRecord& m)
{
    for (const RowTable& t : row_tables) {
        addRow(t, k,
               *reinterpret_cast<const void* const*>(reinterpret_cast<const u8*>(&m) + t.member));
    }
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
/// Moves the tables every synth may need to the slot block.
/// @param at Where they go: zeroed, with room for `rows` places in each.
/// @param rows What tableRows gave.
void tablesStart(u8* at, u32 rows)
{
    runtime_rows = rows;
    for (u32 i = 0; i < kSynthTables; ++i) {
        extend(at, row_tables[i], rows);
    }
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
/// A slot's track control as it is now, for the worker: the main task may stop it meanwhile
/// (followAudio), and only the worker frees its part, so a copy stays good for the whole call.
/// @param k The slot.
/// @return The copy.
LoadedControl loadedControl(u32 k)
{
    const opxy::platform::InterruptsMasked masked;
    return loaded_controls[k];
}
/// A whole machine's own row, in its part. A slot that holds neither has callbacks that do nothing.
/// @param k The slot.
/// @return The row, or null for any other slot.
const ControlMachine* wholeControl(u32 k)
{
    return slots[k].made ? slots[k].made->control : nullptr;
}
// Only the slot index varies. Keep the state lookup and callback call out of the per-slot thunks.
/// Resets one copy of a slot's controller.
/// @param k The slot.
/// @param copy The copy: the track, or 0 for a unique machine.
void controlResetFor(u32 k, u32 copy)
{
    if (const ControlMachine* const m = wholeControl(k)) {
        return m->reset(copy);
    }
    const LoadedControl& c = loaded_controls[k];
    if (c.control) {
        c.reset(c.states + static_cast<Address>(c.stride * copy));
    }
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
    if (const ControlMachine* const m = wholeControl(k)) {
        return m->control(copy, input, overlay);
    }
    const LoadedControl& c = loaded_controls[k];
    if (c.control) {
        c.control(c.states + static_cast<Address>(c.stride * copy), input, overlay);
    }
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
    if (const ControlMachine* const m = wholeControl(k)) {
        return m->save(data);
    }
    const LoadedControl c = loadedControl(k);
    if (!c.save) {
        return 0;
    }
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
    if (const ControlMachine* const m = wholeControl(k)) {
        return m->load(data, bytes);
    }
    const LoadedControl c = loadedControl(k);
    if (c.load) {
        c.load(c.states, data, bytes);
    }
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
/// A slot's own screen object. GUI only.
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
/// The object that each slot's page number stands for (ModPages.hpp), null until it registers. GUI only.
char** page_objects;
/// What registers each slot's page: its object, size, method table, artwork and constructor. GUI
/// only.
opxy::platform::Screen* screens;
/// The generic page's artwork file, which the base itself holds.
const char kAsset[] = OPXY_LOAD_ASSET;
/// What a page says for each reason a mod can't run (tooling/loadable/xymod.py MESSAGES).
const char* const kMessages[64] = {OPXY_LOAD_MESSAGES};
/// Each reason's name in the status files' "why".
const char* const kWhy[64] = {
    OPXY_LOAD_WHY}; // tooling/loadable/xymod.py WHY: the status files' reason names
/// Why a slot shows the generic page instead of its own, by Placed::display, for the log.
const char* const kDisplayReasons[64] = {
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
/// Stock's registry of each pool's numbers: the SDK's checked registration and check.
struct Registrar {
    /// Registers a record: 1 added, 2 already there, less than 1 refused.
    int (*add)(const Record*);
    /// Whether the record, and its page when a screen is given, are in place: 1 when they are.
    int (*ready)(const Record*, const opxy::platform::Screen*);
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
    {&sdk_register_engine, &sdk_engine_ready},
    {&sdk_register_effect, &sdk_effect_ready},
    {&registerPlayer, &playerReady}};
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
/// The object of a slot's page: the slot's own or its machine's.
/// @param k The slot.
/// @return The object, or null: none for an extension.
opxy::screen::Base* pageObject(u32 k)
{
    return reinterpret_cast<opxy::screen::Base*>(page_objects[k]);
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
    return k < slot_count && i < 8 ? labels[k][i] : "";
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
// A slot's row in the track control table, for good: TrackControl.cpp keeps pointers to rows, and
// the chooser and checkpoints their places. Its callbacks are the slot's (control entries), so it
// holds nothing of the part's, and it is ready only while the part is there.
/// The ready callback of a row whose controller isn't in memory.
/// @return 0.
int controlOff()
{
    return 0;
}
/// Finds a slot's row in the track control table.
/// @param k The slot.
/// @return The row, or null when it never had one.
ControlMachine* controlRow(u32 k)
{
    for (u32 i = 0; runtime_rows && i < sdk_control_machine_count; ++i) {
        if (runtime_control[i].name == slots[k].id) {
            return &runtime_control[i];
        }
    }
    return nullptr;
}
/// Writes a slot's row in the track control table, in the place it had, else at the end. Its ready
/// callback is set last.
/// @param k The slot.
/// @param row The row; its name and callbacks are filled in here.
void putControl(u32 k, ControlMachine row)
{
    ControlMachine* to = controlRow(k);
    const bool added = !to;
    if (added && sdk_control_machine_count >= runtime_rows) {
        return;
    }
    if (added) {
        to = &runtime_control[sdk_control_machine_count];
    }
    row.name = slots[k].id;
    row.ready = &controlOff;
    row.reset = kControlResets[k];
    row.control = kControls[k];
    row.save = row.saved_bytes ? kControlSaves[k] : nullptr;
    row.load = row.saved_bytes ? kControlLoads[k] : nullptr;
    *to = row;
    opxy::platform::barrier();
    if (added) {
        ++sdk_control_machine_count;
    }
    if (sdk_control_starting) {
        sdk_control_starting(*to); // before the first save that could ask it
    }
    to->ready = kReady[k];
}
/// A slot with track control, on the GUI role, once its GUI part is placed: its row in the track
/// control table, as adapters.track_control_row writes a built-in one's. Without its part it
/// does not control (its page says why).
/// @param k The slot.
/// @param o Its placed file.
void addControl(u32 k, const Placed& o)
{
    const unsigned char* d = descs[k];
    const unsigned char* r = d ? descRecord(d, desc_bytes[k], 0, kControlBytes) : nullptr;
    if (!r || o.display || !o.gui.entries[3]) {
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
    ControlMachine m = ControlMachine();
    m.id = reinterpret_cast<const char*>(static_cast<Address>(s.number));
    m.saved_bytes = saved;
    m.unique = (flags & 1) != 0;
    m.aux = get32(r + 4);
    m.page = reinterpret_cast<const char*>(static_cast<Address>(s.page));
    for (u32 i = 0; i < 8; ++i) {
        m.defaults[i] = static_cast<opxy::i32>(get32(r + 12 + static_cast<Address>(4 * i)));
    }
    m.shared_lfo = (flags & 2) != 0;
    m.input_notes = (flags & 4) != 0;
    putControl(k, m);
}
/// A slot whose part is about to go: the project holds what its controller kept, and its row stays
/// without it.
/// @param k The slot.
void stopControl(u32 k)
{
    ControlMachine* const row = controlRow(k);
    if (!row || row->ready == &controlOff) {
        return;
    }
    if (sdk_control_stopping) {
        sdk_control_stopping(*row);
    }
    row->ready = &controlOff;
    { // a save on the worker copies it (loadedControl)
        const opxy::platform::InterruptsMasked masked;
        loaded_controls[k] = LoadedControl();
    }
    opxy::platform::barrier();
}

// END control rows

/// Gives a player's slot its row in the shared player table, for good.
/// @param k The slot.
void addPlayer(u32 k)
{
    waitForPlayer(k, kReady[k]);
    opxy::platform::barrier();
    const_cast<opxy::platform::PlayerEntry*>(sdk_players)[sdk_player_count] = {kPlayerRows[k]};
    opxy::platform::barrier();
    ++sdk_player_count;
}

// Stock's record for each slot, whose number is its place there (ModNumbers.hpp). They are there before the slots
// register, and for the slots nothing has yet: whatever number a project holds, stock finds silence and a page.

// BEGIN records
/// Stock's record of an engine or effect, as its registrar writes it.
struct ModRecord {
    /// @var ModRecord::factory
    /// The slot's factory.
    /// @var ModRecord::parameterName
    /// What gives its parameters' names.
    /// @var ModRecord::flag
    /// 1 for a kit or sample engine.
    /// @var ModRecord::page
    /// Its page number.
    u32 factory, parameterName, flag, page;
    /// Its name.
    char name[32];
};
static_assert(sizeof(ModRecord) == 48, "Stock's record");
/// Each slot's, then the one for every number past them; in the slot block.
ModRecord* mod_records;
/// The last one until there is a slot block, and for good without one.
ModRecord no_slot_record;
/// Fills in the records and gives them to stock.
/// @param rows Room for one more than there are slots.
void startRecords(ModRecord* rows)
{
    mod_records = rows;
    for (u32 k = 0; k <= slot_room; ++k) {
        const bool slot = k < slot_room;
        ModRecord& r = rows[k];
        r = {};
        r.factory = value(reinterpret_cast<const char*>(slot ? kFactories[k] : &slotFactory<kSlots>));
        r.parameterName = value(reinterpret_cast<const char*>(slot ? kNames[k] : &slotName<kSlots>));
        r.page = slot ? slots[k].page : 1;
        r.name[0] = '-';
    }
    opxy::platform::barrier();
    sdk_mod_records = reinterpret_cast<const char*>(rows);
    opxy::platform::barrier(); // never more records than the ones at hand hold
    sdk_mod_record_count = slot_room;
}

// END records

/// A registered slot's companion row, loaded or not (its numbers). A player has none.
/// @param s The slot.
void addCompanion(const Slot& s)
{
    if (s.pool == contract::Players || companion_count >= runtime_rows) {
        return;
    }
    CompanionMachine& m = runtime_companions[companion_count++];
    m.number = reinterpret_cast<const char*>(static_cast<Address>(s.number));
    m.page = reinterpret_cast<const char*>(static_cast<Address>(s.page));
    m.effect = s.pool == contract::Effects;
    opxy::platform::barrier();
    m.id = s.id;
}
/// A loaded synth's rows, from its descriptor. A machine's come with its record (showRows).
/// @param k The slot.
/// @param o Its placed file.
void addRows(u32 k, const Placed& o)
{
    const Slot& s = slots[k];
    if (!inParts(s)) {
        return;
    }
    if (!audio_role) {
        addControl(k, o);
    }
    const char* engine = reinterpret_cast<const char*>(static_cast<Address>(s.number));
    if (o.parameters > opxy::page_controls) {
        LfoMachine l;
        l.id = engine;
        l.ready = kRecordReady[k];
        l.parameters = o.parameters;
        for (u32 i = 0; i < opxy::parameter_slots; ++i) {
            l.controls[i] = i < o.parameters ? o.lfo[i] : 0;
        }
        addRow(row_tables[kLfoTable], k, &l);
    }
    if (audio_role) {
        return;
    }
    SynthControls c = SynthControls();
    c.id = engine;
    c.ready = kReady[k];
    c.format = kFormats[k];
    const unsigned char* d = descs[k];
    if (d) {
        c.page = (get32(d + 8) & 8) != 0;
        c.hidden_pages = static_cast<u8>(get32(d + 12));
        if (const unsigned char* r =
                descRecord(d, desc_bytes[k], 1, kShiftBytes)) { // a Shift row (SDK 1.13)
            SynthShift& row = shift_rows[k];                    // the same words at every load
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
    addRow(row_tables[kControlsTable], k, &c);
}

/// A machine's own record takes the slot's numbers, name and factory (so its checks find what stock
/// holds) and its rows appear. On the GUI role that is as soon as it is loaded, as a synth's rows
/// do: stock checks a project as soon as its mods are loaded, whether or not the audio role has
/// them yet. On the audio role it is at activation. A refused machine's rows go again.
/// @param s The machine's slot.
void showRows(Slot& s)
{
    const u32 k = &s - slots;
    *s.own = s.record;
    if (!s.rows) {
        addMachineRows(k, *s.made);
    }
    if (!s.rows && !audio_role && s.made->control) {
        putControl(k, *s.made->control);
    }
    s.rows = true;
    if (audio_role) {
        sdk_track_stages_changed();
    }
}
/// Any slot's rows, before its part goes.
/// @param s The slot.
void hideRows(Slot& s)
{
    const u32 k = &s - slots;
    if (!audio_role) {
        stopControl(k);
    }
    hideRows(k);
    if (audio_role) {
        sdk_track_stages_changed();
    }
    s.rows = false;
}
} // namespace
