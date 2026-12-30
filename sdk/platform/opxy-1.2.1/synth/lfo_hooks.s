/* 11a04260: engine-group modulation CALL.A 8d518ec4. The original C
 * arguments are project, track, slot and amount. R4 still holds the full
 * selector >> 8. Pass it as a fifth argument; all callee-saved registers
 * retain their stock values. Other destination groups keep their own calls.
 */
.section .text
.include "sdk/platform/opxy-1.2.1/runtime/hook.inc"
.align 2
.extern sdk_lfo_modulate
.global sdk_lfo_audio
.type sdk_lfo_audio, STT_FUNC
sdk_lfo_audio:
    LINK 0;
    SP += -20;
    R3 = [FP + 20];
    [SP + 12] = R3;
    [SP + 16] = R4;
    CALL sdk_lfo_modulate;
    SP += 20;
    UNLINK;
    RTS;
.size sdk_lfo_audio, .-sdk_lfo_audio

/* Each GUI caller already decoded its group and raw destination into frame
 * locals. Preserve the animation's four C arguments and pass those locals
 * as arguments five and six. LINK saves the caller's FP at [FP].
 */
.extern sdk_lfo_icon_slide
.global sdk_lfo_element_icon
.type sdk_lfo_element_icon, STT_FUNC
sdk_lfo_element_icon:
    LINK 0;
    SP += -24;
    R3 = [FP + 20];
    [SP + 12] = R3;
    P0 = [FP];
    R3 = [P0 - 0x34];
    [SP + 16] = R3;
    R3 = [P0 - 0x38];
    [SP + 20] = R3;
    CALL sdk_lfo_icon_slide;
    SP += 24;
    UNLINK;
    RTS;
.size sdk_lfo_element_icon, .-sdk_lfo_element_icon

.global sdk_lfo_random_icon
.type sdk_lfo_random_icon, STT_FUNC
sdk_lfo_random_icon:
    LINK 0;
    SP += -24;
    R3 = [FP + 20];
    [SP + 12] = R3;
    P0 = [FP];
    R3 = [P0 - 0x28];
    [SP + 16] = R3;
    R3 = [P0 - 0x30];
    [SP + 20] = R3;
    CALL sdk_lfo_icon_slide;
    SP += 24;
    UNLINK;
    RTS;
.size sdk_lfo_random_icon, .-sdk_lfo_random_icon

.global sdk_lfo_value_icon
.type sdk_lfo_value_icon, STT_FUNC
sdk_lfo_value_icon:
    LINK 0;
    SP += -24;
    R3 = [FP + 20];
    [SP + 12] = R3;
    P0 = [FP];
    R3 = [P0 - 0x38];
    [SP + 16] = R3;
    R3 = [P0 - 0x30];
    [SP + 20] = R3;
    CALL sdk_lfo_icon_slide;
    SP += 24;
    UNLINK;
    RTS;
.size sdk_lfo_value_icon, .-sdk_lfo_value_icon

/* 8d53ffb0: group, raw slot and flag are the stock name arguments. P3
 * holds the Element page; its +0x58 word is the knob-strip widget.
 */
.extern sdk_lfo_element_label
.global sdk_lfo_element_name
.type sdk_lfo_element_name, STT_FUNC
sdk_lfo_element_name:
    LINK 0;
    SP += -16;
    R3 = [P3 + 0x58];
    [SP + 12] = R3;
    CALL sdk_lfo_element_label;
    SP += 16;
    UNLINK;
    RTS;
.size sdk_lfo_element_name, .-sdk_lfo_element_name

/* 8d53f888: Element initializes its strip before the first animation. The
 * preceding instruction already saved the full slot at [P5 + 0x18]. R7 is
 * sdk_lfo_range's ownership/group result. Map only the icon offset, then
 * replay the displaced fixed-point multiply; R1 and R0 remain its outputs.
 */
.global sdk_lfo_element_initial_icon
.extern sdk_lfo_icon_slot
.type sdk_lfo_element_initial_icon, STT_FUNC
sdk_lfo_element_initial_icon:
    HOOK_SAVE
    R1 = R7;
    CALL sdk_lfo_icon_slot;
    HOOK_RESULT R0
    HOOK_RESTORE
    R0 <<= 10;
    (R1:0) = R1 * R0 (IS, NS);
    R1 <<= 22;
    RTS;
.size sdk_lfo_element_initial_icon, .-sdk_lfo_element_initial_icon

/* 8d543280 (Value) and 8d540afa (Random): the pages' range call, right after
 * they store the module position and group in frame locals. sdk_lfo_module
 * also takes the shown module word and both locals, to correct them for AMP.
 * P3 (Value) and P4 (Random) hold the vector of the track's shown words from
 * 24 on, its data at +4. Stock has just checked that it reaches word 26.
 * LINK saves the page's FP at [FP].
 */
.extern sdk_lfo_module
.global sdk_lfo_value_page
.type sdk_lfo_value_page, STT_FUNC
sdk_lfo_value_page:
    LINK 0;
    SP += -24;
    P1 = [P3 + 4];
    R3 = [P1 + 8];
    [SP + 12] = R3;
    R3 = [FP];
    R3 += -0x38;
    [SP + 16] = R3;
    R3 = [FP];
    R3 += -0x24;
    [SP + 20] = R3;
    CALL sdk_lfo_module;
    SP += 24;
    UNLINK;
    RTS;
.size sdk_lfo_value_page, .-sdk_lfo_value_page

.global sdk_lfo_random_page
.type sdk_lfo_random_page, STT_FUNC
sdk_lfo_random_page:
    LINK 0;
    SP += -24;
    P1 = [P4 + 4];
    R3 = [P1 + 8];
    [SP + 12] = R3;
    R3 = [FP];
    R3 += -0x28;
    [SP + 16] = R3;
    R3 = [FP];
    R3 += -0x1c;
    [SP + 20] = R3;
    CALL sdk_lfo_module;
    SP += 24;
    UNLINK;
    RTS;
.size sdk_lfo_random_page, .-sdk_lfo_random_page

/* 8d504b22: the evaluator's module decode 8d504ad4, in its branch for the
 * types with six module entries. R2 = the module word (26), R7 = the
 * destination word (27, or 31 on Random): 8d504ad4 has the one caller and
 * leaves R7 alone. For lfo_amp::kModule (LfoAmp.hpp) in R2's upper half,
 * return stock's group 3 (volume), 4 (pitch) or 5 (pan) by the destination's
 * slot, as Element's decode does, with pan for the slot Element leaves empty.
 * Any other word replays the displaced instruction and continues in stock.
 * With block_trims, sdk_lfo_pass (floor_hooks.s) decodes instead.
 */
.global sdk_lfo_group
.type sdk_lfo_group, STT_FUNC
sdk_lfo_group:
    R0 = R2 >> 16;
    R1 = 0x5d80 (X);
    CC = R0 == R1;
    IF CC JUMP 1f;
    R1 = R2 >>> 8;
    P0.L = stock_8d504b26; P0.H = stock_8d504b26;
    JUMP (P0);
1:  R0 = 0x1d02 (X);        /* bits 29 and 30 */
    R0 = EXTRACT (R7, R0.L) (Z);
    R1 = 2;
    R0 = MIN (R0, R1);
    R0 += 3;
    UNLINK;
    RTS;
.size sdk_lfo_group, .-sdk_lfo_group

/* 11a0439a: the pitch destination (group 4), right after it reads the LFO's
 * first sample. R0 = that sample, P5 = the second one's address, R3 = the LFO
 * type, P0 = the LFO's state (phase at +4), P4 = the track's words (shape,
 * word 28, at +0x70), R7 = the amount. Stock reads only R0, R1, R7 and P5
 * afterwards before writing the other caller-saved registers. A Value LFO
 * (type 1) first gets its block completed (sdk_lfo_fill). Then replay the
 * displaced instruction.
 */
.extern sdk_lfo_fill
.global sdk_lfo_pitch
.type sdk_lfo_pitch, STT_FUNC
sdk_lfo_pitch:
    CC = R3 == 1;
    IF !CC JUMP 1f;
    LINK 0;
    SP += -12;
    R0 = P5;
    R0 += -4;
    R1 = [P0 + 4];
    R2 = [P4 + 0x70];
    CALL sdk_lfo_fill;
    SP += 12;
    UNLINK;
    R0 = [P5 + -4];
1:  R1 = R7 * R0 (T);
    R0 = [P5++];
    RTS;
.size sdk_lfo_pitch, .-sdk_lfo_pitch
