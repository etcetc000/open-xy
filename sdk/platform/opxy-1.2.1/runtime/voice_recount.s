/* Stock's recount of the voice pool, uninterrupted (docs/abi-1.2.1.md
 * "Voice recount"): the calls at 8d51de08 (the note-on) and 8d51cf46 (the
 * budget cut) of 8d51cc4a, R0 the voice manager. It counts in the pool itself,
 * so the audio task must not come in between; interrupts are masked around the
 * call and put back as they were. */
.section .text
.align 2
.global sdk_voice_recount
.type sdk_voice_recount, STT_FUNC
sdk_voice_recount:
    [--SP] = R7;
    LINK 0xc;
    P0.H = stock_8d51cc4a; P0.L = stock_8d51cc4a;
    CLI R7;
    CALL (P0);
    STI R7;
    UNLINK;
    R7 = [SP++];
    RTS;
.size sdk_voice_recount, .-sdk_voice_recount
