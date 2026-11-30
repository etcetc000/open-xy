#pragma once
#include "q31.hpp"

namespace opxy { namespace smooth {
// A control word followed through a one-pole, once a block, as stock's synth engines follow
// their continuous knobs. The OP-XY changes a machine's words once a 64-sample block (1.45 ms):
// turns, parameter locks and the LFO, which it adds unsmoothed. Following the word smooths
// those steps. See "Modulation and smoothing" in docs/api.md.

// The share of the remaining distance a word moves each block, in Q31, and stock's use of each.
const i32 fast = 0x1999999a;   // 0.2, about 6.5 ms: Wavetable's position, warp and drift
const i32 medium = 0x0ccccccd; // 0.1, about 13.8 ms: Hardsync's main knob
const i32 slow = 0x07ae147b;   // 0.06, about 23.5 ms: Prism's main knob
// Within this distance of its target (1/1024 of the range), a word takes the target exactly, so
// a held knob reads exactly the host's word and an engine's change test on it comes to rest.
const i32 snap = 1 << 21;

// Zeroed storage takes the first word it follows at once; so does the first word after
// restart(). Call restart() in start() so a note's first block reads the host's words as they
// are, as stock's engines do.
struct Word {
    i32 value;
    bool started;

    void restart() { started = false; }

    // The word to use this block: target is the host's word, share one of the constants above
    // or any Q31 fraction from 0 (excluded) to 1. For a stepped control (a choice, a table
    // index) read the host's word itself instead: stock leaves those unsmoothed.
    i32 glide(i32 target, i32 share) {
        if (!started) {
            started = true;
            value = target;
            return value;
        }
        const i32 distance = q31::subtract(target, value);
        if (distance >= snap || distance <= -snap) value += q31::multiply(distance, share);
        else value = target;
        return value;
    }
};
}} // namespace opxy::smooth
