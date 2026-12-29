/// @file
/// @brief Writes a project file (docs/project-file.md) entry by entry, while its contents are made.
#pragma once
#include "ProjectZip.hpp"

namespace opxy::platform::project_file {
/// Writes the entries of a project file one after the other and sums their length and CRC-32 on the
/// way, so nothing has to say its size first. The caller opens and closes the file.
///
/// A failure sticks: the calls after it do no harm, and finish() answers for all of them. What the
/// card still held back can fail when the file is closed, so a file counts as written only once
/// ZipReader::check has read it back.
class ZipWriter {
public:
    /// Begin a new file, forgetting the last one.
    /// @param file The file, open to write and empty.
    void start(File* file)
    {
        *this = ZipWriter();
        file_ = file;
        failed_ = !file;
    }
    /// Begin an entry. What write() gets until end() is its data.
    /// @param name Its name, which has to stay in place until finish().
    void begin(const char* name)
    {
        entries_[count_] = {name, at_, 0, 0};
        unsigned char header[kLocalBytes] = {};
        set32(header, kLocalMark);
        describe(header + kLocalFields, entries_[count_]);
        put(header, sizeof header);
        put(name, lengthOf(name));
    }
    /// Write to the open entry.
    /// @param data The bytes.
    /// @param bytes How many.
    void write(const void* data, u32 bytes)
    {
        Entry& entry = entries_[count_];
        entry.crc = crc32(entry.crc, data, bytes);
        entry.bytes += bytes;
        put(data, bytes);
    }
    /// End the entry: its length and CRC-32 go into the header in front of it.
    void end()
    {
        const Entry& entry = entries_[count_++];
        unsigned char sums[kSumsBytes];
        setSums(sums, entry);
        require(!failed_ && seekTo(file_, entry.at + kLocalSums) &&
                writeTo(sums, sizeof sums, 1, file_) == 1 && seekTo(file_, at_));
    }
    /// Write the directory and the end record, which make the file complete.
    /// @return False when this or anything since start() failed.
    [[nodiscard]] bool finish()
    {
        const u32 directory = at_;
        for (u32 i = 0; i < count_; ++i) {
            const Entry& entry = entries_[i];
            unsigned char record[kEntryBytes] = {};
            set32(record, kEntryMark);
            set16(record + 4, kMadeBy);
            describe(record + kEntryFields, entry);
            set32(record + 38, kPermissions);
            set32(record + 42, entry.at);
            put(record, sizeof record);
            put(entry.name, lengthOf(entry.name));
        }
        unsigned char last[kEndBytes] = {};
        set32(last, kEndMark);
        set16(last + 8, count_);
        set16(last + 10, count_);
        set32(last + 12, at_ - directory);
        set32(last + 16, directory);
        put(last, sizeof last);
        return !failed_;
    }

private:
    /// An entry's place in the file and what was written to it.
    struct Entry {
        /// Its name.
        const char* name;
        /// Where its local header starts.
        u32 at;
        /// The CRC-32 of its data.
        u32 crc;
        /// The length of its data.
        u32 bytes;
    };
    /// Entries a file can get: the project, the list of mods and one for each kind of data.
    static constexpr u32 kMostEntries = 16;
    /// Where the fields a local header and a directory record share start in the one.
    static constexpr u32 kLocalFields = 4;
    /// And in the other.
    static constexpr u32 kEntryFields = 6;
    /// The CRC-32 and both sizes.
    static constexpr u32 kSumsBytes = 12;
    /// ZIP 2.0, the version a reader needs.
    static constexpr u32 kVersion = 20;
    /// Made by ZIP 2.0 on Unix, so that the permissions count.
    static constexpr u32 kMadeBy = 3 << 8 | kVersion;
    /// An ordinary file, rw-r--r--.
    static constexpr u32 kPermissions = 0100644u << 16;
    /// 1 January 1980, ZIP's first day: equal projects are equal files.
    static constexpr u32 kDate = 1 << 5 | 1;

    /// Remember a failure.
    /// @param ok Whether it went well.
    void require(bool ok)
    {
        failed_ = failed_ || !ok;
    }
    /// Write bytes.
    /// @param data The bytes.
    /// @param bytes How many.
    void put(const void* data, u32 bytes)
    {
        require(!failed_ && writeTo(data, 1, bytes, file_) == bytes);
        at_ += bytes;
    }
    /// The CRC-32, the stored size and the size, which are the same as nothing is compressed.
    /// @param p Where they go.
    /// @param entry The entry.
    static void setSums(unsigned char* p, const Entry& entry)
    {
        set32(p, entry.crc);
        set32(p + 4, entry.bytes);
        set32(p + 8, entry.bytes);
    }
    /// The fields both headers share, from the needed version on. The others stay 0.
    /// @param p Where they go.
    /// @param entry The entry.
    static void describe(unsigned char* p, const Entry& entry)
    {
        set16(p, kVersion);
        set16(p + 8, kDate);
        setSums(p + 10, entry);
        set16(p + 22, lengthOf(entry.name));
    }

    /// The file being written.
    File* file_ = nullptr;
    /// The entries so far, then the open one.
    Entry entries_[kMostEntries] = {};
    /// Entries that ended.
    u32 count_ = 0;
    /// Where the next byte goes.
    u32 at_ = 0;
    /// Whether anything failed.
    bool failed_ = false;
};
} // namespace opxy::platform::project_file
