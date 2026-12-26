/// @file
// The SDK's overlay (Overlay.hpp). The compositor (8d5213f4) paints a slot that is
// the current page, or whose method-table entry +8 says so, as it does stock's
// own overlays (the octave indicator). This one says so while a client wants it,
// and for one frame after, which hides what was shown. It takes no input.
#include "Overlay.hpp"

#include "../runtime/Registration.hpp"
#include "Screen.hpp"

extern "C" {
/// @brief Register the SDK overlay screen after the machines' screens (`startup.cpp.in`).
void sdkOverlayStartup() __asm__("sdk_overlay_startup");
}

namespace {
using opxy::i32;
using opxy::u32;
using namespace opxy::screen;
using opxy::platform::overlay::Client;

const char kAsset[] = "openxy_overlay.svg"; ///< Overlay SVG asset file name.
/// Frames painted while the artwork loads; a build without the file then stops asking.
const u32 kLoadFrames = 120;

/// Screen instance state for the SDK overlay.
struct Object {
    Base base;   ///< Stock screen base prefix.
    u32 bound;   ///< Nonzero once clients have been bound to the loaded SVG.
    u32 loading; ///< Frame counter while waiting for SVG load.
    u32 shown;   ///< Nonzero if any client was shown on the previous frame.
};
Object overlay; ///< Global overlay screen instance.

/// @brief Invoke `f` for every linked overlay client.
/// @param f Callable taking `const Client*`.
template <typename F> void each(F f)
{
    for (const Client* const* c = sdk_overlay_clients; *c; ++c) {
        f(*c);
    }
}

/// Screen renderer callbacks for the SDK overlay.
struct Overlay {
    using Object = ::Object; ///< Screen object type for `VTable<Overlay>`.
    /// @brief Bind all clients to the loaded SVG once.
    /// @param o Overlay screen object.
    static void bind(Object* o)
    {
        if (!o->base.svg || o->bound) {
            return;
        }
        each([&](const Client* c) {
            c->bind(&o->base);
        });
        o->bound = 1;
    }
    /// @brief Compositor paint predicate: nonzero while loading, wanted, or hiding the last frame.
    /// @param o Overlay screen object.
    /// @return 1 to paint this frame, 0 to skip.
    static u32 paint(Object* o, u32)
    {
        bind(o);
        if (!o->bound) {
            if (o->loading < kLoadFrames) {
                ++o->loading;
                return 1u;
            }
            return 0u;
        }
        bool wanted = false;
        each([&](const Client* c) {
            wanted = c->wanted() || wanted;
        });
        return (wanted || o->shown) ? 1u : 0u;
    }
    /// @brief Per-frame update: notify each client and redraw the overlay SVG.
    /// @param o Overlay screen object.
    static void frame(Object* o, i32)
    {
        bind(o);
        if (!o->bound) {
            return;
        }
        o->shown = 0;
        each([&](const Client* c) {
            const bool wanted = c->wanted();
            c->frame(wanted);
            o->shown |= wanted ? 1u : 0u;
        });
        draw(&o->base);
    }
    /// @brief Screen init callback: bind clients if SVG is already loaded.
    /// @param o Overlay screen object.
    static void init(Object* o)
    {
        bind(o);
    }
};

/// Stock screen vtable for the SDK overlay.
const VTable<Overlay> kVTable = {
    &destroy<Object>, &destroy<Object>, reinterpret_cast<const void*>(&Overlay::paint),
    &Overlay::frame,  &Overlay::init,   reinterpret_cast<const void*>(kStockEntry20),
};

/// @brief Construct the overlay screen object in stock's screen slot.
/// @param state Uninitialized screen state buffer.
/// @param page Assigned page slot ID.
/// @return Initialized screen object pointer.
char* construct(char* state, u32 page)
{
    return reinterpret_cast<char*>(opxy::screen::construct(
        reinterpret_cast<Object*>(state), page, sdk_overlay_page() + 1, kAsset, &kVTable));
}
} // namespace

// GUI role, after the machines' screens (startup.cpp.in). A layout from a build that gave
// the last page to a machine keeps it, and the overlay is absent.
void sdkOverlayStartup()
{
    const opxy::platform::Record record = {
        nullptr, nullptr, nullptr, nullptr, reinterpret_cast<const char*>(sdk_overlay_page()), 0};
    const opxy::platform::Screen screen = {reinterpret_cast<char*>(&overlay), sizeof(overlay),
                                           reinterpret_cast<const char*>(&kVTable), kAsset,
                                           construct};
    sdk_register_screen(&record, &screen);
}
