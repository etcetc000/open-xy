/// @file
/// @brief Writes what mods and features keep into a project file.
#include "ProjectMods.hpp"

namespace opxy::platform::project_file {
namespace {
/// The characters that have a letter of their own after a backslash: those of "bfnrt".
constexpr char kEscaped[] = "\b\f\n\r\t";
/// Base64's digits.
constexpr char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
} // namespace

void PartWriter::begin(const char* name)
{
    entry_ = name;
    written_ = more_ = false;
    depth_ = opened_ = 0;
}

bool PartWriter::end()
{
    if (written_) {
        put("\n}\n");
        flush();
        zip_.end();
    }
    return written_;
}

void PartWriter::mod(const char* id, bool itself)
{
    mods_.wrote(id, itself);
}

void PartWriter::open(const char* key)
{
    levels_[depth_++] = {key, '{'};
}

bool PartWriter::close()
{
    if (opened_ < depth_--) {
        return false;
    }
    --opened_;
    line();
    put(levels_[depth_].bracket == '{' ? '}' : ']');
    more_ = true;
    return true;
}

void PartWriter::number(const char* key, u32 value)
{
    member(key);
    digits(value);
}

void PartWriter::text(const char* key, const char* text)
{
    member(key);
    put('"');
    const u32 length = lengthOf(text);
    for (u32 i = 0; i < length;) {
        character(text, i, length);
    }
    put('"');
}

void PartWriter::value(const char* key, const char* json)
{
    member(key);
    put(json);
}

void PartWriter::bytes(const char* key, const void* data, u32 count)
{
    beginBytes(key);
    for (u32 i = 0; i < count; ++i) {
        byte(static_cast<const unsigned char*>(data)[i]);
    }
    endBytes();
}

void PartWriter::beginBytes(const char* key)
{
    member(key);
    put('"');
    bits_ = held_ = 0;
}

void PartWriter::byte(unsigned char value)
{
    bits_ = bits_ << 8 | value;
    if (++held_ == 3) {
        group();
    }
}

void PartWriter::endBytes()
{
    if (held_) {
        bits_ <<= 8 * (3 - held_);
        group();
    }
    put('"');
}

void PartWriter::member(const char* key)
{
    if (!written_) {
        zip_.begin(entry_);
        put('{');
    }
    written_ = true;
    for (; opened_ < depth_; ++opened_) {
        const Level& level = levels_[opened_];
        start(level.key);
        put(level.bracket);
        more_ = false;
    }
    start(key);
    more_ = true;
}

void PartWriter::start(const char* key)
{
    if (more_) {
        put(',');
    }
    line();
    if (key) {
        put('"');
        put(key);
        put("\": ");
    }
}

void PartWriter::line()
{
    put('\n');
    for (u32 i = 0; i <= opened_; ++i) {
        put("  ");
    }
}

void PartWriter::digits(u32 value)
{
    char text[10];
    u32 count = 0;
    do {
        text[count++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value);
    while (count) {
        put(text[--count]);
    }
}

void PartWriter::character(const char* text, u32& at, u32 length)
{
    u32 code = static_cast<unsigned char>(text[at++]);
    const u32 follow = code < 0xc0 ? 0 : code < 0xe0 ? 1 : code < 0xf0 ? 2 : 3;
    if (follow) {
        code &= 0x3fU >> follow;
    }
    for (u32 i = 0; i < follow && at < length; ++i) {
        code = code << 6 | (static_cast<unsigned char>(text[at++]) & 0x3f);
    }
    if (code >= 0x10000) {
        code -= 0x10000;
        escape(0xd800 | code >> 10);
        escape(0xdc00 | (code & 0x3ff));
    } else if (code < ' ' || code > '~') {
        escape(code);
    } else {
        if (code == '"' || code == '\\') {
            put('\\');
        }
        put(static_cast<char>(code));
    }
}

void PartWriter::escape(u32 code)
{
    put('\\');
    for (u32 i = 0; kEscaped[i]; ++i) {
        if (code == static_cast<u32>(kEscaped[i])) {
            put("bfnrt"[i]);
            return;
        }
    }
    put('u');
    for (u32 shift = 16; shift;) {
        shift -= 4;
        put("0123456789abcdef"[code >> shift & 15]);
    }
}

void PartWriter::group()
{
    for (u32 i = 0; i < 4; ++i) {
        put(i <= held_ ? kBase64[bits_ >> (18 - 6 * i) & 63] : '=');
    }
    bits_ = held_ = 0;
}

void PartWriter::put(const char* text)
{
    while (*text) {
        put(*text++);
    }
}

void PartWriter::put(char c)
{
    if (length_ == kTextBytes) {
        flush();
    }
    text_[length_++] = c;
}

void PartWriter::flush()
{
    zip_.write(text_, length_);
    length_ = 0;
}
} // namespace opxy::platform::project_file
