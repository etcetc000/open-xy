// Read-only adapters for the stock LED step iterator and BAR piano roll.
#pragma once
#include "BarDenseView.hpp"

namespace bar_display {
using namespace bar_dense;
const Container* snapshot(unsigned track, const Container* resident, Image& storage);

/// Stock pattern layout used by the note display.
struct Pattern {
    /// Pattern bytes preceding the note container.
    u8 prefix[0x457c];
    /// Stock note container used by the display.
    Container notes;
    /// Remaining pattern bytes preserved while projecting notes.
    u8 suffix[0x53f4 - 0x457c - sizeof(Container)];
};
static_assert(sizeof(Pattern) == 0x53f4 && __builtin_offsetof(Pattern, notes) == 0x457c,
              "1.2.1 stock pattern layout");

// Keep stock's pitch scaling consistent across draw calls by including the
// actual lowest and highest notes in each batch. Every list fits its 120-slot
// stack copy. Repeated extrema are the same stock strokes at the same pixels.
template <class Render> void roll(Image& view, Container& batch, Render render)
{
    int low = view.base.head;
    int high = low;
    if (low < 0) {
        return;
    }
    for (int i = low; i >= 0; i = view.slot(i).next) {
        if (view.slot(i).note.pitch < view.slot(low).note.pitch) {
            low = i;
        }
        if (view.slot(i).note.pitch > view.slot(high).note.pitch) {
            high = i;
        }
    }
    const int anchors = (low == high) ? 1 : 2;
    const int perBatch = int(capacity) - anchors;
    int begin = 0;
    do {
        int count = 0;
        int ordinal = 0;
        for (int i = view.base.head; i >= 0; i = view.slot(i).next) {
            if (i != low && i != high) {
                const int n = ordinal++;
                if (n < begin || n >= begin + perBatch) {
                    continue;
                }
            }
            Slot& out = batch.slots[count];
            out.previous = count - 1;
            out.next = count + 1;
            out.note = view.slot(i).note;
            ++count;
        }
        batch.head = 0;
        batch.tail = count - 1;
        batch.count = count;
        batch.slots[count - 1].next = -1;
        batch.free = count < int(capacity) ? count : -1;
        for (int i = count; i < int(capacity); ++i) {
            batch.slots[i].previous = -1;
            batch.slots[i].next = i + 1 < int(capacity) ? i + 1 : -1;
        }
        render();
        begin += perBatch;
    } while (begin < view.base.count - anchors);
}
} // namespace bar_display
