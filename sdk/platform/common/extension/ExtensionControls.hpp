/// @file

#pragma once
#include <opxy/extension.hpp>
#ifdef OPXY_BAR_EDITING
#include "BarService.hpp"
#endif

namespace opxy { namespace platform {

// Routes queued controls at their existing dispatch site. A chord's modifier
// waits until its next key or release; ordinary taps and other combinations
// replay the original events, in order, through stock.
/// Routes queued controls at their existing dispatch site.
struct ControlRouter {
    /// Profile operations supplied to a portable service.
    struct Host {
        /// Dispatch modifier through the registration for permission-checked extension events.
        bool (*modifier)(u32);
        /// Dispatch chord through the registration for permission-checked extension events.
        bool (*chord)(u32, u32);
        /// Dispatch forward through the registration for permission-checked extension events.
        void (*forward)(const u32*);
        /// Dispatch claimed through the registration for permission-checked extension events.
        void (*claimed)(const u32*, u32, bool);
    };
    /// Fixed storage for deferred in permission-checked extension events.
    u32 deferred[4];
    /// Modifier + 1, so zero-initialized means none.
    u32 swallowed[56];
    bool pending, /**< Work submitted but not yet consumed. */
        used; /**< Occupied extent of the available storage. */

    /// @brief Handle route during permission-checked extension events.
    /// @param event Incoming event borrowed until return.
    /// @param enabled Whether this feature participates in the update.
    /// @param clean Enable the clean path for this call.
    /// @param normal Enable the normal path for this call.
    /// @param host Read-only host borrowed for this call.
    void route(const u32* event, bool enabled, bool clean, bool normal, const Host& host) {
        const auto forward = [&](const u32* e) {
#ifdef OPXY_BAR_EDITING
            bars::forward(e, enabled, host.forward);
#else
            host.forward(e);
#endif
        };
        const u32 key = event[0];
        const bool pressed = event[1] != 0;
        if (key >= 56) { forward(event); return; }
        if (swallowed[key]) {
            if (!pressed) {
                const u32 modifier = swallowed[key] - 1;
                swallowed[key] = 0;
                host.claimed(event, modifier, enabled);
            }
            return;  // key repeats never run an action twice
        }
        if (pending && key == deferred[0]) {
            if (pressed) return;
            pending = false;
            if (!used && enabled) {
                forward(deferred);
                forward(event);
            }
            used = false;
            return;
        }
        if (pending && pressed) {
            if (!enabled) used = true;
            if (enabled && clean && normal && host.chord(deferred[0], key)) {
                used = true;
                swallowed[key] = deferred[0] + 1;
                host.claimed(event, deferred[0], true);
                return;
            }
            if (!used) {
                pending = false;
                if (enabled) forward(deferred);
            }
        }
        if (!pending && pressed && enabled && clean && normal && host.modifier(key)) {
            for (u32 i = 0; i < 4; ++i) deferred[i] = event[i];
            pending = true;
            used = false;
            return;
        }
        forward(event);
    }
};
}}
