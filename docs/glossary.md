# OP-XY glossary

See the [hardware tables](hardware/README.md) for IDs and confidence.

| Panel or guide term | Meaning in the SDK |
| --- | --- |
| Main modes | Instrument, auxiliary, arrange and mix select the working context. |
| Instrument track | One of eight instruments. Panel buttons 1–8 correspond to firmware indices 0–7. Use `InstrumentTrack`. |
| Auxiliary track | An `AuxTrack` with a role such as Brain, punch-in FX, external MIDI, external CV, external audio, tape, FX I or FX II. |
| Brain | Auxiliary track that changes notes before instruments play them. |
| Punch-in FX | Performance effects on `AuxTrack::Id::PunchInFx`. |
| Module | M1–M4 select engine, envelopes, filter and LFO pages on an instrument. `Module::M1` is the first module. |
| Encoder | One of four knobs in dark gray, mid gray, light gray and white order. `Encoder::White` is the rightmost. |
| Engine | The sound generator or sampler on M1. Stock one shot synth sampler, drum sampler and multisampler have distinct `StockEngine` values. |
| Envelopes | Attack, decay, sustain and release for the amp or filter. Stock reads amp release in reverse. |
| Filter | The M3 controls for cutoff, resonance, envelope amount and key amount. |
| LFO | Low-frequency oscillator. A shared LFO can be requested through track control. |
| Player | A note transformer such as Arpeggio, Maestro or Hold. A step here is one player clock tick. |
| Parameter lock | A value stored for one sequencer step. A lock overrides a live overlay. |
| Step component | Behaviour attached to a sequencer step, such as a conditional trigger. |
| Pattern, scene, song, project | A pattern contains steps. Scenes group pattern choices. Songs arrange scenes. A project stores the arrangement and its settings. |
| Sends | Routes to FX I, FX II, tape and aux out. The two FX knobs are `TrackParameter::FxISend` and `FxIISend`. |
| Shift | The modifier for additional actions or controls. Middle C is C4, MIDI note 60. |

## SDK terms

| Term | Meaning |
| --- | --- |
| Machine | A contributed synth, drum, sample engine, effect or player with its own definition and callbacks. |
| Track control | A GUI-side callback that reads track words and can request changes to instrument tracks. |
| Track stage | Processing applied to the mixed output of one track. |
| Alternate control | An additional parameter chosen for an existing encoder position. |
| Shift row | Extra controls reached while holding Shift. |
| Retained frame | Slots for shapes, text and transforms that update an existing screen. |
| Extension | A separately packaged change to device behaviour that requests capabilities. |
| Capability | A declared permission or feature provided by the SDK to an extension. |
| Service | Shared platform code included when a selected machine or extension needs it. |
| Normalized value | A control position in the closed unit interval, before mapping to a physical quantity. |
| Q31 | Signed fixed point with 31 fractional bits. A normalized word treats the largest positive value as the top control position. |
