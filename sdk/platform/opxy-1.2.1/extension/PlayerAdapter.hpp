/// @file
/// @brief Checked GUI operations on one OP-XY 1.2.1 pattern.
#pragma once
#include "../../common/extension/PlayerTransaction.hpp"
#include "ExtensionRuntime.hpp"
#include "NoteContainer.hpp"
#include "PlayerEditing.hpp"

namespace opxy::platform {
namespace player_edit {
using extensions::player_editor::Result;
/// Synchronous plan observer. A null plan releases the root without a note dispatch.
using Receive = void (*)(void*, u32, const player::Plan*, bool, bool);
bool known(u32 type);
bool supportsTrack(u32 track, u32 type);
Result bind(u32 track, u32 type, void* context, Receive callback);
bool readShift(u32 track, u32 type, i32* dest);
bool writeShift(u32 track, u32 type, const i32* src);
bool customPress(u32 pitch, u32 velocity);
void customRelease(u32 pitch);
bool customStep(bool busy);
u32 timeUs();
u32 current(u32& project, u32& generation, u32& track, bool* inEditor);
bool strip(bool visible, u32 elapsed, const extensions::player_editor::Strip& view);
bool playing();
Result recording();
bool noteHeld(u32 track);
u32 bounds(u32 track, u32& scale);
i32 quantize(i32 position, u32 amount, u32 scale);
void insert(notes::Container& list, const notes::Note& note);
void undo(u32 track);
bool readGlide(u32 track, u32 pattern, u32& engine, u32& value);
void setGlide(u32 track, u32 value);
void publish(u32 track, bool rebuild, bool refresh);
u32 begin(u32 track, bool arp, u32 scale, u32& numerator, u32& denominator);
u32 tempo();
void idle();
bool press(u32 pitch, u32 velocity);
void release(u32 pitch);
Result next(u8& pitch, u8& velocity);
u32 playbackPitch(u32 track, u32 pitch);
u32 plan(u32 pitch, u32 velocity);
u32 tone(u32 index, u8& pitch, u8& velocity);
} // namespace player_edit
} // namespace opxy::platform

namespace opxy::platform::sequence {
namespace service = opxy::platform::player_edit;
namespace notes = opxy::platform::notes;

/// @brief Only these OS fields are owned by the command. Never copy a pattern wholesale.
struct Layout {
    u8 prefix[4];           ///< Unowned pattern header.
    u32 length;             ///< Duration in track ticks.
    u8 scale;               ///< Sequencer clock scale index.
    u8 quantize;            ///< BAR quantization amount from 0 through 255.
    u8 other[38];           ///< Unowned sequencer fields.
    u8 enabled;             ///< Stored on/off flag.
    u8 padding[3];          ///< Alignment before the player type.
    u32 type;               ///< Stock type ID or registered player number.
    u32 words[8];           ///< Eight control words in player order.
    u32 chord[8];           ///< Packed Maestro intervals and velocities.
    u32 chordCount;         ///< Stored Maestro interval count.
    u8 rest[0x457c - 0x7c]; ///< Unowned bytes before the stock note container.
    notes::Container list;  ///< Stock note list, including link indexes.
};
static_assert(__builtin_offsetof(Layout, length) == 4 && __builtin_offsetof(Layout, quantize) == 9);
static_assert(__builtin_offsetof(Layout, enabled) == 0x30 &&
              __builtin_offsetof(Layout, type) == 0x34);
static_assert(__builtin_offsetof(Layout, words) == 0x38 &&
              __builtin_offsetof(Layout, chord) == 0x58);
static_assert(__builtin_offsetof(Layout, chordCount) == 0x78);
static_assert(__builtin_offsetof(Layout, list) == 0x457c && notes::capacity == kCapacity);

/// @brief Only gesture tracking may sample a target before the Player editor opens.
/// @param inEditor Whether the player screen is selected.
/// @return Current selection, with a zero pattern when unavailable.
inline Target current(bool* inEditor = nullptr)
{
    Target t{};
    t.pattern = service::current(t.project, t.generation, t.track, inEditor);
    return t;
}

/// @brief Stock-validated GUI operations. All large work buffers reside in BSS.
struct Adapter {
    /// @brief Read the sole claimant from the generated collection.
    /// @return Null when a kit omitted the owner.
    static const api::Controls* bindings()
    {
        return controls();
    }

    /// @brief Read target identity before any key or edit.
    /// @param page Receives the Player screen flag for an opening press.
    /// @return Selection or an invalid target.
    static Target selection(bool* page)
    {
        return current(page);
    }

    /// @brief Show a validated controller notification.
    /// @param text Static string of at most 31 bytes.
    static void notify(const char* text)
    {
        extension_notify(text);
    }

    /// @brief Paint the four captions after normal screen traversal.
    /// @param visible Animate the strip in or out.
    /// @param elapsed Frame duration in 1/1024 seconds.
    /// @param view Immutable extension layout.
    /// @return True until the strip has finished sliding away.
    static bool draw(bool visible, u32 elapsed, const api::Strip& view)
    {
        return service::strip(visible, elapsed, view);
    }

    notes::Container staged; ///< Private replacement list validated before publication.
    Pattern check;           ///< Latest source used for the final conflict check.
    u32 track;               ///< Zero-based instrument or aux track.
    u32 interval;            ///< Stock pulse interval in transport ticks.
    u32 multiplier;          ///< Track clock scale numerator.
    u32 divisor;             ///< Track clock scale denominator.

    /// @brief The controller has just matched this target. Only read its player switch.
    /// @param t Previously sampled target, valid only after rechecking selection.
    /// @return True for an active player.
    static bool playerEnabled(const Target& t)
    {
        return t.pattern && reinterpret_cast<const volatile Layout*>(t.pattern)->enabled != 0;
    }

    /// @brief Read the exact linked-list order, including equal-time notes.
    /// @param layout Stock layout with borrowed lifetime.
    /// @param p Pattern or control snapshot for this operation.
    /// @return True when the note chain was valid and copied.
    static bool readLayout(const Layout& layout, Pattern& p)
    {
        if (!notes::clearable(layout.list)) {
            return false;
        }
        p.length = layout.length;
        p.quantize = layout.quantize;
        p.player.enabled = layout.enabled;
        p.player.missingShift = false;
        p.player.type = layout.type;
        p.player.count = layout.type == kMaestro ? layout.chordCount : 0;
        for (u32 i = 0; i < 8; ++i) {
            p.player.shift[i] = 0;
            p.player.words[i] = layout.words[i];
            p.player.chord[i] = layout.type == kMaestro ? layout.chord[i] : 0;
        }
        p.phrase.count = 0;
        for (i32 i = layout.list.head; i != -1; i = layout.list.slots[i].next) {
            const auto& n = layout.list.slots[i].note;
            p.phrase.notes[p.phrase.count++] = {n.position, n.length, n.pitch,
                                                n.velocity, n.flags,  0};
        }
        return true;
    }

    /// @brief Read the disabled player's control as well, for same-hold Undo.
    /// @param t Previously sampled target, valid only after rechecking selection.
    /// @param p Pattern or control snapshot for this operation.
    static void captureGlide(const Target& t, Pattern& p)
    {
        p.glide = {};
        if (p.player.type == kArpeggio && p.player.words[6]) {
            p.glide.available =
                service::readGlide(t.track, t.pattern, p.glide.engine, p.glide.value);
        }
    }

    /// @brief Capture the selected target after a fresh context check.
    /// @param t Previously sampled target, valid only after rechecking selection.
    /// @param p Pattern or control snapshot for this operation.
    /// @return True if the selected pattern could be captured.
    bool read(const Target& t, Pattern& p)
    {
        if (!t.pattern || !(current() == t)) {
            return false;
        }
        track = t.track;
        p.loop = service::bounds(track, p.scale);
        if (!p.loop || !readLayout(*reinterpret_cast<const Layout*>(t.pattern), p)) {
            return false;
        }
        captureGlide(t, p);
        p.player.missingShift =
            p.player.custom() && !service::readShift(track, p.player.type, p.player.shift);
        return true;
    }

    /// @brief Read the wrapping controller clock.
    /// @return Low 32 bits of elapsed microseconds.
    static u32 now()
    {
        return service::timeUs();
    }

    /// @brief Revalidate the current editing target.
    /// @param t Previously sampled target, valid only after rechecking selection.
    /// @return True for the current project, generation, pattern and track.
    static bool selected(const Target& t)
    {
        return t.pattern && current() == t;
    }

    /// @brief Check transport, live note and recording gates.
    /// @param t Previously sampled target, valid only after rechecking selection.
    /// @return Transport state and any blocking condition.
    static EditState state(const Target& t)
    {
        const bool running = service::playing();
        if (Result reason = service::recording()) {
            return {running, reason};
        }
        if (service::noteHeld(t.track)) {
            return {running, Result::KeysHeld};
        }
        return {running, Result::Pending};
    }

    /// @brief Assemble and verify the entire replacement before opening undo or editing live data.
    /// @param original Current source list, never edited in place.
    /// @param phrase Time-ordered candidate notes.
    /// @return True if the replacement was fully validated.
    bool prepare(const notes::Container& original, const Phrase& phrase)
    {
        u32 cursor = 0;
        bool ready = false;
        while (!ready) {
            if (!assemble(original, phrase, cursor, ready)) {
                return false;
            }
        }
        return true;
    }

    /// @brief One clear, insertion or validation per unit. The live list stays untouched.
    /// @param original Current source list, never edited in place.
    /// @param phrase Time-ordered candidate notes.
    /// @param cursor In/out cursor over clear, insert and validate operations.
    /// @param ready Set once every slot has been checked.
    /// @return True if the current unit succeeded.
    bool assemble(const notes::Container& original, const Phrase& phrase, u32& cursor, bool& ready)
    {
        if (!cursor) {
            staged = original;
            ++cursor;
            return phrase.count <= kCapacity && notes::clear(staged);
        }
        if (cursor <= phrase.count) {
            // Stock inserts before ties, so walk the sorted output in reverse.
            const auto& n = phrase.notes[phrase.count - cursor++];
            service::insert(staged, {n.position, n.length, n.pitch, n.velocity, n.flags, 0});
            return true;
        }
        ready = true;
        if (!notes::clearable(staged) || static_cast<u32>(staged.count) != phrase.count) {
            return false;
        }
        u32 index = 0;
        for (i32 i = staged.head; i != -1; i = staged.slots[i].next) {
            const auto& n = staged.slots[i].note;
            const auto& expected = phrase.notes[index++];
            if (n.position != expected.position || n.length != expected.length ||
                n.pitch != expected.pitch || n.velocity != expected.velocity ||
                n.flags != expected.flags) {
                return false;
            }
        }
        return true;
    }

    /// @brief Paste touches only player settings. Flatten changes gates, timing and enable.
    /// @param layout Stock layout with borrowed lifetime.
    /// @param p Pattern or control snapshot for this operation.
    /// @param list Validated private replacement.
    /// @param replaceNotes Select note and BAR fields instead of a player swap.
    static void apply(Layout& layout, const Pattern& p, const notes::Container& list,
                      bool replaceNotes)
    {
        if (replaceNotes) {
            layout.list = list;
            layout.length = p.length;
            layout.quantize = static_cast<u8>(p.quantize);
        } else {
            layout.type = p.player.type;
            for (u32 i = 0; i < 8; ++i) {
                layout.words[i] = p.player.words[i];
                if (layout.type == kMaestro) {
                    layout.chord[i] = p.player.chord[i];
                }
            }
            if (layout.type == kMaestro) {
                layout.chordCount = p.player.count;
            }
        }
        layout.enabled = static_cast<u8>(p.player.enabled);
    }

    /// @brief Assemble a complete replacement while stopped.
    /// @param t Previously sampled target, valid only after rechecking selection.
    /// @param phrase Time-ordered candidate notes.
    /// @return True if the target matched and the list was validated.
    bool stage(const Target& t, const Phrase& phrase)
    {
        return selected(t) && prepare(reinterpret_cast<const Layout*>(t.pattern)->list, phrase);
    }

    /// @brief Assemble one unit of a replacement during playback.
    /// @param t Previously sampled target, valid only after rechecking selection.
    /// @param phrase Time-ordered candidate notes.
    /// @param cursor In/out cursor over clear, insert and validate operations.
    /// @param ready Set once every slot has been checked.
    /// @return True if one unit was safely staged.
    bool stagePart(const Target& t, const Phrase& phrase, u32& cursor, bool& ready)
    {
        // The editor just revalidated this target for the current slice.
        return assemble(reinterpret_cast<const Layout*>(t.pattern)->list, phrase, cursor, ready);
    }

    /// @brief Always compare the source again, including player controls and BAR timing.
    /// @param t Previously sampled target, valid only after rechecking selection.
    /// @param old Expected original pattern.
    /// @param p Pattern or control snapshot for this operation.
    /// @param edit Pending transaction kind.
    /// @param running Transport state captured on submission.
    /// @return Pending on success, otherwise the first refusal reason.
    Result commit(const Target& t, const Pattern& old, const Pattern& p, Edit edit, bool running)
    {
        if (!read(t, check) || !(old == check)) {
            return Result::Interrupted;
        }
        const EditState latest = state(t);
        if (latest.blocked) {
            return latest.blocked;
        }
        if (latest.playing != running || !selected(t)) {
            return Result::Unchanged;
        }
        return write(*reinterpret_cast<Layout*>(t.pattern), old, p, edit, running);
    }

    /// @brief A live player swap follows the stock removal and load path. Only replacing
    /// notes invalidates the playback iterator. Write Shift after constructing the player.
    /// @param layout Stock layout with borrowed lifetime.
    /// @param old Expected original pattern.
    /// @param p Pattern or control snapshot for this operation.
    /// @param edit Pending transaction kind.
    /// @param running Transport state captured on submission.
    /// @return Pending on success, otherwise the first refusal reason.
    Result write(Layout& layout, const Pattern& old, const Pattern& p, Edit edit, bool running)
    {
        const bool replaceNotes = edit != Edit::Paste;
        // Stock undo covers notes alone. Do not create a notes-only redo on render reversal.
        if (edit == Edit::Flatten) {
            service::undo(track);
        }
        const bool rebuild =
            old.player.type != p.player.type || (!replaceNotes && old.player.missingShift);
        apply(layout, p, staged, replaceNotes);
        if (replaceNotes && old.glide.available && p.glide.available &&
            old.glide.value != p.glide.value) {
            service::setGlide(track, p.glide.value);
        }
        service::publish(track, rebuild, running && replaceNotes);
        if (!replaceNotes && p.player.custom() &&
            !service::writeShift(track, p.player.type, p.player.shift)) {
            // A separate Shift row needs a matching live instance. Roll back all
            // fields owned by paste if the stock factory could not provide it.
            apply(layout, old, staged, false);
            service::publish(track, rebuild, false);
            if (old.player.custom() && !old.player.missingShift &&
                !service::writeShift(track, old.player.type, old.player.shift)) {
                return Result::PasteFailed;
            }
            return Result::PasteFailed;
        }
        return Result::Pending;
    }

    /// @brief Use OS playback arithmetic for partial quantize and non-unity scales.
    /// @param position Input onset in pattern ticks.
    /// @param amount BAR amount or normalized control value.
    /// @param scale Track clock scale index.
    /// @return Onset after applying the track's BAR settings.
    static i32 quantize(i32 position, u32 amount, u32 scale)
    {
        return service::quantize(position, amount, scale);
    }

    /// @brief Initialize the private player clock.
    /// @param p Pattern or control snapshot for this operation.
    /// @param scale Track clock scale index.
    /// @return Exact scaled pulse interval, empty on invalid input.
    Grid begin(const PlayerSettings& p, u32 scale)
    {
        interval = service::begin(track, p.type == kArpeggio, scale, multiplier, divisor);
        if (!interval || interval > 1920 || !multiplier || multiplier > 4 || !divisor ||
            divisor > 32) {
            return {};
        }
        return {interval * multiplier, divisor};
    }

    /// @brief Convert the 100 ms release window to track ticks. There are
    /// 1,920 transport ticks per quarter and the audio clock uses tenths of BPM.
    /// @return Minimum gap between phrases in pattern ticks.
    u32 arpResetTicks() const
    {
        const u32 unit = 25 * divisor;
        return (8 * service::tempo() * multiplier + unit - 1) / unit;
    }

    /// @brief Match the arpeggiator's Q31-to-float conversion, 5% minimum and tick truncation.
    /// @param word Normalized Q31 parameter word.
    /// @return A positive gate length in pattern ticks.
    u32 gate(u32 word) const
    {
        const float fraction = static_cast<float>(static_cast<i32>(word)) / 2147483648.0f;
        const u32 ticks = static_cast<u32>(interval * (fraction < 0.05f ? 0.05f : fraction));
        const u32 scaled = (ticks * multiplier + divisor / 2) / divisor;
        return scaled ? scaled : 1;
    }

    /// @brief Check whether this player can run on the destination.
    /// @param track Destination index from 0 through 15.
    /// @param p Pattern or control snapshot for this operation.
    /// @return True for a compatible track and registration.
    static bool accepts(u32 track, const PlayerSettings& p)
    {
        return !p.custom() || service::supportsTrack(track, p.type);
    }
    /// @brief Check the player against the current registry.
    /// @param p Pattern or control snapshot for this operation.
    /// @return True for stock or a present linked player.
    static bool available(const PlayerSettings& p)
    {
        return p.custom() ? service::known(p.type) : p.type <= kMaestro;
    }
    /// @brief Bind a linked player to an isolated plan listener.
    /// @param type Registered player number.
    /// @param scale Track clock scale index.
    /// @param ctx Caller-owned context valid for this rendering pass.
    /// @param receive Callback for scheduled plans.
    /// @param g Receives the scaled player interval.
    /// @return Pending on success, otherwise the first refusal reason.
    Result customStart(u32 type, u32 scale, void* ctx, service::Receive receive, Grid& g)
    {
        const u32 step = service::begin(track, false, scale, multiplier, divisor);
        if (!step || !multiplier || multiplier > 4 || !divisor || divisor > 32) {
            return Result::InvalidPlayer;
        }
        g = {step * multiplier, divisor};
        return service::bind(track, type, ctx, receive);
    }
    /// @brief Offer an onset to the private player.
    /// @param pitch MIDI key number.
    /// @param velocity MIDI note-on intensity.
    /// @return True when the player consumed the note.
    static bool customPress(u32 pitch, u32 velocity)
    {
        return service::customPress(pitch, velocity);
    }
    /// @brief Retire a root on the private player.
    /// @param pitch MIDI key number.
    static void customRelease(u32 pitch)
    {
        service::customRelease(pitch);
    }
    /// @brief Run one clock on the private player.
    /// @param busy Whether a previous root still has active tones.
    /// @return False if the private planner attempted live scheduling.
    static bool customStep(bool busy)
    {
        return service::customStep(busy);
    }

    /// @brief Reset arpeggio order after a rest.
    static void idle()
    {
        service::idle();
    }
    /// @brief Add one key to the stock scratch player.
    /// @param pitch MIDI key number.
    /// @param velocity MIDI note-on intensity.
    /// @return True if the key was admitted.
    static bool press(u32 pitch, u32 velocity)
    {
        return service::press(pitch, velocity);
    }
    /// @brief Remove a key from the scratch player.
    /// @param pitch MIDI key number.
    static void release(u32 pitch)
    {
        service::release(pitch);
    }
    /// @brief Read the next player event.
    /// @param pitch MIDI key number.
    /// @param velocity MIDI note-on intensity.
    /// @return Pending on success, otherwise the first refusal reason.
    static Result next(u8& pitch, u8& velocity)
    {
        return service::next(pitch, velocity);
    }
    /// @brief Resolve the stock octave and project transpose rules.
    /// @param pitch MIDI key number.
    /// @return Pitch used for stock playback.
    u32 playbackPitch(u32 pitch) const
    {
        return service::playbackPitch(track, pitch);
    }
    /// @brief Plan one root without audible dispatch.
    /// @param pitch MIDI key number.
    /// @param velocity MIDI note-on intensity.
    /// @return Number of planned chord tones.
    static u32 plan(u32 pitch, u32 velocity)
    {
        return service::plan(pitch, velocity);
    }
    /// @brief Read a scheduled chord tone.
    /// @param i Zero-based index within the validated input.
    /// @param pitch MIDI key number.
    /// @param velocity MIDI note-on intensity.
    /// @return Delay in player clocks.
    static u32 tone(u32 i, u8& pitch, u8& velocity)
    {
        return service::tone(i, pitch, velocity);
    }
};
} // namespace opxy::platform::sequence
