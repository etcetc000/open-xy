/// @file

// Stock Drumline's second page (Drumline.hpp), linked only with a drumline_page
// extension, or for the startup loader. The GUI functions run from the shared
// hooks through drumline_service(); the render wrapper and the page's texts from
// this unit's own hooks (drumline_hooks.s). The page and its processor are the
// active extension's (sdk_extension_parts). While there is none, Drumline is
// stock's and what pads and steps hold for a page is left as it is.
#include "Drumline.hpp"
#include "ExtensionRecord.hpp"
#include "Stock.hpp"
#include "LockHandles.hpp"

/// Local name for `__INT32_TYPE__` in the optional second Drumline page.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in the optional second Drumline page.
using opxy::u32;
/// Local name for `__UINT8_TYPE__` in the optional second Drumline page.
using opxy::u8;
using namespace opxy::platform;

extern "C" {
u32 sdk_dbox_render(unsigned char* self, i32* out, const i32* region, const i32* parameters) __asm__("sdk_dbox_render");
void sdk_drumline_page(unsigned char* page) __asm__("sdk_drumline_page");
const void* sdk_drumline_service() __asm__("sdk_drumline_service");
}

namespace {
/// @brief The active extension's page. Call it only for a track that is_drumline.
/// @return Its table.
const DrumlinePage& page_of() { return *sdk_extension_parts.page; }

/// @brief Track object during the optional second Drumline page.
/// @param track Zero-based stock track index.
/// @return Track object in the representation used by the optional second Drumline page.
u32 track_object(u32 track) { return stock<u32(u32)>(OPXY_STOCK(8d587708))(track); }
/// @brief A track's pad record in slot 0..23 (8d58926c finds slot key of a Drumline track).
/// @param track Zero-based stock track index.
/// @param slot Slot within the owning table.
/// @return Borrowed pointer, null if no matching record is available.
unsigned char* pad_slot(u32 track, u32 slot) {
    return slot < kDrumlinePads ? at<unsigned char>(track_object(track) + kDrumlineRecords + slot * kDrumlineRecordBytes)
                                : nullptr;
}
/// @brief Test whether a track is stock's Drumline and has a second page.
/// @param t Zero-based stock track index.
/// @return False while no active extension has a page.
bool is_drumline(u32 t) { return sdk_extension_parts.page && t < kTracks && track_engine(t) == kDrumlineEngine; }
// The key stock's editor edits and its dbox page shows (Stock.hpp): the key it
// holds for editing, else the track's last played key. Page 2 shows and locks
// the same, as stock's page 1 does.
/// @brief The key stock's editor edits and its dbox page shows (Stock.hpp): the key it holds for editing,
///     else the track's last played key.
/// @param track Zero-based stock track index.
/// @return Key selected for this operation.
u32 edit_key(u32 track) {
    const u32 held = drum_held_key();
    return held < 128 ? held : drum_played_key(track);
}
/// @brief A pad record's choices (a send's its 3-bit code), and its send pair.
/// @param record Current registration or serialized entry.
/// @param choices Live choices used by the optional second Drumline page.
void pad_choices(const unsigned char* record, opxy::drumline::Choices& choices) {
    const DrumlinePage& page = page_of();
    drumline_unpack(page, record ? drumline_codes_of(page, *reinterpret_cast<const u32*>(record)) : 0, choices);
}
/// @brief Check the tagged condition for the optional second Drumline page.
/// @param record Current registration or serialized entry.
/// @return Whether the tagged check succeeded.
bool tagged(const unsigned char* record) {
    return record && *reinterpret_cast<const u32*>(record) >> kDrumlineCodeBits == page_of().tag;
}
/// @brief Resolve pad pair for the optional second Drumline page.
/// @param record Current registration or serialized entry.
/// @param choices Read-only choices borrowed for this call.
/// @return Pad pair in the representation used by the optional second Drumline page.
u32 pad_pair(const unsigned char* record, const opxy::drumline::Choices& choices) {
    return drumline_pair(page_of(), record, tagged(record), choices);
}

/// Each track's page: false the first (stock's), true the second.
bool second[kTracks];

/// @brief A turn's detents, bounded as the per-key editor bounds them (sdk_drum_edit).
/// @param event Incoming event borrowed until return.
/// @return Detents in the representation used by the optional second Drumline page.
i32 detents(const u32* event) {
    i32 delta = static_cast<i32>(event[1]);
    return delta > 127 ? 127 : delta < -127 ? -127 : delta;
}
/// @brief A choice moved delta detents within its parameter's choices.
/// @param p Read-only drumline page parameter borrowed for this call.
/// @param choice Index into the declared choices.
/// @param delta Signed change relative to the preceding update.
/// @return Moved in the representation used by the optional second Drumline page.
u32 moved(const DrumlinePageParameter& p, u32 choice, i32 delta) {
    return static_cast<u32>(drum_lock_clamp(static_cast<i32>(choice) + delta, 0, static_cast<i32>(p.count) - 1));
}

/// @brief A percent, 0..100, as text in text (4 characters), without a divide.
/// @param text Character input for this operation.
/// @param n Input to the current conversion.
/// @return Pointer into the storage used for the optional second Drumline page.
const char* percent_text(char* text, u32 n) {
    u32 i = 0;
    if (n >= 100) {
        text[i++] = '1';
        text[i++] = '0';
        text[i++] = '0';
    } else {
        const u32 tens = (n * 205) >> 11;   // n / 10, exact below 1029
        if (tens) text[i++] = static_cast<char>('0' + tens);
        text[i++] = static_cast<char>('0' + n - tens * 10);
    }
    text[i] = 0;
    return text;
}

// 8c0b147a on page 2, no step held: an unshifted encoder edits its parameter of
// the key stock passes (the key it edits, edit_key), one choice a detent, a send
// TRK or 0..100, (speed + 1) a detent (drum_send_turn), its first edit making an
// old code an amount; stock's republication as its editor does it. An encoder past the page's parameters does
// nothing. Shift's encoders (4..7) are stock's TYPE, RANDOM, PAN, VOLUME on
// either page.
/// @brief Edit the current record for the optional second Drumline page.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param control Physical or mapped control being edited.
/// @param event Incoming event borrowed until return.
/// @return False if `track >= kTracks || control >= opxy::page_controls || !second[track]` or a subsequent
///     check fails.
bool edit(u32 track, u32 key, u32 control, const u32* event) {
    if (track >= kTracks || control >= opxy::page_controls || !second[track]) return false;
    const DrumlinePage& page = page_of();
    unsigned char* record = static_cast<unsigned char*>(pad_region(track, key));
    if (!record || !event || control >= page.count) return true;
    u32* word = reinterpret_cast<u32*>(record);
    opxy::drumline::Choices choices;
    drumline_unpack(page, drumline_codes_of(page, *word), choices);
    const DrumlinePageParameter& p = page.parameters[control];
    if (drumline_send(p)) {
        const u32 send = drumline_send_of(p), now = drum_send_index(pad_pair(record, choices), send);
        const u32 next = drum_send_turn(now, drum_send_steps(detents(event), static_cast<i32>(event[2])));
        if (next == now) return true;
        // A pad without the tag held stale bytes at most: the code it gets wins.
        choices.choice[control] = static_cast<u8>(drum_send_store_index(record, send, next));
    } else {
        const u32 next = moved(p, choices.choice[control], detents(event));
        if (next == choices.choice[control]) return true;
        choices.choice[control] = static_cast<u8>(next);
    }
    *word = drumline_word(page, drumline_pack(page, choices));
    stock<void()>(OPXY_STOCK(8d585ee8))();
    stock<void(u32)>(OPXY_STOCK(8d4d5f18))(key);
    return true;
}

/// @brief Press the current record for the optional second Drumline page.
/// @param track Zero-based stock track index.
/// @param encoder Physical control position before parameter remapping.
void press(u32 track, u32 encoder) {
    if (track < kTracks && encoder < opxy::page_controls) second[track] = !second[track];
}

/// @brief The held step's choices and send pair of the key stock edits: the pad's, each locked one in its
///     place.
/// @param track Zero-based stock track index.
/// @param record Current registration or serialized entry.
/// @param choices Live choices used by the optional second Drumline page.
/// @param pair Related values processed together.
void held_choices(u32 track, const unsigned char* record, opxy::drumline::Choices& choices, u32& pair) {
    const DrumlinePage& page = page_of();
    pad_choices(record, choices);
    pair = pad_pair(record, choices);
    const u32 key = edit_key(track);
    for (u32 i = 0; i < page.count; ++i) {
        i32 value = 0;
        u32 choice, index;
        if (!step_locks::held_value(track, key, drumline_pool_field(i), value)) continue;
        if (drumline_send(page.parameters[i])) {
            if (drum_send_lock_index(value, index)) pair = drum_send_with(pair, drumline_send_of(page.parameters[i]), index);
        } else if (drumline_lock_choice(page.parameters[i], value, choice)) {
            choices.choice[i] = static_cast<u8>(choice);
        }
    }
}

// 8c0b15aa with a step held, an unshifted encoder on page 2: the step's lock of
// that parameter for the key stock edits, a choice a detent from what the step
// plays, in the handles' pool. Turned back to the key's own choice it is
// unlocked. Page 1 is stock's.
/// @brief 8c0b15aa with a step held, an unshifted encoder on page 2: the step's lock of that parameter for
///     the key stock edits, a choice a detent from what the step plays, in the handles' pool.
/// @param track Zero-based stock track index.
/// @param position Offset in the current sequence.
/// @param event Incoming event borrowed until return.
/// @return False if `track >= kTracks || position >= opxy::page_controls || !second[track]` or a subsequent
///     check fails.
bool lock(u32 track, u32 position, const u32* event) {
    if (track >= kTracks || position >= opxy::page_controls || !second[track]) return false;
    const DrumlinePage& page = page_of();
    if (!event || position >= page.count) return true;
    const u32 key = edit_key(track), field = drumline_pool_field(position);
    const DrumlinePageParameter& p = page.parameters[position];
    opxy::drumline::Choices own;
    const unsigned char* record = static_cast<const unsigned char*>(pad_region(track, key));
    pad_choices(record, own);
    i32 value = 0;
    if (drumline_send(p)) {
        // A send locks its index in a kit's lock form (DrumLocks.hpp), a percent
        // a detent from what the step plays; back at the key's own it is unlocked.
        const u32 mine = drum_send_index(pad_pair(record, own), drumline_send_of(p));
        u32 now = mine;
        if (step_locks::held_value(track, key, field, value)) drum_send_lock_index(value, now);
        const u32 next = drum_send_turn(now, drum_send_steps(detents(event), static_cast<i32>(event[2])));
        if (next != now) step_locks::held_set(track, key, field, next != mine, drum_send_lock_of(next));
        return true;
    }
    u32 now = own.choice[position];
    const bool locked = step_locks::held_value(track, key, field, value) && drumline_lock_choice(p, value, now);
    const u32 next = moved(p, now, detents(event));
    if (next == now && locked) return true;
    const bool keep = next != own.choice[position];
    if (keep || locked) step_locks::held_set(track, key, field, keep, static_cast<i32>(next) + 1);
    return true;
}

/// @brief 8d5ad776: every publication of a Drumline pad carries its choices; a note's with its step's locks
///     for its key.
/// @param track Zero-based stock track index.
/// @param slot Slot within the owning table.
/// @param payload Borrowed message contents.
/// @param handle Token identifying a retained record.
/// @param key Key associated with the event.
void publish(u32 track, u32 slot, i32* payload, u32 handle, u32 key) {
    const unsigned char* record = pad_slot(track, slot);
    if (!record || !payload) return;
    const DrumlinePage& page = page_of();
    opxy::drumline::Choices choices;
    pad_choices(record, choices);
    u32 pair = pad_pair(record, choices);
    if (handle) {
        i32 values[step_locks::kFields];
        const u32 mask = step_locks::handle_fields(handle, key, values);
        drumline_lock_choices(page, mask, values, choices, pair);
    }
    drumline_carry(payload, pair, drumline_pack(page, choices), drumline_own_low(page));
}

/// Per stock dbox voice: its payload from its first block, its choices, send pair and whether the processor
///     runs, and the processor's state.
struct Voice {
    /// Fixed storage for payload in the optional second Drumline page.
    i32 payload[8];
    /// Retained pair for the optional second Drumline page.
    u32 pair;
    /// Retained choices for the optional second Drumline page.
    opxy::drumline::Choices choices;
    /// Whether the page was active at its first block: until then the voice is stock's to its end.
    bool taken;
    /// Tracks whether processed applies during the optional second Drumline page.
    bool processed;
    /// Bookkeeping retained between invocations.
    opxy::drumline::Voice state;
};
/// Fixed storage for voices in the optional second Drumline page.
Voice voices[kDboxVoices];
/// The dbox object's block count: 0 from its note's start (8d513c0e) until its first block counts it
///     (11a06fa6, 11a0748a).
const u32 kBlockCount = 0x30;
// The dbox page's nodes (8d531040..8d53118a): the four value texts, the four
// titles, and the six play-mode icons (8d53101e..8d531038), each shown while
// its byte +0x5c is set.
const u32 kValueNodes = 0x44, /**< Profile layout value for value nodes in the optional second Drumline page. */
    kTitleNodes = 0x54, /**< Profile layout value for title nodes in the optional second Drumline page. */
    kModeIconNodes = 0x6c, /**< Profile layout value for mode icon nodes in the optional second Drumline page. */
    kModeIcons = 6, /**< Profile constant for mode icons in the optional second Drumline page. */
    kNodeShown = 0x5c; /**< Profile layout value for node shown in the optional second Drumline page. */

/// Retained service for the optional second Drumline page.
const Drumline service = {is_drumline, edit, press, publish, lock};
}

/// @brief Resolve the extension supplying the additional Drumline controls.
/// @return Pointer into the storage used for the optional second Drumline page.
const void* sdk_drumline_service() { return &service; }

// The drum renderer's call of a stock dbox voice's render (8d51b55a, through
// sdk_dbox_methods): stock's render 11a06d28 with the voice's payload as its
// first block found it, so every per-hit value stays with its hit; then the
// extension's processor on the voice's mono block, after stock's level and
// envelope and before the renderer pans it, while one of its own parameters is
// off its default. The send hooks read the send pair kept here. Audio role.
/// @brief Render the current drum voice through the firmware adapter.
/// @param self Byte range for self.
/// @param out Caller-owned destination.
/// @param region Playback bounds for the assigned sample.
/// @param parameters Borrowed parameters for this call.
/// @return Value of `result` on completion.
u32 sdk_dbox_render(unsigned char* self, i32* out, const i32* region, const i32* parameters) {
    typedef u32 Render(unsigned char*, i32*, const i32*, const i32*);
    const DrumlinePage* const active = sdk_extension_parts.page;
    if (!active) return stock_whole<Render, 0x11a06d28>()(self, out, region, parameters);
    const u32 index = dbox_index(static_cast<u32>(reinterpret_cast<Address>(self)));
    if (index >= kDboxVoices || !region) {
        if (index < kDboxVoices) sdk_drum_send_dbox[index] = 0;
        return stock_whole<Render, 0x11a06d28>()(self, out, region, parameters);
    }
    Voice& v = voices[index];
    const DrumlinePage& page = *active;
    const opxy::drumline::Processor* processor = page.processor;
    if (!*reinterpret_cast<const u32*>(self + kBlockCount)) {
        v.taken = true;
        for (u32 i = 0; i < 8; ++i) v.payload[i] = region[i];
        v.pair = drum_send_carried(v.payload);
        drumline_unpack(page, drumline_carried(v.payload, drumline_own_low(page)), v.choices);
        drumline_send_choices(page, v.pair, v.choices);
        v.processed = processor && drumline_processed(page, v.choices);
        for (u32 i = 0; i < opxy::drumline::voice_words; ++i) v.state.word[i] = 0;
        if (v.processed && processor->start) processor->start(v.state, v.choices);
    }
    if (!v.taken) return stock_whole<Render, 0x11a06d28>()(self, out, region, parameters);
    sdk_drum_send_dbox[index] = static_cast<opxy::u16>(v.pair);
    const u32 result = stock_whole<Render, 0x11a06d28>()(self, out, v.payload, parameters);
    if (v.processed && processor->process) processor->process(v.state, v.choices, out);
    return result;
}

/// The method table sdk_dbox_render_select gives a dbox voice: stock calls +12.
typedef u32 (*DboxRender)(unsigned char*, i32*, const i32*, const i32*);
extern "C" {
/// @return Linker-supplied address for the optional second Drumline page.
extern const DboxRender sdk_dbox_methods[4] __asm__("sdk_dbox_methods");
/// Fixed storage for SDK dbox methods in the optional second Drumline page.
const DboxRender sdk_dbox_methods[4] = {nullptr, nullptr, nullptr, sdk_dbox_render};
}

// 8d531192: both of stock's dbox page branches end here (the Shift branch
// 8d530fb8..8d531190 falls through; the unshifted one, 8d531268..8d5314e2,
// jumps back), each having set the four titles (nodes at page + 0x54..0x60) and
// values (+0x44..0x50); the play-mode icons are the six nodes at +0x6c..0x80,
// shown by the byte +0x5c. Unshifted on page 2 the page's titles and values
// replace stock's (with a step held, as that step plays them; blank past its
// parameters) and the icons hide (stock sets them again on its next pass). Shift
// and page 1 are stock's.
/// @brief Bind the stock kit controller to its optional second page.
/// @param node Retained artwork element.
void sdk_drumline_page(unsigned char* node) {
    const u32 track = byte(kSelectedTrack);
    if (!node || !drumline_track(track) || !second[track] || shift_held()) return;
    const unsigned char* record = static_cast<const unsigned char*>(pad_region(track, edit_key(track)));
    if (!record) return;
    const DrumlinePage& page = page_of();
    opxy::drumline::Choices choices;
    u32 pair;
    if (step_locks::step_held()) held_choices(track, record, choices, pair);
    else {
        pad_choices(record, choices);
        pair = pad_pair(record, choices);
    }
    for (u32 i = 0; i < kModeIcons; ++i)
        if (const u32 icon = *reinterpret_cast<const u32*>(node + kModeIconNodes + 4 * i)) at<unsigned char>(icon)[kNodeShown] = 0;
    for (u32 i = 0; i < 4; ++i) {
        void* value = at<void>(*reinterpret_cast<const u32*>(node + kValueNodes + 4 * i));
        void* title = at<void>(*reinterpret_cast<const u32*>(node + kTitleNodes + 4 * i));
        const bool shown = i < page.count;
        set_text(title, shown ? page.parameters[i].label : "");
        if (shown && drumline_send(page.parameters[i])) {
            // A send: TRK or its percent, 0..100.
            char text[4];
            const i32 at = drum_send_percent(drum_send_index(pair, drumline_send_of(page.parameters[i])));
            set_text(value, at < 0 ? "TRK" : percent_text(text, static_cast<u32>(at)));
            continue;
        }
        set_text(value, shown ? page.parameters[i].choices[choices.choice[i]] : "");
    }
}
