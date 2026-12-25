/* 8c042a70: stock's folder walk (8c042934) calls itself for a folder in the one
 * it listed. The hook replaces its last two argument moves and the call; R1 holds
 * the folder's path, R2 the callback and R3 the order. This makes those two moves
 * in the walk's own frame and leaves the call to sdk_walk_folder (Presets.cpp),
 * which returns to the walk.
 */
.section .text
.align 2
.extern sdk_walk_folder
.global sdk_walk_folder_hook
.type sdk_walk_folder_hook, STT_FUNC
sdk_walk_folder_hook:
    [SP + 12] = R3;
    R0 = [FP + 8];
    JUMP.L sdk_walk_folder;
.size sdk_walk_folder_hook, .-sdk_walk_folder_hook
