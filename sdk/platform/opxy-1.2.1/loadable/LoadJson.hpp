/// @file
/// @brief Bounded JSON tokenization over caller-owned buffers. No heap or I/O.
#pragma once

#include <opxy/core/Types.hpp>

namespace opxy::platform::contract {
/// @var kTokens
/// The most values a package's manifest has, keys included.
/// @var kDepth
/// The deepest nesting.
inline constexpr u32 kTokens = 2048, kDepth = 16;
/// A token's type.
enum Type : u32 {
    /// An object; its keys and values follow, in turn.
    Object = 1,
    /// An array; its values follow.
    Array,
    /// A string or an object's key.
    String,
    /// A number, not converted (integer).
    Number,
    /// The literal true.
    True,
    /// The literal false.
    False,
    /// The literal null.
    Null,
};
// A value: its bytes [start, end) (a string's without its quotes), its type and, for a
// container, the token after its last member (next); every token's next is the one after it.
/// A value in the text.
struct Token {
    /// @var start
    /// The offset of the value's first byte, for a string the one after its quote.
    /// @var end
    /// The offset after the value's last byte, for a string its closing quote's.
    /// @var next
    /// The token after this one and all it holds.
    /// @var type
    /// The value's Type.
    u32 start, end, next, type;
};
/// A text being read, and its tokens. Token 0 is the whole value, so 0 also stands for "none".
struct Json {
    /// The text, which the caller keeps for as long as the tokens are used.
    const unsigned char* text;
    /// @var bytes
    /// The text's bytes.
    /// @var at
    /// The offset reached.
    /// @var count
    /// The tokens so far.
    u32 bytes, at, count;
    /// The caller's array for them.
    Token* tokens;
    /// How many it has room for.
    u32 room;
    /// False once anything was malformed, too deep or without room.
    bool ok;
};
/// Whether a character is JSON's white space.
/// @param c The character.
/// @return True for a space, tab, newline or carriage return.
static bool space(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}
/// Move past white space.
/// @param j The text; its `at` is moved.
static void skipSpace(Json& j)
{
    while (j.at < j.bytes && space(j.text[j.at])) {
        ++j.at;
    }
}
/// Whether a character is a decimal digit.
/// @param c The character.
/// @return True for 0-9.
static bool digit(unsigned char c)
{
    return c >= '0' && c <= '9';
}
/// What character and hexQuad give for a malformed one; no code point has this value.
inline constexpr u32 kBadCharacter = ~0u;
/// Read the four hex digits of a \\u escape.
/// @param text The text.
/// @param at The first digit's offset, moved past those read.
/// @param end The offset after the string's last byte.
/// @return Their value, or kBadCharacter.
static u32 hexQuad(const unsigned char* text, u32& at, u32 end)
{
    if (end - at < 4) {
        return kBadCharacter;
    }
    u32 value = 0;
    for (u32 i = 0; i < 4; ++i) {
        const unsigned char c = text[at++];
        value <<= 4;
        if (digit(c)) {
            value |= c - '0';
        } else if (c >= 'a' && c <= 'f') {
            value |= c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            value |= c - 'A' + 10;
        } else {
            return kBadCharacter;
        }
    }
    return value;
}
/// Read one JSON string character, including escaped code points, without allocating.
/// @param text The text.
/// @param at The character's offset, moved past it.
/// @param end The offset after the last byte it may use.
/// @return The code point, or kBadCharacter for a bad escape, control character or UTF-8 sequence.
static u32 character(const unsigned char* text, u32& at, u32 end)
{
    const unsigned char lead = text[at++];
    if (lead == '\\') {
        if (at == end) {
            return kBadCharacter;
        }
        switch (const unsigned char escape = text[at++]) {
            case '"':
            case '\\':
            case '/':
                return escape;
            case 'b':
                return '\b';
            case 'f':
                return '\f';
            case 'n':
                return '\n';
            case 'r':
                return '\r';
            case 't':
                return '\t';
            case 'u': {
                const u32 high = hexQuad(text, at, end);
                if (high < 0xd800 || high > 0xdbff || end - at < 6 || text[at] != '\\' ||
                    text[at + 1] != 'u') {
                    return high;
                }
                u32 next = at + 2;
                const u32 low = hexQuad(text, next, end);
                if (low < 0xdc00 || low > 0xdfff) {
                    return high;
                }
                at = next;
                return 0x10000 + ((high - 0xd800) << 10) + (low - 0xdc00);
            }
            default:
                return kBadCharacter;
        }
    }
    if (lead < 0x20) {
        return kBadCharacter;
    }
    if (lead < 0x80) {
        return lead;
    }
    if (lead < 0xc2 || lead > 0xf4) {
        return kBadCharacter;
    }
    const u32 tail = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
    if (end - at < tail) {
        return kBadCharacter;
    }
    u32 value = lead & (0x7f >> (tail + 1));
    for (u32 i = 0; i < tail; ++i) {
        const unsigned char c = text[at++];
        if ((c & 0xc0) != 0x80) {
            return kBadCharacter;
        }
        value = value << 6 | (c & 0x3f);
    }
    if (value < (tail == 1   ? 0x80u
                 : tail == 2 ? 0x800u
                             : 0x10000u) ||
        value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) {
        return kBadCharacter;
    }
    return value;
}
/// Read a literal.
/// @param j The text, at its first character; its `at` is moved.
/// @param word true, false or null.
/// @return False when the text has something else.
static bool literal(Json& j, const char* word)
{
    for (u32 i = 0; word[i]; ++i, ++j.at) {
        if (j.at >= j.bytes || j.text[j.at] != static_cast<unsigned char>(word[i])) {
            return false;
        }
    }
    return true;
}
static u32 value(Json& j, u32 depth);
/// Whether two keys are the same once their escapes are read.
/// @param j The parsed text.
/// @param a One key's token.
/// @param b The other's.
/// @return True when they are.
static bool sameKey(const Json& j, u32 a, u32 b)
{
    const Token& x = j.tokens[a];
    const Token& y = j.tokens[b];
    u32 i = x.start;
    u32 k = y.start;
    while (i < x.end && k < y.end) {
        if (character(j.text, i, x.end) != character(j.text, k, y.end)) {
            return false;
        }
    }
    return i == x.end && k == y.end;
}
/// An object naming a key twice (refused, as tooling/contract.py refuses it). Its keys go in short
/// lists by a sum of their characters, so an object of thousands takes no longer for each.
/// @param j The parsed text.
/// @param object The object's token.
/// @return True when it does.
static bool repeated(const Json& j, u32 object)
{
    const u32 kLists = 64;
    u32 lists[kLists] = {};
    const u32 end = j.tokens[object].next;
    bool twice = false;
    for (u32 key = object + 1; key < end; key = j.tokens[key + 1].next) {
        Token& t = j.tokens[key];
        u32 sum = 0;
        for (u32 at = t.start; at < t.end;) {
            sum = sum * 31 + character(j.text, at, t.end);
        }
        u32& list = lists[sum % kLists];
        for (u32 other = list; other && !twice; other = j.tokens[other].next) {
            twice = sameKey(j, key, other);
        }
        t.next = list; // a key's own is always the token after it, so it can hold the list
        list = key;
    }
    for (u32 key = object + 1; key < end; key = j.tokens[key + 1].next) {
        j.tokens[key].next = key + 1;
    }
    return twice;
}
/// Add a token that ends where it starts, for the caller to finish.
/// @param j The text; its `ok` is cleared when it is full.
/// @param type The token's Type.
/// @param start The value's offset.
/// @return The token's index, or 0 when there is no room.
static u32 add(Json& j, u32 type, u32 start)
{
    if (j.count == j.room) {
        j.ok = false;
        return 0;
    }
    j.tokens[j.count] = Token{start, start, j.count + 1, type};
    return j.count++;
}
/// Read a string to its closing quote.
/// @param j The text, at the opening quote; its `at` is moved past the closing one.
/// @return False when it is malformed or not closed.
static bool string(Json& j)
{ // at the opening quote
    ++j.at;
    while (j.at < j.bytes) {
        if (j.text[j.at] == '"') {
            ++j.at;
            return true;
        }
        if (character(j.text, j.at, j.bytes) == kBadCharacter) {
            return false;
        }
    }
    return false;
}
/// Read a number in JSON's grammar, without its value.
/// @param j The text, at its first character; its `at` is moved.
/// @return False when it is malformed.
static bool number(Json& j)
{
    if (j.at < j.bytes && j.text[j.at] == '-') {
        ++j.at;
    }
    if (j.at >= j.bytes || !digit(j.text[j.at])) {
        return false;
    }
    if (j.text[j.at] == '0') {
        ++j.at;
    } else {
        while (j.at < j.bytes && digit(j.text[j.at])) {
            ++j.at;
        }
    }
    if (j.at < j.bytes && j.text[j.at] == '.') {
        ++j.at;
        if (j.at >= j.bytes || !digit(j.text[j.at])) {
            return false;
        }
        while (j.at < j.bytes && digit(j.text[j.at])) {
            ++j.at;
        }
    }
    if (j.at < j.bytes && (j.text[j.at] == 'e' || j.text[j.at] == 'E')) {
        ++j.at;
        if (j.at < j.bytes && (j.text[j.at] == '+' || j.text[j.at] == '-')) {
            ++j.at;
        }
        if (j.at >= j.bytes || !digit(j.text[j.at])) {
            return false;
        }
        while (j.at < j.bytes && digit(j.text[j.at])) {
            ++j.at;
        }
    }
    return true;
}
/// One value at j.at (after spaces): its token, its subtree after it; j.ok false when malformed.
/// @param j The text.
/// @param depth The nesting so far, 0 for the whole value.
/// @return The value's token.
static u32 value(Json& j, u32 depth)
{
    skipSpace(j);
    if (!j.ok || j.at >= j.bytes || depth > kDepth) {
        j.ok = false;
        return 0;
    }
    const unsigned char c = j.text[j.at];
    const u32 start = j.at;
    if (c == '{' || c == '[') {
        const unsigned char close = c == '{' ? '}' : ']';
        const u32 t = add(j, c == '{' ? Object : Array, start);
        ++j.at;
        skipSpace(j);
        if (j.at < j.bytes && j.text[j.at] == close) {
            ++j.at;
        } else {
            while (j.ok) {
                if (c == '{') {
                    skipSpace(j);
                    if (j.at >= j.bytes || j.text[j.at] != '"') {
                        break;
                    }
                    const u32 k = add(j, String, j.at + 1);
                    if (!j.ok || !string(j)) {
                        break;
                    }
                    j.tokens[k].end = j.at - 1;
                    skipSpace(j);
                    if (j.at >= j.bytes || j.text[j.at] != ':') {
                        break;
                    }
                    ++j.at;
                }
                value(j, depth + 1);
                skipSpace(j);
                if (!j.ok || j.at >= j.bytes) {
                    break;
                }
                if (j.text[j.at] == ',') {
                    ++j.at;
                    continue;
                }
                if (j.text[j.at] == close) {
                    ++j.at;
                    if (j.ok) {
                        j.tokens[t].end = j.at;
                        j.tokens[t].next = j.count;
                        if (c == '{' && repeated(j, t)) {
                            j.ok = false;
                        }
                    }
                    return t;
                }
                break;
            }
            j.ok = false;
            return 0;
        }
        if (j.ok) {
            j.tokens[t].end = j.at;
            j.tokens[t].next = j.count;
        }
        return t;
    }
    u32 type = Number;
    bool good;
    if (c == '"') {
        type = String;
        good = string(j);
    } else if (c == 't') {
        type = True;
        good = literal(j, "true");
    } else if (c == 'f') {
        type = False;
        good = literal(j, "false");
    } else if (c == 'n') {
        type = Null;
        good = literal(j, "null");
    } else {
        good = number(j);
    }
    const u32 t = add(j, type, type == String ? start + 1 : start);
    if (!good) {
        j.ok = false;
    }
    if (j.ok) {
        j.tokens[t].end = type == String ? j.at - 1 : j.at;
    }
    return t;
}
/// The most values a text can have: each but the first follows one of these characters.
/// @param text The text.
/// @param bytes The text's bytes.
/// @return How many tokens parse needs at most.
static u32 valuesIn(const unsigned char* text, u32 bytes)
{
    u32 n = 1;
    for (u32 i = 0; i < bytes; ++i) {
        n += text[i] == '{' || text[i] == '[' || text[i] == ',' || text[i] == ':';
    }
    return n;
}
/// The whole text as one value: true when well formed (within kDepth levels and the room there is).
/// @param j Receives the text and its tokens.
/// @param text The text.
/// @param bytes The text's bytes.
/// @param tokens Room for its values.
/// @param room How many: valuesIn is always enough.
/// @return True when it is well formed.
static bool parse(Json& j, const unsigned char* text, u32 bytes, Token* tokens, u32 room = kTokens)
{
    j = Json{text, bytes, 0, 0, tokens, room, true};
    value(j, 0);
    skipSpace(j);
    return j.ok && j.at == j.bytes;
}
/// A string token equals an ASCII contract name or value.
/// @param j The parsed text.
/// @param t The token.
/// @param s The name or value.
/// @return True when they are equal; false for a token that isn't a string.
static bool equals(const Json& j, u32 t, const char* s)
{
    const Token& k = j.tokens[t];
    if (k.type != String) {
        return false;
    }
    for (u32 i = k.start; i < k.end; ++s) {
        if (!*s || character(j.text, i, k.end) != static_cast<unsigned char>(*s)) {
            return false;
        }
    }
    return !*s;
}
/// A string token's text, as it is written, starts or ends with `s`. Token 0, the whole value, does
/// neither.
/// @param j The parsed text.
/// @param t The token.
/// @param s The text to look for.
/// @param last True for the end, false for the start.
/// @return True when it does.
static bool matches(const Json& j, u32 t, const char* s, bool last)
{
    const Token& k = j.tokens[t];
    u32 n = 0;
    while (s[n]) {
        ++n;
    }
    if (k.type != String || k.end - k.start < n) {
        return false;
    }
    const unsigned char* const p = j.text + (last ? k.end - n : k.start);
    while (n && p[n - 1] == static_cast<unsigned char>(s[n - 1])) {
        --n;
    }
    return !n;
}
/// Whether a string token's text, as it is written, starts with `s`.
/// @param j The parsed text.
/// @param t The token.
/// @param s The text to look for.
/// @return True when it does.
static bool startsWith(const Json& j, u32 t, const char* s)
{
    return matches(j, t, s, false);
}
/// Whether a string token's text, as it is written, ends with `s`.
/// @param j The parsed text.
/// @param t The token.
/// @param s The text to look for.
/// @return True when it does.
static bool endsWith(const Json& j, u32 t, const char* s)
{
    return matches(j, t, s, true);
}
/// An object's member `key`: its value's token, or 0.
/// @param j The parsed text.
/// @param object The object's token.
/// @param key The member's name.
/// @return The value's token, or 0 when it has none or isn't an object.
static u32 member(const Json& j, u32 object, const char* key)
{
    if (j.tokens[object].type != Object) {
        return 0;
    }
    for (u32 t = object + 1; t < j.tokens[object].next; t = j.tokens[t + 1].next) {
        if (equals(j, t, key)) {
            return t + 1;
        }
    }
    return 0;
}
/// A non-negative integer (no sign, fraction or exponent), at most 0x7fffffff (larger saturates).
/// @param j The parsed text.
/// @param t The token.
/// @param out Receives the value.
/// @return False when the token is anything else.
static bool integer(const Json& j, u32 t, u32& out)
{
    const Token& k = j.tokens[t];
    if (k.type != Number || j.text[k.start] == '-') {
        return false;
    }
    out = 0;
    for (u32 i = k.start; i < k.end; ++i) {
        if (!digit(j.text[i])) {
            return false;
        }
        out = out > (0x7fffffffu - 9) / 10 ? 0x7fffffffu : out * 10 + (j.text[i] - '0');
    }
    return true;
}
} // namespace opxy::platform::contract
