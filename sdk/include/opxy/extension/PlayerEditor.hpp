/// @file
/// @brief Experimental Player key actions for a single built-in extension.
#pragma once

#include <opxy/player.hpp>

namespace opxy::extensions::player_editor {
/// Service status. All refusals leave the selected pattern unchanged.
enum class Status : u8 {
    Ok,            ///< Completed without error.
    Cancelled,     ///< Transport state changed.
    Recording,     ///< Recorder owns the pattern.
    KeysHeld,      ///< A live input owns this track.
    Unsupported,   ///< No compatible registration or instance.
    Interrupted,   ///< Selection, source data or operation phase changed.
    InvalidPlayer, ///< Control, clock or plan outside the supported domain.
    StoreFailed,   ///< Could not publish player settings.
    InvalidList,   ///< Staged notes and requested notes differ.
};

/// Immutable binding for one physical M key. The compositor reads the same binding as the
/// controller.
struct Slot {
    const char* label; ///< Static, null-terminated caption. Null or empty hides this slot.
    u8 tag;            ///< Opaque extension value. Ignored by the SDK.
    bool enabled;      ///< False dims the caption. Input handling belongs to the owner.
};

/// Four bindings, left to right. All captions and layouts must live for the entire image lifetime.
struct Strip {
    Slot slots[4]; ///< Physical M1 through M4.
};

/// @brief Identify a pattern even when the OS reuses its project buffer.
struct Target {
    u32 generation; ///< Project generation at the original press.
    u32 project;    ///< Opaque project identity, used only for comparison.
    u32 pattern;    ///< Opaque pattern identity. Zero means unavailable.
    u32 track;      ///< Zero-based instrument or aux track.

    /// @brief Compare snapshots including all fields owned by the transaction.
    /// @param other Snapshot being compared.
    /// @return True when all relevant data agree.
    bool operator==(const Target& other) const
    {
        return generation == other.generation && project == other.project &&
               pattern == other.pattern && track == other.track;
    }
};

constexpr u32 kCapacity = 120; ///< Maximum number of stored notes.
constexpr u32 kArpeggio = 2;   ///< Stock arpeggiator ID.
constexpr u32 kHold = 3;       ///< Stock Hold ID.
constexpr u32 kMaestro = 4;    ///< Stock Maestro ID.

constexpr u32 kFirstLinked = 6; ///< First linked player number.
constexpr u32 kLastLinked = 31; ///< Last linked player number.

/// Fixed control snapshot for a stock or registered player.
struct PlayerSettings {
    u32 type;     ///< Stock type ID or registered player number.
    u32 enabled;  ///< Stored on/off flag.
    u32 words[8]; ///< Eight control words in player order.
    u32 chord[8]; ///< Packed Maestro intervals and velocities.
    u32 count;    ///< Number of valid entries in the associated fixed array.
    i32 shift[8]; ///< Normalized controls from the separate Shift row.

    bool missingShift; ///< True when an expected row could not be sampled.

    /// @brief Identify a non-stock registration.
    /// @return True for types 6 through 31.
    bool custom() const
    {
        return type >= kFirstLinked && type <= kLastLinked;
    }
    /// @brief Check the type, flags, control ranges and chord capacity.
    /// @return True when the stored settings are structurally valid.
    bool supported() const
    {
        for (u32 word : words) {
            if (word > 0x7fffffffu) {
                return false;
            }
        }
        return ((type >= kArpeggio && type <= kMaestro) || custom()) && enabled <= 1 &&
               (type != kMaestro || count <= 8);
    }

    /// @brief Compare snapshots including all fields owned by the transaction.
    /// @param p Pattern or control snapshot for this operation.
    /// @return True when all relevant data agree.
    bool operator==(const PlayerSettings& p) const
    {
        if (type != p.type || enabled != p.enabled || count != p.count ||
            missingShift != p.missingShift) {
            return false;
        }
        for (u32 i = 0; i < 8; ++i) {
            if (words[i] != p.words[i] || chord[i] != p.chord[i] || shift[i] != p.shift[i]) {
                return false;
            }
        }
        return true;
    }
};

/// One note in the sequencer's time domain.
struct Event {
    i32 position; ///< Signed onset in track ticks, including pickup.
    u32 length;   ///< Duration in track ticks.
    u8 pitch;     ///< MIDI key number.
    u8 velocity;  ///< MIDI note-on intensity.
    u8 flags;     ///< Stock tie and articulation bits.
    u8 reserved;  ///< Unused byte cleared on insertion.
};

/// Stable, bounded sequence of at most 120 notes.
struct Phrase {
    u32 count;              ///< Number of occupied note slots.
    Event notes[kCapacity]; ///< Events in stable onset order.

    /// @brief Compare snapshots including all fields owned by the transaction.
    /// @param p Pattern or control snapshot for this operation.
    /// @return True when all relevant data agree.
    bool operator==(const Phrase& p) const
    {
        if (count > kCapacity || p.count != count) {
            return false;
        }
        for (u32 i = 0; i < count; ++i) {
            const auto& a = notes[i];
            const auto& b = p.notes[i];
            if (a.position != b.position || a.length != b.length || a.pitch != b.pitch ||
                a.velocity != b.velocity || a.flags != b.flags) {
                return false;
            }
        }
        return true;
    }
};

/// @brief The instrument control lives with the pattern, outside the player clipboard.
/// Snapshot its base value, never a randomized live value or a step lock.
struct ArpGlide {
    u32 engine;     ///< Index of the selected instrument engine.
    u32 value;      ///< Saved base glide word.
    bool available; ///< True if the selected sound exposes this parameter.

    /// @brief Compare snapshots including all fields owned by the transaction.
    /// @param other Snapshot being compared.
    /// @return True when all relevant data agree.
    bool operator==(const ArpGlide& other) const
    {
        return available == other.available && engine == other.engine && value == other.value;
    }
};

/// The subset of a selected pattern owned by a transaction.
struct Pattern {
    PlayerSettings player; ///< Snapshot of the current player controls.
    u32 loop;              ///< Duration of one pattern in track ticks.
    u32 scale;             ///< Sequencer clock scale index.
    u32 quantize;          ///< BAR quantization amount from 0 through 255.
    u32 length;            ///< BAR length in track ticks.
    Phrase phrase;         ///< Stored notes before any component or external modulation.
    ArpGlide glide;        ///< Instrument parameter snapshot separate from player settings.

    /// @brief Compare snapshots including all fields owned by the transaction.
    /// @param other Snapshot being compared.
    /// @return True when all relevant data agree.
    bool operator==(const Pattern& other) const
    {
        return loop == other.loop && scale == other.scale && quantize == other.quantize &&
               length == other.length && player == other.player && glide == other.glide &&
               phrase == other.phrase;
    }
};

/// Stock player interval in transport ticks and its conversion to pattern ticks.
struct Clock {
    u32 interval;   ///< Transport ticks per player clock.
    u32 multiplier; ///< Numerator of the track scale.
    u32 divisor;    ///< Denominator of the track scale.
    u32 tempo;      ///< Tenths of BPM.
};
/// Called synchronously on the controller. Null plan releases the root.
/// The context must survive until the owner finishes or abandons the private player.
/// Never retain the plan or call a player service recursively from the receiver.
using Receive = void (*)(void* context, u32 key, const player::Plan* plan, bool update, bool add);

/// Limit a write to one category. Restoring notes bypasses a new stock undo snapshot.
enum class Change : u8 {
    Settings, ///< Change player settings and leave notes alone.
    Notes,    ///< Replace notes and take a stock undo snapshot.
    Restore,  ///< Replace notes without opening another stock undo.
};
/// Controller callback stage. Only Key while stopped and Tick while running may commit.
enum class Phase : u8 {
    Key,    ///< Handle one queued key edge.
    Update, ///< Publish the next set of captions.
    Tick,   ///< The sequencer has finished processing all tracks.
    Stop,   ///< Drop pending controller work.
};
/// Pass an edge to stock, take it, replay a deferred Player press, or finish opening its page.
enum class Route : u8 {
    Pass,   ///< Leave this event with stock.
    Take,   ///< Consume a Player or module edge.
    Replay, ///< Deliver the deferred Player press before this edge.
    Open,   ///< Finish a missed short entry on release.
};

/// @brief Services borrowed by the owner for one key or update callback. Controller only.
/// No live OS memory crosses this boundary. Identity tokens may be compared or returned
/// to this table, never dereferenced. Callbacks must be bounded and allocation-free.
struct Access {
    /// Wrapping microsecond clock.
    u32 (*now)();
    /// Pass a page flag to sample a possible opening press. Null requires the Player editor.
    Target (*selection)(bool* inEditor);
    /// Read only the on/off switch of the selected player.
    bool (*enabled)(const Target&);
    /// Copy the selected pattern without locks, components or performance processing.
    bool (*read)(const Target&, Pattern&);
    /// Check recording, live input and transport. Returns Ok when editing is possible.
    Status (*state)(const Target&, bool& running);
    /// Test a registration and its storage requirements for a destination track.
    bool (*supports)(u32 track, u32 type);
    /// Assemble one unit in private storage. Start with first=true. Wait for ready before commit.
    bool (*stage)(const Target&, const Phrase&, bool first, bool& ready);
    /// Compare the expected snapshot, recheck input and publish one validated change.
    /// Settings ignores staged notes. Notes and Restore require an exact staged list.
    Status (*commit)(const Target&, const Pattern& expected, const Pattern& desired, Change change,
                     bool running);
    /// Apply the OS quantizer to a signed onset in ticks at the supplied strength and scale.
    i32 (*quantize)(i32 position, u32 amount, u32 scale);
    /// Start an isolated player for this selection. Linked players require a plan receiver.
    /// All subsequent player calls operate on this private state until the next start.
    Status (*begin)(const Target&, u32 type, void* context, Receive receive, Clock&);
    /// Offer one MIDI note to the private Arpeggio or linked player. Returns whether consumed.
    bool (*press)(u32 pitch, u32 velocity);
    /// Retire a root from the private player.
    void (*release)(u32 pitch);
    /// Advance a linked player one clock. False indicates an unsupported live dispatch.
    bool (*step)(bool busy);
    /// Reset the private Arpeggio order after a rest.
    void (*idle)();
    /// Advance the private Arpeggio and return its next note.
    Status (*next)(u8& pitch, u8& velocity);
    /// Plan one Maestro root and return the number of available tones.
    u32 (*plan)(u32 pitch, u32 velocity);
    /// Read one Maestro tone. Returns delay in clocks, or an invalid delay for a missing tone.
    u32 (*tone)(u32 index, u8& pitch, u8& velocity);
    /// Resolve a Maestro pitch byte in the selected track's playback domain.
    u32 (*playbackPitch)(u32 pitch);
    /// Show a static, null-terminated stock notification of 1 to 31 bytes.
    void (*notify)(const char* message);
};

/// One built-in owner exports this constant as playerEditor in its namespace.
/// The SDK calls both functions on the controller. Do not retain Access or re-enter.
struct Controls {
    /// Observe queued key edges before dispatch. Only Player and M1-M4 can be taken.
    /// available permits a new gesture. clean means an unmodified Player press.
    Route (*key)(const Access&, u32 key, bool pressed, bool available, bool clean);
    /// Run after the controller, after a sequencer tick, or at Stop. Only the Update return
    /// is displayed. It must refer to an immutable static strip or be null to hide it.
    const Strip* (*update)(const Access&, Phase);
};
} // namespace opxy::extensions::player_editor
