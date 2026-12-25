/// @file
/// @brief Bytes and text for the loader: the files' CRC-32, copying and clearing, little-endian
/// words, comparing names.
#pragma once

#include "LoadStock.hpp"

namespace {
/// A linker symbol's value: its address as a number.
/// @param symbol The symbol.
/// @return Its low 32 bits.
u32 value(const char* symbol)
{
    return static_cast<u32>(reinterpret_cast<Address>(symbol));
}
/// Memory at a 32-bit address.
/// @param address The address.
/// @return A pointer to it.
unsigned char* atAddress(u32 address)
{
    return reinterpret_cast<unsigned char*>(static_cast<Address>(address));
}

// BEGIN crc32
/// zlib's CRC-32, an aligned word per step (slicing by 4) from 4 KiB of tables built at the first
/// use: crc_table[k][n] is the byte n with k zero bytes after it. The last entry says they are
/// built.
u32 crc_table[4][256];
/// Continue a CRC-32 over more bytes.
/// @param crc The CRC so far, 0 for the first bytes.
/// @param data The bytes.
/// @param count How many.
/// @return The CRC with them.
u32 crc32(u32 crc, const unsigned char* data, u32 count)
{
    if (!crc_table[3][255]) {
        for (u32 k = 0; k < 4; ++k) {
            for (u32 n = 0; n < 256; ++n) {
                u32 c = k ? crc_table[k - 1][n] : n;
                for (int bit = 0; bit < 8; ++bit) {
                    c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
                }
                crc_table[k][n] = c;
            }
        }
    }
    const u32* const table = crc_table[0];
    crc = ~crc;
    for (; count && (reinterpret_cast<Address>(data) & 3); --count) {
        crc = table[(crc ^ *data++) & 255] ^ (crc >> 8);
    }
    for (; count >= 4; count -= 4, data += 4) {
        crc ^= *reinterpret_cast<const u32*>(data);
        // One base and an offset in each load: with a base per table the compiler runs out of
        // address registers.
        const u32* const a = table + (crc & 255);
        const u32* const b = table + (crc >> 8 & 255);
        const u32* const c = table + (crc >> 16 & 255);
        const u32* const d = table + (crc >> 24);
        crc = a[768] ^ b[512] ^ c[256] ^ *d;
    }
    while (count--) {
        crc = table[(crc ^ *data++) & 255] ^ (crc >> 8);
    }
    return ~crc;
}

// END crc32
// Word-wise copy and zeroing (the loader's buffers are word-aligned; a tail goes by bytes).
/// Copy bytes, by words when both sides are aligned. The ranges may not overlap.
/// @param to Where they go.
/// @param from Where they are.
/// @param n How many.
void copy(unsigned char* to, const unsigned char* from, u32 n)
{
    if (!((value(reinterpret_cast<const char*>(to)) | value(reinterpret_cast<const char*>(from))) &
          3)) {
        u32* t = reinterpret_cast<u32*>(to);
        const u32* f = reinterpret_cast<const u32*>(from);
        for (u32 i = n / 4; i; --i) {
            *t++ = *f++;
        }
        to += n & ~3u;
        from += n & ~3u;
        n &= 3;
    }
    while (n--) {
        *to++ = *from++;
    }
}
/// Zero the bytes of an address range.
/// @param first Its first address.
/// @param end The address past its last.
void clear(u32 first, u32 end)
{
    for (; first < end && (first & 3); ++first) {
        *atAddress(first) = 0;
    }
    u32* w = reinterpret_cast<u32*>(atAddress(first));
    for (u32 i = (end - first) / 4; i; --i) {
        *w++ = 0;
    }
    for (first += (end - first) & ~3u; first < end; ++first) {
        *atAddress(first) = 0;
    }
}

/// `name` starts with `prefix`: what follows, else null.
/// @param name The text.
/// @param prefix What it may start with.
/// @return The rest of `name`, or null.
const char* after(const char* name, const char* prefix)
{
    while (*prefix) {
        if (*name++ != *prefix++) {
            return nullptr;
        }
    }
    return name;
}
/// Whether two texts are equal.
/// @param a One.
/// @param b The other.
/// @return True when they are.
bool sameText(const char* a, const char* b)
{
    while (*a && *a == *b) {
        ++a, ++b;
    }
    return *a == *b;
}
} // namespace
