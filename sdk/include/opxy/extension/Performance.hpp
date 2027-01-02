/// @file
/// Experimental SDK 2.1 resident services. All references expire when the callback returns.
#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/ui/ExtendedFrame.hpp>

namespace opxy::performance {
/// One post-player gate, with an explicit destination. Keep the four expression bytes intact.
enum class Kind : u8 {
    /// Open a gate at its destination.
    Attack,
    /// Close a previously opened gate.
    Release,
    /// Clear a destination and retain stock handling.
    Clear,
};
/// Unknown includes a player that did not propagate a live source.
enum class Source : u8 {
    /// Origin could not be established.
    Unknown,
    /// Direct keyboard press or release.
    Keyboard,
    /// Incoming MIDI event.
    Midi,
    /// Held input from the microphone provider.
    Input,
    /// Accepted output of the router.
    Generated,
    /// Editor audition, excluded from observation.
    Preview,
};
/// Fixed release intervals in seconds. Zero leaves the voice unmodified.
enum class Ramp : u8 {
    /// Leave the voice at its current gain.
    None,
    /// One second.
    One,
    /// Two seconds.
    Two,
    /// Three seconds.
    Three,
    /// Five seconds.
    Five,
    /// One quarter of a second.
    Quarter,
    /// Half a second.
    Half,
};
/// A release group is local to the source instrument. Zero disables gain ownership.
struct Group {
    /// Nonzero owner token shared by related notes.
    u32 identity;
    /// Zero-based source track, independent of the destination.
    u8 source;
    /// Gain interval used when the group is released.
    Ramp ramp;
    u16 age; ///< Elapsed voice clock ticks since the beginning of a release.
};
/// Normalized gate. Keys and velocity are seven-bit values. Track indices start at zero.
struct Gate {
    /// Transition requested at the destination.
    Kind kind;
    /// Best known provenance of this gate.
    Source source;
    /// Zero-based destination instrument.
    u8 track;
    /// Seven-bit note number.
    u8 key;
    /// Attack velocity in the range 1 to 127.
    u8 velocity;
    /// Stock manual-note field carried through a transform.
    u8 manual;
    /// Opaque final byte of a stock attack.
    u8 fifth;
    /// Release byte forwarded with a note-off.
    u8 release;
    /// Four little-endian expression bytes, with velocity in the low byte.
    u32 expression;
    /// Optional voice ownership and release information.
    Group group;
};
/// One serialized scheduler event. Slots reflect linked pattern overrides.
struct Frame {
    /// Project incarnation used to invalidate stale gates.
    u32 generation{};
    /// Playback position at 96 ticks per quarter note.
    u32 position96{};
    /// Tempo in tenths of a beat per minute.
    u32 bpm10{};
    /// Scheduler delta in stock recorder ticks.
    u32 delta1920{};
    /// Low word of the microsecond clock. Compare by unsigned subtraction.
    u32 micros{};
    /// Current pattern slot of each instrument after resolving links.
    u8 slots[8]{};
    /// One mute bit per instrument, starting with track one in bit zero.
    u8 muted{};
    /// Zero-based track or a value outside the instrument range.
    u8 selected{};
    /// Whether the transport is running.
    bool playing{};
    /// Release resources and stop generating notes.
    bool stop{};
    /// True on the GUI update pass.
    bool update{};
    u32 voiceTicks{}; ///< Release clock shared with the audio processor.
    u8 printed{};     ///< Pattern copies protected from automatic routing.
    u8 moveTrack{};   ///< One-based track for a synchronous input pitch handoff, zero otherwise.
    /// Original pitch during a synchronous handoff.
    u8 before{}, after{}; ///< Replacement pitch during the same handoff.
};
/// Only a router gets an output. A successful send reserves its paired release.
struct Output {
    /// Submit one owned attack or release while routing.
    bool (*send)(const Gate&);
    /// Start the release of a group on one destination.
    bool (*fade)(u8 destination, Group);
};
/// A null gate is a clock or stop event. True replaces an input, except a clear.
using Route = bool (*)(const Frame&, const Gate*, const Output&);
/// One accepted output, before audio acknowledgement. Null gates carry clock or stop.
using Observe = void (*)(const Frame&, const Gate*);
/// Bounded cross-processor packet. Unused words are never sent.
struct Message {
    /// Nonzero session marker for a provider.
    u32 generation;
    /// Monotonic packet number within the session.
    u32 sequence;
    /// Number of initialized payload words.
    u32 count;
    /// Maximum number of payload words per packet.
    static constexpr u32 kCapacity = 45;
    /// Provider-defined values copied between processors.
    u32 words[kCapacity];
};
/// Borrowed during input updates on the GUI. No file names or project pointers cross the boundary.
struct Keys {
    /// Send a held key through the current input path. Zero velocity releases the owned key.
    bool (*hold)(u32 track, u32 key, u32 velocity){};
    /// Check whether an attack can be accepted without reserving it.
    bool (*available)(u32 track, u32 key){};
    /// Lowest physical pitch or -1.
    int (*lowest)(u32 track){};
    /// Read or write one of two fixed settings slots.
    bool (*preferences)(u32 slot, void* bytes, u32 count, bool write){};
    /// Active instrument screen.
    bool instrument{};
    /// Storage may be used.
    bool idle{};
    /// Preflight the new pitch, then release the held key and attack its replacement.
    bool (*move)(u32 track, u32 from, u32 to, u32 velocity){};
};
/// Exactly one 64-frame interleaved stereo Q31 block borrowed by the audio callback.
/// Null samples indicate loss of input. The original bus is never modified.
struct Microphone {
    /// Borrow one block and the two words of the sample clock.
    void (*block)(const i32* samples, u32 low, u32 high, u32 millis);
    /// Accept a configuration packet on the audio processor.
    void (*command)(const Message&, u32 millis);
    /// Read an audio report on the GUI processor.
    void (*report)(const Message&, u32 millis);
    /// Prepare an audio report, returning true when ready.
    bool (*publish)(Message&, u32 millis);
    /// Prepare a configuration packet, returning true when ready.
    bool (*configure)(Message&, u32 millis);
    /// Service held input on the GUI processor. Zero velocity releases a key.
    void (*update)(const Frame&, const Keys&);
    bool (*piano)(u32 track, u32 key, u32 velocity); ///< Learn from unmodified physical keys.
    void (*reset)(bool stopped); ///< Drop gates on stop or detach on project change.
    bool (*armed)();             ///< Skip all idle sample clock reads when disarmed.
};
/// Supply the microphone listener table with static lifetime.
using MicrophoneProvider = const Microphone& (*)();
/// Captured pitch and duration in 96 PPQN. At least one selected lane must contain notes.
struct Recorded {
    /// Note onset relative to the beginning of the take.
    u32 start;
    /// Positive duration in the same units as start.
    u32 length;
    /// Seven-bit note number before track transposition.
    u8 key;
    /// Nonzero seven-bit attack velocity.
    u8 velocity;
};
/// Each selected track receives one checked, ordered pass of up to 120 notes.
struct Lane {
    /// Chronological notes borrowed for this commit.
    const Recorded* notes;
    /// Number of valid notes in the array.
    u32 count;
};
/// GUI-thread actions scoped to one callback. A null result means commit succeeded.
struct Copies {
    /// Capture source identities and return the eligible track mask.
    u32 (*pin)(){};
    /// Preflight the selected lanes and publish fresh copies, returning an error or null.
    const char* (*commit)(const Lane (&)[8], u32 span96, u32 mask){};
    /// Restore the previous selection if the copies are still intact.
    bool (*undo)(){};
    /// Submit an isolated audition gate without recording it.
    bool (*preview)(const Gate&){};
    /// Return the slot appended by the last successful commit on this track, or 16.
    u32 (*appended)(u32 track){};
    /// Access one of two fixed six-byte preferences slots while stopped.
    bool (*preferences)(u32 slot, void* bytes, bool write){};
    bool idle{}; ///< Preference access is permitted.
};
/// Only the owner of the pattern transaction can stage or publish copies.
using Editor = void (*)(const Frame&, const Copies&);
/// One fixed-size project section per extension id. The reader receives null for a new project.
struct Project {
    /// Encode a bounded record and report its byte length, returning false on failure.
    bool (*save)(u8* bytes, u32 capacity, u32& used){};
    /// Apply a validated record or reset when given a null buffer.
    void (*restore)(const u8* bytes, u32 used){};
    /// Return protected destinations for the eight effective pattern indices.
    u8 (*protectedTracks)(const u8 (&slots)[8]){};
};
/// Supply callbacks with static lifetime. No file handles cross this boundary.
using ProjectProvider = const Project& (*)();
/// Shapes, text slots and palette entries in the shared performance panel.
inline constexpr u32 kPanelShapes = 89;
/// Number of retained label slots.
inline constexpr u32 kPanelLabels = 48;
/// Number of independently selectable inks.
inline constexpr u32 kPanelInks = 8;
/// A fixed retained page for foreground extensions.
using Page = draw::ExtendedFrame<0, 1, kPanelShapes, kPanelLabels, kPanelInks, false>;
/// GUI-only raster surface. Spans are clipped to 480 by 220 pixels.
struct Surface {
    /// Draw a grayscale horizontal span in screen coordinates.
    void (*span)(i32 x, i32 y, u32 width, u8 shade){};
    /// Instrument page numbered from one to four.
    u32 page{};
    /// Copy a validated frame for the compositor during Draw. Return false on rejection.
    bool (*present)(const Page&){};
    /// Optional opaque foreground tile below text. One per frame, at most 9216 pixels.
    /// Packed greys, low nibble first, top to bottom then right to left.
    /// Use the accent palette for an active indicator, greyscale otherwise.
    /// The service copies the bytes before returning. No display pointers escape.
    bool (*tile)(u32 x, u32 y, u32 w, u32 h, const u8* pixels, u32 bytes, bool accented){};
};
/// The focused subscriber sees detents from every instrument page and paired releases.
enum class Action : u8 {
    /// Physical key press or paired release.
    Key,
    /// Encoder movement offered to the foreground owner.
    Turn,
    /// GUI update for the focused panel.
    Frame,
    /// End the interaction and drop borrowed state.
    Cancel,
    /// Draw into the surface for this frame only.
    Draw,
    TempoBegin,    ///< Freeze the last complete take before waiting for a long press.
    TempoHold,     ///< The owner may take focus after one second.
    TempoCancel,   ///< Release any pending frozen take.
    TransportStop, ///< Only a panel explicitly retaining focus may stay visible.
    TrackTap,      ///< Short active-track tap completed after stock menu dismissal.
};
/// Stock key or encoder input with the physical page slot, plus monotonic time.
struct Input {
    /// Type of callback.
    Action action{};
    /// Zero-based selected track.
    u32 track{};
    /// Key code or stock parameter index, depending on the action.
    u32 index{};
    /// First signed encoder delta word.
    i32 first{};
    /// Second signed encoder delta word.
    i32 second{};
    /// Low word of the event time in microseconds.
    u32 micros{};
    /// True on key down.
    bool pressed{};
    /// Current state of the Shift modifier.
    bool shift{};
    const Surface* surface = nullptr; ///< Present only during Draw.
    bool instrumentHud{};             ///< The active instrument controller is visible.
    u32 page{};                       ///< Instrument page M1 to M4, zero if unavailable.
};
/// Pass returns the event to stock. Focus keeps the panel until Done, Stop or cancellation.
enum class Claim : u8 {
    /// Leave this event available to the next handler.
    Pass,
    /// Take this event and pair its release.
    Consume,
    /// Claim the foreground panel.
    Focus,
    /// Own M1–M4 and encoder clicks and turns while this panel is visible.
    /// Input received during drawing waits for the next controller update.
    FocusControls,
    /// Release foreground ownership.
    Done,
    Dismiss, ///< End focus and pass the event on.
};
/// Only the foreground owner receives turns. All subscribers can claim an eligible press.
using Panel = Claim (*)(const Input&);
} // namespace opxy::performance
