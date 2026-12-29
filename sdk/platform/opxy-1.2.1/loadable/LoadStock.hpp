/// @file
/// @brief What the startup loader calls: stock's file and folder routines, the SDK's and startup's
/// symbols, and the entry points it gives them (LoadPackage, LoadCatalog, LoadOverlay and
/// LoadEntries define those).
#pragma once

#include <opxy/parameters/Caption.hpp>

#include "../tape/TapeHost.hpp"
#include "../display/Screen.hpp"
#include "../player/Players.hpp"
#include "../runtime/L2Loader.hpp"
#include "../runtime/Registration.hpp"
#include "../runtime/Stock.hpp"
#include "LoadContent.hpp"
#include "LoadManifest.hpp"
#include "LoadValues.hpp"
#include "LoadedVoices.hpp"

using opxy::u32;
using opxy::u8;
using opxy::platform::Address;
using opxy::platform::Record;
using opxy::platform::stock;

extern "C" {
/// Makes code just written to memory visible to instruction fetches: writes its data cache lines
/// back and drops its instruction cache lines.
/// @param first Its first address; rounded down to a 32-byte line.
/// @param end One past its last.
void sdkLoaderSync(u32 first, u32 end) __asm__("sdk_loader_sync");
/// The processor's cycle counter, for the load's times.
/// @return Its low word.
u32 sdkLoaderCycles() __asm__("sdk_loader_cycles");
/// Reads RETX. Only an exception handler gets something meaningful.
/// @return The address of the instruction that faulted.
u32 sdkLoaderRetx() __asm__("sdk_loader_retx"); // in an exception handler: the faulting instruction
/// Reads SEQSTAT, in an exception handler.
/// @return The register; bits 0-5 are the exception's cause.
u32 sdkLoaderSeqstat() __asm__("sdk_loader_seqstat"); // and its cause (bits 0-5)
/// Loads what a project names before stock goes on with it. GUI, on stock's worker.
/// @param project The project, read into the inactive buffer.
void sdkLoaderProject(void* project) __asm__("sdk_loader_project");
/// Stock's read of a preset, and then the load of the engine it names if that isn't here. GUI, on
/// stock's worker.
/// @param preset Receives the preset; its engine number is word 74.
/// @param track The track it is for.
/// @param json The parsed file.
/// @return What stock's read gives, 0 when it fails.
u32 sdkLoaderPreset(u32* preset, u32 track, const void* json) __asm__("sdk_loader_preset");
/// Stock's last call in an engine's job. It also drops the preset when the track's engine was
/// chosen again meanwhile.
/// @param json The parsed file, which stock frees.
void sdkLoaderPresetEnd(void* json) __asm__("sdk_loader_preset_end");
/// Follows what is used, takes the audio processor's answers and posts work. Called once a GUI
/// frame.
void sdkLoaderFrame() __asm__("sdk_loader_frame");
/// Startup's calls to the loader. The synth-init event starts it on the audio processor, the
/// screen-init event on the GUI processor.
/// @param kind A Kind (LoadLog.hpp).
void sdkLoaderEvent(u32 kind) __asm__("sdk_loader_event");
/// Whether the engine chooser's list may have an entry that names a loaded engine.
/// @param name The entry's name, a stock string.
/// @param id The number it has there.
/// @return 1 to admit it, -1 to refuse it, 0 when no slot has that name.
int sdkLoaderCatalog(const void* name, u32 id) __asm__("sdk_loader_catalog");
/// Whether a page belongs to a slot, a player's excepted, and may show.
/// @param page The page number.
/// @return 1 when it does, else 0.
int sdkLoaderOwned(u32 page) __asm__("sdk_loader_owned");
/// A loaded sample engine's own screen.
/// @param engine The engine number.
/// @return Its page number when it is ready, else 0.
u32 sdkLoaderSampleScreen(u32 engine) __asm__("sdk_loader_sample_screen");
/// Whether stock's preset scan keeps presets of this type.
/// @param name The type, a stock string.
/// @return 1 for an enabled engine of this start's plan, loaded or not, else 0.
int sdkLoaderInstalled(const void* name) __asm__("sdk_loader_installed");
/// Whether an engine number is that of a slot that isn't active.
/// @param engine The engine number.
/// @return 2 when it can be loaded, 1 when it is missing, off or refused, else 0.
int sdkLoaderWaiting(u32 engine) __asm__("sdk_loader_waiting");
/// The clock all of the loader's times use: 2^17 cycles a tick, about 0.328 ms.
/// @return Ticks since boot; it wraps.
u32 sdk_voice_ticks() __asm__("sdk_voice_ticks");
/// Tells one visit to a page from the next, so a page can start anew.
/// @param page The page number.
/// @param track The track it shows.
/// @return The visit's token; 0 when that page isn't showing.
u32 sdkScreenActivation(u32 page, u32 track) __asm__("sdk_screen_activation");
/// Takes a board message for the loader, and passes any other to stock's handler.
/// @param board Stock's receiver.
/// @param message The message: its type at byte 2, its payload's bytes at 3 and the payload from 4.
/// @return What stock's handler gives; 0 for the loader's own.
u32 sdkLoaderBoard(void* board, const unsigned char* message) __asm__("sdk_loader_board");
/// The audio processor's background tick: notes what is quiet and posts the loader's jobs.
void sdkLoaderTick() __asm__("sdk_loader_tick");
// Content served from the .xymod (stock call sites: profiles/opxy-1.2.1.json; the SDK's
// Presets.cpp, AuxTracks.cpp).
/// Gives a page's artwork to stock's SVG reader: a package's, the generic page's or stock's file.
/// @param path The file stock asks for.
/// @return The parsed document, which the caller owns; null without memory for it.
const void* sdkLoaderSvg(const char* path) __asm__("sdk_loader_svg");
/// Called with each frame's page number before the page is painted; the loader sets it to showPage.
extern void (*sdk_screen_show)(u32) __asm__("sdk_screen_show");
/// Stock's read of the engine chooser's list, with the loaded machines' entries added.
/// @param path The list's file.
/// @param out Receives the parsed tree.
/// @return What stock's read gives.
u32 sdkLoaderFactoryJson(const char* path, void* out) __asm__("sdk_loader_factory_json");
/// A file's size, for stock's whole-file read: with the added entries for the chooser's list, and
/// for a preset only a package has, its size there.
/// @param path The file.
/// @return Its bytes; 0 or less when there is none.
int sdkLoaderFileSize(const char* path) __asm__("sdk_loader_file_size");
/// Opens that file, or the package where the preset starts.
/// @param path The file sdkLoaderFileSize was asked for.
/// @param mode The C library's mode.
/// @return The file, or null.
void* sdkLoaderFileOpen(const char* path, const char* mode) __asm__("sdk_loader_file_open");
/// Opens a sample for stock's WAV reader, also one only a package has.
/// @param path The sample.
/// @param mode The C library's mode.
/// @return The file, or null.
void* sdkLoaderWavOpen(const char* path, const char* mode) __asm__("sdk_loader_wav_open");
/// Seeks in a sample. In a package, a seek from the start counts from where the sample starts.
/// @param file What sdkLoaderWavOpen gave.
/// @param offset Bytes.
/// @param from The C library's origin; 0 is the start.
/// @return What the C library's seek gives.
int sdkLoaderWavSeek(void* file, opxy::i32 offset, opxy::u32 from) __asm__("sdk_loader_wav_seek");
/// Reads for stock's whole-file read, and adds the machines' entries to the chooser's list.
/// @param to Receives the bytes.
/// @param size Bytes in an item.
/// @param count How many items.
/// @param file The file.
/// @return The items read.
u32 sdkLoaderFileRead(void* to, u32 size, u32 count, void* file) __asm__("sdk_loader_file_read");
/// Opens a folder for stock's preset scan and the aux preset browser, with the packages' files in
/// it.
/// @param path The folder.
/// @return A listing for sdkLoaderDirNext, or null.
void* sdkLoaderDirOpen(const char* path) __asm__("sdk_loader_dir_open");
/// The next entry of a folder: the real ones first, then those only packages have.
/// @param folder The listing.
/// @return A directory entry as stock's, its name at byte 11; null past the last.
const unsigned char* sdkLoaderDirNext(void* folder) __asm__("sdk_loader_dir_next");
/// Tells a save what a mod calls itself that runs, or has run with the open project.
/// @param id The mod's ID.
/// @param name Set to its name.
/// @param version Set to its version, or null.
/// @return 1 when it is running, 2 when it has stopped since the project was loaded, else 0.
u32 sdkLoaderMod(const char* id, const char** name, const char** version) __asm__("sdk_loader_mod");
/// Closes a listing.
/// @param folder The listing.
/// @return 0.
int sdkLoaderDirClose(void* folder) __asm__("sdk_loader_dir_close");
/// Tells the preset scan the type of a preset only a package has, without reading it.
/// @param type Receives the type, the machine's name, when the result is 1.
/// @param path The preset's path.
/// @return 1 when it wrote the type, 0 to have stock read the file.
int sdkLoaderPresetType(
    opxy::platform::registry::StockString* type,
    const opxy::platform::registry::StockString* path) __asm__("sdk_loader_preset_type");
/// Reads an aux preset only a package has.
/// @param path The preset's path.
/// @param to Receives the file.
/// @param room The most bytes to read.
/// @return The bytes, or ~0u when no package has it.
u32 sdkLoaderContentRead(const char* path, unsigned char* to,
                         u32 room) __asm__("sdk_loader_content_read");
// Optional services linked to kitAbsent in bases that omit them.
/// Sends page telemetry snapshots that are due. Audio, from the background tick.
void sdkTelemetryAudioService() __asm__("sdk_telemetry_audio_service");
/// Drops any telemetry snapshot of a machine whose memory is about to go.
/// @param number The machine's number.
/// @param effect Whether it is an effect's.
void sdkTelemetryForget(u32 number, bool effect) __asm__("sdk_telemetry_forget");
/// The on-chip loader's part of the audio processor's background tick.
void sdkL2Tick() __asm__("sdk_l2_tick");
// NOLINTNEXTLINE(readability-identifier-naming) Named as its symbol (SampleCache.cpp).
void sdk_sample_cache_again(); // SampleCache.cpp
/// The on-chip loader's run-time blobs (L2Loader.cpp): ll::kAdded, else why not; 0 in a build
/// without it.
/// @param blob The machine's blob, valid until it is removed.
/// @param usesPool Whether it is a synth with a shared voice pool.
/// @param entry Receives its place in the live table, counted from 1, or 0.
/// @return An ll::Added value, or 0.
u32 sdkL2Add(const opxy::platform::l2_loader::Blob* blob, bool usesPool,
             u32* entry) __asm__("sdk_l2_add");
/// Takes a machine's blob out of on-chip memory. Called again until it is gone.
/// @param number The machine's number.
/// @param cls The blob's class.
/// @return ll::kGone once nothing refers to the blob, else another ll::Removed value.
u32 sdkL2Remove(u32 number, u32 cls) __asm__("sdk_l2_remove");
/// Where a machine's code runs now.
/// @param entry What sdkL2Add gave.
/// @param blob The machine's blob.
/// @return 0 no on-chip loader, 1 no blob, 2 on-chip memory, 3 RAM, 4 RAM as on-chip memory is
/// full.
u32 sdkL2Where(u32 entry, const opxy::platform::l2_loader::Blob* blob) __asm__("sdk_l2_where");
/// Whose copy in on-chip memory an address is in.
/// @param pc The address.
/// @return The blob, or null: no blob's, or a build without the on-chip loader.
const opxy::platform::l2_loader::Blob* sdkL2Owner(u32 pc) __asm__("sdk_l2_owner");
// Link-supplied loader records (sdk/loadable_records.o: tooling/loadable/loader_source.py
// records_assembly, builder/core.mjs loaderRecordsObject): the build's L2 flag, each pool's
// occupied numbers, searched-table rows the built-in machines hold (with the trailing companion
// row) and their bytes, export bindings, and offered capability strings.
/// Whether the build has the on-chip loader.
/// @return 1 when it does, else 0.
extern const opxy::u32 sdk_loader_l2 __asm__("sdk_loader_l2");
/// The numbers the base itself uses.
/// @return Eight words a pool, a bit a number.
extern const opxy::u32 kTakenNumbers[4][8] __asm__("sdk_loader_taken"); // by contract::Pools
/// The numbers the site reserves for machines of its own.
/// @return Eight words a pool, a bit a number.
extern const opxy::u32 kReservedNumbers[4][8] __asm__("sdk_loader_reserved"); // by contract::Pools
/// The rows the built-in machines have in the searched tables.
/// @return Rows in each table.
extern const opxy::u32 sdk_loader_table_rows __asm__("sdk_loader_table_rows");
/// What those tables take, the empty companion row at the end included.
/// @return Bytes.
extern const opxy::u32 sdk_loader_table_space_bytes __asm__("sdk_loader_table_space_bytes");
/// How many capabilities this build offers a package's manifest.
/// @return Entries in sdk_loader_capabilities.
extern const opxy::u32 sdk_loader_capability_count __asm__("sdk_loader_capability_count");
/// What the built-in machines take of the GUI processor's budget.
/// @return Bytes.
extern const opxy::u32 sdk_loader_built_in_gui_bytes __asm__("sdk_loader_built_in_gui_bytes");
/// The capabilities a manifest may need.
/// @return Their names.
extern const char* const sdk_loader_capabilities[] __asm__("sdk_loader_capabilities");
/// Where the module region starts (the linker script's ORIGIN(MODULE); the builder defines it too).
/// @return Its first byte; only the address counts.
extern const char extensions_reserved_start[] __asm__("__extensions_reserved_start");
/// The routines a part may call.
/// @return Their addresses, by a file's import ordinals.
extern const void* const kExports[OPXY_LOAD_EXPORT_COUNT] __asm__("sdk_loader_exports");
/// Stock's engine records, 48 bytes each, by engine number.
/// @return The first record.
extern char stock_engine_records[] __asm__("__stock_engine_records");
/// Stock's voices.
/// @return 27 pointers, one a voice.
extern const unsigned char stock_voice_wrappers[] __asm__("stock_voice_wrappers"); // 27 pointers
/// Stock's page table: each page's screen object, by page number, or null.
/// @return The table.
extern opxy::screen::Base* stock_screen_slots[] __asm__("__stock_screen_slots");
/// What a machine in a part calls to register its engine: the loader keeps the record for its slot
/// instead.
/// @param record The machine's record.
/// @return 1.
int sdkLoaderRegisterEngine(const opxy::platform::Record* record) __asm__(
    "sdk_loader_register_engine");
/// The same for a tape machine's calls (tape/TapeHost.hpp), which it hands over as it registers.
/// @param client The calls.
void sdkLoaderTapeAttach(const opxy::platform::TapeClient* client) __asm__("sdk_loader_tape_attach");
/// Stock's effect records, 48 bytes each, by effect number.
/// @return The first record.
extern char stock_effect_records[] __asm__("__stock_effect_records");
/// The same for an effect.
/// @param record The effect's record.
/// @return 1.
int sdkLoaderRegisterEffect(const opxy::platform::Record* record) __asm__(
    "sdk_loader_register_effect");
/// Whether a machine's own screen has its page. Its artwork is no part of it, as that comes later
/// (showPage).
/// @param record The machine's record.
/// @param screen The screen.
/// @return 1 when it has.
int sdkLoaderScreenReady(const opxy::platform::Record* record,
                         const opxy::platform::Screen* screen) __asm__("sdk_loader_screen_ready");
/// Whether a loaded engine's record and its own screen's page are in place, the page's artwork
/// left out as above: the shared tables ask it whether or not the page shows.
/// @param record The machine's record.
/// @param screen Its screen, or null for a stock page.
/// @return 1 when they are.
int sdkLoaderEngineReady(const opxy::platform::Record* record,
                         const opxy::platform::Screen* screen) __asm__("sdk_loader_engine_ready");
/// The same for an effect.
/// @param record The effect's record.
/// @param screen Its screen, or null for a stock page.
/// @return 1 when they are.
int sdkLoaderEffectReady(const opxy::platform::Record* record,
                         const opxy::platform::Screen* screen) __asm__("sdk_loader_effect_ready");
/// Makes a stock Maestro object the player's, with a new State.
/// @param object The object, a waiting player's.
/// @param player The player.
void sdkPlayerBecome(void* object, const opxy::platform::Player* player) __asm__(
    "sdk_player_become"); // Players.cpp
/// Stands in for an export whose service this base does not have.
/// @return 0.
int kitAbsent() __asm__(
    "kit_absent"); // startup's 0: an export whose service this base does not link, which answers none
/// Stands in for an export this base leaves out whose 0 a mod can't take for "none": the loader refuses a file
/// that imports it (LoadPart.hpp kMissingExport). Its own function, so that its address is its own.
/// @return 0.
int kitMissing() __asm__("kit_missing");
/// The low 64 bits of a 64-bit product, for a part's long long multiplies.
/// @param a A factor.
/// @param b The other.
/// @return The product.
unsigned long long sdkMuldi3(unsigned long long a, unsigned long long b) __asm__("sdk_muldi3");
/// A parameter's value as its descriptor has it shown, for a part that asks.
/// @param item The parameter's descriptor.
/// @param value The value.
/// @param text Receives the caption, 16 bytes with its NUL.
/// @return False when the descriptor has no caption for it.
bool sdkLoaderDescriptorCaption(const opxy::parameters::ParameterDescriptor& item, opxy::i32 value,
                                char* text) __asm__("sdk_loader_descriptor_caption");
}

/// See its declaration.
int kitMissing()
{
    __asm__ volatile(""); // keeps it apart from any other function that returns 0
    return 0;
}

// The export ___muldi3 (a 64-bit product's low 64 bits, the compiler's call for a long long
// multiply), from 16-bit pieces so nothing here calls it: the base links no compiler runtime
// archive for it, which only some hosts' pinned compilers carry (tooling/runtime.py).

// BEGIN sdk_muldi3
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
unsigned long long sdkMuldi3(unsigned long long a, unsigned long long b)
{
    const u32 al = static_cast<u32>(a);
    const u32 ah = static_cast<u32>(a >> 32);
    const u32 bl = static_cast<u32>(b);
    const u32 bh = static_cast<u32>(b >> 32);
    const u32 p00 = (al & 0xffff) * (bl & 0xffff);
    const u32 p01 = (al & 0xffff) * (bl >> 16);
    const u32 p10 = (al >> 16) * (bl & 0xffff);
    const u32 p11 = (al >> 16) * (bl >> 16);
    const u32 middle = (p00 >> 16) + (p01 & 0xffff) + (p10 & 0xffff);
    const u32 low = (p00 & 0xffff) | (middle << 16);
    const u32 high = p11 + (p01 >> 16) + (p10 >> 16) + (middle >> 16) + al * bh + ah * bl;
    return static_cast<unsigned long long>(high) << 32 | low;
}

// END sdk_muldi3
// The export descriptorCaption: SynthControls.cpp's is compiled only for a built-in machine with
// such captions.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
bool sdkLoaderDescriptorCaption(const opxy::parameters::ParameterDescriptor& item, opxy::i32 value,
                                char* text)
{
    return opxy::parameters::caption(item, value, text, 16);
}

/// R0 = first byte, R1 = end: write back every data cache line of the range, then invalidate its
/// instruction cache lines (32-byte lines), so fetches see the copy. sdkLoaderCycles: the core's
/// cycle counter, for the load's stage times. sdk_loader_file_size_hook: FileManager::read_file's
/// size call (8c0414a0, `CALL 8c0409d4; R5 = R0; CC = R5 <= 0`): sdkLoaderFileSize, then the two
/// instructions it replaces. sdk_loader_tick_hook replaces the audio background call at 8c0ba4f4.
/// Run stock once, then share one saved register frame across the three services in sdkLoaderTick.
asm(R"(
    .pushsection .text
    .align 2
    .global sdk_loader_sync
    .type sdk_loader_sync, STT_FUNC
sdk_loader_sync:
    R2 = -32;
    R0 = R0 & R2;
    P0 = R0;
    P1 = R1;
    P2 = R0;
1:  FLUSH [P0++];
    CC = P0 < P1 (IU);
    IF CC JUMP 1b;
    SSYNC;
2:  IFLUSH [P2++];
    CC = P2 < P1 (IU);
    IF CC JUMP 2b;
    SSYNC;
    CSYNC;
    RTS;
    .size sdk_loader_sync, .-sdk_loader_sync
    .global sdk_loader_cycles
    .type sdk_loader_cycles, STT_FUNC
sdk_loader_cycles:
    R0 = CYCLES;
    RTS;
    .size sdk_loader_cycles, .-sdk_loader_cycles
    .global sdk_loader_retx
    .type sdk_loader_retx, STT_FUNC
sdk_loader_retx:
    R0 = RETX;
    RTS;
    .size sdk_loader_retx, .-sdk_loader_retx
    .global sdk_loader_seqstat
    .type sdk_loader_seqstat, STT_FUNC
sdk_loader_seqstat:
    R0 = SEQSTAT;
    RTS;
    .size sdk_loader_seqstat, .-sdk_loader_seqstat
    .extern sdk_hook_save
    .extern sdk_hook_restore
    .global sdk_loader_tick_hook
    .type sdk_loader_tick_hook, STT_FUNC
sdk_loader_tick_hook:
    LINK 0;
    SP += -12;
    P1.L = stock_8d4d6a10;
    P1.H = stock_8d4d6a10;
    CALL (P1);
    SP += 12;
    LINK 0;
    CALL sdk_hook_save;
    CALL sdk_loader_tick;
    CALL sdk_hook_restore;
    UNLINK;
    UNLINK;
    RTS;
    .size sdk_loader_tick_hook, .-sdk_loader_tick_hook
    .extern sdk_loader_file_size
    .global sdk_loader_file_size_hook
    .type sdk_loader_file_size_hook, STT_FUNC
sdk_loader_file_size_hook:
    LINK 0;
    SP += -12;
    CALL sdk_loader_file_size;
    SP += 12;
    UNLINK;
    R5 = R0;
    CC = R5 <= 0;
    RTS;
    .size sdk_loader_file_size_hook, .-sdk_loader_file_size_hook
    .popsection
)");

namespace {
namespace loaded = opxy::platform::loaded;
/// Makes an engine's or an effect's object. The words are the voice index and the note's track, or
/// for an effect its storage first.
using Factory = void* (*)(u32, u32); // the voice index and the note's track, which kits and sample
                                     // engines keep; an effect's storage
/// A machine's routine that names its parameters, by index.
using ParameterName = char* (*)(u32);
/// What the C library's routines take; only pointers to it are used.
using File = void;
// newlib, as stock's project reader calls it (ProjectFiles.hpp).
/// Opens a file.
/// @param path The file.
/// @param mode The C library's mode.
/// @return The file, or null.
File* fileOpen(const char* path, const char* mode)
{
    return stock<File*(const char*, const char*)>(OPXY_STOCK(8fed0348))(path, mode);
}
/// Reads from a file.
/// @param data Receives the bytes.
/// @param size Bytes in an item.
/// @param count How many items.
/// @param file The file.
/// @return The items read.
u32 fileRead(void* data, u32 size, u32 count, File* file)
{
    return stock<u32(void*, u32, u32, File*)>(OPXY_STOCK(8fed05bc))(data, size, count, file);
}
/// Writes to a file.
/// @param data The bytes.
/// @param size Bytes in an item.
/// @param count How many items.
/// @param file The file.
/// @return The items written.
u32 fileWrite(const void* data, u32 size, u32 count, File* file)
{
    return stock<u32(const void*, u32, u32, File*)>(OPXY_STOCK(8fed0780))(data, size, count, file);
}
/// Closes a file.
/// @param file The file.
void fileClose(File* file)
{
    stock<int(File*)>(OPXY_STOCK(8fed00ae))(file);
}
// newlib's rename (0x8fed0908, 0 on success), which replaces an existing target in one step on
// yaffs2; stock's own wrapper (8c040bd8) calls it. The storage link's unlink (op 0x25) and
// mkdir (op 0x26), as stock calls them.
/// Renames a file, in place of any that has the new name.
/// @param from Its path.
/// @param to Its new path.
/// @return Whether it went well.
bool fileRename(const char* from, const char* to)
{
    return !stock<int(const char*, const char*)>(OPXY_STOCK(8fed0908))(from, to);
}
/// Deletes a file.
/// @param path The file.
/// @return Whether it went well; false too when there was none.
bool fileUnlink(const char* path)
{
    return !stock<int(const char*)>(OPXY_STOCK(8c0bd666))(path);
}
/// Makes a folder; one that is there already stays.
/// @param path The folder.
void makeFolder(const char* path)
{
    stock<int(const char*, u32)>(OPXY_STOCK(8c0bd5bc))(path, 0777);
}
// stock's directory listing (8c0be54a opendir, 8c0be6a4 readdir, 8c0be7b2 closedir): an
// entry's name is at offset 11 (stock's own use at 8c0ce46e). The audio role's start lists the mods
// with it, and sdkLoaderDirOpen (LoadOverlay.hpp) the folders stock opens, on either role.
/// Opens a folder to list it.
/// @param path The folder.
/// @return The listing, or null.
void* folderOpen(const char* path)
{
    return stock<void*(const char*)>(OPXY_STOCK(8c0be54a))(path);
}
/// The next entry of a folder.
/// @param folder The listing.
/// @return Its name, or null past the last.
const char* folderNext(void* folder)
{
    const unsigned char* const entry =
        stock<const unsigned char*(void*)>(OPXY_STOCK(8c0be6a4))(folder);
    return entry ? reinterpret_cast<const char*>(entry + 11) : nullptr;
}
/// Closes a listing.
/// @param folder The listing.
void folderClose(void* folder)
{
    stock<int(void*)>(OPXY_STOCK(8c0be7b2))(folder);
}
// A file written whole as <path>.part, closed, then renamed over <path> (the contract's
// atomic replace): <path> is always the old copy or the new one. With `stop`, asked before every
// piece, it can be given up (gave_way), and the old copy stays.
/// The last writeWhole was given up because its `stop` asked for it, so its false is no failure.
bool gave_way;
/// Writes a whole file, or leaves the old one as it was.
/// @param path The file.
/// @param data Its bytes.
/// @param bytes How many.
/// @param stop Asked before every 8 KiB; true gives the write up. Null: never.
/// @return Whether the file has the new bytes now.
bool writeWhole(const char* path, const void* data, u32 bytes, bool (*stop)() = nullptr)
{
    const u32 kPiece = 8192;
    gave_way = false;
    char part[160];
    u32 n = 0;
    while (path[n] && n < sizeof part - 6) {
        part[n] = path[n], ++n;
    }
    for (const char* c = ".part"; *c;) {
        part[n++] = *c++;
    }
    part[n] = 0;
    File* file = fileOpen(part, "wb");
    if (!file) {
        return false;
    }
    bool written = true;
    for (u32 at = 0; at < bytes && written && !gave_way; at += kPiece) {
        const u32 n = bytes - at < kPiece ? bytes - at : kPiece;
        if (stop && stop()) {
            gave_way = true;
        } else {
            written = fileWrite(static_cast<const unsigned char*>(data) + at, 1, n, file) == n;
        }
    }
    fileClose(file);
    if (gave_way) {
        fileUnlink(part);
        return false;
    }
    return written && fileRename(part, path);
}
/// A small file read whole into `to` (room + 1 bytes): its bytes, room + 1 when longer, ~0u when
/// there is none.
/// @param path The file.
/// @param to Receives the bytes.
/// @param room The most bytes the caller accepts.
/// @return The bytes read, or ~0u.
u32 readWhole(const char* path, unsigned char* to, u32 room)
{
    File* file = fileOpen(path, "rb");
    if (!file) {
        return ~0u;
    }
    const u32 n = fileRead(to, 1, room + 1, file);
    fileClose(file);
    return n;
}
/// Whether a file can be opened to read.
/// @param path The file.
/// @return True when it can.
bool fileExists(const char* path)
{
    File* file = fileOpen(path, "rb");
    if (!file) {
        return false;
    }
    fileClose(file);
    return true;
}

namespace contract = opxy::platform::contract;
namespace cont = opxy::platform::cont;
} // namespace
