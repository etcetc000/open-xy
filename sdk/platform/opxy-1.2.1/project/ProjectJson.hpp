/// @file
/// @brief A strict JSON reader (RFC 8259) for what projects keep. It streams, so a document of any
/// size needs only one small buffer, and it builds no tree.
#pragma once
#include "ProjectZipReader.hpp"

namespace opxy::platform::project_json {
/// Bytes read from a file at once.
constexpr u32 kChunkBytes = 4096;
/// The one buffer everything that loads a project reads through (ProjectLoad.cpp). Loads run
/// one at a time.
extern unsigned char chunk[kChunkBytes];

/// The bytes of a document: a file's, up to a limit, or those of an entry a ZipReader selected.
class Source {
public:
    /// @param file The file, at its start.
    /// @param limit The most bytes it may have.
    Source(project_file::File* file, u32 limit) : file_(file), limit_(limit)
    {
    }
    /// @param entry The reader, after find().
    explicit Source(project_file::ZipReader& entry) : entry_(&entry)
    {
    }
    /// Look at the next byte.
    /// @return It, or -1 at the end or past the limit.
    int peek();
    /// Take the next byte.
    /// @return It, or -1 at the end or past the limit.
    int next();
    /// Take whole chunks, for code that wants the bytes alone.
    /// @return How many bytes `chunk` has now, 0 at the end.
    u32 nextChunk();
    /// Whether all of the document could be read.
    /// @return False past the limit or after a failed read.
    [[nodiscard]] bool whole() const
    {
        return total_ <= limit_ && !(entry_ && entry_->failed());
    }

private:
    /// Read the next chunk.
    /// @return False at the end or past the limit.
    bool refill();
    /// The file, unless an entry is read.
    project_file::File* file_ = nullptr;
    /// The entry's reader, or null.
    project_file::ZipReader* entry_ = nullptr;
    /// The most bytes to read.
    u32 limit_ = project_file::kMostBytes;
    /// The next byte in the chunk.
    u32 at_ = 0;
    /// Bytes in the chunk.
    u32 have_ = 0;
    /// Bytes read so far.
    u32 total_ = 0;
    /// Whether there are no more.
    bool ended_ = false;
};

/// Whether a character is a decimal digit.
/// @param c The character, or -1.
/// @return True when it is.
inline bool isDigit(int c)
{
    return c >= '0' && c <= '9';
}

/// A string in UTF-8. Longer ones keep their length and their first characters.
struct Text {
    /// The most bytes kept.
    static constexpr u32 kBytes = 64;
    /// Its first bytes, ended by a NUL once it is read.
    char bytes[kBytes + 1];
    /// Its whole length.
    u32 length;
    /// Compare it.
    /// @param other The other text.
    /// @return Whether they are the same.
    [[nodiscard]] bool is(const char* other) const
    {
        return length <= kBytes && project_file::sameText(bytes, length, other);
    }
    /// The text for code that needs its end.
    /// @return It, or null when it is empty or longer than what is kept.
    [[nodiscard]] const char* ended() const
    {
        return length && length <= kBytes ? bytes : nullptr;
    }
    /// Add a character.
    /// @param code Its code point.
    void add(u32 code);
};

/// A number.
struct Number {
    /// Whether it has no fraction and no exponent.
    bool integer;
    /// Whether it has a minus.
    bool negative;
    /// Its digits before the fraction, or the largest value when they are more.
    u32 magnitude;
};

/// The least character that takes one, two, three and four bytes in UTF-8.
constexpr u32 kLeast[4] = {0, 0x80, 0x800, 0x10000};
/// What may follow a backslash, but for `u`.
constexpr char kLetters[] = "\"\\/bfnrt";
/// What each stands for.
constexpr char kCodes[] = "\"\\/\b\f\n\r\t";

/// Reads one document. Every call that reads returns false for malformed JSON only: a value of
/// another type than asked for is skipped, and an argument tells.
class Parser {
public:
    /// @param source The document.
    explicit Parser(const Source& source) : source_(source)
    {
    }
    /// Look at the next character that isn't white space.
    /// @return It, or -1 at the end.
    int peek();
    /// Whether a number comes next.
    /// @return True when it does.
    bool atNumber();
    /// Whether the document ends here and was read whole.
    /// @return True when it did.
    bool end();
    /// Read a string.
    /// @param text Receives it.
    /// @return False when it isn't one.
    bool string(Text& text);
    /// Read a value that should be a string.
    /// @param text Receives it, empty for another value.
    /// @return False for malformed JSON.
    bool text(Text& text);
    /// Read a string character by character.
    /// @param use Called with each code point.
    /// @return False when it isn't one.
    template <class Use> bool eachCode(Use use)
    {
        if (peek() != '"') {
            return false;
        }
        source_.next();
        for (;;) {
            const int c = source_.next();
            if (c < 0x20) { // a control character, or the end
                return false;
            }
            if (c == '"') {
                return true;
            }
            u32 code = static_cast<u32>(c);
            if (c == '\\' ? !escaped(code, use) : c >= 0x80 && !encoded(code)) {
                return false;
            }
            use(code);
        }
    }
    /// Read a number.
    /// @param n Receives it.
    /// @return False when it isn't one.
    bool number(Number& n);
    /// Read a value that should be an integer from 0 up.
    /// @param value Receives it.
    /// @param ok Set to whether it is one.
    /// @return False for malformed JSON.
    bool natural(u32& value, bool& ok);
    /// Read a string of base64 with its padding and without line breaks.
    /// @param use Called with each byte.
    /// @param ok Set to whether it is base64.
    /// @return False for malformed JSON.
    template <class Use> bool base64(Use use, bool& ok)
    {
        u32 bits = 0;
        u32 count = 0;
        u32 pad = 0;
        bool good = true;
        bool ended = false;
        const bool read = eachCode([&](u32 code) {
            u32 digit = sextet(code);
            if (code == '=' && count >= 2) {
                digit = 0;
                ++pad;
            }
            good = good && digit < 64 && !ended && (!pad || code == '=');
            if (!good) {
                return;
            }
            bits = bits << 6 | digit;
            if (++count < 4) {
                return;
            }
            for (u32 i = 0; i < 3 - pad; ++i) {
                use(bits >> (16 - 8 * i) & 0xff);
            }
            ended = pad != 0;
            bits = count = 0;
        });
        ok = read && good && !count;
        return read;
    }
    /// Read any value and leave it out.
    /// @param depth How many more levels it may nest.
    /// @return False for malformed JSON, or one nested deeper.
    // NOLINTNEXTLINE(misc-no-recursion) Bounded by depth.
    bool skip(u32 depth = kDepth);
    /// Read an object.
    /// @param member Called with each key, and must read its value. A key given again comes again.
    /// @return False for malformed JSON or anything else than an object.
    template <class Member> bool object(Member member)
    {
        return list('{', '}', [&] {
            Text key = {};
            if (!string(key) || peek() != ':') {
                return false;
            }
            source_.next();
            return member(key);
        });
    }
    /// Read an array.
    /// @param item Called at each value, and must read it.
    /// @return False for malformed JSON or anything else than an array.
    template <class Item> bool array(Item item)
    {
        return list('[', ']', item);
    }

private:
    /// How many levels a value that is left out may nest: it takes stack.
    static constexpr u32 kDepth = 8;

    /// Read values between brackets.
    /// @param open The bracket in front.
    /// @param close The one behind.
    /// @param item Reads one value, and its key if it has one.
    /// @return False for malformed JSON.
    template <class Item> bool list(int open, int close, Item item)
    {
        if (peek() != open) {
            return false;
        }
        source_.next();
        if (peek() == close) {
            source_.next();
            return true;
        }
        for (;;) {
            if (!item()) {
                return false;
            }
            const int c = peek();
            source_.next();
            if (c == close) {
                return true;
            }
            if (c != ',') {
                return false;
            }
        }
    }
    /// Read the digits a number must have here.
    /// @return False when there are none.
    bool digits();
    /// Read a word.
    /// @param text The word.
    /// @return False when it is another.
    bool word(const char* text);
    /// The value of a base64 digit.
    /// @param code The character.
    /// @return It, or 64 for another character.
    static u32 sextet(u32 code);
    /// Read what follows a backslash. A high half of a pair joins the low one escaped right behind
    /// it. Any other half stays alone, as Python keeps it.
    /// @param code Receives the last code point.
    /// @param use Called with those before it.
    /// @return False for malformed JSON.
    template <class Use> bool escaped(u32& code, Use use)
    {
        const int e = source_.next();
        if (e != 'u') {
            return control(e, code);
        }
        if (!hex4(code)) {
            return false;
        }
        while (code >= 0xd800 && code < 0xdc00 && source_.peek() == '\\') {
            source_.next();
            const int f = source_.next();
            if (f != 'u') {
                use(code);
                return control(f, code);
            }
            u32 low = 0;
            if (!hex4(low)) {
                return false;
            }
            if (low >= 0xdc00 && low < 0xe000) {
                code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                return true;
            }
            use(code);
            code = low;
        }
        return true;
    }
    /// Read the rest of a character of more than one byte.
    /// @param code Its first byte, and then its code point.
    /// @return False when it isn't UTF-8.
    bool encoded(u32& code);
    /// The character a letter stands for behind a backslash.
    /// @param letter The letter.
    /// @param code Receives the character.
    /// @return False when it stands for none.
    static bool control(int letter, u32& code);
    /// Read four hexadecimal digits.
    /// @param code Receives their value.
    /// @return False when they aren't.
    bool hex4(u32& code);

    /// The document.
    Source source_;
};
} // namespace opxy::platform::project_json
