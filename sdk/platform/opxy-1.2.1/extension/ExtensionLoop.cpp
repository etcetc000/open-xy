/// @file
// OS 1.2.1 bar loops for the loop_bars action. Every playhead move of a
// sequencer track goes through one stock function (8d5ac4d8: track, time,
// play events, follow steps, edit) from three call sites: advance by a tick
// (8d5ab84c), set position (8d5ab7d0: step jumps and play start) and resync
// from the song clock (8d5ac000). Stock also applies a step component's go-to
// target inside it (8d583e44, called at 8d5ac76e). These four replacements keep
// a looped track in its bar and forward everything else unchanged. A fifth
// (8d598038) shows the looped bar at play start, where stock shows bar 1, and
// a sixth (8d5474ee) draws the looped bar's box in the bar menu in grey.
// While bars loop, the scene clock follows the longest track, so it never
// reaches the scene's end and a song (one with scenes) stays in its scene.
//
// play_from: tracks take their place from the transport's scene clock (its
// word at +4, song ticks into the scene): at play start and at each pattern
// end (8d5abf80: time = clock * 1680 / factor[scale], mod the length). Play
// start resets the transport (8d5aaa38 at 8d597ffc), and a count-in resets it
// again when it ends (11a0aa80); both calls are replaced so a requested start
// sets the scene clock and places every track from it.
// The transport's total count (+8, the metronome's) and +0x1c (the SDK's
// machine clock) start from zero as on any start.
#include "../../common/extension/BarLoop.hpp"
#include "../../common/extension/ExtensionRuntime.hpp"
#include "Stock.hpp"

extern "C" {
void sdkExtensionsLoopAdvance(opxy::u32, opxy::u32, opxy::u32, opxy::u32,
                              opxy::u32) __asm__("sdk_extensions_loop_advance");
void sdkExtensionsLoopPosition(opxy::u32, opxy::u32, opxy::u32, opxy::u32,
                               opxy::u32) __asm__("sdk_extensions_loop_position");
opxy::u32 sdkExtensionsLoopStepTarget(opxy::u32, opxy::u32, opxy::u32, opxy::i32*,
                                      opxy::u32*) __asm__("sdk_extensions_loop_step_target");
void sdkExtensionsLoopShown(opxy::u32, opxy::u32) __asm__("sdk_extensions_loop_shown");
void sdkExtensionsPlayReset(opxy::u32, opxy::u32) __asm__("sdk_extensions_play_reset");
void sdkExtensionsCountInEnd(opxy::u32, opxy::u32) __asm__("sdk_extensions_count_in_end");
void sdkExtensionsBarColor(opxy::u32, opxy::u32,
                           const opxy::u8*) __asm__("sdk_extensions_bar_color");
void sdkExtensionsBarMenuBuilt(opxy::u32, opxy::u32, const char*, opxy::u32,
                               opxy::u32) __asm__("sdk_extensions_bar_menu_built");
}

namespace opxy {
namespace platform {
// Named, so the adapter's units can share one translation unit in host tests.
namespace loop_stock {
/// @brief Pointer to the current project.
OPXY_STOCK_AT(kProjectWord, 840a0524);
/// @brief Stock live project storage.
OPXY_STOCK_AT(kLiveProject, 86bd027c);
/// @brief First stock track object.
OPXY_STOCK_AT(kTrackObjects, 860c6be4); // the sequencer's 16 tracks
/// @brief Distance between track objects.
const u32 kTrackStride = 0x290;
/// @brief Track time units per song tick for each scale.
OPXY_STOCK_AT(kTimeScale, 840aa47c); // track time per song tick, by scale
// Track object fields.
/// @brief Track index field offset.
const u32 kIndex = 0x194;
const u32 kTime = 0x198;      ///< Track time field offset.
const u32 kProcessed = 0x19c; ///< Processed time field offset.
const u32 kStep = 0x1a0;      ///< Current step field offset.
const u32 kStarted = 0x1a4;   ///< Start state field offset.

/// @brief Stock track time setter signature.
using SetTime = void(u32, u32, u32, u32, u32);
/// @brief Position a track through stock.
/// @param object Track object.
/// @param time Target position in track time.
/// @param events Event processing flag.
/// @param stepsOn Step processing flag.
/// @param edit Stock edit flag.
void setTime(u32 object, u32 time, u32 events, u32 stepsOn, u32 edit)
{
    stock<SetTime>(OPXY_STOCK(8d5ac4d8))(object, time, events, stepsOn, edit);
}
/// @brief Read the time scale used to convert song ticks to track time.
/// @param track Zero-based track number.
/// @return Stock scale index.
u32 trackScale(u32 track)
{
    return stock<u32(u32)>(OPXY_STOCK(8d586b50))(track);
}
/// @brief Read the current pattern length.
/// @param track Zero-based track number.
/// @return Number of steps.
u32 steps(u32 track)
{
    return stock<u32(u32)>(OPXY_STOCK(8d586800))(track);
}
/// @brief Locate a stock track.
/// @param track Zero-based track number.
/// @return Track object address.
u32 objectOf(u32 track)
{
    return kTrackObjects + static_cast<Address>(track) * kTrackStride;
}
/// @brief Access a stock track field.
/// @param object Track object.
/// @param offset Byte offset of the field.
/// @return Live field reference.
volatile u32& field(u32 object, u32 offset)
{
    return *at<volatile u32>(object + offset);
}
// The current scene's pattern index for a track (scene records at +0x98).
/// @brief Read the current scene.
/// @param project Stock project.
/// @return Current scene identifier.
u32 scene(u32 project)
{
    return byte(project + 6);
}
// The selected song's number. Bit 4 of the same byte is a flag stock tests
// (8d5842bc) and changes when a scene is picked by hand or the song screen
// opens, without another song being selected.
/// @brief Identify the current song.
/// @param project Stock project.
/// @return Selected song identifier.
u32 song(u32 project)
{
    return byte(project + 7) & 0x0f;
}
/// @brief Identify the playing pattern.
/// @param project Stock project.
/// @param track Zero-based track number.
/// @return Pattern index.
u32 patternIndex(u32 project, u32 track)
{
    return byte(project + 0x98 + scene(project) * 33 + track);
}

// play_from's start, until play start takes it.
/// @brief Stock sequencer object.
OPXY_STOCK_AT(kSequencer, 860c6adc); // the sequencer
/// @brief Stock playback transport.
OPXY_STOCK_AT(kTransport, 86bd0064);
// counting: play start began a count-in; the place is taken when it ends.
// armed: recording was armed for it (Record held); it waits for stock's start,
// by Play (with the count-in) or by the first note, unless recording is
// disarmed first.
/// @brief Playback position requested for the next start.
struct Start {
    /// @brief Target tick in the scene.
    u32 tick;
    bool pending;  ///< Start requested.
    bool counting; ///< Waiting for count-in to end.
    bool armed;    ///< Recording was armed at the request.
};
/// @brief Pending start state.
Start start;
// loop_at_bar_end's request: when `track` next crosses a bar line, `loop` is
// held and every track placed from `tick`, as play_from would start there. It
// keeps what it was asked against (the project, the song, and each track's
// pattern, length and scale): if any of them changed by then, it is dropped instead.
/// @brief Change scheduled at the end of a playing bar.
struct AtBarEnd {
    /// @brief Whether a change is queued.
    bool active;
    u32 track; ///< Track defining the boundary.
    u32 tick;  ///< Destination song tick.
    /// @brief Requested loop selection.
    extensions::BarLoop loop;
    u32 project; ///< Project identity.
    u32 song;    ///< Selected song.
    /// @brief Pattern indices when queued.
    u8 pattern[extensions::sequencer_tracks];
    /// @brief Pattern lengths when queued.
    u16 steps[extensions::sequencer_tracks];
    /// A different scale would move the requested tick relative to the bar.
    u8 scale[extensions::sequencer_tracks];
};
/// @brief Pending bar boundary change.
AtBarEnd at_bar_end;
void dropWaiting(); // below, with the scene clock
// The scene's length in song ticks: its longest track.
/// @brief Calculate the duration of the longest track.
/// @return Scene length in song ticks.
u32 sceneTicks()
{
    u32 longest = 0;
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) {
        const u32 scale = trackScale(t);
        const u32 factor = scale < 16 ? word(kTimeScale + static_cast<Address>(scale) * 4) : 0;
        if (!factor) {
            continue;
        }
        const u32 ticks = steps(t) * bar_loop::step_time / factor;
        if (ticks > longest) {
            longest = ticks;
        }
    }
    return longest;
}
// The Play key (8c0929b8) asks the transport to start, stopped or playing
// (playing, that restarts from the top), unless this byte is set.
// Record held (stock's Play then arms recording instead of starting).
/// @brief Read the transport record modifier.
/// @return Whether Record is held.
bool recordHeld()
{
    return byte(kSequencer + 0x3060) != 0;
}
void place(u32 transport, bool counting);
// Where a track starts for the pending start: the scene clock at its tick, in
// the track's time (as 8d5abf80 places it), mod its length.
/// @brief Scale a pending start for one track.
/// @param track Zero-based track number.
/// @return Position wrapped to the pattern length.
u32 startPlace(u32 track)
{
    const u32 scale = trackScale(track);
    const u32 factor = scale < 16 ? word(kTimeScale + static_cast<Address>(scale) * 4) : 0;
    const u32 length = steps(track) * bar_loop::step_time;
    // start.tick is below the scene's length, so tick * factor fits in 32 bits
    // (at most 64 steps at the slowest scale times the fastest factor, ~2.5e9).
    return factor && length ? (start.tick * factor) % length : 0;
}

// The held bars, and what they were taken against: a different project,
// a looped track playing another pattern, or another song selected, ends them
// all. The scene index alone is not checked: a song changes it at its scene
// ends, and a scene change that matters changes a looped track's pattern.
/// @brief Loop selections with their original playback context.
struct Held {
    /// @brief Held bar or no_bar for each track.
    u8 bar[extensions::sequencer_tracks];
    /// @brief Pattern indices at loop entry.
    u8 pattern[extensions::sequencer_tracks];
    u32 project; ///< Project identity.
    u32 song;    ///< Selected song.
    /// @brief Whether any track is looping.
    bool any;
};
/// @brief Current held bars.
Held held;
// A loop ended: the scene clock is put back in step with the tracks once more
// (the loop moved them).
/// @brief Restore clock tracking after a loop ends.
bool resync_clock;
// The longest track (its length is the scene's) and its time per song tick,
// kept by extension_sequencer: the track the scene clock follows.
/// @brief Track used to keep the scene clock aligned.
struct ClockTrack {
    u32 track;  ///< Source track.
    u32 factor; ///< Time units per song tick.
    u32 length; ///< Pattern duration.
};
/// @brief Last observed clock source.
ClockTrack clock_track = {extensions::sequencer_tracks, 0, 0};

/// @brief Release the held bars and request clock alignment.
void release()
{
    if (held.any) {
        resync_clock = true;
    }
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) {
        held.bar[t] = extensions::no_bar;
    }
    held.any = false;
}
/// @brief Check and resolve a held bar against the current pattern.
/// @param track Zero-based track number.
/// @param r Destination interval.
/// @return True while the loop is still valid.
bool looping(u32 track, bar_loop::Range& r)
{
    if (!held.any || track >= extensions::sequencer_tracks ||
        held.bar[track] == extensions::no_bar) {
        return false;
    }
    const u32 project = word(kProjectWord);
    if (!project || project != held.project || song(project) != held.song ||
        patternIndex(project, track) != held.pattern[track]) {
        release();
        return false;
    }
    // A bar removed from under one track lets go of that track only.
    if (!bar_loop::range(held.bar[track], steps(track), r)) {
        held.bar[track] = extensions::no_bar;
        return false;
    }
    return true;
}
// Stock's own pattern-wrap bookkeeping (8d5ac77c): the pass restarts, and
// parameter locks return to the track's saved values.
/// @brief Restart a track at its loop entry.
/// @param object Stock track object.
/// @param track Zero-based track number.
void restart(u32 object, u32 track)
{
    *at<volatile unsigned char>(object + kStarted) = 0;
    stock<void(u32, u32)>(OPXY_STOCK(8d5accf8))(kLiveProject, track);
    if (track == stock<u32()>(OPXY_STOCK(8d584468))()) {
        stock<void()>(OPXY_STOCK(8d58b248))();
    }
}
} // namespace loop_stock

/// @brief Read playback and loop positions for all tracks.
/// @param sequencer Output snapshot.
void extension_sequencer(extensions::Sequencer& sequencer)
{
    using namespace loop_stock;
    const u32 project = word(kProjectWord);
    ClockTrack longest = {extensions::sequencer_tracks, 0, 0};

    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) {
        extensions::SequencerTrack& k = sequencer.track[t];
        k = extensions::SequencerTrack();
        k.loop = extensions::no_bar;
        if (!project) {
            continue;
        }
        const u32 n = steps(t);
        const u32 bars = bar_loop::bars(n);
        if (!bars || bars > bar_loop::max_bars) {
            continue;
        }
        k.bars = static_cast<u8>(bars);
        const u32 bar = word(objectOf(t) + kTime) / bar_loop::bar_time;
        k.bar = static_cast<u8>(bar < bars ? bar : bars - 1);
        k.shown = static_cast<u8>(stock<u32(u32)>(OPXY_STOCK(8d585fb4))(t));
        const u32 scale = trackScale(t);
        const u32 factor = scale < 16 ? word(kTimeScale + static_cast<Address>(scale) * 4) : 0;
        k.bar_ticks = factor ? bar_loop::bar_time / factor : 0;
        k.offset = factor ? (word(objectOf(t) + kTime) % bar_loop::bar_time) / factor : 0;
        const u32 length = factor ? n * bar_loop::step_time / factor : 0;
        if (length > longest.length) {
            longest = {t, factor, length};
        }
        bar_loop::Range r{};
        if (looping(t, r)) {
            k.loop = held.bar[t];
        }
    }
    clock_track = longest;
}

// Does what the Play key does (8c0929b8), from the place: stopped, asks the
// transport to start with the count-in Play would give (seq + 0x305f, set
// with recording armed); playing, a restart, except where Play takes its other
// path (count-in on). With Record held (seq + 0x3060), stopped, it arms
// recording as Play does (8d592998(seq, 1)) and moves the tracks there at
// once; the start that follows takes the place.
/// @brief Request a stock playback start.
/// @param songTick Starting position in scene ticks.
/// @return Whether stock accepted the start.
bool extension_play_from(u32 songTick)
{
    using namespace loop_stock;
    at_bar_end.active = false;
    const bool playing = byte(kSequencer + 0x305d) || byte(kSequencer + 0x305e);
    const u8 countIn = byte(kSequencer + 0x305f);
    if (!word(kProjectWord) || songTick >= sceneTicks()) {
        return false;
    }
    if (recordHeld()) {
        if (playing) {
            return false;
        }
        stock<void(u32, u32)>(OPXY_STOCK(8d592998))(kSequencer, 1);
        start = {songTick, true, false, true};
        place(kTransport, true);
        return true;
    }
    if (playing && countIn) {
        return false;
    }
    start = {songTick, true, false, false};
    *at<volatile unsigned char>(kSequencer + 0x3061) = countIn;
    stock<void(u32, u32)>(OPXY_STOCK(8d5aa9ee))(kTransport, 1);
    return true;
}

// Stopped, the tracks wait where play will start: a loop armed moves each
// held track to its bar's first step, and ending it moves them back to the
// top, where stock's play starts.
/// @brief Apply all bar selections together.
/// @param loop New bar selection for each track.
/// @return Whether the selection was valid.
bool extension_loop(const extensions::BarLoop& loop)
{
    using namespace loop_stock;
    dropWaiting();
    const bool stopped = !byte(kSequencer + 0x305d) && !byte(kSequencer + 0x305e);
    bool was[extensions::sequencer_tracks];
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) {
        bar_loop::Range r{};
        was[t] = looping(t, r);
    }
    release();
    const u32 project = word(kProjectWord);
    if (!project) {
        return false;
    }
    held.project = project;
    held.song = song(project);
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) {
        bar_loop::Range r{};
        if (loop.bar[t] == extensions::no_bar || !bar_loop::range(loop.bar[t], steps(t), r)) {
            if (stopped && was[t] && steps(t)) {
                setTime(objectOf(t), 0, 0, 0, 0);
            }
            continue;
        }
        held.bar[t] = loop.bar[t];
        held.pattern[t] = static_cast<u8>(patternIndex(project, t));
        held.any = true;
        if (stopped) {
            setTime(objectOf(t), r.start, 0, 0, 0);
        }
    }
    return true;
}
} // namespace platform
} // namespace opxy

using namespace opxy;
using namespace opxy::platform;

// Advance by a tick (8d5ab84c). A move past the bar's end plays the bar out,
// restarts it as stock restarts a pattern, and plays on from its start. The
// jump between passes plays no events: stock would take a backward move for a
// pattern wrap and play the rest of the pattern.
namespace opxy {
namespace platform {
namespace loop_stock {
// While bars loop, and once more after they end, the scene clock is set from
// the longest track right after it advances: its place in song ticks, which
// tempo-synced timing follows. Looping, that place stays inside the looped bar;
// in the scene's last bar it is held half a step short of the scene's end,
// since the transport adds a tick's time before the track wraps back, so the
// clock never reaches the end (where stock moves a song on). After the loop,
// the next scene end comes when the tracks reach it.
//
// A loop_at_bar_end request waiting (no bars looping) leaves stock's clock
// alone, except in the scene's last half step: there it is held short of the
// end the same way, so at the scene's last bar line the request takes over
// before stock can move a song on to its next scene (whose patterns would drop
// it). Dropped once the clock was held, the clock goes back in step with the
// tracks; dropped before, stock's clock never stopped.
/// @brief Safety margin before the scene ends in track time.
const u32 kSceneEndMargin = bar_loop::step_time / 2; // in track time; song ticks below
/// @brief Whether a queued change temporarily held the scene clock.
bool waiting_held; // a waiting request held the clock short of the scene's end
/// @brief Align the scene clock with a playing track.
/// @param track Zero-based track number.
void follow(u32 track)
{
    if (track != clock_track.track || !clock_track.factor) {
        return;
    }
    const u32 margin = kSceneEndMargin / clock_track.factor;
    volatile u32& clock = *at<volatile u32>(kTransport + 4);
    if (!held.any && !resync_clock) {
        if (at_bar_end.active && clock_track.length > margin && clock < clock_track.length &&
            clock + margin >= clock_track.length) {
            clock = clock_track.length - margin - 1;
            waiting_held = true;
        }
        return;
    }
    u32 place = field(objectOf(track), kTime) / clock_track.factor;
    if (place >= clock_track.length) {
        place = 0;
    }
    if (held.any && place + margin >= clock_track.length) {
        place = clock_track.length > margin ? clock_track.length - margin - 1 : 0;
    }
    clock = place;
    if (!held.any) {
        resync_clock = false;
    }
}
// A waiting request is gone without taking over: if it held the clock, the
// clock is put back in step with the tracks.
/// @brief Cancel the queued change and restore clock tracking if needed.
void dropWaiting()
{
    if (at_bar_end.active && waiting_held) {
        resync_clock = true;
    }
    at_bar_end.active = false;
    waiting_held = false;
}
/// @brief Advance the track through stock.
/// @param object Track object.
/// @param time Target position in track time.
/// @param events Event processing flag.
/// @param stepsOn Step processing flag.
/// @param edit Stock edit flag.
void advance(u32 object, u32 time, u32 events, u32 stepsOn, u32 edit);
} // namespace loop_stock
} // namespace platform
} // namespace opxy

bool opxy::platform::extension_loop_at_bar_end(const extensions::BarLoop& loop, u32 songTick,
                                               u32 track)
{
    using namespace loop_stock;
    const bool playing = byte(kSequencer + 0x305d) || byte(kSequencer + 0x305e);
    if (!playing || !word(kProjectWord) || track >= extensions::sequencer_tracks || !steps(track) ||
        songTick >= sceneTicks()) {
        return false;
    }
    const u32 project = word(kProjectWord);
    dropWaiting();
    at_bar_end = {true, track, songTick, loop, project, song(project), {}, {}, {}};
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) {
        at_bar_end.pattern[t] = static_cast<u8>(patternIndex(project, t));
        at_bar_end.steps[t] = static_cast<u16>(steps(t));
        at_bar_end.scale[t] = static_cast<u8>(trackScale(t));
    }
    return true;
}
namespace {
// The request still applies: same project and song, and every track still
// plays the pattern, with the same length and scale, it played when it was asked for.
/// @brief Recheck a queued change before applying it.
/// @param request Pending loop and start.
/// @return True if its project, song and track patterns still match.
bool requestCurrent(const opxy::platform::loop_stock::AtBarEnd& request)
{
    using namespace opxy::platform::loop_stock;
    const u32 project = word(kProjectWord);
    if (!project || project != request.project || song(project) != request.song) {
        return false;
    }
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) {
        if (patternIndex(project, t) != request.pattern[t] || steps(t) != request.steps[t] ||
            trackScale(t) != request.scale[t]) {
            return false;
        }
    }
    return true;
}
} // namespace
/// @brief Advance playback with bar wrapping and queued changes.
/// @param object Track object.
/// @param time Target position in track time.
/// @param events Event processing flag.
/// @param stepsOn Step processing flag.
/// @param edit Stock edit flag.
void sdkExtensionsLoopAdvance(u32 object, u32 time, u32 events, u32 stepsOn, u32 edit)
{
    using namespace loop_stock;
    const u32 track = byte(object + kIndex);
    // A waiting request is checked at each step of its track: once a pattern,
    // a length, scale, song or project differs from when it was asked for,
    // it is dropped for good (changing back does not bring it back). The
    // waiting track about to cross a bar line (or wrap its looped bar): the
    // loop and the place take over from here, as a start there would.
    if (at_bar_end.active && track == at_bar_end.track) {
        if (!requestCurrent(at_bar_end)) {
            dropWaiting();
        }
        const u32 now = field(object, kTime);
        if (at_bar_end.active &&
            (time < now || time / bar_loop::bar_time != now / bar_loop::bar_time)) {
            const AtBarEnd request = at_bar_end;
            at_bar_end.active = false;
            waiting_held = false;
            extension_loop(request.loop);
            start.tick = request.tick;
            place(kTransport, false);
            follow(track);
            return;
        }
    }
    advance(object, time, events, stepsOn, edit);
    follow(track);
}
void opxy::platform::loop_stock::advance(u32 object, u32 time, u32 events, u32 stepsOn, u32 edit)
{
    const u32 track = byte(object + kIndex);
    bar_loop::Range r{};
    if (!looping(track, r)) {
        return setTime(object, time, events, stepsOn, edit);
    }
    if (!bar_loop::inside(r, field(object, kTime)) || time < r.start) {
        setTime(object, bar_loop::fold(r, time), 0, 0, 0); // Enter the bar without events.
        return;
    }
    if (time < r.end) {
        return setTime(object, time, events, stepsOn, edit);
    }
    const u32 last = r.end - 1;
    setTime(object, last, events, stepsOn, edit);
    // A step component on the bar's last step jumped elsewhere in the bar.
    if (field(object, kTime) != last) {
        return;
    }
    restart(object, track);
    const u32 step = field(object, kStep);
    setTime(object, r.start, 0, 0, 0);
    field(object, kStep) = step; // The new pass enters its first step from the last one.
    setTime(object, bar_loop::landing(r, time), events, stepsOn, edit);
}

// Set position (8d5ab7d0) and resync from the song clock (8d5ac000): fold the
// target into the bar. A backward target with events is first reached without
// them, so stock does not take it for a pattern wrap.
/// @brief Fold stock playback jumps into the held bar.
/// @param object Track object.
/// @param time Target position in track time.
/// @param events Event processing flag.
/// @param stepsOn Step processing flag.
/// @param edit Stock edit flag.
void sdkExtensionsLoopPosition(u32 object, u32 time, u32 events, u32 stepsOn, u32 edit)
{
    using namespace loop_stock;
    const u32 track = byte(object + kIndex);
    bar_loop::Range r{};
    // Recording armed for a place: play start's move to the top goes to the
    // place instead, so a first note is never recorded at the top.
    if (!looping(track, r) && time == 0 && start.pending && start.armed && !start.counting &&
        steps(track)) {
        return setTime(object, startPlace(track), events, stepsOn, edit);
    }
    if (!looping(track, r) || bar_loop::inside(r, time)) {
        return setTime(object, time, events, stepsOn, edit);
    }
    const u32 folded = bar_loop::fold(r, time);
    if (events && static_cast<i32>(folded) < static_cast<i32>(field(object, kProcessed))) {
        setTime(object, folded, 0, 0, edit);
    }
    setTime(object, folded, events, stepsOn, edit);
}

// Step components (8d5ac76e): a go-to target lands in the looped bar.
/// @brief Resolve a step component jump within the loop.
/// @param context Stock component context.
/// @param track Zero-based track number.
/// @param previous Previous step.
/// @param step Target step to adjust.
/// @param extra Auxiliary stock output.
/// @return Stock component result.
u32 sdkExtensionsLoopStepTarget(u32 context, u32 track, u32 previous, i32* step, u32* extra)
{
    using namespace loop_stock;
    const u32 result = stock<u32(u32, u32, u32, i32*, u32*)>(OPXY_STOCK(8d583e44))(
        context, track, previous, step, extra);
    bar_loop::Range r{};
    if ((result & 0xff) && step && looping(track, r)) {
        *step = bar_loop::foldStep(r, *step);
    }
    return result;
}

// Play start (8d597f7c) positions every track, then shows bar 1 of each while
// the step display follows the playhead (8d598038: 8d587458(track, 0)). Stock
// follows a track into each bar it enters; a looped track never enters
// another, so it shows its looped bar from the start.
/// @brief Display the held bar on playback start.
/// @param track Zero-based track number.
/// @param bar Default bar to show.
void sdkExtensionsLoopShown(u32 track, u32 bar)
{
    using namespace loop_stock;
    bar_loop::Range r{};
    if (looping(track, r)) {
        bar = held.bar[track];
    }
    stock<void(u32, u32)>(OPXY_STOCK(8d587458))(track, bar);
}

namespace opxy {
namespace platform {
namespace loop_stock {
// The scene clock at the start's place, every track placed from it as its
// next pattern end would (loops fold those places into their bars), each
// showing the bar it starts in, where stock would show bar 1. Before a
// count-in only the tracks move (a note played early is picked up there);
// the clock stays at stock's zero until the count-in ends.
/// @brief Place tracks at a requested start.
/// @param transport Stock transport object.
/// @param counting Whether to preserve the count-in clock.
void place(u32 transport, bool counting)
{
    if (transport != kTransport || start.tick >= sceneTicks()) {
        return;
    }
    volatile u32& clock = *at<volatile u32>(transport + 4);
    const u32 before = clock;
    clock = start.tick;
    const bool follow = stock<u32(u32)>(OPXY_STOCK(8d592234))(kSequencer) != 0;
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) {
        if (!steps(t)) {
            continue;
        }
        const u32 object = objectOf(t);
        stock<void(u32, u32)>(OPXY_STOCK(8d5abf80))(object, 0);
        if (!follow) {
            continue;
        }
        const u32 bars = bar_loop::bars(steps(t));
        const u32 bar = field(object, kTime) / bar_loop::bar_time;
        stock<void(u32, u32)>(OPXY_STOCK(8d587458))(t, bar < bars ? bar : bars - 1);
    }
    if (counting) {
        clock = before;
    }
}
} // namespace loop_stock
} // namespace platform
} // namespace opxy

// Play start's transport reset (8d597ffc). A start asked for by play_from takes
// its place here, or, with a count-in, when the count-in ends.
/// @brief Apply a pending start during transport reset.
/// @param transport Stock transport object.
/// @param countIn Stock count-in state.
void sdkExtensionsPlayReset(u32 transport, u32 countIn)
{
    using namespace loop_stock;
    at_bar_end.active = false; // A start or restart drops a waiting change.
    stock<void(u32, u32)>(OPXY_STOCK(8d5aaa38))(transport, countIn);
    if (!start.pending) {
        return;
    }
    // A start after a count-in that never ended (stopped during it), or after
    // recording armed for the place was disarmed, is stock's.
    if (start.counting || transport != kTransport || (start.armed && !byte(kSequencer + 0x305f))) {
        start.pending = false;
        return;
    }
    if (countIn) {
        start.counting = true;
        place(transport, true);
        return;
    }
    start.pending = false;
    place(transport, false);
}

// The count-in's end (11a0aa80, in the transport tick): stock resets the
// transport again, from the top; a start that counted in takes its place.
/// @brief Finish positioning tracks after a count-in.
/// @param transport Stock transport object.
/// @param countIn Stock count-in state.
void sdkExtensionsCountInEnd(u32 transport, u32 countIn)
{
    using namespace loop_stock;
    stock<void(u32, u32)>(OPXY_STOCK(8d5aaa38))(transport, countIn);
    if (!start.pending || !start.counting || transport != kTransport) {
        return;
    }
    start.pending = false;
    place(transport, false);
}

// The bar menu (8d547474) colours each of its 4 bar boxes through one stock
// call per bar (8d520608: screen, node id, RGBA), with the node ids at
// screen + 0x38: the shown bar's box in black, the others in the theme's
// colour. The looped bar of the track it shows (8d4d6f14) is drawn instead at
// half the theme colour's brightness, shown or not, so it reads as one grey.
// Each bar's number ("barN" > "val", a text node at screen + 0x50 + 4 * N,
// as stock's own texts set with 8d6011f0) gains a dot while that bar plays.
namespace opxy {
namespace platform {
namespace loop_stock {
// The number each bar's text node shows, so it is set only when it changes.
/// @brief Bar menu label cache.
struct Numbers {
    /// @brief Last label node per bar.
    u32 node[4];
    /// @brief Whether each label displays the playhead dot.
    bool dot[4];
};
/// @brief Cached bar labels.
Numbers numbers;
/// @brief Refresh a changed bar label.
/// @param screen Stock menu screen.
/// @param bar Zero-based bar index.
/// @param dot Whether the playhead is here.
void number(u32 screen, u32 bar, bool dot)
{
    const u32 node = word(screen + 0x50 + 4 * bar);
    if (!node || (numbers.node[bar] == node && numbers.dot[bar] == dot)) {
        return;
    }
    const char text[3] = {char('1' + bar), dot ? '.' : '\0', '\0'};
    stock<void(u32, const char*)>(OPXY_STOCK(8d6011f0))(node, text);
    numbers.node[bar] = node;
    numbers.dot[bar] = dot;
}
} // namespace loop_stock
} // namespace platform
} // namespace opxy
void opxy::platform::extension_bar_menu_built()
{
    opxy::platform::loop_stock::numbers = {};
}
// The bar menu sets its M1 label (8d56a758: labels, slot, text, shown,
// enabled) first as it builds (8d546fca): the call goes on to stock, and the
// numbers start over.
/// @brief Reset cached labels when stock builds the bar menu.
/// @param labels Stock label collection.
/// @param slot Label slot.
/// @param text Stock label text.
/// @param shown Visibility flag.
/// @param enabled Availability flag.
void sdkExtensionsBarMenuBuilt(u32 labels, u32 slot, const char* text, u32 shown, u32 enabled)
{
    opxy::platform::extension_bar_menu_built();
    stock<void(u32, u32, const char*, u32, u32)>(OPXY_STOCK(8d56a758))(labels, slot, text, shown,
                                                                       enabled);
}
/// @brief Show playback and loop state on a bar label.
/// @param screen Stock menu screen.
/// @param node Label node.
/// @param color Stock color.
void sdkExtensionsBarColor(u32 screen, u32 node, const u8* color)
{
    using namespace loop_stock;
    using SetColor = void(u32, u32, const u8*);
    const u32 track = stock<u32()>(OPXY_STOCK(8d4d6f14))();
    bar_loop::Range r{};
    u32 bar = 4;
    for (u32 i = 0; i < 4; ++i) {
        if (*at<volatile unsigned short>(screen + 0x38 + 2 * i) == node) {
            bar = i;
        }
    }
    if (bar < 4) {
        const bool playing = byte(kSequencer + 0x305d) || byte(kSequencer + 0x305e);
        const bool here = playing && track < extensions::sequencer_tracks && steps(track) &&
                          field(objectOf(track), kTime) / bar_loop::bar_time == bar;
        number(screen, bar, here);
    }
    if (bar == 4 || !looping(track, r) || held.bar[track] != bar) {
        return stock<SetColor>(OPXY_STOCK(8d520608))(screen, node, color);
    }
    const u32 theme = word(OPXY_STOCK(84eb3ad8));
    u8 grey[4];
    for (u32 i = 0; i < 3; ++i) {
        grey[i] = static_cast<u8>(((theme >> (8 * i)) & 0xff) / 2);
    }
    grey[3] = color[3];
    stock<SetColor>(OPXY_STOCK(8d520608))(screen, node, grey);
}

extern "C" const opxy::platform::LoopBackend* sdkLoopBackend() __asm__("sdk_loop_backend");
/// @brief Expose the linked bar transport service.
/// @return Backend callback table.
const opxy::platform::LoopBackend* sdkLoopBackend()
{
    static const opxy::platform::LoopBackend backend = {
        opxy::platform::extension_sequencer, opxy::platform::extension_loop,
        opxy::platform::extension_play_from, opxy::platform::extension_loop_at_bar_end};
    return &backend;
}
