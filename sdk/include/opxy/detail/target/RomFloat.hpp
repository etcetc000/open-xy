#pragma once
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
