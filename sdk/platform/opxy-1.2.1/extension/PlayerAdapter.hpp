/// @file
/// @brief OS 1.2.1 boundary for one opted-in Player editor. No screen policy or renderer.
#pragma once
#include "ExtensionRuntime.hpp"
#include "PlayerShadow.hpp"

namespace opxy::platform::sequence {
namespace service = opxy::platform::player_edit;
namespace notes = opxy::platform::notes;
using api::Change;
using api::kArpeggio;
using api::kCapacity;
using api::kMaestro;
using api::Pattern;
using api::Phase;
using api::Phrase;
using api::Status;
using api::Target;
constexpr u32 kPlayer = static_cast<u32>(hardware::Key::Player); ///< The sole deferred key.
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

/// @brief Transport and recording guards at the current selection.
/// @param t Previously sampled target.
/// @param running Current transport state.
/// @return Ok if edits are allowed.
inline Status state(const Target& t, bool& running)
{
    running = service::playing();
    if (!t.pattern || !(current() == t)) {
        return Status::Interrupted;
    }
    if (auto reason = service::recording(); reason != Status::Ok) {
        return reason;
    }
    return service::noteHeld(t.track) ? Status::KeysHeld : Status::Ok;
}
/// @brief Check registration and extra storage requirements.
/// @param track Destination track.
/// @param type Stock or linked player ID.
/// @return True if the player can be used on that track.
inline bool supports(u32 track, u32 type)
{
    return track < 16 &&
           ((type >= kArpeggio && type <= kMaestro) || service::supportsTrack(track, type));
}
/// Controller-local scratch. No live pointer is kept between callbacks.
struct Adapter {
    notes::Container staged; ///< Unpublished, private list.
    Pattern check;           ///< Last OS snapshot used for conflict checks.
    Target destination;      ///< Pattern whose list is being assembled.
    u32 cursor;              ///< One-based next insertion. Zero until a staging call succeeds.
    u32 count;               ///< Expected staged list length.
    u32 loop;                ///< Checked duration of the target in ticks.
    u32 track;               ///< Current player track.
    u32 type;                ///< Private player type, zero outside a valid pass.
    u32 tones;               ///< Available tones in the last Maestro plan.
    Phase phase;             ///< Only Key and Tick can write.
    bool ready;              ///< The staged list has received all its events.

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

    /// @brief A live player swap follows the stock removal and load path. Only replacing
    /// notes invalidates the playback iterator. Write Shift after constructing the player.
    /// @param layout Stock layout with borrowed lifetime.
    /// @param old Expected original pattern.
    /// @param p Pattern or control snapshot for this operation.
    /// @param edit Ok transaction kind.
    /// @param running Transport state captured on submission.
    /// @return Ok on success, otherwise the first refusal reason.
    Status write(Layout& layout, const Pattern& old, const Pattern& p, Change edit, bool running)
    {
        const bool replaceNotes = edit != Change::Settings;
        // Stock undo covers notes alone. Do not create a notes-only redo on render reversal.
        if (edit == Change::Notes) {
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
                return Status::StoreFailed;
            }
            return Status::StoreFailed;
        }
        return Status::Ok;
    }

    /// @brief Prepare one private list operation. Only a verified selection can start a list.
    /// @param t Selected target. Never dereference the caller's token before checking it.
    /// @param phrase Time-ordered candidate.
    /// @param first Start again from the current live list.
    /// @param done True once all notes have been staged.
    /// @return False if cancelled or invalid.
    bool stage(const Target& t, const Phrase& phrase, bool first, bool& done)
    {
        done = false;
        if (first) {
            cursor = 0;
            ready = false;
            u32 scale = 0;
            if (!t.pattern || !(current() == t) || phrase.count > kCapacity) {
                return false;
            }
            loop = service::bounds(t.track, scale);
            if (!loop) {
                return false;
            }
            staged = reinterpret_cast<const Layout*>(t.pattern)->list;
            if (!notes::clear(staged)) {
                return false;
            }
            destination = t;
            count = phrase.count;
            cursor = 1;
            return true;
        }
        if (!cursor || ready || !(destination == t) || phrase.count != count) {
            return false;
        }
        if (cursor <= count) {
            // Stock inserts before ties. Walk from the end to preserve their order.
            const auto& n = phrase.notes[count - cursor];
            if (!validNote(n, loop)) {
                cursor = 0;
                return false;
            }
            service::insert(staged, {n.position, n.length, n.pitch, n.velocity, n.flags, 0});
            ++cursor;
            return true;
        }
        ready = done = true;
        return true;
    }
    /// @brief Recheck links and payloads at the point of publication.
    /// @param phrase Requested replacement.
    /// @return True only if it matches every staged note in order.
    bool matches(const Phrase& phrase) const
    {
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
    /// @brief Commit only one category of fields, immediately before returning to the OS.
    /// @param t Previously sampled target.
    /// @param old Expected snapshot.
    /// @param p Desired data for the selected category.
    /// @param edit Which fields and undo behavior are allowed.
    /// @param running Transport state on submission.
    /// @return Ok for success or an error without publication.
    Status commit(const Target& t, const Pattern& old, const Pattern& p, Change edit, bool running)
    {
        if (phase != (running ? Phase::Tick : Phase::Key) || !read(t, check) || !(check == old)) {
            return Status::Interrupted;
        }
        bool playing = false;
        if (auto reason = state(t, playing); reason != Status::Ok) {
            return reason;
        }
        if (playing != running) {
            return Status::Cancelled;
        }
        if (!validChange(old, p, edit)) {
            return Status::InvalidPlayer;
        }
        if (edit == Change::Settings) {
            if (!supports(t.track, p.player.type) ||
                (old.player.custom() && !service::known(old.player.type))) {
                return Status::Unsupported;
            }
        } else if (!ready || !(destination == t) || loop != old.loop || !matches(p.phrase)) {
            return Status::InvalidList;
        }
        ready = false;
        type = 0;
        return write(*reinterpret_cast<Layout*>(t.pattern), old, p, edit, running);
    }
    /// @brief Validate the selected type and scale before calling any OS clock routine.
    /// @param t Current selection.
    /// @param id Requested player type.
    /// @param context Context valid until this pass is abandoned.
    /// @param sink Synchronous plan receiver for linked players.
    /// @param clock Receives the actual OS pulse interval and scale.
    /// @return Ok on success, otherwise no private player is active.
    Status start(const Target& t, u32 id, void* context, api::Receive sink, api::Clock& clock)
    {
        type = tones = 0;
        if (!t.pattern || !(current() == t) || !supports(t.track, id) || id == api::kHold) {
            return Status::Unsupported;
        }
        const auto& data = *reinterpret_cast<const Layout*>(t.pattern);
        u32 scale = 0;
        if (data.type != id || !data.enabled || !service::bounds(t.track, scale)) {
            return Status::Interrupted;
        }
        track = t.track;
        clock.interval =
            service::begin(track, id == kArpeggio, scale, clock.multiplier, clock.divisor);
        clock.tempo = service::tempo();
        if (!clock.interval || clock.interval > 1920 || !clock.multiplier || clock.multiplier > 4 ||
            !clock.divisor || clock.divisor > 32) {
            return Status::InvalidPlayer;
        }
        if (id > kMaestro) {
            if (!sink) {
                return Status::Unsupported;
            }
            if (auto error = service::bind(track, id, context, sink); error != Status::Ok) {
                return error;
            }
        }
        type = id;
        return Status::Ok;
    }
};
/// One serialized instance. An omitted editor receives no calls.
static Adapter adapter;
/// Bounded operations for the claimed controller callback. No direct access to OS addresses.
static constexpr api::Access kAccess = {
    service::timeUs,
    current,
    [](const Target& t) {
        return t.pattern && current() == t &&
               reinterpret_cast<const volatile Layout*>(t.pattern)->enabled != 0;
    },
    [](const Target& t, Pattern& data) {
        return adapter.read(t, data);
    },
    state,
    supports,
    [](const Target& t, const Phrase& p, bool first, bool& done) {
        return adapter.stage(t, p, first, done);
    },
    [](const Target& t, const Pattern& old, const Pattern& p, Change kind, bool running) {
        return adapter.commit(t, old, p, kind, running);
    },
    [](i32 pos, u32 amount, u32 scale) {
        return scale < 16 && amount <= 255 && pos >= -240 && pos < 64 * 480
                   ? service::quantize(pos, amount, scale)
                   : pos;
    },
    [](const Target& t, u32 id, void* data, api::Receive sink, api::Clock& clock) {
        return adapter.start(t, id, data, sink, clock);
    },
    [](u32 pitch, u32 velocity) {
        if (pitch > 127 || !velocity || velocity > 127) {
            return false;
        }
        return adapter.type == kArpeggio
                   ? service::press(pitch, velocity)
                   : adapter.type > kMaestro && service::customPress(pitch, velocity);
    },
    [](u32 pitch) {
        if (pitch > 127) {
            return;
        }
        if (adapter.type == kArpeggio) {
            service::release(pitch);
        } else if (adapter.type > kMaestro) {
            service::customRelease(pitch);
        }
    },
    [](bool busy) {
        return adapter.type > kMaestro && service::customStep(busy);
    },
    []() {
        if (adapter.type == kArpeggio) {
            service::idle();
        }
    },
    [](u8& pitch, u8& velocity) {
        return adapter.type == kArpeggio ? service::next(pitch, velocity) : Status::InvalidPlayer;
    },
    [](u32 pitch, u32 velocity) {
        adapter.tones = 0;
        if (adapter.type == kMaestro && pitch < 128 && velocity && velocity < 128) {
            const u32 n = service::plan(pitch, velocity);
            if (n <= player::max_tones) {
                adapter.tones = n;
            }
        }
        return adapter.tones;
    },
    [](u32 i, u8& pitch, u8& velocity) {
        return adapter.type == kMaestro && i < adapter.tones ? service::tone(i, pitch, velocity)
                                                             : 0xffffffffu;
    },
    [](u32 pitch) {
        return adapter.type == kMaestro && pitch < 256
                   ? service::playbackPitch(adapter.track, pitch)
                   : 0xffffffffu;
    },
    [](const char* text) {
        if (!text || !*text) {
            return;
        }
        for (u32 i = 1; i < 32; ++i) {
            if (!text[i]) {
                extension_notify(text);
                return;
            }
        }
    }};
/// The controller publishes only immutable captions to the display.
static const api::Strip* volatile caption;
/// @brief Provide controller access for this phase only.
/// @param phase Point in the serialized control cycle.
inline void update(Phase phase)
{
    if (const auto* row = registration()) {
        adapter.phase = phase;
        const auto* view = row->controls->update(kAccess, phase);
        adapter.phase = Phase::Update;
        if (phase == Phase::Update) {
            caption = view;
        }
    }
}
} // namespace opxy::platform::sequence
