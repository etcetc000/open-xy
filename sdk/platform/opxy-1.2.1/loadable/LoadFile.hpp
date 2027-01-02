/// @file
/// @brief A package file read, checked and placed: a synth in parts or a whole machine, within the
/// processor's budget.
#pragma once

#include "../drum/DrumMachines.hpp"
#include "../runtime/MachineRecord.hpp"
#include "../runtime/Registration.hpp"
#include "LoadBytes.hpp"
#include "LoadDescriptor.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadManifest.hpp"
#include "LoadOnChip.hpp"
#include "LoadPart.hpp"
#include "LoadPlan.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"
#include "LoadedVoices.hpp"

namespace {
/// The largest file read (the standard's limit).
/// 4 MiB.
const u32 kFileLimit = 4u << 20;
/// The reason for a file that is no longer the one the start read.
const u32 kChanged = 31; // the file isn't the one the start read
/// Check a whole file's sections and place what this processor runs of it.
/// @param s The slot.
/// @param f The file's copy, with room for kTokens tokens after it.
/// @param size The file's bytes.
/// @param o Set to what was placed.
/// @return 0, or the reason it is refused.
u32 placeFile(Slot& s, unsigned char* f, u32 size, Placed& o);

// The slot's voice pool, its voices and shared state in one block of its own
// (LoadedVoices.hpp), around the placed part's callback table (its entry 0); the Shift
// row's choices and defaults from DESC's Shift record.
static_assert(sizeof(loaded::Machine) == OPXY_LOAD_MACHINE_BYTES,
              "tooling/loadable/budgets.py MACHINE_BYTES");
/// One render target in all eight method tables, patched together by the on-chip loader.
/// @param flags The row's index: which methods the synth has of its own.
#define OPXY_LOAD_ROW(flags) OPXY_LOADED_ROW(flags, opxy::platform::kVoiceDefaultMethod.pointer())
/// The method tables stock calls loaded synths' voices through.
/// @return One row of methods for each variant.
extern "C" loaded::Methods sdk_loaded_vtables[loaded::kVariants] __asm__("sdk_loaded_vtables");
/// The method tables' rows, by the machine's variant.
loaded::Methods sdk_loaded_vtables[loaded::kVariants]
#if defined(__bfin__)
    __attribute__((section(".rodata.sdk_loaded_vtables")))
#endif
    = {OPXY_LOAD_ROW(0), OPXY_LOAD_ROW(1), OPXY_LOAD_ROW(2), OPXY_LOAD_ROW(3),
       OPXY_LOAD_ROW(4), OPXY_LOAD_ROW(5), OPXY_LOAD_ROW(6), OPXY_LOAD_ROW(7)};
#undef OPXY_LOAD_ROW
// The number of every loaded synth's shared blob in the on-chip loader (kSharedNumber).
/// @cond
__asm__(".global sdk_loaded_engine_id\n.set sdk_loaded_engine_id, 0xfffffffe");
/// @endcond
/// Build a placed synth's voices and shared state in a block of its own.
/// @param s The slot, whose machine is set.
/// @param d The file's descriptor (DESC).
/// @param bytes Its size.
/// @param audio The placed audio part, whose entry 0 is its callback table.
/// @param shape The voices and state it needs.
/// @return 0, 13 when entry 0 can't be the table, or 17 when there is no room.
u32 buildMachine(Slot& s, const unsigned char* d, u32 bytes, const Part& audio,
                 const loaded::Shape& shape)
{
    const u32 table = audio.entries[0] - audio.at; // partHead: in the image
    if (table % 4 || audio.image - table < sizeof(loaded::Audio)) {
        return 13;
    }
    const u32 at = take(s, loaded::blockBytes(shape), loaded::blockAlign(shape));
    if (!at) {
        return 17;
    }
    const unsigned char* row = descRecord(d, bytes, 1, kShiftBytes);
    s.machine =
        loaded::build(atAddress(at), sdk_loaded_vtables, static_cast<u8>(s.number), shape,
                      reinterpret_cast<const loaded::Audio*>(atAddress(audio.entries[0])),
                      (get32(d + 8) & 1) != 0, row ? row + 1 : nullptr, row ? row + 9 : nullptr,
                      reinterpret_cast<const u32*>(opxy::platform::kPitchIncrements.pointer()),
                      (get32(d + 8) & 16) != 0);
    return 0;
}
// What stock keeps on the GUI processor's heap of a page's artwork once it has parsed it, from the
// SVG's text (tooling/loadable/budgets.py artworkBytes): a fixed part, and so much an element (`<`
// and a letter), an attribute (`="`) and a path command (a command letter in a `d` attribute).
// Measured on the device for the 72 pages the catalog then held (20 to 294 KB each): this is at or
// above every one of them, 18% above in all. `texts` counts its `<text` elements.
/// @var kArtwork
/// Bytes counted for any page.
/// @var kArtworkElement
/// Bytes for each element.
/// @var kArtworkAttribute
/// Bytes for each attribute.
/// @var kArtworkCommand
/// Bytes for each path command.
const u32 kArtwork = 4096, kArtworkElement = 256, kArtworkAttribute = 16, kArtworkCommand = 32;
/// Estimate what stock keeps of a page's artwork, by the sizes above.
/// @param t The SVG's text.
/// @param n Its bytes.
/// @param texts Set to the number of text elements.
/// @return Bytes of the GUI processor's heap.
u32 svgBytes(const unsigned char* t, u32 n, u32& texts)
{
    u32 elements = 0;
    u32 attributes = 0;
    u32 commands = 0;
    bool path = false;
    texts = 0;
    for (u32 i = 0; i < n; ++i) {
        const u32 c = t[i];
        const u32 next = i + 1 < n ? t[i + 1] : 0;
        if (path) {
            if (c == '"') {
                path = false;
            } else {
                for (const char* m = "MmLlHhVvCcSsQqTtAaZz"; *m; ++m) {
                    commands += c == static_cast<u32>(*m);
                }
            }
        } else if (c == '<' && (next & 0xdf) - 'A' < 26u) {
            ++elements;
            texts += n - i > 5 && same(t + i + 1, "text");
        } else if (c == '=' && next == '"') {
            ++attributes;
            path = i >= 2 && t[i - 1] == 'd' &&
                   (t[i - 2] == ' ' || t[i - 2] == '\t' || t[i - 2] == '\r' || t[i - 2] == '\n');
            ++i;
        }
    }
    return kArtwork + kArtworkElement * elements + kArtworkAttribute * attributes +
           kArtworkCommand * commands;
}
/// The manifest's checks (contract::checkManifest) against this runtime.
/// @param s The slot, whose ID the manifest must have.
/// @param kind The kind the file's head names, or null.
/// @param text The manifest.
/// @param bytes Its size.
/// @param tokens Scratch for its values: kTokens.
/// @param name Set to its display name (16 bytes).
/// @param minor Set to the interface's minor version it states.
/// @param need Set to the service or import that is missing.
/// @return 0, or the reason it is refused.
u32 checkManifest(const Slot& s, const contract::Kind* kind, const unsigned char* text, u32 bytes,
                  contract::Token* tokens, char* name, u32& minor, char (&need)[32])
{
    return contract::checkManifest(text, bytes, tokens, s.id, kind, kOs, kImport, kAbiMajor,
                                   kAbiMinor, sdk_loader_capabilities, sdk_loader_capability_count,
                                   name, minor, need, sizeof need);
}
/// Whether a slot's package is a drum kit.
/// @param s The slot.
/// @return False too when its kind isn't known.
bool isKit(const Slot& s)
{
    return s.kind && s.kind->code == opxy::platform::machine_kind::kDrum;
}

// BEGIN read file
/// A whole file in memory: 0, or why it isn't the one its head's CRC names (4) or the start found
/// (31).
/// @param s The slot, given the file's CRC-32 the first time.
/// @param f The file's copy, whose CRC field is cleared.
/// @param size Its bytes.
/// @return 0, 4 or 31.
u32 checkWhole(Slot& s, unsigned char* f, u32 size)
{
    const u32 crc = get32(f + 12);
    put16(f + 12, 0);
    put16(f + 14, 0);
    if (crc32(0, f, size) != crc) {
        return 4;
    }
    stageEnd(StageCheck);
    if (s.registered && crc != s.crc) {
        return kChanged; // both processors run the file they compared
    }
    s.crc = crc;
    return 0;
}
/// One file: read whole into a temporary heap block (its load overhead, given back before the next
/// file), its whole CRC checked, then placed from that copy (placeFile). A refused file gives back
/// every block its slot took.
/// @param s The slot.
/// @param file The open package.
/// @param o Set to what was placed.
/// @return 0, or the reason it is refused.
u32 place(Slot& s, File* file, Placed& o)
{
    unsigned char head[kHead];
    if (!fileReadAt(file, 0, head, kHead)) {
        return 2;
    }
    const u32 size = get32(head + 8);
    if (!same(head, "XYMD") || get16(head + 6) != kHead) {
        return 2;
    }
    if (size < kHead || size % 4 || size > kFileLimit) {
        return 3;
    }
    o.fileBytes = s.fileBytes = size;
    // The file, then room for the manifest's values (contract::Token, word-aligned after the file).
    unsigned char* const f =
        static_cast<unsigned char*>(heapTake(size + contract::kTokens * sizeof(contract::Token)));
    if (!f) {
        return 17;
    }
    file_at = static_cast<u32>(reinterpret_cast<Address>(f));
    copy(f, head, kHead);
    unsigned char extra;
    u32 reason = fileRead(f + kHead, 1, size - kHead, file) != size - kHead ||
                         fileRead(&extra, 1, 1, file) != 0
                     ? 3
                     : 0;
    stageEnd(StageRead);
    if (!reason) {
        reason = placeFile(s, f, size, o);
    }
    heapGive(f);
    if (reason) {
        giveBack(s);
    }
    return reason;
}

// END read file
/// Whether [a, a + n) and [b, b + m) share a byte.
/// @param a The first range's start.
/// @param n Its size.
/// @param b The second range's start.
/// @param m Its size.
/// @return False when either is empty.
bool overlap(u32 a, u32 n, u32 b, u32 m)
{
    return n && m && a < b + m && b < a + n;
}
/// Whether this processor's budget has room for the slot beside what is loaded. In standard memory
/// that room holds the file too while it is read. What the slot itself counts is known once it was
/// loaded (counts).
/// @param s The slot.
/// @return Whether it may be loaded.
bool inBudget(const Slot& s)
{
    const u32 budget = audio_role ? heapBudget() : guiBudget();
    const u32 held = countedNow(!audio_role);
    return held + (audio_role ? s.counted : s.countedGui) + (fullMemory() ? 0 : s.fileBytes) <=
           budget;
}
/// What the slot counts against each processor's budget, known from here on.
/// @param s The slot.
/// @param counted Bytes on the audio processor.
/// @param countedGui Bytes on the GUI processor.
/// @return False when it doesn't fit beside what is loaded now. At a start only an extension is
/// asked.
bool counts(Slot& s, u32 counted, u32 countedGui)
{
    s.counted = counted;
    s.countedGui = countedGui;
    return (s.pool != contract::Extensions && !s.registered) || inBudget(s);
}
/// Where the file's CONT holds the artwork at `path`, or (null) its first, for sdkLoaderSvg.
/// @param s The slot, given the artwork's offset, size and CRC-32.
/// @param f The file's copy.
/// @param size Its bytes.
/// @param path The artwork's path in the package, or null.
/// @return Whether there is one.
bool findArtwork(Slot& s, unsigned char* f, u32 size, const char* path)
{
    Memory m = {f, size};
    cont::Walk w{};
    s.artBytes = 0;
    if (cont::start(w, &m, &memoryReadAt)) {
        while (cont::next(w)) {
            if (!w.size ||
                !(path ? sameText(w.name, path) : after(w.name, "display/") != nullptr)) {
                continue;
            }
            s.artAt = w.data;
            s.artBytes = w.size;
            s.artCrc = crc32(0, f + w.data, w.size);
            return true;
        }
    }
    return false;
}
// ---- A whole machine: any kind's, but a synth in parts ----
// Its file holds the objects a build links in for it as one part (MACH), whose entry is its
// MachineRecord (tooling/loadable/packing.py link_body). Each processor places the whole part, as
// each runs the whole module. Its registrars reach the loader's (sdkLoaderRegisterEngine), which
// only take the stock record they are given: the slot registers a record of its own, with its own
// factory and names, so stock never holds a pointer into the part's record and a refused part can
// be freed.
/// The stock record the part being placed has just registered (sdkLoaderRegisterEngine).
Record* offered_record;
/// The calls it handed over, a tape machine alone (sdkLoaderTapeAttach).
const opxy::platform::TapeClient* offered_tape;
// A part's record, and each table the base reads that the record points to, grows only at its end,
// with a new minor version of the interface; a file that states an older one has the shorter one. The
// base reads a copy as long as its own, the fields the file is too old for zero (placedTable). When
// one of them grows, give what it was the offset of the first new field, and add a line to its
// list: {the new minor, sizeof it} (tooling/loadable_abi.py SIZES checks it). A table reached
// through one of these tables is not copied and never grows: new data for it goes behind a new
// pointer at the end of the table that points to it. PlayerSaved never grows either: it leads
// PlayerSavedMore.
/// A record's size from one minor version of the interface on.
struct RecordSize {
    /// The first minor version with this size.
    u32 minor;
    /// The record's bytes.
    u32 bytes;
};
namespace op = opxy::platform; // the records and tables below
/// The sizes a MachineRecord has had, oldest first.
constexpr RecordSize kMachineSizes[] = {{0, sizeof(op::MachineRecord)}};
/// The sizes an ExtensionRecord has had, oldest first.
constexpr RecordSize kExtensionSizes[] = {{0, 56}, {7, sizeof(op::ExtensionRecord)}};
/// The sizes each table a MachineRecord points to has had.
constexpr RecordSize kSynthControlsSizes[] = {{0, sizeof(op::SynthControls)}};
/// The sizes this table a MachineRecord points to has had.
constexpr RecordSize kLfoMachineSizes[] = {{0, sizeof(op::LfoMachine)}};
/// The sizes this table a MachineRecord points to has had.
constexpr RecordSize kSampleMachineSizes[] = {{0, 52}, {5, sizeof(op::SampleMachine)}};
/// The sizes this table a MachineRecord points to has had.
constexpr RecordSize kDrumMachineSizes[] = {{0, sizeof(op::DrumMachine)}};
/// The sizes this table a MachineRecord points to has had.
constexpr RecordSize kDrumModelEditSizes[] = {{0, sizeof(op::DrumModelEdit)}};
/// The sizes this table a MachineRecord points to has had.
constexpr RecordSize kDrumKitSizes[] = {{0, sizeof(op::DrumKit)}};
/// The sizes this table a MachineRecord points to has had.
constexpr RecordSize kDrumSendKitSizes[] = {{0, sizeof(op::DrumSendKit)}};
/// The sizes this table a MachineRecord points to has had.
constexpr RecordSize kStageSizes[] = {{0, sizeof(op::track_stage::Stage)}};
/// The sizes this table a MachineRecord points to has had.
constexpr RecordSize kOwnerSizes[] = {{0, sizeof(op::telemetry::Owner)}};
/// The sizes this table a MachineRecord points to has had.
constexpr RecordSize kControlMachineSizes[] = {{0, sizeof(op::ControlMachine)}};
/// The sizes a player's Player (which its record's PlayerEntry gives) and its tables have had.
constexpr RecordSize kPlayerSizes[] = {{0, sizeof(op::Player)}};
/// The sizes this table of a player has had.
constexpr RecordSize kPlayerShiftSizes[] = {{0, sizeof(op::PlayerShift)}};
/// The sizes this table of a player has had.
constexpr RecordSize kPlayerGlobalSizes[] = {{0, sizeof(op::PlayerGlobal)}};
/// The sizes each table an ExtensionRecord points to has had.
constexpr RecordSize kHooksSizes[] = {{0, sizeof(opxy::extensions::Hooks)}};
/// The recorder capability selects this table in place of ordinary hooks.
constexpr RecordSize kRecorderHooksSizes[] = {{0, sizeof(op::RecorderHooks)}};
/// The sizes this table an ExtensionRecord points to has had.
constexpr RecordSize kMotionHooksSizes[] = {{0, sizeof(opxy::extensions::MotionHooks)}};
/// The sizes this table an ExtensionRecord points to has had.
constexpr RecordSize kLiveInputSizes[] = {{0, sizeof(op::LiveInput)}};
/// The sizes this table an ExtensionRecord points to has had.
constexpr RecordSize kRegistrationSizes[] = {{0, 20}, {12, sizeof(op::master_processor::Registration)}};
/// The sizes this table an ExtensionRecord points to has had.
constexpr RecordSize kDrumlinePageSizes[] = {{0, sizeof(op::DrumlinePage)}};
/// The sizes this table an ExtensionRecord points to has had.
constexpr RecordSize kEditorSizes[] = {{0, sizeof(opxy::studio::Editor)}};
/// The sizes this table an ExtensionRecord points to has had.
constexpr RecordSize kStudioPlayerSizes[] = {{0, sizeof(opxy::studio::Player)}};
/// Whether a list of sizes is one the procedure above keeps: minor versions and sizes rising, each size
/// a whole number of words, the last this base's.
/// @tparam T The record or table.
/// @tparam N How many sizes it has had.
/// @param sizes Those sizes, oldest first.
/// @return True when it is.
template <class T, u32 N> constexpr bool sizesKept(const RecordSize (&sizes)[N])
{
    for (u32 i = 0; i < N; ++i) {
        if (sizes[i].bytes % 4 || (i && (sizes[i].minor <= sizes[i - 1].minor ||
                                         sizes[i].bytes <= sizes[i - 1].bytes))) {
            return false;
        }
    }
    return sizes[N - 1].bytes == sizeof(T);
}
static_assert(sizesKept<op::MachineRecord>(kMachineSizes), "kMachineSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::ExtensionRecord>(kExtensionSizes), "kExtensionSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::SynthControls>(kSynthControlsSizes), "kSynthControlsSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::LfoMachine>(kLfoMachineSizes), "kLfoMachineSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::SampleMachine>(kSampleMachineSizes), "kSampleMachineSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::DrumMachine>(kDrumMachineSizes), "kDrumMachineSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::DrumModelEdit>(kDrumModelEditSizes), "kDrumModelEditSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::DrumKit>(kDrumKitSizes), "kDrumKitSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::DrumSendKit>(kDrumSendKitSizes), "kDrumSendKitSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::track_stage::Stage>(kStageSizes), "kStageSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::telemetry::Owner>(kOwnerSizes), "kOwnerSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::ControlMachine>(kControlMachineSizes), "kControlMachineSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::Player>(kPlayerSizes), "kPlayerSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::PlayerShift>(kPlayerShiftSizes), "kPlayerShiftSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::PlayerGlobal>(kPlayerGlobalSizes), "kPlayerGlobalSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::RecorderHooks>(kRecorderHooksSizes), "kRecorderHooksSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<opxy::extensions::Hooks>(kHooksSizes), "kHooksSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<opxy::extensions::MotionHooks>(kMotionHooksSizes), "kMotionHooksSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::LiveInput>(kLiveInputSizes), "kLiveInputSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::master_processor::Registration>(kRegistrationSizes), "kRegistrationSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<op::DrumlinePage>(kDrumlinePageSizes), "kDrumlinePageSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<opxy::studio::Editor>(kEditorSizes), "kEditorSizes: rising, in words, ending at this base's size");
static_assert(sizesKept<opxy::studio::Player>(kStudioPlayerSizes), "kStudioPlayerSizes: rising, in words, ending at this base's size");
/// The room the copies of a whole machine's or player's record and tables take, at most.
constexpr u32 kMachineRoom =
    sizeof(op::MachineRecord) + sizeof(op::SynthControls) + sizeof(op::LfoMachine) + sizeof(op::SampleMachine) +
    sizeof(op::DrumMachine) + sizeof(op::DrumModelEdit) + sizeof(op::DrumKit) + sizeof(op::DrumSendKit) +
    sizeof(op::track_stage::Stage) + sizeof(op::telemetry::Owner) + sizeof(op::ControlMachine) +
    sizeof(op::Player) + sizeof(op::PlayerShift) + sizeof(op::PlayerGlobal) + 14 * 3;
/// The room the copies of an extension's record and tables take, at most.
constexpr u32 kExtensionRoom =
    sizeof(op::ExtensionRecord) + sizeof(op::RecorderHooks) + sizeof(opxy::extensions::MotionHooks) +
    sizeof(op::LiveInput) + sizeof(op::master_processor::Registration) + sizeof(op::DrumlinePage) +
    sizeof(opxy::studio::Editor) + sizeof(opxy::studio::Player) + 8 * 3;
// BEGIN placed record
/// Where a placed part's record and tables are copied: the block after the part.
struct TableRoom {
    /// @var TableRoom::first
    /// The part's first address.
    /// @var TableRoom::end
    /// The address past its image: what is copied must be inside.
    /// @var TableRoom::minor
    /// The interface's minor version its file states.
    /// @var TableRoom::at
    /// The block's next free address.
    /// @var TableRoom::top
    /// The address past the block.
    u32 first, end, minor, at, top;
    /// Set when something to copy was not inside the part, or did not fit.
    bool bad;
};
/// The bytes a record or table has for a minor version.
/// @tparam N How many sizes it has had.
/// @param sizes Those sizes, oldest first.
/// @param minor The minor version.
/// @return Its bytes then.
template <u32 N> u32 sizeFor(const RecordSize (&sizes)[N], u32 minor)
{
    u32 bytes = sizes[0].bytes;
    for (const RecordSize& size : sizes) {
        if (size.minor <= minor) {
            bytes = size.bytes;
        }
    }
    return bytes;
}
/// Copy a record or table of the part to the room, as long as this base's, the fields its file is
/// too old for zero.
/// @tparam T The record or table.
/// @tparam N How many sizes it has had.
/// @param r The room.
/// @param sizes Those sizes.
/// @param table Where it is in the part, or null.
/// @return The copy; null for null, and with `r.bad` set for one not inside the part or without
/// room.
template <class T, u32 N> T* placedTable(TableRoom& r, const RecordSize (&sizes)[N], const T* table)
{
    if (!table) {
        return nullptr;
    }
    const u32 bytes = sizeFor(sizes, r.minor);
    const u32 from = static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(table));
    const u32 room = (static_cast<u32>(sizeof(T)) + 3) & ~3u;
    if (from % 4 || from < r.first || from > r.end || bytes > r.end - from || r.at > r.top ||
        room > r.top - r.at) {
        r.bad = true;
        return nullptr;
    }
    unsigned char* const to = atAddress(r.at);
    copy(to, atAddress(from), bytes);
    for (u32 i = bytes; i < sizeof(T); ++i) {
        to[i] = 0;
    }
    r.at += room;
    return reinterpret_cast<T*>(to);
}
// END placed record
/// The room after a placed part, for copies of its record and tables.
/// @param part The part, whose first block is that room.
/// @param bytes The block's bytes.
/// @param minor The interface's minor version its file states.
/// @return The room.
TableRoom roomAfter(const Part& part, u32 bytes, u32 minor)
{
    return {part.at, part.at + part.image, minor, part.blockAt[0], part.blockAt[0] + bytes, false};
}
/// Copy a whole machine's record and the tables it points to, and point the copy at theirs.
/// @param r The room.
/// @param entry The record in the part.
/// @return The copy, or null when something was not inside the part.
const op::MachineRecord* placedMachine(TableRoom& r, u32 entry)
{
    op::MachineRecord* const m =
        placedTable(r, kMachineSizes, reinterpret_cast<const op::MachineRecord*>(static_cast<__UINTPTR_TYPE__>(entry)));
    if (m) {
        m->controls = placedTable(r, kSynthControlsSizes, m->controls);
        m->lfo = placedTable(r, kLfoMachineSizes, m->lfo);
        m->sample = placedTable(r, kSampleMachineSizes, m->sample);
        m->drum = placedTable(r, kDrumMachineSizes, m->drum);
        m->model_edit = placedTable(r, kDrumModelEditSizes, m->model_edit);
        m->kit = placedTable(r, kDrumKitSizes, m->kit);
        m->send = placedTable(r, kDrumSendKitSizes, m->send);
        m->stage = placedTable(r, kStageSizes, m->stage);
        m->audio = placedTable(r, kOwnerSizes, m->audio);
        m->control = placedTable(r, kControlMachineSizes, m->control);
    }
    return r.bad ? nullptr : m;
}
/// Copy the Player a player's record gives, with its Shift row and device-wide state's calls, and
/// point the copy at theirs. Its PlayerSaved stays in the part.
/// @param r The room.
/// @param p The Player in the part, or null.
/// @return The copy, or null.
const op::Player* placedPlayer(TableRoom& r, const op::Player* p)
{
    op::Player* const own = placedTable(r, kPlayerSizes, p);
    if (own) {
        own->shift = placedTable(r, kPlayerShiftSizes, own->shift);
        own->global = placedTable(r, kPlayerGlobalSizes, own->global);
    }
    return r.bad ? nullptr : own;
}
/// Copy an extension's record and the tables it points to, and point the copy at theirs.
/// @param r The room.
/// @param entry The record in the part.
/// @return The copy, or null when something was not inside the part.
const op::ExtensionRecord* placedExtension(TableRoom& r, u32 entry)
{
    op::ExtensionRecord* const e =
        placedTable(r, kExtensionSizes, reinterpret_cast<const op::ExtensionRecord*>(static_cast<__UINTPTR_TYPE__>(entry)));
    if (e) {
        if (e->claims & op::recorder_claim) {
#ifdef OPXY_RECORDER
            constexpr unsigned char need[] = "recorder.stereo";
            if (!contract::offers(sdk_loader_capabilities, sdk_loader_capability_count, need, sizeof need - 1)) {
                return nullptr;
            }
            const auto* panel = placedTable(r, kRecorderHooksSizes, reinterpret_cast<const op::RecorderHooks*>(e->hooks));
            e->hooks = panel ? &panel->events : nullptr;
#else
            return nullptr;
#endif
        } else {
            e->hooks = placedTable(r, kHooksSizes, e->hooks);
        }
        e->motion = placedTable(r, kMotionHooksSizes, e->motion);
        e->live = placedTable(r, kLiveInputSizes, e->live);
        e->master = placedTable(r, kRegistrationSizes, e->master);
        e->page = placedTable(r, kDrumlinePageSizes, e->page);
        e->editor = placedTable(r, kEditorSizes, e->editor);
        e->player = placedTable(r, kStudioPlayerSizes, e->player);
    }
    return r.bad ? nullptr : e;
}
/// Turn Four LFOs on for an extension that asks (extension/MultiLfo.hpp), before stock reads the first
/// project, as long samples are. Its memory is a block of the slot's on the GUI processor, counted.
/// @param s The slot, whose record is held.
/// @return 0, or the reason it is refused.
u32 turnLfosOn(Slot& s)
{
#ifdef OPXY_MULTI_LFO
    if (op::multi_lfo::enabled()) {
        return contract::kConflict;
    }
    u32 memory = 0;
    if (!audio_role) {
        if (!counts(s, s.counted, s.countedGui + op::lfo_room_bytes)) {
            return kOverBudget;
        }
        memory = take(s, op::lfo_room_bytes, 4);
        if (!memory) {
            return 17;
        }
        clear(memory, memory + op::lfo_room_bytes);
    }
    return op::multi_lfo::turnOn(s.extension, atAddress(memory)) ? 0 : contract::kConflict;
#else
    (void)s;
    return contract::kConflict;
#endif
}
/// Place a whole machine's, player's or extension's part and take its record from it.
/// @param s The slot.
/// @param f The file's copy.
/// @param size Its bytes.
/// @param section Each known section's start in the copy, or null.
/// @param bytes Each one's size.
/// @param o Set to what was placed.
/// @return 0, or the reason it is refused.
u32 placeMachine(Slot& s, unsigned char* f, u32 size, const unsigned char* const* section,
                 const u32* bytes, Placed& o)
{
    PartHead head{};
    if (!section[kMach]) {
        return 12;
    }
    if (partHead(section[kMach], bytes[kMach], 1, head)) {
        return 13;
    }
    const u32 counted = head.image + head.bss;
    // An extension's page is never the generic one, so stock keeps its artwork once it has shown.
    u32 artwork = 0;
    u32 texts;
    if (s.pool == contract::Extensions && findArtwork(s, f, size, nullptr)) {
        artwork = svgBytes(f + s.artAt, s.artBytes, texts);
    }
    // A player's big room (LoadRooms.hpp), on the GUI processor, which runs it.
    const u32 bigRoom = s.pool == contract::Players && !audio_role ? roomCounted(s) : 0;
    if (!counts(s, counted, counted + artwork + bigRoom)) {
        return kOverBudget;
    }
    // One block after the part, for the copies of its record and tables (placedTable). The heap budget
    // doesn't count it: 598 bytes for a machine, 224 for an extension, in this base.
    const u32 room = s.pool == contract::Extensions ? kExtensionRoom : kMachineRoom;
    const u32 roomAlign = 4;
    const u32 purpose = 0;
    if (const u32 reason = placePart(section[kMach], bytes[kMach], s, &room, &roomAlign, &purpose,
                                     1, 1, o.audio, o.need)) {
        return reason;
    }
    TableRoom tables = roomAfter(o.audio, room, o.minor);
    if (s.pool == contract::Extensions) {
        const auto* const record = placedExtension(tables, o.audio.entries[0]);
        if (!record) {
            return 13;
        }
        const u32 reason = contract::holdExtension(
            s.number, s.id, record, o.audio.at, o.audio.at + o.audio.image, o.audio.blockAt[0],
            tables.at, sizeFor(kEditorSizes, o.minor) / sizeof(void*),
            sizeFor(kStudioPlayerSizes, o.minor) / sizeof(void*), s.extension, o.need);
        if (reason) {
            return reason;
        }
        if (s.extension->lfos) {
            if (const u32 refused = turnLfosOn(s)) {
                return refused;
            }
        }
        if (!s.extension->sites) {
            return 0;
        }
        if (!contract::sitesReady(sites, sizeof sites / sizeof *sites, s.extension->sites)) {
            return contract::kSiteDiffers;
        }
        switchSites();
        return 0;
    }
    const auto* const made = placedMachine(tables, o.audio.entries[0]);
    if (!made || made->kind != (s.kind->code & ~contract::kWhole)) {
        return 13;
    }
    if (s.pool == contract::Players) { // it registers its row and its page alone
        const opxy::platform::Player* const p =
            made->player ? placedPlayer(tables, made->player->player()) : nullptr;
        if (!p || p->type() != s.number || !p->vtable || !p->page_ready || !made->register_screen) {
            return 13;
        }
        if (!audio_role && !placeRoom(static_cast<u32>(&s - slots))) {
            return 17;
        }
        s.made = made;
        s.player = p;
        if (!audio_role) {
            findArtwork(s, f, size, nullptr);
        }
        return 0;
    }
    if (!made->register_machine) {
        return 13;
    }
    offered_record = nullptr;
    offered_tape = nullptr;
    made->register_machine();
    Record* const own = offered_record;
    if (!own) {
        return 13;
    }
    s.made = made;
    s.own = own;
    s.tape = offered_tape;
    s.ownFactory = function<Factory>(own->factory);
    s.ownPage = own->page;
    o.flag = own->flag;
    for (u32 i = 0; i < 8; ++i) {
        const char* const label = function<ParameterName>(own->parameter_name)(i);
        for (u32 j = 0; j < 15 && label && label[j]; ++j) {
            o.labels[i][j] = label[j];
        }
        if (o.labels[i][0]) {
            o.parameters = i + 1;
        }
    }
    if (!audio_role && made->register_screen) {
        findArtwork(s, f, size, nullptr);
    }
    return 0;
}
u32 placeFile(Slot& s, unsigned char* f, u32 size, Placed& o)
{
    if (const u32 reason = checkWhole(s, f, size)) {
        return reason;
    }
    if (get16(f + 4) < kStandardMin || get16(f + 4) > kStandardMax) {
        return 5;
    }
    s.kind = kindOf(f);
    const u32 count = get16(f + 16);
    const u32 manifestAt = get32(f + 20);
    const u32 manifestBytes = get32(f + 24);
    const u32 tableEnd = kHead + 16 * count;
    if (count > kMaxSections || tableEnd > size || manifestBytes > kManifestLimit ||
        manifestAt % kAlign || manifestAt < tableEnd || manifestAt > size ||
        manifestBytes > size - manifestAt) {
        return 12;
    }
    if (const u32 reason =
            checkManifest(s, s.kind, f + manifestAt, manifestBytes,
                          reinterpret_cast<contract::Token*>(f + size), o.name, o.minor, o.need)) {
        return reason;
    }
    const unsigned char* section[kTagCount] = {};
    u32 bytes[kTagCount] = {};
    for (u32 k = 0; k < count; ++k) {
        const unsigned char* row = f + kHead + static_cast<Address>(16 * k);
        const u32 offset = get32(row + 4);
        const u32 length = get32(row + 8);
        if (offset % kAlign || offset < tableEnd || offset > size || length > size - offset ||
            overlap(offset, length, manifestAt, manifestBytes)) {
            return 12;
        }
        for (u32 j = 0; j < k; ++j) {
            const unsigned char* other = f + kHead + static_cast<Address>(16 * j);
            if (same(other, reinterpret_cast<const char*>(row)) ||
                overlap(offset, length, get32(other + 4), get32(other + 8))) {
                return 12;
            }
        }
        const u32 word = get32(row + 12);
        u32 t = 0;
        while (t < kTagCount && !same(row, kTags[t])) {
            ++t;
        }
        if (t == kTagCount || (word >> 8 & 255) > kTagMajors[t]) {
            if (word & kCritical) {
                return 20;
            }
            continue; // skipped: not read here, or a newer major this runtime may ignore
        }
        section[t] = f + offset;
        bytes[t] = length;
    }
    if (s.kind->code != contract::kSynth) {
        if (const u32 reason = placeMachine(s, f, size, section, bytes, o)) {
            return reason;
        }
        if (s.pool != contract::Players && s.pool != contract::Extensions &&
            (audio_role || (kPreload && s.kind->code == contract::kWhole))) {
            prepareL2(s, section, bytes, o.audio);
        }
        return 0;
    }
    if (!section[kDesc] || !section[kReqs] || !section[kAudp]) {
        return 12;
    }
    PartHead audioHead{};
    if (partHead(section[kAudp], bytes[kAudp], 1, audioHead)) {
        return 13;
    }
    // DESC: the record's flag, then (1.1) per parameter a record and the pool of choices,
    // each label NUL-terminated (tooling/loadable/descriptors.py encode_desc); (1.2) the display
    // record.
    const unsigned char* d = section[kDesc];
    if (bytes[kDesc] < 32 || get32(d) > 1) {
        return 12;
    }
    o.flag = get32(d);
    const u32 parameters = get32(d + 16);
    const u32 first = get32(d + 20);
    const u32 record = get32(d + 24);
    const u32 choices = get32(d + 28);
    if (parameters > 8 || first < 32 || first % 4 || first > 256 || record < 20 || record % 4 ||
        record > 256 || choices > 4096 ||
        first + record * parameters + 16 * choices > bytes[kDesc]) {
        return 12;
    }
    for (u32 i = 0; i < parameters; ++i) {
        const unsigned char* r = d + first + static_cast<Address>(record * i);
        if (r[15] || r[16] > 7 || r[18] > 3) {
            return 12;
        }
        o.lfo[i] = r[18];
        for (u32 j = 0; j < 16; ++j) {
            o.labels[i][j] = static_cast<char>(r[j]);
        }
    }
    for (u32 c = 0; c < choices; ++c) {
        if (d[first + record * parameters + 16 * c + 15]) {
            return 12;
        }
    }
    o.parameters = parameters;
    // DESC 1.4's voice record (LoadedVoices.hpp Shape): what the base's voice pool holds.
    if (!voiceShape(d, bytes[kDesc], o.shape)) {
        return 12;
    }
    if (!captionsValid(d, bytes[kDesc])) {
        return 12;
    }
    // REQS: each role's blocks, in order.
    const unsigned char* reqs = section[kReqs];
    // At most 4 a role: a GUI part that draws on its voice unit links its own voice array and
    // shared state.
    const u32 requests = bytes[kReqs] >= 8 ? get32(reqs) : 9;
    const u32 stride = bytes[kReqs] >= 8 ? get32(reqs + 4) : 0;
    if (requests > 8 || stride < 16 || stride % 4 || stride > 256 ||
        requests * stride > bytes[kReqs] - 8) {
        return 12;
    }
    u32 blockBytes[2][4];
    u32 blockAlign[2][4];
    u32 purposes[2][4];
    u32 blocks[2] = {};
    for (u32 k = 0; k < requests; ++k) {
        const unsigned char* r = reqs + 8 + static_cast<Address>(stride * k);
        const u32 role = r[0];
        const u32 purpose = r[1];
        const u32 n = get32(r + 4);
        const u32 a = get32(r + 8);
        if ((role != 1 && role != 2) || purpose < 1 || purpose > 4 || !powerOfTwo(a, 4, 4096) ||
            n >= 1u << 28) {
            return 12;
        }
        const u32 b = role - 1;
        if (blocks[b] == 4) {
            return 12;
        }
        blockBytes[b][blocks[b]] = n;
        blockAlign[b][blocks[b]] = a;
        purposes[b][blocks[b]++] = purpose;
    }
    // The budgets, known to both roles: what the audio part takes on the audio role, and what the
    // page takes on the GUI role: the descriptor, the GUI part and its blocks, its renderer and
    // frame.
    u32 counted = audioHead.image + audioHead.bss + loaded::blockBytes(o.shape) +
                  loaded::blockAlign(o.shape) - 1;
    for (u32 k = 0; k < blocks[0]; ++k) {
        counted += blockBytes[0][k];
    }
    u32 countedGui = bytes[kDesc];
    // The GUI part's sizes only when its head is good: others could wrap the sum, and the generic
    // page is shown.
    PartHead guiHead{};
    if (section[kGuip] && !partHead(section[kGuip], bytes[kGuip], 1, guiHead)) {
        countedGui += guiHead.image + guiHead.bss;
    }
    for (u32 k = 0; k < blocks[1]; ++k) {
        countedGui += blockBytes[1][k];
    }
    const DisplayRecord* shown;
    if (!displayRecord(d, bytes[kDesc], shown)) {
        countedGui += rendererBytes(*shown) + shown->frame;
    }
    if (!counts(s, counted, countedGui)) {
        return kOverBudget;
    }
    // AUDP: the audio part, placed now on the audio role (and, preloading, on the GUI role
    // for the benchmark).
    if (audio_role || kPreload) {
        if (const u32 reason = placePart(section[kAudp], bytes[kAudp], s, blockBytes[0],
                                         blockAlign[0], purposes[0], blocks[0], 1, o.audio, o.need)) {
            return reason;
        }
        if (const u32 reason = buildMachine(s, d, bytes[kDesc], o.audio, o.shape)) {
            return reason;
        }
        prepareL2(s, section, bytes, o.audio);
    }
    if (!audio_role) {
        // The GUI role keeps the descriptor, then places the GUI part when it can draw it;
        // any reason not to only means the generic page.
        const u32 at = take(s, bytes[kDesc], 4);
        if (!at) {
            return 17;
        }
        copy(atAddress(at), d, bytes[kDesc]);
        o.at = at;
        o.end = at + bytes[kDesc];
        o.display = displayRecord(atAddress(at), bytes[kDesc], o.record);
        if (!section[kGuip]) {
            o.display = 1;
        }
        // Its artwork, display/<asset> in CONT, read from the file when the page shows
        // (sdkLoaderSvg); a page without it is the generic page (5).
        if (!o.display) {
            char path[48] = "display/";
            for (u32 i = 0; i < 32 && o.record->asset[i]; ++i) {
                path[8 + i] = o.record->asset[i], path[9 + i] = 0;
            }
            if (!findArtwork(s, f, size, path)) {
                o.display = 5;
            }
        }
        u32 state = 0;
        for (u32 k = 0; k < blocks[1]; ++k) {
            state += purposes[1][k] == kDisplayState;
        }
        if (!o.display && !state) {
            o.display = 4;
        }
        const u32 before = s.taken;
        if (!o.display) {
            o.display = placePart(section[kGuip], bytes[kGuip], s, blockBytes[1], blockAlign[1],
                                  purposes[1], blocks[1], 2, o.gui, o.need);
        }
        if (!o.display) {
            o.rendererBytes = rendererBytes(*o.record) + o.record->frame;
            o.renderer = take(s, o.rendererBytes, 4);
            if (!o.renderer) {
                o.display = 17;
            }
        }
        if (o.display) {
            // The generic page: whatever the GUI part took goes back.
            while (s.taken > before) {
                giveLast(s);
            }
            return 0;
        }
        for (u32 k = 0; k < o.gui.blocks; ++k) {
            if (o.gui.purposes[k] == kDisplayState && !o.state) {
                o.state = o.gui.blockAt[k];
            }
            if (o.gui.purposes[k] == kControlState && !o.controlState) {
                o.controlState = o.gui.blockAt[k];
                o.controlBytes = blockBytes[1][k];
            }
        }
        clear(o.renderer, o.renderer + o.rendererBytes);
        return 0;
    }
    return 0;
}
} // namespace
