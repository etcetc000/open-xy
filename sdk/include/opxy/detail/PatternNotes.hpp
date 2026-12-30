#pragma once
#include <opxy/core/Types.hpp>

// The pattern_notes build capability (docs/extensions.md#patterns-from-pad-notes):
// the Launchpad Mini MK3 or Pro MK3 pad page (0: patterns 1 to 8, 1: patterns 9 to 16),
// (set_launchpad_pro(1) selects the Pro button translation and live pad velocity),
// track bank (0: tracks 1 to 8, 1: tracks 9 to 16), the view mode (0 Pattern
// view, 1 Keys mode, 2 Scene mode, 3 User pad settings, 4 Performance mode),
// the active track (0..15: stock's selected track in Pattern view and the Keys
// track in Keys mode, which the Keys track selector can detach from the XY
// selected track), and the pad LED state. Right-column CCs top to bottom: 89
// Performance (tap opens and keeps Performance, hold opens only while held,
// and it is inert in Scene and User settings mode), 79 View, 69 the 64-step
// sequencer page in Pattern view and Keys mode (tap latches, hold is
// temporary; the held Scene Label modifier in Scene mode), 59 Mute (pattern
// mute view in Pattern view; on the Keys drum page it is a held or tap-latched
// modifier that replaces Shift + drum pad to turn a drum pad's volume off and
// does nothing on the isomorphic instrument grid), 49 Send 1, 39 Send 2, 29
// Mixer and 19 Shift (white in every mode). Shift + Left opens the alternative
// right-column mode: in Pattern view each right-column pad launches a whole
// grid row of patterns (Session row launcher, like an Ableton scene), in Keys
// mode each pad selects a Keys track (track selector; Up/Down pick tracks 1..8
// or 9..16). The whole column turns dim blue while an alternative mode is open,
// and Right arrow returns the column to its primary function. A Keys track
// selected from the track selector stays until another track is selected there
// or the XY actively selects another track, which snaps Keys mode back to it. In Pattern view the View pad turns the bottom row into bars 1 to 8 of
// the active pattern (white inside its length, the playing bar pulsing green,
// dark past the length; tapping a bar sets the length) and the Mute pad turns
// the bottom row into track mute pads (dim red 7 unmuted, red 5 muted; the Mute
// pad is dim red 7 when no track is muted and pulsing red when any track is
// muted). Both views are temporary while held and latch on a tap. In Keys mode
// the View pad turns the whole of column 8 into a pattern launch overlay for
// the active track. The eight rows show patterns 1 to 8 when the track's
// active pattern is in 1 to 8, and patterns 9 to 16 when it is in 9 to 16;
// while Shift is held and the track has at least 8 patterns, the overlay shows
// the page with the next create slot (patterns 9 to 16). Shift gates creating
// the next pattern; hold is temporary and tap toggles. Opening a Keys fader
// view closes a latched or held overlay. In Pattern view
// pressing a send or mixer button shows a fader page on every track column:
// releasing it without a change latches the page with persistent values, while
// changing a value while held previews live and restores the previous live
// values on release. In Keys mode tapping Send 1, Send 2 or Mixer switches
// column 8 to that fader view for the active track, tapping the same button
// again closes it, and another switches it; holding one previews live values
// in column 8 only and restores them and the previous view on release. In
// Expanded view column 8 has no fader view, so Send 1, Send 2 and Mixer do
// nothing there; the Shift pad still works. Empty
// existing patterns are dim white; with the Shift pad held, only the next
// pattern pad is green and tapping it creates and launches the next pattern. Shift + long press on an existing pattern pad
// makes it pulse red; a second press deletes it and any other pad cancels; a
// short Shift tap launches the pattern on release. Scene/Song mode shows the
// top four rows (4x8 = 32 slots) as the stock song, with a pulsing white
// playhead on the playing slot, and the bottom four rows as 32 scenes per page;
// Left/Right step the scene page (0..3, clamped) through stock's 99 scenes. A
// tap on a used scene plays and loops it; a tap on a used song slot cues and
// starts playback from that slot. Holding a scene pad and pressing a song slot
// appends it. The top four right-column buttons are held modifiers: Play (CC
// 89) loops a scene or cues a song slot, Insert (CC 79) inserts the selected
// scene at the tapped slot (shifting later slots forward), Replace (CC 69)
// replaces only the tapped slot with the selected scene, and Label (CC 59)
// blocks play and edits: a tap cycles the scene colour and all its song
// instances, a hold pulses all its song instances. Holding Scene and tapping
// an empty scene saves the active scene there; holding Scene and tapping
// Session saves it to the next empty scene. Releasing Scene after a save
// returns to Pattern view. Shift + long press on a used scene or song slot pad
// makes it flash red; a second press deletes that scene (removing its song
// entries) or that song entry, and any other pad cancels. The Shift pad stays
// lit in Scene and User settings mode. In Keys mode on an instrument
// track, Keys mode always starts on the keys page and pressing Keys again
// toggles to expanded view, which shows only the 8x8 isomorphic grid. The
// keys page is a 6x6 isomorphic grid, two green pitch bend pads in column 6
// (row_up 1 up, row_up 0 down; no centre pad) and a top-corner submenu in
// row_up 6 and 7. Submenus take only 2x7 pads (rows 6 and 7, columns 0..6),
// leaving column 7 free for the full-height column 8 views. Tracks 9..16
// (zero-based 8..15) have fixed custom Keys pages instead: track 9 is a
// two-octave F keyboard with the BAR submenu on rows 6..7 (no page cycling),
// a Brain track mask on row_up 4 and Undo; track 10 shows the Performance
// punch-in FX grid on rows 0..2 and is otherwise blank; track 14 shows the
// 24 tape keys on rows 0..2 and five-step tape mix faders for tracks 1..8 on
// rows 3..7; track 13 uses the regular Keys page (zero-based 12); tracks
// 11..12 and 15..16 are blank. Column 8 overlays still
// cover column 8 of a custom page while active. The pages (tracks 1..8) are:
// - Bar length page (default): 2x4 pads, row_up 7 columns 0..3 are bars 1 to 4
//   and row_up 6 columns 0..3 are bars 5 to 8. A bar inside the current pattern
//   length is white, the bar playing now pulses green, and bars beyond the
//   length are dark. A long press on a bar pad sets the active track's current
//   pattern length to that bar. Double (row_up 6 column 4), Clear notes
//   (row_up 6 column 5) and Clear parameters (row_up 6 column 6) are on this
//   page only.
// - Arp page: controls occupy columns 0..3. Column 0 is the toggle (row_up 7)
//   and hold (row_up 6); columns 1 to 3 are up/down pairs for rate, type and
//   range.
// - SNAPSHOT page: two 2x4 groups across rows 6 and 7, all eight columns.
//   The left group (columns 0..3) holds seven parameter snapshots (slots 0..3
//   on row_up 7, slots 4..6 on row_up 6 columns 0..2) and a bright yellow
//   modulator pad at row_up 6 column 3 (row 2 column 4) for the parameter
//   bank. The right group (columns 4..7) holds seven filter snapshots (slots
//   0..3 on row_up 7, slots 4..6 on row_up 6 columns 4..6) and a bright light
//   blue-green modulator pad at row_up 6 column 7 (row 2 column 8) for the
//   filter bank. Each snapshot stores the filter on flag, filter type and four
//   filter parameters (filter bank, tracks 1 to 8 only) or the eight basic
//   active synth parameters (parameter bank, all 16 tracks). Empty parameter
//   pads are dim yellow (14) and stored ones amber (9); empty filter pads are
//   dim pink (58) and stored ones purple (49). A long press arms a store (the
//   pad pulses white), a second press writes the slot; a tap recalls it. Shift
//   + long press pulses red for delete and a second press clears the slot.
//   Hold a modulator pad and press one stored snapshot in its group: the
//   settings transition from the current live values to that snapshot over the
//   time left in the active track's playing pattern, applying the discrete
//   filter type and on/off at the end. The target pulses red while modulating;
//   the active snapshot is always green, and transient modulation colours
//   reset when the modulator is released. Modulator pads are always bright in
//   their bank colour, pulsing while held or while their bank transition
//   runs. With Auto Capture Settings on (default off; User settings row 2
//   column 6, row_up 2 column 5) and live settings not matching a stored
//   snapshot, the starting settings are saved to the next empty snapshot first.
//   Snapshots belong to the track and loaded project; turning the filter off
//   keeps them. Tracks 9 to 16 have no filter and their filter pads are dark
//   and inert.
// The BAR and ARP submenus use rows 6 and 7 columns 0..6; column 8 shows all
// eight rows for the persistent views (blank by default, velocity, volume and
// sends). The right-column View pad (CC 79) turns column 8 into a pattern
// launch overlay. Column 8 faders and the pattern-launch overlay cover the
// two snapshot pads in column 8 (rows 6 and 7) while active.
// The 64-step sequencer page (right-column pad CC 69, Pattern view and Keys
// mode; tap latches, hold is temporary) replaces the whole grid with four bars
// at a time: row_up 7/6 is the view's first bar (steps 1..8 on row_up 7 and
// 9..16 on row_up 6), then row_up 5/4, 3/2 and 1/0. Up/Down arrows switch the
// view between bars 1..4 and 5..8. Steps with notes are green, the playing
// step pulses white, the held step pulses yellow; steps past the pattern
// length are dark and inert. A tap toggles the last live note (remembered per
// track from the XY keys or the Launchpad keys; C4 or the first drum note
// until one is played); holding a key on the XY and tapping step pads adds
// those notes; holding a step and pressing XY keys adds or removes those
// notes on the held step, and the held step is shown to stock so the XY
// highlights the notes in it. Holding a step and tapping a later step extends
// the notes in the held step until that step.
// Undo (column 6 row_up 5) is fixed in place and works on every Keys subpage.
// Double is lit light blue-green when the active pattern is 4 bars or less and
// dark otherwise: a long press arms it pulsing red, a second press doubles the
// loop (bars 1..N are cloned into bars N+1..2N), and any other pad or button
// cancels. Clear pads are dim amber: a long press arms the pad pulsing, tap
// the same pad to clear or the other Clear pad to cancel. The red Undo pad is
// steady red when stock's single-track undo is available and dim red when
// not; hold it for the long press time (the pad pulses) and release to undo
// the last recorded playing. Changing the subpage with Left/Right shows a
// screen popup with the new page name as a reminder.
// Left/Right arrows cycle the three top-corner pages Bars -> Arp -> Snapshot
// -> Bars and wrap; custom Keys pages ignore the arrows. Shift+Left opens the
// alternative right-column mode (row launcher in Pattern view, track selector
// in Keys mode), and a second Shift+Left in the selector toggles track page
// 1..8 / 9..16; Shift+Right steps column 8 forward instead. Column 8 is blank
// by default, then velocity, volume and the FX I/II sends, changed by the
// right-column Send 1/Send 2/Mixer buttons and Shift+Right. In
// expanded view there is no top corner or column 8 view, so arrows do
// nothing. The velocity fader sets the
// velocity of notes sent to the active track in Keys mode. In the keys pattern
// views the Shift pad gates creating: while Shift is held only the next pattern
// pad is green and tapping it creates and launches the next pattern; without
// Shift it is dark and inert.
// On a drum track the 6x4 sample box occupies the bottom-left of columns 1
// to 6, the top corner holds the same BAR, ARP and SNAPSHOT pages,
// and the selected column 8 view fills all eight rows of column 8.
// Column 6 rows 0 to 4 are the five green drum velocity pads, tapped not
// held: bottom is very low (1) and top is maximum (127), with levels 1, 32,
// 64, 96 and 127 (default level 3 = 96, separate from the Keys default 127);
// column 8 velocity in drum mode maps its rows to the nearest of the same
// levels. The right-column Mute pad (CC 59) on the drum page is
// a held or tap-latched modifier that, with a drum pad, turns its volume off
// or restores its saved level; it does nothing on the isomorphic grid. Performance mode opens from
// the right-column Performance pad (CC 89): a quick tap opens and keeps it open,
// a hold opens it only while held, and the pad is inert in Scene and User
// settings mode so the Scene Play modifier still works. Session selects Pattern
// view on release. Performance mode shows the 24 punch-in effects in the
// bottom three rows: 12
// percussion effects bottom-left (red, with the role bit
// kLedPerformancePercussion) and 12 melodic effects bottom-right (amber). The next three rows play the 24
// tape-track keys (track 14, zero-based 13) in blue 37, and the top two rows
// hold sends for tracks 1 to 8 at maximum: pink (82) top row sets Send 1 max,
// purple (49) row below sets Send 2 max, and releasing restores the previous
// send levels.
namespace opxy { namespace pattern_notes {

// Mode values for mode() and set_mode().
const u32 kModePatterns = 0, kModeKeys = 1, kModeScenes = 2, kModeSettings = 3,
          kModePerformance = 4;
// Pattern view fader modes for send_mode(): FX I and FX II send faders, and
// track volume faders for the mixer (CC 29).
const u32 kSendModeOff = 0, kSendModeFx1 = 1, kSendModeFx2 = 2, kSendModeVolume = 3;
// Note-outside-scale state bit: in Keys mode a chromatic-mode note outside the
// stock Brain scale is shown off (the root stays light blue); in User settings
// mode a piano key outside the chosen key/scale is shown dimmed.
const u32 kLedOutOfScale = 32768;
// Keys column 8 views in drum and keys page instrument Keys mode, in cycle
// order: blank (the default), velocity, volume, send 1 and send 2. These
// views show all eight rows of column 8; the right-column View pad (CC 79)
// replaces the whole column with a pattern launch overlay. The overlay shows
// patterns 1-8 or 9-16 to match the track's active pattern, and with Shift
// held on a track with 8 to 15 patterns it shows patterns 9-16 so the next
// create slot is visible. keys_column8() returns one of these values, or
// kKeysColumn8None outside drum/keys page Keys mode (including expanded view).
const u32 kKeysColumn8Blank = 0,
          kKeysColumn8Velocity = 2, kKeysColumn8Volume = 3,
          kKeysColumn8Send1 = 4, kKeysColumn8Send2 = 5,
          kKeysColumn8None = 0xffffffff;
// Keys view top-corner pages in drum and keys page layout: BAR (default), ARP
// and SNAPSHOT. keys_corner() returns one of these, or kKeysCornerNone in
// expanded view or another mode. On the BAR page the 2x4 block shows bars 1 to
// 4 on row_up 7 columns 0..3 and bars 5 to 8 on row_up 6 columns 0..3: bars
// inside the loop are white, the bar playing now pulses green, and bars past
// the length are dark. A long press on a bar pad sets the active track's
// current pattern length to that bar. Double (row_up 6 column 4), Clear notes
// (row_up 6 column 5) and Clear parameters (row_up 6 column 6) work only while
// the BAR page is open; Undo (column 6 row_up 5) works on every page.
const u32 kKeysCornerBars = 0, kKeysCornerArp = 1, kKeysCornerSnapshot = 2,
          kKeysCornerNone = 0xffffffff;
// Right-column alternative modes, opened by Shift + Left in Pattern view
// (kRightModeRows: each right-column pad launches a whole grid row of patterns
// on the current track bank and pattern page) and in Keys mode
// (kRightModeTracks: each right-column pad selects a Keys track, Up/Down pick
// tracks 1..8 or 9..16). Right arrow closes the alternative mode.
const u32 kRightModePrimary = 0, kRightModeRows = 1, kRightModeTracks = 2;
// Keys filter and synth snapshot pads: kLedSnapshotPad marks a snapshot pad,
// bits 1..4 hold a role (kSnapshotRole*) for empty, stored, store-armed and
// delete-armed, and the pad colour depends on that role.
const u32 kLedSnapshotPad = 16384;
const u32 kSnapshotRoleShift = 1, kSnapshotRoleMask = 0x1e;
const u32 kSnapshotRoleStored = 12,
          kSnapshotRoleEmpty = 13,
          kSnapshotRoleArmed = 14,
          kSnapshotRoleDelete = 15;
// User settings pad role bits and Scene mode state bits in key_state().
// kLedCustomEdit (bits 5 and 6 together) marks a custom-scale edit keyboard
// note; bit 3 (kLedCustomOff) marks a note that is off. The root keeps its
// white/black key role with bit 1 selected (green). kLedCustomSlot (bit 16,
// shared with kLedSceneCurrent, which is Scene mode only) marks the seven
// custom scale save slots in row 4 columns 1 to 7: bit 3 marks an empty slot,
// bit 1 marks a slot that matches the selected custom scale, bit 2 marks the
// slot armed for saving (flashing white), and bit 4 marks the slot armed for
// deletion by Shift + long press (flashing red). kLedLongPress (bit 17, shared
// with kLedSceneUsed, which is Scene mode only) marks the long press time pad
// in row 6 column 3; bits 1 and 2 hold the choice (0 short 150 ms, 1 medium
// 250 ms, 2 long 350 ms).
const u32 kLedWhiteKey = 512, kLedBlackKey = 1024, kLedScale = 2048,
          kLedQuant = 4096, kLedBrain = 8192,
          kLedKeyMode = 128, kLedDouble = 128, kLedCustomEdit = 96,
          kLedCustomOff = 8,
          kLedCustomSlot = 65536, kLedLongPress = 131072;
const u32 kLedSceneCurrent = 65536, kLedSceneUsed = 131072,
          kLedSceneOrder = 262144, kLedSceneQuant = 4194304,
          kLedSceneDelete = 8388608;
// Performance mode pad role bits in key_state().
const u32 kLedPerformanceTape = 524288,
          kLedPerformanceSendLow = 1048576,
          kLedPerformanceSendHigh = 2097152;
// Column 7 green pads in key_state(). On the keys page rows 7 and 8 (row_up 1
// and 0) are the two normal pitch bend pads: row_up 1 bends up and row_up 0
// bends down; there is no centre pad and no mod-wheel mode. On the drum page
// rows 4 to 8 (row_up 4 down to 0) are the five velocity pads with levels 127,
// 96, 64, 32 and 1 from top to bottom; a tap selects a level and the selected
// pad pulses (bit 4). Velocity pads use the kLedPitchBendUp role bit and the
// selected pad also has bit 4 set.
const u32 kLedPitchBendUp = 16777216,
          kLedPitchBendDown = 33554432;
// Tracks 9..16 custom Keys pages (see the platform Geometry helpers). State
// bit 5 (kLedBrainTrack, shared with kLedSnapshotParameter, kLedSeqLength and
// the kLedCustomEdit pair in other modes) marks the track 9 Brain track mask
// row: pads 1..8 toggle whether Brain controls tracks 1..8; bit 1 set = bright
// green active, clear = dim red inactive. kLedTapeMix (bit 15, shared with
// kLedOutOfScale) marks the track 14 five-step tape mix faders: bit 2 = current
// level marker (light blue), bit 1 = lit range below it (dim white), neither =
// off. The extension distinguishes these shared-bit roles by matching the
// exact role-bit set, not by testing one bit alone.
const u32 kLedBrainTrack = 32, kLedTapeMix = 32768,
          kLedSnapshotParameter = 32;
// Bit 23 (kLedUndo) marks the red Undo pad (column 7 row 3, row_up 5) on the
// keys and drum pages: bit 2 is set when stock's single-track undo is
// available (bright red; dim red when clear) and bit 4 while the long press
// hold is armed (the pad pulses). Bit 6 (kLedClear) marks the dim amber Clear
// notes pad (row 2 column 6, row_up 6 column 5) and Clear parameters pad (row
// 2 column 7, row_up 6 column 6), with bit 4 set while the long press hold is
// armed (the pad pulses). kLedDouble (bit 7, shared with the retired
// kLedKeyMode role) marks the Double pad (row_up 6 column 4, on the Bars page):
// lit when the active track's current pattern is 4 bars or less, with bit 4
// set while armed by a long press (pulsing red). A second press doubles the
// loop; any other pad or button cancels. kLedDrumMute is a legacy alias of
// kLedClear for the removed drum mute pad. kLedPatternBar (bit 26) marks the
// bar-length page pads: bit 1 set for a bar inside the pattern length (white)
// and bit 2 set for the bar playing now (pulsing green).
// Scene pad bit 23 (kLedSceneDelete) marks a scene armed by Shift + long press
// to flash red until a second press deletes it. Scene pad bit 27
// (kLedSceneQueued) marks the queued scene; the scene pad pulses in its colour.
// Bits 26 and 27 are reused in Keys snapshot pad states for the active and
// target flags (legacy names kLedSnapshotMorphA/B, shared with
// kLedPatternBar/SceneQueued and checked first by key_led).
// kLedSeqStep (bit 22, shared with kLedSceneQuant, 64-step sequencer page
// only) marks a step pad on the right-column pad CC 69 page: bit 1 is set
// when the step has notes (green), bit 3 (kLedSeqPlaying, pulsing white) when
// this step is playing now, bit 2 while the pad is held (pulsing yellow), and
// bit 5 (kLedSeqLength, dim white) on the steps covered by the held step's
// notes while the double long-press length edit is active. Pads in bars past
// the pattern length are 0 and inert.
const u32 kLedSeqStep = 4194304;
const u32 kLedSeqPlaying = 8;
const u32 kLedSeqLength = 32;
const u32 kLedPatternBar = 67108864,
          kLedSceneQueued = 134217728,
          kLedPerformancePercussion = 268435456,
          kLedNewPatternLength = 536870912,
          kLedArpToggle = 1073741824,
          kLedArpOption = 2147483648u,
          kLedUndo = 8388608,  // same bit as kLedSceneDelete; Keys mode only
          kLedDrumMute = 64,
          kLedClear = 64;
// Scene mode shows song slots on the top four rows and 32 scenes on the
// bottom four rows. The scene page steps through 32-scene blocks with the
// Left/Right arrows. Stock holds 99 scenes (indices 0 to 98) and 14 songs.
const u32 kScenePageSize = 32, kSceneUiPages = 4,
          kSceneUiScenes = 99, kSceneSongSlots = 32;
// Scene mode top-row song slot bits: bit 0 and kLedSongSlot mark a song slot,
// kLedSongPlayhead marks the current playhead slot (pulsing white), and
// kLedSongNext marks the next append slot while a scene pad is held.
const u32 kLedSongSlot = 512, kLedSongPlayhead = 1024, kLedSongNext = 2048;
// Scene mode colour label bits (bits 18..20, User settings scene order and
// launch quantization are other modes) and pulse bit 4.
const u32 kLedSceneColourShift = 18, kLedSceneColourMask = 7,
          kLedScenePulse = 4;
// Scene/Song modifier: the third right-column button (CC 69) is the held
// Label modifier. It colour-labels or pulses a scene and all its song
// instances. scene_modifiers() returns the held modifier bits.
const u32 kSceneModifierLabel = 8;
// Filter snapshot bank: tracks 1 to 8 (zero-based 0..7) only, 7 slots.
// Parameter snapshot bank: all tracks, 7 slots; each stores track parameters
// 0..7 (the basic active synth engine parameters on the M1 screen). In each
// group slots 0..3 are row_up 7 columns 0..3 (or 4..7) and slots 4..6 are
// row_up 6 columns 0..2 (or 4..6); the eighth pad is the modulator.
const u32 kSnapshotColumns = 4, kSnapshotRows = 2, kSnapshotSlots = 7,
          kSnapshotFilterTracks = 8, kSnapshotSynthParams = 8;
const u32 kSnapshotFilterBank = 0, kSnapshotParameterBank = 1;
// Holding a modulator pad and pressing one stored snapshot in its group
// transitions the filter or parameter parameters from the current live values
// to that snapshot over the time left in the active track's playing pattern,
// applying its discrete filter type and on/off state at the end. With Auto
// Capture Settings on (default off), live settings not already stored in that
// bank are saved to the next empty slot before the transition starts. The SNAPSHOT
// page has one modulator pad per group: the filter modulator at row_up 6
// column 7 (row 2 column 8, bank 0) and the parameter modulator at row_up 6
// column 3 (row 2 column 4, bank 1). Both are always bright in their bank
// colour: light blue-green for the filter and yellow for the parameter
// modulator (bit 3 marks the yellow parameter bank). Bit 4 pulses the
// modulator while it is held or its bank transition runs on this track. Bit 21
// is shared with kLedPerformanceSendHigh; Performance send states carry bit 16
// (16u), Keys modulator states never do, so this role is checked first.
const u32 kLedSnapshotTransition = 2097152;
// Level snapshot pads (tape mix / FX send banks on tracks 14..16) share bit 6
// with kLedClear; kLedSnapshotPad is checked first. Parameter bank pads set
// kLedSnapshotParameter (bit 5); level bank pads set kLedSnapshotLevel.
const u32 kLedSnapshotLevel = 64;
// Snapshot active/target flags (legacy names kLedSnapshotMorphA/B kept):
// kLedSnapshotMorphA marks the active snapshot in a bank (always green) and
// kLedSnapshotMorphB marks the target snapshot of a running modulation
// (pulsing red). kLedSnapshotParameter (bit 5) marks a parameter-bank pad so
// key_led can choose amber/purple stored and dim-yellow/dim-pink empty.
// kLedBrainTrack (bit 5) marks the track 9 Brain mask row (green on, dim red
// off) and kLedTapeMix (bit 15) marks the track 14 five-step tape mix faders
// (bit 2 marker, bit 1 lit range).
const u32 kLedSnapshotMorphA = 67108864, kLedSnapshotMorphB = 134217728;

// Track 11 mode: kLedKeyMode (bit 7, shared with kLedDouble) with bit 4 set
// and bit 1 set for Drums. The entry pad is row_up 2 column 6.
// Launch XY on or off (the saved enable setting). The Launchpad has no key
// that changes this now; it is kept for a future COM menu control. Off, the
// extension blanks LEDs.
u32 enabled() __asm__("sdk_pattern_notes_enabled");

u32 page() __asm__("sdk_pattern_notes_page");
void set_page(u32 value) __asm__("sdk_pattern_notes_set_page");

// Pattern view track bank: 0 is tracks 1 to 8, 1 is tracks 9 to 16. Left and
// Right arrows select them; connect and turning Launch XY off reset to 0.
u32 track_bank() __asm__("sdk_pattern_notes_track_bank");
void set_track_bank(u32 value) __asm__("sdk_pattern_notes_set_track_bank");

// 0 is Pattern view (Session), 1 is Keys mode (Keys), 2 is Scene mode (Drums
// button, green scene button), 3 is the User pad settings mode (User) and 4
// is Performance mode (right-column Performance pad, CC 89).
u32 mode() __asm__("sdk_pattern_notes_mode");
void set_mode(u32 value) __asm__("sdk_pattern_notes_set_mode");
// Set the connected Launchpad layout: 0 for Mini MK3 (default, fixed-velocity
// Keys pads), 1 for Pro MK3 (Pro button translation and live pad velocity).
void set_launchpad_pro(u32 enabled) __asm__("sdk_pattern_notes_set_launchpad_pro");

// The XY's selected track as shown by stock (0..15 while valid, else the active
// Keys track). Pattern view highlights this track's column and falls back to
// its current pattern; Keys mode follows it.
u32 selected_track() __asm__("sdk_pattern_notes_selected_track");

// The Keys track 0..15 (track 1..16). Keys mode follows the XY selected track
// until a track is selected from the Keys track selector (Shift + Left, then
// a right-column pad, or Up/Down for tracks 9..16). A selected track stays
// independent of the XY selected track until another track is selected from
// the track selector or the XY selects another active track, which snaps Keys
// mode back to the XY active track. Keys notes route to this track, and the
// arpeggiator, pitch bend, Clear pads, Double, column 8 fader views, bar page
// length pads and 64-step page act on it and its current pattern.
u32 keys_track() __asm__("sdk_pattern_notes_keys_track");

// Nonzero while stock is recording live notes (Record held, or recording
// latched on with Record+Play). Actively playing instrument notes in Keys mode
// are green normally and red while this is set.
u32 keys_recording() __asm__("sdk_pattern_notes_keys_recording");

// Pattern delete hold: the pattern pad armed for deletion by Shift + long
// press as track * 16 + pattern + 1, or 0 when none is armed. The pad pulses
// red in the normal Pattern view until a second press deletes the pattern or
// another pad, a mode change or a project change cancels it. pattern_delete_view
// always returns 0 (kept for compatibility); there is no separate delete view.
u32 pattern_delete_hold() __asm__("sdk_pattern_notes_pattern_delete_hold");
u32 pattern_delete_view() __asm__("sdk_pattern_notes_pattern_delete_view");

// Pattern view LED data. The active pattern as track * 16 + pattern + 1, or 0
// when unavailable: the last pattern triggered from the pad, or else the
// current pattern of stock's selected track. A pattern's length in bars
// (1..8), or 0 for an invalid track or pattern. The active bar (1..8) of the
// track's current pattern while playing, or 0 while stopped or unavailable.
u32 active_pattern() __asm__("sdk_pattern_notes_active_pattern");
// Compatibility alias for active_pattern().
u32 held_pattern() __asm__("sdk_pattern_notes_held_pattern");
u32 pattern_bars(u32 track, u32 pattern) __asm__("sdk_pattern_notes_pattern_bars");
u32 pattern_playing_bar(u32 track) __asm__("sdk_pattern_notes_pattern_playing_bar");
// Grid state queries for the Launchpad extension LEDs (the extension API no
// longer carries a grid context): whether the sequencer plays; the track's
// current pattern index (0..15, or 0xffffffff when unavailable); the track's
// mute state; its pattern count; whether a pattern holds notes; and the
// pattern queued on the track (index + 1, or 0 when none waits).
u32 playing() __asm__("sdk_pattern_notes_playing");
u32 current_pattern(u32 track) __asm__("sdk_pattern_notes_current_pattern");
u32 track_muted(u32 track) __asm__("sdk_pattern_notes_track_muted");
u32 pattern_count(u32 track) __asm__("sdk_pattern_notes_pattern_count");
u32 pattern_has_notes(u32 track, u32 pattern) __asm__("sdk_pattern_notes_pattern_has_notes");
u32 pattern_queued(u32 track) __asm__("sdk_pattern_notes_pattern_queued");

// Current column 8 view in drum or keys page instrument Keys mode, or
// kKeysColumn8None in expanded view or another mode. Column 8 view
// changes with the right-column Send 1/Send 2/Mixer buttons and Shift+Right
// (forward cycle); Left/Right switch the top-corner page.
u32 keys_column8() __asm__("sdk_pattern_notes_keys_column8");
// Current Keys top-corner page (kKeysCornerBars, kKeysCornerArp or
// kKeysCornerSnapshot) in drum or keys page Keys mode, or kKeysCornerNone in
// expanded view or another mode. Left/Right arrows cycle BAR -> ARP ->
// SNAPSHOT -> BAR and wrap.
u32 keys_corner() __asm__("sdk_pattern_notes_keys_corner");
// Nonzero while the 64-step sequencer page (right-column pad CC 69 in Pattern
// view or Keys mode) is open; held or latched. Up/Down arrows switch the page
// between bars 1..4 (seq_page_view 0) and bars 5..8 (1).
u32 seq_page() __asm__("sdk_pattern_notes_seq_page");
u32 seq_page_view() __asm__("sdk_pattern_notes_seq_page_view");
// Right-column alternative mode: kRightModePrimary, kRightModeRows (Session
// row launcher) or kRightModeTracks (Keys track selector). right_track_page
// selects tracks 1..8 (0) or 9..16 (1) in the Keys track selector.
u32 right_mode() __asm__("sdk_pattern_notes_right_mode");
u32 right_track_page() __asm__("sdk_pattern_notes_right_track_page");
// Nonzero while the Keys right-column Mute modifier is active (held or
// tap-latched) on the drum page; always 0 on the instrument isomorphic grid,
// expanded view and other modes.
u32 keys_mute() __asm__("sdk_pattern_notes_keys_mute");
// Nonzero while the Keys drum page is shown (Keys mode, Keys page layout and
// a drum track); the Mute modifier is available there even when no drum sample
// is loaded. Always 0 on the instrument grid, expanded view and other modes.
u32 keys_mute_available() __asm__("sdk_pattern_notes_keys_mute_available");
// Nonzero while the Pattern view right-column View pad (CC 79) shows the
// bottom-row pattern bar length view (held or latched).
u32 pattern_bar_view() __asm__("sdk_pattern_notes_pattern_bar_view");
// Nonzero while the right-column Mute pad (CC 59) shows the bottom-row track
// mute pads in Pattern view (held or latched).
u32 pattern_mute_view() __asm__("sdk_pattern_notes_pattern_mute_view");
// Nonzero while the Keys mode right-column View pad (CC 79) shows the
// column 8 pattern launch overlay (held or latched).
u32 keys_pattern_launch() __asm__("sdk_pattern_notes_keys_pattern_launch");
// Pattern page shown by the Keys launch overlay: 0 for patterns 1 to 8, 1 for
// patterns 9 to 16. The page follows the active pattern on the track; with
// Shift held and 8 to 15 patterns it shows patterns 9 to 16 so the next
// create slot is visible. Returns 0 when the overlay is not open.
u32 keys_pattern_launch_page() __asm__("sdk_pattern_notes_keys_pattern_launch_page");
// Ticks left until a track's current playing pattern loops (480 per step), or
// 0 while stopped or unavailable. Shared timing source for automated
// transitions.
u32 pattern_remaining_ticks(u32 track) __asm__("sdk_pattern_notes_pattern_remaining_ticks");
// Microseconds left until a track's current playing pattern loops, from
// pattern_remaining_ticks() and the project tempo, or 0 while stopped or
// unavailable. Snapshot A-to-B transitions and other automated transitions
// use this so they finish with the playing pattern.
u32 pattern_remaining_us(u32 track) __asm__("sdk_pattern_notes_pattern_remaining_us");
// Current Scene mode scene page (0..3). Left/Right arrows step the 32-scene
// block shown on the bottom four rows and clamp at the ends.
u32 scene_page() __asm__("sdk_pattern_notes_scene_page");
// Scene/Song mode held modifiers on the top four right-column buttons:
// bit 0 Play (CC 89), bit 1 Insert (CC 79), bit 2 Replace (CC 69) and bit 3
// Label (CC 59).
u32 scene_modifiers() __asm__("sdk_pattern_notes_scene_modifiers");
// Nonzero when pattern create pads are active: the Shift pad is held in
// Pattern view or in a Keys column 8 patterns view. Pattern LEDs use it: empty
// existing patterns are dim white, and with this set only the next pattern pad
// (the track's pattern count) is green; without it the next pattern pad stays
// dark and inert.
u32 pattern_create_shift() __asm__("sdk_pattern_notes_pattern_create_shift");
// Current fader row (0..7) for the velocity, volume or send fader column 8
// views, or 0xffffffff when no fader view is active. While a Send or Mixer
// button is held in Keys mode it returns the live preview row for the active
// track. Velocity rows give 16, 32, 48, 64, 80, 96, 112 and 127. Keys tracks
// default to row 7 (127); drum tracks have their own velocity row, defaulting
// to row 5 (96) so the velocity modifier pads can raise and lower it. Volume
// uses all eight rows 0..7: row 7 is maximum, row 0 is 0 gain (off).
u32 keys_column8_fader() __asm__("sdk_pattern_notes_keys_column8_fader");
// Pattern view fader state. send_mode is kSendModeOff, kSendModeFx1,
// kSendModeFx2 or kSendModeVolume; a latched (tapped) page stays until closed
// and its values persist, while a held fader button turns every track column
// into a temporary fader and restores the previous live values on release.
// send_fader(track) is the track's current level as a fader row, or 0xffffffff
// when unavailable. Send and volume faders use all eight rows 0 (bottom, off)
// to 7 (top, 100%). Volume row 0 is 0 gain (off); stock's default volume is on
// row 5 (third row from the top).
u32 send_mode() __asm__("sdk_pattern_notes_send_mode");
u32 send_fader(u32 track) __asm__("sdk_pattern_notes_send_fader");

// Pad LED state for a pad at column 0..7 and row_up 0..7 (0 bottom). Keys
// mode: bit 0 = note in range, bit 1 = root pitch class, bit 2 = held,
// bit 3 = drum pad (bottom-left 6x4 box on a drum track), bit 4 = punch-in FX
// pad (Performance mode only), bit 5 = muted drum pad, bit 6 = Clear notes or
// Clear parameters pad (kLedClear, row_up 6 columns 5 and 6; bit 4 also set
// while the long press hold is armed and it pulses), bit 7 (kLedDouble) =
// Double pad (row_up 6 column 4; bit 2 set when the active pattern is 4 bars
// or less, bit 4 set while armed), kLedUndo (bit 23) = Undo pad
// (column 6 row_up 5; bit 2 set when undo is available, bit 4 set while the
// long press hold is armed and it pulses), bit 8 = a note is sounding on
// the selected track, bit 15 = a chromatic note outside the stock Brain scale
// (off) or a User settings piano key outside the chosen key/scale (dimmed);
// the keys page adds two green pitch bend pads in column 6 (row_up 1
// kLedPitchBendUp, row_up 0 kLedPitchBendDown; there is no centre pad). The
// drum page has five green velocity pads in column 6 rows 0..4 with bit 4 set
// on the selected one (levels 1, 32, 64, 96, 127). In drum and keys page Keys
// mode the top-corner 2x7 subpages use arpeggiator, snapshot pads and
// modulators (kKeysCorner*), BAR page pads (kLedPatternBar, bit 1 for bars
// inside the length and bit 2 for the bar playing now), Double and Clear roles
// on the default BAR page, and Undo on every Keys subpage. Custom Keys pages
// add kLedBrainTrack on track 9's Brain row and kLedTapeMix on track 14's
// tape mix faders, with track 9's keyboard using the white/black key roles
// and track 10/14 performance roles. When
// the 64-step sequencer page (right-column pad CC 69) is open in Pattern view
// or Keys mode it replaces the whole grid: pads are kLedSeqStep pads (bit 1
// when the step has notes, bit 3 pulsing white on the playing step, bit 2
// held, bit 5 dim white on the note length span while the double long press is
// held), four bars at a time (row_up 7/6 = the view's first bar, steps 1..8
// and 9..16, then row_up 5/4, 3/2 and 1/0); pads past the pattern length are
// 0. SNAPSHOT page pads use kLedSnapshotPad with a kSnapshotRole* role; the
// two A->B modulator pads use kLedSnapshotTransition (bit 3 selects yellow for
// the parameter bank, bit 4 pulsing while held or while that bank transitions;
// always bright otherwise). Unused pads are 0.
// Performance mode: bit 0 = in the bottom-left 4x3 drum group or bottom-right
// 4x3 instrument group, bit 4 = punch-in FX pad, bit 2 = held; tape keys set
// kLedPerformanceTape (bit 8 sounding, blue 37), and the top two send rows set
// kLedPerformanceSendHigh (row_up 7, pink 82, Send 1 max while held) or
// kLedPerformanceSendLow (row_up 6, purple 49, Send 2 max while held); release
// restores the previous level. User settings mode: bit 9 = white piano key, bit 10 = black piano key,
// bit 11 = scale pad, bit 12 = quantization pad, bit 13 = Brain pad;
// bit 7 is kLedDouble (also the compatibility alias kLedKeyMode);
// kLedCustomEdit (bits 5 and 6) with bit 3 (kLedCustomOff) marks custom-scale
// edit keyboard notes; kLedCustomSlot marks the seven custom scale save slots;
// bit 1 marks the selected or active pad; bit 18 = scene order pad (bit 1
// marks ascending); bit 22 = scene launch quantization button (bit 1 marks a
// non-off choice). The new pattern length pad (bit 29) stores bars - 1 in bits
// 1..3 (1 to 8 bars). Scene mode: 0 for an unused scene; otherwise bit 0
// is set, bit 16 = current scene, bit 17 = used/saved scene, bits 18..20 hold
// the scene colour label (0 to 7), bit 4 pulses all instances of the scene
// while its label is held, and bit 23 marks delete (Shift + long press arms a
// scene or song slot to show red and pulsing).
// In Scene mode the top four rows are song slots: bit 0 and kLedSongSlot mark
// a slot, bits 18..20 hold the scene colour label, bit 4 pulses while that
// scene's label is held or the slot is the queued cue, kLedSongPlayhead marks
// the playhead slot (pulsing white), and kLedSongNext marks the next append
// slot while a scene pad is held. Keys snapshot pads add kLedSnapshotMorphA/B
// for the active slot and the running modulation target.
// Other pads are dark.
u32 key_state(u32 column, u32 row_up) __asm__("sdk_pattern_notes_key_state");
// Fills all 64 pad states in one pass (index row_up * 8 + column). Use this
// instead of 64 key_state calls when redrawing a frame.
void key_states(u32* states) __asm__("sdk_pattern_notes_key_states");

// Call once per update (for example from motion with the low 32 bits of
// motion time in microseconds): applies a queued User pad setting change,
// saves it, shows the stock popup, advances the button and pattern-delete
// hold timers, advances the per-bank snapshot transitions and shows the
// page-name popup.
void settings_poll(u32 now_us = 0) __asm__("sdk_pattern_notes_settings_poll");

// Pattern delete view: always 0 (kept for compatibility; there is no separate
// delete view).
u32 pattern_delete_view() __asm__("sdk_pattern_notes_pattern_delete_view");
// Pattern delete hold: the armed pattern as track * 16 + pattern + 1 while
// Shift + long press has passed the configured long press threshold, else 0.
// The extension pulses that pad red until a second press deletes it or another
// pad cancels it.
u32 pattern_delete_hold() __asm__("sdk_pattern_notes_pattern_delete_hold");

// Retained for compatibility: pattern length is no longer armed as a hold, so
// this always returns 0. Set lengths from the Pattern view View pad (CC 79)
// bottom-row bar view or the Keys top-corner bar page (kKeysCornerBars).
u32 pattern_length_hold() __asm__("sdk_pattern_notes_pattern_length_hold");

// Reset page, bank, held notes and faders (restoring a held temporary fader
// and performance send preview when the same project and generation are still
// loaded). Call on disconnect or before reinitialising the pad.
void reset() __asm__("sdk_pattern_notes_reset");

}}
