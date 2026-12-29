/// @file
/// Sparse hidden step locks. Storage belongs to the GUI state.
/// The visible page always uses the native lock editor and pattern storage.
#pragma once
#include "MultiLfo.hpp"

namespace opxy {
namespace platform {
namespace multi_lfo {

/// Number of stock sequencer steps in a pattern.
constexpr u32 kSteps = 128;
/// Maximum lock fields in all hidden lanes of one pattern.
constexpr u32 kRowLocks = kSteps * copies * words;
/// Halfword controls and their step, physical slot and word index.
struct Field {
    /// Step in bits 5..11, slot in 3..4 and control in 0..2.
    unsigned short key;
    /// Top half of a stock fixed-point control.
    unsigned short value;
};
/// Project pool, grouped by pattern so the sequencer never scans other tracks.
struct Automation {
    /// Prefix offsets of each pattern and one end marker.
    u32 base[tracks * patterns + 1];
    /// Fields ordered by step, slot and control.
    Field fields[lock_limit];

    /// @return Number of occupied fields.
    u32 size() const
    {
        return base[static_cast<__SIZE_TYPE__>(tracks) * patterns];
    }
    /// @param id Flat pattern number.
    /// @return Number of fields in this pattern.
    u32 count(u32 id) const
    {
        return base[id + 1] - base[id];
    }
    /// Replace a row using external scratch storage, without allocation.
    /// @param id Flat pattern number.
    /// @param data Sorted input or null for a clear.
    /// @param n New field count.
    /// @return False without mutation if the pool is full.
    bool replace(u32 id, const Field* data, u32 n)
    {
        const u32 old = count(id);
        if (n > kRowLocks || size() - old + n > lock_limit) {
            return false;
        }
        if (old < n) {
            for (u32 j = size(); j > base[id + 1]; --j) {
                fields[j - 1 + n - old] = fields[j - 1];
            }
        } else if (old > n) {
            for (u32 j = base[id + 1]; j < size(); ++j) {
                fields[j - old + n] = fields[j];
            }
        }
        for (u32 j = 0; j < n; ++j) {
            fields[base[id] + j] = data[j];
        }
        if (old != n) {
            for (u32 j = id + 1; j <= tracks * patterns; ++j) {
                base[j] = base[j] - old + n;
            }
        }
        return true;
    }
};
/// Working pool for the current project.
extern Automation automation;
/// One row of scratch space, never on the event task stack.
extern Field scratch[kRowLocks];
/// Locks last placed on the full-pattern clipboard.
extern Field copiedFields[kRowLocks];
/// Number of clipboard fields.
extern u32 copiedCount;

/// @param t Track number.
/// @param p Pattern number.
/// @return Index into the pool.
inline u32 rowId(u32 t, u32 p)
{
    return t * patterns + p;
}

/// @param p Stock pattern.
/// @param step Sequencer step.
/// @return Byte of the step mask covering words 24 through 31.
inline unsigned char& lockMask(unsigned char* p, u32 step)
{
    return p[0x2c58 + step * 8 + 3];
}
/// @param p Stock pattern.
/// @param step Sequencer step.
/// @param i Control number.
/// @return Address of the native two-byte locked value.
inline unsigned char* lockWord(unsigned char* p, u32 step, u32 i)
{
    const u32 offset = 0x258 + step * 0x54 + (first_word + i) * 2;
    return p + offset;
}

/// @param t Track number.
/// @param index Sound pattern number.
/// @param slot Physical background slot to exchange.
/// @return Whether the entire exchange fits, before changing any stock data.
inline bool exchangeLocks(u32 t, u32 index, u32 slot)
{
    unsigned char* p = patternData(t, index);
    if (!p) {
        return false;
    }
    const u32 id = rowId(t, index);
    const u32 first = automation.base[id];
    const u32 end = automation.base[id + 1];
    const u32 width = settingWords(t);
    const u32 allowed = (1u << width) - 1;
    if (first == end && !(p[0x305b] & allowed)) {
        return true;
    }
    u32 at = first;
    u32 n = 0;
    for (u32 k = 0; k < kSteps; ++k) {
        const u32 key = k * 32 + slot * 8;
        while (at < end && automation.fields[at].key < key) {
            scratch[n++] = automation.fields[at++];
        }
        for (u32 i = 0; i < width; ++i) {
            if (lockMask(p, k) & (1u << i)) {
                const unsigned char* v = lockWord(p, k, i);
                scratch[n++] = {static_cast<unsigned short>(key + i),
                                static_cast<unsigned short>(v[0] | (v[1] << 8))};
            }
        }
        while (at < end && automation.fields[at].key < key + 8) {
            ++at;
        }
    }
    while (at < end) {
        scratch[n++] = automation.fields[at++];
    }
    if (automation.size() - (end - first) + n > lock_limit) {
        return false;
    }
    u32 combined = 0;
    at = first;
    for (u32 k = 0; k < kSteps; ++k) {
        const u32 key = k * 32 + slot * 8;
        while (at < end && automation.fields[at].key < key) {
            ++at;
        }
        u32 mask = 0;
        for (u32 i = 0; i < width; ++i) {
            unsigned char* v = lockWord(p, k, i);
            if (at < end && automation.fields[at].key == key + i) {
                const u32 value = automation.fields[at++].value;
                v[0] = static_cast<unsigned char>(value);
                v[1] = static_cast<unsigned char>(value >> 8);
                mask |= 1u << i;
            } else if (lockMask(p, k) & (1u << i)) {
                v[0] = v[1] = 0;
            }
        }
        lockMask(p, k) = static_cast<unsigned char>((lockMask(p, k) & ~allowed) | mask);
        combined |= mask;
    }
    p[0x305b] = static_cast<unsigned char>((p[0x305b] & ~allowed) | combined);
    return automation.replace(id, scratch, n);
}

/// @param p Source bytes.
/// @return Unsigned little-endian halfword.
inline u32 half(const unsigned char* p)
{
    return p[0] | (static_cast<u32>(p[1]) << 8);
}
/// @param out Destination bytes.
/// @param v Value to serialize.
inline void writeHalf(unsigned char* out, u32 v)
{
    out[0] = static_cast<unsigned char>(v);
    out[1] = static_cast<unsigned char>(v >> 8);
}
/// @param p First byte of a complete bank.
/// @return Size of its version 4 prefix after the presence masks have been checked.
inline u32 prefixSize(const unsigned char* p)
{
    u32 size = mask_bytes;
    for (u32 i = 0; i < mask_bytes; ++i) {
        for (u32 bits = p[i]; bits; bits &= bits - 1) {
            size += track_bytes;
        }
    }
    return size;
}

/// @param p Bank received from the companion.
/// @param n Bytes received.
/// @param version Companion section version.
/// @return Whether the bounded, ordered records are complete and unambiguous.
inline bool completeBank(const unsigned char* p, u32 n, u32 version)
{
    if (n < mask_bytes || n > save_bytes) {
        return false;
    }
    u32 at = prefixSize(p);
    if (version == 4) {
        return at == n;
    }
    u32 total = 0;
    u32 next = 0;
    while (at < n) {
        if (n - at < 3) {
            return false;
        }
        const u32 id = p[at];
        const u32 count = half(p + at + 1);
        at += 3;
        if (id < next || !count || count > kRowLocks || count > (n - at) / 4) {
            return false;
        }
        next = id + 1;
        total += count;
        if (total > lock_limit) {
            return false;
        }
        u32 minimum = 0;
        for (u32 i = 0; i < count; ++i, at += 4) {
            const u32 key = half(p + at);
            if (key < minimum || key >= kSteps * 32 || ((key >> 3) & 3) >= copies ||
                (key & 7) >= settingWords(id / patterns)) {
                return false;
            }
            minimum = key + 1;
        }
    }
    return at == n;
}

/// @param out Complete output buffer.
/// @param at Offset after the settings rows.
/// @return Total size with the sparse automation tail.
inline u32 writeFields(unsigned char* out, u32 at)
{
    for (u32 id = 0; id < tracks * patterns; ++id) {
        if (!automation.count(id)) {
            continue;
        }
        out[at++] = static_cast<unsigned char>(id);
        writeHalf(out + at, automation.count(id));
        at += 2;
        for (u32 i = automation.base[id]; i < automation.base[id + 1]; ++i, at += 4) {
            writeHalf(out + at, automation.fields[i].key);
            writeHalf(out + at + 2, automation.fields[i].value);
        }
    }
    return at;
}
/// @param fields Start of the row, already validated.
/// @param count Number of fields.
inline void decodeFields(const unsigned char* fields, u32 count)
{
    for (u32 i = 0; i < count; ++i, fields += 4) {
        scratch[i] = {static_cast<unsigned short>(half(fields)),
                      static_cast<unsigned short>(half(fields + 2))};
    }
}

} // namespace multi_lfo
} // namespace platform
} // namespace opxy
