// Four of stock's LFOs per stock LFO page (docs/extensions.md, multi_lfo).
// Stock's own storage (the pattern's LFO type, on flag and track words 24-31)
// holds the LFO its page shows; the other three are the SDK's copies, which
// the audio role runs through stock's own LFO code beside it: every type,
// every destination, every sample.
//
// GUI role: which LFO stock's storage holds, the three copies and which LFO
// each copy slot holds, kept in the project companion (open-xy.lfo-copies) and
// published to the audio role over B3 (state below). Showing another LFO swaps
// it with stock's through stock's own setters, as stock's type list does.
// Audio role: the received copies, their LFO state per stock LFO state, and the
// evaluation around each of stock's LFO calls (MultiLfoAudio.cpp). Every
// change reaches it as a pending change that the render takes at the start of
// the track's next block, so a swap never restarts or doubles an LFO.
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace extensions {
struct LfoCanvas;
}
namespace platform {
namespace multi_lfo {
const u32 instruments = 8, tracks = 16, copies = 3, words = 8, lfos = copies + 1;
// Stock's LFO parameters are track words 24-31 (+0x60 of a track's words).
const u32 first_word = 24;
// Stock's LFO state, per voice and per track.
const u32 state_bytes = 0x7c;

/// One LFO snapshot in stock control units.
struct Settings {
    /// Enable flag.
    u32 on;
    /// Stock oscillator type.
    u32 type;
    /// Eight instrument controls. Aux uses only the first four.
    i32 words[8];
};
/// @param type Stock oscillator number (tremolo, value, random, element or duck).
/// @return Whether the instrument oscillator is supported.
inline bool validType(u32 type)
{
    return type == 0 || type == 1 || type == 2 || type == 3 || type == 6;
}
// Aux uses the shared four controls and its own waveform, never the instrument type selector.
inline u32 settingWords(u32 track)
{
    return track < instruments ? words : 4;
}

// B3 virtual parameters, 223-253 of a byte: clear of device identity, Sample Studio (through 160) and a tape machine's
// (161-222: sdk_tape_receive offers it every one that gets past this unit).
// - A copy is a transaction: begin (track | slot << 4 | sequence << 6), flags
//   (on | type << 1), its eight words, then commit (sequence).
// - A swap is one too: begin (track | slot << 4 | sequence << 6); the slot's
//   next settings (the LFO stock's storage held: flags, eight words); stock's
//   next settings (the LFO the slot held: flags, eight words); commit.
// An incomplete one changes nothing.
const u32 message_begin = 223, message_flags = 224, message_word = 225, message_commit = 233;
const u32 swap_begin = 234, swap_slot_flags = 235, swap_slot_word = 236, swap_stock_flags = 244,
          swap_stock_word = 245, swap_commit = 253;

// GUI role.
/// Queue filter and controller tick share the existing extension service.
bool pageKey(const u32* event, bool allow) __asm__("sdk_multi_lfo_page_key");
/// Publish the optional page state after synchronizing the selected pattern.
void pageTick() __asm__("sdk_multi_lfo_page_tick");
/// Ask the page owner to draw on a validated M4 frame.
bool drawPage(u32 t, const extensions::LfoCanvas& canvas);
/// @param track Visible track, or tracks to cancel M4 feedback.
/// @param press True after M4 cycles between assigned slots in the open editor.
void captionActivity(u32 track, bool press);
/// Prepare a requested stock caption on the GUI task without holding a pattern lock.
void prepareCaption();
/// Request or paint one fixed parameter caption on the display task.
/// @param x Left edge in pixels, 0 to 479.
/// @param baseline Text baseline in pixels, 10 to 217.
/// @param text One to eight lowercase ASCII letters. Invalid or changed requests are ignored.
void drawCaption(u32 x, u32 baseline, const char* text);
// Which LFO (0-3) stock's storage holds, and which LFO copy slot `slot` holds.
u32 shown(u32 track);
u32 holder(u32 track, u32 slot);
// A slot's settings, and setting them (false, changing nothing, for
// out-of-range numbers or an unknown type).
const Settings& get(u32 track, u32 slot);
bool set(u32 track, u32 slot, const Settings& settings);
// Show LFO `lfo` (0-3) in stock's storage: stock's settings go to the slot that
// held it, and its settings load through stock's setters. An LFO shown for the
// first time (all zero) starts as a copy of the one it replaces, off. False
// for out-of-range numbers.
bool show(u32 track, u32 lfo);
// Every copy off and cleared, LFO 1 shown, and each copy to be published.
void clear() __asm__("sdk_multi_lfo_clear");
struct Pool;
// A project load's companion section (open-xy.lfo-copies), byte by byte:
// begin, then each byte, then the end: the section's version when it was read
// whole (0 when not) and whether stock loaded the project. A load that failed
// changes nothing.
void loadBegin() __asm__("sdk_multi_lfo_load_begin");
void loadByte(u32 byte) __asm__("sdk_multi_lfo_load_byte");
void loadEnd(u32 version, bool loaded, const void* project = nullptr, const Pool* pool = nullptr) __asm__("sdk_multi_lfo_load_end");
// The GUI tick: after a project load, take its copies (or clear them: one saved
// without them). Send pattern changes by track and isolated edits in pairs. Every
// four idle ticks revisit one slot (all 48 in turn). Retry slots used
// since boot, including clears, because the audio role cannot acknowledge.
void tick() __asm__("sdk_multi_lfo_tick");
// V4 stores one little-endian pattern mask per track, then occupied rows
// in track and pattern order. Stock owns the selected oscillator's settings.
// V5 adds sparse lock records. Preserve V4 when no records follow the rows.
const u32 save_version = 5;
const u32 patterns = 16;
const u32 mask_bytes = 2 * tracks;
const u32 track_bytes = 1 + copies * (3 + 4 * words);
const u32 v3_bytes = tracks * track_bytes;
const u32 bank_bytes = mask_bytes + patterns * v3_bytes;
const u32 lock_limit = 8192;
const u32 save_bytes = bank_bytes + tracks * patterns * 3 + lock_limit * 4;
/// @param data Bank just produced by save.
/// @param size Number of saved bytes.
/// @return Oldest compatible pattern format.
inline u32 bankVersion(const unsigned char* data, u32 size)
{
    u32 rows = 0;
    for (u32 i = 0; i < mask_bytes; ++i)
        for (u32 bits = data[i]; bits; bits &= bits - 1) ++rows;
    return size == mask_bytes + rows * track_bytes ? 4 : save_version;
}
/// Explicit assignments whose off settings can equal the legacy empty slot.
/// One four-bit mask per track and pattern, in the same order as the pattern bitmap.
struct Pool {
    unsigned char masks[tracks * patterns / 2]; ///< Even pattern in the low nibble.
    /// @param id Flat pattern index in [0, tracks * patterns).
    /// @return Low four bits representing explicit assignments.
    u32 get(u32 id) const { return (masks[id / 2] >> ((id & 1) * 4)) & 15; }
    /// @param id Flat pattern index in [0, tracks * patterns).
    /// @param mask Low four bits in logical slot order.
    void set(u32 id, u32 mask)
    {
        const u32 shift = (id & 1) * 4;
        masks[id / 2] = static_cast<unsigned char>((masks[id / 2] & ~(15u << shift)) |
                                                  ((mask & 15) << shift));
    }
    /// @return True if any assignments require the optional companion field.
    bool any() const
    {
        for (unsigned char bits : masks) {
            if (bits) return true;
        }
        return false;
    }
};
/// Project row plus hidden locks. Checkpoints keep only affected patterns.
struct Snapshot {
    /// Number of serialized bytes.
    u32 size;
    /// One complete, bounded bank.
    unsigned char data[save_bytes];
    Pool pool; ///< Match assignments with the checkpoint's settings.
};
/// The checkpoint service's snapshot `index` of three, or null while off.
Snapshot* checkpoint(u32 index) __asm__("sdk_multi_lfo_checkpoint");
bool capture(Snapshot& out) __asm__("sdk_multi_lfo_capture");
bool compare(const Snapshot& saved, const u32* masks) __asm__("sdk_multi_lfo_compare");
bool canRestore(const Snapshot& saved, const u32* masks) __asm__("sdk_multi_lfo_can_restore");
void recall(const Snapshot& saved, const u32* masks) __asm__("sdk_multi_lfo_recall");
/// Stock pattern data with the lock words for the visible page.
unsigned char* patternData(u32 t, u32 index);
void step(u32 track, u32 position);
void refreshTrack(u32 track);
/// Board packet type for one complete track. Loader traffic uses 0xe0.
const u32 frame_type = 0xe1;
void sendFrame(const unsigned char* data, u32 bytes);
bool receiveFrame(const unsigned char* data, u32 bytes) __asm__("sdk_multi_lfo_frame");
bool stepAllowed(u32 t, u32 index);
bool playing();
// GUI time for aging the animation display independently of controller speed.
u32 displayMillis();
u32 exportSound(u32 track, unsigned char* row);
void importSound(u32 track, const unsigned char* row, u32 assigned = 0);
void soundClipboard(u32 t, u32 index, bool paste);
/// Snapshot of the pattern in use on each track, including temporary overrides.
struct PatternView {
    /// Stock project that owns this snapshot.
    const void* project;
    /// Scene pattern indices before sound link, used for structural edits.
    unsigned char selected[tracks];
    /// Active pattern indices.
    unsigned char current[tracks];
    /// Populated pattern slots per track.
    unsigned char count[tracks];
};
bool patternView(PatternView& out);
bool patternClipboard(u32 track, u32 pattern, bool paste);
// Version 1 (multi-lfo-001): per track and slot on, type and eight words; LFO 1 shown.
const u32 v2_bytes = instruments * track_bytes;
const u32 v1_bytes = instruments * copies * (2 + 4 * words);
bool enabled() __asm__("sdk_multi_lfo_enabled");
// The GUI processor's state is changed by four of stock's tasks: its main loop, the file worker
// (loads and saves), the events task (presets) and the sequencer, which can stop the others
// anywhere. So one of them has it at a time: what a hook calls takes a turn, and nothing inside
// the state's own units does.
/// @return Whether the state is this caller's now, without waiting.
bool takeTurn();
/// Give it back, after the steps the sequencer reached meanwhile.
void endTurn();
/// Sleep for one tick of the OS (MultiLfoSend.cpp, or a test's double).
void sleepTick();
/// One caller's turn.
class Turn {
public:
    /// How long a caller may sleep until the state is free: the sequencer not at all, what a person
    /// waits for up to 200 ticks, and what would lose a project's data until it is.
    enum Wait : u32 {
        Never = 0,          ///< Not at all.
        Short = 200,        ///< Up to 200 ticks.
        Always = 0xffffffff ///< Until it is free.
    };
    /// @param wait The most ticks to sleep.
    explicit Turn(Wait wait) : held(takeTurn())
    {
        for (u32 n = 0; !held && n < wait; n += wait != Always) { // no turn waits for another, so each ends
            sleepTick();
            held = takeTurn();
        }
    }
    /// Gives the state back, if this has it.
    ~Turn()
    {
        if (held) {
            endTurn();
        }
    }
    /// A turn is one caller's.
    Turn(const Turn&) = delete;
    /// A turn is one caller's.
    Turn& operator=(const Turn&) = delete;
    /// @return Whether the state is the caller's.
    explicit operator bool() const { return held; }

private:
    bool held; ///< Whether this caller has the state.
};
/// Stock copied a pattern whose LFOs could not be: a paste of it clears them, rather than bringing an
/// earlier copy's.
extern volatile bool missedPattern;
/// The same for a sound.
extern volatile bool missedSound;
// Four LFOs is on in a build with the capability built in, or from when an extension's file turns
// it on until it is given back. Its memory is the GUI processor's alone.
/// Finish audio memory selection once at boot after all file registrations and rollbacks.
void filesReady() __asm__("sdk_multi_lfo_files_ready");
bool turnOn(const void* owner, void* memory) __asm__("sdk_multi_lfo_turn_on");
void turnOff(const void* owner) __asm__("sdk_multi_lfo_turn_off");
/// A block of stock's heap that a loader base keeps, or null (loadable/LoadHeap.hpp).
void* keepBlock(u32 bytes) __asm__("sdk_multi_lfo_keep_block");
void giveBlock(void* block) __asm__("sdk_multi_lfo_give_block");
/// The version of the section `save` wrote.
u32 sectionVersion(const unsigned char* data, u32 size) __asm__("sdk_multi_lfo_section_version");
/// Around a companion's write: the bytes `save` gives stay until it ends.
unsigned char* saveBuffer(const void* project) __asm__("sdk_multi_lfo_save_buffer");
void saveDone() __asm__("sdk_multi_lfo_save_done");
bool any() __asm__("sdk_multi_lfo_any");
u32 save(unsigned char* out, Pool* pool = nullptr) __asm__("sdk_multi_lfo_save");
// The stock boundary: one B3 virtual parameter to the audio role, and stock's
// own LFO storage on the track's current pattern: read it, and load it through
// stock's setters (MultiLfoSend.cpp, or a test's doubles).
void send(u32 id, i32 value);
void readStock(u32 track, Settings& out);
void readAudioFront(u32 track, Settings& out);
void loadStock(u32 track, const Settings& settings);

// Audio role: a B3 message; true when it was one of ours. A complete
// transaction becomes a pending change of its track.
bool receive(u32 id, i32 value);
/// Complete update ready for the start of a track block.
struct Change {
    /// True when the two oscillators must also exchange phase.
    bool swap;
    /// Stock controls at receipt, valid through application of this entry.
    /// Points into the next entry of the same row, or null for a copy or swap.
    const Settings* boundary;
    /// Background copy index on the receiving track.
    u32 slot;
    /// Settings the background copy will use.
    Settings next; // the slot's next settings
    /// Incoming visible settings for a page swap.
    Settings stock; // a swap: stock's next settings
};
// The render takes its track's oldest pending change, which sets the slot's
// copy; false when there is none.
bool take(u32 track, Change& out);
// The render, at the start of a track's block: its pending changes, in order.
// A swap exchanges stock's LFO state with the slot's (exchangeStates,
// MultiLfoAudio.cpp) and sets stock's audio-side LFO (stock_lfo below).
void apply(u32 track, u32* auxPhase = nullptr);
void exchangeStates(u32 track, u32 slot);
const Settings& audio(u32 track, u32 slot);
// Contiguous copies for an instrument with an eligible render mask.
const Settings* audioRow(u32 track);
// A shared-M4 controller on CV consumes GUI values. Reuse its single held
// telemetry word (25). The top nibble names the affected engine controls.
// Divide the remaining 28 bits among just those destinations, in slot order.
inline u32 heldWidth(u32 mask)
{
    const u32 count = (mask & 1) + ((mask >> 1) & 1) + ((mask >> 2) & 1) + ((mask >> 3) & 1);
    return count <= 1 ? 28 : count == 2 ? 14 : count == 3 ? 9 : 7;
}
inline u32 heldPack(const i32* before, const i32* after)
{
    u32 mask = 0;
    for (u32 i = 0; i < 4; ++i) {
        if (before[i] != after[i]) {
            mask |= 1u << i;
        }
    }
    const u32 width = heldWidth(mask);
    u32 result = mask << 28;
    u32 shift = 0;
    for (u32 i = 0; i < 4; ++i) {
        if (!(mask & (1u << i))) {
            continue;
        }
        // Stock engine words are nonnegative. Truncate magnitudes toward zero.
        const i32 delta = after[i] - before[i];
        const u32 magnitude = static_cast<u32>(delta < 0 ? -delta : delta) >> (32 - width);
        result |= ((delta < 0 ? 0u - magnitude : magnitude) & ((1u << width) - 1)) << shift;
        shift += width;
    }
    return result;
}
inline i32 heldAmount(u32 packed, u32 index)
{
    const u32 mask = packed >> 28;
    if (index >= 4 || !(mask & (1u << index))) {
        return 0;
    }
    const u32 width = heldWidth(mask);
    u32 shift = 0;
    for (u32 i = 0; i < index; ++i) {
        if (mask & (1u << i)) {
            shift += width;
        }
    }
    return static_cast<i32>((packed >> shift) << (32 - width));
}

// The audio service reads three independent packed readings. The GUI combines
// them with stock's selected oscillator only in the displayed-value getter.
bool readAnimation(u32 track, u32* out) __asm__("sdk_multi_lfo_animation_read");
void receiveAnimation(u32 track, const u32* values) __asm__("sdk_multi_lfo_animation_receive");
i32 animationAmount(u32 track, u32 index, i32 stock) __asm__("sdk_multi_lfo_animation_amount");

// Audio role only. The assembly gates read one row per stock track.
// Only the receiver advances
// produced. Only the renderer changes active and consumed at block start.
/// Per-track audio state shared by the message receiver and assembly gates.
struct alignas(16) AudioGate {
    /// Mask of copies enabled for the current audio block.
    u32 active;
    /// Number of complete updates published by the receiver.
    volatile u32 produced;
    /// Number of updates adopted by the renderer.
    volatile u32 consumed;
    /// Mask of eligible copies for each pass, four bits per pass.
    u32 routes; // one bit per copy in each pass's nibble
};
static_assert(sizeof(AudioGate) == 16 && __builtin_offsetof(AudioGate, produced) == 4 &&
                  __builtin_offsetof(AudioGate, consumed) == 8 &&
                  __builtin_offsetof(AudioGate, routes) == 12,
              "multi_lfo_hooks.s gate layout");
/// Storage owned by the receiver and renderer, indexed by stock track.
extern AudioGate gates[tracks] __asm__("sdk_multi_lfo_gates");

/// @param track Valid stock track index, checked by the caller.
/// @return Whether this block must adopt a queued edit before rendering.
inline bool pendingEdit(u32 track)
{
    return gates[track].produced != gates[track].consumed;
}

/// @param track Track number.
/// @return Whether any background oscillator is active.
inline bool hasCopies(u32 track)
{
    return track < tracks && gates[track].active != 0;
}
/// @param track Track number.
/// @return Packed per-pass masks for the renderer.
inline u32& routes(u32 track)
{
    return gates[track].routes;
}
} // namespace multi_lfo
} // namespace platform
} // namespace opxy
