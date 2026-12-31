# Music

Use `MidiNote::fromNumber` from `<opxy/music/MidiNote.hpp>` to validate a key
before using its pitch class or octave. Middle C is MIDI 60 (C4).
`text::TextBuilder::appendNoteName` accepts a validated note or a raw number.
The raw overload prints `?` for numbers outside 0 through 127.

`music::semitoneRatioQ16` in `<opxy/music/Pitch.hpp>` returns the existing
fixed-point pitch ratio, clamped to four octaves either side of unison.
For stock delay divisions, use `music::fromControl` and `music::sixteenths`
from `<opxy/music/Division.hpp>`.

`music::euclid(steps, pulses, rotation)` in `<opxy/music/Euclid.hpp>` returns
a rhythm mask. Bit zero plays first. For example, `euclid(8, 3)` sets bits
0, 3 and 6. A rotation of two delays those hits to 2, 5 and 0.
Use 1–32 steps, up to one pulse per step and a rotation smaller than the
cycle length. An invalid pattern returns zero. Recompute the mask when a
control changes and test one bit per step.

The SDK maintainers own this public machine interface.
