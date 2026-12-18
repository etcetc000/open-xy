# Parameter definitions

A machine's `definition.json` describes its controls. Version 1 keeps its existing
device and preview formats. Version 2 generates one descriptor table for both.
The schema number belongs to the definition. Leave the manifest version in
`machine.json` alone. See the [migration guide](migration/v1-to-v2.md).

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

The C++ formatter lives in `<opxy/parameters/caption.hpp>`. The browser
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

Kits can keep their hand-written callbacks. To generate them, declare one
`models` entry per model with `name`, `count` (1 through 8), `labels` and
`defaults` (one integer from 0 to 127 per label). Include the generated
header from the kit's core header and remove the equivalent callbacks.
Generated defaults cycle through the models starting with model zero on
canonical key 53. Keep custom callbacks for other key assignments.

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
