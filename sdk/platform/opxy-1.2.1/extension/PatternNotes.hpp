#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/extension/PatternNotes.hpp>

#include "../runtime/StockSymbol.hpp"
#include "PatternCc.hpp"
// The pattern_notes capability (docs/extensions.md#patterns-from-pad-notes).
// A pad note names one track and pattern: column c is track c + 1 in the
// current bank, row r (top first) is pattern r + 1 on the current page.
// Pattern view: Up/Down (CC 91/92) select pages 1..8 or 9..16; Left/Right
// (CC 93/94) select track banks 1..8 or 9..16. In Pattern view the selected
// track's column highlights only the pattern playing there: purple (49) when
// it has notes and dim pink (58) when empty; other patterns keep their normal
// colours. Right-column buttons top to bottom are the same in Pattern view
// and Scene mode: Performance (CC 89) opens and keeps Performance on a tap or
// only while held (inert in User settings mode); View (CC 79) turns the
// bottom row into bars 1..8 of the active pattern (tap a bar to set its length,
// hold temporary, tap latches); 69 opens the 64-step sequencer page in
// Pattern view and Keys mode (hold temporary, tap latches) and is the held
// Scene Label modifier in Scene mode; Mute (CC 59) shows bottom-row mute pads
// while held or latched (dim red 7 unmuted, red 5 muted; the Mute pad is dim
// red 7 with no muted tracks and pulsing red when any track is muted); Send 1
// (CC 49) and Send 2 (CC 39) are FX I/II; Mixer (CC 29) is volume; and Shift
// (CC 19) is white in every mode. Shift + Left opens the alternative
// right-column mode (in Pattern view a row launcher: each right-column pad
// launches a whole grid row of patterns on the current bank and page; in Keys
// mode a track selector: each right-column pad selects a Keys track, Up/Down
// pick tracks 1..8 or 9..16); the whole column turns dim blue and Right arrow
// restores the primary column. Pressing a send or mixer button in Pattern view shows its
// temporary fader page on every track column at once; a release without a fader
// change latches the page with persistent values, while changing a value held
// previews live and restores the saved live values on release. In Keys mode
// Send 1, Send 2 and Mixer switch grid column 8 to that fader for the active
// track (tap the same button to close, another to switch; hold to preview live
// and restore the previous value and view on release); Expanded view has no
// column 8 fader view, so Send 1, Send 2 and Mixer do nothing there while the
// Shift pad still works. Opening a Keys fader view closes a latched or held
// pattern launch overlay. Empty
// existing patterns are dim white; with Shift held, only the next pattern pad
// is green, and tapping it creates and launches the next pattern. Scene mode
// (CC 96, green) shows the 32 stock song slots on the top four rows (playhead
// slot pulsing white, next append slot dim while a scene pad is held) and 32
// scenes per page on the bottom four rows; Left/Right step the scene page
// (0..3). Holding a scene pad and pressing a song slot appends that scene to
// the song; tapping a used scene plays and loops it, and tapping a used song
// slot cues and plays from that slot at the selected launch quantization.
// The third right-column button (CC 69) is the held Label modifier: it cycles
// that scene's colour on tap, pulses all its song instances while held, and
// blocks play and edits. The top song row shows a queued cue pulsing in its
// colour. Holding Scene while
// tapping an empty scene or Session saves the active scene there or to the
// next empty scene; releasing Scene after a save returns to Pattern view.
// Shift + long press in Scene/Song mode arms a used scene or song slot red and
// pulsing; a second press deletes it (removing a scene's song entries), and
// any other pad cancels it. Shift + long press on a pattern pad arms it to
// pulse red; a second press deletes that pattern. Releasing
// Session selects Pattern view on release. Keys mode (CC 97) follows the XY's
// selected (active) track across tracks 1 to 16 (the track selector can select
// a Keys track independently; it stays selected until another track is chosen
// there or the XY actively selects another track, which snaps back) and maps
// an isomorphic grid, with per-track octave; on a drum track the 6x4 sample
// box plays the 24 drum
// samples, the top corner holds the same subpages as the keys page, with
// Double at row_up 6 column 4, Clear notes at row_up 6 column 5, Clear
// parameters at row_up 6 column 6 and the red Undo pad fixed at row_up 5
// column 6 on every Keys subpage (long press and release to undo the last
// recorded playing), and five green velocity pads sit in column 7 rows 4 to 8
// (row_up 4 down to 0): levels 127, 96 (default), 64, 32 and 1 from top to
// bottom. A tap selects a level and the selected pad pulses. Tracks 1-8 on
// the Keys page have two green pitch bend pads at column 7 rows 7 and 8
// (row_up 1 up and row_up 0 down; no centre pad or mod-wheel mode). The right-column Keys Mute
// modifier (CC 59) replaces Shift + drum pad on the drum page: tap latches and hold is temporary,
// then drum pads toggle mute; it is inert on the instrument grid and in expanded view. The top
// corner cycles with Left/Right through BAR -> ARP -> SNAPSHOT
// -> BAR. BAR is the default: row_up 7 columns 0..3 are bars 1..4 and row_up 6
// columns 0..3 are bars 5..8 (long press sets the active track's current
// pattern length). ARP controls occupy columns 0..3. SNAPSHOT spans both rows
// and all eight columns as two 2x4 groups: the left group holds 7 parameter
// snapshots and a yellow modulator at row 2 column 4 (row_up 6 column 3); the
// right group holds 7 filter snapshots (tracks 1..8 only) and a light
// blue-green modulator at row 2 column 8 (row_up 6 column 7). Snapshot pads
// save on long press then press, recall on tap and delete on Shift + long
// press then press; holding a modulator pad and pressing one stored snapshot
// in its group modulates from the current settings to that snapshot over the
// time left in the playing pattern, with the active slot green (21) and the
// target pulsing red (5). With Auto Capture Settings on, unsaved starting
// settings are saved to the next empty slot first. Parameter pads are dim
// yellow (14) empty and amber (9) stored; filter pads are dim pink (58) empty
// and purple (49) stored. Double and Clear work only while the BAR page is open, and page
// changes queue the stock popup with the page name (BAR, ARP, SNAPSHOT) as a
// reminder. A long press
// on Double (lit light blue-green when the active pattern is 4 bars or less)
// arms it pulsing red; a second press doubles the loop by cloning bars 1..N
// into bars N+1..2N, and any other pad or button cancels. Clear pads are dim
// amber; a long press arms them pulsing and a second press of the same pad
// clears notes or parameters. Column 8 shows the active column 8 view in all
// eight rows: blank by default (column 8 shows no track patterns), then
// velocity, track volume (row 0 is off) and the FX I/II sends chosen with
// Shift+Right, Send 1/Send 2/Mixer taps, or a held Send/Mixer preview;
// the right-column View pad (CC 79) fills the whole column with a pattern
// launch overlay for patterns 1..8 or 9..16, following the active pattern (tap
// latches, hold is temporary). In the launch overlay the Shift pad gates the
// next-pattern create pad. On
// an instrument track Keys mode always starts on the keys page: a 6x6
// isomorphic grid, the same subpages, Bar-page Double/Clear, fixed Undo, two
// green pitch bend pads in column 7 rows 7 and 8 (row_up 1 up, row_up 0 down;
// no centre pad) and the same full-height column 8 views. Tracks 9-16 use
// custom Keys pages: track 9 two-octave F keyboard with fixed BAR submenu,
// Brain track mask on row 4 and Undo; track 10 punch-in FX; track 14 tape keys
// and five-step tape mix faders; tracks 11-12 and 15-16 blank. Track 13 uses
// the regular Keys page. Pressing
// Keys again while in Keys mode toggles to expanded view, which shows only the
// 8x8 isomorphic grid; leaving Keys mode returns to the keys page. A track
// whose machine is named loopview uses this normal Keys view too; a dedicated
// loopview layout is not implemented. Expanded view ignores Left/Right. User
// (CC 98) selects settings: root, scale, Brain, custom
// scale, launch quantization, new pattern length, scene launch quantization
// and scene order. A mute affects the whole track and survives pattern
// changes; it dims every pad that would be lit, keeping any pulse. With Launch
// XY off, controls pass to stock except User can still open settings to enable
// Launch XY.
namespace opxy {
namespace platform {
namespace pattern_notes {

const u32 kPages = 2;
const u32 kRowsPerPage = 8;
const u32 kPads = 64;

// The Launchpad Mini MK3 top buttons in Programmer mode.
const u32 kArrowUp = 91;
const u32 kArrowDown = 92;
const u32 kArrowLeft = 93;
const u32 kArrowRight = 94;
const u32 kSession = 95;
const u32 kScene = 96;
const u32 kKeys = 97;
const u32 kUser = 98;
// The Launchpad Pro MK3 Programmer mode buttons. The Pro has a different
// physical layout; launchpad_pro translates these to the Mini CC numbers so
// the same page and mode logic drives both pads.
const u32 kProShiftCc = 90;
const u32 kProLeftCc = 91;
const u32 kProRightCc = 92;
const u32 kProSessionCc = 93;
const u32 kProKeysCc = 94;
const u32 kProChordCc = 95;
const u32 kProCustomCc = 96;
const u32 kProSequencerCc = 97;
const u32 kProProjectsCc = 98;
const u32 kProLogo = 99;
const u32 kProUpCc = 80;
const u32 kProDownCc = 70;
const u32 kProRecordCc = 10;
const u32 kProPlayCc = 20;
const u32 kProPatternCc = 89;
const u32 kProStepsCc = 79;
const u32 kProViewCc = 69;
const u32 kProVelocityCc = 59;
const u32 kProSend1Cc = 49;
const u32 kProSend2Cc = 39;
const u32 kProMixerCc = 29;
const u32 kProPrintCc = 19;
const u32 kProSetupCc = 1;
const u32 kProMuteCc = 2;
const u32 kProVolumeCc = 4;
const u32 kProSendsCc = 6;
const u32 kProDeviceCc = 7;
const u32 kProTrackSelectFirstCc = 101;
const u32 kProTrackSelectLastCc = 108;
// Logical controls that exist only on the Pro: the column 8 velocity view
// button and the eight track select buttons. They use values above any MIDI
// CC so they cannot clash with a real controller.
const u32 kProVelocityViewLogical = 0x100;
const u32 kProTrackSelectLogicalBase = 0x110;
const u32 kProCcInert = 0xffffffffu;
// The right column CCs: 89 (top) to 19 (bottom), step 10.
const u32 kTrackTopCc = 89;
const u32 kTrackBottomCc = 19;
const u32 kTrackStep = 10;
// Keys mode follows the XY's selected track across all 16 tracks.
const u32 kKeysTracks = pattern_cc::kTracks;
// Right column (top to bottom CC 89, 79, 69, 59, 49, 39, 29, 19): 89 opens
// Performance (tap latches, hold is temporary), 79 opens the Pattern bar view
// or Keys pattern launch overlay (tap latches, hold is temporary), 69 opens
// the 64-step sequencer page in Pattern view and Keys mode (tap latches, hold
// is temporary) and is the held Scene Label modifier in Scene mode, 59 is the
// Mute pad, 49/39 are Send 1/Send 2, 29 is Mixer and 19 is the white Shift
// pad. The bar view and mute
// pads work in Session and Scene mode. In Keys mode Send 1/Send 2/Mixer turn
// column 8 into the active track's fader instead of showing all track columns.
const u32 kPatternPerformanceCc = 89;
const u32 kPatternViewCc = 79;
const u32 kPatternSeqCc = 69;
const u32 kPatternMuteCc = 59;
const u32 kPatternShiftPadCc = 19;
const u32 kPatternMixerCc = 29;
const u32 kPatternSend1Cc = 49;
const u32 kPatternSend2Cc = 39;
const u32 kPatternLengthBars = 4;
// Scene/Song mode: the third right-column button is the held Label modifier.
const u32 kSceneLabelCc = 69;
inline u32 sceneModifierBit(u32 number)
{
    if (number == kSceneLabelCc) {
        return opxy::pattern_notes::kSceneModifierLabel;
    }
    return 0;
}
const u32 kPatternSend1Param = 22;
const u32 kPatternSend2Param = 23;
const u32 kPatternSendModeOff = 0;
const u32 kPatternSendModeFx1 = 1;
const u32 kPatternSendModeFx2 = 2;
const u32 kPatternSendModeVolume = 3;
const u32 kPatternSendLevels = 8;
// The mixer and send faders use all eight pads of a column: rows 0 (bottom,
// off) to 7 (top, maximum) are eight equal linear Q31 steps. Stock's default
// volume maps to row_up 5 (third from the top).
const u32 kPatternVolumeParam = 41;
const u32 kPatternVolumeRowMute = 0;
const u32 kPatternVolumeLevels = 8;
// Every long press uses the saved long press time: short 150 ms, medium
// 250 ms or long 350 ms (default).
inline u32 buttonHoldUs()
{
    return pattern_cc::longPressUs(pattern_cc::longPress());
}
inline u32 faderModeForCc(u32 number)
{
    if (number == kPatternMixerCc) {
        return kPatternSendModeVolume;
    }
    if (number == kPatternSend1Cc) {
        return kPatternSendModeFx1;
    }
    if (number == kPatternSend2Cc) {
        return kPatternSendModeFx2;
    }
    return kPatternSendModeOff;
}
// Session always selects Pattern view on release. Performance moved to the
// right-column Performance pad (CC 89); a second Session press no longer opens
// or closes Performance.
inline u32 sessionReleaseMode(u32)
{
    return opxy::pattern_notes::kModePatterns;
}
// A tap on a fader button toggles its latched page: the same button closes it,
// and another button switches to its own page.
inline u32 faderToggleAfter(u32 current, u32 number)
{
    const u32 mode = faderModeForCc(number);
    if (!mode) {
        return current;
    }
    return current == mode ? kPatternSendModeOff : mode;
}
inline bool faderRestoreAllowed(u32 currentProject, u32 currentGeneration, u32 savedProject,
                                u32 savedGeneration)
{
    return currentProject && currentProject == savedProject && currentGeneration == savedGeneration;
}
// The eight fader rows from bottom (0, off) to top (7, 100%) in stock's Q31
// track-parameter units.
inline i32 patternSendLevelWord(u32 level)
{
    static const i32 words[kPatternSendLevels] = {0x00000000, 0x12492492, 0x24924924, 0x36db6db6,
                                                  0x49249249, 0x5b6db6db, 0x6db6db6d, 0x7fffffff};
    return words[level < kPatternSendLevels ? level : kPatternSendLevels - 1];
}
inline u32 patternSendFaderRow(u32 value)
{
    if (value > 0x7fffffffu) {
        value = 0x7fffffffu;
    }
    u32 best = 0;
    u32 bestDelta = 0xffffffffu;
    for (u32 level = 0; level < kPatternSendLevels; ++level) {
        const u32 word = static_cast<u32>(patternSendLevelWord(level));
        const u32 delta = word > value ? word - value : value - word;
        if (delta < bestDelta) {
            best = level;
            bestDelta = delta;
        }
    }
    return best;
}
// Stock's track volume is a linear Q31 gain: its CC 7 handler maps 0..127 to
// 0..0x7fffffff linearly (16909320 * value + (value >> 4)). Use the same
// linear steps from the bottom row (0, off) to the top maximum (0x7fffffff).
inline i32 patternVolumeLevelWord(u32 rowUp)
{
    if (!rowUp) {
        return 0;
    }
    if (rowUp >= kPatternVolumeLevels - 1u) {
        return 0x7fffffff;
    }
    // floor(row_up * 0x7fffffff / 7) with 32-bit arithmetic only: the macOS
    // toolchain has no 64-bit division runtime. 0x7fffffff = 7 * 306783378 + 1
    // and row_up is 1..6, so the fractional part never carries.
    return static_cast<i32>(rowUp * 306783378u);
}
inline u32 patternVolumeFaderRow(u32 value)
{
    if (value > 0x7fffffffu) {
        value = 0x7fffffffu;
    }
    u32 best = 0;
    u32 bestDelta = 0xffffffffu;
    for (u32 rowUp = 0; rowUp < kPatternVolumeLevels; ++rowUp) {
        const u32 word = static_cast<u32>(patternVolumeLevelWord(rowUp));
        const u32 delta = word > value ? word - value : value - word;
        if (delta < bestDelta) {
            best = rowUp;
            bestDelta = delta;
        }
    }
    return best;
}
inline bool patternLengthBar(u32 number, u32& bars)
{
    if (number > kTrackTopCc || (kTrackTopCc - number) % kTrackStep) {
        return false;
    }
    const u32 index = (kTrackTopCc - number) / kTrackStep;
    if (index >= kPatternLengthBars) {
        return false;
    }
    bars = index + 1;
    return true;
}
const u32 kTrackBanks = 2;
const u32 kTracksPerBank = 8;

using opxy::pattern_notes::kKeysColumn8Blank;
using opxy::pattern_notes::kKeysColumn8None;
using opxy::pattern_notes::kKeysColumn8Send1;
using opxy::pattern_notes::kKeysColumn8Send2;
using opxy::pattern_notes::kKeysColumn8Velocity;
using opxy::pattern_notes::kKeysColumn8Volume;
using opxy::pattern_notes::kKeysCornerArp;
using opxy::pattern_notes::kKeysCornerBars;
using opxy::pattern_notes::kKeysCornerNone;
using opxy::pattern_notes::kKeysCornerSnapshot;
using opxy::pattern_notes::kLedArpOption;
using opxy::pattern_notes::kLedArpToggle;
using opxy::pattern_notes::kLedBlackKey;
using opxy::pattern_notes::kLedBrain;
using opxy::pattern_notes::kLedBrainTrack;
using opxy::pattern_notes::kLedClear;
using opxy::pattern_notes::kLedCustomEdit;
using opxy::pattern_notes::kLedCustomOff;
using opxy::pattern_notes::kLedCustomSlot;
using opxy::pattern_notes::kLedDouble;
using opxy::pattern_notes::kLedDrumMute;
using opxy::pattern_notes::kLedKeyMode;
using opxy::pattern_notes::kLedLongPress;
using opxy::pattern_notes::kLedNewPatternLength;
using opxy::pattern_notes::kLedOutOfScale;
using opxy::pattern_notes::kLedPatternBar;
using opxy::pattern_notes::kLedPerformancePercussion;
using opxy::pattern_notes::kLedPitchBendDown;
using opxy::pattern_notes::kLedPitchBendUp;
using opxy::pattern_notes::kLedQuant;
using opxy::pattern_notes::kLedScale;
using opxy::pattern_notes::kLedSceneColourMask;
using opxy::pattern_notes::kLedSceneColourShift;
using opxy::pattern_notes::kLedSceneCurrent;
using opxy::pattern_notes::kLedSceneDelete;
using opxy::pattern_notes::kLedSceneOrder;
using opxy::pattern_notes::kLedScenePulse;
using opxy::pattern_notes::kLedSceneQuant;
using opxy::pattern_notes::kLedSceneQueued;
using opxy::pattern_notes::kLedSceneUsed;
using opxy::pattern_notes::kLedSeqPlaying;
using opxy::pattern_notes::kLedSeqStep;
using opxy::pattern_notes::kLedSnapshotMorphA;
using opxy::pattern_notes::kLedSnapshotMorphB;
using opxy::pattern_notes::kLedSnapshotPad;
using opxy::pattern_notes::kLedSnapshotParameter;
using opxy::pattern_notes::kLedSnapshotTransition;
using opxy::pattern_notes::kLedSongNext;
using opxy::pattern_notes::kLedSongPlayhead;
using opxy::pattern_notes::kLedSongSlot;
using opxy::pattern_notes::kLedTapeMix;
using opxy::pattern_notes::kLedUndo;
using opxy::pattern_notes::kLedWhiteKey;
using opxy::pattern_notes::kModeKeys;
using opxy::pattern_notes::kModePatterns;
using opxy::pattern_notes::kModePerformance;
using opxy::pattern_notes::kModeScenes;
using opxy::pattern_notes::kModeSettings;
using opxy::pattern_notes::kRightModePrimary;
using opxy::pattern_notes::kRightModeRows;
using opxy::pattern_notes::kRightModeTracks;
using opxy::pattern_notes::kSceneModifierLabel;
using opxy::pattern_notes::kScenePageSize;
using opxy::pattern_notes::kSceneSongSlots;
using opxy::pattern_notes::kSceneUiPages;
using opxy::pattern_notes::kSceneUiScenes;
using opxy::pattern_notes::kSnapshotRoleArmed;
using opxy::pattern_notes::kSnapshotRoleDelete;
using opxy::pattern_notes::kSnapshotRoleEmpty;
using opxy::pattern_notes::kSnapshotRoleMask;
using opxy::pattern_notes::kSnapshotRoleShift;
using opxy::pattern_notes::kSnapshotRoleStored;
const u32 kModes = 5;

// Scene mode bottom four rows (row_up 0..3) show page * 32 + scene. Order 0
// (descending, default) starts the page at the top of the bottom block
// (row_up 3) and runs down; order 1 (ascending) starts at row_up 0 and runs up.
inline bool sceneForPad(u32 column, u32 rowUp, u32 order, u32 page, u32& scene)
{
    if (column >= 8 || rowUp >= 4 || order > 1 || page >= kSceneUiPages) {
        return false;
    }
    const u32 row = order ? rowUp : 3u - rowUp;
    scene = page * kScenePageSize + row * 8u + column;
    return scene < kSceneUiScenes;
}
inline u32 scenePageStep(u32 current, i32 direction)
{
    if (direction > 0) {
        return current + 1u < kSceneUiPages ? current + 1u : current;
    }
    if (direction < 0) {
        return current ? current - 1u : current;
    }
    return current;
}
// Scene mode top four rows (row_up 4..7) show the 32 song slots: row_up 7 is
// slots 0..7 and row_up 4 is slots 24..31.
const u32 kSongOffset = 0x5401bc;
const u32 kSongBytes = 0x68;
const u32 kSongLengthOffset = 0x60;
const u32 kSongLoopOffset = 0x64;
const u32 kSongCount = 14;
const u32 kSongEntries = 96;
/// @brief Stock song position word, when a song is cued.
OPXY_STOCK_AT(kSongPosition, 860c9b40);
/// @brief Redraw the stock song page after a song edit.
OPXY_STOCK_AT(kSongRedraw, 8d55adf0);
inline bool songSlotCell(u32 column, u32 rowUp, u32& slot)
{
    if (column >= 8 || rowUp < 4) {
        return false;
    }
    slot = (7u - rowUp) * 8u + column;
    return true;
}
// Pad state for a scene slot: 0 when unused, so an empty scene stays dark;
// otherwise bit 0 is set, with bit 16 for the current and bit 17 for used.
inline u32 sceneLedState(bool current, bool used)
{
    if (!used) {
        return 0;
    }
    return 1u | kLedSceneUsed | (current ? kLedSceneCurrent : 0u);
}
// Keys mode has one octave per track. Track 3 (index 2) starts one octave down,
// where stock usually puts a bass track; every other track starts at 0.
const i32 kOctaveMin = -4;
const i32 kOctaveMax = 6;
const u32 kDefaultOctaveTrack = 2;
inline i32 defaultKeyOctave(u32 track)
{
    return track == kDefaultOctaveTrack ? -1 : 0;
}

inline bool gridCell(u32 note, u32& column, u32& rowUp)
{
    const u32 tens = note / 10;
    const u32 units = note % 10;
    if (tens < 1 || tens > 8 || units < 1 || units > 8) {
        return false;
    }
    rowUp = tens - 1;
    column = units - 1;
    return true;
}
inline bool requestForBank(u32 note, u32 page, u32 bank, u32& track, u32& pattern)
{
    u32 column;
    u32 rowUp;
    if (!gridCell(note, column, rowUp) || page >= kPages || bank >= kTrackBanks) {
        return false;
    }
    track = bank * kTracksPerBank + column;
    pattern = page * kRowsPerPage + (7 - rowUp);
    return true;
}
inline bool requestFor(u32 note, u32 page, u32& track, u32& pattern)
{
    return requestForBank(note, page, 0, track, pattern);
}
inline u32 pageAfter(u32 number, u32 value, u32 current)
{
    if (!value) {
        return current;
    }
    if (number == kArrowUp) {
        return 0;
    }
    if (number == kArrowDown) {
        return 1;
    }
    return current;
}
inline u32 bankAfter(u32 number, u32 value, u32 current)
{
    if (!value) {
        return current;
    }
    if (number == kArrowLeft) {
        return 0;
    }
    if (number == kArrowRight) {
        return 1;
    }
    return current;
}
inline u32 modeAfter(u32 number, u32 value, u32 current)
{
    if (!value) {
        return current;
    }
    if (number == kScene) {
        return kModeScenes;
    }
    if (number == kKeys) {
        return kModeKeys;
    }
    if (number == kUser) {
        return kModeSettings;
    }
    return current;
}
inline bool rightColumnCc(u32 number)
{
    return number >= kTrackBottomCc && number <= kTrackTopCc &&
           (number - kTrackBottomCc) % kTrackStep == 0;
}
inline bool launchpadCc(u32 number)
{
    return rightColumnCc(number) || (number >= kArrowUp && number <= kUser);
}
// Every physical button on the Launchpad Pro MK3 in Programmer mode: the top
// row (CC 90..99), left column (CC 80..10), right column (CC 89..19) and the
// two bottom rows (CC 101..108 track select, CC 1..8 track controls).
inline bool proButtonCc(u32 number)
{
    if (number >= 1 && number <= 8) {
        return true;
    }
    if (number >= 10 && number <= 99 && number % 10 == 0) {
        return true;
    }
    if (number >= 91 && number <= 99) {
        return true;
    }
    if (rightColumnCc(number)) {
        return true;
    }
    return number >= kProTrackSelectFirstCc && number <= kProTrackSelectLastCc;
}
// Translate one Pro button press into its logical function. alt_mode keeps the
// right column raw so the existing right-column row launcher and Keys track
// selector index arithmetic works on the physical pads.
inline u32 proLogicalCc(u32 number, u32 mode, bool altMode)
{
    if (altMode && rightColumnCc(number)) {
        return number;
    }
    switch (number) {
        case kProShiftCc:
            return kPatternShiftPadCc;
        case kProUpCc:
            return kArrowUp;
        case kProDownCc:
            return kArrowDown;
        case kProLeftCc:
            return kArrowLeft;
        case kProRightCc:
            return kArrowRight;
        case kProSessionCc:
            return kSession;
        case kProKeysCc:
            return kKeys;
        case kProChordCc:
            return kProCcInert;
        case kProCustomCc:
            return kPatternPerformanceCc;
        case kProSetupCc:
            return kUser;
        case kProProjectsCc:
            return kScene;
        case kProSequencerCc:
        case kProStepsCc:
            return (mode == kModePatterns || mode == kModeKeys) ? kPatternSeqCc : kProCcInert;
        case kProPatternCc:
            return kPatternPerformanceCc;
        case kProViewCc:
            return kPatternViewCc;
        case kProVelocityCc:
            if (mode == kModeScenes) {
                return kSceneLabelCc;
            }
            if (mode == kModeKeys) {
                return kProVelocityViewLogical;
            }
            return kProCcInert;
        case kProMuteCc:
            return kPatternMuteCc;
        case kProVolumeCc:
            return kPatternMixerCc;
        case kProSendsCc:
            return kPatternSend1Cc;
        case kProDeviceCc:
            return kPatternSend2Cc;
        case kProTrackSelectFirstCc:
        case kProTrackSelectFirstCc + 1u:
        case kProTrackSelectFirstCc + 2u:
        case kProTrackSelectFirstCc + 3u:
        case kProTrackSelectFirstCc + 4u:
        case kProTrackSelectFirstCc + 5u:
        case kProTrackSelectFirstCc + 6u:
        case kProTrackSelectFirstCc + 7u:
            return kProTrackSelectLogicalBase + (number - kProTrackSelectFirstCc);
        default:
            return kProCcInert;
    }
}
inline i32 octaveAfter(u32 number, u32 value, i32 current)
{
    if (!value) {
        return current;
    }
    if (number == kArrowUp) {
        return current < kOctaveMax ? current + 1 : current;
    }
    if (number == kArrowDown) {
        return current > kOctaveMin ? current - 1 : current;
    }
    return current;
}

// The 12-bit pitch-class sets of stock's two Brain families. A triad-family
// scale can be rotated to any member note; Brain stores the parent root and
// the key as two words, so the seven notes come from the family set.
const u32 kBrainMajorMask = 0x0ab5u;
const u32 kBrainMinorMask = 0x0b35u;

const u32 kSettingsBrainColumn = 7;
const u32 kSettingsBrainRow = 7;
// The bottom three rows are four 2x3 page-setting groups. Group 0 (columns 0
// and 1) holds the current page settings; the other three groups stay free for
// future page settings. Group 0 holds launch quantization (row 6 column 1,
// row_up 2 column 0), new pattern length next to it (row 6 column 2), long
// press time (row 6 column 3), scene launch quantization in row 6 column 4 and
// scene order next to it in row 6 column 5. The old default Keys layout pad at
// row 6 column 7 is removed.
const u32 kSettingsGroupColumns = 2;
const u32 kSettingsGroupRows = 3;
const u32 kSettingsGroups = 4;
const u32 kSettingsLaunchQuantColumn = 0;
const u32 kSettingsLaunchQuantRow = 2;
const u32 kSettingsNewPatternLengthColumn = 1;
const u32 kSettingsNewPatternLengthRow = 2;
const u32 kSettingsLongPressColumn = 2;
const u32 kSettingsLongPressRow = 2;
const u32 kSettingsSceneQuantColumn = 3;
const u32 kSettingsSceneQuantRow = 2;
const u32 kSettingsSceneOrderColumn = 4;
const u32 kSettingsSceneOrderRow = 2;
// Auto Capture Settings: row 6 column 6 (row_up 2 column 5), default off.
const u32 kSettingsAutoCaptureColumn = 5;
const u32 kSettingsAutoCaptureRow = 2;
// Track 11 mode: row 6 column 7 (row_up 2 column 6): Keys or Drums.
const u32 kSettingsTrack11Column = 6;
const u32 kSettingsTrack11Row = 2;
inline bool settingsTrack11Cell(u32 column, u32 rowUp)
{
    return column == kSettingsTrack11Column && rowUp == kSettingsTrack11Row;
}
inline bool settingsRootCell(u32 column, u32 rowUp, u32& pitch)
{
    if (rowUp == 6 && column < 7) {
        static const u8 white[7] = {0, 2, 4, 5, 7, 9, 11};
        pitch = white[column];
        return true;
    }
    if (rowUp == 7) {
        if (column == 0) {
            pitch = 1;
        } else if (column == 1) {
            pitch = 3;
        } else if (column == 3) {
            pitch = 6;
        } else if (column == 4) {
            pitch = 8;
        } else if (column == 5) {
            pitch = 10;
        } else {
            return false;
        }
        return true;
    }
    return false;
}
inline bool settingsBrainCell(u32 column, u32 rowUp)
{
    return column == kSettingsBrainColumn && rowUp == kSettingsBrainRow;
}
// Custom scale pad below chromatic: column 0, row_up 4 (row 4, column 1).
// The seven pads to its right in the same row are the custom scale save slots.
// Hold an empty or filled slot for the long press time to start it flashing,
// press it again to save the current custom scale there, or press any other
// pad to cancel. Hold a saved slot with Shift for the long press time to start
// it flashing red; a second press deletes it. A short tap on a saved slot
// recalls that custom scale.
const u32 kSettingsCustomColumn = 0;
const u32 kSettingsCustomRow = 4;
const u32 kSettingsCustomSlots = 7;
const u32 kSettingsCustomSlotFirstColumn = 1;
inline bool settingsCustomCell(u32 column, u32 rowUp)
{
    return column == kSettingsCustomColumn && rowUp == kSettingsCustomRow;
}
inline bool settingsCustomSlotCell(u32 column, u32 rowUp, u32& slot)
{
    if (rowUp != kSettingsCustomRow || column < kSettingsCustomSlotFirstColumn ||
        column >= kSettingsCustomSlotFirstColumn + kSettingsCustomSlots) {
        return false;
    }
    slot = column - kSettingsCustomSlotFirstColumn;
    return true;
}
inline bool settingsScaleCell(u32 column, u32 rowUp, u32& scale)
{
    if (rowUp != 5 || column >= 8) {
        return false;
    }
    static const u8 modes[8] = {pattern_cc::ScaleChromatic, pattern_cc::ScaleMajor,
                                pattern_cc::ScaleDorian,    pattern_cc::ScalePhrygian,
                                pattern_cc::ScaleLydian,    pattern_cc::ScaleMixo,
                                pattern_cc::ScaleMinor,     pattern_cc::ScaleLocrian};
    scale = modes[column];
    return true;
}
inline bool settingsQuantCell(u32 column, u32 rowUp)
{
    return column == kSettingsLaunchQuantColumn && rowUp == kSettingsLaunchQuantRow;
}
inline bool settingsNewPatternLengthCell(u32 column, u32 rowUp)
{
    return column == kSettingsNewPatternLengthColumn && rowUp == kSettingsNewPatternLengthRow;
}
inline bool settingsLongPressCell(u32 column, u32 rowUp)
{
    return column == kSettingsLongPressColumn && rowUp == kSettingsLongPressRow;
}
inline bool settingsSceneQuantCell(u32 column, u32 rowUp)
{
    return column == kSettingsSceneQuantColumn && rowUp == kSettingsSceneQuantRow;
}
inline bool settingsSceneOrderCell(u32 column, u32 rowUp)
{
    return column == kSettingsSceneOrderColumn && rowUp == kSettingsSceneOrderRow;
}
inline bool settingsAutoCaptureCell(u32 column, u32 rowUp)
{
    return column == kSettingsAutoCaptureColumn && rowUp == kSettingsAutoCaptureRow;
}
inline bool brainMode(u32 parentRoot, u32 key, u32 family, u32& root, u32& mask, u32& mode)
{
    if (parentRoot >= 12 || key >= 12 || family >= 2) {
        return false;
    }
    static const u8 majorIntervals[7] = {0, 2, 4, 5, 7, 9, 11};
    static const u8 minorIntervals[7] = {0, 2, 4, 5, 8, 9, 11};
    const u8* intervals = family ? minorIntervals : majorIntervals;
    const u32 delta = (key + 12u - parentRoot) % 12u;
    mode = 7;
    for (u32 i = 0; i < 7; ++i) {
        if (intervals[i] == delta) {
            mode = i;
            break;
        }
    }
    if (mode >= 7) {
        return false;
    }
    const u32 parent = family ? kBrainMinorMask : kBrainMajorMask;
    mask = delta ? ((parent >> delta) | (parent << (12u - delta))) & 0x0fffu : parent;
    root = key;
    return true;
}
inline bool pitchInMask(u32 note, u32 root, u32 mask)
{
    if (root >= 12) {
        return false;
    }
    return ((mask >> ((note + 12u - root) % 12u)) & 1u) != 0;
}
inline u32 keyNoteMask(u32 column, u32 rowUp, u32 root, u32 mask, i32 octave = 0)
{
    if (column >= 8 || rowUp >= 8 || root >= 12) {
        return 0xffffffffu;
    }
    if (octave < kOctaveMin || octave > kOctaveMax) {
        return 0xffffffffu;
    }
    u32 offset;
    if (!mask) {
        offset = column + 5u * rowUp;
    } else {
        // Any custom mask has 1 to 12 notes, always including root bit 0.
        u8 steps[12];
        u32 count = 0;
        for (u32 i = 0; i < 12; ++i) {
            if (mask & (1u << i)) {
                steps[count++] = static_cast<u8>(i);
            }
        }
        if (!count || steps[0] != 0) {
            return 0xffffffffu;
        }
        const u32 degree = column + 3u * rowUp;
        offset = (degree / count) * 12u + steps[degree % count];
    }
    const i32 note = 48 + static_cast<i32>(root) + static_cast<i32>(offset) + 12 * octave;
    return note >= 0 && note <= 127 ? static_cast<u32>(note) : 0xffffffffu;
}

// The 24 drum sample notes are MIDI 53 to 76. On a drum track they sit in a
// 6-column by 4-row box at the bottom-left of the grid.
const u32 kDrumFirstNote = 53;
const u32 kDrumNotes = 24;
const u32 kDrumColumns = 6;
const u32 kDrumRows = 4;
inline bool drumCell(u32 column, u32 rowUp, u32& note)
{
    if (column >= kDrumColumns || rowUp >= kDrumRows) {
        return false;
    }
    note = kDrumFirstNote + rowUp * kDrumColumns + column;
    return true;
}

// The punch-in FX track (track 9, 0-based, MIDI 53 to 76).
const u32 kPunchInTrack = 9;
const u32 kPunchFirstNote = 53;
// Keys page layout on an instrument track: a 6x6 isomorphic grid at the
// bottom-left, pitch bend pads in column 6 (row_up 0 down, row_up 1 center,
// row_up 2 up), the red Undo pad at column 6 row_up 5, and top-corner pages
// in row_up 6..7. BAR and ARP occupy columns 0..6 (column 7 stays the column
// 8 view). SNAPSHOT occupies both rows and all eight columns: 7 parameter
// snapshots plus yellow modulator in columns 0..3, 7 filter snapshots plus
// light blue-green modulator in columns 4..7. Left/Right arrows cycle BAR ->
// ARP -> SNAPSHOT -> BAR (BAR is the default). The BAR page holds bars 1..4 on
// row_up 7 and 5..8 on row_up 6 (with Double at row_up 6 column 4, Clear notes
// at row_up 6 column 5 and Clear parameters at row_up 6 column 6).
const u32 kHybridGridColumns = 6;
const u32 kHybridGridRows = 6;
inline bool hybridGridCell(u32 column, u32 rowUp)
{
    return column < kHybridGridColumns && rowUp < kHybridGridRows;
}
// Two green pitch-bend pads in column 7: row_up 2 (up) and row_up 0 (down).
// The middle cell (row_up 1) is dark and inert. On the drum page the column
// holds five velocity level pads instead (row_up 0..4).
const u32 kHybridBendColumn = 6;
const u32 kHybridBendUpRow = 2;
const u32 kHybridBendDownRow = 0;
inline bool hybridBendCell(u32 column, u32 rowUp, bool& up)
{
    if (column != kHybridBendColumn) {
        return false;
    }
    if (rowUp == kHybridBendUpRow) {
        up = true;
        return true;
    }
    if (rowUp == kHybridBendDownRow) {
        up = false;
        return true;
    }
    return false;
}
// Keys top-corner pages: pattern bar length (BAR, default), ARP and SNAPSHOT.
// Left/Right cycle them and wrap.
inline u32 keysCornerStep(u32 current, i32 direction)
{
    if (!direction) {
        return current;
    }
    if (direction > 0) {
        if (current == kKeysCornerBars) {
            return kKeysCornerArp;
        }
        if (current == kKeysCornerArp) {
            return kKeysCornerSnapshot;
        }
        return kKeysCornerBars;
    }
    if (current == kKeysCornerBars) {
        return kKeysCornerSnapshot;
    }
    if (current == kKeysCornerSnapshot) {
        return kKeysCornerArp;
    }
    return kKeysCornerBars;
}
// Arp page controls inside the 2x7 block: column 0 is on/off (row 7) and hold
// (row 6); columns 1 to 3 are up (row 7) and down (row 6) pairs for rate, type
// and range. Columns 4..6 are dark.
const u32 kHybridArpToggleColumn = 0;
const u32 kHybridArpToggleRow = 7;
inline bool hybridArpToggleCell(u32 column, u32 rowUp)
{
    return column == kHybridArpToggleColumn && rowUp == kHybridArpToggleRow;
}
const u32 kHybridArpHoldColumn = 0;
const u32 kHybridArpHoldRow = 6;
inline bool hybridArpHoldCell(u32 column, u32 rowUp)
{
    return column == kHybridArpHoldColumn && rowUp == kHybridArpHoldRow;
}
enum ArpControl {
    ArpRateDown = 0,
    ArpRateUp,
    ArpTypeUp,
    ArpTypeDown,
    ArpOctaveUp,
    ArpOctaveDown,
    ArpControlCount,
};
inline bool hybridArpControlCell(u32 column, u32 rowUp, ArpControl& control)
{
    if (column == 1 && (rowUp == 7 || rowUp == 6)) {
        control = rowUp == 7 ? ArpRateUp : ArpRateDown;
        return true;
    }
    if (column == 2 && (rowUp == 7 || rowUp == 6)) {
        control = rowUp == 7 ? ArpTypeUp : ArpTypeDown;
        return true;
    }
    if (column == 3 && (rowUp == 7 || rowUp == 6)) {
        control = rowUp == 7 ? ArpOctaveUp : ArpOctaveDown;
        return true;
    }
    return false;
}
// Snapshot page: two 2x4 groups across rows 6 and 7, all eight columns.
// The left group (columns 0..3) holds the 7 parameter (synth) snapshots and
// its modulator pad at row_up 6 column 3 (row 2 column 4, yellow). On regular
// tracks the right group (columns 4..7) holds the 7 filter snapshots and its
// modulator pad at row_up 6 column 7. On tracks 14..16 the right group holds
// level snapshots for that page's faders: tape mix levels (track 14), FX I
// send levels (track 15) or FX II send levels (track 16), with the same seven
// slots and modulator. In each group row_up 7 holds slots 0..3 and row_up 6
// columns 0..2 (or 4..6) hold slots 4..6.
// Parameter snapshots store the eight basic active engine parameters (track
// parameter words 0..7) for all 16 tracks. Filter snapshots store the filter
// on/off byte, filter type and four filter parameters for tracks 1..8 only.
// Level snapshots store all 8 tape mix levels or all 16 send levels.
// Long press a snapshot and press it again to store; a short tap recalls;
// Shift + long press then press deletes. Hold a modulator pad and press a
// stored snapshot in its group to modulate from the live settings to it over
// the playing pattern's remaining time.
const u32 kSnapshotColumns = 4;
const u32 kSnapshotRows = 2;
const u32 kSnapshotSlots = 7;
const u32 kSnapshotFilterTracks = 8;
const u32 kSnapshotSynthParams = 8;
const u32 kSnapshotFilterBank = 0;
const u32 kSnapshotParameterBank = 1;
// Level snapshot banks: 2 tape mix, 3 FX I send, 4 FX II send; 7 slots each.
const u32 kSnapshotTapeBank = 2;
const u32 kSnapshotSend1Bank = 3;
const u32 kSnapshotSend2Bank = 4;
const u32 kSnapshotBanks = 5;
const u32 kSnapshotLevels = 16;
inline bool snapshotLevelBankOk(u32 bank)
{
    return bank >= kSnapshotTapeBank && bank <= kSnapshotSend2Bank;
}
inline u32 snapshotLevelBank(u32 track)
{
    if (track == 13) {
        return kSnapshotTapeBank;
    }
    if (track == 14) {
        return kSnapshotSend1Bank;
    }
    if (track == 15) {
        return kSnapshotSend2Bank;
    }
    return 0xffffffffu;
}
inline u32 snapshotLevelCount(u32 bank)
{
    return bank == kSnapshotTapeBank ? kSnapshotFilterTracks : kSnapshotLevels;
}
inline u32 snapshotCellBank(u32 baseBank, u32 track)
{
    if (baseBank == kSnapshotFilterBank) {
        const u32 level = snapshotLevelBank(track);
        if (level != 0xffffffffu) {
            return level;
        }
    }
    return baseBank;
}
// Tracks 14..16 top-corner pages cycle BAR <-> SNAPSHOT.
inline u32 customCornerStep(u32 current, i32 direction)
{
    if (!direction) {
        return current;
    }
    return current == kKeysCornerSnapshot ? kKeysCornerBars : kKeysCornerSnapshot;
}
inline bool hybridSnapshotCell(u32 column, u32 rowUp, u32& bank, u32& slot)
{
    if (column >= 8 || rowUp < 6 || rowUp > 7) {
        return false;
    }
    const bool filter = column >= 4;
    const u32 local = filter ? column - 4u : column;
    if (rowUp == 6 && local == 3) {
        return false; // modulator pad
    }
    bank = filter ? kSnapshotFilterBank : kSnapshotParameterBank;
    slot = (rowUp == 7 ? 0u : 4u) + local;
    return slot < kSnapshotSlots;
}
inline bool hybridSnapshotModulatorCell(u32 column, u32 rowUp, u32& bank)
{
    if (rowUp != 6) {
        return false;
    }
    if (column == 3) {
        bank = kSnapshotParameterBank;
        return true;
    }
    if (column == 7) {
        bank = kSnapshotFilterBank;
        return true;
    }
    return false;
}
const u32 kFilterCutoffParam = 16;
const u32 kFilterResonanceParam = 17;
const u32 kFilterEnvelopeParam = 18;
const u32 kFilterKeyParam = 19;
const u32 kFilterFirstParam = kFilterCutoffParam;
const u32 kFilterParamCount = 4;
// Snapshot transition tick: one parameter step every 20 ms.
const u32 kMorphTickUs = 20000;
// The pattern bar-length page (the default top-corner page) uses a 2x4 block:
// row_up 7 columns 0..3 are bars 1 to 4 and row_up 6 columns 0..3 are bars 5
// to 8.
inline bool hybridBarCell(u32 column, u32 rowUp, u32& bar)
{
    if (column >= 4 || (rowUp != 6 && rowUp != 7)) {
        return false;
    }
    bar = (rowUp == 7 ? 0u : 4u) + column + 1u;
    return true;
}
// 64-step sequencer page (right-column pad CC 69 in Pattern view and Keys
// mode): the whole 8x8 grid shows four bars, two rows per bar. row_up 7/6 is
// the view's first bar (steps 1..8 on row_up 7, steps 9..16 on row_up 6), then
// row_up 5/4, 3/2 and 1/0. The view is bars 1..4 (seq_page_view 0) or bars
// 5..8 (seq_page_view 1).
inline u32 seqPageBar(u32 view, u32 rowUp)
{
    return (view & 1u) * 4u + (7u - rowUp) / 2u + 1u;
}
inline u32 seqPageStep(u32 column, u32 rowUp)
{
    return column + ((rowUp & 1u) ? 0u : 8u);
}
// The 2x3 top-right block (columns 4..6, row_up 6) holds Clear notes, Clear
// parameters and Double only while the pattern bar-length page is open. Clear
// notes is row 2 column 6 (row_up 6, column 5), Clear parameters is row 2
// column 7 (row_up 6, column 6) and Double is row_up 6 column 4. The red
// Undo pad stays at column 7 row 3 (column 6, row_up 5), above the three green
// pads, and is active on every Keys subpage.
const u32 kHybridClearNotesColumn = 5;
const u32 kHybridClearParamsColumn = 6;
const u32 kHybridClearRow = 6;
const u32 kHybridUndoColumn = 6;
const u32 kHybridUndoRow = 5;
const u32 kHybridDoubleColumn = 4;
const u32 kHybridDoubleRow = 6;
inline bool hybridUndoCell(u32 column, u32 rowUp)
{
    return column == kHybridUndoColumn && rowUp == kHybridUndoRow;
}
inline bool hybridClearNotesCell(u32 column, u32 rowUp)
{
    return column == kHybridClearNotesColumn && rowUp == kHybridClearRow;
}
inline bool hybridClearParamsCell(u32 column, u32 rowUp)
{
    return column == kHybridClearParamsColumn && rowUp == kHybridClearRow;
}
inline bool hybridDoubleCell(u32 column, u32 rowUp)
{
    return column == kHybridDoubleColumn && rowUp == kHybridDoubleRow;
}
// Column 8 view cycle in order: blank, velocity, volume, send 1, send 2.
// Shift + Right steps forward through the views and wraps.
inline u32 keysColumn8Step(u32 current, i32 direction)
{
    u32 views[5];
    u32 count = 0;
    views[count++] = kKeysColumn8Blank;
    views[count++] = kKeysColumn8Velocity;
    views[count++] = kKeysColumn8Volume;
    views[count++] = kKeysColumn8Send1;
    views[count++] = kKeysColumn8Send2;
    u32 index = count;
    for (u32 i = 0; i < count; ++i) {
        if (views[i] == current) {
            index = i;
            break;
        }
    }
    if (index >= count) {
        index = 0;
    }
    if (direction > 0) {
        return views[(index + 1u) % count];
    }
    if (direction < 0) {
        return views[index ? index - 1u : count - 1u];
    }
    return views[index];
}
// Velocity column 8 view rows 0 (bottom) to 7 (top): eight levels from quiet
// (16) to full (127). Keys notes default to row 7 (127); drum hits keep their
// own level, defaulting to row 5 (96) so the velocity modifier pads have room
// to raise and lower the hit.
const u32 kKeysVelocityLevels = 8;
const u32 kKeysVelocityDefaultRow = 7;
// Tracks 9..16 (zero-based 8..15) have custom Keys pages, except tracks 11
// and 13:
// 9: top 2 rows BAR submenu (no cycling) + brain row + 2-octave keyboard
// 10: bottom 3 rows copy Performance-mode punch-in FX, rest blank
// 11: regular Keys page, or the drum page when Track 11 mode is Drums
// 12: blank
// 13: regular Keys page (note grid, BAR/ARP/SNAPSHOT pages, pitch bend)
// 14: top 2 rows BAR/SNAPSHOT subpages, rows 3..5 three-step tape mix
//     faders (100/50/0%, 0% red), bottom 3 rows tape keys
// 15..16: top 2 rows BAR/SNAPSHOT subpages, bottom 6 rows six-step FX I /
//     FX II send faders for tracks 1..8 (Up/Down selects tracks 9..16)
const u32 kCustomKeysFirstTrack = 8;
// Tracks 11 (zero-based 10) and 13 (zero-based 12) use the regular Keys page.
const u32 kRegularKeysPageTrack = 12;
const u32 kRegularKeysTrack11 = 10;
inline bool customKeysTrack(u32 track)
{
    return track >= kCustomKeysFirstTrack && track < pattern_cc::kTracks &&
           track != kRegularKeysPageTrack && track != kRegularKeysTrack11;
}
// Tracks 14..16 (zero-based 13..15) have the 2x8 BAR/SNAPSHOT top menu.
inline bool customMenuTrack(u32 track)
{
    return track >= 13 && track <= 15;
}
// Track 9 keyboard: bottom four rows (row_up 0..3). Rows 8 and 6 (row_up 0
// and 2) are all white keys F G A B C D E F; rows 7 and 5 (row_up 1 and 3)
// are purple pads at columns 2, 3, 4 (0-based 1, 2, 3) and columns 6 and 7
// (0-based 5 and 6), mapped to F#, G#, A#, C#, D#. Starting note is F3 (53)
// plus the track octave (up/down arrows), like the XY keyboard.
inline bool brainKeysCell(u32 column, u32 rowUp, i32 octave, u32& note, bool& black)
{
    if (column >= 8 || rowUp > 3) {
        return false;
    }
    const i32 octaveShift = rowUp >= 2 ? 12 : 0;
    u32 offset = 0;
    black = false;
    if (rowUp == 0 || rowUp == 2) {
        static const u8 white[8] = {0, 2, 4, 5, 7, 9, 11, 12};
        offset = white[column];
    } else {
        black = true;
        if (column == 1) {
            offset = 1; // F#
        } else if (column == 2) {
            offset = 3; // G#
        } else if (column == 3) {
            offset = 5; // A#
        } else if (column == 5) {
            offset = 8; // C#
        } else if (column == 6) {
            offset = 10; // D#
        } else {
            return false;
        }
    }
    const i32 value = 53 + 12 * octave + octaveShift + static_cast<i32>(offset);
    if (value < 0 || value > 127) {
        return false;
    }
    note = static_cast<u32>(value);
    return true;
}
// Track 9 row 4 (row_up 4): columns 0..7 toggle which tracks 1..8 Brain
// controls. Active tracks are bright green; inactive tracks are dim red.
const u32 kBrainTrackRow = 4;
inline bool brainTrackCell(u32 column, u32 rowUp)
{
    return column < 8 && rowUp == kBrainTrackRow;
}
// Track 14 rows 3..5: three-step mix fader for tape track 1..8 using track
// parameter word 21 (tape input gain): row_up 3 = 0%, 4 = 50%, 5 = 100%.
const u32 kTapeMixParam = 21;
const u32 kTapeMixFirstRow = 3;
const u32 kTapeMixLevels = 3;
// Tracks 15..16 rows 3..8 (row_up 0..5): six-step send faders for FX I
// (track 15, parameter 22) or FX II (track 16, parameter 23) on the eight
// tracks of the selected bank.
const u32 kFxSendFirstTrack = 14;
const u32 kFxSendLevels = 6;
const u32 kFxFaderBanks = 2;
inline bool fxSendCell(u32 column, u32 rowUp, u32& step)
{
    if (column >= 8 || rowUp >= kFxSendLevels) {
        return false;
    }
    step = rowUp;
    return true;
}
inline u32 fxSendParam(u32 track)
{
    return track == kFxSendFirstTrack ? kPatternSend1Param : kPatternSend2Param;
}
inline i32 fxSendLevelWord(u32 step)
{
    static const i32 words[kFxSendLevels] = {0x00000000, 0x19999999, 0x33333333,
                                             0x4ccccccc, 0x66666666, 0x7fffffff};
    if (step >= kFxSendLevels) {
        step = kFxSendLevels - 1u;
    }
    return words[step];
}
inline u32 fxSendFaderRow(u32 value)
{
    if (value > 0x7fffffffu) {
        value = 0x7fffffffu;
    }
    u32 best = 0;
    u32 bestDelta = 0xffffffffu;
    for (u32 step = 0; step < kFxSendLevels; ++step) {
        const u32 word = static_cast<u32>(fxSendLevelWord(step));
        const u32 delta = word > value ? word - value : value - word;
        if (delta < bestDelta) {
            best = step;
            bestDelta = delta;
        }
    }
    return best;
}
// Track 14 bottom three rows (row_up 0..2): the 24 tape keys, bottom row
// lowest (MIDI 53..76), same notes as the Performance mode tape keys.
inline bool customTapeKeyCell(u32 column, u32 rowUp, u32& note)
{
    if (column >= 8 || rowUp >= 3u) {
        return false;
    }
    note = 53u + rowUp * 8u + column;
    return true;
}
inline bool tapeMixCell(u32 column, u32 rowUp, u32& step)
{
    if (column >= 8 || rowUp < kTapeMixFirstRow || rowUp >= kTapeMixFirstRow + kTapeMixLevels) {
        return false;
    }
    step = rowUp - kTapeMixFirstRow;
    return true;
}
inline i32 tapeMixLevelWord(u32 step)
{
    static const i32 words[kTapeMixLevels] = {0x00000000, 0x40000000, 0x7fffffff};
    if (step >= kTapeMixLevels) {
        step = kTapeMixLevels - 1u;
    }
    return words[step];
}
inline u32 tapeMixFaderRow(u32 value)
{
    if (value > 0x7fffffffu) {
        value = 0x7fffffffu;
    }
    u32 best = 0;
    u32 bestDelta = 0xffffffffu;
    for (u32 step = 0; step < kTapeMixLevels; ++step) {
        const u32 word = static_cast<u32>(tapeMixLevelWord(step));
        const u32 delta = word > value ? word - value : value - word;
        if (delta < bestDelta) {
            best = step;
            bestDelta = delta;
        }
    }
    return best;
}

inline u8 keysVelocityValue(u32 rowUp)
{
    static const u8 levels[kKeysVelocityLevels] = {16, 32, 48, 64, 80, 96, 112, 127};
    if (rowUp >= kKeysVelocityLevels) {
        rowUp = kKeysVelocityLevels - 1u;
    }
    return levels[rowUp];
}
// Arpeggio options: slot 0 speed (9 choices), slot 1 pattern (6 choices), slot
// 2 range (4 octaves). The stock readers bucket the Q31 words with the same
// formula as stock's discrete encoder turn.
const u32 kArpSpeedChoices = 9;
const u32 kArpPatternChoices = 6;
const u32 kArpRangeChoices = 4;
inline u32 arpOptionIndex(i32 value, u32 choices)
{
    if (choices < 2) {
        return 0;
    }
    const u32 v = value < 0 ? 0u : static_cast<u32>(value);
    const u32 bucket = ((v >> 16) * choices) >> 15;
    return bucket < choices ? bucket : choices - 1;
}
inline i32 arpOptionWord(u32 index, u32 choices)
{
    if (choices < 2) {
        return 0;
    }
    if (index >= choices) {
        index = choices - 1;
    }
    const u32 width = 0x7fffffffu / choices;
    return static_cast<i32>(index * width + width / 2);
}
// Next or previous arpeggiator choice, wrapping at both ends.
inline u32 arpStepIndex(u32 current, u32 choices, bool up)
{
    if (choices < 2) {
        return 0;
    }
    if (current >= choices) {
        current = choices - 1;
    }
    if (up) {
        return (current + 1u) % choices;
    }
    return current ? current - 1u : choices - 1u;
}
const i32 kArpHoldOn = 0x7fffffff;
// Performance mode: the 24 punch-in FX fill the bottom three rows (row_up 0 to
// 2) as two 4x3 groups. Columns 0 to 3 (bottom-left) are the 12 drum
// (percussion) effects, MIDI 53 to 64; columns 4 to 7 (bottom-right) are the
// 12 instrument (melodic) effects, MIDI 65 to 76. Each group runs left to
// right, top row first. Above them, rows 3 to 5 are the 24 chromatic keys for
// the tape track (track 14, zero-based 13), MIDI 53 to 76, bottom row lowest.
// The top two rows (row_up 6 and 7) are send holds for tracks 1 to 8: the top
// row (pink 82) holds Send 1 at maximum and the row below (purple 49) holds
// Send 2 at maximum; releasing restores the previous level.
const u32 kPerformanceRows = 3;
const u32 kPerformanceColumns = 4;
const u32 kPerformanceEffects = 12;
const u32 kInstrumentFirstNote = 65;
const u32 kTapeTrack = 13;
const u32 kTapeFirstNote = 53;
const u32 kTapeRows = 3;
const u32 kTapeNotes = 24;
const u32 kPerformanceSendLowRow = 6;
const u32 kPerformanceSendHighRow = 7;
// Performance send rows: row_up 7 (top, pink) sets Send 1 to maximum, row_up
// 6 (second row, purple) sets Send 2 to maximum. Each row restores only its
// own send when released.
inline bool performanceSendCellTrack(u32 column, u32 rowUp, i32& word)
{
    if (column >= 8 || (rowUp != kPerformanceSendLowRow && rowUp != kPerformanceSendHighRow)) {
        return false;
    }
    word = 0x7fffffff;
    return true;
}
inline bool performanceTapeCell(u32 column, u32 rowUp, u32& note)
{
    if (column >= 8 || rowUp < kPerformanceRows || rowUp >= kPerformanceRows + kTapeRows) {
        return false;
    }
    const u32 rowInGroup = rowUp - kPerformanceRows;
    note = kTapeFirstNote + rowInGroup * 8u + column;
    return true;
}
inline bool performanceSendCell(u32 column, u32 rowUp, i32& word)
{
    return performanceSendCellTrack(column, rowUp, word);
}
inline bool performanceCell(u32 column, u32 rowUp, u32& note)
{
    if (column >= 8 || rowUp >= kPerformanceRows) {
        return false;
    }
    const u32 rowFromTop = kPerformanceRows - 1u - rowUp;
    const bool instrument = column >= kPerformanceColumns;
    const u32 columnInGroup = instrument ? column - kPerformanceColumns : column;
    const u32 index = rowFromTop * kPerformanceColumns + columnInGroup;
    note = (instrument ? kInstrumentFirstNote : kPunchFirstNote) + index;
    return true;
}
inline bool performancePadGroup(u32 column, u32 rowUp, bool& instrument)
{
    u32 note = 0;
    if (!performanceCell(column, rowUp, note)) {
        return false;
    }
    instrument = column >= kPerformanceColumns;
    return true;
}

// The drum page's five velocity pads fill column 7 rows 1 to 5 (column 6,
// row_up 0..4): the top pad is maximum (127) and the bottom pad is very low
// (1). Tap one to select it; the selected pad pulses. Column 8 velocity in
// drum mode maps its eight rows to the nearest of the same five levels.
// The right-column Mute pad (CC 59) is a held or tap-latched modifier on the
// drum Keys page: tapping a drum pad while it is active turns that pad's level
// down to muted or restores its saved level. On the isomorphic instrument grid
// the Mute pad does nothing.
const u32 kDrumVelocityColumn = 6;
const u32 kDrumVelocityFirstRow = 0;
const u32 kDrumVelocityPads = 5;
const u32 kDrumVelocityDefaultLevel = 3;
const i32 kVolumeMutedDb = -30;
inline bool drumVelocityCell(u32 column, u32 rowUp, u32& level)
{
    if (column != kDrumVelocityColumn || rowUp >= kDrumVelocityPads) {
        return false;
    }
    level = rowUp;
    return true;
}
inline u8 drumVelocityValue(u32 level)
{
    static const u8 levels[kDrumVelocityPads] = {1, 32, 64, 96, 127};
    if (level >= kDrumVelocityPads) {
        level = kDrumVelocityPads - 1u;
    }
    return levels[level];
}
inline u32 drumVelocityFaderRow(u32 level)
{
    // Column 8 velocity view rows nearest each of the five pads.
    static const u8 rows[kDrumVelocityPads] = {0, 1, 4, 5, 7};
    if (level >= kDrumVelocityPads) {
        level = kDrumVelocityPads - 1u;
    }
    return rows[level];
}
inline u32 drumVelocityLevelForRow(u32 row)
{
    u32 best = kDrumVelocityDefaultLevel;
    u32 bestDelta = 0xffffffffu;
    for (u32 level = 0; level < kDrumVelocityPads; ++level) {
        const u32 marker = drumVelocityFaderRow(level);
        const u32 delta = row > marker ? row - marker : marker - row;
        if (delta < bestDelta) {
            best = level;
            bestDelta = delta;
        }
    }
    return best;
}
inline bool volumeMuted(i32 db)
{
    return db <= kVolumeMutedDb;
}

// Stock's scene flag byte marks a muted track with this bit; stock's own mute
// setter writes exactly 2 when muted and 0 when unmuted.
const u32 kMuteFlag = 0x02;
inline bool isMuted(u32 flags)
{
    return (flags & kMuteFlag) != 0;
}
inline u32 muteAfter(u32 flags)
{
    return isMuted(flags) ? 0 : kMuteFlag;
}

u32 noteOn(u8* record);
u32 noteOff(u8* record);

u32 page();
void setPage(u32 value);
u32 trackBank();
void setTrackBank(u32 value);
u32 mode();
void setMode(u32 value);
u32 sceneModifiers();
u32 keysCorner();
u32 keysColumn8();
u32 keysColumn8Fader();
u32 keysMute();
u32 keysPatternLaunch();
u32 keysPatternLaunchPage();
u32 patternRemainingTicks(u32 track);
u32 patternRemainingUs(u32 track);
u32 patternCreateShift();
u32 patternDeleteHold();
u32 selectedTrack();
u32 keysTrack();
u32 keysRecording();
u32 patternLengthHold();
u32 keyState(u32 column, u32 rowUp);
void keyStates(u32* states);
u32 keyOctave();
bool drumTrack();
bool enabled();
u32 brainNote(u32 track, u32 note, const void* flags);
void settingsPoll(u32 nowUs = 0);
void compactUsbMidiPackets(u8* data, u32 length);
void filterUsbMidiPackets(u8* request);

} // namespace pattern_notes
} // namespace platform
} // namespace opxy
