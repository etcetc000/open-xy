// A send effect's faded dry (send_fade.hpp) against a model of stock's audio loop
// (tests/test_send_fade.py). One track at a constant input sends to send 14. Each block,
// as stock 8d510760 does: the requested effect is built once the fade gain is near zero;
// the track mix asks the send's object for its dry level and ramps the track's dry factor
// sample by sample from the last block's to this block's; the send call steps the fade
// gain and ramps the return from the old gain to the new. Two objects take turns:
// - "own dry": an SDK effect declaring a dry level of 0 whose output is its input (an
//   effect that plays its own dry: at full send the track goes wholly through it);
// - "stock": an effect answering unity, as stock's own effects other than delay and reverb
//   do, and stock's absent object. Its own return is left out of the sum: it is additive
//   and stock fades it in and out with the same gain, so only the dry path is under test.
// The sum of the dry and the own-dry effect's return must then equal the input on every
// sample, through every change. Exit 0 when it does; the step that failed otherwise.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "stock.hpp"
#include "send_fade.hpp"

namespace fade = opxy::platform::send_fade;
using opxy::i32;
using opxy::u32;
using opxy::i64;

// Stock's words per track. The object words hold host pointers, so a stock offset of
// 4 a track becomes one pointer a track here.
static const void* objects[16];
static u32 requested[16], current[16];
static i32 gain[16];
opxy::platform::Address opxy::platform::host_stock_address(Address address) {
    if (address >= fade::kObjects && address < fade::kObjects + 64)
        return reinterpret_cast<Address>(&objects[(address - fade::kObjects) / 4]);
    struct { u32 base; void* host; } const maps[] = {
        {fade::kRequested, requested}, {fade::kCurrent, current}, {fade::kGain, gain}};
    for (const auto& m : maps)
        if (address >= m.base && address < m.base + 64)
            return reinterpret_cast<Address>(m.host) + (address - m.base);
    std::abort();
}

namespace {
const u32 kTrack = 14, kOwnDry = 40, kStock = 2, kFrames = 64;
const i32 kInput = 0x40000000;   // the track's constant input, half scale
struct Slot { u32 type; } own_dry = {kOwnDry}, stock_effect = {kStock};
const Slot* object_of(u32 type) { return type == kOwnDry ? &own_dry : &stock_effect; }

struct Run {
    i32 send;
    bool faded;      // the fix: the own-dry object answers send_fade::dry, not its plain level
    i32 dry_target;  // the dry factor the last block reached
    i32 deepest;     // the largest |sum - input| seen
};

i32 ramp(i32 from, i32 to, u32 k) {   // stock's per-sample ramp: (to - from) >> 6 a sample
    const i32 step = opxy::q31::shift_right(opxy::q31::subtract(to, from), 6);
    return opxy::q31::add(from, static_cast<i32>(static_cast<i64>(step) * (k + 1)));
}

i32 answer(const Run& run) {
    const Slot* object = static_cast<const Slot*>(objects[kTrack]);
    if (!object || object->type == kStock) return fade::full;
    return run.faded ? fade::dry(object, 0) : 0;
}

void block(Run& run) {
    // Build the requested effect once the gain is near zero (stock: |gain| <= 0x346dc).
    if (requested[kTrack] != current[kTrack] && (gain[kTrack] < 0 ? -gain[kTrack] : gain[kTrack]) <= 0x346dc) {
        objects[kTrack] = object_of(requested[kTrack]);
        current[kTrack] = requested[kTrack];
    }
    // The track mix: this block's dry factor, 1 - s (1 - d).
    const i32 d = answer(run);
    const i32 target = opxy::q31::subtract(fade::full, opxy::q31::multiply(run.send, opxy::q31::subtract(fade::full, d)));
    // The send call: the gain steps; the return ramps from the old gain to the new.
    const i32 before = gain[kTrack];
    gain[kTrack] = fade::next_gain(before, requested[kTrack] == current[kTrack]);
    const bool own = static_cast<const Slot*>(objects[kTrack])->type == kOwnDry;
    const i32 bus = opxy::q31::multiply(kInput, run.send);
    for (u32 k = 0; k < kFrames; ++k) {
        const i32 dry = opxy::q31::multiply(kInput, ramp(run.dry_target, target, k));
        const i32 wet = own ? opxy::q31::multiply(bus, ramp(before, gain[kTrack], k)) : 0;
        const i32 error = opxy::q31::subtract(opxy::q31::add(dry, wet), kInput);
        const i32 size = error < 0 ? -error : error;
        if (size > run.deepest) run.deepest = size;
    }
    run.dry_target = target;
}

// Settle on `type`, then change to `other` and back, each held for `hold` blocks.
i32 swap(i32 send, bool faded, u32 type, u32 other, u32 hold) {
    for (u32 t = 0; t < 16; ++t) { objects[t] = nullptr; requested[t] = current[t] = 0; gain[t] = 0; }
    objects[kTrack] = object_of(type);
    requested[kTrack] = current[kTrack] = type;
    gain[kTrack] = fade::full;
    Run run = {send, faded, 0, 0};
    run.dry_target = opxy::q31::subtract(fade::full, opxy::q31::multiply(send, opxy::q31::subtract(fade::full, answer(run))));
    for (u32 n = 0; n < 8; ++n) block(run);
    requested[kTrack] = other;
    for (u32 n = 0; n < hold; ++n) block(run);
    requested[kTrack] = type;
    for (u32 n = 0; n < 12; ++n) block(run);
    return run.deepest;
}
}

int main() {
    // Stock's fade, pinned: down from full in 4 blocks, up from zero in 5.
    const i32 down[] = {0x5fffffff, 0x3fffffff, 0x1fffffff, 0};
    const i32 up[] = {0x1fffffff, 0x3ffffffe, 0x5ffffffd, 0x7ffffffc, 0x7fffffff};
    i32 g = fade::full;
    for (i32 want : down) if ((g = fade::next_gain(g, false)) != want) return 1;
    for (i32 want : up) if ((g = fade::next_gain(g, true)) != want) return 2;
    if (fade::next_gain(fade::full, true) != fade::full || fade::next_gain(0, false) != 0) return 3;
    // The faded answer: d at full gain, unity at zero, and halfway between halfway.
    if (fade::follow(0, fade::full) > 1 || fade::follow(0, 0) != fade::full) return 4;
    if (fade::follow(0x20000000, fade::full) - 0x20000000 > 1) return 5;
    if (fade::follow(0, 0x40000000) != 0x40000000) return 6;
    // An object in neither send gets its own level back.
    for (u32 t = 0; t < 16; ++t) objects[t] = nullptr;
    if (fade::dry(&own_dry, 0x1234) != 0x1234) return 7;

    const i32 sends[] = {0x7fffffff, 0x40000000, 0x10000000};
    const i32 tolerance = 1 << 8;   // rounding of the two ramps, about -138 dBFS
    for (i32 send : sends) {
        // Own dry to stock and back, and stock to own dry and back, held long enough to build
        // the other object (20 blocks) or turned back mid-fade (2 blocks: it never builds).
        for (u32 hold : {20u, 2u}) {
            const i32 a = swap(send, true, kOwnDry, kStock, hold), b = swap(send, true, kStock, kOwnDry, hold);
            if (a > tolerance || b > tolerance) {
                std::printf("send %08x hold %u: deepest %d and %d\n", send, hold, a, b);
                return 8;
            }
        }
        // Without the fix the track dips by its send's share of the input during the fade.
        const i32 plain = swap(send, false, kOwnDry, kStock, 20);
        if (plain < opxy::q31::multiply(kInput, send) / 2) {
            std::printf("send %08x: the plain answer dips only %d\n", send, plain);
            return 9;
        }
    }
    return 0;
}
