# Resident performance services

This proposal targets SDK 2.1, the OP-XY 1.2.1 profile, full memory and a loader base. An extension requests only the services it uses. No AUX controller, player assignment or separate service entry is required. The firmware owns the hardware adapters. Extensions own musical decisions, panel artwork and their saved formats.

## Add a client

In an existing [extension](extensions.md), set `"sdk": "^2.1"` and include the desired names in `experimental`. Supply `extension.cpp`, the ordinary `hooks` table and the named callbacks in `opxy::extensions::<id>`. The signatures live in [Performance.hpp](../sdk/include/opxy/extension/Performance.hpp). The generator links the handlers, so names and types must match. For example, an observer with `"experimental": ["observeOutput"]` can count played gates without reserving the player slot.

```cpp
#include <opxy/extension/Extension.hpp>
#include <opxy/extension/Performance.hpp>
namespace opxy::extensions::gate_counter {
unsigned attacks;
void observe(const performance::Frame& frame, const performance::Gate* gate) {
    if (frame.stop) attacks = 0;
    else if (gate && gate->kind == performance::Kind::Attack) ++attacks;
}
extern constexpr Hooks hooks{};
}
```

| Request | Entry point | Responsibility |
| --- | --- | --- |
| `finalNotes` | `route` | One post-player transform. Own generated gates and release groups. |
| `observeOutput` | `observe` | One read-only observer after routing. Exclude audition. |
| `physicalMic` | `microphone` | One provider for borrowed input, mailboxes and held keys. |
| `patternCopies` | `editor` | One pattern editor. Incompatible with a second editor using `edit_notes`. |
| `performancePanel` | `panel` | Shared panel dispatch with one foreground owner. |
| `performanceRecord` | `projectRecord` | Up to four named project sections. |
| `barEditing` | `hooks.queued_control` | Dedicated BAR handler with no other claims, actions or performance services. |

Build with `--memory full --loader-base`. These callbacks are resident. Only the BAR client may also be packaged for a base that already includes its service and matching owner. A new platform hook requires a base rebuild. The loadable extension record stays unchanged.

## Call order and lifetime

- The GUI reads the current project generation, linked pattern slots, mute mask, tempo and clocks. Position is in 96 PPQN. Scheduler deltas are in 1/1920 units. A null gate is a clock or stop notification. Test `stop` first. The update callback can run while playback is stopped.
- For a gate, returning true from the router replaces the attack and its paired release. Clear always continues to stock. Call `send` only from the router. Generated notes bypass routing and reach the observer once. A successful send means submitted to the original sender, with no voice acknowledgement. An ambiguous source stays `Unknown`. Keep expression and manual flags when moving notes.
- Source tracks and destinations are zero-based. Release a generated pitch before reusing the same destination and key. Muting or retiring an owner drains outstanding gates. Nonzero release groups associate active and pending voices with a source. Fade only the intended group on the relevant destination. The aftertouch and phrase policy live in the client. The old idle renderer and a router cannot claim the same render site.
- The microphone block is 64 interleaved stereo frames in Q31. It is read before the monitor mix. Null indicates unavailable input. Process the block without allocating, locking, editing or calling GUI functions. Copy only bounded messages between processors. Use `hold(track, key, velocity)` during the GUI update. Velocity zero releases through the original path even after a player change. Up to 32 simultaneous keys may be held.
- The editor pins eligible source tracks, then commits a mask of up to eight ordered lanes, at most 120 notes each, into fresh patterns. Check the returned mask and error string. A null error indicates success. A changed source, invalid note, shared target or parked BAR data can prevent a write. Undo checks the written copy again. Use preview for audition. Keep printed-pattern protection in the client's own record.
- Return `Pass` for unclaimed presses. `Consume` takes the pair, `Focus` requests turns and frames, and `Done` relinquishes focus. Use `Dismiss` to close the panel and forward the press. Cancellation absorbs any outstanding release. Return `FocusControls` only for pages that own all four module keys and all four encoders. Those events can wait behind a draw. The queue holds 24 events and cancels focus on overflow. Other keys keep their usual routing.
- An active-track tap reports the original page. Tempo starts a provisional capture on press. Only a hold takes focus. A short press goes back to the normal controls. Use the cancellation event to unpin the take. Stop ends audition even when a panel remains visible.
- Draw only in `Draw`. The compositor owns the 480 × 220 surface. Up to 16,384 horizontal spans coalesce into 3,072 rectangles per frame. The optional tile holds up to 9,216 pixels. Pack two intensity indices per byte, low nibble first, top to bottom in each column, right to left across columns. A tile is copied during the call, drawn above the spans and below the labels. Choose a neutral or red palette at presentation time. No client sees a framebuffer pointer.
- The [BAR service](../sdk/platform/opxy-1.2.1/bar/README.md) shares the frame boundary and protects the selected edit page without moving playback.
- Callback arguments are borrowed. Provider tables must have static lifetime. Project data uses one `performance.<id>` section per owner with underscores mapped to hyphens. Encode a version in at most 256 bytes. Restore with a null buffer resets state. Matching companions retain well-formed absent-owner sections within the four-slot budget when record support is present. Reject oversized writes. Clients handle migrations from older private formats.

## Shared panel artwork in the native builder

An extension that requests `performancePanel` can place `performance.svg` next to
`extension.json`. The native builder emits one `content/display/performance.svg`
for the selected contributors. No contributor needs to include another extension.

Use a 480 × 220 viewBox. Provide eight palette elements (`panel_palette_0` to
`panel_palette_7`) and 48 labels (`panel_text_0` to `panel_text_47`). A contributor
can also supply the complete set of 89 shapes (`panel_node_0` to `panel_node_88`).
Use identical definitions for shared elements. The builder emits the palette,
then the shapes in authored order, then the labels. This keeps opaque backgrounds
behind the text. Incompatible banks or colliding output paths fail the build.

## Review and verification

Run `python3 -B sdk.py check`. The [fixtures](../tests/test_performance.py) exercise the selection matrix, ownership conflicts, routing and held-input paths, release gain, panel cancellation and actual companion writes across processes. Test real clients separately, including combinations with controllers. A service fixture does not establish a catalog entry, a private format migration or a hardware pass.
