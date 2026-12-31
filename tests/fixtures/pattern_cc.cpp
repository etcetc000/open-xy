// Host test of the pattern_cc capability's pure part (pattern_cc.hpp): which
// messages it takes, which track and pattern each names, and when a pattern the
// track does not hold is ignored.
#include <cstdio>
#include <cstdlib>
#include "PatternCc.hpp"

using namespace opxy;
namespace pc = opxy::platform::pattern_cc;

namespace {
void require(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}

pc::Request request(u32 number, u32 value, bool expected, const char* message) {
    pc::Request out = {0xffffffff, 0xffffffff};
    require(pc::requestFor(number, value, out) == expected, message);
    return out;
}
}

int main() {
    require(pc::kFirstCc == 108 && pc::kTracks == 16 && pc::kPatterns == 16, "the range moved");
    // The ends of the range: 108 is track 1 and 123 is track 16.
    pc::Request first = request(108, 1, true, "CC 108 value 1");
    require(first.track == 0 && first.index == 0, "CC 108 value 1 is not track 1 pattern 1");
    pc::Request last = request(123, 16, true, "CC 123 value 16");
    require(last.track == 15 && last.index == 15, "CC 123 value 16 is not track 16 pattern 16");
    // A number outside the range takes nothing, and leaves the request alone.
    require(request(107, 5, false, "CC 107 was taken").index == 0xffffffff, "CC 107 wrote a request");
    require(request(124, 5, false, "CC 124 was taken").index == 0xffffffff, "CC 124 wrote a request");
    require(request(0, 5, false, "CC 0 was taken").index == 0xffffffff, "CC 0 wrote a request");
    // Value 0 does nothing, and a value above the 16 patterns takes nothing.
    request(108, 0, false, "value 0 was taken");
    request(120, 17, false, "value 17 was taken");
    request(120, 127, false, "value 127 was taken");
    // Every number of the range maps to its own track, in order.
    for (u32 track = 0; track < pc::kTracks; ++track) {
        pc::Request row = request(pc::kFirstCc + track, 1, true, "a track of the range was refused");
        require(row.track == track, "a CC number named the wrong track");
    }
    // Every value of the range maps to its own pattern, in order.
    for (u32 value = 1; value <= pc::kPatterns; ++value) {
        pc::Request row = request(112, value, true, "a value of the range was refused");
        require(row.index == value - 1, "a value named the wrong pattern");
    }
    // A pattern the track holds is pasted; one above its count is ignored.
    require(pc::holds(0, 1), "the first of one pattern was ignored");
    require(pc::holds(2, 3), "the last of three patterns was ignored");
    require(!pc::holds(3, 3), "a pattern above three was taken");
    require(!pc::holds(15, 3), "a pattern far above the count was taken");
    require(!pc::holds(0, 0), "a pattern on an empty track was taken");
    // Launch quantization divisions in 96-per-quarter ticks, and the next
    // grid line strictly after a tick.
    require(pc::QuantizationChoices == 15, "the quantization choices moved");
    require(pc::quantumTicks(pc::QuantOff) == 0, "off is not immediate");
    require(pc::quantumTicks(pc::Quant32) == 12, "1/32 is not 12 ticks");
    require(pc::quantumTicks(pc::Quant16) == 24, "1/16 is not 24 ticks");
    require(pc::quantumTicks(pc::Quant8) == 48, "1/8 is not 48 ticks");
    require(pc::quantumTicks(pc::Quant4) == 96, "1/4 is not 96 ticks");
    require(pc::quantumTicks(pc::Quant2) == 192, "1/2 is not 192 ticks");
    require(pc::quantumTicks(pc::QuantBar) == 384, "1 bar is not 384 ticks");
    require(pc::quantumTicks(pc::Quant2Bars) == 768, "2 bars is not 768 ticks");
    require(pc::quantumTicks(pc::Quant3Bars) == 1152, "3 bars is not 1152 ticks");
    require(pc::quantumTicks(pc::Quant4Bars) == 1536, "4 bars is not 1536 ticks");
    require(pc::quantumTicks(pc::Quant5Bars) == 1920, "5 bars is not 1920 ticks");
    require(pc::quantumTicks(pc::Quant6Bars) == 2304, "6 bars is not 2304 ticks");
    require(pc::quantumTicks(pc::Quant7Bars) == 2688, "7 bars is not 2688 ticks");
    require(pc::quantumTicks(pc::Quant8Bars) == 3072, "8 bars is not 3072 ticks");
    require(pc::quantumTicks(pc::QuantPatternEnd) == 0, "pattern end is not special");
    require(pc::validQuantization(pc::QuantPatternEnd), "pattern end was refused");
    require(pc::validQuantization(pc::Quant8Bars), "8 bars was refused");
    require(!pc::validQuantization(pc::QuantizationChoices), "a choice above the range was taken");
    require(pc::validQuantization(pc::QuantOff), "off was refused");
    // Old config files stored pattern end as 7; bars 2 to 8 now use 7 to 13.
    require(pc::savedQuantization(10, 7) == pc::QuantPatternEnd &&
            pc::savedQuantization(11, 7) == pc::Quant2Bars &&
            pc::savedQuantization(11, pc::QuantPatternEnd) == pc::QuantPatternEnd,
            "quantization version mapping is wrong");
    // Long press times: short 150 ms, medium 250 ms, long 350 ms.
    require(pc::LongPressChoices == 3 && pc::validLongPress(pc::LongPressShort) &&
            pc::validLongPress(pc::LongPressMedium) &&
            pc::validLongPress(pc::LongPressLong) &&
            !pc::validLongPress(pc::LongPressChoices),
            "long press choices moved");
    require(pc::longPressUs(pc::LongPressShort) == 150000u &&
            pc::longPressUs(pc::LongPressMedium) == 250000u &&
            pc::longPressUs(pc::LongPressLong) == 350000u,
            "long press times moved");
    require(pc::RootChoices == 12 && pc::validRoot(11) && !pc::validRoot(12),
            "root choices moved");
    require(pc::ScaleChoices == 10 && !pc::validScale(pc::ScaleBrain) &&
            pc::validScale(pc::ScaleLocrian) &&
            pc::validScale(pc::ScaleCustom), "scale choices moved");
    require(!pc::validScale(pc::ScaleChoices), "a scale above the range was taken");
    // Old saved scale values keep their meanings; the Brain mode names have
    // their seven-note masks and chromatic/brain have no fixed mask.
    require(pc::ScaleChromatic == 0 && pc::ScaleMajor == 1 &&
            pc::ScaleMinor == 2 && pc::ScaleBrain == 3, "saved scale values moved");
    require(pc::scaleMask(pc::ScaleChromatic) == 0 && pc::scaleMask(pc::ScaleBrain) == 0 &&
            pc::scaleMask(pc::ScaleCustom) == 0,
            "chromatic, brain or custom has a fixed mask");
    require(pc::scaleMask(pc::ScaleMajor) == 0x0ab5u &&
            pc::scaleMask(pc::ScaleMinor) == 0x05adu, "major or minor mask moved");
    require(pc::scaleMask(pc::ScaleDorian) == 0x06adu &&
            pc::scaleMask(pc::ScalePhrygian) == 0x05abu &&
            pc::scaleMask(pc::ScaleLydian) == 0x0ad5u &&
            pc::scaleMask(pc::ScaleMixo) == 0x06b5u &&
            pc::scaleMask(pc::ScaleLocrian) == 0x056bu, "a Brain mode mask is wrong");
    require(pc::nextTick(0, 12) == 12, "tick 0 did not wait for the next 1/32");
    require(pc::nextTick(95, 96) == 96, "tick 95 did not wait for 1/4 at 96");
    require(pc::nextTick(96, 96) == 192, "tick 96 did not wait for the next 1/4");
    require(pc::nextTick(383, 384) == 384, "tick 383 did not wait for the next bar");
    require(pc::nextTick(100, 0) == 0, "pattern end made a tick target");
    // Pattern length: 1 to 8 bars, 16 steps per bar.
    require(pc::kPatternBars == 8 && pc::validPatternBars(1) &&
            pc::validPatternBars(4) && pc::validPatternBars(8) &&
            !pc::validPatternBars(0) && !pc::validPatternBars(9),
            "pattern bar range is wrong");
    require(pc::patternLengthSteps(1) == 16 && pc::patternLengthSteps(4) == 64 &&
            pc::patternLengthSteps(8) == 128,
            "pattern length steps are wrong");
    // Legacy Keys layout values: expanded view (0) and keys page (1) stay
    // valid for compatibility, but every config loads on the keys page.
    require(pc::KeyModeExpanded == 0 && pc::KeyModeKeysPage == 1 &&
            pc::validKeyMode(pc::KeyModeExpanded) &&
            pc::validKeyMode(pc::KeyModeKeysPage) &&
            !pc::validKeyMode(pc::KeyModeChoices),
            "legacy Keys layout range is wrong");
    require(pc::savedKeyMode(8, pc::KeyModeExpanded) == pc::KeyModeKeysPage,
            "a version 8 config did not default to the keys page");
    require(pc::savedKeyMode(8, pc::KeyModeKeysPage) == pc::KeyModeKeysPage,
            "a version 8 config lost the keys page");
    require(pc::savedKeyMode(9, pc::KeyModeExpanded) == pc::KeyModeKeysPage,
            "a version 9 config selected expanded view as the default");
    require(pc::savedKeyMode(9, pc::KeyModeKeysPage) == pc::KeyModeKeysPage,
            "a version 9 config lost the keys page");
    require(pc::kCustomScaleSlots == 7, "custom scale slot count moved");
    // A project companion's key and scale must be in range.
    require(pc::validProjectKeyScale(11, pc::ScaleMajor, 0, 0x0fff),
            "a valid project key/scale was refused");
    require(pc::validProjectKeyScale(0, pc::ScaleCustom, 1, 0x0ab5),
            "a valid custom/Brain project key/scale was refused");
    require(!pc::validProjectKeyScale(12, pc::ScaleMajor, 0, 0x0fff),
            "a project root above 11 was taken");
    require(!pc::validProjectKeyScale(0, pc::ScaleBrain, 0, 0x0fff),
            "the old Brain scale value was taken as a project scale");
    require(!pc::validProjectKeyScale(0, pc::ScaleMajor, 2, 0x0fff),
            "a project Brain flag above 1 was taken");
    require(!pc::validProjectKeyScale(0, pc::ScaleMajor, 0, 0x0ffe) &&
            !pc::validProjectKeyScale(0, pc::ScaleMajor, 0, 0x1000),
            "a project custom mask without the root bit or above 12 bits was taken");
    // Scene order setting: descending (default) and ascending only.
    require(pc::validSceneOrder(pc::SceneDescending) &&
            pc::validSceneOrder(pc::SceneAscending) &&
            !pc::validSceneOrder(pc::SceneOrderChoices),
            "scene order range is wrong");
    require(pc::SceneDescending == 0 && pc::SceneAscending == 1,
            "scene order values moved");
    // Pattern deletion remaps scene references: references before the deleted
    // slot stay, later ones shift down, the deleted slot follows the next
    // pattern (or the last remaining one), and a single remaining pattern is
    // kept.
    require(pc::patternAfterDelete(0, 1, 3) == 0, "earlier scene ref moved");
    require(pc::patternAfterDelete(1, 1, 3) == 1, "deleted scene ref did not follow next");
    require(pc::patternAfterDelete(2, 1, 3) == 1, "later scene ref did not shift");
    require(pc::patternAfterDelete(4, 1, 3) == 1, "out-of-range scene ref did not follow last");
    require(pc::patternAfterDelete(2, 2, 3) == 1, "last deleted scene ref did not follow previous");
    require(pc::patternAfterDelete(0, 0, 1) == 0, "single remaining pattern moved");
    std::printf("ok\n");
    return 0;
}
