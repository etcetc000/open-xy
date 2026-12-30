/* The pattern_cc capability's two sites (pattern_cc.cpp).
 *
 * 8d58e712 sits in stock's control-change handler (8d58e708), after the handler
 * saved its frame. Stock loads the status, the CC number and the value here:
 *   R1 = B[P1++]   the status
 *   R3 = R1 & 0xf  the channel
 *   R1 = B[P1--]   the CC number, at [P1 + 1]
 * and the value is at [P1 + 2]. The stub does those loads, hands the CC number
 * and the value to C++, and then leaves R0 as the record, R1 as the CC number,
 * R3 as the channel and R2 as 0xf, which is what stock's next instruction
 * (CC = R1 == 0x1) and its CC 1 and CC 64 handlers read.
 *
 * 8d5986c0 runs once per controller update, four instructions into stock's
 * controller update (8d5986b8): P5 and R7 take the controller, SP makes room for
 * the frame. R0 still holds the controller there, so the C++ update gets it.
 */
.section .text
.include "sdk/platform/opxy-1.2.1/runtime/hook.inc"
.align 2
.extern sdk_pattern_cc_control_change
.extern sdk_pattern_cc_controller_update

/* 8d58e712, stock's control-change handler: P1 points at the message record. */
.global sdk_pattern_cc_control_change_hook
.type sdk_pattern_cc_control_change_hook, STT_FUNC
sdk_pattern_cc_control_change_hook:
    R2 = 0xf;
    R1 = B [P1 + 0] (Z);
    R3 = R1 & R2;
    R0 = B [P1 + 1] (Z);
    R1 = B [P1 + 2] (Z);
    HOOK_SAVE;
    CALL sdk_pattern_cc_control_change;
    HOOK_RESTORE;
    /* Stock's own handlers take the message pointer in R0 (8d58e5a0 for sustain
     * does P0 = R0 and reads B[P0 + 2]), so the two argument registers go back to
     * what the handler expects: the record in R0, the CC number in R1. */
    R0 = P1;
    R1 = B [P1 + 1] (Z);
    RTS;
.size sdk_pattern_cc_control_change_hook, .-sdk_pattern_cc_control_change_hook

/* 8d5986c0, stock's controller update: R0 is the controller. */
.global sdk_pattern_cc_controller_update_hook
.type sdk_pattern_cc_controller_update_hook, STT_FUNC
sdk_pattern_cc_controller_update_hook:
    P5 = R0;
    R7 = R0;
    SP += -0x10;
    P1 = FP;
    HOOK_SAVE;
    CALL sdk_pattern_cc_controller_update;
    HOOK_RESTORE;
    RTS;
.size sdk_pattern_cc_controller_update_hook, .-sdk_pattern_cc_controller_update_hook
