#pragma once

namespace bar_controls {
/// Bar length and position for a single display surface.
struct View {
    /// Pattern length in bars.
    unsigned count;
    /// One-based visible bar, or zero when no position is available.
    unsigned number; // One-based bar shown on this surface. Zero means there is nothing to draw.
};

inline View view(unsigned count, unsigned page)
{
    return count >= 1 && count <= 8 && page < count ? View{count, page + 1} : View{};
}

enum class Surface {
    Strip,
    Badge,
};

template <class Transport>
View surfaceView(Transport& t, unsigned track, unsigned count, Surface surface)
{
    if (track >= 16 || count < 1 || count > 8) {
        return {};
    }
    if (surface == Surface::Badge && t.running()) {
        const int ticks = t.patternTicks(track);
        if (ticks < 0) {
            return {};
        }
        constexpr unsigned kTicksPerBar = 16u * 480u;
        return view(count, static_cast<unsigned>(ticks) / kTicksPerBar);
    }
    return view(count, t.editPage(track));
}

inline bool communication(unsigned page)
{
    constexpr unsigned kTransfer = 42;
    constexpr unsigned kCom = 67;
    return page == kTransfer || page == kCom;
}

inline bool visible(unsigned primary, unsigned secondary, bool loaded, bool loading)
{
    return loaded && !loading && !communication(primary) && !communication(secondary);
}

template <class Painter>
void fill(Painter& p, int left, int top, int right, int bottom, unsigned color)
{
    for (int y = top; y <= bottom; ++y) {
        p.span(left, right, y, color);
    }
}

// Each set bit is a 2 x 2 pixel block. Submit adjacent blocks as one span.
template <class Painter>
void glyph(Painter& p, int centerX, int centerY, unsigned digit, unsigned ink)
{
    static const unsigned char rows[8][5] = {{2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7},
                                             {5, 5, 7, 1, 1}, {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7},
                                             {7, 1, 2, 2, 2}, {7, 5, 7, 5, 7}};
    if (digit < 1 || digit > 8) {
        return;
    }
    const int left = centerX - 3;
    constexpr int kHeight = 5;
    for (int y = 0; y < kHeight; ++y) {
        const unsigned bits = rows[digit - 1][y];
        for (int x = 0; x < 3;) {
            if (!(bits & (4u >> x))) {
                ++x;
                continue;
            }
            const int first = x++;
            while (x < 3 && (bits & (4u >> x))) {
                ++x;
            }
            const int top = centerY - 5 + 2 * y;
            fill(p, left + 2 * first, top, left + 2 * x - 1, top + 1, ink);
        }
    }
}

template <class Painter> void badge(Painter& p, View v)
{
    if (!v.number) {
        return;
    }
    constexpr int kX = 468;
    constexpr int kY = 165;
    constexpr int kHalfWidth = 5;
    constexpr int kHalfHeight = 7;
    constexpr unsigned kBack = 0xff171717u;
    fill(p, kX - kHalfWidth, kY - kHalfHeight, kX + kHalfWidth, kY + kHalfHeight, kBack);
    glyph(p, kX, kY, v.number, 0xffffffffu);
}

template <class Painter> void strip(Painter& p, View v)
{
    if (!v.number) {
        return;
    }
    // bar.svg on 1.2.1: bar1..4 occupy x82.4..237.6, y43..78.2.
    // The neighboring stock scale and grid dividers start at x240 and y80.5.
    constexpr int kLeft = 82;
    constexpr int kTop = 42;
    constexpr int kRight = 238;
    constexpr int kBottom = 79;
    constexpr int kY = 60;
    constexpr int kDx = 7;
    constexpr int kDy = 8;
    constexpr unsigned kBack = 0xff171717u;
    constexpr unsigned kHighlight = 0xffeeeeeeu;
    fill(p, kLeft, kTop, kRight, kBottom, kBack);
    for (unsigned i = 0; i < 8; ++i) {
        const int cx = 92 + 19 * int(i);
        const bool selected = i + 1 == v.number;
        if (selected) {
            fill(p, cx - kDx, kY - kDy, cx + kDx, kY + kDy, kHighlight);
        }
        const unsigned ink = selected ? 0xff101010u : (i < v.count ? 0xffeeeeeeu : 0xff606060u);
        glyph(p, cx, kY, i + 1, ink);
    }
}
} // namespace bar_controls
