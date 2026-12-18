# OP-XY hardware reference

These tables describe OS 1.2.1. The [glossary](../glossary.md) relates the
panel labels to SDK names. The source for each row records the OS version,
confidence and evidence. Verified rows cite a documented contract. Observed
rows reflect an implementation or panel observation. Inferred rows follow
from other evidence. Unknown words carry no general-purpose parameter name.

| Topic | What to look up |
| --- | --- |
| [Tracks](tracks.md) | Firmware index, instrument button and auxiliary role |
| [Track words](track_parameters.md) | Known controls, lock slots and SDK reservations |
| [Keys](keys.md) and [encoders](encoders.md) | Panel buttons, clicks and knob positions |
| [Stock engines](stock_engines.md) | Engine and page IDs, reserved catalog names |
| [Timing](timing.md) and [divisions](divisions.md) | Tick domains and musical lengths |
| [Audio](audio_format.md) and [limits](limits.md) | Sample rate, gain staging and memory budgets |

## Track numbers

`InstrumentTrack::fromNumber(1)` describes the first button.
`Track::fromFirmwareIndex(0)` describes the same track. Check the optional before
reading its value. The same rule applies to `TrackWord::fromIndex`.

```cpp
#include <opxy/hardware/Track.hpp>
#include <opxy/hardware/TrackParameter.hpp>

constexpr bool canReadCutoff(opxy::u32 index)
{
    using namespace opxy::hardware;
    const auto track = Track::fromFirmwareIndex(index);
    return track && track.value().isInstrument() &&
           info(TrackParameter::FilterCutoff).confidence == Confidence::Verified;
}
```

M1 is module 1 but key code 6. The white encoder is position 3. Use
`hardware::Module`, `hardware::Key` and `hardware::Encoder` for the distinct
domains. `hardware::StockEngine` and `hardware::StockPage` distinguish a sound
engine from its editor. The drum sampler is engine 3 on page 7.

## Audio and timing

Include `opxy/hardware/audio_format.hpp` for `hardware::kSampleRate`,
`hardware::kBlockFrames` and `hardware::kBlockRateMilliHz`. The last rounds
the exact block rate to the nearest millihertz. The player cadence is derived
from stock code and still needs hardware timing. `time::Tempo` takes tenths of
a BPM and reports zero as unavailable. `time::Ticks96` wraps like the transport.
Use `music::fromControl` and `music::sixteenths` for delay values.

## Contributing a fact

1. Edit the corresponding JSON file in `profiles/opxy-1.2.1/knowledge/`.
   Supply the name, value, confidence, provenance, description and OS version.
   Cite an ABI heading or a source line. Keep unconfirmed words unnamed.
2. Run `python -m tooling.knowledge --write` and inspect the diff. The command
   regenerates the public tables, reference pages and browser and Python constants.
3. Run `python -m tooling.knowledge` and `python sdk.py check`. A native build
   also checks freshness. Commit inputs and generated files together. For a
   new OS, follow [porting](../porting.md) before carrying evidence forward.
