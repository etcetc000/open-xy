/// @file
/// Slot markers on the completed stock LFO image, before display cache flush.
#include "MultiLfo.hpp"
#include "Stock.hpp"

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

/// @param value Stock signed fixed-point depth.
/// @return Unsigned magnitude, including the most negative input.
inline u32 magnitude(i32 value)
{
    const u32 bits = static_cast<u32>(value);
    return value < 0 ? 0u - bits : bits;
}

/// Keep the dimmest live fill visible inside the white selection ring.
constexpr u32 kDim = 72;
/// @param s Saved controls of an enabled or disabled oscillator.
/// @param instrument Only instrument type zero has two independent depths.
/// @return Zero for off, 28 to 100 percent intensity otherwise.
inline u32 intensity(const Settings& s, bool instrument)
{
    if (!s.on) {
        return 0;
    }
    u32 extent = magnitude(s.words[1]);
    if (instrument && s.type == 0) {
        const u32 volume = magnitude(s.words[2]);
        if (volume > extent) {
            extent = volume;
        }
    }
    return kDim + (((extent >> 16) * (255u - kDim) + 16384u) >> 15);
}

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
/// Selection remains visible at zero depth or with all slots off.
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
/// @param level Configured intensity or zero for a hollow slot.
inline void dot(Pixel* center, u32 level)
{
    if (!level) {
        outline(center, kHollow, 150);
        return;
    }
    // Largest fully covered row for each column inside the kRim.
    constexpr i32 kSpan[] = {1, 3, 4, 4, 5, 5, 5, 4, 4, 3, 1};
    const Pixel color = gray(level);
    for (i32 x = -5; x <= 5; ++x) {
        Pixel* column = center + x * static_cast<__PTRDIFF_TYPE__>(kTileStride);
        const i32 h = kSpan[x + 5];
        for (i32 y = -h; y <= h; ++y) {
            column[y] = color;
        }
    }
    outline(center, kRim, level);
}

/// One fixed tile per logical slot. No cache entries survive a key mismatch.
struct Tile {
    /// Nonzero when the intensity and selection ring are current.
    u32 key;
    /// Twenty-three columns, each aligned for paired pixel writes.
    alignas(4) Pixel image[23 * kTileStride];
};
/// The display task alone uses these tiles. Their content has no project references.
Tile tiles[lfos];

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
/// @param tile Previously drawn marker.
/// @param level Zero denotes a hollow center.
/// @param selected Whether to include the outer ring.
inline void stamp(Pixel* center, Tile& tile, u32 level, bool selected)
{
    const u32 key = 1u + level + (selected ? 256u : 0u);
    if (key != tile.key) {
        for (Pixel& pixel : tile.image) {
            pixel = 0;
        }
        Pixel* originInTile = tile.image + 11 * kTileStride + 12;
        if (selected) {
            outline(originInTile, kRing, 255);
        }
        dot(originInTile, level);
        tile.key = key;
    }
    // Even half-heights keep the first pair aligned. Copy only the disc
    // for unselected slots, including its antialiased edge.
    if (selected) {
        columns<11, 12>(center, tile);
    } else {
        columns<6, 8>(center, tile);
    }
}

/// Map the signed waveform to brightness. Using the sign keeps a square
/// wave's two halves distinct. Depth sets the upper bound, including locks.
/// @param wave Signed Q12 wave sample.
/// @param depth Signed Q12 modulation depth.
/// @param peak Configured Value Amount magnitude in Q12, zero for linear brightness.
/// @return Brightness in the same range as a nonzero configured slot.
inline u32 pulse(i32 wave, i32 depth, u32 peak = 0)
{
    const u32 phase = static_cast<u32>(4096 + (depth < 0 ? -wave : wave));
    u32 level = (phase * magnitude(depth) + 4096u) >> 13;
    if (level < peak) {
        // A positive Value wave at reduced gain can occupy just the middle
        // third of the brightness range. Expand the displayed level around
        // half the configured Amount, retaining a quarter of the slope at
        // the edges. Stronger step locks above that Amount pass through.
        const u32 room = peak - level;
        const u32 edge = level < room ? level : room;
        const u32 limit = (edge * 3) >> 2;
        const u32 distance = peak - 2 * edge;
        const u32 shift = distance < limit ? distance : limit;
        level = level < room ? level - shift : level + shift;
    }
    return kDim + (((255u - kDim) * level + 2048u) >> 12);
}

/// @param s Current controls.
/// @param instrument Whether the track uses the instrument LFO types.
/// @param wave Signed Q12 waveform.
/// @param depth Signed Q12 depth reported by the destination.
/// @return Brightness driven by the oscillator. Random's destination depth
/// also contains a per-voice gain that can stay near zero on short notes.
/// Use Amount directly for Random so its wave stays visible through retriggers.
inline u32 liveLevel(const Settings& s, bool instrument, i32 wave, i32 depth)
{
    const u32 peak = instrument && s.type == 1 ? magnitude(s.words[1]) >> 19 : 0;
    return pulse(wave, instrument && s.type == 2 ? s.words[1] >> 19 : depth, peak);
}

/// Native tables do not identify the track. Require a fresh sample after
/// every selection or idle interval before showing any live movement.
struct FrontMeter {
    u32 owner;   ///< Nonzero selection key.
    u32 pattern; ///< Pattern identifier, never dereferenced.
    u32 wave;    ///< Previous stock wave word.
    u32 packed;  ///< Stock destination and depth.
    u32 age;     ///< Remaining display frames before a stale reading expires.

    /// @param key Track, oscillator and type key, or zero when inactive.
    /// @param id Pattern identity.
    /// @param value Current waveform from stock.
    /// @param target Packed destination and depth.
    /// @param s Current controls.
    /// @param instrument Whether this is an instrument track.
    /// @return Instantaneous brightness, falling back when telemetry stops.
    u32 sample(u32 key, u32 id, u32 value, u32 target, const Settings& s, bool instrument)
    {
        if (!key || key != owner || id != pattern || (target >> 16) >= 58) {
            age = 0;
        } else if (value != wave || target != packed) {
            age = 120;
        } else if (age) {
            --age;
        }
        owner = key;
        pattern = id;
        wave = value;
        packed = target;
        return age ? liveLevel(s, instrument, static_cast<i32>(value) >> 19,
                               static_cast<i32>(target << 16) >> 19)
                   : intensity(s, instrument);
    }
};
/// Stock publishes one pair for the selected oscillator on the selected track.
FrontMeter meter;

/// @param pixels The buffer stock just painted.
/// @param t Selected track.
/// @param front Visible oscillator supplied by stock.
/// @param pattern Identifier of the current sound.
/// @param active Whether sound or transport can produce live readings.
inline void paint(Pixel* pixels, u32 t, const Settings& front, u32 pattern, bool active)
{
    u32 used = 0;
    u32 levels[lfos] = {};
    for (u32 c = 0; c < copies; ++c) {
        const u32 logical = holder(t, c);
        if (logical >= lfos || (used & (1u << logical))) {
            return;
        }
        used |= 1u << logical;
        const Settings& s = displaySettings(t, c);
        const u32 sample = active && s.on ? dotReading(t, c) : 0;
        levels[logical] = sample ? liveLevel(s, t < instruments, static_cast<i32>(sample) >> 19,
                                             static_cast<i32>(sample << 13) >> 19)
                                 : intensity(s, t < instruments);
    }
    // The remaining slot is the visible one. Never synchronize or send an
    // edit from the display task, even during a page swap.
    for (u32 i = 0; i < lfos; ++i) {
        Pixel* center = pixels + kOrigin + kPitch * i;
        if (!(used & (1u << i))) {
            // Only the destination LFOs and shared Aux emit stock meter data.
            const bool source = t >= instruments || (front.type >= 1 && front.type <= 3);
            const u32 key = active && front.on && source ? 1 + t + (i << 4) + (front.type << 6) : 0;
            const u32 table = OPXY_STOCK(080376e4);
            levels[i] = meter.sample(key, pattern, key ? word(table + 22 * 4) : 0,
                                     key ? word(table + 23 * 4) : 0, front, t < instruments);
        }
        stamp(center, tiles[i], levels[i], !(used & (1u << i)));
    }
}

/// @param buffer Buffer stock has just finished drawing.
/// @return True if the frame carried the indicators.
bool draw(u32 buffer)
{
    // The compositor records the exact visual page, including substitutions.
    const u32 page = word(OPXY_STOCK(84053434));
    if (page < 26 || page > 31) {
        if (meter.owner) {
            meter.owner = 0;
        }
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
    Settings front = {};
    front.on = byte(pattern + 0x24);
    front.type = word(pattern + 0x20);
    front.words[1] = static_cast<i32>(word(pattern + 0x3864 + (first_word + 1) * 4));
    front.words[2] = static_cast<i32>(word(pattern + 0x3864 + (first_word + 2) * 4));
    const bool active = (byte(0x08037bb6) & 31u) || playing() || aux;
    paint(at<Pixel>(buffer), t, front, pattern, active);
    return true;
}
} // namespace dots

extern "C" u32 sdkLfoDots(u32) __asm__("sdk_lfo_dots");
/// @param buffer Current display buffer supplied by stock.
/// @return Result of the original drawing call.
extern "C" u32 sdkLfoDots(u32 buffer)
{
    const u32 result = stock<u32(u32)>(OPXY_STOCK(8d51e918))(buffer);
    dots::draw(buffer);
    return result;
}

} // namespace multi_lfo
} // namespace platform
} // namespace opxy
