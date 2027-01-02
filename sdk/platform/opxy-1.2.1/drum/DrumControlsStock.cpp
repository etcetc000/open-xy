#ifdef OPXY_PANEL
#include "PerformanceRuntime.hpp"
#endif
/// @file

// Stock OS 1.2.1 drum-page encoder and key bridge. Each hook replaces a CALL
// to the function it forwards to, so stock calls it with the ordinary C ABI;
// the press and key hooks arrive through drum_page.s and sample_hooks.s.
// Machine policy is in the generated sample callbacks.
#include "SampleMachines.hpp"
#include "DrumMachines.hpp"
#include "KeyboardOctaves.hpp"
#include "Stock.hpp"
#include "SynthControls.hpp"
#include "StockSample.hpp"
#include "SamplePreview.hpp"
#include "Barrier.hpp"

extern "C" {
/// Check for releases of plain encoder clicks on the active drum page.
void sdk_sample_pad_clicks() __asm__("sdk_sample_pad_clicks");
/// @brief Resolve the stock base for the selected sample engine.
/// @param engine Firmware engine assigned by this layout.
/// @return Stock Drumline alias or the original engine for other pages.
opxy::u32 sdk_sample_drum_alias(opxy::u32) __asm__("sdk_sample_drum_alias");
/// @brief Resolve the instrument associated with the selected drum pad.
/// @return Layout identifier for this selection.
opxy::u32 sdk_sample_pad_key_engine(opxy::u32) __asm__("sdk_sample_pad_key_engine");
/// @brief Retain the source pad's machine settings with the stock clipboard.
/// @return Status returned by the clipboard operation.
opxy::u32 sdk_sample_pad_copy(opxy::u32, opxy::u32) __asm__("sdk_sample_pad_copy");
/// @brief Restore compatible parameter settings on the destination key.
/// @return Status returned by the clipboard operation.
opxy::u32 sdk_sample_pad_paste(opxy::u32, opxy::u32) __asm__("sdk_sample_pad_paste");
/// @brief Offer a paste to the tape's lift (tape/TapeHost.cpp); kit_absent, 0, in a build without a tape.
/// @return Nonzero when the lift is being pasted.
opxy::u32 sdk_tape_lift_paste(opxy::u32, opxy::u32) __asm__("sdk_tape_lift_paste");
/// @brief Tell the tape's lift a pad was copied after it.
/// @return 0.
opxy::u32 sdk_tape_lift_copied() __asm__("sdk_tape_lift_copied");
/// @brief Offer an encoder gesture to the active multisampler page.
/// @return Nonzero if the machine consumed this edit.
opxy::u32 sdk_sample_multi_control(opxy::u32, opxy::u32, const opxy::u32*, opxy::u32) __asm__("sdk_sample_multi_control");
/// @brief Offer an encoder gesture to the active multisampler page.
/// @return Whether the gesture was handled by this path.
opxy::u32 sdk_sample_multi_press(const opxy::u32*, opxy::u32, opxy::u32) __asm__("sdk_sample_multi_press");
/// @brief Resolve the stock base for the selected sample engine.
/// @param engine Firmware engine assigned by this layout.
/// @return Stock page identifier used to route the sampler UI.
opxy::u32 sdk_sample_alias(opxy::u32) __asm__("sdk_sample_alias");
/// @brief Deliver a pad edit to the machine holding this sample.
/// @param raw Representation supplied by the stock adapter.
/// @param index Zero-based position in the selected table.
/// @param direction Sign of the requested movement.
/// @param engine Firmware engine assigned by this layout.
/// @return Nonzero if the machine consumed this edit.
opxy::u32 sdk_sample_edit(void*, opxy::u32, opxy::i32, opxy::u32) __asm__("sdk_sample_edit");
/// @brief Resolve the machine currently shown on the sampler page.
/// @return Layout identifier for this selection.
opxy::u32 sdk_sample_ui_engine(opxy::u32) __asm__("sdk_sample_ui_engine");
/// @brief Decide whether a machine should receive the current press.
/// @return Engine or stock alias to receive the press, kNoEngine if unavailable.
opxy::u32 sdk_sample_press_engine_owned(opxy::u32, opxy::u32) __asm__("sdk_sample_press_engine_owned");
/// @brief Edit the active playback region through its assigned control.
/// @return Nonzero if the machine consumed this edit.
opxy::u32 sdk_sample_region_control(opxy::u32, opxy::u32, const opxy::u32*, opxy::u32) __asm__("sdk_sample_region_control");
/// @brief Offer movement on a sample page to the registered control handler.
/// @return Whether the gesture was handled by this path.
opxy::u32 sdk_sample_page_turn(opxy::u32, opxy::u32, const opxy::u32*) __asm__("sdk_sample_page_turn");
opxy::u32 sdk_sample_page_shift() __asm__("sdk_sample_page_shift");
/// @brief Resolve the owner of a stored sampler parameter.
/// @return Layout identifier for this selection.
opxy::u32 sdk_sample_param_engine(opxy::u32) __asm__("sdk_sample_param_engine");
/// @brief Resolve the underlying engine without machine-specific offsets.
/// @return Layout identifier for this selection.
opxy::u32 sdk_sample_neutral_engine(opxy::u32) __asm__("sdk_sample_neutral_engine");
/// @brief Test whether this page can draw on the selected track.
/// @return Whether the active screen can display this page.
opxy::u32 sdk_screen_visible(opxy::u32) __asm__("sdk_screen_visible");
/// @brief Resolve the sampler page associated with this engine.
/// @return Sample page currently displayed by the active screen.
opxy::u32 sdk_screen_sample_page() __asm__("sdk_screen_sample_page");
opxy::u32 sdk_sample_selected_engine() __asm__("sdk_sample_selected_engine");
/// @brief Select the pitch interpretation for live sample notes.
/// @return Stock pitch handling mode for the selected sample engine.
opxy::u32 sdk_sample_live_pitch_kind(opxy::u32) __asm__("sdk_sample_live_pitch_kind");
/// @brief Resolve a path to its identifier in the stock sample cache.
/// @return Key selected for this operation.
opxy::u32 sdk_sample_key(opxy::u32, opxy::u32) __asm__("sdk_sample_key");
/// @brief Begin a single forward pass over the frozen source interval.
/// @return Result of the corresponding stock slice boundary edit.
opxy::u32 sdk_sample_slice_start(void*, opxy::u32, opxy::u32, opxy::u32, const void*) __asm__("sdk_sample_slice_start");
/// @brief End the audition and release the slice clock.
/// @return Result of the corresponding stock slice boundary edit.
opxy::u32 sdk_sample_slice_stop(void*, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_sample_slice_stop");
/// @brief Determine source frames advanced per audition frame.
/// @return Playback rate for the slice's source region.
opxy::u32 sdk_sample_slice_rate(opxy::u32, opxy::u32) __asm__("sdk_sample_slice_rate");
/// @brief Select the source key used for the next slice tap.
/// @return Key selected for this operation.
opxy::u32 sdk_sample_slice_note_key(opxy::u32, opxy::u32) __asm__("sdk_sample_slice_note_key");
/// @brief Route keyboard taps while the slice clock is active.
/// @return Zero if suppressed, otherwise the stock note routing result.
opxy::u32 sdk_sample_slice_note_route(void*, unsigned char*, unsigned char*, opxy::u32) __asm__("sdk_sample_slice_note_route");
/// @brief Publish the frozen audition parameters to the audio processor.
/// @return Status from the original note sender.
opxy::u32 sdk_sample_slice_send(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_sample_slice_send");
void sdk_sample_slice_receive(void*, const unsigned char*) __asm__("sdk_sample_slice_receive");
void sdk_sample_slice_config(opxy::platform::SamplePreviewRange*, opxy::u32, opxy::u32, const void*) __asm__("sdk_sample_slice_config");
opxy::u32 sdk_sample_slice_clock_rate(opxy::u32, const opxy::platform::SamplePreviewRange*, opxy::u32) __asm__("sdk_sample_slice_clock_rate");
/// @brief Construct a sample voice with the registered playback callbacks.
/// @return Value returned by the stock voice constructor.
opxy::u32 sdk_sample_create_voice(opxy::u32, void**, opxy::u32, opxy::u32) __asm__("sdk_sample_create_voice");
}

namespace {
/// Local name for `__INT32_TYPE__` in selection and editing of individual kit pads.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in selection and editing of individual kit pads.
using opxy::u32;
using namespace opxy::platform;
/// Stock address for not owned in this firmware profile.
const u32 kNotOwned = 0xffffffffu;
/// The project stock's encoder handlers pass to its parameter editor (8c0b15a2).
OPXY_STOCK_AT(kProject, 86bd027c);
/// @brief An owned page-2 engine drawing its own screen: its controls are in the synth control table
///     (tooling/adapters.py), and its page's encoders edit them.
/// @param id Identifier used to resolve the registered entry.
/// @return Borrowed pointer, null if no matching record is available.
const SynthControls* own_controls(u32 id) {
    if (sample_page(id) != 2) return nullptr;
    for (u32 i = 0; i < sdk_synth_control_count; ++i)
        if (sdk_synth_controls[i].engine() == id && !sdk_synth_controls[i].effect) return &sdk_synth_controls[i];
    return nullptr;
}
/// @brief Whether an engine draws its own screen (own_controls), loaded or not.
/// @param id Identifier used to resolve the registered entry.
/// @return Whether its words are its controls, as a synth's.
bool owns_controls(u32 id) { return own_controls(id) || (id < 256 && sdk_drum_possible[id] & kSampleOwn); }
/// Engine that supplied the copied pad.
u32 clipboard_engine = kNoEngine;
// These are separate role-local objects. The stock note packet transports the
// source snapshot from GUI to audio; module globals are not a cross-role bus.
/// These are separate role-local objects.
struct SliceSource {
    u32 serial, /**< Wrapping event counter used to distinguish updates. */
        engine, /**< Firmware machine number in the current selection. */
        track, /**< Stock track index for this operation. */
        key; /**< Key associated with this event. */
    SamplePreviewRange range; /**< Bounds checked before addressing this storage. */
};
/// Source region used while assigning slices.
SliceSource slice_source;
// A stopped source may still have a deferred factory when another source
// starts. Keep each played track/key's snapshot until that note is replaced.
/// A stopped source may still have a deferred factory when another source starts.
volatile SliceSource audio_source[kTracks][128];
// GUI-only context for the synchronous source note-on/off. Musical note
// transforms must not change which sample the slicer auditions. Keeping this
// scoped to the call leaves ordinary keys, sequencing and MIDI routing stock.
/// GUI-only context for the synchronous source note-on/off.
struct SliceNote {
    u32 track, /**< Stock track index for this operation. */
        key; /**< Key associated with this event. */
};
/// Reference to slice note used by selection and editing of individual kit pads.
const SliceNote* slice_note;
/// Audio-role context, valid only during the synchronous stock factory call.
const SliceSource* factory_source;
/// "SLP1", followed by explicit LE words.
const u32 kSliceMagic = 0x31504c53u;
/// Slice words reserved for selection and editing of individual kit pads.
const u32 kSliceWords = 20;
/// Profile constant for slice payload in selection and editing of individual kit pads.
const u32 kSlicePayload = 8 + 4 + 4 * kSliceWords;
/// @brief Copy range during selection and editing of individual kit pads.
/// @param to Live destination used by selection and editing of individual kit pads.
/// @param from Read-only source borrowed for this call.
template <class Destination, class Source> void copy_range(Destination& to, const Source& from) {
    to.begin = from.begin; to.end = from.end; to.frames = from.frames;
    to.processed = from.processed; to.bpm_x10 = from.bpm_x10;
    to.settings = from.settings; to.level = from.level;
    to.pitch_cents = from.pitch_cents; to.track_transpose = from.track_transpose;
    for (u32 i = 0; i < 8; ++i) to.parameters[i] = from.parameters[i];
}
/// @brief Handle put word during selection and editing of individual kit pads.
/// @param bytes Extent in bytes.
/// @param value Source value in the caller's representation.
void put_word(unsigned char* bytes, u32 value) {
    for (u32 i = 0; i < 4; ++i) bytes[i] = static_cast<unsigned char>(value >> (8 * i));
}
/// @brief Resolve get word for selection and editing of individual kit pads.
/// @param bytes Extent in bytes.
/// @return Get word in the representation used by selection and editing of individual kit pads.
u32 get_word(const unsigned char* bytes) {
    u32 value = 0;
    for (u32 i = 0; i < 4; ++i) value |= u32(bytes[i]) << (8 * i);
    return value;
}
/// @brief Encode source during selection and editing of individual kit pads.
/// @param bytes Extent in bytes.
/// @param source Read-only slice source borrowed for this call.
void encode_source(unsigned char* bytes, const SliceSource& source) {
    const SamplePreviewRange& r = source.range;
    const u32 words[kSliceWords] = {source.engine, source.track, source.key,
        r.begin, r.end, r.frames, r.processed, r.bpm_x10, r.settings, r.level,
        u32(r.pitch_cents), u32(r.track_transpose),
        u32(r.parameters[0]), u32(r.parameters[1]), u32(r.parameters[2]), u32(r.parameters[3]),
        u32(r.parameters[4]), u32(r.parameters[5]), u32(r.parameters[6]), u32(r.parameters[7])};
    put_word(bytes, kSliceMagic);
    for (u32 i = 0; i < kSliceWords; ++i) put_word(bytes + 4 + 4 * i, words[i]);
}
/// @brief Decode source during selection and editing of individual kit pads.
/// @param bytes Extent in bytes.
/// @return Computed slice source for this operation.
SliceSource decode_source(const unsigned char* bytes) {
    u32 words[kSliceWords];
    for (u32 i = 0; i < kSliceWords; ++i) words[i] = get_word(bytes + 4 + 4 * i);
    SliceSource source{};
    source.engine = words[0]; source.track = words[1]; source.key = words[2];
    SamplePreviewRange& r = source.range;
    r.begin = words[3]; r.end = words[4]; r.frames = words[5];
    r.processed = words[6]; r.bpm_x10 = words[7]; r.settings = words[8]; r.level = words[9];
    r.pitch_cents = i32(words[10]); r.track_transpose = i32(words[11]);
    for (u32 i = 0; i < 8; ++i) r.parameters[i] = i32(words[12 + i]);
    return source;
}
/// @brief Publish audio source during selection and editing of individual kit pads.
/// @param destination Live slice source used by selection and editing of individual kit pads.
/// @param source Read-only slice source borrowed for this call.
void publish_audio_source(volatile SliceSource& destination, const SliceSource* source) {
    const u32 serial = (destination.serial + 1u) | 1u;
    destination.serial = serial;
    barrier();
    destination.engine = source ? source->engine : kNoEngine;
    if (source) {
        destination.track = source->track; destination.key = source->key;
        copy_range(destination.range, source->range);
    }
    barrier();
    destination.serial = serial + 1u;
}
/// @brief Stock region control: mutation for its own controls, then publication.
/// @param key Key associated with the event.
/// @param control Physical or mapped control being edited.
/// @param event Incoming event borrowed until return.
/// @param fine Fine pitch adjustment relative to the root key.
/// @return Region control in the representation used by selection and editing of individual kit pads.
u32 region_control(u32 key, u32 control, const u32* event, u32 fine) {
    return stock<u32(u32, u32, const u32*, u32)>(OPXY_STOCK(8d4dccd8))(key, control, event, fine);
}
// Publish through pitch with a zero delta: keeps stored tuning and machine
// settings. Stock's fade handler would quantize even a zero delta.
/// @brief Publish through pitch with a zero delta: keeps stored tuning and machine settings.
/// @param key Key associated with the event.
/// @return Publish in the representation used by selection and editing of individual kit pads.
u32 publish(u32 key) {
    const u32 zero[3] = {0, 0, 0};
    return region_control(key, 5, zero, 0);
}
/// @brief The multi editor enumerates canonical pad indices; the region lookup and publisher expect played
///     notes and apply the track octave themselves.
/// @param track Zero-based stock track index.
/// @param pad Drum key selected for this operation.
/// @return Multi note in the representation used by selection and editing of individual kit pads.
u32 multi_note(u32 track, u32 pad) {
    const i32 octave = stock<i32(u32)>(OPXY_STOCK(8d58f65c))(track);
    return stock<u32(u32, i32)>(OPXY_STOCK(8d5b89dc))(pad, octave);
}
}

// 8c0a5e34: the lazy-chop audition. Stock has installed the full source range
// in this pad, but will replace it with cuts while the audition is playing.
/// @brief 8c0a5e34: the lazy-chop audition.
/// @param controller Active controller borrowed from stock.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param velocity Note attack intensity.
/// @param extra Borrowed extra for this call.
/// @return Result of the corresponding stock slice boundary edit.
u32 sdk_sample_slice_start(void* controller, u32 track, u32 key, u32 velocity, const void* extra) {
    const u32 serial = (slice_source.serial + 1u) | 1u;
    slice_source.serial = serial;
    barrier();
    slice_source.engine = kNoEngine;
    slice_source.range = SamplePreviewRange{};
    const u32 engine = track < kTracks ? track_engine(track) : kNoEngine;
    if (sample_page(engine) == 7 && key < 128) {
        if (const void* raw = pad_region(track, key)) {
            const opxy::SampleRegion region = sample_gui_region(raw);
            slice_source.engine = engine;
            slice_source.track = track;
            slice_source.key = key;
            slice_source.range.begin = region.begin;
            slice_source.range.end = region.end;
            slice_source.range.frames = pad_word(raw, pad_record::kFrames);
            sdk_sample_slice_config(&slice_source.range, engine, track, raw);
        }
    }
    barrier();
    slice_source.serial = serial + 1u;
    const SliceNote note{track, key};
    const SliceNote* previous = slice_note;
    slice_note = slice_source.engine != kNoEngine ? &note : nullptr;
    const u32 result = stock<u32(void*, u32, u32, u32, const void*)>(OPXY_STOCK(8d594278))(controller, track, key, velocity, extra);
    slice_note = previous;
    return result;
}

// 8c0a5f48: stopping, completing, switching modes or leaving the slicer all
// stop its audition here. Existing preview voices keep their frozen range.
/// @brief 8c0a5f48: stopping, completing, switching modes or leaving the slicer all stop its audition here.
/// @param controller Active controller borrowed from stock.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param fourth Additional field in the stock calling convention.
/// @return Result of the corresponding stock slice boundary edit.
u32 sdk_sample_slice_stop(void* controller, u32 track, u32 key, u32 fourth) {
    const SliceNote note{track, key};
    const bool owned = track < kTracks && key < 128 && sample_page(track_engine(track)) == 7;
    slice_source.serial |= 1u;
    barrier();
    slice_source.engine = kNoEngine;
    barrier();
    ++slice_source.serial;
    const SliceNote* previous = slice_note;
    slice_note = owned ? &note : nullptr;
    const u32 result = stock<u32(void*, u32, u32, u32)>(OPXY_STOCK(8d5941ac))(controller, track, key, fourth);
    slice_note = previous;
    return result;
}

// 8d595a40 / 8d5955b8: stock transposes non-drum GUI notes before queuing
// note-on/off. Its drum predicate knows only IDs 3/4. Preserve the exact
// source key for an owned slicer audition so audio preview matching and the
// sample lookup use the same pad as the GUI's timestamp conversion.
/// @brief 8d595a40 / 8d5955b8: stock transposes non-drum GUI notes before queuing note-on/off.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @return Key selected for this operation.
u32 sdk_sample_slice_note_key(u32 track, u32 key) {
    if (slice_note && slice_note->track == track && slice_note->key == key) return key;
    return stock<u32(u32, u32)>(OPXY_STOCK(8d58c418))(track, key);
}

// 8d5942cc / 8d5941e2: special keyboard routing can rewrite both argument
// bytes before the transpose step. A source audition belongs to the selected
// sample even in that mode. These callers discard the helper's return value.
/// @brief 8d5942cc / 8d5941e2: special keyboard routing can rewrite both argument bytes before the transpose
///     step.
/// @param controller Active controller borrowed from stock.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param flag Bit or state controlling this operation.
/// @return Zero if suppressed, otherwise the stock note routing result.
u32 sdk_sample_slice_note_route(void* controller, unsigned char* track, unsigned char* key, u32 flag) {
    if (slice_note && track && key && *track == slice_note->track && *key == slice_note->key) return 0;
    return stock<u32(void*, unsigned char*, unsigned char*, u32)>(OPXY_STOCK(8d5940c6))(controller, track, key, flag);
}

// 8c0a5eb0: both arguments are IEEE float bits (file rate, saved pitch ratio).
// Owned source auditions use their frozen machine clock when provided;
// otherwise they play at file rate. Stock pads retain their multiply.
/// @brief 8c0a5eb0: both arguments are IEEE float bits (file rate, saved pitch ratio).
/// @param rate Source frames per second.
/// @param pitch Note or increment provided by the caller.
/// @return Playback rate for the slice's source region.
u32 sdk_sample_slice_rate(u32 rate, u32 pitch) {
    if (slice_source.engine != kNoEngine && !(slice_source.serial & 1u))
        return sdk_sample_slice_clock_rate(slice_source.engine, &slice_source.range, rate);
    return stock<u32(u32, u32)>(0x04021ac0)(rate, pitch);
}

// 8d595aa4: the explicit GUI note path's ordinary eight-byte note message.
// Extend this one packet only while the matching slicer source call is scoped.
// The stock sender copies its payload synchronously, including our snapshot.
/// @brief 8d595aa4: the explicit GUI note path's ordinary eight-byte note message.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param packed Encoded control fields in storage order.
/// @param manual Whether a physical gesture initiated the operation.
/// @param fifth Additional field in the stock calling convention.
/// @return Status from the original note sender.
u32 sdk_sample_slice_send(u32 track, u32 key, u32 packed, u32 manual, u32 fifth) {
    if (!slice_note || slice_note->track != track || slice_note->key != key || !manual ||
        slice_source.engine == kNoEngine || slice_source.track != track || slice_source.key != key ||
        sample_page(slice_source.engine) != 7)
        return stock<u32(u32, u32, u32, u32, u32)>(OPXY_STOCK(8d4dc490))(track, key, packed, manual, fifth);
    unsigned char payload[kSlicePayload];
    payload[0] = static_cast<unsigned char>(track);
    payload[1] = static_cast<unsigned char>(key);
    put_word(payload + 2, packed);
    payload[6] = static_cast<unsigned char>(manual);
    payload[7] = static_cast<unsigned char>(fifth);
    encode_source(payload + 8, slice_source);
    return stock_whole<u32(u32, u32, const void*, u32, u32, u32, u32), 0x11a00ec0>()(
        OPXY_STOCK(841460b4), 0x98u, payload, kSlicePayload, 0, 255, 255);
}

// Runs at the audio message receiver entry, before stock reads the unchanged
// eight-byte note prefix. A normal note on the same key invalidates stale
// eligibility; a sequencer note cannot select it. Retain the snapshot across
// note-off: stock can still create a pending machine after its note release.
// The next matching ordinary manual note-on clears it before stock runs.
/// @brief Runs at the audio message receiver entry, before stock reads the unchanged eight-byte note prefix.
/// @param message Byte range for message.
void sdk_sample_slice_receive(void*, const unsigned char* message) {
    if (!message) return;
    const u32 kind = message[2], size = message[3];
    const unsigned char* payload = message + 4;
    if (kind != 0x98 || size < 8) return;
    const u32 track = payload[0], key = payload[1];
    if (track >= kTracks || key >= 128 || !payload[6]) return;
    volatile SliceSource& destination = audio_source[track][key];
    if (destination.engine != kNoEngine) publish_audio_source(destination, nullptr);
    if (size != kSlicePayload || get_word(payload + 8) != kSliceMagic) return;
    const SliceSource source = decode_source(payload + 8);
    const SampleMachine* machine = sdk_sample_machine(source.engine);
    if (source.track != track || source.key != key || source.engine == kNoEngine ||
        !machine || machine->page != 7 || word(0x11b01d48u + track * 4u) != source.engine ||
        source.range.processed > 1 || source.range.begin >= source.range.end ||
        source.range.end > source.range.frames) return;
    if (source.range.processed && (!machine->slice_clock || source.range.bpm_x10 < 200 ||
        source.range.bpm_x10 > 3000)) return;
    publish_audio_source(destination, &source);
}

// 8d51aeb6: output is the parent voice's machine pointer at +0x94. Its +0x56
// byte is the manual-note flag carried by stock's note message, including a
// pending restart. Sequencer voices never enter the source-preview path.
/// @brief 8d51aeb6: output is the parent voice's machine pointer at +0x94.
/// @param engine Firmware engine assigned by this layout.
/// @param output Caller-owned destination.
/// @param index Zero-based position in the selected table.
/// @param track Zero-based stock track index.
/// @return Value returned by the stock voice constructor.
u32 sdk_sample_create_voice(u32 engine, void** output, u32 index, u32 track) {
    const unsigned char* parent = reinterpret_cast<const unsigned char*>(output) - 0x94;
    const volatile SliceSource* received = track < kTracks && parent[0x50] < 128 ?
        &audio_source[track][parent[0x50]] : nullptr;
    SliceSource source{};
    if (received) {
        source.serial = received->serial;
        barrier();
        source.engine = received->engine;
        source.track = received->track;
        source.key = received->key;
        copy_range(source.range, received->range);
        barrier();
    }
    const bool preview = received && !(source.serial & 1u) && source.serial == received->serial &&
        source.engine == engine && engine != kNoEngine && sample_page(engine) == 7 && source.track == track &&
        parent[0x55] == track && parent[0x50] == source.key && parent[0x56] == 1;
    const SliceSource* previous = factory_source;
    factory_source = preview ? &source : nullptr;
    const u32 result = stock<u32(u32, void**, u32, u32)>(OPXY_STOCK(8d506e92))(engine, output, index, track);
    factory_source = previous;
    return result;
}

/// @brief Audition the original source interval while placing slice boundaries.
/// @param engine Firmware engine assigned by this layout.
/// @param track Zero-based stock track index.
/// @return Borrowed pointer, null if no matching record is available.
const SamplePreviewRange* sdk_sample_slice_preview(u32 engine, u32 track) {
    return factory_source && factory_source->engine == engine && factory_source->track == track ?
        &factory_source->range : nullptr;
}

// 8c0b1316, the recorder's target selection, release and save completion, and
// the sample page's own engine checks ask which engine the track uses. Owned
// sample engines borrow the branch of the stock engine whose payload they take
// (SampleMachines.cpp); the track keeps its real engine. A send track's ID is
// its effect's, which may equal an SDK engine's number: leave it to stock.
/// @brief 8c0b1316, the recorder's target selection, release and save completion, and the sample page's own
///     engine checks ask which engine the track uses.
/// @param track Zero-based stock track index.
/// @return Layout identifier for this selection.
u32 sdk_sample_ui_engine(u32 track) {
    const u32 id = track_engine(track);
    return track < kTracks ? sdk_sample_alias(id) : id;
}

// 8c0b2e68 / 8c0b214e: paired key-down/key-up handlers. The former enables
// stock's held-pad actions; the latter must also recognize the engine so
// releasing the pad clears the overlay. Stock copies the complete pad record
// for both clipboard and slices, retaining the tagged settings word.
// An owned drum kit answers as Drumline (4): stock then keeps its held-pad mode
// (8c0b2068, the overlay flag at controller + 0x2c) for a kit's pads too, so with a
// pad held M1..M4 scramble, copy, paste and reset it (table 0x8400e36c), each
// through the SDK's kit versions where stock's would write Drumline's own
// (DrumSynthesisStock.cpp sdk_drum_pad_scramble, sdk_drum_pad_reset).
/// @brief 8c0b2e68 / 8c0b214e: paired key-down/key-up handlers.
/// @param track Zero-based stock track index.
/// @return Layout identifier for this selection.
u32 sdk_sample_pad_key_engine(u32 track) {
    const u32 id = track_engine(track);
    if (track < kTracks && sdk_drum_machine(id)) return 4;
    return track < kTracks ? sdk_sample_drum_alias(id) : id;
}

// Stock owns the clipboard's complete 128-byte region (including its path),
// canonical destination key, cache refresh and publication. Its fade word is
// machine-specific: never give a stock sampler the SDK's tagged payload, or
// interpret one SDK machine's settings as another's. Both calls are GUI-only.
/// @brief Stock owns the clipboard's complete 128-byte region (including its path), canonical destination
///     key, cache refresh and publication.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @return Status returned by the clipboard operation.
u32 sdk_sample_pad_copy(u32 track, u32 key) {
    const u32 result = stock<u32(u32, u32)>(OPXY_STOCK(8d581f34))(track, key);
    clipboard_engine = result ? track_engine(track) : kNoEngine;
    sdk_tape_lift_copied();
    return result;
}
/// @brief Restore compatible parameter settings on the destination key.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @return Status returned by the clipboard operation.
u32 sdk_sample_pad_paste(u32 track, u32 key) {
    if (sdk_tape_lift_paste(track, key)) return 1;   // a tape lift newer than the pad copied
    u32 (*const paste)(u32, u32) = stock<u32(u32, u32)>(OPXY_STOCK(8d581f90));
    if (track >= kTracks || word(OPXY_STOCK(8409fa2c)) != 4) return paste(track, key);
    u32* const clipboard = at<u32>(OPXY_STOCK(8409fb1c));
    const u32 original = clipboard[pad_record::kFade];
    const u32 engine = track_engine(track);
    const SampleMachine* m = sdk_sample_machine(engine);
    const bool tagged = sample_settings(original).saved;
    if (m && m->page == 7 && m->defaults) {
        if (!tagged || engine != clipboard_engine)
            clipboard[pad_record::kFade] = sample_store_settings(m->defaults());
    } else if (tagged) {
        clipboard[pad_record::kFade] = 0;
    }
    const u32 result = paste(track, key);
    clipboard[pad_record::kFade] = original;
    return result;
}


// Stock's key-to-region lookup (through sample_hooks.s): stock's sampler (2)
// keeps its one sample in region 0 for every key, the multisampler a region
// per key. An owned page-2 engine plays like the sampler: region 0. An owned
// drum page maps the note to its canonical pad with the track octave; the
// GUI-side lookup has a valid project context, so it also publishes the
// octave for audio. Returns kNotOwned to let stock continue.
/// @brief Stock's key-to-region lookup (through sample_hooks.s): stock's sampler (2) keeps its one sample in
///     region 0 for every key, the multisampler a region per key.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @return Key selected for this operation.
u32 sdk_sample_key(u32 track, u32 key) {
    if (track >= kTracks) return kNotOwned;
    const u32 engine = track_engine(track);
    if (sample_page(engine) == 2) return 0;
    if (sample_page(engine) != 7 && !sdk_drum_kit_engine(engine)) return kNotOwned;
    const i32 octave = stock<i32(u32)>(OPXY_STOCK(8d58f65c))(track);
    sdk_publish_octave(track, octave);
    return stock<u32(u32, i32)>(OPXY_STOCK(8d5b8688))(key, octave) + 53;
}

// 8d5ad3aa: only the live/step parameter editor's pitch classification.
// Stock checks parameter zero after this call and performs its own cents
// stepping and lock publication. Keep the real engine ID and all other
// parameter paths unchanged; a conflicting/unowned registration stays stock.
/// @brief 8d5ad3aa: only the live/step parameter editor's pitch classification.
/// @param id Identifier used to resolve the registered entry.
/// @return Stock pitch handling mode for the selected sample engine.
u32 sdk_sample_live_pitch_kind(u32 id) {
    if (sdk_drum_kit_engine(id)) return 0;
    if (drum_controls(id)) return 1;
    return stock<u32(u32)>(OPXY_STOCK(8d5b79f0))(id);
}

/// @brief Check which encoder presses the sample machine receives.
/// @param id Engine number on the current track.
/// @param knob Zero-based encoder index.
/// @param shifted True while Shift is held.
/// @return True if the machine receives the press on the current row.
static bool owns_pad_press(u32 id, u32 knob, bool shifted) {
    const SampleMachine* machine = sdk_sample_machine(id);
    if (!machine || !machine->control || knob >= 4) return false;
    const bool outer = knob == 0 || knob == 3;
    return shifted ? !outer || machine->extra_shift_presses : outer;
}

namespace {
/// State for plain single-pad clicks. Never retain a pointer into the project.
struct PadClicks {
    u32 project; ///< Active stock project buffer.
    u32 track; ///< Selected track.
    u32 engine; ///< Active sample machine.
    u32 key; ///< Pad under edit.
    u32 down; ///< Held switches at the previous frame.
    u32 cancelled; ///< Clicks suppressed by other gestures.
    bool active; ///< A first frame establishes the initial held state.
};
/// Single GUI owner.
PadClicks clicks;
/// Instrument controller vtable used by SynthControls.cpp.
OPXY_STOCK_AT(kPadController, 8400dff8);
}
// 8c0b2730 (through the stub in drum_page.s): an encoder press. button
// is the index minus six (4..7). With drum controls, main first/fourth and
// Shift second/third go to the machine. Extra Shift presses are opt-in. Presses on a page whose pad records
// hold machine settings never enter stock's mode cycle.
/// @brief 8c0b2730 (through the stub in drum_page.s): an encoder press.
/// @param track Zero-based stock track index.
/// @param button Physical button involved in this event.
/// @return Engine or stock alias to receive the press, kNoEngine if unavailable.
u32 sdk_sample_press_engine_owned(u32 track, u32 button) {
    if (track >= kTracks) return kNoEngine;
    const u32 id = track_engine(track);
    // A Shift press on a kit with a second Shift row switches the row
    // (SynthControls.cpp); stock's own action does nothing for the kit. Any
    // other press takes the path below, as before SDK 1.10.
    if (button >= 4 && button < 8 && shift_held() && sdk_drum_shift_press(track, button - 4)) return id;
    // An own screen's press switches its controls' page (SynthControls.cpp), never stock's mode.
    if (owns_controls(id)) return id;
    if (!pad_settings(id)) return sdk_sample_alias(id);
    const bool shifted = shift_held();
    const auto* machine = sdk_sample_machine(id);
    if (machine && button >= 4 && button < 8 && (machine->release_mask & (1u << (button - 4)))) {
        if (!shifted) return id;
        // Shift can be released before the next held-switch sample.
        clicks.cancelled |= 1u << (button - 4);
    }
    if (owns_pad_press(id, button - 4, shifted)) {
        const u32 key = stock<u32(u32)>(OPXY_STOCK(8d4d6c98))(track);
        if (void* region = pad_region(track, key)) {
            if (sdk_sample_edit(region, button + (shifted ? 8 : 4), 0, id)) publish(key);
        }
    }
    return id;
}

/// Check single-pad releases before painting a frame. A turn, Shift or navigation cancels the click.
void sdk_sample_pad_clicks() {
    const u32 track = byte(kSelectedTrack);
    const u32 engine = track < kTracks ? track_engine(track) : kNoEngine;
    const auto* m = sdk_sample_machine(engine);
    if (!m || !m->release_mask || !m->control || word(0x080238bc) != 0 ||
        !byte(0x08023c48) || word(OPXY_STOCK(840a0528))) {
        clicks = PadClicks{};
        return;
    }
    const auto* controller = stock<const u32*()>(OPXY_STOCK(8c0944b0))();
    const u32 project = stock<u32()>(OPXY_STOCK(8d584210))();
    if (!project || !controller || *controller != kPadController) {
        clicks = PadClicks{};
        return;
    }
    const u32 key = drum_edit_key(track);
    u32 down = 0;
    for (u32 i = 0; i < 4; ++i)
        if ((m->release_mask & (1u << i)) && encoder_held(i)) down |= 1u << i;
    if (!clicks.active || project != clicks.project || track != clicks.track || engine != clicks.engine || key != clicks.key) {
        clicks = PadClicks{project, track, engine, key, down, down, true};
        return;
    }
    if (shift_held()) clicks.cancelled |= clicks.down | down;
    const u32 released = clicks.down & ~down & ~clicks.cancelled;
    clicks.down = down;
    clicks.cancelled &= down;
    if (!released) return;
    void* region = pad_region(track, key);
    if (!region) return;
    bool edited = false;
    for (u32 i = 0; i < 4; ++i)
        if ((released & (1u << i)) && sdk_sample_edit(region, 8 + i, 0, engine)) edited = true;
    if (edited) publish(key);
}

// 8c0b1666: an encoder turn. Stock keeps trim, reverse and volume mutation
// and all publication; the machine receives its own controls. Shift encoders
// 2 and 3 (controls 5 and 6) edit the stock fade word, which holds the pad
// settings of any machine declaring them, so they never reach stock then.
/// @brief 8c0b1666: an encoder turn.
/// @param key Key associated with the event.
/// @param control Physical or mapped control being edited.
/// @param event Incoming event borrowed until return.
/// @param fine Fine pitch adjustment relative to the root key.
/// @return Nonzero if the machine consumed this edit.
u32 sdk_sample_region_control(u32 key, u32 control, const u32* event, u32 fine) {
    const u32 track = byte(kSelectedTrack);
    const u32 id = track < kTracks ? track_engine(track) : kNoEngine;
    if (clicks.active && control < 8 && event && event[1] && encoder_held(control & 3))
        clicks.cancelled |= 1u << (control & 3);
    if ((control == 5 || control == 6) && pad_settings(id) && !drum_controls(id)) return 0;
    if ((control <= 3 || control == 5 || control == 6) && drum_controls(id)) {
        // Middle encoders edit the outer markers through stock's normalizer.
        if (control == 1) return region_control(key, 0, event, fine);
        if (control == 2) return region_control(key, 3, event, fine);
        void* region = pad_region(track, key);
        if (!region || !event[1]) return static_cast<u32>(reinterpret_cast<Address>(region));
        // Keep the engine paired with the active track used for this region.
        // The renderer's cached sample-page track can lag track navigation.
        const u32 index = control | (encoder_held(control & 3) ? 16u : 0u);
        if (sdk_sample_edit(region, index, static_cast<i32>(event[1]), id)) return publish(key);
        return 0;
    }
    return region_control(key, control, event, fine);
}

// 8c0b12f2: the sample page's encoder turn (object, encoder, event) first asks
// 8d5b7c28, a mode flag taking no arguments, and returns at once when it is
// set. On an owned page-2 engine drawing its own screen, on its engine page,
// every turn edits the control its position shows (an encoder press switches
// pages, SynthControls.cpp) through stock's parameter editor, which owns
// stepping, locks and publication, and the sample page edits nothing more.
// Shift turns a continuous control in tenths of a step, as on a synth's page.
// The same handler turns the track's other pages, its envelope, filter and
// LFO (the instrument page word, 1..3): there, and otherwise, stock asks its
// flag as before.
//
// An engine declaring stockShift gives the Shift turns of the encoders its map
// names to stock instead, on its engine page only: each replays through this
// handler (8c0b12e4) as the stock sampler page's own encoder, with or without
// Shift (stock_shift codes, SynthControls.hpp). Stock picks its row of four
// functions from its Shift test (8c0b13e6, sdk_sample_page_shift), which the
// replay answers, and then edits, steps and saves the region as on its own
// page. A window moves a pair of markers by the same turn, the leading one
// first and the other only if the pair changed, so the window keeps its
// length and stops at the sample's ends. An encoder the map leaves out keeps
// Shift's fine turn of the machine's own control; unshifted turns are always
// the machine's.
namespace {
bool replaying, /**< Tracks whether replaying applies during selection and editing of individual kit pads. */
    replay_shifted; /**< Tracks whether replay shifted applies during selection and editing of individual kit pads. */
/// @brief One turn through stock's handler as its own encoder stock_encoder, with Shift held or not as far
///     as the handler's row is concerned.
/// @param object Borrowed object supplied by the current stock callback.
/// @param encoder,stock_encoder Physical control position before parameter remapping.
/// @param shifted Enable the shifted path for this call.
/// @param event Incoming event borrowed until return.
void replay(u32 object, u32 encoder, u32 stock_encoder, bool shifted, const u32* event) {
    replaying = true;
    replay_shifted = shifted;
    stock<u32(u32, u32, const u32*)>(OPXY_STOCK(8c0b12e4))(object, (encoder & ~3u) | stock_encoder, event);
    replaying = false;
}
/// Two of the selected track's GUI region words, the markers a window moves: the outer pair (start, end) or
///     the loop pair (loop start, loop end).
struct Pair {
    i32 a, /**< Start marker of the region or loop. */
        b; /**< Corresponding end marker. */
    /// @param o Other pad choice to compare.
    /// @return True when the stored choices differ.
    bool operator!=(const Pair& o) const { return a != o.a || b != o.b; }
};
/// @brief Resolve markers for selection and editing of individual kit pads.
/// @param track Zero-based stock track index.
/// @param first Endpoint of the selected range.
/// @return Start and end markers for the requested window.
Pair markers(u32 track, u32 first) {
    const i32* raw = static_cast<const i32*>(pad_region(track, 0));
    return raw ? Pair{raw[first], raw[first + 1]} : Pair{0, 0};
}
/// @brief Call the firmware implementation of shift turn through the current profile.
/// @param object Borrowed object supplied by the current stock callback.
/// @param encoder Physical control position before parameter remapping.
/// @param code Firmware event or status code.
/// @param track Zero-based stock track index.
/// @param event Incoming event borrowed until return.
void stock_shift_turn(u32 object, u32 encoder, opxy::u8 code, u32 track, const u32* event) {
    if (code < stock_shift::kWindow) {
        const u32 function = code - 1;
        replay(object, encoder, function & 3, function >= 4, event);
        return;
    }
    // The start and end are stock's encoders 0 and 3, the loop start and end 1 and 2.
    const bool loop = code == stock_shift::kLoopWindow;
    const u32 low = loop ? 1 : 0, high = loop ? 2 : 3;
    const u32 first = loop ? pad_record::kLoopStart : pad_record::kStart;
    const bool later = *reinterpret_cast<const i32*>(event) > 0;  // the turn's signed step
    const Pair before = markers(track, first);
    replay(object, encoder, later ? high : low, false, event);
    if (markers(track, first) != before) replay(object, encoder, later ? low : high, false, event);
}
}
/// @brief Offer movement on a sample page to the registered control handler.
/// @param object Borrowed object supplied by the current stock callback.
/// @param encoder Physical control position before parameter remapping.
/// @param event Incoming event borrowed until return.
/// @return Whether the gesture was handled by this path.
u32 sdk_sample_page_turn(u32 object, u32 encoder, const u32* event) {
    if (replaying) return stock<u32()>(OPXY_STOCK(8d5b7c28))();
#ifdef OPXY_PANEL
    if (::opxy::platform::performance::turn(byte(kSelectedTrack), encoder,
            reinterpret_cast<const opxy::i32*>(event), shift_held())) return 1;
#endif
    const u32 track = byte(kSelectedTrack);
    const u32 id = track < kTracks && word(kInstrumentPage) == 0 ? track_engine(track) : kNoEngine;
    const SynthControls* controls = own_controls(id);
    // The handler reads the encoder as its low two bits; negative means none.
    if (controls && static_cast<i32>(encoder) >= 0 && event && shift_held()) {
        if (const opxy::u8 code = controls->stock_shift[encoder & 3]) {
            stock_shift_turn(object, encoder, code, track, event);
            return 1;
        }
    }
    if (controls && static_cast<i32>(encoder) >= 0 && event) {
        opxy::u8 shown[opxy::page_controls];
        sdk_synth_shown(track, shown);
        const u32 index = shown[encoder & 3];
        const bool continuous = (controls->continuous >> index & 1) != 0;
        const i32* source = reinterpret_cast<const i32*>(event);
        const i32 fine[3] = {source[0] / 10, source[1], source[2]};
        const bool tenths = shift_held() && continuous;
        stock<u32(u32, u32, u32, u32)>(OPXY_STOCK(8d5ad5bc))(kProject, track, index,
            static_cast<u32>(reinterpret_cast<Address>(tenths ? fine : source)));
        return 1;
    }
    (void)object;
    return stock<u32()>(OPXY_STOCK(8d5b7c28))();
}

// 8c0b13e6: the sample page's turn handler asks 8d51f184 whether Shift is
// held, which picks its second row of functions. A replayed Shift turn
// (sdk_sample_page_turn) answers for the row it replays; any other asks stock.
/// @brief 8c0b13e6: the sample page's turn handler asks 8d51f184 whether Shift is held, which picks its
///     second row of functions.
/// @return The encoded result `replaying ? (replay_shifted ? 1 : 0) : stock<u32()>(0x8d51f184)()`.
u32 sdk_sample_page_shift() {
    return replaying ? (replay_shifted ? 1 : 0) : stock<u32()>(OPXY_STOCK(8d51f184))();
}

// 8d5acf3e: stock's parameter writer 8d5acf28 (project, track, index, value)
// asks the track's engine only to classify it (8d5b79c0, 8d5b79f0). There are
// two tables, as SynthControls.cpp names them: the stored word a project saves
// (project + 0x4080 + track * 0xe8 + index * 4) and the track's current word,
// which stock's editor 8d5ad5bc reads and steps (track object + 0x3864 + index * 4).
// For an index below 8 of an engine either classifier accepts, a sample engine's
// through its alias, the writer sets the stored word alone, so the current word
// stays put and turns never add up; for any other engine it sets the current
// word (8d587a20) and the stored one. An owned page-2 engine drawing its own
// screen answers 0, which both classifiers reject, so its controls are saved
// and played like a synth's.
/// @brief 8d5acf3e: stock's parameter writer 8d5acf28 (project, track, index, value) asks the track's engine
///     only to classify it (8d5b79c0, 8d5b79f0).
/// @param track Zero-based stock track index.
/// @return Layout identifier for this selection.
u32 sdk_sample_param_engine(u32 track) {
    const u32 id = track_engine(track);
    return owns_controls(id) ? 0 : id;
}

/// @brief 8d5214b0: whether the compositor paints page this frame, stock's answer (8d51fc78: the selected
///     page or its companion), and also a sample engine's own screen while its stock sample page is
///     selected.
/// @param page Assigned firmware screen number.
/// @return Whether the active screen can display this page.
u32 sdk_screen_visible(u32 page) {
    if (stock<u32(u32)>(OPXY_STOCK(8d51fc78))(page)) return 1;
    return page && page == sdk_screen_sample_page();
}

// 8d588df2, project load's check of each track, and 8d581eb2, in what reads as
// stock's track paste: 8d581d48 copies a whole track object (0x53f4 bytes) to the
// buffer at 84ffd208 and marks it kind 3, and 8d581da0, on kind 3, writes its 58 words
// back through the writer. Both ask the sample predicate, through its alias for a
// sample engine, and on a yes set the track's eight words to neutral (0x40000000),
// which a stock sampler's page doesn't use. An owned sample engine plays from them,
// on a screen of its own or on stock's (its live parameters: a volume at half is
// 6 dB down), so it answers no, as a synth does.
/// @brief Resolve the underlying engine without machine-specific offsets.
/// @param id Identifier used to resolve the registered entry.
/// @return The encoded result `sample_page(id) ? 0 : stock<u32(u32)>(0x8d5b79c0)(id)`.
u32 sdk_sample_neutral_engine(u32 id) {
    return sample_page(id) ? 0 : stock<u32(u32)>(OPXY_STOCK(8d5b79c0))(id);
}

// 8c094710: stock's edit-multiple controller already iterates its selection
// mask. Its separate drum mutator otherwise edits mode/pan/fade, bypassing
// the sample-machine callback and corrupting the settings in the fade word.
/// @brief 8c094710: stock's edit-multiple controller already iterates its selection mask.
/// @param key Key associated with the event.
/// @param control Physical or mapped control being edited.
/// @param event Incoming event borrowed until return.
/// @param fine Fine pitch adjustment relative to the root key.
/// @return Nonzero if the machine consumed this edit.
u32 sdk_sample_multi_control(u32 key, u32 control, const u32* event, u32 fine) {
    const u32 track = byte(kSelectedTrack);
    const u32 id = track < kTracks ? track_engine(track) : kNoEngine;
    if (drum_controls(id)) {
        if (key < 53 || key >= 77 || !event) return 0;
        return sdk_sample_region_control(multi_note(track, key - 53), control, event, fine);
    }
    if (clicks.active && control < 8 && event && event[1] && encoder_held(control & 3))
        clicks.cancelled |= 1u << (control & 3);
    if ((control == 5 || control == 6) && pad_settings(id)) return 0;
    return stock<u32(u32, u32, const u32*, u32)>(OPXY_STOCK(8d4d63b0))(key, control, event, fine);
}

// 8c0949e0 (through drum_page.s): encoder click in the same controller.
// Word two is its 24-pad
// selection mask. Apply the same per-pad click as the ordinary sample page;
// no stock mode-bit cycle is allowed on a machine that owns pad settings.
/// @brief 8c0949e0 (through drum_page.s): encoder click in the same controller.
/// @param controller Active controller borrowed from stock.
/// @param track Zero-based stock track index.
/// @param button Physical button involved in this event.
/// @return Whether the gesture was handled by this path.
u32 sdk_sample_multi_press(const u32* controller, u32 track, u32 button) {
    const u32 id = track < kTracks ? track_engine(track) : kNoEngine;
    if (!controller || track >= kTracks || button < 10 || button > 13) return id;
    const u32 knob = button - 10;
    const bool shifted = shift_held();
    if (!owns_pad_press(id, knob, shifted)) return id;
    const u32 mask = controller[2] & 0x00ffffffu;
    for (u32 pad = 0; pad < 24; ++pad) {
        if (!(mask & (1u << pad))) continue;
        const u32 note = multi_note(track, pad);
        if (void* region = pad_region(track, note)) {
            if (sdk_sample_edit(region, knob | 8u | (shifted ? 4u : 0u), 0, id)) publish(note);
        }
    }
    // The original engine query must still deliver the real ID: stock ID 3
    // continues its mode-bit cycle; SDK IDs finish without that mutation.
    return id;
}

/// @brief Resolve the machine currently shown on the sampler page.
/// @return Layout identifier for this selection.
u32 sdk_sample_selected_engine() {
    const u32 track = selected_track();
    return track < kTracks ? track_engine(track) : kNoEngine;
}
