// Host contract checks for the compositor traversal (screen_order.cpp.in),
// simulating stock's loop: paint page R7 from [P4++], then the hooked advance.
#include <screen_order.cpp>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#define require(value) do { if (!(value)) { std::fprintf(stderr, "line %d\n", __LINE__); std::abort(); } } while (0)

static const opxy::u32 kSlots = 256;  // the relocated screen slots (stock_tables.SCREENS)
static const opxy::u32 kPainted = kSlots - 1;  // the last one is painted only for a mod's page
static const opxy::u32 kMod = opxy::platform::kFirstModPage + 700;
static opxy::u32 slot_of(opxy::u32 page) { return page < kSlots ? page : kSlots - 1; }
static opxy::u32 owned_page, asked, refreshes, substitutions, sample_page, sample_screen_page, sample_asked;
static int ready = 1;
int sdk_screen_owned(opxy::u32 page) { ++asked; return page == owned_page ? ready : 0; }
void sdk_send_refresh() { ++refreshes; }
void sdk_input_monitor_frame(opxy::u32 painted, opxy::u32 selected) { require(painted == 0 || (painted == 63 && selected == 63)); }
opxy::u32 substitute(opxy::u32) { ++substitutions; return 0; }
// A sample engine's own screen while its stock sample page is selected.
opxy::u32 sdk_sample_screen(opxy::u32 page) { ++sample_asked; return page == sample_page ? sample_screen_page : 0; }

// One frame; returns the pages in paint order. selected changes after the
// first advance to check that the frame keeps its snapshot.
static unsigned frame(opxy::u32 selected, opxy::u32* order) {
    static opxy::u32 slots[kSlots];
    const opxy::u32 base = opxy::u32(reinterpret_cast<__UINTPTR_TYPE__>(slots));
    opxy::platform::ScreenCursor cursor{0, base};
    unsigned count = 0;
    for (;;) {
        require(count < kSlots && cursor.slot == base + slot_of(cursor.page) * 4);
        order[count++] = cursor.page;
        cursor.slot += 4;  // the loop head's post-increment
        const bool more = sdk_screen_next(&cursor, count == 1 ? selected : 127 - selected % 2) != 0;
        if (!more) break;
    }
    require(cursor.page == kPainted);
    return count;
}

int main() {
    sdk_screen_substitute = substitute;
    opxy::u32 order[kSlots + 1];
    for (int state : {1, 0, 2}) {
        ready = state;
        for (opxy::u32 owned = 0; owned < kPainted; ++owned)
            for (opxy::u32 selected : {0u, 1u, 2u, 7u, 80u, 81u, 82u, 83u, 126u, 127u, 128u, 200u, 254u, 256u, 300u, owned}) {
                owned_page = owned;
                asked = refreshes = substitutions = 0;
                require(frame(selected, order) == kPainted);
                require(asked <= 1);  // ownership is asked once per frame at most
                require(refreshes == 1);  // the sends' effect controls, once a frame
                require(substitutions == 1); // player refresh runs on every page, once
                const bool promoted = ready == 1 && selected == owned && selected > 1;
                // Every page exactly once; the promoted page second, others ascending.
                unsigned expected = 0;
                for (unsigned i = 0; i < kPainted; ++i) {
                    if (promoted && i == 1) { require(order[i] == selected); continue; }
                    if (promoted && expected == selected) ++expected;
                    require(order[i] == expected++);
                }
            }
    }
    // A mod's page is painted second, from the last slot, and every other page after it.
    ready = 1; owned_page = kMod;
    require(frame(kMod, order) == kPainted + 1 && order[1] == kMod);
    for (unsigned i = 1; i < kPainted; ++i) require(order[i + 1] == i);
    require(frame(kMod + 1, order) == kPainted && order[1] == 1);  // one that isn't registered isn't
    // A sample engine's own screen is painted right after the stock sample page
    // it covers, only while that page is selected, and is then visible.
    owned_page = 0;
    for (opxy::u32 stock_page : {2u, 7u})
        for (opxy::u32 screen : {82u, 99u, 127u, kMod}) {
            sample_page = stock_page;
            sample_screen_page = screen;
            sample_asked = 0;
            const unsigned count = kPainted + (screen == kMod);
            require(frame(stock_page, order) == count);
            require(sample_asked == 1);
            unsigned expected = 0;
            for (unsigned i = 0; i < count; ++i) {
                if (i == stock_page + 1) { require(order[i] == screen); continue; }
                if (expected == screen) ++expected;
                require(order[i] == expected++);
            }
            require(frame(stock_page + 1, order) == kPainted);   // another page selected: stock order
            for (unsigned i = 0; i < kPainted; ++i) require(order[i] == i);
        }
    sample_page = 0;
    opxy::platform::ScreenActivation empty = {};
    require(empty.token(84, 0) == 0);
    ready = 1; owned_page = 84; frame(84, order);
    const auto first = sdk_screen_activation(84, 0);
    require(first != 0 && sdk_screen_activation(83, 7) == 0);
    // Multiple calls, background renderers and later frames preserve state.
    require(sdk_screen_activation(84, 0) == first);
    frame(84, order); require(sdk_screen_activation(84, 0) == first);
    const auto other_track = sdk_screen_activation(84, 1);
    require(other_track != first && other_track != 0);
    require(sdk_screen_activation(84, 1) == other_track);
    frame(2, order); require(sdk_screen_activation(84, 7) == 0);
    frame(84, order);
    const auto reopened = sdk_screen_activation(84, 1);
    require(reopened != other_track && reopened != 0);
    // Losing readiness and selecting another owned page are fresh activations.
    ready = 0; frame(84, order); require(sdk_screen_activation(84, 1) == 0);
    ready = 1; frame(84, order);
    const auto ready_again = sdk_screen_activation(84, 1);
    require(ready_again != reopened && ready_again != 0);
    owned_page = 85; frame(85, order);
    require(sdk_screen_activation(84, 1) == 0 && sdk_screen_activation(85, 1) != 0);
    owned_page = 84; frame(84, order);
    require(sdk_screen_activation(84, 1) != ready_again);
    opxy::platform::ScreenActivation wrap = {84, 0, 0xffffffffu, 1};
    require(wrap.token(84, 1) == 1);
    wrap.serial = 0xffffffffu; wrap.select(85);
    require(wrap.serial == 1 && wrap.token(85, 1) != 0);
    // A player's own screen occupies Maestro's layer, exactly once, and
    // leaves overlays above it. Invalid replacement slots keep stock order.
    for (opxy::u32 replacement : {0u, 1u, 46u, 84u, 256u, kMod}) {
        opxy::platform::ScreenOrder<kSlots> substituted = {};
        opxy::platform::ScreenCursor cursor = {0, 0};
        const bool mod = replacement == kMod, valid = mod || (replacement > 1 && replacement < kSlots && replacement != 46);
        unsigned visits[kSlots] = {}, count = 0;
        do {
            const auto slot = cursor.slot / 4;
            require(slot < kSlots && ++visits[slot] == 1);
            if (cursor.page == 46) require(slot == (valid ? slot_of(replacement) : 46));
            ++count;
            cursor.slot += 4;
        } while (substituted.advance(cursor, 46, replacement, [](opxy::u32) { return 0; }));
        require(count == kPainted - (valid && !mod ? 1 : 0));
        require(visits[46] == (valid ? 0u : 1u));
        require(visits[47] == 1 && visits[80] == 1);
    }
    std::puts("screen order and page/track activation ok");
    return 0;
}
