/// @file
/// @brief The loader's limits and its slots: one generic row a mod, the same for any machine, and
/// what a processor knows of it.
#pragma once

#include "../runtime/MachineRecord.hpp"
#include "LoadContract.hpp"
#include "LoadStock.hpp"

namespace {
// The interface version this runtime offers (sdk/abi/exports.json): a file loads only when
// its version is exactly this one (no compatibility before 1.0). Its imports name these
// routines by ordinal.
/// @var kAbiMajor
/// The major version of the interface this build offers.
/// @var kAbiMinor
/// Its minor version.
const u32 kAbiMajor = OPXY_LOAD_ABI_MAJOR, kAbiMinor = OPXY_LOAD_ABI_MINOR;
/// How many routines a file's imports can name, by ordinal (kExports).
const u32 kExportCount = sizeof kExports / sizeof kExports[0];
/// @var kSlots
/// The most mods one start plans.
/// @var kLine
/// Bytes in a cache line, the least alignment of a part.
/// @var kMaxFixups
/// The most fix-ups one part may have.
/// @var kMaxImports
/// The most imports one part may have.
const u32 kSlots = OPXY_LOAD_SLOTS, kLine = 32, kMaxFixups = 16384, kMaxImports = 128;
// The heap the start's mods may take in all, on each processor (tooling/loadable/budgets.py
// HEAP_BUDGET, GUI_BUDGET). Each mod counts, in slot order, its audio part's code, data and working
// memory against the audio processor's (its manifest's memory.audio) and its page against the GUI
// processor's (memory.gui: the descriptor, the GUI part and its renderer); from the first one
// past either budget on, every mod stays off (28). A page's artwork is there only while the page
// shows (showPage), so one has kArtworkRoom beside the budget. With full
// memory each processor's budget is FULL_BUDGET. Which layout a base has shows in where its
// module region starts: full memory puts it in SDRAM's first 64 MiB, below all of standard
// memory's stock.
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
/// @var budget_used
/// What the mods count so far against the audio processor's budget, in bytes.
/// @var gui_used
/// And against the GUI processor's.
u32 budget_used, gui_used;
/// The heap whose budget is passed (kAudioHeap, kGuiHeap), or 0.
u32 budget_over; // 0 while both budgets hold; then the heap whose budget the first mod left off
                 // passed
/// @var kAudioHeap
/// The audio processor's heap, in budget_over.
/// @var kGuiHeap
/// The GUI processor's.
const u32 kAudioHeap = 1, kGuiHeap = 2;
/// The heaps' names in the log and the status file, by budget_over.
const char* const kHeapNames[] = {"", "audio", "gui"};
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

namespace contract {
/// A kind of mod this runtime loads (tooling/loadable/xymod.py KINDS): its code in a package's
/// head, its name in the manifest and the pool its number is from. A synth's file has parts of its
/// own around the base's voices and page.
struct Kind;
} // namespace contract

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
const u32 kTaken = 6;
/// What one processor knows of one planned mod. Each processor has its own; the plan sets the ID,
/// numbers and kind.
struct Slot {
    /// The record stock's registry gets for it: name, number, page, factory and flag.
    Record record; // built from the file and state.json's numbers
    /// @var Slot::id
    /// The mod's ID, padded with NULs.
    /// @var Slot::name
    /// Its display name; the start of its ID until the file has been read.
    char id[16], name[16];
    /// @var Slot::number
    /// Its engine, effect or player number.
    /// @var Slot::page
    /// Its screen page number.
    /// @var reason
    /// Why it can't run until the restart, 1-31 (docs/loadable.md), or 0.
    /// @var registered
    /// What registering its record gave: 1 or more once stock has it, else the reason as a
    /// negative number.
    /// @var imports
    /// How many exports its parts import.
    /// @var fixups
    /// How many fix-ups its parts had.
    /// @var bytes
    /// The size of its file.
    u32 number, page, reason, registered, imports, fixups, bytes; // bytes: the file's
    /// The contract::Pools value its number is from.
    u32 pool; // what its number is (contract::Pools)
    /// The kind its installed package's head names; null when the package is missing or its kind
    /// unknown.
    const contract::Kind* kind; // its package's, or null
    /// The plan's outcome for it: nonzero, its file is never read.
    u32 off; // why the start does not load it (22 not enabled, 24 skipped, 25 no modules), else 0
    /// The capability or import a refused file lacks.
    char need[32]; // refused for a missing need or import (21, 27): its name
    /// The CRC-32 its file's head states; the processors compare it.
    u32 crc; // the file's CRC-32
    /// A synth in parts: what the shared voice code keeps for it, else null.
    loaded::Machine*
        machine; // its voice pool and storage (LoadedVoices.hpp), once its audio part is placed
    /// In use on this processor: its factory gives its own objects, and its page shows it.
    loaded::Machine* active; // the machine once activated, else null (silent)
    /// Any other kind (placeMachine): its MachineRecord and its stock record, both in its part, the
    /// factory and page that record came with, and whether it is activated.
    const opxy::platform::MachineRecord* made;
    /// The stock record inside its part, given the slot's numbers, name and factory when its rows
    /// appear (showRows).
    Record* own;
    /// The factory its own record came with, which the slot's factory calls while it is active.
    Factory ownFactory;
    /// The page its own record came with: one of stock's for a machine without a screen of its own.
    const char* ownPage;
    /// A whole machine's rows are in the shared tables; set by showRows, cleared by hideRows.
    bool rows; // its rows are in the shared tables (showRows)
    /// A whole machine is activated, so its own code may be called.
    bool running;
    /// Its audio part: where it is and what was found while placing it.
    Part audio; // the audio part as placed (audio role; GUI role preloading), or the machine's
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
    /// What the on-chip loader said to its blob, an ll::Added value; 0 before it is active.
    u32 l2Added; // sdkL2Add's answer at activation (ll::kAdded: the loader serves it)
    /// @var Slot::counted
    /// Bytes it counts against the audio processor's budget.
    /// @var Slot::countedGui
    /// Bytes it counts against the GUI processor's budget.
    u32 counted,
        countedGui; // the heap it counts against each processor's budget (placeFile), once checked
    // Its content, served from CONT (contentScan): scanned once; its presets/<id>/ files, whether
    // it has aux_presets/, its catalog entry's default parameters (listed:
    // presets/<id>/default.json read, or for a kind without presets the manifest's default_params);
    // its page's artwork (placeFile): file offset, bytes and CRC-32.
    /// @var Slot::scanned
    /// Its manifest has been read, or there was none to read.
    /// @var Slot::presets
    /// How many of its files are presets.
    /// @var Slot::aux
    /// 1 when it has aux presets.
    /// @var Slot::listed
    /// 1 when the engine chooser's list gets an entry for it.
    /// @var Slot::params
    /// Its default parameters in that list, 0-32767; 16384 each when the manifest gives none.
    u32 scanned, presets, aux, listed, params[8];
    /// @var Slot::artAt
    /// Where its page's artwork starts in the file.
    /// @var Slot::artBytes
    /// The artwork's size; 0 when it has none.
    /// @var Slot::artCrc
    /// The CRC-32 the artwork must have when it is read again.
    u32 artAt, artBytes, artCrc;
};
// Every slot's state on this role is in one heap block taken once the start's plan is known
// (slotsTake), slot_count of each: a start with more machines takes more heap, never a
// bigger base. kSlots bounds only the per-slot entry points below, which stock calls without
// a slot argument.
/// The start's slots, in the plan's order; the same on both processors when they read the same
/// files.
Slot* slots;
/// How many slots there are, at most kSlots; 0 until the plan is read.
u32 slot_count;
/// A slot's parameter names on the audio role, from its descriptor at boot (a machine's of any
/// other kind on both roles, from its part).
char (*labels)[8][16];
// Per slot, diagnostics: the L2 watch's last seen and logged answers (l2Watch), the catalog's last
// decision (noteCatalog).
/// @var l2_seen
/// Where the code ran at the last look, plus one; 0 before the first.
/// @var l2_logged
/// What the log has of it.
/// @var catalog_seen
/// The catalog's last logged answer and what it found, packed; 0 before the first.
u32 *l2_seen, *l2_logged, *catalog_seen;

/// This is the audio processor. Set by its first synth-init event (sdkLoaderEvent); the GUI
/// processor keeps false.
bool audio_role;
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

// A slot's factory (audio role). An activated slot gives the part's own voice objects, as a
// built-in synth's factory does: nothing is ever released, so stock never holds an object
// whose memory goes away. A slot that is not active (refused, turned off, or not agreed yet)
// gives the silent object for the voice index: render writes zeros, every other method does
// nothing. Stock keeps one object per voice index (0-255) and asks the factory again before
// each note there (abi-1.2.1.md, synth voices), so one silent object per index, of the
// silent object's size (stock may own its other words).

// BEGIN silent voices
/// The object a voice gets for a slot that isn't active (audio role): it renders silence.
struct Silent {
    /// silent_vtable.
    const void* const* vtable;
    /// Not used by the loader; stock may write these words.
    u32 unused[2];
};
/// One silent object for each of stock's voice indexes, 0-255.
Silent silent[256];
/// Every method but the render: does nothing.
/// @return 0.
int silentMethod(void*, u32, u32)
{
    return 0;
}
/// The render: a block of silence.
/// @param output Receives block_frames zeros.
/// @return 0.
int silentRender(void*, opxy::i32* output, const opxy::i32*)
{
    for (u32 n = 0; n < opxy::block_frames; ++n) {
        output[n] = 0;
    }
    return 0;
}
/// A silent synth or sample engine voice's methods: method 2 renders.
const void* const silent_vtable[11] = {
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentRender), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    opxy::platform::kVoiceDefaultMethod.pointer()};
/// The object stock gets for a slot (audio role): the machine's own when active, else a waiting
/// effect or a silent voice.
/// @param k The slot.
/// @param index The voice index or, for an effect, the address of the send's storage.
/// @param track The note's track, which only a whole machine's factory gets.
/// @return The object.
void* factoryOf(u32 k, u32 index, u32 track)
{
    if (loaded::Machine* const m = k < slot_count ? slots[k].active : nullptr) {
        return loaded::factory(*m, index);
    }
    if (k < slot_count && slots[k].running) {
        return slots[k].ownFactory(index, track);
    }
    Silent& o = silent[index & 255];
    o.vtable = silent_vtable;
    return &o;
}

// END silent voices
/// A slot's factory as stock calls it, with the slot in its type.
/// @tparam K The slot.
/// @param index As factoryOf.
/// @param track As factoryOf.
/// @return As factoryOf.
template <u32 K> void* slotFactory(u32 index, u32 track)
{
    return factoryOf(K, index, track);
}
/// Each slot's factory, for its engine or effect record.
const Factory kFactories[] = OPXY_LOAD_EACH(slotFactory);
static_assert(sizeof kFactories / sizeof kFactories[0] == kSlots, "One factory per slot");

/// @var prepared
/// Audio: the start has read and registered every slot (loadAll).
/// @var decided
/// Whether the audio role has compared the results and activated its slots.
bool prepared, decided;
/// A job of the loader waits for stock's worker or runs on it: set when posted, cleared by the job.
volatile bool job_posted;
/// When this role had prepared its slots, in voice ticks.
u32 prepared_at;
} // namespace
