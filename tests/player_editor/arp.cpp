/// @file Stock Arpeggio clock and order continuity. No device calls or recorded audio.
#include "Host.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>

namespace {
constexpr u32 rates[] = {1920, 1280, 960, 640, 480, 320, 240, 160, 120};

// Ascending order for one root at a time. The device uses the OS order function.
// Keep the cursor observable here, even when the same input pitch is repeated.
struct Ascending : Host {
    u32 octaves = 1;
    u32 bpm10 = 1200;

    Grid begin(const PlayerSettings& p, u32 scale)
    {
        Host::begin(p, scale);
        octaves = 1 + (p.words[2] >> 29);
        return {rates[((p.words[0] >> 8) * 9) >> 23], 1};
    }
    u32 arpResetTicks() const
    {
        return (8 * bpm10 + 24) / 25;
    }
    Result next(u8& pitch, u8& velocity)
    {
        assert(keys == 1);
        pitch = pitches[0] + 12 * (step++ % octaves);
        velocity = velocities[0];
        return Result::Pending;
    }
};

Pattern fastest()
{
    Pattern p = phrase(kArpeggio);
    p.player.words[0] = p.player.words[2] = 0x7fffffff;
    return p;
}

void liveAndStopped(bool live)
{
    Ascending h{};
    h.running = live;
    Pattern p = fastest();
    for (i32 i = 1; i < 4; ++i) {
        assert(!p.phrase.add({480 * i, 240, 60, static_cast<u8>(100 + i), 0, 0}, false));
    }
    p.player.words[6] = 0x40000000;
    p.player.words[7] = 0x7fffffff;
    p.glide = {5, 6789, true};
    h.pattern = p;
    Editor e{};
    const Target t{1, 2, 3, 0};
    auto tap = [&](Result expected) {
        Result reply = e.run(Command::Flatten, t, h, 7);
        if (live) {
            assert(!reply && e.waiting);
            for (u32 n = 0; n < 64 && e.waiting; ++n) {
                e.afterStep(h);
            }
            assert(!e.waiting);
            reply = e.result;
        }
        assert(same(reply, expected));
    };
    tap(Result::Complete);
    assert(!h.pattern.player.enabled && h.pattern.phrase.count == 8);
    assert(h.pattern.glide.value == 483183821 && h.pattern.player.words[7] == 0x7fffffff);
    const u8 expected[] = {60, 72, 84, 96, 60, 72, 84, 96};
    for (i32 i = 0; i < 8; ++i) {
        const auto& n = h.pattern.phrase.notes[i];
        assert(n.pitch == expected[i] && n.position == 480 * (i / 2) + 120 * (i % 2));
        assert(n.length == 60 && n.velocity == 100 + i / 2);
    }
    assert(e.canUndo(t, 7));
    tap(Result::Complete);
    assert(h.pattern == p && h.writes == 2);
}

void glideChecks()
{
    // Compare target-safe integer arithmetic with an independent full-width ratio.
    for (u32 i = 0; i <= 65535; ++i) {
        for (u32 word : {i, i << 15, 0x7fffffffu - i}) {
            assert(Renderer::staticGlide(word) == (9ull * word + 10) / 20);
        }
    }
    Host h{};
    Pattern p = fastest(), out{};
    Renderer r{};
    p.glide = {5, 7139, true};
    assert(!r.render(h, p, out) && out.glide == p.glide); // Arp glide off.
    p.player.words[6] = 0x7fffffff;
    p.glide.available = false;
    assert(!r.render(h, p, out) && out.glide == p.glide);
    p.glide.available = true;
    assert(!r.render(h, p, out) && out.glide.value == 966367641);
    h.highNotes = 100;
    assert(!r.render(h, p, out) && !out.phrase.count && out.glide == p.glide);
    h.highNotes = 0;
    p.player.enabled = 0;
    p.length = 360;
    assert(!r.render(h, p, out) && out.glide == p.glide);
    p.player.enabled = 1;
    for (u32 type : {kHold, kMaestro, 6u}) {
        p.player.type = type;
        assert(!r.render(h, p, out) && out.glide == p.glide);
    }

    p.player.type = kArpeggio;
    h.pattern = p;
    const Target t{1, 2, 3, 0};
    Editor e{};
    h.running = true;
    assert(!e.run(Command::Flatten, t, h, 3) && e.waiting);
    ++h.pattern.glide.value;
    e.afterStep(h);
    assert(!e.waiting && !h.writes && same(e.result, Result::Interrupted));
    h.running = false;
    assert(same(e.run(Command::Flatten, t, h, 3), Result::Complete));
    h.pattern.glide.value = 25;
    assert(same(e.run(Command::Flatten, t, h, 3), Result::Interrupted));
    assert(h.pattern.glide.value == 25 && h.writes == 1);
}

void rests()
{
    Ascending h{};
    Renderer renderer{};
    Pattern p = fastest(), out{};
    auto check = [&](std::initializer_list<u8> pitches) {
        assert(!renderer.render(h, p, out));
        assert(out.phrase.count == pitches.size());
        u32 i = 0;
        for (auto pitch : pitches) {
            assert(out.phrase.notes[i++].pitch == pitch);
        }
    };
    // Two adjacent slow pulses with a 187.5 ms rest and no intervening clock.
    p.player.words[0] = 0x20000000;
    assert(!p.phrase.add({960, 240, 60, 80, 0, 0}, false));
    check({60, 60});

    // A BAR-length substitution plus full quantize leaves 383 or 384 ticks of rest.
    p = fastest();
    p.quantize = 255;
    assert(!p.phrase.add({515, 94, 60, 80, 0, 0}, false));
    p.length = 97;
    check({60, 72});
    assert(out.phrase.notes[1].position == 480 && !out.quantize && out.length == kDefaultGate);
    p.length = 96;
    check({60, 60});

    // This press makes no sound but prevents 100 ms of uninterrupted silence.
    p.quantize = 0;
    p.phrase.notes[1].position = 480;
    assert(!p.phrase.add({201, 30, 62, 90, 0, 0}, false));
    check({60, 72});

    // Start at the only real reset (tick 1800), carrying the order through zero.
    p = fastest();
    p.phrase.notes[0].position = 1800;
    p.phrase.notes[0].length = 360;
    check({72, 84, 60});
    assert(out.phrase.notes[0].position == 0 && out.phrase.notes[2].position == 1800);
    p.phrase.notes[0].length = 90;
    assert(!p.phrase.add({120, 120, 61, 90, 0, 0}, false));
    check({73, 60});

    // Latch bridges the entire rest. A continuous phrase is anchored at zero.
    p.player.words[3] = 0x7fffffff;
    assert(!renderer.render(h, p, out));
    assert(out.phrase.count == 16 && out.phrase.notes[0].pitch == 60 &&
           out.phrase.notes[1].pitch == 73 && out.phrase.notes[15].pitch == 96);
    h.bpm10 = 0;
    assert(!renderer.render(h, p, out));
    p.player.words[3] = 0;
    assert(same(renderer.render(h, p, out), Result::Interrupted));
    p = fastest();
    check({60, 72}); // No tempo needed for a single non-wrapping press.

    // Two long rests. The last press lands after the last pulse and resets loop zero.
    h.bpm10 = 1200;
    p.player.words[0] = 0x40000000;
    p.phrase.notes[0] = {960, 510, 60, 100, 0, 0};
    assert(!p.phrase.add({1860, 180, 61, 90, 0, 0}, false));
    check({61, 60, 72});
}

// Independent pulse-by-pulse reference, without a rounded tick threshold or a skip-ahead.
// A short release preserves the order. A long one only resets it once per new group.
void sweep()
{
    u32 cases = 0;
    Ascending h{};
    Renderer renderer{};
    Pattern out{};
    for (u32 rate = 0; rate < 9; ++rate) {
        for (u32 range = 1; range <= 4; ++range) {
            for (u32 bpm : {480, 751, 1200, 1800, 2200}) {
                h.bpm10 = bpm;
                for (u32 spacing : {480, 960, 1920}) {
                    for (u32 length : {30u, 96u, 120u, 240u, spacing - 10, spacing}) {
                        Pattern p = fastest();
                        p.loop = 7680;
                        p.player.words[0] = ((2 * rate + 1) * (1ull << 30)) / 9;
                        p.player.words[2] = (range - 1) << 29;
                        p.phrase.count = 0;
                        for (u32 t = 0; t < p.loop; t += spacing) {
                            assert(!p.phrase.add({static_cast<i32>(t), length, 60,
                                                  static_cast<u8>(79 + t / spacing), 0, 0}, false));
                        }
                        h.gateTicks = rates[rate] / 2;
                        assert(!renderer.render(h, p, out));
                        u32 count = 0, octave = 0, last = 0;
                        const bool reset = (spacing - length) * 600000ull >= 100ull * bpm * 1920;
                        for (u32 t = 0; t < p.loop; t += rates[rate]) {
                            if (t % spacing >= length) {
                                continue;
                            }
                            if (reset && t / spacing != last) {
                                octave = 0;
                            }
                            last = t / spacing;
                            assert(count < out.phrase.count);
                            const auto& n = out.phrase.notes[count++];
                            assert(n.position == static_cast<i32>(t) && n.pitch == 60 + 12 * octave);
                            assert(n.length == h.gateTicks && n.velocity == 79 + last);
                            octave = (octave + 1) % range;
                        }
                        assert(count == out.phrase.count && !out.player.enabled);
                        ++cases;
                    }
                }
            }
        }
    }
    std::printf("PASS %u ascending arpeggio timing cases\n", cases);
}
/// @brief Check a full-gate ascending root on all stock scales, including fractional
/// clocks. Compare every pulse with an independent rational clock, then undo the print.
void scaleSweep()
{
    struct Scaled : Ascending {
        Grid ratio{};
        Grid begin(const PlayerSettings& p, u32 scale)
        {
            auto interval = Ascending::begin(p, scale).numerator * ratio.numerator;
            gateTicks = (interval + ratio.denominator / 2) / ratio.denominator;
            return {interval, ratio.denominator};
        }
    } h{};
    constexpr Grid scales[] = {{3,1}, {2,1}, {4,3}, {1,1}, {3,4}, {1,2}, {1,3}, {1,4},
                               {1,5}, {1,6}, {1,7}, {1,8}, {1,9}, {1,12}, {1,16}, {1,32}};
    Editor e{};
    Target target{1, 2, 3, 0};
    u32 count = 0, overflow = 0;
    for (u32 scale = 0; scale < 16; ++scale) {
        h.ratio = scales[scale];
        for (u32 rate = 0; rate < 9; ++rate) {
            for (u32 octaves = 1; octaves <= 4; ++octaves) {
                for (u32 loop : {480u, 1440u, 1920u, 3360u}) {
                    Pattern p = phrase(kArpeggio);
                    p.loop = p.phrase.notes[0].length = loop;
                    p.scale = scale;
                    p.player.words[0] = static_cast<u32>(((2ull * rate + 1) << 30) / 9);
                    p.player.words[2] = (octaves - 1) << 29;
                    p.player.words[4] = 0x7fffffff;
                    const double interval = double(rates[rate] * h.ratio.numerator) /
                                            h.ratio.denominator;
                    auto pulse = [&](u32 i) { return static_cast<u32>(interval * i + 0.5); };
                    u32 total = 0;
                    while (pulse(total) < loop) ++total;
                    for (bool live : {false, true}) {
                        ++count;
                        h.running = live;
                        h.pattern = p;
                        const u32 before = h.writes;
                        auto m4 = [&]() {
                            auto reply = e.run(Command::Flatten, target, h, 1);
                            if (!live) return reply;
                            assert(!reply && e.waiting);
                            for (u32 i = 0; e.waiting && i < 64; ++i) e.afterStep(h);
                            assert(!e.waiting);
                            return e.result;
                        };
                        if (total > kCapacity) {
                            assert(same(m4(), Result::Capacity) && h.writes == before &&
                                   h.pattern == p);
                            ++overflow;
                            continue;
                        }
                        assert(same(m4(), Result::Complete) && h.pattern.phrase.count == total);
                        for (u32 i = 0; i < total; ++i) {
                            const auto& n = h.pattern.phrase.notes[i];
                            const u32 next = i + octaves < total ? pulse(i + octaves)
                                                                 : loop + pulse(i % octaves);
                            const u32 gap = next - pulse(i);
                            const u32 gate = pulse(1);
                            assert(n.position == static_cast<i32>(pulse(i)) &&
                                   n.pitch == 60 + 12 * (i % octaves) && n.velocity == 100 &&
                                   n.length == (gap < gate ? gap : gate));
                        }
                        assert(same(m4(), Result::Complete) && h.pattern == p && h.writes == before + 2);
                    }
                }
            }
        }
    }
    std::printf("PASS %u scaled clock cases including %u capacity refusals\n", count, overflow);
}
} // namespace

int main()
{
    liveAndStopped(false);
    liveAndStopped(true);
    glideChecks();
    rests();
    sweep();
    scaleSweep();
}
