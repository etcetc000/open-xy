/// @file
/// @brief Each processor's log, kept in memory and written whole, the contract's file names, and
/// the times a load took.
#pragma once

#include "../project/ProjectCompanion.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// The contract's files (tooling/contract.py). The logs, each kept whole in RAM (at
// most kText bytes) and rewritten whole (stock's "ab" does not append).
/// The folder the contract's files are in.
const char kFolder[] = OPXY_LOAD_FOLDER;
/// The installed packages, each named after its mod's ID with .xymod after it.
const char kModules[] = OPXY_LOAD_FOLDER "/modules";
/// Both processors' logs and status files.
const char kLogs[] = OPXY_LOAD_FOLDER "/logs";
/// The GUI processor's log.
const char kLog[] = OPXY_LOAD_FOLDER "/logs/gui.log";
/// The audio processor's log.
const char kAudioLog[] = OPXY_LOAD_FOLDER "/logs/audio.log";
/// The GUI processor's status file (writeStatus).
const char kStatusGui[] = OPXY_LOAD_FOLDER "/logs/status-gui.json";
/// The audio processor's status file (writeStatus).
const char kStatusAudio[] = OPXY_LOAD_FOLDER "/logs/status-audio.json";
/// Which mods are enabled. A manager writes it; the loader only reads it.
const char kSettings[] = OPXY_LOAD_FOLDER "/settings.json";
/// A request for one start, such as no modules. The audio processor deletes it once both have read
/// it.
const char kNextStart[] = OPXY_LOAD_FOLDER "/next-start.json";
/// The marker of an unfinished start and how many there were in a row. Only the audio processor
/// uses it.
const char kStarting[] = OPXY_LOAD_FOLDER "/logs/starting.json";
/// The numbers mods hold and the packages skipped after a crash. Only the audio processor writes
/// it.
const char kState[] = OPXY_LOAD_FOLDER "/state.json";
/// What a damaged state file is renamed to. While it is there and the state file isn't, no new
/// numbers are given.
const char kStateDamaged[] = OPXY_LOAD_FOLDER "/state.damaged.json";
/// The record of a crash, read at the next start (crashPolicy).
const char kCrash[] = OPXY_LOAD_FOLDER "/crash.json";
/// What an event in the log is.
enum Kind : u32 {
    /// The audio processor's synth initializer ran.
    EventSynthAudio = 1,
    /// The GUI processor's synth initializer ran.
    EventSynthGui,
    /// The screen initializer ran.
    EventScreens,
    /// A project was loaded: value is how many slots it uses, more the companion's outcome.
    EventProject,
    /// Stock's preset scan asked first: value is the slots, and from bit 16 how many were
    /// registered then.
    EventPresets,
};
/// Each Kind's name in the log.
const char* const kKinds[] = {
    "", "synth-init audio", "synth-init gui", "screen-init", "project-load", "preset-check"};
/// sdk_companion_outcome (ProjectCompanion.hpp).
const char* const kCompanions[5] = {"none", "ignored", "stale", "other", "applied"};
/// Something that happened where no log line can be written, kept until formatEvents writes one.
struct Event {
    /// @var Event::kind
    /// A Kind.
    /// @var Event::ticks
    /// When, in voice ticks.
    /// @var Event::value
    /// What the kind says it is.
    /// @var Event::more
    /// A second value, for EventProject.
    u32 kind, ticks, value, more;
};
/// How many events can wait; one more is dropped.
const u32 kEvents = 32;
/// The waiting events, a ring.
Event events[kEvents];
/// @var recorded
/// Events recorded since boot.
/// @var written
/// Of those, how many have their line in the log.
u32 recorded, written;
/// A write of the log failed, so it isn't written again.
bool log_off;
/// The line being built by put, hex and masks, and finished by emit.
char line[320];
// The log in RAM: kSmallText bytes until a role starts loading (logRoom), then a heap
// block of kText, so a start with many slots keeps every line.
/// @var kText
/// The log's room on the heap, in bytes.
/// @var kSmallText
/// Its room before that, in bytes.
const u32 kText = 131072, kSmallText = 4096;
/// The log until logRoom has a heap block for it.
char small_text[kSmallText];
/// The log's text: small_text or the heap block.
char* text = small_text;
/// Its room in bytes.
u32 text_room = kSmallText;
/// @var used
/// Bytes in the log.
/// @var saved
/// How many of them the log file has.
/// @var last_save
/// When the log was last saved, in voice ticks.
/// @var last_status
/// When status last looked, in voice ticks.
u32 used, saved, last_save, last_status;
/// The log took its last line, "full"; later ones are dropped.
bool full;
// Ticks are 2^17 cycles, about 0.33 ms (voice_clock.s).
/// @var kSaveTicks
/// Voice ticks between two saves of a log that grew, about two seconds.
/// @var kStatusTicks
/// Voice ticks between two looks at the slots' tracks (status), about three seconds.
const u32 kSaveTicks = 6000, kStatusTicks = 9000;

/// Keeps an event for the log, stamped with the time now. Writes no file and takes no memory.
/// @param kind A Kind.
/// @param v Its value.
/// @param more Its second value.
void record(u32 kind, u32 v = 0, u32 more = 0)
{
    if (recorded - written >= kEvents) {
        return; // full until written out
    }
    events[recorded % kEvents] = Event{kind, sdk_voice_ticks(), v, more};
    ++recorded;
}
/// Adds text to the line; what doesn't fit is left out, as in every function that adds to it.
/// @param at Where in the line to go on.
/// @param s The text, NUL-ended.
/// @return Where the line ends now.
u32 put(u32 at, const char* s)
{
    while (*s && at + 1 < sizeof line) {
        line[at++] = *s++;
    }
    return at;
}
/// Adds a number in decimal.
/// @param at Where in the line to go on.
/// @param number The number.
/// @return Where the line ends now.
u32 put(u32 at, u32 number)
{
    char digits[10];
    u32 count = 0;
    do {
        digits[count++] = static_cast<char>('0' + number % 10);
    } while ((number /= 10) && count < 10);
    while (count && at + 1 < sizeof line) {
        line[at++] = digits[--count];
    }
    return at;
}
/// Adds text and then a number in decimal.
/// @param at Where in the line to go on.
/// @param label The text, NUL-ended.
/// @param number The number.
/// @return Where the line ends now.
u32 put(u32 at, const char* label, u32 number)
{
    return put(put(at, label), number);
}
/// Adds text and then a number as eight hexadecimal digits.
/// @param at Where in the line to go on.
/// @param label The text, NUL-ended.
/// @param number The number.
/// @return Where the line ends now.
u32 hex(u32 at, const char* label, u32 number)
{
    at = put(at, label);
    for (int shift = 28; shift >= 0 && at + 1 < sizeof line; shift -= 4) {
        line[at++] = "0123456789abcdef"[number >> shift & 15];
    }
    return at;
}
// A bit per slot, slot 0 the lowest of the first word: a word for each 32 slots, the first
// word first, joined by '.'.
/// Words that hold a bit for every slot.
const u32 kMaskWords = (kSlots + 31) / 32;
/// Adds text and then a bit per slot, as many words as slot_count needs and at least one.
/// @param at Where in the line to go on.
/// @param label The text, NUL-ended.
/// @param words The bits, slot 0 the lowest of the first word.
/// @return Where the line ends now.
u32 masks(u32 at, const char* label, const u32* words)
{
    at = put(at, label);
    for (u32 w = 0; w < (slot_count + 31) / 32 || !w; ++w) {
        at = hex(w ? put(at, ".") : at, "", words[w]);
    }
    return at;
}
/// A bit for each slot the last loaded project names. Written on the GUI processor
/// (sdkLoaderProject).
u32 project_uses[kMaskWords]; // the slots the last project loaded uses (sdkLoaderProject)
/// One finished line into the RAM log; past the end, one "full" line and nothing more.
/// On the GUI processor two tasks write lines, so the worker's are written with interrupts masked.
/// @param at Where the line ends.
void emit(u32 at)
{
    if (full) {
        return;
    }
    at = put(at, "\n");
    if (used + at + 6 > text_room) {
        full = true;
        const char end[] = "full\n";
        for (u32 i = 0; i < 5; ++i) {
            text[used++] = end[i];
        }
        return;
    }
    for (u32 i = 0; i < at; ++i) {
        text[used++] = line[i];
    }
}
/// Writes the whole log to its file, unless the file has it all or an earlier write failed.
/// @param now Whether to write even when the last save was less than kSaveTicks ago.
/// @param path The file.
void save(bool now, const char* path = kLog)
{
    const u32 t = sdk_voice_ticks();
    const u32 bytes = used;
    if (log_off || saved == bytes || (!now && t - last_save < kSaveTicks)) {
        return;
    }
    last_save = t;
    if (!writeWhole(path, text, bytes)) {
        log_off = true;
        return;
    }
    saved = bytes;
}
/// A temporary block from stock's application heap (LoadHeap.hpp).
/// @param bytes Its size.
/// @return The block, or null when there is no room.
void* heapTake(u32 bytes);
/// Moves the log to a heap block of kText bytes, once. Without room it stays where it is.
void logRoom()
{
    if (text != small_text) {
        return;
    }
    char* const room = static_cast<char*>(heapTake(kText));
    if (!room) {
        return;
    }
    for (u32 i = 0; i < used; ++i) {
        room[i] = small_text[i];
    }
    text = room;
    text_room = kText;
    full = false; // "full" only when the small log filled: nothing was lost but its last line
}
/// Writes the log's first line, which names the processor and the folder, if the log is empty.
void startLog()
{
    if (!used) {
        emit(put(0,
                 audio_role ? "-- audio role " OPXY_LOAD_FOLDER : "-- gui role " OPXY_LOAD_FOLDER));
    }
}
/// Writes a line for each event that waits. On the audio processor only the worker or the start
/// calls it.
void formatEvents()
{
    startLog();
    for (; written != recorded; ++written) {
        const Event& e = events[written % kEvents];
        u32 at = put(put(put(put(0, written), " t=", e.ticks), " "), kKinds[e.kind]);
        if (e.kind == EventProject) {
            at = put(put(masks(put(at, " slots=", e.value), " uses=", project_uses), " companion="),
                     kCompanions[e.more % 5]);
        }
        if (e.kind == EventPresets) {
            at = put(put(at, " slots=", e.value & 0xffff), " registered=", e.value >> 16);
        }
        emit(at);
    }
}

/// A load's stage times in cycles (read, check, place, cache sync), each stage ending at a
/// mark: the slot's log line gives them in microseconds (the cycle clock runs at about 400
/// MHz: a voice tick of 2^17 cycles is 0.328 ms).
enum Stage : u32 {
    /// Read the file, or at a start its head and manifest.
    StageRead,
    /// Check the file and plan the part.
    StageCheck,
    /// Take memory, copy the part there and apply its fix-ups.
    StagePlace,
    /// Write the caches back so that the processor fetches the new code.
    StageSync,
    /// How many stages there are.
    StageCount,
};
/// @var stage_cycles
/// The current load's time in each stage, in cycles.
/// @var stage_mark
/// When the current stage began, by the cycle counter.
u32 stage_cycles[StageCount], stage_mark;
/// All loads' time in each stage since boot, in cycles.
u32 stage_sums[StageCount]; // of all loads so far: a start's, when it logs them (putStart)
/// Starts a load's times: all stages zero, the first beginning now.
void stagesStart()
{
    for (u32& c : stage_cycles) {
        c = 0;
    }
    stage_mark = sdkLoaderCycles();
}
/// Ends a stage; the next one begins now.
/// @param stage The stage the time since the last mark belongs to.
void stageEnd(Stage stage)
{
    const u32 now = sdkLoaderCycles();
    stage_cycles[stage] += now - stage_mark;
    stage_sums[stage] += now - stage_mark;
    stage_mark = now;
}
/// Each stage's label in a log line.
const char* const kStageNames[StageCount] = {" read-us=", " check-us=", " place-us=", " sync-us="};
// What a start does beside its files' stages, in the same cycles: list the folders, read the plan,
// and all it does for the slots, stages included. Reading the manifests (readManifest) is part of
// the slots' time on the audio role; the GUI role has read them before, when stock first asks for
// content.
/// Adds the cycles its scope took to a sum.
struct Timer {
    /// The sum it adds to.
    u32& sum;
    /// The cycle counter when the scope began.
    const u32 from = sdkLoaderCycles();
    /// Adds the cycles since `from` to the sum.
    ~Timer()
    {
        sum += sdkLoaderCycles() - from;
    }
};
/// @var list_cycles
/// Cycles to list the folders and delete leftover parts.
/// @var plan_cycles
/// Cycles to read the plan (readContract).
/// @var slot_cycles
/// Cycles the start took for all slots.
/// @var manifest_cycles
/// Cycles to read the manifests (readManifest).
/// @var folder_cycles
/// Cycles in the folder calls that give stock a package's presets.
u32 list_cycles, plan_cycles, slot_cycles, manifest_cycles, folder_cycles;
/// The address of the temporary copy the last file was read into.
u32 file_at; // where the last file's temporary copy was
/// Adds a load's file size, where its copy was, and its stage times in microseconds.
/// @param at Where in the line to go on.
/// @param bytes The file's size.
/// @return Where the line ends now.
u32 putStages(u32 at, u32 bytes)
{
    at = hex(put(at, " bytes=", bytes), " copy-at=", file_at);
    for (u32 i = 0; i < StageCount; ++i) {
        at = put(at, kStageNames[i], stage_cycles[i] / 400);
    }
    return at;
}
/// Adds the time now, a start's times in milliseconds and all loads' stage times in microseconds.
/// @param at Where in the line to go on.
/// @return Where the line ends now.
u32 putStart(u32 at)
{
    at = put(put(put(at, " t=", sdk_voice_ticks()), " list-ms=", list_cycles / 400000),
             " plan-ms=", plan_cycles / 400000);
    at = put(put(put(at, " manifests-ms=", manifest_cycles / 400000),
                 " folders-ms=", folder_cycles / 400000),
             " slots-ms=", slot_cycles / 400000);
    for (u32 i = 0; i < StageCount; ++i) {
        at = put(at, kStageNames[i], stage_sums[i] / 400);
    }
    return at;
}
} // namespace
