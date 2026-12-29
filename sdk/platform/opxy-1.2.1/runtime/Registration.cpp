/// @file

// Checks behind every machine's stock registration (see Registration.hpp).
// Stock state is single-threaded on these paths. Stock calls may allocate, log
// or fail without rolling back, so each result is checked again afterwards.
#include "Registration.hpp"
#include "ModNumbers.hpp"
#include <opxy/detail/abi/Companion.hpp>

// The native link treats writable definitions in different units as distinct.
// Keep one owner here so either client can also be built on its own.
/// @param channel Zero-based channel number.
/// @param protocol Nonzero identifier shared by both clients.
/// @return Board-local storage or null when unavailable.
extern "C" opxy::u32* opxy_companion_words(opxy::u32 channel, opxy::u32 protocol) {
    static opxy::detail::CompanionSlot slots[3]{};
    return channel < 3 ? opxy::detail::bindCompanion(slots[channel], protocol) : nullptr;
}

namespace opxy { namespace platform { namespace registry {
namespace {
/// @brief Word associated with the selected slot.
/// @param symbol Borrowed symbol for this call.
/// @return Value in the representation used by binding machine IDs to firmware layout slots.
u32 value(const void* symbol) { return static_cast<u32>(reinterpret_cast<Address>(symbol)); }

const u32 kRecordWords = 12, /**< Record words reserved for binding machine IDs to firmware layout slots. */
    kNameAt = 16, /**< Profile constant for name at in binding machine IDs to firmware layout slots. */
    kNameBytes = 32; /**< Fixed buffer size in bytes, including termination where required. */

/// @brief 1-15 characters, or 0 for a name a stock string cannot hold inline.
/// @param name Stable lookup name.
/// @return Name length with an explicit zero fallback.
u32 name_length(const char* name) {
    for (u32 n = 0; n < 16; ++n)
        if (!name[n]) return n;
    return 0;
}

/// @brief Whether a page number is one of stock's table or a mod's (ModPages.hpp).
/// @param pages Read-only pages borrowed for this call.
/// @param page Assigned firmware screen number.
/// @return True when it is.
bool page_valid(const Pages& pages, u32 page) {
    return page >= kFirstModPage ? page - kFirstModPage < sdk_mod_page_count : page >= 1 && page < pages.limit;
}

/// @brief Check the ids valid condition for binding machine IDs to firmware layout slots.
/// @param registry Read-only registry borrowed for this call.
/// @param pages Read-only pages borrowed for this call.
/// @param id Identifier used to resolve the registered entry.
/// @param page Assigned firmware screen number.
/// @return True when `id < registry.limit(id) && page_valid(pages, page)`.
bool ids_valid(const Registry& registry, const Pages& pages, u32 id, u32 page) {
    return id < registry.limit(id) && page_valid(pages, page);
}

/// @brief Record at during binding machine IDs to firmware layout slots.
/// @param registry Read-only registry borrowed for this call.
/// @param id Identifier used to resolve the registered entry.
/// @return The encoded result `at<const volatile u32>(registry.base(id) + id * kRecordWords * 4)`.
const volatile u32* record_at(const Registry& registry, u32 id) {
    return at<const volatile u32>(registry.base(id) + id * kRecordWords * 4);
}
/// @brief Resolve the current record for binding machine IDs to firmware layout slots.
/// @param registry Read-only registry borrowed for this call.
/// @param key Read-only stock string borrowed for this call.
/// @return Resolve in the representation used by binding machine IDs to firmware layout slots.
u32 resolve(const Registry& registry, const StockString* key) {
    return at<u32(const StockString*)>(registry.resolve)(key);
}

// Exact full-record match. Does not dereference the factory or callbacks.
/// @brief Exact full-record match.
/// @param record Current registration or serialized entry.
/// @param r Read-only record borrowed for this call.
/// @param page Assigned firmware screen number.
/// @return False if `name[i] != (i < length ? static_cast<unsigned char>(r.name[i]) : 0)` or a subsequent
///     check fails.
bool owned(const volatile u32* record, const Record& r, u32 page) {
    if (record[0] != value(r.factory) || record[1] != value(r.parameter_name) || record[2] != r.flag ||
        record[3] != page)
        return false;
    const volatile unsigned char* name = reinterpret_cast<const volatile unsigned char*>(record) + kNameAt;
    // Asked at every control pass: the name by the character, the zeros after it by the word.
    const u32 length = name_length(r.name);
    u32 i = 0;
    for (; i < length || i & 3; ++i)
        if (name[i] != (i < length ? static_cast<unsigned char>(r.name[i]) : 0)) return false;
    for (; i < kNameBytes; i += 4)
        if (record[(kNameAt + i) / 4]) return false;
    return true;
}

/// @brief Whether the current slot is free for reuse.
/// @param record Current registration or serialized entry.
/// @return False if `record[i]` or a subsequent check fails.
bool empty(const volatile u32* record) {
    for (u32 i = 0; i < kRecordWords; ++i)
        if (record[i]) return false;
    return true;
}

/// @brief Object words 0, 1 and 3 are this machine's vtable, asset and page; word 4 is the loader stock
///     fills in (artwork may still fail to load later).
/// @param screen Read-only screen borrowed for this call.
/// @param page Assigned firmware screen number.
/// @return Whether the identity check succeeded.
bool identity(const Screen& screen, u32 page) {
    const volatile u32* object = reinterpret_cast<const volatile u32*>(screen.state);
    return object[0] == value(screen.vtable) && object[1] == value(screen.asset) && object[3] == page &&
           object[4] != 0;
}
}

/// @brief Add the current record for binding machine IDs to firmware layout slots.
/// @param registry Read-only registry borrowed for this call.
/// @param pages Read-only pages borrowed for this call.
/// @param r Read-only record borrowed for this call.
/// @return Add in the representation used by binding machine IDs to firmware layout slots.
int add(const Registry& registry, const Pages& pages, const Record& r) {
    const u32 id = value(r.id), page = value(r.page), length = name_length(r.name);
    if (!ids_valid(registry, pages, id, page) || !length) return -1;
    const volatile u32* record = record_at(registry, id);
    // A mod's record is its slot's, there before it registers (loadable/LoadRows.hpp) and kept when stock clears its own
    // with the name map, so the name can be missing; a small number's record is empty until then.
    const bool slot = id >= kFirstModNumber;
    const bool ours = slot ? owned(record, r, page) : !empty(record);
    if (!slot && ours && !owned(record, r, page)) return -2;
    if (!at<const volatile u32>(registry.map)[1]) return -3;
    StockString key = {};
    for (u32 i = 0; i < length; ++i) key.text[i] = r.name[i];
    key.length = length;
    key.capacity = 15;
    const u32 mapped = resolve(registry, &key);
    if (mapped == id) {
        if (ours) return 2;
    } else if (mapped != registry.missing) {
        return -4;
    } else if (ours && !slot) {
        return -5;
    }
    registry.add(r, id, page);
    return owned(record, r, page) && resolve(registry, &key) == id ? 1 : -5;
}

/// @brief Resolve add screen for binding machine IDs to firmware layout slots.
/// @param pages Read-only pages borrowed for this call.
/// @param r Read-only record borrowed for this call.
/// @param screen Read-only screen borrowed for this call.
/// @return Add screen with an explicit zero fallback.
int add_screen(const Pages& pages, const Record& r, const Screen& screen) {
    const u32 page = value(r.page);
    if (!page_valid(pages, page)) return 0;
    const bool mod = page >= kFirstModPage;
    if (mod && !sdk_mod_pages) return 0;
    char* volatile* const table = at<char* volatile*()>(pages.slots)();
    char* volatile* const slot = mod ? sdk_mod_pages + (page - kFirstModPage) : table + page;
    if (*slot != screen.state) {
        // An empty slot does not authorize reusing a live object: the whole
        // object must be unused. A prior construction, another ID or partial
        // state fails.
        if (*slot) return 0;
        const volatile u32* object = reinterpret_cast<const volatile u32*>(screen.state);
        for (u32 i = 0; i < screen.bytes / 4; ++i)
            if (object[i]) return 0;
        // Stock's constructor puts the object in its table. A mod's is built in the last place there, whose page
        // stays, and then has its own number.
        const u32 place = mod ? pages.limit - 1 : page;
        char* const there = table[place];
        table[place] = nullptr;
        const bool made = screen.construct(screen.state, place) == screen.state && table[place] == screen.state;
        if (mod) {
            table[place] = there;
            if (made) {
                reinterpret_cast<volatile u32*>(screen.state)[3] = page;
                *slot = screen.state;
            }
        }
        if (!made) return 0;
    }
    return identity(screen, page);
}


/// @brief Resolve screen ready for binding machine IDs to firmware layout slots.
/// @param pages Read-only pages borrowed for this call.
/// @param r Read-only record borrowed for this call.
/// @param screen Read-only screen borrowed for this call.
/// @return Whether the selected entry can be dispatched.
int screen_ready(const Pages& pages, const Record& r, const Screen& screen) {
    const u32 page = value(r.page);
    if (!page_valid(pages, page) || !*at<const volatile unsigned char>(pages.initialized)) return 0;
    const bool mod = page >= kFirstModPage;
    if (mod && !sdk_mod_pages) return 0;
    if ((mod ? sdk_mod_pages[page - kFirstModPage] : at<char* volatile>(pages.table)[page]) != screen.state) return 0;
    const volatile u32* object = reinterpret_cast<const volatile u32*>(screen.state);
    return identity(screen, page) && object[2] != 0;
}

/// @brief The producer has completed its update.
/// @param registry Read-only registry borrowed for this call.
/// @param pages Read-only pages borrowed for this call.
/// @param r Read-only record borrowed for this call.
/// @param screen Read-only screen borrowed for this call.
/// @return Ready with an explicit zero fallback.
int ready(const Registry& registry, const Pages& pages, const Record& r, const Screen* screen) {
    const u32 id = value(r.id), page = value(r.page);
    if (!ids_valid(registry, pages, id, page) || !owned(record_at(registry, id), r, page)) return 0;
    return !screen || screen_ready(pages, r, *screen);  // Without one the engine shows a stock page.
}

/// @brief A trusted value has been received.
/// @param registry Read-only registry borrowed for this call.
/// @param name Read-only stock string borrowed for this call.
/// @return Known in the representation used by binding machine IDs to firmware layout slots.
int known(const Registry& registry, const StockString* name) {
    if (!at<const volatile u32>(registry.map)[1]) return 1;
    return resolve(registry, name) != registry.missing;
}

/// @brief Honors inline and heap storage without reading past the length.
/// @param r Read-only record borrowed for this call.
/// @param string Read-only stock string borrowed for this call.
/// @return Whether the registered name matches the requested bytes.
int name_matches(const Record& r, const StockString* string) {
    const u32 length = name_length(r.name);
    if (!length || string->length != length || string->capacity < length) return 0;
    const char* text = string->text;
    if (string->capacity >= 16) {
        __builtin_memcpy(&text, string->text, sizeof text);
        if (!text) return 0;
    }
    for (u32 i = 0; i < length; ++i)
        if (text[i] != r.name[i]) return 0;
    return 1;
}
}}}
