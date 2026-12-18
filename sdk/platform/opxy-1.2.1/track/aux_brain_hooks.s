/* The aux_brain capability's three sites (aux_brain.cpp). Each replaces one 4-byte stock load of a note
 * record's pitch byte into R1 (R1 = B [SP + n] (Z)) with a CALL here: the stub does that load itself (the
 * CALL moves no stack, so SP is stock's), then maps R1 in C++ with every other register, ASTAT included,
 * kept as stock had it (hook.inc). Stock's next instruction is its project transpose's CALL 8d58c418 with
 * R0 the track and R1 the pitch, so the Brain comes before the transpose, as stock's own remap orders them.
 * RETS is free: each site's function saved it with LINK and restores it with UNLINK. */
.section .text
.include "sdk/platform/opxy-1.2.1/runtime/hook.inc"
.align 2
.extern sdk_aux_brain_start
.extern sdk_aux_brain_held

/* 8d595a3c, a note start (8d595738's immediate path): R0 the track, record + 0xd at SP + 0x65. */
.global sdk_aux_brain_start_hook
.type sdk_aux_brain_start_hook, STT_FUNC
sdk_aux_brain_start_hook:
    R1 = B [SP + 0x65] (Z);
    HOOK_SAVE;
    CALL sdk_aux_brain_start;
    [SP + 16] = R0;
    HOOK_RESTORE;
    RTS;
.size sdk_aux_brain_start_hook, .-sdk_aux_brain_start_hook

/* 8d59554c, a release (8d595420, after it found the note): R6 the track, its record + 0xd at SP + 0x49. */
.global sdk_aux_brain_release_hook
.type sdk_aux_brain_release_hook, STT_FUNC
sdk_aux_brain_release_hook:
    R1 = B [SP + 0x49] (Z);
    HOOK_SAVE;
    R0 = R6;
    CALL sdk_aux_brain_held;
    [SP + 16] = R0;
    HOOK_RESTORE;
    RTS;
.size sdk_aux_brain_release_hook, .-sdk_aux_brain_release_hook

/* 8d59285e, a retrigger's cut of the same held note (8d592750): R0 the track, its record + 0xd at SP + 0x35. */
.global sdk_aux_brain_cut_hook
.type sdk_aux_brain_cut_hook, STT_FUNC
sdk_aux_brain_cut_hook:
    R1 = B [SP + 0x35] (Z);
    HOOK_SAVE;
    CALL sdk_aux_brain_held;
    [SP + 16] = R0;
    HOOK_RESTORE;
    RTS;
.size sdk_aux_brain_cut_hook, .-sdk_aux_brain_cut_hook
