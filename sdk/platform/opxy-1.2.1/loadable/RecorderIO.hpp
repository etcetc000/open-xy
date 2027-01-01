/// @file
/// @brief Stereo recorder worker, board messages and GUI transport.
#pragma once
#include "../../common/extension/ExtensionRecord.hpp"
#include "RecorderPlayer.hpp"
namespace recorder_io {

/// One-way publish of producer status. Only the loader worker advances the file.
/// @param state Terminal recorder phase.
static void finish(u32 state)
{
    active = 0;
    barrier();
    phase = state;
}
/// Preallocate once on the worker. Re-arm only following the last producer acknowledgement.
static void begin()
{
    if (!outputLive) {
        finish(Unavailable);
        return;
    }
    if (!engine) {
        engine = static_cast<Engine*>(heapKeep(sizeof(Engine)));
    }
    Engine* t = engine;
    if (!t || !disk.open()) {
        finish(WriteError);
        return;
    }
    t->head.store(0);
    t->tail.store(0);
    t->stop.store(0);
    t->closed = false;
    t->ioError = false;
    t->written = 0;
    t->state.store(output_take::Idle);
    if (!t->begin(disk)) {
        finish(WriteError);
        return;
    }
    barrier();
    active = 1;
    phase = Recording;
}
/// Worker job. No stack buffers proportional to the length of a take.
/// @param unused Reserved worker argument.
static void work(void* unused)
{
    (void)unused;
    if (phase == Opening) {
        begin();
    } else if (active) {
        Engine* t = engine;
        // Measure the last queued block on the worker, before releasing it.
        const u32 end = t->head.load();
        if (end != t->written) {
            const u8* b = t->data[(end - 1) & 2047];
            u32 lr = 0;
            for (u32 c = 0; c < 2; ++c) {
                u32 maximum = 0;
                for (u32 i = 2 + c * 3; i < 384; i += 6) {
                    const u32 a = b[i] < 128 ? b[i] : 255 - b[i];
                    if (a > maximum) {
                        maximum = a;
                    }
                }
                lr |= (maximum * 2) << (8 * c);
            }
            peak = lr;
        }
        t->pump(disk);
        if (t->closed) {
            const u32 result = t->state.load();
            if (result == output_take::Saved) {
                selected = disk.number;
                blocks = t->written;
                cursor.store(0);
            }
            finish(result == output_take::Saved     ? Complete
                   : result == output_take::Partial ? Overrun
                                                    : WriteError);
        }
    } else {
        playWork();
    }
    barrier();
    job_posted = false;
}
/// Regular loader jobs still have priority. Batch at least 32 blocks while recording.
/// @return Whether a worker job can make progress.
static bool pending()
{
    if (phase == Opening) {
        return true;
    }
    if (!active) {
        return playDue();
    }
    Engine* t = engine;
    return t->state.load() != output_take::Running || t->head.load() - t->tail.load() >= 32;
}
/// Decode only Album's messages on the established loader channel. No file or UI calls.
/// @param p Borrowed board payload.
/// @param n Payload bytes.
/// @param dsp True on the audio processor.
/// @return True for a recognized recorder message.
static bool receive(const u8* p, u32 n, bool dsp)
{
    if (dsp && n == 6 && p[0] == kRequest && p[1] && p[2] == EraseTake && p[3] == 0x71) {
        const u32 id = p[4] | (u32(p[5]) << 8);
        if (!id || id > 9999) {
            return false;
        }
        incoming.store(p[1] | (u32(EraseTake) << 8) | (id << 16));
        return true;
    }
    if (dsp && n == 5 && p[0] == kRequest && p[1] && p[3] == 0x71 &&
        ((p[2] <= Ahead && p[4] && p[4] <= 60) || (p[2] == SetLevel && p[4] <= 100))) {
        incoming.store(p[1] | (u32(p[2]) << 8) | (u32(p[4]) << 16));
        return true;
    }
    if (!dsp && n == 16 && p[0] == kReport && p[2] <= DeleteFailed && p[3] == 0x71) {
        samples.store(p[4] | (u32(p[5]) << 8) | (u32(p[6]) << 16) | (u32(p[7]) << 24));
        takeNo.store(p[8] | (u32(p[9]) << 8));
        meter.store(p[10] | (u32(p[11]) << 8));
        duration.store(p[12] | u32(p[13]) << 8 | u32(p[14]) << 16 | u32(p[15]) << 24);
        reply.store(p[1] | (u32(p[2]) << 8));
        return true;
    }
    return false;
}
/// Dispatch in the background tick, never on the real-time thread.
/// @param now Current voice ticks.
static void tick(u32 now)
{
    const u32 c = incoming.load();
    const u32 serial = c & 255;
    if (serial && serial == (accepted == 255 ? 1 : accepted + 1) && !job_posted && !task) {
        const u32 action = (c >> 8) & 255;
        if (action == SetLevel) {
            targetGain = ((c >> 16) * 256 + 50) / 100;
        }
        if (action == EndTake && active) {
            engine->requestStop();
            phase = Finishing;
        }
        if (!active && phase != Opening && action != EndTake && action != SetLevel) {
            if (action == EraseTake) {
                if (phase == Stopped && !source && !output.load() && selected == (c >> 16)) {
                    taskSteps = c >> 16;
                    task = EraseTake;
                }
            } else if (action == StartTake) {
                if (!output.load() && !source && phase != Buffering) {
                    phase = Opening;
                }
            } else if (action != Browse ||
                       (phase != Playing && phase != Paused && phase != Buffering)) {
                resumed = phase == Playing || phase == Buffering;
                task = action;
                taskSteps = c >> 16;
                halt.store(1);
            }
        }
        accepted = serial;
    }
    if (!accepted || task) {
        return;
    }
    const u32 state = phase;
    if (state == lastPhase && accepted == lastAccepted && now - lastReport < kTicksPerSecond / 4) {
        return;
    }
    lastPhase = state;
    lastAccepted = accepted;
    lastReport = now;
    const bool player = state >= Stopped;
    const u32 frames =
        player ? cursor.load() * 64 : (engine && state != Opening ? engine->head.load() * 64 : 0);
    const u32 id = player ? selected : disk.number;
    const u32 total = blocks * 64;
    const u8 data[] = {kReport,    u8(accepted),    u8(state),        0x71,
                       u8(frames), u8(frames >> 8), u8(frames >> 16), u8(frames >> 24),
                       u8(id),     u8(id >> 8),     u8(peak),         u8(peak >> 8),
                       u8(total),  u8(total >> 8),  u8(total >> 16),  u8(total >> 24)};
    boardSend(data, sizeof data);
}
/// Keep knob bursts bounded and give transport stop priority over queued seeks.
/// @param action Transport opcode.
/// @param steps Magnitude 1..60 or the confirmed take ID 1..9999 for EraseTake.
static void enqueue(u32 action, u32 steps = 1)
{
    if (action == RewindTake) {
        queued = 0;
    }
    if (queued && (action == Back || action == Ahead)) {
        u32& last = commands[(first + queued - 1) & 15];
        if ((last & 255) == action) {
            const u32 sum = (last >> 8) + steps;
            last = action | ((sum > 60 ? 60 : sum) << 8);
            return;
        }
    }
    if (queued < 16) {
        commands[(first + queued++) & 15] = action | (steps << 8);
    }
}
/// GUI only. A nonzero target pins a stopped take throughout the gesture.
static u32 target;
/// GUI tick count on the eligible STOP press.
static u32 stopAt;
/// Show the choice only after the hold. Default to Cancel on each new prompt.
static bool prompt;
/// True only for an explicit selection of Delete in the current prompt.
static bool destructive;
/// Drop the entire hold or confirmation without changing the selection.
static void cancelErase()
{
    target = 0;
    prompt = destructive = false;
}
/// @return Whether an accepted confirmation is awaiting the disk worker.
static bool erasing()
{
    return (waiting && (sending & 255) == EraseTake) ||
           (queued && (commands[first & 15] & 255) == EraseTake);
}
/// Request the opposite capture state on MIX plus Record.
static void toggle()
{
    chord = true;
    if (target || erasing()) {
        cancelErase();
        return;
    }
    if (shown == Finishing || shown == Opening || shown == Playing || shown == Buffering) {
        return;
    }
    if (waiting && (sending & 255) <= StartTake) {
        return;
    }
    queued = 0;
    enqueue(shown == Recording ? EndTake : StartTake);
}
/// Open the directory once per hold. Never re-open while a recording is active.
static void frame()
{
    const u32 now = sdk_voice_ticks();
    if (held && !chord && !inspected && now - pressedAt >= kTicksPerSecond * 3 / 10) {
        inspected = true;
        if (shown != Recording && shown != Opening && shown != Finishing) {
            enqueue(Browse);
        }
    }
    const u32 r = reply.load();
    if (sequence && (r & 255) == sequence) {
        waiting = false;
        if (shown != r >> 8) {
            shown = r >> 8;
            shownSince = now;
        }
    }
    if (target) {
        if (!held || chord || shown != Stopped || takeNo.load() != target || waiting || queued) {
            cancelErase();
        } else if (!prompt && now - stopAt >= 2 * kTicksPerSecond) {
            if (sdk_extension_parts.recorder &&
                sdk_extension_parts.recorder->key(kHeldStop) == Operation::DeleteMenu) {
                prompt = true;
            } else {
                cancelErase();
            }
        }
    }
    if (!waiting && (levelDirty || queued)) {
        if (levelDirty && (!queued || (commands[first & 15] & 255) != RewindTake)) {
            sending = SetLevel | (percent << 8);
            levelDirty = false;
        } else {
            sending = commands[first++ & 15];
            --queued;
        }
        sequence = sequence == 255 ? 1 : sequence + 1;
        waiting = true;
        sentAt = now - kTicksPerSecond;
    }
    if (waiting && now - sentAt >= kTicksPerSecond / 4) {
        const u8 command[] = {kRequest, u8(sequence),     u8(sending),
                              0x71,     u8(sending >> 8), u8(sending >> 16)};
        boardSend(command, (sending & 255) == EraseTake ? 6 : 5);
        sentAt = now;
    }
}
} // namespace recorder_io
/// Called after transmit publication, exactly once for each delivered queue block.
/// @param tx Published transmit planes for one 64-frame block.
// NOLINTNEXTLINE(misc-definitions-in-headers) Included by the single loader translation unit.
void sdkRecorderAudio(const volatile u32* tx)
{
    using namespace recorder_io;
    outputLive = 1;
    if (!active) {
        return;
    }
    barrier();
    engine->audio(tx, tx + 128);
}
/// Small GUI interface for the controller and compositor.
// NOLINTNEXTLINE(misc-definitions-in-headers) Included by the single loader translation unit.
void sdkRecorderToggle()
{
    recorder_io::toggle();
}
/// @param down True while MIX is deferred.
// NOLINTNEXTLINE(misc-definitions-in-headers) Included by the single loader translation unit.
void sdkRecorderHold(bool down)
{
    using namespace recorder_io;
    if (down && !held) {
        pressedAt = sdk_voice_ticks();
        chord = false;
        inspected = false;
    }
    if (!down) {
        cancelErase();
    }
    held = down;
}
/// @return Whether MIX passed the hold threshold without a chord.
// NOLINTNEXTLINE(misc-definitions-in-headers) Included by the single loader translation unit.
bool sdkRecorderExpanded()
{
    using namespace recorder_io;
    return sdk_extension_parts.recorder && held && !chord &&
           sdk_voice_ticks() - pressedAt >= kTicksPerSecond * 3 / 10;
}
/// @param seconds Receives elapsed whole seconds.
/// @param track Receives the take number.
/// @return Phase to draw.
static u32 sdkRecorderDisplay(u32& seconds, u32& track)
{
    using namespace recorder_io;
    seconds = samples.load() / 44100;
    track = takeNo.load();
    if (prompt && target == track && sdkRecorderExpanded()) {
        return destructive ? ConfirmDelete : ConfirmCancel;
    }
    if (erasing()) {
        return Deleting;
    }
    if (waiting && (sending & 255) <= StartTake) {
        return shown == Recording ? Finishing : Opening;
    }
    if (!sdkRecorderExpanded() && (shown == Stopped || shown == Empty || shown == Paused)) {
        return Ready;
    }
    if (shown == Playing || shown == Buffering) {
        return shown;
    }
    if (shown >= Complete && !sdkRecorderExpanded() &&
        sdk_voice_ticks() - shownSince > 3 * kTicksPerSecond) {
        return Ready;
    }
    return shown;
}

/// Last observed high bytes, absolute L and R, for the live page.
/// @return Left and right peaks packed in the low two bytes.
static u32 sdkRecorderLevels()
{
    return recorder_io::shown == recorder_io::Recording ? recorder_io::meter.load() : 0;
}

/// End a short STOP hold without dismissing an open prompt.
/// @param key Released transport key number.
// NOLINTNEXTLINE(misc-definitions-in-headers) Included by the single loader translation unit.
void sdkRecorderRelease(u32 key)
{
    if (key == 52 && recorder_io::target && !recorder_io::prompt) {
        recorder_io::enqueue(recorder_io::RewindTake);
        recorder_io::cancelErase();
    }
}
/// Player controls are local to the held MIX page.
/// @param key Physical key number from 51 through 54.
// NOLINTNEXTLINE(misc-definitions-in-headers) Included by the single loader translation unit.
void sdkRecorderTransport(u32 key)
{
    using namespace recorder_io;
    if (shown == Recording || shown == Finishing || shown == Opening) {
        return;
    }
    if (erasing()) {
        return;
    }
    if (prompt) {
        if (key == 53 || key == 54) {
            destructive = key == 54;
            return;
        }
        if (key == 51 && destructive && target && target == takeNo.load() && shown == Stopped &&
            !waiting && !queued && sdkRecorderExpanded()) {
            enqueue(EraseTake, target);
        }
        cancelErase();
        return;
    }
    cancelErase();
    const Operation op = sdk_extension_parts.recorder->key(key);
    if (op == Operation::PlayPause) {
        enqueue(PlayPause);
    }
    if (op == Operation::Stop) {
        if (key == 52 && shown == Stopped && takeNo.load() && !waiting && !queued && !levelDirty &&
            inspected && sdkRecorderExpanded()) {
            target = takeNo.load();
            stopAt = sdk_voice_ticks();
        } else {
            enqueue(RewindTake);
        }
    }
    if (op == Operation::Select) {
        enqueue(key == 53 ? Previous : NextTake);
    }
}
/// @param position Zero-based encoder index.
/// @param event Borrowed stock turn with signed delta.
/// @return Whether MIX consumed the turn.
// NOLINTNEXTLINE(misc-definitions-in-headers) Included by the single loader translation unit.
bool sdkRecorderTurn(u32 position, const opxy::i32* event)
{
    using namespace recorder_io;
    if (!sdkRecorderExpanded()) {
        return false;
    }
    if (prompt || erasing()) {
        if (prompt && position == 0 && event && event[1]) {
            destructive = event[1] > 0;
        }
        return true;
    }
    if (event && event[1]) {
        cancelErase();
    }
    if (event && event[1] && shown != Recording && shown != Opening && shown != Finishing) {
        const bool right = event[1] > 0;
        const u32 steps = right ? u32(event[1]) : 0u - u32(event[1]);
        const Operation op = sdk_extension_parts.recorder->turn(position);
        if (op == Operation::Level) {
            const u32 delta = steps > 100 ? 100 : steps;
            percent = right ? (percent + delta > 100 ? 100 : percent + delta)
                            : (delta > percent ? 0 : percent - delta);
            levelDirty = true;
        }
        if (op == Operation::Select) {
            enqueue(right ? NextTake : Previous);
        }
        if (op == Operation::Seek) {
            enqueue(right ? Ahead : Back, steps > 60 ? 60 : steps);
        }
    }
    return true;
}
/// @return Selected length in whole seconds.
static u32 sdkRecorderDuration()
{
    return recorder_io::duration.load() / 44100;
}
/// Playback volume shown by the held MIX view, 0..100.
/// @return GUI volume percentage.
static u32 sdkRecorderVolume()
{
    return recorder_io::percent;
}
/// Monitor only, after stock master dynamics and before the output split.
/// @param stereo Interleaved monitor output, 64 Q31 frame pairs.
// NOLINTNEXTLINE(misc-definitions-in-headers) Included by the single loader translation unit.
void sdkRecorderRender(opxy::i32* stereo)
{
    recorder_io::render(stereo);
}

/// Clip RGB565 rectangles to the completed stock frame. Never expose the column stride to a client.
/// @param context Borrowed framebuffer.
/// @param x Left column.
/// @param y Top row.
/// @param w Width in pixels.
/// @param h Height in pixels.
/// @param color RGB565 fill.
static void recorderFill(void* context, u32 x, u32 y, u32 w, u32 h, unsigned short color)
{
    if (x >= 480 || y >= 220 || w > 480 - x || h > 220 - y) {
        return;
    }
    auto* fb = static_cast<unsigned short*>(context);
    for (u32 j = x; j < x + w; ++j) {
        auto* p = fb + static_cast<__SIZE_TYPE__>(479 - j) * 256 + y;
        for (u32 i = 0; i < h; ++i) {
            p[i] = color;
        }
    }
}
/// GUI only. Draw the held panel or a temporary transport badge.
/// @param fb Completed stock framebuffer.
// NOLINTNEXTLINE(misc-definitions-in-headers) Included by the single loader translation unit.
void sdkRecorderDraw(unsigned short* fb)
{
    if (!sdk_extension_parts.recorder) {
        return;
    }
    u32 seconds = 0;
    u32 id = 0;
    const auto state = static_cast<opxy::recorder::Phase>(sdkRecorderDisplay(seconds, id));
    const bool full = sdkRecorderExpanded();
    if (!full && state == opxy::recorder::Ready) {
        return;
    }
    sdk_extension_parts.recorder->panel({state, full, id, seconds, sdkRecorderDuration(),
                                         sdkRecorderVolume(), sdkRecorderLevels(), fb,
                                         recorderFill});
}
