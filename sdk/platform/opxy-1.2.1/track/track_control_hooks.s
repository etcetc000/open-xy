/* 8d5aca48: stock's displayed-value getter 8d5ac9dc(project, track, index, ...)
 * has set R0 nonzero when the sequencer plays, and is about to show the live
 * value then, or else the base value from 8d5ac910. The jump hook replaces
 * that choice: R4 holds the track, R7 the index and [SP + 0x28] the project.
 * The stub calls sdk_param_shown(project, track, index, playing), then asks
 * sdk_lfo_held_amount(track, index, amount) for the LFO amount in R6, and resumes
 * at 8d5aca8e, which adds that amount, clamps at R5 (0) and returns.
 * Callee-saved R4-R7 and P3-P5 are all stock still needs.
 */
.section .text
.align 2
.extern sdk_param_shown
.extern sdk_lfo_held_amount
.global sdk_param_shown_hook
.type sdk_param_shown_hook, STT_FUNC
sdk_param_shown_hook:
    R3 = R0;
    R0 = [SP + 0x28];
    R1 = R4;
    R2 = R7;
    SP += -16;
    [SP + 12] = R3;
    CALL sdk_param_shown;
    [SP + 12] = R0;
    R0 = R4;
    R1 = R7;
    R2 = R6;
    CALL sdk_lfo_held_amount;
    R6 = R0;
    R0 = [SP + 12];
    SP += 16;
    P0.L = stock_8d5aca8e;
    P0.H = stock_8d5aca8e;
    JUMP (P0);
.size sdk_param_shown_hook, .-sdk_param_shown_hook

/* OS 1.2.1 filter.svg frame at 8d539660. Match its frame and registers,
 * replacing only the two selected-instrument queries with the caller's
 * model and parameter vector. The original epilogue returns to the caller. */
.align 2
.global sdk_tape_graph_body
.type sdk_tape_graph_body, STT_FUNC
sdk_tape_graph_body:
    LINK 380;
    [--SP] = (R7:4, P5:3);
    SP += -20;
    P4 = R0;
    R6 = R0;
    [FP - 28] = R1;
    [FP - 36] = R0;
    R4 = R2;
    R0 = [FP + 20];
    P0.L = stock_8d539686;
    P0.H = stock_8d539686;
    JUMP (P0);
.size sdk_tape_graph_body, .-sdk_tape_graph_body
