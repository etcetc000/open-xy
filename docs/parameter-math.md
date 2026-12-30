# Control arithmetic

`opxy::parameters::NormalizedValue` takes a signed 32-bit word. Negative inputs
clamp to zero. The inclusive maximum D is 2,147,483,647. This convention maps
both control endpoints exactly. It does not change the Q31 audio format.

| Conversion | Rule |
| --- | --- |
| `toQ31()` | Return the clamped word. |
| `toUnit<float>()` or `toUnit<double>()` | Divide by D on hosts and previews. Floating-point rounding can collapse adjacent words. |
| `toPercent()` | Keep the upper 21 position bits, multiply by 100, round to nearest with half up and divide out the 21-bit scale. The maximum displays 100. |
| `to00to99()` | Keep the upper 23 position bits, multiply by 100 and truncate after dividing by 2²³. The maximum displays 99. |
| `toChoice(n)` | For 2–256 choices use `((word >> 16) * n) >> 15`. Return zero otherwise. |
| `EnumStepper::turn(word, n, detents)` | For 2–255 player choices move by signed detents, saturate to the available indices and return the bucket centre. Zero detents or an unsupported count preserve the original raw word. |

## Integer mappings

The caller specifies the unit and an integer scale of 1 to 1,000,000,000
counts per unit. For example, 100 counts per cent makes 3.5 cents equal to
350. A table consists of signed 32-bit counts in nondecreasing order. The
reference conversion rounds each scaled sample to nearest, halves away from
zero. Out-of-range counts fail instead of saturating or wrapping. A very
small span can collapse to one count. Increase the scale if required.

`toRange(low, high)` takes already scaled endpoints. It computes
`low + round((high - low) * word / D)` with the sign applied after rounding
the magnitude. It also supports a descending range. `fromTable(values)`
takes 2–256 uniformly spaced samples. Divide `word * (count - 1)` by D to
obtain the segment and its residual position. Interpolate that segment
with the same rule. Return the last sample at D. The odd divisor precludes
an exact half. The widest intermediate is bounded by
`(2^32 - 1) * D + floor(D / 2)`, which fits a signed 64-bit integer.

## Reference tables

Use `tooling.parameter_math.integer_table(mapping, scale)` with a schema 1
mapping. Linear mappings use two endpoints, anchors use all 3–256 entries
and enum mappings use the separate choice rule. Linear and anchor input
bounds are ±1 billion. Power maps use a maximum of 0–1 billion and exponent
0.01–32 excluding 1. Exponential maps have positive endpoints from 1e-9
through 1 billion. These are input limits. The scaled output must also fit.

Power and exponential curves use up to 256 samples, at most 1 KiB per table.
The reference checks the largest deviation from the chord on each interval
using the point where the derivative equals its slope. The permitted deviation
is 1/256 of the unscaled output span. Rounding samples and interpolating add
at most one output count in total, apart from floating-point evaluation error.
Curves exceeding this budget are rejected. Retain the machine evaluator in
that case. No existing mapping is automatically replaced.

Interpolation uses wide products and shifts and can require compiler helpers.
Use it at control rate and measure before putting it in an audio loop.
No cycle or memory equivalence with a hand-tuned machine is assumed.
