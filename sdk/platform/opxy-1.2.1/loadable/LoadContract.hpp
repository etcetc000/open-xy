/// @file
/// @brief Startup records, number assignments and board messages.
#pragma once

#include "LoadJson.hpp"

namespace opxy::platform::contract {
/// A mod ID with its NUL. A machine's has at most 15 characters, an extension's 19.
inline constexpr u32 kIdBytes = 20;
/// @var kJsonBytes
/// The largest contract file read, in bytes; a longer one is Invalid.
/// @var kMaxHeld
/// The most mods whose numbers the state file may hold.
/// @var kMaxSkipped
/// The most packages it may skip.
/// @var kMaxIds
/// The most enabled mods the settings may name.
inline constexpr u32 kJsonBytes = 32768, kMaxHeld = 256, kMaxSkipped = 32, kMaxIds = 256;
/// All the device's extension rows, even if the base already occupies some.
inline constexpr u32 kExtensionRows = 16;
/// How reading a contract file went.
enum How : u32 {
    /// Read, with a schema version this runtime knows.
    Ok = 0,
    /// There is no such file.
    Missing,
    /// Too long, not JSON, of another schema, or with a value that isn't allowed.
    Invalid,
    /// Good, but of a later schema version.
    TooNew,
};
/// Each How's name in the log and the status files.
inline constexpr const char* kHows[] = {"ok", "missing", "invalid", "too-new"};
/// A mod id (tooling/contract.py ID) as a string token: copied NUL-padded into id.
/// @param j The parsed file.
/// @param t The string's token.
/// @param id Receives kIdBytes; what it holds after a refusal is not an ID.
/// @return False when the string is no mod ID.
static bool modId(const Json& j, u32 t, char* id)
{
    const Token& k = j.tokens[t];
    if (k.type != String || k.start == k.end) {
        return false;
    }
    u32 n = 0;
    for (u32 at = k.start; at < k.end;) {
        const u32 c = character(j.text, at, k.end);
        if (n == kIdBytes - 1 ||
            !((c >= 'a' && c <= 'z') || (n && ((c >= '0' && c <= '9') || c == '_')))) {
            return false;
        }
        id[n++] = static_cast<char>(c);
    }
    while (n < kIdBytes) {
        id[n++] = 0;
    }
    return true;
}
/// A contract file: 0 (its object's token) with how Ok or TooNew, else how says why not.
/// bytes == ~0u: no file.
/// @param j Set up for the text and filled with its tokens.
/// @param text The file's bytes.
/// @param bytes How many.
/// @param tokens Room for kTokens tokens.
/// @param schema The schema the file must name.
/// @return How it went; what only one file has is for the caller to check.
static How open(Json& j, const unsigned char* text, u32 bytes, Token* tokens, const char* schema)
{
    if (bytes == ~0u) {
        return Missing;
    }
    u32 version;
    if (bytes > kJsonBytes || !parse(j, text, bytes, tokens) || j.tokens[0].type != Object) {
        return Invalid;
    }
    const u32 s = member(j, 0, "schema");
    const u32 v = member(j, 0, "schema_version");
    if (!s || !equals(j, s, schema) || !v || !integer(j, v, version) || !version) {
        return Invalid;
    }
    return version > 1 ? TooNew : Ok;
}
/// Orders two IDs bytewise, as state.json and the plan list them.
/// @param a An ID of kIdBytes.
/// @param b Another.
/// @return -1, 0 or 1, as a comes before b, is the same or comes after.
static int compare(const char* a, const char* b)
{ // bytewise, NUL-padded ids
    for (u32 i = 0; i < kIdBytes; ++i) {
        if (a[i] != b[i]) {
            return static_cast<unsigned char>(a[i]) < static_cast<unsigned char>(b[i]) ? -1 : 1;
        }
    }
    return 0;
}
/// Copies all kIdBytes of an ID.
/// @param to Receives it.
/// @param from The ID.
static void copyId(char* to, const char* from)
{
    for (u32 i = 0; i < kIdBytes; ++i) {
        to[i] = from[i];
    }
}

/// The pools a number comes from (tooling/contract.py NUMBER_POOLS), by state.json's names, and the
/// pages'. Stock reads a send track's effect number as its engine, so an engine and an effect never
/// share one; players are numbered apart.
enum Pools : u32 {
    /// Synths, drum kits and sample engines.
    Engines = 0,
    /// Send effects.
    Effects,
    /// Players.
    Players,
    /// Screen pages.
    Pages,
    /// How many pools there are.
    Pools,
    /// An extension takes no number, so state.json never has one: its slot has its row in the
    /// extension table instead (LoadPlan.hpp readContract), under this name.
    Extensions = Pools,
};
/// Each pool's key in state.json, and "extension" for the log and the status files.
inline constexpr const char* kPoolNames[] = {"engine", "effect", "player", "page", "extension"};
/// The numbers mods may get from one pool.
struct Pool {
    /// The pool's numbers, 1-255, in the order they are tried.
    const u32* numbers;
    /// How many there are.
    u32 size;
    /// The numbers the base itself uses, a bit each.
    const u32* taken;
    /// The numbers the site reserves, a bit each: given only when no other is free.
    const u32* reserved;
}; // taken, reserved: 8 words, a bit a number
/// A machine whose numbers are the same in every firmware (tooling/machines/layout.py
/// FIXED_NUMBERS).
struct Fixed {
    /// Its ID.
    const char* id;
    /// @var Fixed::pool
    /// The Pools value its number is from.
    /// @var Fixed::number
    /// Its engine, effect or player number.
    /// @var Fixed::page
    /// Its page, or 0 for one on a stock page, which gets a page as any other mod does.
    u32 pool, number, page;
};
/// What numbers are given from.
struct Numbering {
    /// All pools, by Pools value.
    const Pool* pools;
    /// The machines with fixed numbers.
    const Fixed* fixed;
    /// How many there are.
    u32 fixedCount;
};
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
inline constexpr u32 kSynth = 0, kWhole = 16;
/// A mod and the numbers it holds from one start to the next, as state.json keeps them.
struct Held {
    /// Its ID.
    char id[kIdBytes];
    /// @var Held::number
    /// Its engine, effect or player number, 1-255.
    /// @var Held::page
    /// The page number an Open-XY before 0.9.5 shows it on, 1-255, or 0 when none was free.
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
static bool sameSpace(u32 a, u32 b)
{
    return (a == Players) == (b == Players);
}
/// A package a start leaves out because a crash was blamed on it.
struct Skip {
    /// The mod's ID.
    char id[kIdBytes];
    /// The package's CRC-32: a changed package isn't skipped.
    u32 crc;
    /// Why, NUL-padded: at most 23 of a-z, 0-9 and '-'.
    char reason[24];
};
/// What the start reads: the enabled ids (bytewise order), the held numbers and skips, the
/// one-shot request, and how each file read.
struct Start {
    /// The enabled mods' IDs.
    char enabled[kMaxIds][kIdBytes];
    /// How many there are.
    u32 enabledCount;
    /// The mods that hold numbers, enabled or not, in bytewise order: plan and writeState go by it,
    /// so add one with insertRecord.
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
    /// How many of them changed a number that was held.
    u32 moved;
    /// The IDs whose entry in state.json's "numbers" has a form this version doesn't know (Kept).
    /// None of them is given a number: it has some already.
    char kept[kMaxHeld][kIdBytes];
    /// How many there are.
    u32 keptCount;
    /// Every number from 1 to 255 in what this version doesn't know of state.json's "numbers", a
    /// bit each: a mod may hold it, so none is given it, whichever the pool.
    u32 keptNumbers[8];
    /// The size of the state.json that was read, for writeState.
    u32 stateBytes;
    /// state.json is damaged, or a damaged one waits for repair: `held` is what could still be read
    /// of it. Those mods keep their numbers and stay silent, and none gets a new one.
    bool salvaged;
};
/// Insert one validated record in bytewise ID order. The caller has checked capacity.
/// Keep this order through assignment so planning and serialization need no scratch arrays.
/// @tparam T A record with an `id`.
/// @param rows The records, in order, with room for one more.
/// @param count How many; one more afterwards.
/// @param row The record to insert.
template <class T> static void insertRecord(T* rows, u32& count, const T& row)
{
    u32 i = count++;
    while (i && compare(rows[i - 1].id, row.id) > 0) {
        rows[i] = rows[i - 1];
        --i;
    }
    rows[i] = row;
}
/// Inserts an ID into a list in bytewise order. The caller has checked that there is room.
/// @param ids The IDs, in order, with room for one more.
/// @param count How many; one more afterwards.
/// @param id The ID to insert.
static void insertSorted(char (*ids)[kIdBytes], u32& count, const char* id)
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
static void readSettings(Start& o, const unsigned char* text, u32 bytes, Token* tokens)
{
    Json j{};
    o.enabledCount = 0;
    o.settings = open(j, text, bytes, tokens, "open-xy.settings");
    if (o.settings != Ok) {
        return;
    }
    const u32 modules = member(j, 0, "modules");
    const u32 options = member(j, 0, "options");
    if ((modules && j.tokens[modules].type != Object) ||
        (options && j.tokens[options].type != Object)) {
        o.settings = Invalid;
        return;
    }
    if (!modules) {
        return;
    }
    for (u32 t = modules + 1; t < j.tokens[modules].next; t = j.tokens[t + 1].next) {
        char id[kIdBytes];
        const u32 on = member(j, t + 1, "enabled");
        if (!modId(j, t, id) || !on || j.tokens[on].type != True) {
            continue;
        }
        if (o.enabledCount == kMaxIds) {
            o.settings = Invalid;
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
static void readNextStart(Start& o, const unsigned char* text, u32 bytes, Token* tokens)
{
    Json j{};
    o.nextStart = open(j, text, bytes, tokens, "open-xy.next-start");
    const u32 n = o.nextStart == Ok ? member(j, 0, "no_modules") : 0;
    o.noModules = o.nextStart == TooNew || (n && j.tokens[n].type == True);
}
// The audio role is the sole owner of this marker. 0 means no unfinished start;
// a damaged or unsupported marker holds modules off until the record is acknowledged.
/// @var kInvalidStartup
/// What priorStartupAttempts gives for a damaged or unsupported marker.
/// @var kMaxStartupAttempts
/// Unfinished starts in a row after which a start loads no modules.
/// @var kStartupTicks
/// How long a start must be in use on a role to count as finished there, in voice ticks (3 s).
/// @var kCrashRowTicks
/// How long, to end a row of crashes no mod is blamed for (30 s).
inline constexpr u32 kInvalidStartup = ~0u, kMaxStartupAttempts = 2, kStartupTicks = 3 * 3049,
                     kCrashRowTicks = 30 * 3049;
/// How many starts before this one did not finish.
/// @param text The marker file's bytes.
/// @param bytes How many; ~0u when there is no marker.
/// @param tokens Room for kTokens tokens.
/// @return 0 for none, 1-kMaxStartupAttempts, or kInvalidStartup.
static u32 priorStartupAttempts(const unsigned char* text, u32 bytes, Token* tokens)
{
    Json json{};
    const How how = open(json, text, bytes, tokens, "open-xy.starting");
    if (how == Missing) {
        return 0;
    }
    if (how != Ok) {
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
static bool startupFallback(u32 prior)
{
    return prior >= kMaxStartupAttempts;
}
/// The count this start writes to its marker before it loads anything.
/// @param prior What priorStartupAttempts gave.
/// @param loadsModules Whether the plan loads any mod.
/// @return The count, or 0 to write no marker.
static u32 armStartupAttempt(u32 prior, bool loadsModules)
{
    return loadsModules && !startupFallback(prior) ? prior + 1 : 0;
}
/// Whether a start has been in use long enough.
/// @param agreed Whether it is in use.
/// @param at Since when, in voice ticks.
/// @param now The time, in voice ticks.
/// @param ticks How long: kStartupTicks to clear its marker, or kCrashRowTicks.
/// @return True from then on.
static bool startupComplete(bool agreed, u32 at, u32 now, u32 ticks)
{
    return agreed && now - at >= ticks;
}
/// Reads a CRC-32 written as eight lowercase hexadecimal digits.
/// @param j The parsed file.
/// @param t The value's token.
/// @param crc Receives the CRC-32.
/// @return False for anything else, with `crc` undefined.
static bool crcText(const Json& j, u32 t, u32& crc)
{
    const Token& k = j.tokens[t];
    if (k.type != String) {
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
static bool reasonText(const Json& j, u32 t, char* reason)
{
    const Token& k = j.tokens[t];
    if (k.type != String || k.start == k.end) {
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
/// How an entry of state.json's "numbers" or "skipped" reads.
enum Entry : u32 {
    /// This version knows its form. It may have more fields.
    Known = 0,
    /// It has a form this version doesn't know, as a later one may write. It is used for nothing,
    /// and writeState keeps it as it stands.
    Kept,
    /// A field this version knows has a value it can't have.
    Damaged,
};
/// @var kNumberFields
/// How many of kPoolNames are fields of an entry of "numbers".
/// @var kSkipFields
/// The fields of an entry of "skipped".
/// @var kStateFields
/// The fields of state.json.
inline constexpr u32 kNumberFields = Pages + 1;
inline constexpr const char* kSkipFields[] = {"crc32", "reason"};
inline constexpr const char* kStateFields[] = {"schema", "schema_version", "numbers", "skipped"};
/// Reads an entry of "numbers".
/// @param j The parsed file, or as much as holds the entry.
/// @param key The entry's ID token.
/// @param value Its value: a number from one pool, and a page when one was free.
/// @param h All zeros; receives the numbers when the entry is Known.
/// @return How it reads.
static Entry readEntry(const Json& j, u32 key, u32 value, Held& h)
{
    u32 pools = 0;
    for (u32 pool = Engines; pool <= Pages; ++pool) {
        const u32 at = member(j, value, kPoolNames[pool]);
        u32 n;
        if (!at) {
            continue;
        }
        if (!integer(j, at, n) || n < 1 || n > 255) {
            return Damaged;
        }
        if (pool == Pages) {
            h.page = n;
        } else {
            h.number = n, h.pool = pool, ++pools;
        }
    }
    return modId(j, key, h.id) && pools == 1 ? Known : Kept;
}
/// Reads an entry of "skipped".
/// @param j The parsed file.
/// @param key The entry's ID token.
/// @param value Its value: a CRC-32 and a reason.
/// @param s Receives the skip when the entry is Known.
/// @return How it reads.
static Entry readEntry(const Json& j, u32 key, u32 value, Skip& s)
{
    const u32 c = member(j, value, kSkipFields[0]);
    const u32 r = member(j, value, kSkipFields[1]);
    if ((c && !crcText(j, c, s.crc)) || (r && !reasonText(j, r, s.reason))) {
        return Damaged;
    }
    return c && r && modId(j, key, s.id) ? Known : Kept;
}
/// Adds an entry of "numbers" to the held ones.
/// @param o The start.
/// @param h The entry.
/// @return False, with nothing added, when it shares an ID or a number, or there is no room.
static bool addHeld(Start& o, const Held& h)
{
    bool ok = o.heldCount < kMaxHeld;
    for (u32 k = 0; ok && k < o.heldCount; ++k) {
        ok = compare(o.held[k].id, h.id) && (!h.page || o.held[k].page != h.page) &&
             (o.held[k].number != h.number || !sameSpace(o.held[k].pool, h.pool));
    }
    if (ok) {
        insertRecord(o.held, o.heldCount, h);
    }
    return ok;
}
/// The next field of an object, or the next that isn't one of some names.
/// @param j The parsed file.
/// @param object The object's token. Any other value has no fields.
/// @param t The field before it, or 0 for the first one.
/// @param names The names to pass over.
/// @param count How many there are.
/// @return Its key's token, or 0 after the last.
static u32 nextField(const Json& j, u32 object, u32 t, const char* const* names = nullptr,
                     u32 count = 0)
{
    if (j.tokens[object].type != Object) {
        return 0;
    }
    for (t = t ? j.tokens[t + 1].next : object + 1; t < j.tokens[object].next;
         t = j.tokens[t + 1].next) {
        u32 i = 0;
        while (i < count && !equals(j, t, names[i])) {
            ++i;
        }
        if (i == count) {
            return t;
        }
    }
    return 0;
}
/// Counts every number from 1 to 255 in a value as held (Start::keptNumbers).
/// @param o The start.
/// @param j The parsed file.
/// @param t The value's token.
static void keepNumbers(Start& o, const Json& j, u32 t)
{
    for (const u32 end = j.tokens[t].next; t < end; ++t) {
        u32 n;
        if (integer(j, t, n) && n < 256) {
            o.keptNumbers[n >> 5] |= 1u << (n & 31);
        }
    }
}
/// The numbers a damaged state.json still gives: every `"id": {"engine": n, "page": n}` in it, of
/// any pool, in order, wherever the damage is. Of two that share an ID or a number the first
/// counts.
/// @param o Receives them as its held numbers, and `salvaged`.
/// @param text The file's bytes.
/// @param bytes How many; more than kJsonBytes, or ~0u, reads as none.
/// @param tokens Room for kTokens tokens.
static void salvageState(Start& o, const unsigned char* text, u32 bytes, Token* tokens)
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
        const u32 id = add(j, String, j.at + 1);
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
        Held h{};
        if (j.ok && readEntry(j, id, numbers, h) == Known) {
            addHeld(o, h);
        }
        at = j.ok ? j.at : at + 1;
    }
}
/// Reads state.json. An entry of a form this version doesn't know is kept (Kept). One with a value
/// it can't have, or two that share a number, make the whole file Invalid, unless a later version
/// wrote it: then what can be read counts.
/// @param o Receives the held numbers, the skips and how the file was read; when it is Invalid,
/// only the numbers salvageState finds.
/// @param text The file's bytes. writeState needs them again.
/// @param bytes How many; ~0u when there is no file.
/// @param tokens Room for kTokens tokens.
static void readState(Start& o, const unsigned char* text, u32 bytes, Token* tokens)
{
    Json j{};
    o.heldCount = o.skippedCount = o.keptCount = 0;
    for (u32& word : o.keptNumbers) {
        word = 0;
    }
    o.salvaged = false;
    o.stateBytes = bytes;
    o.state = open(j, text, bytes, tokens, "open-xy.state");
    if (o.state != Ok && o.state != TooNew) {
        if (o.state == Invalid) {
            salvageState(o, text, bytes, tokens);
        }
        return;
    }
    const u32 numbers = member(j, 0, "numbers");
    const u32 skipped = member(j, 0, "skipped");
    bool ok = (!numbers || j.tokens[numbers].type == Object) &&
              (!skipped || j.tokens[skipped].type == Object);
    for (u32 t = 0; numbers && (t = nextField(j, numbers, t));) {
        Held h{};
        const Entry entry = readEntry(j, t, t + 1, h);
        if (entry == Known && addHeld(o, h)) {
            for (u32 f = 0; (f = nextField(j, t + 1, f, kPoolNames, kNumberFields));) {
                keepNumbers(o, j, f + 1);
            }
            continue;
        }
        ok &= entry == Kept;
        keepNumbers(o, j, t + 1);
        if (modId(j, t, h.id)) {
            if (o.keptCount < kMaxHeld) {
                copyId(o.kept[o.keptCount++], h.id);
            } else {
                ok = false;
            }
        }
    }
    for (u32 t = 0; skipped && (t = nextField(j, skipped, t));) {
        Skip s{};
        const Entry entry = readEntry(j, t, t + 1, s);
        if (entry == Known && o.skippedCount < kMaxSkipped) {
            insertRecord(o.skipped, o.skippedCount, s);
        } else {
            ok &= entry == Kept;
        }
    }
    if (!ok && o.state == Ok) {
        o.state = Invalid;
        salvageState(o, text, bytes, tokens);
    }
}
/// Sets crash.json's "unattributed_in_a_row" to 0 where it stands, its length kept with spaces.
/// @param text The file's bytes, changed.
/// @param bytes How many; ~0u when there is no file.
/// @param tokens Room for kTokens tokens.
/// @return False when there is nothing to change.
static bool endRow(unsigned char* text, u32 bytes, Token* tokens)
{
    Json j{};
    u32 count;
    if (open(j, text, bytes, tokens, "open-xy.crash") != Ok) {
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
/// Whether a mod's entry in state.json's "numbers" has a form this version doesn't know.
/// @param o What the start read.
/// @param id The mod's ID.
/// @return True when it has.
static bool isKept(const Start& o, const char* id)
{
    u32 k = 0;
    while (k < o.keptCount && compare(o.kept[k], id)) {
        ++k;
    }
    return k < o.keptCount;
}
/// Looks up the numbers a mod holds.
/// @param o What the start read.
/// @param id The mod's ID.
/// @return Its entry in `o`, or null.
static const Held* heldOf(const Start& o, const char* id)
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
static u32 fnv1a(const char* id)
{
    u32 h = 0x811c9dc5u;
    for (u32 i = 0; i < kIdBytes && id[i]; ++i) {
        h = (h ^ static_cast<unsigned char>(id[i])) * 0x01000193u;
    }
    return h;
}
/// Whether a number's bit is set.
/// @param bits Eight words, number 0 the lowest bit of the first.
/// @param n The number.
/// @return False for a number above 255.
static bool bit(const u32* bits, u32 n)
{
    return n < 256 && (bits[n >> 5] >> (n & 31) & 1);
}
/// The fixed numbers of a mod that loads from a file.
/// @param g What numbers are given from.
/// @param id The mod's ID.
/// @param pool The pool its number is from.
/// @return Its row, or null: it has none, or the base itself has that machine.
static const Fixed* fixedOf(const Numbering& g, const char* id, u32 pool)
{
    for (u32 i = 0; i < g.fixedCount; ++i) {
        const Fixed& f = g.fixed[i];
        u32 at = 0;
        while (id[at] && id[at] == f.id[at]) {
            ++at;
        }
        if (id[at] == f.id[at]) {
            // The effects' taken numbers have the base's own engines too, but not, as the engines'
            // do, every effect number (tooling/contract.py pools).
            const u32 base = f.pool == Engines ? static_cast<u32>(Effects) : f.pool;
            return f.pool == pool && !bit(g.pools[base].taken, f.number) ? &f : nullptr;
        }
    }
    return nullptr;
}
/// Whether a number is the base's or another fixed machine's.
/// @param g What numbers are given from.
/// @param own The mod's own fixed numbers, or null.
/// @param which The number's pool.
/// @param n The number.
/// @return True when the mod may not have it; no page, 0, is nobody's.
static bool foreign(const Numbering& g, const Fixed* own, u32 which, u32 n)
{
    if (!n || (own && n == (which == Pages ? own->page : own->number))) {
        return false;
    }
    bool is = bit(g.pools[which].taken, n);
    for (u32 i = 0; i < g.fixedCount && !is; ++i) {
        const Fixed& f = g.fixed[i];
        is = which == Pages ? f.page == n : f.number == n && sameSpace(f.pool, which);
    }
    return is;
}
/// Whether a mod holds a number.
/// @param o The start.
/// @param which The number's pool.
/// @param n The number.
/// @param except The ID of a mod that doesn't count, or null.
/// @return True when one does.
static bool isHeld(const Start& o, u32 which, u32 n, const char* except)
{
    for (u32 k = 0; k < o.heldCount; ++k) {
        const Held& h = o.held[k];
        if ((which == Pages ? h.page == n : h.number == n && sameSpace(h.pool, which)) &&
            (!except || compare(h.id, except))) {
            return true;
        }
    }
    return false;
}
/// The number of a pool that a mod is to have (contract.assign): its fixed one, else the one it
/// holds where that may stay, else the first free one from its ID's place, one the site reserves
/// only when no other is. Only the last heeds the
/// kept numbers: no other mod is ever given a fixed one, so an addition can't hold it.
/// @param o The start, whose held and kept numbers are not free.
/// @param g What numbers are given from.
/// @param own The mod's own fixed numbers, or null.
/// @param id The mod's ID.
/// @param which The pool.
/// @param now The number it holds from that pool, or 0.
/// @return The number, or 0 when none is free.
static u32 numberFor(const Start& o, const Numbering& g, const Fixed* own, const char* id,
                     u32 which, u32 now)
{
    const u32 fixed = !own ? 0 : which == Pages ? own->page : own->number;
    if (fixed && !isHeld(o, which, fixed, id)) {
        return fixed;
    }
    if (now && !foreign(g, own, which, now)) {
        return now;
    }
    const Pool& pool = g.pools[which];
    const u32 start = fnv1a(id) % pool.size;
    for (u32 i = 0; i < 2 * pool.size; ++i) { // the reserved ones once no other is free
        const u32 n = pool.numbers[(start + i) % pool.size];
        if (bit(pool.reserved, n) == (i >= pool.size) && !bit(o.keptNumbers, n) &&
            !foreign(g, nullptr, which, n) && !isHeld(o, which, n, nullptr)) {
            return n;
        }
    }
    return 0;
}
/// New or repaired numbers (state.json OK or missing), in bytewise order: first move any held
/// number or page that now collides with the base's occupied bitmasks (e.g. a built-in player,
/// effect, or kit added to a new base), that is a fixed machine's, or whose number is from another
/// pool than its installed package's kind takes; then give each fixed machine its own; then assign
/// numbers to enabled ids that hold none and whose entry isn't one this version can't read. `kindOf`
/// gives an installed package's kind, or null. An extension takes no number, and gives back one its
/// ID holds.
/// @param o The start; its held numbers and `given` change.
/// @param g What numbers are given from.
/// @param kindOf Called with an ID and `context`.
/// @param context Passed on to `kindOf`.
static void assign(Start& o, const Numbering& g,
                   const Kind* (*kindOf)(const char* id, void* context), void* context)
{
    u32 kept = 0;
    for (u32 k = 0; k < o.heldCount;
         ++k) { // the kind also when none is renumbered: a slot's rows go by it
        o.held[kept] = o.held[k];
        o.held[kept].kind = kindOf(o.held[k].id, context);
        kept += !o.held[kept].kind || o.held[kept].kind->pool != Extensions;
    }
    o.given = o.heldCount - kept;
    o.moved = 0;
    o.heldCount = kept;
    if (o.salvaged) { // the base's and fixed machines' are no other mod's; none is given
        o.given = kept = 0;
        for (u32 k = 0; k < o.heldCount; ++k) {
            const Held& h = o.held[k];
            const Fixed* const own = fixedOf(g, h.id, h.pool);
            if (!foreign(g, own, h.pool, h.number) && !foreign(g, own, Pages, h.page)) {
                o.held[kept++] = h;
            }
        }
        o.heldCount = kept;
        return;
    }
    if (o.state != Ok && o.state != Missing) {
        return;
    }
    // Twice through: the fixed machines last, once their numbers are free.
    for (u32 i = 0; i < 2 * o.heldCount; ++i) {
        Held& h = o.held[i % o.heldCount];
        const u32 pool = h.kind ? h.kind->pool : h.pool;
        const Fixed* const own = fixedOf(g, h.id, pool);
        if ((own != nullptr) != (i >= o.heldCount)) {
            continue;
        }
        const u32 n = numberFor(o, g, own, h.id, pool, pool == h.pool ? h.number : 0);
        bool changed = n && (n != h.number || pool != h.pool);
        if (changed) {
            h.number = n;
            h.pool = pool;
        }
        const u32 p = numberFor(o, g, own, h.id, Pages, h.page);
        if (p && p != h.page) { // one that had none finds no project changed
            changed |= h.page != 0;
            o.given += !h.page && !changed;
            h.page = p;
        }
        if (changed) {
            h.moved = true;
            ++o.given;
            ++o.moved;
        }
    }
    for (u32 k = 0; k < o.enabledCount && o.heldCount < kMaxHeld; ++k) {
        if (heldOf(o, o.enabled[k]) || isKept(o, o.enabled[k])) {
            continue;
        }
        const Kind* const kind = kindOf(o.enabled[k], context);
        const u32 pool = kind ? kind->pool : static_cast<u32>(Engines);
        if (pool == Extensions) {
            continue;
        }
        const Fixed* const own = fixedOf(g, o.enabled[k], pool);
        const u32 n = numberFor(o, g, own, o.enabled[k], pool, 0);
        const u32 p = numberFor(o, g, own, o.enabled[k], Pages, 0);
        if (!n) { // it needs no page: that is its slot's (ModPages.hpp)
            continue;
        }
        Held h{{}, n, p, pool, kind, false};
        copyId(h.id, o.enabled[k]);
        insertRecord(o.held, o.heldCount, h);
        ++o.given;
    }
}
/// No machine number available.
inline constexpr u32 kNoNumber = 26;
/// No extension row available.
inline constexpr u32 kNoSlot = 19;
/// Why an enabled mod could not be planned. An extension never needs a number.
/// @param o The start after number assignment.
/// @param id An enabled ID left out of the plan.
/// @param taken Whether the slot block fit on the heap.
/// @param kindOf Returns an installed package's kind, or null.
/// @param context Passed to kindOf.
/// @return 19 when full, 17 without memory, or 26 without a machine number.
static u32 leftReason(const Start& o, const char* id, bool taken,
                      const Kind* (*kindOf)(const char*, void*), void* context)
{
    if (!heldOf(o, id)) {
        const Kind* kind = kindOf(id, context);
        if (!kind || kind->pool != Extensions) {
            return kNoNumber;
        }
    }
    return taken ? kNoSlot : 17;
}

/// The start's slots (contract.plan): the enabled mods with numbers and the enabled extensions,
/// then the held mods not enabled, each bytewise, at most `slots`. Outcome: 0 load, 22 off (not
/// enabled), 1 that with no file installed, 24 skipped (its package's CRC is the one state.json
/// skips; crcOf gives an installed one's, ~0u none), 25 no modules this start, 26 state.json is
/// damaged and only its number could be read.
struct Planned : Held {
    /// 0 to load it, else the reason it stays off: 1, 22, 24, 25 or 26.
    u32 outcome;
};
/// Makes the start's slots from what it read, once numbers are assigned.
/// @param o The start.
/// @param out Receives the slots; room for `slots`.
/// @param slots The most slots to make.
/// @param crcOf Gives an installed package's CRC-32, ~0u when there is none.
/// @param kindOf Gives an installed package's kind, or null.
/// @param isInstalled Whether a mod has a file, readable or not.
/// @param context Passed on to all three.
/// @return How many slots there are.
static u32 plan(const Start& o, Planned* out, u32 slots,
                u32 (*crcOf)(const char* id, void* context),
                const Kind* (*kindOf)(const char* id, void* context),
                bool (*isInstalled)(const char* id, void* context), void* context)
{
    u32 n = 0;
    u32 extensions = 0;
    // Merge the two ordered lists twice. Enabled mods have first claim on slots.
    u32 k = 0;
    for (u32 e = 0; e < o.enabledCount && n < slots; ++e) {
        const char* const id = o.enabled[e];
        while (k < o.heldCount && compare(o.held[k].id, id) < 0) {
            ++k;
        }
        Held h{};
        if (k < o.heldCount && !compare(o.held[k].id, id)) {
            h = o.held[k];
        } else {
            h.kind = kindOf(id, context);
            if (!h.kind || h.kind->pool != Extensions) {
                continue; // no number
            }
            if (extensions == kExtensionRows) {
                continue; // excess extensions must not displace machines with numbers
            }
            ++extensions;
            copyId(h.id, id);
            h.pool = Extensions;
        }
        u32 outcome = o.noModules ? 25u : o.salvaged && h.number ? 26u : 0u;
        for (u32 i = 0; !outcome && i < o.skippedCount; ++i) {
            const Skip& skip = o.skipped[i];
            if (!compare(skip.id, id) && crcOf(id, context) == skip.crc) {
                outcome = 24;
            }
        }
        out[n++] = {h, outcome};
    }
    u32 e = 0;
    for (k = 0; k < o.heldCount && n < slots; ++k) {
        while (e < o.enabledCount && compare(o.enabled[e], o.held[k].id) < 0) {
            ++e;
        }
        if (e == o.enabledCount || compare(o.enabled[e], o.held[k].id)) {
            out[n++] = {o.held[k], isInstalled(o.held[k].id, context) ? 22u : 1u};
        }
    }
    return n;
}
/// Bounded, allocation-free text sink. A truncated document is never published.
/// IDs and reason strings have already passed the contract's ASCII checks.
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
    // These three writers serve every field in the status and state files. Keep a single
    // copy of each loop in the base, even when the caller supplies a short literal.
    /// Appends text.
    /// @param value The text, NUL-ended.
    /// @return This sink.
    [[gnu::noinline]] Out& operator<<(const char* value)
    {
        while (*value) {
            if (used == room) {
                ok = false;
                break;
            }
            text[used++] = *value++;
        }
        return *this;
    }
    /// Appends a number in decimal.
    /// @param value The number.
    /// @return This sink.
    [[gnu::noinline]] Out& operator<<(u32 value)
    {
        char digits[11];
        char* at = digits + 10;
        *at = 0;
        do {
            *--at = static_cast<char>('0' + value % 10);
        } while ((value /= 10));
        return *this << at;
    }
    /// Append exactly eight lowercase hexadecimal digits.
    /// @param value The number.
    /// @return This sink.
    [[gnu::noinline]] Out& hex(u32 value)
    {
        char digits[9]{};
        for (u32 i = 0; i < 8; ++i) {
            digits[i] = "0123456789abcdef"[value >> (28 - 4 * i) & 15];
        }
        return *this << digits;
    }
};
/// Appends a field, its key and its value, as it stands.
/// @param w The sink.
/// @param j The parsed file it is from.
/// @param key The key's token.
static void copyField(Out& w, const Json& j, u32 key)
{
    const Token& value = j.tokens[key + 1];
    const u32 end = value.type == String ? value.end + 1 : value.end;
    for (u32 at = j.tokens[key].start - 1; at < end; ++at) {
        if (w.used == w.room) {
            w.ok = false;
            return;
        }
        w.text[w.used++] = static_cast<char>(j.text[at]);
    }
}
/// Appends the fields of an entry that this version doesn't know, and closes it.
/// @param w The sink.
/// @param j The file that was read.
/// @param part The token of "numbers" or "skipped" there, or 0.
/// @param id The entry's ID, which may not be there.
/// @param names The fields this version knows.
/// @param count How many there are.
static void closeEntry(Out& w, const Json& j, u32 part, const char* id, const char* const* names,
                       u32 count)
{
    const u32 entry = part ? member(j, part, id) : 0;
    for (u32 f = 0; entry && (f = nextField(j, entry, f, names, count));) {
        copyField(w << ", ", j, f);
    }
    w << "}";
}
/// Appends the entries this version doesn't know the form of, after those it does, and ends the
/// list.
/// @tparam T Held or Skip.
/// @param w The sink.
/// @param j The file that was read.
/// @param part The token of "numbers" or "skipped" there, or 0.
/// @param rows The entries written before, which replace any of the same ID.
/// @param count How many there are.
template <class T>
static void copyEntries(Out& w, const Json& j, u32 part, const T* rows, u32 count)
{
    bool any = count;
    for (u32 t = 0; part && (t = nextField(j, part, t));) {
        T row{};
        if (readEntry(j, t, t + 1, row) != Kept) {
            continue; // written before, or no longer held
        }
        u32 k = modId(j, t, row.id) ? 0 : count;
        while (k < count && compare(rows[k].id, row.id)) {
            ++k;
        }
        if (k == count) {
            copyField(w << (any ? ",\n  " : "  "), j, t);
            any = true;
        }
    }
    w << (any ? "\n}" : "}");
}
/// Serialize the same canonical ordering and spacing as tooling/contract.py. What this version
/// doesn't know of the file that was read follows what it does, as it stands.
/// @param o The start whose held numbers and skips are written.
/// @param text The buffer.
/// @param room Its size in bytes.
/// @param before The bytes readState was given.
/// @param tokens Room for kTokens tokens.
/// @return The bytes written; zero when they are more than fits or than a start reads.
static u32 writeState(const Start& o, char* text, u32 room, const unsigned char* before,
                      Token* tokens)
{
    Json j{before, 0, 0, 0, tokens, true};
    if (o.state != Ok || !parse(j, before, o.stateBytes, tokens)) {
        tokens[0] = {}; // nothing to keep
    }
    const u32 numbers = member(j, 0, "numbers");
    const u32 skipped = member(j, 0, "skipped");
    Out w{text, 0, room, true};
    w << "{\"schema\": \"open-xy.state\", \"schema_version\": 1,\n\"numbers\": {\n";
    for (u32 k = 0; k < o.heldCount; ++k) {
        const Held& h = o.held[k];
        w << (k ? ",\n  \"" : "  \"") << h.id << "\": {\"" << kPoolNames[h.pool]
          << "\": " << h.number;
        if (h.page) {
            w << ", \"page\": " << h.page;
        }
        closeEntry(w, j, numbers, h.id, kPoolNames, kNumberFields);
    }
    copyEntries(w, j, numbers, o.held, o.heldCount);
    w << ",\n\"skipped\": {\n";
    for (u32 k = 0; k < o.skippedCount; ++k) {
        const Skip& skip = o.skipped[k];
        w << (k ? ",\n  \"" : "  \"") << skip.id << "\": {\"crc32\": \"";
        w.hex(skip.crc) << "\", \"reason\": \"" << skip.reason << "\"";
        closeEntry(w, j, skipped, skip.id, kSkipFields, 2);
    }
    copyEntries(w, j, skipped, o.skipped, o.skippedCount);
    for (u32 f = 0; (f = nextField(j, 0, f, kStateFields, 4));) {
        copyField(w << ",\n", j, f);
    }
    w << "}\n";
    // What was kept can bring it past what a start reads.
    return w.ok && w.used <= kJsonBytes &&
                   parse(j, reinterpret_cast<const unsigned char*>(text), w.used, tokens)
               ? w.used
               : 0;
}
// Board messages between the roles (LoadMessages.hpp kResults, kWant, kAnswer): a message of
// `total` rows of `per` bytes each goes in chunks of at most kBoardBytes, each [type, total16, first16,
// n] and n rows; the last chunk adds the message's tail. A role takes a message's chunks in order
// (take): with one out of order or lost, the message is not whole, and the next one starts anew.
/// @var kBoardBytes
/// The most bytes one chunk has.
/// @var kChunkHead
/// The bytes before a chunk's rows.
/// @var kTailBytes
/// The most bytes a message's tail has.
inline constexpr u32 kBoardBytes = 249, kChunkHead = 6, kTailBytes = 6;
/// How many rows fit in one chunk beside the longest tail.
/// @param per Bytes in a row.
/// @return The rows.
static u32 chunkRows(u32 per)
{
    return (kBoardBytes - kChunkHead - kTailBytes) / per;
}
/// Chunk `index` of the message: its bytes in `out` (kBoardBytes), or 0 past its last chunk.
/// @param type The message's type, its first byte.
/// @param rows All the message's rows.
/// @param total How many rows, at most 65535.
/// @param per Bytes in a row.
/// @param index Which chunk, from 0.
/// @param tail What the last chunk ends with.
/// @param tailBytes Its bytes, at most kTailBytes.
/// @param out Receives the chunk.
/// @return The chunk's bytes, or 0.
static u32 chunk(unsigned char* out, u32 type, const unsigned char* rows, u32 total, u32 per,
                 u32 index, const unsigned char* tail, u32 tailBytes)
{
    if (!per || per > kBoardBytes - kChunkHead - kTailBytes || total > 65535 ||
        tailBytes > kTailBytes) {
        return 0;
    }
    const u32 most = chunkRows(per);
    if (index > total / most) {
        return 0;
    }
    const u32 first = index * most;
    if (first == total && total) {
        return 0;
    }
    const u32 n = total - first < most ? total - first : most;
    out[0] = static_cast<unsigned char>(type);
    out[1] = static_cast<unsigned char>(total);
    out[2] = static_cast<unsigned char>(total >> 8);
    out[3] = static_cast<unsigned char>(first);
    out[4] = static_cast<unsigned char>(first >> 8);
    out[5] = static_cast<unsigned char>(n);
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
/// `per` bytes): true when it makes a message whole.
/// @param a How far the message has got.
/// @param m The chunk.
/// @param size Its bytes.
/// @param rows Where the message's rows go.
/// @param per Bytes in a row.
/// @param most The most rows there is room for.
/// @return Whether the message is whole now.
static bool take(Assembly& a, const unsigned char* m, u32 size, unsigned char* rows, u32 per,
                 u32 most)
{
    if (size < kChunkHead || size > kBoardBytes || !per) {
        return false;
    }
    const u32 total = m[1] | m[2] << 8;
    const u32 first = m[3] | m[4] << 8;
    const u32 n = m[5];
    if (total > most || first > total || n > total - first || n > (size - kChunkHead) / per ||
        size - kChunkHead - n * per > kTailBytes) {
        return false;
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
    if (first + n != total || a.got != total) {
        return false;
    }
    a.tailBytes = size - kChunkHead - n * per;
    for (u32 i = 0; i < a.tailBytes; ++i) {
        a.tail[i] = m[kChunkHead + n * per + i];
    }
    return true;
}
} // namespace opxy::platform::contract
