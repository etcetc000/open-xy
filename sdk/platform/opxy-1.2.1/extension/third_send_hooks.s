/* The third send's stubs (ThirdSend.cpp, docs/abi-1.2.1.md#third-send). Its other hooks
 * replace a CALL.A of a C function and enter ThirdSend.cpp directly.
 */
.include "sdk/platform/opxy-1.2.1/runtime/hook.inc"
.section .text
.align 2

/* 8d51234e: the mixer's CALL of Aux 5's audio processor 8d50fdc0, on the DSP board,
 * replaced by a call. The stub runs the third send's stage, then stock's processor.
 * The mixer has summed tracks 1-8 into the aux bus by now and keeps its address at
 * [SP + 0x54], which LINK 0 moves to [FP + 0x5c]; the bus holds 64 interleaved stereo
 * frames. The processor gets the caller's R0-R2 and this frame's 12-byte argument area,
 * and its result comes back in R0.
 */
.extern sdk_third_send_stage
.global sdk_third_send_call
.type sdk_third_send_call, STT_FUNC
sdk_third_send_call:
    LINK 0;
    [--SP] = (R7:4);
    SP += -12;
    R7 = R0;
    R6 = R1;
    R4 = R2;
    R2 = [FP + 0x5c];
    CALL sdk_third_send_stage;
    R0 = R7;
    R1 = R6;
    R2 = R4;
    P1.H = stock_8d50fdc0; P1.L = stock_8d50fdc0;
    CALL (P1);
    SP += 12;
    (R7:4) = [SP++];
    UNLINK;
    RTS;
.size sdk_third_send_call, .-sdk_third_send_call

/* 8c08f7d2: encoder 1's press on Aux 5's M1, CALL.A 8d4db490, the flag it inverts. */
.extern sdk_third_send_enabled
.global sdk_third_send_click
.type sdk_third_send_click, STT_FUNC
sdk_third_send_click:
    LINK 12;
    CALL sdk_third_send_enabled;
    UNLINK;
    RTS;
.size sdk_third_send_click, .-sdk_third_send_click

/* 8d53b83e: the FX page's name call (R0 the track); P4 holds the page. */
.extern sdk_third_send_name
.global sdk_third_send_name_call
.type sdk_third_send_name_call, STT_FUNC
sdk_third_send_name_call:
    R1 = P4;
    JUMP.L sdk_third_send_name;
.size sdk_third_send_name_call, .-sdk_third_send_name_call

/* The aux controller's sites in a build where the third send is their only user. Each
 * makes the same entry and exit as the aux service's stub for its site (aux_hooks.s,
 * aux_menu_hooks.s), which in a build with that service calls the third send first
 * (AuxTracks.cpp, AuxMenu.cpp); see those for the stock code each replaces.
 */

/* 8c08fd30: unshifted keys. sdk_third_send_key always answers 0: stock goes on. */
.extern sdk_third_send_key
.global sdk_third_send_key_hook
.type sdk_third_send_key_hook, STT_FUNC
sdk_third_send_key_hook:
    LINK 0;
    [--SP] = R0;
    [--SP] = R1;
    [--SP] = P0;
    SP += -12;
    CALL sdk_third_send_key;
    SP += 12;
    P0 = [SP++];
    R1 = [SP++];
    R0 = [SP++];
    UNLINK;
    P2 = 50;
    R2 = R0;
    P1 = [P0];
    R7 = R0;
    RTS;
.size sdk_third_send_key_hook, .-sdk_third_send_key_hook

/* 8c08f610: Shift + an aux track's key, just after the LINK of 8c08f60c. */
.extern sdk_third_send_shift_track
.global sdk_third_send_shift_track_hook
.type sdk_third_send_shift_track_hook, STT_FUNC
sdk_third_send_shift_track_hook:
    LINK 0;
    [--SP] = R0;
    [--SP] = R1;
    SP += -12;
    CALL sdk_third_send_shift_track;
    SP += 12;
    R2 = R0;
    R1 = [SP++];
    R0 = [SP++];
    UNLINK;
    CC = R2 == 0;
    IF CC JUMP 1f;
    UNLINK;
    RTS;
1:
    [--SP] = (R7:4);
    R4 = R1;
    R7 = R1;
    R1 = 14;
    RTS;
.size sdk_third_send_shift_track_hook, .-sdk_third_send_shift_track_hook

/* 8c08f540: the aux page method's load of the selected track. */
.extern sdk_third_send_page
.global sdk_third_send_page_hook
.type sdk_third_send_page_hook, STT_FUNC
sdk_third_send_page_hook:
    LINK 0;
    SP += -12;
    CALL sdk_third_send_page;
    SP += 12;
    UNLINK;
    CC = R0 < 0;
    IF CC JUMP 1f;
    UNLINK;
    RTS;
1:
    P1.L = stock_840a0534;
    P1.H = stock_840a0534;
    RTS;
.size sdk_third_send_page_hook, .-sdk_third_send_page_hook

/* 8c08f6ec: Shift + M1 in the aux controller's shifted-key method, which stock ignores
 * and reports handled. */
.extern sdk_third_send_shift_m1
.global sdk_third_send_shift_m1_hook
.type sdk_third_send_shift_m1_hook, STT_FUNC
sdk_third_send_shift_m1_hook:
    LINK 0;
    SP += -12;
    CALL sdk_third_send_shift_m1;
    SP += 12;
    UNLINK;
    UNLINK;
    R0 = 1;
    RTS;
.size sdk_third_send_shift_m1_hook, .-sdk_third_send_shift_m1_hook

/* 8c08fa14: an aux encoder turn; R0/R1/R2 are controller/encoder/event. */
.extern sdk_third_send_turn
.global sdk_third_send_turn_hook
.type sdk_third_send_turn_hook, STT_FUNC
sdk_third_send_turn_hook:
    LINK 0;
    [--SP] = R0;
    [--SP] = R1;
    [--SP] = R2;
    SP += -12;
    CALL sdk_third_send_turn;
    SP += 12;
    R3 = R0;
    R2 = [SP++];
    R1 = [SP++];
    R0 = [SP++];
    UNLINK;
    CC = R3 == 0;
    IF CC JUMP 1f;
    SP += 16;
    (R7:4, P5:3) = [SP++];
    UNLINK;
    RTS;
1:
    P5.L = stock_840a0534;
    P5.H = stock_840a0534;
    RTS;
.size sdk_third_send_turn_hook, .-sdk_third_send_turn_hook

/* Stock's tests of a track for FX I and II (14, 15), each "R0 = 14; CC = track == R0;
 * IF CC JUMP x; R0 = 15" or the same with R1, replaced by a call whose result the next
 * instruction, stock's "CC = track == R0", compares: the track itself when it plays through
 * (sdk_third_send_plays_through), else 15, which then fails as before. None of the four has
 * a branch target inside the eight bytes; every register but the result keeps its value
 * (hook.inc).
 */
.extern sdk_third_send_plays_through
.type sdk_third_send_through, STT_FUNC
/* R0: the track; returns R0 = the track when it plays through, else 15. */
sdk_third_send_through:
    HOOK_SAVE
    CALL sdk_third_send_plays_through;
    CC = R0 == 0;
    R0 = [SP + 12];
    R1 = 15 (X);
    IF CC R0 = R1;
    HOOK_RESULT R0
    HOOK_RESTORE
    RTS;
.size sdk_third_send_through, .-sdk_third_send_through

/* 8d595280: the live notes' forwarding mask 8d595264, the track in R5, the result in R0. */
.global sdk_third_send_forward_hook
.type sdk_third_send_forward_hook, STT_FUNC
sdk_third_send_forward_hook:
    LINK 0;
    R0 = R5;
    CALL sdk_third_send_through;
    UNLINK;
    RTS;
.size sdk_third_send_forward_hook, .-sdk_third_send_forward_hook

/* 8d596ed2: recording's start, the selected track in R0 (kept), the result in R1. */
.global sdk_third_send_record_hook
.type sdk_third_send_record_hook, STT_FUNC
sdk_third_send_record_hook:
    LINK 0;
    [--SP] = R0;
    CALL sdk_third_send_through;
    R1 = R0;
    R0 = [SP++];
    UNLINK;
    RTS;
.size sdk_third_send_record_hook, .-sdk_third_send_record_hook

/* 8c091a02 and 8c091c32: minus and plus, the selected track in R1 (kept), the result in R0. */
.global sdk_third_send_minus_hook
.global sdk_third_send_plus_hook
.type sdk_third_send_minus_hook, STT_FUNC
.type sdk_third_send_plus_hook, STT_FUNC
sdk_third_send_minus_hook:
sdk_third_send_plus_hook:
    LINK 0;
    [--SP] = R1;
    R0 = R1;
    CALL sdk_third_send_through;
    R1 = [SP++];
    UNLINK;
    RTS;
.size sdk_third_send_minus_hook, .-sdk_third_send_minus_hook
.size sdk_third_send_plus_hook, .-sdk_third_send_plus_hook

/* 8c091fc8: a track key's press (the track in R7, the selected one in R1, the global
 * controller in P5), replacing "CC = R7 == R1; R1 = CC; B[P5 + 0x1c] = R1", which it
 * replays. A press of Aux 5's key goes to sdk_third_send_track_key (with R1 = 1 when Aux 5
 * was already selected, 0 when arriving on it). Stock then sets R1 to 0 and selects the
 * track (R0).
 */
.extern sdk_third_send_track_key
.global sdk_third_send_track_key_hook
.type sdk_third_send_track_key_hook, STT_FUNC
sdk_third_send_track_key_hook:
    CC = R7 == R1;
    R1 = CC;
    B[P5 + 0x1c] = R1;
    HOOK_SAVE
    R0 = R7;
    CALL sdk_third_send_track_key;
    HOOK_RESTORE
    RTS;
.size sdk_third_send_track_key_hook, .-sdk_third_send_track_key_hook

/* 8c093888: the mixer's turn method, its first 8 bytes replaced by a jump to
 * sdk_third_send_mixer_turn (ThirdSendMarks.cpp) in a build without the master processor,
 * whose own handler asks the third send first. A turn the third send doesn't take goes
 * on to stock here: the 8 bytes replayed, then the rest of the method.
 */
.global sdk_third_send_stock_mixer_turn
.type sdk_third_send_stock_mixer_turn, STT_FUNC
sdk_third_send_stock_mixer_turn:
    R3 = 8;
    CC = R1 < R3 (IU);
    LINK 12;
    P0.H = stock_8c093890; P0.L = stock_8c093890;
    JUMP (P0);
.size sdk_third_send_stock_mixer_turn, .-sdk_third_send_stock_mixer_turn
