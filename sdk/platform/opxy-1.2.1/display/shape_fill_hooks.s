/* Stock's outline functions past the hooks at their entries (ShapeFill.cpp): each repeats the LINK the hook
 * replaced and goes on at the next instruction. None reads P1 before setting it. */
.section .text
.align 2

.global stock_shape_line
.type stock_shape_line, STT_FUNC
stock_shape_line:
    LINK 0;
    P1.H = stock_8d5ed8a8; P1.L = stock_8d5ed8a8;
    JUMP (P1);
.size stock_shape_line, .-stock_shape_line

.global stock_shape_move
.type stock_shape_move, STT_FUNC
stock_shape_move:
    LINK 0;
    P1.H = stock_8d5ed970; P1.L = stock_8d5ed970;
    JUMP (P1);
.size stock_shape_move, .-stock_shape_move

.global stock_shape_sorted
.type stock_shape_sorted, STT_FUNC
stock_shape_sorted:
    LINK 0;
    P1.H = stock_8d5edb2c; P1.L = stock_8d5edb2c;
    JUMP (P1);
.size stock_shape_sorted, .-stock_shape_sorted

.global stock_shape_fill
.type stock_shape_fill, STT_FUNC
stock_shape_fill:
    LINK 20;
    P1.H = stock_8d5ede40; P1.L = stock_8d5ede40;
    JUMP (P1);
.size stock_shape_fill, .-stock_shape_fill
