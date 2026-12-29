/// @file
/// @brief The files of a project from stock or from Open-XY up to 0.9, and their move to "backups"
/// once the project has been saved as an `.openxy` (docs/projects.md).
#pragma once
#include "ProjectPaths.hpp"

namespace opxy::platform::project_file {
/// The ending of a companion.
constexpr char kCompanionEnding[] = ".oxy";
/// The ending of the file with the players that a companion had no room for.
constexpr char kPlayersEnding[] = "@players.oxy";

/// Where the history of a project is.
/// @param project The project's path.
/// @return The folder's.
inline Path historyOf(const char* project)
{
    const char* const name = nameOf(project);
    Path folder(project);
    folder.drop(lengthOf(name));
    folder.put("backups/");
    folder.put(name);
    return folder;
}
/// Whether `song@players.oxy` is that project's. A project called "song@players" can have a
/// companion with the same name.
/// @param song The project's path without its ending.
/// @return False when there is such a project.
inline bool hasPlayersFile(const Path& song)
{
    return !isThere(song, "@players.xy");
}

/// How many things a project with stock's ending can have on the card.
constexpr u32 kPieces = 4;
/// Which of them is the file with the players.
constexpr u32 kPlayers = 1;
/// One of them. The project itself comes last: while it is in its place, so is the entry in the
/// list.
/// @param song The project's path without its ending.
/// @param index Which.
/// @return Its path.
inline Path pieceOf(const Path& song, u32 index)
{
    static constexpr const char* kEndings[kPieces] = {kStockEnding, kPlayersEnding,
                                                      kCompanionEnding, kStockEnding};
    const Path file(song.text(), kEndings[index]);
    return index ? file : historyOf(file.text());
}
/// Move a project with stock's ending to "backups", with its companion and its history, all under
/// one name that nothing there has. When a move fails, the rest stays where it is.
/// Not inline, so that its paths are off the file thread's stack while a project is saved.
/// @param path The project.
[[gnu::noinline]] inline void moveToBackups(const char* path)
{
    Path song(path);
    song.dropEnding(kStockEnding);
    const Path to = freeName(Path(kBackups, nameOf(song.text())), [](const Path& there) {
        for (u32 i = 0; i < kPieces; ++i) {
            if (isThere(pieceOf(there, i).text())) {
                return true;
            }
        }
        return isThere(there, kEnding);
    });
    const bool players = hasPlayersFile(song);
    makeFolder("/fat32/projects/backups");
    if (isThere(pieceOf(song, 0).text())) {
        makeFolder("/fat32/projects/backups/backups");
    }
    for (u32 i = 0; i < kPieces; ++i) {
        const Path from = pieceOf(song, i);
        const Path there = pieceOf(to, i);
        if ((i == kPlayers && !players) || !isThere(from.text())) {
            continue;
        }
        if (!from.whole() || !there.whole() || !renameFile(from.text(), there.text())) {
            return;
        }
    }
}
} // namespace opxy::platform::project_file
