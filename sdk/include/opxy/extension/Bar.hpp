/// Experimental BAR1 control offer. Only the matching active extension sees this event.
/// No changes to the SDK's Control, Hooks, ExtensionRecord or exported slots.
#pragma once
#include <opxy/extension/Extension.hpp>
namespace opxy::extensions::bars {
/// Discriminator shared by BAR service requests and their replies.
constexpr u32 kService = 0x42415231; // BAR1, outside the physical key range
/// Type of control decision requested from the selected client.
enum class Request {
    /// Interpret a physical button.
    Press,
    /// Decide whether to show the edit strip.
    Strip,
    /// Decide whether to show the playback badge.
    Badge,
};
/// Client decision for the current request.
enum class Reply {
    /// Keep the stock path.
    Pass,
    /// Use the unmodified stock action.
    Normal,
    /// Use the stock Shift action.
    Shifted,
    /// Handle the control without changing the page.
    Consume,
    /// Select the page supplied in the result.
    Select,
    /// Extend the pattern by one bar.
    Grow,
    /// Copy the source bar to a new page.
    Duplicate,
    /// Show the requested surface.
    Draw,
};
/// Borrowed BAR control with a reply that the handler fills in.
struct Event final : Control {
    /// Operation requested by the platform.
    Request request;
    /// Physical key code.
    u32 button;
    /// Target track, or 16 when unavailable.
    u32 channel;
    /// Pattern length in bars.
    u32 bars;
    /// Zero-based selection independent of the playback head.
    u32 edit;
    /// Current pattern position, or a negative value when unavailable.
    i32 ticks;
    /// True when BAR is held.
    bool held;
    /// True when Shift is held.
    bool shift;
    /// True for the alternate press site.
    bool alternate;
    /// True when the editor accepts changes.
    bool ready;
    /// True during playback.
    bool playing;
    /// Disposition chosen by the client.
    mutable Reply reply;
    /// Page or draw result associated with the reply.
    mutable u32 result;
    /// Suppress the ordinary tap after a handled gesture.
    mutable bool cancelTap;
    /// Construct an unanswered request.
    /// @param type Control decision required from the client.
    explicit Event(Request type)
        : Control(kService, false, false, false, 0, kService), request(type), button(0),
          channel(16), bars(0), edit(0), ticks(-1), held(false), shift(false), alternate(false),
          ready(false), playing(false), reply(Reply::Pass), result(0), cancelTap(false)
    {
    }
    /// Identify a BAR control without treating a normal key as a request.
    /// @param input Borrowed queued control.
    /// @return BAR view, or null for a different control.
    static const Event* get(const Control& input)
    {
        // Every ordinary stock control has no modifier, or a physical one.
        return input.key == kService && input.modifier == kService
                   ? static_cast<const Event*>(&input)
                   : nullptr;
    }
};
} // namespace opxy::extensions::bars
