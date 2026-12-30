/* The pattern_notes capability's hook sites (pattern_notes.cpp).
 *
 * 8d58e4b6 sits in stock's note-on handler (8d58e4a4), after its frame, its
 * 8d58e2fa call and R7 = 0x301, before it reads the record's flags and
 * velocity. P0 is the message record. The stub returns the channel/track in R0,
 * then redoes stock's two loads (R1 from the flags, then the EXTRACT of bit 0).
 * For a Launchpad grid note in Pattern view C++ zeroes the record's velocity,
 * so stock takes its release path instead of playing the note; in Keys mode
 * C++ rewrites the note and leaves it for stock's live note path on the
 * selected track; every other message is unchanged.
 *
 * 8d58e452 replaces stock's note release handler's channel call (8d58e2fa).
 * C++ maps the pad note back to the MIDI note it started and returns the
 * channel/track in R0, then the stock release handler continues.
 *
 * 8d579cfe sits in stock's MIDI-in callback (8d579cf8), after its frame and
 * pushed registers, and replaces P3 = R0 and SP += -0x10. It logs every parsed
 * MIDI message before stock's status filter, dispatcher and note handlers.
 *
 * 8d595c26 and 8d58c4fc replace stock's Brain note map calls with a C++ wrapper
 * that keeps drum-track sample notes chromatic while Launch XY is on.
 *
 * 8c06a5a0 is stock's USB-MIDI bulk IN completion callback. The stub redoes its
 * entry frame, logs the raw 4-byte USB-MIDI packets, drops cable 1 duplicates,
 * then continues at 8c06a5a8 (SP += -0x10).
 */
.section .text
.include "sdk/platform/opxy-1.2.1/runtime/hook.inc"
.align 2
.extern sdk_pattern_notes_note_on
.extern sdk_pattern_notes_note_off
.extern sdk_pattern_notes_brain_start
.extern sdk_pattern_notes_brain_remap
.extern sdk_pattern_notes_midi_in
.extern sdk_pattern_notes_usb_midi

.global sdk_pattern_notes_note_on_hook
.type sdk_pattern_notes_note_on_hook, STT_FUNC
sdk_pattern_notes_note_on_hook:
    HOOK_SAVE;
    R0 = P0;
    CALL sdk_pattern_notes_note_on;
    HOOK_RESULT R0;
    HOOK_RESTORE;
    R1 = B [P0 + 0x11] (Z);
    R1 = EXTRACT (R1, R7.L) (Z);
    RTS;
.size sdk_pattern_notes_note_on_hook, .-sdk_pattern_notes_note_on_hook

.global sdk_pattern_notes_note_off_hook
.type sdk_pattern_notes_note_off_hook, STT_FUNC
sdk_pattern_notes_note_off_hook:
    HOOK_SAVE;
    R0 = P0;
    CALL sdk_pattern_notes_note_off;
    HOOK_RESULT R0;
    HOOK_RESTORE;
    P1 = P0;
    R1 = B [P0 + 0x11] (Z);
    R1 = R1 << 0x1f;
    CC = R1 == 0x0;
    IF CC JUMP .Lnote_off_p1;
    P1 = 0x840a0534;
.Lnote_off_p1:
    RTS;
.size sdk_pattern_notes_note_off_hook, .-sdk_pattern_notes_note_off_hook

.global sdk_pattern_notes_midi_in_hook
.type sdk_pattern_notes_midi_in_hook, STT_FUNC
sdk_pattern_notes_midi_in_hook:
    HOOK_SAVE;
    CALL sdk_pattern_notes_midi_in;
    HOOK_RESTORE;
    P3 = R0;
    SP += -0x10;
    RTS;
.size sdk_pattern_notes_midi_in_hook, .-sdk_pattern_notes_midi_in_hook

.global sdk_pattern_notes_usb_midi_hook
.type sdk_pattern_notes_usb_midi_hook, STT_FUNC
sdk_pattern_notes_usb_midi_hook:
    LINK 0;
    [--SP] = (P5:3);
    P3 = R0;
    HOOK_SAVE;
    R0 = P3;
    CALL sdk_pattern_notes_usb_midi;
    HOOK_RESTORE;
    P0.H = 0x8c06;
    P0.L = 0xa5a8;
    JUMP (P0);
.size sdk_pattern_notes_usb_midi_hook, .-sdk_pattern_notes_usb_midi_hook

/* 8d595c26 and 8d58c4fc: stock's two calls of its Brain note map
 * (8d58c250(track, pitch, flags)). The stubs replace each call with the C++
 * wrapper, which returns the pitch unchanged on a drum track while Launch XY
 * is on and otherwise calls stock's map. R0 is the track, R1 the pitch and R2
 * the flags pointer; the mapped pitch returns in R0. */
.global sdk_pattern_notes_brain_start_hook
.type sdk_pattern_notes_brain_start_hook, STT_FUNC
sdk_pattern_notes_brain_start_hook:
    HOOK_SAVE;
    CALL sdk_pattern_notes_brain_start;
    HOOK_RESULT R0;
    HOOK_RESTORE;
    RTS;
.size sdk_pattern_notes_brain_start_hook, .-sdk_pattern_notes_brain_start_hook

.global sdk_pattern_notes_brain_remap_hook
.type sdk_pattern_notes_brain_remap_hook, STT_FUNC
sdk_pattern_notes_brain_remap_hook:
    HOOK_SAVE;
    CALL sdk_pattern_notes_brain_remap;
    HOOK_RESULT R0;
    HOOK_RESTORE;
    RTS;
.size sdk_pattern_notes_brain_remap_hook, .-sdk_pattern_notes_brain_remap_hook
