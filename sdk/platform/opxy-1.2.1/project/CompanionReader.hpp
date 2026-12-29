/// @file
/// @brief Reads companions, the `.oxy` files that Open-XY up to 0.9 saved beside each `.xy`
/// (docs/projects.md). Nothing writes them any more.
#pragma once
#include "ProjectPaths.hpp"
#include "ProjectSections.hpp"

namespace opxy::platform::companion {
using project_file::ModKind;
using project_file::Path;
using project_file::ProjectMods;
using project_json::Parser;
using project_json::Text;

/// The most a companion takes.
constexpr u32 kMostBytes = 144 * 1024;
/// The most its players' part takes, `song@players.oxy`.
constexpr u32 kMostPartBytes = 256 * 1024;

/// The project a companion was saved with.
struct Binding {
    /// Its size.
    u32 bytes;
    /// Its CRC-32.
    u32 crc;
    /// Whether both are known.
    bool valid;
    /// Whether it is another's.
    /// @param other The other.
    /// @return True when both are known and the same.
    [[nodiscard]] bool is(const Binding& other) const
    {
        return valid && other.valid && bytes == other.bytes && crc == other.crc;
    }
};
/// Read a whole file for its size and CRC-32.
/// @param path Its path.
/// @return Both, or none when it can't be read.
inline Binding measure(const char* path)
{
    Binding found = {};
    project_file::File* const file = project_file::openFile(path, "rb");
    if (!file) {
        return found;
    }
    project_json::Source source(file, project_file::kMostBytes);
    while (const u32 count = source.nextChunk()) {
        found.crc = crc32(found.crc, project_json::chunk, count);
        found.bytes += count;
    }
    project_file::closeFile(file);
    found.valid = true;
    return found;
}

/// What the last companion read says, beside what the services staged.
struct Contents {
    /// Receives the mods whose numbers it lists.
    ProjectMods* mods;
    /// Whether open-xy.machines is for this OS version.
    bool machines;
    /// Whether open-xy.player-types is there.
    bool types;
    /// The project it was saved with.
    Binding project;
    /// Its players' part, when it has one.
    Binding part;
};
/// The one that is being read.
inline Contents contents;

/// Take a number.
/// @param id The ID of the mod it stands for.
/// @param kind What it stands for.
/// @param number It.
/// @return False when there is no room or the ID isn't one.
inline bool list(const Text& id, ModKind kind, u32 number)
{
    return project_file::isModId(id.bytes, id.length) &&
           contents.mods->add(kind, number, id.bytes, id.length);
}

/// Read a member that must be a certain text.
/// @param p The document.
/// @param text The text.
/// @param same Set to whether it is.
/// @return False for malformed JSON.
inline bool textIs(Parser& p, const char* text, bool& same)
{
    Text found;
    const bool read = p.text(found);
    same = found.is(text);
    return read;
}
/// Read a size and CRC-32.
/// @param p The document.
/// @param binding Receives both.
/// @return False for malformed JSON.
inline bool bindingMember(Parser& p, Binding& binding)
{
    bool sized = false;
    bool summed = false;
    binding = {};
    if (p.peek() != '{') {
        return p.skip();
    }
    const bool read = p.object([&](const Text& key) {
        if (key.is("bytes")) {
            return p.natural(binding.bytes, sized);
        }
        if (!key.is("crc32")) {
            return p.skip();
        }
        Text text;
        const bool string = p.text(text);
        summed = text.length == 8;
        for (u32 i = 0; summed && i < 8; ++i) {
            const char c = text.bytes[i];
            const bool digit = project_json::isDigit(c);
            summed = digit || (c >= 'a' && c <= 'f');
            binding.crc = binding.crc << 4 | static_cast<u32>(digit ? c - '0' : c - 'a' + 10);
        }
        return string;
    });
    binding.valid = sized && summed;
    return read;
}
/// Read one machine of open-xy.machines.
/// @param p The document, at its value.
/// @param id Its ID.
/// @param good Cleared when it isn't an engine or an effect with a page.
/// @return False for malformed JSON.
inline bool machineEntry(Parser& p, const Text& id, bool& good)
{
    if (p.peek() != '{') {
        good = false;
        return p.skip();
    }
    bool engine = false;
    bool effect = false;
    bool page = false;
    u32 number = 0;
    const bool read = p.object([&](const Text& key) {
        u32 other = 0;
        if (key.is("page")) {
            return p.natural(other, page);
        }
        return key.is("engine")   ? p.natural(number, engine)
               : key.is("effect") ? p.natural(number, effect)
                                  : p.skip();
    });
    good = good && page && engine != effect &&
           list(id, effect ? ModKind::Effect : ModKind::Engine, number);
    return read;
}
/// Read open-xy.machines or open-xy.player-types.
/// @param p The document.
/// @param players Whether it lists players.
/// @param applies Set to whether its numbers are for this OS version.
/// @param valid Cleared when it breaks a rule.
/// @return False for malformed JSON.
inline bool numbersSection(Parser& p, bool players, bool& applies, bool& valid)
{
    const u32 before = contents.mods->count();
    u32 version = 0;
    bool ours = false;
    bool good = false;
    const bool read = project_file::readSection(p, version, [&](const Text& key) {
        if (key.is("profile")) {
            return textIs(p, "opxy-1.2.1", ours);
        }
        if (!key.is(players ? "players" : "machines") || p.peek() != '{') {
            return p.skip();
        }
        good = true;
        return p.object([&](const Text& id) {
            if (!players) {
                return machineEntry(p, id, good);
            }
            u32 number = 0;
            bool ok = false;
            const bool entry = p.natural(number, ok);
            good = good && ok && list(id, ModKind::Player, number);
            return entry;
        });
    });
    applies = version == 1 && ours && good;
    if (!applies) {
        contents.mods->shorten(before);
    }
    // A list of players that breaks a rule translates nothing. One of machines says that the
    // companion can't be trusted.
    valid = valid && version && (players || version > 1 || good);
    return read;
}
/// Read open-xy.parts.
/// @param p The document.
/// @param version Receives its version, 0 for none that is valid.
/// @return False for malformed JSON.
inline bool partsSection(Parser& p, u32& version)
{
    const bool read = project_file::readSection(p, version, [&](const Text& key) {
        return key.is("players") ? bindingMember(p, contents.part) : p.skip();
    });
    contents.part.valid = contents.part.valid && version == 1;
    return read;
}
/// Read one section.
/// @param p The document, at its value.
/// @param name Its name.
/// @param valid Cleared when it breaks the rules for all sections.
/// @return False for malformed JSON.
inline bool section(Parser& p, const Text& name, bool& valid)
{
    using project_file::sections;
    if (name.is("open-xy.machines")) {
        return numbersSection(p, false, contents.machines, valid);
    }
    if (name.is("open-xy.player-types")) {
        bool applies = false;
        contents.types = true;
        const bool read = numbersSection(p, true, applies, valid);
        sections.leftOut = sections.leftOut || !applies;
        return read;
    }
    u32 version = 0;
    bool known = true;
    bool read = false;
    if (name.is("open-xy.parts")) {
        read = partsSection(p, version);
    } else if (name.is("open-xy.part")) { // what the players' part says of itself
        read = project_file::otherSection(p, version);
    } else if (!project_file::knownSection(p, name.ended(), false, version, known, read)) {
        read = project_file::otherSection(p, version);
        known = false;
    }
    sections.leftOut = sections.leftOut || !known;
    valid = valid && version;
    return read;
}
/// Read a companion or its players' part.
/// @param p The document.
/// @param project Receives the project it was saved with.
/// @return Whether it is valid.
inline bool document(Parser& p, Binding& project)
{
    bool format = false;
    bool versioned = false;
    bool listed = false;
    bool valid = true;
    u32 version = 0;
    project = {};
    const bool read = p.object([&](const Text& key) {
        if (key.is("format")) {
            return textIs(p, "open-xy-project", format);
        }
        if (key.is("version")) {
            return p.natural(version, versioned);
        }
        if (key.is("project")) {
            return bindingMember(p, project);
        }
        if (!key.is("sections") || p.peek() != '{') {
            return p.skip();
        }
        listed = true;
        return p.object([&](const Text& name) {
            return section(p, name, valid);
        });
    });
    return read && p.end() && format && versioned && version == 1 && listed && valid &&
           project.valid;
}

/// A name of a file beside a project.
/// @param project The project, which ends in `.xy`.
/// @param ending What takes the place of that.
/// @return Its path.
inline Path beside(const char* project, const char* ending)
{
    Path path(project);
    path.drop(sizeof project_file::kStockEnding - 1);
    path.put(ending);
    return path;
}
/// Read a companion or its players' part from the card.
/// @param path Its path.
/// @param most The most bytes it may take.
/// @param project Receives the project it was saved with.
/// @return Whether it is valid.
inline bool readFile(const Path& path, u32 most, Binding& project)
{
    project_file::File* const file =
        path.whole() ? project_file::openFile(path.text(), "rb") : nullptr;
    if (!file) {
        return false;
    }
    Parser p{project_json::Source(file, most)};
    const bool valid = document(p, project);
    project_file::closeFile(file);
    return valid;
}
/// Read the companion that a project with this name would have.
/// @param named The name.
/// @param project The project that was loaded.
/// @return Whether it is valid and that project's.
inline bool readFor(const char* named, const Binding& project)
{
    contents.mods->shorten(0);
    contents.machines = contents.types = false;
    contents.part = {};
    project_file::beginSections();
    if (!readFile(beside(named, ".oxy"), kMostBytes, contents.project)) {
        return false;
    }
    if (!contents.project.is(project)) {
        return false;
    }
    // Players it had no room for: from the part it names, or none.
    if (contents.part.valid && !project_file::sections.players) {
        const Path part = beside(named, "@players.oxy");
        Binding of = {};
        if (!measure(part.text()).is(contents.part) || !readFile(part, kMostPartBytes, of) ||
            !of.is(project)) {
            project_file::sections.players = false;
            project_file::sections.leftOut = true;
        }
    }
    return true;
}
/// The song a file of its history belongs to: stock moved the song there before it saved over it,
/// and its companion stayed.
/// @param path `.../backups/song.xy/0003.xy`.
/// @param song Receives `.../song.xy`.
/// @return False for any other path.
inline bool songOf(const char* path, Path& song)
{
    static constexpr char kHistory[] = "backups/";
    u32 file = 0;
    u32 folder = 0;
    for (u32 i = 0; path[i]; ++i) {
        if (path[i] == '/') {
            folder = file;
            file = i;
        }
    }
    const u32 length = sizeof kHistory - 1;
    if (folder < length || !project_file::startsWith(path + folder + 1 - length, kHistory)) {
        return false;
    }
    song = Path(path);
    song.drop(project_file::lengthOf(path) - (folder + 1 - length));
    Path name(path + folder + 1);
    name.drop(project_file::lengthOf(path + file));
    song.put(name.text());
    return true;
}
/// Find and read a project's companion: beside it, or beside the song it is an earlier version of.
/// @param path The project.
/// @param from Receives the project path whose companion it was.
/// @param mods Receives the mods whose numbers it lists.
/// @return Whether there is one.
inline bool find(const char* path, Path& from, ProjectMods& mods)
{
    contents.mods = &mods;
    const Binding project = measure(path);
    from = Path(path);
    if (!project.valid) {
        return false;
    }
    if (readFor(from.text(), project)) {
        return true;
    }
    return songOf(path, from) && readFor(from.text(), project);
}
} // namespace opxy::platform::companion
