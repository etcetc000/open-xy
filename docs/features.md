# Choosing capabilities

Use `"sdk": "^2.0"` or `"sdk": ">=2.0 <3"` for a v2 machine. If the machine
requires the [synth `note` callback](machines/synth.md#lifecycle), use
`"sdk": "^2.1"` or `"sdk": ">=2.1 <3"` and opt in to `synthVelocity`. The manifest schema stays at 1.
A definition can use schema 2 independently. Legacy
machines can share an image with these machines during the transition.
Consult the [migration guide](migration/v1-to-v2.md) before switching.

Stable capabilities follow semantic versioning. A minor release can append
fields while retaining existing behavior. A deprecated feature remains usable
until the announced removal boundary. Experimental interfaces can change
without a major release. A new feature starts experimental unless it already
has a confirmed machine user. See the [feature registry](../tooling/machines/features.py).

## Machine roles

A machine's kind determines which services it can request. Declare each
resource on the machine that uses it, even in a shared build. Only an
[Aux controller](machines/track-control.md) can request cross-track control
in SDK 2.x. A player can change playback and save its own state. It cannot
write recorded notes. These rules apply to the public SDK. They do not
isolate native code in a sandbox.

## Experimental opt-in

Put `"experimental": ["romFloat"]` in `machine.json` if the machine uses
the ROM math resource. Keep the resource declaration too. The list
acknowledges the experimental contract. It does not allocate resources.
Use distinct names and include only features the code actually needs.

| Name | Use |
| --- | --- |
| `romFloat` | Device ROM floating-point math |
| `hidePages` | Hide selected stock pages |
| `step` | Timed step callback |
| `globalState` | Player storage shared across projects |
| `synthNoteKey` | Original [key at voice start](machines/synth.md#original-note-key) |
| `synthVelocity` | Per-note strike velocity for [synths](machines/synth.md#lifecycle) |
| `heldRootUpdates` | Players can resume [held keys after rests](machines/player.md#held-keys-after-rests) |
| `ampEnvelope` | Drum kit amplitude envelope resource |
| `instrumentScreen` | [Offer a registered Aux controller display on an instrument](machines/track-control.md#instrument-screen) |
| `instrumentInput` | [Receive paired panel gestures](machines/track-control.md#resident-controller-services) |
| `instrumentMapping` | [Resolve the selected M1 controls](machines/track-control.md#resident-controller-services) |
| `guardedEdits` | [Confirm or restore stored edits](machines/track-control.md#resident-controller-services) |
| `performanceSources` | [Request Aux 4 gestures, MIDI CC and pitch pad contacts](machines/track-control.md#resident-controller-services) |
| `presetStorage` | [Read and update controller-owned preset pairs](machines/track-control.md#resident-controller-services) |
| `settled` | Voice idle detection callback |
| `usbHost` | USB host driver in `extension.json` only |

Player lifecycle, per-project state, pattern loops and encoder turns are
stable. For kit control edits use `modelEdit`. A feature that has no SDK
declaration yet can be tested as a [local platform extension](extensions.md#local-platform-extensions).
