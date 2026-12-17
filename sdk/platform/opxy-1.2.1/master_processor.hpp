#pragma once
#include <opxy/master_processor.hpp>
namespace opxy { namespace platform { namespace master_processor {
const u32 ramp_frames = 882, message_id = 128, commit_id = 137, max_processors = 16;
// State words: the eight parameter slots, then the shift row's stepped words.
const u32 shift_controls = master::shift_controls, master_slots = master::prepared_slots;
// The commit (ID 137): the sequence's low bits, then the shift row's packed index.
const u32 sequence_bits = 10, sequence_mask = (1u << sequence_bits) - 1, shift_index_bits = 21;
const u32 shift_states = 1u << shift_index_bits;
struct Parameter { const char* id; const char* label; i32 initial; u32 position, steps; };
// A shift-row control: its saved ID, header title, choice labels and count, and
// its initial stepped word (shift_word of the declared default's choice).
struct Shift { const char* id; const char* title; const char* const* labels; u32 choices; i32 initial; };
struct Display { void (*frame)(i32); void (*reset)(); void (*parameter_reset)(u32); };
struct Registration {
    const char* id;
    const master::Processor* processor;
    const Parameter* parameters;
    u32 parameter_count;
    const Display* display;
    const Shift* shift;
    u32 shift_count;
};
// A shift-row choice as the word an effect's DSP sees for it: the middle of its
// bucket (shift_row.hpp midpoint), and back. A word outside 0..0x7fffffff reads 0.
inline i32 shift_word(u32 choice, u32 count) {
    const u32 bucket = 0x7fffffffu / (count ? count : 1);
    return static_cast<i32>(choice * bucket + bucket / 2);
}
inline u32 shift_choice(i32 word, u32 count) {
    if (count < 2 || word <= 0) return 0;
    const u32 choice = static_cast<u32>(word) / (0x7fffffffu / count);
    return choice < count ? choice : count - 1;
}
// Immutable, compact registry of included extensions. Index zero is always EQ.
u32 processor_count();
Registration registration(u32 type);
const Parameter* parameters(u32& count, u32 type);
const Parameter* parameters(u32& count);
const Shift* shifts(u32& count, u32 type);
const Shift* shifts(u32& count);
const char* owner(u32 type);
const char* owner();
struct State { i32 values[master_slots]; u32 type; };
State current();
State defaults(u32 type = 0);
void loaded_state(u32 project, const State& state);
State restore_state(u32 project);
struct Menu {
    i32 values[master_slots], bank[max_processors + 1][master_slots];
    u8 shown[page_controls];
    u32 type, candidate;
    bool open, initialized;
    void reset(); void show(); void confirm(); void cancel(); void click(u32); u32 signature() const;
    u32 choice(u32 control) const;  // the shown processor's shift choice, 0 beyond its row
};
extern Menu menu;
void clear_pending();
void frame(i32 elapsed); void parameter_reset(u32 slot); void reset_project();
}}}

namespace opxy { namespace platform { namespace master_filter = master_processor; }}
