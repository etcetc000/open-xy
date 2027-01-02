/// @file
/// @brief Project files as ZIP: reading and writing one.
#include "ProjectPaths.hpp"
#include "ProjectZipReader.hpp"
#include "ProjectZipWriter.hpp"

namespace opxy::platform {
namespace {
/// The table crc32 fills at its first use. Its last entry says that it is whole.
u32 crcTable[256];
} // namespace

u32 crc32(u32 crc, const void* data, u32 bytes)
{
    if (!crcTable[255]) {
        for (u32 i = 0; i < 256; ++i) {
            u32 c = i;
            for (u32 bit = 0; bit < 8; ++bit) {
                c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            }
            crcTable[i] = c;
        }
    }
    const auto* p = static_cast<const unsigned char*>(data);
    crc = ~crc;
    while (bytes--) {
        crc = crcTable[(crc ^ *p++) & 0xff] ^ (crc >> 8);
    }
    return ~crc;
}
} // namespace opxy::platform

namespace opxy::platform::project_file {
bool sameText(const char* text, u32 length, const char* other)
{
    for (u32 i = 0; i < length; ++i) {
        if (!other[i] || text[i] != other[i]) {
            return false;
        }
    }
    return !other[length];
}

u32 lengthOf(const char* text)
{
    u32 length = 0;
    while (text[length]) {
        ++length;
    }
    return length;
}

bool ZipReader::open()
{
    unsigned char last[kEndBytes];
    if (!seekToEndRecord(file_) || !readAll(file_, last, sizeof last) || get32(last) != kEndMark ||
        get16(last + 20)) {
        return false;
    }
    count_ = get16(last + 10);
    directory_ = get32(last + 16);
    end_ = directory_ + get32(last + 12);
    // The directory ends where the end record starts: nothing was added, cut out or moved.
    if (!seekTo(file_, end_) || !readAll(file_, last, sizeof kEndMark) || get32(last) != kEndMark) {
        return false;
    }
    return each([this](const Entry& entry) {
        u32 data = 0;
        return locate(entry, data);
    });
}

bool ZipReader::check()
{
    return each([this](const Entry& entry) {
        return select(entry);
    });
}

ZipReader::Found ZipReader::find(const char* name)
{
    left_ = 0;
    failed_ = false;
    const u32 length = lengthOf(name);
    const u32 crc = crc32(0, name, length);
    found_ = {};
    u32 times = 0;
    const bool whole = each([&](const Entry& entry) {
        if (entry.nameBytes == length && entry.nameCrc == crc) {
            found_ = entry;
            ++times;
        }
        return true;
    });
    if (whole && !times) {
        return Found::Missing;
    }
    return whole && times == 1 && select(found_) ? Found::Ready : Found::Damaged;
}

u32 ZipReader::read(void* to, u32 bytes)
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

bool ZipReader::replace(u32 at, const void* data, u32 bytes)
{
    u32 start = 0;
    u32 crc = 0;
    unsigned char sum4[4];
    if (!locate(found_, start) || !seekTo(file_, start + at) ||
        writeTo(data, bytes, 1, file_) != 1 || !seekTo(file_, start) || !sum(found_.bytes, crc)) {
        return false;
    }
    set32(sum4, crc);
    return seekTo(file_, found_.at + kLocalSums) && writeTo(sum4, sizeof sum4, 1, file_) == 1 &&
           seekTo(file_, found_.record + kEntrySums) && writeTo(sum4, sizeof sum4, 1, file_) == 1;
}

bool ZipReader::sum(u32 bytes, u32& crc)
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

bool ZipReader::locate(const Entry& entry, u32& data)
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

bool ZipReader::select(const Entry& entry)
{
    u32 data = 0;
    u32 crc = 0;
    if (entry.flags & 1 || entry.method || entry.stored != entry.bytes || !locate(entry, data) ||
        !seekTo(file_, data) || !sum(entry.bytes, crc) || crc != entry.crc ||
        !seekTo(file_, data)) {
        return false;
    }
    left_ = entry.bytes;
    return true;
}

void ZipWriter::start(File* file)
{
    *this = ZipWriter();
    file_ = file;
    failed_ = !file;
}

void ZipWriter::begin(const char* name)
{
    entries_[count_] = {name, at_, 0, 0};
    unsigned char header[kLocalBytes] = {};
    set32(header, kLocalMark);
    describe(header + kLocalFields, entries_[count_]);
    put(header, sizeof header);
    put(name, lengthOf(name));
}

void ZipWriter::write(const void* data, u32 bytes)
{
    Entry& entry = entries_[count_];
    entry.crc = crc32(entry.crc, data, bytes);
    entry.bytes += bytes;
    put(data, bytes);
}

void ZipWriter::end()
{
    const Entry& entry = entries_[count_++];
    unsigned char sums[kSumsBytes];
    setSums(sums, entry);
    require(!failed_ && seekTo(file_, entry.at + kLocalSums) &&
            writeTo(sums, sizeof sums, 1, file_) == 1 && seekTo(file_, at_));
}

bool ZipWriter::finish()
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

void ZipWriter::put(const void* data, u32 bytes)
{
    require(!failed_ && writeTo(data, 1, bytes, file_) == bytes);
    at_ += bytes;
}

void ZipWriter::describe(unsigned char* p, const Entry& entry)
{
    set16(p, kVersion);
    set16(p + 8, kDate);
    setSums(p + 10, entry);
    set16(p + 22, lengthOf(entry.name));
}
bool isWhole(const char* path, unsigned char* buffer, u32 bytes)
{
    File* const file = openFile(path, "rb");
    if (!file) {
        return false;
    }
    ZipReader zip(file, buffer, bytes);
    const bool whole = zip.open() && zip.check();
    closeFile(file);
    return whole;
}
} // namespace opxy::platform::project_file
