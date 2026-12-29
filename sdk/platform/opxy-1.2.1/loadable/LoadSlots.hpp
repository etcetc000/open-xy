/// @file
/// @brief The loader's limits and its slots: one generic row a mod, the same for any machine, and
/// what a processor knows of it.
#pragma once

#include "../runtime/Barrier.hpp"
#include "../runtime/MachineRecord.hpp"
#include "../runtime/ModNumbers.hpp"
#include "LoadExtensions.hpp"
#include "LoadStock.hpp"

namespace {
// The interface version this runtime offers (sdk/abi/exports.json): a file loads when its major
// version is this one and its minor is not above this one. Its imports name these routines by
// ordinal.
/// @var kAbiMajor
/// The major version of the interface this build offers.
/// @var kAbiMinor
/// Its minor version.
const u32 kAbiMajor = OPXY_LOAD_ABI_MAJOR, kAbiMinor = OPXY_LOAD_ABI_MINOR;
/// How many routines a file's imports can name, by ordinal (kExports).
const u32 kExportCount = sizeof kExports / sizeof kExports[0];
/// @var kLine
/// Bytes in a cache line, the least alignment of a part.
/// @var kMaxFixups
/// The most fix-ups one part may have.
/// @var kMaxImports
/// The most imports one part may have.
const u32 kLine = 32, kMaxFixups = 16384, kMaxImports = 128;
// The heap the mods loaded at one time may take in all, on each processor
// (tooling/loadable/budgets.py HEAP_BUDGET, GUI_BUDGET). Each counts its audio part's code, data
// and working memory against the audio processor's (its manifest's memory.audio) and its page
// against the GUI processor's (memory.gui: the descriptor, the GUI part and its renderer) while it
// is loaded, and one that would pass the budget is not loaded then (28). A page's artwork is there
// only while the page shows (showPage), so one has kArtworkRoom beside the budget. With full memory
// each processor's budget is FULL_BUDGET. Which layout a base has shows in where its module region
// starts: full memory puts it in SDRAM's first 64 MiB, below all of standard memory's stock.
/// @var kHeapBudget
/// The audio processor's budget with standard memory, in bytes.
/// @var kGuiBudget
/// The GUI processor's budget with standard memory, in bytes, the built-in machines' pages
/// included.
/// @var kFullBudget
/// Each processor's budget with full memory, in bytes.
/// @var kOverBudget
/// The reason a mod is refused that would pass a budget.
const u32 kHeapBudget = OPXY_LOAD_HEAP_BUDGET, kGuiBudget = OPXY_LOAD_GUI_BUDGET,
          kFullBudget = OPXY_LOAD_FULL_BUDGET, kOverBudget = 28;
/// The most heap the showing page's artwork may take, in bytes, beside the budget (parseSvg).
const u32 kArtworkRoom = OPXY_LOAD_ARTWORK_ROOM;
/// How a module region address, divided by 64 MiB, reads with full memory.
const u32 kFirstSdram = 32; // the first 64 MiB of SDRAM, as an address over 64 MiB
/// Whether this base has the full memory layout, told by where its module region starts.
/// @return True with full memory.
bool fullMemory()
{
    return static_cast<u32>(reinterpret_cast<Address>(extensions_reserved_start)) >> 26 ==
           kFirstSdram;
}
/// The audio processor's budget in this base's memory layout.
/// @return Bytes the loaded mods' audio parts may take in all.
u32 heapBudget()
{
    return fullMemory() ? kFullBudget : kHeapBudget;
}
/// The GUI processor's budget in this base's memory layout, less what the built-in machines take.
/// @return Bytes the loaded mods' pages may take in all.
u32 guiBudget()
{
    const u32 total = fullMemory() ? kFullBudget : kGuiBudget;
    return sdk_loader_built_in_gui_bytes < total ? total - sdk_loader_built_in_gui_bytes : 0;
}

/// A placed part: where it is, its entries (addresses), its blocks' addresses and purposes.
struct Part {
    /// @var Part::at
    /// The address of its image; aligned as the part and its blocks ask.
    /// @var Part::end
    /// One past its last block, before any veneers.
    /// @var Part::image
    /// Bytes of code and data from the file, at the start of the part.
    /// @var Part::imports
    /// How many exports it imports.
    /// @var Part::fixups
    /// How many fix-ups were applied to it.
    /// @var Part::veneers
    /// How many calls out of it go through a veneer.
    /// @var Part::entries
    /// The address of each entry point; 0 past the last one it has.
    /// @var Part::blockAt
    /// The address of each zeroed block the file asked for.
    /// @var Part::purposes
    /// What each block is for, as the file's request says (kDisplayState, kControlState).
    /// @var Part::blocks
    /// How many of the blocks it has.
    u32 at, end, image, imports, fixups, veneers, entries[8], blockAt[4], purposes[4], blocks;
};
// One generic slot: the same for any machine.
/// Heap blocks a slot may hold: on the audio role its audio part, voice pool and L2 blob; on the
/// GUI role its descriptor, GUI part and renderer, and with --loadable-preload the audio role's
/// three too.
const u32 kTaken = 7;
/// What one processor knows of one planned mod. Each processor has its own; the plan sets the ID,
/// numbers and kind.
struct Slot {
    /// The record stock's registry gets for it: name, number, page, factory and flag (prepareSlot).
    Record record; // built from the file and state.json's numbers
    /// @var Slot::id
    /// The mod's ID, padded with NULs. Only one that a project names can be longer than a file's.
    /// @var Slot::name
    /// Its display name; the start of its ID until the file has been read.
    char id[opxy::platform::kModIdBytes + 1], name[16];
    /// Its version as its manifest states it, empty until the file has been read.
    char version[24];
    /// @var Slot::number
    /// Its engine, effect or player number (ModNumbers.hpp), or an extension's row in the extension table.
    /// @var Slot::page
    /// Its screen page number, its slot's (ModPages.hpp); 0 for an extension.
    u32 number, page;
    /// GUI: its row in the track control table (putControl), or null when it never had one.
    opxy::platform::ControlMachine* control;
    /// Why it can't run until the restart, 1-31 (docs/loadable.md), or 0.
    u32 reason; // why it can't run this session: found at the start, or by both processors'
                // comparison
    /// Why the last attempt to load it failed, where a later one may succeed (forNow), or 0.
    u32 refused; // why it isn't loaded now, though it is asked for: the next request tries again
    /// The contract::Pools value its number is from; Extensions for an extension.
    u32 pool; // what its number is (contract::Pools)
    /// The kind its installed package's head names; null when the package is missing or its kind
    /// unknown.
    const contract::Kind* kind; // its package's, or null
    /// The plan's outcome for it: nonzero, its file is never read.
    u32 off; // why the start does not load it (22 not enabled, 1 not installed, 24 skipped, 25 no
             // modules), else 0
    /// The capability or import a refused file lacks, or the extension it conflicts with.
    char need[32]; // refused for a missing need or import (21, 27): its name
    /// @var Slot::crc
    /// The CRC-32 its file's head states; the processors compare it, and a later load must match
    /// it.
    /// @var Slot::fileBytes
    /// The size of its file.
    u32 crc, fileBytes; // the file's CRC-32 and bytes, from the start on
    /// A synth in parts: what the shared voice code keeps for it, else null.
    loaded::Machine*
        machine; // its voice pool and storage (LoadedVoices.hpp), once its audio part is placed
    /// A whole machine (placeMachine): its MachineRecord, copied beside its part with the tables it
    /// points to (placedMachine), its stock record in its part, the factory and page that record
    /// came with, and whether it is activated.
    const opxy::platform::MachineRecord* made;
    /// A player's Player, copied beside its record (LoadFile.hpp placedPlayer), else null.
    const opxy::platform::Player* player;
    /// The stock record inside its part, given the slot's numbers, name and factory when its rows
    /// appear (showRows).
    Record* own;
    /// A tape machine's calls, in its part, which then never leaves memory once active; else null.
    const opxy::platform::TapeClient* tape;
    /// The factory its own record came with, which the slot's factory calls while it is active.
    Factory ownFactory;
    /// The page its own record came with: one of stock's for a machine without a screen of its own.
    const char* ownPage;
    /// An extension's record inside its part, or null.
    const opxy::platform::ExtensionRecord*
        extension; // an extension's record, in its part, while it has its row
    /// Stock's registry took its record at the start (publishSlot).
    bool registered;
    /// Its part is in memory and its rows are in the tables. Set last, after what it covers.
    volatile bool placed; // its part is here, and whatever it brings is in place (loadSlot)
    /// GUI: the worker is to load it. Set by ask, cleared by workGui.
    volatile bool asked; // GUI: a project or a track names it, for the worker to load (ask)
    /// GUI: it is off, and the worker gives its memory back once no page or sequencer pass can be
    /// in it (mayGo).
    volatile bool leaving; // GUI: off here, for the worker to give its part back (workGui)
    // Leaving memory (LoadLeaving.hpp), counted in sdk_voice_ticks.
    /// GUI: set when something asks for it, cleared once stock's worker rests and no project is
    /// loading.
    volatile bool coming; // GUI: asked for, and what asked may still be on its way to the project
    /// GUI: a set without it was made, so it waits for the audio processor's answer even if it is
    /// active here.
    bool away; // GUI: wanted no more, so the audio role may not have it
    /// GUI: it has run since the open project was loaded, and stopped (stopGui): what it kept for the
    /// project is its own.
    bool ran;
    /// GUI: a pattern named it, or a track held it, at the last scan (followUse).
    bool used; // GUI: something used it since the last scan that found nothing
    /// @var Slot::usedAt
    /// GUI: when it was last in use, in voice ticks.
    /// @var Slot::left
    /// GUI: the frame count when it went off (went).
    /// @var Slot::leftPass
    /// GUI: stock's count of sequencer passes then.
    u32 usedAt, left, leftPass; // GUI: when something last used it; the frame and the sequencer's
                                // pass it went off in
    /// @var Slot::wanted
    /// Audio: the newest set has it.
    /// @var Slot::quiet
    /// Audio: no voice or send has used it since quietAt (look).
    bool wanted, quiet; // audio: in the newest set; nothing has played it since quietAt
    /// Audio: off with its rows hidden, waiting until its memory can go (leave).
    bool hidden; // audio: off for good, its part still here since hiddenAt
    /// @var Slot::quietAt
    /// Audio: when it became quiet, in voice ticks.
    /// @var Slot::hiddenAt
    /// Audio: when it was hidden, in voice ticks.
    /// @var Slot::hiddenPass
    /// Audio: the count of background ticks then.
    /// @var Slot::hiddenBlock
    /// Audio: the count of audio blocks seen by then.
    u32 quietAt, hiddenAt, hiddenPass, hiddenBlock;
    /// A whole machine's rows are in the shared tables; set by showRows, cleared by hideRows.
    bool rows; // its rows are in the shared tables (showRows)
    /// In use on this processor: its factory gives its own objects, and its page shows it.
    bool active; // in use on this processor, whatever its kind (activate, activateGui)
    /// A whole machine or an extension is activated, so its own code may be called.
    bool running; // the same, for a whole machine or an extension's part alone
    /// Its number is from the effects' pool.
    bool effect; // its number is an effect's: stock calls its factory with a send's storage
    /// @var Slot::taken
    /// How many of the blocks it holds.
    /// @var Slot::heap
    /// Their bytes, with what alignment added.
    u32 taken, heap; // the heap blocks it holds, and their bytes
    /// The heap blocks it holds, in the order it took them.
    void* blocks[kTaken];
    /// The bytes asked for each of them.
    u32 blockBytes[kTaken];
    /// @var Slot::l2
    /// The address of its on-chip loader blob, or 0.
    /// @var Slot::l2Why
    /// Why it has no blob: 1 a malformed record, 2 none in the file, 17 no room.
    u32 l2, l2Why; // the on-chip loader's blob (an ll::Blob in a block it holds), or why none
                   // (l2Prepare)
    /// Its place in the on-chip loader's live table, counted from 1; 0 while it has none there.
    u32 l2Entry; // one-based live table index while this slot is served, else zero
    /// @var Slot::counted
    /// Bytes it counts against the audio processor's budget.
    /// @var Slot::countedGui
    /// Bytes it counts against the GUI processor's budget.
    u32 counted, countedGui; // the heap it counts against each processor's budget while loaded,
                             // once it has been
    // From its file's manifest, read once (readManifest): whether that is all a start needs of the
    // file (headed), its marks; how many presets/<id>/ files CONT has, whether it has aux_presets/,
    // whether the engine list has it, and its default parameters there; on the GUI role the paths
    // of those files, one after the other, an empty one last.
    /// @var Slot::scanned
    /// Its manifest has been read, or there was none to read.
    /// @var Slot::marks
    /// What stock and the SDK ask of a kit or sample engine that isn't loaded (kDrumKnown and
    /// others).
    /// @var Slot::presets
    /// How many of its files are presets.
    /// @var Slot::aux
    /// 1 when it has aux presets.
    /// @var Slot::listed
    /// 1 when the engine chooser's list gets an entry for it.
    /// @var Slot::params
    /// Its default parameters in that list, 0-32767; 16384 each when the manifest gives none.
    u32 scanned, marks, presets, aux, listed, params[8];
    /// @var Slot::playerRoom
    /// A player's: the most its save may write (`player` in its manifest, else the default).
    /// @var Slot::playerExtra
    /// Its extra state's bytes, 0 for none.
    u32 playerRoom, playerExtra;
    /// Its manifest was read and good, so those are what its file states (LoadRooms.hpp).
    bool playerKnown;
    /// GUI: its preset and aux preset paths, each ended by a NUL and the list by an empty one; null
    /// when none.
    char* paths;
    /// GUI: the open presets listing has a real folder of its name, which wins over its package's.
    bool realPresets;
    /// GUI: the last project loaded names it.
    bool named;
    /// GUI: the last scan of the open project that found it in use (followUse).
    u32 foundBy;
    /// For a machine that isn't here: when a project last named it, by missing_asks.
    u32 namedAt;
    /// It is in `live`.
    bool isLive;
    /// Its head and manifest are good, so the start registers it without reading the rest of the
    /// file.
    volatile bool headed;
    // Its page's artwork (placeFile): file offset, bytes and CRC-32.
    /// @var Slot::artAt
    /// Where its page's artwork starts in the file.
    /// @var Slot::artBytes
    /// The artwork's size; 0 when it has none.
    /// @var Slot::artCrc
    /// The CRC-32 the artwork must have when it is read again.
    u32 artAt, artBytes, artCrc;
};
// Once the plan is known, slotsTake allocates slot_count rows in one block.
/// The start's slots, in the plan's order; the same on both processors when they read the same
/// files.
Slot* slots;
/// How many slots there are; 0 until the plan is read. On the GUI role a project adds one for a machine that isn't here
/// (LoadMissing.hpp).
u32 slot_count;
/// How many of them are the plan's, the first ones, in the order of their IDs.
u32 planned_count;
// BEGIN missing slots
/// Slots the GUI role has besides the plan's for the machines of each pool that aren't here: as
/// many as two projects can name, the open one and one on its way. A project has 9 tracks with an
/// engine, 2 with an effect and 8 with a player, and 16 patterns a track; the players part can name
/// another player for each of the 8. Stock's clipboard, which outlives a project, can name one more
/// of each. What tracks keep of players that aren't here needs no slot (PlayerProject.cpp).
const u32 kMissingOf[3] = {2 * 16 * 9 + 1, 2 * 16 * 2 + 1, 2 * (16 * 8 + 8) + 1};
/// All of those.
const u32 kMissingSlots = kMissingOf[0] + kMissingOf[1] + kMissingOf[2];
// END missing slots
/// How many the slot block has room for.
u32 slot_room;
/// The slot blocks' bytes, for the status file and the budget.
u32 slot_block_bytes;
// BEGIN slot lookup
/// The slot with a number.
/// @param pool The contract::Pools value the number is from.
/// @param number An engine, effect or player number.
/// @return Its slot, or slot_count when it is no mod's of that pool.
u32 slotNumbered(u32 pool, u32 number)
{
    const u32 k = number - opxy::platform::kFirstModNumber;
    return k < slot_count && slots[k].pool == pool ? k : slot_count;
}
// END slot lookup
// BEGIN live slots
// Most mods are never used in a session. What is done every frame, tick or load goes over the slots something is going
// on with: every one that is placed, asked for, wanted or on its way out, and none of the rest. A slot joins from any
// task. Only the worker, the lowest one, takes slots out, so its own loops never miss one, and the last one is in its
// new place before the count goes down, so nor does a loop that interrupts it.
/// The slots something is going on with, in no order.
u32* live;
/// How many there are.
volatile u32 live_count;
/// Puts a slot among them, before what it joins for shows.
/// @param k The slot.
void enlist(u32 k)
{
    const opxy::platform::InterruptsMasked masked;
    if (slots[k].isLive) {
        return;
    }
    slots[k].isLive = slots[k].away = true; // the other processor doesn't have it yet
    live[live_count] = k;
    opxy::platform::barrier();
    live_count = live_count + 1;
}
/// Takes out the ones nothing is going on with any more. On the worker.
/// @param wanted What this role wants of each slot, or null where the slot says so itself.
void unlist(const volatile unsigned char* wanted)
{
    for (u32 i = live_count; i-- > 0;) {
        const opxy::platform::InterruptsMasked masked;
        Slot& s = slots[live[i]];
        if (s.placed || s.asked || s.coming || s.leaving || s.active || s.hidden || s.wanted ||
            (wanted && wanted[live[i]])) {
            continue;
        }
        s.isLive = false;
        // The count first: for live[live_count - 1] the compiler adds 0x3fffffff and shifts, which
        // is right only where that wraps around, and the emulator's saturates.
        live_count = live_count - 1;
        live[i] = live[live_count];
    }
}
// END live slots
// BEGIN slot names
/// Orders a slot's ID and another, bytewise.
/// @param own The slot's ID, NUL-padded.
/// @param id The other, not necessarily ended by a NUL.
/// @param length Its characters.
/// @return Below 0, 0 or above 0, as `own` comes before it, is the same or comes after.
int orderOf(const char* own, const char* id, u32 length)
{
    for (u32 i = 0;; ++i) {
        const int c = i < length ? static_cast<unsigned char>(id[i]) : 0;
        const int d = static_cast<unsigned char>(own[i]) - c;
        if (d || !c) {
            return d;
        }
    }
}
/// The plan's slot with an ID.
/// @param id The ID, not necessarily ended by a NUL.
/// @param length Its characters.
/// @return The slot, or planned_count.
u32 slotPlanned(const char* id, u32 length)
{
    u32 low = 0;
    for (u32 high = planned_count; low < high;) {
        const u32 middle = (low + high) / 2;
        const int order = orderOf(slots[middle].id, id, length);
        if (!order) {
            return middle;
        }
        (order < 0 ? low : high) = order < 0 ? middle + 1 : middle;
    }
    return planned_count;
}
/// The slot with an ID.
/// @param pool The contract::Pools value its number is from.
/// @param id The ID, not necessarily ended by a NUL.
/// @param length Its characters.
/// @return The slot, or slot_count when no mod of that pool has it.
u32 slotNamed(u32 pool, const char* id, u32 length)
{
    const u32 planned = slotPlanned(id, length);
    if (planned < planned_count && slots[planned].pool == pool) {
        return planned;
    }
    for (u32 k = planned_count; k < slot_count; ++k) {
        if (slots[k].pool == pool && !orderOf(slots[k].id, id, length)) {
            return k;
        }
    }
    return slot_count;
}
// END slot names
/// Why a slot isn't running: for good this session, or for now.
/// @param s The slot.
/// @return The reason, 1-31, or 0.
u32 why(const Slot& s)
{
    return s.reason ? s.reason : s.refused;
}
/// Whether a load refused for this reason may go well later, as it depends on what else is in
/// memory: a call out of reach, no room, the budget. Any other is the file's own and stands until
/// the restart.
/// @param reason A reason, 1-31.
/// @return True for 15, 17 and 28.
bool forNow(u32 reason)
{
    return reason == 15 || reason == 17 || reason == 28;
}
/// What players' rooms and spilled entries hold on the GUI processor beside what placed slots count
/// (LoadRooms.hpp): counted against its budget as theirs are.
u32 player_rooms_apart;
/// This is the audio processor. Set by its first synth-init event (sdkLoaderEvent); the GUI
/// processor keeps false.
bool audio_role;
// BEGIN heap counts
/// The most the slots' tables may take on a processor. With full memory they have as much for
/// themselves as the loaded mods have. In standard memory they count against the budget, and leave
/// half of it to what is loaded.
/// @return Bytes, the same on both processors, as they are to have the same slots.
u32 tablesRoom()
{
    return fullMemory() ? 16u << 20 : guiBudget() / 2;
}
/// What the slots loaded here count against a processor's budget, on the GUI processor the players'
/// rooms and spilled entries apart from them, and in standard memory this processor's slot tables.
/// @param gui The GUI processor's budget, else the audio processor's.
/// @return Bytes.
u32 countedNow(bool gui)
{
    u32 n = gui ? player_rooms_apart : 0;
    if (!fullMemory() && gui != audio_role) {
        n += slot_block_bytes;
    }
    for (u32 i = 0; i < live_count; ++i) {
        const Slot& s = slots[live[i]];
        if (s.placed) {
            n += gui ? s.countedGui : s.counted;
        }
    }
    return n;
}
// END heap counts
/// A slot's parameter names, from its descriptor or its part at the start.
/// By slot and parameter, NUL-ended.
char (*labels)[8][16];

/// --loadable-preload (a development build, for the benchmark): the GUI role, where the
/// benchmark runs, places every enabled machine's audio part too, at its screen initializer.
const bool kPreload = OPXY_LOAD_PRELOAD;
/// The build links the on-chip loader (l2_loader): sdk_loader_l2 is 1, so the audio role reads L2PL
/// and adds the blob at activation.
/// @return True when the build has the on-chip loader.
bool l2Enabled()
{
    return sdk_loader_l2 != 0;
}
/// How often the audio processor's synth initializer has run; only its first run loads.
u32 audio_inits;
/// A voice object's render method: the object, a block of output, its parameters.
using Render = int (*)(void*, opxy::i32*, const opxy::i32*);
/// Any other voice object method: the object and two words.
using Method = int (*)(void*, u32, u32);
/// An address from a method table or a part, as a function to call.
/// @tparam F The function pointer type.
/// @param entry The address.
/// @return The function there.
template <class F> F function(const void* entry)
{
    return reinterpret_cast<F>(const_cast<void*>(entry));
}

/// @var prepared
/// Audio: the start has read and registered every slot (loadAll).
/// @var agreed
/// Audio: the GUI processor's first set is here (firstSet).
bool prepared, agreed;
/// A job of the loader waits for stock's worker or runs on it: set when posted, cleared by the job.
volatile bool job_posted;
/// A slot changed after this processor last wrote its status file.
volatile bool status_due; // a slot changed since the status file was written
} // namespace
