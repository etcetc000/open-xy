/* The player_lifecycle service's entries (PlayerLifecycle.cpp, SDK 1.38): in a build
 * with a player declaring controlUpdates, lifecycle or saveShift, the factory hook at
 * 8d57ee6c enters sdk_life_player_build in place of extensions_player_build, and
 * Maestro's turn hook at 8c084d18 enters sdk_life_player_turn in place of
 * extensions_player_turn (player_hooks.s). Each matches its stock entry
 * instruction for instruction but for the C++ it calls: sdk_life_build and
 * sdk_life_turn, which call sdk_player_build and sdk_player_turn as those do.
 */
.include "sdk/platform/opxy-1.2.1/runtime/hook.inc"
.section .text
.align 2
.extern sdk_life_build
.extern sdk_life_turn
.extern stock_player_factory_tail

.global sdk_life_player_turn
.type sdk_life_player_turn, STT_FUNC
sdk_life_player_turn:
    HOOK_SAVE
    R0 = R5;
    R1 = R2;
    CALL sdk_life_turn;
    CC = R0 == 0;
    IF CC JUMP .Lturn_stock;
    HOOK_RESTORE
    P0.H = stock_8c084d46;
    P0.L = stock_8c084d46;
    JUMP (P0);
.Lturn_stock:
    HOOK_RESTORE
    R0 = R5;
    R3 = R1;
    P0.H = stock_8c084afc;
    P0.L = stock_8c084afc;
    JUMP (P0);
.size sdk_life_player_turn, .-sdk_life_player_turn

.global sdk_life_player_build
.type sdk_life_player_build, STT_FUNC
sdk_life_player_build:
    HOOK_SAVE
    CALL sdk_life_build;
    CC = R0 == -1;
    IF CC JUMP .Lfactory_stock;
    HOOK_RESULT R0
    HOOK_RESTORE
    RTS;
.Lfactory_stock:
    HOOK_RESTORE
    LINK 0;
    JUMP.L stock_player_factory_tail;
.size sdk_life_player_build, .-sdk_life_player_build
