/* Five synthetic machine blobs for the l2_loader simulator probe (tests/test_l2_loader.py): each a function that
 * adds the first word of its own constant table to R0, named by a vtable word. The table's address is a
 * `P0.L = ; P0.H = ` pair, so a copied table is read only through the loader's address records. c and d carry
 * 36,000 bytes after their code: the two do not fit the arena together. */
.macro machine name, value, pad
.section .text.\name,"ax",@progbits
.align 32
.global \name
.type \name, STT_FUNC
\name:
    P0.L = \name\()_table;
    P0.H = \name\()_table;
    R1 = [P0];
    R0 = R0 + R1;
    RTS;
    .space \pad
.size \name, .-\name
.section .rodata.\name\()_table,"a",@progbits
.align 32
.global \name\()_table
.type \name\()_table, STT_OBJECT
\name\()_table:
    .long \value, 0x11111111, 0x22222222, 0x33333333
.size \name\()_table, .-\name\()_table
.section .data.\name\()_word,"aw",@progbits
.align 4
.global \name\()_word
.type \name\()_word, STT_OBJECT
\name\()_word:
    .long \name
.size \name\()_word, 4
.endm

machine blob_a, 0x1234, 2
machine blob_b, 0x0100, 2
machine blob_e, 0x0777, 2
machine blob_c, 0x0c00, 36000
machine blob_d, 0x0d00, 36000
