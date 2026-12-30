/* FX chain's sites in stock (FxChainStock.cpp). */
.text
.align 2

/* Replaces CALL (P1); P2 = [FP - 0x24]; at 8d50f6c8 in the send call 8d50f594. R0-R2 hold the effect object,
   left and right; the fourth argument, the parameters, is at the caller's [SP + 0xc]. */
.global sdk_fx_chain_hook
.type sdk_fx_chain_hook, STT_FUNC
sdk_fx_chain_hook:
    LINK 16;
    R3 = [FP + 0x14];
    [SP + 0xc] = R3;
    CALL sdk_fx_chain_process;
    UNLINK;
    P2 = [FP - 0x24];
    RTS;
.size sdk_fx_chain_hook, .-sdk_fx_chain_hook

/* Replaces P5 += 5; R2 = [P5]; at 8d5b144e, where the audio processor unpacks a global parameter message: the ID is
   at P5 - 1, the value at P5. A message of the control link returns to 8d5b1462, past stock's setter. Any other
   returns to 8d5b1452 with P5 and R2 as stock left them; stock sets R0 and R1 next. */
.global sdk_fx_chain_receive_hook
.type sdk_fx_chain_receive_hook, STT_FUNC
sdk_fx_chain_receive_hook:
    P5 += 5;
    LINK 12;
    R0 = B[P5 + -1] (Z);
    R1 = [P5];
    CALL sdk_fx_chain_take;
    UNLINK;
    R0 = R0.B (Z);
    CC = R0 == 0;
    R2 = [P5];
    IF CC JUMP 1f;
    R0 = RETS;
    R0 += 16;
    RETS = R0;
1:
    RTS;
.size sdk_fx_chain_receive_hook, .-sdk_fx_chain_receive_hook

/* Replaces R0 = 0; P1 = 4; at 8d51f204, in the note stock takes of a moved encoder (8d51f1fc). Its two callers are the
   SDK's click hook and the encoder dispatcher 8c0b5c0c, which keeps the event in R6 and is about to offer the turn to
   the page on top. P5 holds the encoder; the caller's return address is in this function's frame, above [FP]. */
.global sdk_fx_chain_turn_hook
.type sdk_fx_chain_turn_hook, STT_FUNC
sdk_fx_chain_turn_hook:
    LINK 12;
    R0 = P5;
    R1 = R6;
    R2 = [FP];
    R2 += 4;
    CALL sdk_fx_chain_moved;
    UNLINK;
    R0 = 0;
    P1 = 4;
    RTS;
.size sdk_fx_chain_turn_hook, .-sdk_fx_chain_turn_hook

/* Stock's effect list on a send whose page shows its second effect. */

/* Replaces R2 = 14; SP += -16; at 8d4e2092 in the call that loads an effect with its default settings,
   8d4e208c(track, effect), just after it saved its registers. A choice taken for the second slot returns 1 from it. */
.global sdk_fx_chain_choose_hook
.type sdk_fx_chain_choose_hook, STT_FUNC
sdk_fx_chain_choose_hook:
    R2 = [FP + 4];
    LINK 20;
    [FP - 4] = R0;
    [FP - 8] = R1;
    CALL sdk_fx_chain_choose;
    R2 = R0.B (Z);
    R0 = [FP - 4];
    R1 = [FP - 8];
    UNLINK;
    CC = R2 == 0;
    IF !CC JUMP 1f;
    R2 = 14;
    SP += -16;
    RTS;
1:
    (R7:4, P5:4) = [SP++];
    UNLINK;
    R0 = 1;
    RTS;
.size sdk_fx_chain_choose_hook, .-sdk_fx_chain_choose_hook
