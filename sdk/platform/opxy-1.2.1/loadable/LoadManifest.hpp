/// @file
/// @brief Check a package manifest against the base's interface and services.
#pragma once

#include "LoadContract.hpp"

namespace opxy::platform::contract {
/// The most capabilities a manifest may need.
inline constexpr u32 kMaxNeeds = 32;
/// @var kPlayerRoomMost
/// The most a loaded player's save may write (definitions.py PROJECT_STATE_MOST): what a base serves
/// (LoadRooms.hpp). A manifest's `player` past it is refused (21).
/// @var kPlayerExtraMost
/// The most extra state a loaded player may keep (STATE_EXTRA_MOST), likewise.
inline constexpr u32 kPlayerRoomMost = 4096, kPlayerExtraMost = 4096;
/// A player's room without the field (opxy::player::project_state_bytes).
inline constexpr u32 kPlayerRoomDefault = 1024;
// A package's manifest (tooling/loadable/reference_loader.py manifest_reason): 0, or why it is
// refused (5, 6, 7, 8, 9, 10, 11, 12, 21 a need not offered, 27 an import not offered); its display
// name into name (16 bytes), the need or import refused into need (`room` bytes, NUL-terminated).
/// Whether a list of names has one.
/// @param offered The names this base offers.
/// @param count How many.
/// @param p The name asked for, without a NUL.
/// @param n Its bytes.
/// @return True when it is there.
static bool offers(const char* const* offered, u32 count, const unsigned char* p, u32 n)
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
static u32 needOf(const Json& j, u32 t, char* need, u32 room, u32 reason)
{
    const Token& k = j.tokens[t];
    for (u32 i = 0; i + 1 < room; ++i) {
        need[i] = k.start + i < k.end ? static_cast<char>(j.text[k.start + i]) : 0;
    }
    need[room - 1] = 0;
    return reason;
}
/// Copy a need this base does not offer, named here.
/// @param text The need.
/// @param need Set to it, cut to fit.
/// @param room The bytes in `need`.
/// @param reason The reason.
/// @return `reason`, for the caller to return.
static u32 needNamed(const char* text, char* need, u32 room, u32 reason)
{
    u32 i = 0;
    for (; i + 1 < room && text[i]; ++i) {
        need[i] = text[i];
    }
    need[i] = 0;
    return reason;
}
/// A player's room and extra state as its manifest states them (`player`: project_bytes 1 to kPlayerRoomMost,
/// extra_bytes 0 to kPlayerExtraMost), or the default room and none without the field.
/// @param j The manifest.
/// @param room Set to the room.
/// @param extra Set to the extra state's bytes.
/// @return 0, or the field this base does not serve.
static const char* playerRoom(const Json& j, u32& room, u32& extra)
{
    room = kPlayerRoomDefault;
    extra = 0;
    const u32 player = member(j, 0, "player");
    if (!player) {
        return nullptr;
    }
    const bool object = j.tokens[player].type == Object;
    const u32 bytes = object ? member(j, player, "project_bytes") : 0;
    const u32 more = object ? member(j, player, "extra_bytes") : 0;
    if (!bytes || !integer(j, bytes, room) || room < 1 || room > kPlayerRoomMost) {
        return "player.project_bytes";
    }
    if (!more || !integer(j, more, extra) || extra > kPlayerExtraMost) {
        return "player.extra_bytes";
    }
    return nullptr;
}
/// A text as a display name, 1-15 printable ASCII characters, none of them '"' or '\\'.
/// @param text The text.
/// @param n Its bytes.
/// @param nameOut Set to the name, padded with zeros to 16 bytes.
/// @return Whether it is one.
static bool displayName(const char* text, u32 n, char* nameOut)
{
    if (n < 1 || n > 15) {
        return false;
    }
    for (u32 i = 0; i < n; ++i) {
        const char c = text[i];
        if (c < 32 || c > 126 || c == '\\' || c == '"') {
            return false;
        }
    }
    for (u32 i = 0; i < 16; ++i) {
        nameOut[i] = i < n ? text[i] : 0;
    }
    return true;
}
/// A mod's display name.
/// @param j The manifest.
/// @param nameOut Set to the name, padded with zeros to 16 bytes.
/// @return Whether it has a valid one.
static bool displayName(const Json& j, char* nameOut)
{
    const u32 name = member(j, 0, "name");
    if (!name || j.tokens[name].type != String) {
        return false;
    }
    const contract::Token& t = j.tokens[name];
    return displayName(reinterpret_cast<const char*>(j.text) + t.start, t.end - t.start, nameOut);
}
/// The mod's version, which a project file states with the mod's data.
/// @param j The manifest.
/// @param version Set to it, empty when there is none or it doesn't fit.
static void modVersion(const Json& j, char (&version)[24])
{
    const u32 t = member(j, 0, "version");
    const u32 n = t && j.tokens[t].type == String ? j.tokens[t].end - j.tokens[t].start : 0;
    for (u32 i = 0; i < sizeof version; ++i) {
        version[i] = n < sizeof version && i < n ? static_cast<char>(j.text[j.tokens[t].start + i]) : '\0';
    }
}
/// Check a package's manifest against this base, in the standard's order.
/// @param text The manifest.
/// @param bytes Its size.
/// @param tokens Scratch for its values: kTokens.
/// @param lineId The ID it must have, its file's name.
/// @param headKind The kind the file's head names, or null for one this base doesn't load.
/// @param osName This base's OS version, which `os` must list in a file that has one.
/// @param importName The one interface a file may import.
/// @param abiMajor The interface's major version here, which the file's must equal.
/// @param abiMinor Its minor version here, the highest the file may ask for.
/// @param offered The services this base has.
/// @param offeredCount How many.
/// @param nameOut Set to the display name (16 bytes).
/// @param minor Set to the interface's minor version the file states.
/// @param need Set to the need or import it is refused for.
/// @param room The bytes in `need`.
/// @return 0, or the reason it is refused.
static u32 checkManifest(const unsigned char* text, u32 bytes, Token* tokens, const char* lineId,
                         const Kind* headKind, const char* osName, const char* importName,
                         u32 abiMajor, u32 abiMinor, const char* const* offered, u32 offeredCount,
                         char* nameOut, u32& minor, char* need, u32 room)
{
    Json j{};
    if (!parse(j, text, bytes, tokens)) {
        return 12;
    }
    u32 version;
    u32 major = 0;
    minor = 0;
    char id[kIdBytes];
    const u32 schema = member(j, 0, "schema");
    const u32 v = member(j, 0, "schema_version");
    const u32 idt = member(j, 0, "id");
    if (j.tokens[0].type != Object || !schema || !equals(j, schema, "open-xy.module") || !v ||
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
    const u32 imports = member(j, 0, "imports");
    if (!imports || j.tokens[imports].type != Object) {
        return 12;
    }
    for (u32 t = imports + 1; t < j.tokens[imports].next; t = j.tokens[t + 1].next) {
        if (j.tokens[t + 1].type != String) {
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
        return needNamed(importName, need, room, 27);
    }
    if (major != abiMajor) {
        return 6;
    }
    if (minor > abiMinor) {
        return 7;
    }
    // Only a file that depends on one OS states `os`: the interface's version decides for every
    // other, and is read first, so that a file for another interface says so whatever it states.
    bool forOs = !os;
    for (u32 t = os + 1; os && j.tokens[os].type == Array && t < j.tokens[os].next;
         t = j.tokens[t].next) {
        forOs = forOs || equals(j, t, osName);
    }
    if (!forOs) {
        return 9;
    }
    const u32 needs = member(j, 0, "needs");
    if (needs) {
        if (j.tokens[needs].type != Array) {
            return 12;
        }
        u32 count = 0;
        for (u32 t = needs + 1; t < j.tokens[needs].next; t = j.tokens[t].next) {
            if (j.tokens[t].type != String || ++count > kMaxNeeds) {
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
    u32 playerBytes, playerExtra;
    if (const char* const field = playerRoom(j, playerBytes, playerExtra)) {
        return needNamed(field, need, room, 21);
    }
    if (!displayName(j, nameOut)) {
        return 12;
    }
    return 0;
}
} // namespace opxy::platform::contract
