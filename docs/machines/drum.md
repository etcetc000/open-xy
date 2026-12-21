# Drum kits

Read [the machine contract](../api.md), [parameters](../parameters.md) and [features](../features.md).
For a custom page, accept `const opxy::KitScreenInput&` in the drawing callback.
See the [display guide](../display.md) for the generated frame and borrowed inputs.

## Synthesis drum kits

The SDK adds `"kind": "drum"`: one registered instrument with independent
model selection and sound controls on 24 keys. It supplies the synth
lifecycle, a drawing display (an [extended](../display.md#extended-drawing)
one, which may [take the whole screen](../display.md#a-whole-screen-drum-kit)), and the
same resources plus `modelCount` (2..64). Each key holds a model and eight 7-bit
controls. A kit of more than 16 models stores them in a prefix code, which
holds at most 15 models that use all eight controls (`parameter_count` 8); `sdk.py test --machine` counts them
and fails a kit with more; on the device such a kit's keys play their defaults
and turn nothing. The definition declares
the eight controls: slots 0..3 on the four encoders and slots 4..7 their
second row, one per encoder. As a synth's two pages (`"press": "page"`), a
press switches the whole row between slots 0..3 and 4..7 when the selected
key's model uses any of slots 4..7 (one below its count and named), and a
slot the model leaves unnamed shows blank; otherwise the row stays on, or
returns to, 0..3. On a `padMix` kit (below) a press always pages. A drum kit
declares no `press`. On a kit without groups or `padMix` (below), as on stock Drumline,
with no step held, Shift and the first encoder choose the selected key's model, and Shift and
the second encoder its choke group, NONE or 1..3; keys sharing a group cut
each other off. While Shift is held the first encoder's cell shows MACHINE and
the model, the second's CHOKE and the group, and the third and fourth are
blank and turn nothing (a `padVolume` kit's third and a `padRandom` kit's
fourth: [the drum-kit controls](#the-drum-kit-controls)). For a held step, see the step locks below.

A kit may name groups of consecutive models in `resources.modelGroups`, such
as `[{"label": "TRX", "count": 13}, {"label": "EFM", "count": 8}]`: 2..16
groups, each with a label of at most eight letters, digits, spaces or hyphens
and at least one model, whose counts add up
to `modelCount`. With no step held, Shift's first encoder then chooses the group (KIT), keeping
the model's place in it, so a kit's first model stays first; the second the
model within the group (MACHINE); the third the choke group (CHOKE), or a
`padVolume` kit's volume in its place; and the fourth turns nothing, or sets a
`padRandom` kit's random. A kit with `padMix` (below) may name groups too, but its
Shift row has no KIT: MACHINE scrolls every model through the groups, and a
group only titles its models.

With `"padMix": 1` in `resources` (0 or 1, omitted means 0), Shift
gives each key the settings of a mixer channel. On the encoders' first row it
chooses the model (MACHINE: every model in turn; in a kit with groups the
cell's title is the model's group, `TRX` over `BD`), the choke group (CHOKE), and the key's own pan (PAN)
and level (LEVEL), as on stock Drumline: pan -100..100 with 0 centred, moving
faster on a fast turn as stock's does, and level in whole dB, -30..0, one a
detent, shown as `-6dB`. Pan and level are stock's own pad fields. Stock pans
every voice of a kit already; the SDK applies the level, as a cut, so a voice
stays within its declared `outputPeakQ31`. A boost stock saved (up to +20 dB)
plays and shows as 0 dB and stays stored until the level itself is turned down. On the encoders' second row Shift
edits the key's pad fields: the kit's own pad controls on the first two
encoders, then its FX I and FX II sends. Every key of such a kit has the
second row, a model with four or fewer controls too, whose encoders there are
blank. Shift always edits the row the encoders are on; the display's `line`
says which. A press of any encoder switches the row with Shift held too, so
Shift and a press reach the second row without letting go.

Each key of a `padMix` kit has its own FX I and FX II sends, as a Machinedrum
track has its own delay and reverb sends: a kick can stay dry while the snare
is wet, even with the track's send knobs at 0. A send at `TRK` follows the
track's send exactly; below it, 0..100 send the key's own amount, whatever the
track's send knob says: a key at N sends what the track's knob at N would,
through the same curve stock gives that send's knob. A turn moves it a percent
a detent, more when turned fast. A legacy key keeps one
of seven steps (0, 17, 33, 50, 67, 83, 100), which plays exactly as it did; its
first turn continues in percents from the step it shows.
An amount scales the voice after stock's pan, level and envelope, and the
track's level and mute still apply to it. The track's own mix is unchanged,
and so is the source dry reduction of a send effect with a Dry control. The
kit's DSP never sees the sends ([firmware](../abi-1.2.1.md#per-key-sends)).

A key plays its level, pad controls and sends once the kit has set it up: the
kit's first edit of a key does that, with its level at 0 dB and every pad field
at 0, so the key sounds as it did. Until then a key plays at 0 dB with every
pad field neutral, whatever stock or an earlier SDK build left in its pad
record, so projects saved without pad settings, and keys a stock kit filled, play as
before. Projects keep a key's settings, and copying a pad copies them. A
preset keeps all of a key's settings too: loading one on a `padMix` kit sets
up every key the preset stores (its regions marked `fm slap`), with the level,
pad controls and sends the preset holds (a region's `gain`, and its `random`,
the pad word's top half: pad controls from bit 0, FX I's step at bits 9..11 and
FX II's at 12..14, and FX I's amount + 1 at bits 16..22 and FX II's
at 23..29, 0 for none) ([firmware](../abi-1.2.1.md#synthesis-drum-transport)). The
OP-XY ignores `random` from bit 16, so older firmware plays each amount's
nearest step. A region
without `random` loads every pad field at 0; the OP-XY's own preset writer
names it on every key the kit has set up, and a kit preset written by other
tools for loading on the OP-XY should name it on every region, `"random": 0`
included. A `padMix` kit's own [presets](../rules.md#presets), which the SDK installs,
keep empty regions.

A `padMix` kit may declare up to two small settings of each key's own in
`resources.padControls`, such as a filter and a sample-rate
reduction: a list of `{"label": "FILTER", "bits": 5, "signed": true}`, each with
a label of at most eight letters, digits, spaces or hyphens, and 1..7 bits, or
2..8 when `signed` (two's complement, so the field runs -16..15 in five bits),
together at most 9 bits. A value always fits the display's signed byte. They
step one a detent. 0 is neutral in every field, and a key the kit has not set
up reads 0. The pad fields are kept in a stock pad word that stock saves with
the project and copies with a pad. Before every render the adapter passes the
played key's pad controls to

```cpp
void drum_pad(Voice&, Shared&, opxy::u32 owner, const opxy::i32* values);   // optional; one per declared field
bool pad_control_text(opxy::u32 field, opxy::i32 value, char* text);        // optional; at most 15 characters
```

in the machine namespace; `pad_control_text` captions a value for the stock
header (without it, or when it returns false, the number shows). The display's
`pad` holds the selected key's pad fields: `pad[0]` and `pad[1]` its pad
controls, `pad[2]` and `pad[3]` its FX I and FX II. A send is 0 for `TRK` and its percent + 1 (1..101). A
kit's own header captions them itself.

Every kit's track runs stock's own track filter on its voices, as a synth
track does. M3 is the filter, with stock's types (svf, ladder, z
lowpass, z hipass and the rest), cutoff, resonance, envelope amount and key
tracking, and its second row the track's level terms and FX I and FX II. Each
voice gets its own filter and its own filter envelope (M2 with Shift: attack,
decay, sustain, release), from the moment it starts, after the engine and
before the track's amplitude envelope and pan, so a key's own tone (a FILTER pad
control, say) and the track's filter act in series. M3's controls lock per step
through stock's editor, as on a synth, and act on every voice the track is
sounding during the step. With M3 switched off, as a kit's init preset has it
(stock's `fx`, `active: false`), the kit sounds exactly as without the filter
and costs one test a voice; switched on it costs about 1,300 to 2,600
instructions a voice a block depending on the type (the ladder and svf most).
A kit's profiling workload plays it with M3 off, as it starts, then once more
at full polyphony with the ladder on every voice, so its catalog record gives
both ([profiling](../profiling.md),
[firmware](../abi-1.2.1.md#the-track-filter-on-kit-voices)).
A resonant peak more than 6 dB above a kit's half-scale ceiling clips.

A `padMix` kit's steps lock its keys' PAN, LEVEL, pad controls, FX I and FX II
per hit and **per key**, as stock's steps lock a track's parameters. Hold a step
and Shift and turn one of them: the step gets a lock of that field for the key
the Shift row shows (the key the encoders edit: one held or selected with
Shift, else the selected key), one unit a detent (PAN faster when turned fast,
as without a step held). PAN (-100..100),
LEVEL (-30..30 dB) and a pad control (as far as its whole span, at most 127)
lock an offset to the key's own value, clamped to the field (LEVEL stays a cut,
-30..0); FX I and FX II lock the send itself, TRK or 0..100 a percent a detent
(more when turned fast), starting from what the key sends. Any other field
turned back to 0 is unlocked. Each note the step plays
gets its own key's locks from the moment it starts: it keeps them for as long as
it sounds, and voices still sounding from earlier hits keep theirs. Other keys
on the same step play their own locks, or none: select each key to lock it.
While a step is held, the Shift row (and the display's `pan`, `level` and `pad`)
shows what that step plays for the selected key; released, the key's own values.
MACHINE and CHOKE turn nothing while a step is held: the model and the choke
group belong to the key. Without a held step Shift edits the key's own values as
above. A note played live gets no step's locks, only the key's own values.

The locks behave as stock's: copying and pasting a step or a pattern, page
duplication, nudge, clearing a step or its locks and the take's undo all carry
them, and they are saved with the project. A step keeps a handle to them in a
lock word of its own (37); the values live in an SDK pool kept in the project's
companion, `open-xy.locks` ([projects](../projects.md#open-xylocks)), behind a
storage interface (`DrumLockStore.hpp`). A pasted copy is a copy: editing it
leaves the original. Limits and what is not kept:

- A project holds 2,457 locked steps with one field for one key (24 KiB of
  values; a step with four fields takes 16 bytes). Once the pool is full a turn
  locks nothing more; unlocking makes room again.
- The values are saved in the companion, before track control's state, which
  gets the room the locks leave.
- Saved on firmware without these locks (stock, or a build without a `padMix`
  kit), a project keeps its steps' handles but not their values, which play
  nothing from then on. Opened there and not saved, it keeps both.
- Turning these fields while recording records nothing; lock them by hand.
- With slide on, these locks don't slide: each hit plays its step's own.
- Synths have no such locks.

The engine's eight controls lock as before
([firmware](../abi-1.2.1.md#step-locks-of-a-kits-shift-fields)). On a kit without
`padMix`, with a step held, Shift and each encoder turn the control the encoder
shows without Shift (slots 0..3, or 4..7 on the second row), so they lock it as
that encoder does, but with the fine turn of a synth's page; enum choices keep
their one-choice stepping. The cells keep their Shift titles. On a `padMix` kit
they lock its Shift fields, as above.

In the machine namespace, declare these callbacks in `core.h` and implement
them alongside the engine:

```cpp
void drum_defaults(opxy::u32 key, opxy::u8* model, opxy::u8* controls); // a model and eight values
void drum_select(Voice&, Shared&, opxy::u32 owner, opxy::u32 model);     // before every render
const char* model_name(opxy::u32 model);
const char* parameter_name(opxy::u32 model, opxy::u32 slot);
opxy::u32 parameter_count(opxy::u32 model); // 0..8: slots 0 to count - 1 are used
```

Declare `resources.modelEdit: 1` for custom GUI editing. A turn on an
available control without Shift or a held step calls the following function.
The stored value and speed are 0 through 127. The signed detent count is
bounded to -127 through 127. A held step edits the lock instead.

```cpp
opxy::u32 edit_model_parameter(opxy::u32 model, opxy::u32 slot,
                               opxy::u32 value, opxy::i32 delta, opxy::u32 speed);
```

Use `opxy::drum::modelPosition(model, value)` from `<opxy/drum/Drum.hpp>`
to return a selection. For example, a two-model kit can switch sounds with one encoder.

```cpp
// In edit_model_parameter, select the second sound on a clockwise turn.
if (slot == 0 && delta != 0) {
    return opxy::drum::modelPosition(delta > 0 ? 1u : 0u, value);
}
return opxy::drum::modelPosition(model, value);
```

The editor ignores a model above 63 or a value above 127 from this helper.
A value of 128 cannot accidentally select the next model.

The callback returns the key's position after the turn, `model * 128 + value`: the key's model
and this control's new value. Return `model * 128 + value` of the input for no
change; a position at or past `modelCount * 128`, or in a model that does not use
this control (below its count and named), is ignored. A new model keeps the
key's other controls, as Shift's MACHINE does (in a kit of more than 16 models, those
the new model stores), and the key is stored and published as any edit is. So one
encoder can run through every model of the kit: past 127 into the next model and
below 0 into the previous, with that control's 128 values inside each, at whatever
step and speed the kit chooses. Shift's MACHINE and KIT keep choosing the model
as before, a held step still locks the control instead, and an `ampEnvelope` key
keeps its amp values across a change of model.

Keys passed to `drum_defaults` are canonical keys 53..76. Controls are
integers 0..127; the model must be below `modelCount`. In a kit of more than 16
models, a key on a model of seven or fewer controls stores its first seven, so
changing a key's model keeps every control the new model stores and its eighth
reads the key's default. Keys are read in their kit's current layout: a kit that
grows past 16 models does not carry over the keys it saved before. Names are static
strings; parameter labels fit eight characters. Return an empty label for
unused slots. The screen shows the selected key's controls and labels with
the track's offsets applied, so a held step shows the values its locks play;
the display's `input.model()` is the selected key's model. A slot is available
when it is below the count and named: an unnamed slot shows blank and ignores
turns. Integer edits already have one-unit precision, unless the kit declares
`modelEdit` (above).

The adapter stores the model and the eight controls losslessly in four
existing per-key preset words (eight 7 bits, the model 4), and marks the pad
with Drumline type 7 in its model byte, keeping its choke group unless one is
chosen. Unmarked
pads, including those stored by earlier 1.3 builds' eight-value layout, use
`drum_defaults`. The track's eight parameters are offsets to the eight
controls, neutral at Q15 16384, so step locks edit controls; the model is not
lockable. The adapter decodes the key's values, adds the offsets and clamps,
calls `drum_select` with the model, then `render` with each control as
`raw << 24`, 127 mapped to `0x7fffffff`. Packed words never reach machine
DSP. Presets and projects retain per-key settings using stock region storage.

With `"chokeSameKey": 1` in `resources` (0 or 1; omitted means 0), a kit
plays one voice per pad and track, as a Machinedrum track does: a note cuts the
kit's other voices still sounding the same track's same key, at any octave
(the same pad). Each cut voice keeps rendering while it fades out linearly over
128 frames (2.9 ms), then is destroyed and its note retired; its own handle
retriggered keeps its voice and does not fade. When a note needs a voice and
none is free, a voice already fading goes before the oldest note's. Without the
flag, notes on one key layer, up to `voiceCapacity`. This is separate from the
choke groups Shift chooses, which stock applies to keys sharing a group. A
synth or an effect cannot declare it; sample engines have their own
`chokeSameKey` (see [Services](../parameters.md#services)). With `ampEnvelope` (below) a cut
voice fades over one block (64 frames, 1.45 ms) instead, and the note that cut
it waits that block out: it renders silence for that block and starts with the
next, so a retrigger sounds 64 frames late, and a note cut again while it waits
never sounds. A note on a pad with nothing sounding starts at once.

### The drum-kit controls

A kit without `padMix` may ask for each of three controls of a
key's own, each `0` or `1` in `resources` (omitted means 0), and
for a fourth, the track's own `trackEnvelope` (below). A kit declaring
none of them builds and plays exactly as before, and a build without such a
kit compiles the SDK's code as before. The three per-key controls play on keys
the kit has marked as its own (any edit, scramble, reset or kit preset marks a key): a key never
marked plays at 0 dB, with no random and the kit's default amp envelope,
whatever stock left in its record. The first time the kit marks a key it sets
the key's volume to 0 dB and its random to none, so it sounds as it did. A key
an older version of the kit marked keeps what stock left there: when an existing
kit adds `padVolume` or `padRandom`, such keys in saved projects can play a level
or random of stock's (its default kit gives the last key about 30% random) until
they are set on Shift.

- **`padVolume`**: Shift and the third encoder set the selected key's volume:
  stock's own per-pad level, in whole dB from -30 to +20, one a detent, 0 dB by
  default. While Shift is held its cell shows VOLUME and the level, such as
  `-6dB` or `+3dB`. In a kit with groups it takes the choke group's place:
  such a kit's keys keep the choke groups their presets give them, but Shift
  does not change them. The adapter multiplies each note's output by the
  volume after the amp envelope, saturating above full scale (a boost can take
  a voice past its `outputPeakQ31`), and ramps a change over one block while the
  note sounds. It is saved with the pad, follows pad copy and paste, and presets
  carry it as the region's `gain`.
- **`padRandom`**: Shift and the fourth encoder set the selected key's random,
  0..100% in 1% steps, none by default; its cell shows RANDOM and the percentage.
  Each note on the key moves each of its eight controls by a random amount of up
  to ±(random × 32) steps, drawn once when the note first renders and held for
  the note, after the track's offsets, clamped to 0..127. It is stock Drumline's
  per-pad random: saved with the pad and carried by presets as the region's
  `random`. The generator is the SDK's own and runs on the audio side only.
- **`ampEnvelope`** (not with `trackEnvelope`): M2 shows the drum sampler's amp
  page for the kit (start, attack, hold, decay), and each key keeps its own four
  values: selecting a key puts its values on the page, and turning M2 stores
  them to that key alone.
  The adapter shapes each note with them after stock's gain, as stock's drum
  sampler shapes a sample: the attack is a linear fade-in by stock's own step
  table (0 starts at full); the hold is when the fade-out begins, hold × 2 s
  after the attack is over (full holds to the end); the decay is the fade-out's length (about 4 ms at 0
  to 0.97 s at full); the start has no use without a sample. A note-off starts
  the fade-out at the decay's rate, and a note faded to silence is freed. A key
  keeps its values in its pad record, so they are saved with the project and
  follow pad and track copy and paste, but presets do not carry them: a key
  without its own (one never edited on M2, a key of a loaded preset, or every
  key of a project saved before the kit declared `ampEnvelope`) plays and shows
  the kit's defaults, its init preset's amp `attack`, `decay`, `sustain` and
  `release` (`presetDefaults`), which land on start, attack, hold and decay.
  The shared template's give a short fade-in (its amp `decay` is M2's attack);
  set `presetDefaults.amp.decay` to 0 for an instant attack. A
  note takes its key's values when it first renders; step locks and modulation
  of the amp words do not reach it.
- **`trackEnvelope`** (not with `ampEnvelope`): M2 shows the synth
  ADSR page for the kit instead of the drum sampler's, with a synth's tabs, and its four
  values (attack, decay, sustain, release; track words 8..11) shape every note
  of the track after stock's gain, on stock's synth curves: the attack rises by
  stock's attack step table, the decay falls toward the sustain level, and a
  note-off releases from any stage; a note released to silence, or held at a
  sustain at or near 0 once it gets there, is freed. Nothing is kept per key;
  the values are the track's and saved with the project. Presets should carry
  them and steps lock them as a synth's; neither is checked on the device yet.
  As on a synth, a larger release is a shorter one, except that at its lowest
  setting (the page's longest; stored values 0 to 255) a note-off does nothing and the hit plays out;
  the note-off stays pending, so a release raised later (by hand, a step lock
  or the LFO) releases the note then. Envelope copy and paste on the page may
  still treat the kit's envelope as a drum's (not yet checked). At an attack of 0, a
  full sustain and a release of 0 (`presetDefaults.amp`: `attack` 0, `sustain`
  32767, `release` 0) every note plays exactly as without the envelope. Such a
  kit names its init preset's release in `presetDefaults.amp.release` (the
  shared template's 32767 is the page's shortest and would cut every hit at
  note-off); 0 lets each hit play out, and the SDK warns about a kit preset of
  its own at 32767. Shift + M2 stays the filter envelope. A kit that adds
  `trackEnvelope` reads the amp words its projects and presets already hold as
  attack, decay, sustain and release: a project saved from the shared template
  holds 32767 in the fourth word, which now cuts every hit at note-off until
  M2's release is turned fully down.

The display's `Input::choices` holds the third and fourth Shift choices at
all times: a `padVolume` kit's volume as dB + 30 (0..50, 30 is 0 dB) and a
`padRandom` kit's random in percent ([display](../display.md#shift-and-a-drum-kits-machine)).
For a kit with `padRandom` or `ampEnvelope`, `finished` is not asked for a voice
that has not rendered its note yet. The profiling workload plays such a kit's
keys with a 6 dB boost (`padVolume`), no random and the kit's amp defaults; a
`trackEnvelope` kit's with a half sustain and release 0, so every note holds on
the envelope's shaped path.
The browser preview shows the Shift choices of a key it has not set up (0 dB,
no random) and plays neither the volume, the random nor the envelope.

Holding the track key and choosing scramble re-rolls every key of a kit, as on
Drumline: its model, from all the kit's models, and each control that model
uses. The key's choke group, pan, level and pad fields (sends included) stay;
a `padMix` key never edited is set up as an edit would set it up, at 0 dB with
its fields neutral. A sounding voice plays the new values from
its next block. A kit may keep scramble musical by narrowing the range a
control is drawn from:

```cpp
void scramble_range(opxy::u32 model, opxy::u32 slot, opxy::u8* low, opxy::u8* high);   // optional; in the machine namespace
```

`low` and `high` arrive as 0 and 127; narrow either, inclusive. A kit without
it draws every control from 0..127.

As on Drumline, holding a pad and pressing M1, M2, M3 or M4 scrambles, copies,
pastes or resets that key: scramble re-rolls its controls alone, keeping its model, copy and paste
carry all of its settings (its sends included), and reset gives it the kit's
defaults with every pad field neutral and its sends `TRK`. While the pad is
held, stock's strip naming the four slides up over the bottom of the kit's screen,
as on Drumline and as on a held track key ([display](../display.md#shift-and-a-drum-kits-machine)).
Holding Shift and pressing a pad moves the Shift row and the encoders to that pad ([firmware](../abi-1.2.1.md#step-locks-of-a-kits-shift-fields)).

A kit's engine may also report that a voice's sound has ended, so stock
retires its note and the voice is free for the next one before stock's
amplitude envelope ends:

```cpp
bool finished(const Voice& voice, const Shared& shared);   // optional; in the machine namespace
```

The adapter asks after each rendered block. Once it returns true, the adapter
calls `destroy` and frees the voice, and stock retires the note after mixing
the block just rendered, so return true only once the voice renders silence.
The function must be in the namespace that defines `Voice`, where
argument-dependent lookup finds it, and take the voice and the shared state;
one elsewhere or with other arguments is never called. A kit without it behaves exactly as
before. The browser preview models neither the choke nor `finished`.

A kit may also take the tempo:

```cpp
void drum_transport(Voice&, Shared&, opxy::u32 owner, const opxy::Transport&);   // optional; in the machine namespace
```

The adapter calls it before every `render`, after `drum_select` and
`drum_pad`, with the audio clock's advisory tempo, 96-PPQN ticks and play
state, the same [`opxy::Transport`](../../sdk/include/opxy/time/Transport.hpp) sample
engines get. `bpm_x10` is 0 when there is no tempo. As with `finished`,
argument-dependent lookup finds it in the namespace that defines `Voice`; include
`<opxy/time/Transport.hpp>` in the kit's source. It needs no resource: an SDK
without it builds the same source and never calls it, nor does this SDK for a
kit declaring an older version. Keep a fallback for when it is not called or
`bpm_x10` is 0, such as a tempo of the kit's own. The profiling workload passes
120 BPM, playing. The browser preview has no tempo and never calls it.

Kits use the same fixed shared-state and voice-pool rules as synths. Their
code and state are linked once per machine, shared across tracks; voices
still require independent state. Machine code and model data need no file loading when notes or patterns change.

### Stock Drumline's second page

A [`drumline_page` extension](../extensions/drumline-page.md) gives stock's own Drumline
(engine 4) a second page of per-key settings on every Drumline track: a press
of any encoder on the engine page switches to it. The extension declares one to
four parameters and processes each hit's voice; the SDK keeps the page, the
per-key storage, the per-hit latch, FX I and FX II as a `padMix` key's sends,
and step locks. Without one, Drumline is stock's.

#### A kit's tone offsets

Stock's drum voice scales `pitch`, `render`'s last argument, by a tone's offset
([tone pitch](player.md#a-players-tone-pitch)), so a kit that plays at `pitch`
moves with it. A kit that computes its rates from its key instead (a
synthesized kit, a kit of fixed-rate samples) declares
`"resources": {"tonePitch": 1}` and reads the offset
its voice's note took:

```cpp
#include <opxy/drum/Drum.hpp>
#include <opxy/music/Pitch.hpp>
// in render(Voice& voice, Shared& shared, u32 owner, Output, Parameters, Pitch):
const opxy::u32 ratio = opxy::music::semitoneRatioQ16(opxy::tone_offset(owner));  // 65536 is 1.0
// multiply each oscillator's or sample's rate by ratio / 65536
```

- `opxy::tone_offset(owner)`: the semitones, -48..48, of the note the voice
  `owner` is playing, as it started (or took at a legato retune); 0 for a note
  started without one, in a build without a declaring player, on the host and
  in the browser preview (a test may supply its own with
  `opxy::testing::setToneOffsetSource`). It is fixed for the note, so a kit may
  read it once per block, or at the note's first block.
- `opxy::music::semitoneRatioQ16(semitones)`: 2^(semitones/12) in Q16, 4096 at -48 and
  1048576 at +48, within one Q16 unit plus 1 part in 100,000 (about 1 part in
  4,000 at -48).

A kit that uses `pitch` must not apply the offset again. The tone pitch services
(eight hooks and the 1.3 KB) link only with a player declaring `tonePitch`; in a
build without one, a declaring kit's `tone_offset` resolves at link time to a stub
that answers 0, and the kit costs no hooks or memory. On the audio processor
`tone_offset` is one call and a table read, about 10 instructions. A kit that doesn't declare it keeps its code and
build exactly as without it. Declare it before calling `tone_offset`: without the
declaration a device build links the call only when another machine of the
build declares `tonePitch`.

Not verified on a device.
