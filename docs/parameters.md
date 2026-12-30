# Parameter definitions

A machine's `definition.json` describes its controls. Version 1 keeps its existing
device and preview formats. Version 2 generates one descriptor table for both.
The schema number belongs to the definition. Select the callback contract separately in `machine.json`. See the [migration guide](migration/v1-to-v2.md).

Use the [editor schema](../sdk/schema/definition.v2.json) for structural checks.
`python sdk.py test --machine ../myvoice` also checks the machine kind, layout,
cross-field rules, saved order and mapping range. A diagnostic such as
`/parameters/2/mapping/maximum` points to the third control. Indices start at zero.

## Captions

```json
{
  "id": "tune",
  "label": "Tune",
  "default": 0.5,
  "mapping": {"kind": "linear", "minimum": -12, "maximum": 12},
  "unit": "semitones",
  "caption": "valueWithUnit",
  "precision": 1,
  "sign": "always"
}
```

The midpoint reads `+0.0 st`. Default values and preset values are normalized
positions from 0 to 1. `precision` defaults to 0 and allows 0 through 4 decimal
places. `sign` defaults to `auto` for a minus on negative numbers. `always`
also prints a plus on zero and positive numbers.

| Style | Valid mapping and unit | Output |
| --- | --- | --- |
| `stock00to99` | Numeric, any unit | Default. Truncate the upper 23 position bits into 100 equal buckets. Print two digits, including `00` and `99`. |
| `value` | Numeric, any unit | Scaled mapped number, sign and precision, without suffix |
| `valueWithUnit` | Numeric, any unit | Same number with the suffix below |
| `enumLabel` | Enum, `none` | Default for enums. Use the saved choice's label. |
| `division` | Linear 0 to 1, `none` | Eight equal buckets from `1/32` through `1/2`, including dotted divisions |
| `custom` | Any mapping and unit | Leave text to the machine. The formatter returns false. |

Only the two numeric styles use sign, precision and unit scaling for display.
An absent slot is blank. Numeric mappings use physical values in the selected
unit. Percent is a fraction multiplied by 100. The suffix includes the space
where shown.

| Unit | Example | Unit | Example |
| --- | --- | --- | --- |
| `none` (default) | `3` | `hz` | `440 Hz` |
| `ms` | `100 ms` | `s` | `1.5 s` |
| `db` | `-6 dB` | `cents` | `+5c` |
| `semitones` | `+3 st` | `percent` | `80%` |
| `ratio` | `2.0:1` | `bpm` | `120 BPM` |

The C++ formatter lives in `<opxy/parameters/Caption.hpp>`. The browser
uses `parameterCaption` on the SDK's validated manifest, which includes the
scaled mapping samples. The Python reference and both clients share
[caption cases](../tests/fixtures/captions.json). These are full strings
before the destination's length limit.

## Storage and layout

Keep the main and Shift arrays in their original order. An optional `slot`
must match its array index. Shift controls occupy generated slots 8 through 15.
Use the corresponding full word array when accessing them. Slots determine
preset words, project data and locks. Changing the screen cannot move them.

Use `"mapping": {"kind": "enum", "labels": [{"id": "slow", "label": "Slow"}, {"id": "fast", "label": "Fast"}]}`
for choices. Keep each ID and its position. Labels may change. String choices
receive positional C++ names such as `Choice0` and a warning. Their text is
part of the migration check. The saved choice uses the upper 15 bits of the
position multiplied by the choice count and shifted right 15.

Optional `layout.pages` and `layout.shift` each list up to two rows of up
to four IDs. Use `null` to skip a position. For example,
`"layout": {"pages": [["a","b","c","d"],["drive",null,"mix"]]}`
places Drive and Mix under the first and third encoders. List each ID once.
Keep primary and Shift wiring fixed. An explicit alternate `control` must
agree with the named column. Numeric main controls on synths, effects,
players and kits may set `steps` to 2 through 255 encoder positions.
Enums derive their own counts. The stock table cannot step 256 choices.

Use optional `description` strings on the definition or individual controls.
`resources.trackControl.aux` accepts `"externalCv"` for the CV track.
Keep preset defaults in `machine.json`.

Kits can keep their own callbacks. To generate model metadata, declare
one `models` entry per model with `name` and `count` (1 through 8).
Omit `labels` to reuse the first `count` parameter labels. Otherwise,
supply one label per control. Include the generated header in the kit's
core header and remove the equivalent callbacks.

By default, supply `defaults` with one integer from 0 to 127 per control.
The generated `drum_defaults` cycles through models from model zero on
canonical key 53. To keep a custom key map, set `"drumDefaults":"custom"`
at the top level and keep the kit's `drum_defaults` callback. In this
mode, model `defaults` are optional and the callback sets all eight words.

## C++ access and drawing

Include `<opxy_generated/myvoice/parameters.hpp>` using the machine ID.
Within that namespace, `params::Id::Tune` names a saved slot,
`params::Values{words}.tune()` returns a normalized value, and
`params::kTable` stores the descriptors. Enum getters return a scoped enum.
Look in the header for the exact generated names. The generator appends
`Control` and warns when a name collides. A drawing machine also receives
a `Frame` alias derived from `resources.display`.

Use `toQ31()` to keep existing DSP arithmetic. For mapped integer getters,
divide the result by the associated `Values::kTuneScale` to interpret it
in physical units. Cents use hundredths where representable and unitless
controls prefer a scale of 10000. Other getters use the descriptor scale.
The [numerical contract](parameter-math.md) covers rounding, saturation
and curve budgets. Numeric captions reject unrepresentable scaled tables.
A custom or stock caption can still use the normalized getter when no safe
table exists. Host and preview code can use `toUnit()`. No device timing
guarantee follows from host measurements.

For a two-row display, keep a resettable `opxy::draw::PageHeader` in display
state. Include `<opxy/ui/ParameterHeader.hpp>` and draw with the first bar
node index used by the artwork.

```cpp
opxy::ui::ParameterHeader<params::kTable> header{state.header};
header.setCaption(params::Id::Tune, "Center"); // optional override
header.draw(input, frame, firstNode);
```

Pass the synth Shift row as a fourth argument to follow its held state.
The four-control variation fills the stock header fields directly. The
two-row variation calls the existing animated page renderer. On a standard
player page the SDK fills the eight value fields before the player's display
callback. Override any fields in that callback.

`opxy::text::TextBuilder` in `<opxy/text/TextBuilder.hpp>` writes into a caller
buffer. It keeps the longest ASCII prefix, reserves one byte for the trailing
zero and reports overflow through `truncated()`. Capacity zero writes nothing.
Player fields hold seven visible bytes. `appendDecimal(-7, 3)` prints
`-0.007`. Note names use C4 for MIDI 60.


## Definition

Use `"schema": 2` in `definition.json` with a stable machine `id`, display
`name`, ordered `parameters`, `presets` and `resources`. Each entry declares a
slot, ID, label, default, mapping, unit and caption. Names fit eight characters.
Use a `shift` row when the machine kind supports one. Keep defaults in the
unit interval. Mapping kinds include linear, anchors, power, exponential and enum.
Use the generated descriptor for the mapping so the native and preview captions agree.
Use four to eight synth parameters, eight kit parameters, one to eight effect or
sample parameters and four player parameters or up to eight for a paged player.
See [registration](rules.md#registration-boundary) for machine identity and presets.

### Alternate controls

A synth's first four parameters belong to the four encoder positions of its
page. Up to four more are alternates: each also names its position with
`"control": 0..3`. Pressing that encoder cycles the position through its own
parameter, then its alternates in parameter order; turning it edits the one
shown, whose title and stock percentage the page shows. Every parameter keeps
its own slot in the eight-word vector, so `render` receives all of them and
presets, projects and the catalog's defaults store each one. The selection is
per track, starts on the position's own parameter and is not saved. The track
menu's scramble randomizes alternates along with the first four; an empty
placeholder among the alternates keeps its value. Display
inputs carry each position's shown value, its parameter index (`shown(i)`) and
every parameter’s value (`slots()`), so a [header value](display.md#frame)
can format whichever is shown while dials follow their own parameters.
Browser previews show the parameter last edited at each position.

A send effect's parameters after the first four are alternates on its send
page in the same way. Each may name its position with `"control": 0..3`;
without one, parameter `i` alternates on position `i - 4`. A press cycles the
position, its turns edit the parameter shown, and the page shows that
parameter's title and value. When an effect is put on a send, the SDK stores
its fifth to eighth defaults as stock stores its first four, so `process`
receives them before they are first edited. A send effect's LFOs keep stock's
four destinations, its first four parameters.

A synth with five to eight parameters may declare `"press": "page"` at the
top of `definition.json`: pressing any encoder switches the whole page. Each
position may have at most one alternate. Positions without an alternate show
and edit their original parameter on both pages, with one saved value, not a
duplicate parameter. The four `shown` entries identify the selection: look
for any alternate, since the first column may be shared.

Browser previews select a page when editing one of its distinct parameters;
editing a shared control keeps the current page. Use the SDK's
[two-page header](display.md#two-page-header) for fixed rows, active-row
emphasis and motion. `sdk.py new` supplies it by default. Macro Osc is the
[worked reference](https://github.com/etcetc000/open-xy-core-machines/blob/main/machines/macroosc/definition.json).

A synth or drum kit for which a stock instrument page means nothing (one that makes no
sound of its own, say) may declare `"hidePages"` at the top of
`definition.json`, listing `"envelope"` (M2), `"filter"` (M3) or both. A
drum kit's M3 is its [track filter](machines/drum.md#synthesis-drum-kits), shown unless hidden. On its
track, those keys then leave the page shown as it was, and selecting the track
while another track shows a hidden page shows the engine page. The SDK
corrects the page once per GUI tick, so the hidden page may flash for a frame.
The LFO page (M4) always stays on instrument tracks. Aux replacements own their
pages and receive their page keys directly; see [aux tracks](machines/track-control.md#aux-tracks).

A synth may leave a slot empty yet keep later parameters at their indices
(projects save by index): declare it
`{"id": ..., "label": "", "default": 0, "mapping": {"kind": "linear", "minimum": 0, "maximum": 1}, "caption": "stock00to99", "absent": true}`,
with no preset entry. It belongs to no position, so no press selects it; an
empty own slot still starts its position's cycle, so the press reaches the
position's alternates. Its title is empty and a turn on it changes nothing; a
machine's display can blank its value with header text `" "`. A paged synth
may give an absent slot after the first four a `control`: that position's
second page is then the empty slot, blank and inert, rather than its
first-page parameter again.

On instrument tracks, the Value, Random and Element LFOs can target every
declared parameter of a custom synth or sample engine, including all eight
when present. Destination names follow parameter order regardless of which
alternate the engine page shows. Synth destination icons follow each
parameter's assigned encoder, including alternates that share an encoder.
Sample-engine icons repeat for the second row of four controls. Turning
stops at the first and last declared destination; pressing cycles through
the declared destinations and wraps to the first. Extended machines use
eight selector positions, bounded to their declared count. A retained
destination beyond the machine's count resolves to its last parameter in
audio, labels and icons. Stock engines and
machines with at most four parameters retain stock selection. When opening
projects saved with older firmware, reselect LFO engine destinations on
machines with more than four parameters: their saved selector values now
address eight slots instead of four.

The Value and Random LFOs also have Element's AMP module, after filter:
volume, pitch and pan, applied per note on any instrument track. Firmware
without it reads such an LFO as filter.

On custom synth engine pages, Shift + turn edits the same visible parameter
at one tenth of the normal rate, unless the synth has a [Shift row](machines/synth.md#a-synths-shift-row). Enum choices keep their one-choice stepping.
Synth amounts and bounded positive anchor-ratio captions show one decimal
place; amounts omit the percent suffix. A machine's display can replace them with
its own [header text](display.md#frame). Custom send effects also
use the slower Shift rate for continuous controls, with stock FX captions
except for `enum` and `division` controls.

A sample engine declares `voiceCapacity`, 27 to 256: stock's voice manager
has 27 voice wrappers and passes each one's number, 0..26, as the voice index,
and the adapter binds a voice to its sample when created, so it keeps one per
index. Each voice costs the machine's voice size plus the adapter's own state, so
27 is the smallest image. Below 256, an index at or above the capacity (which
stock is not known to pass; indirect calls were not traced) gets a shared silent
object and adds one to `<prefix>_voice_refusals`, an exported per-engine word
that nothing in the SDK reads: a debugger, a simulator or a build's own code may. It also declares the
optional [sample services](machines/sample-engine.md#sample-engines) it uses. An effect requires no resources (`{}`). Any kind may
also declare `deviceIdentity` to read the [device identity](api.md#device-identity), and
`romFloat` to run its float maths in the chip's [boot ROM](api.md#rom-float).
A synth declares:

| Field | Required value or meaning |
| --- | --- |
| `voiceBytes`, `voiceAlignment` | `Voice` size (whole words) and alignment, checked against the compiled type |
| `voiceCapacity` | Notes that sound at once, 1..256. Stock plays at most 8 notes per track and fades a note it takes, so 8 keeps a machine on one track within its own voices; allow 8 for each track it plays on at once. Values above 27, stock's voice slots, keep 27 voices plus the spare (28). Every voice index the adapter answers, 0 to 255, shares these voices and one spare ([synth voices](abi-1.2.1.md#synth-voices)) |
| `sharedBytes` | `Shared` size, or 0 when `Shared` is empty |
| `outputPeakQ31` | The preview uses this positive peak for audition gain. A peak of 2147483647 permits the full Q31 range, including ?2147483648. Smaller peaks limit both signs equally. |
| `stereoOutput` | Optional integer 0/1: write 64 interleaved left/right frames, 128 words |
| `releaseCallback` | Optional integer 0/1: receive the [voice release event](machines/synth-release.md) |
| `display` | The screen's frame budget; see the [display API](display.md) |
| `trackControl` | Required for [Aux controllers](machines/track-control.md). Declare state size, alignment, `unique`, `aux` and any `writes`. SDK 1.x Aux synths omit `writes`. |
| `trackStage` | Optional: the [track stage](machines/synth.md#track-stage)'s `stateBytes`, `stateAlignment` and `tailFrames`, and an optional `audio` |
| `deviceSeed` | SDK 2.x only. Set to 1 for a [stable local seed](api.md#device-seed). Omit `deviceIdentity`. |
| `deviceIdentity` | Optional integer 0/1: read the [device identity](api.md#device-identity); any kind may declare it |
| `romFloat` | Optional integer 0/1: the machine's own single-precision float add, subtract, multiply, divide and integer conversions, and four maths functions, run in the chip's [boot ROM](api.md#rom-float); any kind may declare it |
| `outputGainDb` | Optional number of dB, 0 to 30.1: raise the level stock gives each voice after `render` ([output gain](machines/synth.md#output-gain)); drum kits and sample engines may declare it too |

The SDK never runs constructors or destructors for `Voice`, `Shared` or
`DisplayState`: their storage starts zeroed and the callbacks set it up.
Exceptions and allocation are not supported.

### Services

Each service is an optional entry in `definition.json` `resources`; omitted
means 0. Callbacks are functions in the machine's namespace.

| Resource | Value | Effect | Callbacks |
| --- | --- | --- | --- |
| `stereoOutput` | 0 or 1 | Output is 64 interleaved left/right frames | |
| `chokeSameKey` | 0 or 1 | A note silences earlier voices on the same track and key (drum sampler base: the same pad, at any octave) | |
| `padControls` | Up to two `{label, bits, signed}` fields, 1..7 bits each (2..8 signed), 9 in all; needs `padMix` | Each key's own small settings on Shift's second row ([drum kits](machines/drum.md#synthesis-drum-kits)) | `drum_pad`, `pad_control_text` |
| `padMix` | 0 or 1; drum kits | Shift: the model, choke group and each key's stock pan and level; on the second row the key's pad controls and its own FX I and FX II sends; a held step locks pan, level, pad controls and sends per hit ([drum kits](machines/drum.md#synthesis-drum-kits)) | |
| `padVolume` | 0 or 1; drum kits without `padMix` | Shift's third encoder sets each key's volume, -30..+20 dB, which its notes play at ([drum-kit controls](machines/drum.md#the-drum-kit-controls)) | |
| `padRandom` | 0 or 1; drum kits without `padMix` | Shift's fourth encoder sets each key's random, which moves each hit's controls by up to ±32 steps ([drum-kit controls](machines/drum.md#the-drum-kit-controls)) | |
| `ampEnvelope` | 0 or 1; drum kits without `padMix`; not with `trackEnvelope` | M2's start, attack, hold and decay kept per key and shaping each note, fading on note-off ([drum-kit controls](machines/drum.md#the-drum-kit-controls)) | |
| `trackEnvelope` | 0 or 1; drum kits without `padMix`; not with `ampEnvelope`; needs `presetDefaults.amp.release` | M2 is the synth ADSR page, the track's amp envelope on every note ([drum-kit controls](machines/drum.md#the-drum-kit-controls)) | |
| `modelEdit` | 0 or 1; drum kits | The same turns ask the kit for the key's next model and value, so one encoder can run through every model ([drum kits](machines/drum.md#synthesis-drum-kits)) | `edit_model_parameter` |
| `trackInstrument` | 0 or 1; note players | `Controls.instrument`: the kind of instrument the player's track holds ([track instrument](machines/player.md#a-players-track-instrument)) | |
| `controlUpdates` | 0 or 1; note players | `update` reads a control change at the next sequencer tick, and the controls once after the player is built, with nothing held ([lifecycle](machines/player.md#a-players-lifecycle)) | `update` |
| `lifecycle` | 0 or 1; note players | All-notes-off also clears the chord records; building the player on its track again (from the player menu, or for a pattern) restores what its reset keeps; an optional `running` keeps it stepping ([lifecycle](machines/player.md#a-players-lifecycle)) | `running` |
| `saveShift` | 0 or 1; note players with a shift row and one page | The shift row is parameter words 4..7, saved with the pattern ([lifecycle](machines/player.md#a-players-lifecycle)) | |
| `shiftButtons` | A list of `"minus"` and `"plus"`, each once; note players | Shift + those buttons on the player's page count in `Controls.shift_presses` and never reach stock ([Shift buttons](machines/player.md#a-players-shift-buttons)) | |
| `projectState` | 0 or 1; note players declaring `lifecycle` | The player on each instrument track keeps up to 1024 bytes of its own with the project ([project state](machines/player.md#a-players-project-state)) | `save`, `load` |
| `projectStateBytes` | 1 to 4096; note players declaring `projectState` | The most the player's `save` may write, in place of 1024 ([project state](machines/player.md#more-room)) | |
| `stateExtraBytes` | 1 to 4096; note players declaring `projectState` | The SDK keeps that many more bytes for the player on each instrument track, beside `State` ([extra state](machines/player.md#extra-state)) | `opxy::player::state_extra` |
| `patternLoop` | 0 or 1; note players declaring `lifecycle` | The player hears of each new pass through its track's pattern and each transport start ([pattern loop](machines/player.md#a-players-pattern-loop)) | `loop` |
| `runAfterReset` | 0 or 1; note players declaring `lifecycle` and defining `running` | Stock's reset and all-notes-off do not stop the player stepping: `running` alone decides while the player stays on in the track's pattern ([lifecycle](machines/player.md#a-players-lifecycle)) | `running` |
| `encoderTurns` | 0 or 1; note players | `Controls.turns` and `Controls.turned`: wrapping detent counts of the page's turns without Shift (with Shift too on a player without a shift row), which never stop at a control's ends; `turns_only` keeps chosen encoders from editing their controls ([encoder turns](machines/player.md#a-players-encoder-turns)) | `turns_only` |
| `globalState` | 0 or 1; note players declaring `projectState` | The player keeps up to 2048 device-wide bytes in user storage, the same on every track and in every project ([global state](machines/player.md#a-players-global-state)) | `save_global`, `load_global` |
| `noteSource` | 0 or 1; note players | `Controls.note_source` in `press`: whether the note came from the track's pattern, the OP-XY's own keys, MIDI in or elsewhere ([note source](machines/player.md#a-players-note-source)) | |
| `tonePitch` | 0 or 1; note players and drum kits | A player: `Plan.offset`, each tone's sound moved by up to ±48 semitones while the instrument still chooses the sound by the tone's pitch ([tone pitch](machines/player.md#a-players-tone-pitch)). A drum kit: `opxy::tone_offset(owner)`, the offset its voice's note took ([kit's tone offsets](machines/drum.md#a-kits-tone-offsets)) | |
| `outputGainDb` | A number of dB, 0 to 30.1; synths, drum kits and sample engines | Stock gives each of the machine's voices that much more level after `render` ([output gain](machines/synth.md#output-gain)) | |
| `padSettings` | 0 or 1; drum sampler base | The SDK saves 18 machine-defined bits with each pad | `sample_defaults`, `sample_assign` |
| `drumControls` | 0 or 1; needs `padSettings` | The drum page's machine encoders and panel | `drum_control`, `drum_panel` |
| `extraShiftPresses` | SDK 2, 0 or 1. Requires `drumControls` | Also receive Shift + encoder 1 and 4 presses | `drum_control` |
| `sliceTiming` | 0 or 1; needs `drumControls` | Lazy-chop audition through the machine, with a matching source-frame tap clock | `slice_clock` |
| `stockShift` | Up to four names, one per encoder; needs an [own screen](machines/sample-engine.md#own-screen) | Shift and those encoders edit the stock sampler page's controls ([own screen](machines/sample-engine.md#own-screen)) | |
| `sampleAnalysis` | Budget in bytes, 4096..2 MiB, whole words | Prepared per-sample data | `analysis_words`, `prepare_begin`, `prepare_step`, `prepared` |
