// Exact 1.2.1 call replacements. Each forwards the original C ABI unchanged.
// Recovery calls the pattern editor, never the live/audio note dispatcher.
#include "../extension_runtime.hpp"
#include "../extension_controls.hpp"
#include "note_container.hpp"
#include "stock_string.hpp"
#include "stock.hpp"
#include "synth_controls.hpp"

extern "C" {
#ifndef OPXY_PLAIN_EXTENSIONS
void sdk_live_input_gui_tick() __asm__("sdk_live_input_gui_tick");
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
}

namespace opxy { namespace platform {
namespace {
const u32 kController = 0x860c6adc;
const u32 kRecorder = 0x860c072c;
const u32 kProject = 0x840a0524;
const u32 kRecordHeld = kPlaying + 3;  // byte: Record held
const u32 kInputEnabled = 0x08023c48;
#ifndef OPXY_PLAIN_EXTENSIONS
const u32 kMotion = 0x08037ba0;
#endif
using Wide = __UINT64_TYPE__;
// Only the normal live-input call establishes this scope. Sequencer playback
// calls the broad dispatcher directly and cannot become a history event.
struct LiveInput { u32 track, pitch, velocity, flags; bool active; };
LiveInput live_input;

using PatternNote = notes::Note;  // Stock copies the first eleven payload bytes.

// No other key and no Shift held. Press dispatch precedes insertion into
// stock's held-key list, so a chord keeps stock behavior.
bool unmodified(u32 key) {
    if (shift_held()) return false;
    for (u32 other = 0; other < 56; ++other)
        if (other != key && stock<u32(u32)>(0x8d5b7d7c)(other)) return false;
    return true;
}
}

#ifndef OPXY_PLAIN_EXTENSIONS
extensions::Motion extension_motion() {
    extensions::Motion motion = {};
    const volatile i16* axes = at<const volatile i16>(kMotion);
    motion.x = axes[0]; motion.y = axes[1]; motion.z = axes[2];
    stock<void(extensions::Time*)>(0x8d5be3a0)(&motion.time);
    motion.valid = motion.x || motion.y || motion.z;
    return motion;
}

#endif
TrackPattern extension_pattern(u32 track) {
    TrackPattern p = {};
    if (!word(kProject) || track >= 8) return p;
    p.pattern = stock<u32(u32)>(0x8d586014)(track);
    if (!p.pattern) return p;
    p.length = 480u * stock<u32(u32)>(0x8d586800)(track);
    p.scale = stock<u32(u32)>(0x8d586b50)(track);
    p.editable = p.length != 0 && p.scale < 16;
    return p;
}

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
    c.quantization = stock<u32(u32)>(0x8d586c8c)(c.track);
    c.editable = p.editable;
    // The other recorder modes are step/sample workflows, not live notes.
    c.recordable = c.editable && !byte(kRecorder) && !byte(kRecorder + 1);
    return c;
}

i32 extension_position(u32 track) {
    i32 position = stock<i32(u32, u32)>(0x8d592a94)(kController, track);
    const i32 length = 480 * stock<i32(u32)>(0x8d586800)(track);
    // Match the ordinary recorder's pickup around pattern zero.
    if (position > length - 240) position -= length;
    return position;
}
u32 extension_scaled_delta(u32 track, u32 delta) {
    return stock<u32(u32, u32)>(0x8d5950e0)(track, delta << 8);
}
bool extension_record_held() { return byte(kRecordHeld) != 0; }

i32 extension_collision_radius(u32 track) {
    const u32 scale = stock<u32(u32)>(0x8d586b50)(track);
    if (scale >= 16) return -1;
    const u32 numerator = word(0x840a36e0 + scale * 8);
    const u32 denominator = word(0x840a36e4 + scale * 8);
    if (!denominator) return -1;
    return 180u * numerator / denominator;
}

u32 extension_write(u32 track, const RecordedNote* notes, u32 count, bool replace) {
    if (!notes || !count || count > 120 || track >= 8) return 0;
    auto* container = stock<unsigned char*(u32, u32)>(0x8d5875c8)(track, 0);
    if (!container || (!replace && *reinterpret_cast<const i16*>(container + 0x786) >= 120)) return 0;
    auto& list = *reinterpret_cast<notes::Container*>(container);
    if (replace && !notes::clearable(list)) return 0;
    const i32 radius = extension_collision_radius(track);
    if (radius < 0) return 0;
    // Start one stock undo transaction before changing any notes. This reset
    // only clears the previous note-undo identity; it does not move transport.
    stock<void(u32)>(0x8d591930)(kController);
    stock<void(u32, u32)>(0x8d593c18)(kController, track);
    // Replacing clears the track's notes first, inside the same undo transaction.
    if (replace && !notes::clear(list)) return 0;
    u32 written = 0;
    for (u32 i = 0; i < count; ++i) {
        const RecordedNote& note = notes[i];
        const PatternNote payload = {note.position, note.length, note.pitch, note.velocity, 0, 0};
        const Wide result = stock<Wide(void*, const PatternNote*, i32)>(0x8d58f24c)(container, &payload, radius);
        if (static_cast<i16>(result >> 32) < 0) break;
        ++written;
    }
    if (written || replace) stock<void(u32)>(0x8d587668)(track);  // A cleared pattern is a change too.
    return written;
}
void extension_notify(const char* text) {
    stock<void(const char*, u32, u32, u32)>(0x8d549168)(text, 1, 0, 0x3f000000u);
}
}}

using namespace opxy;
using namespace opxy::platform;

void sdk_extensions_controller_update(u32 controller, u32 elapsed) {
    extensions_sync();
    stock<void(u32, u32)>(0x8d5986b8)(controller, elapsed);
#ifdef OPXY_PLAIN_EXTENSIONS
    extensions_sync();
#else
    extensions_motion();
    sdk_live_input_gui_tick();
#endif
}
void sdk_extensions_recorder_tick(u32 state, u32 delta) {
    extensions_recording_tick(delta);
    stock<void(u32, u32)>(0x8d590b0a)(state, delta);
}
void sdk_extensions_stop(u32 controller) {
    stock<void(u32)>(0x8d591964)(controller);
    // Observe Stop even when an external Stop/Start pair arrives in one update.
    // Both stock playing flags are already clear at this call site.
    extensions_sync();
}
void sdk_extensions_live_note_on(u32 controller, u32 track, u32 note, u32 a3, u32 a4,
                        u32 velocity, u32 a6, u32 a7, u32 low, u32 high, u32 flags,
                        const void* event) {
    if (sdk_control_activity) sdk_control_activity(track, note, velocity, true);
    extensions_input_activity(track, note, velocity, true);
    const LiveInput previous = live_input;
    live_input = {track, note, velocity, flags, true};
    stock<void(u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,u32,const void*)>(0x8d595738)
        (controller,track,note,a3,a4,velocity,a6,a7,low,high,flags,event);
    live_input = previous;
}
void sdk_extensions_note_accepted(u32 track, u32 note) {
    stock<void(u32,u32)>(0x8d5b7d54)(track, note);
    // This call follows stock's acceptance/capacity checks, immediately before
    // its record-arm gate. Apply its ordinary-recording gates without arming it.
    if (live_input.active && live_input.track == track && live_input.pitch == note &&
        (live_input.flags & 1) && !stock<u32()>(0x8d5b7e34)())
        extensions_recordable_note_on(track, note, live_input.velocity);
}
void sdk_extensions_live_note_off(u32 controller, u32 track, u32 note, u32 a3, u32 flags,
                         const void* event) {
    if (sdk_control_activity) sdk_control_activity(track, note, 0, false);
    extensions_selected_note_off(track, note);
    stock<void(u32,u32,u32,u32,u32,const void*)>(0x8d595420)(controller,track,note,a3,flags,event);
}
namespace {
ControlRouter control_router;
void forward_control(const u32* event) {
    extensions_sync();
    extensions::Control control = {event[0], event[1] != 0, false, unmodified(event[0]), 0};
    const bool was_held = extension_record_held();
    const bool enabled = byte(kInputEnabled) != 0;
    // The clock writes a full 64-bit microsecond value through its argument.
    stock<void(extensions::Time*)>(0x8d5be3a0)(&control.time);
    stock<void(const u32*)>(0x8c0b5d58)(event);
    // Stock records Record's held state; other keys are accepted while input is enabled.
    control.accepted = enabled && (control.key != extensions::keys::record ||
        (control.pressed ? extension_record_held() : was_held && !extension_record_held()));
    extensions_queued_control(control);
}
void claimed_control(const u32* event, u32 modifier, bool enabled) {
    extensions_sync();
    extensions::Control control(event[0], event[1] != 0, enabled, false, 0, modifier);
    stock<void(extensions::Time*)>(0x8d5be3a0)(&control.time);
    extensions_queued_control(control);
}
bool normal_controls() {
    switch (word(kScreen)) {
        case 0: case 1: case 5: case 7: case 13: case 40: case 41: return true;
        default: return false;
    }
}
}
void sdk_extensions_key(const u32* event) {
    const ControlRouter::Host host = {extensions_modifier, extensions_chord, forward_control, claimed_control};
    control_router.route(event, byte(kInputEnabled) != 0, unmodified(event[0]), normal_controls(), host);
}
u32 sdk_extensions_key_queue(const u32* event) {
    sdk_extensions_key(event);
    // The authenticated span includes stock's following R0 = queue address.
    // A 12-byte span admits CALL.A across the module's relative-call range.
    return 0x08023c78;
}

extern "C" opxy::u32 sdk_name_editor_key(void*, opxy::u32, opxy::u32)
    __asm__("sdk_name_editor_key");
extern "C" opxy::u32 sdk_project_name_editor_key(void*, opxy::u32)
    __asm__("sdk_project_name_editor_key");

extern "C" void sdk_name_editor_render(void*, const void*) __asm__("sdk_name_editor_render");

namespace opxy { namespace platform {
namespace {
using registry::StockString;
using namespace extensions;

constexpr u32 light_gray_click = 12, white_click = 13;
constexpr u32 rtc_time = 0x08010e88;  // Stock local struct tm used for log filenames.

const char* rolled_text;
const void* hinted_name_field;

char* string_data(StockString& text) {
    return text.capacity < 16 ? text.text : *reinterpret_cast<char* const*>(text.text);
}

struct NameFieldUpdate {
    u8 active;
    u8 unchanged;
    u32 cursor;
    const char* text;
};

NameDate name_date() {
    const auto* time = at<const volatile i32>(rtc_time);
    const i32 day = time[3], month = time[4], year = time[5];
    if (year < 100 || year > 199 || month < 0 || month > 11 || day < 1 || day > 31) return {};
    return {u32(year + 1900), u32(month + 1), u32(day)};
}

bool valid_draft(const NameDraft& draft, u32 limit) {
    if (!draft.length || draft.length > limit || draft.length > name_capacity ||
        draft.text[draft.length]) return false;
    for (u32 i = 0; i < draft.length; ++i) {
        const char c = draft.text[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '#') continue;
        return false;
    }
    return true;
}

bool suggest_name(char* editor, u32 key, NameTarget target) {
    if (key != white_click && key != light_gray_click) return false;
    if (!*reinterpret_cast<const u8*>(editor + 0x40) || !unmodified(key)) return false;
    auto* text = reinterpret_cast<StockString*>(editor + 4);
    char* current = string_data(*text);
    if (!current) return false;
    Time time = 0;
    stock<void(Time*)>(0x8d5be3a0)(&time);
    const NameRequest request{target, key == white_click ? NameCommand::suggest : NameCommand::toggle_date,
                              current, name_date(), u32(time)};
    const NameDraft draft = extensions_name_editor_command(request);
    const u32 capacity = text->capacity;
    const bool accepted = valid_draft(draft, *reinterpret_cast<const u32*>(editor + 0x44)) &&
                          draft.length <= capacity;
    if (accepted) {
        // The editor already owns room for this draft. Copy from byte zero
        // through the terminator and leave the cancel snapshot at +0x20 alone.
        for (u32 i = 0; i <= draft.length; ++i) current[i] = draft.text[i];
        text->length = draft.length;
        rolled_text = current;
        *reinterpret_cast<u32*>(editor + 0x3c) = draft.length;
        stock<void(void*)>(0x8c095198)(editor);
    }
    if (request.command != NameCommand::toggle_date) return false;
    if (accepted && draft.feedback == NameFeedback::date_on) extension_notify("date on");
    if (accepted && draft.feedback == NameFeedback::date_off) extension_notify("date off");
    if (draft.feedback == NameFeedback::date_unavailable) extension_notify("set device date");
    return accepted || draft.feedback == NameFeedback::date_unavailable;
}
}
}}

extern "C" opxy::u32 sdk_name_editor_key(void* editor, opxy::u32 key, opxy::u32 sample) {
    using namespace opxy::platform;
    if (suggest_name(static_cast<char*>(editor), key, sample ? NameTarget::sample : NameTarget::project)) return 1;
    return stock<opxy::u32(void*, opxy::u32)>(0x8c095568)(editor, key);
}

extern "C" opxy::u32 sdk_project_name_editor_key(void* editor, opxy::u32 key) {
    return sdk_name_editor_key(editor, key, 0);
}

extern "C" void sdk_name_editor_render(void* field, const void* update) {
    using namespace opxy::platform;
    stock<void(void*, const void*)>(0x8d56cfa0)(field, update);
    const auto& view = *static_cast<const NameFieldUpdate*>(update);
    if (view.active) {
        if (hinted_name_field != field) {
            hinted_name_field = field;
            stock<void(const char*, u32, u32, u32)>(0x8d549168)("WHITE: ROLL   GRAY: DATE ON/OFF", 1, 0,
                                                                 0x40400000u);
        }
    } else if (hinted_name_field == field) {
        hinted_name_field = nullptr;
    }
    if (!rolled_text || view.text != rolled_text) return;
    if (!view.active) { rolled_text = nullptr; return; }
    if (view.cursor > 1 || !rolled_text[0] || !rolled_text[1]) return;
    // Stock's final width pass may replace the whole label with a suffix
    // even while its caret is at the left. Keep the start visible there.
    auto* label = *reinterpret_cast<char**>(static_cast<char*>(field) + 0x14);
    if (!label) return;
    auto& label_text = *reinterpret_cast<opxy::platform::registry::StockString*>(label + 0x70);
    const char* shown = string_data(label_text);
    if (!shown) return;
    const char* suffix = rolled_text + 1;
    while (*shown && *shown == *suffix) { ++shown; ++suffix; }
    if (*shown == *suffix) set_text(label, rolled_text);
}
