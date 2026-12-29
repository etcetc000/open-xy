/// @file
/// @brief The GUI processor's slots: registered with their pages, artwork only for the page that
/// shows, activated and stopped.
#pragma once

#include "../display/Screen.hpp"
#include "../runtime/Registration.hpp"
#include "LoadActivate.hpp"
#include "LoadBytes.hpp"
#include "LoadCrash.hpp"
#include "LoadExtensions.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadMessages.hpp"
#include "LoadOnChip.hpp"
#include "LoadPages.hpp"
#include "LoadPart.hpp"
#include "LoadPlan.hpp"
#include "LoadRows.hpp"
#include "LoadSlots.hpp"
#include "LoadStandIns.hpp"
#include "LoadStock.hpp"

namespace {
// ---- The page that shows ----
// Stock parses every page's artwork at a start and keeps it. Each text in one takes a mutex from
// stock's kernel heap (512 KiB a processor, about 200 KB left on this one), which some 100 pages
// used up, and stock halts then. So a slot's page has its artwork only while it shows, and only then a
// place in stock's table, the last: the compositor names each frame's page before it paints it
// (sdk_screen_show). At most one of them paints in a frame.
/// That place in stock's table of pages (tooling/stock_tables.py SCREENS), which no other page has.
const u32 kShownPlace = 255;
/// The slot whose page has its artwork, or ~0u.
u32 art_slot = ~0u; // the slot whose page has its artwork
/// The page number of the last frame showPage saw, or 0 to have it look again.
u32 shown_page;
/// True while showPage has stock read a page's artwork, so sdkLoaderSvg serves the slot's.
bool loading_page;
/// Stock's reader of a page's SVG file (Base::loader): the parsed document, which it owns, and the
/// path.
struct SvgLoader {
    /// The parsed SVG document, or null.
    const void* document;
    /// The path it is read from.
    const char* path;
};
/// Frees a slot's artwork, if it is the one that has any. Its page object stays.
/// @param k The slot; one past the last does nothing.
void leavePage(u32 k)
{
    if (k >= slot_count || k != art_slot) {
        return;
    }
    art_slot = ~0u;
    shown_page = 0;
    stock_screen_slots[kShownPlace] = nullptr;
    opxy::screen::Base* const o = pageObject(k);
    if (!o || !o->svg) {
        return;
    }
    SvgLoader* const loader = static_cast<SvgLoader*>(const_cast<void*>(o->loader));
    stock<void(SvgLoader*)>(OPXY_STOCK(8d56d5d0))(loader); // frees the document
    loader->document = nullptr;
    o->svg = nullptr;
}
/// Gives the page about to be painted its artwork, and takes it from the slot that had it. The
/// compositor calls this each frame through sdk_screen_show.
/// @param page The frame's page number.
void showPage(u32 page)
{
    if (page == shown_page) {
        return;
    }
    const u32 k = page - opxy::platform::kFirstModPage;
    if (k < slot_count && k != art_slot && pageObject(k)) {
        const u32 started = sdk_voice_ticks();
        leavePage(art_slot);
        art_slot = k;
        opxy::screen::Base* const o = pageObject(k);
        stock_screen_slots[kShownPlace] = o;
        loading_page = true;
        stock<void(opxy::screen::Base*)>(OPXY_STOCK(8d520ce0))(
            o); // its artwork, through sdkLoaderSvg
        loading_page = false;
        if (o->svg) {
            // As stock's pass does then (8d520d34): each text's letter spacing by its size, and the
            // page's init.
            stock<void(const void*)>(OPXY_STOCK(8d521028))(o->svg);
            function<void (*)(opxy::screen::Base*)>(static_cast<const void* const*>(o->vtable)[4])(
                o);
        }
        emit(put(put(put(put(0, "page slot ", k), " "), slots[k].id),
                 " us=", (sdk_voice_ticks() - started) * 328));
    }
    shown_page = page;
}

/// A player's page takes the Maestro page's place, whichever of the two it shows.
/// @param k The slot.
/// @return 1 when the page is registered; anything else refuses it.
int registerPage(u32 k)
{
    return slots[k].pool == contract::Players
               ? opxy::platform::register_player_page(&slots[k].record, &screens[k])
               : sdk_register_screen(&slots[k].record, &screens[k]);
}

/// Registers a slot's page for the first time.
/// @param k The slot.
/// @return As registerPage.
int startPage(u32 k)
{
    slots[k].record.page = reinterpret_cast<const char*>(static_cast<Address>(slots[k].page));
    screens[k] = {reinterpret_cast<char*>(&pages[k]), sizeof(Page),
                  static_cast<const char*>(vtableOf(k)), assetOf(k), &constructPage};
    return registerPage(k);
}

/// A placed synth's descriptor and display. The part page shows once the slot is active
/// (activateGui), the generic one until then.
/// @param k The slot.
/// @param o Its placed file.
void keepPage(u32 k, const Placed& o)
{
    desc_bytes[k] = o.end - o.at;
    if (o.at) {
        descs[k] = atAddress(o.at);
    }
    if (slots[k].made || o.display) {
        return;
    }
    Display& v = displays[k];
    v.record = nullptr;
    v.reset = reinterpret_cast<DisplayReset>(static_cast<Address>(o.gui.entries[0]));
    v.render = reinterpret_cast<DisplayRender>(static_cast<Address>(o.gui.entries[1]));
    v.state = atAddress(o.state);
    displayLayout(v, *o.record, o.renderer);
    kept[k] = o.record;
}

/// One slot on the GUI role: read and check its file, keep its descriptor, place its GUI
/// part when it can be drawn, register its page and then its record (as a built-in synth's
/// screen comes first), then its rows.
/// @param k The slot.
void guiSlot(u32 k)
{
    Slot& s = slots[k];
    Placed o = {};
    u32 ticks;
    const u32 preparedReason = prepareSlot(k, o, ticks);
    if (!preparedReason && !o.head) {
        keepPage(k, o);
    }
    const int page = startPage(k);
    const int result = publishSlot(k, o, preparedReason, page);
    const u32 reason = s.reason;
    u32 at = put(
        put(put(put(put(put(0, "gui slot ", k), " "), s.id), " "), contract::kPoolNames[s.pool]),
        "=", s.number);
    at = put(put(at, " page=", s.page), " ms=", ticks * 328 / 1000);
    at = reason ? put(put(at, " failed reason=", reason), " shows=")
                : put(put(at, " name="), s.name);
    if (reason) {
        at = put(put(put(at, s.id), ": "), kMessages[reason & 63]);
    }
    at = put(putStages(at, o.fileBytes), " parameters=", o.parameters);
    if (kept[k]) {
        at = put(hex(put(at, " display=part reason=ok"), " at=", o.gui.at), " heap=", s.heap);
        at = put(put(put(at, " part=", o.gui.end - o.gui.at), " imports=", o.gui.imports),
                 " veneers=", o.gui.veneers);
    } else if (s.made && !reason) {
        at = put(hex(put(at, s.made->register_screen ? " display=part" : " display=stock"),
                     " at=", o.audio.at),
                 " heap=", s.heap);
        at = put(put(put(at, " part=", o.audio.end - o.audio.at), " imports=", o.audio.imports),
                 " veneers=", o.audio.veneers);
    } else if (o.head) {
        at = put(at, " head");
    } else {
        at = put(put(at, " display=generic reason="),
                 kDisplayReasons[(reason ? 18 : o.display) & 63]);
    }
    if (kPreload && !reason) {
        at = put(hex(at, " audio-at=", o.audio.at), " audio-bytes=", o.audio.end - o.audio.at);
    }
    emit(put(put(at, " screen=", static_cast<u32>(page)),
             result < 0 ? " registered=-" : " registered=",
             result < 0 ? static_cast<u32>(-result) : result));
    endStart(s);
}
// Again at a later screen initializer (stock clears and refills its records): the same
// page and record, from what the first one read. A running machine on one of stock's pages has no
// page of its own to register, only its record.

// BEGIN register again
/// Registers a slot once more at a later screen initializer: its page, then its record.
/// @param k The slot.
void guiReregister(u32 k)
{
    Slot& s = slots[k];
    if (s.pool == contract::Extensions) {
        return;
    }
    if (s.running) {
        if (s.made->register_screen) {
            s.made->register_screen();
        }
        registerRecord(s);
    } else if (registerPage(k) == 1) {
        registerRecord(s);
    }
}

// END register again
/// The first screen initializer has run, so a later one only registers again.
bool gui_loaded;
/// The GUI processor's start: reads the plan, registers every slot and sends the results to the
/// audio processor. Called by each screen initializer.
void guiLoadAll()
{
    if (gui_loaded) {
        for (u32 k = 0; k < slot_count; ++k) {
            guiReregister(k);
        }
        for (u32 k = slot_count; k < slot_room; ++k) {
            registerPage(k);
        }
        return;
    }
    gui_loaded = true;
    logRoom();
    startLog();
    makeFolder(kLogs);
    crashRegister();
    if (readContract()) {
        {
            const Timer timer{slot_cycles};
            for (u32 k = 0; k < slot_count; ++k) {
                if (slots[k].pool == contract::Extensions) {
                    registerSlot(k);
                } else {
                    guiSlot(k);
                }
            }
            for (u32 k = slot_count; k < slot_room; ++k) { // for what a project names that isn't here
                startPage(k);
            }
        }
        heapHold(kArtworkRoom);
        sdk_screen_show = showPage;
        emit(putStart(put(0, "gui heap prepared=", heapUsed())));
    }
    sendResults(); // with no plan too: then the audio role keeps nothing
}

/// The page object as displays[k] says, the part page or the generic one. The
/// page object is built anew where it is: destroyed, constructed with ID 0 (with an ID, stock's
/// constructor puts it in stock's table) and given its page back, its identity (screens[k]) following.
/// @param k The slot.
void rebuildPage(u32 k)
{
    screens[k].vtable = static_cast<const char*>(vtableOf(k));
    screens[k].asset = assetOf(k);
    Page* o = &pages[k];
    if (!o->base.vtable) {
        return;
    }
    leavePage(k);
    opxy::screen::base_destroy(&o->base);
    clear(static_cast<u32>(reinterpret_cast<Address>(o)),
          static_cast<u32>(reinterpret_cast<Address>(o + 1)));
    opxy::screen::base_construct(&o->base, 0, assetOf(k));
    o->base.vtable = vtableOf(k);
    o->base.page = slots[k].page;
}
/// A machine with a page of its own: the generic page gives up the slot's page number and the
/// machine's screen object is constructed as at a start.
/// @param k The slot, with its machine placed.
/// @return True when the machine's screen took the page number.
bool showMachine(u32 k)
{
    const Slot& s = slots[k];
    Page* const o = &pages[k];
    leavePage(k);
    if (o->base.vtable) {
        opxy::screen::base_destroy(&o->base);
    }
    clear(static_cast<u32>(reinterpret_cast<Address>(o)),
          static_cast<u32>(reinterpret_cast<Address>(o + 1)));
    page_objects[k] = nullptr;
    return s.made->register_screen() == 1 && page_objects[k];
}
/// What stock's popup says of the extensions that did not load, having no page to say it on: the
/// one, or how many.
char extension_note[32];
// Out of line: inlined into the frame call, the toolchain's GCC 8 can run out of address registers
// (spill_failure).
/// Shows that note for two seconds, when an extension was refused. Called once, at the first
/// answer.
__attribute__((noinline)) void noteExtensions()
{
    contract::ExtensionNote note{extension_note, 0, 0};
    for (u32 k = 0; k < slot_count; ++k) {
        const Slot& s = slots[k];
        if (const u32 reason = s.pool == contract::Extensions && why(s) != 25 ? why(s) : 0) {
            note.add(s.id, kMessages[reason & 63], reason == contract::kConflict ? s.need : "");
        }
    }
    // For two seconds, as ProjectLoad.cpp's notice.
    if (note.count) {
        stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))(extension_note, 1, 0,
                                                                      0x40000000u);
    }
}
/// A slot starts to run on the GUI role: how its page shows, or null.
/// @param k The slot.
/// @return The log's words for how a machine or an extension shows; null for a synth in parts.
const char* activateGui(u32 k)
{
    Slot& s = slots[k];
    const char* shown = nullptr;
    s.active = true;
    if (kPreload && s.machine) {
        loaded::bySlot[k] = s.machine;
    }
    // Preloading, the benchmark's loads take its blob into L2 on this role too (L2Loader.cpp
    // sdkL2Add).
    if (kPreload && s.l2) {
        addL2(s);
    }
    if (kept[k]) {
        displays[k].record = kept[k];
        rebuildPage(k);
    }
    if (s.made) {
        activateMachine(s);
        if (s.pool == contract::Players) {
            giveSavedStates(k);
        }
        shown = !s.made->register_screen ? " active display=stock"
                : showMachine(k)         ? " active display=part"
                                         : " active display=failed";
    }
    if (s.extension) {
        sdkExtensionsActivate(s.number);
        s.running = true;
        heapHold(s.countedGui - s.counted); // its artwork's
        if (s.extension->sites) {
            switchSites();
        }
        shown = " active";
    }
    return shown;
}
/// And stops, before a frame draws: the generic page, no rows, and the project holds what its
/// controller kept. Nothing finds its part from then on.
/// @param k The slot.
void stopGui(u32 k)
{
    Slot& s = slots[k];
    const bool ownScreen = s.made && s.made->register_screen;
    s.ran = true; // before its data can be saved without it
    opxy::platform::copyName(s.savedName, s.name);
    opxy::platform::copyName(s.savedVersion, s.version);
    stopMachine(s);
    if (ownScreen) {
        leavePage(k);
        if (opxy::screen::Base* const o = pageObject(k)) {
            opxy::screen::base_destroy(o);
        }
        page_objects[k] = nullptr;
        registerPage(k);
    } else if (displays[k].record) {
        displays[k].record = nullptr;
        rebuildPage(k);
    }
}
} // namespace
