# Master processor extensions

This platform extension is experimental. Check [the extension contract](../extensions.md) before relying on its hooks.

An extension may replace the master EQ with one stereo processor. Stock EQ
remains a choice in the shared stock `filter` selector, opened with
Shift+M2 on MIX page 2. Left-encoder navigation and left/white click confirmation
reuse the stock selector adapter. The chooser lists processors assigned to M2.

Declare `"master_processor": {"artwork": "artwork/my_processor.svg"}` in
`extension.json`. The optional `page` field defaults to `"m2"`. An optional
`state_id` keeps project identity stable across a rename. It defaults to
the extension ID and cannot be `eq`.

## Independent insert

Set `"page": "m3"` inside `master_processor` to run a single insert ahead
of the M2 processor or stock EQ. The insert runs once before both sides
of an M2 crossfade. Press M3 a second time to show the insert and again
to return to the stock controls. On an eight-control insert, clicking
any encoder switches the entire row without changing its audio settings.

The insert's persistent ID names its parameter object alongside the M2
fields in `open-xy.master-filter`. This ID cannot be `version`, `processor`,
`parameters` or `sweep`. Keep it stable when renaming the extension.

## Parameters and audio

Supply `definition.json` using the shared definition schema: `schema`, `id`,
`name`, `parameters`, `presets`, and `resources.display`. There are 1–8 parameters,
using the same IDs, normalized defaults, mapping, display formats and optional
alternate `control` positions as effects. There are four encoder positions;
on M2, clicking a position with alternates selects its next parameter, otherwise it
resets the shown parameter to its declared default. Enum turns select one choice
per detent. A project change resets alternate selection to its first positions.

Export `opxy::extensions::<id>::hooks` and `opxy::extensions::<id>::processor`, an
immutable `opxy::master::Processor` from `<opxy/extension/MasterProcessor.hpp>` (label: 1–15 bytes):

| Callback | Audio-role contract |
| --- | --- |
| `reset()` | Discard all retained audio; called at audio block boundaries on activation and after fade-out |
| `transport(const opxy::Transport&)` | Optional; read the audio clock's tempo and transport ([clock](../../sdk/include/opxy/time/Transport.hpp)), called before `prepare` in every block |
| `prepare(opxy::Parameters)` | Read `master::prepared_slots` (12) Q31 words before each block: the eight parameter slots, then the shift row's four choices; undeclared slots are zero |
| `process(left,right)` | Transform 64 stereo Q31 samples at 44.1 kHz in place |

For a tempo-synced processor, add `"transport": true` inside `master_processor`
in `extension.json`. Define `void transport(const opxy::Transport&)` beside
`processor` in the extension namespace. The four fields of `Processor` stay
`{label, reset, prepare, process}`. Newly built master processor files need
loader 1.12. Existing files retain their minimum version.

### Shift row

`definition.json` may declare `shift`: one to four enum controls, with the same
schema and checks as an effect's shift row (IDs unique among the parameters, each
with 2–256 labels). The product of their choice counts is at most 2^21. While
Shift is held on MIX page 2 with the processor selected, turning encoder *e*
below the row's length selects control *e*'s next or previous choice, one per
detent, clamped at the ends; the other encoders turn nothing. Encoder clicks keep
their parameter behavior. Without Shift, or for a processor without a row, the
encoders edit the parameters as above.

`prepare` reads control *i* in slot 8 + *i* as the stepped word an effect's DSP
sees in `parameters[8 + i]`: the middle of the choice's bucket,
`choice * (0x7fffffff / count) + (0x7fffffff / count) / 2`. Its declared default
selects its initial choice, read from the Q31 word as that bucket. Choices are
remembered with the processor's other controls, published with them, and
restored with the project.

Audio callbacks never allocate, block, perform I/O, draw or register anything.
Complete parameter sets, shift row included, cross the stock B3 transport and
become visible to audio only after a matching commit
([firmware contract](../abi-1.2.1.md#master-processor-capability)). The SDK owns the 20 ms stock/extension crossfade.
No sweep, neutral position, filter algorithm or control count is built into the
processor interface. The old sweep encoding is accepted only for `.oxy` migration.

An M2 switch fades the current processor to stock EQ over 20 ms, discards its state
with `reset()`, then starts the selected processor with a fresh `reset()` and a
20 ms fade from EQ. A project activation does the same even when it selects the
same processor. Controls on the outgoing processor stay frozen during fade-out;
the incoming one uses the latest complete snapshot. Ordinary parameter edits do
not reset audio. Inactive processors do not run or retain a tail. This policy
intentionally cuts tails after fade-out, preventing old project audio from
replaying on reselection; only one M2 processor runs at a time.
Reset requests survive intervening parameter updates before the next block.
Both reset and processing must have bounded cost and use preallocated state.

## Display

Use `display.h`, `display.cpp`, `DisplayState`, `display_reset` and `display`
with the [display frame and input snapshot](../display.md). The normal display
binding validates sizes and frame layout; the same retained renderer binds and
applies paths, nodes, text and palettes for instruments and master processors.
The master host loads the authored standalone 480×222 SVG in unregistered mode
(screen ID zero), preserving stock EQ's screen slot. It never accesses audio state.

Unlike a synth, this standalone screen does not contain the stock header
template. To show control captions, author the optional header text leaves
described in the shared [display contract](../display.md#frame). The shared header
adapter supplies declared labels and normalized amounts for the currently shown
parameters, and applies `Frame.header` overrides for real units or enums. Artwork
without these leaves remains full-screen, with no header inserted. The existing
`draw::page_header` helper and normal text slots are also available for custom
two-row headers; no master-specific drawing interface is needed.

All normal display limits apply: at most four closed mutable outlines, 64 points
per outline, 512 nodes, 32 texts and 16 palette entries. Mutable points are local
coordinates within ±64 pixels; position and scale their nodes normally. Do not
pass collapsed filled shapes to stock; hide them while their area is zero.
Artwork uses the same numeric, paint, binding and reference safety checks as
instrument artwork, including at most four fractional digits and no exponents. Element names must
be unprefixed (`<svg>`, `<path>`); use the default SVG namespace, never
`<ns0:svg>` or `<svg:path>`, which stock does not recognize.

Display state resets on project activation; the next frame carries every slot
and the parameter index shown at each encoder position.

The panel receives the current Shift choices even when Shift is released.
While Shift is down the header shows each control's title and selected
choice (up to seven characters). A custom header can override these
captions. The eight regular parameters stay available.

`opxy::draw::projectTempoX10()` gives the panel the project's tempo in tenths
of BPM (0 when unknown). It is GUI-only: audio reads the tempo through
`transport`.

## Projects and packaging

The SDK saves processor identity and parameters in
[`open-xy.master-filter`](../projects.md#open-xymaster-filter), retaining the shared
streaming companion reader and machine remapping. State becomes active only at
project publication. Missing/unusable state selects stock EQ and declared
parameter defaults, preserving stock EQ's own values. Identity is resolved by
`state_id`, never a saved menu index, so changing collection order does not change
the selected processor. State IDs and artwork filenames must be unique within
a collection. A build with the startup loader also [keeps the choice](../loadable.md#extensions) of a processor
whose file is not running, and saves it again. Controls are remembered separately while switching processors in
the current project; the active M2 controls and the independent M3 insert controls are saved. The M3 processor must be linked into the base.

The saved section name `open-xy.master-filter`, versions 1 and 2, and existing
state IDs (including `dj`) are unchanged. For source compatibility, legacy
`master_filter` manifests, `Filter` and `<opxy/extension/MasterProcessor.hpp>` still compile;
new extensions use the processor names above. Platform service and hook names
retain their existing firmware identifiers.

Native builds install the authored SVG; an extension's `.xymod` file carries it. Kits include its source hash and install
it only when its owner is selected. Without an owner, capability hooks remain
stock, service objects and artwork are omitted, and the shared companion support
remains available. Addresses and native adapters belong to the SDK; audio,
geometry, artwork generators and sound tests belong to the extension.
