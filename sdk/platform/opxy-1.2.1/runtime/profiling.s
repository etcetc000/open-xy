/* Optional OS 1.2.1 per-voice diagnostic bypasses. The profile enables these
 * only with profiling off. Absolute CALL hooks enter the existing LINK frame;
 * each shim jumps to its stock continuation, without touching SP or RETS.
 * Pointer loads/jumps preserve ASTAT. Replayed loads below belong to audio
 * processing, interleaved with the skipped timestamp/statistics instructions.
 * Keep these shims linked in both modes so one browser kit supports either.
 * A continuation in stock L1 code is loaded whole (Pn = imm32, one 64-bit
 * load) in a build of a collection offering hot_code (OPXY_HOT_CODE, defined
 * with --defsym), whose step reads it exactly; in halves in every other build.
 */
.section .text
.align 2

.global sdk_profile_voice_start
.type sdk_profile_voice_start, STT_FUNC
sdk_profile_voice_start:
.ifdef OPXY_HOT_CODE
    P0 = 0x11a0933c;
.else
    P0.H = 0x11a0;
    P0.L = 0x933c;
.endif
    JUMP (P0);
.size sdk_profile_voice_start, .-sdk_profile_voice_start

.global sdk_profile_osc_start
.type sdk_profile_osc_start, STT_FUNC
sdk_profile_osc_start:
.ifdef OPXY_HOT_CODE
    P0 = 0x11a0964e;
.else
    P0.H = 0x11a0;
    P0.L = 0x964e;
.endif
    JUMP (P0);
.size sdk_profile_osc_start, .-sdk_profile_osc_start

.global sdk_profile_osc_end
.type sdk_profile_osc_end, STT_FUNC
sdk_profile_osc_end:
    P1 = [FP+8];
    P1 = [P1+0x94];
.ifdef OPXY_HOT_CODE
    P0 = 0x11a0978c;
.else
    P0.H = 0x11a0;
    P0.L = 0x978c;
.endif
    JUMP (P0);
.size sdk_profile_osc_end, .-sdk_profile_osc_end

.global sdk_profile_filter_start
.type sdk_profile_filter_start, STT_FUNC
sdk_profile_filter_start:
.ifdef OPXY_HOT_CODE
    P0 = 0x11a097ce;
.else
    P0.H = 0x11a0;
    P0.L = 0x97ce;
.endif
    JUMP (P0);
.size sdk_profile_filter_start, .-sdk_profile_filter_start

.global sdk_profile_filter_end
.type sdk_profile_filter_end, STT_FUNC
sdk_profile_filter_end:
    P2 = [FP+12];
    P1 = [FP+8];
.ifdef OPXY_HOT_CODE
    P0 = 0x11a09974;
.else
    P0.H = 0x11a0;
    P0.L = 0x9974;
.endif
    JUMP (P0);
.size sdk_profile_filter_end, .-sdk_profile_filter_end

.global sdk_profile_voice_end
.type sdk_profile_voice_end, STT_FUNC
sdk_profile_voice_end:
    /* R7 supplies the original voice-lifetime return; P0 is live at resume. */
    R7 = [SP+0x38];
    P0 = [FP+8];
.ifdef OPXY_HOT_CODE
    P1 = 0x11a09bd4;
.else
    P1.H = 0x11a0;
    P1.L = 0x9bd4;
.endif
    JUMP (P1);
.size sdk_profile_voice_end, .-sdk_profile_voice_end

.global sdk_profile_alt_voice_start
.type sdk_profile_alt_voice_start, STT_FUNC
sdk_profile_alt_voice_start:
    P0.H = stock_8d51b2a2;
    P0.L = stock_8d51b2a2;
    JUMP (P0);
.size sdk_profile_alt_voice_start, .-sdk_profile_alt_voice_start

.global sdk_profile_alt_osc_start
.type sdk_profile_alt_osc_start, STT_FUNC
sdk_profile_alt_osc_start:
    P0.H = stock_8d51b53e;
    P0.L = stock_8d51b53e;
    JUMP (P0);
.size sdk_profile_alt_osc_start, .-sdk_profile_alt_osc_start

.global sdk_profile_alt_osc_end
.type sdk_profile_alt_osc_end, STT_FUNC
sdk_profile_alt_osc_end:
    P1 = [P4+0x94];
    P0.H = stock_8d51b67e;
    P0.L = stock_8d51b67e;
    JUMP (P0);
.size sdk_profile_alt_osc_end, .-sdk_profile_alt_osc_end

.global sdk_profile_alt_voice_end
.type sdk_profile_alt_voice_end, STT_FUNC
sdk_profile_alt_voice_end:
    P0.H = stock_8d51b87e;
    P0.L = stock_8d51b87e;
    JUMP (P0);
.size sdk_profile_alt_voice_end, .-sdk_profile_alt_voice_end
