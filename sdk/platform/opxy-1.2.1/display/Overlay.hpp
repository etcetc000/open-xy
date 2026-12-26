/// @file
// The SDK's overlay over every page (Overlay.cpp): one screen in the last page
// slot, which no machine is given, drawing its clients' artwork from
// content/display/openxy_overlay.svg. Each client owns a group there and shows it
// only while it wants to be seen.
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace platform {
namespace overlay {

/// Client callbacks for one group in `openxy_overlay.svg`.
struct Client {
    void (*bind)(void* page);  ///< Artwork has loaded: find its nodes (a `screen::Base`).
    bool (*wanted)();          ///< Polled every frame, so keep it cheap.
    void (*frame)(bool shown); ///< Before drawing: show its group, or hide it.
};

} // namespace overlay
} // namespace platform
} // namespace opxy

/// @return The clients the build links, ending in null (generated: `tooling/overlay_clients.py`).
extern "C" const opxy::platform::overlay::Client* const
    sdk_overlay_clients[] __asm__("sdk_overlay_clients");
