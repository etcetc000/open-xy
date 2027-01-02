/// @file

// Internal GUI-only flat selector for the authenticated stock OS 1.2.1.
#pragma once
#include "../runtime/Stock.hpp"
#include "GrownList.hpp"

namespace opxy { namespace platform { namespace stock_browser {
/// Indirect operations supplied by the selected firmware profile.
struct Callbacks {
    /// Reference to context used by stock browser navigation.
    void* context;
    /// Dispatch confirm through the registration for stock browser navigation.
    void (*confirm)(void*, u32 index);
    /// Optional; called on close without confirmation.
    void (*cancel)(void*);
    /// Optional: every highlight stock reports, as its mode and the row's or item's id.
    void (*highlight)(void*, u32 mode, i32 id);
};
namespace detail {
/// Character range with explicit extent. Respect its stored length.
struct String {
    u32 allocator; /**< Stock allocator used for the lifetime of the associated objects. */
    char text[16]; /**< Displayed character storage. */
    u32 length, /**< Extent of the active range. */
        capacity; /**< Maximum number of elements available before an overflow. */
};
/// Contiguous range managed by the stock container.
template<class T> struct Vector {
    u32 allocator; /**< Stock allocator used for the lifetime of the associated objects. */
    T* begin; /**< First address in the range. */
    T* end; /**< Exclusive upper bound of the range. */
    T* capacity; /**< Maximum number of elements available before an overflow. */
};
/// One element in a bounded selection or work list.
struct Item {
    String name; /**< Display string borrowed from the registration record. */
    i32 id; /**< Stable lookup key within the owning registry. */
    u32 flags; /**< Bit mask controlling the optional paths in this record. */
};
/// One bank of visible controls.
struct Row {
    String name; /**< Display string borrowed from the registration record. */
    i32 id; /**< Stable lookup key within the owning registry. */
    u32 flags; /**< Bit mask controlling the optional paths in this record. */
    Vector<Item> items; /**< Entries available for this browser selection. */
    Vector<Row> children; /**< Entries below the selected folder. */
    Row* parent; /**< Reference to parent used by stock browser navigation. */
};
/// Registry of entries available to the stock chooser.
struct Catalog {
    Vector<Row> rows; /**< Visible entries on the current browser page. */
    u32 filesystem; /**< Stock file access used when resolving a selection. */
};
struct Session;
struct Delegate;
/// Profile-specific dispatch slots. Preserve order across the firmware boundary.
struct Methods {
    /// Dispatch destroy through the registration for stock browser navigation.
    void (*destroy)(Delegate*);
    /// Dispatch unused04 through the registration for stock browser navigation.
    u32 (*unused04)(Delegate*);
    /// Key associated with this event.
    u32 (*key)(Delegate*, const u32*);
    /// Dispatch shift key through the registration for stock browser navigation.
    u32 (*shift_key)(Delegate*, const u32*);
    /// Dispatch highlight through the registration for stock browser navigation.
    void (*highlight)(Delegate*, u32, i32);
    /// Module key delivered this tick, or zero.
    u32 (*page_key)(Delegate*);
    /// Dispatch unused18 through the registration for stock browser navigation.
    u32 (*unused18)(Delegate*);
    /// Dispatch click through the registration for stock browser navigation.
    u32 (*click)(Delegate*, u32);
    /// Current sequencer clock reading.
    void (*tick)(Delegate*);
    /// Dispatch leave through the registration for stock browser navigation.
    void (*leave)(Delegate*);
    /// Dispatch audition through the registration for stock browser navigation.
    void (*audition)(Delegate*, i32);
    /// Dispatch unused2c through the registration for stock browser navigation.
    u32 (*unused2c)(Delegate*);
    /// Dispatch options through the registration for stock browser navigation.
    void (*options)(Vector<String>*, Delegate*);
    /// Dispatch option through the registration for stock browser navigation.
    u32 (*option)(Delegate*);
    /// Dispatch set option through the registration for stock browser navigation.
    void (*set_option)(Delegate*, u32);
    /// An earlier operation is still in progress.
    u32 (*busy)(Delegate*);
};
/// Stock behavior retained for events the SDK does not handle.
struct Delegate {
    const Methods* methods; /**< Dispatch table associated with this engine. */
    Session* session; /**< State shared between navigation events. */
};
/// State valid for one open chooser or edit operation.
struct Session {
    /// Source of selectable stock content.
    Catalog catalog;
    /// Recipient of browser selection callbacks.
    Delegate delegate;
    /// Stock handlers for browser interaction.
    Callbacks callbacks;
    /// Text shown on the active page.
    char title[16];
    u32 count, /**< Number of elements accounted for by this operation. */
        candidate; /**< Selection awaiting confirmation. */
    bool accepted, /**< Tracks whether accepted applies during stock browser navigation. */
        closing; /**< Tracks whether closing applies during stock browser navigation. */
    /// Rows with items: the second column's controls are on.
    bool columns;
};
static_assert(sizeof(String) == 28, "Stock inline string ABI");
static_assert(sizeof(Address) != 4 || sizeof(Item) == 36, "Stock browser item ABI");
static_assert(sizeof(Address) != 4 || sizeof(Row) == 72, "Stock browser row ABI");
static_assert(sizeof(Address) != 4 || sizeof(Catalog) == 20, "Stock browser catalog ABI");
static_assert(sizeof(Methods) == 16 * sizeof(void(*)()), "Stock browser delegate ABI");
// Whether a browser shows: its rows are in use.
bool showing();
// name() for the first 15 characters of text, or fewer.
bool cut_name(String&, const char* text, u32 length = 15);
bool open(Session&, Row*, u32 count, const char* title,
          const char* const* labels, u32 initial, Callbacks, i32 track = -1);
// Rows the caller filled, each possibly holding items (a second column): the
// same modal as open. name() fills a stock string from 1..15 printable characters.
bool name(String&, const char*);
// With columns, the browser's second column (the rows' items) gets its controls,
// as stock's preset browser has them: knobs 2-4 scroll and press it.
bool open_rows(Session&, Row*, u32 count, const char* title, u32 initial, Callbacks, i32 track = -1,
               bool columns = false);
}
// Declare as a zero-initialized static aggregate. Storage and callback context
// must outlive the modal. Titles and labels are copied, printable ASCII 1..15.
// Returns false for invalid input or an occupied stock browser. No stock patch
// or public machine/WASM API is installed by this adapter.
/// Declare as a zero-initialized static aggregate.
template<u32 N> struct StockSelector {
    static_assert(N > 0 && N <= 0x7fffffffu / 72, "Nonempty bounded stock catalog");
    /// Visible entries on the current browser page.
    detail::Row rows[N];
    /// State shared between navigation events.
    detail::Session session;
    /// @brief Begin stock browser navigation.
    /// @param title Text shown on the active page.
    /// @param labels Parameter titles in declaration order.
    /// @param initial Starting value before edits.
    /// @param callbacks Operations supplied by the registered implementation.
    /// @return True when `detail::open(session, rows, N, title, labels, initial, callbacks)`.
    bool open(const char* title, const char* const (&labels)[N], u32 initial, Callbacks callbacks) {
        return detail::open(session, rows, N, title, labels, initial, callbacks);
    }
    /// @brief The same with the first count rows, 1..N, and the heading's track number shown under the title
    ///     as stock's own selectors show it (-1: none).
    /// @param title Text shown on the active page.
    /// @param labels Parameter titles in declaration order.
    /// @param count Number of valid elements.
    /// @param initial Starting value before edits.
    /// @param callbacks Operations supplied by the registered implementation.
    /// @param track Zero-based stock track index.
    /// @return Whether the open check succeeded.
    bool open(const char* title, const char* const* labels, u32 count, u32 initial, Callbacks callbacks,
              i32 track = -1) {
        return count <= N && detail::open(session, rows, count, title, labels, initial, callbacks, track);
    }
};
/// The same for as many rows as there are mods, each with a number of the caller's. Fill it anew each time.
struct StockChooser {
    /// Rows of its own: a build has fewer choices, the loader's heap has room for more.
    static const u32 fixed_rows = 32;
    GrownList<detail::Row, fixed_rows> rows; /**< The browser's rows. */
    GrownList<u32, fixed_rows> numbers; /**< Each row's number. */
    u32 count; /**< How many rows there are. */
    detail::Session session; /**< The browser's state. */
    /// @brief Empty the list.
    /// @return False while a browser shows, which may be this one.
    bool clear() { return !detail::showing() && (count = 0, true); }
    /// @brief Add a row, unless there is no memory for another or the browser can't show the label.
    /// @param label Its text, printable: the first 15 characters show.
    /// @param number Its number.
    void add(const char* label, u32 number) {
        if (!rows.fits(count + 1) || !numbers.fits(count + 1)) return;
        rows[count] = detail::Row{};
        rows[count].id = static_cast<i32>(count);
        if (!detail::cut_name(rows[count].name, label)) return;
        numbers[count++] = number;
    }
    /// @brief Show it.
    /// @param title The heading, 1..15 printable characters.
    /// @param initial The row highlighted first.
    /// @param callbacks What to do with a choice.
    /// @param track The track named under the title, or -1.
    /// @return Whether it shows.
    bool open(const char* title, u32 initial, Callbacks callbacks, i32 track = -1) {
        return detail::open_rows(session, rows.items(), count, title, initial, callbacks, track);
    }
};
}}}
