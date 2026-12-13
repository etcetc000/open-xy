/* A note player's tone pitch (SDK 1.46, resources.tonePitch): the tone_pitch service's two
 * stubs whose register contract C++ cannot express (tone_pitch.cpp has the rest).
 */
.section .text
.align 2
.extern sdk_tone_start
.extern sdk_tone_receive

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
    P0.H = 0x8d59;
    P0.L = 0x5738;
    JUMP (P0);
.size sdk_tone_start_hook, .-sdk_tone_start_hook

/* 8d5b1298: the audio message receiver's (8d5b1260) exit for a kind it has no handler for,
 * reached from its kind table or its range check, inside its LINK 0x1c frame with P5 the
 * message (kind at + 2) and the caller's P5 at [SP + 0x18]. Stock answers 0 there; the
 * service's kind (0x9a, tone_pitch.hpp) goes to sdk_tone_receive and is answered 1, as a
 * handled kind is. The 8-byte bundle this replaces (R0 = 0 with P5 = [SP + 0x18]) and the
 * exit after it are replayed here. */
.global sdk_tone_receive_hook
.type sdk_tone_receive_hook, STT_FUNC
sdk_tone_receive_hook:
    R0 = B [P5 + 2] (Z);
    R1 = 0x9a (Z);
    CC = R0 == R1;
    IF !CC JUMP .Lreceive_none;
    R0 = P5;
    CALL sdk_tone_receive;
    R0 = 1;
    JUMP .Lreceive_exit;
.Lreceive_none:
    R0 = 0;
.Lreceive_exit:
    P5 = [SP + 0x18];
    UNLINK;
    RTS;
.size sdk_tone_receive_hook, .-sdk_tone_receive_hook
