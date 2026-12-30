/// @file
/// The AMP icon on the Value and Random LFO pages.
///
/// Neither page has artwork for AMP. Both show Element's "amp" tile, which stock
/// loads with every other page at startup (docs/abi-1.2.1.md, "AMP on Value and
/// Random").
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace platform {
namespace lfo_icon {
/// One pixel in a stock drawing matrix (Q10).
constexpr i32 kPixel = 1024;
/// Height of a module tile, and the distance between two on a strip.
constexpr i32 kTile = 60;
/// Top of the "amp" tile in Element's picture, reroutelfo.svg.
constexpr i32 kOnElement = 260;
/// Top of the place after the six tiles of Value's strip (singlelfo.svg), the last at 380.
constexpr i32 kOnValue = 440;
/// Top of the one place Random's tiles share (rndlfo.svg).
constexpr i32 kOnRandom = 50;
/// Height of the screen.
constexpr i32 kScreen = 222;

/// @param strip Vertical offset of Value's strip (Q10), which stock animates.
/// @return How far to move the tile so that it follows the strip's last one (Q10).
constexpr i32 valueShift(i32 strip)
{
    return (kOnValue - kOnElement) * kPixel + strip;
}

/// @return How far to move the tile to where Random shows its module (Q10).
constexpr i32 randomShift()
{
    return (kOnRandom - kOnElement) * kPixel;
}

/// @param shift Vertical move of the tile (Q10).
/// @return Whether any of the moved tile is on the screen.
constexpr bool onScreen(i32 shift)
{
    return kOnElement * kPixel + shift < kScreen * kPixel &&
           (kOnElement + kTile) * kPixel + shift > 0;
}

struct Node;

/// What stock hands every node it draws.
struct Context {
    const void* document; /**< Artwork whose colours the node's fills and strokes index. */
    i32 matrix[9];        /**< Q10, with the move in words 6 (x) and 7 (y). */
    i16 x;                /**< Horizontal move for shapes drawn from their cache, in pixels. */
    i16 y;                /**< Vertical move for shapes drawn from their cache, in pixels. */
    u32 layer;            /**< Layer to draw. */
};

/// The methods of a node that the icon needs, in stock's order.
struct Methods {
    const void* stock0[2];                    /**< Not used here. */
    void (*draw)(Node* node, const Context*); /**< Draw the node and its children. */
    const void* stock12[8];                   /**< Not used here. */
    void (*forget)(Node* node);               /**< Drop the node's cached shapes. */
};

/// A stock drawing node. A group lists its children.
struct Node {
    const Methods* methods; /**< Stock's method table. */
    u32 stock4[17];         /**< Uninterpreted bytes preserving the stock field offsets. */
    Node** begin;           /**< First child. */
    Node** end;             /**< One past the last child. */
};

/// The fields the Value and Element pages share.
struct Page {
    const void* stock0[2]; /**< Uninterpreted bytes preserving the stock field offsets. */
    const void* document;  /**< The loaded artwork, 0 until it loads. */
    u32 stock12[5];        /**< Uninterpreted bytes preserving the stock field offsets. */
    i32 strip;             /**< Value only: vertical offset of the module strip (Q10). */
    u32 stock36[2];        /**< Uninterpreted bytes preserving the stock field offsets. */
    const Node* targets;   /**< The group of module tiles, bound when the artwork loads. */
};
static_assert(
    sizeof(void*) != 4 ||
        (sizeof(Context) == 48 && __builtin_offsetof(Context, x) == 40 &&
         __builtin_offsetof(Methods, draw) == 8 && __builtin_offsetof(Methods, forget) == 44 &&
         __builtin_offsetof(Node, begin) == 72 && __builtin_offsetof(Page, document) == 8 &&
         __builtin_offsetof(Page, strip) == 32 && __builtin_offsetof(Page, targets) == 44),
    "Stock 1.2.1 drawing layout");

/// @brief Draw the Value LFO page, then the AMP tile at the end of its module strip.
/// @param page The page stock is about to draw.
/// @param layer Layer to draw, passed on to stock.
void drawValuePage(Page* page, u32 layer) __asm__("sdk_lfo_value_draw");
/// @brief Draw the Random LFO page, then the AMP tile when the page shows AMP.
/// @param page The page stock is about to draw.
/// @param layer Layer to draw, passed on to stock.
void drawRandomPage(Page* page, u32 layer) __asm__("sdk_lfo_random_draw");
} // namespace lfo_icon
} // namespace platform
} // namespace opxy
