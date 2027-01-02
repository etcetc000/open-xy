/// @file
/// Stock's shapes, faster and pixel for pixel the same: an outline of rectangles is drawn from its
/// corners, and any other outline's cells are sorted by rows.
#include "ShapeFill.hpp"

namespace opxy {
namespace screen {
using platform::at;
using platform::stock;

void stockShapeBlock(Shape* shape)
{
    stock<void(Shape*)>(OPXY_STOCK(8d5ece48))(shape);
}

extern "C" void sdkShapeReset(Shape*) __asm__("sdk_shape_reset");
/// @param shape The outline to empty.
extern "C" void sdkShapeReset(Shape* shape)
{
    reset(shape);
}

extern "C" void sdkShapeMove(Shape*, i32, i32) __asm__("sdk_shape_move");
/// @param shape The outline.
/// @param x Where its next polygon starts, 1/32 pixels.
/// @param y Its row.
extern "C" void sdkShapeMove(Shape* shape, i32 x, i32 y)
{
    moveTo(shape, x, y);
}

extern "C" void sdkShapeLine(Shape*, i32, i32) __asm__("sdk_shape_line");
/// @param shape The outline.
/// @param x Where the line ends, 1/32 pixels.
/// @param y Its row.
extern "C" void sdkShapeLine(Shape* shape, i32 x, i32 y)
{
    lineTo(shape, x, y);
}

extern "C" const Cell* const* sdkShapeSorted(Shape*) __asm__("sdk_shape_sorted");
/// @param shape The outline a painter other than the solid fill reads.
/// @return Its cells in order.
extern "C" const Cell* const* sdkShapeSorted(Shape* shape)
{
    if (shape->state & kCorners) {
        makeCells(shape);
    }
    return stockShapeSorted(shape);
}

extern "C" void sdkShapeFill(Shape*, const FillColour*, u32) __asm__("sdk_shape_fill");
/// @param shape The outline.
/// @param colour Its colour.
/// @param offset Whole pixels to move it by, x in the low half.
extern "C" void sdkShapeFill(Shape* shape, const FillColour* colour, u32 offset)
{
    if ((shape->state & kCorners) &&
        drawCorners(shape, *colour, offset, *at<const Canvas>(OPXY_STOCK(86c05cd8)),
                    at<const unsigned char>(OPXY_STOCK(840c1330)))) {
        return;
    }
    stockShapeFill(shape, colour, offset);
}

extern "C" void sdkShapeSort(Shape*) __asm__("sdk_shape_sort");
/// @param shape The outline to put in order.
extern "C" void sdkShapeSort(Shape* shape)
{
    static u16 rows[kSortRows]; // the GUI's one drawing task is its only user
    const u32 count = shape->cells;
    if (!count) {
        return;
    }
    if (shape->room < count) {
        stock<void(void*)>(OPXY_STOCK(8fed4aa4))(static_cast<void*>(shape->sorted));
        shape->room = count;
        shape->sorted = stock<const Cell**(u32)>(OPXY_STOCK(8fed5158))((count + 1) * 4);
    }
    sortCells(shape->blocks, count, shape->sorted, rows);
}
} // namespace screen
} // namespace opxy
