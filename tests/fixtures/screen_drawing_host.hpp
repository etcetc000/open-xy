// Host doubles for stock SVG objects; the real drawing renderer is included.
#pragma once
#include <opxy/draw.hpp>
namespace opxy { namespace binding {
struct DisplayState { u32 ticks; };
using Frame = draw::Frame<1, 2, 1, 0, 1>;
static unsigned resets, renders;
static draw::Input last_input;
inline void display_reset(DisplayState* state, Frame* frame) { ++resets; state->ticks = 0; *frame = {}; }
inline void display_render(DisplayState* state, const draw::Input* input, Frame*) { ++renders; ++state->ticks; last_input = *input; }
// Keep this boundary test away from stock object addresses and SVG setters.
inline bool display_valid(const Frame*) { return false; }
}}
// Stock's pitch-to-pad mapping as the fixture sets it: 0 maps a pitch to no pad.
static opxy::u32 fixture_pads[128];
inline opxy::u32 sdk_drum_pad(opxy::u32, opxy::u32 note) { return note < 128 ? fixture_pads[note] : 0; }
namespace opxy { namespace screen { namespace {
struct Vector { u32 begin, end, capacity; };
inline bool ordered(const Vector& v) { return v.begin && v.end >= v.begin && v.capacity >= v.end; }
struct Command { i32 x, y; u32 type; };
struct Leaf {};
struct PathNode { Leaf leaf; Vector commands; };
struct Base { const void* svg; u32 page; Leaf* values[4]; Leaf* titles[4]; };
struct Controls { bool valid; u32 track; u8 shown[4]; i32 values[4], slots[8]; u32 model, pad; bool choosing; u32 shift; u8 choices[4]; i32 pan, level; u32 line; i32 pads[4]; };
inline PathNode* path_node(void* raw) { return static_cast<PathNode*>(raw); }
template<class T> void clear(T*) {}
inline void bind_controls(Base*) {}
static int group_child[4];  // a group named "group" whose children are these words
inline void* find(Base*, const char* id) {
    return id[0] == 'g' && id[1] == 'r' && !id[5] ? static_cast<void*>(group_child) : nullptr;
}
inline void* child(void* node, u32 i) { return node == group_child && i < 4 ? &group_child[i] : nullptr; }
inline Leaf* text_node(void*) { return nullptr; }
inline PathNode* transform_node(void*) { return nullptr; }
inline u32 palette_ids(void*, const void*) { return 0; }
inline void invalidate(PathNode*) {}
template<unsigned N> void set_words(Leaf*, const u32 (&)[N], const i32 (&)[N]) {}
inline void paint(void*, u32, bool) {}
inline void set_text(Leaf*, const char*) {}
static u32 fixture_note_starts;
// Set: the audio side starts a note right after the counter's next read.
static bool fixture_start_after_read;
inline u32 note_serial(u32) {
    const u32 value = fixture_note_starts;
    if (fixture_start_after_read) { fixture_start_after_read = false; ++fixture_note_starts; }
    return value;
}
inline u32 loop_hit() { return 0; }
inline bool refresh_controls(Base*, Controls&) { return false; }
inline void draw(Base*) {}
inline void draw_hold_strip(u32, i32) {}
}}}
