# Noise

Include `<opxy/dsp/Noise.hpp>`. Store one generator per independent stream.
All arithmetic is deterministic modulo 2^32. Each sample advances the state
once. A note restart only resets the stream if the caller resets it.

- `XorShift32{seed}` uses shifts 13, 17 and 5. Seed zero stays zero.
- `Lcg32{seed}` uses multiplier 1664525 and increment 1013904223.
- `WhiteNoise{}` uses the same xorshift sequence starting at seed one.

`nextQ31()` interprets the entire output as a signed word. `nextQ15()`
uses its signed top 16 bits. Both recurrences expose `nextU32()`. Map
that word with `highQ15Offset` for a 15-bit output centered at zero.
These mappings are exact and have different amplitudes.

See [measured utility costs](../../../../docs/profiling.md#fixed-point-utility-costs).

The SDK maintainers own this public machine interface.
