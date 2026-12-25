/// @file
/// @brief The GUI processor's slots: registered with their pages, artwork only for the page that
/// shows, activated and stopped.
#pragma once

#include "../display/Screen.hpp"
#include "../runtime/Registration.hpp"
#include "LoadActivate.hpp"
#include "LoadBytes.hpp"
#include "LoadContract.hpp"
#include "LoadCrash.hpp"
#include "LoadFile.hpp"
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
// used up, and stock halts then. So a slot's page has its artwork only while it shows: stock's own
// pass leaves it out (sdkLoaderPage), and the compositor names each frame's page before it paints
// it (sdk_screen_show). At most one of them paints in a frame.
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
    u32 k = 0;
    while (k < slot_count && (slots[k].page != page || !pageObject(k))) {
        ++k;
    }
    if (k < slot_count && k != art_slot) {
        const u32 started = sdk_voice_ticks();
        leavePage(art_slot);
        art_slot = k;
        opxy::screen::Base* const o = pageObject(k);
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
    return slots[k].pool == contract::PoolPlayers
               ? opxy::platform::register_player_page(&slots[k].record, &screens[k])
               : sdk_register_screen(&slots[k].record, &screens[k]);
}

// One slot on the GUI role: read and check its file, keep its descriptor, place its GUI
// part when it can be drawn, register its page and then its record (as a built-in synth's
// screen comes first), then its rows.
/// What preparing the slots took on the GUI role, in voice ticks, for the log.
u32 gui_ticks;
/// One slot on the GUI role: read and check its file, keep its descriptor, place its GUI
/// part when it can be drawn, register its page and then its record (as a built-in synth's
/// screen comes first), then its rows.
/// @param k The slot.
void guiSlot(u32 k)
{
    Slot& s = slots[k];
    Path path;
    modulePath(s.id, path);
    const u32 started = sdk_voice_ticks();
    Placed o = {};
    u32 reason = s.off; // not enabled, skipped or no modules: never read
    stagesStart();
    prefix_bytes = 0;
    if (s.off) {
    } else if (File* file = fileOpen(path, "rb")) {
        reason = place(s, file, o);
        fileClose(file);
    } else {
        reason = 1; // no file
    }
    const u32 ticks = sdk_voice_ticks() - started;
    gui_ticks += ticks;
    if (!reason) {
        for (u32 i = 0; i < 16; ++i) {
            s.name[i] = o.name[i];
        }
        for (u32 i = 0; i < 8; ++i) {
            for (u32 j = 0; j < 16; ++j) {
                labels[k][i][j] = o.labels[i][j];
            }
        }
        if (o.at) {
            descs[k] = atAddress(o.at);
        }
        desc_bytes[k] = o.end - o.at;
        s.audio = o.audio;           // a synth's is placed only preloading, for the benchmark
        if (!s.made && !o.display) { // the part page once both roles agree (followAudio); the
                                     // generic page until then
            Display& v = displays[k];
            kept[k] = o.record;
            v.record = nullptr;
            v.reset = reinterpret_cast<DisplayReset>(static_cast<Address>(o.gui.entries[0]));
            v.render = reinterpret_cast<DisplayRender>(static_cast<Address>(o.gui.entries[1]));
            v.state = atAddress(o.state);
            displayLayout(v, *o.record, o.renderer);
        }
    }
    s.record.factory = reinterpret_cast<const char*>(
        kFactories[k]); // called here only by the benchmark (preloading)
    s.record.parameter_name = reinterpret_cast<const char*>(kNames[k]);
    s.record.name = s.name;
    s.record.id = reinterpret_cast<const char*>(static_cast<Address>(s.number));
    s.record.page = reinterpret_cast<const char*>(static_cast<Address>(s.page));
    s.record.flag = reason ? 0 : o.flag;
    screens[k] = {reinterpret_cast<char*>(&pages[k]), sizeof(Page),
                  static_cast<const char*>(vtableOf(k)), assetOf(k), &constructPage};
    const int page = registerPage(k);
    const int result = page == 1 ? registerRecord(s) : -6;
    s.registered = static_cast<u32>(result);
    if (!reason && result < 1) {
        reason = 18;
    }
    s.reason = reason;
    for (u32 i = 0; i < sizeof s.need; ++i) {
        s.need[i] = o.need[i];
    }
    if (s.made && !reason && s.pool != contract::PoolPlayers) {
        showRows(s); // a player has its own (addPlayers)
    }
    addRows(k, o, result >= 1);
    u32 at = put(
        put(put(put(put(put(0, "gui slot ", k), " "), s.id), " "), contract::kPoolNames[s.pool]),
        "=", s.number);
    at = put(put(at, " page=", s.page), " ms=", ticks * 328 / 1000);
    at = reason ? put(put(at, " failed reason=", reason), " shows=")
                : put(put(at, " name="), s.name);
    if (reason) {
        at = put(put(put(at, s.id), ": "), kMessages[reason & 31]);
    }
    if (reason == kOverBudget) {
        at = put(put(at, " heap="), kHeapNames[budget_over]);
    } else {
        at = put(putStages(at, prefix_bytes), " parameters=", o.parameters);
    }
    if (kept[k]) {
        at = put(hex(put(at, " display=part reason=ok"), " at=", o.gui.at), " heap=", s.heap);
        at = put(put(put(at, " part=", o.gui.end - o.gui.at), " imports=", o.gui.imports),
                 " veneers=", o.gui.veneers);
    } else if (s.made && !reason) {
        at = put(hex(put(at, s.made->register_screen ? " display=part" : " display=stock"),
                     " at=", o.audio.at),
                 " heap=", s.heap);
        at = put(put(put(at, " part=", o.audio.end - o.audio.at), " imports=", o.imports),
                 " veneers=", o.audio.veneers);
    } else {
        at = put(put(at, " display=generic reason="),
                 kDisplayReasons[(reason ? 18 : o.display) & 31]);
    }
    if (kPreload && !reason) {
        at = put(hex(at, " audio-at=", o.audio.at), " audio-bytes=", o.audio.end - o.audio.at);
    }
    emit(put(put(at, " screen=", static_cast<u32>(page)),
             result < 0 ? " registered=-" : " registered=",
             result < 0 ? static_cast<u32>(-result) : result));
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
        return;
    }
    gui_loaded = true;
    logRoom();
    startLog();
    makeFolder(kLogs);
    crashRegister();
    if (readContract()) {
        for (u32 k = 0; k < slot_count; ++k) {
            guiSlot(k);
        }
        heapHold(kArtworkRoom);
        sdk_screen_show = showPage;
        emit(put(put(put(0, "gui heap prepared=", heapUsed()), " ms="), gui_ticks * 328 / 1000));
    }
    sendResults(); // with no plan too: then the audio role keeps nothing
}

// The audio role's answer (or, without one, kGuiWait after the results), at the start of a
// GUI frame, before any page draws: each slot it says is active is activated here: its part
// page, if it has one, replaces the generic page; every other slot gives back its blocks
// (nothing calls its part, and its descriptor is no longer read) and its page says why. The
// page object is built anew where it is, so stock's page slot keeps pointing at it: destroyed,
// constructed with ID 0 (with an ID, stock's constructor asserts on the occupied slot) and
// given its page back, its identity (screens[k]) following.
/// Builds a slot's page object anew where it is, with its part's page or the generic one.
/// @param k The slot.
void showPart(u32 k)
{
    displays[k].record = kept[k];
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
/// machine's screen object is constructed there as at a start.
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
    stock_screen_slots[s.page] = nullptr;
    return s.made->register_screen() == 1 && stock_screen_slots[s.page];
}
} // namespace
