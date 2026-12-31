/// @file

// Exact 1.2.1 call replacements. Each forwards the original C ABI unchanged.
// Recovery calls the pattern editor, never the live/audio note dispatcher.
#include "../../common/extension/ExtensionRuntime.hpp"
#include "../../common/extension/ExtensionControls.hpp"
#include "NoteContainer.hpp"
#include "Stock.hpp"
#include "SynthControls.hpp"

#ifdef OPXY_MULTI_LFO
#include "MultiLfo.hpp"
#endif
#ifdef OPXY_PLAYER_EDITOR
#include "PlayerAdapter.hpp"

void opxy::platform::sequence::drawStrip() {
    static const api::Strip* showing;
    static u32 previous;
    const auto* view = caption;
    if (!view && !showing) return;
    const u32 now = service::timeUs();
    const u32 dt = showing ? now - previous : 16667;
    previous = now;
    const auto* action = view ? view : showing;
    const u32 elapsed = (dt > 50000 ? 50000 : dt) * 1024 / 1000000;
    showing = service::strip(view != nullptr, elapsed, *action) ? action : nullptr;
}

namespace opxy::platform::player_edit {
/// @brief Only a shadow object can redirect its plan. The live path never enters the editor.
bool dryPlan(void* object, u32 key, const player::Plan& plan, bool update, bool add) {
    return capturePlan(object, key, plan, update, add);
}
}
#endif
extern "C" {
#ifndef OPXY_PLAIN_EXTENSIONS
/// @brief Publish the external-input controls once per controller tick.
void sdk_live_input_publish() __asm__("sdk_live_input_publish");
#endif
void sdk_extensions_controller_update(opxy::u32, opxy::u32) __asm__("sdk_extensions_controller_update");
void sdk_extensions_key(const opxy::u32*) __asm__("sdk_extensions_key");
opxy::u32 sdk_extensions_key_queue(const opxy::u32*) __asm__("sdk_extensions_key_queue");
void sdk_extensions_recorder_tick(opxy::u32, opxy::u32) __asm__("sdk_extensions_recorder_tick");
void sdk_extensions_stop(opxy::u32) __asm__("sdk_extensions_stop");
void sdk_extensions_note_accepted(opxy::u32, opxy::u32) __asm__("sdk_extensions_note_accepted");
void sdk_extensions_live_note_on(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32,
    opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, const void*)
    __asm__("sdk_extensions_live_note_on");
void sdk_extensions_live_note_off(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32,
    const void*) __asm__("sdk_extensions_live_note_off");
/// @brief A keyboard key offered to the page (TrackControl.cpp); kit_absent, 0, in a build without track control.
/// @return 0 for stock, 1 when the page took it, or where it plays (TrackControl.hpp).
opxy::u32 sdk_control_key_offer(opxy::u32, opxy::u32, opxy::u32, const void*) __asm__("sdk_control_key_offer");
/// @brief A queued key offered to a page that takes the track keys.
/// @return 1 when it took it.
opxy::u32 sdk_control_track_key(const opxy::u32*) __asm__("sdk_control_track_key");
/// @brief A queued key offered to a page that takes Record or another key.
/// @return 1 when it took it.
opxy::u32 sdk_control_record_key(const opxy::u32*) __asm__("sdk_control_record_key");
}

namespace opxy { namespace platform {
namespace {
/// Stock address for controller in this firmware profile.
OPXY_STOCK_AT(kController, 860c6adc);
/// Stock address for recorder in this firmware profile.
OPXY_STOCK_AT(kRecorder, 860c072c);
/// Stock address for project in this firmware profile.
OPXY_STOCK_AT(kProject, 840a0524);
/// Byte: Record held (kPlaying + 3).
OPXY_STOCK_AT(kRecordHeld, 860c9b3c);
/// Stock address for input enabled in this firmware profile.
const u32 kInputEnabled = 0x08023c48;
#ifndef OPXY_PLAIN_EXTENSIONS
/// Stock address for motion in this firmware profile.
const u32 kMotion = 0x08037ba0;
#endif
/// Local name for `__UINT64_TYPE__` in permission-checked extension events.
using Wide = __UINT64_TYPE__;
// Only the normal live-input call establishes this scope. Sequencer playback
// calls the broad dispatcher directly and cannot become a history event.
/// Only the normal live-input call establishes this scope.
struct LiveNoteOn {
    u32 track, /**< Stock track index for this operation. */
        pitch, /**< Note identifier passed through stock routing. */
        velocity, /**< Note-on intensity associated with this entry. */
        flags; /**< Bit mask controlling the optional paths in this record. */
    bool active; /**< This instance currently owns the resource. */
#ifdef OPXY_PLAYER_EDITOR
    bool midi;   /**< Only MIDI-in carries an event on this live route. */
#endif
};
/// State of the live input selected by the extension.
LiveNoteOn live_note_on;

/// Stock copies the first eleven payload bytes.
using PatternNote = notes::Note;

// No other key and no Shift held. Press dispatch precedes insertion into
// stock's held-key list, so a chord keeps stock behavior.
/// @brief No other key and no Shift held.
/// @param key Key associated with the event.
/// @return False if `shift_held()` or a subsequent check fails.
bool unmodified(u32 key) {
    if (shift_held()) return false;
    for (u32 other = 0; other < 56; ++other)
        if (other != key && stock<u32(u32)>(OPXY_STOCK(8d5b7d7c))(other)) return false;
    return true;
}
}

#ifndef OPXY_PLAIN_EXTENSIONS
/// @brief Resolve extension motion for permission-checked extension events.
/// @return Computed motion for this operation.
extensions::Motion extension_motion() {
    extensions::Motion motion = {};
    const volatile i16* axes = at<const volatile i16>(kMotion);
    motion.x = axes[0]; motion.y = axes[1]; motion.z = axes[2];
    stock<void(extensions::Time*)>(OPXY_STOCK(8d5be3a0))(&motion.time);
    motion.valid = motion.x || motion.y || motion.z;
    return motion;
}

#endif
/// @brief Resolve extension pattern for permission-checked extension events.
/// @param track Zero-based stock track index.
/// @return Computed track pattern for this operation.
TrackPattern extension_pattern(u32 track) {
    TrackPattern p = {};
    if (!word(kProject) || track >= 8) return p;
    p.pattern = stock<u32(u32)>(OPXY_STOCK(8d586014))(track);
    if (!p.pattern) return p;
    p.length = 480u * stock<u32(u32)>(OPXY_STOCK(8d586800))(track);
    p.scale = stock<u32(u32)>(OPXY_STOCK(8d586b50))(track);
    p.editable = p.length != 0 && p.scale < 16;
    return p;
}

/// @brief Resolve extension context for permission-checked extension events.
/// @param playing Whether the sequencer is advancing.
/// @return Computed recording context for this operation.
RecordingContext extension_context(bool& playing) {
    RecordingContext c = {};
    c.project = word(kProject);
    c.track = byte(kSelectedTrack);
    playing = byte(kPlaying) || byte(kPlaying + 1);
    const TrackPattern p = extension_pattern(c.track);
    if (!p.pattern) return c;
    c.pattern = p.pattern;
    c.length = p.length;
    c.scale = p.scale;
    c.quantization = stock<u32(u32)>(OPXY_STOCK(8d586c8c))(c.track);
    c.editable = p.editable;
    // The other recorder modes are step/sample workflows, not live notes.
    c.recordable = c.editable && !byte(kRecorder) && !byte(kRecorder + 1);
    return c;
}

/// @brief Resolve extension position for permission-checked extension events.
/// @param track Zero-based stock track index.
/// @return Extension position in the representation used by permission-checked extension events.
i32 extension_position(u32 track) {
    i32 position = stock<i32(u32, u32)>(OPXY_STOCK(8d592a94))(kController, track);
    const i32 length = 480 * stock<i32(u32)>(OPXY_STOCK(8d586800))(track);
    // Match the ordinary recorder's pickup around pattern zero.
    if (position > length - 240) position -= length;
    return position;
}
/// @brief Resolve extension scaled delta for permission-checked extension events.
/// @param track Zero-based stock track index.
/// @param delta Signed change relative to the preceding update.
/// @return The encoded result `stock<u32(u32, u32)>(OPXY_STOCK(8d5950e0))(track, delta << 8)`.
u32 extension_scaled_delta(u32 track, u32 delta) {
    return stock<u32(u32, u32)>(OPXY_STOCK(8d5950e0))(track, delta << 8);
}
/// @brief Check the extension record held condition for permission-checked extension events.
/// @return True when `byte(kRecordHeld) != 0`.
bool extension_record_held() { return byte(kRecordHeld) != 0; }

/// @brief Resolve extension collision radius for permission-checked extension events.
/// @param track Zero-based stock track index.
/// @return Extension collision radius in the representation used by permission-checked extension events.
i32 extension_collision_radius(u32 track) {
    const u32 scale = stock<u32(u32)>(OPXY_STOCK(8d586b50))(track);
    if (scale >= 16) return -1;
    const u32 numerator = word(OPXY_STOCK(840a36e0) + scale * 8);
    const u32 denominator = word(OPXY_STOCK(840a36e4) + scale * 8);
    if (!denominator) return -1;
    return 180u * numerator / denominator;
}

/// @brief Resolve extension write for permission-checked extension events.
/// @param track Zero-based stock track index.
/// @param notes Read-only recorded note borrowed for this call.
/// @param count Number of valid elements.
/// @param replace Enable the replace path for this call.
/// @return Extension write with an explicit zero fallback.
u32 extension_write(u32 track, const RecordedNote* notes, u32 count, bool replace) {
    if (!notes || !count || count > 120 || track >= 8) return 0;
    auto* container = stock<unsigned char*(u32, u32)>(OPXY_STOCK(8d5875c8))(track, 0);
    if (!container || (!replace && *reinterpret_cast<const i16*>(container + 0x786) >= 120)) return 0;
    auto& list = *reinterpret_cast<notes::Container*>(container);
    if (replace && !notes::clearable(list)) return 0;
    const i32 radius = extension_collision_radius(track);
    if (radius < 0) return 0;
    // Start one stock undo transaction before changing any notes. This reset
    // only clears the previous note-undo identity; it does not move transport.
    stock<void(u32)>(OPXY_STOCK(8d591930))(kController);
    stock<void(u32, u32)>(OPXY_STOCK(8d593c18))(kController, track);
    // Replacing clears the track's notes first, inside the same undo transaction.
    if (replace && !notes::clear(list)) return 0;
    u32 written = 0;
    for (u32 i = 0; i < count; ++i) {
        const RecordedNote& note = notes[i];
        const PatternNote payload = {note.position, note.length, note.pitch, note.velocity, 0, 0};
        const Wide result = stock<Wide(void*, const PatternNote*, i32)>(OPXY_STOCK(8d58f24c))(container, &payload, radius);
        if (static_cast<i16>(result >> 32) < 0) break;
        ++written;
    }
    if (written || replace) stock<void(u32)>(OPXY_STOCK(8d587668))(track);  // A cleared pattern is a change too.
    return written;
}
/// @brief Handle extension notify during permission-checked extension events.
/// @param text Character input for this operation.
void extension_notify(const char* text) {
    stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))(text, 1, 0, 0x3f000000u);
}
}}

using namespace opxy;
using namespace opxy::platform;

/// @brief Publish the active editing context to subscribed extensions.
/// @param controller Active controller borrowed from stock.
/// @param elapsed Time since the previous update.
void sdk_extensions_controller_update(u32 controller, u32 elapsed) {
    extensions_sync();
#ifdef OPXY_MULTI_LFO
    multi_lfo::tick();
#endif
    stock<void(u32, u32)>(OPXY_STOCK(8d5986b8))(controller, elapsed);
#ifdef OPXY_PLAIN_EXTENSIONS
    extensions_sync();
#else
    extensions_motion();
    sdk_live_input_publish();
#endif
#ifdef OPXY_PLAYER_EDITOR
    sequence::update(sequence::Phase::Update);
#endif
}
/// @brief Advance recording subscribers by the observed stock clock delta.
/// @param state Bookkeeping preserved between calls.
/// @param delta Signed change relative to the preceding update.
void sdk_extensions_recorder_tick(u32 state, u32 delta) {
    extensions_recording_tick(delta);
    stock<void(u32, u32)>(OPXY_STOCK(8d590b0a))(state, delta);
#ifdef OPXY_PLAYER_EDITOR
    sequence::update(sequence::Phase::Tick);
#endif
}
/// @brief Notify subscribers that playback has stopped.
/// @param controller Active controller borrowed from stock.
void sdk_extensions_stop(u32 controller) {
#ifdef OPXY_PLAYER_EDITOR
    sequence::update(sequence::Phase::Stop);
#endif
    stock<void(u32)>(OPXY_STOCK(8d591964))(controller);
    // Observe Stop even when an external Stop/Start pair arrives in one update.
    // Both stock playing flags are already clear at this call site.
    extensions_sync();
}
/// @brief The flags a key gets on the track it is routed to.
///
/// The flags stock's own keyboard gives a note for a track (8d594278, its release 8d5941ac), less bit 0, which
/// records it: bit 1 hands it to the track's player while that is on (8d57f29c), bit 3 is a player's own routing
/// (8d57f260), which a release doesn't carry.
/// @param track Zero-based stock track index.
/// @param pressed True for a press, false for its release.
/// @return The flags for stock's note start or stop.
static u32 redirected_flags(u32 track, bool pressed) {
    const u32 player = stock<u32(u32)>(OPXY_STOCK(8d57f29c))(track) ? 2 : 0;
    return pressed && stock<u32(u32)>(OPXY_STOCK(8d57f260))(track) ? player | 8 : player;
}
/// @brief The pitch a routed key plays.
/// @param route sdk_control_key_offer's answer.
/// @param note The key.
/// @return The route's own pitch, or the key's.
static u32 preview_note(u32 route, u32 note) {
    const u32 pitch = route >> 16;
    return pitch ? pitch - 1 : note;
}
/// @brief Offer incoming note data to subscribers before stock routing.
/// @param controller Active controller borrowed from stock.
/// @param track Zero-based stock track index.
/// @param note Note involved in this transition.
/// @param a3,a4,a6,a7 Positional value forwarded through the stock calling convention.
/// @param velocity Note attack intensity.
/// @param low,high Upper or lower boundary of the represented range.
/// @param flags Bit mask controlling the optional paths in this record.
/// @param event Incoming event borrowed until return.
void sdk_extensions_live_note_on(u32 controller, u32 track, u32 note, u32 a3, u32 a4,
                        u32 velocity, u32 a6, u32 a7, u32 low, u32 high, u32 flags,
                        const void* event) {
    // A page that takes the keyboard (track control machines' own_keys): the key plays nothing; one whose
    // keyboard plays an instrument track (play_keys_on): the note goes there.
    const u32 route = sdk_control_key_offer(track, note, 1, event);
    if (route == 1) return;
    if (route & 0x100) {
        // Played on that track through its player, without the recording flag and with no event, so neither
        // stock nor the extensions record it into any pattern.
#ifdef OPXY_PLAYER_EDITOR
        // Redirected presses bypass the general input event. Notify only the editor owner.
        if (const auto* row = sequence::registration()) {
            if (const auto input = row->record.hooks->input_activity_details)
                input({route & 0xff, preview_note(route, note), velocity, true});
        }
        const LiveNoteOn previous = live_note_on;
        live_note_on = {route & 0xff, preview_note(route, note), velocity, 0, true, event != nullptr};
#endif
        stock<void(u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,const void*)>(OPXY_STOCK(8d595738))
            (controller, route & 0xff, preview_note(route, note), a3, a4, velocity, a6, a7, low, high,
             redirected_flags(route & 0xff, true), nullptr);
#ifdef OPXY_PLAYER_EDITOR
        live_note_on = previous;
#endif
        return;
    }
    if (sdk_control_activity) sdk_control_activity(track, note, velocity, true);
    extensions_input_activity(track, note, velocity, true);
    const LiveNoteOn previous = live_note_on;
#ifdef OPXY_PLAYER_EDITOR
    live_note_on = {track, note, velocity, flags, true, event != nullptr};
#else
    live_note_on = {track, note, velocity, flags, true};
#endif
    stock<void(u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,const void*)>(OPXY_STOCK(8d595738))
        (controller,track,note,a3,a4,velocity,a6,a7,low,high,flags,event);
    live_note_on = previous;
}
/// @brief Record the note that passed stock admission.
/// @param track Zero-based stock track index.
/// @param note Note involved in this transition.
void sdk_extensions_note_accepted(u32 track, u32 note) {
    stock<void(u32,u32)>(OPXY_STOCK(8d5b7d54))(track, note);
#ifdef OPXY_PLAYER_EDITOR
    if (live_note_on.active && live_note_on.track == track && live_note_on.pitch == note) {
        player_edit::liveKey(track, note, live_note_on.midi, true);
    }
#endif
    // This call follows stock's acceptance/capacity checks, immediately before
    // its record-arm gate. Apply its ordinary-recording gates without arming it.
    if (live_note_on.active && live_note_on.track == track && live_note_on.pitch == note &&
        (live_note_on.flags & 1) && !stock<u32()>(OPXY_STOCK(8d5b7e34))())
        extensions_recordable_note_on(track, note, live_note_on.velocity);
}
/// @brief Deliver a release to subscribers for the selected instrument.
/// @param controller Active controller borrowed from stock.
/// @param track Zero-based stock track index.
/// @param note Note involved in this transition.
/// @param a3 Positional value forwarded through the stock calling convention.
/// @param flags Bit mask controlling the optional paths in this record.
/// @param event Incoming event borrowed until return.
void sdk_extensions_live_note_off(u32 controller, u32 track, u32 note, u32 a3, u32 flags,
                         const void* event) {
#ifdef OPXY_PLAYER_EDITOR
    player_edit::liveKey(track, note, event != nullptr, false);
#endif
    const u32 route = sdk_control_key_offer(track, note, 0, event);
    if (route == 1) return;
    if (route & 0x100) {
#ifdef OPXY_PLAYER_EDITOR
        player_edit::liveKey(route & 0xff, preview_note(route, note), event != nullptr, false);
#endif
        stock<void(u32,u32,u32,u32,u32,const void*)>(OPXY_STOCK(8d595420))(controller, route & 0xff, preview_note(route, note), a3,
                                                                                 redirected_flags(route & 0xff, false), nullptr);
        return;
    }
    if (sdk_control_activity) sdk_control_activity(track, note, 0, false);
    extensions_selected_note_off(track, note);
    stock<void(u32,u32,u32,u32,u32,const void*)>(OPXY_STOCK(8d595420))(controller,track,note,a3,flags,event);
}
namespace {
/// Dispatch table for stock control events.
ControlRouter control_router;
/// @brief Handle forward control during permission-checked extension events.
/// @param event Incoming event borrowed until return.
void forward_control(const u32* event) {
    extensions_sync();
    extensions::Control control = {event[0], event[1] != 0, false, unmodified(event[0]), 0};
    const bool was_held = extension_record_held();
    const bool enabled = byte(kInputEnabled) != 0;
    // The clock writes a full 64-bit microsecond value through its argument.
    stock<void(extensions::Time*)>(OPXY_STOCK(8d5be3a0))(&control.time);
    stock<void(const u32*)>(OPXY_STOCK(8c0b5d58))(event);
    // Stock records Record's held state; other keys are accepted while input is enabled.
    control.accepted = enabled && (control.key != extensions::keys::record ||
        (control.pressed ? extension_record_held() : was_held && !extension_record_held()));
    extensions_queued_control(control);
}
/// @brief Handle claimed control during permission-checked extension events.
/// @param event Incoming event borrowed until return.
/// @param modifier Key held during the gesture.
/// @param enabled Whether this feature participates in the update.
void claimed_control(const u32* event, u32 modifier, bool enabled) {
    extensions_sync();
    extensions::Control control(event[0], event[1] != 0, enabled, false, 0, modifier);
    stock<void(extensions::Time*)>(OPXY_STOCK(8d5be3a0))(&control.time);
    extensions_queued_control(control);
}
/// @brief Check the normal controls condition for permission-checked extension events.
/// @return Whether the normal controls check succeeded.
bool normal_controls() {
    switch (word(kScreen)) {
        case 0: case 1: case 5: case 7: case 13: case 40: case 41: return true;
        default: return false;
    }
}
}
/// @brief Dispatch queued input to extensions in collection order.
void sdk_extensions_key(const u32* event) {
    // A page that takes Record or the track keys (track control machines' own_record_key, own_track_keys) first:
    // what it takes never reaches stock (nor the extensions' router).
    if (sdk_control_record_key(event) || sdk_control_track_key(event)) return;
#ifdef OPXY_PLAYER_EDITOR
    using sequence::api::Route;
    const bool player = event[0] == sequence::kPlayer;
    static u32 playerOrigin;
    static sequence::DeferredPress deferred;
    Route route = Route::Pass;
    if (const auto* row = sequence::registration()) {
        const bool available = !control_router.pending && byte(kInputEnabled) && (normal_controls() || word(kScreen) == 8);
        const bool clean = player && event[1] && unmodified(sequence::kPlayer);
        sequence::adapter.phase = sequence::Phase::Key;
        route = row->controls->key(sequence::kAccess, event[0], event[1] != 0, available, clean);
        sequence::adapter.phase = sequence::Phase::Update;
        if (deferred.dispatch(route, event, available && clean, forward_control)) return;
    }
    if (player && event[1]) playerOrigin = word(kScreen);
#endif
    const ControlRouter::Host host = {extensions_modifier, extensions_chord, forward_control, claimed_control};
    control_router.route(event, byte(kInputEnabled) != 0, unmodified(event[0]), normal_controls(), host);
#ifdef OPXY_PLAYER_EDITOR
    // Finish a missed entry only after the release clears stock's held-key state.
    // OS 1.2.1 key 22 opens screen 8 at 8c0928b0. Replaying down could toggle it.
    if (player && !event[1] && route == Route::Open && word(kScreen) == playerOrigin && normal_controls()) {
        stock<void(u32)>(OPXY_STOCK(8c094178))(8);
    }
#endif
}
/// @brief Dispatch queued input to extensions in collection order.
/// @param event Incoming event borrowed until return.
/// @return Value of `0x08023c78` on completion.
u32 sdk_extensions_key_queue(const u32* event) {
    sdk_extensions_key(event);
    // The authenticated span includes stock's following R0 = queue address.
    // A 12-byte span admits CALL.A across the module's relative-call range.
    return 0x08023c78;
}
