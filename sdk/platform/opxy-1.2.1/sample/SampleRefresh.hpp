/// @file
#pragma once
#include "SampleMachines.hpp"

namespace opxy {
namespace platform {
/// Order publication between audio and the file worker. The platform supplies the barrier.
void barrier();

/// One audio context and one file worker. Neither waits for the other.
struct AnalysisGate {
    /// Analysis in use for the current audio block.
    const SampleAnalysis* volatile reader;
    /// Analysis whose suffix the file worker is changing.
    const SampleAnalysis* volatile writer;
    /// @brief Claim the suffix only when audio cannot be reading it.
    /// @param item Prepared analysis retained for this step.
    /// @return True if the worker can proceed.
    bool begin(const SampleAnalysis* item)
    {
        writer = item;
        barrier();
        if (reader != item) {
            return true;
        }
        finish();
        return false;
    }
    /// Publish completed writes before allowing another reader.
    void finish()
    {
        barrier();
        writer = nullptr;
    }
};
/// Audio uses only the immutable prefix if an update is in progress.
struct AnalysisRead {
    /// Machine-specific access state.
    AnalysisGate& gate;
    /// Local descriptor with a shorter word count during writes.
    SampleAnalysis prefix;
    /// The suffix is unavailable for this block.
    bool hidden;
    /// @brief Announce a read before checking worker ownership.
    /// @param access Machine-specific access state.
    /// @param item Borrowed analysis or null during preparation.
    AnalysisRead(AnalysisGate& access, const SampleAnalysis* item)
        : gate(access), prefix{}, hidden(false)
    {
        if (!item) {
            return;
        }
        gate.reader = item;
        barrier();
        hidden = gate.writer == item;
    }
    /// Release the reader after both normal and slice playback.
    ~AnalysisRead()
    {
        barrier();
        gate.reader = nullptr;
    }
};
/// GUI identity of a sample page. A project change invalidates the selection even for the same WAV.
struct RefreshSelection {
    u32 project;    ///< Active stock project buffer.
    u32 key;        ///< Stock sample key.
    u32 pad;        ///< Track and pad number.
    u32 engine;     ///< Registered machine.
    u32 generation; ///< Nonzero selection number for the panel.

    /// @brief Track selection changes between paints.
    /// @param active Project buffer or zero during loading.
    /// @param source Stock sample key.
    /// @param index Track and pad number.
    /// @param id Machine number.
    void select(u32 active, u32 source, u32 index, u32 id)
    {
        if (!generation || project != active || key != source || pad != index || engine != id) {
            project = active;
            key = source;
            pad = index;
            engine = id;
            if (!++generation) {
                ++generation;
            }
        }
    }
    /// @brief Check a deferred request against the active project.
    /// @param active Project buffer or zero during loading.
    /// @param selection Number captured at submission.
    /// @return True while the original page is still active.
    bool current(u32 active, u32 selection) const
    {
        return active && active == project && selection == generation;
    }
};

/// One GUI producer and one file worker share a single outstanding request.
struct RefreshJob {
    u32 project; ///< Active stock project at submission.

    /// Stock sample path key.
    u32 key;
    /// Registered sample engine.
    u32 engine;
    /// Machine-defined settings for this work item.
    SampleRefresh request;
    /// Last published completion value.
    u32 progress;
    /// The worker owns this record until it clears busy.
    volatile u32 busy;
    /// Worker-owned source identity. Cleared before stock destroys the sample.
    const void* volatile owner;
    /// GUI snapshot for a repaint while the worker owns the mutable progress value.
    u32 lastProgress;
    /// A cache release can free the analysis budget.
    bool waitingForMemory;
    /// @brief Invalidate answers before stock releases a source.
    /// @param object Source that stock is about to free.
    void retire(const void* object)
    {
        if (waitingForMemory || owner == object) {
            owner = nullptr;
        }
    }
    /// Set on a change of engine, sample or settings.
    bool restart;
    /// @brief Copy progress only for the current source.
    /// @param source Sample path key.
    /// @param id Machine number.
    /// @param panel Destination on the GUI.
    void read(u32 source, u32 id, DrumPanel& panel) const
    {
        const bool pending = busy != 0;
        barrier();
        if (source && key == source && engine == id && owner) {
            panel.previous = request;
            panel.progress = pending ? lastProgress : progress;
        }
    }
    /// @brief Decide whether an idle page can stop checking for a retry.
    /// @return True only for a complete render or a permanent refusal.
    bool finished() const
    {
        if (busy) {
            return false;
        }
        barrier();
        return owner && progress >= 100 && !waitingForMemory;
    }
    /// @brief Queue at most one step for the visible pad.
    /// @param source Sample path key.
    /// @param id Machine number.
    /// @param next Settings from the current panel.
    /// @return True when the GUI must wake the worker.
    /// @param active Project that requested the step.
    bool submit(u32 source, u32 id, const SampleRefresh& next, u32 active)
    {
        if (!active || !source || !next.values[0] || busy) {
            return false;
        }
        barrier();
        bool changed = key != source || engine != id || !owner;
        for (u32 i = 0; i < 4; ++i) {
            changed = changed || request.values[i] != next.values[i];
        }
        if (!changed && progress >= 100) {
            return false;
        }
        restart = changed || restart;
        if (changed) {
            progress = 0;
        }
        project = active;
        key = source;
        engine = id;
        request = next;
        lastProgress = progress;
        barrier();
        busy = 1;
        barrier();
        return true;
    }
    /// @brief Discard a queued step before it touches a different project.
    /// @param active Stock project at worker entry or zero during a load.
    /// @return True if the worker can use the request.
    bool accept(u32 active)
    {
        if (active && project == active) {
            return true;
        }
        complete(nullptr, 102);
        return false;
    }
    /// @brief Complete the current worker step.
    /// @param object Retained sample or null when unavailable.
    /// @param result Percent, 101 for failure or 102 to retry after audio.
    /// @param missing True for an initial cache refusal, before a result exists.
    void complete(const void* object, u32 result, bool missing = false)
    {
        waitingForMemory = missing;
        if (owner != object) {
            restart = true;
            progress = 0;
        }
        owner = object;
        if (result != 102) {
            progress = result;
            restart = false;
        }
        barrier();
        busy = 0;
    }
};
} // namespace platform
} // namespace opxy
