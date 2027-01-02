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

/// @brief Read the selected stock page.
/// @return Current page identifier.
u32 extension_page() { return word(OPXY_STOCK(84039230)); }
/// @brief Show a stock notification.
/// @param text Message to display.
/// @param seconds_bits Duration in binary32 seconds.
void extension_notify(const char* text, u32 seconds_bits) {
    stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))(text, 1, 0, seconds_bits);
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
}
/// @brief Advance recording subscribers by the observed stock clock delta.
/// @param state Bookkeeping preserved between calls.
/// @param delta Signed change relative to the preceding update.
void sdk_extensions_recorder_tick(u32 state, u32 delta) {
    extensions_recording_tick(delta);
    stock<void(u32, u32)>(OPXY_STOCK(8d590b0a))(state, delta);
}
/// @brief Notify subscribers that playback has stopped.
/// @param controller Active controller borrowed from stock.
void sdk_extensions_stop(u32 controller) {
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
        stock<void(u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,const void*)>(OPXY_STOCK(8d595738))
            (controller, route & 0xff, preview_note(route, note), a3, a4, velocity, a6, a7, low, high,
             redirected_flags(route & 0xff, true), nullptr);
        return;
    }
    if (sdk_control_activity) sdk_control_activity(track, note, velocity, true);
    extensions_input_activity(track, note, velocity, true);
    const LiveNoteOn previous = live_note_on;
    live_note_on = {track, note, velocity, flags, true};
    stock<void(u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,const void*)>(OPXY_STOCK(8d595738))
        (controller,track,note,a3,a4,velocity,a6,a7,low,high,flags,event);
    live_note_on = previous;
}
/// @brief Record the note that passed stock admission.
/// @param track Zero-based stock track index.
/// @param note Note involved in this transition.
void sdk_extensions_note_accepted(u32 track, u32 note) {
    stock<void(u32,u32)>(OPXY_STOCK(8d5b7d54))(track, note);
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
    const u32 route = sdk_control_key_offer(track, note, 0, event);
    if (route == 1) return;
    if (route & 0x100) {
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
// BAR as a claim's "bar" condition reads it: in stock's held-key list.
/// @brief Read the stock held-key list.
/// @return True while BAR is held.
bool bar_held() { return stock<u32(u32)>(OPXY_STOCK(8d5b7d7c))(extensions::keys::bar) != 0; }

// The locked bar menu. Shift + BAR locks stock's bar menu open (the lock byte);
// a BAR press there closes it (8c09291c; with Shift, it locks it again), so a
// claim that needs BAR held could never fire there. While such a claim has an
// owner, a BAR press on the locked menu is held back until BAR's release: it is
// only recorded as held (8d5b8100), so BAR counts as held and BAR + Play keeps
// the menu open. Released with no other key pressed meanwhile, BAR alone shows
// the next bar, as a BAR tap does on the unlocked menu, and Shift + BAR gets
// stock's BAR press, which unlocks and closes the menu. Stock's BAR release
// leaves the locked menu alone (8c093030).
/// @brief Stock bar menu lock flag.
const u32 kBarMenuLocked = 0x0801ebec + 0x1d;  // byte: global controller's bar menu lock
/// @brief Screen identifier for the bar menu.
const u32 kBarMenu = 0x23;                     // kScreen: BAR's menu
/// @brief A delayed BAR press on the locked menu.
struct HeldBar {
    bool active; ///< Press still deferred.
    bool shift; ///< Shift held at press time.
    bool other; ///< Another key joined the gesture.
    u32 event[4]; ///< Original event to replay.
};
/// @brief Pending BAR gesture.
HeldBar held_bar;
// The selected track's next bar shown, wrapping, as a BAR tap on the unlocked
// menu shows it (stock's bar menu key handler, 8c0845e0-8c08464c, which skips
// it while locked): 8d585fb4 the shown bar, 8d585fe4 the bar count, 8d587458
// shows one; playing, it clears the byte at kPlaying + 0x17 as stock does, and
// 8d54addc refreshes the view (8d54b438's object, the bar).
/// @brief Advance the displayed bar, wrapping to the first.
void show_next_bar() {
    const u32 track = byte(kSelectedTrack);
    const u32 bars = stock<u32(u32)>(OPXY_STOCK(8d585fe4))(track);
    if (!bars) return;
    const u32 shown = stock<u32(u32)>(OPXY_STOCK(8d585fb4))(track) + 1;
    const u32 next = shown < bars ? shown : 0;
    stock<void(u32, u32)>(OPXY_STOCK(8d587458))(track, next);
    if (byte(kPlaying) || byte(kPlaying + 1)) *at<volatile unsigned char>(kPlaying + 0x17) = 0;
    stock<void(Address, u32)>(OPXY_STOCK(8d54addc))(stock<Address()>(OPXY_STOCK(8d54b438))(), next);
}
// True for the BAR press held back on the locked menu: stock must not get it now.
/// @brief Defer a locked-menu BAR press until its gesture is known.
/// @param event Stock key event.
/// @param enabled Whether stock accepts input.
/// @return True when the press was deferred.
bool hold_bar(const u32* event, bool enabled) {
    if (event[1] && held_bar.active && event[0] != extensions::keys::bar) held_bar.other = true;
    if (event[1] && enabled && event[0] == extensions::keys::bar && byte(kBarMenuLocked) &&
        word(kScreen) == kBarMenu && extensions_bar_claimed()) {
        held_bar = {true, shift_held(), false, {event[0], event[1], event[2], event[3]}};
        stock<void(const u32*)>(OPXY_STOCK(8d5b8100))(event);
        return true;
    }
    if (!event[1] && event[0] == extensions::keys::bar && held_bar.active) {
        held_bar.active = false;
        if (!held_bar.other && enabled && byte(kBarMenuLocked) && word(kScreen) == kBarMenu) {
            if (held_bar.shift) stock<void(const u32*)>(OPXY_STOCK(8c0b5b10))(held_bar.event);
            else show_next_bar();
        }
    }
    return false;
}
/// @brief Offer a key to its owner before normal stock dispatch.
/// @param event Stock key event.
void forward_control(const u32* event) {
    extensions_sync();
    extensions::Control control(event[0], event[1] != 0, false, unmodified(event[0]));
    control.shift = shift_held();
    const bool was_held = extension_record_held();
    const bool enabled = byte(kInputEnabled) != 0;
    // Claim conditions as the key arrives, before stock's dispatch moves a page or
    // Record's held byte.
    const ClaimState state = {extension_page(), control.shift, was_held, bar_held()};
    if (hold_bar(event, enabled)) {
        control.accepted = enabled;
        stock<void(extensions::Time*)>(OPXY_STOCK(8d5be3a0))(&control.time);
        extensions_queued_control(control, state);
        return;
    }
    // The clock writes a full 64-bit microsecond value through its argument.
    stock<void(extensions::Time*)>(OPXY_STOCK(8d5be3a0))(&control.time);
    // A withholding claim's owner may keep a press from stock, and with it any
    // repeat and the release: none reaches stock's key dispatch, so the key
    // neither enters nor leaves its held-key list. The router forwards every
    // event bound for stock through here, its replays included.
    if (extensions_key_withheld(control, state, enabled)) {
        extensions_queued_control(control, state);
        return;
    }
    const auto lookup = extension_registry().settings_backend;
    const auto* settings = lookup ? lookup() : nullptr;
    if (settings && settings->key(event)) {
        stock<void(const u32*)>(OPXY_STOCK(8d5b8100))(event);
        extensions_queued_control(control, state);
        return;
    }
    stock<void(const u32*)>(OPXY_STOCK(8c0b5d58))(event);
    // Stock records Record's held state; other keys are accepted while input is enabled.
    control.accepted = enabled && (control.key != extensions::keys::record ||
        (control.pressed ? extension_record_held() : was_held && !extension_record_held()));
    extensions_queued_control(control, state);
}
/// @brief Deliver an extension chord with its original modifier.
/// @param event Stock key event.
/// @param modifier Held chord key.
/// @param enabled Whether input is enabled.
void claimed_control(const u32* event, u32 modifier, bool enabled) {
    extensions_sync();
    extensions::Control control(event[0], event[1] != 0, enabled, false, 0, modifier);
    control.shift = shift_held();
    const ClaimState state = {extension_page(), control.shift, extension_record_held(), bar_held()};
    stock<void(extensions::Time*)>(OPXY_STOCK(8d5be3a0))(&control.time);
    extensions_queued_control(control, state);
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
    const ControlRouter::Host host = {extensions_modifier, extensions_chord, forward_control, claimed_control};
    control_router.route(event, byte(kInputEnabled) != 0, unmodified(event[0]), normal_controls(), host);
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
