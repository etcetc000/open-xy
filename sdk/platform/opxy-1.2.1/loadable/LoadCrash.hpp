/// @file
/// @brief A crash's record in SDRAM, crash.json at the next start, and the mod it blames skipped.
#pragma once

#include "LoadBytes.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// ---- Crashes: a record in SDRAM, crash.json at the next start ----
// Stock's crash reporter (0x8c0cf644, which logs to its RAM ring and parks the processor) is
// registered for the exceptions 0x130000-0x13002e through stock's registrar (0x8fed5f98, as
// 8c0cfbd2 calls it). The runtime registers its own handler for them, which records the
// processor, the faulting instruction, the cause and the mod whose heap blocks, or copy in on-chip
// memory, hold that instruction in a fixed SDRAM slot (crashAt), writes it back from the data
// cache, then calls stock's reporter: no file I/O. SDRAM keeps it through a soft reset (not a power
// cycle); the next start of that processor writes crash.json from it and clears it. Policy
// (crashPolicy): a crash blamed on a mod skips that package (state.json "skipped", until it changes
// or a manager clears the skip); one no mod is blamed for, with mods active, means no modules for
// that start; a second one before a start with mods has finished (settleStartup) keeps every start
// without modules until crash.json is acknowledged (a manager deletes it). The slot has one address
// per memory layout: with standard memory 2 KiB into the page at 0x8bfff000, whose start is left
// free: a boot menu can keep a marker there across a restart. Full memory's shared heap takes that
// address, so there it is in the gap between the framebuffers and the moved stock image, a page
// after the project conversion slots (SharedPool.cpp). Neither the OS image nor the bootloader
// writes to its layout's slot at a start.
/// The crash record's address with standard memory.
OPXY_STOCK_AT(kCrashAt, 8bfff800);
/// Its address with full memory.
const u32 kFullCrashAt = 0x800c1000;
/// The crash record's address in this base's memory layout.
/// @return An SDRAM address.
u32 crashAt()
{
    return fullMemory() ? kFullCrashAt : static_cast<u32>(kCrashAt);
}
/// CrashRecord::magic of a record that was written.
const u32 kCrashMagic = 0x52435850; // "PXCR"
/// @var kCrashFirst
/// The first exception the handler is registered for.
/// @var kCrashLast
/// The last one.
const u32 kCrashFirst = 0x130000, kCrashLast = 0x13002e;
/// Stock's crash reporter, which the handler ends in.
OPXY_STOCK_AT(kStockReporter, 8c0cf644);
/// What the crash handler leaves in SDRAM for the next start of the same processor. Its first and
/// last words tell it from memory that lost power.
struct CrashRecord {
    /// @var magic
    /// kCrashMagic, or 0 once the next start has read it.
    /// @var inverse
    /// ~kCrashMagic.
    /// @var processor
    /// 1 for the audio processor, 2 for the GUI processor.
    /// @var exception
    /// The exception's number, from kCrashFirst to kCrashLast.
    /// @var cause
    /// The low 6 bits of SEQSTAT, the processor's exception cause.
    /// @var pc
    /// The faulting instruction's address (RETX).
    /// @var mods
    /// How many mods were active here.
    /// @var crc
    /// The blamed mod's package CRC-32, else 0.
    u32 magic, inverse, processor, exception, cause, pc, mods, crc;
    /// The blamed mod's ID, empty when the crash is no mod's.
    char id[contract::kIdBytes];
    /// crashCheck of the words before it.
    u32 check;
};
/// The record in SDRAM, valid or not.
/// @return Its place, for this memory layout.
CrashRecord* crashSlot()
{
    return reinterpret_cast<CrashRecord*>(atAddress(crashAt()));
}
/// A checksum of every word of a record but the last.
/// @param r The record.
/// @return What CrashRecord::check must be.
u32 crashCheck(const CrashRecord& r)
{
    const u32* w = reinterpret_cast<const u32*>(&r);
    u32 sum = 0x9e3779b9u;
    for (u32 i = 0; i < sizeof r / 4 - 1; ++i) {
        sum = (sum ^ w[i]) * 0x01000193u;
    }
    return sum;
}
/// Whether this start has a marker that a finished start will clear (LoadPlan.hpp).
/// @return True until then.
bool startupPending();
/// Stock's exception dispatcher calls it on the processor that crashed: writes the record, then
/// hands over to stock's reporter. It blames the mod whose memory, or copy in on-chip memory, holds
/// the faulting instruction, or the extension whose callback was running.
/// @param exception The exception's number.
/// @param arg Stock's second argument, which is passed on.
void crashHandler(u32 exception, u32 arg)
{
    CrashRecord r = {};
    r.magic = kCrashMagic;
    r.inverse = ~kCrashMagic;
    r.processor = audio_role ? 1 : 2;
    r.exception = exception;
    r.cause = sdkLoaderSeqstat() & 63;
    r.pc = sdkLoaderRetx();
    const opxy::platform::ExtensionRecord* const running = sdkExtensionsRunning();
    const u32 copied = static_cast<u32>(reinterpret_cast<Address>(sdkL2Owner(r.pc)));
    for (u32 k = 0; k < slot_count; ++k) {
        const Slot& s = slots[k];
        if (s.reason || !s.taken) {
            continue;
        }
        // After the start, also one still loading or on its way out: its code may be what runs.
        // During it the startup marker counts.
        r.mods += s.active || !startupPending();
        // A running extension's: in what its callback called.
        bool blamed = (copied && s.l2 == copied) || (running && s.extension == running && !r.id[0]);
        for (u32 b = 0; b < s.taken; ++b) {
            const u32 at = static_cast<u32>(reinterpret_cast<Address>(s.blocks[b]));
            blamed |= r.pc - at < s.blockBytes[b];
        }
        if (blamed) {
            contract::copyId(r.id, s.id);
            r.crc = s.crc;
        }
    }
    r.check = crashCheck(r);
    *crashSlot() = r;
    sdkLoaderSync(crashAt(), crashAt() + sizeof r);
    stock<void(u32, u32)>(kStockReporter)(exception, arg);
}
/// Register crashHandler for every exception from kCrashFirst to kCrashLast, once a start on each
/// processor.
void crashRegister()
{
    using Registrar = int(u32, void (*)(u32, u32), u32, u32);
    int first = 0;
    u32 refused = 0;
    for (u32 id = kCrashFirst; id <= kCrashLast; ++id) {
        const int result = stock<Registrar>(OPXY_STOCK(8fed5f98))(id, &crashHandler, 0, 1);
        if (id == kCrashFirst) {
            first = result;
        }
        refused += result != 0;
    }
    emit(put(put(put(0, "crash handler registered first=", static_cast<u32>(first)), " refused="),
             refused));
}
/// A GUI crash identified by ID until readContract finds its slot.
const u32 kPendingCrash = ~1u;
/// The GUI role's crash blamed on a mod, for the audio role to keep in state.json (sendResults).
/// @var crash_blamed_slot
/// Its slot, ~0u without one, or kPendingCrash.
/// @var crash_blamed_crc
/// Its package's CRC-32.
u32 crash_blamed_slot = ~0u, crash_blamed_crc;
/// The ID of the mod a GUI crash is blamed on.
char crash_blamed_id[contract::kIdBytes];
/// On the audio processor: a crash was blamed on a mod at this start, so its skip is to be written
/// to state.json.
bool crash_skip_added;
/// A skip added for this start (the GUI role's own, or the audio role's to write).
/// @param o The start's inputs. Nothing is added once it has kMaxSkipped skips.
/// @param id The mod's ID.
/// @param crc Its package's CRC-32, which replaces that of a skip it already has.
void addSkip(contract::Start& o, const char* id, u32 crc)
{
    for (u32 k = 0; k < o.skippedCount; ++k) {
        if (!contract::compare(o.skipped[k].id, id)) {
            o.skipped[k].crc = crc;
            return;
        }
    }
    if (o.skippedCount == contract::kMaxSkipped) {
        return;
    }
    contract::Skip skip{{}, crc, "crashed"};
    contract::copyId(skip.id, id);
    contract::insertRecord(o.skipped, o.skippedCount, skip);
}
/// Read the last crash's record at a start, write crash.json from it, clear it, and apply the
/// policy above to the start.
/// @param o The start's inputs, given a skip or noModules.
/// @param text Scratch for crash.json: kJsonBytes and one more.
/// @param tokens Scratch for its values: kTokens.
void crashPolicy(contract::Start& o, unsigned char* text, contract::Token* tokens)
{
    contract::Json j{};
    u32 inARow = 0;
    if (contract::open(j, text, readWhole(kCrash, text, contract::kJsonBytes), tokens,
                       "open-xy.crash") == contract::Ok) {
        const u32 n = contract::member(j, 0, "unattributed_in_a_row");
        if (!n || !contract::integer(j, n, inARow)) {
            inARow = 0;
        }
    }
    CrashRecord r = *crashSlot();
    const bool found = r.magic == kCrashMagic && r.inverse == ~kCrashMagic &&
                       r.check == crashCheck(r) && r.processor == (audio_role ? 1u : 2u) &&
                       !r.id[contract::kIdBytes - 1];
    if (found) {
        crashSlot()->magic = 0;
        sdkLoaderSync(crashAt(), crashAt() + sizeof r);
        const bool blamed = r.id[0] != 0;
        if (!blamed && r.mods) {
            ++inARow;
        }
        char json[512];
        contract::Out w{json, 0, sizeof json, true};
        w << "{\"schema\": \"open-xy.crash\", \"schema_version\": 1, \"processor\": \""
          << (audio_role ? "audio" : "gui") << "\", \"exception\": " << r.exception
          << ", \"cause\": " << r.cause << ", \"pc\": \"";
        w.hex(r.pc) << "\", \"mods_loaded\": " << r.mods;
        if (blamed) {
            w << ", \"mod\": \"" << r.id << "\", \"crc32\": \"";
            w.hex(r.crc) << "\"";
        } else {
            w << ", \"mod\": null";
        }
        w << ", \"unattributed_in_a_row\": " << inARow << "}\n";
        const bool written = w.ok && writeWhole(kCrash, json, w.used);
        u32 at = hex(hex(put(0, "crash found exception=", r.exception), " pc=", r.pc),
                     " cause=", r.cause);
        at =
            put(put(put(at, " mods=", r.mods), blamed ? " mod=" : " mod=none"), blamed ? r.id : "");
        emit(put(put(at, " in-a-row=", inARow),
                 written ? " crash.json written" : " crash.json not written"));
        if (blamed) {
            addSkip(o, r.id, r.crc);
            crash_skip_added = audio_role;
            if (!audio_role) {
                contract::copyId(crash_blamed_id, r.id);
                crash_blamed_crc = r.crc;
                crash_blamed_slot = kPendingCrash; // its slot once planned (readContract)
            }
        } else if (r.mods) {
            o.noModules = true;
        }
    }
    if (inARow >= 2) {
        o.noModules = true;
    }
}
/// A start with mods has finished: the row of crashes no mod is blamed for ends, and crash.json,
/// which otherwise stays as it is, says so (settleStartup, audio role).
void endCrashRow()
{
    const u32 room = contract::kJsonBytes + 4;
    unsigned char* const text =
        static_cast<unsigned char*>(heapTake(room + contract::kTokens * sizeof(contract::Token)));
    if (!text) {
        return;
    }
    const u32 bytes = readWhole(kCrash, text, contract::kJsonBytes);
    if (contract::endRow(text, bytes, reinterpret_cast<contract::Token*>(text + room))) {
        emit(put(0, writeWhole(kCrash, text, bytes)
                        ? "crash row ended"
                        : "crash row not ended: crash.json not written"));
    }
    heapGive(text);
}
/// Read the saved numbers and skips: state.json, or, when it is missing or cut short with no
/// damaged one set aside, the copy a manager keeps while it replaces the file (an interrupted copy,
/// then a start).
/// @param o Receives them.
/// @param text Room for the file, contract::kJsonBytes. writeState needs it as this leaves it.
/// @param tokens Room for its tokens.
/// @return True when they come from the copy, so state.json is still to be written.
bool readSaved(contract::Start& o, unsigned char* text, contract::Token* tokens)
{
    contract::readState(o, text, readWhole(kState, text, contract::kJsonBytes), tokens);
    if ((o.state != contract::Missing && o.state != contract::Invalid) ||
        fileExists(kStateDamaged)) {
        return false;
    }
    contract::readState(o, text, readWhole(kStatePrevious, text, contract::kJsonBytes), tokens);
    if (o.state == contract::Ok || o.state == contract::TooNew) {
        return o.state == contract::Ok; // a newer Open-XY's is only read, as its state.json is
    }
    // No usable copy: as without one.
    contract::readState(o, text, readWhole(kState, text, contract::kJsonBytes), tokens);
    return false;
}
/// The audio role keeps a skip the GUI role reports (compare): state.json read again and rewritten.
/// @param id The mod's ID.
/// @param crc Its package's CRC-32.
void persistSkip(const char* id, u32 crc)
{
    const u32 room = contract::kJsonBytes + 4;
    unsigned char* const scratch = static_cast<unsigned char*>(heapTake(
        sizeof(contract::Start) + room + room + contract::kTokens * sizeof(contract::Token)));
    if (!scratch) {
        return;
    }
    contract::Start& o = *reinterpret_cast<contract::Start*>(scratch);
    unsigned char* const text = scratch + sizeof(contract::Start);
    unsigned char* const saved = text + room;
    contract::Token* const tokens = reinterpret_cast<contract::Token*>(saved + room);
    readSaved(o, saved, tokens);
    if (o.state == contract::Ok || (o.state == contract::Missing && !fileExists(kStateDamaged))) {
        addSkip(o, id, crc);
        const u32 bytes =
            contract::writeState(o, reinterpret_cast<char*>(text), room, saved, tokens);
        emit(put(put(put(0, "gui crash: "), id), bytes && writeWhole(kState, text, bytes)
                                                     ? " skipped in state.json"
                                                     : " skip not written"));
    }
    heapGive(scratch);
}
} // namespace
