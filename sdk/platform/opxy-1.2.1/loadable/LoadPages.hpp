/// @file
/// @brief The pages of loaded machines: the generic page, and the page a file's GUI part draws.
#pragma once

#include "../audio/AmpEnvelope.hpp"
#include "../display/ExtendedRetained.hpp"
#include "../display/Screen.hpp"
#include "../player/NoteActivity.hpp"
#include "../runtime/Barrier.hpp"
#include "../synth/SynthControls.hpp"
#include "LoadBytes.hpp"
#include "LoadDescriptor.hpp"
#include "LoadEntryPoints.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadMessages.hpp"
#include "LoadPart.hpp"
#include "LoadPlan.hpp"
#include "LoadRows.hpp"
#include "LoadSlots.hpp"
#include "LoadStandIns.hpp"
#include "LoadStock.hpp"

namespace {
// ---- The GUI role: registration from each file's descriptor, the part page and the generic page
// ----
using opxy::screen::Leaf;
using opxy::screen::PathNode;
/// Show text in one of the generic page's lines, if it changed.
/// @param i The line, by kTexts.
/// @param text The text, cut to 39 characters.
void show(u32 i, const char* text)
{
    if (!text[0]) {
        text = " "; // stock keeps a text leaf's last string; a space clears it
    }
    char* last = generic_text.shown[i];
    u32 n = 0;
    while (n < 39 && text[n] && text[n] == last[n]) {
        ++n;
    }
    if (n == 39 || (!text[n] && !last[n])) {
        return;
    }
    for (n = 0; n < 39 && text[n]; ++n) {
        last[n] = text[n];
    }
    last[n] = 0;
    if (generic_text.texts[i]) {
        opxy::screen::set_text(generic_text.texts[i], last);
    }
}
/// The IDs of the generic page's text elements: the machine's name, the status line and eight
/// parameters.
const char* const kTexts[10] = {"xymod_name",  "xymod_status", "xymod_row_0", "xymod_row_1",
                                "xymod_row_2", "xymod_row_3",  "xymod_row_4", "xymod_row_5",
                                "xymod_row_6", "xymod_row_7"};
// BEGIN page wait
/// How long a page stays empty while its machine loads, before it says so: a third of a second.
/// Most loads take less, and their first picture is then the machine's own page.
const u32 kPatience = kTicksPerSecond / 3;
/// The wait a generic page is showing.
struct Waiting {
    /// @var Waiting::k
    /// The slot whose page it is.
    /// @var Waiting::since
    /// When that page was first drawn, in voice ticks.
    /// @var Waiting::seen
    /// When it was last drawn; a gap starts a new wait.
    u32 k, since, seen;
    /// A page is about to be drawn for a machine that is loading.
    /// @param slot The slot.
    /// @param now The time, in voice ticks.
    /// @return Whether it stays empty for now.
    bool quiet(u32 slot, u32 now)
    {
        if (slot != k || now - seen >= kPatience) {
            k = slot;
            since = now;
        }
        seen = now;
        return now - since < kPatience;
    }
};
/// The page that waits, or waited last. One shows at a time.
Waiting page_wait;
// END page wait

/// The page of a slot without a GUI part on screen: its name, its state and its parameters as text.
struct GenericPage {
    /// The page's object, for opxy::screen::VTable.
    using Object = Page;
    /// Find the page's texts once its artwork is loaded.
    /// @param o The page.
    static void init(Page* o)
    {
        if (!o->base.svg) {
            return;
        }
        __builtin_memset(&generic_text, 0, sizeof generic_text);
        opxy::screen::bind_controls(&o->base);
        for (u32 i = 0; i < 10; ++i) {
            generic_text.texts[i] =
                opxy::screen::text_node(opxy::screen::find(&o->base, kTexts[i]));
        }
    }
    /// Draw a frame: the header, then the name, why the mod isn't running or "loading", and the
    /// parameters.
    /// @param o The page.
    static void frame(Page* o, opxy::i32)
    {
        if (!o->base.svg) {
            return;
        }
        const u32 k = static_cast<u32>(o - pages);
        if (k < slot_count && !slots[k].active && !why(slots[k]) &&
            page_wait.quiet(k, sdk_voice_ticks())) {
            return;
        }
        opxy::screen::Controls controls = {};
        if (k < slot_count &&
            slots[k].pool == contract::Players) { // its controls, not the instrument's: none here
            for (u32 i = 0; o->base.svg && i < opxy::page_controls; ++i) {
                if (Leaf* leaf = opxy::screen::text_node(o->base.titles[i])) {
                    opxy::screen::set_text(leaf, " ");
                }
                if (Leaf* leaf = opxy::screen::text_node(o->base.values[i])) {
                    opxy::screen::set_text(leaf, " ");
                }
            }
        } else if (!opxy::screen::refresh_controls(&o->base, controls)) {
            return;
        }
        if (k < slot_count) {
            const Slot& s = slots[k];
            show(0, s.name);
            const u32 reason = why(s); // the GUI role's own, or the audio role's answer
            char line[40];
            u32 n = 0;
            if (reason || !s.active) {
                for (const char* c = reason ? s.id : s.name; *c && n < 15; ++c) {
                    line[n++] = *c;
                }
                line[n++] = ':';
                line[n++] = ' ';
                for (const char* c = reason ? kMessages[reason & 63] : "loading"; *c && n < 39;
                     ++c) {
                    line[n++] = *c;
                }
            }
            line[n] = 0;
            show(1, line);
            for (u32 i = 0; i < 8; ++i) {
                const unsigned char* r = reason ? nullptr : parameter(k, i);
                n = 0;
                if (r && !(r[19] & 2)) {
                    for (u32 j = 0; j < 15 && r[j]; ++j) {
                        line[n++] = static_cast<char>(r[j]);
                    }
                    char value[16] = {};
                    if (controls.valid && formatOf(i, controls.slots[i], value, k)) {
                        line[n++] = ' ';
                        for (u32 j = 0; j < 15 && value[j] && n < 39; ++j) {
                            line[n++] = value[j];
                        }
                    }
                }
                line[n] = 0;
                show(2 + i, line);
            }
        }
        opxy::screen::draw(&o->base);
    }
};

// A slot whose GUI part was placed: the machine's own page, its artwork drawn from the
// frames its part renders. The run-time renderer is ScreenDrawing.hpp's (RetainedDrawing
// and Drawing<Machine>) with the budget read from the descriptor's display record, its
// arrays and frame in this role's area after the part (tooling/loadable/descriptors.py
// rendererBytes).
/// The GUI part's entry 0: reset the page's state.
using DisplayReset = void (*)(void* state);
/// The GUI part's entry 1: draw a frame from the input. The renderer then checks and applies it.
using DisplayRender = void (*)(void* state, const opxy::draw::Input* input, void* frame);
/// One slot's run-time renderer (GUI role). Its arrays lie in the slot's renderer memory
/// (displayLayout).
struct Display {
    /// The machine's display record, or null to show the generic page.
    const DisplayRecord* record; // 0: the generic page
    /// The part's reset entry.
    DisplayReset reset;
    /// The part's render entry.
    DisplayRender render;
    /// The part's own state, a block of its memory.
    void* state;
    /// For each node its path in the artwork, or null when it is missing or another kind of
    /// element.
    PathNode** nodes; // path leaves, or 0 when missing or foreign
    /// For each node its visibility byte as authored, for a node shown again; null without affine
    /// nodes.
    u8* authoredVisibility;
    /// For each text its element in the artwork, or null.
    Leaf** texts; // text leaves, or 0
    /// The characters each text shows now, so only a change is written.
    char (*shown)[opxy::draw::text_capacity]; // each slot's applied text
    /// For each palette entry its packed paint IDs, or 0.
    u32* palette; // packed palette entry IDs, or 0
    /// For each path the address of its commands as found at init, or 0; a path whose commands
    /// moved isn't drawn.
    u32* geometry; // each path's command vector as validated at init
    /// For each path the key last applied; the same key again means the same outline.
    u32* keys; // each path's last applied key
    /// The frame the part renders into.
    unsigned char* frame;
    /// The page's activation last seen (sdkScreenActivation); another one resets the part's state.
    u32 activation;
};
/// One renderer for each slot, in the slot block.
Display* displays;
/// For each slot its placed GUI part's record, or null: activateGui puts it in displays.
const DisplayRecord** kept; // each placed GUI part's record (activateGui)
/// Forget a slot's descriptor and display record before its memory is given back (GUI role).
/// @param k The slot.
void forgetPage(u32 k)
{
    descs[k] = nullptr;
    kept[k] = nullptr;
    opxy::platform::barrier();
}
/// The input handed to a part's render call, filled anew each frame; one page shows at a time.
opxy::draw::Input display_input;

// This role's slot block (heap, zeroed, kept for good): the slots' state, the searched tables with
// a row for each, and room to list the enabled mods left out. Taken once, when the plan is known.
/// The next array in the slot block.
/// @tparam T The array's elements.
/// @param at The next free address, aligned to 8 and moved past the array.
/// @param count The array's elements.
/// @return The array's start.
template <class T> T* carve(u32& at, u32 count)
{
    at = alignUp(at, 8);
    T* const first = reinterpret_cast<T*>(static_cast<Address>(at));
    at += sizeof(T) * count;
    return first;
}
// BEGIN own functions
/// Write every slot's own functions, and those for the numbers past them.
/// @param count How many slots there are.
void entriesStart(u32 count)
{
    for (u32 n = 0; n <= count; ++n) {
        EntryPoints& e = entries[n];
        const u32 k = n < count ? n : kUnknownSlot;
        e.player.write(&playerAt, k);
        e.waitingSave.write(&waitingSave, k);
        e.waitingLoad.write(&waitingLoad, k);
        e.factory.write(&factoryOf, k);
        e.ready.write(&readyOf, k);
        e.recordReady.write(&recordReadyOf, k);
        e.name.write(&nameOf, k);
        e.format.write(&formatOf, k);
        e.controlReset.write(&controlResetFor, k);
        e.control.write(&controlFor, k);
        e.controlSave.write(&controlSaveFor, k);
        e.controlLoad.write(&controlLoadFor, k);
    }
    const u32 first = value(reinterpret_cast<const char*>(entries));
    sdkLoaderSync(first, first + sizeof(EntryPoints) * (count + 1));
}
// END own functions
/// What slotsLay places that has no name of its own.
struct SlotTables {
    /// The slots' stock records.
    ModRecord* records;
    /// The extensions' rows.
    opxy::platform::ExtensionRow* extensions;
    /// The slots' kit marks.
    u8* marks;
    /// @var SlotTables::synths
    /// What tablesStart gets.
    /// @var SlotTables::machines
    /// What machineTablesStart gets.
    u8 *synths, *machines;
    /// What companionsStart gets.
    CompanionMachine* companions;
    /// Where the block ends.
    u32 end;
};
/// Points every table into the slot block. What it points to is there only once the block is.
/// @param at The block's start, aligned to 8; 0 to add up its bytes.
/// @param room What it has room for.
/// @param gui Whether with the tables only the GUI processor has.
/// @return The rest of what is in it.
SlotTables slotsLay(u32 at, const SlotRoom& room, bool gui)
{
    const u32 count = room.planned + room.missing;
    SlotTables t;
    slots = carve<Slot>(at, count);
    live = carve<u32>(at, count);
    labels = carve<char[8][16]>(at, count);
    waiting_players = carve<WaitingPlayer>(at, count);
    left_out = carve<char[contract::kIdBytes]>(at, room.left);
    left_reason = carve<u32>(at, room.left);
    saved_numbers = carve<contract::Held>(at, room.saved);
    t.records = carve<ModRecord>(at, count + 1);
    entries = carve<EntryPoints>(at, count + 1);
    t.extensions = carve<opxy::platform::ExtensionRow>(
        at, room.planned ? sdkExtensionsBuiltIn() + room.planned : 0);
    t.marks = carve<u8>(at, count);
    newest.says = carve<u8>(at, count);
    newest.crcs = carve<u32>(at, count);
    newest.coming = carve<u8>(at, count * contract::kWantRowBytes);
    const u32 rows = tableRows(room.planned);
    t.synths = carve<u8>(at, rows * kRowBytes + kSynthTables * (rows * sizeof(RowOwner) + 8));
    t.companions = carve<CompanionMachine>(at, tableRows(count) + 1);
    t.machines = carve<u8>(at, machineTableBytes(room.planned, count));
    const u32 shown = gui ? count : 0;
    wants.wanted = carve<u8>(at, shown);
    wants.sent = carve<u8>(at, shown);
    loaded_controls = carve<LoadedControl>(at, shown);
    shift_rows = carve<SynthShift>(at, shown);
    shift_titles = carve<char[8][16]>(at, shown);
    shift_title_of = carve<const char* [8]>(at, shown);
    desc_bytes = carve<u32>(at, shown);
    descs = carve<const unsigned char*>(at, shown);
    pages = carve<Page>(at, shown);
    page_objects = carve<char*>(at, shown);
    screens = carve<opxy::platform::Screen>(at, shown);
    displays = carve<Display>(at, shown);
    kept = carve<const DisplayRecord*>(at, shown);
    states = carve<u8>(at, count - shown);
    t.end = at;
    return t;
}
// BEGIN slot room
/// How many of the enabled mods get a slot: all, or as many as the tables have room for
/// (tablesRoom). Any other is left out, and a project that names it keeps it as one that isn't
/// here.
/// @param enabled How many there are.
/// @return The same on both processors.
u32 slotsFit(u32 enabled)
{
    sdk_machine_tables(); // startup's, whose rows are counted here
    const auto bytes = [](u32 planned, u32 left) {
        return slotsLay(0, {planned, kMissingSlots, left, 0}, true).end;
    };
    const u32 room = tablesRoom();
    if (bytes(enabled, 0) <= room) {
        return enabled;
    }
    const u32 rest = bytes(1, enabled);
    return rest < room ? (room - rest) / (bytes(2, 0) - bytes(1, 0) + 8) : 0;
}
/// Take the slot block and point every table into it.
/// @param room What it is to have room for.
/// @return False when the heap refuses it.
bool slotsTake(const SlotRoom& room)
{
    sdk_machine_tables(); // startup's, whose rows are counted here
    const u32 bytes = slotsLay(0, room, !audio_role).end;
    void* const block = heapKeep(bytes + 8);
    if (!block) {
        return false;
    }
    const u32 at = alignUp(static_cast<u32>(reinterpret_cast<Address>(block)), 8);
    clear(at, at + bytes);
    slot_block_bytes += bytes + 8;
    const u32 count = room.planned + room.missing;
    const SlotTables t = slotsLay(at, room, !audio_role);
    tablesStart(t.synths, tableRows(room.planned));
    companionsStart(t.companions, tableRows(count));
    machineTablesStart(t.machines, room.planned, count);
    slot_room = count;
    sdk_mod_pages = page_objects;
    sdk_mod_marks = t.marks;
    opxy::platform::barrier();
    sdk_mod_page_count = count; // on both roles: the audio role's records name the pages too
    sdk_mod_mark_count = count;
    for (u32 k = 0; k < count; ++k) {
        slots[k].number = opxy::platform::kFirstModNumber + k;
        slots[k].page = opxy::platform::kFirstModPage + k;
    }
    newest.silence = audio_role ? 0 : contract::kResting;
    newest.slots = wants.slots = count;
    if (room.planned) {
        sdkExtensionsGrow(t.extensions, sdkExtensionsBuiltIn() + room.planned);
    }
    entriesStart(count);
    startRecords(t.records);
    emit(put(put(put(0, "slots taken count=", count), " left-out=", room.left),
             " bytes=", slot_block_bytes));
    return true;
}
/// Take the slots for machines that aren't here, when the start had no mod and so took none: at the
/// first one a project names, on the worker.
void missingTake()
{
    char (*const out)[contract::kIdBytes] = left_out;
    u32* const reasons = left_reason;
    contract::Held* const saved = saved_numbers;
    slotsTake({0, kMissingSlots, 0, 0});
    left_out = out;
    left_reason = reasons;
    saved_numbers = saved;
}
// END slot room

/// Point a renderer's arrays and frame into its memory (rendererBytes, then the frame).
/// @param v The renderer.
/// @param r The display record.
/// @param renderer The memory's address, 4-aligned.
void displayLayout(Display& v, const DisplayRecord& r, u32 renderer)
{
    u32 at = renderer;
    v.nodes = reinterpret_cast<PathNode**>(atAddress(at));
    at += 4 * r.nodes;
    v.authoredVisibility = r.flags & kAffine ? atAddress(at) : nullptr;
    at += visibilityBytes(r);
    v.texts = reinterpret_cast<Leaf**>(atAddress(at));
    at += 4 * r.texts;
    v.shown = reinterpret_cast<char (*)[opxy::draw::text_capacity]>(atAddress(at));
    at += opxy::draw::text_capacity * r.texts;
    v.palette = reinterpret_cast<u32*>(atAddress(at));
    at += 4 * r.palette;
    v.geometry = reinterpret_cast<u32*>(atAddress(at));
    at += 4 * r.paths;
    v.keys = reinterpret_cast<u32*>(atAddress(at));
    at += 4 * r.paths;
    v.frame = atAddress(at);
}
/// The path's existing command vector, validated at bind and before each write.
/// @param raw The path's node, or null.
/// @param r The display record.
/// @param initial True at init, when the artwork's own commands are there.
/// @return The commands' address, or 0 when they aren't what the record says.
u32 geometryOf(void* raw, const DisplayRecord& r, bool initial = false)
{
    using namespace opxy::screen;
    const PathNode* node = opxy::screen::path_node(raw);
    if (!node) {
        return 0;
    }
    const opxy::screen::Vector& v = node->commands;
    if (!v.begin || v.begin & 3 || v.end < v.begin || v.capacity < v.end) {
        return 0;
    }
    if (v.capacity - v.begin > (r.flags & kAffine ? 16384u : 4096u) || (v.end - v.begin) % 32) {
        return 0;
    }
    const u32 records = (v.end - v.begin) / 32;
    const u32 capacity = (v.capacity - v.begin) / 32;
    const PathCommand* commands = reinterpret_cast<const PathCommand*>(v.begin);
    if (r.flags & kQuadratic) {
        return capacity >= r.points && quadratic_types(commands, records, r.points, initial)
                   ? v.begin
                   : 0;
    }
    if (r.flags & kCounted) {
        return capacity >= command_count(r.points, closed_polyline) &&
                       counted_types(commands, records, r.points, closed_polyline, initial)
                   ? v.begin
                   : 0;
    }
    return records == command_count(r.points, closed_polyline) &&
                   command_types(commands, r.points, closed_polyline)
               ? v.begin
               : 0;
}
/// An artwork element's ID: the stem, the kind and the index.
/// @param out Receives the ID.
/// @param stem The display record's stem.
/// @param kind The middle part, such as _node_.
/// @param i The index, 0-999.
/// @return `out`.
// <stem><kind><i>: an artwork ID (tooling/native/artwork.py display_ids).
const char* artworkName(char (&out)[48], const char* stem, const char* kind, u32 i)
{
    u32 n = 0;
    for (const char* c = stem; *c && n < 31; ++c) {
        out[n++] = *c;
    }
    for (const char* c = kind; *c; ++c) {
        out[n++] = *c;
    }
    char digits[4];
    u32 d = 0;
    do {
        digits[d++] = static_cast<char>('0' + i % 10);
    } while ((i /= 10) && d < 3);
    while (d) {
        out[n++] = digits[--d];
    }
    out[n] = 0;
    return out;
}
/// The part resets its state; the base clears each path's key, as a new frame must set it.
/// @param v The renderer.
void displayReset(Display& v)
{
    v.reset(v.state);
    const FrameAt f(*v.record);
    for (u32 p = 0; p < v.record->paths; ++p) {
        *reinterpret_cast<u32*>(v.frame + static_cast<Address>(f.pathBytes * p)) =
            0;         // the frame is 4-aligned (renderer memory)
        v.keys[p] = 0; // a reset may reuse earlier keys with new points
    }
}
/// draw::valid on the record's frame: the base checks every frame before applying it.
/// @param r The display record.
/// @param frame The frame the part rendered.
/// @return False when any path, node, text or header value is out of its limits; the frame is then
/// not drawn.
bool frameValid(const DisplayRecord& r, const unsigned char* frame)
{
    namespace draw = opxy::draw;
    const FrameAt f(r);
    const bool affine = r.flags & kAffine;
    const bool counted = r.flags & kCounted;
    const bool quadratic = r.flags & kQuadratic;
    const opxy::i32 extent = affine ? draw::extended_extent : draw::path_extent;
    u32 activePoints = 0;
    for (u32 p = 0; p < r.paths; ++p) {
        const u32* path =
            reinterpret_cast<const u32*>(frame + static_cast<Address>(f.pathBytes * p));
        if (!path[0]) {
            return false;
        }
        const u32 count = counted || quadratic ? path[1] : r.points;
        if (count < 2 || count > r.points) {
            return false;
        }
        if (counted) {
            activePoints += count;
            if (activePoints > draw::extended_points) {
                return false;
            }
        }
        const unsigned char* data = reinterpret_cast<const unsigned char*>(path) + f.pathData;
        if (quadratic) {
            const draw::QuadraticCommand* commands =
                reinterpret_cast<const draw::QuadraticCommand*>(data);
            for (u32 i = 0; i < count; ++i) {
                const draw::QuadraticCommand& c = commands[i];
                if ((i == 0 ? c.kind != draw::move_to
                            : c.kind != draw::line_to && c.kind != draw::quadratic_to) ||
                    !draw::detail::point_valid(c.end, extent) ||
                    (c.kind == draw::quadratic_to &&
                     !draw::detail::point_valid(c.control, extent))) {
                    return false;
                }
            }
        } else {
            const draw::Point* points = reinterpret_cast<const draw::Point*>(data);
            for (u32 i = 0; i < count; ++i) {
                if (!draw::detail::point_valid(points[i], extent)) {
                    return false;
                }
            }
        }
    }
    for (u32 i = 0; i < r.nodes; ++i) {
        const unsigned char* data = frame + f.nodes + static_cast<Address>(f.nodeBytes * i);
        if (affine) {
            const draw::AffineNode& node = *reinterpret_cast<const draw::AffineNode*>(data);
            // Hidden, its place is never read, as in extended_valid.
            if (node.paint == draw::hidden) {
                if (node.shade != 0) {
                    return false;
                }
            } else if (!draw::detail::node_valid(node) || node.paint > draw::fill_and_stroke ||
                       (r.palette ? node.shade >= r.palette
                                  : node.paint != draw::keep || node.shade != 0)) {
                return false;
            }
        } else {
            const draw::Node& node = *reinterpret_cast<const draw::Node*>(data);
            if (!draw::detail::node_valid(node) || node.shade >= r.palette ||
                node.paint > draw::fill_and_stroke) {
                return false;
            }
        }
    }
    for (u32 i = 0; i < r.texts; ++i) {
        const draw::Text& text =
            *reinterpret_cast<const draw::Text*>(frame + f.texts + static_cast<Address>(36 * i));
        if (!draw::placement(text.x, text.y, text.scale) ||
            !draw::terminated(text.chars, draw::text_capacity)) {
            return false;
        }
    }
    for (u32 i = 0; i < opxy::page_controls; ++i) {
        if (!draw::terminated(
                reinterpret_cast<const char*>(frame + f.header +
                                              static_cast<Address>(draw::header_capacity * i)),
                draw::header_capacity)) {
            return false;
        }
    }
    return true;
}
/// Find the artwork's nodes, texts, palette and paths, once it is loaded.
/// @param v The renderer.
/// @param o The page.
void displayBind(Display& v, Page* o)
{
    const DisplayRecord& r = *v.record;
    char id[48];
    for (u32 i = 0; i < r.nodes; ++i) {
        v.nodes[i] = opxy::screen::path_node(
            opxy::screen::find(&o->base, artworkName(id, r.stem, "_node_", i)));
        if (v.authoredVisibility) {
            v.authoredVisibility[i] =
                v.nodes[i] ? reinterpret_cast<u8*>(v.nodes[i])[opxy::screen::visibility_byte] : 0;
        }
    }
    for (u32 i = 0; i < r.texts; ++i) {
        v.texts[i] = opxy::screen::text_node(
            opxy::screen::find(&o->base, artworkName(id, r.stem, "_text_", i)));
        v.shown[i][0] = 1;
    }
    for (u32 i = 0; i < r.palette; ++i) {
        v.palette[i] = opxy::screen::palette_ids(
            opxy::screen::find(&o->base, artworkName(id, r.stem, "_palette_", i)), o->base.svg);
    }
    for (u32 p = 0; p < r.paths; ++p) {
        v.geometry[p] = geometryOf(v.nodes[p], r, true);
        v.keys[p] = 0;
    }
}
/// Applies a frame frameValid accepted: path outlines, node transforms and paint, text slots,
/// header values. Shades and texts are bounded here too, whatever the part says.
/// @param v The renderer.
/// @param o The page.
void displayApply(Display& v, Page* o)
{
    namespace draw = opxy::draw;
    using namespace opxy::screen;
    const DisplayRecord& r = *v.record;
    const FrameAt f(r);
    for (u32 p = 0; p < r.paths; ++p) {
        const u32* path =
            reinterpret_cast<const u32*>(v.frame + static_cast<Address>(f.pathBytes * p));
        if (path[0] == v.keys[p]) {
            continue;
        }
        const u32 begin = geometryOf(v.nodes[p], r);
        if (!begin || begin != v.geometry[p]) {
            continue;
        }
        PathCommand* commands = reinterpret_cast<PathCommand*>(begin);
        const unsigned char* data = reinterpret_cast<const unsigned char*>(path) + f.pathData;
        if (r.flags & kQuadratic) {
            v.nodes[p]->commands.end =
                begin +
                32 * quadratic_coordinates(
                         commands, reinterpret_cast<const draw::QuadraticCommand*>(data), path[1]);
        } else if (r.flags & kCounted) {
            v.nodes[p]->commands.end =
                begin + 32 * counted_coordinates(commands,
                                                 reinterpret_cast<const draw::Point*>(data),
                                                 path[1], closed_polyline);
        } else {
            command_coordinates(commands, reinterpret_cast<const draw::Point*>(data), r.points,
                                closed_polyline);
        }
        invalidate(v.nodes[p]);
        v.keys[p] = path[0];
    }
    const u32 at[6] = {0, 1, 3, 4, 6, 7};
    for (u32 i = 0; i < r.nodes; ++i) {
        if (!v.nodes[i]) {
            continue;
        }
        const unsigned char* data = v.frame + f.nodes + static_cast<Address>(f.nodeBytes * i);
        draw::Matrix matrix{};
        draw::Paint mode;
        u32 shade;
        if (r.flags & kAffine) {
            const draw::AffineNode& node = *reinterpret_cast<const draw::AffineNode*>(data);
            reinterpret_cast<u8*>(v.nodes[i])[visibility_byte] =
                node.paint == draw::hidden ? 0 : v.authoredVisibility[i];
            if (node.paint == draw::hidden) {
                continue;
            }
            matrix = draw::matrix(node);
            mode = node.paint;
            shade = node.shade;
        } else {
            const draw::Node& node = *reinterpret_cast<const draw::Node*>(data);
            matrix = draw::matrix(node);
            mode = node.paint;
            shade = node.shade;
        }
        if (mode != draw::keep) {
            paint(v.nodes[i], v.palette[shade], mode == draw::fill_and_stroke);
        }
        const opxy::i32 value[6] = {matrix.a, matrix.b, matrix.c, matrix.d, matrix.x, matrix.y};
        set_words(&v.nodes[i]->leaf, at, value);
    }
    for (u32 i = 0; i < r.texts; ++i) {
        const draw::Text& text =
            *reinterpret_cast<const draw::Text*>(v.frame + f.texts + sizeof(draw::Text) * i);
        Leaf* leaf = v.texts[i];
        if (!leaf) {
            continue;
        }
        const opxy::i32 value[6] = {text.scale, 0, 0, text.scale, text.x, text.y};
        opxy::screen::set_words(leaf, at, value);
        char* shown = v.shown[i];
        const u32 cap = opxy::draw::text_capacity;
        u32 n = 0;
        while (n < cap && shown[n] == text.chars[n] && text.chars[n]) {
            ++n;
        }
        if (n < cap && shown[n] == text.chars[n]) {
            continue;
        }
        for (n = 0; n < cap; ++n) {
            shown[n] = text.chars[n];
        }
        shown[cap - 1] = 0;
        opxy::screen::set_text(leaf, shown);
    }
    if (r.flags & kFullCanvas) {
        return;
    }
    for (u32 i = 0; i < opxy::page_controls; ++i) {
        const char* header = reinterpret_cast<const char*>(
            v.frame + f.header + static_cast<Address>(draw::header_capacity * i));
        u32 n = 0;
        while (n < opxy::draw::header_capacity && header[n]) {
            ++n;
        }
        if (header[0] && n < opxy::draw::header_capacity) {
            if (Leaf* leaf = opxy::screen::text_node(o->base.values[i])) {
                opxy::screen::set_text(leaf, header);
            }
        }
    }
}
/// The page a machine's GUI part draws.
struct PartPage {
    /// The page's object, for opxy::screen::VTable.
    using Object = Page;
    /// Reset the part and, once the artwork is loaded, find its elements.
    /// @param o The page.
    static void init(Page* o)
    {
        opxy::screen::clear(o);
        const u32 k = static_cast<u32>(o - pages);
        if (k >= slot_count || !displays[k].record) {
            return;
        }
        Display& v = displays[k];
        v.activation = 0;
        displayReset(v);
        if (!o->base.svg) {
            return;
        }
        if (!(v.record->flags & kFullCanvas)) {
            opxy::screen::bind_controls(&o->base);
        }
        displayBind(v, o);
    }
    /// As Drawing<Machine>::animate for a synth (no pad, no sample, no Shift page).
    /// @param v The renderer.
    /// @param o The page.
    /// @param controls The selected track's controls.
    /// @param elapsed The time since the last frame, as stock gives it.
    static void animate(Display& v, Page* o, const opxy::screen::Controls& controls,
                        opxy::i32 elapsed)
    {
        const u32 activation = sdkScreenActivation(o->base.page, controls.track);
        if (activation && activation != v.activation) {
            displayReset(v);
            v.activation = activation;
        }
        opxy::draw::Input& in = display_input;
        for (u32 i = 0; i < opxy::page_controls; ++i) {
            in.parameters[i] = controls.values[i];
            in.shown[i] = controls.shown[i];
        }
        for (u32 i = 0; i < opxy::parameter_slots; ++i) {
            in.slots[i] = controls.slots[i];
        }
        in.model = controls.model;
        in.pan = static_cast<opxy::i8>(controls.pan);
        in.level = static_cast<opxy::i8>(controls.level);
        in.line = static_cast<u8>(controls.line);
        in.selected_key = 0; // a synth: the trigger fields stay zero too
        const u32 pads = sizeof(controls.pads) / sizeof(controls.pads[0]);
        for (u32 i = 0; i < 4; ++i) {
            in.pad[i] = static_cast<opxy::i8>(i < pads ? controls.pads[i] : 0);
        }
        for (u32 i = opxy::platform::kDrumKitPadFields; i < 4 && i < pads; ++i) {
            in.pad[i] = static_cast<opxy::i8>(opxy::platform::drum_send_shown(
                static_cast<u32>(controls.pads[i]), (v.record->flags & kPercentSends) != 0));
        }
        in.shift = controls.choosing ? 1 : controls.shift;
        for (u32 i = 0; i < 4; ++i) {
            in.choices[i] = controls.choices[i];
        }
        in.elapsed = elapsed;
        in.track = controls.track;
        in.note_serial = controls.track < 8 ? opxy::screen::note_serial(controls.track) : 0;
        sdk_display_note_activity(controls.track, &in);
        opxy::platform::amp_envelope(controls.track, in.amp);
        in.reduced_motion = 0;
        v.render(v.state, &in, v.frame);
        if (!frameValid(*v.record, v.frame)) {
            return;
        }
        displayApply(v, o);
    }
    /// Draw a frame: read the controls, have the part render, and apply what it drew.
    /// @param o The page.
    /// @param elapsed The time since the last frame, as stock gives it.
    static void frame(Page* o, opxy::i32 elapsed)
    {
        const u32 k = static_cast<u32>(o - pages);
        if (k >= slot_count || !displays[k].record || !o->base.svg) {
            return;
        }
        Display& v = displays[k];
        opxy::screen::Controls controls = {};
        if (v.record->flags & kFullCanvas) {
            controls.track = opxy::screen::selected_track();
            sdk_synth_shown(controls.track, controls.shown);
            controls.line = controls.shown[0] >= opxy::page_controls;
            u32 words[opxy::parameter_slots];
            controls.valid =
                opxy::screen::read_shown(opxy::screen::parameters(controls.track), controls, words);
        } else if (!opxy::screen::refresh_controls(&o->base, controls)) {
            return;
        }
        if (controls.valid) {
            animate(v, o, controls, elapsed);
        }
        opxy::screen::draw(&o->base);
    }
};
/// The generic page's method table for stock.
const opxy::screen::VTable<GenericPage> kPageVtable = {
    &opxy::screen::destroy<Page>, &opxy::screen::destroy<Page>, opxy::screen::kStock8.pointer(),
    &GenericPage::frame,          &GenericPage::init,           opxy::screen::kStock20.pointer()};
/// The part page's method table for stock.
const opxy::screen::VTable<PartPage> kPartVtable = {&opxy::screen::destroy<Page>,
                                                    &opxy::screen::destroy<Page>,
                                                    opxy::screen::kStock8.pointer(),
                                                    &PartPage::frame,
                                                    &PartPage::init,
                                                    opxy::screen::kStock20.pointer()};
// A slot's page: its own artwork and the part page when its GUI part was placed, else the
// generic page.
/// The artwork a slot's page shows.
/// @param k The slot.
/// @return The machine's file name, or the generic page's.
const char* assetOf(u32 k)
{
    return k < slot_count && displays[k].record ? displays[k].record->asset : kAsset;
}
/// The method table a slot's page has.
/// @param k The slot.
/// @return kPartVtable when its GUI part is shown, else kPageVtable.
const void* vtableOf(u32 k)
{
    return k < slot_count && displays[k].record ? static_cast<const void*>(&kPartVtable)
                                                : static_cast<const void*>(&kPageVtable);
}
/// Build a slot's page, when stock makes its screens.
/// @param state The page's storage, in `pages`.
/// @param page The page's number.
/// @return The page.
char* constructPage(char* state, u32 page)
{
    Page* o = reinterpret_cast<Page*>(state);
    const u32 k = static_cast<u32>(o - pages);
    return reinterpret_cast<char*>(opxy::screen::construct(o, page, 256, assetOf(k), vtableOf(k)));
}
} // namespace
