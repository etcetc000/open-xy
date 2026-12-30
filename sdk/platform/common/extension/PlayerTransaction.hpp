/// @file
/// @brief Player clipboard and one reversible, track-local print.
#pragma once
#include "PlayerGesture.hpp"
#include "PlayerRender.hpp"

namespace opxy::platform::sequence {
/// @brief One staged write. Paste replaces settings only and never moves the note cursor.
enum class Edit : u8 {
    Paste,   ///< Update player fields.
    Flatten, ///< Publish a rendered phrase.
    Undo,    ///< Restore the pre-render state.
};

/// Current transport state and reason an edit cannot proceed.
struct EditState {
    bool playing;   ///< Transport state observed before staging.
    Result blocked; ///< Current refusal or Pending when editing is allowed.
};

/// @brief The controller stages every edit. Running edits commit after a sequencer tick.
struct Editor {
    PlayerSettings clipboard; ///< Volatile player controls independent of stock copy.
    bool copied;              ///< True once a compatible player has been captured.
    Pattern selection;        ///< Last validated source snapshot.
    Pattern paste;            ///< Candidate with only the player replaced.
    Renderer renderer;        ///< One private render session.

    // Keep both sides unchanged until this hold ends. No player callbacks are needed
    // to undo, even if a generative player would choose a different sequence.
    Pattern original; ///< Pre-render pattern retained for the current gesture.
    Pattern printed;  ///< Expected post-render state for conflict detection.
    Target target;    ///< Target captured at the original request.
    u32 owner;        ///< Gesture serial that may reverse this edit.
    bool undoReady;   ///< A render has committed during this gesture.
    Edit action;      ///< Type of staged transaction.
    u32 requested;    ///< Last progress timestamp in microseconds.
    bool waiting;     ///< True until a running edit commits or is cancelled.
    u32 stageIndex;   ///< Next private note-list operation.
    u32 issued;       ///< First request timestamp in microseconds.
    bool preparing;   ///< Private output still needs validation or assembly.
    bool rendering;   ///< Further player simulation is necessary.
    bool yieldCommit; ///< Defer publication after hitting the slice budget.
    // Bound both the number of units and elapsed time per live sequencer pass.
    static constexpr u32 kSliceUs =
        500; ///< Cooperative elapsed-time budget per slice in microseconds.
    static constexpr u32 kUnits = 96; ///< Maximum operations in one running slice.
    Result result;                    ///< Last controller outcome, cleared after delivery.

    /// @brief Test gesture ownership and target identity.
    /// @param here Target sampled on the current controller update.
    /// @param hold Nonzero gesture serial or zero for one-shot use.
    /// @return True if this gesture owns a completed print on this target.
    bool canUndo(const Target& here, u32 hold) const
    {
        return undoReady && hold && hold == owner && target == here;
    }

    /// @brief Releasing Player revokes the offer, even if a queued print commits later.
    /// A second render command already accepted during this hold may still finish on the next
    /// tick.
    void endHold()
    {
        owner = 0;
        undoReady = false;
    }

    /// @brief Cancel a moved, stopped or timed-out edit.
    /// @param host Borrowed sequencer adapter on the controller.
    template <class Host> void cancelStale(Host& host)
    {
        if (!waiting) {
            return;
        }
        if (!host.selected(target) || !host.state(target).playing) {
            cancel();
            return;
        }
        const u32 now = host.now();
        if (now - requested >= 500000 || now - issued >= 5000000) {
            waiting = false;
            result = Result::Interrupted;
        }
    }

    /// @brief Close the pending request without publishing changes.
    void cancel()
    {
        if (waiting) {
            waiting = false;
            result = Result::Unchanged;
        }
    }

    /// @brief Revalidate the expected side of the edit at publication. Never switch the
    /// label on a failed write and never restore over a later change to the pattern.
    /// @param host Borrowed sequencer adapter on the controller.
    /// @param playing Transport state at submission.
    /// @return Pending while staging, Complete after publication, otherwise the refusal reason.
    template <class Host> Result publish(Host& host, bool playing)
    {
        if (action == Edit::Paste) {
            if (auto error = host.commit(target, selection, paste, action, playing)) {
                return error;
            }
            // A rejected paste leaves the current render reversal offer intact.
            endHold();
            return Result::Complete;
        }
        const bool reversing = action == Edit::Undo;
        const Pattern& expected = reversing ? printed : original;
        const Pattern& desired = reversing ? original : printed;
        if (auto error = host.commit(target, expected, desired, action, playing)) {
            if (reversing && host.read(target, selection) && !(selection == printed)) {
                endHold();
            }
            return error;
        }
        undoReady = !reversing && owner;
        return Result::Complete;
    }

    /// @brief Stage a single immutable destination before exposing the request to the tick.
    /// @param edit Pending transaction kind.
    /// @param here Target sampled on the current controller update.
    /// @param host Borrowed sequencer adapter on the controller.
    /// @param playing Transport state at submission.
    /// @return Pending while staging, Complete after publication, otherwise the refusal reason.
    template <class Host> Result submit(Edit edit, const Target& here, Host& host, bool playing)
    {
        target = here;
        action = edit;
        if (!playing) {
            return publish(host, false);
        }
        requested = issued = host.now();
        stageIndex = 0;
        rendering = edit == Edit::Flatten;
        preparing = edit != Edit::Paste;
        waiting = true;
        return Result::Pending;
    }

    /// @brief Advance private work after track iteration. Never retain borrowed OS pointers.
    /// @param host Borrowed sequencer adapter on the controller.
    /// @return Pending on success, otherwise the first refusal reason.
    template <class Host> Result prepareSlice(Host& host)
    {
        yieldCommit = false;
        const u32 start = host.now();
        const Pattern& expected = action == Edit::Undo ? printed : original;
        if (!host.read(target, selection) || !(selection == expected)) {
            if (action == Edit::Undo) {
                endHold();
            }
            return Result::Interrupted;
        }
        const Phrase& notes = action == Edit::Undo ? original.phrase : printed.phrase;
        for (u32 i = 0; i < kUnits; ++i) {
            if (rendering) {
                if (auto error = renderer.advance(host, original, printed)) {
                    return error;
                }
                rendering = !renderer.done();
            } else if (preparing) {
                bool ready = false;
                if (!host.stagePart(target, notes, stageIndex, ready)) {
                    return Result::RenderFailed;
                }
                preparing = !ready;
            } else {
                break;
            }
            if (host.now() - start >= kSliceUs) {
                yieldCommit = true;
                requested = host.now();
                return Result::Pending;
            }
        }
        requested = host.now();
        return Result::Pending;
    }

    /// @brief A single publication after stock has finished iterating all tracks for this tick.
    /// @param host Borrowed sequencer adapter on the controller.
    template <class Host> void afterStep(Host& host)
    {
        if (!waiting) {
            return;
        }
        cancelStale(host);
        if (!waiting) {
            return;
        }
        const auto state = host.state(target);
        if (state.blocked) {
            waiting = false;
            result = state.blocked;
            return;
        }
        if (preparing) {
            if (auto error = prepareSlice(host)) {
                waiting = false;
                result = error;
                return;
            }
            if (preparing || yieldCommit) {
                return;
            }
        }
        waiting = false;
        result = publish(host, true);
    }

    /// @brief A Pending response means a request is pending on the controller.
    /// A zero hold identifies standalone calls without an open Player gesture.
    /// @param cmd Requested clipboard or render operation.
    /// @param here Target sampled on the current controller update.
    /// @param host Borrowed sequencer adapter on the controller.
    /// @param hold Nonzero gesture serial or zero for one-shot use.
    /// @return Pending while staging, Complete after publication, otherwise the refusal reason.
    template <class Host> Result run(Command cmd, const Target& here, Host& host, u32 hold = 0)
    {
        if (waiting) {
            return Result::Pending;
        }
        // A second render request may arrive before the compositor shows the first receipt.
        result = Result::Pending;
        if (!here.pattern || here.track >= kTrackCount || !host.read(here, selection)) {
            return Result::Unreadable;
        }
        if (cmd == Command::Copy) {
            if (!selection.player.supported() || !host.available(selection.player) ||
                selection.player.missingShift) {
                return Result::CopyFailed;
            }
            clipboard = selection.player;
            copied = true;
            return Result::Complete;
        }
        if (cmd == Command::Paste && !copied) {
            return Result::Unchanged;
        }
        const EditState state = host.state(here);
        if (state.blocked) {
            return state.blocked;
        }
        if (cmd == Command::Paste) {
            if (!host.available(clipboard) ||
                (selection.player.type > kMaestro && !host.available(selection.player))) {
                return Result::Unsupported;
            }
            if (!host.accepts(here.track, clipboard)) {
                return Result::InstrumentOnly;
            }
            if (selection.player == clipboard) {
                return Result::Unchanged;
            }
            paste = selection;
            paste.player = clipboard;
            if (!canUndo(here, hold)) {
                endHold();
            }
            return submit(Edit::Paste, here, host, state.playing);
        }
        if (cmd != Command::Flatten) {
            return Result::Unchanged;
        }
        const bool reversing = canUndo(here, hold);
        if (reversing) {
            if (!(selection == printed)) {
                endHold();
                return Result::Interrupted;
            }
        } else {
            endHold();
            original = selection;
            if (Result error = state.playing ? renderer.start(original, printed)
                                             : renderer.render(host, original, printed)) {
                return error;
            }
            // Print the player's effect exactly once. Keep its definition for Undo.
            printed.player.enabled = 0;
            owner = hold;
        }
        if (!state.playing && !host.stage(here, reversing ? original.phrase : printed.phrase)) {
            return Result::RenderFailed;
        }
        return submit(reversing ? Edit::Undo : Edit::Flatten, here, host, state.playing);
    }
};
} // namespace opxy::platform::sequence
