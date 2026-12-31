#pragma once
#include <opxy/core/Types.hpp>

// The pattern_cc capability: CC 108 to 123 play pattern 1 to 16 on track 1 to 16.
// Stock's control-change handler queues requests on the MIDI task, and the
// controller update pastes them. A value above the track's pattern count is
// ignored, because stock's paste would clamp it to the last pattern instead.
namespace opxy {
namespace platform {
namespace pattern_cc {

// CC 108 is track 1 and CC 123 is track 16; value 1 is pattern 1 and 16 is
// pattern 16. Stock acts on no CC above 107, so it leaves these alone.
const u32 kFirstCc = 108;
const u32 kTracks = 16;
const u32 kPatterns = 16;

// Launch XY settings, stored in user/launchpad.cfg. Launch quantization is in
// 96-per-quarter transport ticks, except off (start at once) and pattern end,
// which waits for the track's current pattern to finish. Bars 2 to 8 wait for
// a 384-tick bar grid; a shorter pattern loops until the grid point.
enum Quantization {
    QuantOff = 0,
    Quant32,
    Quant16,
    Quant8,
    Quant4,
    Quant2,
    QuantBar,
    Quant2Bars,
    Quant3Bars,
    Quant4Bars,
    Quant5Bars,
    Quant6Bars,
    Quant7Bars,
    Quant8Bars,
    QuantPatternEnd,
    QuantizationChoices,
};
inline u32 quantumTicks(u32 quantization)
{
    switch (quantization) {
        case Quant32:
            return 12;
        case Quant16:
            return 24;
        case Quant8:
            return 48;
        case Quant4:
            return 96;
        case Quant2:
            return 192;
        case QuantBar:
            return 384;
        case Quant2Bars:
            return 384 * 2;
        case Quant3Bars:
            return 384 * 3;
        case Quant4Bars:
            return 384 * 4;
        case Quant5Bars:
            return 384 * 5;
        case Quant6Bars:
            return 384 * 6;
        case Quant7Bars:
            return 384 * 7;
        case Quant8Bars:
            return 384 * 8;
        default:
            return 0;
    }
}
inline bool validQuantization(u32 quantization)
{
    return quantization < QuantizationChoices;
}
// Config versions 3 to 10 stored pattern end as 7; bars 2 to 8 took that
// value in version 11, so old files map 7 to kQuantPatternEnd.
inline u32 savedQuantization(u32 version, u32 value)
{
    if (version < 11 && value == 7) {
        return QuantPatternEnd;
    }
    return value;
}
// The next grid line after a tick (strictly after it), or 0 for off or pattern end.
inline u32 nextTick(u32 tick, u32 quantum)
{
    if (!quantum) {
        return 0;
    }
    return (tick / quantum + 1u) * quantum;
}

// Keys mode: root pitch class 0..11 (C..B). Scale: chromatic, major, minor,
// the Brain mode names (dorian, phrygian, lydian, mixolydian, locrian), or
// custom. Custom keeps a saved 12-note mask relative to the root. Brain is
// one separate setting that replaces both root and scale. Value 3 was the old
// saved Brain scale and is migrated to the Brain setting.
enum Root {
    RootChoices = 12,
};
enum Scale {
    ScaleChromatic = 0,
    ScaleMajor = 1,
    ScaleMinor = 2,
    ScaleBrain = 3,
    ScaleDorian = 4,
    ScalePhrygian = 5,
    ScaleLydian = 6,
    ScaleMixo = 7,
    ScaleLocrian = 8,
    ScaleCustom = 9,
    ScaleChoices = 10,
};
inline bool validRoot(u32 root)
{
    return root < RootChoices;
}
inline bool validScale(u32 scale)
{
    return scale < ScaleChoices && scale != ScaleBrain;
}
const u32 kScaleCustomAll = 0x0fffu;
// Pitch-class mask relative to the root (bit 0 = root), or 0 for chromatic,
// brain and custom (brain resolves from the stock triple; custom uses its own
// saved mask).
inline u32 scaleMask(u32 scale)
{
    switch (scale) {
        case ScaleMajor:
            return 0x0ab5u;
        case ScaleMinor:
            return 0x05adu;
        case ScaleDorian:
            return 0x06adu;
        case ScalePhrygian:
            return 0x05abu;
        case ScaleLydian:
            return 0x0ad5u;
        case ScaleMixo:
            return 0x06b5u;
        case ScaleLocrian:
            return 0x056bu;
        default:
            return 0;
    }
}

/// What a message or pad asks for: a track from 0 to 15 and a pattern from 0 to 15.
struct Request {
    /// @brief Track index (0 to 15).
    u32 track;
    /// @brief Pattern index (0 to 15).
    u32 index;
};

// The request a message makes, or false for one this capability does not take:
// a number outside 108 to 123, value 0, or a value above the 16 patterns.
inline bool requestFor(u32 number, u32 value, Request& out)
{
    if (number < kFirstCc || number >= kFirstCc + kTracks) {
        return false;
    }
    if (!value || value > kPatterns) {
        return false;
    }
    out.track = number - kFirstCc;
    out.index = value - 1;
    return true;
}

// Whether the track holds the pattern. A value above its count is ignored: the
// paste would not refuse it, it would clamp to the last pattern.
inline bool holds(u32 index, u32 count)
{
    return index < count;
}

// A track's saved scene pattern index after deleting one pattern from a track
// that held `stored` patterns. Patterns after the deleted slot shift down one;
// a reference to the deleted slot follows the next pattern, or the last
// remaining pattern when the deleted slot was last. stored 1 keeps the slot.
inline u32 patternAfterDelete(u32 pattern, u32 deleted, u32 stored)
{
    if (stored <= 1 || deleted >= stored) {
        return pattern;
    }
    const u32 remaining = stored - 1;
    if (pattern > deleted && pattern < stored) {
        return pattern - 1;
    }
    if (pattern == deleted) {
        return deleted < remaining ? deleted : remaining - 1;
    }
    if (pattern >= stored) {
        return remaining - 1;
    }
    return pattern;
}

// Pattern length is stored in steps at the record's first byte, 16 steps per
// bar. Bars are 1 to 8.
const u32 kPatternBars = 8;
const u32 kPatternStepsPerBar = 16;
inline bool validPatternBars(u32 bars)
{
    return bars >= 1 && bars <= kPatternBars;
}
inline u32 patternLengthSteps(u32 bars)
{
    return bars * kPatternStepsPerBar;
}

// Scene mode order: descending starts scene 1 at the top-left (default), and
// ascending starts scene 1 at the bottom-left. Saved in user/launchpad.cfg.
enum SceneOrder {
    SceneDescending = 0,
    SceneAscending = 1,
    SceneOrderChoices = 2,
};
inline bool validSceneOrder(u32 value)
{
    return value < SceneOrderChoices;
}

// Legacy instrument Keys layout values, kept for compatibility. Keys mode
// always starts on the keys page (hybrid 6x6 grid); expanded view only appears
// after pressing Keys a second time while in Keys mode on an instrument track.
enum KeyMode {
    KeyModeExpanded = 0,
    KeyModeKeysPage = 1,
    KeyModeChoices = 2,
};
inline bool validKeyMode(u32 value)
{
    return value < KeyModeChoices;
}
// The saved Keys layout value is legacy and never selects expanded view: every
// config version loads on the keys page.
inline u8 savedKeyMode(u32, u8)
{
    return KeyModeKeysPage;
}
// A project companion's open-xy.launchpad key/scale (version 1): a root
// 0..11, a scale without the old Brain value, Brain on/off, and a custom mask
// with the root bit on.
inline bool validProjectKeyScale(u32 root, u32 scale, u32 brain, u32 mask)
{
    return validRoot(root) && validScale(scale) && brain <= 1u && mask <= kScaleCustomAll &&
           (mask & 1u);
}

// Launch XY: on, MIDI notes and CC 108 to 123 launch patterns, quantized by the
// selected division. Scene selection has its own launch quantization. Off, MIDI
// behaves as stock. Default on, 1/32 note for both.
void ensureSettings();
bool enabled();
void setEnabled(bool on);
u32 quantization();
void setQuantization(u32 value);
// Length in bars (1..8) that a newly created pattern starts with.
u32 newPatternLength();
void setNewPatternLength(u32 bars);
// Legacy default Keys layout API: always returns the keys page; the setter
// does nothing.
u32 defaultKeyMode();
void setDefaultKeyMode(u32 value);
u32 sceneQuantization();
void setSceneQuantization(u32 value);
u32 rootNote();
void setRootNote(u32 value);
u32 scale();
void setScale(u32 value);
// Custom scale: a 12-bit mask relative to the root, with bit 0 (root) always
// kept on. The default is all 12 notes.
u32 customMask();
void setCustomMask(u32 value);
// Select the custom scale with a root and relative mask in one save.
void setCustomKey(u32 root, u32 mask);
// Seven custom scale save slots. custom_scale_slot returns 0 when the slot is
// empty, else its 12-bit mask with bit 0 on. save_custom_scale_slot stores a
// mask in a slot. set_custom_scale selects custom with a mask and turns Brain
// off in one save, keeping the current root.
const u32 kCustomScaleSlots = 7;
u32 customScaleSlot(u32 slot);
bool saveCustomScaleSlot(u32 slot, u32 mask);
// Clear a saved slot and save the config; false when the slot is empty.
bool deleteCustomScaleSlot(u32 slot);
void setCustomScale(u32 mask);
// Long press time: short 150 ms, medium 250 ms, long 350 ms (default).
enum LongPress {
    LongPressShort = 0,
    LongPressMedium = 1,
    LongPressLong = 2,
    LongPressChoices = 3,
};
inline bool validLongPress(u32 choice)
{
    return choice < LongPressChoices;
}
inline u32 longPressUs(u32 choice)
{
    switch (choice) {
        case LongPressShort:
            return 150000u;
        case LongPressMedium:
            return 250000u;
        default:
            return 350000u;
    }
}
u32 longPress();
void setLongPress(u32 choice);
bool brain();
void setBrain(bool on);
u32 sceneOrder();
void setSceneOrder(u32 value);
// Auto Capture Settings (default off): when modulating to a stored snapshot
// from live parameters that are not already saved in that bank and an empty
// slot exists, save the starting live settings to the next empty snapshot.
bool autoCapture();
void setAutoCapture(bool on);
// Track 11 Keys page mode: regular isomorphic key grid (default) or the drum
// sample box. Saved in user/launchpad.cfg and per project.
enum Track11Mode {
    Track11ModeKeys = 0,
    Track11ModeDrums = 1,
    Track11ModeChoices = 2,
};
inline bool validTrack11Mode(u32 value)
{
    return value < Track11ModeChoices;
}
u32 track11Mode();
void setTrack11Mode(u32 value);
// Per-project settings: reset copies the saved config defaults into the live
// settings; set changes them without rewriting user/launchpad.cfg.
// project_state fills kProjectStateWords words: root, scale, brain, custom
// mask, quantization, scene quantization, new pattern bars, scene order, long
// press, auto capture, track 11 mode, enabled, custom slot valid bits and the
// seven custom scale masks. project_set_state applies a validated array
// without saving the config.
const u32 kProjectStateWords = 20;
void projectDefaults();
u32 projectState(u32* out);
void projectSet(u32 root, u32 scale, u32 brain, u32 mask);
void projectSetState(const u32* values);

// The track's pattern count, or 0 without a loaded project.
u32 patternCount(u32 track);

// A pattern's length in bars (1..8), or 0 for an invalid track or pattern.
u32 patternBars(u32 track, u32 pattern);

// Whether an existing pattern holds no notes.
bool patternEmpty(u32 track, u32 pattern);

// The active bar (1..8) of the track's current pattern while playing, or 0
// while stopped or unavailable.
u32 patternPlayingBar(u32 track);

// The playing step (0..15) inside the active bar of the track's current
// pattern while playing, or 0xffffffff while stopped or unavailable.
u32 patternPlayingStep(u32 track);

// Pattern ticks left until the track's current playing pattern loops (480 per
// step), or 0 while stopped or unavailable. Snapshot transitions use this to
// finish by the end of the playing pattern.
u32 patternRemainingTicks(u32 track);

// The pattern queued for a track as index + 1, or 0 when none waits.
u32 queued(u32 track);

// The scene queued to launch as index + 1, or 0 when none waits.
u32 queuedScene();

// The song slot queued to cue as index + 1, or 0 when none waits.
u32 queuedSong();

// Queue creating the next pattern on a track and launching it (MIDI task).
void queueCreate(u32 track);

// Queue setting one pattern's length in bars, 1 to 8 (MIDI task).
void queueLength(u32 track, u32 pattern, u32 bars);

// Queue doubling one pattern whose loop is 4 bars or less: its notes, step
// locks and step masks in bars 1..N are copied into bars N+1..2N, the length
// becomes 2N bars (MIDI task). Bars over 4 are refused.
void queueDouble(u32 track, u32 pattern);

// Clamp any pattern edit page that points past the pattern's bar count back
// into the loop, following the bar that plays on the current pattern while
// the transport runs. Used after a length change from any source so stock's
// sequencer view never shows an empty page while the loop sounds.
void repairEditPages();

// Queue copying a pattern into an existing empty slot or the next slot.
void queueCopy(u32 track, u32 source, u32 target);

// Queue deleting a pattern. Later patterns on the track shift down, the count
// drops by one, and saved scene slots follow the same shift. The last pattern
// on a track is emptied instead of removed so a track always holds one.
void queueDelete(u32 track, u32 pattern);

// A control change arrived (MIDI task). Queues a launch and returns at once.
void controlChange(u32 number, u32 value);

// A scene pad was pressed (MIDI task). Queues selecting that scene; the
// controller update applies the scene launch quantization.
void queueScene(u32 scene);

// A song slot was tapped (MIDI task). Queues cueing that slot; the controller
// update applies the scene launch quantization.
void queueSong(u32 slot);

// One controller update (controller path). Schedules and pastes launches,
// scene selections and song cues whose quantization boundary arrived.
void controllerUpdate(u32 controller);

} // namespace pattern_cc
} // namespace platform
} // namespace opxy
