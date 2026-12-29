/// @file
/// @brief Reads what services keep with a project, from a companion's sections or a project file's
/// parts, which hold the same (docs/projects.md, sections). The services stage it, and the open
/// project keeps its own until publishSections().
#pragma once
#include "../extension/MasterProcessor.hpp"
#include "ProjectCompanion.hpp"
#include "ProjectMods.hpp"
#include "ProjectPaths.hpp"
#ifdef OPXY_MULTI_LFO
#include "../extension/MultiLfo.hpp"
#endif

// The services' calls, which startup.cpp makes or answers for a build without them.
extern "C" {
/// Start staging step locks.
void sdkProjectLocksBegin() __asm__("sdk_project_locks_begin");
/// Stage the next byte of the step locks' pool.
/// @param byte It.
void sdkProjectLocksByte(opxy::u32 byte) __asm__("sdk_project_locks_byte");
/// A project is loaded: its step locks are the staged ones, if valid.
/// @param project Its buffer.
/// @param valid Whether they were read whole.
/// @return Whether they are taken.
opxy::u32 sdkProjectLocksLoaded(void* project, opxy::u32 valid) __asm__("sdk_project_locks_loaded");
/// Start staging the players' data.
void sdkProjectPlayersBegin() __asm__("sdk_project_players_begin");
/// Stage a track's player.
/// @param track The track.
void sdkProjectPlayersEntry(opxy::u32 track) __asm__("sdk_project_players_entry");
/// Say which player it is.
/// @param id Its ID.
/// @param length The ID's characters, 0 for an invalid one.
void sdkProjectPlayersId(const char* id, opxy::u32 length) __asm__("sdk_project_players_id");
/// Its state follows, byte by byte.
void sdkProjectPlayersState() __asm__("sdk_project_players_state");
/// Stage the next byte of a state or of words.
/// @param byte It.
void sdkProjectPlayersByte(opxy::u32 byte) __asm__("sdk_project_players_byte");
/// The player or the kept copy is read.
/// @param ok Whether it was read whole.
/// @return Whether it is staged.
opxy::u32 sdkProjectPlayersEnd(opxy::u32 ok) __asm__("sdk_project_players_end");
/// A project is loaded: its players' data is what was staged, if valid.
/// @param project Its buffer.
/// @param valid Whether it was read whole.
void sdkProjectPlayersLoaded(void* project, opxy::u32 valid) __asm__("sdk_project_players_loaded");
/// Stage a copy a track keeps of a player it was switched away from.
/// @param track The track.
/// @param id The player's ID.
/// @param length The ID's characters, 0 for an invalid one.
void sdkProjectPlayersKept(opxy::u32 track, const char* id,
                           opxy::u32 length) __asm__("sdk_project_players_kept");
/// Its parameters follow, byte by byte.
void sdkProjectPlayersWords() __asm__("sdk_project_players_words");
}

namespace opxy::platform::project_file {
using project_json::Parser;
using project_json::Text;

/// What was read for the project being loaded.
struct Sections {
    /// Whether the step locks were read whole.
    bool locks;
    /// Whether the players' data was.
    bool players;
    /// Whether the master processor's choice was.
    bool master;
    /// Whether the LFOs' data was.
    bool lfos;
    /// Its version.
    u32 lfoVersion;
    /// Whether there is data of track control machines, which read it themselves afterwards.
    bool control;
    /// Whether something was left out, which this project's next save then loses.
    bool leftOut;
    /// The player whose data each track has.
    Text named[kPlayerTracks];
};
/// The one project being loaded.
inline Sections sections;
/// The master processor's choice.
inline master_processor::Saved masterSaved;

/// Forget all that is staged.
inline void beginSections()
{
    sections = {};
    sdkProjectLocksBegin();
    sdkProjectPlayersBegin();
#ifdef OPXY_MULTI_LFO
    multi_lfo::loadBegin();
#endif
}
/// Skip a member of a section that this reader doesn't know.
/// @param p The document.
/// @return False for malformed JSON.
inline bool leaveOut(Parser& p)
{
    sections.leftOut = true;
    return p.skip();
}
/// Read a member that is base64.
/// @param p The document.
/// @param use Called with each byte.
/// @param ok Set to whether it is.
/// @return False for malformed JSON.
template <class Use> bool bytesOf(Parser& p, Use use, bool& ok)
{
    ok = false;
    return p.peek() == '"' ? p.base64(use, ok) : p.skip();
}
/// Read a section.
/// @param p The document.
/// @param version Receives its version, 0 for none that is valid.
/// @param member Called with the key of each other member, and must read its value.
/// @return False for malformed JSON.
template <class Member> bool readSection(Parser& p, u32& version, Member member)
{
    version = 0;
    bool ok = false;
    if (p.peek() != '{') {
        return p.skip();
    }
    const bool read = p.object([&](const Text& key) {
        return key.is("version") ? p.natural(version, ok) : member(key);
    });
    version = ok ? version : 0;
    return read;
}
/// Read a section that has nothing for this reader.
/// @param p The document.
/// @param version Receives its version, 0 for none that is valid.
/// @return False for malformed JSON.
inline bool otherSection(Parser& p, u32& version)
{
    return readSection(p, version, [&](const Text&) {
        return p.skip();
    });
}
/// Read a section with one member, which is base64.
/// @param p The document.
/// @param version Receives its version, 0 for none that is valid.
/// @param name The member's name.
/// @param use Called with each byte.
/// @param whole Set to whether it is there and valid.
/// @return False for malformed JSON.
inline bool bytesSection(Parser& p, u32& version, const char* name, void (*use)(u32), bool& whole)
{
    whole = false;
    return readSection(p, version, [&](const Text& key) {
        return key.is(name) ? bytesOf(p, use, whole) : leaveOut(p);
    });
}

/// Take a name of the master processor's, which a save writes back as it is.
/// @param to Receives it.
/// @param from The text.
/// @return Whether it is one (tooling/definitions.py identifier).
inline bool masterName(char (&to)[master_processor::Saved::name_bytes], const Text& from)
{
    if (!from.length || from.length >= sizeof to) {
        return false;
    }
    for (u32 i = 0; i < from.length; ++i) {
        const char c = from.bytes[i];
        if (!(c >= 'a' && c <= 'z') && !project_json::isDigit(c) && c != '_' && c != '-') {
            return false;
        }
        to[i] = c;
    }
    to[from.length] = 0;
    return true;
}
/// Read which mod's the master processor is.
/// @param p The document, at its ID.
/// @return False for malformed JSON.
inline bool masterMod(Parser& p)
{
    static_assert(master_processor::Saved::mod_bytes == kModIdBytes + 1);
    Text id;
    const bool read = p.text(id);
    if (!isModId(id.bytes, id.length)) {
        sections.leftOut = true;
        return read;
    }
    for (u32 i = 0; i <= id.length; ++i) {
        masterSaved.mod[i] = id.bytes[i];
    }
    return read;
}
/// Read the master processor's parameters.
/// @param p The document, at the object.
/// @param good Set to whether each has a value it can have.
/// @return False for malformed JSON.
inline bool masterValues(Parser& p, bool& good)
{
    masterSaved.count = 0;
    good = p.peek() == '{';
    if (!good) {
        return p.skip();
    }
    return p.object([&](const Text& id) {
        if (masterSaved.count == parameter_slots) {
            return leaveOut(p);
        }
        auto& to = masterSaved.values[masterSaved.count];
        if (!masterName(to.id, id)) {
            return leaveOut(p);
        }
        u32 value = 0;
        bool ok = false;
        if (!p.natural(value, ok)) {
            return false;
        }
        good = good && ok && value <= 0x7fffffff;
        to.value = static_cast<i32>(value);
        ++masterSaved.count;
        return true;
    });
}
/// Read open-xy.master-filter. Its processor need not be active yet: MasterFilterState.cpp matches
/// the names when it is.
/// @param p The document.
/// @param version Receives its version, 0 for none that is valid.
/// @return False for malformed JSON.
inline bool masterSection(Parser& p, u32& version)
{
    bool owner = false;
    bool values = true;
    masterSaved.count = 0;
    masterSaved.mod[0] = 0;
    const bool read = readSection(p, version, [&](const Text& key) {
        if (key.is("mod")) {
            return masterMod(p);
        }
        if (key.is("parameters")) {
            return masterValues(p, values);
        }
        if (!key.is("processor")) {
            return leaveOut(p);
        }
        Text id;
        const bool text = p.text(id);
        owner = masterName(masterSaved.owner, id);
        return text;
    });
    sections.master = version == 2 && owner && values;
    return read;
}

/// Read objects by instrument track.
/// @param p The document, at the object that holds them.
/// @param use Called at each track's object with the track.
/// @return False for malformed JSON.
template <class Use> bool eachPlayerTrack(Parser& p, Use use)
{
    return p.object([&](const Text& track) {
        const bool known = track.length == 1 && track.bytes[0] >= '0' && track.bytes[0] <= '7';
        return known && p.peek() == '{' ? use(static_cast<u32>(track.bytes[0] - '0')) : leaveOut(p);
    });
}
/// Stage the bytes that follow for the players.
/// @param p The document.
/// @param ok Set to whether they are there.
/// @return False for malformed JSON.
inline bool playerBytes(Parser& p, bool& ok)
{
    return bytesOf(
        p,
        [](u32 byte) {
            sdkProjectPlayersByte(byte);
        },
        ok);
}
/// Give a player that isn't here its place, which keeps the data that follows.
/// @param id The player's ID.
inline void expectPlayer(const char* id)
{
    const ProjectMod* const mod = modMemory.next().find(ModKind::Player, id);
    numberHere(ModKind::Player, id, mod ? mod->name : nullptr, mod ? mod->version : nullptr);
}
/// Read a copy a track keeps of a player it was switched away from.
/// @param p The document, at the copy.
/// @param track The track.
/// @param id The player's ID.
/// @return False for malformed JSON.
inline bool keptPlayer(Parser& p, u32 track, const Text& id)
{
    if (p.peek() != '{') {
        return leaveOut(p);
    }
    const bool valid = isModId(id.bytes, id.length);
    if (valid) {
        expectPlayer(id.ended());
    }
    sdkProjectPlayersKept(track, id.bytes, valid ? id.length : 0);
    bool state = true;
    bool words = true;
    const bool read = p.object([&](const Text& key) {
        if (key.is("state")) {
            sdkProjectPlayersState();
            return playerBytes(p, state);
        }
        if (key.is("words")) {
            sdkProjectPlayersWords();
            return playerBytes(p, words);
        }
        return leaveOut(p);
    });
    if (!sdkProjectPlayersEnd(read && state && words)) {
        sections.leftOut = true;
    }
    return read;
}
/// Read a track's player.
/// @param p The document, at it.
/// @param track The track.
/// @return False for malformed JSON.
inline bool trackPlayer(Parser& p, u32 track)
{
    sdkProjectPlayersEntry(track);
    Text& id = sections.named[track];
    bool identified = false;
    bool state = false;
    const bool read = p.object([&](const Text& key) {
        if (key.is("player")) {
            const bool text = p.text(id);
            identified = isModId(id.bytes, id.length);
            if (identified) {
                expectPlayer(id.ended());
            }
            sdkProjectPlayersId(id.bytes, identified ? id.length : 0);
            return text;
        }
        if (!key.is("state") || !identified) { // the ID says where the bytes go
            return leaveOut(p);
        }
        u32 count = 0;
        sdkProjectPlayersState();
        const bool bytes = bytesOf(
            p,
            [&count](u32 byte) {
                ++count;
                sdkProjectPlayersByte(byte);
            },
            state);
        state = state && count;
        return bytes;
    });
    if (!sdkProjectPlayersEnd(read && state)) {
        sections.leftOut = true;
    }
    if (!state) {
        id.length = 0;
    }
    return read;
}
/// Read open-xy.players.
/// @param p The document.
/// @param version Receives its version, 0 for none that is valid.
/// @return False for malformed JSON.
inline bool playersSection(Parser& p, u32& version)
{
    bool tracks = false;
    const bool read = readSection(p, version, [&](const Text& key) {
        if (p.peek() == '{' && key.is("kept")) {
            return eachPlayerTrack(p, [&](u32 track) {
                return p.object([&](const Text& id) {
                    return keptPlayer(p, track, id);
                });
            });
        }
        if (p.peek() == '{' && key.is("tracks")) {
            tracks = true;
            return eachPlayerTrack(p, [&](u32 track) {
                return trackPlayer(p, track);
            });
        }
        return leaveOut(p);
    });
    sections.players = version == 1 && tracks;
    return read;
}

/// Read a section that a service here keeps.
/// @param p The document, at its value.
/// @param name Its name, or null for one too long to be known.
/// @param alone Whether the document must end behind it.
/// @param version Receives its version, 0 for none that is valid.
/// @param taken Set to whether the service can use it.
/// @param read Set to false for malformed JSON.
/// @return False when no service keeps it: it wasn't read.
inline bool knownSection(Parser& p, const char* name, bool alone, u32& version, bool& taken,
                         bool& read)
{
    bool* valid = nullptr;
    if (!name) {
        return false;
    }
    if (same(name, "open-xy.control")) {
        read = otherSection(p, version); // the machines read it once the project is there
        sections.control = version == 1;
        valid = &sections.control;
    } else if (same(name, "open-xy.locks")) {
        read = bytesSection(p, version, "pool", sdkProjectLocksByte, sections.locks);
        sections.locks = sections.locks && version == 1;
        valid = &sections.locks;
    } else if (same(name, "open-xy.master-filter")) {
        read = masterSection(p, version);
        valid = &sections.master;
    } else if (same(name, "open-xy.players")) {
        read = playersSection(p, version);
        valid = &sections.players;
#ifdef OPXY_MULTI_LFO
    } else if (same(name, "open-xy.lfo-copies")) {
        read = bytesSection(p, version, "copies", multi_lfo::loadByte, sections.lfos);
        sections.lfos = sections.lfos && version && version <= multi_lfo::save_version;
        sections.lfoVersion = version;
        valid = &sections.lfos;
#endif
    } else {
        return false;
    }
    read = read && (!alone || p.end());
    *valid = *valid && read;
    taken = *valid;
    return true;
}
/// Give the services what was read for them, for the project that is loaded now. Only the control
/// service still has to read its own.
/// @param project Stock's project buffer, its numbers this firmware's.
inline void publishSections(void* project)
{
    if (sections.master) {
        master_processor::loaded_state(
            static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(project)), masterSaved);
    }
    sdkProjectPlayersLoaded(project, sections.players);
    if (!sdkProjectLocksLoaded(project, sections.locks) && sections.locks) {
        sections.leftOut = true;
    }
#ifdef OPXY_MULTI_LFO
    if (!multi_lfo::loadEnd(sections.lfos ? sections.lfoVersion : 0, true, project) &&
        sections.lfos) {
        sections.leftOut = true;
    }
#endif
}
} // namespace opxy::platform::project_file
