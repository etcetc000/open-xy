/// @file
/// @brief Route gestures and commit player transactions on the serialized controller.
#pragma once
#include "PlayerEditing.hpp"
#include "PlayerTransaction.hpp"

namespace opxy::platform::sequence {
/// Serialized controller and a separate read-only view for the compositor.
/// @tparam Host Supplies stock operations or a portable test adapter.
template <class Host> struct Controller {
    Menu menu;                          ///< Controller-owned physical gesture state.
    Editor editor;                      ///< Controller-owned transaction and scratch storage.
    Host adapter;                       ///< Controller bridge to stock services.
    u32 inputAtRequest;                 ///< Destination press counter when this request began.
    u32 requestHold;                    ///< Gesture serial captured before the first live slice.
    bool advanced;                      ///< True after spending this update's render allowance.
    const api::Strip* volatile caption; ///< Aligned pointer to immutable extension storage, null
                                        ///< while hidden.

    /// @brief Stock notifications have space for 31 characters and the terminator.
    /// @param text Null-terminated extension caption.
    /// @return True for a string fitting the stock notification buffer.
    bool validMessage(const char* text)
    {
        for (u32 i = 0; i < 32; ++i) {
            if (!text[i]) {
                return true;
            }
        }
        return false;
    }

    /// @brief Retire each outcome once. Caption policy and localizable feedback belong to the
    /// owner.
    void report()
    {
        const Result result = editor.result;
        editor.result = Result::Pending;
        if (result == Result::Pending) {
            return;
        }
        const auto* owner = adapter.bindings();
        if (owner && owner->message) {
            const char* text = owner->message(result);
            if (text && *text && validMessage(text)) {
                adapter.notify(text);
            }
        }
    }

    /// @brief A normal release preserves the request. An input interruption invalidates it even
    /// when both MIDI edges arrived between ticks or Player was already released.
    void checkRequest()
    {
        if (editor.waiting && (menu.onsets[editor.target.track] != inputAtRequest ||
                               (menu.pending && menu.cancelled && requestHold == menu.serial))) {
            editor.cancel();
        }
    }

    /// @brief Use one immutable strip for both early chords and the compositor.
    /// @return Borrowed immutable extension layout or null.
    const api::Strip* layout()
    {
        const auto* owner = adapter.bindings();
        return owner ? owner->layout(adapter.playerEnabled(menu.target),
                                     editor.canUndo(menu.target, menu.hold()))
                     : nullptr;
    }

    /// @brief Check the requested operation independently of the extension's visual state.
    /// @param index Zero-based position in the relevant sequence.
    void command(u32 index)
    {
        if (editor.waiting || index >= 4) {
            return;
        }
        const auto* view = layout();
        if (!view) {
            return;
        }
        const auto& slot = view->slots[index];
        if (!slot.enabled || !slot.label || !*slot.label) {
            return;
        }
        Command cmd = Command::Copy;
        switch (slot.action) {
            case api::Operation::Copy:
                cmd = Command::Copy;
                break;
            case api::Operation::Paste:
                cmd = Command::Paste;
                break;
            case api::Operation::Render:
                if (!adapter.playerEnabled(menu.target) ||
                    editor.canUndo(menu.target, menu.hold())) {
                    return;
                }
                cmd = Command::Flatten;
                break;
            case api::Operation::Undo:
                if (!editor.canUndo(menu.target, menu.hold())) {
                    return;
                }
                cmd = Command::Flatten;
                break;
            default:
                return;
        }
        const u32 onset = menu.onsets[menu.target.track];
        editor.result = editor.run(cmd, menu.target, adapter, menu.hold());
        if (editor.waiting) {
            inputAtRequest = onset;
            requestHold = menu.hold();
        }
    }

    /// @brief Run at most one slice per controller update, after stock track and recorder advances.
    void holdTick()
    {
        if (advanced || !editor.waiting) {
            return;
        }
        advanced = true;
        checkRequest();
        editor.afterStep(adapter);
        report();
    }

    /// @brief Discard the pending request before transport reset.
    void holdStop()
    {
        editor.cancel();
        report();
    }

    /// @brief Called before shared queued-control routing.
    /// @param event Four queued control words, borrowed for the call.
    /// @param enabled True when input is enabled and the shared router is free.
    /// @param clean True for an unmodified initial press.
    /// @param forward Stock dispatcher for deferred taps.
    /// @return True when the gesture consumed this edge.
    bool holdKey(const u32* event, bool enabled, bool clean, void (*forward)(const u32*))
    {
        if (!menu.pending && !menu.taken && event[0] != kPlayer) {
            return false;
        }
        const auto* owner = adapter.bindings();
        if (!owner) {
            return false;
        }
        menu.holdUs = owner->holdUs;
        bool inEditor = false;
        const Target here = adapter.selection(&inEditor);
        const bool taken = menu.route(event, here, enabled && here.pattern, clean, inEditor,
                                      adapter.now(), forward, [this](u32 index) {
                                          command(index);
                                      });
        if (!menu.hold()) {
            editor.endHold();
        }
        checkRequest();
        report();
        return taken;
    }

    /// @brief Recheck the selected pattern after stock has handled the original Player release.
    /// @return True only for an unmatched short tap from a normal page.
    bool holdEntryTap()
    {
        const bool tap = menu.entryTap;
        menu.entryTap = false;
        bool inEditor = false;
        return tap && adapter.selection(&inEditor) == menu.target && !inEditor;
    }

    /// @brief Run even while stopped or waiting for an external clock. Publish a consistent
    /// caption.
    void holdController()
    {
        advanced = false;
        const u32 now = menu.pending ? adapter.now() : 0;
        if (menu.pending) {
            bool inEditor = false;
            const Target here = adapter.selection(&inEditor);
            menu.observe(here, inEditor, now);
        }
        if (!menu.hold()) {
            editor.endHold();
        }
        checkRequest();
        editor.cancelStale(adapter);
        report();
        caption = menu.visible(now) ? layout() : nullptr;
    }

    /// @brief Observe input on its actual destination, including a press and release between ticks.
    /// @param track Destination index from 0 through 15.
    /// @param pitch MIDI key number.
    /// @param velocity MIDI note-on intensity.
    void input(u32 track, u32 pitch, u32 velocity)
    {
        if (menu.pending || editor.waiting) {
            menu.inputKey({track, pitch, velocity, true});
        }
    }

    const api::Strip* showing; ///< Last layout while the compositor slides away.
    u32 previous;              ///< Compositor frame time in microseconds.
    /// @brief Animate one frame without inspecting a mutable editor or pattern.
    void frame()
    {
        const auto* view = caption;
        if (!view && !showing) {
            return;
        }
        const u32 tick = adapter.now();
        const u32 dt = showing ? tick - previous : 16667;
        previous = tick;
        const auto* action = view ? view : showing;
        const u32 elapsed = (dt > 50000 ? 50000 : dt) * 1024 / 1000000;
        showing = adapter.draw(view != nullptr, elapsed, *action) ? action : nullptr;
    }
};
} // namespace opxy::platform::sequence
