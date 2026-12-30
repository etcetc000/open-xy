// The pattern_cc capability (docs/extensions.md#patterns-on-midi-cc): a MIDI
// control change selects a pattern on a track, so any controller that can send a
// CC can call any existing pattern.
//
// The hook runs on the MIDI task, and stock's paste is a project edit, so the
// hook only leaves a request in a bounded ring and the paste runs from the
// controller update, where stock runs the same paste. The controller update also
// holds the Launch XY settings and waits for the selected launch quantization
// boundary (or for the track's current pattern to end for "pattern end").
//
// The paste is one 33-byte scene record: byte `track` is that track's pattern. On
// the device the record changes, stock's current pattern follows it, and the
// screen does not move. A new pattern keeps that track's mute in the scene;
// only the mute control changes it.
#include "PatternCc.hpp"

#include "NoteContainer.hpp"
#include "Stock.hpp"

// The hooks the assembly stubs call (pattern_cc_hooks.s).
extern "C" {
void sdkPatternCcControlChange(opxy::u32 number,
                               opxy::u32 value) __asm__("sdk_pattern_cc_control_change");
void sdkPatternCcControllerUpdate(opxy::u32 controller) __asm__("sdk_pattern_cc_controller_update");
opxy::u32 sdkPatternCcQueued(opxy::u32 track) __asm__("sdk_pattern_cc_queued");
void sdkPatternCcProjectReset() __asm__("sdk_pattern_cc_project_reset");
opxy::u32 sdkPatternCcProjectGet(opxy::u32* out) __asm__("sdk_pattern_cc_project_get");
void sdkPatternCcProjectSet(opxy::u32 root, opxy::u32 scale, opxy::u32 brain,
                            opxy::u32 mask) __asm__("sdk_pattern_cc_project_set");
}

namespace opxy {
namespace platform {
namespace pattern_cc {
namespace {
/// @brief Stock project pointer word at 0x840a0524.
OPXY_STOCK_AT(kProject, 840a0524);
/// @brief Offset of the track pattern table in the project record (0x0d7c).
const u32 kPatternsOffset = 0xd7c;
/// @brief Bytes per track block in the pattern table (0x53f44).
const u32 kTrackBytes = 0x53f44;
/// @brief Bytes per pattern record (0x53f4).
const u32 kPatternBytes = 0x53f4;
/// @brief Offset of the scene table in the project record (0x98).
const u32 kSceneOffset = 0x98;
/// @brief Bytes per scene record (33).
const u32 kSceneBytes = 33;
/// @brief Offset of the active scene index in the project record (6).
const u32 kSceneByte = 6;
/// @brief Scene slots in the project before the pattern table (computed, 100).
const u32 kScenes = (kPatternsOffset - kSceneOffset) / kSceneBytes;
/// @brief Offset of the per-track scene flags in a scene record (16).
const u32 kFlagsOffset = 16;
/// @brief Scene flag bit for a muted track (0x02).
const u32 kMuteFlag = 0x02;
/// @brief Offset of the notes container in a pattern record (0x457c).
const u32 kNotesOffset = 0x457c;
/// @brief Offset of the flags byte in a pattern record (0x14).
const u32 kEditedFlag = 0x14;
/// @brief Bit mask for the edited flag in the flags byte (8).
const u32 kEditedBit = 8;
/// @brief Mask for the 3-bit pattern edit page in the flags byte (7).
const u32 kEditPageMask = 7;
/// @brief Offset of the step-lock table in a pattern record (0x258).
const u32 kLocksOffset = 0x258;
/// @brief Bytes per step-lock entry (0x54).
const u32 kLockStepBytes = 0x54;
/// @brief Offset of the step-mask table in a pattern record (0x2c58).
const u32 kMasksOffset = 0x2c58;
/// @brief Bytes per step-mask entry (8).
const u32 kMaskStepBytes = 8;
/// @brief Offset of the cached OR of all step masks (0x3058).
const u32 kMaskUnionOffset = 0x3058;
/// @brief Steps in the longest pattern (128).
const u32 kMaxSteps = 128;
/// @brief Pattern position units per step (480).
const u32 kStepTicks = 480;
/// @brief Stock scene record paste routine at 0x8d585b90.
OPXY_STOCK_AT(kPaste, 8d585b90);
/// @brief Stock track pattern refresh routine at 0x8d587668.
OPXY_STOCK_AT(kRefresh, 8d587668);
/// @brief Stock track publish routine at 0x8d597730.
OPXY_STOCK_AT(kPublish, 8d597730);
/// @brief Stock project dirty routine at 0x8d585ee8.
OPXY_STOCK_AT(kDirty, 8d585ee8);
/// @brief Stock automation reset routine at 0x8d587a68.
OPXY_STOCK_AT(kResetAutomation, 8d587a68);
/// @brief Stock undo clear routine at 0x8d591948.
OPXY_STOCK_AT(kClearUndo, 8d591948);
/// @brief Stock track mute routine at 0x8d5934fc.
OPXY_STOCK_AT(kMute, 8d5934fc);
/// @brief Stock controller state address at 0x860c6adc.
OPXY_STOCK_AT(kController, 860c6adc);
/// @brief Stock pattern length routine at 0x8d586800.
OPXY_STOCK_AT(kPatternLength, 8d586800);
/// @brief Stock transport position query at 0x8d592a94.
OPXY_STOCK_AT(kPosition, 8d592a94);
/// @brief Stock 96-tick clock word at 0x86bd0080.
OPXY_STOCK_AT(kTicks96, 86bd0080);
/// @brief Stock transport playing flag at 0x860c9b39.
OPXY_STOCK_AT(kPlaying, 860c9b39);
/// @brief Stock scene select routine at 0x8d5857ac.
OPXY_STOCK_AT(kSceneSelect, 8d5857ac);
/// @brief Stock scene refresh routine at 0x8d597ad0.
OPXY_STOCK_AT(kSceneRefresh, 8d597ad0);
/// @brief Stock redraw routine used after a scene edit (0x8d55adf0).
OPXY_STOCK_AT(kSceneRefreshTracks, 8d55adf0);
/// @brief Stock scene dirty routine at 0x8d584284.
OPXY_STOCK_AT(kSceneDirty, 8d584284);
/// Stock song cue state: the selected song record in the project and the
/// controller song position words, started flag, play/tick entries and redraw.
const u32 kSongOffset = 0x5401bc;
/// @brief Bytes per song record (0x68).
const u32 kSongBytes = 0x68;
/// @brief Offset of the song length word in a song record (0x60).
const u32 kSongLengthOffset = 0x60;
/// @brief Song records per project (14).
const u32 kSongCount = 14;
/// @brief Maximum entries in one song (96).
const u32 kSongEntries = 96;
/// @brief Stock song mode clear routine at 0x8d5842a0.
OPXY_STOCK_AT(kSongModeClear, 8d5842a0);
/// @brief Stock song play routine at 0x8d597f7c.
OPXY_STOCK_AT(kSongPlay, 8d597f7c);
/// @brief Stock song tick routine at 0x8d597e10.
OPXY_STOCK_AT(kSongTick, 8d597e10);
/// @brief Stock redraw routine used after a song change (0x8d55adf0).
OPXY_STOCK_AT(kSongRedraw, 8d55adf0);
/// @brief Stock song position word at 0x860c9b40.
OPXY_STOCK_AT(kSongPosition, 860c9b40);
/// @brief Second stock song position word at 0x860c9b44.
OPXY_STOCK_AT(kSongPositionSecond, 860c9b44);
/// @brief Stock song started flag at 0x860c9b48.
OPXY_STOCK_AT(kSongStarted, 860c9b48);
/// @brief Stock song playing flag at 0x860c9b39.
OPXY_STOCK_AT(kSongPlaying, 860c9b39);

/// Stock's own preference file API, as the input monitor uses it.
OPXY_STOCK_AT(kOpen, 8fed0348);
/// @brief Stock preference file read routine at 0x8fed05bc.
OPXY_STOCK_AT(kRead, 8fed05bc);
/// @brief Stock preference file write routine at 0x8fed0780.
OPXY_STOCK_AT(kWrite, 8fed0780);
/// @brief Stock preference file close routine at 0x8fed00ae.
OPXY_STOCK_AT(kClose, 8fed00ae);
/// @brief Relative path of the launchpad settings file (user/launchpad.cfg).
const char kSettingsPath[] = "user/launchpad.cfg";

/// The MIDI task is the only producer of the ring and the controller path the
/// only consumer. Each slot is written fully before the head moves.
enum RequestOp {
    OpLaunch = 0, ///< Pastes a pattern launch.
    OpCreate,     ///< Creates a pattern and launches it.
    OpLength,     ///< Sets a pattern length in bars.
    OpScene,      ///< Launches a scene.
    OpCopy,       ///< Copies a pattern to a target slot.
    OpDelete,     ///< Deletes a pattern.
    OpDouble,     ///< Doubles a pattern of up to 4 bars.
    OpSong,       ///< Cues a song entry.
};
/// @brief Slots in the MIDI-to-controller request ring (32).
const u32 kQueueSize = 32;
/// @brief One queued pattern, scene or song request in the MIDI ring.
struct Queued {
    /// @brief Track index (0 to 15) for a pattern request; zero for scene and song requests.
    u8 track;
    /// @brief Pattern index, scene index or song entry index, depending on op.
    u8 index;
    /// @brief Transport playing flag sampled when the request was queued.
    u8 playing;
    /// @brief Pattern or scene launch quantization choice sampled when the request was queued.
    u8 quantization;
    /// @brief Transport tick sampled when the request was queued.
    u32 tick;
    /// @brief Request operation code from RequestOp.
    u8 op;
    /// @brief Operation argument: pattern length in bars or copy target pattern index.
    u8 value;
};
/// @brief Bounded ring of requests written by the MIDI task and read by the controller update.
volatile Queued queue[kQueueSize];
/// @brief Next write slot in the request ring.
volatile u8 queue_head;
/// @brief Next read slot in the request ring.
volatile u8 queue_tail;
/// @brief Nonzero while a queued delete waits for a track.
volatile u8 delete_pending[kTracks];

/// Controller-only scheduler state, one pending launch per track.
struct Pending {
    /// @brief Nonzero when this pending slot holds a request.
    u8 active;
    /// @brief Pattern index (0 to 15) for a pattern request.
    u8 index;
    /// @brief PendingMode value that says when the request applies.
    u8 mode;
    /// @brief Nonzero when the request reached its boundary and waits to paste.
    u8 armed;
    /// @brief Target transport tick for a timed launch (0 when not timed).
    u32 target;
    /// @brief Transport position seen on the previous controller update.
    i32 lastPosition;
};
/// @brief How a pending request waits before it pastes.
enum PendingMode {
    Immediate = 0,  ///< Applies on the next controller update.
    Timed = 1,      ///< Applies at the target transport tick.
    PatternEnd = 2, ///< Applies when the active pattern ends.
};
/// @brief Pending pattern launch for each track (0 to 15).
Pending pending[kTracks];
/// @brief Pending scene launch.
struct PendingScene {
    /// @brief Nonzero when this pending slot holds a request.
    u8 active;
    /// @brief Scene index for a scene launch.
    u8 scene;
    /// @brief PendingMode value that says when the request applies.
    u8 mode;
    /// @brief Nonzero when the request reached its boundary and waits to paste.
    u8 armed;
    /// @brief Target transport tick for a timed launch (0 when not timed).
    u32 target;
    /// @brief Transport position seen on the previous controller update.
    i32 lastPosition;
};
/// @brief Pending scene launch request and its timing state.
PendingScene pending_scene;
/// @brief Pending song entry cue.
struct PendingSong {
    /// @brief Nonzero when this pending slot holds a request.
    u8 active;
    /// @brief Song entry index (0 to 95) for a song cue.
    u8 slot;
    /// @brief PendingMode value that says when the request applies.
    u8 mode;
    /// @brief Nonzero when the request reached its boundary and waits to paste.
    u8 armed;
    /// @brief Target transport tick for a timed launch (0 when not timed).
    u32 target;
    /// @brief Transport position seen on the previous controller update.
    i32 lastPosition;
};
/// @brief Pending song entry cue and its timing state.
PendingSong pending_song;
/// @brief Project pointer that owns the pending requests.
u32 pending_project;

/// @brief Nonzero after the settings file was read once.
volatile bool settings_loaded;
/// @brief Nonzero when MIDI pattern launch is enabled (default on).
volatile u8 launch_enabled = 1; // default: Launch XY on
/// @brief Launch quantization choice (default Quant32).
volatile u8 launch_quantization = Quant32; // default: 1/32 note
/// @brief Root pitch class 0 to 11 kept with the project (default C).
volatile u8 launch_root = 0; // default: C
/// @brief Scale choice kept with the project (default chromatic).
volatile u8 launch_scale = ScaleChromatic;
/// @brief Nonzero when the stock Brain scale supplies key and scale.
volatile u8 launch_brain = 0; // default: off
/// @brief Scene order choice (default descending, scene 1 at top left).
volatile u8 launch_scene_order = SceneDescending; // default: scene 1 top-left
/// @brief Scene launch quantization choice (default Quant32).
volatile u8 launch_scene_quantization = Quant32; // default: 1/32 note
/// @brief Bar length of a new pattern, 1 to 8 (default 1).
volatile u8 launch_new_pattern_bars = 1; // default: new patterns are one bar
/// @brief Long-press duration choice (default 350 ms).
volatile u8 launch_long_press = LongPressLong; // default: 350 ms long press
/// @brief Nonzero when Auto Capture Settings is on (default off).
volatile u8 launch_auto_capture = 0; // default: Auto Capture Settings off
/// @brief Track 11 mode choice: regular Keys grid or drum page (default Keys).
volatile u8 launch_track11_mode = 0; // default: Track 11 regular Keys grid
/// @brief Custom 12-note pitch-class mask (default all notes).
volatile u32 launch_custom_mask = kScaleCustomAll; // default custom: all 12 notes
/// Seven saved custom scale masks in user/launchpad.cfg, empty by default.
volatile u8 launch_custom_slot_valid;
/// @brief Seven saved custom-scale masks, zero when unused.
volatile u32 launch_custom_slots[kCustomScaleSlots];
/// Saved config key/scale, used when a project has no open-xy.launchpad section.
volatile u8 config_root = 0;
/// @brief Fallback saved scale choice used without a project companion section.
volatile u8 config_scale = ScaleChromatic;
/// @brief Fallback Brain flag used without a project companion section.
volatile u8 config_brain = 0;
/// @brief Fallback custom pitch-class mask used without a project companion section.
volatile u32 config_custom_mask = kScaleCustomAll;

/// @brief Returns the track block address inside the project pattern table.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
u32 block(u32 project, u32 track)
{
    return project + kPatternsOffset + track * kTrackBytes;
}
/// How many patterns the track holds: the count word after its 16 records.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
u32 count(u32 project, u32 track)
{
    return word(block(project, track) + kPatterns * kPatternBytes);
}
/// @brief Reports whether the stock transport is playing.
/// @return Result of the operation.
bool playingNow()
{
    return byte(kPlaying) || byte(kPlaying + 1);
}

/// Bars a pattern record covers (16 steps each), or 0 when unset or over 8.
/// @param record Record address or identifier.
/// @return Result of the operation.
u32 recordBars(u32 record)
{
    const u32 steps = byte(record);
    if (!steps) {
        return 0;
    }
    const u32 bars = (steps + kPatternStepsPerBar - 1u) / kPatternStepsPerBar;
    return bars <= kPatternBars ? bars : 0;
}

/// The bar index (0-based) of the track's current pattern at the clock now,
/// modulo the pattern's current bar count. A position left beyond the loop by
/// a length change still maps to the bar stock actually plays.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
/// @param bars The bars value.
/// @return Result of the operation.
u32 playingBarIndex(u32 project, u32 track, u32 pattern, u32 bars)
{
    if (!bars) {
        return 0;
    }
    const u32 scene = byte(project + kSceneByte);
    if (scene >= kScenes) {
        return 0;
    }
    const u32 live = project + kSceneOffset + scene * kSceneBytes;
    if (byte(live + track) != pattern || !playingNow()) {
        return 0;
    }
    const i32 position = stock<i32(u32, u32)>(kPosition)(kController, track);
    if (position <= 0) {
        return 0;
    }
    const u32 bar = static_cast<u32>(position) / (kStepTicks * kPatternStepsPerBar);
    return bar % bars;
}

/// @brief Sets the 3-bit edit page in a pattern record flag byte.
/// @param record Record address or identifier.
/// @param page Page number.
void setEditPage(u32 record, u32 page)
{
    u8 flags = byte(record + kEditedFlag);
    flags = static_cast<u8>((flags & ~kEditPageMask) | (page & kEditPageMask));
    *at<u8>(record + kEditedFlag) = flags;
}

/// Keep the record's edit page inside the pattern's bars. While its pattern is
/// the current playing one and either follow_playing_bar is set or the page is
/// out of range, move the page to the bar playing now; otherwise clamp an
/// out-of-range page to the last bar.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
/// @param record Record address or identifier.
/// @param followPlayingBar The follow playing bar value.
void followEditPage(u32 project, u32 track, u32 pattern, u32 record, bool followPlayingBar)
{
    const u32 bars = recordBars(record);
    if (!bars) {
        return;
    }
    const u32 page = byte(record + kEditedFlag) & kEditPageMask;
    const u32 scene = byte(project + kSceneByte);
    const u32 live = scene < kScenes ? project + kSceneOffset + scene * kSceneBytes : 0;
    if (live && byte(live + track) == pattern && playingNow() &&
        (followPlayingBar || page >= bars)) {
        setEditPage(record, playingBarIndex(project, track, pattern, bars));
        return;
    }
    if (page >= bars) {
        setEditPage(record, bars - 1u);
    }
}

/// Repair an out-of-range edit page without changing a valid page of a playing
/// pattern.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
/// @param record Record address or identifier.
void repairRecordPage(u32 project, u32 track, u32 pattern, u32 record)
{
    followEditPage(project, track, pattern, record, false);
}

/// Recompute the cached 64-bit OR of all step masks after a mask edit.
/// @param record Record address or identifier.
void recomputeMaskUnion(u32 record)
{
    const u8* masks = at<const u8>(record + kMasksOffset);
    u8* unionMask = at<u8>(record + kMaskUnionOffset);
    for (u32 i = 0; i < kMaskStepBytes; ++i) {
        unionMask[i] = 0;
    }
    for (u32 step = 0; step < kMaxSteps; ++step) {
        for (u32 i = 0; i < kMaskStepBytes; ++i) {
            unionMask[i] |= masks[step * kMaskStepBytes + i];
        }
    }
}

/// @brief Computes the checksum byte for the launchpad settings values.
/// @param enabled Whether the feature is enabled.
/// @param quantization The quantization value.
/// @param root Root pitch class (0 to 11).
/// @param scale Scale choice.
/// @param brain The brain value.
/// @param sceneOrder The scene order value.
/// @param sceneQuantization The scene quantization value.
/// @param newBars The new bars value.
/// @param keyMode The key mode value.
/// @param customMask The custom mask value.
/// @param autoCapture The auto capture value.
/// @param track11 The track11 value.
/// @return Result of the operation.
u8 settingsCheck(u8 enabled, u8 quantization, u8 root, u8 scale, u8 brain, u8 sceneOrder = 0,
                 u8 sceneQuantization = 0, u8 newBars = 0, u8 keyMode = 0, u16 customMask = 0,
                 u8 autoCapture = 0, u8 track11 = 0)
{
    return static_cast<u8>(enabled ^ (quantization * 17u) ^ (root * 29u) ^ (scale * 43u) ^
                           (brain * 59u) ^ (sceneOrder * 61u) ^ (sceneQuantization * 67u) ^
                           (newBars * 71u) ^ (keyMode * 73u) ^ ((customMask & 0xffu) * 79u) ^
                           (((customMask >> 8) & 0x0fu) * 83u) ^ (autoCapture * 103u) ^
                           (track11 * 107u) ^ 0x5au);
}

/// @brief Computes the checksum byte for the seven custom-scale masks.
/// @param valid The valid value.
/// @param bytes Output byte buffer.
/// @return Result of the operation.
u8 customSlotsCheck(u8 valid, const u8* bytes)
{
    u8 check = valid;
    for (u32 i = 0; i < kCustomScaleSlots; ++i) {
        const u32 mask =
            bytes[static_cast<__SIZE_TYPE__>(i) * 2u] |
            ((static_cast<u32>(bytes[static_cast<__SIZE_TYPE__>(i) * 2u + 1u]) & 0x0fu) << 8);
        check ^= static_cast<u8>((mask & 0xffu) * 89u);
        check ^= static_cast<u8>(((mask >> 8) & 0x0fu) * 97u);
    }
    return check;
}

/// @brief Sets the launch key, scale, Brain flag and custom mask.
/// @param root Root pitch class (0 to 11).
/// @param scale Scale choice.
/// @param brain The brain value.
/// @param mask Pitch-class mask.
void setKeyValues(u32 root, u32 scale, u32 brain, u32 mask)
{
    launch_root = static_cast<u8>(root);
    launch_scale = static_cast<u8>(scale);
    launch_brain = static_cast<u8>(brain);
    launch_custom_mask = mask & kScaleCustomAll;
}
/// @brief Copies the launch key settings into the fallback config values.
void rememberKeyScale()
{
    config_root = launch_root;
    config_scale = launch_scale;
    config_brain = launch_brain;
    config_custom_mask = launch_custom_mask;
}

/// @brief Reads launchpad settings from user/launchpad.cfg when needed.
void loadSettings()
{
    if (settings_loaded) {
        return;
    }
    settings_loaded = true;
    u8 bytes[35] = {};
    void* file = stock<void*(const char*, const char*)>(kOpen)(kSettingsPath, "rb");
    if (!file) {
        return;
    }
    const u32 got = stock<u32(void*, u32, u32, void*)>(kRead)(bytes, 1, sizeof(bytes), file);
    stock<int(void*)>(kClose)(file);
    if (got < 8 || bytes[0] != 'O' || bytes[1] != 'X' || bytes[2] != 'L' || bytes[3] != 'P') {
        return;
    }
    if (bytes[4] == 1 && bytes[5] <= 1 && bytes[6] < 7) {
        const u8 check = static_cast<u8>(bytes[5] ^ (bytes[6] * 17u) ^ 0x5au);
        if (bytes[7] != check) {
            return;
        }
        launch_enabled = bytes[5];
        launch_quantization = static_cast<u8>(savedQuantization(1, bytes[6] + 1u));
        launch_scene_quantization = Quant32;
        return;
    }
    if (bytes[4] == 2 && got >= 10 && bytes[5] <= 1 && validQuantization(bytes[6]) &&
        bytes[7] <= 12 && bytes[8] < ScaleChoices) {
        if (bytes[9] != settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], 0)) {
            return;
        }
        launch_enabled = bytes[5];
        launch_quantization = static_cast<u8>(savedQuantization(2, bytes[6]));
        const u32 brain = (bytes[7] == 12 || bytes[8] == ScaleBrain) ? 1 : 0;
        setKeyValues(bytes[7] == 12 ? 0 : bytes[7],
                     bytes[8] == ScaleBrain ? ScaleChromatic : bytes[8], brain, kScaleCustomAll);
        launch_scene_quantization = Quant32;
        rememberKeyScale();
        return;
    }
    if (bytes[4] == 4 && got >= 12 && bytes[5] <= 1 && validQuantization(bytes[6]) &&
        validRoot(bytes[7]) && validScale(bytes[8]) && bytes[9] <= 1 &&
        validSceneOrder(bytes[10])) {
        if (bytes[11] !=
            settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], bytes[9], bytes[10])) {
            return;
        }
        launch_enabled = bytes[5];
        launch_quantization = static_cast<u8>(savedQuantization(4, bytes[6]));
        setKeyValues(bytes[7], bytes[8], bytes[9], kScaleCustomAll);
        launch_scene_order = bytes[10];
        launch_scene_quantization = Quant32;
        rememberKeyScale();
        return;
    }
    if (bytes[4] == 13 && got >= 35 && bytes[5] <= 1 && validQuantization(bytes[6]) &&
        validRoot(bytes[7]) && validScale(bytes[8]) && bytes[9] <= 1 &&
        validSceneOrder(bytes[10]) && validQuantization(bytes[11]) && validPatternBars(bytes[12]) &&
        validKeyMode(bytes[13]) && bytes[16] <= 0x7fu && validLongPress(bytes[31]) &&
        bytes[32] <= 1 && bytes[34] <= 1) {
        const u16 mask = static_cast<u16>(bytes[14] | (static_cast<u16>(bytes[15] & 0x0fu) << 8));
        const u8 check = static_cast<u8>(
            settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], bytes[9], bytes[10], bytes[11],
                          bytes[12], bytes[13], mask, bytes[32], bytes[34]) ^
            customSlotsCheck(bytes[16], bytes + 17) ^ (bytes[31] * 101u));
        if (!(mask & 1u) || bytes[33] != check) {
            return;
        }
        launch_enabled = bytes[5];
        launch_quantization = bytes[6];
        setKeyValues(bytes[7], bytes[8], bytes[9], mask);
        launch_scene_order = bytes[10];
        launch_scene_quantization = bytes[11];
        launch_new_pattern_bars = bytes[12];
        launch_long_press = bytes[31];
        launch_auto_capture = bytes[32];
        launch_track11_mode = bytes[34];
        launch_custom_slot_valid = bytes[16];
        for (u32 i = 0; i < kCustomScaleSlots; ++i) {
            const u32 value =
                bytes[17 + i * 2] | ((static_cast<u32>(bytes[17 + i * 2 + 1]) & 0x0fu) << 8);
            launch_custom_slots[i] = (value & kScaleCustomAll) | 1u;
        }
        rememberKeyScale();
        return;
    }
    if (bytes[4] == 12 && got >= 34 && bytes[5] <= 1 && validQuantization(bytes[6]) &&
        validRoot(bytes[7]) && validScale(bytes[8]) && bytes[9] <= 1 &&
        validSceneOrder(bytes[10]) && validQuantization(bytes[11]) && validPatternBars(bytes[12]) &&
        validKeyMode(bytes[13]) && bytes[16] <= 0x7fu && validLongPress(bytes[31]) &&
        bytes[32] <= 1) {
        const u16 mask = static_cast<u16>(bytes[14] | (static_cast<u16>(bytes[15] & 0x0fu) << 8));
        const u8 check = static_cast<u8>(
            settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], bytes[9], bytes[10], bytes[11],
                          bytes[12], bytes[13], mask, bytes[32]) ^
            customSlotsCheck(bytes[16], bytes + 17) ^ (bytes[31] * 101u));
        if (!(mask & 1u) || bytes[33] != check) {
            return;
        }
        launch_enabled = bytes[5];
        launch_quantization = bytes[6];
        setKeyValues(bytes[7], bytes[8], bytes[9], mask);
        launch_scene_order = bytes[10];
        launch_scene_quantization = bytes[11];
        launch_new_pattern_bars = bytes[12];
        launch_long_press = bytes[31];
        launch_auto_capture = bytes[32];
        launch_custom_slot_valid = bytes[16];
        for (u32 i = 0; i < kCustomScaleSlots; ++i) {
            const u32 value =
                bytes[17 + i * 2] | ((static_cast<u32>(bytes[17 + i * 2 + 1]) & 0x0fu) << 8);
            launch_custom_slots[i] = (value & kScaleCustomAll) | 1u;
        }
        rememberKeyScale();
        return;
    }
    if (bytes[4] == 11 && got >= 33 && bytes[5] <= 1 && validQuantization(bytes[6]) &&
        validRoot(bytes[7]) && validScale(bytes[8]) && bytes[9] <= 1 &&
        validSceneOrder(bytes[10]) && validQuantization(bytes[11]) && validPatternBars(bytes[12]) &&
        validKeyMode(bytes[13]) && bytes[16] <= 0x7fu && validLongPress(bytes[31])) {
        const u16 mask = static_cast<u16>(bytes[14] | (static_cast<u16>(bytes[15] & 0x0fu) << 8));
        const u8 check =
            static_cast<u8>(settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], bytes[9],
                                          bytes[10], bytes[11], bytes[12], bytes[13], mask) ^
                            customSlotsCheck(bytes[16], bytes + 17) ^ (bytes[31] * 101u));
        if (!(mask & 1u) || bytes[32] != check) {
            return;
        }
        launch_enabled = bytes[5];
        launch_quantization = bytes[6];
        setKeyValues(bytes[7], bytes[8], bytes[9], mask);
        launch_scene_order = bytes[10];
        launch_scene_quantization = bytes[11];
        launch_new_pattern_bars = bytes[12];
        launch_long_press = bytes[31];
        launch_custom_slot_valid = bytes[16];
        for (u32 i = 0; i < kCustomScaleSlots; ++i) {
            const u32 value =
                bytes[17 + i * 2] | ((static_cast<u32>(bytes[17 + i * 2 + 1]) & 0x0fu) << 8);
            launch_custom_slots[i] = (value & kScaleCustomAll) | 1u;
        }
        rememberKeyScale();
        return;
    }
    if (bytes[4] == 10 && got >= 32 && bytes[5] <= 1 && validQuantization(bytes[6]) &&
        validRoot(bytes[7]) && validScale(bytes[8]) && bytes[9] <= 1 &&
        validSceneOrder(bytes[10]) && validQuantization(bytes[11]) && validPatternBars(bytes[12]) &&
        validKeyMode(bytes[13]) && bytes[16] <= 0x7fu) {
        const u16 mask = static_cast<u16>(bytes[14] | (static_cast<u16>(bytes[15] & 0x0fu) << 8));
        const u8 check =
            static_cast<u8>(settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], bytes[9],
                                          bytes[10], bytes[11], bytes[12], bytes[13], mask) ^
                            customSlotsCheck(bytes[16], bytes + 17));
        if (!(mask & 1u) || bytes[31] != check) {
            return;
        }
        launch_enabled = bytes[5];
        launch_quantization = static_cast<u8>(savedQuantization(10, bytes[6]));
        setKeyValues(bytes[7], bytes[8], bytes[9], mask);
        launch_scene_order = bytes[10];
        launch_scene_quantization = static_cast<u8>(savedQuantization(10, bytes[11]));
        launch_new_pattern_bars = bytes[12];
        launch_custom_slot_valid = bytes[16];
        for (u32 i = 0; i < kCustomScaleSlots; ++i) {
            const u32 value =
                bytes[17 + i * 2] | ((static_cast<u32>(bytes[17 + i * 2 + 1]) & 0x0fu) << 8);
            launch_custom_slots[i] = (value & kScaleCustomAll) | 1u;
        }
        rememberKeyScale();
        return;
    }
    if ((bytes[4] == 8 || bytes[4] == 9) && got >= 17 && bytes[5] <= 1 &&
        validQuantization(bytes[6]) && validRoot(bytes[7]) && validScale(bytes[8]) &&
        bytes[9] <= 1 && validSceneOrder(bytes[10]) && validQuantization(bytes[11]) &&
        validPatternBars(bytes[12]) && validKeyMode(bytes[13])) {
        const u16 mask = static_cast<u16>(bytes[14] | (static_cast<u16>(bytes[15] & 0x0fu) << 8));
        if (!(mask & 1u) ||
            bytes[16] != settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], bytes[9], bytes[10],
                                       bytes[11], bytes[12], bytes[13], mask)) {
            return;
        }
        launch_enabled = bytes[5];
        launch_quantization = static_cast<u8>(savedQuantization(bytes[4], bytes[6]));
        setKeyValues(bytes[7], bytes[8], bytes[9], mask);
        launch_scene_order = bytes[10];
        launch_scene_quantization = static_cast<u8>(savedQuantization(bytes[4], bytes[11]));
        launch_new_pattern_bars = bytes[12];
        // The saved Keys layout byte is legacy; Keys mode always starts on the
        // keys page.
        rememberKeyScale();
        return;
    }
    if (bytes[4] == 7 && got >= 15 && bytes[5] <= 1 && validQuantization(bytes[6]) &&
        validRoot(bytes[7]) && validScale(bytes[8]) && bytes[9] <= 1 &&
        validSceneOrder(bytes[10]) && validQuantization(bytes[11]) && validPatternBars(bytes[12]) &&
        validKeyMode(bytes[13])) {
        if (bytes[14] != settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], bytes[9], bytes[10],
                                       bytes[11], bytes[12], bytes[13])) {
            return;
        }
        launch_enabled = bytes[5];
        launch_quantization = static_cast<u8>(savedQuantization(bytes[4], bytes[6]));
        setKeyValues(bytes[7], bytes[8], bytes[9], kScaleCustomAll);
        launch_scene_order = bytes[10];
        launch_scene_quantization = static_cast<u8>(savedQuantization(bytes[4], bytes[11]));
        launch_new_pattern_bars = bytes[12];
        rememberKeyScale();
        return;
    }
    if (bytes[4] == 6 && got >= 14 && bytes[5] <= 1 && validQuantization(bytes[6]) &&
        validRoot(bytes[7]) && validScale(bytes[8]) && bytes[9] <= 1 &&
        validSceneOrder(bytes[10]) && validQuantization(bytes[11]) && validPatternBars(bytes[12])) {
        if (bytes[13] != settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], bytes[9], bytes[10],
                                       bytes[11], bytes[12])) {
            return;
        }
        launch_enabled = bytes[5];
        launch_quantization = static_cast<u8>(savedQuantization(bytes[4], bytes[6]));
        setKeyValues(bytes[7], bytes[8], bytes[9], kScaleCustomAll);
        launch_scene_order = bytes[10];
        launch_scene_quantization = static_cast<u8>(savedQuantization(bytes[4], bytes[11]));
        launch_new_pattern_bars = bytes[12];
        rememberKeyScale();
        return;
    }
    if (bytes[4] == 5 && got >= 13 && bytes[5] <= 1 && validQuantization(bytes[6]) &&
        validRoot(bytes[7]) && validScale(bytes[8]) && bytes[9] <= 1 &&
        validSceneOrder(bytes[10]) && validQuantization(bytes[11])) {
        if (bytes[12] !=
            settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], bytes[9], bytes[10], bytes[11])) {
            return;
        }
        launch_enabled = bytes[5];
        launch_quantization = static_cast<u8>(savedQuantization(bytes[4], bytes[6]));
        setKeyValues(bytes[7], bytes[8], bytes[9], kScaleCustomAll);
        launch_scene_order = bytes[10];
        launch_scene_quantization = static_cast<u8>(savedQuantization(bytes[4], bytes[11]));
        launch_new_pattern_bars = 1;
        rememberKeyScale();
        return;
    }
    launch_custom_mask = kScaleCustomAll;
    if (bytes[4] != 3 || got < 11 || bytes[5] > 1 || !validQuantization(bytes[6]) ||
        !validRoot(bytes[7]) || !validScale(bytes[8]) || bytes[9] > 1) {
        return;
    }
    if (bytes[10] != settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], bytes[9])) {
        return;
    }
    launch_enabled = bytes[5];
    launch_quantization = static_cast<u8>(savedQuantization(bytes[4], bytes[6]));
    setKeyValues(bytes[7], bytes[8], bytes[9], kScaleCustomAll);
    launch_scene_quantization = Quant32;
    rememberKeyScale();
}

/// @brief Saves launchpad settings to user/launchpad.cfg.
void saveSettings()
{
    rememberKeyScale();
    const u16 mask = static_cast<u16>((launch_custom_mask & 0x0fffu) | 1u);
    u8 bytes[35] = {'O',
                    'X',
                    'L',
                    'P',
                    13,
                    launch_enabled,
                    launch_quantization,
                    launch_root,
                    launch_scale,
                    launch_brain,
                    launch_scene_order,
                    launch_scene_quantization,
                    launch_new_pattern_bars,
                    static_cast<u8>(KeyModeKeysPage),
                    static_cast<u8>(mask & 0xffu),
                    static_cast<u8>((mask >> 8) & 0x0fu),
                    static_cast<u8>(launch_custom_slot_valid & 0x7fu),
                    0,
                    0,
                    0,
                    0,
                    0,
                    0,
                    0,
                    0,
                    0,
                    0,
                    0,
                    0,
                    0,
                    0,
                    launch_long_press,
                    static_cast<u8>(launch_auto_capture ? 1u : 0u),
                    0,
                    static_cast<u8>(launch_track11_mode & 1u)};
    for (u32 i = 0; i < kCustomScaleSlots; ++i) {
        const u32 value = (launch_custom_slot_valid & (1u << i))
                              ? ((launch_custom_slots[i] & kScaleCustomAll) | 1u)
                              : 0u;
        bytes[17 + i * 2] = static_cast<u8>(value & 0xffu);
        bytes[17 + i * 2 + 1] = static_cast<u8>((value >> 8) & 0x0fu);
    }
    bytes[33] =
        static_cast<u8>(settingsCheck(bytes[5], bytes[6], bytes[7], bytes[8], bytes[9], bytes[10],
                                      bytes[11], bytes[12], bytes[13], mask, bytes[32], bytes[34]) ^
                        customSlotsCheck(bytes[16], bytes + 17) ^ (bytes[31] * 101u));
    void* file = stock<void*(const char*, const char*)>(kOpen)(kSettingsPath, "wb");
    if (!file) {
        return;
    }
    stock<u32(const void*, u32, u32, void*)>(kWrite)(bytes, 1, sizeof(bytes), file);
    stock<int(void*)>(kClose)(file);
}

/// @brief Clears all pending pattern, scene and song requests.
void clearPending()
{
    for (u32 i = 0; i < kTracks; ++i) {
        pending[i].active = 0;
        delete_pending[i] = 0;
    }
    pending_scene.active = 0;
    pending_song.active = 0;
    pending_project = 0;
}

/// @brief Pastes one pattern into the live scene, keeps mute state and publishes the track.
/// @param controller The controller value.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param index Index to select or inspect.
void launch(u32 controller, u32 project, u32 track, u32 index)
{
    const u32 live = project + kSceneOffset + byte(project + kSceneByte) * kSceneBytes;
    if (byte(live + track) == index) {
        return; // already playing: no paste, no re-trigger
    }
    const bool muted = (byte(live + kFlagsOffset + track) & kMuteFlag) != 0;
    u8 record[kSceneBytes];
    for (u32 i = 0; i < kSceneBytes; ++i) {
        record[i] = byte(live + i);
    }
    record[track] = static_cast<u8>(index);
    stock<void(const void*)>(kPaste)(record);
    // A pattern change keeps the track's mute state. Stock's paste may turn the
    // mute off, so restore it with stock's mute setter for the audio side.
    if (muted) {
        stock<void(u32, u32, u32)>(kMute)(controller, track, kMuteFlag);
    }
    stock<void(u32)>(kRefresh)(track);
    // The same refresh stock runs after pasting a pattern: publish sound, sample
    // assignments and sequencer iterators at the current clock time.
    stock<void(u32, u32)>(kPublish)(controller, track);
}

/// Copy the last pattern into the next slot, clear its notes, raise the count and
/// mark the project changed. The source and target records are stock's own.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param stored The stored value.
/// @return Result of the operation.
bool createPattern(u32 project, u32 track, u32 stored)
{
    if (stored < 1 || stored >= kPatterns) {
        return false;
    }
    const u32 base = block(project, track);
    const u32 source = base + (stored - 1) * kPatternBytes;
    const u32 target = base + stored * kPatternBytes;
    if (!notes::clearable(*at<const notes::Container>(source + kNotesOffset))) {
        return false;
    }
    auto* from = at<const u8>(source);
    auto* to = at<u8>(target);
    for (u32 i = 0; i < kPatternBytes; ++i) {
        to[i] = from[i];
    }
    auto& list = *at<notes::Container>(target + kNotesOffset);
    if (!notes::clear(list)) {
        return false;
    }
    *at<u8>(target) = static_cast<u8>(patternLengthSteps(launch_new_pattern_bars));
    *at<u8>(target + kEditedFlag) &= static_cast<u8>(~kEditedBit);
    repairRecordPage(project, track, stored, target);
    *at<u32>(base + kPatterns * kPatternBytes) = stored + 1;
    stock<void()>(kDirty)();
    return true;
}

/// Copy one existing pattern into an empty pattern slot in the same track, or
/// into a new slot just past the count. The notes, length, instrument and
/// player data are stock's own record bytes.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param source The source value.
/// @param target Target value.
/// @return Result of the operation.
bool copyPattern(u32 project, u32 track, u32 source, u32 target)
{
    const u32 stored = count(project, track);
    if (stored < 1 || stored > kPatterns || source >= kPatterns || target >= kPatterns ||
        source >= stored || target == source || target > stored) {
        return false;
    }
    const u32 base = block(project, track);
    if (target < stored) {
        const notes::Container& existing =
            *at<const notes::Container>(base + target * kPatternBytes + kNotesOffset);
        if (existing.count != 0) {
            return false;
        }
    }
    const u8* from = at<const u8>(base + source * kPatternBytes);
    u8* to = at<u8>(base + target * kPatternBytes);
    for (u32 i = 0; i < kPatternBytes; ++i) {
        to[i] = from[i];
    }
    *at<u8>(base + target * kPatternBytes + kEditedFlag) &= static_cast<u8>(~kEditedBit);
    repairRecordPage(project, track, target, base + target * kPatternBytes);
    if (target == stored) {
        *at<u32>(base + kPatterns * kPatternBytes) = stored + 1;
    }
    stock<void()>(kDirty)();
    return true;
}

/// Delete one pattern from a track. With one pattern left, only its notes are
/// cleared. Otherwise later patterns shift down one record, the freed last
/// record is cleared, the count drops, and every scene's pattern byte for the
/// track follows the same shift.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
/// @param controller The controller value.
/// @return Result of the operation.
bool deletePattern(u32 project, u32 track, u32 pattern, u32 controller)
{
    const u32 stored = count(project, track);
    if (stored < 1 || stored > kPatterns || pattern >= stored) {
        return false;
    }
    const u32 base = block(project, track);
    if (stored == 1) {
        const u32 record = base + pattern * kPatternBytes;
        auto& list = *at<notes::Container>(record + kNotesOffset);
        if (!notes::clear(list)) {
            return false;
        }
        *at<u8>(record + kEditedFlag) &= static_cast<u8>(~kEditedBit);
    } else {
        for (u32 i = pattern; i + 1 < stored; ++i) {
            const u8* from = at<const u8>(base + (i + 1) * kPatternBytes);
            u8* to = at<u8>(base + i * kPatternBytes);
            for (u32 j = 0; j < kPatternBytes; ++j) {
                to[j] = from[j];
            }
        }
        u8* freed = at<u8>(base + (stored - 1) * kPatternBytes);
        for (u32 j = 0; j < kPatternBytes; ++j) {
            freed[j] = 0;
        }
        *at<u32>(base + kPatterns * kPatternBytes) = stored - 1;
        for (u32 scene = 0; scene < kScenes; ++scene) {
            u8* slot = at<u8>(project + kSceneOffset + scene * kSceneBytes + track);
            *slot = static_cast<u8>(patternAfterDelete(*slot, pattern, stored));
        }
        Pending& p = pending[track];
        if (p.active) {
            if (p.index == pattern) {
                if (pattern + 1u >= stored) {
                    p.index = static_cast<u8>(stored - 2u);
                }
            } else if (p.index > pattern) {
                p.index = static_cast<u8>(p.index - 1u);
            }
        }
    }
    stock<void()>(kDirty)();
    stock<void(u32)>(kRefresh)(track);
    stock<void(u32, u32)>(kPublish)(controller, track);
    return true;
}

/// Set a pattern's length in bars (16 steps each) and clear its edited bit.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
/// @param bars The bars value.
/// @param controller The controller value.
/// @return Result of the operation.
bool setPatternLength(u32 project, u32 track, u32 pattern, u32 bars, u32 controller)
{
    if (!validPatternBars(bars)) {
        return false;
    }
    const u32 stored = count(project, track);
    if (stored > kPatterns || pattern >= stored) {
        return false;
    }
    const u32 record = block(project, track) + pattern * kPatternBytes;
    *at<u8>(record) = static_cast<u8>(patternLengthSteps(bars));
    *at<u8>(record + kEditedFlag) &= static_cast<u8>(~kEditedBit);
    // Stock's sequencer view draws only the record's edit page. Keep it
    // inside the new loop; while this pattern plays, show the bar playing now
    // (so shortening from a later page never blanks the note view).
    followEditPage(project, track, pattern, record, true);
    stock<void()>(kDirty)();
    stock<void(u32)>(kRefresh)(track);
    stock<void(u32, u32)>(kPublish)(controller, track);
    return true;
}

/// Copy bars 1..N of a pattern over bars N+1..2N and double its length. Notes
/// in the upper half are replaced by the clones; step locks and step masks are
/// cloned step by step. Only loops of 4 bars or less double.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
/// @param controller The controller value.
/// @return Result of the operation.
bool doublePattern(u32 project, u32 track, u32 pattern, u32 controller)
{
    const u32 stored = count(project, track);
    if (stored < 1 || stored > kPatterns || pattern >= stored) {
        return false;
    }
    u32 record = block(project, track) + pattern * kPatternBytes;
    const u32 steps = byte(record);
    if (!steps || steps > 64u || (steps % kPatternStepsPerBar) != 0) {
        return false;
    }
    const u32 bars = steps / kPatternStepsPerBar;
    if (!validPatternBars(bars) || bars > 4u) {
        return false;
    }
    const u32 newSteps = steps * 2u;
    if (newSteps > kMaxSteps) {
        return false;
    }
    const i32 span = static_cast<i32>(steps * kStepTicks);
    const u32 second = steps * kLockStepBytes;
    // Validate the note list before changing anything; the doubled list must fit.
    auto& list = *at<notes::Container>(record + kNotesOffset);
    if (!notes::clearable(list)) {
        return false;
    }
    bool used[notes::capacity];
    if (!notes::valid(list, used)) {
        return false;
    }
    u32 sources = 0;
    u32 removed = 0;
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) {
            continue;
        }
        const i32 pos = list.slots[i].note.position;
        if (pos >= 0 && pos < span) {
            ++sources;
        } else if (pos >= span && pos < span * 2) {
            ++removed;
        }
    }
    if (list.count - removed + sources > static_cast<i32>(notes::capacity)) {
        return false;
    }
    // Remove notes already sitting in the bars that the clone replaces.
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) {
            continue;
        }
        const i32 pos = list.slots[i].note.position;
        if (pos >= span && pos < span * 2) {
            notes::unlink(list, i);
        }
    }
    // Insert one shifted clone of every note in bars 1..N in position order,
    // before any hidden notes that sit after the doubled loop.
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) {
            continue;
        }
        const i32 pos = list.slots[i].note.position;
        if (pos < 0 || pos >= span) {
            continue;
        }
        if (list.free < 0) {
            return false; // checked above; keep the list safe
        }
        const i32 clonePosition = pos + span;
        const i32 slot = list.free;
        notes::Slot& entry = list.slots[slot];
        list.free = entry.next;
        entry.note = list.slots[i].note;
        entry.note.position = clonePosition;
        i32 after = -1;
        for (i32 atSlot = list.head; atSlot != -1; atSlot = list.slots[atSlot].next) {
            if (list.slots[atSlot].note.position <= clonePosition) {
                after = atSlot;
            } else {
                break;
            }
        }
        entry.previous = static_cast<i16>(after);
        entry.next = after >= 0 ? list.slots[after].next : list.head;
        if (after >= 0) {
            list.slots[after].next = static_cast<i16>(slot);
        } else {
            list.head = static_cast<i16>(slot);
        }
        if (entry.next >= 0) {
            list.slots[entry.next].previous = static_cast<i16>(slot);
        } else {
            list.tail = static_cast<i16>(slot);
        }
        ++list.count;
    }
    // Clone the per-step locks and masks into the second half.
    u8* locks = at<u8>(record + kLocksOffset);
    for (u32 i = 0; i < second; ++i) {
        locks[second + i] = locks[i];
    }
    u8* masks = at<u8>(record + kMasksOffset);
    const u32 maskBytes = steps * kMaskStepBytes;
    for (u32 i = 0; i < maskBytes; ++i) {
        masks[maskBytes + i] = masks[i];
    }
    recomputeMaskUnion(record);
    *at<u8>(record) = static_cast<u8>(newSteps);
    *at<u8>(record + kEditedFlag) &= static_cast<u8>(~kEditedBit);
    followEditPage(project, track, pattern, record, true);
    // Step locks changed: rebuild the lock-derived automation lists and drop
    // stale single-track undo identities, as stock's parameter clear does.
    stock<void(u32)>(kResetAutomation)(record);
    stock<void(u32)>(kClearUndo)(controller);
    stock<void()>(kDirty)();
    stock<void(u32)>(kRefresh)(track);
    stock<void(u32, u32)>(kPublish)(controller, track);
    return true;
}

/// @brief Schedules a queued pattern request for its launch boundary.
/// @param request The request value.
void schedule(const Queued& request)
{
    Pending& p = pending[request.track];
    p.index = request.index;
    p.armed = 0;
    p.lastPosition = 0;
    p.target = 0;
    if (!request.playing || request.quantization == QuantOff) {
        p.mode = Immediate;
    } else if (request.quantization == QuantPatternEnd) {
        p.mode = PatternEnd;
    } else {
        p.mode = Timed;
        p.target = nextTick(request.tick, quantumTicks(request.quantization));
    }
    p.active = 1;
}

/// @brief Schedules a queued scene request for its launch boundary.
/// @param request The request value.
void scheduleScene(const Queued& request)
{
    PendingScene& p = pending_scene;
    p.scene = request.index;
    p.armed = 0;
    p.lastPosition = 0;
    p.target = 0;
    if (!request.playing || request.quantization == QuantOff) {
        p.mode = Immediate;
    } else if (request.quantization == QuantPatternEnd) {
        p.mode = PatternEnd;
    } else {
        p.mode = Timed;
        p.target = nextTick(request.tick, quantumTicks(request.quantization));
    }
    p.active = 1;
}

/// @brief Schedules a queued song cue for its launch boundary.
/// @param request The request value.
void scheduleSong(const Queued& request)
{
    PendingSong& p = pending_song;
    p.slot = request.index;
    p.armed = 0;
    p.lastPosition = 0;
    p.target = 0;
    if (!request.playing || request.quantization == QuantOff) {
        p.mode = Immediate;
    } else if (request.quantization == QuantPatternEnd) {
        p.mode = PatternEnd;
    } else {
        p.mode = Timed;
        p.target = nextTick(request.tick, quantumTicks(request.quantization));
    }
    p.active = 1;
}

/// @brief Drains queued ring requests into pending launches or direct pattern edits.
/// @param project Project record address.
/// @param controller The controller value.
void drain(u32 project, u32 controller)
{
    while (queue_tail != queue_head) {
        const u8 tail = queue_tail;
        Queued request{};
        request.track = queue[tail].track;
        request.index = queue[tail].index;
        request.playing = queue[tail].playing;
        request.quantization = queue[tail].quantization;
        request.tick = queue[tail].tick;
        request.op = queue[tail].op;
        request.value = queue[tail].value;
        queue_tail = static_cast<u8>((tail + 1u) % kQueueSize);
        if (request.op == OpScene) {
            if (request.index < kScenes) {
                scheduleScene(request);
            }
            continue;
        }
        if (request.op == OpSong) {
            if (request.index < kSongEntries) {
                scheduleSong(request);
            }
            continue;
        }
        if (request.track >= kTracks) {
            continue;
        }
        if (request.op == OpLength) {
            setPatternLength(project, request.track, request.index, request.value, controller);
            continue;
        }
        if (request.op == OpCopy) {
            copyPattern(project, request.track, request.index, request.value);
            continue;
        }
        if (request.op == OpDelete) {
            delete_pending[request.track] = 0;
            deletePattern(project, request.track, request.index, controller);
            continue;
        }
        if (request.op == OpDouble) {
            doublePattern(project, request.track, request.index, controller);
            continue;
        }
        if (request.op == OpCreate || request.index == kPatterns) {
            const u32 stored = count(project, request.track);
            if (!createPattern(project, request.track, stored)) {
                continue;
            }
            request.index = static_cast<u8>(stored);
        }
        if (request.index >= kPatterns) {
            continue;
        }
        if (!holds(request.index, count(project, request.track))) {
            continue;
        }
        schedule(request);
    }
}

/// @brief Applies due pending pattern launches for all tracks.
/// @param controller The controller value.
/// @param project Project record address.
void process(u32 controller, u32 project)
{
    const bool playing = playingNow();
    for (u32 track = 0; track < kTracks; ++track) {
        Pending& p = pending[track];
        if (!p.active) {
            continue;
        }
        if (!holds(p.index, count(project, track))) {
            p.active = 0;
            continue;
        }
        bool due = false;
        if (!playing || p.mode == Immediate) {
            due = true;
        } else if (p.mode == Timed) {
            due = static_cast<i32>(word(kTicks96) - p.target) >= 0;
        } else {
            const u32 length = stock<u32(u32)>(kPatternLength)(track);
            if (!length) {
                due = true;
            } else {
                const i32 position = stock<i32(u32, u32)>(kPosition)(controller, track);
                if (!p.armed) {
                    p.lastPosition = position;
                    p.armed = 1;
                } else if (position < p.lastPosition) {
                    due = true;
                } else {
                    p.lastPosition = position;
                }
            }
        }
        if (!due) {
            continue;
        }
        const u32 live = project + kSceneOffset + byte(project + kSceneByte) * kSceneBytes;
        if (byte(live + track) == p.index) {
            p.active = 0;
            continue;
        }
        launch(controller, project, track, p.index);
        p.active = 0;
    }
}

/// @brief Adds one request to the bounded MIDI ring when there is room.
/// @param track Track index (0 to 15).
/// @param index Index to select or inspect.
/// @param op The op value.
/// @param value Value to apply.
/// @return Result of the operation.
bool enqueueRequest(u8 track, u8 index, u8 op, u8 value)
{
    const u8 head = queue_head;
    const u8 next = static_cast<u8>((head + 1u) % kQueueSize);
    if (next == queue_tail) {
        return false; // full: drop this request
    }
    queue[head].track = track;
    queue[head].index = index;
    queue[head].playing = playingNow() ? 1 : 0;
    queue[head].quantization = launch_quantization;
    queue[head].tick = word(kTicks96);
    queue[head].op = op;
    queue[head].value = value;
    queue_head = next;
    return true;
}

/// @brief Queues a pattern launch request for a track.
/// @param track Track index (0 to 15).
/// @param index Index to select or inspect.
void enqueue(u8 track, u8 index)
{
    enqueueRequest(track, index, OpLaunch, 0);
}

/// @brief Queues a scene launch request.
/// @param scene Scene number.
void enqueueScene(u8 scene)
{
    const u8 head = queue_head;
    const u8 next = static_cast<u8>((head + 1u) % kQueueSize);
    if (next == queue_tail) {
        return; // full: drop this request
    }
    queue[head].track = 0;
    queue[head].index = scene;
    queue[head].playing = playingNow() ? 1 : 0;
    queue[head].quantization = launch_scene_quantization;
    queue[head].tick = word(kTicks96);
    queue[head].op = OpScene;
    queue[head].value = 0;
    queue_head = next;
}

/// @brief Queues a song entry cue.
/// @param slot Slot number.
void enqueueSong(u8 slot)
{
    const u8 head = queue_head;
    const u8 next = static_cast<u8>((head + 1u) % kQueueSize);
    if (next == queue_tail) {
        return; // full: drop this request
    }
    queue[head].track = 0;
    queue[head].index = slot;
    queue[head].playing = playingNow() ? 1 : 0;
    queue[head].quantization = launch_scene_quantization;
    queue[head].tick = word(kTicks96);
    queue[head].op = OpSong;
    queue[head].value = 0;
    queue_head = next;
}

/// @brief Applies a pending scene launch at its boundary.
/// @param controller The controller value.
/// @param project Project record address.
void processScene(u32 controller, u32 project)
{
    PendingScene& p = pending_scene;
    if (!p.active) {
        return;
    }
    bool due = false;
    if (!playingNow() || p.mode == Immediate) {
        due = true;
    } else if (p.mode == Timed) {
        due = static_cast<i32>(word(kTicks96) - p.target) >= 0;
    } else {
        const u32 track = byte(OPXY_STOCK(840a0534));
        const u32 length = track < kTracks ? stock<u32(u32)>(kPatternLength)(track) : 0;
        if (!length) {
            due = true;
        } else {
            const i32 position = stock<i32(u32, u32)>(kPosition)(controller, track);
            if (!p.armed) {
                p.lastPosition = position;
                p.armed = 1;
            } else if (position < p.lastPosition) {
                due = true;
            } else {
                p.lastPosition = position;
            }
        }
    }
    if (!due) {
        return;
    }
    p.active = 0;
    if (byte(project + kSceneByte) == p.scene) {
        return;
    }
    stock<void(u32, u32)>(kSceneSelect)(p.scene, 0);
    stock<void(u32, u32, u32)>(kSceneRefresh)(controller, p.scene, 0);
    stock<void()>(kSceneRefreshTracks)();
    stock<void()>(kSceneDirty)();
}

/// @brief Applies a pending song entry cue at its boundary.
/// @param controller The controller value.
/// @param project Project record address.
void processSong(u32 controller, u32 project)
{
    PendingSong& p = pending_song;
    if (!p.active) {
        return;
    }
    bool due = false;
    if (!playingNow() || p.mode == Immediate) {
        due = true;
    } else if (p.mode == Timed) {
        due = static_cast<i32>(word(kTicks96) - p.target) >= 0;
    } else {
        const u32 track = byte(OPXY_STOCK(840a0534));
        const u32 length = track < kTracks ? stock<u32(u32)>(kPatternLength)(track) : 0;
        if (!length) {
            due = true;
        } else {
            const i32 position = stock<i32(u32, u32)>(kPosition)(controller, track);
            if (!p.armed) {
                p.lastPosition = position;
                p.armed = 1;
            } else if (position < p.lastPosition) {
                due = true;
            } else {
                p.lastPosition = position;
            }
        }
    }
    if (!due) {
        return;
    }
    p.active = 0;
    const u32 song = byte(project + 7u) & 0x0fu;
    if (song >= kSongCount) {
        return;
    }
    const u32 base = project + kSongOffset + song * kSongBytes;
    u32 length = word(base + kSongLengthOffset);
    if (length > kSongEntries) {
        length = kSongEntries;
    }
    if (p.slot >= length) {
        return;
    }
    stock<void()>(kSongModeClear)();
    *at<u32>(kSongPosition) = p.slot;
    *at<u32>(kSongPositionSecond) = p.slot;
    *at<u8>(kSongStarted) = 1;
    if (byte(kSongPlaying) == 0) {
        stock<void(u32)>(kSongPlay)(controller);
    } else {
        stock<void(u32)>(kSongTick)(controller);
    }
    stock<void()>(kSongRedraw)();
}
} // namespace

void ensureSettings()
{
    loadSettings();
}

bool enabled()
{
    return launch_enabled != 0;
}

void setEnabled(bool on)
{
    loadSettings();
    const u8 value = on ? 1 : 0;
    if (launch_enabled == value) {
        return;
    }
    launch_enabled = value;
    if (!value) {
        clearPending();
        queue_head = queue_tail = 0;
    }
    saveSettings();
}

u32 quantization()
{
    return launch_quantization < QuantizationChoices ? launch_quantization : Quant32;
}

void setQuantization(u32 value)
{
    loadSettings();
    if (!validQuantization(value)) {
        return;
    }
    if (launch_quantization == value) {
        return;
    }
    launch_quantization = static_cast<u8>(value);
    saveSettings();
}

u32 newPatternLength()
{
    return validPatternBars(launch_new_pattern_bars) ? launch_new_pattern_bars : 1u;
}

void setNewPatternLength(u32 bars)
{
    loadSettings();
    if (!validPatternBars(bars)) {
        return;
    }
    if (launch_new_pattern_bars == bars) {
        return;
    }
    launch_new_pattern_bars = static_cast<u8>(bars);
    saveSettings();
}
u32 defaultKeyMode()
{
    return KeyModeKeysPage;
}
void setDefaultKeyMode(u32)
{
    // Legacy setter: Keys mode always starts on the keys page. Expanded view
    // is only reached by pressing Keys again while in Keys mode.
}

u32 sceneQuantization()
{
    return launch_scene_quantization < QuantizationChoices ? launch_scene_quantization : Quant32;
}

void setSceneQuantization(u32 value)
{
    loadSettings();
    if (!validQuantization(value)) {
        return;
    }
    if (launch_scene_quantization == value) {
        return;
    }
    launch_scene_quantization = static_cast<u8>(value);
    saveSettings();
}

u32 rootNote()
{
    return launch_root < RootChoices ? launch_root : 0;
}

void setRootNote(u32 value)
{
    loadSettings();
    if (!validRoot(value)) {
        return;
    }
    if (launch_root == value && !launch_brain) {
        return;
    }
    launch_root = static_cast<u8>(value);
    launch_brain = 0;
    saveSettings();
}

u32 scale()
{
    return launch_scale < ScaleChoices && launch_scale != ScaleBrain ? launch_scale
                                                                     : ScaleChromatic;
}

void setScale(u32 value)
{
    loadSettings();
    if (!validScale(value)) {
        return;
    }
    if (launch_scale == value && !launch_brain) {
        return;
    }
    launch_scale = static_cast<u8>(value);
    launch_brain = 0;
    saveSettings();
}

// Custom scale mask: bit 0 is the root and is always on.
u32 customMask()
{
    loadSettings();
    return (launch_custom_mask & 0x0fffu) | 1u;
}

void setCustomMask(u32 value)
{
    loadSettings();
    const u32 mask = (value & 0x0fffu) | 1u;
    if (launch_custom_mask == mask) {
        return;
    }
    launch_custom_mask = mask;
    saveSettings();
}

void setCustomKey(u32 valueRoot, u32 valueMask)
{
    loadSettings();
    if (!validRoot(valueRoot)) {
        return;
    }
    const u32 mask = (valueMask & 0x0fffu) | 1u;
    if (launch_root == valueRoot && launch_scale == ScaleCustom && launch_custom_mask == mask &&
        !launch_brain) {
        return;
    }
    launch_root = static_cast<u8>(valueRoot);
    launch_custom_mask = mask;
    launch_scale = ScaleCustom;
    launch_brain = 0;
    saveSettings();
}

u32 customScaleSlot(u32 slot)
{
    loadSettings();
    if (slot >= kCustomScaleSlots || !(launch_custom_slot_valid & (1u << slot))) {
        return 0;
    }
    return (launch_custom_slots[slot] & 0x0fffu) | 1u;
}

bool saveCustomScaleSlot(u32 slot, u32 value)
{
    loadSettings();
    if (slot >= kCustomScaleSlots) {
        return false;
    }
    const u32 mask = (value & 0x0fffu) | 1u;
    const u8 bit = static_cast<u8>(1u << slot);
    if ((launch_custom_slot_valid & bit) && launch_custom_slots[slot] == mask) {
        return true;
    }
    launch_custom_slots[slot] = mask;
    launch_custom_slot_valid = static_cast<u8>(launch_custom_slot_valid | bit);
    saveSettings();
    return true;
}

bool deleteCustomScaleSlot(u32 slot)
{
    loadSettings();
    if (slot >= kCustomScaleSlots) {
        return false;
    }
    const u8 bit = static_cast<u8>(1u << slot);
    if (!(launch_custom_slot_valid & bit)) {
        return false;
    }
    launch_custom_slots[slot] = 0;
    launch_custom_slot_valid = static_cast<u8>(launch_custom_slot_valid & static_cast<u8>(~bit));
    saveSettings();
    return true;
}

void setCustomScale(u32 value)
{
    loadSettings();
    const u32 mask = (value & 0x0fffu) | 1u;
    if (launch_scale == ScaleCustom && launch_custom_mask == mask && !launch_brain) {
        return;
    }
    launch_scale = ScaleCustom;
    launch_custom_mask = mask;
    launch_brain = 0;
    saveSettings();
}

u32 longPress()
{
    return validLongPress(launch_long_press) ? launch_long_press : LongPressLong;
}

void setLongPress(u32 choice)
{
    loadSettings();
    if (!validLongPress(choice)) {
        return;
    }
    if (launch_long_press == choice) {
        return;
    }
    launch_long_press = static_cast<u8>(choice);
    saveSettings();
}

bool brain()
{
    return launch_brain != 0;
}

void setBrain(bool on)
{
    loadSettings();
    const u8 value = on ? 1 : 0;
    if (launch_brain == value) {
        return;
    }
    launch_brain = value;
    saveSettings();
}

bool autoCapture()
{
    loadSettings();
    return launch_auto_capture != 0;
}
void setAutoCapture(bool on)
{
    loadSettings();
    const u8 value = on ? 1u : 0u;
    if (launch_auto_capture == value) {
        return;
    }
    launch_auto_capture = value;
    saveSettings();
}
u32 track11Mode()
{
    loadSettings();
    return launch_track11_mode <= Track11ModeDrums ? launch_track11_mode : Track11ModeKeys;
}
void setTrack11Mode(u32 value)
{
    loadSettings();
    if (!validTrack11Mode(value)) {
        return;
    }
    if (launch_track11_mode == value) {
        return;
    }
    launch_track11_mode = static_cast<u8>(value);
    saveSettings();
}
u32 sceneOrder()
{
    return launch_scene_order <= SceneAscending ? launch_scene_order : SceneDescending;
}

void setSceneOrder(u32 value)
{
    loadSettings();
    if (!validSceneOrder(value)) {
        return;
    }
    if (launch_scene_order == value) {
        return;
    }
    launch_scene_order = static_cast<u8>(value);
    saveSettings();
}

void projectDefaults()
{
    loadSettings();
    setKeyValues(config_root, config_scale, config_brain, config_custom_mask);
}

u32 projectState(u32* out)
{
    if (!out) {
        return 0;
    }
    loadSettings();
    out[0] = rootNote();
    out[1] = scale();
    out[2] = brain() ? 1u : 0u;
    out[3] = customMask();
    out[4] = quantization();
    out[5] = sceneQuantization();
    out[6] = newPatternLength();
    out[7] = sceneOrder();
    out[8] = longPress();
    out[9] = autoCapture() ? 1u : 0u;
    out[10] = track11Mode();
    out[11] = launch_enabled ? 1u : 0u;
    out[12] = launch_custom_slot_valid & 0x7fu;
    for (u32 i = 0; i < kCustomScaleSlots; ++i) {
        out[13 + i] = (launch_custom_slot_valid & (1u << i))
                          ? ((launch_custom_slots[i] & kScaleCustomAll) | 1u)
                          : 0u;
    }
    return kProjectStateWords;
}

void projectSet(u32 root, u32 scale, u32 brain, u32 mask)
{
    loadSettings();
    const u32 fixed = (mask & kScaleCustomAll) | 1u;
    if (!validProjectKeyScale(root, scale, brain, fixed)) {
        return;
    }
    setKeyValues(root, scale, brain, fixed);
}

void projectSetState(const u32* values)
{
    if (!values) {
        return;
    }
    loadSettings();
    const u32 root = values[0];
    const u32 scale = values[1];
    const u32 brain = values[2];
    const u32 mask = (values[3] & kScaleCustomAll) | 1u;
    if (!validProjectKeyScale(root, scale, brain, mask)) {
        return;
    }
    if (!validQuantization(values[4]) || !validQuantization(values[5]) ||
        !validPatternBars(values[6]) || !validSceneOrder(values[7]) || !validLongPress(values[8]) ||
        values[9] > 1u || !validTrack11Mode(values[10]) || values[11] > 1u || values[12] > 0x7fu) {
        return;
    }
    setKeyValues(root, scale, brain, mask);
    launch_quantization = static_cast<u8>(values[4]);
    launch_scene_quantization = static_cast<u8>(values[5]);
    launch_new_pattern_bars = static_cast<u8>(values[6]);
    launch_scene_order = static_cast<u8>(values[7]);
    launch_long_press = static_cast<u8>(values[8]);
    launch_auto_capture = static_cast<u8>(values[9]);
    launch_track11_mode = static_cast<u8>(values[10]);
    launch_enabled = static_cast<u8>(values[11]);
    launch_custom_slot_valid = static_cast<u8>(values[12] & 0x7fu);
    for (u32 i = 0; i < kCustomScaleSlots; ++i) {
        const u32 slotMask = (values[13 + i] & kScaleCustomAll) | 1u;
        launch_custom_slots[i] = (launch_custom_slot_valid & (1u << i)) ? slotMask : 0u;
    }
    rememberKeyScale();
}

u32 patternCount(u32 track)
{
    const u32 project = word(kProject);
    if (!project || word(kProject + 4) || track >= kTracks) {
        return 0;
    }
    const u32 stored = count(project, track);
    return stored > kPatterns ? kPatterns : stored;
}

// One pattern's length is its record's first byte in 16th steps: 16 steps per
// bar. Bars are clamped to 1..8 for the LED display.
u32 patternBars(u32 track, u32 pattern)
{
    const u32 project = word(kProject);
    if (!project || word(kProject + 4) || track >= kTracks || pattern >= kPatterns) {
        return 0;
    }
    const u32 stored = count(project, track);
    if (stored > kPatterns || pattern >= stored) {
        return 0;
    }
    const u32 steps = byte(block(project, track) + pattern * kPatternBytes);
    if (!steps) {
        return 0;
    }
    const u32 bars = (steps + kPatternStepsPerBar - 1u) / kPatternStepsPerBar;
    return bars >= 1u && bars <= kPatternBars ? bars : 0;
}

// The track's current pattern position in pattern ticks (480 per step at
// scale 1) gives the bar that plays now. A 4/4 bar is 16 steps.
u32 patternPlayingBar(u32 track)
{
    const u32 project = word(kProject);
    if (!project || word(kProject + 4) || track >= kTracks || !playingNow()) {
        return 0;
    }
    const u32 scene = byte(project + kSceneByte);
    if (scene >= kScenes) {
        return 0;
    }
    const u32 live = project + kSceneOffset + scene * kSceneBytes;
    const u32 bars = patternBars(track, byte(live + track));
    if (!bars) {
        return 0;
    }
    const i32 position = stock<i32(u32, u32)>(kPosition)(kController, track);
    if (position < 0) {
        return 1u;
    }
    const u32 bar = static_cast<u32>(position) / (480u * kPatternStepsPerBar);
    return bar % bars + 1u;
}

u32 patternRemainingTicks(u32 track)
{
    const u32 project = word(kProject);
    if (!project || word(kProject + 4) || track >= kTracks || !playingNow()) {
        return 0;
    }
    const u32 scene = byte(project + kSceneByte);
    if (scene >= kScenes) {
        return 0;
    }
    const u32 live = project + kSceneOffset + scene * kSceneBytes;
    const u32 pattern = byte(live + track);
    const u32 stored = count(project, track);
    if (stored > kPatterns || pattern >= stored) {
        return 0;
    }
    const u32 steps = byte(block(project, track) + pattern * kPatternBytes);
    if (!steps || steps > kMaxSteps) {
        return 0;
    }
    const u32 loop = steps * kStepTicks;
    if (!loop) {
        return 0;
    }
    i32 position = stock<i32(u32, u32)>(kPosition)(kController, track);
    if (position < 0) {
        position = 0;
    }
    const u32 rest = loop - (static_cast<u32>(position) % loop);
    return rest ? rest : loop;
}

bool patternEmpty(u32 track, u32 pattern)
{
    const u32 project = word(kProject);
    if (!project || word(kProject + 4) || track >= kTracks || pattern >= kPatterns) {
        return false;
    }
    const u32 stored = count(project, track);
    if (stored > kPatterns || pattern >= stored) {
        return false;
    }
    const notes::Container& container =
        *at<const notes::Container>(block(project, track) + pattern * kPatternBytes + kNotesOffset);
    return container.count == 0;
}

u32 queued(u32 track)
{
    if (!launch_enabled || track >= kTracks || !pending[track].active) {
        return 0;
    }
    return static_cast<u32>(pending[track].index) + 1u;
}

u32 queuedScene()
{
    if (!launch_enabled || !pending_scene.active) {
        return 0;
    }
    return static_cast<u32>(pending_scene.scene) + 1u;
}

// The playing step (0..15) inside the active bar of the current pattern.
u32 patternPlayingStep(u32 track)
{
    const u32 project = word(kProject);
    if (!project || word(kProject + 4) || track >= kTracks || !playingNow()) {
        return 0xffffffffu;
    }
    const u32 scene = byte(project + kSceneByte);
    if (scene >= kScenes) {
        return 0xffffffffu;
    }
    const u32 live = project + kSceneOffset + scene * kSceneBytes;
    const u32 bars = patternBars(track, byte(live + track));
    if (!bars) {
        return 0xffffffffu;
    }
    const i32 position = stock<i32(u32, u32)>(kPosition)(kController, track);
    if (position < 0) {
        return 0u;
    }
    return (static_cast<u32>(position) / 480u) % 16u;
}

u32 queuedSong()
{
    if (!launch_enabled || !pending_song.active) {
        return 0;
    }
    return static_cast<u32>(pending_song.slot) + 1u;
}

void queueCreate(u32 track)
{
    if (!launch_enabled || track >= kTracks) {
        return;
    }
    enqueueRequest(static_cast<u8>(track), static_cast<u8>(kPatterns), OpCreate, 0);
}

void queueLength(u32 track, u32 pattern, u32 bars)
{
    if (!launch_enabled || track >= kTracks || pattern >= kPatterns || !validPatternBars(bars)) {
        return;
    }
    enqueueRequest(static_cast<u8>(track), static_cast<u8>(pattern), OpLength,
                   static_cast<u8>(bars));
}

void queueDouble(u32 track, u32 pattern)
{
    if (!launch_enabled || track >= kTracks || pattern >= kPatterns) {
        return;
    }
    enqueueRequest(static_cast<u8>(track), static_cast<u8>(pattern), OpDouble, 0);
}

void repairEditPages()
{
    const u32 project = word(kProject);
    if (!project || word(kProject + 4)) {
        return;
    }
    const u32 scene = byte(project + kSceneByte);
    if (scene >= kScenes) {
        return;
    }
    const u32 live = project + kSceneOffset + scene * kSceneBytes;
    for (u32 track = 0; track < kTracks; ++track) {
        const u32 stored = count(project, track);
        if (stored < 1 || stored > kPatterns) {
            continue;
        }
        const u32 pattern = byte(live + track);
        if (pattern >= stored) {
            continue;
        }
        const u32 record = block(project, track) + pattern * kPatternBytes;
        const u32 oldPage = byte(record + kEditedFlag) & kEditPageMask;
        repairRecordPage(project, track, pattern, record);
        if ((byte(record + kEditedFlag) & kEditPageMask) != oldPage) {
            stock<void(u32)>(kRefresh)(track);
        }
    }
}

void queueCopy(u32 track, u32 source, u32 target)
{
    if (!launch_enabled || track >= kTracks || source >= kPatterns || target >= kPatterns ||
        source == target) {
        return;
    }
    enqueueRequest(static_cast<u8>(track), static_cast<u8>(source), OpCopy,
                   static_cast<u8>(target));
}

void queueDelete(u32 track, u32 pattern)
{
    if (!launch_enabled || track >= kTracks || pattern >= kPatterns || delete_pending[track]) {
        return;
    }
    if (enqueueRequest(static_cast<u8>(track), static_cast<u8>(pattern), OpDelete, 0)) {
        delete_pending[track] = 1;
    }
}

void controlChange(u32 number, u32 value)
{
    if (!launch_enabled) {
        return;
    }
    Request request{};
    if (!requestFor(number, value, request)) {
        return;
    }
    enqueue(static_cast<u8>(request.track), static_cast<u8>(request.index));
}

void queueScene(u32 scene)
{
    if (!launch_enabled || scene >= kScenes) {
        return;
    }
    enqueueScene(static_cast<u8>(scene));
}

void queueSong(u32 slot)
{
    if (!launch_enabled || slot >= kSongEntries) {
        return;
    }
    enqueueSong(static_cast<u8>(slot));
}

void controllerUpdate(u32 controller)
{
    loadSettings();
    const u32 project = word(kProject);
    if (!launch_enabled) {
        clearPending();
        queue_head = queue_tail = 0;
        return;
    }
    if (!project || word(kProject + 4)) {
        clearPending();
        queue_head = queue_tail = 0;
        return;
    }
    if (project != pending_project) {
        clearPending();
        pending_project = project;
    }
    drain(project, controller);
    process(controller, project);
    processScene(controller, project);
    processSong(controller, project);
}

} // namespace pattern_cc
} // namespace platform
} // namespace opxy

// 8d58e712, stock's control-change handler: the CC number and its value.
void sdkPatternCcControlChange(opxy::u32 number, opxy::u32 value)
{
    opxy::platform::pattern_cc::controlChange(number, value);
}

// 8d5986c0, stock's controller update: paste the launches whose time came.
void sdkPatternCcControllerUpdate(opxy::u32 controller)
{
    opxy::platform::pattern_cc::controllerUpdate(controller);
}

// The extension grid reads the queued pattern of a track for its LEDs.
opxy::u32 sdkPatternCcQueued(opxy::u32 track)
{
    return opxy::platform::pattern_cc::queued(track);
}

// Per-project key and scale (project_companion.cpp, open-xy.launchpad).
void sdkPatternCcProjectReset()
{
    opxy::platform::pattern_cc::projectDefaults();
}

opxy::u32 sdkPatternCcProjectGet(opxy::u32* out)
{
    return opxy::platform::pattern_cc::projectState(out);
}

void sdkPatternCcProjectSet(opxy::u32 root, opxy::u32 scale, opxy::u32 brain, opxy::u32 mask)
{
    opxy::platform::pattern_cc::projectSet(root, scale, brain, mask);
}
