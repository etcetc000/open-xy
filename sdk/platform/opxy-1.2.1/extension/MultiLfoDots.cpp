/// @file
/// Slot markers on the completed stock LFO image, before display cache flush.
#include "MultiLfo.hpp"
#include <opxy/extension/LfoPage.hpp>
#include "Stock.hpp"
#include "../runtime/Barrier.hpp"

namespace opxy {
namespace platform {
namespace multi_lfo {

namespace caption {
/// Stock text leaf, as in display/Screen.hpp. Only the private caption is writable.
OPXY_STOCK_AT(kTextLeaf, 840c5158);
constexpr u32 kRest = 75; ///< Resting parameter label, grey3.
constexpr u32 kBright = 205; ///< Active parameter label, grey8.
u32 owner = tracks; ///< Controller-only track with pending M4 feedback.
u32 started; ///< Controller-only start time in wrapping microseconds.
volatile u32 intensity = kRest; ///< A single aligned store publishes the shade for the display.
/// Private overlay for the stock base painter. It reads only the parsed document at offset 8.
struct Page {
    const void* vtable; ///< Unused. The painter is called directly.
    const char* asset; ///< Unused. No asset is registered for this overlay.
    const void* svg; ///< Parsed document retained for the life of the page.
    u32 unused[16]; ///< Zero padding to the size of a stock screen base.
};
static_assert(sizeof(void*) != 4 || (sizeof(Page) == 76 && __builtin_offsetof(Page, svg) == 8),
              "Stock screen base layout");

/// Display publishes a bounded request once. Only the GUI calls the parser.
enum State : u32 {
    Idle,      ///< Waiting for the first valid request.
    Requested, ///< The display published a request for the GUI to parse.
    Ready,     ///< The display may paint the retained document.
    Failed,    ///< Parsing failed. Leave the caption hidden until restart.
};
/// One immutable text and position shared by all six editors after the first request.
struct Label {
    volatile State state; ///< Request and completion flags shared between the GUI and display.
    u32 x; ///< Left edge in pixels, 0 to 479.
    u32 baseline; ///< Baseline in pixels, 10 to 217.
    char text[9]; ///< Up to eight lowercase ASCII letters and a terminator.
    u8* ink; ///< RGB bytes in the private text leaf, null if unavailable.
    Page page; ///< Overlay for the stock base painter.
};
/// Single caption shared across editor and track changes.
Label retained;

/// @param out Write cursor with room for three decimal digits.
/// @param value Whole display coordinate, 0..479.
void coordinate(char*& out, u32 value)
{
    if (value >= 100) *out++ = char('0' + value / 100);
    if (value >= 10) *out++ = char('0' + value / 10 % 10);
    *out++ = char('0' + value % 10);
}

/// @param label One immutable caption shared by all six LFO pages until restart.
void prepare(Label& label)
{
    if (label.state != Requested) return;
    barrier();
    // Same kernel reserve and one text mutex as the loadable artwork reader.
    if (word(0x11800044) < (64u << 10) + 96) return;
    constexpr char start[] = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"480\" height=\"220\" "
                             "viewBox=\"0 0 480 220\"><text id=\"heading\" transform=\"matrix(1 0 0 1 ";
    // The resting fill also serves as a fallback if the text node cannot be bound.
    constexpr char style[] = ")\" fill=\"#4B4B4B\" font-family=\"UniversNextPro-Light\" font-size=\"10px\">";
    constexpr char end[] = "</text></svg>";
    // The stock parser modifies its input. Only digits and verified letters
    // from the request can reach this private, temporary document.
    char markup[sizeof start + sizeof style + sizeof end + 7 + 8];
    char* out = markup;
    const auto append = [&](const char* s) { while (*s) *out++ = *s++; };
    append(start);
    coordinate(out, label.x);
    *out++ = ' ';
    coordinate(out, label.baseline);
    append(style);
    append(label.text);
    append(end);
    *out = 0;
    const void* doc = stock<const void*(char*)>(OPXY_STOCK(8d5f2160))(markup);
    if (!doc) {
        label.state = Failed;
        return;
    }
    stock<void(const void*)>(OPXY_STOCK(8d521028))(doc); // stock letter spacing by size
    label.page.svg = doc;
    // Same text color field as the stock Value label loop at 8d54365c.
    // Keep its alpha and never touch any of the four stock parameter nodes.
    auto* node = static_cast<u8*>(find_node(&label.page, "heading"));
    if (node && *reinterpret_cast<const u32*>(node) == kTextLeaf) {
        label.ink = node + 0x68;
    }
    barrier();
    label.state = Ready;
}
} // namespace caption

void captionActivity(u32 track, bool press)
{
    using namespace caption;
    if (track >= tracks || (!press && track != owner)) {
        if (owner != tracks) {
            owner = tracks;
            intensity = kRest;
        }
        return;
    }
    u32 clock[2] = {};
    stock<void(u32*)>(OPXY_STOCK(8d5be3a0))(clock);
    if (press) {
        owner = track;
        started = clock[0];
    }
    // Stock starts at 3.0 in Q10, subtracts twice elapsed seconds and clamps at 1.0.
    constexpr u32 kHoldUs = 1000000, kFadeUs = 500000;
    const u32 elapsed = clock[0] - started;
    if (elapsed >= kHoldUs + kFadeUs) {
        owner = tracks;
        intensity = kRest;
    } else if (elapsed <= kHoldUs) {
        intensity = kBright;
    } else {
        intensity = kRest + (kBright - kRest) * (kHoldUs + kFadeUs - elapsed) / kFadeUs;
    }
}

void prepareCaption()
{
    caption::prepare(caption::retained);
}

void drawCaption(u32 x, u32 baseline, const char* text)
{
    if (!text || !*text || x >= 480 || baseline < 10 || baseline > 217) return;
    auto& label = caption::retained;
    const auto state = label.state;
    if (state != caption::Idle && state != caption::Ready) return;
    u32 i = 0;
    for (; i < 8 && text[i]; ++i) {
        if (text[i] < 'a' || text[i] > 'z') return;
        if (state == caption::Idle) label.text[i] = text[i];
        else if (text[i] != label.text[i]) return;
    }
    if (text[i]) return;
    if (state == caption::Idle) {
        label.text[i] = 0;
        label.x = x;
        label.baseline = baseline;
        barrier();
        label.state = caption::Requested;
    } else if (!label.text[i] && label.x == x && label.baseline == baseline) {
        barrier();
        if (label.ink) {
            const u8 shade = static_cast<u8>(caption::intensity);
            label.ink[0] = label.ink[1] = label.ink[2] = shade;
        }
        stock<void(caption::Page*, u32)>(OPXY_STOCK(8d51fe1c))(&label.page, 0);
    }
}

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
    const Pixel color = gray(255);
    for (i32 x = -5; x <= 5; ++x) {
        Pixel* column = center + x * static_cast<__PTRDIFF_TYPE__>(kTileStride);
        const i32 h = kSpan[x + 5];
        for (i32 y = -h; y <= h; ++y) {
            column[y] = color;
        }
    }
    outline(center, kRim, 255);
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
/// @param on True for a solid white disc, false for a hollow disc.
/// @param selected Whether to include the outer ring.
inline void stamp(Pixel* center, bool on, bool selected)
{
    Tile& tile = tiles[(selected ? 2u : 0u) + (on ? 1u : 0u)];
    if (!tile.ready) {
        Pixel* originInTile = tile.image + 11 * kTileStride + 12;
        if (selected) {
            outline(originInTile, kRing, 255);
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

/// Fill a clipped rectangle in the display's reversed column-major layout.
/// @param context Validated drawing buffer.
/// @param x Left column.
/// @param y Top row.
/// @param width Column count.
/// @param height Row count.
/// @param brightness Monochrome intensity.
void fill(void* context, u32 x, u32 y, u32 width, u32 height, u8 brightness)
{
    if (x >= 480 || y >= 222) {
        return;
    }
    const Pixel color = gray(brightness);
    // Most caption edges are individual pixels. Their origin is already clipped.
    if (width == 1 && height == 1) {
        static_cast<Pixel*>(context)[(479 - x) * kStride + y] = color;
        return;
    }
    if (width > 480 - x) {
        width = 480 - x;
    }
    if (height > 222 - y) {
        height = 222 - y;
    }
    // A full menu replaces the completed stock image. The validated buffer
    // is word aligned. Pair visible pixels and leave the 34 padding rows alone.
    if (width == 480 && height == 222) {
        const Pair both = Pair(color) * 0x10001u;
        for (u32 col = 0; col < 480; ++col) {
            auto* dst = reinterpret_cast<Pair*>(static_cast<Pixel*>(context) + col * kStride);
            for (u32 j = 0; j < 222 / 2; ++j) {
                dst[j] = both;
            }
        }
        return;
    }
    for (u32 i = 0; i < width; ++i) {
        Pixel* dst = static_cast<Pixel*>(context) + (479 - x - i) * kStride + y;
        for (u32 j = 0; j < height; ++j) {
            dst[j] = color;
        }
    }
}

/// @return Whether stock painted Bar over this frame, including its release delay.
bool barPainted()
{
    // The compositor has already resolved the relocated screen slots and
    // recorded each layer's visibility at +0x14 (8d5214be). M4 can be the
    // selected page while Bar is still painting its last frame.
    constexpr u32 kBarPage = 73;
    const auto* screens = stock<const u32*()>(OPXY_STOCK(8d52077c))();
    const u32 bar = screens ? screens[kBarPage] : 0;
    return bar && byte(bar + 0x14);
}

/// @param buffer Buffer stock has just finished drawing.
/// @return True if the frame carried the indicators.
bool draw(u32 buffer)
{
    // The primary page can have a temporary layer above it.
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
        !word(OPXY_STOCK(840a0524)) || word(OPXY_STOCK(840a0528)) || barPainted()) {
        return false;
    }
    const u32 pattern = stock<u32(u32)>(OPXY_STOCK(8d587708))(t);
    if (!pattern) {
        return false;
    }
    auto* pixels = at<Pixel>(buffer);
    if (!drawPage(t, {pixels, fill})) {
        paint(pixels, t, byte(pattern + 0x24) != 0);
    }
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
    return result;
}

} // namespace multi_lfo
} // namespace platform
} // namespace opxy
