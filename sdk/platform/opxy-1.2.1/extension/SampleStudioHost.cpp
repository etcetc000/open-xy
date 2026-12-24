/// @file

// Sample Studio's capability, main board (opxy/sample_studio.hpp, docs/extensions/sample-studio.md): the
// library controller's and browser screen's entry branches (sample_studio_hooks.s) handed to the
// extension's editor, and the services it uses, each a stock call or global of OS 1.2.1.
#include <opxy/sample_studio.hpp>
#include <opxy/sample_engine.hpp>
#include "Barrier.hpp"
#include "DrumMachines.hpp"
#include "FileDelete.hpp"
#include "RetainedDrawing.hpp"
#include "Stock.hpp"
#include "StockSample.hpp"

/// Local name for `__INT32_TYPE__` in the sample library on the main board.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in the sample library on the main board.
using opxy::u32;
/// @brief Resolve byte for the sample library on the main board.
/// @param address Profile-specific location of the target.
/// @return Byte in the representation used by the sample library on the main board.
using opxy::platform::byte;
/// @brief Resolve stock for the sample library on the main board.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for the sample library on the main board.
using opxy::platform::stock;
using opxy::platform::word;
namespace studio = opxy::studio;

extern "C" {
u32 sdk_sample_studio_press(unsigned char* controller, const u32* event) __asm__("sdk_sample_studio_press");
u32 sdk_sample_studio_shift_press(unsigned char* controller, const u32* event) __asm__("sdk_sample_studio_shift_press");
u32 sdk_sample_studio_release(unsigned char* controller, u32 key) __asm__("sdk_sample_studio_release");
void sdk_sample_studio_turn(unsigned char* controller, u32 position, const i32* event) __asm__("sdk_sample_studio_turn");
void sdk_sample_studio_frame(void* screen, i32 elapsed) __asm__("sdk_sample_studio_frame");
/// @brief Delegate press to the original sample studio implementation.
/// @return Whether the gesture was handled by this path.
u32 sdk_sample_studio_stock_press(unsigned char*, const u32*) __asm__("sdk_sample_studio_stock_press");
/// @brief Delegate shift press to the original sample studio implementation.
/// @return Whether the gesture was handled by this path.
u32 sdk_sample_studio_stock_shift_press(unsigned char*, const u32*) __asm__("sdk_sample_studio_stock_shift_press");
/// @brief Delegate release to the original sample studio implementation.
/// @return Result of the original key release handler.
u32 sdk_sample_studio_stock_release(unsigned char*, u32) __asm__("sdk_sample_studio_stock_release");
/// @brief Delegate turn to the original sample studio implementation.
void sdk_sample_studio_stock_turn(unsigned char*, u32, const i32*) __asm__("sdk_sample_studio_stock_turn");
/// @brief Delegate frame to the original sample studio implementation.
void sdk_sample_studio_stock_frame(void*, i32) __asm__("sdk_sample_studio_stock_frame");
/// @brief The extension's editor (generated beside its object, tooling/extensions.py).
/// @return Pointer into the storage used for the sample library on the main board.
const opxy::studio::Editor* sdk_sample_studio_editor() __asm__("sdk_sample_studio_editor");
u32 sdk_sample_cache_stock_hash(const char*) __asm__("sdk_sample_cache_stock_hash");
/// @brief Return the worker's reference to the stock sample manager.
void sdk_sample_cache_sample_release(u32) __asm__("sdk_sample_cache_sample_release");
/// @brief The engine the sample pages treat a track as (DrumControlsStock.cpp): an owned page-2 or page-7
///     machine counts as the sampler or multisampler.
/// @return Layout identifier for this selection.
u32 sdk_sample_ui_engine(u32) __asm__("sdk_sample_ui_engine");
}

namespace {
// The library controller: its object, the renaming and delete-prompt flags in it,
// and the controller stack (five pointers, the count at +0x14), whose top is the library while it shows.
const u32 kLibrary = 0x0801f2fc, /**< Stock address for library in this firmware profile. */
    kRenaming = kLibrary + 0x50, /**< Profile constant for renaming in the sample library on the main board. */
    kDeletePrompt = kLibrary + 0x5c; /**< Profile constant for delete prompt in the sample library on the main board. */
const u32 kStack = 0x0801ed24, /**< Stock address for stack in this firmware profile. */
    kStackCount = 0x14; /**< Profile layout value for stack count in the sample library on the main board. */
/// Stock's region table counter, bumped before the table goes to the voices (8d58938c), as its slicer does.
OPXY_STOCK_AT(kRegionChanges, 840a0530);
/// Stock's "samples changed" byte: its refresh (8d593594) gathers the keys' files and clears it.
OPXY_STOCK_AT(kSamplesChanged, 840a052d);
/// The selected track's held notes, one byte a note (non-zero while held).
OPXY_STOCK_AT(kNoteMap, 86bda258);
// Stock's sample cache: the manager (its lock at +4), the map and a node's fields.
/// Stock sample cache manager, with its lock at offset 4.
OPXY_STOCK_AT(kSampleManager, 84048894);
const u32 kCacheMap = 0x08039f24; /**< Stock address for cache map in this firmware profile. */
const u32 kNodeObject = 0x14, /**< Profile layout value for node object in the sample library on the main board. */
    kNodeCount = 0x18, /**< Profile layout value for node count in the sample library on the main board. */
    kNodeUnwanted = 0x1c, /**< Profile layout value for node unwanted in the sample library on the main board. */
    kNodeLoaded = 0x1d; /**< Profile layout value for node loaded in the sample library on the main board. */
/// Stock's heap (mutex, mspace).
const u32 kHeap = 0x08036aa4;
}  // namespace

namespace opxy { namespace studio {
// ---------------------------------------------------------------- both boards
u32 now_us() {
    u32 t[2] = {0, 0};
    stock<void(u32*)>(OPXY_STOCK(8d5be3a0))(t);
    return t[0];
}
u32 now_ms() {
    u32 time[2] = {0, 0};
    stock<void(u32*)>(OPXY_STOCK(8d5be3a0))(time);
    return time[0] / 1000u + time[1] * 4294967u;
}
void barrier() { opxy::platform::barrier(); }
u32 cycles() {
    u32 c;
    __asm__ volatile("%0 = CYCLES;" : "=d"(c));
    return c;
}
void log(u32 line, const char* format, i32 a, i32 b, i32 c, i32 d, i32 e, i32 f, i32 g, i32 h, i32 i, i32 j, i32 k,
         i32 l) {
    stock<void(u32, const char*, u32, const char*, ...)>(OPXY_STOCK(8c042efc))(3, "sample_studio/editor.cpp", line, format, a, b, c, d, e,
                                                                     f, g, h, i, j, k, l);
}
void log_audio(u32 line, const char* format, i32 a, i32 b, i32 c, i32 d, i32 e, i32 f) {
    stock<void(u32, const char*, u32, const char*, ...)>(OPXY_STOCK(8c042efc))(3, "sample_studio/player.cpp", line, format, a, b,
                                                                     c, d, e, f);
}
void post(void (*job)(u32), void (*done)(u32), u32 arg) {
    stock<void(u32, u32, void (*)(u32), void (*)(u32))>(OPXY_STOCK(8d4dd728))(arg, 0, job, done);
}
File* file_open(const char* path, const char* mode) { return stock<File*(const char*, const char*)>(OPXY_STOCK(8fed0348))(path, mode); }
u32 file_read(void* to, u32 size, u32 count, File* file) {
    return stock<u32(void*, u32, u32, File*)>(OPXY_STOCK(8fed05bc))(to, size, count, file);
}
u32 file_write(const void* from, u32 size, u32 count, File* file) {
    return stock<u32(const void*, u32, u32, File*)>(OPXY_STOCK(8fed0780))(from, size, count, file);
}
void file_close(File* file) { stock<int(File*)>(OPXY_STOCK(8fed00ae))(file); }
bool rename_file(const char* from, const char* to) { return stock<u32(const char*, const char*)>(OPXY_STOCK(8c040bd8))(from, to) != 0; }
bool remove_file(const char* path) { return opxy::platform::delete_file(path); }
void make_folder(const char* path) { stock<i32(const char*, u32)>(OPXY_STOCK(8c0bd5bc))(path, 0); }
bool file_exists(const char* path) {
    File* file = file_open(path, "rb");
    if (!file) return false;
    file_close(file);
    return true;
}

// ---------------------------------------------------------------- main board
void* allocate(u32 bytes) {
    stock<void(u32, i32)>(OPXY_STOCK(8c03e6f4))(word(kHeap), -1);
    void* block = stock<void*(u32, u32)>(OPXY_STOCK(8c048788))(word(kHeap + 4), bytes);
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(word(kHeap), 0, 0, 0);
    return block;
}
void release(void* block) { stock<void(void*)>(OPXY_STOCK(8d4d2910))(block); }
namespace {
/// Fixed storage for popup text in the sample library on the main board.
char popup_text[32];
}
void popup(const char* text) {
    u32 n = 0;
    for (; n + 1 < sizeof popup_text && text[n]; ++n) popup_text[n] = text[n];
    popup_text[n] = 0;
    stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))(popup_text, 1, 0, 0x3f000000u);
}
bool library_on_top() {
    const u32 count = word(kStack + kStackCount);
    return count >= 1 && count <= 5 && word(kStack + 4 * (count - 1)) == kLibrary;
}
bool library_busy() { return byte(kRenaming) || byte(kDeletePrompt); }
u32 selected_track() { return byte(opxy::platform::kSelectedTrack); }
u32 sample_engine(u32 track) { return sdk_sample_ui_engine(track); }
// Stock's drum sampler, Drumline (engine 4, "dbox") or a synthesis drum kit: pads, each at its own pitch.
bool drum_track(u32 track) {
    if (track >= 8) return false;
    const u32 id = opxy::platform::track_engine(track);
    return sdk_sample_ui_engine(track) == engine_drum || id == 4 || sdk_drum_machine(id) != nullptr;
}
u32 selected_key(u32 track) { return opxy::platform::drum_selected_key(track); }
bool shift_held() { return opxy::platform::shift_held(); }
u32 project_bpm_x10() { return opxy::platform::project_bpm_x10(); }
u32 track_engine(u32 track) { return opxy::platform::track_engine(track); }
namespace {
/// Stock's string: the text inline at +4 up to 15 characters, else a pointer there; size, capacity.
struct StockString {
    /// Retained head for the sample library on the main board.
    u32 head;
    /// Shared storage for the sample library on the main board.
    union {
        /// Displayed character storage.
        char text[16];
        /// Storage for the current payload.
        char* data;
    };
    u32 size, /**< Extent of the supplied storage. */
        capacity; /**< Maximum number of elements available before an overflow. */
};
static_assert(sizeof(StockString) == 0x1c, "stock's string: the text at +4, its capacity at +0x18");
}
// The highlighted file's full path ("" for a folder or nothing), as stock's press reads it:
// 8c0a84b4(&string, 8c0ad5dc()), the library tree's highlighted entry.
bool highlighted(char* out, u32 size) {
    if (!out || !size) return false;
    StockString text;
    __builtin_memset(&text, 0, sizeof text);
    const u32 tree = stock<u32()>(OPXY_STOCK(8c0ad5dc))();
    stock<void(StockString*, u32)>(OPXY_STOCK(8c0a84b4))(&text, tree);
    const char* chars = text.capacity >= 16 ? text.data : text.text;
    u32 n = 0;
    for (; chars && n + 1 < size && n < text.size && chars[n]; ++n) out[n] = chars[n];
    out[n] = 0;
    if (text.capacity >= 16 && text.data) stock<void(void*)>(OPXY_STOCK(8d4d2910))(text.data);
    return n > 0;
}
// The last highlighted file stock keeps (96 bytes).
bool highlight_seen() { return byte(OPXY_STOCK(84039408)) != 0; }
void stop_audition() { stock<void()>(OPXY_STOCK(8c0a1454))(); }
// Stock's library caches its listing and lists a folder again only after a change clears its flag,
// as stock's own preset save does (8c0b4fce: 8c0a7e70(8c0ad5dc())); then the library's own listing
// step, as entering the library queues it (8c0a2ee4: 8d4dd728(0, 0, 8c0a349c, 0)).
void relist_library() {
    const u32 tree = stock<u32()>(OPXY_STOCK(8c0ad5dc))();
    stock<void(u32)>(OPXY_STOCK(8c0a7e70))(tree);
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8d4dd728))(0, 0, OPXY_STOCK(8c0a349c), 0);
}
// Stock's preset index, built at boot (8d4eefec(1)); its preset rename and delete build it again
// with 8d4eefec(0) on the GUI side. It reads the card: about 1.4 s.
void rescan_presets() { stock<void(u32)>(OPXY_STOCK(8d4eefec))(0); }
u32 note_serial(u32 track) { return stock<u32(u32)>(OPXY_STOCK(8d4d6c08))(track); }
bool note_held(u32 track, u32 note) {
    return note < 128 && track < 8 && reinterpret_cast<const volatile unsigned char*>(kNoteMap + track * 128)[note] != 0;
}
unsigned char* key_entry(u32 track, u32 key) { return stock<unsigned char*(u32, u32)>(OPXY_STOCK(8d589370))(track, key); }
const char* entry_path(const unsigned char* entry) { return reinterpret_cast<const char*>(entry + 0x20); }
i32 entry_frames(const unsigned char* entry) {
    return static_cast<i32>(opxy::platform::pad_word(entry, opxy::platform::pad_record::kFrames));
}
SampleRegion entry_region(const unsigned char* entry) { return opxy::platform::sample_gui_region(entry); }
i32 entry_level(const unsigned char* entry) {
    return static_cast<signed char>(opxy::platform::pad_byte(entry, opxy::platform::pad_record::kLevel));
}
bool entry_reversed(const unsigned char* entry) {
    using namespace opxy::platform::pad_record;
    return (entry[kFlags] & kReverse) != 0;
}
u32 entry_root(const unsigned char* entry) { return entry[opxy::platform::pad_record::kRoot]; }
i32 entry_fine(const unsigned char* entry) { return static_cast<signed char>(entry[opxy::platform::pad_record::kFine]); }
void set_entry_tuning(unsigned char* entry, u32 root, i32 fine) {
    entry[opxy::platform::pad_record::kRoot] = static_cast<unsigned char>(root);
    entry[opxy::platform::pad_record::kFine] = static_cast<unsigned char>(fine);
}
void set_entry_whole(unsigned char* entry, u32 frames) {
    using namespace opxy::platform::pad_record;
    u32* w = reinterpret_cast<u32*>(entry);
    w[kFrames] = w[kEnd] = w[kLoopEnd] = frames;
    w[kStart] = w[kLoopStart] = 0;
}
// A file on a key as the library loads one (8d5893bc names it; a drum key takes its length with
// 8d589ac0, which keeps the key's root and fine: an empty key's are 0, 0, which the voices read as 60
// semitones up, so it gets 60; a sampler or multisampler key takes root and length with 8d589b8c).
bool put_file(u32 track, u32 engine, u32 key, const char* path, u32 frames, u32 root) {
    if (!stock<u32(u32, u32, const char*)>(OPXY_STOCK(8d5893bc))(track, key, path)) return false;
    if (engine == engine_drum) {
        stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8d589ac0))(track, key, frames, 0);
        unsigned char* entry = key_entry(track, key);
        if (entry && !entry_root(entry) && !entry_fine(entry)) set_entry_tuning(entry, 60, 0);
    } else {
        stock<void(u32, u32, u32, u32, u32, u32, u32)>(OPXY_STOCK(8d589b8c))(track, key, root, 0xffffffffu, 0xffffffffu, frames, 0);
    }
    return true;
}
void send_regions(u32 track, bool changed) {
    *opxy::platform::at<volatile u32>(kRegionChanges) = word(kRegionChanges) + 1;
    stock<void(u32)>(OPXY_STOCK(8d58938c))(track);
    if (changed) *opxy::platform::at<volatile unsigned char>(kSamplesChanged) = 1;
}
void samples_changed() { *opxy::platform::at<volatile unsigned char>(kSamplesChanged) = 1; }
bool samples_gathered() { return !byte(kSamplesChanged); }
u32 sample_key(const char* path) { return sdk_sample_cache_stock_hash(path); }
// A sample from stock's cache, wanted by stock or not (its acquire refuses unwanted ones while the
// library is open). Worker side.
Borrowed borrow(u32 key) {
    Borrowed b = {nullptr, 0, false};
    const u32 lock = word(kSampleManager) + 4;
    stock<void(u32)>(OPXY_STOCK(8d5be032))(lock);
    u32 wanted_key = key;
    unsigned char* node = stock<unsigned char*(u32, u32*)>(OPXY_STOCK(8d509824))(kCacheMap, &wanted_key);
    if (reinterpret_cast<u32>(node) != word(kCacheMap + 4)) {
        b.state = 1;
        b.unwanted = node[kNodeUnwanted] != 0;
        const u32 object = *reinterpret_cast<volatile u32*>(node + kNodeObject);
        if (node[kNodeLoaded] && object && word(object) && word(object + 0x30)) {
            *reinterpret_cast<volatile u32*>(node + kNodeCount) += 1;
            b.object = reinterpret_cast<const void*>(object);
            b.state = 2;
        }
    }
    stock<void(u32)>(OPXY_STOCK(8d5be060))(lock);
    return b;
}
void release_sample(u32 key) { sdk_sample_cache_sample_release(key); }
SampleView sample_view(const void* object) { return opxy::platform::stock_sample_view(object); }
// Main board to audio board: stock's B3 parameter send (8d4dc84c); IDs 146..160 are the player's.
void send(u32 channel, i32 value) {
    if (channel < 15) stock<void(u32, i32)>(OPXY_STOCK(8d4dc84c))(146 + channel, value);
}
}}  // namespace opxy::studio

// ---------------------------------------------------------------- the surface
namespace {
/// Local name for `opxy::screen::RetainedDrawing< studio::Surface >` in the sample library on the main
///     board.
using Renderer = opxy::screen::RetainedDrawing<studio::Surface>;
/// Stock object prefix used by the adapter. Field order is part of the ABI.
using Object = Renderer::Object;
/// Borrowed stock object valid during this callback.
Object object;
bool constructed, /**< Tracks whether constructed applies during the sample library on the main board. */
    bound; /**< Tracks whether bound applies during the sample library on the main board. */
// Set for the frames the library draws: the surface draws in those only, so the browser screen's
// other browsers stay stock's whatever the editor does in their frames.
/// Latest GUI frame seen by the editor.
bool library_frame;
/// Ids bound to the current artwork.
const char* const* bound_ids;
u32 bound_paths, /**< Paths bound to the current artwork. */
    bound_nodes, /**< Nodes bound to the current artwork. */
    bound_texts, /**< Texts bound to the current artwork. */
    bound_palette; /**< Palette bound to the current artwork. */
/// The artwork's IDs in the renderer's order, unbound slots past each part's count.
const char* ids[studio::surface_nodes + studio::surface_texts + studio::surface_palette];
/// No selection or assignment.
const char kNone[] = "";
/// Profile constant for asset in the sample library on the main board.
const char kAsset[] = "sample_studio.svg";

/// @brief Establish the initial state for the sample library on the main board.
/// @param o Live object used by the sample library on the main board.
void init(Object* o) {
    opxy::screen::clear(o);
    if (!o->base.svg || !bound_ids) return;
    for (u32 i = 0; i < studio::surface_nodes; ++i) ids[i] = i < bound_nodes ? bound_ids[i] : kNone;
    for (u32 i = 0; i < studio::surface_texts; ++i)
        ids[studio::surface_nodes + i] = i < bound_texts ? bound_ids[bound_nodes + i] : kNone;
    for (u32 i = 0; i < studio::surface_palette; ++i)
        ids[studio::surface_nodes + studio::surface_texts + i] =
            i < bound_palette ? bound_ids[bound_nodes + bound_texts + i] : kNone;
    Renderer::bind(o, ids);
}
/// @brief Handle unused frame during the sample library on the main board.
void unused_frame(Object*, i32) {}
/// Dispatch table associated with this engine.
const opxy::screen::VTable<Renderer> methods = {&opxy::screen::destroy<Object>, &opxy::screen::destroy<Object>,
                                               opxy::screen::kStock8.pointer(), unused_frame, init,
                                               opxy::screen::kStock20.pointer()};
/// @brief Resolve editor for the sample library on the main board.
/// @return Pointer into the storage used for the sample library on the main board.
const studio::Editor* editor() { return sdk_sample_studio_editor(); }
/// @brief The library's keys and turns go to the editor only while the library is on top, as its methods
///     only run then; anything else is stock's, unchanged.
/// @return The encoded result `studio::library_on_top() ? editor() : nullptr`.
const studio::Editor* keys_editor() { return studio::library_on_top() ? editor() : nullptr; }
}  // namespace

namespace opxy { namespace studio {
bool surface_ready(const char* const* artwork, u32 paths, u32 nodes, u32 texts, u32 palette) {
    if (paths > surface_paths || nodes > surface_nodes || texts > surface_texts || palette > surface_palette || paths > nodes)
        return false;
    // Other IDs or counts than the last bind's: bind again, so the checks and applies below never
    // run past what the artwork's nodes were bound for.
    if (bound && (artwork != bound_ids || paths != bound_paths || nodes != bound_nodes || texts != bound_texts ||
                  palette != bound_palette))
        bound = false;
    bound_ids = artwork;
    bound_paths = paths;
    bound_nodes = nodes;
    bound_texts = texts;
    bound_palette = palette;
    if (!constructed) {
        opxy::screen::base_construct(&object.base, 0, kAsset);
        object.base.vtable = &methods;
        constructed = true;
    }
    if (!bound) {
        if (!object.base.svg) stock<void(opxy::screen::Base*)>(OPXY_STOCK(8d520ce0))(&object.base);
        if (object.base.svg) {
            init(&object);
            bound = true;
        }
    }
    return bound;
}
}}  // namespace opxy::studio

namespace {
// draw::valid for the slots the artwork bound. The Surface is fixed at its capacities and an
// editor binds fewer; its unbound slots stay zero, which draw::valid refuses (no path key, no
// scale), so the check and the apply both stop at the bound counts.
/// @brief Draw::valid for the slots the artwork bound.
/// @param frame Read-only surface borrowed for this call.
/// @return False if `!frame.paths[p].key` or a subsequent check fails.
bool bound_valid(const studio::Surface& frame) {
    using namespace opxy::draw;
    for (u32 p = 0; p < bound_paths; ++p) {
        if (!frame.paths[p].key) return false;
        for (u32 i = 0; i < studio::surface_points; ++i) {
            const Point& point = frame.paths[p].points[i];
            if (point.x < -path_extent * unit || point.x > path_extent * unit ||
                point.y < -path_extent * unit || point.y > path_extent * unit) return false;
        }
    }
    for (u32 i = 0; i < bound_nodes; ++i) {
        const Node& node = frame.nodes[i];
        if (!placement(node.x, node.y, node.scale) || !rotation_valid(node.cos, node.sin) ||
            node.shade >= bound_palette || node.paint > fill_and_stroke) return false;
    }
    for (u32 i = 0; i < bound_texts; ++i) {
        const Text& text = frame.texts[i];
        if (!placement(text.x, text.y, text.scale) || !terminated(text.chars, text_capacity)) return false;
    }
    for (u32 i = 0; i < opxy::page_controls; ++i)
        if (!terminated(frame.header[i], header_capacity)) return false;
    return true;
}
/// Tracks whether refusal said applies during the sample library on the main board.
bool refusal_said;
}  // namespace

namespace opxy { namespace studio {
// Only the bound slots are checked and applied: the rest of the Surface is the editor's to leave empty.
void surface_present(const Surface& frame) {
    if (!bound || !library_frame) return;
    if (!bound_valid(frame)) {
        if (!refusal_said) log(__LINE__, "surface: a frame out of range, not drawn");
        refusal_said = true;
        return;
    }
    for (u32 p = 0; p < bound_paths; ++p) Renderer::apply_path(&object, frame, p);
    for (u32 i = 0; i < bound_nodes; ++i) Renderer::apply_node(&object, frame, i);
    for (u32 i = 0; i < bound_texts; ++i) Renderer::apply_text(&object, frame, i);
    opxy::screen::draw(&object.base);
}
void surface_blank() {
    if (!library_frame) return;
    i32 a[2] = {-4096, 110 * 1024}, b[2] = {484 * 1024, 110 * 1024};
    const u32 black = 0xff000000;
    stock<void(i32*, i32*, i32, const u32*)>(OPXY_STOCK(8d5fe884))(a, b, 224 * 1024, &black);
}
}}  // namespace opxy::studio

// ---------------------------------------------------------------- the library's entry branches
// The library controller's methods see every key and encoder while the library is on top:
// press (ctl, event) with event[0] the key, Shift press likewise, release (ctl, key), turn (ctl,
// position, event) with event[1] the detents. Returning 1 keeps the key from the global handlers.
/// @brief Dispatch a library key transition before invoking the stock fallback.
/// @param controller Active controller borrowed from stock.
/// @param event Incoming event borrowed until return.
/// @return Whether the gesture was handled by this path.
u32 sdk_sample_studio_press(unsigned char* controller, const u32* event) {
    const studio::Editor* e = keys_editor();
    if (event && e && e->press(event[0], false)) return 1;
    return sdk_sample_studio_stock_press(controller, event);
}
/// @brief Dispatch a library key transition before invoking the stock fallback.
/// @param controller Active controller borrowed from stock.
/// @param event Incoming event borrowed until return.
/// @return Whether the gesture was handled by this path.
u32 sdk_sample_studio_shift_press(unsigned char* controller, const u32* event) {
    const studio::Editor* e = keys_editor();
    if (event && e && e->press(event[0], true)) return 1;
    return sdk_sample_studio_stock_shift_press(controller, event);
}
/// @brief Dispatch a library key transition before invoking the stock fallback.
/// @param controller Active controller borrowed from stock.
/// @param key Key associated with the event.
/// @return One if Studio consumed the release, otherwise the stock result.
u32 sdk_sample_studio_release(unsigned char* controller, u32 key) {
    const studio::Editor* e = keys_editor();
    if (e && e->release(key)) return 1;
    return sdk_sample_studio_stock_release(controller, key);
}
/// @brief Offer a library encoder gesture to the editor.
/// @param controller Active controller borrowed from stock.
/// @param position Offset in the current sequence.
/// @param event Incoming event borrowed until return.
void sdk_sample_studio_turn(unsigned char* controller, u32 position, const i32* event) {
    const studio::Editor* e = keys_editor();
    if (event && e && e->turn(position, event[1])) return;   // the editor takes what it owns, any position
    sdk_sample_studio_stock_turn(controller, position, event);
}
namespace {
/// Reference to frame screen used by the sample library on the main board.
void* frame_screen;
/// Retained frame elapsed for the sample library on the main board.
i32 frame_elapsed;
/// Original firmware drawn preserved by the adapter.
bool stock_drawn;
}
void opxy::studio::stock_frame() {
    if (!frame_screen || stock_drawn) return;
    stock_drawn = true;
    sdk_sample_studio_stock_frame(frame_screen, frame_elapsed);
}
/// @brief Offer the library frame to the registered sample editor.
/// @param screen Visible page binding.
/// @param elapsed Time since the previous update.
void sdk_sample_studio_frame(void* screen, i32 elapsed) {
    // The hook is on the browser screen stock's other browsers share. The editor hears every frame,
    // so it learns at once when the library has left (and closes, as on leaving); but only the
    // library's frames are its to draw: in any other, stock draws and the surface draws nothing.
    const studio::Editor* e = editor();
    library_frame = studio::library_on_top();
    frame_screen = screen;
    frame_elapsed = elapsed;
    stock_drawn = false;
    const bool drew = e && e->frame(elapsed) && library_frame;
    if (!drew) studio::stock_frame();
    frame_screen = nullptr;
    library_frame = false;
}
