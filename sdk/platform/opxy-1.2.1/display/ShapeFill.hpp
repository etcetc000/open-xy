#pragma once
/// @file
/// Stock 1.2.1's drawn shapes (its Anti-Grain rasterizer, 1/32 pixel), for ShapeFill.cpp:
/// rectangles drawn from their corners, and an outline's cells sorted by rows. Every pixel is
/// stock's.
#include "Screen.hpp"

namespace opxy {
namespace screen {
using i16 = signed short;   ///< A signed halfword.
using u16 = unsigned short; ///< A halfword.
/// A pixel's part of a shape's outline, sorted by row, then column.
struct Cell {
    i16 x;     ///< Column in memory order, before the shape's offset.
    i16 y;     ///< Row, before the shape's offset.
    i16 cover; ///< Coverage it adds to its row from here on.
    i16 area;  ///< What of that coverage lies outside the shape in this pixel.
};
/// A corner of an outline as it was given, kept in the room of a cell.
struct Corner {
    i16 x;       ///< Column, in 1/32 pixels.
    i16 y;       ///< Row, in 1/32 pixels.
    i16 starts;  ///< Nonzero where a new polygon starts.
    i16 unused6; ///< Zero.
};
static_assert(sizeof(Cell) == 8 && sizeof(Corner) == 8, "Stock 1.2.1 cell");
/// Shape::state, stock's: a line since the last start.
constexpr u32 kOpen = 1;
/// Shape::state, stock's: still taking lines, its cells not sorted yet.
constexpr u32 kUnsorted = 2;
/// Shape::state, the SDK's: no cells yet, only the corners, in the first block after their count.
constexpr u32 kCorners = 0x100;
/// Shape::state, the SDK's: cells, until the next reset.
constexpr u32 kCells = 0x200;
/// Stock's outline of a shape.
struct Shape {
    u32 blocksMade;      ///< Blocks allocated.
    u32 blockRoom;       ///< Room in the list of blocks.
    u32 blocksUsed;      ///< Blocks in use.
    u32 cells;           ///< Number of cells.
    Cell** blocks;       ///< The cells as they were made, 256 to a block.
    Cell* next;          ///< Where the next cell goes.
    const Cell** sorted; ///< The cells in order, then null.
    u32 room;            ///< Cells `sorted` has room for, besides the null.
    Cell now;            ///< The cell being added to.
    i16 x;               ///< The last corner's column.
    i16 y;               ///< The last corner's row.
    i16 startX;          ///< The polygon's first corner's column.
    i16 startY;          ///< The polygon's first corner's row.
    i16 left;            ///< First column a line touches.
    i16 top;             ///< First row a line touches.
    i16 right;           ///< Past the last column a line touches.
    i16 bottom;          ///< Past the last row a line touches.
    u32 state;           ///< kOpen, kUnsorted, kCorners and kCells.
};
static_assert(sizeof(void*) != 4 || (sizeof(Shape) == 60 && __builtin_offsetof(Shape, state) == 56),
              "Stock 1.2.1 outline");
/// A solid colour as stock's fill takes it.
struct FillColour {
    u32 rgba;   ///< Red in the low byte, opacity in the high one.
    u16 pixel;  ///< RGB565.
    u16 stock6; ///< Uninterpreted.
    u32 spread; ///< The pixel with its channels apart.
};
/// The memory stock draws into.
struct Canvas {
    platform::Address pixels; ///< First pixel.
    u32 width;                ///< Uninterpreted here.
    u32 height;               ///< Uninterpreted here.
    u32 stride;               ///< Bytes from a row to the next.
    i32 left;                 ///< First column that may be drawn.
    i32 top;                  ///< First row that may be drawn.
    i32 right;                ///< Past the last column that may be drawn.
    i32 bottom;               ///< Past the last row that may be drawn.
};
static_assert(sizeof(FillColour) == 12, "Stock 1.2.1 colour");

// Stock's own functions, entered past the hooks (shape_fill_hooks.s).
/// @param shape The outline.
/// @param x Where the next polygon starts, 1/32 pixels.
/// @param y Its row.
extern "C" void stockShapeMove(Shape* shape, i32 x, i32 y) __asm__("stock_shape_move");
/// @param shape The outline.
/// @param x Where the line ends, 1/32 pixels.
/// @param y Its row.
extern "C" void stockShapeLine(Shape* shape, i32 x, i32 y) __asm__("stock_shape_line");
/// @param shape The outline to close and sort.
/// @return Its cells in order.
extern "C" const Cell* const* stockShapeSorted(Shape* shape) __asm__("stock_shape_sorted");
/// @param shape The outline.
/// @param colour Its colour.
/// @param offset Whole pixels to move it by, x in the low half.
extern "C" void stockShapeFill(Shape* shape, const FillColour* colour,
                               u32 offset) __asm__("stock_shape_fill");
/// Take another block for cells.
/// @param shape The outline.
void stockShapeBlock(Shape* shape);

/// Rows an outline can be sorted by at once; a taller one, or one of over 65535 cells, is sorted by
/// comparing.
constexpr u32 kSortRows = 2048;
/// @param cell A cell.
/// @return Its place in the order: by row, then by column.
inline i32 place(const Cell* cell)
{
    return cell->y * 65536 + cell->x;
}
/// Sort cells by comparing (a heap sort: no more than n log n steps, whatever the order).
/// @param cells The cells.
/// @param count How many.
inline void sortSlowly(const Cell** cells, u32 count)
{
    for (u32 begin = count / 2, end = count; end > 1;) {
        const Cell* moving;
        if (begin) {
            moving = cells[--begin];
        } else {
            moving = cells[--end];
            cells[end] = cells[0];
        }
        u32 hole = begin;
        for (u32 child; (child = 2 * hole + 1) < end; hole = child) {
            if (child + 1 < end && place(cells[child]) < place(cells[child + 1])) {
                ++child;
            }
            if (place(cells[child]) <= place(moving)) {
                break;
            }
            cells[hole] = cells[child];
        }
        cells[hole] = moving;
    }
}
/// Sort one row's cells by column. They mostly come as a run up or down it.
/// @param cells The row's cells.
/// @param count How many.
inline void sortRow(const Cell** cells, u32 count)
{
    if (cells[0]->x > cells[count - 1]->x) {
        for (u32 i = 0, k = count - 1; i < k; ++i, --k) {
            const Cell* const other = cells[i];
            cells[i] = cells[k];
            cells[k] = other;
        }
    }
    u32 moves = 0;
    for (u32 i = 1; i < count; ++i) {
        const Cell* const cell = cells[i];
        const i32 x = cell->x;
        u32 k = i;
        for (; k && cells[k - 1]->x > x; --k) {
            cells[k] = cells[k - 1];
            ++moves;
        }
        cells[k] = cell;
        if (moves > 8 * count) {
            sortSlowly(cells, count);
            return;
        }
    }
}
/// Put an outline's cells in order, a row at a time: count each row's, place them, and sort each
/// row.
/// @param blocks The cells as made, 256 to a block.
/// @param count How many.
/// @param sorted Room for them and a null.
/// @param rows kSortRows zeros, left zero.
inline void sortCells(Cell* const* blocks, u32 count, const Cell** sorted, u16* rows)
{
    sorted[count] = nullptr;
    if (!count) {
        return;
    }
    // Stock ends an outline with a cell below any screen: it stays last.
    const Cell* const last = &blocks[(count - 1) >> 8][(count - 1) & 255];
    if (last->y == 0x7fff) {
        sorted[--count] = last;
        if (!count) {
            return;
        }
    }
    i32 top = blocks[0][0].y;
    i32 bottom = top;
    for (u32 done = 0; done < count; done += 256) {
        const Cell* cell = blocks[done >> 8];
        for (u32 n = count - done < 256 ? count - done : 256; n; --n, ++cell) {
            const i32 y = cell->y;
            ++rows[static_cast<u32>(y) % kSortRows];
            top = y < top ? y : top;
            bottom = y > bottom ? y : bottom;
        }
    }
    if (count > 0xffff || bottom - top >= static_cast<i32>(kSortRows)) {
        for (u32 i = 0; i < kSortRows; ++i) {
            rows[i] = 0;
        }
        for (u32 i = 0; i < count; ++i) {
            sorted[i] = &blocks[i >> 8][i & 255];
        }
        sortSlowly(sorted, count);
        return;
    }
    u32 at = 0;
    for (i32 y = top; y <= bottom; ++y) { // each row's first place
        u16& row = rows[static_cast<u32>(y) % kSortRows];
        const u32 cells = row;
        row = static_cast<u16>(at);
        at += cells;
    }
    for (u32 done = 0; done < count; done += 256) {
        const Cell* cell = blocks[done >> 8];
        for (u32 n = count - done < 256 ? count - done : 256; n; --n, ++cell) {
            sorted[rows[static_cast<u32>(cell->y) % kSortRows]++] = cell;
        }
    }
    u32 begin = 0;
    for (i32 y = top; y <= bottom; ++y) { // each row's place is now the next one's first
        u16& row = rows[static_cast<u32>(y) % kSortRows];
        const u32 end = row;
        row = 0;
        if (end - begin == 2) {
            const Cell* const a = sorted[begin];
            const Cell* const b = sorted[begin + 1];
            if (a->x > b->x) {
                sorted[begin] = b;
                sorted[begin + 1] = a;
            }
        } else if (end - begin > 2) {
            sortRow(sorted + begin, end - begin);
        }
        begin = end;
    }
}
/// Red and blue in the low half, green in the high one: a pixel's channels apart, to blend in one
/// product.
constexpr u32 kChannels = 0x07e0f81fu;

/// @param cover Signed coverage of a pixel, 2048 for all of it.
/// @return Its place in stock's coverage table.
inline u32 coverage(i32 cover)
{
    i32 a = static_cast<i16>(cover) >> 3;
    if (a < 0) {
        a = -a;
    }
    return static_cast<u32>(a > 255 ? 255 : a);
}
/// @param under The pixel as it is.
/// @param spread The colour, its channels apart.
/// @param amount How much of the colour, of 32.
/// @return The pixel blended as stock blends it.
inline u16 blended(u32 under, u32 spread, u32 amount)
{
    const u32 was = (under | under << 16) & kChannels;
    const u32 now = (was + ((spread - was) * amount >> 5)) & kChannels;
    return static_cast<u16>(now | now >> 16);
}
/// Corners kept before an outline goes to cells; 12 rectangles.
constexpr u32 kMostCorners = 60;
/// @param shape An outline with kCorners.
/// @return How many corners it has.
inline i16& cornerCount(Shape* shape)
{
    return shape->blocks[0][0].x;
}
/// @param shape An outline with kCorners.
/// @return Its corners.
inline Corner* corners(Shape* shape)
{
    return reinterpret_cast<Corner*>(shape->blocks[0] + 1);
}
/// Empty an outline, as stock does.
/// @param shape The outline.
inline void reset(Shape* shape)
{
    shape->blocksUsed = 0;
    shape->cells = 0;
    shape->now.x = shape->now.y = 0x7fff;
    shape->now.cover = shape->now.area = 0;
    shape->left = shape->top = 0x7fff;
    shape->right = shape->bottom = -0x7fff;
    shape->state = (shape->state | kUnsorted) & ~(kOpen | kCorners | kCells);
}
/// Give an outline's corners to stock, which makes its cells.
/// @param shape An outline with kCorners.
inline void makeCells(Shape* shape)
{
    Corner kept[kMostCorners];
    const u32 count = static_cast<u32>(cornerCount(shape));
    const Corner* const from = corners(shape);
    for (u32 i = 0; i < count; ++i) {
        kept[i] = from[i];
    }
    reset(shape);
    shape->state |= kCells;
    for (u32 i = 0; i < count; ++i) {
        (kept[i].starts ? stockShapeMove : stockShapeLine)(shape, kept[i].x, kept[i].y);
    }
}
/// @param shape An outline with kCorners and room for one more.
/// @param x The corner, 1/32 pixels.
/// @param y Its row.
/// @param starts Whether a polygon starts there.
inline void keepCorner(Shape* shape, i32 x, i32 y, bool starts)
{
    i16& count = cornerCount(shape);
    Corner& corner = corners(shape)[count];
    corner.x = static_cast<i16>(x);
    corner.y = static_cast<i16>(y);
    corner.starts = starts;
    corner.unused6 = 0;
    ++count;
    shape->x = static_cast<i16>(x);
    shape->y = static_cast<i16>(y);
}
/// Draw a line to a corner: kept while every line goes along a row or a column.
/// @param shape The outline.
/// @param x The corner, 1/32 pixels.
/// @param y Its row.
inline void lineTo(Shape* shape, i32 x, i32 y)
{
    if (!(shape->state & kCorners)) {
        stockShapeLine(shape, x, y);
        return;
    }
    x = static_cast<i16>(x);
    y = static_cast<i16>(y);
    if (!(shape->state & kUnsorted) || (x == shape->x && y == shape->y)) {
        return;
    }
    if ((x != shape->x && y != shape->y) || static_cast<u32>(cornerCount(shape)) >= kMostCorners) {
        makeCells(shape);
        stockShapeLine(shape, x, y);
        return;
    }
    keepCorner(shape, x, y, false);
    shape->state |= kOpen;
}
/// Start a polygon.
/// @param shape The outline.
/// @param x Its first corner, 1/32 pixels.
/// @param y Its row.
inline void moveTo(Shape* shape, i32 x, i32 y)
{
    if (!(shape->state & kUnsorted)) {
        reset(shape);
    }
    if (shape->state & kCorners) {
        if (shape->state & kOpen) {
            lineTo(shape, shape->startX, shape->startY);
        }
        if ((shape->state & kCorners) && static_cast<u32>(cornerCount(shape)) >= kMostCorners) {
            makeCells(shape);
        }
    } else if (!(shape->state & (kCells | kOpen)) && !shape->cells && !shape->now.cover &&
               !shape->now.area) {
        if (!shape->blocksUsed) {
            stockShapeBlock(shape);
        }
        cornerCount(shape) = 0;
        shape->state |= kCorners;
    }
    if (!(shape->state & kCorners)) {
        stockShapeMove(shape, x, y);
        return;
    }
    keepCorner(shape, x, y, true);
    shape->startX = static_cast<i16>(x);
    shape->startY = static_cast<i16>(y);
}
/// A rectangle, in 1/32 pixels.
struct Rect {
    i32 left;   ///< Its first column.
    i32 top;    ///< Its first row.
    i32 right;  ///< Its right side.
    i32 bottom; ///< Its lower side.
    i32 way;    ///< 1 when the left side was drawn down, -1 when up.
};
/// The most rectangles one outline is drawn from.
constexpr u32 kMostRects = kMostCorners / 5;
/// Read an outline as rectangles that share no pixel.
/// @param corner Its corners, every polygon closed.
/// @param count How many.
/// @param rects Room for kMostRects.
/// @return How many rectangles, or more than kMostRects when it is anything else.
inline u32 readRects(const Corner* corner, u32 count, Rect* rects)
{
    u32 found = 0;
    for (u32 i = 0; i < count;) {
        const Corner* const c = corner + i;
        u32 n = 1;
        while (i + n < count && !c[n].starts) {
            ++n;
        }
        i += n;
        if (n == 1) {
            continue; // no line
        }
        if (n != 5 || c[4].x != c[0].x || c[4].y != c[0].y || found == kMostRects) {
            return kMostRects + 1;
        }
        // Every line runs along a row or a column (lineTo), and none has no length.
        const bool down = c[0].x == c[1].x;
        if (down ? c[1].y != c[2].y || c[2].x != c[3].x || c[3].y != c[0].y
                 : c[1].x != c[2].x || c[2].y != c[3].y || c[3].x != c[0].x) {
            return kMostRects + 1;
        }
        Rect& r = rects[found];
        const bool right = c[2].x > c[0].x;
        const bool below = c[2].y > c[0].y;
        r.left = right ? c[0].x : c[2].x;
        r.right = right ? c[2].x : c[0].x;
        r.top = below ? c[0].y : c[2].y;
        r.bottom = below ? c[2].y : c[0].y;
        // The first line down or up a side is the left one or the right one.
        r.way = (down ? right == below : right != below) ? 1 : -1;
        for (u32 k = 0; k < found; ++k) {
            const Rect& o = rects[k];
            if (r.left >> 5 <= o.right >> 5 && o.left >> 5 <= r.right >> 5 &&
                r.top >> 5 <= o.bottom >> 5 && o.top >> 5 <= r.bottom >> 5) {
                return kMostRects + 1;
            }
        }
        ++found;
    }
    return found;
}
/// Fill a run of pixels.
/// @param p The first, and where the next row's is after `stride` bytes.
/// @param width Pixels in the run.
/// @param rows How many rows.
/// @param stride Bytes from a row to the next.
/// @param amount How much of the colour, of 255.
/// @param colour The colour.
inline void fillRun(platform::Address p, u32 width, u32 rows, u32 stride, u32 amount,
                    const FillColour& colour)
{
    if (amount >= 252) {
        const u32 pixel = colour.pixel;
        const u32 pair = pixel | pixel << 16;
        const u32 odd = p >> 1 & 1;
        const u32 words = (width - odd) >> 1;
        const u32 last = (width - odd) & 1;
        for (; rows; --rows, p += stride) {
            u16* q = reinterpret_cast<u16*>(p);
            if (odd) {
                *q++ = static_cast<u16>(pixel);
            }
            word* w = reinterpret_cast<word*>(q);
            for (u32 n = words; n; --n) {
                *w++ = pair;
            }
            if (last) {
                *reinterpret_cast<u16*>(w) = static_cast<u16>(pixel);
            }
        }
        return;
    }
    const u32 part = (amount + 4) >> 3;
    if (!part) {
        return; // stock writes the pixels back as they are
    }
    u32 under = 0;
    u16 now = blended(under, colour.spread, part);
    for (; rows; --rows, p += stride) {
        u16* q = reinterpret_cast<u16*>(p);
        for (u32 n = width; n; --n) {
            const u32 is = *q;
            if (is != under) { // the pixels under a shape are mostly alike
                under = is;
                now = blended(under, colour.spread, part);
            }
            *q++ = now;
        }
    }
}
/// Draw a rectangle as stock's cells would.
/// @param r The rectangle.
/// @param colour Its colour.
/// @param dx Whole pixels to move it by.
/// @param dy Whole rows to move it by.
/// @param canvas Where to draw.
/// @param table Stock's 256 opacities by coverage.
inline void drawRect(const Rect& r, const FillColour& colour, i32 dx, i32 dy, const Canvas& canvas,
                     const unsigned char* table)
{
    const u32 opacity = colour.rgba >> 24;
    const i32 first = r.left >> 5;
    const i32 last = r.right >> 5;
    const i32 from = r.left & 31;
    const i32 to = r.right & 31;
    const i32 end = (r.bottom + 31) >> 5;
    for (i32 row = r.top >> 5; row < end;) {
        const i32 above = row * 32 > r.top ? row * 32 : r.top;
        const i32 below = (row + 1) * 32 < r.bottom ? (row + 1) * 32 : r.bottom;
        // Whole rows are all alike.
        i32 next = above == row * 32 && below == above + 32 ? r.bottom >> 5 : row + 1;
        const i32 cover = (below - above) * r.way;
        i32 y0 = row + dy;
        i32 y1 = next + dy;
        row = next;
        y0 = y0 < canvas.top ? canvas.top : y0;
        y1 = y1 > canvas.bottom ? canvas.bottom : y1;
        if (y0 >= y1) {
            continue;
        }
        const u32 rows = static_cast<u32>(y1 - y0);
        const platform::Address line =
            canvas.pixels + static_cast<platform::Address>(static_cast<u32>(y0) * canvas.stride);
        const auto pixel = [&](i32 x, i32 value) {
            x += dx;
            if (x >= canvas.left && x < canvas.right) {
                if (const u32 seen = table[coverage(value)]) {
                    fillRun(line + static_cast<platform::Address>(static_cast<u32>(x) * 2), 1, rows,
                            canvas.stride, seen * opacity >> 8, colour);
                }
            }
        };
        if (first == last) {
            if (from != to) {
                pixel(first, 2 * cover * (to - from));
            }
            continue;
        }
        if (from) {
            pixel(first, cover * (64 - 2 * from));
        }
        i32 x0 = first + (from ? 1 : 0) + dx;
        i32 x1 = last + dx;
        x0 = x0 < canvas.left ? canvas.left : x0;
        x1 = x1 > canvas.right ? canvas.right : x1;
        if (x0 < x1) {
            if (const u32 seen = table[coverage(cover * 64)]) {
                fillRun(line + static_cast<platform::Address>(static_cast<u32>(x0) * 2),
                        static_cast<u32>(x1 - x0), rows, canvas.stride, seen * opacity >> 8,
                        colour);
            }
        }
        if (to) {
            pixel(last, 2 * cover * to);
        }
    }
}
/// Draw an outline kept as corners, if it is rectangles only; else give it to stock.
/// @param shape An outline with kCorners.
/// @param colour Its colour.
/// @param offset Whole pixels to move it by, x in the low half.
/// @param canvas Where to draw.
/// @param table Stock's 256 opacities by coverage.
/// @return True when it is drawn; false when it has its cells now.
inline bool drawCorners(Shape* shape, const FillColour& colour, u32 offset, const Canvas& canvas,
                        const unsigned char* table)
{
    if (shape->state & kOpen) {
        lineTo(shape, shape->startX, shape->startY);
        shape->state &= ~kOpen;
        if (!(shape->state & kCorners)) {
            return false;
        }
    }
    Rect rects[kMostRects];
    const u32 count = readRects(corners(shape), static_cast<u32>(cornerCount(shape)), rects);
    if (count > kMostRects) {
        makeCells(shape);
        return false;
    }
    shape->state &= ~kUnsorted; // the next line starts another outline
    for (u32 i = 0; i < count; ++i) {
        drawRect(rects[i], colour, static_cast<i16>(offset), static_cast<i32>(offset) >> 16, canvas,
                 table);
    }
    return true;
}
} // namespace screen
} // namespace opxy
