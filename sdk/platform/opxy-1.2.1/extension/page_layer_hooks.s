.section .text
.align 2

/* 8c0b12e4: LINK 0x44; [--SP] = (R7:4, P5:3); SP += -0x14. */
.global sdk_page_stock_turn
.type sdk_page_stock_turn, STT_FUNC
sdk_page_stock_turn:
    LINK 0x44;
    [--SP] = (R7:4, P5:3);
    SP += -0x14;
    P0.H = stock_8c0b12ec; P0.L = stock_8c0b12ec;
    JUMP (P0);
.size sdk_page_stock_turn, .-sdk_page_stock_turn

/* Replay the complete Aux turn prologue, resuming at the optional
 * aux_menu hook so its controller and effect routing still run. */
.global sdk_page_stock_aux_turn
.type sdk_page_stock_aux_turn, STT_FUNC
sdk_page_stock_aux_turn:
    LINK 0x30;
    [--SP] = (R7:4, P5:3);
    SP += -0x10;
    P0.H = stock_8c08fa14; P0.L = stock_8c08fa14;
    JUMP (P0);
.size sdk_page_stock_aux_turn, .-sdk_page_stock_aux_turn
