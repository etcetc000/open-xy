# Move one machine to SDK 2

Keep the original build available until you can compare the two. A machine
can keep its v1 contract in a collection that already includes v2 machines.
The definition schema selects the control format. The `sdk` field of
`machine.json` selects the callbacks. Change them in separate steps.

## 1. Capture a reference

Start from a clean machine branch. Record both repository revisions with
`git rev-parse HEAD` and `git -C ../open-xy rev-parse HEAD`. Pin that SDK
revision in the machine's CI. Save the published definition beside the
checkout as `../published/definition.json`. Keep project files, recordings,
presets, firmware and user content outside every checkout.

Run this from the machine repository with the same host compiler on both passes.

```sh
python ../open-xy/sdk.py test --machine .
```

Keep the existing sound tests and their expected results. Record deterministic
audio with the same notes, gates, control positions and random seeds. Capture
both pages, Shift, every enum boundary, reduced motion, silence, retriggers and
track changes using [the screen recorder](../../sdk/include/opxy/testing/README.md).
Save the actual captions and host CPU estimate. Record existing failures before
changing anything.

## 2. Review and apply the mechanical changes

```sh
python ../open-xy/sdk.py migrate --machine . --dry-run --against ../published/definition.json
python ../open-xy/sdk.py migrate --machine . --against ../published/definition.json
git diff
```

The first command prints proposed diffs and writes nothing. The second
upgrades the definition, refreshes the editor header and applies the
[mechanical map](api-map.md). For example, `<opxy/q31.hpp>` becomes
`<opxy/math/q31.hpp>` and `opxy::draw::stroke` becomes
`opxy::draw::Paint::stroke`. The tool recognizes literal angle-bracket
includes and fully qualified names. It leaves macro bodies, quoted includes,
bare names, vendor folders and DSP expressions for you. Check every review
message. Source scanning is a heuristic and can also match comments.

For just the definition use `sdk.py definition upgrade --machine .` from
the SDK with the machine path substituted. For editor completion run
`python ../open-xy/sdk.py definition generate --machine .` from the machine.
Add `.opxy/generated` to your editor's include path. Never commit that folder.
Every build regenerates the header from the definition.

## 3. Keep saved values stable

A schema 1 parameter with `"display":"percent"` becomes a schema 2 parameter
with `"slot":0` for the first control, `"unit":"none"` and
`"caption":"stock00to99"`. Check that the inferred unit and caption describe
the actual control. Enum strings such as `"Slow"` become objects such as
`{"id":"slow","label":"Slow"}`. Keep IDs stable through spelling changes.
Review Shift separately and preserve any unused slots. Keep `savedOrder`.
Passing `--against` checks the external baseline too. Never edit either
record just to pass a failed comparison. This check cannot detect changes
to the sound of a mapping.

For a control called `level`, keep the audio callback signature and replace
`parameters[2]` inside its body with a generated getter.

```cpp
#include <opxy_generated/myvoice/parameters.hpp>
// Inside namespace myvoice, in the render callback
const params::Values controls{parameters};
const opxy::i32 level = controls.level().toQ31();
```

Replace `myvoice` with the definition ID. Check the actual generated spellings,
especially if a name collides with a type. A normalized getter clamps negative
words. Keep raw access where the original DSP depends on signed input. Review
[units, tables and rounding](../parameters.md) before changing arithmetic.

## 4. Opt into v2 and adapt callbacks

Keep `"schema":1` in `machine.json`. Replace an SDK version such as `"1.47"`
with `"sdk":"^2.0"` in the corresponding field. List only required
[experimental features](../features.md) explicitly. For a legacy sample
identity, select the matching `base` as described in the [sample guide](../machines/sample-engine.md).
Never pick a new identity to silence a validator. Remove dependencies on
private headers, platform symbols and legacy aliases.

### Screens and controls

Replace `const opxy::draw::Input&` in the callback with a borrowed
`const opxy::SynthScreenInput&`. Kits, effects, players and samples use
`KitScreenInput`, `EffectScreenInput`, `PlayerScreenInput` and `SampleScreenInput`
in the same namespace. Replace `input.parameters[i]` with `input.position(i)`
for the visible encoder and `input.slots[i]` with `input.normalized(params::Id::Level).toQ31()`
for a saved control. Replace `input.shown[i]` with `input.shown(i)` and
`input.reduced_motion` with `input.reducedMotion()`. Read `input.audio.words`,
`input.encoders` and `input.levels` instead of layering input templates.
An absent held-note reading differs from a count of zero.

```cpp
// Before
if (input.track < 8 && input.note_serial != state.previous_event) pulse(state);
// After
if (input.track().isInstrument() && input.noteStarted()) pulse(state);
```

The first frame after reset or a track change establishes a baseline. Keep
manual serial handling if those frames must fire. For a two-page header,
replace the title array and `page_header(...)` call with the generated
`Frame` alias and `opxy::ui::ParameterHeader<params::kTable>(state.header).draw(input, frame, firstNode)`.
Keep the same SVG node order and reset the header with the display state.
Use `setCaption` before drawing for special units only. A stock caption now
prints two digits from 00 to 99. Compare artwork and text separately.

### Player pages and state

Replace `controls.shift != 0` with `controls.isShiftHeld()` and
`player::DrumInstrument` with `player::InstrumentKind::DrumInstrument`.
The snapshot always has the same fields. Use `opxy::player::hasNoteSource()`,
`hasTrackInstrument()`, `hasEncoderTurns()` and `hasShiftButtons()` instead of
layout macros. Zero can be a valid reading. Preserve resource declarations
and [lifecycle and project callbacks](../player-lifecycle.md). On a standard
page, remove the loop that formats all eight values. Write only overrides
such as `opxy::draw::copy(page.values[0], sizeof(page.values[0]), "Hold")`.
Keep existing artwork bindings.

### Track control

Use `opxy::track_control::Input` and `opxy::track_control::Overlay`.
Replace `opxy::control::add(overlay, 4, 16, value)` with the following.

```cpp
using namespace opxy::hardware;
const InstrumentTrack target{InstrumentId::Track5};
overlay.add(target, TrackParameter::FilterCutoff, value);
```

The value is still a signed word. Check the boolean returned by `store`.
For variable track numbers check `InstrumentTrack::fromNumber` before use.
Panel numbering starts at one. Confirm a raw word in the [hardware tables](../hardware/README.md)
before naming it.

### Effects, samples and kits

- **Effects**
  Replace `opxy::division_sixteenths[opxy::division(word)]` with
  `opxy::music::sixteenths(opxy::music::fromControl(word))` from
  `<opxy/music/Division.hpp>`. Keep the tempo in tenths of BPM until conversion.
  Test stopped transport, impulse response, tails and dry level.
- **Samples**
  Replace `opxy::prepare_running` with
  `opxy::PrepareStatus::prepare_running` and qualify done and failure too.
  Test replacement during analysis, stereo regions and saved pad settings.
- **Kits**
  Replace `parameterEdit` and `edit_parameter` with `modelEdit`
  and `edit_model_parameter`. Return `model * 128 + newValue` instead of
  the value alone. Verify each model, level, choke group and key after reload.
  For timing, [pin the model and level](../profiling.md#comparing-physical-cpu-captures).

## 5. Review suggestions by hand

| Existing pattern | Candidate | Evidence before changing it |
| --- | --- | --- |
| Note names | `text::TextBuilder::appendNoteName` | MIDI 0, 60 (C4), 127 and invalid notes |
| Digit loops | `text::TextBuilder::append00to99` | 00, 09, 10, 99 and a short buffer |
| Enum bucket arithmetic | `NormalizedValue::toChoice` or `parameters::EnumStepper::turn` | Either side of every boundary, both directions |
| Sample rate literal | [Hardware constants](../hardware/README.md) | Confirm which clock the literal represents |
| PRNG, sine tables, pitch conversion | [DSP](../../sdk/include/opxy/dsp/README.md), [math](../../sdk/include/opxy/math/README.md), [music](../../sdk/include/opxy/music/README.md) | Seed sequence, phase, endpoints, rounding, gain, audio and device cost |
| Platform stub in a test | `opxy::testing::setDeviceIdentity` in place of `configure_preview_device_identity`, or a matching [host double](../../sdk/include/opxy/testing/README.md) | Run the same inputs with missing and available data |

Never replace DSP automatically. Similar helpers can differ in phase, noise
sequence or saturation. Keep the original until equivalence is demonstrated.
Keep existing identifier spelling except for required API changes.

## 6. Verify and recover

```sh
python ../open-xy/sdk.py test --machine .
python ../open-xy/sdk.py compile --machine . --out ../myvoice-native-002
```

Run the host tests, browser audition where supported and device compilation
without new warnings. Compare audio bit for bit or use the existing documented
float tolerance. Review every changed caption. Confirm saved parameter words
in old presets and projects. Investigate host estimates outside +/-2% and use
[physical profiling](../profiling.md) for timing. Complete the machine's
`QA.md` on an authorized device before release.

| Diagnostic | Next check |
| --- | --- |
| Private include or symbol | Follow the include chain to the first machine-owned edge. Replace the import or use a host double. |
| Missing generated header | Check the definition ID, schema, case and project include path. Regenerate the editor copy. |
| Saved order mismatch | Restore the published slots and choice IDs. Compare the original definition. |
| Duplicate symbol | Check external definitions in shared headers and [machine modules](../api.md#sharing-a-machine-module). |
| Feature needs opt-in | Declare the existing experimental name, or [prototype a missing service](../extensions.md#local-platform-extensions). |

To abandon the trial, restore only the files in its reviewed diff from the
clean starting commit. Refresh the editor header. Keep all reference data.

## Prompt for an assisted migration

> Migrate this machine to the pinned Open-XY SDK following this guide. Capture
> the originals first. Show the dry run, apply only mechanical edits and review
> each callback. Preserve sound, timing, IDs, saved slots, tests and artwork.
> Keep DSP unchanged. Report each ambiguous mapping and every check you ran,
> including any tests you could not run. Do not publish or use a device
> without explicit authorization.
