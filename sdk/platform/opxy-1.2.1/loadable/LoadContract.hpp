/// @file
/// @brief The contract's JSON files: a bounded reader, the rules for each file, and the start's
/// plan from them.
#pragma once

#include "LoadBytes.hpp"
#include "LoadStock.hpp"

namespace {

// BEGIN contract
// The contract's JSON files (tooling/contract.py, the reference): a bounded reader, the
// rules for settings.json, next-start.json and state.json, the numbering of new mods and
// the start's plan; state.json as the loader writes it. No stock call, no allocation: the
// caller passes the file's bytes and a token array (tests/test_loadable.py runs this on
// the host against contract.py).
namespace contract {
/// @var kJsonBytes
/// The largest contract file read, in bytes; a longer one is Invalid.
/// @var kTokens
/// The most values in a text, keys included.
/// @var kMaxHeld
/// The most mods whose numbers the state file may hold.
/// @var kMaxSkipped
/// The most packages it may skip.
/// @var kMaxIds
/// The most enabled mods the settings may name.
/// @var kMaxNeeds
/// The most capabilities a manifest may need.
/// @var kDepth
/// The deepest nesting.
const u32 kJsonBytes = 32768, kTokens = 2048, kMaxHeld = 256, kMaxSkipped = 32, kMaxIds = 256,
          kMaxNeeds = 32, kDepth = 16;
/// How reading a contract file went.
enum How : u32 {
    /// Read, with a schema version this runtime knows.
    FileOk = 0,
    /// There is no such file.
    FileMissing,
    /// Too long, not JSON, of another schema, or with a value that isn't allowed.
    FileInvalid,
    /// Good, but of a later schema version.
    FileTooNew,
};
/// Each How's name in the log and the status files.
const char* const kHows[] = {"ok", "missing", "invalid", "too-new"};
/// A token's type.
enum Type : u32 {
    /// An object; its keys and values follow, in turn.
    TokenObject = 1,
    /// An array; its values follow.
    TokenArray,
    /// A string or an object's key.
    TokenString,
    /// A number, not converted (integer).
    TokenNumber,
    /// The literal true.
    TokenTrue,
    /// The literal false.
    TokenFalse,
    /// The literal null.
    TokenNull,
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
    /// The caller's array of kTokens tokens.
    Token* tokens;
    /// False once anything was malformed or past a limit.
    bool ok;
};
/// Whether a character is JSON's white space.
/// @param c The character.
/// @return True for a space, tab, newline or carriage return.
bool space(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}
/// Move past white space.
/// @param j The text; its `at` is moved.
void skipSpace(Json& j)
{
    while (j.at < j.bytes && space(j.text[j.at])) {
        ++j.at;
    }
}
/// Whether a character is a decimal digit.
/// @param c The character.
/// @return True for 0-9.
bool digit(unsigned char c)
{
    return c >= '0' && c <= '9';
}
/// What character and hexQuad give for a malformed one; no code point has this value.
const u32 kBadCharacter = ~0u;
/// Read the four hex digits of a \\u escape.
/// @param text The text.
/// @param at The first digit's offset, moved past those read.
/// @param end The offset after the string's last byte.
/// @return Their value, or kBadCharacter.
u32 hexQuad(const unsigned char* text, u32& at, u32 end)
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
u32 character(const unsigned char* text, u32& at, u32 end)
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
bool literal(Json& j, const char* word)
{
    for (u32 i = 0; word[i]; ++i, ++j.at) {
        if (j.at >= j.bytes || j.text[j.at] != static_cast<unsigned char>(word[i])) {
            return false;
        }
    }
    return true;
}
/// One value at j.at (after spaces): its token, its subtree after it; j.ok false when malformed.
/// @param j The text.
/// @param depth The nesting so far, 0 for the whole value.
/// @return The value's token.
u32 value(Json& j, u32 depth);
/// Whether two keys are the same once their escapes are read.
/// @param j The parsed text.
/// @param a One key's token.
/// @param b The other's.
/// @return True when they are.
bool sameKey(const Json& j, u32 a, u32 b)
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
/// An object naming a key twice (refused, as tooling/contract.py refuses it).
/// @param j The parsed text.
/// @param object The object's token.
/// @return True when it does.
bool repeated(const Json& j, u32 object)
{
    for (u32 a = object + 1; a < j.tokens[object].next; a = j.tokens[a + 1].next) {
        for (u32 b = j.tokens[a + 1].next; b < j.tokens[object].next; b = j.tokens[b + 1].next) {
            if (sameKey(j, a, b)) {
                return true;
            }
        }
    }
    return false;
}
/// Add a token that ends where it starts, for the caller to finish.
/// @param j The text; its `ok` is cleared when it is full.
/// @param type The token's Type.
/// @param start The value's offset.
/// @return The token's index, or 0 when there is no room.
u32 add(Json& j, u32 type, u32 start)
{
    if (j.count == kTokens) {
        j.ok = false;
        return 0;
    }
    j.tokens[j.count] = Token{start, start, j.count + 1, type};
    return j.count++;
}
/// Read a string to its closing quote.
/// @param j The text, at the opening quote; its `at` is moved past the closing one.
/// @return False when it is malformed or not closed.
bool string(Json& j)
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
bool number(Json& j)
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
u32 value(Json& j, u32 depth)
{
    skipSpace(j);
    if (!j.ok || j.at >= j.bytes || depth > kDepth) {
        j.ok = false;
        return 0;
    }
    const unsigned char c = j.text[j.at];
    const u32 start = j.at;
    if (c == '{' || c == '[') {
        const u32 t = add(j, c == '{' ? TokenObject : TokenArray, start);
        ++j.at;
        skipSpace(j);
        if (j.at < j.bytes && j.text[j.at] == static_cast<unsigned char>(c == '{' ? '}' : ']')) {
            ++j.at;
        } else {
            while (j.ok) {
                if (c == '{') {
                    skipSpace(j);
                    if (j.at >= j.bytes || j.text[j.at] != '"') {
                        break;
                    }
                    const u32 k = add(j, TokenString, j.at + 1);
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
                if (j.text[j.at] == static_cast<unsigned char>(c == '{' ? '}' : ']')) {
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
    u32 type = TokenNumber;
    bool good;
    if (c == '"') {
        type = TokenString;
        good = string(j);
    } else if (c == 't') {
        type = TokenTrue;
        good = literal(j, "true");
    } else if (c == 'f') {
        type = TokenFalse;
        good = literal(j, "false");
    } else if (c == 'n') {
        type = TokenNull;
        good = literal(j, "null");
    } else {
        good = number(j);
    }
    const u32 t = add(j, type, type == TokenString ? start + 1 : start);
    if (!good) {
        j.ok = false;
    }
    if (j.ok) {
        j.tokens[t].end = type == TokenString ? j.at - 1 : j.at;
    }
    return t;
}
/// The whole text as one value: true when well formed (within kTokens values and kDepth levels).
/// @param j Receives the text and its tokens.
/// @param text The text.
/// @param bytes The text's bytes.
/// @param tokens Room for kTokens tokens.
/// @return True when it is well formed.
bool parse(Json& j, const unsigned char* text, u32 bytes, Token* tokens)
{
    j = Json{text, bytes, 0, 0, tokens, true};
    value(j, 0);
    skipSpace(j);
    return j.ok && j.at == j.bytes;
}
/// A string token equals an ASCII contract name or value.
/// @param j The parsed text.
/// @param t The token.
/// @param s The name or value.
/// @return True when they are equal; false for a token that isn't a string.
bool equals(const Json& j, u32 t, const char* s)
{
    const Token& k = j.tokens[t];
    if (k.type != TokenString) {
        return false;
    }
    for (u32 i = k.start; i < k.end; ++s) {
        if (!*s || character(j.text, i, k.end) != static_cast<unsigned char>(*s)) {
            return false;
        }
    }
    return !*s;
}
/// An object's member `key`: its value's token, or 0.
/// @param j The parsed text.
/// @param object The object's token.
/// @param key The member's name.
/// @return The value's token, or 0 when it has none or isn't an object.
u32 member(const Json& j, u32 object, const char* key)
{
    if (j.tokens[object].type != TokenObject) {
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
bool integer(const Json& j, u32 t, u32& out)
{
    const Token& k = j.tokens[t];
    if (k.type != TokenNumber || j.text[k.start] == '-') {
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
/// A mod id (tooling/contract.py ID) as a string token: copied NUL-padded into id.
/// @param j The parsed file.
/// @param t The string's token.
/// @param id Receives kIdBytes; what it holds after a refusal is not an ID.
/// @return False when the string is no mod ID.
bool modId(const Json& j, u32 t, char* id)
{
    const Token& k = j.tokens[t];
    if (k.type != TokenString || k.start == k.end) {
        return false;
    }
    u32 n = 0;
    for (u32 at = k.start; at < k.end;) {
        const u32 c = character(j.text, at, k.end);
        if (n == 15 || !((c >= 'a' && c <= 'z') || (n && ((c >= '0' && c <= '9') || c == '_')))) {
            return false;
        }
        id[n++] = static_cast<char>(c);
    }
    while (n < 16) {
        id[n++] = 0;
    }
    return true;
}
/// A contract file: 0 (its object's token) with how FileOk or FileTooNew, else how says why not.
/// bytes == ~0u: no file.
/// @param j Set up for the text and filled with its tokens.
/// @param text The file's bytes.
/// @param bytes How many.
/// @param tokens Room for kTokens tokens.
/// @param schema The schema the file must name.
/// @return How it went; what only one file has is for the caller to check.
How open(Json& j, const unsigned char* text, u32 bytes, Token* tokens, const char* schema)
{
    if (bytes == ~0u) {
        return FileMissing;
    }
    u32 version;
    if (bytes > kJsonBytes || !parse(j, text, bytes, tokens) || j.tokens[0].type != TokenObject) {
        return FileInvalid;
    }
    const u32 s = member(j, 0, "schema");
    const u32 v = member(j, 0, "schema_version");
    if (!s || !equals(j, s, schema) || !v || !integer(j, v, version) || !version) {
        return FileInvalid;
    }
    return version > 1 ? FileTooNew : FileOk;
}
/// Orders two IDs bytewise, as state.json and the plan list them.
/// @param a An ID of kIdBytes.
/// @param b Another.
/// @return -1, 0 or 1, as a comes before b, is the same or comes after.
int compare(const char* a, const char* b)
{ // bytewise, NUL-padded ids
    for (u32 i = 0; i < 16; ++i) {
        if (a[i] != b[i]) {
            return static_cast<unsigned char>(a[i]) < static_cast<unsigned char>(b[i]) ? -1 : 1;
        }
    }
    return 0;
}
/// Copies all kIdBytes of an ID.
/// @param to Receives it.
/// @param from The ID.
void copyId(char* to, const char* from)
{
    for (u32 i = 0; i < 16; ++i) {
        to[i] = from[i];
    }
}

/// The pools a number comes from (tooling/contract.py NUMBER_POOLS), by state.json's names, and the
/// pages'. Stock reads a send track's effect number as its engine, so an engine and an effect never
/// share one; players are numbered apart.
enum Pools : u32 {
    /// Synths, drum kits and sample engines.
    PoolEngines = 0,
    /// Send effects.
    PoolEffects,
    /// Players.
    PoolPlayers,
    /// Screen pages.
    PoolPages,
    /// How many pools there are.
    PoolCount,
};
/// Each pool's key in state.json.
const char* const kPoolNames[PoolCount] = {"engine", "effect", "player", "page"};
/// The numbers mods may get from one pool.
struct Pool {
    /// The pool's numbers, 1-255, in the order they are tried.
    const u32* numbers;
    /// How many there are.
    u32 size;
    /// The numbers the base itself uses, a bit each.
    const u32* taken;
}; // taken: 8 words, a bit a number
/// A kind of mod this runtime loads (tooling/loadable/xymod.py KINDS): its code in a package's
/// head, its name in the manifest and the pool its number is from. A synth has two: its file has
/// parts of its own around the base's voices and page, or, with kWhole set as well, holds the whole
/// machine (MACH) as any other kind's does.
struct Kind {
    /// The code: kSynth, or a machine_kind value, with kWhole for a synth that is a whole machine.
    u32 code;
    /// The manifest's name for it.
    const char* name;
    /// The Pools value its number is from.
    u32 pool;
};
/// @var kSynth
/// The code of a synth whose file has parts of its own.
/// @var kWhole
/// The code of a synth whose file holds the whole machine.
const u32 kSynth = 0, kWhole = 16;
/// A mod and the numbers it holds from one start to the next, as state.json keeps them.
struct Held {
    /// Its ID, padded with NULs.
    char id[16];
    /// @var Held::number
    /// Its engine, effect or player number, 1-255.
    /// @var Held::page
    /// Its page number, 1-255.
    /// @var Held::pool
    /// The Pools value the number is from.
    u32 number, page, pool;
    /// Its installed package's kind, or null when there is none; not in state.json (assign).
    const Kind* kind;
    /// The base has the number it held, so this start gave it another; not in state.json.
    bool moved;
}; // kind: its installed package's, or null (assign)
/// Whether two pools' numbers must differ: engines' and effects' must, players' are apart.
/// @param a A Pools value.
/// @param b Another.
/// @return True when one number can't be in both.
bool sameSpace(u32 a, u32 b)
{
    return (a == PoolPlayers) == (b == PoolPlayers);
}
/// A package a start leaves out because a crash was blamed on it.
struct Skip {
    /// The mod's ID.
    char id[16];
    /// The package's CRC-32: a changed package isn't skipped.
    u32 crc;
    /// Why, NUL-padded: at most 23 of a-z, 0-9 and '-'.
    char reason[24];
};
/// What the start reads: the enabled ids (bytewise order), the held numbers and skips, the
/// one-shot request, and how each file read.
struct Start {
    /// The enabled mods' IDs.
    char enabled[kMaxIds][16];
    /// How many there are.
    u32 enabledCount;
    /// The mods that hold numbers, enabled or not, in bytewise order.
    Held held[kMaxHeld];
    /// How many there are.
    u32 heldCount;
    /// The packages to skip, in bytewise order.
    Skip skipped[kMaxSkipped];
    /// How many there are.
    u32 skippedCount;
    /// This start loads no mod: asked for by next-start.json, or after a crash or unfinished
    /// starts.
    bool noModules;
    /// @var Start::settings
    /// How settings.json was read.
    /// @var Start::nextStart
    /// How next-start.json was read.
    /// @var Start::state
    /// How state.json was read.
    How settings, nextStart, state;
    /// How many entries this start added, changed or dropped; nonzero, state.json is to be written.
    u32 given; // numbers given this start (state.json to write)
    /// How many of them were held numbers the base has taken.
    u32 moved;
    /// state.json is damaged, or a damaged one waits for repair: `held` is what could still be read
    /// of it. Those mods keep their numbers and stay silent, and none gets a new one.
    bool salvaged;
};
/// Inserts an ID into a list in bytewise order. The caller has checked that there is room.
/// @param ids The IDs, in order, with room for one more.
/// @param count How many; one more afterwards.
/// @param id The ID to insert.
void insertSorted(char (*ids)[16], u32& count, const char* id)
{
    u32 k = count++;
    for (; k && compare(ids[k - 1], id) > 0; --k) {
        copyId(ids[k], ids[k - 1]);
    }
    copyId(ids[k], id);
}
/// Reads settings.json: the mods whose "enabled" is true. One with a bad ID is left out.
/// @param o Receives the enabled IDs and how the file was read; none enabled unless that is Ok.
/// @param text The file's bytes.
/// @param bytes How many; ~0u when there is no file.
/// @param tokens Room for kTokens tokens.
void readSettings(Start& o, const unsigned char* text, u32 bytes, Token* tokens)
{
    Json j{};
    o.enabledCount = 0;
    o.settings = open(j, text, bytes, tokens, "open-xy.settings");
    if (o.settings != FileOk) {
        return;
    }
    const u32 modules = member(j, 0, "modules");
    const u32 options = member(j, 0, "options");
    if ((modules && j.tokens[modules].type != TokenObject) ||
        (options && j.tokens[options].type != TokenObject)) {
        o.settings = FileInvalid;
        return;
    }
    if (!modules) {
        return;
    }
    for (u32 t = modules + 1; t < j.tokens[modules].next; t = j.tokens[t + 1].next) {
        char id[16];
        const u32 on = member(j, t + 1, "enabled");
        if (!modId(j, t, id) || !on || j.tokens[on].type != TokenTrue) {
            continue;
        }
        if (o.enabledCount == kMaxIds) {
            o.settings = FileInvalid;
            o.enabledCount = 0;
            return;
        }
        insertSorted(o.enabled, o.enabledCount, id);
    }
}
/// Reads next-start.json. One of a later version counts as asking for no modules.
/// @param o Receives noModules and how the file was read.
/// @param text The file's bytes.
/// @param bytes How many; ~0u when there is no file.
/// @param tokens Room for kTokens tokens.
void readNextStart(Start& o, const unsigned char* text, u32 bytes, Token* tokens)
{
    Json j{};
    o.nextStart = open(j, text, bytes, tokens, "open-xy.next-start");
    const u32 n = o.nextStart == FileOk ? member(j, 0, "no_modules") : 0;
    o.noModules = o.nextStart == FileTooNew || (n && j.tokens[n].type == TokenTrue);
}
// The audio role is the sole owner of this marker. 0 means no unfinished start;
// a damaged or unsupported marker holds modules off until the record is acknowledged.
/// @var kInvalidStartup
/// What priorStartupAttempts gives for a damaged or unsupported marker.
/// @var kMaxStartupAttempts
/// Unfinished starts in a row after which a start loads no modules.
/// @var kStartupTicks
/// How long a start must run after the processors agreed to count as finished, in voice ticks (30
/// s).
const u32 kInvalidStartup = ~0u, kMaxStartupAttempts = 2, kStartupTicks = 30 * 3049;
/// How many starts before this one did not finish.
/// @param text The marker file's bytes.
/// @param bytes How many; ~0u when there is no marker.
/// @param tokens Room for kTokens tokens.
/// @return 0 for none, 1-kMaxStartupAttempts, or kInvalidStartup.
u32 priorStartupAttempts(const unsigned char* text, u32 bytes, Token* tokens)
{
    Json json{};
    const How how = open(json, text, bytes, tokens, "open-xy.starting");
    if (how == FileMissing) {
        return 0;
    }
    if (how != FileOk) {
        return kInvalidStartup;
    }
    const u32 field = member(json, 0, "attempts");
    u32 attempts;
    return field && integer(json, field, attempts) && attempts >= 1 &&
                   attempts <= kMaxStartupAttempts
               ? attempts
               : kInvalidStartup;
}
/// Whether this start must load no modules.
/// @param prior What priorStartupAttempts gave.
/// @return True at kMaxStartupAttempts, and for kInvalidStartup.
bool startupFallback(u32 prior)
{
    return prior >= kMaxStartupAttempts;
}
/// The count this start writes to its marker before it loads anything.
/// @param prior What priorStartupAttempts gave.
/// @param loadsModules Whether the plan loads any mod.
/// @return The count, or 0 to write no marker.
u32 armStartupAttempt(u32 prior, bool loadsModules)
{
    return loadsModules && !startupFallback(prior) ? prior + 1 : 0;
}
/// Whether a start has run long enough to clear its marker.
/// @param agreed Whether the processors have agreed what runs.
/// @param at When, in voice ticks.
/// @param now The time, in voice ticks.
/// @return True from kStartupTicks after it.
bool startupComplete(bool agreed, u32 at, u32 now)
{
    return agreed && now - at >= kStartupTicks;
}
/// Reads a CRC-32 written as eight lowercase hexadecimal digits.
/// @param j The parsed file.
/// @param t The value's token.
/// @param crc Receives the CRC-32.
/// @return False for anything else, with `crc` undefined.
bool crcText(const Json& j, u32 t, u32& crc)
{
    const Token& k = j.tokens[t];
    if (k.type != TokenString) {
        return false;
    }
    crc = 0;
    u32 at = k.start;
    for (u32 i = 0; i < 8; ++i) {
        if (at == k.end) {
            return false;
        }
        const u32 c = character(j.text, at, k.end);
        const bool numeral = c >= '0' && c <= '9';
        if (!numeral && !(c >= 'a' && c <= 'f')) {
            return false;
        }
        crc = crc << 4 | (numeral ? c - '0' : c - 'a' + 10);
    }
    return at == k.end;
}
/// A skip's reason: 1-23 of a-z, 0-9 and '-'.
/// @param j The parsed file.
/// @param t The value's token.
/// @param reason Receives 24 bytes, NUL-padded.
/// @return False for anything else.
bool reasonText(const Json& j, u32 t, char* reason)
{
    const Token& k = j.tokens[t];
    if (k.type != TokenString || k.start == k.end) {
        return false;
    }
    u32 n = 0;
    for (u32 at = k.start; at < k.end;) {
        const u32 c = character(j.text, at, k.end);
        if (n == 23 || !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
            return false;
        }
        reason[n++] = static_cast<char>(c);
    }
    while (n < 24) {
        reason[n++] = 0;
    }
    return true;
}
/// Adds one entry of state.json's "numbers" to the held ones.
/// @param o The start.
/// @param j The parsed file, or as much as holds the entry.
/// @param key The entry's ID token.
/// @param numbers Its value: a number from one pool, and a page.
/// @return False, with nothing added, for one out of shape or that shares an ID or a number.
bool addHeld(Start& o, const Json& j, u32 key, u32 numbers)
{
    Held h{};
    u32 n = 0;
    u32 named = 0;
    for (u32 pool = PoolEngines; pool < PoolPages; ++pool) {
        if (const u32 at = member(j, numbers, kPoolNames[pool])) {
            n = at, h.pool = pool, ++named;
        }
    }
    const u32 p = member(j, numbers, kPoolNames[PoolPages]);
    bool ok = o.heldCount < kMaxHeld && modId(j, key, h.id) && named == 1 && p &&
              integer(j, n, h.number) && integer(j, p, h.page) && h.number >= 1 &&
              h.number <= 255 && h.page >= 1 && h.page <= 255;
    for (u32 k = 0; ok && k < o.heldCount; ++k) {
        ok = compare(o.held[k].id, h.id) && o.held[k].page != h.page &&
             (o.held[k].number != h.number || !sameSpace(o.held[k].pool, h.pool));
    }
    if (ok) {
        o.held[o.heldCount++] = h;
    }
    return ok;
}
/// The numbers a damaged state.json still gives: every `"id": {"engine": n, "page": n}` in it, of
/// any pool, in order, wherever the damage is. Of two that share an ID or a number the first
/// counts.
/// @param o Receives them as its held numbers, and `salvaged`.
/// @param text The file's bytes.
/// @param bytes How many; more than kJsonBytes, or ~0u, reads as none.
/// @param tokens Room for kTokens tokens.
void salvageState(Start& o, const unsigned char* text, u32 bytes, Token* tokens)
{
    o.salvaged = true;
    o.heldCount = o.skippedCount = 0;
    if (bytes > kJsonBytes) {
        return;
    }
    for (u32 at = 0; at < bytes && o.heldCount < kMaxHeld;) {
        if (text[at] != '"') {
            ++at;
            continue;
        }
        Json j{};
        j.text = text;
        j.bytes = bytes;
        j.tokens = tokens;
        j.at = at++;
        j.ok = true;
        const u32 id = add(j, TokenString, j.at + 1);
        if (!string(j)) {
            continue;
        }
        j.tokens[id].end = j.at - 1;
        skipSpace(j);
        if (j.at >= bytes || text[j.at] != ':') {
            continue; // the next quote may open a string all the same: one may be missing
        }
        ++j.at;
        skipSpace(j);
        at = j.at;
        // A hold's numbers are the innermost object: anything longer is not read twice.
        u32 end = at;
        while (end < bytes && text[end] != '}') {
            ++end;
        }
        if (at >= bytes || text[at] != '{' || end == bytes) {
            continue;
        }
        j.bytes = end + 1;
        const u32 numbers = value(j, 0);
        if (j.ok) {
            addHeld(o, j, id, numbers);
        }
        at = j.ok ? j.at : at + 1;
    }
}
/// Reads state.json. One bad entry, or two that share a number, makes the whole file Invalid.
/// @param o Receives the held numbers, the skips and how the file was read; when it is Invalid,
/// only the numbers salvageState finds.
/// @param text The file's bytes.
/// @param bytes How many; ~0u when there is no file.
/// @param tokens Room for kTokens tokens.
void readState(Start& o, const unsigned char* text, u32 bytes, Token* tokens)
{
    Json j{};
    o.heldCount = o.skippedCount = 0;
    o.salvaged = false;
    o.state = open(j, text, bytes, tokens, "open-xy.state");
    if (o.state != FileOk && o.state != FileTooNew) {
        if (o.state == FileInvalid) {
            salvageState(o, text, bytes, tokens);
        }
        return;
    }
    const u32 numbers = member(j, 0, "numbers");
    const u32 skipped = member(j, 0, "skipped");
    bool ok = (!numbers || j.tokens[numbers].type == TokenObject) &&
              (!skipped || j.tokens[skipped].type == TokenObject);
    for (u32 t = numbers + 1; ok && numbers && t < j.tokens[numbers].next;
         t = j.tokens[t + 1].next) {
        ok = addHeld(o, j, t, t + 1);
    }
    for (u32 t = skipped + 1; ok && skipped && t < j.tokens[skipped].next;
         t = j.tokens[t + 1].next) {
        Skip s{};
        const u32 c = member(j, t + 1, "crc32");
        const u32 r = member(j, t + 1, "reason");
        ok = o.skippedCount < kMaxSkipped && modId(j, t, s.id) && c && crcText(j, c, s.crc) && r &&
             reasonText(j, r, s.reason);
        for (u32 k = 0; ok && k < o.skippedCount; ++k) {
            ok = compare(o.skipped[k].id, s.id) != 0;
        }
        if (ok) {
            o.skipped[o.skippedCount++] = s;
        }
    }
    if (!ok) {
        o.state = FileInvalid;
        salvageState(o, text, bytes, tokens);
    }
}
/// Sets crash.json's "unattributed_in_a_row" to 0 where it stands, its length kept with spaces.
/// @param text The file's bytes, changed.
/// @param bytes How many; ~0u when there is no file.
/// @param tokens Room for kTokens tokens.
/// @return False when there is nothing to change.
bool endRow(unsigned char* text, u32 bytes, Token* tokens)
{
    Json j{};
    u32 count;
    if (open(j, text, bytes, tokens, "open-xy.crash") != FileOk) {
        return false;
    }
    const u32 row = member(j, 0, "unattributed_in_a_row");
    if (!row || !integer(j, row, count) || !count) {
        return false;
    }
    for (u32 at = tokens[row].start; at < tokens[row].end; ++at) {
        text[at] = at == tokens[row].start ? '0' : ' ';
    }
    return true;
}
/// Looks up the numbers a mod holds.
/// @param o What the start read.
/// @param id The mod's ID.
/// @return Its entry in `o`, or null.
const Held* heldOf(const Start& o, const char* id)
{
    for (u32 k = 0; k < o.heldCount; ++k) {
        if (!compare(o.held[k].id, id)) {
            return &o.held[k];
        }
    }
    return nullptr;
}
/// FNV-1a's 32-bit hash of an ID, which says where in a pool its search for a number begins.
/// @param id The ID.
/// @return The hash.
u32 fnv1a(const char* id)
{
    u32 h = 0x811c9dc5u;
    for (u32 i = 0; i < 16 && id[i]; ++i) {
        h = (h ^ static_cast<unsigned char>(id[i])) * 0x01000193u;
    }
    return h;
}
/// Whether a number's bit is set.
/// @param bits Eight words, number 0 the lowest bit of the first.
/// @param n The number.
/// @return False for a number above 255.
bool bit(const u32* bits, u32 n)
{
    return n < 256 && (bits[n >> 5] >> (n & 31) & 1);
}
/// The first free number of pool `which` from the id's place (contract.assign), or 0.
/// @param id The mod's ID.
/// @param pools All pools, by Pools value.
/// @param which The pool to search.
/// @param o The start, whose held numbers are not free.
/// @return The number, or 0 when none is free.
u32 firstFree(const char* id, const Pool* pools, u32 which, const Start& o)
{
    const Pool& pool = pools[which];
    const u32 start = fnv1a(id) % pool.size;
    for (u32 i = 0; i < pool.size; ++i) {
        const u32 n = pool.numbers[(start + i) % pool.size];
        bool used = bit(pool.taken, n);
        for (u32 k = 0; k < o.heldCount && !used; ++k) {
            used = which == PoolPages ? o.held[k].page == n
                                      : o.held[k].number == n && sameSpace(o.held[k].pool, which);
        }
        if (!used) {
            return n;
        }
    }
    return 0;
}
/// New or repaired numbers (state.json OK or missing), in bytewise order: first move any held
/// number or page that now collides with the base's occupied bitmasks (e.g. a built-in player,
/// effect, or kit added to a new base), or whose number is from another pool than its installed
/// package's kind takes, then assign numbers to enabled ids that hold none. `kindOf` gives an
/// installed package's kind, or null.
/// @param o The start; its held numbers and `given` change.
/// @param pools All pools, by Pools value.
/// @param kindOf Called with an ID and `context`.
/// @param context Passed on to `kindOf`.
void assign(Start& o, const Pool* pools, const Kind* (*kindOf)(const char* id, void* context),
            void* context)
{
    o.given = o.moved = 0;
    for (u32 k = 0; k < o.heldCount; ++k) { // also when none is renumbered: a slot's rows go by it
        o.held[k].kind = kindOf(o.held[k].id, context);
    }
    if (o.salvaged) { // a number the base has now is no mod's, and none is given
        u32 kept = 0;
        for (u32 k = 0; k < o.heldCount; ++k) {
            if (!bit(pools[o.held[k].pool].taken, o.held[k].number) &&
                !bit(pools[PoolPages].taken, o.held[k].page)) {
                o.held[kept++] = o.held[k];
            }
        }
        o.heldCount = kept;
        return;
    }
    if (o.state != FileOk && o.state != FileMissing) {
        return;
    }
    for (u32 i = 1; i < o.heldCount; ++i) {
        const Held key = o.held[i];
        u32 j = i;
        while (j && compare(key.id, o.held[j - 1].id) < 0) {
            o.held[j] = o.held[j - 1];
            --j;
        }
        o.held[j] = key;
    }
    for (u32 k = 0; k < o.heldCount; ++k) {
        Held& h = o.held[k];
        bool changed = false;
        const u32 pool = h.kind ? h.kind->pool : h.pool;
        if (pool != h.pool || bit(pools[pool].taken, h.number)) {
            const u32 n = firstFree(h.id, pools, pool, o);
            if (n) {
                h.number = n;
                h.pool = pool;
                changed = true;
            }
        }
        if (bit(pools[PoolPages].taken, h.page)) {
            const u32 p = firstFree(h.id, pools, PoolPages, o);
            if (p) {
                h.page = p;
                changed = true;
            }
        }
        if (changed) {
            h.moved = true;
            ++o.given;
            ++o.moved;
        }
    }
    for (u32 k = 0; k < o.enabledCount && o.heldCount < kMaxHeld; ++k) {
        if (heldOf(o, o.enabled[k])) {
            continue;
        }
        const Kind* const kind = kindOf(o.enabled[k], context);
        const u32 pool = kind ? kind->pool : static_cast<u32>(PoolEngines);
        const u32 n = firstFree(o.enabled[k], pools, pool, o);
        const u32 p = firstFree(o.enabled[k], pools, PoolPages, o);
        if (!n || !p) {
            continue;
        }
        Held& h = o.held[o.heldCount++];
        copyId(h.id, o.enabled[k]);
        h.number = n;
        h.page = p;
        h.pool = pool;
        h.kind = kind;
        ++o.given;
    }
}
/// The start's slots (contract.plan): the enabled mods with numbers, then the held mods not
/// enabled, each bytewise, at most `slots`. Outcome: 0 load, 22 off (not enabled), 24
/// skipped (its package's CRC is the one state.json skips; crcOf gives an installed one's,
/// ~0u none), 25 no modules this start, 26 state.json is damaged and only its number could be read.
struct Planned {
    /// Its ID, padded with NULs.
    char id[16];
    /// @var number
    /// Its engine, effect or player number.
    /// @var page
    /// Its page number.
    /// @var pool
    /// The Pools value the number is from.
    /// @var outcome
    /// 0 to load it, else the reason it stays off: 22, 24, 25 or 26.
    u32 number, page, pool, outcome;
    /// Its installed package's kind, or null.
    const Kind* kind;
};
/// Makes the start's slots from what it read, once numbers are assigned.
/// @param o The start.
/// @param out Receives the slots; room for `slots`.
/// @param slots The most slots to make.
/// @param crcOf Gives an installed package's CRC-32, ~0u when there is none.
/// @param context Passed on to `crcOf`.
/// @return How many slots there are.
u32 plan(const Start& o, Planned* out, u32 slots, u32 (*crcOf)(const char* id, void* context),
         void* context)
{
    u32 n = 0;
    for (u32 k = 0; k < o.enabledCount && n < slots; ++k) {
        const Held* h = heldOf(o, o.enabled[k]);
        if (!h) {
            continue;
        }
        Planned& p = out[n++];
        copyId(p.id, h->id);
        p.number = h->number;
        p.page = h->page;
        p.pool = h->pool;
        p.kind = h->kind;
        p.outcome = o.noModules ? 25 : o.salvaged ? 26 : 0;
        for (u32 s = 0; !p.outcome && s < o.skippedCount; ++s) {
            if (!compare(o.skipped[s].id, h->id) && crcOf(h->id, context) == o.skipped[s].crc) {
                p.outcome = 24;
            }
        }
    }
    char rest[kMaxHeld][16];
    u32 count = 0;
    for (u32 k = 0; k < o.heldCount; ++k) {
        bool on = false;
        for (u32 e = 0; e < o.enabledCount && !on; ++e) {
            on = !compare(o.enabled[e], o.held[k].id);
        }
        if (!on) {
            insertSorted(rest, count, o.held[k].id);
        }
    }
    for (u32 k = 0; k < count && n < slots; ++k) {
        const Held* h = heldOf(o, rest[k]);
        Planned& p = out[n++];
        copyId(p.id, h->id);
        p.number = h->number;
        p.page = h->page;
        p.pool = h->pool;
        p.kind = h->kind;
        p.outcome = 22;
    }
    return n;
}
// Text into a buffer of `room` bytes; false once it would overflow.
/// Where a JSON file is built, in a block its writer takes and frees. Once `ok` is false
/// the text is cut short, and the file isn't written.
struct Out {
    /// The buffer. No NUL is written at its end.
    char* text;
    /// @var Out::used
    /// Bytes written.
    /// @var Out::room
    /// The buffer's size.
    u32 used, room;
    /// False once something didn't fit.
    bool ok;
};
/// Writes text as it is; the caller escapes what JSON needs escaped.
/// @param w The output.
/// @param s The text, NUL-ended.
void putText(Out& w, const char* s)
{
    for (; *s; ++s) {
        if (w.used == w.room) {
            w.ok = false;
            return;
        }
        w.text[w.used++] = *s;
    }
}
/// Writes a number in decimal.
/// @param w The output.
/// @param v The number.
void putNumber(Out& w, u32 v)
{
    char digits[12];
    u32 n = 0;
    do {
        digits[n++] = static_cast<char>('0' + v % 10);
    } while ((v /= 10) && n < 10);
    char s[12];
    for (u32 i = 0; i < n; ++i) {
        s[i] = digits[n - 1 - i];
    }
    s[n] = 0;
    putText(w, s);
}
/// Writes a mod's ID.
/// @param w The output.
/// @param id The ID, 16 bytes padded with NULs.
void putId(Out& w, const char* id)
{
    char s[17];
    for (u32 i = 0; i < 16; ++i) {
        s[i] = id[i];
    }
    s[16] = 0;
    putText(w, s);
}
/// Writes a CRC-32 as 8 lowercase hex digits.
/// @param w The output.
/// @param crc The CRC-32.
void putCrc(Out& w, u32 crc)
{
    char s[9];
    for (u32 i = 0; i < 8; ++i) {
        s[i] = "0123456789abcdef"[crc >> (28 - 4 * i) & 15];
    }
    s[8] = 0;
    putText(w, s);
}
// state.json as contract.writeState writes it.
/// @param o The start whose held numbers and skips are written.
/// @param text The buffer.
/// @param room Its size in bytes.
/// @return The bytes written.
u32 writeState(const Start& o, char* text, u32 room)
{
    Out w{text, 0, room, true};
    putText(w, "{\"schema\": \"open-xy.state\", \"schema_version\": 1,\n\"numbers\": {\n");
    char ids[kMaxHeld][16];
    u32 count = 0;
    for (u32 k = 0; k < o.heldCount; ++k) {
        insertSorted(ids, count, o.held[k].id);
    }
    for (u32 k = 0; k < count; ++k) {
        const Held* h = heldOf(o, ids[k]);
        putText(w, "  \"");
        putId(w, h->id);
        putText(w, "\": {\"");
        putText(w, kPoolNames[h->pool]);
        putText(w, "\": ");
        putNumber(w, h->number);
        putText(w, ", \"page\": ");
        putNumber(w, h->page);
        putText(w, k + 1 < count ? "},\n" : "}\n");
    }
    putText(w, "},\n\"skipped\": {\n");
    count = 0;
    for (u32 k = 0; k < o.skippedCount; ++k) {
        insertSorted(ids, count, o.skipped[k].id);
    }
    for (u32 k = 0; k < count; ++k) {
        u32 s = 0;
        while (compare(o.skipped[s].id, ids[k])) {
            ++s;
        }
        putText(w, "  \"");
        putId(w, ids[k]);
        putText(w, "\": {\"crc32\": \"");
        putCrc(w, o.skipped[s].crc);
        putText(w, "\", \"reason\": \"");
        putText(w, o.skipped[s].reason);
        putText(w, k + 1 < count ? "\"},\n" : "\"}\n");
    }
    putText(w, "}}\n");
    return w.ok ? w.used : 0;
}
// A package's manifest (tooling/loadable/reference_loader.py manifest_reason): 0, or why it is
// refused (5, 6, 7, 8, 9, 10, 11, 12, 21 a need not offered, 27 an import not offered); its display
// name into name (16 bytes), the need or import refused into need (`room` bytes, NUL-terminated).
/// Whether a list of names has one.
/// @param offered The names this base offers.
/// @param count How many.
/// @param p The name asked for, without a NUL.
/// @param n Its bytes.
/// @return True when it is there.
bool offers(const char* const* offered, u32 count, const unsigned char* p, u32 n)
{
    for (u32 k = 0; k < count; ++k) {
        const char* c = offered[k];
        u32 i = 0;
        while (i < n && c[i] && c[i] == static_cast<char>(p[i])) {
            ++i;
        }
        if (i == n && !c[i]) {
            return true;
        }
    }
    return false;
}
/// Copy the need or import a file is refused for.
/// @param j The manifest.
/// @param t Its token.
/// @param need Set to the name, cut to fit.
/// @param room The bytes in `need`.
/// @param reason The reason.
/// @return `reason`, for the caller to return.
u32 needOf(const Json& j, u32 t, char* need, u32 room, u32 reason)
{
    const Token& k = j.tokens[t];
    for (u32 i = 0; i + 1 < room; ++i) {
        need[i] = k.start + i < k.end ? static_cast<char>(j.text[k.start + i]) : 0;
    }
    need[room - 1] = 0;
    return reason;
}
/// Check a package's manifest against this base, in the standard's order.
/// @param text The manifest.
/// @param bytes Its size.
/// @param tokens Scratch for its values: kTokens.
/// @param lineId The ID it must have, its file's name.
/// @param headKind The kind the file's head names, or null for one this base doesn't load.
/// @param osName The OS version it must list.
/// @param importName The one interface a file may import.
/// @param abiMajor The interface's major version here.
/// @param abiMinor Its minor version, which must match too.
/// @param offered The services this base has.
/// @param offeredCount How many.
/// @param nameOut Set to the display name (16 bytes).
/// @param need Set to the need or import it is refused for.
/// @param room The bytes in `need`.
/// @return 0, or the reason it is refused.
u32 checkManifest(const unsigned char* text, u32 bytes, Token* tokens, const char* lineId,
                  const Kind* headKind, const char* osName, const char* importName, u32 abiMajor,
                  u32 abiMinor, const char* const* offered, u32 offeredCount, char* nameOut,
                  char* need, u32 room)
{
    Json j{};
    if (!parse(j, text, bytes, tokens)) {
        return 12;
    }
    u32 version;
    u32 major = 0;
    u32 minor = 0;
    char id[16];
    const u32 schema = member(j, 0, "schema");
    const u32 v = member(j, 0, "schema_version");
    const u32 idt = member(j, 0, "id");
    if (j.tokens[0].type != TokenObject || !schema || !equals(j, schema, "open-xy.module") || !v ||
        !integer(j, v, version) || version != 1) {
        return 5;
    }
    if (!idt || !modId(j, idt, id) || compare(id, lineId)) {
        return 11;
    }
    const u32 kind = member(j, 0, "kind");
    const u32 device = member(j, 0, "device");
    const u32 os = member(j, 0, "os");
    if (!headKind || !kind || !equals(j, kind, headKind->name)) {
        return 10;
    }
    if (!device || !equals(j, device, "op-xy")) {
        return 8;
    }
    bool forOs = false;
    for (u32 t = os + 1; os && j.tokens[os].type == TokenArray && t < j.tokens[os].next;
         t = j.tokens[t].next) {
        forOs = forOs || equals(j, t, osName);
    }
    if (!forOs) {
        return 9;
    }
    const u32 imports = member(j, 0, "imports");
    if (!imports || j.tokens[imports].type != TokenObject) {
        return 12;
    }
    for (u32 t = imports + 1; t < j.tokens[imports].next; t = j.tokens[t + 1].next) {
        if (j.tokens[t + 1].type != TokenString) {
            return 12;
        }
    }
    for (u32 t = imports + 1; t < j.tokens[imports].next; t = j.tokens[t + 1].next) {
        if (!equals(j, t, importName)) {
            return needOf(j, t, need, room, 27);
        }
    }
    const u32 ours = member(j, imports, importName);
    bool shaped = ours != 0;
    if (shaped) { // "<major>.<minor>", each 1-3 digits
        const Token& k = j.tokens[ours];
        u32 i = k.start;
        u32 n = 0;
        for (; i < k.end && digit(j.text[i]) && n < 4; ++i, ++n) {
            major = major * 10 + (j.text[i] - '0');
        }
        shaped = n >= 1 && n <= 3 && i < k.end && j.text[i] == '.';
        n = 0;
        for (++i; shaped && i < k.end && digit(j.text[i]) && n < 4; ++i, ++n) {
            minor = minor * 10 + (j.text[i] - '0');
        }
        shaped = shaped && n >= 1 && n <= 3 && i == k.end;
    }
    if (!shaped) {
        u32 i = 0;
        for (; i + 1 < room && importName[i]; ++i) {
            need[i] = importName[i];
        }
        need[i] = 0;
        return 27;
    }
    if (major != abiMajor) {
        return 6;
    }
    if (minor != abiMinor) {
        return 7;
    }
    const u32 needs = member(j, 0, "needs");
    if (needs) {
        if (j.tokens[needs].type != TokenArray) {
            return 12;
        }
        u32 count = 0;
        for (u32 t = needs + 1; t < j.tokens[needs].next; t = j.tokens[t].next) {
            if (j.tokens[t].type != TokenString || ++count > kMaxNeeds) {
                return 12;
            }
        }
        for (u32 t = needs + 1; t < j.tokens[needs].next; t = j.tokens[t].next) {
            if (!offers(offered, offeredCount, j.text + j.tokens[t].start,
                        j.tokens[t].end - j.tokens[t].start)) {
                return needOf(j, t, need, room, 21);
            }
        }
    }
    // The display name: 1-15 printable ASCII characters, none of them '"' or '\'.
    const u32 name = member(j, 0, "name");
    if (!name || j.tokens[name].type != TokenString) {
        return 12;
    }
    const u32 n = j.tokens[name].end - j.tokens[name].start;
    if (n < 1 || n > 15) {
        return 12;
    }
    for (u32 i = 0; i < 16; ++i) {
        const u32 c = i < n ? j.text[j.tokens[name].start + i] : 0;
        if (i < n && (c < 32 || c > 126 || c == '\\' || c == '"')) {
            return 12;
        }
        nameOut[i] = static_cast<char>(c);
    }
    return 0;
}

// Board messages between the roles (agreement, below): a message of `total` rows of `per`
// bytes each goes in chunks of at most kBoardBytes, each [type, total, first, n] and n rows;
// the last chunk adds the message's tail. A role takes a message's chunks in order (take):
// a chunk out of order or lost leaves only the rows before it taken, so the slots after it
// are decided as if their results never came.
/// @var kBoardBytes
/// The most bytes one chunk has.
/// @var kChunkHead
/// The bytes before a chunk's rows.
/// @var kTailBytes
/// The most bytes a message's tail has.
const u32 kBoardBytes = 249, kChunkHead = 4, kTailBytes = 6;
/// How many rows fit in one chunk beside the longest tail.
/// @param per Bytes in a row.
/// @return The rows.
u32 chunkRows(u32 per)
{
    return (kBoardBytes - kChunkHead - kTailBytes) / per;
}
/// Chunk `index` of the message: its bytes in `out` (kBoardBytes), or 0 past its last chunk.
/// @param type The message's type, its first byte.
/// @param rows All the message's rows.
/// @param total How many rows, at most 255.
/// @param per Bytes in a row.
/// @param index Which chunk, from 0.
/// @param tail What the last chunk ends with.
/// @param tailBytes Its bytes, at most kTailBytes.
/// @param out Receives the chunk.
/// @return The chunk's bytes, or 0.
u32 chunk(unsigned char* out, u32 type, const unsigned char* rows, u32 total, u32 per, u32 index,
          const unsigned char* tail, u32 tailBytes)
{
    const u32 most = chunkRows(per);
    const u32 first = index * most;
    if (total > 255 || tailBytes > kTailBytes || first > total || (first == total && total)) {
        return 0;
    }
    const u32 n = total - first < most ? total - first : most;
    out[0] = static_cast<unsigned char>(type);
    out[1] = static_cast<unsigned char>(total);
    out[2] = static_cast<unsigned char>(first);
    out[3] = static_cast<unsigned char>(n);
    u32 bytes = kChunkHead;
    for (u32 i = 0; i < n * per; ++i) {
        out[bytes++] = rows[first * per + i];
    }
    for (u32 i = 0; first + n == total && i < tailBytes; ++i) {
        out[bytes++] = tail[i];
    }
    return bytes;
}
/// How far a message that comes in chunks has got. Its rows are kept apart (take).
struct Assembly {
    /// @var Assembly::total
    /// The rows the message has in all.
    /// @var Assembly::got
    /// The rows taken so far, without a gap.
    /// @var Assembly::tailBytes
    /// The bytes its tail had; 0 until it is whole.
    u32 total, got, tailBytes;
    /// The tail of the whole message.
    unsigned char tail[kTailBytes];
};
/// One chunk of `size` bytes (its type the caller's) taken into `rows` (room for `most` rows of
/// `per` bytes) when `keep`: true when it is a message's last chunk, the message then whole
/// up to a.got rows (the tail kept only when every row came).
/// @param a How far the message has got.
/// @param m The chunk.
/// @param size Its bytes.
/// @param rows Where the message's rows go.
/// @param per Bytes in a row.
/// @param most The most rows there is room for.
/// @param keep False only checks the chunk and leaves `a` and `rows` alone.
/// @return Whether it is a message's last chunk.
bool take(Assembly& a, const unsigned char* m, u32 size, unsigned char* rows, u32 per, u32 most,
          bool keep)
{
    if (size < kChunkHead || size > kBoardBytes || !per) {
        return false;
    }
    const u32 total = m[1];
    const u32 first = m[2];
    const u32 n = m[3];
    if (total > most || first > total || n > total - first || size < kChunkHead + n * per ||
        size - kChunkHead - n * per > kTailBytes) {
        return false;
    }
    if (!keep) {
        return first + n == total;
    }
    if (!first) {
        a.total = total, a.got = 0, a.tailBytes = 0;
    }
    if (total == a.total && first == a.got) {
        for (u32 i = 0; i < n * per; ++i) {
            rows[first * per + i] = m[kChunkHead + i];
        }
        a.got += n;
    }
    if (first + n != total) {
        return false;
    }
    if (a.got == total) {
        a.tailBytes = size - kChunkHead - n * per;
        for (u32 i = 0; i < a.tailBytes; ++i) {
            a.tail[i] = m[kChunkHead + n * per + i];
        }
    }
    return true;
}
} // namespace contract

// END contract
} // namespace
