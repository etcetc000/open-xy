/// @file
/// @brief Read package content through a bounded random-access reader.
#pragma once

#include <opxy/core/Types.hpp>

namespace opxy::platform::cont {
// A package's CONT entries (tooling/loadable/container.py encode_cont), read in place: through
// `read` at file offsets, from the file over stock stdio or from a copy in memory. Every field is
// bounds-checked (the catalog and preset hooks run before the file's CRC is checked): a
// malformed head, table or entry ends the walk, so a bad file reads as "no content".
// No stock call, no allocation (tests/test_loadable.py runs it on the host).
/// Read `n` bytes at offset `at` of `file` into `to`; false when they are not all there.
using ReadAt = bool (*)(void* file, u32 at, unsigned char* to, u32 n);
/// @var kName
/// Room for an entry's path with its NUL.
/// @var kMaxFiles
/// The most entries read in a package.
/// @var kMaxSections
/// The most sections a package may have.
inline constexpr u32 kName = 96, kMaxFiles = 256, kMaxSections = 32;
/// A walk through a package's content: start, then next until it is false.
struct Walk {
    /// What `read` reads from.
    void* file;
    /// The reader.
    ReadAt read;
    /// @var left
    /// Entries left.
    /// @var at
    /// The next entry's offset in the file.
    /// @var end
    /// The end of the content section.
    u32 left, at, end; // entries left, the next entry's offset, CONT's end
    /// @var data
    /// The offset of the bytes of the entry read last.
    /// @var size
    /// How many there are.
    u32 data, size; // the entry read last: its data's offset and bytes
    /// That entry's path below content/.
    char name[kName]; // and its path (below content/)
};
/// Read 16 bits, low byte first, at any alignment.
/// @param p The bytes.
/// @return The value.
static u32 get16(const unsigned char* p)
{
    return p[0] | static_cast<u32>(p[1]) << 8;
}
/// Read 32 bits, low byte first, at any alignment.
/// @param p The bytes.
/// @return The value.
static u32 get32(const unsigned char* p)
{
    return get16(p) | get16(p + 2) << 16;
}
/// The file's CONT: false when it has none, or its head or table is malformed.
/// @param w The walk to begin.
/// @param file What `read` reads from.
/// @param read The reader.
/// @return Whether there is an entry to read.
inline bool start(Walk& w, void* file, ReadAt read)
{
    unsigned char head[32];
    unsigned char row[16];
    w.file = file;
    w.read = read;
    w.left = 0;
    if (!read(file, 0, head, 32) || head[0] != 'X' || head[1] != 'Y' || head[2] != 'M' ||
        head[3] != 'D' || get16(head + 6) != 32) {
        return false;
    }
    const u32 size = get32(head + 8);
    const u32 count = get16(head + 16);
    if (count > kMaxSections) {
        return false;
    }
    for (u32 k = 0; k < count; ++k) {
        if (!read(file, 32 + 16 * k, row, 16)) {
            return false;
        }
        if (row[0] != 'C' || row[1] != 'O' || row[2] != 'N' || row[3] != 'T') {
            continue;
        }
        const u32 offset = get32(row + 4);
        const u32 length = get32(row + 8);
        if (offset % 16 || offset > size || length > size - offset || length < 4 ||
            !read(file, offset, head, 4)) {
            return false;
        }
        w.left = get32(head);
        w.at = offset + 4;
        w.end = offset + length;
        if (w.left > kMaxFiles) {
            w.left = 0;
        }
        return w.left != 0;
    }
    return false;
}
/// The next entry (name, data, size): false at the end or at a malformed entry.
/// @param w The walk, given the entry.
/// @return Whether there was one.
inline bool next(Walk& w)
{
    if (!w.left || w.at >= w.end) {
        return false;
    }
    unsigned char h[2 + kName + 3 + 4];
    const u32 n = w.end - w.at < sizeof h ? w.end - w.at : static_cast<u32>(sizeof h);
    const u32 left = w.left - 1;
    w.left = 0; // until this entry proves whole
    if (n < 8 || !w.read(w.file, w.at, h, n)) {
        return false;
    }
    const u32 length = get16(h);
    const u32 sizeAt = (2 + length + 3) & ~3u; // the section and so `at` are word-aligned
    if (!length || length >= kName || sizeAt + 4 > n) {
        return false;
    }
    for (u32 i = 0; i < length; ++i) {
        if (!h[2 + i]) {
            return false;
        }
        w.name[i] = static_cast<char>(h[2 + i]);
    }
    w.name[length] = 0;
    w.size = get32(h + sizeAt);
    w.data = w.at + sizeAt + 4;
    if (w.data > w.end || w.size > w.end - w.data) {
        return false;
    }
    w.at = w.data + ((w.size + 3) & ~3u);
    w.left = left;
    return true;
}
} // namespace opxy::platform::cont
