/// @file

// The device identity (opxy/device_identity.hpp, SDK 1.30): linked only with a
// machine declaring resources.deviceIdentity, as the device_identity service.
//
// The GUI processor reads the identity from stock's boot information; the
// audio processor cannot, so the GUI sends it there in stock's own global
// parameter message (the B3 message stock sends for its master EQ), under
// parameter numbers stock never uses. Each processor keeps its own copy, final
// once marked known: the GUI's from its read, the audio processor's from a
// complete, checked message. docs/abi-1.2.1.md#device-identity.
#include "barrier.hpp"
#include "stock.hpp"
#include <opxy/device_identity.hpp>

using namespace opxy;
using namespace opxy::platform;

extern "C" {
void sdk_identity_gui_service() __asm__("sdk_identity_gui_service");
void sdk_identity_receive(u32 base, u32 id, i32 value) __asm__("sdk_identity_receive");
// The master processor's receiver (master_filter_stock.cpp) in a build that links
// it; in any other, kit_absent (startup.cpp, linked in every build), as
// tooling.native.service_fallbacks resolves it.
void sdk_master_receive(u32 base, u32 id, i32 value) __asm__("sdk_master_receive");
/// @brief Resolve kit absent for publication of the boot identity.
/// @return Kit absent in the representation used by publication of the boot identity.
int kit_absent() __asm__("kit_absent");
}

namespace {
// Six words of three bytes: every value the message carries is below 2^24, nonnegative.
const u32 kBytes = device_identity_bytes, /**< Byte budget of the fixed working area. */
    kWords = 6, /**< 32-bit words available in this payload. */
    kWordBytes = 3, /**< Number of bytes in a transport word. */
    kValueLimit = 1u << 24; /**< Bit selection for value limit in the packed record. */
/// Byte, nonzero on the GUI processor.
const u32 kRole = 0x86c05ca4;
// Stock's boot information: the identity, and the word at 08010e68, which holds
// an address in a 1000-byte window at 0x84000 once the information is in place.
const u32 kBootIdentity = 0x08010e52, /**< Stock address for boot identity in this firmware profile. */
    kBootMarker = 0x08010e68; /**< Stock address for boot marker in this firmware profile. */
// The global parameter message: the GUI's sender (u8 id, i32 value), and the
// audio processor's setter that the receiver calls for it, which stores
// any id's value at base + 0x54 + 4 * id unchecked.
const u32 kSend = 0x8d4dc84c, /**< Stock address for send in this firmware profile. */
    kStockSet = 0x8d50eb8c; /**< Stock address for stock set in this firmware profile. */
/// The clock: the time in microseconds, written as 64 bits through its argument.
const u32 kClock = 0x8d5be3a0;
// Parameter numbers: stock sends 0..3, the master processor 128..137.
// A message is begin(sequence), six words, commit(check).
const u32 kBegin = 138, /**< Profile constant for begin in publication of the boot identity. */
    kFirstWord = 139, /**< Profile constant for first word in publication of the boot identity. */
    kCommit = 145; /**< Profile constant for commit in publication of the boot identity. */
// The GUI looks for the identity at most 600 times, at least 100 ms apart (a minute or more),
// until it has it, then sends it once a second, 32 times.
const u32 kProbeMicroseconds = 100000, /**< Profile constant for probe microseconds in publication of the boot identity. */
    kProbes = 600, /**< Profile constant for probes in publication of the boot identity. */
    kSendMicroseconds = 1000000, /**< Profile constant for send microseconds in publication of the boot identity. */
    kSends = 32; /**< Profile constant for sends in publication of the boot identity. */

/// Each processor's own copy: identity is final once known is set.
u8 identity[kBytes];
/// A trusted value has been received.
volatile u32 known;

// GUI processor.
u32 next_probe, /**< Probe for the next service pass. */
    next_send, /**< Send for the next service pass. */
    sends_left, /**< Announcements remaining in this burst. */
    sequence, /**< Wrapping counter used to distinguish successive publications. */
    probes; /**< Discovery attempts issued so far. */
// Audio processor: the message being received.
u32 staged[kWords], /**< Fixed storage for staged in publication of the boot identity. */
    staged_mask, /**< Bits representing active staged entries. */
    staged_sequence; /**< Sequence number of the pending update. */
/// Incomplete words kept apart from the last complete publication.
bool staging;

/// @brief Resolve now low for publication of the boot identity.
/// @return Wrapping core-cycle reading.
u32 now_low() {
    u32 time[2] = {0, 0};
    stock<void(u32*)>(kClock)(time);
    return time[0];
}

/// @brief Check the due condition for publication of the boot identity.
/// @param now Current reading of the service clock.
/// @param at Current position within the bounded range.
/// @return Whether the due check succeeded.
bool due(u32 now, u32 at) { return static_cast<i32>(now - at) >= 0; }

/// @brief Check the marker valid condition for publication of the boot identity.
/// @param marker Sentinel used to validate the record before use.
/// @return True when `(marker & 0xfffffc00u) == 0x84000u && (marker & 0x3ffu) < 1000u`.
bool marker_valid(u32 marker) { return (marker & 0xfffffc00u) == 0x84000u && (marker & 0x3ffu) < 1000u; }

/// @brief The boot information's identity, when it is in place and did not change while read.
/// @param output Caller-owned destination.
/// @return Whether the read boot check succeeded.
bool read_boot(u8* output) {
    const u32 before = word(kBootMarker);
    if (!marker_valid(before)) return false;
    for (u32 i = 0; i < kBytes; ++i) output[i] = static_cast<u8>(byte(kBootIdentity + i));
    return word(kBootMarker) == before;
}

/// @brief Byte i of the identity is byte i % 3 of word i / 3, little-endian.
/// @param output Caller-owned destination.
void words(u32* output) {
    for (u32 w = 0; w < kWords; ++w) {
        u32 value = 0;
        for (u32 b = 0; b < kWordBytes; ++b) value |= static_cast<u32>(identity[w * kWordBytes + b]) << (8 * b);
        output[w] = value;
    }
}

/// @brief FNV-1a, 32-bit, over the sequence's and each word's three bytes, little-endian, keeping its low 24
///     bits.
/// @param sequence_value Wrapping generation to publish.
/// @param values Words in slot order.
/// @return Check in the representation used by publication of the boot identity.
u32 check(u32 sequence_value, const u32* values) {
    u32 hash = 2166136261u;
    for (u32 w = 0; w <= kWords; ++w) {
        const u32 value = w ? values[w - 1] : sequence_value;
        for (u32 b = 0; b < kWordBytes; ++b) hash = (hash ^ ((value >> (8 * b)) & 255u)) * 16777619u;
    }
    return hash & (kValueLimit - 1);
}

// Every other number: to the master processor's receiver when the build links
// it, else to stock's setter, as the call did without this service. The empty
// asm keeps the compiler from assuming two functions' addresses differ.
/// @brief Every other number: to the master processor's receiver when the build links it, else to stock's
///     setter, as the call did without this service.
/// @param base Origin for relative offsets.
/// @param id Identifier used to resolve the registered entry.
/// @param value Source value in the caller's representation.
void forward(u32 base, u32 id, i32 value) {
    typedef void Receiver(u32, u32, i32);
    Receiver* master = &sdk_master_receive;
    Address absent = reinterpret_cast<Address>(&kit_absent);
    __asm__("" : "+r"(master), "+r"(absent));
    if (reinterpret_cast<Address>(master) == absent) stock<Receiver>(kStockSet)(base, id, value);
    else master(base, id, value);
}

/// @brief Send the current record for publication of the boot identity.
void send() {
    u32 values[kWords];
    words(values);
    sequence = (sequence + 1) & (kValueLimit - 1);
    const u32 number = sequence;
    stock<void(u32, i32)>(kSend)(kBegin, static_cast<i32>(number));
    for (u32 w = 0; w < kWords; ++w) stock<void(u32, i32)>(kSend)(kFirstWord + w, static_cast<i32>(values[w]));
    stock<void(u32, i32)>(kSend)(kCommit, static_cast<i32>(check(number, values)));
}
}

/// @brief The GUI processor's main loop, every pass (device_identity_hooks.s).
void sdk_identity_gui_service() {
    if (!byte(kRole) || (known ? !sends_left : probes >= kProbes)) return;
    const u32 now = now_low();
    if (!known) {
        if (probes && !due(now, next_probe)) return;
        ++probes;
        next_probe = now + kProbeMicroseconds;
        // A look reads into its own buffer: the copy readers see is written only once.
        u8 candidate[kBytes];
        if (!read_boot(candidate)) return;
        for (u32 i = 0; i < kBytes; ++i) identity[i] = candidate[i];
        barrier();
        known = 1;
        sends_left = kSends;
        next_send = now;
    }
    if (!sends_left || !due(now, next_send)) return;
    --sends_left;
    next_send = now + kSendMicroseconds;
    send();
}

// Stock's global parameter receiver call (8d5b145e): this service's numbers end
// here, every other goes on as it would without it. A message counts only when
// its six words follow its begin and its check matches; the first one sets the
// audio processor's copy, which later ones never change.
/// @brief Stock's global parameter receiver call (8d5b145e): this service's numbers end here, every other
///     goes on as it would without it.
/// @param base Origin for relative offsets.
/// @param id Identifier used to resolve the registered entry.
/// @param value Source value in the caller's representation.
void sdk_identity_receive(u32 base, u32 id, i32 value) {
    if (id < kBegin || id > kCommit) {
        forward(base, id, value);
        return;
    }
    if (byte(kRole)) return;
    const u32 bits = static_cast<u32>(value);
    // Every value of a message is below 2^24; anything else ends it.
    if (bits >= kValueLimit) {
        staging = false;
        return;
    }
    if (id == kBegin) {
        staging = true;
        staged_sequence = bits;
        staged_mask = 0;
        return;
    }
    if (!staging) return;
    if (id < kCommit) {
        staged[id - kFirstWord] = bits;
        staged_mask |= 1u << (id - kFirstWord);
        return;
    }
    staging = false;
    if (known || staged_mask != (1u << kWords) - 1 || bits != check(staged_sequence, staged)) return;
    for (u32 i = 0; i < kBytes; ++i) identity[i] = static_cast<u8>(staged[i / kWordBytes] >> (8 * (i % kWordBytes)));
    barrier();
    known = 1;
}

/// @brief Its writer runs on the same processor as every reader, so a compiler fence after known orders the
///     reads; no SSYNC on this path.
/// @param output Caller-owned destination.
/// @param size Extent of the supplied storage.
/// @return False if `!known` or a subsequent check fails.
bool opxy_device_identity(u8* output, u32 size) {
    if (!known) return false;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    for (u32 i = 0; i < size && i < kBytes; ++i) output[i] = identity[i];
    return true;
}
