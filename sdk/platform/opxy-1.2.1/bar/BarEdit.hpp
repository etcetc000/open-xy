// The selected bar uses stock editor slots. Never relocate a
// resident event while the transport or a held recording can still refer to it.
#pragma once
#include "BarDenseView.hpp"
namespace bar_edit {
using namespace bar_dense;
/// Per-track snapshot for editing a pattern larger than the stock list.
struct State {
    /// Notes outside the resident editor slots.
    Note parked[capacity]; // Chronological snapshot of the nonresident notes.
    /// Number of parked notes.
    unsigned count;
    /// Maximum parked count for this data format.
    unsigned limit;
    /// Head of the original stock list.
    i16 residentHead;
    /// Next links before merging the display projection.
    i16 residentNext[capacity];
    /// Whether the parked representation is active.
    bool enabled;
};
inline bool supported(const Note& n)
{
    return n.position >= 0 && n.position < 61440 && n.length && n.length <= 61440 &&
           n.pitch <= 127 && n.velocity && n.velocity <= 127 && !n.flags;
}
inline bool onPage(const Note& n, unsigned page)
{
    return n.position >= int(page * 7680) && n.position < int((page + 1) * 7680);
}
// Insert into the validated free slot, preserving the addresses of all other notes.
inline void restore(Container& c, const Note& note)
{
    int id = c.free;
    int next = c.head;
    int prev = -1;
    Slot& s = c.slots[id];
    c.free = s.next;
    while (next != -1 && c.slots[next].note.position <= note.position) {
        prev = next;
        next = c.slots[next].next;
    }
    s.note = note;
    s.previous = prev;
    s.next = next;
    if (prev < 0) {
        c.head = id;
    } else {
        c.slots[prev].next = id;
    }
    if (next < 0) {
        c.tail = id;
    } else {
        c.slots[next].previous = id;
    }
    ++c.count;
}
inline bool projectView(Image& img, const Container& c, State& state)
{
    bool used[capacity];
    if (state.count > capacity || !valid(c, used)) {
        return false;
    }
    for (unsigned i = 0; i < state.count; ++i) {
        img.more[i].note = state.parked[i];
    }
    state.residentHead = c.head;
    for (int i = c.head; i != -1; i = c.slots[i].next) {
        state.residentNext[i] = c.slots[i].next;
    }
    merge(img, c, state.count);
    return true;
}

// All notes for this page get a resident slot. Remaining resident space keeps
// the earlier or later end of the timeline nearest the half being edited.
// The snapshot keeps source rows independent of both destinations.
inline bool select(State& state, Container& c, unsigned page, Image& snapshot)
{
    if (!state.enabled || page >= 8 || !clearable(c) || !projectView(snapshot, c, state)) {
        return false;
    }
    bool keep[241] = {};
    const int total = snapshot.base.count;
    int required = 0;
    for (int i = snapshot.base.head; i != -1; i = snapshot.slot(i).next) {
        const Note& note = snapshot.slot(i).note;
        keep[i] = onPage(note, page) || !supported(note);
        if (keep[i]) {
            ++required;
        }
    }
    if (required > int(capacity)) {
        return false;
    }
    const int target = total - int(state.limit);
    const bool forward = page < 4;
    int id = forward ? snapshot.base.head : snapshot.base.tail;
    while (required < target) {
        if (!keep[id]) {
            keep[id] = true;
            ++required;
        }
        id = forward ? snapshot.slot(id).next : snapshot.slot(id).previous;
    }
    bool changed = false;
    for (int i = snapshot.base.head; i != -1; i = snapshot.slot(i).next) {
        if (i < int(capacity) && !keep[i]) {
            opxy::platform::notes::unlink(c, i);
            changed = true;
        }
    }
    unsigned parked = 0;
    for (int i = snapshot.base.head; i != -1; i = snapshot.slot(i).next) {
        const Note& note = snapshot.slot(i).note;
        if (!keep[i]) {
            state.parked[parked++] = note;
        } else if (i > int(capacity)) {
            restore(c, note);
            changed = true;
        }
    }
    state.count = parked;
    return changed;
}

// Parked rows change only at a page exchange or load, which invalidates the
// cache. Resident links and payloads can change on a live release or grid edit.
inline bool current(const Image& img, const Container& c, const State& state)
{
    if (img.base.count != int(c.count + state.count) || state.residentHead != c.head) {
        return false;
    }
    int i = c.head;
    for (int n = 0; n < c.count; ++n) {
        if (!index(i) || c.slots[i].next != state.residentNext[i] ||
            !equal(c.slots[i].note, img.base.slots[i].note)) {
            return false;
        }
        i = c.slots[i].next;
    }
    return i == -1;
}
} // namespace bar_edit
