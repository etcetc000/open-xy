/* Notes moved by semitones (SDK 1.46): the tone_voices service's receive stub, whose register
 * contract C++ cannot express (tone_voices.cpp has the rest).
 */
.section .text
.align 2
.extern sdk_tone_receive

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
