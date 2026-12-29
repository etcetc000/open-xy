/// @file
/// @brief Finds, checks and reads the entries of a project file (docs/project-file.md).
#pragma once
#include "ProjectZip.hpp"

namespace opxy::platform::project_file {
/// Reads a project file. The caller opens and closes the file.
class ZipReader {
public:
    /// What find() found.
    enum class Found {
        /// The file is whole and has no such entry.
        Missing,
        /// The entry is there and its data is as it was written.
        Ready,
        /// The entry, or the file, is damaged, can't be read or uses more of ZIP than we do.
        Damaged,
    };
    /// @param file The file, open to read.
    /// @param buffer Memory to check data through. It is used in open(), check() and find() only.
    /// @param bytes Its size.
    ZipReader(File* file, unsigned char* buffer, u32 bytes)
        : file_(file), buffer_(buffer), room_(bytes)
    {
    }
    /// Read the end record and the directory. ZIP has no checksum over the directory, so every
    /// entry's name is compared with the one in front of its data: a damaged name would otherwise
    /// look like an entry of a newer version, and its data would be left out.
    /// @return False when this is no whole project file.
    [[nodiscard]] bool open();
    /// Check the data of every entry, for a file just written. After open().
    /// @return False when any is damaged.
    [[nodiscard]] bool check();
    /// Go through the names of the entries, whose data may be read meanwhile.
    /// @param use Called with each name, cut at 255 bytes. False stops.
    /// @return False when it stopped or the directory can't be read.
    template <class Use> [[nodiscard]] bool eachName(Use use)
    {
        return each([&](const Entry& entry) {
            char name[256] = {}; // sum() has just read it
            for (u32 i = 0; i < entry.nameBytes && i < sizeof name - 1 && i < room_; ++i) {
                name[i] = static_cast<char>(buffer_[i]);
            }
            return use(name);
        });
    }
    /// Find an entry, check its data and go to its start, for read() or for code that reads the
    /// file itself. After open().
    /// @param name The entry's name.
    /// @return Whether it can be read.
    [[nodiscard]] Found find(const char* name);
    /// Read on in the entry find() found, never past its end.
    /// @param to Where the bytes go.
    /// @param bytes The most to read.
    /// @return How many were read, 0 at the end of the entry or when reading failed.
    u32 read(void* to, u32 bytes);
    /// Write over bytes of the entry find() found, and correct its CRC-32 in both headers. For a
    /// file that is open to change.
    /// @param at Where, from the entry's start.
    /// @param data The new bytes.
    /// @param bytes How many. They end within the entry.
    /// @return False when it failed, which can leave the file damaged.
    [[nodiscard]] bool replace(u32 at, const void* data, u32 bytes);
    /// Whether read() stopped at a failure, not at the entry's end. What it gave before is then
    /// only a part.
    /// @return True when it did.
    [[nodiscard]] bool failed() const
    {
        return failed_;
    }

private:
    /// What the directory says of an entry. Its name counts as the same when its length and CRC-32
    /// are, as data does, so names of any length need no room.
    struct Entry {
        /// ZIP's flags.
        u32 flags;
        /// How it is compressed, 0 for not at all.
        u32 method;
        /// The CRC-32 of its data.
        u32 crc;
        /// The bytes it takes in the file.
        u32 stored;
        /// The bytes it has when unpacked.
        u32 bytes;
        /// Where its local header starts.
        u32 at;
        /// Where its record in the directory starts.
        u32 record;
        /// The length of its name.
        u32 nameBytes;
        /// The CRC-32 of its name.
        u32 nameCrc;
    };

    /// Go through the directory.
    /// @param use Called with each entry. It may move the file's position, and returns false to
    /// stop.
    /// @return False when it stopped or the directory is damaged.
    template <class Use> bool each(Use use)
    {
        u32 at = directory_;
        for (u32 i = 0; i < count_; ++i) {
            unsigned char record[kEntryBytes];
            if (!seekTo(file_, at) || !readAll(file_, record, sizeof record) ||
                get32(record) != kEntryMark) {
                return false;
            }
            Entry entry = {get16(record + 8),
                           get16(record + 10),
                           get32(record + 16),
                           get32(record + 20),
                           get32(record + 24),
                           get32(record + 42),
                           at,
                           get16(record + 28),
                           0};
            const u32 bytes =
                kEntryBytes + entry.nameBytes + get16(record + 30) + get16(record + 32);
            if (!sum(entry.nameBytes, entry.nameCrc) || !use(entry)) {
                return false;
            }
            at += bytes;
        }
        return at == end_;
    }
    /// Count the CRC-32 of the next bytes in the file.
    /// @param bytes How many.
    /// @param crc Receives it.
    /// @return False when they can't be read.
    bool sum(u32 bytes, u32& crc);
    /// Find an entry's data behind its local header.
    /// @param entry The entry.
    /// @param data Receives where the data starts.
    /// @return False when the header isn't this entry's.
    bool locate(const Entry& entry, u32& data);
    /// Check an entry's data and go to its start.
    /// @param entry The entry.
    /// @return False when it is encrypted, compressed or damaged.
    bool select(const Entry& entry);

    /// The file being read.
    File* file_;
    /// The caller's memory.
    unsigned char* buffer_;
    /// Its size.
    u32 room_;
    /// Where the directory starts.
    u32 directory_ = 0;
    /// Where it ends and the end record starts.
    u32 end_ = 0;
    /// The entries it lists.
    u32 count_ = 0;
    /// The entry find() found.
    Entry found_ = {};
    /// Bytes left of the entry read() reads.
    u32 left_ = 0;
    /// Whether read() failed.
    bool failed_ = false;
};
/// Whether a project file is as it was written.
/// @param path Its path.
/// @param buffer Memory to read it through.
/// @param bytes Its size.
/// @return True when nothing in it is damaged or missing.
bool isWhole(const char* path, unsigned char* buffer, u32 bytes);
} // namespace opxy::platform::project_file
