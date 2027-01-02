#pragma once
#include <opxy/extension/Extension.hpp>

namespace bar_controls {
constexpr unsigned kNumberedCount = 10, kPlusKey = 54;

// Physical order is 1 through 9, then 0. Stock uses the same order for scale.
inline unsigned accidentalIndex(unsigned key)
{
    constexpr unsigned char kNumbered[] = {27, 29, 31, 34, 36, 39, 41, 43, 46, 48};
    for (unsigned i = 0; i < sizeof(kNumbered); ++i) {
        if (kNumbered[i] == key) {
            return i;
        }
    }
    return kNumberedCount;
}

// Stock owns shorter patterns, including its original duplicate choices.
// For upper pages repeat the corresponding bar of the first four-bar phrase.
template <class Stock> unsigned grow(Stock& stock, bool duplicate)
{
    const unsigned track = stock.track();
    if (track >= 16 || !stock.ready()) {
        return 1;
    }
    const unsigned count = stock.barCount(track);
    if (count >= 1 && count < 4) {
        return stock.original(duplicate);
    }
    if (count < 4 || count >= 8) {
        return 1;
    }
    if (duplicate && !stock.copyBar(track, count - 4, count)) {
        return 1;
    }
    stock.setCount(track, count + 1);
    stock.notifyTrack(track);
    return 1;
}

template <class Stock> unsigned press(Stock& stock, bool shiftedDispatch)
{
    const unsigned key = stock.key();
    if (key == kPlusKey) {
        return grow(stock, shiftedDispatch); // BAR controller + key
    }
    const unsigned index = accidentalIndex(key);
    if (index == kNumberedCount || !stock.barHeld()) {
        return stock.original(shiftedDispatch);
    }

    const bool scale = shiftedDispatch || stock.shiftHeld();
    // BAR alone reserves only the first eight keys for page navigation.
    if (index >= 8 && !scale) {
        return stock.original(false);
    }

    // Disarm only the automatic page advance on a short BAR release.
    stock.cancelBarTap();
    const unsigned track = stock.track();
    if (track >= 16) {
        return 1;
    }
    if (scale) {
        return stock.original(false);
    }

    const unsigned count = stock.barCount(track);
    if (count <= 8 && index < count) {
        stock.selectPage(track, index);
    }
    return 1;
}
} // namespace bar_controls
