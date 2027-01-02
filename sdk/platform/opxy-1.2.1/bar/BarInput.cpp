#include "NoteContainer.hpp"
#include "Stock.hpp"
bool barEditPage(unsigned, unsigned, opxy::platform::notes::Container*);
#include "BarService.hpp"
using opxy::u32;
using opxy::u8;

extern "C" {
u32 sdkBarPress(void*, const u32*) __asm__("sdk_bar_press");
u32 sdkBarShiftPress(void*, const u32*) __asm__("sdk_bar_shift_press");
u32 sdkBarStockPress(void*, const u32*) __asm__("sdk_bar_stock_press");
u32 sdkBarStockShiftPress(void*, const u32*) __asm__("sdk_bar_stock_shift_press");
}

namespace {
using namespace opxy::platform;

/// Physical BAR key code.
const u32 bar_key = 25;

// GUI only. Keep values across events, never a borrowed panel/event pointer.
// A zero count means the last kNumbered selection no longer owns BAR-up.
/// Identity of the editing context that owns a numbered selection.
struct PagePin {
    /// Selected track index.
    u32 track;
    /// Page chosen by the numbered key.
    u32 page;
    /// Bar count, or zero when no selection is pinned.
    u32 count;
    /// Current project identity.
    u32 project;
    /// Project generation at selection time.
    u32 generation;
    /// Pattern identity used to reject a stale release.
    u32 pattern;
};
/// Explicit selection held until BAR up.
PagePin pin;
/// One-frame guard for a late stock advance.
PagePin pending;
/// Time when the last owned BAR key was released.
u32 released_at;
/// @return Low word of the current time in microseconds.
u32 clockUs()
{
    opxy::extensions::Time now = 0;
    stock<void(opxy::extensions::Time*)>(OPXY_STOCK(8d5be3a0))(&now);
    return u32(now);
}

/// @param t Track index.
/// @return Currently selected pattern.
u32 currentPattern(u32 t)
{
    return stock<u32(u32)>(OPXY_STOCK(8d586014))(t);
}
/// @param t Track index.
/// @return Selected edit page.
u32 editPage(u32 t)
{
    return stock<u32(u32)>(OPXY_STOCK(8d585fb4))(t);
}
/// Remember an explicit selection until release.
/// @param t Track index.
/// @param page Selected edit page.
void pinEditor(u32 t, u32 page)
{
    stock<void(u32, u32)>(OPXY_STOCK(8d587458))(t, page);
    if (byte(kPlaying) || byte(kPlaying + 1)) {
        *at<volatile u8>(kPlaying + 0x17) = 0;
    }
}

/// Stock key adapter used only during the press callback.
struct BarPanel {
    /// Borrowed stock control object.
    void* controller;
    /// Current key event, borrowed during dispatch.
    const u32* event;
    /// @return Physical key code.
    u32 key() const
    {
        return event[0];
    }
    /// @return Whether BAR is down.
    bool barHeld() const
    {
        return stock<u32(u32)>(OPXY_STOCK(8d5b7d7c))(bar_key) != 0;
    }
    /// Cancel the ordinary BAR tap after a numbered selection.
    void cancelBarTap()
    {
        static_cast<u8*>(controller)[8] = 0;
    }
    /// @return Track targeted by the current panel.
    u32 track() const
    {
        return byte(kSelectedTrack);
    }
    /// @return True if Shift is down.
    bool shiftHeld() const
    {
        return opxy::platform::shift_held();
    }
    /// @param t Track index.
    /// @return Number of bars in the pattern.
    static u32 barCount(u32 t)
    {
        return stock<u32(u32)>(OPXY_STOCK(8d585fe4))(t);
    }
    /// @return True while the edit context is available.
    static bool ready()
    {
        return !word(OPXY_STOCK(840a0528)) && word(OPXY_STOCK(840a0524));
    }
    /// @param t Track index.
    /// @param source Original bar.
    /// @param destination Newly allocated bar.
    /// @return True on a successful copy.
    bool copyBar(u32 t, u32 source, u32 destination)
    {
        stock<void(u32, u32)>(OPXY_STOCK(8d5819cc))(t, source);
        return stock<u32(u32, u32)>(OPXY_STOCK(8d582680))(t, destination) != 0;
    }
    /// Set the edited pattern length.
    /// @param t Track index.
    /// @param count New length in bars.
    void setCount(u32 t, u32 count)
    {
        stock<void(u32, u32)>(OPXY_STOCK(8d587508))(t, count);
    }
    /// Publish a changed length.
    /// @param t Track index.
    void notifyTrack(u32 t)
    {
        stock<void(u32, u32)>(OPXY_STOCK(8d592190))(OPXY_STOCK(860c6adc), t);
    }
    /// Select an edit page without moving playback.
    /// @param t Track index.
    /// @param page Requested page.
    void selectPage(u32 t, u32 page)
    {
        cancelBarTap();
        if (t < 8 && !byte(kPlaying) && !byte(kPlaying + 1) && !word(OPXY_STOCK(840a0528))) {
            auto* selected = stock<notes::Container*(u32, u32)>(OPXY_STOCK(8d5875c8))(t, 1);
            if (selected && barEditPage(t, page, selected)) {
                stock<void(u32)>(OPXY_STOCK(8d587668))(
                    t); // Same dirty notification as stock step insertion.
            }
        }
        pinEditor(t, page);
        pin.count = 0;
        if (!ready() || editPage(t) != page) {
            return;
        }
        const u32 count = barCount(t);
        if (page < count && count <= 8) {
            pin = {t,
                   page,
                   count,
                   word(OPXY_STOCK(840a0524)),
                   word(OPXY_STOCK(840a0538)),
                   currentPattern(t)};
        }
    }
    /// @param shifted Whether to use stock Shift handling.
    /// @return Original handler result.
    u32 original(bool shifted) const
    {
        pin.count = 0;
        return shifted ? sdkBarStockShiftPress(controller, event)
                       : sdkBarStockPress(controller, event);
    }
    /// @param alt Whether this came through the alternate press site.
    /// @return Control disposition for the stock caller.
    u32 dispatch(bool alt)
    {
        using namespace opxy::extensions::bars;
        pending.count = 0;
        // The panel entry point is press-only. Only the key word is guaranteed.
        if (!bars::available() || !controller || !event) {
            return original(alt);
        }
        Event e(Request::Press);
        e.button = key();
        e.channel = track();
        e.held = barHeld();
        e.shift = shiftHeld();
        e.alternate = alt;
        e.ready = e.channel < 16 && ready();
        if (e.ready) {
            e.bars = barCount(e.channel);
        }
        bars::request(e);
        const u32 t = e.channel;
        switch (e.reply) {
            case Reply::Select:
                if (e.held && !e.shift && !alt && e.ready && e.result < e.bars && e.bars <= 8) {
                    selectPage(t, e.result);
                }
                return 1;
            case Reply::Grow:
            case Reply::Duplicate:
                pin.count = 0;
                if (key() != 54 || !e.ready || e.bars < 4 || e.bars >= 8) {
                    return 1;
                }
                if (e.reply == Reply::Duplicate &&
                    (!alt || e.result != e.bars - 4 || !copyBar(t, e.result, e.bars))) {
                    return 1;
                }
                setCount(t, e.bars + 1);
                notifyTrack(t);
                return 1;
            case Reply::Normal:
                if (e.cancelTap) {
                    cancelBarTap();
                }
                return original(false);
            case Reply::Shifted:
                return original(alt);
            case Reply::Consume:
                if (key() == 54 || alt || e.shift) {
                    pin.count = 0;
                }
                cancelBarTap();
                return 1;
            default:
                return original(alt);
        }
    }
};

/// @param p Pinned context.
/// @return Whether the edit still belongs to this project and pattern.
bool sameEditor(const PagePin& p)
{
    return p.count >= 2 && p.count <= 8 && p.track < 16 && p.page < p.count && BarPanel::ready() &&
           byte(kSelectedTrack) == p.track && word(OPXY_STOCK(840a0524)) == p.project &&
           word(OPXY_STOCK(840a0538)) == p.generation && p.pattern &&
           currentPattern(p.track) == p.pattern && BarPanel::barCount(p.track) == p.count;
}
} // namespace

namespace opxy::platform::bars {
// Only stock owns the physical up event. Keep the kNumbered selection across keyboard up.
// A separate BAR tap always cancels the last release before its own dispatch.
/// @param p Original selection.
/// @return Next page with wrap at the end of the pattern.
static u32 successor(const PagePin& p)
{
    return p.page + 1 == p.count ? 0 : p.page + 1;
}

/// Check for one late page advance and retire the release guard.
void finishRelease()
{
    if (!pending.count) {
        return;
    }
    const PagePin p = pending;
    pending.count = 0;
    // One UI frame at most. A delayed or unrelated render must never move a page.
    if (u32(clockUs() - released_at) <= 50000 && available() && sameEditor(p) &&
        editPage(p.track) == successor(p)) {
        pinEditor(p.track, p.page);
    }
}

/// Deliver one queued event while preserving a numbered selection.
/// @param event Borrowed key payload.
/// @param enabled Whether the input path is enabled.
/// @param deliver Original event dispatcher.
void forward(const u32* event, bool enabled, void (*deliver)(const u32*))
{
    const u32 code = event[0];
    if (event[1] || !enabled || code == bar_key) {
        pending.count = 0;
    }
    if (!pin.count) {
        deliver(event);
        return;
    }
    if (code != bar_key || event[1]) {
        if (event[1] && (code < 26 || code >= 50)) {
            pin.count = 0;
        }
        deliver(event);
        return;
    }
    const PagePin held = pin;
    pin.count = 0;
    const bool own =
        enabled && available() && sameEditor(held) && editPage(held.track) == held.page;
    deliver(event);
    if (own && !pin.count && sameEditor(held)) {
        const u32 page = editPage(held.track);
        if (page == successor(held)) {
            pinEditor(held.track, held.page);
        } else if (page == held.page) {
            released_at = clockUs();
            pending = held;
        }
    }
}
} // namespace opxy::platform::bars

u32 sdkBarPress(void* controller, const u32* event)
{
    return BarPanel{controller, event}.dispatch(false);
}
u32 sdkBarShiftPress(void* controller, const u32* event)
{
    return BarPanel{controller, event}.dispatch(true);
}
