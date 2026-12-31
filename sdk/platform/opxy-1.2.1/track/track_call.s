/* The track call: stock 1.2.1's mixer (8d510760) calls each instrument track's
 * voice loop 8d51c708 from one place, 8d510bea, with R0 the voice manager, R1
 * the track and R2 its sum 0x11903600, which it has just cleared; the loop
 * returns in R0 the number of voices it rendered, which the engine's silence
 * check reads. Services that need this call share this one handler, in a fixed
 * order: the mixer's block begins (Mixer.cpp: Sample Studio's player and the
 * per-key sends' reset), stock's loop runs as it always does (the mixer's
 * voice hook inside it included), then the track stage (TrackStage.cpp)
 * processes the sum and gives the count the engine continues with, when any
 * synth here has one (a loader base may have none). Linked
 * only with a track stage: a build with the mixer alone keeps
 * sdk_drum_send_track (mixer_hooks.s); without the mixer, sdk_mixer_begin
 * resolves to the SDK's no-op.
 *
 * The loop reads only R0-R2. Like any C function, it stores R2, P1 and P2 into
 * its caller's 12-byte argument area and reads them back only from there
 * (8d51c722..8d51c756, 8d51c7ea): this handler's frame provides that area.
 */
.section .text
.align 2
.extern sdk_mixer_begin
.extern sdk_track_stage
.extern sdk_track_stage_count
.extern sdk_mixer_bypass
.global sdk_track_call
.type sdk_track_call, STT_FUNC
sdk_track_call:
    /* No mixer clients or stages: enter the original loop with all three arguments
     * and its original return address. P0 and CC are caller scratch at this call. */
    P0.H = sdk_mixer_bypass; P0.L = sdk_mixer_bypass;
    P0 = [P0];
    CC = P0 == 2;
    IF !CC JUMP .Lprocess;
    P0.H = stock_8d51c708; P0.L = stock_8d51c708;
    JUMP (P0);
.Lprocess:
    [--SP] = RETS;
    [--SP] = (R7:5);
    SP += -16;
    R5 = R0;
    R6 = R1;
    R7 = R2;
    /* Stage only: R0-R2 still hold the voice loop arguments. */
    CC = P0 == 1;
    IF CC JUMP .Lvoice;
    CALL sdk_mixer_begin;
    R0 = R5;
    R1 = R6;
    R2 = R7;
.Lvoice:
    P0.H = stock_8d51c708; P0.L = stock_8d51c708;
    CALL (P0);
    P0.H = sdk_track_stage_count; P0.L = sdk_track_stage_count;
    R1 = [P0];
.ifdef OPXY_TAPE_HOST
    /* A tape machine plays and records tracks without a stage of its own. */
    P0.H = sdk_tape_client; P0.L = sdk_tape_client;
    R2 = [P0];
    R1 = R1 | R2;
.endif
    CC = R1 == 0;
    IF CC JUMP .Lno_stage;
    /* Fourth argument: the caller's mixer frame (FP is still its: this makes none).
     * Only Tape reads the current block's Aux Out pointer, while this frame is live. */
    [SP + 12] = FP;
    R2 = R0;
    R0 = R6;
    R1 = R7;
    CALL sdk_track_stage;
.Lno_stage:
    SP += 16;
    (R7:5) = [SP++];
    RETS = [SP++];
    RTS;
.size sdk_track_call, .-sdk_track_call
