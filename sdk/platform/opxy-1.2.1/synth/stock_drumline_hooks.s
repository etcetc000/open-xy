/* OS 1.2.1 hooks for synths that run stock drumline voices (resources.stockVoice
 * "drumline"), linked with stock_drumline.cpp. Each replaces whole decoded
 * instructions on the authenticated image.
 */
.include "sdk/platform/opxy-1.2.1/runtime/hook.inc"
.section .text
.align 2
.extern sdk_drumline_page_choice
.extern sdk_drumline_envelope_classify

/* 8c0b1266: the instrument page choice's M2 case (8c0b1198, the instrument
 * controller's +0x2c) shows Drumline's own page (9, dbox_t2) only for engine 4:
 * CC = R0 == R1 (R1 = 4); IF !CC JUMP 8c0b127c; R1 = [P5 + 4]; CC = R1 == 0.
 * For a drumline-voice synth the stub returns the machine's page from the page
 * choice itself, with its epilogue (SP += 0x10; (R7:7, P5:5) = [SP++]; UNLINK,
 * which reloads the caller's RETS). Otherwise it runs the replaced instructions
 * and returns to stock's IF !CC JUMP 8c0b127c, which takes the other pages (24,
 * 25) when CC is clear. */
.global extensions_drumline_page
.type extensions_drumline_page, STT_FUNC
extensions_drumline_page:
    HOOK_SAVE
    CALL sdk_drumline_page_choice;
    HOOK_RESULT_R3 R0
    HOOK_RESTORE
    CC = R3 == 0;
    IF CC JUMP .Ldrumline_page_stock;
    SP += 0x10;
    (R7:7, P5:5) = [SP++];
    UNLINK;
    R0 = R3;
    RTS;
.Ldrumline_page_stock:
    CC = R0 == R1;
    IF !CC JUMP .Ldrumline_page_return;
    R1 = [P5 + 4];
    CC = R1 == 0;
.Ldrumline_page_return:
    RTS;
.size extensions_drumline_page, .-extensions_drumline_page

/* 8d529384: stock's envelope page (adsr, 24) asks, in filter mode, whether the
 * track's engine is a drum engine (CALL 8d5b79f0, R0 = engine). For a synth it
 * draws the amp envelope behind the filter envelope; for drum engines only the
 * filter envelope. A drumline-voice synth answers as Drumline does. Every other
 * caller of 8d5b79f0, the renderer selector among them, is unchanged. */
.global extensions_drumline_envelope_classify
.type extensions_drumline_envelope_classify, STT_FUNC
extensions_drumline_envelope_classify:
    HOOK_SAVE
    CALL sdk_drumline_envelope_classify;
    HOOK_RESULT R0
    HOOK_RESTORE
    RTS;
.size extensions_drumline_envelope_classify, .-extensions_drumline_envelope_classify
