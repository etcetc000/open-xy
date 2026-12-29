/// @file
/// Private shared state for the controller, pattern and processor-link units.
#pragma once
#include "MultiLfoLocks.hpp"

namespace opxy {
namespace platform {
namespace multi_lfo {
// One set per bank of eight. No 64-bit shifts or helper calls on the DSP.
/// Bit set of copy indices across instrument and Aux tracks.
struct Slots {
    /// One 24-bit mask per group of eight tracks.
    u32 bank[2];
    /// Mark a copy for publication.
    /// @param t Track number.
    /// @param c Background copy index.
    void mark(u32 t, u32 c)
    {
        bank[t / 8] |= 1u << ((t % 8) * copies + c);
    }
    /// @param i Flat copy index.
    /// @return Whether the copy is marked.
    bool has(u32 i) const
    {
        return bank[i / 24] & (1u << (i % 24));
    }
    /// @return Whether either bank contains a marked copy.
    bool any() const
    {
        return bank[0] || bank[1];
    }
    /// Clear a published copy.
    /// @param i Flat copy index.
    void remove(u32 i)
    {
        bank[i / 24] &= ~(1u << (i % 24));
    }
};
/// Companion row for one pattern. An empty row has no valid permutation.
struct PatternRow {
    /// The same representation is used in memory and on disk.
    unsigned char data[track_bytes];
};

/// Initial logical numbers assigned to the three background copies.
constexpr unsigned char kHolders[copies] = {1, 2, 3};
/// Retain the eight-edit budget and leave room for an atomic step release.
constexpr u32 kEditLimit = 8;
/// Power of two so modulo indexing survives the producer counter wrapping.
constexpr u32 kPending = 16;
static_assert(kEditLimit + copies <= kPending && 2 * copies <= kPending, "row reserve");
extern Settings slots_gui[tracks][copies];
extern unsigned char visible[tracks];
extern unsigned char holders[tracks][copies];
extern u32 boundaries;
extern u32 switched;
extern u32 locked;
extern u32 linkedFront;
extern Settings effective[tracks][copies];
extern PatternRow rows[tracks][patterns];
extern PatternView view;
extern PatternRow sound;
extern u32 soundSource;
extern Slots dirty;
extern Slots refresh_mask;
extern u32 idle_ticks;
extern Settings queued[tracks][copies];
extern Change pending[tracks][kPending];

void forgetDisplay();
bool validSettings(u32 track, const Settings& s);
const unsigned char* readSettings(const unsigned char* p, Settings& s);
u32 flags(const Settings& s);
bool validOrder(const unsigned char* p);
void encodeRow(u32 t, unsigned char* out);
void remember(u32 t);
void restore(u32 t, const unsigned char* p);
bool synchronize();
void dispatchRow(u32 t, bool withStock, const Settings* overrideFront = nullptr);
} // namespace multi_lfo
} // namespace platform
} // namespace opxy
