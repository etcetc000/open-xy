/// @file
// The FX page's picture of its send, at the top left, beside the header: I, one square a position,
// O, joined by dotted lines. In parallel the two squares are one above the other. It is drawn into
// the frame the display task has just finished.
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace platform {
namespace fx_chain {
namespace marks {
/// RGB565 pixels in columns stored right to left, each 256 pixels from the top; 480 x 220 are the
/// page.
using Pixel = unsigned short;
const opxy::u32 width = 480;  ///< Of the frame, whose columns are stored right to left.
const opxy::u32 height = 220; ///< Of the frame.
const opxy::u32 column = 256; ///< Pixels from one column to the next.
const opxy::u32 square = 14;  ///< Side of a position's square, and the height of the row.
const opxy::u32 letter = 10;  ///< Width of the I and the O.
const opxy::u32 wire = 18;    ///< Width of the dots between two marks.
const opxy::u32 left = 10;    ///< Left edge of the row.
const opxy::u32 top = 33;     ///< Its top: level with the header's FX box, which starts at x = 180.
const opxy::u32 border = 3;   ///< Black around the row.
const Pixel black = 0;        ///< RGB565 black.
const Pixel grey = 0x7bef;    ///< RGB565 mid grey.
const Pixel white = 0xffff;   ///< RGB565 white.

/// @brief Fills a rectangle.
/// @param frame The finished frame, in the display's pixel layout.
/// @param x Left edge, in pixels.
/// @param y Top edge, in pixels.
/// @param w Width, in pixels.
/// @param h Height, in pixels.
/// @param color RGB565 colour.
inline void box(Pixel* frame, opxy::u32 x, opxy::u32 y, opxy::u32 w, opxy::u32 h, Pixel color)
{
    for (opxy::u32 i = x; i < x + w; ++i) {
        Pixel* p = frame + static_cast<__SIZE_TYPE__>(width - 1 - i) * column + y;
        for (opxy::u32 j = 0; j < h; ++j) {
            p[j] = color;
        }
    }
}
/// @brief Three dots, evenly spaced between two neighbours.
/// @param frame The finished frame, in the display's pixel layout.
/// @param x Left edge of the gap, in pixels.
inline void dots(Pixel* frame, opxy::u32 x)
{
    for (opxy::u32 i = 1; i <= 3; ++i) {
        box(frame, x + 4 * i, top + 6, 2, 2, grey);
    }
}
/// @brief The row's width.
/// @param count Positions on the send.
/// @return Its width, in pixels.
inline opxy::u32 rowWidth(opxy::u32 count)
{
    return 2 * letter + count * square + (count + 1) * wire;
}

/// @brief Draws the I that starts the row.
/// @param frame The finished frame, in the display's pixel layout.
/// @param x Its left edge, in pixels.
inline void input(Pixel* frame, opxy::u32 x)
{
    box(frame, x + 4, top, 2, square, grey);
    box(frame, x + 1, top, 8, 2, grey);
    box(frame, x + 1, top + square - 2, 8, 2, grey);
}
/// @brief Draws the O that ends the row, with cut corners.
/// @param frame The finished frame, in the display's pixel layout.
/// @param x Its left edge, in pixels.
inline void output(Pixel* frame, opxy::u32 x)
{
    box(frame, x + 2, top, letter - 4, square, grey);
    box(frame, x, top + 2, letter, square - 4, grey);
    box(frame, x + 2, top + 2, letter - 4, square - 4, black);
}
/// @brief Draws a position's square.
/// @param frame The finished frame, in the display's pixel layout.
/// @param x Left edge, in pixels.
/// @param y Top edge, in pixels.
/// @param shown The page shows this position: white, not grey.
/// @param used It holds an effect: filled, not hollow.
inline void position(Pixel* frame, opxy::u32 x, opxy::u32 y, bool shown, bool used)
{
    box(frame, x, y, square, square, shown ? white : grey);
    if (!used) {
        box(frame, x + 2, y + 2, square - 4, square - 4, black);
    }
}

/// @brief Draws the row in series.
/// @param shown The position the page shows, from 0: its square is white, the others grey.
/// @param used Bit n is set when position n holds an effect: its square is filled, otherwise
/// hollow.
/// @param count Positions on the send, 1 to 4.
/// @param frame The finished frame, in the display's pixel layout.
inline void draw(Pixel* frame, opxy::u32 shown, opxy::u32 used, opxy::u32 count)
{
    opxy::u32 x = left;
    box(frame, x - border, top - border, rowWidth(count) + 2 * border, square + 2 * border, black);
    input(frame, x);
    x += letter;
    dots(frame, x);
    x += wire;
    for (opxy::u32 i = 0; i < count; ++i, x += square + wire) {
        position(frame, x, top, i == shown, used >> i & 1);
        dots(frame, x + square);
    }
    output(frame, x);
}

const opxy::u32 apart = 9; ///< Rows from the middle of the I to that of each parallel square.
/// @brief Draws the two positions in parallel: the first above the second, between one I and one O.
/// @param frame The finished frame, in the display's pixel layout.
/// @param shown The position the page shows, from 0: its square is white, the other grey.
/// @param used Bit n is set when position n holds an effect: its square is filled, otherwise
/// hollow.
inline void drawParallel(Pixel* frame, opxy::u32 shown, opxy::u32 used)
{
    box(frame, left - border, top - apart - border, rowWidth(1) + 2 * border,
        square + 2 * apart + 2 * border, black);
    const opxy::u32 squares = left + letter + wire;
    const opxy::u32 end = squares + square + wire;
    input(frame, left);
    for (opxy::u32 i = 1; i <= 3; ++i) { // the dots part, then meet again
        const opxy::u32 away = apart / 3 * i;
        const opxy::u32 columns[] = {left + letter + 4 * i, end - 2 - 4 * i};
        for (const opxy::u32 x : columns) {
            box(frame, x, top + 6 - away, 2, 2, grey);
            box(frame, x, top + 6 + away, 2, 2, grey);
        }
    }
    position(frame, squares, top - apart, shown == 0, used & 1);
    position(frame, squares, top + apart, shown == 1, used >> 1 & 1);
    output(frame, end);
}
} // namespace marks
} // namespace fx_chain
} // namespace platform
} // namespace opxy
