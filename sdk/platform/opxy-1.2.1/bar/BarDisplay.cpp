#include <opxy/extension/BarView.hpp>

#include "BarService.hpp"
#ifdef OPXY_PANEL
#include "PerformanceRuntime.hpp"
#endif
#include "Stock.hpp"

using namespace opxy;
using namespace opxy::platform;

extern "C" {
void sdkBarDrawStrip(void*, u32) __asm__("sdk_bar_draw_strip");
void sdkBarFinishFrame(u32) __asm__("sdk_bar_finish_frame");
}

namespace {
/// Stock horizontal line adapter.
struct Pixels {
    /// Paint an inclusive horizontal run.
    /// @param x0 Left endpoint.
    /// @param x1 Right endpoint.
    /// @param y Scanline.
    /// @param ink Packed stock color.
    void span(int x0, int x1, int y, u32 ink)
    {
        i32 a[2] = {x0 * 1024, y * 1024};
        i32 b[2] = {x1 * 1024, y * 1024};
        stock<void(i32*, i32*, const u32*)>(OPXY_STOCK(8d51f97e))(a, b, &ink);
    }
};

/// Read-only stock clocks for BAR painting.
struct TransportView {
    /// @return True if the transport is running.
    bool running() const
    {
        return byte(kPlaying) || byte(kPlaying + 1);
    }
    /// @param track Zero-based track.
    /// @return Playback tick or a negative value when unavailable.
    i32 patternTicks(u32 track) const
    {
        // The step LEDs at 8c0909a0 use this same track clock even when the
        // editor is pinned. The stock accessor resolves its track instance.
        return stock<i32(u32, u32)>(OPXY_STOCK(8d592a94))(OPXY_STOCK(860c6adc), track);
    }
    /// @param track Zero-based track.
    /// @return Editor page independent of the playback head.
    u32 editPage(u32 track) const
    {
        return stock<u32(u32)>(OPXY_STOCK(8d585fb4))(track);
    }
};

/// @param surface Requested strip or badge.
/// @return Validated position or an empty view.
bar_controls::View current(bar_controls::Surface surface)
{
    if (!bars::available()) {
        return {};
    }
    const u32 track = byte(kSelectedTrack);
    if (track >= 16 ||
        !bar_controls::visible(word(OPXY_STOCK(84053434)), word(OPXY_STOCK(84053438)),
                               word(OPXY_STOCK(840a0524)) != 0, word(OPXY_STOCK(840a0528)) != 0)) {
        return {};
    }
    const u32 count = stock<u32(u32)>(OPXY_STOCK(8d585fe4))(track);
    TransportView transport;
    using namespace opxy::extensions::bars;
    if (count < 1 || count > 8) {
        return {};
    }
    Event e(surface == bar_controls::Surface::Strip ? Request::Strip : Request::Badge);
    e.channel = track;
    e.bars = count;
    e.playing = transport.running();
    if (e.request == Request::Badge && e.playing) {
        e.ticks = transport.patternTicks(track);
    } else {
        e.edit = transport.editPage(track);
    }
    bars::request(e);
    return e.reply == Reply::Draw && e.result && e.result <= count
               ? bar_controls::View{count, e.result}
               : bar_controls::View{};
}
} // namespace

void sdkBarDrawStrip(void* panel, u32 mode)
{
    stock<void(void*, u32)>(OPXY_STOCK(8d51fe1c))(panel, mode);
    Pixels pixels;
    bar_controls::strip(pixels, current(bar_controls::Surface::Strip));
}

void sdkBarFinishFrame(u32 mode)
{
    bars::finishRelease();
    Pixels pixels;
    bar_controls::badge(pixels, current(bar_controls::Surface::Badge));
#ifdef OPXY_PANEL
    ::opxy::platform::performance::draw();
#endif
    stock<void(u32)>(OPXY_STOCK(8d51f3a8))(mode);
}

#include "BarNoteDisplay.hpp"

extern "C" const notes::Container* sdkBarStepNotes(u32, u32) __asm__("sdk_bar_step_notes");
const notes::Container* sdkBarStepNotes(u32 track, u32 mode)
{
    const auto* resident =
        stock<const notes::Container*(u32, u32)>(OPXY_STOCK(8d5875c8))(track, mode);
    static bar_dense::Image image;
    return bar_display::snapshot(track, resident, image);
}

extern "C" void sdkBarRollNotes(void*, u32, const bar_display::Pattern*, u32,
                                u32) __asm__("sdk_bar_roll_notes");
void sdkBarRollNotes(void* geometry, u32 track, const bar_display::Pattern* pattern, u32 arg4,
                     u32 arg5)
{
    const auto render =
        stock<void(void*, u32, const bar_display::Pattern*, u32, u32)>(OPXY_STOCK(8d55c050));
    static bar_dense::Image image;
    if (!pattern || bar_display::snapshot(track, &pattern->notes, image) != &image.base) {
        render(geometry, track, pattern, arg4, arg5);
        return;
    }
    static bar_display::Pattern scratch;
    __builtin_memcpy(scratch.prefix, pattern->prefix, sizeof scratch.prefix);
    __builtin_memcpy(scratch.suffix, pattern->suffix, sizeof scratch.suffix);
    bar_display::roll(image, scratch.notes, [&] {
        render(geometry, track, &scratch, arg4, arg5);
    });
}
