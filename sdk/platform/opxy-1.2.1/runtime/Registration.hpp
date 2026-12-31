/// @file

// Checked stock registration. Each machine's generated registration unit
// describes its record (and own screen) with the types below and exports thin C
// entry points; Registration.cpp holds the checks, registration_stock.cpp.in
// binds them to the stock tables. Startup and menu paths only, never audio.
#pragma once
#include "ModPages.hpp"
#include "Stock.hpp"

namespace opxy { namespace platform {

// Every field is a link-time address. Engine, effect and page IDs are absolute
// symbols whose values the linker (GNU ld or the browser kit) supplies, so they
// are never compile-time constants.
/// Every field is a link-time address.
struct Record {
    /// Record word 0.
    const char* factory;
    /// Record word 1.
    const char* parameter_name;
    /// Native name, 1-15 characters, at record bytes 16-47.
    const char* name;
    /// Absolute symbol: engine or effect ID.
    const char* id;
    /// Absolute symbol: screen page ID, record word 3.
    const char* page;
    /// Record word 2: 1 for engines that receive samples, else 0.
    u32 flag;
};

/// A synth's own screen page: a stock screen object in machine BSS.
struct Screen {
    /// The object, bytes long.
    char* state;
    /// Size of the payload in bytes.
    u32 bytes;
    /// Object word 0.
    const char* vtable;
    /// Object word 1: SVG asset name.
    const char* asset;
    /// Returns state and fills the page slot.
    char* (*construct)(char* state, u32 page);
};

namespace registry {
/// A stock string: inline characters while capacity < 16, else a heap pointer.
struct StockString {
    /// Retained zero for binding machine IDs to firmware layout slots.
    u32 zero;
    /// Or, from the first byte, the heap pointer.
    char text[16];
    /// Extent of the active range.
    u32 length;
    /// Maximum number of elements available before an overflow.
    u32 capacity;
};
static_assert(sizeof(StockString) == 28, "Stock string layout");



// One stock record table of 48-byte records and the name map beside it.
// Addresses are integers so the stock tables are constant data, not constructors.
/// One stock record table of 48-byte records and the name map beside it.
struct Registry {
    /// Storage for the registered machines.
    Address records;
    /// IDs below this have a record.
    u32 limit;
    /// Resolver result for an unknown name.
    u32 missing;
    /// Word 1 stays null until initialized.
    Address map;
    /// U32 (const StockString*).
    Address resolve;
    /// Stock registrar; returns no result.
    void (*add)(const Record&, u32 id, u32 page);
};

// Screen page slots. The stock getter initializes them; the table and its
// initialized byte are read without side effects.
/// Screen page slots.
struct Pages {
    /// Exclusive bound of the permitted range.
    u32 limit;
    /// Char** (): the getter.
    Address slots;
    /// Entries addressable by their firmware identifier.
    Address table;
    /// Whether registration has completed.
    Address initialized;                         // byte
};

// 1 added or repopulated, 2 already owned; negative rejects: -1 invalid IDs or name,
// -2 occupied record, -3 name map not initialized, -4 name mapped elsewhere,
// -5 inconsistent state or failed postcondition.
int add(const Registry&, const Pages&, const Record&);
// 1 when the page slot holds this screen, constructed here only if the slot and
// the whole object were empty; otherwise 0.
int add_screen(const Pages&, const Record&, const Screen&);
// 1 only while the record (and, given a screen, its loaded page) is ours.
// Read-only: calls no stock getter, allocator, registrar or resolver.
int screen_ready(const Pages&, const Record&, const Screen&);
int ready(const Registry&, const Pages&, const Record&, const Screen*);
// 1 when a stock string holds exactly the record's name.
int name_matches(const Record&, const StockString*);
// 1 when the name resolves to a registered entry, or before the name map exists
// (so nothing is refused while stock is still starting).
int known(const Registry&, const StockString*);
}

}}

extern "C" {
/// @brief Bind an instrument record to its verified firmware number.
/// @return Whether the layout accepted this registration.
int sdk_register_engine(const opxy::platform::Record*) __asm__("sdk_register_engine");
/// @brief Install one validated send implementation in the assigned slot.
/// @return Whether the layout accepted this registration.
int sdk_register_effect(const opxy::platform::Record*) __asm__("sdk_register_effect");
/// @brief Associate a machine page with its artwork and callback table.
/// @return Whether the layout accepted this registration.
int sdk_register_screen(const opxy::platform::Record*, const opxy::platform::Screen*) __asm__("sdk_register_screen");
/// @brief Check that artwork and page bindings are installed.
/// @return Whether the selected entry can be dispatched.
int sdk_screen_ready(const opxy::platform::Record*, const opxy::platform::Screen*) __asm__("sdk_screen_ready");
/// @brief Return the reserved last page slot for the SDK overlay.
/// @return Page index reserved for the SDK overlay.
opxy::u32 sdk_overlay_page() __asm__("sdk_overlay_page");
/// @brief Check that registration completed before dispatching a voice.
/// @return Whether the selected entry can be dispatched.
int sdk_engine_ready(const opxy::platform::Record*, const opxy::platform::Screen*) __asm__("sdk_engine_ready");
/// @brief An effect with its own page passes its screen; one on stock's FX page, null.
/// @return Whether the selected entry can be dispatched.
int sdk_effect_ready(const opxy::platform::Record*, const opxy::platform::Screen*) __asm__("sdk_effect_ready");
/// @brief Compare a requested title against the registered machine name.
/// @param string Borrowed string for this call.
/// @return Whether the registered name matches the requested bytes.
int sdk_name_matches(const opxy::platform::Record*, const void* string) __asm__("sdk_name_matches");
/// @brief Call the firmware implementation of engine known through the current profile.
/// @param name Stable lookup name.
/// @return Whether the firmware profile recognizes this engine.
int sdk_stock_engine_known(const void* name) __asm__("sdk_stock_engine_known");
}
