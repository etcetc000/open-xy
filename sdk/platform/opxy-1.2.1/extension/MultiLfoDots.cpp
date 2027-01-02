/// @file
/// Slot markers on the completed stock LFO image, before display cache flush.
#include "MultiLfo.hpp"
#include "Stock.hpp"

#ifdef OPXY_RECORDER
void sdkRecorderDraw(unsigned short* buffer);
#endif
namespace opxy {
namespace platform {
namespace multi_lfo {

namespace dots {
/// Pixel format of the display task's current buffer.
using Pixel = unsigned short;
/// 480 right-to-left columns, with 222 visible rows per column.
constexpr u32 kStride = 256;
/// First dot at (30,66). The largest radius is 11 pixels.
constexpr u32 kOrigin = (479 - 30) * kStride + 66;
/// Separate the four markers vertically.
constexpr __SIZE_TYPE__ kPitch = 30;
static_assert(kOrigin >= 11 * kStride + 12 && kOrigin % 2 == 0 &&
                  66 + kPitch * (lfos - 1) + 11 < 222,
              "markers fit the left gutter");

/// Stock off-white (`#CDCDCD`) for enabled slots and the selection ring.
constexpr u32 kOffWhite = 205;

/// @param level Monochrome intensity from 0 to 255.
/// @return Neutral RGB565 pixel.
inline Pixel gray(u32 level)
{
    return static_cast<Pixel>(((level >> 3) * 0x801u) | ((level >> 2) << 5));
}

/// Pixel coverage in an octant. No paths, heap storage or floating point per frame.
struct Edge {
    unsigned char x;     ///< Column displacement.
    unsigned char y;     ///< Row displacement.
    unsigned char alpha; ///< Fraction of a pixel covered.
};
/// Antialiased edge of a filled disc of radius 6.
constexpr Edge kRim[] = {
    {4, 4, 222}, {5, 2, 255}, {5, 3, 175}, {5, 4, 23}, {6, 0, 127}, {6, 1, 104}, {6, 2, 38},
};
/// Outline for disabled slots, radii 4.5 to 6.
constexpr Edge kHollow[] = {
    {3, 3, 53},  {4, 0, 2},   {4, 1, 31},  {4, 2, 123}, {4, 3, 245}, {4, 4, 222}, {5, 0, 255},
    {5, 1, 255}, {5, 2, 255}, {5, 3, 175}, {5, 4, 23},  {6, 0, 127}, {6, 1, 104}, {6, 2, 38},
};
/// Selection remains visible even with all slots off.
constexpr Edge kRing[] = {
    {6, 6, 9},    {7, 5, 24},  {7, 6, 196}, {7, 7, 255},  {8, 3, 13},   {8, 4, 113},  {8, 5, 237},
    {8, 6, 255},  {8, 7, 166}, {8, 8, 5},   {9, 0, 128},  {9, 1, 143},  {9, 2, 187},  {9, 3, 247},
    {9, 4, 255},  {9, 5, 240}, {9, 6, 105}, {10, 0, 255}, {10, 1, 255}, {10, 2, 255}, {10, 3, 209},
    {10, 4, 121}, {10, 5, 18}, {11, 0, 64}, {11, 1, 51},  {11, 2, 15},
};

/// Each cached column holds 24 pixels centered at row 12.
constexpr __SIZE_TYPE__ kTileStride = 24;
/// @param center Center of this slot in the drawing buffer.
/// @param curve Coverage samples for an eighth of the shape.
/// @param level Intensity independent of the stock off-page dimming.
template <u32 N> inline void outline(Pixel* center, const Edge (&curve)[N], u32 level)
{
    for (const Edge& e : curve) {
        const Pixel color = gray((e.alpha * level + 128u) >> 8);
        const u32 x = e.x;
        const u32 y = e.y;
        Pixel* left = center - x * kTileStride;
        Pixel* right = center + x * kTileStride;
        left[y] = right[y] = color;
        *(left - y) = *(right - y) = color;
        left = center - y * kTileStride;
        right = center + y * kTileStride;
        left[x] = right[x] = color;
        *(left - x) = *(right - x) = color;
    }
}

/// @param center Center of this slot.
/// @param on Whether the slot is enabled.
inline void dot(Pixel* center, bool on)
{
    if (!on) {
        outline(center, kHollow, 150);
        return;
    }
    // Largest fully covered row for each column inside the kRim.
    constexpr i32 kSpan[] = {1, 3, 4, 4, 5, 5, 5, 4, 4, 3, 1};
    const Pixel color = gray(kOffWhite);
    for (i32 x = -5; x <= 5; ++x) {
        Pixel* column = center + x * static_cast<__PTRDIFF_TYPE__>(kTileStride);
        const i32 h = kSpan[x + 5];
        for (i32 y = -h; y <= h; ++y) {
            column[y] = color;
        }
    }
    outline(center, kRim, kOffWhite);
}

/// Four fixed shapes shared by all slots and pages.
struct Tile {
    /// Each shape is drawn once on first use.
    bool ready;
    /// Twenty-three columns, each aligned for paired pixel writes.
    alignas(4) Pixel image[23 * kTileStride];
};
/// The display task alone uses these tiles. Their content has no project references.
Tile tiles[4];

/// An aligned pair of RGB565 pixels. The screen and tile can be accessed as
/// halfwords by the renderer and as words when copying a complete column.
using Pair __attribute__((__may_alias__)) = u32;

/// @param center Destination in the left margin, aligned to a word.
/// @param tile Cached shape with left-right symmetry.
template <i32 R, i32 H> inline void columns(Pixel* center, const Tile& tile)
{
    constexpr __PTRDIFF_TYPE__ kDelta = kStride;
    for (i32 x = 0; x <= R; ++x) {
        const auto* src =
            reinterpret_cast<const Pair*>(tile.image + (11 + x) * kTileStride + 12 - H);
        auto* a = reinterpret_cast<volatile Pair*>(center - x * kDelta - H);
        auto* b = reinterpret_cast<volatile Pair*>(center + x * kDelta - H);
        for (i32 y = 0; y < H; ++y) {
            const Pair value = src[y];
            a[y] = value;
            b[y] = value;
        }
    }
}

/// @param center Destination in the stock frame.
/// @param on True for a solid disc, false for a hollow disc.
/// @param selected Whether to include the outer ring.
inline void stamp(Pixel* center, bool on, bool selected)
{
    Tile& tile = tiles[(selected ? 2u : 0u) + (on ? 1u : 0u)];
    if (!tile.ready) {
        Pixel* originInTile = tile.image + 11 * kTileStride + 12;
        if (selected) {
            outline(originInTile, kRing, kOffWhite);
        }
        dot(originInTile, on);
        tile.ready = true;
    }
    // Even half-heights keep the first pair aligned. Copy only the disc
    // for unselected slots, including its antialiased edge.
    if (selected) {
        columns<11, 12>(center, tile);
    } else {
        columns<6, 8>(center, tile);
    }
}

/// @param pixels The buffer stock just painted.
/// @param t Selected track.
/// @param frontOn Enable flag of the slot in the stock editor.
inline void paint(Pixel* pixels, u32 t, bool frontOn)
{
    u32 used = 0;
    bool on[lfos] = {};
    for (u32 c = 0; c < copies; ++c) {
        const u32 logical = holder(t, c);
        if (logical >= lfos || (used & (1u << logical))) {
            return;
        }
        used |= 1u << logical;
        on[logical] = get(t, c).on != 0;
    }
    // Read only the GUI flags. Neither modulation nor playback affects the dots.
    for (u32 i = 0; i < lfos; ++i) {
        const bool selected = !(used & (1u << i));
        stamp(pixels + kOrigin + kPitch * i, selected ? frontOn : on[i], selected);
    }
}

/// @param buffer Buffer stock has just finished drawing.
/// @return True if the frame carried the indicators.
bool draw(u32 buffer)
{
    // The compositor records the exact visual page, including substitutions.
    const u32 page = word(OPXY_STOCK(84053434));
    if (page < 26 || page > 31) {
        return false;
    }
    const u32 t = byte(kSelectedTrack);
    const bool aux = t >= instruments;
    if (t >= tracks || word(kScreen) != (aux ? 1u : 0u) ||
        (aux ? (page != 31 || word(0x0801eae4) != 3) : (page == 31 || word(0x080238bc) != 3))) {
        return false;
    }
    if (!buffer || (buffer & 3) || buffer != word(0x08035d44) ||
        (buffer != word(OPXY_STOCK(84017a60)) && buffer != word(OPXY_STOCK(84017a64))) ||
        !word(OPXY_STOCK(840a0524)) || word(OPXY_STOCK(840a0528))) {
        return false;
    }
    const u32 pattern = stock<u32(u32)>(OPXY_STOCK(8d587708))(t);
    if (!pattern) {
        return false;
    }
    paint(at<Pixel>(buffer), t, byte(pattern + 0x24) != 0);
    return true;
}
} // namespace dots

extern "C" u32 sdkLfoDots(u32) __asm__("sdk_lfo_dots");
/// @param buffer Current display buffer supplied by stock.
/// @return Result of the original drawing call.
extern "C" u32 sdkLfoDots(u32 buffer)
{
    const u32 result = stock<u32(u32)>(OPXY_STOCK(8d51e918))(buffer);
    if (enabled()) {
        dots::draw(buffer);
    }
#ifdef OPXY_RECORDER
    if (buffer && !(buffer & 3) && buffer == word(0x08035d44) &&
        (buffer == word(OPXY_STOCK(84017a60)) || buffer == word(OPXY_STOCK(84017a64))) &&
        word(OPXY_STOCK(840a0524)) && !word(OPXY_STOCK(840a0528)))
        sdkRecorderDraw(at<unsigned short>(buffer));
#endif
    return result;
}

} // namespace multi_lfo
} // namespace platform
} // namespace opxy
