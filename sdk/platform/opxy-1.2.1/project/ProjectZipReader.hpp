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
    [[nodiscard]] bool open()
    {
        unsigned char last[kEndBytes];
        if (!seekToEndRecord(file_) || !readAll(file_, last, sizeof last) ||
            get32(last) != kEndMark || get16(last + 20)) {
            return false;
        }
        count_ = get16(last + 10);
        directory_ = get32(last + 16);
        end_ = directory_ + get32(last + 12);
        // The directory ends where the end record starts: nothing was added, cut out or moved.
        if (!seekTo(file_, end_) || !readAll(file_, last, sizeof kEndMark) ||
            get32(last) != kEndMark) {
            return false;
        }
        return each([this](const Entry& entry) {
            u32 data = 0;
            return locate(entry, data);
        });
    }
    /// Check the data of every entry, for a file just written. After open().
    /// @return False when any is damaged.
    [[nodiscard]] bool check()
    {
        return each([this](const Entry& entry) {
            return select(entry);
        });
    }
    /// Find an entry, check its data and go to its start, for read() or for code that reads the
    /// file itself. After open().
    /// @param name The entry's name.
    /// @return Whether it can be read.
    [[nodiscard]] Found find(const char* name)
    {
        left_ = 0;
        failed_ = false;
        const u32 length = lengthOf(name);
        const u32 crc = crc32(0, name, length);
        Entry found = {};
        u32 times = 0;
        const bool whole = each([&](const Entry& entry) {
            if (entry.nameBytes == length && entry.nameCrc == crc) {
                found = entry;
                ++times;
            }
            return true;
        });
        if (whole && !times) {
            return Found::Missing;
        }
        return whole && times == 1 && select(found) ? Found::Ready : Found::Damaged;
    }
    /// Read on in the entry find() found, never past its end.
    /// @param to Where the bytes go.
    /// @param bytes The most to read.
    /// @return How many were read, 0 at the end of the entry or when reading failed.
    u32 read(void* to, u32 bytes)
    {
        if (bytes > left_) {
            bytes = left_;
        }
        if (!bytes) {
            return 0;
        }
        if (!readAll(file_, to, bytes)) {
            failed_ = true;
            left_ = 0;
            return 0;
        }
        left_ -= bytes;
        return bytes;
    }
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
            Entry entry = {
                get16(record + 8),  get16(record + 10), get32(record + 16), get32(record + 20),
                get32(record + 24), get32(record + 42), get16(record + 28), 0};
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
    bool sum(u32 bytes, u32& crc)
    {
        crc = 0;
        while (bytes) {
            const u32 part = bytes < room_ ? bytes : room_;
            if (!readAll(file_, buffer_, part)) {
                return false;
            }
            crc = crc32(crc, buffer_, part);
            bytes -= part;
        }
        return true;
    }
    /// Find an entry's data behind its local header.
    /// @param entry The entry.
    /// @param data Receives where the data starts.
    /// @return False when the header isn't this entry's.
    bool locate(const Entry& entry, u32& data)
    {
        unsigned char header[kLocalBytes];
        u32 crc = 0;
        if (!seekTo(file_, entry.at) || !readAll(file_, header, sizeof header) ||
            get32(header) != kLocalMark || get16(header + 26) != entry.nameBytes ||
            !sum(entry.nameBytes, crc) || crc != entry.nameCrc) {
            return false;
        }
        data = entry.at + kLocalBytes + entry.nameBytes + get16(header + 28);
        return true;
    }
    /// Check an entry's data and go to its start.
    /// @param entry The entry.
    /// @return False when it is encrypted, compressed or damaged.
    bool select(const Entry& entry)
    {
        u32 data = 0;
        u32 crc = 0;
        if (entry.flags & 1 || entry.method || entry.stored != entry.bytes ||
            !locate(entry, data) || !seekTo(file_, data) || !sum(entry.bytes, crc) ||
            crc != entry.crc || !seekTo(file_, data)) {
            return false;
        }
        left_ = entry.bytes;
        return true;
    }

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
    /// Bytes left of the entry read() reads.
    u32 left_ = 0;
    /// Whether read() failed.
    bool failed_ = false;
};
} // namespace opxy::platform::project_file
