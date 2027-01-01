/// @file
/// FX chain (docs/extensions.md): a second effect after the one each FX send holds. What
/// the FX page, stock's effect list and the extension runtime ask of FxChainControl.cpp. GUI
/// processor only; send is 0 or 1.
#pragma once
#include <opxy/types.hpp>

/// @brief Offers an encoder turn before any page sees it. While the selected send's track key is
/// held, encoder 1 picks the position shown and encoder 2 moves the effect shown; the others do
/// nothing.
/// @param event Stock's: the continuous step, the signed detents and the speed.
/// @param encoder Physical encoder, from 0.
/// @return Whether the turn was taken.
extern "C" bool sdkFxChainTurn(opxy::u32 encoder,
                               const opxy::i32* event) __asm__("sdk_fx_chain_turn");
/// @brief Offers an encoder click on the send's page. While its track key is held, encoder 1
/// empties the second position, or puts its effect back, if the page shows it; the others do
/// nothing.
/// @param send 0 for FX I, 1 for FX II.
/// @param encoder Physical encoder, from 0.
/// @return Whether the click was taken.
extern "C" bool sdkFxChainClick(opxy::u32 send, opxy::u32 encoder) __asm__("sdk_fx_chain_click");
/// @brief Display task: draws the send's row of positions over a finished frame of its page.
/// @param stockPage Whether the frame shows stock's FX page, not a machine's own screen.
/// @param frame The finished frame, in the display's pixel layout.
/// @param send 0 for FX I, 1 for FX II.
extern "C" void sdkFxChainDraw(unsigned short* frame, opxy::u32 send,
                               bool stockPage) __asm__("sdk_fx_chain_draw");
/// @brief Whether the send's page shows its second effect.
/// @param send 0 for FX I, 1 for FX II.
/// @return True for the second position, false for the first.
extern "C" bool sdkFxChainSecond(opxy::u32 send) __asm__("sdk_fx_chain_second");
/// @brief The second effect's number, or opxy::platform::fx_chain::empty.
/// @param send 0 for FX I, 1 for FX II.
/// @return A number of this build's effect table.
extern "C" opxy::u32 sdkFxChainEngine(opxy::u32 send) __asm__("sdk_fx_chain_engine");
/// @brief A setting of the second effect.
/// @param send 0 for FX I, 1 for FX II.
/// @param slot Control of the effect, 0 to 7.
/// @return The setting, Q31.
extern "C" opxy::i32 sdkFxChainValue(opxy::u32 send, opxy::u32 slot) __asm__("sdk_fx_chain_value");
/// @brief Changes a setting of the second effect; the next tick sends it.
/// @param send 0 for FX I, 1 for FX II.
/// @param slot Control of the effect, 0 to 7.
/// @param value The new value, Q31.
extern "C" void sdkFxChainEdit(opxy::u32 send, opxy::u32 slot,
                               opxy::i32 value) __asm__("sdk_fx_chain_edit");
/// @brief A choice from stock's effect list for the second slot, with the effect's eight default
/// settings. Any task; the next tick takes it.
/// @param send 0 for FX I, 1 for FX II.
/// @param effect An effect number of this build.
/// @param values Eight settings, Q31.
extern "C" void sdkFxChainLoad(opxy::u32 send, opxy::u32 effect,
                               const opxy::i32* values) __asm__("sdk_fx_chain_load");
/// @brief The second effect's packed shift row (ShiftRow.hpp).
/// @param send 0 for FX I, 1 for FX II.
/// @return The packed choices.
extern "C" opxy::i32 sdkFxChainRow(opxy::u32 send) __asm__("sdk_fx_chain_row");
/// @brief Changes it; the next tick stores and sends it.
/// @param send 0 for FX I, 1 for FX II.
/// @param value The packed choices.
extern "C" void sdkFxChainEditRow(opxy::u32 send, opxy::i32 value) __asm__("sdk_fx_chain_edit_row");
/// @brief Each controller tick: follows the open project and sends what changed.
/// @param project The open project's identity, or 0 for none.
extern "C" void sdkFxChainTick(opxy::u32 project) __asm__("sdk_fx_chain_tick");
/// @brief Every accepted key press and release: key 7 or 8 is held for its send's gestures.
/// @param key Stock's key code.
/// @param pressed Whether the key went down.
extern "C" void sdkFxChainKey(opxy::u32 key, bool pressed) __asm__("sdk_fx_chain_key");
