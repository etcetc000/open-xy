/// @file
/// @brief The mods of a project: what its file lists (docs/project-file.md, openxy.json), what
/// their numbers mean here, and what the next save writes.
#pragma once
#include "ModNumbers.hpp"
#include "ProjectJson.hpp"
#include "ProjectPart.hpp"

namespace opxy::platform::project_file {
/// The version of this Open-XY (startup_label.s).
/// @return Linker-supplied address of its text.
extern "C" const char releaseVersion[] __asm__("sdk_release_version");
using platform::kModIdBytes;
using platform::kNameBytes;
/// Whether text is a mod's ID: a lowercase letter, then lowercase letters, digits, underscores,
/// hyphens or periods.
/// @param text Its characters. They need no end.
/// @param length How many.
/// @return True when it is.
bool isModId(const char* text, u32 length);

/// What a mod's number in a pattern stands for, in the order a file lists one ID's entries.
enum class ModKind : u8 {
    /// It has none.
    None,
    /// An effect on a send track.
    Effect,
    /// An engine on an instrument or CV track.
    Engine,
    /// A note player.
    Player,
};
/// The kinds that have a number.
constexpr ModKind kNumbered[] = {ModKind::Effect, ModKind::Engine, ModKind::Player};
/// The member of openxy.json that gives a kind's number.
/// @param kind The kind, not None.
/// @return Its key.
inline const char* keyOf(ModKind kind)
{
    return kind == ModKind::Effect ? "effect" : kind == ModKind::Engine ? "engine" : "player";
}
/// Below it, a player's number is one of stock's, which no mod has.
constexpr u32 kFirstPlayerType = 6;
/// Tracks whose player keeps data with a project.
constexpr u32 kPlayerTracks = 8;
static_assert(kNameBytes == project_json::Text::kBytes);

/// A mod of a project.
struct ProjectMod {
    /// Its number in the project's patterns.
    u32 number;
    /// This firmware's number for it, or 0 until a pattern asks and when it isn't here.
    u32 here;
    /// What its number stands for.
    ModKind kind;
    /// In a save: whether the mod itself wrote all the data the project has of it.
    bool wrote;
    /// Its ID, ended by a NUL as the next two.
    char id[kModIdBytes + 1];
    /// Its name, or empty.
    char name[kNameBytes + 1];
    /// Its version, or empty.
    char version[kNameBytes + 1];
};

/// What numbers are in this firmware, or 0 for a mod that isn't here.
struct NumbersHere {
    /// A mod's (numberHere).
    u32 (*of)(ModKind kind, const char* id, const char* name, const char* version);
    /// That of a number the project doesn't list. Null when it lists all it uses.
    u32 (*unlisted)(ModKind kind, u32 number);
};

/// The mods of one project. Past the first few they are in a block of stock's heap that grows with
/// them.
class ProjectMods {
public:
    /// What reading a file's list came to.
    enum class Read {
        /// It is there.
        Whole,
        /// It was written by a newer Open-XY, for readers that know more.
        Newer,
        /// It breaks the format's rules.
        Broken,
    };
    /// Forget the last ones that were added.
    /// @param count How many stay.
    void shorten(u32 count)
    {
        count_ = count;
        full_ = false;
    }
    /// Read openxy.json.
    /// @param p The document.
    /// @return What it came to.
    Read read(project_json::Parser& p);
    /// Add a mod at the end.
    /// @param kind What its number stands for.
    /// @param number It.
    /// @param id The mod's ID. It needs no end.
    /// @param length The ID's characters.
    /// @return It, or null when stock's heap is full. It stays where it is until the next one.
    ProjectMod* add(ModKind kind, u32 number, const char* id, u32 length);
    /// Add a mod where a file lists it, or find it there. When there is no room, writeTo() fails.
    /// @param kind What its number stands for.
    /// @param number It.
    /// @param id The mod's ID, ended by a NUL.
    void use(ModKind kind, u32 number, const char* id);
    /// Add the players of a companion that doesn't list them: the type in a track's current pattern
    /// is the player whose data the track has. Where another track says something else, neither
    /// counts.
    /// @param project Stock's project buffer.
    /// @param players Each instrument track's player, or an empty text.
    void addPlayers(const void* project, const project_json::Text (&players)[kPlayerTracks]);
    /// Add the mods whose numbers a project's patterns hold.
    /// @param project Stock's project buffer.
    /// @param idOf Gives the ID of the mod that has a number, or null for one of stock's.
    void useNumbers(void* project, const char* (*idOf)(ModKind kind, u32 number));
    /// Say who wrote the data of a mod that is being saved.
    /// @param id The mod's ID.
    /// @param itself Whether the mod did, not another build that had the data before.
    void wrote(const char* id, bool itself);
    /// Give a mod a name and a version. One too long for a file is cut.
    /// @param mod The mod.
    /// @param name The name, or null.
    /// @param version The version, or null.
    static void call(ProjectMod& mod, const char* name, const char* version);
    /// Write openxy.json.
    /// @param part Where it goes.
    /// @return False when a mod had no room: the file would be wrong without it.
    bool writeTo(PartWriter& part) const;
    /// Change every pattern of a project to this firmware's numbers, all at once, so two mods can
    /// trade theirs.
    /// @param project Stock's project buffer, which nothing reads yet.
    /// @param numbers This firmware's.
    /// @return False when a pattern used a mod this firmware doesn't have.
    bool translate(void* project, const NumbersHere& numbers);
    /// How many there are.
    /// @return Their count.
    [[nodiscard]] u32 count() const
    {
        return count_;
    }
    /// The first.
    /// @return It.
    ProjectMod* begin()
    {
        return mods_;
    }
    /// The end of them.
    /// @return Past the last.
    ProjectMod* end()
    {
        return mods_ + count_;
    }
    /// Find what is said of a mod.
    /// @param kind Its kind. An entry without a number is any kind's, and None finds any.
    /// @param id Its ID.
    /// @return It, or null.
    [[nodiscard]] const ProjectMod* find(ModKind kind, const char* id) const;

private:
    /// Read one mod.
    /// @param p The document, at its value.
    /// @param good Cleared when it breaks a rule.
    /// @return False for malformed JSON.
    bool readMod(project_json::Parser& p, bool& good);
    /// Change one number.
    /// @param kind What it stands for.
    /// @param number It.
    /// @param numbers This firmware's.
    /// @return False when its mod isn't here.
    bool translate(ModKind kind, u32& number, const NumbersHere& numbers);
    /// Make room for one more.
    /// @return False when stock's heap is full.
    bool grow();

    /// How many mods need no block: a project with no more opens and saves whatever the heap has.
    static constexpr u32 kFirstRoom = 32;
    /// Room for those.
    ProjectMod first_[kFirstRoom] = {};
    /// The mods: null before the first, then first_ or the block.
    ProjectMod* mods_ = nullptr;
    /// How many.
    u32 count_ = 0;
    /// How many there is room for.
    u32 room_ = 0;
    /// Whether one had no room.
    bool full_ = false;
};

/// The open project's mods, and those of the project being loaded or saved: only one that succeeds
/// changes which are which.
struct ModMemory {
    /// Both.
    ProjectMods lists[2];
    /// The open project's place.
    u32 current = 0;
    /// The open project's.
    /// @return Its list.
    [[nodiscard]] const ProjectMods& open() const
    {
        return lists[current];
    }
    /// The one that takes its place next.
    /// @return A list to fill.
    ProjectMods& next()
    {
        return lists[1 - current];
    }
    /// Put it there.
    void swap()
    {
        current = 1 - current;
    }
};
/// What the firmware remembers (ProjectLoad.cpp).
extern ModMemory modMemory;
/// This firmware's number for a mod (ProjectLoad.cpp). The loader gives one that isn't here its
/// own, so that what the project has for it stays.
/// @param kind What the number stands for.
/// @param id The mod's ID.
/// @param name What the project calls it, or null.
/// @param version The version the project has for it, or null.
/// @return It, or 0 when it isn't here and there is no loader or no room.
u32 numberHere(ModKind kind, const char* id, const char* name, const char* version);
} // namespace opxy::platform::project_file
