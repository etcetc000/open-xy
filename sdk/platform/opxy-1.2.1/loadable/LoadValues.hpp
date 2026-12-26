/// @file
/// @brief Example values for reading one of the loader's headers alone, as the style check does. A
/// build defines its own first (loadable.cpp.in), so none of these are in a firmware.
#pragma once

#if !defined(OPXY_LOAD_SLOTS)
/// How many slots there are: the most mods one start plans.
#define OPXY_LOAD_SLOTS 2
/// The folder of the contract's files.
#define OPXY_LOAD_FOLDER "/loader"
/// This base's stock OS version.
#define OPXY_LOAD_OS "1.2.1"
/// The name of the interface a file's parts import.
#define OPXY_LOAD_IMPORT "import"
/// The interface's major version.
#define OPXY_LOAD_ABI_MAJOR 0
/// The interface's minor version.
#define OPXY_LOAD_ABI_MINOR 0
/// How many routines the interface exports.
#define OPXY_LOAD_EXPORT_COUNT 1
/// The bytes of the base's Machine, which tooling/loadable/budgets.py counts with.
#define OPXY_LOAD_MACHINE_BYTES sizeof(opxy::platform::loaded::Machine)
/// The kinds of mod to load, a contract::Kind initializer each.
#define OPXY_LOAD_KINDS {0, "synth", contract::Engines}
/// The heap the loaded mods may take on the audio processor, in bytes.
#define OPXY_LOAD_HEAP_BUDGET 0u
/// The same on the GUI processor, without a page's artwork.
#define OPXY_LOAD_GUI_BUDGET 0u
/// The heap they may take on each processor with full memory, in bytes.
#define OPXY_LOAD_FULL_BUDGET 0u
/// The most bytes the shown page's artwork may take beside the GUI budget.
#define OPXY_LOAD_ARTWORK_ROOM 0u
/// The engine numbers a mod may get, separated by commas.
#define OPXY_LOAD_ENGINE_POOL 1
/// The effect numbers a mod may get, separated by commas.
#define OPXY_LOAD_EFFECT_POOL 1
/// The player numbers a mod may get, separated by commas.
#define OPXY_LOAD_PLAYER_POOL 1
/// The page numbers a mod may get, separated by commas.
#define OPXY_LOAD_PAGE_POOL 1
/// The machines with the same numbers in every firmware, as contract::Fixed rows.
#define OPXY_LOAD_FIXED_NUMBERS {"fixed", contract::Engines, 1, 1}
/// How many player numbers there are.
#define OPXY_LOAD_PLAYER_COUNT 1
/// What is added to a player's number for its "id" in the engine chooser's list.
#define OPXY_LOAD_PLAYER_CATALOG_OFFSET 0
/// The file name of the generic page's artwork.
#define OPXY_LOAD_ASSET ""
/// That artwork's bytes, separated by commas.
#define OPXY_LOAD_GENERIC_PAGE 0
/// What a page says for each reason a mod isn't running, 64 strings by reason.
#define OPXY_LOAD_MESSAGES ""
/// The status files' name for each of those reasons, 64 strings.
#define OPXY_LOAD_WHY ""
/// The status files' name for each reason a page is the generic one, 64 strings.
#define OPXY_LOAD_DISPLAY_REASONS ""
/// Each service's export, {ordinal, "name"} (LoadPart.hpp ServiceExport).
#define OPXY_LOAD_SERVICE_EXPORTS {0, ""}
/// How long nothing may use a machine before it leaves memory, in sdk_voice_ticks.
#define OPXY_LOAD_REST 0
/// Development: whether the GUI processor places every enabled mod's audio part too.
#define OPXY_LOAD_PRELOAD false
/// Development: the ID of a machine the GUI processor reports with a wrong CRC, or empty.
#define OPXY_LOAD_DISAGREE ""
/// Development: the type of the board message whose first one isn't sent, or 0.
#define OPXY_LOAD_DROP 0
/// Development: whether memory a slot gives back is filled with an illegal instruction.
#define OPXY_LOAD_FILL false
// NOLINTBEGIN(bugprone-macro-parentheses) f is the name of a template.
/// A pointer to each slot's instance of a function template.
/// @param f The template, whose argument is the slot.
#define OPXY_LOAD_EACH(f) {&f<0>, &f<1>}
/// A player table entry for each player number.
/// @param f The template, whose argument is the entry's index.
#define OPXY_LOAD_EACH_PLAYER(f)                                                                   \
    {                                                                                              \
        {                                                                                          \
            &f<0>                                                                                  \
        }                                                                                          \
    }
// NOLINTEND(bugprone-macro-parentheses)

#include "LoadSites.hpp"
namespace {
/// The changes to stock's code an extension's file may switch on (LoadSites.hpp).
const opxy::platform::contract::Site sites[1] = {};
/// The groups of those that are on from when the file is placed, a bit each; the others wait until
/// the extension runs.
const opxy::u32 kSitesPlaced = 0;
} // namespace
#endif
