/// @file
/// @brief The parts of the JSON reader that need no template.
#include "ProjectJson.hpp"

namespace opxy::platform::project_json {
void Text::add(u32 code)
{
    const u32 follow = code < 0x80 ? 0 : code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
    const u32 at = length;
    length += 1 + follow;
    if (length > kBytes) {
        if (at <= kBytes) {
            bytes[at] = 0;
        }
        return;
    }
    bytes[at] = static_cast<char>(follow ? (0xff00U >> (follow + 1)) | code >> (6 * follow) : code);
    for (u32 i = 1; i <= follow; ++i) {
        bytes[at + i] = static_cast<char>(0x80 | (code >> (6 * (follow - i)) & 0x3f));
    }
}

int Source::peek()
{
    return at_ < have_ || refill() ? chunk[at_] : -1;
}
int Source::next()
{
    const int c = peek();
    if (c >= 0) {
        ++at_;
    }
    return c;
}
u32 Source::nextChunk()
{
    at_ = have_;
    peek();
    return have_;
}
bool Source::refill()
{
    at_ = 0;
    have_ = 0;
    if (!ended_) {
        have_ = entry_ ? entry_->read(chunk, kChunkBytes)
                       : stock<u32(void*, u32, u32, project_file::File*)>(OPXY_STOCK(8fed05bc))(
                             chunk, 1, kChunkBytes, file_);
        total_ += have_;
        ended_ = !have_ || total_ > limit_;
    }
    have_ = ended_ ? 0 : have_;
    return have_ != 0;
}

int Parser::peek()
{
    for (int c = source_.peek(); c == ' ' || c == '\t' || c == '\n' || c == '\r';
         c = source_.peek()) {
        source_.next();
    }
    return source_.peek();
}

bool Parser::atNumber()
{
    const int c = peek();
    return c == '-' || isDigit(c);
}

bool Parser::end()
{
    return peek() < 0 && source_.whole();
}

bool Parser::string(Text& text)
{
    text.length = 0;
    const bool read = eachCode([&](u32 code) {
        text.add(code);
    });
    if (text.length <= Text::kBytes) {
        text.bytes[text.length] = 0;
    }
    return read;
}

bool Parser::text(Text& text)
{
    text.length = 0;
    return peek() == '"' ? string(text) : skip();
}

bool Parser::number(Number& n)
{
    n = {true, peek() == '-', 0};
    if (n.negative) {
        source_.next();
    }
    const int first = source_.next();
    if (!isDigit(first)) {
        return false;
    }
    n.magnitude = static_cast<u32>(first - '0');
    while (first != '0' && isDigit(source_.peek())) {
        const u32 d = static_cast<u32>(source_.next() - '0');
        n.magnitude = n.magnitude > (0xffffffffU - d) / 10 ? 0xffffffffU : n.magnitude * 10 + d;
    }
    if (source_.peek() == '.') {
        source_.next();
        n.integer = false;
        if (!digits()) {
            return false;
        }
    }
    if (source_.peek() == 'e' || source_.peek() == 'E') {
        source_.next();
        n.integer = false;
        if (source_.peek() == '+' || source_.peek() == '-') {
            source_.next();
        }
        return digits();
    }
    return true;
}

bool Parser::natural(u32& value, bool& ok)
{
    ok = false;
    if (!atNumber()) {
        return skip();
    }
    Number n = {};
    if (!number(n)) {
        return false;
    }
    ok = n.integer && (!n.negative || !n.magnitude);
    value = n.magnitude;
    return true;
}

bool Parser::skip(u32 depth)
{
    const int c = peek();
    if (c == '"') {
        return eachCode([](u32) {
        });
    }
    if (c == '-' || isDigit(c)) {
        Number n = {};
        return number(n);
    }
    if (c == 't') {
        return word("true");
    }
    if (c == 'f') {
        return word("false");
    }
    if (c == 'n') {
        return word("null");
    }
    if (!depth) {
        return false;
    }
    const auto item = [&] {
        return skip(depth - 1);
    };
    return c == '{' ? object([&](const Text&) {
        return item();
    })
                    : array(item);
}

bool Parser::digits()
{
    if (!isDigit(source_.peek())) {
        return false;
    }
    while (isDigit(source_.peek())) {
        source_.next();
    }
    return true;
}

bool Parser::word(const char* text)
{
    while (*text) {
        if (source_.next() != *text++) {
            return false;
        }
    }
    return true;
}

u32 Parser::sextet(u32 code)
{
    if (code >= 'A' && code <= 'Z') {
        return code - 'A';
    }
    if (code >= 'a' && code <= 'z') {
        return code - 'a' + 26;
    }
    if (code >= '0' && code <= '9') {
        return code - '0' + 52;
    }
    return code == '+' ? 62 : code == '/' ? 63 : 64;
}

bool Parser::encoded(u32& code)
{
    const u32 follow = code >= 0xc2 && code <= 0xdf   ? 1
                       : code >= 0xe0 && code <= 0xef ? 2
                       : code >= 0xf0 && code <= 0xf4 ? 3
                                                      : 0;
    if (!follow) {
        return false;
    }
    code &= 0x3fU >> follow;
    for (u32 i = 0; i < follow; ++i) {
        const int c = source_.next();
        if (c < 0 || (c & 0xc0) != 0x80) {
            return false;
        }
        code = code << 6 | static_cast<u32>(c & 0x3f);
    }
    return code >= kLeast[follow] && code <= 0x10ffff && !(code >= 0xd800 && code < 0xe000);
}

bool Parser::control(int letter, u32& code)
{
    for (u32 i = 0; kLetters[i]; ++i) {
        if (letter == kLetters[i]) {
            code = static_cast<unsigned char>(kCodes[i]);
            return true;
        }
    }
    return false;
}

bool Parser::hex4(u32& code)
{
    code = 0;
    for (u32 i = 0; i < 4; ++i) {
        const int c = source_.next();
        const int letter = c | 0x20;
        const int digit = isDigit(c)                       ? c - '0'
                          : letter >= 'a' && letter <= 'f' ? letter - 'a' + 10
                                                           : -1;
        if (digit < 0) {
            return false;
        }
        code = code << 4 | static_cast<u32>(digit);
    }
    return true;
}
} // namespace opxy::platform::project_json
