/// @file
// OS 1.2.1 settings pages for extensions. Stock's settings screen (COM,
// prefs_ctl, method table 8400c234) lists pages, its subscreens (a vector at
// 0801eff0, the one shown at index 0801efe4; knob 1 moves between them);
// 8c098ccc makes two of them, "system" and "midi" (8c097d00: page, title, menu,
// each page 0xb8 bytes from stock's new, 8d4d2900), and hands both to
// 8c0989f8(pages vector, array, count). The call at 8c098d36 is replaced: the
// stock pages, then one "open-xy" page, go to the same call.
//
// The open-xy page lists the extensions declaring settings, one row each
// ("press enc2 to open" beside it). Clicking knob 2 on one shows its page in
// place (title and menu swapped, as stock draws both from the page each
// frame); M1 ("back" in stock's labels) or a knob 1 click there goes back to
// the list, on the row it came from. M1 keeps stock's action on the list. A page shown again
// (activate, vt+0x10) starts on the list. A click is stock's: a knob pressed and let go without a
// turn, its pending flag at 08023c4c + knob still set at the release (8c0b5c90
// then dispatches it as a press, which a settings page ignores).
//
// A menu (8c097f0c: menu, rows, count) copies rows of {label, setting, display,
// setter}. A setting (8c089110: setting, key, initial, min, max; 0x18 bytes)
// keeps its key's address and registers it, so stock saves and loads its
// value; 8c088da0 loads it and 8c088caa returns it. The menu shows a value with
// display(text, value), which builds the text with stock's string constructor
// (8c041788), and calls setter(value) after an edit.
#include "ExtensionRuntime.hpp"
#include "Stock.hpp"

extern "C" void sdkExtensionsSettingsPages(void*, char*) __asm__("sdk_extensions_settings_pages");

namespace opxy {
namespace platform {
namespace settings_stock {
/// @brief A stock menu row.
struct MenuRow {
    /// @brief Label in the left column.
    const char* label;
    /// @brief Stock preference object.
    void* setting;
    /// @brief Writes the current choice into a stock string.
    void (*display)(void*, i32);
    /// @brief Receives the new choice index.
    void (*setter)(i32);
};
// Stock's menu object: a word stock leaves alone, then the rows' vector.
/// @brief Stock vector of menu rows.
struct Menu {
    /// @brief Reserved stock field.
    u32 unused;
    /// @brief First row.
    MenuRow* begin;
    /// @brief One past the last row.
    MenuRow* end;
    /// @brief End of allocated storage.
    MenuRow* capacity;
};
// A settings page (8c097d00): its method table, its drawing interface's (page
// + 4), its title, selected row and menu; knob 2 moves `position` by `step`
// per row, and the row is position / step (8c097c96); activate (8c097cc4)
// selects row 0 and sets `last` from the row count.
/// @brief Stock preferences page layout.
struct Page {
    /// @brief Stock virtual method table.
    const Address* methods;
    /// @brief Stock view reference.
    const void* view;
    /// @brief Page owner retained by stock.
    void* object;
    /// @brief Heading in COM.
    const char* title;
    /// @brief Selected row.
    u32 row;
    /// @brief Current list or settings menu.
    Menu* menu;
    /// @brief Stock scrolling state.
    u32 scroll[3];
    /// @brief Scroll distance per row.
    u32 step;
    /// @brief End of the scroll range.
    u32 scrollEnd;
    /// @brief Previous stock position.
    u32 last;
    /// @brief Current scroll position.
    u32 position;
};
#if __SIZEOF_POINTER__ == 4
static_assert(__builtin_offsetof(Page, title) == 0xc && __builtin_offsetof(Page, row) == 0x10 &&
                  __builtin_offsetof(Page, menu) == 0x14 &&
                  __builtin_offsetof(Page, step) == 0x24 &&
                  __builtin_offsetof(Page, position) == 0x30,
              "stock's page layout");
#endif
// Stock's subscreen vector, as Menu.
/// @brief Stock vector of COM pages.
struct Subscreens {
    /// @brief Reserved stock field.
    u32 unused;
    /// @brief First page pointer.
    void** begin;
    /// @brief End of active pages.
    void** end;
    /// @brief End of allocated storage.
    void** capacity;
};
/// @brief Identifies the stock preferences controller.
OPXY_STOCK_AT(kPrefsMethods, 8400c234);
/// @brief Preferences page vector.
OPXY_STOCK_AT(kSubscreens, 0801eff0);
/// @brief Selected page index.
OPXY_STOCK_AT(kSubscreenShown, 0801efe4);
/// @brief Pending clicks indexed by knob.
OPXY_STOCK_AT(kClickPending, 08023c4c); // a byte per knob
/// @brief Encoder and back key codes.
const u32 kKnob1 = 10;
/// @brief Knob that opens a page.
const u32 kKnob2 = 11;
/// @brief Back key.
const u32 kM1 = 6;
/// @brief Whether stock accepts key input.
OPXY_STOCK_AT(kKeyInput, 08023c48); // byte: stock takes key input
/// @brief Number of page methods to retain.
const u32 kMethods = 9; // a page's own methods; two words precede them
/// @brief Heading of the extension list.
const char* const kTitle = "open-xy";
/// @brief Maximum number of row callbacks.
const u32 kSlots = kSettingPages * kSettingRows;
/// @brief Maps one callback to its extension and row.
struct Slot {
    /// @brief Extension and row indices.
    u32 entry;
    /// @brief Row within the page.
    u32 row;
    /// @brief Immutable row metadata.
    const SettingRow* spec;
    /// @brief Persistent stock setting.
    void* setting;
};
/// @brief Bindings for the installed rows.
Slot slots[kSlots];
/// @brief Number of bound rows.
u32 slot_count;
/// @brief One stock menu per extension page.
Menu menus[kSettingPages];
/// @brief Menu headings in installation order.
const char* titles[kSettingPages];
/// @brief Number of constructed pages.
u32 page_count;
/// @brief True once registration has started.
bool built;
// The open-xy page: its list (one row per page), the page as last built, the
// page shown (kSettingPages: the list) and the page's methods with activate
// replaced.
/// @brief Top-level list of extension pages.
Menu list;
/// @brief Shared inert setting for navigation and text.
void* list_setting;
/// @brief COM page hosting the list and submenus.
Page* open_page;
/// @brief Open submenu index or the list sentinel.
u32 inside = kSettingPages;
/// @brief Page method table with a custom activation handler.
Address methods[2 + kMethods];

/// @brief Allocate a stock object.
/// @param size Bytes to allocate.
/// @return Storage or null.
void* allocate(u32 size)
{
    return stock<void*(u32)>(OPXY_STOCK(8d4d2900))(size);
}

// One setter and one display per slot, as stock passes them only the value.
/// @brief Deliver a changed setting.
/// @tparam N Row callback slot.
/// @param value Selected choice index.
template <u32 N> void set(i32 value)
{
    if (N < slot_count && value >= 0) {
        extensions_setting(slots[N].entry, slots[N].row, static_cast<u32>(value));
    }
}
// A value out of range (one saved by an earlier version of the row, which the
// extension never receives) shows the row's default, the value it has.
/// @brief Format the current choice.
/// @param text Stock destination string.
/// @param index Row callback slot.
/// @param value Index read from the preference.
void formatChoice(void* text, u32 index, i32 value)
{
    const SettingRow* row = index < slot_count ? slots[index].spec : nullptr;
    const bool known = row && value >= 0 && static_cast<u32>(value) < row->value_count;
    stock<void(void*, const char*)>(OPXY_STOCK(8c041788))(text, known ? row->values[value]
                                                                : row ? row->values[row->initial]
                                                                      : "");
}
/// @brief Bind the formatter to one row.
/// @tparam N Row callback slot.
/// @param text Stock destination string.
/// @param value Stored choice.
template <u32 N> void show(void* text, i32 value)
{
    formatChoice(text, N, value);
}
/// @brief Choice handlers indexed by slot.
void (*const setters[])(i32) = {
    set<0>,  set<1>,  set<2>,  set<3>,  set<4>,  set<5>,  set<6>,  set<7>,  set<8>,  set<9>,
    set<10>, set<11>, set<12>, set<13>, set<14>, set<15>, set<16>, set<17>, set<18>, set<19>,
    set<20>, set<21>, set<22>, set<23>, set<24>, set<25>, set<26>, set<27>, set<28>, set<29>,
    set<30>, set<31>, set<32>, set<33>, set<34>, set<35>, set<36>, set<37>, set<38>, set<39>,
    set<40>, set<41>, set<42>, set<43>, set<44>, set<45>, set<46>, set<47>};
/// @brief Text formatters indexed by slot.
void (*const displays[])(void*, i32) = {
    show<0>,  show<1>,  show<2>,  show<3>,  show<4>,  show<5>,  show<6>,  show<7>,
    show<8>,  show<9>,  show<10>, show<11>, show<12>, show<13>, show<14>, show<15>,
    show<16>, show<17>, show<18>, show<19>, show<20>, show<21>, show<22>, show<23>,
    show<24>, show<25>, show<26>, show<27>, show<28>, show<29>, show<30>, show<31>,
    show<32>, show<33>, show<34>, show<35>, show<36>, show<37>, show<38>, show<39>,
    show<40>, show<41>, show<42>, show<43>, show<44>, show<45>, show<46>, show<47>};
static_assert(sizeof(setters) / sizeof(setters[0]) == kSlots &&
                  sizeof(displays) / sizeof(displays[0]) == kSlots,
              "one setter and one display per slot");

/// @brief Ignore changes to a read-only row.
void nothing(i32)
{
}
/// @brief Show the navigation hint.
/// @param text Stock destination string.
void hint(void* text, i32)
{
    stock<void(void*, const char*)>(OPXY_STOCK(8c041788))(text, "press enc2 to open");
}
/// @brief Run the original activation method.
/// @param page Current stock page.
void activate(Page* page)
{
    stock<void(Page*)>(OPXY_STOCK(8c097cc4))(page);
}
// The list, on `row`; or extension page `p`, on its first row.
/// @brief Restore the list selection.
/// @param page Shared COM page.
/// @param row Selected extension.
void showList(Page* page, u32 row)
{
    page->title = kTitle;
    page->menu = &list;
    activate(page);
    page->row = row;
    page->position = row * page->step;
    inside = kSettingPages;
}
/// @brief Open a settings menu.
/// @param page Shared COM page.
/// @param p Index in the extension list.
void showPage(Page* page, u32 p)
{
    page->title = titles[p];
    page->menu = &menus[p];
    activate(page);
    page->position = 0;
    inside = p;
}
// Stock shows the page again (or for the first time): from the list.
/// @brief Return to the list when COM reopens.
/// @param page Page stock is activating.
void shownAgain(Page* page)
{
    if (page == open_page) {
        return showList(page, 0);
    }
    activate(page);
}
// Once: each page's settings and menu, which live as long as stock's own, and
// the list of them. The list's rows and info rows, which nothing edits, share
// one setting, sdk_ext_list (0 only).
/// @brief Register each preference once and construct its menu.
void build()
{
    built = true;
    u32 entry = 0;
    if (!extensions_settings_page(0, entry)) {
        return;
    }
    list_setting = allocate(0x18);
    if (!list_setting) {
        return;
    }
    stock<void(void*, const char*, i32, i32, i32)>(OPXY_STOCK(8c089110))(list_setting,
                                                                         "sdk_ext_list", 0, 0, 0);
    for (const ExtensionSettings* page;
         page_count < kSettingPages && (page = extensions_settings_page(page_count, entry));) {
        MenuRow rows[kSettingRows];
        u32 count = 0;
        for (; count < page->row_count; ++count) {
            const SettingRow& spec = page->rows[count];
            void* setting = spec.key ? allocate(0x18) : list_setting;
            if (!setting) {
                break;
            }
            if (spec.key) {
                stock<void(void*, const char*, i32, i32, i32)>(OPXY_STOCK(8c089110))(
                    setting, spec.key, static_cast<i32>(spec.initial), 0,
                    static_cast<i32>(spec.value_count - 1));
            }
            slots[slot_count] = {entry, count, &spec, setting};
            rows[count] = {spec.label, setting, displays[slot_count], setters[slot_count]};
            ++slot_count;
        }
        if (!count) {
            break;
        }
        stock<void(Menu*, const MenuRow*, u32)>(OPXY_STOCK(8c097f0c))(&menus[page_count], rows,
                                                                      count);
        titles[page_count++] = page->title;
    }
    if (!page_count) {
        return;
    }
    MenuRow rows[kSettingPages];
    for (u32 p = 0; p < page_count; ++p) {
        rows[p] = {titles[p], list_setting, hint, nothing};
    }
    stock<void(Menu*, const MenuRow*, u32)>(OPXY_STOCK(8c097f0c))(&list, rows, page_count);
}
// A page of stock's, shown as the open-xy page: the list, its methods stock's
// but activate, which starts it on the list.
/// @brief Install the activation override.
/// @param page Newly allocated stock page.
void makeOpenPage(Page* page)
{
    if (!methods[2]) {
        for (u32 i = 0; i < 2 + kMethods; ++i) {
            methods[i] = (page->methods - 2)[i];
        }
        methods[2 + 4] = reinterpret_cast<Address>(&shownAgain);
    }
    page->methods = &methods[2];
    open_page = page;
    inside = kSettingPages;
}
// COM shows the open-xy page.
/// @brief Check the active COM page.
/// @return True when the extension list or a submenu is visible.
bool onOpenPage()
{
    const Address* controller = stock<const Address*()>(OPXY_STOCK(8c0944b0))();
    if (!controller || *controller != kPrefsMethods) {
        return false;
    }
    const Subscreens& shown = *at<const Subscreens>(kSubscreens);
    const u32 index = word(kSubscreenShown);
    return index < static_cast<u32>(shown.end - shown.begin) && shown.begin[index] == open_page;
}
} // namespace settings_stock

// On the open-xy page: a knob 2 click opens the list's selected page; M1 or a
// knob 1 click goes back to the list. Called with every queued key, before
// stock's; true for an M1 press it took (stock's then never runs).
/// @brief Handle extension menu navigation.
/// @param event Queued stock key event.
/// @return True for a consumed back press.
bool extensionSettingsKey(const u32* event)
{
    using namespace settings_stock;
    if (!open_page || shift_held() || !byte(kKeyInput)) {
        return false;
    }
    if (event[0] == kM1 && event[1]) {
        if (inside == kSettingPages || !onOpenPage()) {
            return false;
        }
        showList(open_page, inside);
        return true;
    }
    if (event[1] || (event[0] != kKnob1 && event[0] != kKnob2) ||
        !byte(kClickPending + event[0] - kKnob1) || !onOpenPage()) {
        return false;
    }
    if (event[0] == kKnob2 && inside == kSettingPages && open_page->row < page_count) {
        showPage(open_page, open_page->row);
    } else if (event[0] == kKnob1 && inside < kSettingPages) {
        showList(open_page, inside);
    }
    return false;
}

/// @brief Restore saved choices before delivering the initial settings.
void extensionSettingsLoad()
{
    using namespace settings_stock;
    if (!built) {
        build();
    }
    for (u32 n = 0; n < slot_count; ++n) {
        if (!slots[n].spec->key) {
            continue; // an info row: never saved
        }
        stock<void(void*)>(OPXY_STOCK(8c088da0))(slots[n].setting);
        const i32 value = stock<i32(void*)>(OPXY_STOCK(8c088caa))(slots[n].setting);
        if (value >= 0) {
            extensions_setting(slots[n].entry, slots[n].row, static_cast<u32>(value));
        }
    }
}
} // namespace platform
} // namespace opxy

// R0 is stock's pages vector; R1 is 8c098ccc's frame, whose two pages are at
// +8, as the replaced R1 += 8 and R2 = 2 leave them.
/// @brief Append the extension list to the original COM pages.
/// @param vector Destination stock page vector.
/// @param frame Stock frame holding the original pages.
void sdkExtensionsSettingsPages(void* vector, char* frame)
{
    using namespace opxy;
    using namespace opxy::platform;
    using namespace opxy::platform::settings_stock;
    if (!built) {
        build();
    }
    void* pages[3];
    void* const* stockPages = reinterpret_cast<void* const*>(frame + 8);
    u32 count = 0;
    for (; count < 2; ++count) {
        pages[count] = stockPages[count];
    }
    if (page_count) {
        if (void* page = allocate(0xb8)) {
            stock<void(void*, const char*, Menu*)>(OPXY_STOCK(8c097d00))(page, kTitle, &list);
            makeOpenPage(static_cast<Page*>(page));
            pages[count++] = page;
        }
    }
    stock<void(void*, void* const*, u32)>(OPXY_STOCK(8c0989f8))(vector, pages, count);
}

extern "C" const opxy::platform::SettingsBackend*
sdkSettingsBackend() __asm__("sdk_settings_backend");
/// @return Callbacks for the built-in settings service.
const opxy::platform::SettingsBackend* sdkSettingsBackend()
{
    static const opxy::platform::SettingsBackend backend = {opxy::platform::extensionSettingsLoad,
                                                            opxy::platform::extensionSettingsKey};
    return &backend;
}
