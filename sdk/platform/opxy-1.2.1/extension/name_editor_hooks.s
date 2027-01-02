.section .text
.align 2

/* Replay the sample controller's argument loads before replacing its call.
 * R6 is the stock name editor and P5 points at the controller key event. */
.global sdk_sample_name_editor_key
.type sdk_sample_name_editor_key, STT_FUNC
sdk_sample_name_editor_key:
    R0 = R6;
    R1 = [P5];
    R2 = 1;
    JUMP.L sdk_name_editor_key;
.size sdk_sample_name_editor_key, .-sdk_sample_name_editor_key
