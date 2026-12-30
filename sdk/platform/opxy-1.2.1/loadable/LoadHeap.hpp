/// @file
/// @brief The slots' memory from stock's application heap, given back with all that points into it,
/// and the changes to stock's code that come and go with an extension.
#pragma once

#ifdef OPXY_MULTI_LFO
#include "../extension/MultiLfo.hpp"
#endif
#include "../runtime/CodeCache.hpp"
#include "../runtime/GrownList.hpp"
#include "../runtime/SharedPool.hpp"
#include "LoadBytes.hpp"
#include "LoadExtensions.hpp"
#include "LoadSites.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// ---- Heap residency: each slot's blocks come from stock's application heap ----
// The bounded allocation sample analysis and heap voices use (VoiceHeap.hpp): the heap's
// mutex, then its pool, null on exhaustion instead of stock's fatal error reporter; stock's
// free gives a block back. Stock creates the heap on its first malloc (8d4d0380); before
// that its mutex word is 0 and nothing is taken. With full memory samples share this heap
// and leave the OS its guarantee (SharedPool.cpp): every block is then counted as stock's
// own are, and those the mods keep (heapKeep) and what stock keeps of their pages
// (heapHold) are counted again as theirs, so samples leave them besides the guarantee; a mod's
// come from the high end of the largest free piece (sdkPoolLoadedMalloc). Each
// slot keeps what it took (at most kTaken blocks), so it gives back exactly that.
// Never called from an audio callback.
/// Stock's application heap: a word with its mutex, then one with its pool.
const u32 kHeap = 0x08036aa4;
/// Read a word of memory that stock may change.
/// @param at Its address.
/// @return The word.
u32 heapWord(u32 at)
{
    return *reinterpret_cast<const volatile u32*>(static_cast<Address>(at));
}
/// Take the heap's mutex, however long that takes.
void heapLock()
{
    stock<void(u32, opxy::i32)>(OPXY_STOCK(8c03e6f4))(heapWord(kHeap), -1);
}
/// Give the heap's mutex back.
void heapUnlock()
{
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(heapWord(kHeap), 0, 0, 0);
}
/// Take a block from stock's application heap.
/// @param bytes Its size.
/// @param keep Whether a mod keeps it: with full memory it is then counted as the mods'
/// (loadedUsed).
/// @return The block, or null when there is no room or no heap yet.
void* heapBlock(u32 bytes, bool keep)
{
    if (!heapWord(kHeap)) {
        return nullptr;
    }
    void* block;
    heapLock();
    if (fullMemory()) {
        block = (keep ? sdkPoolLoadedMalloc : sdkPoolHMalloc)(
            reinterpret_cast<void*>(static_cast<Address>(heapWord(kHeap + 4))), bytes);
    } else {
        block = stock<void*(u32, u32)>(OPXY_STOCK(8c048788))(heapWord(kHeap + 4), bytes);
    }
    heapUnlock();
    return block;
}
/// Take a temporary block, for heapGive.
/// @param bytes Its size.
/// @return The block, or null.
void* heapTake(u32 bytes)
{
    return heapBlock(bytes, false);
}
/// Take a block a mod keeps, for heapGiveKept.
/// @param bytes Its size.
/// @return The block, or null.
void* heapKeep(u32 bytes)
{
    return heapBlock(bytes, true);
}
/// With full memory, count bytes stock itself takes for a mod, such as its page's artwork, as the
/// mods'.
/// @param bytes How many; a negative count, wrapped, takes them off again.
void heapHold(u32 bytes)
{
    if (!fullMemory() || !heapWord(kHeap)) {
        return;
    }
    heapLock();
    sdk_pool_state.loadedUsed += bytes;
    heapUnlock();
}
/// Give back a block from heapTake.
/// @param block The block.
void heapGive(void* block)
{
    stock<void(void*)>(OPXY_STOCK(8d4d2910))(block);
}
/// Give back a block from heapKeep, and take it off the mods' count.
/// @param block The block.
void heapGiveKept(void* block)
{
    if (fullMemory()) {
        heapHold(0 - opxy::platform::poolBlockBytes(block));
    }
    heapGive(block);
}
} // namespace

// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void* sdkLoaderMemory(void* old, opxy::u32 bytes)
{
    if (old) {
        heapGiveKept(old);
    }
    return bytes ? heapKeep(bytes) : nullptr;
}

namespace {
/// A block for slot k of `bytes` at `align` (a power of two): its aligned address, or 0 when the
/// heap refuses (or the slot holds kTaken blocks).
/// @param s The slot.
/// @param bytes The size asked for.
/// @param align The alignment, a power of two.
/// @return The address, or 0.
u32 take(Slot& s, u32 bytes, u32 align)
{
    if (s.taken == kTaken || bytes > (1u << 30)) {
        return 0;
    }
    void* const block = heapKeep(bytes + align - 1);
    if (!block) {
        return 0;
    }
    s.blockBytes[s.taken] = bytes + align - 1;
    s.blocks[s.taken++] = block;
    s.heap += bytes + align - 1;
    return alignUp(static_cast<u32>(reinterpret_cast<Address>(block)), align);
}
/// Development (--loadable-leave): what a slot gives back is filled with an instruction the
/// processor doesn't have, so a late call into it stops the run.
const bool kFill = OPXY_LOAD_FILL;
/// Overwrite a block with that instruction, in memory and in the instruction cache.
/// @param block The block.
/// @param bytes Its size.
void fill(void* block, u32 bytes)
{
    const u32 first = alignUp(static_cast<u32>(reinterpret_cast<Address>(block)), 4);
    const u32 end = first + (bytes & ~3u) - 4;
    for (u32 at = first; at < end; at += 4) {
        *reinterpret_cast<volatile u32*>(static_cast<Address>(at)) = 0x00010001;
    }
    sdkLoaderSync(first, end);
}
/// Gives back slot s's newest block; every block it took (giveBack).
/// @param s The slot, which has at least one.
void giveLast(Slot& s)
{
    --s.taken;
    if (kFill) {
        fill(s.blocks[s.taken], s.blockBytes[s.taken]);
    }
    heapGiveKept(s.blocks[s.taken]);
    s.heap -= s.blockBytes[s.taken];
}

/// The sites in stock's code this processor has switched on, a bit each in the order of `sites`.
u32 sites_written;
/// On, what the extensions this processor holds ask for; off, whatever else was switched on. Long
/// samples from the moment the file is placed, before stock reads the first project; the Brain only
/// while the extension runs, on the GUI processor, whose main loop alone plays the aux tracks.
/// Rewriting stock's code while it runs is safe here: a processor has one core and its own copy of
/// the code, and nothing of it runs while interrupts are masked. A site is one whole instruction
/// (tests/test_loadable_sites.py), so an interrupted thread is before it or past it, never inside,
/// and fetches it afresh once it is published.
void switchSites()
{
    u32 wanted = 0;
    for (u32 k = 0; k < slot_count; ++k) {
        if (const auto* const e = slots[k].extension) {
            wanted |= e->sites & (slots[k].running && !audio_role ? ~0u : kSitesPlaced);
        }
    }
    const opxy::platform::InterruptsMasked masked;
    contract::sitesSet(sites, sizeof sites / sizeof *sites, wanted, sites_written,
                       [](const unsigned char* at, u32 bytes) {
                           const u32 first = static_cast<u32>(reinterpret_cast<Address>(at));
                           opxy::platform::publishCode(first, first + bytes);
                       });
}
/// Take a slot's rows out of the shared tables (LoadRows.hpp).
/// @param s The slot.
void hideRows(Slot& s);
/// Free the places of a slot's hidden rows for another's (LoadRows.hpp).
/// @param k The slot.
void freeRows(u32 k);
/// Drop the GUI processor's pointers to a slot's descriptor and display record (LoadPages.hpp).
/// @param k The slot.
void forgetPage(u32 k);
/// Give back everything a slot took: its rows, its extension's row and changed sites, and every
/// heap block. Nothing may run its part any more: an extension whose callbacks run keeps
/// everything.
/// @param s The slot, which can be loaded again.
void giveBack(Slot& s)
{
    if (s.extension && !sdkExtensionsRelease(s.number)) {
        return;
    }
    // Nothing reads its rows any more, so their places are free at once: on the audio processor it
    // never ran or was hidden (hide), and on the GUI processor the main task hid them before it
    // left this to the worker (followAudio, followUse).
    hideRows(s);
    freeRows(&s - slots);
    s.placed = false;
    if (!audio_role) {
        forgetPage(&s - slots);
    }
#ifdef OPXY_MULTI_LFO
    if (s.extension && s.extension->lfos) {
        opxy::platform::multi_lfo::turnOff(s.extension);
    }
#endif
    const bool switched = s.extension && s.extension->sites;
    s.extension = nullptr;
    if (switched) {
        switchSites();
    }
    s.machine = nullptr;
    s.made = nullptr;
    s.player = nullptr;
    s.own = nullptr;
    s.tape = nullptr;
    s.l2 = s.l2Entry = 0;
    while (s.taken) {
        giveLast(s);
    }
}

/// cont::ReadAt over a file (newlib's fseek, 0x8fed06cc, as stock's FileManager seeks) and over a
/// copy in memory.
/// @param file The open file.
/// @param at The offset from its start.
/// @param to Where the bytes go.
/// @param n How many.
/// @return Whether all of them were read.
bool fileReadAt(void* file, u32 at, unsigned char* to, u32 n)
{
    return !stock<int(File*, u32, u32)>(OPXY_STOCK(8fed06cc))(file, at, 0) &&
           fileRead(to, 1, n, file) == n;
}
/// A file's copy in memory, for memoryReadAt.
struct Memory {
    /// Its first byte.
    const unsigned char* data;
    /// Its size.
    u32 bytes;
};
/// The cont::ReadAt over a Memory.
/// @param memory The Memory.
/// @param at The offset from its start.
/// @param to Where the bytes go.
/// @param n How many.
/// @return False when they are not all inside it.
bool memoryReadAt(void* memory, u32 at, unsigned char* to, u32 n)
{
    const Memory& m = *static_cast<const Memory*>(memory);
    if (at > m.bytes || n > m.bytes - at) {
        return false;
    }
    copy(to, m.data + at, n);
    return true;
}
} // namespace

#ifdef OPXY_MULTI_LFO
/// Memory for a project's extra LFOs while Four LFOs is off (extension/MultiLfoState.cpp).
/// @param bytes Its size.
/// @return The block, or null.
void* opxy::platform::multi_lfo::keepBlock(u32 bytes)
{
    return heapKeep(bytes);
}
/// @param block A block from keepBlock.
void opxy::platform::multi_lfo::giveBlock(void* block)
{
    heapGiveKept(block);
}
#endif
