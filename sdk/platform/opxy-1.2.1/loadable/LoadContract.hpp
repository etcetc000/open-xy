/// @file
/// @brief Startup records, number assignments and board messages.
#pragma once

#include "LoadJson.hpp"

namespace opxy::platform::contract {
/// A mod ID with its NUL. A machine's has at most 15 characters, an extension's 19.
inline constexpr u32 kIdBytes = 20;
/// The most mods whose numbers the state file may hold. Their pages differ and go to 255.
inline constexpr u32 kMaxHeld = 256;
/// How reading a contract file went.
enum How : u32 {
    /// Read, with a schema version this runtime knows.
    Ok = 0,
    /// There is no such file.
    Missing,
    /// Not JSON, of another schema, or with a value that isn't allowed.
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
/// A mod's ID as a row of a list.
struct Id {
    char id[kIdBytes]; ///< The ID, NUL-padded.
};
/// A package a start leaves out because a crash was blamed on it.
struct Skip {
    /// The mod's ID.
    char id[kIdBytes];
    /// The package's CRC-32: a changed package isn't skipped.
    u32 crc;
    /// Why, NUL-padded: at most 23 of a-z, 0-9 and '-'.
    char reason[24];
};
/// A contract file's text, and room for what a reader makes of it (LoadSource.hpp).
struct Source {
    /// The file's bytes.
    unsigned char* text;
    /// How many; ~0u when there is no file.
    u32 bytes;
    /// Room for its values.
    Token* tokens;
    /// How many: valuesIn.
    u32 values;
    /// Room for an Id or a Skip for each object in it, and one more.
    void* rows;
};
/// The rows Source::rows has room for.
/// @param text The file's bytes.
/// @param bytes How many.
/// @return How many.
static u32 rowsIn(const unsigned char* text, u32 bytes)
{
    u32 n = 1;
    for (u32 i = 0; i < bytes; ++i) {
        n += text[i] == '{';
    }
    return n;
}
/// A contract file: 0 (its object's token) with how Ok or TooNew, else how says why not.
/// @param j Set up for the text and filled with its tokens.
/// @param from The file.
/// @param schema The schema the file must name.
/// @return How it went; what only one file has is for the caller to check.
static How open(Json& j, const Source& from, const char* schema)
{
    if (from.bytes == ~0u) {
        return Missing;
    }
    u32 version;
    if (!parse(j, from.text, from.bytes, from.tokens, from.values) || j.tokens[0].type != Object) {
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

/// What a mod's number is (tooling/contract.py NUMBER_POOLS), by state.json's names, and its page. Stock reads a send
/// track's effect number as its engine, so there an engine and an effect never share one; players are numbered apart.
enum Pools : u32 {
    /// Synths, drum kits and sample engines.
    Engines = 0,
    /// Send effects.
    Effects,
    /// Players.
    Players,
    /// Screen pages.
    Pages,
    /// How many there are.
    Pools,
    /// An extension has no number: its slot has its row in the extension table instead (LoadPlan.hpp readContract),
    /// under this name.
    Extensions = Pools,
};
/// Each pool's key in state.json, and "extension" for the log and the status files.
inline constexpr const char* kPoolNames[] = {"engine", "effect", "player", "page", "extension"};
/// A machine whose small number was the same in every firmware (tooling/machines/layout.py FIXED_NUMBERS).
struct Fixed {
    /// Its ID.
    const char* id;
    /// @var Fixed::pool
    /// The Pools value its number is from.
    /// @var Fixed::number
    /// Its engine, effect or player number.
    u32 pool, number;
};
/// A kind of mod this runtime loads (tooling/loadable/xymod.py KINDS): its code in a package's
/// head, its name in the manifest and what its number is. A synth has two: its file has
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
/// The numbers state.json has for a mod: what a project saved without a companion (projects.md) means by them. No start
/// gives a mod one, or changes one.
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
};
/// Whether two pools' numbers must differ: engines' and effects' must, players' are apart.
/// @param a A Pools value.
/// @param b Another.
/// @return True when one number can't be in both.
static bool sameSpace(u32 a, u32 b)
{
    return (a == Players) == (b == Players);
}
/// What the start reads: the enabled ids (bytewise order), the held numbers and skips, the
/// one-shot request, and how each file read.
struct Start {
    /// The enabled mods, in Source::rows of settings.json.
    Id* enabled;
    /// How many there are.
    u32 enabledCount;
    /// The mods with numbers there, in bytewise order: writeState goes by it, so add one with insertRecord.
    Held held[kMaxHeld];
    /// How many there are.
    u32 heldCount;
    /// The packages to skip, in bytewise order, in Source::rows of state.json, which has room for
    /// one more.
    Skip* skipped;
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
};
/// Insert one validated record in bytewise ID order. The caller has checked capacity.
/// Keep this order so serialization needs no scratch arrays.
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
/// Sorts records by ID, bytewise (a heap sort: thousands take no longer for each).
/// @tparam T A record with an `id`.
/// @param rows The records.
/// @param count How many.
template <class T> static void sortById(T* rows, u32 count)
{
    for (u32 left = count / 2, end = count; end > 1;) {
        T row = rows[left ? left - 1 : end - 1];
        if (left) {
            --left;
        } else {
            rows[--end] = rows[0];
        }
        u32 at = left;
        for (u32 under; (under = 2 * at + 1) < end; at = under) {
            under += under + 1 < end && compare(rows[under].id, rows[under + 1].id) < 0;
            if (compare(row.id, rows[under].id) >= 0) {
                break;
            }
            rows[at] = rows[under];
        }
        rows[at] = row;
    }
}
/// Reads settings.json: the mods whose "enabled" is true. One with a bad ID is left out.
/// @param o Receives the enabled IDs and how the file was read; none enabled unless that is Ok.
/// @param from The file. Its rows then hold the IDs.
static void readSettings(Start& o, const Source& from)
{
    Json j{};
    o.enabled = static_cast<Id*>(from.rows);
    o.enabledCount = 0;
    o.settings = open(j, from, "open-xy.settings");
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
        const u32 on = member(j, t + 1, "enabled");
        if (on && j.tokens[on].type == True && modId(j, t, o.enabled[o.enabledCount].id)) {
            ++o.enabledCount;
        }
    }
    sortById(o.enabled, o.enabledCount);
}
/// Reads next-start.json. One of a later version counts as asking for no modules.
/// @param o Receives noModules and how the file was read.
/// @param from The file.
static void readNextStart(Start& o, const Source& from)
{
    Json j{};
    o.nextStart = open(j, from, "open-xy.next-start");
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
/// @param from The marker file.
/// @return 0 for none, 1-kMaxStartupAttempts, or kInvalidStartup.
static u32 priorStartupAttempts(const Source& from)
{
    Json json{};
    const How how = open(json, from, "open-xy.starting");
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
/// The numbers a damaged state.json still gives: every `"id": {"engine": n, "page": n}` in it, of
/// any pool, in order, wherever the damage is. Of two that share an ID or a number the first
/// counts.
/// @param o Receives them as its held numbers.
/// @param from The file; one that isn't there reads as none.
static void salvageState(Start& o, const Source& from)
{
    const unsigned char* const text = from.text;
    const u32 bytes = from.bytes == ~0u ? 0 : from.bytes;
    o.heldCount = o.skippedCount = 0;
    for (u32 at = 0; at < bytes && o.heldCount < kMaxHeld;) {
        if (text[at] != '"') {
            ++at;
            continue;
        }
        Json j{};
        j.text = text;
        j.bytes = bytes;
        j.tokens = from.tokens;
        j.room = from.values;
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
/// @param from The file, which writeState needs again. Its rows then hold the skips.
static void readState(Start& o, const Source& from)
{
    Json j{};
    o.skipped = static_cast<Skip*>(from.rows);
    o.heldCount = o.skippedCount = 0;
    o.state = open(j, from, "open-xy.state");
    if (o.state != Ok && o.state != TooNew) {
        if (o.state == Invalid) {
            salvageState(o, from);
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
        ok &= entry == Kept || (entry == Known && addHeld(o, h));
    }
    for (u32 t = 0; skipped && (t = nextField(j, skipped, t));) {
        Skip s{};
        const Entry entry = readEntry(j, t, t + 1, s);
        if (entry == Known) {
            o.skipped[o.skippedCount++] = s;
        }
        ok &= entry != Damaged;
    }
    sortById(o.skipped, o.skippedCount);
    if (!ok && o.state == Ok) {
        o.state = Invalid;
        salvageState(o, from);
    }
}
/// Sets crash.json's "unattributed_in_a_row" to 0 where it stands, its length kept with spaces.
/// @param from The file, whose text is changed.
/// @return False when there is nothing to change.
static bool endRow(const Source& from)
{
    Json j{};
    u32 count;
    if (open(j, from, "open-xy.crash") != Ok) {
        return false;
    }
    const u32 row = member(j, 0, "unattributed_in_a_row");
    if (!row || !integer(j, row, count) || !count) {
        return false;
    }
    const Token& number = j.tokens[row];
    for (u32 at = number.start; at < number.end; ++at) {
        from.text[at] = at == number.start ? '0' : ' ';
    }
    return true;
}
/// The reason for an extension without a free row.
inline constexpr u32 kNoSlot = 19;
/// One of the start's slots.
struct Planned {
    /// The mod's ID.
    char id[kIdBytes];
    /// Its installed package's kind, or null when there is none that this runtime loads.
    const Kind* kind;
    /// The Pools value its number is from: Engines without a kind.
    u32 pool;
    /// 0 to load it, else the reason it stays off: 24 skipped (its package's CRC is the one state.json skips), 25 no
    /// modules this start.
    u32 outcome;
};
/// Makes the start's slots, one for each enabled mod in bytewise order.
/// @param o The start.
/// @param out Receives the slots; room for one for each enabled mod.
/// @param crcOf Gives an installed package's CRC-32, ~0u when there is none.
/// @param kindOf Gives an installed package's kind, or null.
/// @param context Passed on to both.
static void plan(const Start& o, Planned* out, u32 (*crcOf)(const char* id, void* context),
                const Kind* (*kindOf)(const char* id, void* context), void* context)
{
    const Skip* skip = o.skipped; // both lists are in the IDs' order
    const Skip* const end = o.skipped + o.skippedCount;
    for (u32 n = 0; n < o.enabledCount; ++n) {
        Planned& p = out[n];
        copyId(p.id, o.enabled[n].id);
        p.kind = kindOf(p.id, context);
        p.pool = p.kind ? p.kind->pool : static_cast<u32>(Engines);
        p.outcome = o.noModules ? 25 : 0;
        while (skip < end && compare(skip->id, p.id) < 0) {
            ++skip;
        }
        if (!p.outcome && skip < end && !compare(skip->id, p.id) && crcOf(p.id, context) == skip->crc) {
            p.outcome = 24;
        }
    }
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
/// Enough room for what writeState writes: a line for each number and skip, and what it keeps, whose
/// members start a line of their own.
/// @param o The start it writes.
/// @param before The file readState was given.
/// @return Bytes.
static u32 stateRoom(const Start& o, const Source& before)
{
    return (before.bytes == ~0u ? 0 : before.bytes) + 8 * before.values +
           128 * (o.heldCount + o.skippedCount + 1);
}
/// Serialize the same canonical ordering and spacing as tooling/contract.py. What this version
/// doesn't know of the file that was read follows what it does, as it stands.
/// @param o The start whose held numbers and skips are written.
/// @param text The buffer.
/// @param room Its size in bytes.
/// @param before The file readState was given.
/// @return The bytes written; zero when they are more than fits.
static u32 writeState(const Start& o, char* text, u32 room, const Source& before)
{
    Json j{before.text, 0, 0, 0, before.tokens, before.values, true};
    if (o.state != Ok || !parse(j, before.text, before.bytes, before.tokens, before.values)) {
        before.tokens[0] = {}; // nothing to keep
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
    return w.ok ? w.used : 0;
}
} // namespace opxy::platform::contract
