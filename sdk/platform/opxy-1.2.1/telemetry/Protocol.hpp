/// @file

#pragma once

// SDK audio/display wire protocol. No allocation, firmware pointer or wait loop.
// Audio callback owns producer writes; background access uses Critical callbacks.
namespace opxy_transport { namespace telemetry {
/// Local name for `__UINT8_TYPE__` in cross-processor delivery of audio snapshots.
typedef __UINT8_TYPE__ u8;
/// Local name for `__UINT16_TYPE__` in cross-processor delivery of audio snapshots.
typedef __UINT16_TYPE__ u16;
/// Local name for `__UINT32_TYPE__` in cross-processor delivery of audio snapshots.
typedef __UINT32_TYPE__ u32;
static_assert(sizeof(u32) == 4 && sizeof(u16) == 2, "Telemetry wire widths");
/// 32-bit slots used by max.
const unsigned max_words = 256;
/// Extent of header in bytes.
const unsigned header_bytes = 30;
/// 32-bit slots used by fragment.
const unsigned fragment_words = 54;
/// Upper bound on the pieces in one message.
const unsigned max_fragments = 5;
/// Extent of max packet in bytes.
const unsigned max_packet_bytes = 249;
/// Revision of the message layout exchanged by the two cores.
const u8 wire_version = 2;

/// Select the operating policy for cross-processor delivery of audio snapshots.
enum class Mode : u8 {
    Persistent = 0, /**< Select persistent for cross-processor delivery of audio snapshots. */
        AccumulatePacked16 = 1, /**< Select accumulate packed16 for cross-processor delivery of audio snapshots. */
        Packed16AndSnapshot = 2  /**< Select packed16and snapshot for cross-processor delivery of audio snapshots. */
};
/// Select the kind policy for cross-processor delivery of audio snapshots.
enum class Kind : u8 {
    Request = 1, /**< Select request for cross-processor delivery of audio snapshots. */
        Snapshot = 2, /**< Coherent copy retained for comparison or restoration. */
        Ack = 3  /**< Select ack for cross-processor delivery of audio snapshots. */
};
/// Lookup identity within the current project or registration table.
struct Key {
    /// Firmware machine number in the current selection.
    u16 engine;
    /// Stock track index for this operation.
    u8 track;
    /// Changes when the source is replaced so stale work can be discarded.
    u32 generation;
};
/// One bounded message in the cross-processor transport.
struct Packet {
    u8 bytes[max_packet_bytes]; /**< Size of the payload in bytes. */
    unsigned size; /**< Extent of the supplied storage. */
};
/// Control labels and values bound independently of the animated artwork.
struct Header {
    /// Discriminator selecting the message payload.
    Kind kind;
    /// Active encoding or dispatch policy.
    Mode mode;
    /// Key associated with this event.
    Key key;
    /// Read the generation used to distinguish successive snapshots.
    u32 sequence;
    /// Request associated with this message.
    u32 command;
    /// Number of elements accounted for by this operation.
    u16 total;
    /// Displacement relative to the start of the owning record.
    u16 offset;
    /// Number of elements accounted for by this operation.
    u8 count;
};
bool decode(const u8* bytes, unsigned length, Header& output);
bool encode(const Header& header, const u32* words, Packet& output, unsigned packed_prefix = 1, u32 target = 1);
bool extension(const u8* bytes, unsigned length);
u32 packed_add(u32 a, u32 b);
bool newer(u32 candidate, u32 reference);

/// Scoped protection for a shared update. Restore the prior state on exit.
struct Critical {
    /// Reference to context used by cross-processor delivery of audio snapshots.
    void* context;
    /// Dispatch enter through the registration for cross-processor delivery of audio snapshots.
    u32 (*enter)(void*);
    /// Dispatch leave through the registration for cross-processor delivery of audio snapshots.
    void (*leave)(void*, u32);
};
/// Enter the supplied critical section for this scope.
struct Guard {
    /// Hooks protecting the shared producer state.
    const Critical& critical;
    /// Identity used to match the reply to its request.
    u32 token;
    /// @brief Enter the supplied critical section for this scope.
    /// @param c Read-only critical borrowed for this call.
    explicit Guard(const Critical& c) : critical(c), token(c.enter(c.context)) {}
    /// @brief Leave the critical section when the scope ends.
    ~Guard() { critical.leave(critical.context, token); }
    /// @brief Enter the supplied critical section for this scope.
    Guard(const Guard&) = delete;
    /// @brief Transfer or compare the active guard state.
    /// @return Reference into the active cross-processor delivery of audio snapshots state.
    Guard& operator=(const Guard&) = delete;
};
// A test-only serialized environment may use these. Native requires real guards.
u32 serialized_enter(void*);
void serialized_leave(void*, u32);

/// Storage shared across callbacks. Readers observe only completed publications.
struct Bank {
    /// 32-bit storage in the order expected by the adapter.
    volatile u32* words;
    /// Number of elements accounted for by this operation.
    u16 count;
    /// Active encoding or dispatch policy.
    Mode mode;
    /// Whether this producer accepts reset requests.
    bool reset_supported;
    /// Leading words accumulated as paired signed lanes.
    u8 packed_prefix;
    /// Generation used to detect writes during a snapshot.
    volatile u32 update_version;
    /// Reset token issued by the display.
    volatile u32 requested_command;
    /// Shared requested target read at the point of use by cross-processor delivery of audio snapshots.
    volatile u32 requested_target;
    /// Read the latest acknowledged reset token.
    volatile u32 applied_command;
    /// Counts clear(): an accumulator flight taken before a clear is never added back.
    volatile u32 clears;
    /// @brief Storage shared across callbacks. Readers observe only completed publications.
    /// @param storage Backing memory retained for the lifetime of this instance.
    /// @param n Input to the current conversion.
    /// @param m Operand 3 in the stock calling convention.
    /// @param reset Reset the state before the next activation.
    /// @param prefix Number of initial entries handled separately.
    Bank(volatile u32* storage, u16 n, Mode m, bool reset, unsigned prefix = 1)
        : words(storage), count(n), mode(m), reset_supported(reset), packed_prefix(u8(m == Mode::Persistent ? 0 : m == Mode::AccumulatePacked16 ? 1 : prefix)), update_version(0),
          requested_command(0), requested_target(1), applied_command(0), clears(0) {}
    // Bracket the complete author-render publication transaction. These are
    // single-producer calls, not locks. Background never snapshots odd versions.
    /// @brief Mark the producer busy before changing the shared words.
    void begin_update();
    /// @brief Publish completion so a consumer may copy a coherent snapshot.
    void end_update();
    // Zero every word, as one update; the caller keeps interrupts off across it.
    /// @brief Reset the publication bank before accepting new contributions.
    void clear();
    /// @brief Replace one producer word within the declared capacity.
    /// @param index Zero-based position in the selected table.
    /// @param value Source value in the caller's representation.
    void publish(unsigned index, u32 value);
    /// @brief Accumulate a pair of signed lanes with independent saturation.
    /// @param index Zero-based position in the selected table.
    /// @param value Source value in the caller's representation.
    void add(unsigned index, u32 value);
    // Called only on audio callback owner. Apply the engine mutation first,
    // then acknowledge the returned command; replayed requests are idempotent.
    /// @brief Compare reset request and response tokens.
    /// @return Pending command in the representation used by cross-processor delivery of audio snapshots.
    u32 pending_command() const;
    /// @brief Read the destination associated with a pending reset.
    /// @return The encoded result `pending_command() ? requested_target : 0`.
    u32 pending_target() const { return pending_command() ? requested_target : 0; }
    /// @brief Acknowledge a reset only after the producer has applied it.
    /// @param command Request to deliver to the receiving handler.
    void command_applied(u32 command);
};
/// Writes a complete payload before publishing the next generation.
template <unsigned Words> struct Producer {
    static_assert(Words > 0 && Words <= max_words, "Telemetry bank capacity");
    /// Backing memory retained for the lifetime of this instance.
    volatile u32 storage[Words];
    /// Storage for the current set of published words.
    Bank bank;
    /// @brief Writes a complete payload before publishing the next generation.
    /// @param mode Encoding or operating mode.
    /// @param reset Reset the state before the next activation.
    /// @param prefix Number of initial entries handled separately.
    explicit Producer(Mode mode = Mode::Persistent, bool reset = false, unsigned prefix = 1)
        : storage{}, bank(storage, Words, mode, reset, prefix) {}
};

/// Per-slot effect state and its borrowed rendering buffers.
typedef bool (*Send)(void*, const Packet&);
/// Local name for `Bank *(*)` in cross-processor delivery of audio snapshots.
typedef Bank* (*Resolve)(void*, u16 engine, u8 track);
/// Clock limits used to schedule bounded work.
struct Timing {
    /// Retained output for the current repaint.
    u32 frame;
    /// Position of this piece in a split transport message.
    u32 fragment;
    /// Transport timing interval in the endpoint's clock units.
    u32 retry;
    /// Transport timing interval in the endpoint's clock units.
    u32 heartbeat;
    /// Transport timing interval in the endpoint's clock units.
    u32 lease;
    // Caller supplies monotonic milliseconds. All intervals < 2^31.
    /// @brief Caller supplies monotonic milliseconds.
    Timing() : frame(16), fragment(1), retry(64), heartbeat(100), lease(1000) {}
};

/// Audio side of the transport. Owns publication and acknowledgment between blocks.
class AudioEndpoint {
    /// Hooks protecting the shared producer state.
    Critical critical_;
    /// Lookup used to bind a message to its machine.
    Resolve resolve_;
    /// Reference to registry used by cross-processor delivery of audio snapshots.
    void* registry_;
    /// Cycle measurements accumulated by the endpoint.
    Timing timing_;
    /// Storage for the current set of published words.
    Bank* bank_;
    /// Key associated with this event.
    Key key_;
    /// Active encoding or dispatch policy.
    Mode mode_;
    /// Number of elements accounted for by this operation.
    u16 count_;
    /// Leading words accumulated as paired signed lanes.
    u8 packed_prefix_;
    /// Sequence for the next service pass.
    u32 next_sequence_;
    /// Sequence number of the packet currently being sent.
    u32 flight_sequence_;
    /// Reset token accompanying the current delivery.
    u32 flight_command_;
    /// State to clear once the current message is acknowledged.
    u32 flight_clears_;
    /// Whether a publication is in progress.
    u32 flight_[max_words];
    /// Most recent request retained between calls.
    u32 last_request_;
    /// Send for the next service pass.
    u32 next_send_;
    /// Position of this piece in a split transport message.
    u8 fragment_;
    /// Current destination chosen by the GUI.
    bool selected_;
    /// Tracks whether flying applies during cross-processor delivery of audio snapshots.
    bool flying_;
    /// Tracks whether ever selected applies during cross-processor delivery of audio snapshots.
    bool ever_selected_;
    /// @brief Release the outstanding transmission and account for accumulated lanes.
    /// @return Whether the release flight check succeeded.
    bool release_flight();
public:
    /// @brief Audio side of the transport. Owns publication and acknowledgment between blocks.
    /// @param critical Hooks protecting the shared producer state.
    /// @param resolve Lookup callback supplied by the adapter.
    /// @param registry Build-selected registration table.
    /// @param timing Clock and scheduling limits for this operation.
    AudioEndpoint(Critical critical, Resolve resolve, void* registry, Timing timing = Timing());
    /// @brief Consume an incoming message after checking its route and sequence.
    /// @param bytes Extent in bytes.
    /// @param length Extent of the current range.
    /// @param now Current reading of the service clock.
    /// @return Whether the receive check succeeded.
    bool receive(const u8* bytes, unsigned length, u32 now);
    // At most one packet, one snapshot and one producer critical section per call.
    /// @brief Advance the transport within its retry and packet budget.
    /// @param now Current reading of the service clock.
    /// @param send Selected effect bus.
    /// @param context Borrowed state for the active callback.
    /// @return Whether the service check succeeded.
    bool service(u32 now, Send send, void* context);
    // Stop publication but park the flight. Only a later receipt/new selection
    // can determine whether its packed contribution was already consumed.
    /// @brief Stop serving the previous selection and abandon incomplete delivery.
    void deactivate();
    /// @brief Drop the selection, its flight and its bank, whose memory is about to go.
    /// @param engine Wire key of the machine that leaves; another's selection stays.
    void forget(u32 engine);
    /// @brief Test whether a snapshot still needs delivery or acknowledgment.
    /// @return True when `flying_`.
    bool in_flight() const { return flying_; }
    /// @brief Read the generation used to distinguish successive snapshots.
    /// @return Sequence in the representation used by cross-processor delivery of audio snapshots.
    u32 sequence() const { return flight_sequence_; }
};

/// Receives fragments and requests a complete display snapshot from audio.
class GuiEndpoint {
    /// Cycle measurements accumulated by the endpoint.
    Timing timing_;
    /// Key associated with this event.
    Key key_;
    /// Active encoding or dispatch policy.
    Mode mode_;
    /// Number of elements accounted for by this operation.
    u16 count_;
    /// Leading words accumulated as paired signed lanes.
    u8 packed_prefix_;
    /// Current destination chosen by the GUI.
    bool selected_;
    /// Whether this producer accepts reset requests.
    bool reset_supported_;
    /// A whole snapshot is ready for the next GUI read.
    bool have_snapshot_;
    /// A completed delivery still needs acknowledgment.
    bool ack_pending_;
    /// Selection or reset still needs to be sent.
    bool request_dirty_;
    /// Reset token issued by the display.
    u32 requested_command_;
    /// Endpoint selected by the most recent request.
    u32 requested_target_;
    /// Sequence used to distinguish consecutive commands.
    u32 command_counter_;
    /// Last command applied by the receiver.
    u32 applied_command_;
    /// Last delivery recorded by this endpoint.
    u32 delivered_;
    /// Most recent receipt retained between calls.
    u32 last_receipt_;
    /// Sequence being collected into staging storage.
    u32 assembling_;
    /// Command whose fragments are currently being collected.
    u32 assembling_command_;
    /// Received parts of the current snapshot.
    u32 fragment_mask_;
    /// Request for the next service pass.
    u32 next_request_;
    /// Incomplete words kept apart from the last complete publication.
    u32 staging_[max_words];
    /// Borrow the underlying wire record for the lifetime of the typed view.
    u32 snapshot_[max_words];
public:
    /// @brief Receives fragments and requests a complete display snapshot from audio.
    /// @param timing Clock and scheduling limits for this operation.
    explicit GuiEndpoint(Timing timing = Timing());
    // Generations are globally increasing across all selections, not per track.
    /// @brief Start listening to the requested machine and track.
    /// @param key Key associated with the event.
    /// @param words Contiguous words in firmware order.
    /// @param mode Encoding or operating mode.
    /// @param reset_supported Whether this producer accepts reset requests.
    /// @param packed_prefix Leading words accumulated as paired signed lanes.
    /// @return Whether the select check succeeded.
    bool select(Key key, u16 words, Mode mode, bool reset_supported = false, unsigned packed_prefix = 1);
    /// @brief Discard partial delivery and stop requesting updates.
    void deselect();
    /// @brief Queue at most one outstanding producer reset.
    /// @param target Requested destination of the operation.
    /// @return Request reset in the representation used by cross-processor delivery of audio snapshots.
    u32 request_reset(u32 target = 1);
    /// @brief Consume an incoming message after checking its route and sequence.
    /// @param bytes Extent in bytes.
    /// @param length Extent of the current range.
    /// @return Whether the receive check succeeded.
    bool receive(const u8* bytes, unsigned length);
    /// @brief Advance the transport within its retry and packet budget.
    /// @param now Current reading of the service clock.
    /// @param send Selected effect bus.
    /// @param context Borrowed state for the active callback.
    /// @return Whether the service check succeeded.
    bool service(u32 now, Send send, void* context);
    // GUI owner only. Persistent frames remain available; accumulation consumes.
    /// @brief Expose the latest complete payload without delivering a partial update.
    /// @param output Caller-owned destination.
    /// @param capacity Upper bound on writable elements.
    /// @return Take in the representation used by cross-processor delivery of audio snapshots.
    unsigned take(u32* output, unsigned capacity);
    /// @brief Read the latest acknowledged reset token.
    /// @return Applied command in the representation used by cross-processor delivery of audio snapshots.
    u32 applied_command() const { return applied_command_; }
    /// @brief Read the generation used to distinguish successive snapshots.
    /// @return Sequence in the representation used by cross-processor delivery of audio snapshots.
    u32 sequence() const { return delivered_; }
};
}}
