#include "PlayerGesture.hpp"

using namespace opxy;
using namespace opxy::platform::sequence;

int main()
{
    constexpr u32 kHoldUs = 253000;
    Menu menu{};
    menu.holdUs = kHoldUs;
    auto input = [&](const extensions::InputActivity& event) { menu.inputKey(event); };
    Target t{1, 2, 3, 0};
    u32 time = 0;
    u32 stock[12]{};
    u32 count = 0;
    u32 calls[4]{};
    bool inEditor = true;
    auto key = [&](u32 code, bool on, bool allowed = true, bool clean = true) {
        const u32 event[] = {code, on, 42, time};
        return menu.route(
            event, t, allowed, clean, inEditor, time,
            [&](const u32* e) {
                stock[count++] = e[0] + 100 * e[1] + e[3];
            },
            [&](u32 c) {
                ++calls[static_cast<u32>(c)];
            });
    };
    if (key(22, true, false) || key(22, true) || key(22, false) || key(22, true, true, false) ||
        key(22, true) || key(22, false) || key(6, true)) {
        return 1;
    }
    if (!key(22, true) || !key(22, true) || count) {
        return 2;
    }
    time = kHoldUs - 1;
    if (menu.visible(time) || !key(22, false) || count != 2 || stock[0] != 122 ||
        stock[1] != 22 + time) {
        return 3;
    }
    time = ~0u - 40;
    key(22, true);
    time += kHoldUs;
    if (!menu.visible(time)) {
        return 4;
    }
    key(22, false);
    if (count != 2 || menu.visible(time)) {
        return 5;
    }
    for (u32 i = 0; i < 4; ++i) {
        key(22, true);
        time += kHoldUs;
        if (!key(6 + i, true) || !key(6 + i, true) || calls[i] != 1) {
            return 6;
        }
        if (i % 2) {
            if (!key(22, false) || !key(6 + i, false)) {
                return 7;
            }
        } else if (!key(6 + i, false) || !key(22, false)) {
            return 8;
        }
    }
    key(22, true);
    ++t.generation;
    if (key(9, true) || key(9, false)) {
        return 11;
    }
    key(22, false);
    key(22, true);
    input({0, 60, 100, true});
    key(22, false);
    if (calls[3] != 1 || count != 2) {
        return 9;
    }
    key(22, true);
    if (key(50, true) || count != 3 || key(22, false)) {
        return 10;
    }
    key(22, true);
    if (!key(7, true) || !key(9, true) || calls[1] != 2 || calls[3] != 1) {
        return 12;
    }
    if (!key(9, false) || !key(22, false) || !key(7, false) || count != 3) {
        return 13;
    }
    // One press opens the stock editor and starts the hold. Only the original edges go to stock.
    t.track = 15;
    inEditor = false;
    if (key(22, true) || menu.hold() || menu.visible(time)) {
        return 14;
    }
    time += kHoldUs - 1;
    menu.observe(t, false, time);
    if (menu.hold() || menu.visible(time)) {
        return 15;
    }
    inEditor = true;
    if (!key(22, true) || menu.visible(time)) {
        return 16;
    }
    ++time;
    if (!menu.visible(time) || !key(9, true) || calls[3] != 2) {
        return 17;
    }
    if (key(22, false) || !key(9, false) || menu.hold() || count != 3) {
        return 18;
    }
    input({15, 127, 127, true});
    if (menu.onsets[15] != 1 || menu.onsets[8]) {
        return 19;
    }
    input({15, 127, 0, false});
    input({16, 60, 1, true});
    input({15, 128, 1, true});
    if (menu.onsets[15] != 1) {
        return 20;
    }
    return 0;
}
