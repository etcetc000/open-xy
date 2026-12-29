// Exercise the real release and repeat helpers without calling firmware.
#include "StockRelease.hpp"
#include "StockRepeat.hpp"
#include <cassert>

int main()
{
    using namespace opxy::stock_drumline;
    assert(log2Q8(kLoopLevel) == kFloorLevel);
    for (i32 level = kFloorLevel + 1; level < 8192 - 64; ++level) {
        for (i32 peak = level + 64; peak < 8192; peak += 41) {
            for (u32 blocks = 0; blocks < 32768; blocks = blocks * 2 + 1) {
                const u32 n = (level - kFloorLevel) * (blocks ? blocks : 1);
                const u32 d = peak - level;
                const u32 original = (n / d) * 64 + ((n % d) * 64) / d;
                assert(remainingSamples(level, peak, blocks) == original);
            }
        }
    }
    Voice voice{};
    voice.peakAt = voice.measured = voice.division = voice.sound = voice.exact = 7;
    restartTempo(&voice);
    assert(!voice.peakAt && !voice.measured && !voice.division && !voice.sound && !voice.exact);
    remember(42, 5512);
    voice.words[kLevelWordA] = 0x40000000;
    assert(tempoRehit(&voice, 1200, 42, true, 0, c4Increment) == -1);
    assert(voice.exact && voice.measured == 5512);
    assert(tempoRehit(&voice, 1200, 43, false, 0, c4Increment) == -1);
    assert(!voice.exact);
    assert(periodOf(4, 1200) == 5512 * 256 + 128);
    assert(periodOf(4, 600) == 11025 * 256);

    voice.release = released;
    voice.releaseOrder = ++latestRelease;
    constexpr i32 frames = opxy::block_frames;
    constexpr i32 fade = releaseHoldFade * frames;
    constexpr i32 end = releaseHoldBlocks * frames;
    for (i32 block = 0; block < releaseHoldBlocks; ++block) {
        assert(holding(&voice));
        i32 output[frames];
        for (i32 i = 0; i < frames; ++i) output[i] = 17 - i;
        addHold(&voice, output);
        for (i32 i = 0; i < frames; ++i) {
            const i32 at = block * frames + i;
            const i32 k = at < fade ? at : end - at < fade ? end - at : fade;
            const i32 level = (releaseHoldLevel * k) / fade;
            assert(output[i] == 17 - i + (i & 1 ? -level : level));
        }
    }
    assert(!holding(&voice));
    ++latestRelease;
    voice.hold = 8;
    i32 output[frames] = {};
    addHold(&voice, output);
    assert(voice.hold == releaseHoldBlocks - 7);
    assert(output[0] == releaseHoldLevel / 8);
}
