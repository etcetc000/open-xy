/// @file

/// Select the transport layout of the current firmware.
/// Use the transport layout bound to the active firmware profile.
#define OPXY_AUDIO_TRANSPORT_121 1
#include "AudioTransportNative.hpp"
#include "telemetry/XyStock.hpp"
#include "Stock.hpp"
#ifdef OPXY_MULTI_LFO
#include "MultiLfo.hpp"
#endif

#ifdef OPXY_MICROPHONE
#include "PerformanceMic.inc"
#endif
/// @brief Transfer or compare the active telemetry native.cpp state.
/// @param destination Caller-owned target of the transfer.
/// @return Pointer into the storage used for cross-processor delivery of audio snapshots.
inline void* operator new(__SIZE_TYPE__, void* destination) { return destination; }

namespace opxy { namespace platform { namespace telemetry {
namespace {
// Each processor has its own copy. The receive hook only appends bounded
// packets; endpoint mutation belongs to audio background or GUI frame service.
/// Each processor has its own copy.
struct Inbox {
    /// Fixed storage for packets in cross-processor delivery of audio snapshots.
    wire::Packet packets[8];
    u32 read, /**< Cursor used for the next transfer. */ write; /**< Cursor used for the next transfer. */
    /// @brief Push the current record for cross-processor delivery of audio snapshots.
    /// @param bytes Read-only u8 borrowed for this call.
    /// @param size Extent of the supplied storage.
    /// @return False if `!bytes || size > wire::max_packet_bytes` or a subsequent check fails.
    bool push(const wire::u8* bytes, u32 size) {
        if (!bytes || size > wire::max_packet_bytes) return false;
        const u32 token = enter();
        if (write - read >= 8) { leave(token); return false; }
        wire::Packet& p = packets[write & 7];
        p.size = size;
        for (u32 i = 0; i < size; ++i) p.bytes[i] = bytes[i];
        ++write;
        leave(token);
        return true;
    }
    /// @brief Pop the current record for cross-processor delivery of audio snapshots.
    /// @param packet Live packet used by cross-processor delivery of audio snapshots.
    /// @return Whether the pop check succeeded.
    bool pop(wire::Packet& packet) {
        const u32 token = enter();
        if (read == write) { leave(token); return false; }
        packet = packets[read & 7];
        ++read;
        leave(token);
        return true;
    }
};
/// Fixed storage for role inboxes in cross-processor delivery of audio snapshots.
Inbox role_inboxes[2];
/// Fixed storage for audio storage in cross-processor delivery of audio snapshots.
alignas(wire::AudioEndpoint) unsigned char audio_storage[sizeof(wire::AudioEndpoint)];
/// Fixed storage for GUI storage in cross-processor delivery of audio snapshots.
alignas(wire::GuiEndpoint) unsigned char gui_storage[sizeof(wire::GuiEndpoint)];
/// Binding used on the audio processor.
wire::AudioEndpoint* audio;
/// Reference to GUI used by cross-processor delivery of audio snapshots.
wire::GuiEndpoint* gui;
u32 active_audio_engine, /**< Firmware machine number in the current selection. */
    active_audio_track; /**< Stock track index for this operation. */
u32 selected_engine, /**< Firmware machine number in the current selection. */
    selected_track, /**< Stock track index for this operation. */
    generation, /**< Changes when the source is replaced so stale work can be discarded. */
    requested_command; /**< Reset token issued by the display. */
/// Tracks whether reset selection applies during cross-processor delivery of audio snapshots.
bool reset_selection;
// Separate destinations even if role memory aliases. This does not
// establish cross-processor coherence or a shared-memory contract.
/// @brief Separate destinations even if role memory aliases.
/// @return The encoded result `role_inboxes[gui_role() ? 1 : 0]`.
Inbox& current_inbox() { return role_inboxes[gui_role() ? 1 : 0]; }
/// @brief Advance cross-processor delivery of audio snapshots for one service pass.
/// @param value Source value in the caller's representation.
/// @return Advance in the representation used by cross-processor delivery of audio snapshots.
u32 advance(u32 value) { ++value; return value ? value : 1; }
/// @brief Resolve GUI endpoint for cross-processor delivery of audio snapshots.
/// @return Reference into the active cross-processor delivery of audio snapshots state.
wire::GuiEndpoint& gui_endpoint() {
    if (!gui) gui = new (gui_storage) wire::GuiEndpoint();
    return *gui;
}
/// @brief Resolve audio endpoint for cross-processor delivery of audio snapshots.
/// @return Reference into the active cross-processor delivery of audio snapshots state.
wire::AudioEndpoint& audio_endpoint() {
    if (!audio) audio = new (audio_storage) wire::AudioEndpoint(wire::xy_critical(), resolve_bank, nullptr);
    return *audio;
}
/// @brief Handle pump GUI during cross-processor delivery of audio snapshots.
/// @param endpoint Live GUI endpoint used by cross-processor delivery of audio snapshots.
void pump_gui(wire::GuiEndpoint& endpoint) {
    wire::Packet packet;
    for (u32 i = 0; i < 8 && current_inbox().pop(packet); ++i)
        endpoint.receive(packet.bytes, packet.size);
}
}
/// @brief Resolve enter for cross-processor delivery of audio snapshots.
/// @return Enter in the representation used by cross-processor delivery of audio snapshots.
u32 enter() { return wire::xy_enter(nullptr); }
/// @brief Leave the current record for cross-processor delivery of audio snapshots.
/// @param token Identity used to match the reply to its request.
void leave(u32 token) { wire::xy_leave(nullptr, token); }
/// @brief Resolve construct bank for cross-processor delivery of audio snapshots.
/// @param storage Backing memory retained for the lifetime of this instance.
/// @param words Contiguous words in firmware order.
/// @param count Number of valid elements.
/// @param mode Encoding or operating mode.
/// @param reset Reset the state before the next activation.
/// @param prefix Number of initial entries handled separately.
/// @return Pointer into the storage used for cross-processor delivery of audio snapshots.
wire::Bank* construct_bank(void* storage, volatile u32* words, u32 count, u32 mode, bool reset, u32 prefix) {
    return new (storage) wire::Bank(words, static_cast<wire::u16>(count), static_cast<wire::Mode>(mode), reset, prefix);
}
/// @brief Reset screen during cross-processor delivery of audio snapshots.
/// @param engine Firmware engine assigned by this layout.
void reset_screen(u32 engine) {
    if (gui_role() && selected_engine == engine) reset_selection = true;
}
/// @brief Capture the current record for cross-processor delivery of audio snapshots.
/// @param engine Firmware engine assigned by this layout.
/// @param track Zero-based stock track index.
/// @param output Caller-owned destination.
/// @param capacity Upper bound on writable elements.
/// @return Computed snapshot for this operation.
Snapshot capture(u32 engine, u32 track, u32* output, u32 capacity) {
    Snapshot result = {};
    if (!output || capacity > audio_transport_capacity) return result;
    for (u32 i = 0; i < capacity; ++i) output[i] = 0;
    if (!gui_role()) return result;
    u32 words, mode, prefix; bool reset;
    track = wire_track(engine, track);
    if (track >= 8 || !configuration(engine, words, mode, reset, prefix) || capacity < words) {
        if (gui) gui->deselect();
        selected_engine = 0;
        return result;
    }
    wire::GuiEndpoint& endpoint = gui_endpoint();
    if (selected_engine != engine || selected_track != track || reset_selection) {
        generation = advance(generation);
        if (!endpoint.select(wire::Key{static_cast<wire::u16>(engine), static_cast<wire::u8>(track), generation},
                             static_cast<wire::u16>(words), static_cast<wire::Mode>(mode), reset, prefix)) return result;
        selected_engine = engine; selected_track = track; requested_command = 0; reset_selection = false;
    }
    pump_gui(endpoint);
    result.count = endpoint.take(output, capacity);
    result.sequence = endpoint.sequence(); result.requested = requested_command;
    result.applied = endpoint.applied_command();
    return result;
}
/// @brief Handle frame end during cross-processor delivery of audio snapshots.
/// @param engine Firmware engine assigned by this layout.
/// @param track Zero-based stock track index.
/// @param reset Reset the state before the next activation.
void frame_end(u32 engine, u32 track, u32 reset) {
    if (!gui_role() || !gui || selected_engine != engine || selected_track != wire_track(engine, track)) return;
    if (reset && (!requested_command || requested_command == gui->applied_command()))
        requested_command = gui->request_reset(reset);
    wire::XYQueue queue;
    gui->service(wire::xy_now_ms(), wire::xy_send, &queue);
}

#ifdef OPXY_MULTI_LFO
namespace {
/// Service snapshots use wire track zero. Generation identifies the actual track.
const u32 animation_key = service_key | 2;
/// Stock's audio-side selection, also checked by the stock LFO publisher.
OPXY_STOCK_AT(kAudioSelection, 84039158);
/// Last opportunity to publish a display frame in milliseconds.
u32 animation_time;
/// Prior selection. The first sample after a switch can predate the selection.
u32 animation_track = multi_lfo::tracks;
/// Monotonic sequence of attempted display frames.
u32 animation_sequence;
/// Sequence of the newest accepted packet on the GUI processor.
u32 animation_received;

/// Publish at most one 42-byte snapshot every 32 ms after servicing machines.
/// @param now Audio service clock in milliseconds.
/// @param queue Shared nonblocking transport with stock capacity checks.
void animation_service(u32 now, wire::XYQueue& queue) {
    if (now - animation_time < 32 || !multi_lfo::enabled()) return;
    animation_time = now;
    const u32 track = word(kAudioSelection);
    const bool changed = animation_track != multi_lfo::tracks && track != animation_track;
    animation_track = track;
    if (track >= multi_lfo::tracks) return;
    u32 values[multi_lfo::copies];
    {
        const wire::Critical critical = wire::xy_critical();
        wire::Guard guard(critical);
        if (!multi_lfo::readAnimation(track, values) || changed) return;
    }
    animation_sequence = advance(animation_sequence);
    const wire::Header header = {wire::Kind::Snapshot, wire::Mode::Persistent,
        {animation_key, 0, track + 1}, animation_sequence, 0, multi_lfo::copies, 0, multi_lfo::copies};
    wire::Packet frame;
    if (wire::encode(header, values, frame)) wire::xy_send(&queue, frame);
}

/// Accept a complete display frame without disturbing the active machine inbox.
/// @param h Validated SDK packet header.
/// @param bytes Complete packet with little-endian control readings.
void animation_receive(const wire::Header& h, const wire::u8* bytes) {
    if (h.kind != wire::Kind::Snapshot || h.mode != wire::Mode::Persistent ||
        h.key.track || !h.key.generation || h.key.generation > multi_lfo::tracks ||
        h.total != multi_lfo::copies || h.count != multi_lfo::copies || h.offset || h.command ||
        !multi_lfo::enabled() || (animation_received && !wire::newer(h.sequence, animation_received))) return;
    animation_received = h.sequence;
    u32 values[multi_lfo::copies];
    for (u32 i = 0; i < multi_lfo::copies; ++i) {
        const wire::u8* p = bytes + wire::header_bytes + 4 * i;
        values[i] = u32(p[0]) | u32(p[1]) << 8 | u32(p[2]) << 16 | u32(p[3]) << 24;
    }
    multi_lfo::receiveAnimation(h.key.generation - 1, values);
}
}
#endif

/// @brief This is called only from the authenticated audio service-loop hook.
void audio_service() {
    if (gui_role()) return;
    wire::AudioEndpoint& endpoint = audio_endpoint();
    const u32 now = wire::xy_now_ms();
    wire::Packet packet;
    for (u32 i = 0; i < 8 && current_inbox().pop(packet); ++i) {
        wire::Header h;
        if (wire::decode(packet.bytes, packet.size, h) && endpoint.receive(packet.bytes, packet.size, now) &&
            h.kind == wire::Kind::Request) { active_audio_engine = h.key.engine; active_audio_track = h.key.track; }
    }
    if (active_audio_engine && !audio_owner(active_audio_engine, active_audio_track)) {
        endpoint.deactivate(); active_audio_engine = 0;
    }
    wire::XYQueue queue;
    endpoint.service(now, wire::xy_send, &queue);
#ifdef OPXY_MICROPHONE
    opxy::platform::performance::exchange(false);
#endif
#ifdef OPXY_MULTI_LFO
    animation_service(now, queue);
#endif
}
/// @brief Drop what the audio endpoint holds of a machine whose memory is about to go.
/// @param engine Its wire key.
void forget(u32 engine) {
    if (audio) audio->forget(engine);
}
/// @brief Returns true for every packet with the full SDK header, including malformed versions; false
///     forwards it to stock with the original registers (telemetry_hooks.s).
/// @param bytes Read-only u8 borrowed for this call.
/// @param length Extent of the current range.
/// @return False if `!wire::extension(bytes, length)` or a subsequent check fails.
bool receive(const wire::u8* bytes, u32 length) {
    if (!wire::extension(bytes, length)) return false;
    wire::Header h;
    if (!wire::decode(bytes, length, h)) return true;
    const bool gui_side = gui_role();
#ifdef OPXY_MICROPHONE
    if (opxy::platform::performance::receive(gui_side,h,bytes,length)) return true;
#endif
    if ((h.kind == wire::Kind::Snapshot) != gui_side) return true;
#ifdef OPXY_MULTI_LFO
    if (h.key.engine == animation_key) {
        if (gui_side) animation_receive(h, bytes);
        return true;
    }
#endif
    u32 words, mode, prefix; bool reset;
    if (!configuration(h.key.engine, words, mode, reset, prefix) || words != h.total || mode != u32(h.mode) ||
        (mode == 2 && bytes[29] != prefix) ||
        (!reset && h.command)) return true;
    current_inbox().push(bytes, length);
    return true;
}
}}}
extern "C" {
void sdk_telemetry_audio_service() __asm__("sdk_telemetry_audio_service");
int sdk_telemetry_receive(const unsigned char*, unsigned) __asm__("sdk_telemetry_receive");
void sdk_telemetry_forget(unsigned, bool) __asm__("sdk_telemetry_forget");
/// @brief Advance scheduled snapshot delivery between audio updates.
void sdk_telemetry_audio_service() { opxy::platform::telemetry::audio_service(); }
/// @brief Drop what the audio endpoint holds of a machine whose memory is about to go.
/// @param number Its number.
/// @param effect Whether it is an effect's, whose wire key has effect_key too.
void sdk_telemetry_forget(unsigned number, bool effect) {
    opxy::platform::telemetry::forget(effect ? opxy::platform::telemetry::effect_key | number : number);
}
/// @brief Take a packet from the other processor when it is the SDK's own.
/// @param bytes The packet, borrowed for this call.
/// @param length Its bytes.
/// @return Nonzero for a packet with the SDK's header, malformed ones too. Zero leaves it to stock.
int sdk_telemetry_receive(const unsigned char* bytes, unsigned length) {
    return opxy::platform::telemetry::receive(bytes, length);
}
}
