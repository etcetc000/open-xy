/* Copies of stock's LFO (MultiLfoAudio.hpp): the stubs at stock's LFO
 * sites. Each replaces exactly the eight bytes the profile names. Calls
 * outside stock's calling sequence save the full hook frame (hook.inc).
 *
 * The voice renderers test stock's LFO-on byte before each of their two LFO
 * calls and skip both calls when it is off; with stock's LFO on, a pass-0
 * result also skips pass 1. Track-only copies use that same voice path.
 * With voice copies, pass 0 returns a restore flag only when no oscillator
 * needs the buffer pass. Otherwise pass 1 reports the combined flag.
 */
.section .text
.include "sdk/platform/opxy-1.2.1/runtime/hook.inc"
.align 2

.extern sdk_multi_lfo_voice0
.extern sdk_multi_lfo_voice1
.extern sdk_multi_lfo_track2
.extern sdk_multi_lfo_track3
.extern sdk_multi_lfo_track4

.extern sdk_multi_lfo_gates
.extern sdk_multi_lfo_single

/* One 16-byte AudioGate per stock track. P2 holds the track on entry.
 * The audio role alone writes the active mask. Only pass 2 may take new
 * changes, so every later gate sees the same decision until the next block. */
.macro GATE_ADDRESS
    P0.H = sdk_multi_lfo_gates;
    P0.L = sdk_multi_lfo_gates;
    P2 = P2 << 2;
    P0 = P0 + (P2 << 2);
.endm

/* Both renderers pass the track in R1. The displaced load overwrites R0.
 * The low byte of routes holds the copy masks for voice passes 0 and 1.
 * Track-only copies need neither the hook frame nor the voice wrappers. */
.macro VOICE_GATE active
    [--SP] = P0;
    [--SP] = P2;
    P2 = R1;
    GATE_ADDRESS
    R0 = B[P0 + 12] (Z);
    P2 = [SP++];
    P0 = [SP++];
    CC = R0 == 0;
    IF !CC JUMP \active;
    R0 = B[P1] (Z);
    CC = R0 == 0;
.endm

/* At an enabled stock call, the caller already allows the evaluator to
 * clobber scratch registers. Supply its fourth argument on the stack and
 * keep the hook's own return address. The wrapper normalizes R0 to 0/1. */
.macro SINGLE_PASS pass
    LINK 16;
    P1 = \pass;
    [SP + 12] = P1;
    CALL sdk_multi_lfo_single;
    UNLINK;
.endm

.macro SINGLE_VOICE base, pass
    R0 = 0x98;
    R0 = \base + R0;
    SINGLE_PASS \pass
.endm

/* When stock would call its evaluator, both renderers already allow
 * the C ABI's scratch registers to change, just like SINGLE_VOICE.
 * With the selected LFO off there is no such call. Preserve the full
 * interrupted context in that case, including the hardware loops. */
.macro VOICE_COPIES base, pass, result
    R0 = B[P1] (Z);
    CC = R0 == 0;
    IF CC JUMP 1f;
    LINK 12;
    R0 = 0x98;
    R0 = \base + R0;
    CALL sdk_multi_lfo_voice\pass;
    UNLINK;
    \result = R0;
    JUMP 2f;
1:
    HOOK_SAVE
    R0 = 0x98;
    R0 = \base + R0;
    CALL sdk_multi_lfo_voice\pass;
    .if \pass
    HOOK_RESULT_R3 R0
    .else
    \result = R0;
    .endif
    HOOK_RESTORE
2:
.endm

/* Stock passes 2 and 3 have the on flag in R0, pass 4 in R1. Reload the
 * track from the caller's frame. A pending change must wake pass 2 even if
 * the last block used stock. No other pass consults the producer. */
.macro TRACK_GATE active, flag, first=0
    [--SP] = P0;
    [--SP] = P2;
    [--SP] = R2;
    P2 = [FP + 8];
    GATE_ADDRESS
    R2 = [P0];
    CC = R2 == 0;
    .if \first
    IF !CC JUMP 1f;
    [--SP] = R3;
    R2 = [P0 + 4];
    R3 = [P0 + 8];
    CC = R2 == R3;
    R3 = [SP++];
1:
    .endif
    R2 = [SP++];
    P2 = [SP++];
    P0 = [SP++];
    IF !CC JUMP \active;
    CC = \flag == 0;
.endm

.macro SINGLE_TRACK pass
    R0 = [FP - 0x60];
    R1 = [FP + 8];
    R2 = [FP + 0xc];
    SINGLE_PASS \pass
.endm

/* RETS += \bytes, keeping R0 and ASTAT. */
.macro SKIP bytes
    [--SP] = ASTAT;
    [--SP] = R0;
    R0 = RETS;
    R0 += \bytes;
    RETS = R0;
    R0 = [SP++];
    ASTAT = [SP++];
.endm

/* 11a0953e (L1 renderer 11a09308): R7 = 1; R0 = B[P1]; CC = R0 == 0;
 * IF CC JUMP 11a09548. The voice is R6, its track R1, its words R2. Return
 * past the following JUMP.S to 11a09548 (R7 = 0) when off. Otherwise
 * keep the result in R7 and resume just after that clear.
 */
.global sdk_multi_lfo_a_pass0
.type sdk_multi_lfo_a_pass0, STT_FUNC
sdk_multi_lfo_a_pass0:
    VOICE_GATE .La0_run
    IF CC JUMP .La0_off;
    SINGLE_VOICE R6, 0
    R7 = R0;
    SKIP 4
    RTS;
.La0_off:
    SKIP 2
    RTS;
.La0_run:
    VOICE_COPIES R6, 0, R7
    SKIP 4
    RTS;
.size sdk_multi_lfo_a_pass0, .-sdk_multi_lfo_a_pass0

/* 11a095f6: R3 = 0; R0 = B[P1]; CC = R0 == 0; IF CC JUMP 11a09600. Voice R6,
 * track R1, words R2. R3 becomes the restore flag; return past the JUMP.S to
 * the pass-1 call block, to 11a09600 ([FP - 0x30] = R3).
 */
.global sdk_multi_lfo_a_pass1
.type sdk_multi_lfo_a_pass1, STT_FUNC
sdk_multi_lfo_a_pass1:
    VOICE_GATE .La1_run
    IF CC JUMP .La1_off;
    SINGLE_VOICE R6, 1
    R3 = R0;
    SKIP 2
    RTS;
.La1_off:
    R3 = 0;
    SKIP 2
    RTS;
.La1_run:
    VOICE_COPIES R6, 1, R3
    SKIP 2
    RTS;
.size sdk_multi_lfo_a_pass1, .-sdk_multi_lfo_a_pass1

/* 8d51b3d8 (renderer 8d51b274): R0 = B[P1]; CC = R0 == 0; IF CC JUMP
 * 8d51b3e0; JUMP.S 8d51bb70 (the pass-0 call block). The voice is R5, its
 * track R1, its words R2. Stock tests R4 to skip pass 1 and restore.
 */
.global sdk_multi_lfo_b_pass0
.type sdk_multi_lfo_b_pass0, STT_FUNC
sdk_multi_lfo_b_pass0:
    VOICE_GATE .Lb0_run
    IF CC JUMP .Lb0_off;
    SINGLE_VOICE R5, 0
    R4 = R0;
.Lb0_off:
    RTS;
.Lb0_run:
    VOICE_COPIES R5, 0, R4
    RTS;
.size sdk_multi_lfo_b_pass0, .-sdk_multi_lfo_b_pass0

/* 8d51b520: R0 = B[P1]; CC = R0 == 0; IF CC JUMP 8d51b528; JUMP.S 8d51bb4c.
 * Voice R5, track R1, words R2. R3 becomes the restore flag, which
 * 8d51b528 stores ([SP + 0x3c] = R3).
 */
.global sdk_multi_lfo_b_pass1
.type sdk_multi_lfo_b_pass1, STT_FUNC
sdk_multi_lfo_b_pass1:
    VOICE_GATE .Lb1_run
    IF CC JUMP .Lb1_off;
    SINGLE_VOICE R5, 1
    R3 = R0;
.Lb1_off:
    RTS;
.Lb1_run:
    VOICE_COPIES R5, 1, R3
    RTS;
.size sdk_multi_lfo_b_pass1, .-sdk_multi_lfo_b_pass1

/* The audio loop 8d510760, one track per iteration: its LFO state at
 * [FP - 0x60], its track at [FP + 8] and its words at [FP + 0xc]. A pass's
 * result goes where stock's pass block stores it, for the restore it gates.
 * HOOK_SAVE links: the loop's FP is then at [FP].
 */
.macro TRACK_PASS function, flag
    HOOK_SAVE
    P0 = [FP];
    R0 = [P0 - 0x60];
    R1 = [P0 + 8];
    R2 = [P0 + 0xc];
    CALL \function;
    P0 = [FP];
    P1 = \flag;
    P0 -= P1;
    [P0] = R0;
    HOOK_RESTORE
.endm

/* 8d510aac: CC = R0 == 0; IF CC JUMP 8d510ab4; JUMP.L 8d5124a8 (pass 2,
 * before the voices). Its result is [FP - 0x4c]; return to 8d510ab4.
 */
.global sdk_multi_lfo_loop_pass2
.type sdk_multi_lfo_loop_pass2, STT_FUNC
sdk_multi_lfo_loop_pass2:
    TRACK_GATE .Lpass2_run, R0, 1
    IF CC JUMP .Lpass2_off;
    SINGLE_TRACK 2
    [FP - 0x4c] = R0;
.Lpass2_off:
    RTS;
.Lpass2_run:
    TRACK_PASS sdk_multi_lfo_track2, 0x4c
    RTS;
.size sdk_multi_lfo_loop_pass2, .-sdk_multi_lfo_loop_pass2

/* 8d510c02: CC = R1 == 0; IF CC JUMP 8d510c10; JUMP.L 8d512482 (pass 4,
 * after the voices). Its result is [FP - 0x64]; return to the NOPs before
 * 8d510c10.
 */
.global sdk_multi_lfo_loop_pass4
.type sdk_multi_lfo_loop_pass4, STT_FUNC
sdk_multi_lfo_loop_pass4:
    TRACK_GATE .Lpass4_run, R1
    IF CC JUMP .Lpass4_off;
    SINGLE_TRACK 4
    [FP - 0x64] = R0;
.Lpass4_off:
    RTS;
.Lpass4_run:
    TRACK_PASS sdk_multi_lfo_track4, 0x64
    RTS;
.size sdk_multi_lfo_loop_pass4, .-sdk_multi_lfo_loop_pass4

/* 8d512404, the selected track's fallback when nothing else ran: IF !CC
 * JUMP 8d51240c (the pass-3 call block); [FP - 0x4c] = R3; JUMP.L 8d510ca0.
 * Its result is [FP - 0x4c]; both of stock's paths continue at 8d510ca0.
 */
.global sdk_multi_lfo_loop_pass3
.type sdk_multi_lfo_loop_pass3, STT_FUNC
sdk_multi_lfo_loop_pass3:
    TRACK_GATE .Lpass3_run, R0
    IF CC JUMP .Lpass3_off;
    SINGLE_TRACK 3
    [FP - 0x4c] = R0;
    JUMP .Lpass3_resume;
.Lpass3_off:
    [FP - 0x4c] = R3;
    JUMP .Lpass3_resume;
.Lpass3_run:
    TRACK_PASS sdk_multi_lfo_track3, 0x4c
.Lpass3_resume:
    [--SP] = R0;
    R0.H = stock_8d510ca0;
    R0.L = stock_8d510ca0;
    RETS = R0;
    R0 = [SP++];
    RTS;
.size sdk_multi_lfo_loop_pass3, .-sdk_multi_lfo_loop_pass3

/* 8d5106e8: stock's getter takes base and track. R7 already points at the
 * current Aux phase in either memory layout. The caller uses the returned
 * words as usual, then tests stock's own on flag. */
.global sdk_multi_lfo_aux_words
.type sdk_multi_lfo_aux_words, STT_FUNC
sdk_multi_lfo_aux_words:
    R2 = R7;
    JUMP.L sdk_lfo_aux_words;
.size sdk_multi_lfo_aux_words, .-sdk_multi_lfo_aux_words

/* Stock's tiny reset helper preserves the caller's loop registers.
 * Reset the copies with a full hook frame before tail-calling it. */
.global sdk_multi_lfo_aux_reset
.type sdk_multi_lfo_aux_reset, STT_FUNC
sdk_multi_lfo_aux_reset:
    HOOK_SAVE
    R0 = R1;
    CALL sdk_lfo_aux_reset;
    HOOK_RESTORE
    JUMP.L stock_8d50f2c0;
.size sdk_multi_lfo_aux_reset, .-sdk_multi_lfo_aux_reset

/* The control service has its own path through this getter. Without it,
 * add the background amounts to R6, replay the displaced live/base test,
 * and let stock do the final clamped addition on either path. */
.section .text
.align 2
.global sdk_multi_lfo_shown
.type sdk_multi_lfo_shown, STT_FUNC
sdk_multi_lfo_shown:
    HOOK_SAVE
    R0 = R4;
    R1 = R7;
    R2 = R6;
    CALL sdk_multi_lfo_animation_amount;
    R6 = R0;
    HOOK_RESTORE
    CC = R0 == 0;
    IF CC JUMP .Lmulti_base;
    JUMP.L stock_8d5aca4c;
.Lmulti_base:
    JUMP.L stock_8d5aca80;
.size sdk_multi_lfo_shown, .-sdk_multi_lfo_shown

/* The stock preset writer keeps the source track in R5 at the type lookup.
 * Tail calls preserve the original argument registers and return address. */
.section .text
.align 2
.global sdk_lfo_export_hook
.type sdk_lfo_export_hook, STT_FUNC
sdk_lfo_export_hook:
    R2 = R5;
    P0.H = sdk_lfo_export; P0.L = sdk_lfo_export;
    JUMP (P0);
.size sdk_lfo_export_hook, .-sdk_lfo_export_hook

/* P5 still addresses the same tick position passed to the stock lock pass. */
.global sdk_lfo_step_hook
.type sdk_lfo_step_hook, STT_FUNC
sdk_lfo_step_hook:
    R1 = [P5];
    P0.H = sdk_multi_lfo_note_step; P0.L = sdk_multi_lfo_note_step;
    JUMP (P0);
.size sdk_lfo_step_hook, .-sdk_lfo_step_hook
