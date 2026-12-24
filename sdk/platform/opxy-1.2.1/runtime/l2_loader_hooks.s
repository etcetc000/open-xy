/* The l2_loader capability's hooks (L2Loader.cpp). The request: stock's engine-change function 8d50e740 (R0 the engine object,
 * R1 the track, R2 the engine or effect number, more arguments on the stack) is entered by a JUMP.L at its first
 * instruction (6 bytes: LINK 0; [--SP] = (R7:6, P5:4); replaced by JUMP.L + a 2-byte NOP). This stub does those two
 * instructions itself, so the frame is exactly stock's, keeps R0-R2 (the arguments stock reads next), calls
 * sdk_l2_request(track, number, caller's return address), and continues at 8d50e746. Every other register it
 * changes is call-clobbered and dead at a function's entry; RETS is restored from the frame LINK made; the stack
 * is back where stock's push left it. */
.section .text
.include "sdk/platform/opxy-1.2.1/runtime/hook.inc"
.align 2
.extern sdk_l2_request
.global sdk_l2_change_hook
.type sdk_l2_change_hook, STT_FUNC
sdk_l2_change_hook:
    LINK 0;
    [--SP] = (R7:6, P5:4);
    [--SP] = R0;
    [--SP] = R1;
    [--SP] = R2;
    R0 = R1;
    R1 = R2;
    R2 = RETS;
    SP += -12;
    CALL sdk_l2_request;
    SP += 12;
    R2 = [SP++];
    R1 = [SP++];
    R0 = [SP++];
    P1 = [FP + 4];
    RETS = P1;
    P1.L = stock_8d50e746;
    P1.H = stock_8d50e746;
    JUMP (P1);
.size sdk_l2_change_hook, .-sdk_l2_change_hook

// Benchmark-one's note-on call (8d57c9ea, CALL 8d50e81c), after its timing-record reset and before its CLI: the
// loader's case status (sdk_l2_note; nothing outside profiling builds), then stock's note-on with the caller's
// registers and stack arguments unchanged.
    .global sdk_l2_note_hook
    .type sdk_l2_note_hook, STT_FUNC
sdk_l2_note_hook:
    [--SP] = RETS;
    [--SP] = R0;
    [--SP] = R1;
    [--SP] = R2;
    SP += -12;
    CALL sdk_l2_note;
    SP += 12;
    R2 = [SP++];
    R1 = [SP++];
    R0 = [SP++];
    RETS = [SP++];
    P1.L = stock_8d50e81c;
    P1.H = stock_8d50e81c;
    JUMP (P1);
    .size sdk_l2_note_hook, .-sdk_l2_note_hook

/* The DSP board's background service tick (stock's call at 8c0ba4f4, the one the audio transport's hook takes too):
 * stock's service first, then sdk_l2_tick with every caller-scratch register preserved, as telemetry_hooks.s does.
 * Stock's service is the audio transport's handler, sdk_telemetry_tick, which calls stock itself, in a build that
 * links it; in any other the link resolves sdk_telemetry_tick to kit_absent (tooling/native.py service_fallbacks)
 * and the stub calls stock's routine, 8d4d6a10, directly. */
    .extern sdk_telemetry_tick
    .extern kit_absent
    .extern sdk_l2_tick
    .align 2
    .global sdk_l2_tick_hook
    .type sdk_l2_tick_hook, STT_FUNC
sdk_l2_tick_hook:
    LINK 0;
    SP += -12;
    P1.L = sdk_telemetry_tick;
    P1.H = sdk_telemetry_tick;
    P2.L = kit_absent;
    P2.H = kit_absent;
    CC = P1 == P2;
    IF !CC JUMP .Lservice;
    P1.L = stock_8d4d6a10;
    P1.H = stock_8d4d6a10;
.Lservice:
    CALL (P1);
    SP += 12;
    HOOK_SAVE;
    CALL sdk_l2_tick;
    HOOK_RESTORE;
    UNLINK;
    RTS;
    .size sdk_l2_tick_hook, .-sdk_l2_tick_hook
