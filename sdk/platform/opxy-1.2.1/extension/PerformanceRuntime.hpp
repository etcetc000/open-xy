/// @file
/// Internal platform entry points for the generated resident collection.
#pragma once
#include <opxy/extension/Performance.hpp>

namespace opxy::platform::performance {
using namespace ::opxy::performance;
/// Project keys and owners are generated together in a fixed order.
/// @param index Zero-based provider index.
/// @param key Receives the section identifier.
/// @return Registered provider or null at the end.
ProjectProvider projectRecord(u32 index, const char*& key);
/// Clear held state when a new project is initialized.
void clearRecords();
/// Retire the active performance before restoring a project.
void clearLive();
/// Render the one focused panel at the end of the GUI frame.
void draw();
/// Get the one post-player transform, if linked.
/// @return Selected router or null.
Route route();
/// Get the passive recorder, if linked.
/// @return Selected observer or null.
Observe observe();
/// Get the registered input provider, if linked.
/// @return Selected microphone provider or null.
MicrophoneProvider microphone();
/// Get the one GUI pattern editor, if linked.
/// @return Selected editor or null.
Editor editor();
/// Get a resident panel in collection order.
/// @param index Zero-based panel index.
/// @return Registered panel or null at the end.
Panel panel(u32 index);
/// Give a turn to the current panel without changing a hidden stock parameter.
/// @param track Current instrument.
/// @param index Stock control index.
/// @param values Borrowed encoder delta pair.
/// @param shift Current Shift state.
/// @return True if the foreground panel handled the turn.
bool turn(u32 track, u32 index, const i32* values, bool shift);
/// Process the input mailbox on the GUI role.
void pollMicrophone();
/// Determine whether the audio role needs to service a command or refresh.
/// @return True when a service tick is due.
bool microphoneWork();
} // namespace opxy::platform::performance
