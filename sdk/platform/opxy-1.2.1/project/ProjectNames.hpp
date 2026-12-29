/// @file
/// @brief What the screen says about a project.
#pragma once
#include "ProjectPaths.hpp"

namespace opxy::platform::project_file {
/// Show a text once the GUI can, in stock's popup. A later one takes the place of one not shown
/// yet.
/// @param text At most 21 characters, which is what the popup has room for.
void notify(const char* text);
/// A part of the loaded project isn't for this firmware: its next save is without it.
constexpr char kLeftOut[] = "saving drops mod data";
/// The file breaks the format's rules or stock can't read the project in it.
constexpr char kCantOpen[] = "can't open project";
/// The file is for a newer Open-XY.
constexpr char kTooNew[] = "needs newer Open-XY";
} // namespace opxy::platform::project_file
