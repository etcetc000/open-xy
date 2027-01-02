# Display callbacks

Declare the display budget under `resources.display` in `definition.json`.
For a schema 2 starter the SDK generates `Frame` and the parameter table in
`<opxy_generated/mymachine/parameters.hpp>`. Replace `mymachine` with your
machine ID. The definition applies to firmware, preview and host tests.

## Declaration

```json
"display": {"stateBytes": 60, "stateAlignment": 4,
            "paths": 2, "points": 64, "nodes": 28, "texts": 0, "palette": 16}
```

Include `<opxy/ui/ParameterHeader.hpp>` and the generated header in `display.h`.
A two-page synth with two animated nodes before the header can start with
the following callbacks. Match the state and reserve header nodes and texts
as in [the starter](../sdk/templates/synth-eight/display.h.in).

```cpp
struct DisplayState { opxy::draw::PageHeader header; };

void display_reset(DisplayState& state) { state.header.reset(); }

void display(DisplayState& state, const opxy::SynthScreenInput& input, Frame& frame)
{
    opxy::ui::ParameterHeader<params::kTable> header(state.header);
    header.draw(input, frame, 2);
    // Set every remaining node and path on the first frame.
}
```

### Extra text slots for note players

A note player targeting SDK 2.1 can set `"largeTexts": 1` in
`resources.display` to raise the limit on `texts` from 32 to 256. Declare
only the slots the page draws. Each additional text takes 36 bytes in the
frame, plus the retained drawing and artwork. This works with ordinary and
affine frames. Other screens keep their existing budgets.

## Display activation

The native renderer calls `display_reset` when an owned synth page becomes
selected and when its selected track changes. The next display callback
starts with reset state; use this for an entrance or to establish fresh
note-activity baselines. Continuing to show the same page and track does not
reset it. Browser hosts call `PreviewDisplay.reset()` when reactivating a
preview. Audio state, note routing and the drawing input ABI are unchanged.

## Input

All screen views borrow one GUI snapshot. Keep persistent animation state in
`DisplayState`. Never retain the input, its spans or the frame address.
The [screen views](../sdk/include/opxy/ui/MachineScreen.hpp) share
`track()`, `elapsed()`, `reducedMotion()`, `shown(i)`, `position(i)`,
`normalized(id)`, `line()`, `isShiftHeld()` and `choice(i)`.
The physical encoder, the visible position and the saved slot can differ.

| Kind | Input | What to check |
| --- | --- | --- |
| Synth or track control | `SynthScreenInput` | Track, held notes and current row |
| Drum | `KitScreenInput` | Selected key and last played pad are independent |
| Sample | `SampleScreenInput` | Availability of the assigned sample |
| Effect | `EffectScreenInput` | Send and selected parameter page |
| Custom player page | `PlayerScreenInput` | The player callback also has its own control snapshot |

### Note activity

Use `noteStarted()` for one animation trigger on a changed serial.
The first frame after reset or track change establishes a baseline.
Several hits between frames can coalesce. A known zero from `heldNotes()`
means no held notes. An absent count gives no information about release.
Respect `reducedMotion()` when updating animation.

### Amp envelope

Check `ampEnvelope()` before reading a field. Avoid animating from an unknown
envelope. Check the [firmware notes](abi-1.2.1.md#screens) for capture details.

### Effect pages

Use `shown(i)` for a physical position, then read the selected slot.
See [send effects](machines/effect.md) for the dry and wet paths.

### Shift and a drum kit's machine

`selectedKey()` counts from 0 to 23. `model()`, `pan()`, `level()` and
`pad(i)` follow selection. For a new hit read `triggerKey()` (53 to 76,
zero if unavailable), `triggerModel()` and `triggerControls()` together.
They describe the latest played pad on this track, independent of selection.

### A synth's Shift row

Use the [synth row](machines/synth.md#a-synths-shift-row) for shifted
values. Pass that row after the first header node to draw its captions.

## Frame

The frame persists between calls; the first call after reset must set every
element. Both renderers apply only what changed.

| Part | Contents |
| --- | --- |
| `paths[i]` | A nonzero geometry `key` and `points` points relative to the node's origin. Change the key whenever the points change; renderers cache the keys they applied. |
| `nodes[i]` | The element's whole transform, `x`, `y` (origin), `scale` (uniform) and `cos`, `sin` (a clockwise turn), plus `shade`, a palette entry, and `paint`: keep, stroke, or fill and stroke. |
| `texts[i]` | `x`, `y`, `scale` like a node's, without turning, and up to 23 characters. |
| `header[i]` | Text for control position `i` in place of the stock value, at its position and size: keep it to about five characters. An empty string keeps the stock value. |

Standalone native hosts without the synth template can opt into the same header
contract by authoring text leaves named `<prefix>_header_value_0` through
`<prefix>_header_value_3`, and optional labels `<prefix>_header_title_0` through
`<prefix>_header_title_3`. These leaves keep their authored position, font and
paint; they do not consume or alias animated text slots. The shared platform
header adapter binds them and applies `Frame.header`. A standalone host restores
the shown parameter's declared label and normalized 0..100 value each frame;
nonempty `Frame.header[i]` overrides that value. Supply mapped units and enum
captions in the display callback. Missing leaves are supported and add no visual
header. Synths retain their stock template and stock mapped-value formatting.

| Field | Bounds |
| --- | --- |
| Path coordinates | ±`path_extent` (64) pixels, Q10 |
| Node and text x / y | `node_left`..`node_right` / `node_top`..`node_bottom` (-64..640 / -64..320) pixels, Q10 |
| Scale | Positive, at most 2, Q10 |
| Turn | A unit vector, Q10; `{unit, 0}` is upright |
| Palette selector | Below `palette` |
| Text | Terminated within its buffer |

An element authored in place, with no transform, is drawn where the artwork
puts it at `(0, 0)`, unit scale and no turn. `place` sets a node's transform
and paint upright, `turn` rotates it, `shade` repaints it without moving it,
and `hide` moves it to (`hidden_x`, `hidden_y`), the bottom-right corner
(640, 320), keeping a positive unit scale. That is 160 pixels right of and 100
below the 480 × 220 screen, so a hidden element stays out of view unless it
reaches more than 160 pixels left and more than 100 pixels up from its origin.
`rotation(tenths)` turns by tenths of a degree and
`sweep(value, half)` maps a control onto `half` tenths of a degree either side
of upright (at most 1800). `text` and `header` copy bounded strings. `valid`
checks the complete frame before painting; an invalid frame is not applied.


## Two-page header

Keep `opxy::draw::PageHeader` in display state. Construct a fresh
`opxy::ui::ParameterHeader<params::kTable>` each frame as shown above.
Its final node argument selects where the eight header nodes start.
Set a temporary value with `header.setCaption(id, text)` before `draw`.
Use the generated labels, units and choice names for ordinary values.
See [the two-page example](../sdk/templates/synth-eight/display.cpp.in).

### Sample overview

A sample engine's [own screen](machines/sample-engine.md#own-screen) can draw its sample.
Use `input.sampleOverview()` to read the selected track's
[waveform and markers](../sdk/include/opxy/sampling/SampleOverview.hpp).
The reference is valid only during this display callback.

| Field | Contract |
| --- | --- |
| `generation` | Changes whenever a different overview is published, including when the same file is replaced or reloaded; never 0 once loaded. Redraw a waveform when it moves |
| `assigned` | 0 while the track holds no sample: say how to load one |
| `loaded` | 0 until the overview is ready, while the sample loads and the file worker reads it. The fields below it are then 0, never the last sample's |
| `frames`, `rate`, `channels` | The whole sample's length, rate and channels |
| `begin`, `end`, `reverse` | The outer markers, in frames, as the engine plays them, and 1 if it plays backwards. These follow edits in any frame |
| `low`, `high` | 96 bins of equal length across the whole sample: the smallest and largest 16-bit value of any channel in each |
| `gain` | the sample's gain, the one Shift + encoder 4 edits on the stock sampler's page (or a [`stockShift`](machines/sample-engine.md#own-screen) `gain` encoder), in stock's whole steps: -30 at the bottom of its travel, +20 at the top, 0 as a sample is assigned. It follows edits in any frame. The level the engine receives (`SampleBlock.region.level`) follows it along stock's own curve. `gain_unavailable` while the track holds no sample |

The file worker reads the sample in the background; the screen only copies the
result, so a long sample never stalls a frame, and the overview follows the sample
through replacement, eviction and reload. Audio callbacks never call it.
In the browser preview it stays empty unless the host writes one through the
`opxy_display_sample` export.

## Artwork

Elements bind by index and the machine's symbol prefix:

| Frame part | Artwork |
| --- | --- |
| Node `i` | `<prefix>_node_<i>`: a `path` or `circle`. Path nodes are a `path` of exactly `M`, `points - 1` `L` and `Z`, every point distinct: the OP-XY's SVG parser merges repeated points, leaving fewer than the frame binds, and the device then no longer reshapes the outline. |
| Text slot `i` | `<prefix>_text_<i>`: a `text` with explicit font, positioned by its transform, with no `x` or `y` |
| Palette entry `i` | `<prefix>_palette_<i>`: a `path` or `circle` with explicit `#RRGGBB` fill and stroke and a stroke width; it lends them to the nodes that select it. Park entries off screen. |

Mutable paths may have an explicit `#RRGGBB` fill when their authored geometry encloses area.
Use a nonzero initial fill for shapes that must stay opaque: both renderers
preserve `fill="none"` as disabled when applying palette changes.

Every frame sets a bound element's whole transform, so its authored transform
is `matrix(1 0 0 1 x y)` or none: the pose before the first frame, which the
frame then replaces.

Use unique IDs, explicit paint on each leaf and the expected path topology.
Authored numbers allow at most four fractional digits; exponent notation and
unsupported elements/references are rejected. Do not rely on browser-only SVG
features or group style inheritance. The native packager combines the machine
fragment with the SDK-owned
[OP-XY screen template](../sdk/platform/opxy-1.2.1/display/screen.svg). It supplies a black
480 × 220 canvas and the stock synth header: a stepped grey bar 20 pixels tall
with four titles (10 px) above four values (20 px), light text on the dark half
and dark text on the light half, at the stock positions. Machine artwork usually
starts below y = 20. No stock artwork is copied. Machine graphics below that header
are controlled by `display.cpp`; the platform adapter updates parameter labels
and values. The machine's artwork is drawn after the template, so artwork that
covers the top 20 pixels hides the stock header: a machine can draw its own
header there with nodes and text slots. The browser previews draw the stock
header under the artwork in the same way.

The template's `titles` and `values` groups each contain four group children,
each with one explicitly styled text leaf. This is the stock four-knob helper's
binding contract. Keep it in the platform layer, shared by machines; a different
device can supply its own platform template and backend. The browser authenticates
the embedded template, while native packaging records it in source provenance.
Template validation checks structure, not actual device text rendering.

See [2op display.cpp](https://github.com/etcetc000/open-xy-core-machines/blob/main/machines/fm2op/display.cpp) (outlines and pulses) and
[Macro display.cpp](https://github.com/etcetc000/open-xy-core-machines/blob/main/machines/macroosc/display.cpp) (segment characters,
glow, dials and header text) for implementations.
How screens reach stock is described in the [firmware ABI](abi-1.2.1.md#screens).

### Drawing on the device

The OP-XY draws some artwork differently from the browser preview. Each of
these was found on hardware:

- **Outlines enclose area.** A line traced out and back over itself, or an
  outline that turns straight back at a point, has none there, and the OP-XY
  draws streaks from its ends. Draw a line as a thin closed ribbon: one edge
  out, the other back a fraction of a pixel away, every point distinct.
  `sdk.py test` warns about outlines that break this in its preview frames.
- **Avoid turns close to straight back.** A nearly reversing turn can draw too: on
  the device, one thin tooth sent a long line up the screen. We treat under about
  2.5° from straight back as a fault, an inferred limit: 2.57° has drawn fine. Thin,
  tall shapes are the usual cause, so give a sharp tip a small flat end.
- **Points stay 1/8 px apart.** Neighbouring points closer than 1/8 px merge,
  as repeated points do, and the outline then stops reshaping. This holds for
  a ribbon's two edges too.
- **Start an outline where both edges are long.** A closing edge, from the
  last point back to the first, shorter than 1/4 px draws as a long sliver
  along the next edge.
- **Fills come from the artwork.** Only an element authored with a fill is
  ever filled. Fill-and-stroke paint recolours that fill but never adds or
  removes one, so author solid parts with a fill. A mutable outline authored
  `fill="none"` always draws hollow; one authored with a fill stays filled
  (see above).
- **One subpath, at most 64 points.** Keep every authored `path`, bound or
  not, to one subpath of at most 64 points: artwork with dozens of subpaths
  and hundreds of points in a path stopped the device at launch. Split a large
  part into several elements.
- **Parts that meet share an outline or a pivot.** Separately transformed
  parts that touch in the preview can land apart on the device. Draw them as
  one outline, or as nodes with the same origin and transform.

## Grayscale artwork

A synth or an effect that draws its own
[page](machines/effect.md#effect-pages), can offer its own grayscale design:

```json
"sdk": "^2.0",
"graphics": {"grayscale": "panel.grayscale.svg.fragment"}
```

This is an optional machine.json entry. The path names a separate SVG fragment
inside the machine, at most 128 KiB (as `panel.svg.fragment` is); redirects and paths outside the machine are
rejected. Start with a copy of `panel.svg.fragment`, then choose grayscale fills,
strokes, text colors and off-screen palette donors. Retain every bound node,
text and palette ID and its element type. Retain bound origins, ancestor
transforms, fill versus none, and mutable-outline topology and distinct points.
Static geometry, stroke widths, labels and brightness can be designed for
grayscale. Both versions use the same display.cpp, resource budget and sound.
For palette choices and visual review, consider the optional
[color design guidance](ux.md#color-design-guidance): prioritize meaningful
hue-based distinctions over matching source brightness, with consistent roles
across static artwork and animation palettes.

`sdk.py test --machine <folder>` and preview builds validate both SVGs. All paint
in the alternate, including decorative elements and animation palettes, must be
grayscale. Invalid variants fail with an error; they are never silently converted.
The workbench's Graphics selector previews both versions using the current
controls and animation state. Check notes, releases, control extremes, page
changes and reduced motion in both modes. Review meaningful hue-based
distinctions, the closest gray tones and their backgrounds across the full
animation palette. Validation alone cannot judge clarity.

On the installer's **Extensions** page, **Grayscale machine graphics** keeps
an already-grayscale original byte for byte; otherwise it uses the validated
developer variant unchanged, or automatic conversion when no variant is declared.
The checkbox reflects whether any selected custom screen is configured for
grayscale. **Configure** can set individual screens to grayscale or original;
checking or unchecking the option applies that choice to all selected custom screens.
The automatic fallback builds one palette from every fill and stroke, including
off-screen animation donors. It groups strongly chromatic colors into hue
families and assigns separate gray ranges to those families, prioritizing hue
distinctions over matching original brightness. Brightness remains a secondary
cue within each range. Allocation adapts to the number of unique chromatic
colors, hue families and shades: smaller palettes distinguish closer hues;
single-color families consume no shade band, and multi-shade families share
at most a quarter of the usable range. The rest separates hue families across
gray levels 96–248, retaining visibility on black backgrounds. Repeated colors
and aliases do not consume extra tones. Exact neutral grays remain unchanged;
weak tints and palettes with only one hue family retain luminance-based
conversion. This keeps subdued backgrounds and grids from becoming bright
accents. The mapping is
independent of SVG order and repeated paint usage, and stays fixed throughout
animation. It is a palette heuristic: many hues, opacity and overlapping shapes
can still limit visible separation. Supply a deliberate grayscale variant when
automatic conversion does not preserve the intended distinctions.
The selection happens while packaging, without a firmware drawing ABI change or
a new saved sound parameter. Preview artifacts authenticate the variant's hash
and source alongside the original; rebuilding is required after editing either.

A machine that declares a grayscale variant is never converted automatically:
set to grayscale it shows its variant, set to its original design it shows its
original, whether or not **Grayscale machine graphics** is on.

### A grayscale design with its own display headers

The SDK lets a grayscale design carry its own versions of the machine's
headers, for display code that holds colours or layout of its own (colour words
written to nodes at run time, animations blending between compiled colours,
generated tables of node colours or positions):

```json
"graphics": {"grayscale": {"artwork": "grayscale/panel.svg.fragment", "include": "grayscale/include"}}
```

The `include` folder mirrors the machine's folder: each file in it, at its path
below the folder, takes the place of the machine's header at that path in the
grayscale build. Only `.h`, `.hpp` and `.inc` files, each replacing a header the
machine has outside the folder, 1 to 64 of them, each at most 4 MiB. Sources,
`definition.json`, presets, resources and the sound path stay shared; keep the
headers' changes to display code. Any machine with its own drawn
page (`resources.display`) may declare grayscale artwork, in either form.

Neither needs a newer `sdk` in machine.json: the machine keeps the rules of the
SDK it targets.

A browser kit compiles each such machine's units twice, from a copy of its
folder as it is (which must give the native build's objects back) and with the
design's headers in place, and carries the units that differ as the design's
own (`kit.graphicsObjects`). The builder links them for the machine whenever it
is set to grayscale, always with the design's artwork (never the original, even
an already-grayscale one), and links the machine's own units otherwise. The
design's bindings keep their IDs, types and mutable-outline form; as its display
code is its own, their origins, ancestor transforms and fill behaviour may
change. The build's size follows the chosen look. `sdk.py
build` and the browser preview build the original design.

## Extended drawing

A synth's or effect's screen, and a drum kit's screen or a
[note player's own page](machines/player.md#a-players-own-drawn-page), can declare
more paths and points than the table in [Declaration](#declaration) allows, and
the optional keys below. Any of them, declared even as 0, makes the display
*extended*: it uses
`draw::ExtendedFrame` (or one of its aliases) instead of `draw::Frame`, and is
drawn by a separate renderer. A display that uses none of them keeps
`draw::Frame`, its renderer and its generated code exactly as before. SDK 2.x kit and player screens can also use glyphs.
Only instrument synths and effects can request audio and level keys in SDK 2.x.
A kit's extended screen gets the same input as its plain one: its selected key,
Shift choices and played-pad snapshot.

| Key | Meaning |
| --- | --- |
| `paths`, `points` | Up to 32 paths and 256 points per path, 256 coordinate pairs in all |
| `affine: 1` | Full affine node transforms (`draw::AffineNode`, `draw::affine`); `palette` may be 0; path coordinates reach ±8192 pixels |
| `fullCanvas: 1` | The machine owns the whole 480×220 screen: the SDK header is left out. Control values still arrive in the input. A drum kit's header comes back over its drawing only while Shift is held, showing what Shift chooses ([below](#a-whole-screen-drum-kit)) |
| `rgba: 1` | Per-node 32-bit colors (`draw::RgbaFrame`, `draw::rgba`); needs `affine` and `palette: 0` |
| `cubic: 1` | Every path is one cubic Bézier: four points, start, two controls, end; authored as `M … C …` without `Z` |
| `openPaths`, `segmentPaths` | Bit masks: open polylines (`M`, then `L`s, no `Z`), or separate segments between adjacent points. They never share a path or go with `cubic` |
| `quadratic: 1`, `commands` | Paths whose line and quadratic commands change each frame (`draw::AffineQuadraticFrame`): `points: 0`, 2..128 `commands`, `affine`; authored as `M` and `commands - 1` `Q` commands |
| `countedPaths: 1` | Paths with an active point count of 2..`points` (`draw::AffineCountedFrame`); needs `affine`; `paths * (8 + 8 * points)` at most 2816 bytes |
| `glyphs`, `glyphDefinitions`, `glyphStart` | Outlines chosen per frame from the machine's own artwork ([glyph atlas](machines/glyph-atlas.md)) |
| `encoderActivity: 1` | Which encoders were touched this frame ([below](#encoder-activity)) |
| `audioTransport: 1`, `audioWords`, `audioMode`, `audioReset`, `audioAccumulators` | The machine's own audio on its screen ([below](#audio-snapshots)) |
| `outputLevels: 1` | Stock's output and input levels on the screen ([below](#output-levels)) |

[draw.hpp](../sdk/include/opxy/ui/Drawing.hpp) defines the frames and checks every
combination at compile time; `python sdk.py test` checks the declaration.
The renderer keeps each path's authored allocation and changes only its
coordinates and active length, without allocating or parsing SVG while it
animates. Browser and device rasterization can differ at the edges.

### A whole-screen drum kit

A drum kit that declares `fullCanvas` draws the whole screen, but its Shift
page still needs the header: while Shift is held, the SDK header is drawn over
the kit's drawing, its bar and the four cells naming what Shift chooses, as on
any kit's Shift page. When Shift is let go the header goes again. The kit's
drawing goes on underneath and gets `shift` 1 while it is shown; the frame's
`header` captions are not shown. While it shows, the header covers the top 20
pixels. The browser preview shows the kit without Shift.


### Encoder activity

Declare `encoderActivity: 1` and check `input.encoders.active(i)` for the
physical knob numbered 0 through 3. A false `input.encoders.available`
means the host lacks this information. Preset loads do not count as gestures.

### The last control touched

A synth's screen (not an effect's, a kit's or a player's) can include
[`opxy/ui/ControlInteraction.hpp`](../sdk/include/opxy/ui/ControlInteraction.hpp)
and call `control_interaction::latest(track)` for the last control pressed or
turned on that track: its physical encoder, parameter and value. Only a build
whose machines include the header, or a loader base, captures it. Encoder activity says which
encoders moved this frame, for motion; this says which parameter was last
edited and its value, and stays until the next edit.

### Audio snapshots

A synth or effect declaring `audioTransport: 1` and `audioWords: 1..256` takes a
final `const opxy::AudioContext&` argument in `render` (a synth) or `process` (an
effect) and publishes words with
`publish_word`, `publish_packed16` or `add_packed16` from
[`opxy/ui/AudioSnapshot.hpp`](../sdk/include/opxy/ui/AudioSnapshot.hpp). The SDK carries
them between the audio and screen processors, outside `render`, and its display
reads `input.audio.words`. An empty span means no fresh snapshot.
Declare `audioWords` and `audioMode` together with `audioTransport`.

`audioMode` 0 keeps the words, 1 sums one packed accumulator, and 2 sums
`audioAccumulators` words (1 if absent) followed by kept ones.
Use `input.audio.requestReset()` with `audioReset: 1` in modes 0 and 2.
The producer handles the request at its next callback. Check the return
value before showing a reset as pending.


A synth's words are its track's: each track it plays on has its own, and its
screen reads the selected track's. A track's voices share its words: a later
voice's `publish_word` replaces an earlier one's, and a snapshot can fall between
two voices of a block, so combine voices with `add_packed16` into an accumulator
word (`audioMode` 1, or the first `audioAccumulators` words in mode 2). Only
those words restart from zero for each snapshot, and only when one is taken: while
no screen reads them they keep summing, so the first snapshot after the screen
opens can carry everything since the last one, up to saturation. `add_packed16`
on any other word keeps summing until it saturates. A track's words are not cleared when its
engine changes or a project loads: until the synth plays there again, its screen
shows the words the track last held.

A synth's [track stage](machines/synth.md#track-stage) declaring `audio: 1` in
`trackStage` takes the same context as a final argument of
`track_process`, on the same track's words, after that block's voices: it can
publish what the whole track plays, or apply a reset request while the track's
voices are silent and the stage still runs. Voices and stage update the words
separately, so a snapshot can fall between them: a stage's `publish_word`
overwrites a voice's word from that block, and the screen may see the voice's value
first (on an accumulator word it also drops what was summed since the last
snapshot); its `add_packed16` adds to theirs. Whichever of voices or stage calls `command_applied` first takes a
reset request: the other's `pending_command()` then reads 0, so let only one of them
handle resets. As for a voice's `render`, the words count as being updated for the
whole of `track_process`, and a snapshot that meets an update waits for a later
one: a long stage makes snapshots rarer. A sleeping stage publishes nothing. The
browser preview does not run stages, so a stage's words reach the screen on the
device only.

An effect's words are its send's: the effect on each send has its own, cleared
when stock places or resets it there, and its page reads the send it shows.
`AudioContext::track` is the stock track the words belong to (14 or 15 for a
send), and 8 when there is none: an effect called outside a send publishes
nothing.

`AudioContext::prepared_amplitude64` points at the 64 samples of envelope and
LFO amplitude stock prepared for the voice being rendered, before velocity and
output gain; it is null outside an ordinary synth render on the device, in
browser previews, in `track_process`, and always for an effect. Read it only during that `render` call and never keep the pointer.

A browser preview gives an effect's page its own audio snapshots, with output
levels unavailable ([previews](preview.md#send-effects)). A host test calls
`render` with a context from `opxy::HostTelemetryBank` in
[`opxy/testing/HostTelemetryBank.hpp`](../sdk/include/opxy/testing/HostTelemetryBank.hpp), whose
tracks are 0..7; it tests an effect's `process` with an `opxy::AudioContext` it
builds over its own words, with track 14 or 15.

The browser builder links these machines like any other; the transport links
only when a selected machine declares `audioTransport`.


### Project tempo

For a machine that uses project tempo, declare `"sdk": "^2.1"` in `machine.json`.
Read `input.bpmX10()` in a machine screen callback, or `opxy::draw::projectTempoX10()`
in a legacy display. The project tempo is in tenths of BPM (1375 means 137.5 BPM).
Zero means unavailable. It gives a rate, not the playhead position or clock phase.
A browser host can pass `{bpmX10: 1375}` after the levels argument of `PreviewDisplay.tick`.
Without a tempo the preview supplies zero. Only files importing the new reading
need loader interface 1.9 or later for this feature.

### Send meters

Declare `"sdk": "^2.1"` in `machine.json` to use the meter helpers.
On an effect page, `input.sendLevels()` returns the selected send's `input`
and effect return (`output`), both signed Q31. Check `available` before
drawing. Silence has two zeroes with `available` true. A legacy display
can use `opxy::draw::sendLevels(input.track)`. Files using this reading
need loader interface 1.10 or later. Browser tests can supply
`{send: {in: 0, out: 0}}` in the last readings argument on track 14 or 15.
Without a sample, the browser reports the meters unavailable.

### Output levels

Declare `outputLevels: 1`. Check `input.levels.available` before reading
`input.levels.left`, `input.levels.right` and `input.levels.input`. These
are signed Q31 meter readings taken independently. The synth preview reports
the peak since the previous frame and zero for input. Calibrate the curve
against hardware. An effect preview has no meter data.
