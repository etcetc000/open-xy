/// @file
/// @brief The names projects have on the card, and what the card can do with files.
#pragma once
#include "ProjectZip.hpp"

namespace opxy::platform::project_file {
/// The ending of a project file.
constexpr char kEnding[] = ".openxy";
/// The ending of stock's own project.
constexpr char kStockEnding[] = ".xy";
/// What follows a file's name while it is being written.
constexpr char kPartial[] = ".tmp";
/// The same while there is one with that name already, from a save that was cut off. A rename that
/// was cut off leaves the project's data under both names, so that one is neither written nor
/// deleted while the project needs it.
constexpr char kSecondPartial[] = ".tmp.tmp";
/// Where the open project is saved between songs, as we save it.
constexpr char kWorkspace[] = "/fat32/projects/workspace.openxy";
/// And as stock does.
constexpr char kStockWorkspace[] = "/fat32/projects/workspace.xy";
/// The user's own projects.
constexpr char kUserFolder[] = "/fat32/projects/user/";
/// Projects with stock's ending that have been saved as ours, an ordinary group in every version's
/// list.
constexpr char kBackups[] = "/fat32/projects/backups/";

/// Whether the card has something at a path, readable or not.
/// @param path The path.
/// @return False when there is nothing.
inline bool isThere(const char* path)
{
    return stock<u32(const char*)>(OPXY_STOCK(8c040c24))(path) != 0;
}
/// Ask the card for a file's size, without opening it.
/// @param path Its path.
/// @return Its bytes, or a negative number when the card can't tell.
inline i32 sizeOf(const char* path)
{
    return stock<i32(const char*)>(OPXY_STOCK(8c0409d4))(path);
}
/// Rename a file or a folder, in place of a file or an empty folder that has the new name.
/// @param from Its path.
/// @param to Its new path.
/// @return Whether it went well.
inline bool renameFile(const char* from, const char* to)
{
    return stock<i32(const char*, const char*)>(OPXY_STOCK(8fed0908))(from, to) == 0;
}
/// Delete a file.
/// @param path Its path.
inline void removeFile(const char* path)
{
    stock<i32(const char*)>(OPXY_STOCK(8c0bd666))(path);
}
/// Make a folder, unless it is there.
/// @param path Its path.
inline void makeFolder(const char* path)
{
    stock<i32(const char*, u32)>(OPXY_STOCK(8c0bd5bc))(path, 0777);
}
/// Open a file.
/// @param path Its path.
/// @param mode How, as fopen takes it.
/// @return The file, or null.
inline File* openFile(const char* path, const char* mode)
{
    return stock<File*(const char*, const char*)>(OPXY_STOCK(8fed0348))(path, mode);
}
/// Close a file.
/// @param file It.
/// @return False when what was written could not be stored.
inline bool closeFile(File* file)
{
    return stock<i32(File*)>(OPXY_STOCK(8fed00ae))(file) == 0;
}
/// Compare two texts as a file's keys and IDs are sorted.
/// @param a,b The texts, ended by a NUL.
/// @return Below 0 when a comes first, 0 when they are the same.
i32 compare(const char* a, const char* b);
/// Whether two texts are the same.
/// @param a,b The texts, ended by a NUL.
/// @return True when they are.
bool same(const char* a, const char* b);
/// Whether a text begins with another.
/// @param text The text.
/// @param start The other.
/// @return True when it does.
bool startsWith(const char* text, const char* start);
/// Whether a text ends with another.
/// @param text The text.
/// @param ending The other.
/// @return True when it does.
bool endsWith(const char* text, const char* ending);
/// Whether a path begins with another as the card compares names: "Song" and "song" are one file.
/// Only letters without accents are compared so.
/// @param path The path.
/// @param start The other.
/// @return True when it does.
bool isWithin(const char* path, const char* start);
/// The part of a path behind the last slash.
/// @param path The path.
/// @return Where it starts.
const char* nameOf(const char* path);

/// A path built in place.
class Path {
public:
    /// Bytes it takes at most, its end included.
    static constexpr u32 kRoom = 256;
    /// Start with nothing.
    Path() = default;
    /// Start with text.
    /// @param text The text.
    explicit Path(const char* text)
    {
        put(text);
    }
    /// Start with two texts.
    /// @param text The first.
    /// @param more The second.
    Path(const char* text, const char* more)
    {
        put(text);
        put(more);
    }
    /// Add text.
    /// @param text The text.
    void put(const char* text);
    /// Add a number.
    /// @param value The number.
    void number(u32 value);
    /// Take characters away from the end.
    /// @param count How many.
    void drop(u32 count);
    /// Take the ending away.
    /// @param ending What it ends with.
    /// @return False when it ends otherwise, and stays.
    bool dropEnding(const char* ending);
    /// Whether all of it had room.
    /// @return False when some was left out: it is no path then.
    [[nodiscard]] bool whole() const
    {
        return whole_;
    }
    /// The path.
    /// @return Its characters, ended by a NUL.
    [[nodiscard]] const char* text() const
    {
        return text_;
    }

private:
    /// The characters.
    char text_[kRoom] = {};
    /// How many.
    u32 length_ = 0;
    /// Whether none was left out.
    bool whole_ = true;
};
/// Whether the card has a file with a name and an ending.
/// @param base The path without the ending.
/// @param ending The ending.
/// @return False when there is none.
inline bool isThere(const Path& base, const char* ending)
{
    const Path path(base.text(), ending);
    return path.whole() && isThere(path.text());
}
/// Find a free name: the name itself, or with " 1", " 2" and so on behind it.
/// @param name The path without an ending.
/// @param taken Says of a path without an ending whether it is in use.
/// @return The path without an ending. It isn't whole when there was no room for one.
template <class Taken> Path freeName(const Path& name, Taken taken)
{
    Path free = name;
    for (u32 number = 1; free.whole() && taken(free); ++number) {
        free = Path(name.text(), " ");
        free.number(number);
    }
    return free;
}
} // namespace opxy::platform::project_file
