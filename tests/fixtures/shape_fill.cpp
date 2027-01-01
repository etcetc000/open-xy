// The SDK's shapes (display/ShapeFill.hpp) against stock's way: its outline's cells (8d5ed2f4, along rows and columns),
// sorted and filled pixel by pixel (8d5ede3c), on random outlines.
#include "ShapeFill.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
using namespace opxy::screen;
using opxy::i32;
using opxy::u32;
static u32 seed = 7;
static i32 pick(i32 lo, i32 hi)
{
    seed = seed * 1664525u + 1013904223u;
    return lo + static_cast<i32>((seed >> 8) % static_cast<u32>(hi - lo + 1));
}
static unsigned char table[256];
static u16 screen[2][64 * 80];
static void plot(u16& p, u32 amount, const FillColour& c)
{
    if (amount >= 252) {
        p = c.pixel;
        return;
    }
    const u32 part = (amount + 4) >> 3, mask = 0x07e0f81f;
    u32 v;
    if (!p) {
        v = c.spread * part >> 5 & mask;
    } else {
        const u32 was = (p | static_cast<u32>(p) << 16) & mask;
        v = (was + ((c.spread - was) * part >> 5)) & mask;
    }
    p = static_cast<u16>(v | v >> 16);
}
static u32 seen(i32 cover)
{
    return table[std::min(255, std::abs(static_cast<i16>(cover) >> 3))];
}
static void plain(const std::vector<const Cell*>& cells, const FillColour& c, i32 dx, i32 dy, const Canvas& k)
{
    const auto put = [&](i32 x, i32 y, u32 s) {
        if (s && x >= k.left && x < k.right && y >= k.top && y < k.bottom) {
            plot(screen[1][y * 64 + x], s * (c.rgba >> 24) >> 8, c);
        }
    };
    i32 cover = 0;
    size_t i = 0;
    while (i < cells.size() && cells[i]->y + dy < k.top) {
        ++i;
    }
    while (i < cells.size()) {
        const i32 x = cells[i]->x, y = cells[i]->y;
        i32 area = 0;
        for (; i < cells.size() && cells[i]->x == x && cells[i]->y == y; ++i) {
            area += cells[i]->area;
            cover += cells[i]->cover;
        }
        if (static_cast<i16>(area)) {
            put(x + dx, y + dy, seen(cover * 64 - area));
        }
        if (i < cells.size()) {
            for (i32 q = x + (static_cast<i16>(area) ? 1 : 0); q < cells[i]->x; ++q) {
                put(q + dx, y + dy, seen(cover * 64));
            }
        }
    }
}
/// Stock's outline, its lines along rows and columns only.
struct Outline {
    Shape shape = {};
    std::vector<Cell*> blocks;
    std::vector<const Cell*> order;
    ~Outline()
    {
        for (Cell* block : blocks) {
            delete[] block;
        }
    }
    std::vector<const Cell*> finish()
    {
        if (shape.state & kOpen) {
            stockShapeLine(&shape, shape.startX, shape.startY);
            shape.state &= ~kOpen;
        }
        static u16 rows[kSortRows];
        order.resize(shape.cells + 1);
        if (shape.cells) {
            sortCells(shape.blocks, shape.cells, order.data(), rows);
        }
        return {order.begin(), order.begin() + shape.cells};
    }
};
static void add(Shape* shape, i32 column, i32 row, i32 cover, i32 area)
{
    if (!cover && !area) {
        return;
    }
    if (!(shape->cells & 255)) {
        opxy::screen::stockShapeBlock(shape);
    }
    shape->blocks[shape->cells >> 8][shape->cells & 255] = {static_cast<i16>(column), static_cast<i16>(row),
                                                            static_cast<i16>(cover), static_cast<i16>(area)};
    ++shape->cells;
}
void opxy::screen::stockShapeBlock(Shape* shape)
{
    Outline* o = reinterpret_cast<Outline*>(shape);
    if (shape->blocksUsed == o->blocks.size()) {
        o->blocks.push_back(new Cell[256]);
        shape->blocks = o->blocks.data();
    }
    ++shape->blocksUsed;
}
void opxy::screen::stockShapeLine(Shape* shape, i32 x, i32 y)
{
    if (x == shape->x && y != shape->y) { // a line along a row adds nothing
        const i32 column = x >> 5, area = 2 * (x & 31), way = y > shape->y ? 1 : -1;
        const i32 low = std::min<i32>(y, shape->y), high = std::max<i32>(y, shape->y);
        for (i32 row = low >> 5; row * 32 < high; ++row) {
            const i32 part = (std::min(high, row * 32 + 32) - std::max(low, row * 32)) * way;
            add(shape, column, row, part, area * part);
        }
    } else if (x != shape->x && y != shape->y) {
        std::abort();
    }
    shape->x = static_cast<i16>(x);
    shape->y = static_cast<i16>(y);
    shape->state |= kOpen;
}
void opxy::screen::stockShapeMove(Shape* shape, i32 x, i32 y)
{
    if (shape->state & kOpen) {
        stockShapeLine(shape, shape->startX, shape->startY);
    }
    shape->x = shape->startX = static_cast<i16>(x);
    shape->y = shape->startY = static_cast<i16>(y);
}
static bool sorts()
{
    static u16 rows[kSortRows];
    for (u32 round = 0; round < 3000; ++round) {
        std::vector<Cell> cells;
        const i32 tall = round % 7 == 0 ? 5000 : round % 7 == 1 ? 1 : 300, wide = pick(1, 400);
        i32 x = pick(-200, 200), y = pick(-tall, tall);
        for (i32 parts = pick(1, 8); parts; --parts) { // edges, as runs up, down or across
            const i32 dx = pick(-1, 1), dy = pick(-1, 1);
            for (i32 n = pick(1, 300); n; --n) {
                cells.push_back({static_cast<i16>(x), static_cast<i16>(y), 1, 1});
                x += dx;
                y += dy;
            }
            if (pick(0, 1)) {
                x = pick(-wide, wide);
                y = pick(-tall, tall);
            }
        }
        for (u32 n = round < 3 ? 70000 : 0; n; --n) { // more than a row count's halfword holds
            cells.push_back({static_cast<i16>(pick(-wide, wide)), static_cast<i16>(pick(-300, 300)), 1, 1});
        }
        if (round % 3) {
            cells.push_back({0, 0x7fff, 1, 1});
        }
        std::vector<std::vector<Cell>> kept;
        std::vector<Cell*> blocks;
        for (size_t i = 0; i < cells.size(); i += 256) {
            kept.emplace_back(cells.begin() + static_cast<long>(i),
                              cells.begin() + static_cast<long>(std::min(cells.size(), i + 256)));
        }
        std::vector<const Cell*> all, sorted(cells.size() + 2, &cells[0]);
        for (auto& block : kept) {
            blocks.push_back(block.data());
            for (const Cell& c : block) {
                all.push_back(&c);
            }
        }
        sortCells(blocks.data(), static_cast<u32>(cells.size()), sorted.data(), rows);
        if (sorted[cells.size()] || sorted[cells.size() + 1] != &cells[0]) {
            return false;
        }
        sorted.resize(cells.size());
        for (size_t i = 1; i < sorted.size(); ++i) {
            if (place(sorted[i - 1]) > place(sorted[i])) {
                return false;
            }
        }
        std::sort(sorted.begin(), sorted.end()); // each cell once
        std::sort(all.begin(), all.end());
        if (sorted != all || std::count(rows, rows + kSortRows, 0) != kSortRows) {
            return false;
        }
    }
    return true;
}
int main()
{
    if (!sorts()) {
        std::puts("a sort differs");
        return 1;
    }
    for (u32 i = 0; i < 256; ++i) {
        table[i] = static_cast<unsigned char>(i ? 12 + i * 243 / 255 : 0);
    }
    u32 drawn = 0, given = 0, touched = 0;
    for (u32 round = 0; round < 60000; ++round) {
        // One outline through the SDK's entries, one straight to stock's.
        static Outline ours, stocks;
        const i32 dx = pick(-10, 10), dy = pick(-10, 10);
        Shape& shape = ours.shape;
        const bool only = pick(0, 3) != 0; // rectangles only
        i32 parts = pick(0, only ? 14 : 5);
        if (parts && !pick(0, 9)) {
            shape.state &= ~kUnsorted; // as after a fill: the next start empties it
        } else {
            reset(&shape);
        }
        reset(&stocks.shape);
        const auto start = [&](i32 x, i32 y) {
            moveTo(&shape, x, y);
            stockShapeMove(&stocks.shape, x, y);
        };
        const auto line = [&](i32 x, i32 y) {
            lineTo(&shape, x, y);
            stockShapeLine(&stocks.shape, x, y);
        };
        for (; parts; --parts) {
            const bool small = pick(0, 1);
            const i32 x = pick(-300, 2300), y = pick(-300, 2800);
            const i32 w = small ? pick(1, 70) : pick(0, 2000), h = small ? pick(0, 70) : pick(1, 2500);
            const i32 fx = pick(0, 1) ? 1 : -1, fy = pick(0, 1) ? 1 : -1;
            if (only || pick(0, 1)) {
                start(x, y);
                if (pick(0, 1)) {
                    line(x + fx * w, y);
                    line(x + fx * w, y + fy * h);
                    line(x, y + fy * h);
                } else {
                    line(x, y + fy * h);
                    line(x + fx * w, y + fy * h);
                    line(x + fx * w, y);
                }
                if (pick(0, 1)) {
                    line(x, y); // closed by hand, or by what follows
                }
            } else { // an L, or a rectangle with a corner on its side
                start(x, y);
                line(x + w, y);
                line(x + w, y + h);
                line(x + w / 2, y + h);
                line(x + w / 2, y + h / 2);
                line(x, y + h / 2);
            }
        }
        const u32 r = pick(0, 255), g = pick(0, 255), b = pick(0, 255);
        FillColour colour = {};
        colour.rgba = r | g << 8 | b << 16 | static_cast<u32>(pick(0, 1) ? 255 : pick(0, 255)) << 24;
        colour.pixel = static_cast<u16>((r & 0xf8) << 8 | (g & 0xfc) << 3 | b >> 3);
        colour.spread = (colour.pixel | static_cast<u32>(colour.pixel) << 16) & 0x07e0f81f;
        const bool plain_under = pick(0, 1);
        for (u16& p : screen[0]) {
            p = plain_under ? 0x1234 : pick(0, 1) ? 0 : static_cast<u16>(pick(0, 65535));
        }
        std::memcpy(screen[1], screen[0], sizeof screen[0]);
        const Canvas canvas = {reinterpret_cast<opxy::platform::Address>(screen[0]), 64, 80, 128,
                               pick(0, 8), pick(0, 8), pick(40, 64), pick(40, 80)};
        const u32 offset = (static_cast<u32>(dx) & 0xffff) | static_cast<u32>(dy) << 16;
        for (u32 again = 0; again < 2; ++again) { // an outline is drawn each frame until it changes
            if ((shape.state & kCorners) && drawCorners(&shape, colour, offset, canvas, table)) {
                ++drawn;
            } else {
                ++given;
                std::swap(screen[0], screen[1]); // stock's fill of our cells
                plain(ours.finish(), colour, dx, dy, canvas);
                std::swap(screen[0], screen[1]);
            }
            plain(stocks.finish(), colour, dx, dy, canvas);
            if (std::memcmp(screen[0], screen[1], sizeof screen[0])) {
                std::printf("round %u differs\n", round);
                return 1;
            }
        }
        for (u16 p : screen[0]) {
            touched += p == colour.pixel;
        }
        if (!pick(0, 3) && (shape.state & kCorners)) { // another painter wants the cells after all
            makeCells(&shape);
            if (ours.finish().size() != stocks.finish().size()) {
                std::puts("cells differ");
                return 1;
            }
        }
    }
    if (drawn < 20000 || given < 10000 || touched < 1000000) {
        std::printf("too few: %u %u %u\n", drawn, given, touched);
        return 1;
    }
    std::puts("same");
    return 0;
}
