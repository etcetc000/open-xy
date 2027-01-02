/// @file

// An extension's record: all the runtime needs from one extension, defined by its own
// generated object (tooling/extensions.py generate_extension) as sdk_extension_<id>_record.
// A build lists its extensions' records in extension_collection; an extension's .xymod file
// has it as its part's entry (docs/loadable.md), so its layout is the same in every build.
#pragma once
#include <opxy/extension.hpp>
#include <opxy/live_input.hpp>
#include <opxy/master_processor.hpp>

namespace opxy {
namespace studio {
struct Editor; // opxy/extension/SampleStudio.hpp
struct Player;
} // namespace studio
namespace platform {
struct DrumlinePage; // drum/DrumlinePage.hpp

/// The kind code in a record, and in an extension's file, after the machines' (MachineRecord.hpp
/// machine_kind).
const u32 extension_kind = 5;
/// The most extensions a build has; the startup loader brings rows for its own (sdkExtensionsGrow).
const u32 extension_rows = 16;
/// The memory the GUI processor's loader takes for an extension that turns Four LFOs on (extension/MultiLfoLocks.hpp Room).
const u32 lfo_room_bytes = 452 * 1024;

/// What a live input processor runs for each block of the external input.
struct LiveInput {
    const live_input::Controls* controls; ///< Its rows on the external audio page, or null.
    void (*reset)();                      ///< The source changed or its input stopped.
    void (*prepare)(
        const live_input::Parameters&); ///< The rows' choices, or null without controls.
    void (*process)(i32*);              ///< One block of interleaved stereo, in place.
};

namespace master_processor {
/// Binding between a saved word and the encoder that edits it.
struct Parameter {
    const char* id;    ///< Stable identifier used to match saved settings.
    const char* label; ///< Text shown on the active page.
    i32 initial;       ///< Normalized value loaded before editing.
    u32 position,      ///< Physical encoder position assigned to the parameter.
        steps;         ///< Number of selectable positions, or 0 for a continuous one.
};
/// The processor's page, on the GUI.
struct Display {
    /// Paint one frame: the elapsed time, the values in slot order and the slot each knob shows.
    void (*frame)(i32, const i32*, const u8*);
    void (*reset)();             ///< Clear animation history on activation.
    void (*parameterReset)(u32); ///< Indicate the slot returned to its default.
};
/// A master processor, chosen in place of stock's master EQ.
struct Registration {
    const char* id;                     ///< What projects save it under (state_id).
    const master::Processor* processor; ///< Its audio.
    const Parameter* parameters;        ///< In slot order.
    u32 parameterCount;                 ///< At most parameter_slots.
    const Display* display;             ///< Its page.
};
} // namespace master_processor

/// One extension's subscriptions and permissions. Claims and actions are bits in
/// profiles/extensions.json registry order; a null pointer is a part the extension lacks.
struct ExtensionRecord {
    u32 kind = 0;             ///< extension_kind.
    const char* id = nullptr; ///< Its ID, distinct among a start's extensions.
    u32 claims = 0;           ///< Keys and chords it alone holds.
    u32 actions = 0;          ///< Operations it may ask for.
    u32 editClaims = 0;       ///< Claims that let it edit notes, 0 for any it holds.
    const extensions::Hooks* hooks = nullptr;        ///< Event callbacks, never null.
    const extensions::MotionHooks* motion = nullptr; ///< Motion subscription, or null.
    u32 sites = 0; ///< Groups of the base's changes to stock's code its file switches on
                   ///< (tooling/extensions.py SITES).
    const LiveInput* live = nullptr;                        ///< Live input processor, or null.
    const master_processor::Registration* master = nullptr; ///< Master processor, or null.
    const char* artwork = nullptr; ///< File name of its page's artwork in content/display, or null.
    const DrumlinePage* page = nullptr;     ///< Stock Drumline's second page, or null.
    const studio::Editor* editor = nullptr; ///< Sample Studio's editor in stock's library, or null.
    const studio::Player* player = nullptr; ///< Its player on the audio processor, with an editor.
    u32 lfos = 0; ///< Not 0: it turns Four LFOs on, which every loader base has.
};

/// An extension's place in callback order: held once it has a record, called while it is active.
struct ExtensionRow {
    const ExtensionRecord* record;                  ///< Its record, or null.
    bool active;                                    ///< Its callbacks run.
    const master_processor::Registration* master; ///< Its master processor, or null: none, or none that can run.
    u32 next; ///< The next held row's place, or 0: only extensions cost an event anything, not every row.
};

/// What a project file says of an extension that keeps data with the project.
struct ExtensionMod {
    const char* id;      ///< Its ID.
    const char* name;    ///< Its name.
    const char* version; ///< Its version, or null.
};

/// What a start has one of, from the active extension that supplies it: null while none does.
struct ExtensionParts {
    const LiveInput* live;        ///< ExtensionRecord::live.
    const DrumlinePage* page;     ///< ExtensionRecord::page.
    const studio::Editor* editor; ///< ExtensionRecord::editor.
    const studio::Player* player; ///< ExtensionRecord::player.
};
} // namespace platform
} // namespace opxy

// The extension table (ExtensionRuntime.cpp): a row for each extension of the start, the
// built-in ones first and active from the start. The startup loader gives its extensions the
// rows after them. A held row has its claims but gets no events until it is active.
extern "C" {
/// The active extensions' parts, on each processor. Hooks read them directly, so an unused one
/// costs a test.
/// @return The parts' address. Each is null until an extension that has it is active.
extern opxy::platform::ExtensionParts sdk_extension_parts __asm__("sdk_extension_parts");
/// @brief Take the built-in extensions, unless that is done, and count their rows. Startup calls it
/// on both processors.
/// @return The first row the loader may give.
opxy::u32 sdkExtensionsBuiltIn() __asm__("sdk_extensions_built_in");
/// @brief Move the table into more memory, before the loader holds a row.
/// @param more Zeroed memory that stays.
/// @param count The rows it has room for, more than there are.
void sdkExtensionsGrow(opxy::platform::ExtensionRow* more, opxy::u32 count) __asm__("sdk_extensions_grow");
/// @brief Go over the held rows in order, by their places: a place is the row's index and one, which is
/// also its master processor's type.
/// @param place The place before, or 0 for the first.
/// @return The next one, or 0 after the last.
opxy::u32 sdkExtensionsNext(opxy::u32 place) __asm__("sdk_extensions_next");
/// @brief Check a loaded extension's record and hold its row.
/// @param row Its row.
/// @param record Its record, which outlives the row.
/// @param other Set to the ID of the extension it conflicts with, else null.
/// @return Whether the row is held.
bool sdkExtensionsHold(opxy::u32 row, const opxy::platform::ExtensionRecord* record,
                       const char** other) __asm__("sdk_extensions_hold");
/// @brief Start a held row's events.
/// @param row The row.
void sdkExtensionsActivate(opxy::u32 row) __asm__("sdk_extensions_activate");
/// @brief Give a held row back, with its claims.
/// @param row The row.
/// @return False, with nothing changed, for a row whose callbacks run.
bool sdkExtensionsRelease(opxy::u32 row) __asm__("sdk_extensions_release");
/// @brief Find an active extension's master processor.
/// @param row Its row, the same on both processors.
/// @return The processor, or null for a row without one or not active.
const opxy::platform::master_processor::Registration*
sdkExtensionsMaster(opxy::u32 row) __asm__("sdk_extensions_master");
/// @brief Name the extension that a master processor belongs to.
/// @param row A row with one (sdkExtensionsMaster).
/// @return The extension's ID.
const char* sdkExtensionsMasterMod(opxy::u32 row) __asm__("sdk_extensions_master_mod");
/// @brief List what the build's own extensions call themselves (tooling/extensions.py).
/// @return Them, up to one without an ID, or null in a build without any.
const opxy::platform::ExtensionMod* sdkExtensionsMods() __asm__("sdk_extensions_mods");
/// @brief Name the extension whose callback runs, which a crash in stock's code is then put down
/// to.
/// @return Its record, or null between callbacks.
const opxy::platform::ExtensionRecord* sdkExtensionsRunning() __asm__("sdk_extensions_running");
}
