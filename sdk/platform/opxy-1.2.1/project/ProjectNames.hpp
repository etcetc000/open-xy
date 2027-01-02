/// @file
/// @brief Which file a project is on the card, what a start does so that none is lost, and what the
/// screen says about them.
#pragma once
#include "ProjectPaths.hpp"

namespace opxy::platform::project_file {
/// Show a text once the GUI can, in stock's popup. A later one takes the place of one not shown
/// yet.
/// @param text At most 21 characters, which is what the popup has room for.
void notify(const char* text);
/// A save failed. The project is as it was on the card.
constexpr char kNotSaved[] = "not saved";
/// A part of the loaded project isn't for this firmware: its next save is without it.
constexpr char kLeftOut[] = "saving drops mod data";
/// The file breaks the format's rules or stock can't read the project in it.
constexpr char kCantOpen[] = "can't open project";
/// The file is for a newer Open-XY.
constexpr char kTooNew[] = "needs newer Open-XY";

/// Which file to read for a path that stock loads. A start asks for stock's own workspace: ours
/// comes first, after finishing a save that was cut off, and stock's only counts when there is
/// none. The open project has a name after that, or nothing could save it.
/// @param path The path.
/// @return The file's.
Path toLoad(const char* path);
/// Keep what is in a workspace that a start saves over right after loading it: a copy goes to the
/// user's projects, where it can be opened later. The workspace stays until that save has replaced
/// it. Any other file has no copy made.
/// @param path A project that couldn't be opened, or not all of it.
void keepAside(const char* path);
/// Whether the workspace is a file that keepAside() couldn't copy. Nothing may be saved over it.
extern bool workspaceBlocked;
/// The path that "rename" gives the open project after the save that runs, or nothing.
extern Path renamedTo;
} // namespace opxy::platform::project_file
