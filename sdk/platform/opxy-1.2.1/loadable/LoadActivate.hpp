/// @file
/// @brief A slot from its file to a running machine: loaded, registered, shown in the tables,
/// activated and stopped.
#pragma once

#include "../runtime/Barrier.hpp"
#include "LoadBytes.hpp"
#include "LoadCrash.hpp"
#include "LoadFile.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadOnChip.hpp"
#include "LoadPart.hpp"
#include "LoadPlan.hpp"
#include "LoadRows.hpp"
#include "LoadSlots.hpp"
#include "LoadStandIns.hpp"
#include "LoadStock.hpp"

namespace {
/// Stock's byte that makes the next GUI frame gather every track's samples again.
OPXY_STOCK_AT(
    kSamplesChanged,
    840a052d); // a byte: the next GUI frame gathers every track's samples again (8d593594)
/// The page of a slot's record, in stock's table and the companions' too.
/// @param s The slot.
/// @param page The page's number, as the stock record holds it.
void setPage(Slot& s, const char* page)
{
    if (s.record.page == page) {
        return;
    }
    s.record.page = page;
    reinterpret_cast<u32*>(kRegistrars[s.pool].records + static_cast<Address>(48 * s.number))[3] =
        value(page);
    for (u32 i = 0; i < companion_count; ++i) {
        if (runtime_companions[i].id == s.id) {
            runtime_companions[i].page = page;
        }
    }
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
    setPage(s, s.ownPage);
    showRows(s);
    if (s.tape) { // its code stays from here on (leaves, followUse)
        sdkTapeAttach(s.tape);
    }
    opxy::platform::barrier();
    s.running = true;
    if (!s.made->sample) {
        return;
    }
    // What was assigned before it was here gets its analyses now: the worker looks again, for what
    // stock gathers again.
    if (audio_role) {
        sdk_sample_cache_again();
    } else {
        *reinterpret_cast<volatile unsigned char*>(static_cast<Address>(kSamplesChanged)) = 1;
    }
}

/// Both roles: a machine's slot is as before it was active, but for the part, which something may
/// still be in.
/// @param s The slot.
void stopMachine(Slot& s)
{
    s.running = s.active = false;
    opxy::platform::barrier();
    setPage(s, reinterpret_cast<const char*>(static_cast<Address>(s.page)));
    hideRows(s);
}

// BEGIN place slot
/// Read a slot's manifest, once (LoadPackage.hpp).
/// @param k The slot.
void readManifest(u32 k);
/// The slot's file, read, checked and placed: 0, or the reason. At a start a machine's manifest has
/// all that registering it needs (readManifest). Its sections and whole CRC are checked when it is
/// loaded, against the CRC its head gave.
/// @param s The slot.
/// @param o Set to what was placed, or to what the manifest gave (head).
/// @param ticks Set to the voice ticks it took.
/// @return 0, or the reason it is refused.
u32 placeSlot(Slot& s, Placed& o, u32& ticks)
{
    const u32 started = sdk_voice_ticks();
    stagesStart();
    if (!s.registered && !kPreload && s.pool != contract::Extensions) {
        readManifest(static_cast<u32>(&s - slots));
        o.head = s.headed;
        stageEnd(StageRead);
    }
    u32 reason = 0;
    if (o.head) {
        const u32 kind = s.kind->code;
        o.flag = kind == opxy::platform::machine_kind::kDrum ||
                 kind == opxy::platform::machine_kind::kSample;
        o.marks = s.marks;
        o.fileBytes = s.fileBytes;
        __builtin_memcpy(o.name, s.name, sizeof o.name);
    } else {
        Path path;
        modulePath(s.id, path);
        File* const file = fileOpen(path, "rb");
        reason = file ? place(s, file, o) : 1;
        if (file) {
            fileClose(file);
        }
    }
    if (!reason) {
        __builtin_memcpy(labels[&s - slots], o.labels, sizeof o.labels);
    }
    __builtin_memcpy(s.need, o.need, sizeof s.need);
    ticks = sdk_voice_ticks() - started;
    return reason;
}

// END place slot
/// Both roles publish the same stable record. Temporary relocation data dies with the caller's
/// Placed, before the next slot is read. An off or missing slot keeps its ID as its name.
/// @param k The slot.
/// @param o Set to what was placed.
/// @param ticks Set to the voice ticks it took, 0 for one that is off.
/// @return 0, or the reason it can't run.
u32 prepareSlot(u32 k, Placed& o, u32& ticks)
{
    Slot& s = slots[k];
    ticks = 0;
    const u32 reason = s.off ? s.off : placeSlot(s, o, ticks);
    if (!reason) {
        __builtin_memcpy(s.name, o.name, sizeof s.name);
    }
    s.record.factory = reinterpret_cast<const char*>(kFactories[k]);
    s.record.parameter_name = reinterpret_cast<const char*>(kNames[k]);
    s.record.name = s.name;
    s.record.id = reinterpret_cast<const char*>(static_cast<Address>(s.number));
    s.record.page = reinterpret_cast<const char*>(static_cast<Address>(s.page));
    s.record.flag = reason ? 0 : o.flag;
    return reason;
}

/// What a slot's manifest states a start marks its number as, on this processor.
/// @param s The slot.
/// @return DrumMark bits, 0 for any other machine.
u32 statedMarks(const Slot& s)
{
    return audio_role && !isKit(s) ? 0 : s.marks;
}
/// What stock and the SDK ask of a kit or a sample engine whether or not it is loaded.
/// @param s The slot.
/// @param o What preparing it found.
/// @return DrumMark bits, 0 for any other machine.
u32 marksOf(const Slot& s, const Placed& o)
{
    if (o.head) {
        return statedMarks(s);
    }
    if (isKit(s)) {
        return opxy::platform::kDrumKnown |
               (s.made && s.made->drum->pad_mix ? opxy::platform::kDrumPadMix : 0);
    }
    if (audio_role || !s.made || !s.made->sample) {
        return 0; // the audio role plays such an engine's silence as any other's
    }
    const u32 page = s.made->sample->page;
    return page == 7          ? opxy::platform::kSamplePads
           : page != 2        ? 0
           : s.made->controls ? opxy::platform::kSampleOwn
                              : opxy::platform::kSampleKeys;
}
/// What a placed part brings, on either role.
/// @param k The slot.
/// @param o What was placed.
void showSlot(u32 k, const Placed& o)
{
    Slot& s = slots[k];
    if (!audio_role && s.made && s.pool != contract::Players) {
        showRows(s);
    }
    if (s.pool != contract::Players) {
        addRows(k, o);
    }
    opxy::platform::barrier();
    s.placed = true;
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
        s.placed = !reason;
        return 0;
    }
    const int result = page == 1 ? registerRecord(s) : -6;
    s.registered = result >= 1;
    s.reason = !reason && !s.registered ? 18 : reason;
    if (const u32 marks =
            s.registered ? marksOf(s, o) : 0) { // from here on, whatever becomes of its part
        opxy::platform::drum_mark_engine(s.number, marks);
    }
    if (s.registered) {
        addCompanion(s);
    }
    if (!s.reason && !o.head) {
        showSlot(k, o);
    }
    return result;
}
/// A machine's part isn't kept at the start: the project says which are loaded. Only the
/// benchmark's build keeps all.
/// @param s The slot.
void endStart(Slot& s)
{
    if (s.reason ? s.taken != 0
                 : s.placed && s.pool != contract::Extensions && (audio_role || !kPreload)) {
        giveBack(s);
    }
}

// Later, on the worker: the slot's part, from the file the start found, checked whole here. 0, or
// why not (forNow).
/// Take a placed synth's descriptor and display for its page (LoadGui.hpp).
/// @param k The slot.
/// @param o What was placed.
void keepPage(u32 k, const Placed& o);

// BEGIN load slot
/// Load a slot's part on the worker, from the file the start found, checked whole here. A reason
/// that may pass (forNow) is not kept.
/// @param k The slot.
/// @return 0, or the reason it is refused.
u32 loadSlot(u32 k)
{
    Slot& s = slots[k];
    Placed o = {};
    u32 ticks = 0;
    u32 reason = inBudget(s) ? placeSlot(s, o, ticks) : kOverBudget;
    if (!reason && s.headed && marksOf(s, o) != statedMarks(s)) {
        giveBack(s); // its number was marked as another kind of machine's at the start
        reason = 4;
    }
    if (!reason) {
        if (!audio_role) {
            keepPage(k, o);
        }
        showSlot(k, o);
    } else if (!forNow(reason)) {
        s.reason = reason;
    }
    const opxy::platform::InterruptsMasked masked;
    u32 at = put(put(put(put(put(0, "load t=", sdk_voice_ticks()), " slot ", k), " "), s.id),
                 " ms=", ticks * 328 / 1000);
    at = reason ? put(at, " refused reason=", reason)
                : putStages(hex(put(at, " heap=", s.heap), " at=", o.audio.at), o.fileBytes);
    emit(at);
    return reason;
}

// END load slot

/// At a start: prepare and register one slot, log it, and free a part that is not to stay.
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
    if (!reason && o.head) {
        at = putStages(put(put(put(at, " head ms=", ticks * 328 / 1000), " name="), s.name),
                       o.fileBytes);
    } else if (!reason) {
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
        if (reason == 21 || reason == 27 || reason == kMissingExport) {
            at = put(put(at, " needs="), o.need);
        }
        if (reason == contract::kConflict) {
            at = put(put(at, " by="), o.need);
        }
    }
    emit(put(at, result < 0 ? " registered=-" : " registered=",
             result < 0 ? static_cast<u32>(-result) : result));
    endStart(s);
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

/// The audio processor's start: tidy the folders, read the plan and register every slot.
void loadAll()
{
    logRoom();
    startLog();
    makeFolder(kLogs);
    {
        const Timer timer{list_cycles};
        tidy(kFolder, false);
        tidy(kModules, true);
    }
    crashRegister();
    if (readContract()) {
        {
            const Timer timer{slot_cycles};
            for (u32 k = 0; k < slot_count; ++k) {
                registerSlot(k);
            }
        }
        emit(putStart(put(0, "heap prepared=", heapUsed())));
    }
#ifdef OPXY_MULTI_LFO
    opxy::platform::multi_lfo::filesReady();
#endif
    opxy::platform::barrier();
    prepared = true;
}
} // namespace
