/// @file
/// @brief What the writer and the reader of a project file share (docs/project-file.md): the ZIP
/// records, their numbers, their CRC-32 and stock's file calls.
#pragma once
#include "../runtime/Stock.hpp"

namespace opxy::platform {
/// Continue a CRC-32.
/// @param crc The sum so far, 0 at first.
/// @param data The bytes to add.
/// @param bytes How many.
/// @return The sum with them.
u32 crc32(u32 crc, const void* data, u32 bytes);
} // namespace opxy::platform

namespace opxy::platform::project_file {
/// An open file of stock's C library.
using File = void;

/// @var kLocalMark
/// Starts the header in front of an entry's data, and so the file.
/// @var kEntryMark
/// Starts an entry's record in the directory.
/// @var kEndMark
/// Starts the end record.
inline constexpr u32 kLocalMark = 0x04034b50, kEntryMark = 0x02014b50, kEndMark = 0x06054b50;
/// @var kLocalBytes
/// A local header, without the name behind it.
/// @var kEntryBytes
/// A directory record, without the name behind it.
/// @var kEndBytes
/// The end record. It has no comment.
inline constexpr u32 kLocalBytes = 30, kEntryBytes = 46, kEndBytes = 22;
/// Where the CRC-32, the stored size and the size stand in a local header, 4 bytes each.
inline constexpr u32 kLocalSums = 14;
/// Where they stand in a directory record.
inline constexpr u32 kEntrySums = 16;
/// The largest file, the furthest stock's fseek reaches.
inline constexpr u32 kMostBytes = 0x7fffffff;

/// Read a little-endian 16-bit number.
/// @param p Its first byte.
/// @return The number.
inline u32 get16(const unsigned char* p)
{
    return p[0] | static_cast<u32>(p[1]) << 8;
}
/// Read a little-endian 32-bit number.
/// @param p Its first byte.
/// @return The number.
inline u32 get32(const unsigned char* p)
{
    return get16(p) | get16(p + 2) << 16;
}
/// Write a little-endian 16-bit number.
/// @param p Where its first byte goes.
/// @param value The number.
inline void set16(unsigned char* p, u32 value)
{
    p[0] = static_cast<unsigned char>(value);
    p[1] = static_cast<unsigned char>(value >> 8);
}
/// Write a little-endian 32-bit number.
/// @param p Where its first byte goes.
/// @param value The number.
inline void set32(unsigned char* p, u32 value)
{
    set16(p, value);
    set16(p + 2, value >> 16);
}
/// Whether two texts are the same, one of them without an end.
/// @param text The one that needs none.
/// @param length Its characters.
/// @param other The other, ended by a NUL.
/// @return True when they are.
bool sameText(const char* text, u32 length, const char* other);
/// The bytes of a text, without its end.
/// @param text The text.
/// @return How many.
u32 lengthOf(const char* text);

/// Read from a file, all of it or nothing that counts.
/// @param file The file.
/// @param to Where the bytes go.
/// @param bytes How many.
/// @return False when the file ends before that or can't be read.
[[nodiscard]] inline bool readAll(File* file, void* to, u32 bytes)
{
    return stock<u32(void*, u32, u32, File*)>(OPXY_STOCK(8fed05bc))(to, 1, bytes, file) == bytes;
}
/// Stock's fwrite.
/// @param data The elements.
/// @param size Bytes in one.
/// @param count How many.
/// @param file The file.
/// @return Whole elements written.
inline u32 writeTo(const void* data, u32 size, u32 count, File* file)
{
    return stock<u32(const void*, u32, u32, File*)>(OPXY_STOCK(8fed0780))(data, size, count, file);
}
/// Move a file's position. Stock's fseek takes a negative offset for a far one, which would make a
/// file that is open to change grow by gigabytes at the next write, so that is refused here.
/// @param file The file.
/// @param at The offset from its start.
/// @return False when it can't.
[[nodiscard]] inline bool seekTo(File* file, u32 at)
{
    return at <= kMostBytes &&
           !stock<i32(File*, i32, u32)>(OPXY_STOCK(8fed06cc))(file, static_cast<i32>(at), 0);
}
/// Move a file's position to where an end record without a comment starts.
/// @param file The file.
/// @return False when it can't.
[[nodiscard]] inline bool seekToEndRecord(File* file)
{
    static constexpr u32 kFromEnd = 2;
    return !stock<i32(File*, i32, u32)>(OPXY_STOCK(8fed06cc))(file, -static_cast<i32>(kEndBytes),
                                                              kFromEnd);
}
} // namespace opxy::platform::project_file
