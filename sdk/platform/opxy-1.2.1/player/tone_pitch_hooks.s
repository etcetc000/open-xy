/* A note player's tone pitch (SDK 1.46, resources.tonePitch): the tone_pitch service's start
 * stub, whose register contract C++ cannot express (TonePitch.cpp has the rest).
 */
.section .text
.align 2
.extern sdk_tone_start

/* 8d57d6c8: Maestro's tone start (8d57d5e8, which stock's step calls for each chord record)
 * calls note start (8d595738) for a tone whose delay was 0, with P5 the tone's pitch byte
 * (the tone + 4: delay, pitch, velocity, then its two spare bytes). The CALL enters here,
 * every argument in place (R0-R2, the rest on the stack) and RETS stock's. While a declaring
 * player's step runs (sdk_tone_stepping) a tone with an offset (its first spare byte) goes
 * to sdk_tone_start, which starts it between its offset's messages; any other tone, and
 * every tone of any other player, goes straight to note start. Only P0, R3 and CC change,
 * which the call may clobber as well. */
.global sdk_tone_start_hook
.type sdk_tone_start_hook, STT_FUNC
sdk_tone_start_hook:
    P0.H = sdk_tone_stepping;
    P0.L = sdk_tone_stepping;
    P0 = [P0];
    CC = P0 == 0;
    IF CC JUMP .Ltone_stock;
    R3 = B [P5 + 2] (X);
    CC = R3 == 0;
    IF CC JUMP .Ltone_stock;
    P0.H = sdk_tone_due;
    P0.L = sdk_tone_due;
    B [P0] = R3;
    JUMP.L sdk_tone_start;
.Ltone_stock:
    P0.H = stock_8d595738;
    P0.L = stock_8d595738;
    JUMP (P0);
.size sdk_tone_start_hook, .-sdk_tone_start_hook
