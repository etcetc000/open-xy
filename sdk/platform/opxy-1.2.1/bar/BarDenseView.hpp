// Playback-only projection. The stock scheduler reads metadata where slot 120
// would normally begin, then reads a slot as base + index * 16.
#pragma once
#include "NoteContainer.hpp"

namespace bar_dense {
using namespace opxy;
using namespace opxy::platform::notes;

/// Temporary playback image with the original slots followed by overflow.
struct Image {
    /// Stock note container.
    Container base;
    /// Alignment space before the extra slots.
    u8 gap[8];
    /// Additional sorted playback slots.
    Slot more[120];
    /// @param i Index in the combined container.
    /// @return The corresponding resident or overflow slot.
    Slot& slot(int i)
    {
        return i < 120 ? base.slots[i] : more[i - 121];
    }
};
static_assert(__builtin_offsetof(Image, more) == 121 * sizeof(Slot),
              "metadata must occupy its own slot");
static_assert(sizeof(Image) == 3856, "check projection budget");

inline bool equal(const Note& a, const Note& b)
{
    return a.position == b.position && a.length == b.length && a.pitch == b.pitch &&
           a.velocity == b.velocity && a.flags == b.flags;
}
inline void merge(Image& dst, const Container& src, unsigned rows)
{
    dst.base = src;
    int a = src.head;
    int prev = -1;
    unsigned b = 0;
    while (a >= 0 || b < rows) {
        int id;
        if (a >= 0 && (b == rows || src.slots[a].note.position <= dst.more[b].note.position)) {
            id = a;
            a = src.slots[a].next;
        } else {
            id = int(b++) + 121;
        }
        dst.slot(id).previous = prev;
        if (prev >= 0) {
            dst.slot(prev).next = id;
        } else {
            dst.base.head = id;
        }
        prev = id;
    }
    if (prev >= 0) {
        dst.slot(prev).next = -1;
    }
    dst.base.tail = prev;
    dst.base.free = -1;
    dst.base.count = src.count + rows;
}
} // namespace bar_dense
