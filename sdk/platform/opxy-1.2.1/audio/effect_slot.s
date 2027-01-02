/* Stock builds a send's new effect over the old one, in the send's 480 bytes, and its lofi and chorus read words
 * that neither their constructor nor their init writes (docs/abi-1.2.1.md, Send effects). Clear the slot first.
 *
 * Entered by a CALL at 8d506f54 in create_send_fx, in place of R0 = R1 + R0; CALL (P1): R0 the slot's offset, R1 the
 * slots' base, P1 the effect's factory, which returns to 8d506f58 with the object in R0 as before. The old effect has
 * faded out and is not called again. Only registers a call may change are used, and no stack. */
.section .text
.align 2
.global sdk_effect_slot
.type sdk_effect_slot, STT_FUNC
sdk_effect_slot:
    R0 = R1 + R0;
    P0 = R0;
    R1 = 0;
    P2 = 120;
    LSETUP (.Lclear, .Lclear) LC0 = P2;
.Lclear:
    [P0++] = R1;
    JUMP (P1);
.size sdk_effect_slot, .-sdk_effect_slot
