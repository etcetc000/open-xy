/// @file
// Sample Studio's capability (docs/extensions/sample-studio.md): one extension per build supplies an editor
// for stock's sample library (main board) and a player beside the master bus (audio board). The
// SDK owns every firmware site and offers the services below; the extension holds no firmware
// address. Experimental and source-level, as the other extension interfaces.
#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/hardware/Key.hpp>
#include <opxy/hardware/StockEngine.hpp>
#include <opxy/sample_engine/sample_engine.hpp>
#include <opxy/sampling/SampleView.hpp>
#include <opxy/ui/drawing.hpp>
namespace opxy {
namespace studio {

// ---------------------------------------------------------------- the extension supplies these
// Main board, the library's controller and screen. Each returns whether it took the input; what
// it doesn't take goes to stock's library, unchanged.
/// Main-board library events. Return true to handle the input before stock.
struct Editor {
    /// Handle a key-down in the library before stock.
    bool (*press)(u32 key, bool shift); // a key pressed in the library (codes below)
    /// Return a block obtained from the main-board allocator.
    bool (*release)(u32 key);
    // The library's encoder position: 0..3 are the four encoders. Any other position the library
    // reports comes too, for the editor to take (keeping stock's list still under it) or leave.
    /// Consume a library turn or defer to stock by returning false.
    bool (*turn)(u32 encoder, i32 detents);
    // Every frame of the browser screen, which stock's other browsers share: true when it drew it
    // (stock_frame() first, if wanted). While the library isn't on top (library_on_top()), stock
    // draws the frame whatever this returns and the surface draws nothing; the editor hears the
    // frame so it knows the library has left.
    /// Render the library interface for one GUI tick.
    bool (*frame)(i32 elapsed);
};

// Audio board. No allocation, blocking or file work in any of these: post it (post()).
/// Audio-board sample callbacks. Post messages for work requiring I/O.
struct Player {
    /// A message the editor sent (send()), channel 0..14.
    void (*receive)(u32 channel, i32 value);
    /// Each block, before the send effects run.
    void (*mixer_begin)();
    /// Each voice's finished block, before its track sum.
    void (*voice)(i32* stereo, u32 track);
    /// The gain stock gives a track this block.
    void (*track_gain)(u32 track, i32 gain);
    /// A track's dry level this block.
    void (*track_level)(u32 track, i32 level);
    /// The master bus after its EQ, before the compressor.
    void (*master)(i32* left, i32* right);
};

// ---------------------------------------------------------------- both boards
/// @return The wrapping millisecond clock.
u32 now_ms();
/// @return The wrapping microsecond clock.
u32 now_us();
/// @brief Sample the processor cycle counter on the calling board.
/// @return Processor clock count, subject to wraparound.
u32 cycles();
/// @brief Order writes before publishing a change to the other board.
void barrier(); // orders the stores before it ahead of those after, across the boards' tasks
// The device log, as stock's own lines ("sample_studio/editor.cpp[line]: ..."), up to twelve 32-bit
// words.
/// @brief Send a formatted diagnostic to the device log outside realtime callbacks.
/// @param line Source line for the diagnostic.
/// @param format Format string for the device logger.
/// @param a Diagnostic word consumed in format order.
/// @param b Diagnostic word consumed in format order.
/// @param c Diagnostic word consumed in format order.
/// @param d Diagnostic word consumed in format order.
/// @param e Diagnostic word consumed in format order.
/// @param f Diagnostic word consumed in format order.
/// @param g Diagnostic word consumed in format order.
/// @param h Diagnostic word consumed in format order.
/// @param i Diagnostic word consumed in format order.
/// @param j Diagnostic word consumed in format order.
/// @param k Diagnostic word consumed in format order.
/// @param l Diagnostic word consumed in format order.
void log(u32 line, const char* format, i32 a = 0, i32 b = 0, i32 c = 0, i32 d = 0, i32 e = 0,
         i32 f = 0, i32 g = 0, i32 h = 0, i32 i = 0, i32 j = 0, i32 k = 0, i32 l = 0);
/// @brief Send a formatted diagnostic to the device log outside realtime callbacks.
/// @param line Source line for the diagnostic.
/// @param format Format string for the device logger.
/// @param a Diagnostic word consumed in format order.
/// @param b Diagnostic word consumed in format order.
/// @param c Diagnostic word consumed in format order.
/// @param d Diagnostic word consumed in format order.
/// @param e Diagnostic word consumed in format order.
/// @param f Diagnostic word consumed in format order.
void log_audio(u32 line, const char* format, i32 a = 0, i32 b = 0, i32 c = 0, i32 d = 0, i32 e = 0,
               i32 f = 0);
// Stock's background worker: job(arg) runs there, then done(arg) back on the posting side (or
// none).
/// @brief Schedule work on the stock worker and return completion to the posting side.
/// @param job Worker callback.
/// @param done Completion handler on the posting side.
/// @param arg Word passed to both worker callbacks.
void post(void (*job)(u32), void (*done)(u32), u32 arg = 0);
// Files on the card, through newlib (worker side only).
/// Opaque library handle. Close after the final operation.
typedef void File;
/// @brief Open a card file on the worker. Pair a successful open with file_close.
/// @param path File location on the card.
/// @param mode Newlib access mode.
/// @return Handle to close, or null if opening failed.
File* file_open(const char* path, const char* mode);
/// @brief Read whole elements on the worker, allowing a short read at EOF.
/// @param to Storage for the requested elements.
/// @param size Bytes per element.
/// @param count Requested whole elements.
/// @param file Worker-side file handle.
/// @return Whole elements transferred, possibly fewer than requested.
u32 file_read(void* to, u32 size, u32 count, File* file);
/// @brief Write whole elements on the worker. Check for a short write.
/// @param from Buffer containing the elements.
/// @param size Bytes per element.
/// @param count Requested whole elements.
/// @param file Worker-side file handle.
/// @return Whole elements transferred, possibly fewer than requested.
u32 file_write(const void* from, u32 size, u32 count, File* file);
/// @brief Release a card handle on the worker after the last operation.
/// @param file Worker-side file handle.
void file_close(File* file);
/// @brief Move a card entry on the worker.
/// @param from Source for this transfer.
/// @param to Destination for this transfer.
/// @return True on a successful rename.
bool rename_file(const char* from, const char* to);
/// @brief Delete a card file on the worker.
/// @param path Card path available for the duration of this call.
/// @return True when the file was deleted.
bool remove_file(const char* path); // true when the file was deleted
/// @brief Create a directory on the card from the worker.
/// @param path Card path available for the duration of this call.
void make_folder(const char* path);
/// @brief Check for a card path on the worker.
/// @param path File location on the card.
/// @return True when the worker can locate the path.
bool file_exists(const char* path);

// ---------------------------------------------------------------- main board
// Memory from stock's heap.
/// @brief Reserve stock heap space on the main board outside audio.
/// @param bytes Requested storage in bytes.
/// @return Allocated block or null when the heap cannot satisfy the request.
void* allocate(u32 bytes);
/// @brief Return a block obtained from the main-board allocator.
/// @param block Storage previously allocated from this pool.
void release(void* block);
/// @brief Show a short library message on the main board.
/// @param text Terminated text to read.
void popup(const char* text);
// The library.
/// @return Whether the sample library owns the visible screen.
bool library_on_top();        // the library is the screen, with nothing over it
/// @brief Detect a rename or deletion prompt before changing the library.
/// @return True while renaming or confirming deletion.
bool library_busy();          // renaming or a delete prompt is up
/// @return The selected instrument index, eight or above when unavailable.
u32 selected_track();         // 0..7, or 8 and up for none
/// @param track Track receiving this operation.
/// @return Which sampler page owns this track.
u32 sample_engine(u32 track); // the sample page's engine: sampler, drum, multi or other
/// @param track Track receiving this operation.
/// @return Whether the track uses pad-specific pitch.
bool drum_track(
    u32 track); // a drum sampler, Drumline or a synthesis drum kit: pads at their own pitch
/// @param track Track receiving this operation.
/// @return The drum or multisampler key currently selected on this track.
u32 selected_key(u32 track); // a drum or multisampler track's selected key (a note)
/// @return The current Shift state in the library.
bool shift_held();
/// @return Project tempo in tenths of BPM.
u32 project_bpm_x10();
/// @param track Track receiving this operation.
/// @return The machine occupying the requested track, including sends.
u32 track_engine(u32 track);           // a track's machine (FX I is track 14, FX II 15)
/// @brief Copy the full path of the highlighted library file.
/// @param out Caller-owned destination.
/// @param size Available storage in bytes.
/// @return True when the highlighted path was available.
bool highlighted(char* out, u32 size); // the library's highlighted file, as a full path
/// @return Whether a file has been highlighted since the library opened.
bool highlight_seen();                 // the library has highlighted a file since it opened
/// @brief Stop the library's own file preview.
void stop_audition();                  // stop the library's own audition of a file
/// @brief Refresh the current directory after a file operation.
void relist_library();                 // the library lists its folder again (after files change)
/// @brief Ask the stock preset browser to discover newly written files.
void rescan_presets();                 // stock's preset browser learns of new presets
// The track's notes.
/// @param track Track receiving this operation.
/// @return The track's wrapping note-start counter.
u32 note_serial(u32 track); // counts note starts on the track
/// @param track Track receiving this operation.
/// @param note MIDI key number.
/// @return Whether the track still holds this note.
bool note_held(u32 track, u32 note);
// A key's sample: stock's region entry, entry_bytes long, read and written in place.
const u32 entry_bytes = 128, ///< Byte budget of a stock region entry or its path field.
    path_bytes = 96; ///< Byte budget of a stock region entry or its path field.
/// @param track Track receiving this operation.
/// @param key Key reported by the host.
/// @return The editable region for a key. Null means no assignment.
unsigned char* key_entry(u32 track, u32 key); // or null: no region there
/// @param entry Stock region entry borrowed for the current operation.
/// @return The card path from a borrowed region.
const char* entry_path(const unsigned char* entry);
/// @param entry Stock region entry borrowed for the current operation.
/// @return The number of source frames referenced by the region.
i32 entry_frames(const unsigned char* entry);
/// @brief Decode playback bounds for the selected key.
/// @param entry Stock region entry borrowed for the current operation.
/// @return Playback bounds and tuning for this key.
SampleRegion entry_region(const unsigned char* entry);
/// @param entry Stock region entry borrowed for the current operation.
/// @return Gain from -30 to +20 dB.
i32 entry_level(const unsigned char* entry); // dB, -30..+20
/// @param entry Stock region entry borrowed for the current operation.
/// @return Whether the selected key plays backwards.
bool entry_reversed(const unsigned char* entry);
/// @param entry Stock region entry borrowed for the current operation.
/// @return Root pitch in semitones, with 60 neutral.
u32 entry_root(const unsigned char* entry); // semitones; 60 is neutral
/// @param entry Stock region entry borrowed for the current operation.
/// @return Fine tuning from the region.
i32 entry_fine(const unsigned char* entry);
/// @brief Change the key's root and fine tuning in place.
/// @param entry Stock region entry borrowed for the current operation.
/// @param root Root key in semitones, 60 neutral.
/// @param fine Fine pitch adjustment.
void set_entry_tuning(unsigned char* entry, u32 root, i32 fine);
/// @brief Reset markers to the full source interval.
/// @param entry Stock region entry borrowed for the current operation.
/// @param frames Number of frames per channel.
void set_entry_whole(unsigned char* entry, u32 frames); // the markers at 0 and frames
/// @brief Assign a file through the stock library workflow.
/// @param track Track receiving this operation.
/// @param engine Stock or registered machine identity.
/// @param key Key reported by the host.
/// @param path Card path available for the duration of this call.
/// @param frames Number of frames per channel.
/// @param root Root key in semitones, 60 neutral.
/// @return True when the assignment succeeded.
bool put_file(u32 track, u32 engine, u32 key, const char* path, u32 frames,
              u32 root);                    // as stock's library loads one
/// @brief Publish edited region entries to the track's voices.
/// @param track Track receiving this operation.
/// @param changed Whether the assignment changed.
void send_regions(u32 track, bool changed); // after entries change: stock's table to the voices
/// @brief Ask stock to collect assigned files again.
void samples_changed();                     // stock gathers the keys' files again
/// @return Whether stock completed file collection.
bool samples_gathered();                    // ...and has
// Stock's sample cache.
/// @brief Look up the cache key associated with a card path.
/// @param path Card path available for the duration of this call.
/// @return Identifier to pass to the sample cache.
u32 sample_key(const char* path);
/// Pinned sample-library entry. Release the borrow when finished.
struct Borrowed {
    /// Cache object valid for the duration of the borrow.
    const void* object;
    /// Cache status. Zero is absent, one loading and two ready.
    u32 state;
    /// Stock has marked the entry for eviction.
    bool unwanted;
}; // state: 0 not cached, 1 loading, 2 loaded
/// @brief Acquire a worker-side cache reference. Pair with release_sample.
/// @param key Key reported by the host.
/// @return Cache object and load status. Wait for ready before accessing PCM.
Borrowed borrow(u32 key); // worker side; release() it
/// @brief Return a worker-side cache reference.
/// @param key Key reported by the host.
void release_sample(u32 key);
/// @param object Live sample cache object.
/// @return Read-only PCM from a live sample object.
SampleView sample_view(const void* object);
// To the audio board: channel 0..14 (the player's receive()).
/// @brief Post one editor word to an audio-board channel.
/// @param channel Audio-board destination from 0 through 14.
/// @param value Source word before conversion.
void send(u32 channel, i32 value);
// The drawing surface over the library, from the extension's artwork
// (content/display/sample_studio.svg).
const u32 surface_paths = 32, ///< Upper bound for paths in the editor drawing budget.
    surface_points = 64, ///< Upper bound for points in the editor drawing budget.
    surface_nodes = 96, ///< Upper bound for nodes in the editor drawing budget.
    surface_texts = 32, ///< Upper bound for texts in the editor drawing budget.
    surface_palette = 8; ///< Upper bound for palette in the editor drawing budget.
/// Retained drawing storage sized for the sample editor.
typedef draw::Frame<surface_paths, surface_points, surface_nodes, surface_texts, surface_palette>
    Surface;
// Binds the artwork's IDs: `nodes` node IDs (the first `paths` are its mutable paths), `texts` text
// IDs and `palette` palette IDs, in that order. False until the artwork is loaded. Called with
// other IDs or counts, it binds again.
/// @brief Bind the artwork slots once loaded, rebinding when IDs or counts change.
/// @param ids Artwork identifiers in binding order.
/// @param paths Number of artwork slots to bind.
/// @param nodes Number of artwork slots to bind.
/// @param texts Number of artwork slots to bind.
/// @param palette Number of artwork slots to bind.
/// @return True when all requested artwork bindings are ready.
bool surface_ready(const char* const* ids, u32 paths, u32 nodes, u32 texts, u32 palette);
// Shows the bound slots of `frame`; the rest are ignored and may stay empty. A frame whose bound
// slots are out of range (draw::valid's rules) is not drawn at all, and nothing is drawn in a frame
// the library doesn't own (frame() above).
/// @brief Draw valid bound slots while the library owns the display.
/// @param frame Retained display frame for this GUI update.
void surface_present(const Surface& frame);
/// @brief Clear the editor area while its artwork loads.
void surface_blank(); // the stage's area cleared, while the artwork loads
/// @brief Render the stock library from the editor frame callback.
void stock_frame();   // stock's library frame, now (inside frame() only)

// ---------------------------------------------------------------- audio board
// The sample pool stock loads samples into.
/// @brief Reserve space in the audio board's sample pool.
/// @param bytes Requested storage in bytes.
/// @return Allocated block or null when the heap cannot satisfy the request.
void* pool_allocate(u32 bytes);
/// @brief Return storage previously allocated from the sample pool.
/// @param block Storage previously allocated from this pool.
void pool_free(void* block);
/// @return Current usage of the shared sample pool.
u32 pool_in_use();
/// Total bytes in the shared audio sample pool.
const u32 pool_capacity = 0x03f00000u, pool_headroom = 8u << 20;

/// @var pool_headroom
/// Bytes reserved to leave space for other sample users.
// A cached sample held while it plays (pin), by its key.
/// @brief Keep a cache entry resident for playback until unpin.
/// @param key Key reported by the host.
/// @return Borrowed cache object for this key.
const void* pin(u32 key);
/// @brief Release the matching playback pin.
/// @param key Key reported by the host.
void unpin(u32 key);
// The send effects' input buses this block: FX I (0), FX II (1), interleaved stereo Q31.
/// @param send Zero for FX I or one for FX II.
/// @return The block's interleaved stereo Q31 input for send zero or one.
i32* fx_bus(u32 send);

} // namespace studio
} // namespace opxy
