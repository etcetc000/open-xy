#pragma once

// ROM float's maths functions (SDK 1.32, docs/api.md#rom-float). A machine that includes
// this header must declare "romFloat": 1 in definition.json's resources: only then does its
// build link sqrtf, sinf, logf and log10f, which run in the chip's boot ROM on the device
// (sdk/platform/blackfin/rom_float.s). The browser preview links sdk/host/float_maths.cpp,
// and host builds use the host's own <math.h>; results can differ between the three, in
// edge cases by more than the last bit (docs/api.md#rom-float). The SDK has no <math.h> of
// its own, so a machine's own header of that name is never shadowed.
#if defined(__bfin__) || defined(__wasm__)
extern "C" {
float sqrtf(float x);
float sinf(float x);
float logf(float x);
float log10f(float x);
}
#else
#include <math.h>
#endif
