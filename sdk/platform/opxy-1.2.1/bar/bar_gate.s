/* Original BAR controller entries. Each gateway replays eight overwritten
 * bytes. P0 is caller-saved and is not read by either continuation. */
.section .text
.align 2
.global sdk_bar_stock_press
.type sdk_bar_stock_press, STT_FUNC
sdk_bar_stock_press:
    LINK 0;
    [--SP] = (R7:6, P5:4);
    P4 = R1;
    P0.H = stock_8c084264; P0.L = stock_8c084264;
    JUMP (P0);
.size sdk_bar_stock_press, .-sdk_bar_stock_press

.global sdk_bar_stock_shift_press
.type sdk_bar_stock_shift_press, STT_FUNC
sdk_bar_stock_shift_press:
    P1 = R1;
    LINK 0;
    [--SP] = (R7:7, P5:5);
    P0.H = stock_8c0844b4; P0.L = stock_8c0844b4;
    JUMP (P0);
.size sdk_bar_stock_shift_press, .-sdk_bar_stock_shift_press
