# Math

For an unsigned phase that wraps once per turn, include
`<opxy/math/Oscillator.hpp>`. The two interpolated functions share a
1,028-byte quarter wave. The parabolic functions require no table.

| Function | Signed result | Maximum absolute error |
| --- | --- | --- |
| `sinQ31` | Q31 | 0.00000471 of full scale |
| `sinQ15` | Q15, truncated toward zero | 1.16 Q15 units |
| `sinParabolicQ31` | Q31 | 0.057 of full scale |
| `sinParabolicQ15` | Q15, truncated toward zero | 0.057 of full scale |

`exp2Q16` in `<opxy/math/Exp.hpp>` takes a signed Q16 exponent and returns
unsigned Q16. Values at or below -16 yield one, and values at or above 16
yield the largest unsigned word. Between them the error is at most one
output unit plus 0.93 ppm. Its 1,028-byte table is independent of the sine
table. The display rotation helpers continue to use their own Q10 values.

See [measured utility costs](../../../../docs/profiling.md#fixed-point-utility-costs).

The SDK maintainers own this public machine interface.
