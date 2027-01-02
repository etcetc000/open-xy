/* Displaced stock prologues for the full-memory unified pool (SharedPool.cpp).
 * Each trampoline replays the exact 8 bytes displaced by the JUMP.A hook at the stock
 * entry point and jumps to stock_<entry+8> via PC-relative JUMP.L (within 1 MiB). */
.text

.align 4
.global sdk_pool_c_malloc_stock
.type sdk_pool_c_malloc_stock, STT_FUNC
sdk_pool_c_malloc_stock:
    .short 0xe800, 0x0000, 0x05e5, 0x3031
    JUMP.L stock_8fed38c8;
.size sdk_pool_c_malloc_stock, .-sdk_pool_c_malloc_stock

.align 4
.global sdk_pool_c_free_stock
.type sdk_pool_c_free_stock, STT_FUNC
sdk_pool_c_free_stock:
    .short 0xe800, 0x0000, 0x04c3, 0x3229
    JUMP.L stock_8fed2c18;
.size sdk_pool_c_free_stock, .-sdk_pool_c_free_stock

.align 4
.global sdk_pool_c_realloc_stock
.type sdk_pool_c_realloc_stock, STT_FUNC
sdk_pool_c_realloc_stock:
    .short 0xe800, 0x0000, 0x05e5, 0x3039
    JUMP.L stock_8fed3b9c;
.size sdk_pool_c_realloc_stock, .-sdk_pool_c_realloc_stock

.align 4
.global sdk_pool_convert_stock
.type sdk_pool_convert_stock, STT_FUNC
sdk_pool_convert_stock:
    .short 0xe800, 0x0000, 0xc682, 0x8641
    JUMP.L stock_8d5992e8;
.size sdk_pool_convert_stock, .-sdk_pool_convert_stock
