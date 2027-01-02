/// @file
/// @brief One GUI-side queue for the current instrument display. No audio-thread access.
#pragma once

#include <opxy/track_control/InstrumentScreen.hpp>

#ifdef OPXY_INSTRUMENT_MAPPING
#include "../display/InstrumentOffer.hpp"
#endif
#include "../runtime/Stock.hpp"

namespace opxy::platform {
/// Dispatch state retained between the key queue, compositor and controller tick.
class InstrumentPanel {
    using Event = track_control::PanelEvent; ///< Typed panel event in arrival order.
    using Input =
        track_control::InstrumentInput; ///< Input subscription renewed by the active controller.

    using Stage = Input::TapStage; ///< State visible to the optional tap observer.
    /// @param provider Registered panel callbacks.
    /// @param value Tap transition to report on the GUI thread.
    static void report(const Input& provider, Stage value)
    {
        if (provider.tapStage) {
            provider.tapStage(value);
        }
    }

    /// A frame cannot carry input across a project, pattern, scene or engine change.
    struct Context {
        u32 project{};    ///< Identity of the loaded project.
        u32 scene{};      ///< Scene number at selection.
        u32 block{};      ///< Pattern block containing the edited values.
        u32 engine{};     ///< Instrument engine at selection.
        u32 track{};      ///< Zero-based instrument track.
        u32 module{};     ///< Zero-based instrument module.
        u32 held{};       ///< Physical track key mask.
        const u32* top{}; ///< Foreground controller instance.
        u32 controller{}; ///< Foreground controller type.

#ifdef OPXY_INSTRUMENT_MAPPING
        u32 filter{};   ///< Filter model of the selected pattern.
        u32 scramble{}; ///< Last observed instrument scramble for this track.
#endif

        /// @param other Context resolved at dispatch or delivery.
        /// @return True when both describe the same live instrument view.
        bool matches(const Context& other) const
        {
            return block && project == other.project && scene == other.scene &&
                   block == other.block && engine == other.engine && track == other.track &&
                   module == other.module && held == other.held && top == other.top &&
#ifdef OPXY_INSTRUMENT_MAPPING
                   filter == other.filter && scramble == other.scramble &&
#endif
                   controller == other.controller;
        }
    };

    static constexpr u32 kFirstTrack = 14;      ///< First numbered track key in the profile.
    static constexpr u32 kInstrument = 2;       ///< Instrument mode key.
    static constexpr u32 kEnabled = 0x08023c48; ///< Stock accepts new key input.
    static constexpr u32 kFirstKey =
        static_cast<u32>(hardware::Key::M1); ///< First claimable module key.
    static constexpr u32 kFirstClick =
        static_cast<u32>(hardware::Key::ClickDarkGray); ///< First encoder button.
    static constexpr u32 kLastClick =
        static_cast<u32>(hardware::Key::ClickWhite); ///< Last encoder button.

    Context view_{};                              ///< Binding last accepted by the compositor.
    Input input_{};                               ///< Callbacks receiving this batch.
    Event events_[track_control::kPanelCapacity]; ///< Ordered GUI events, valid up to count_.
    u32 count_{};                                 ///< Number of queued events.
    u32 held_{};                                  ///< Paired keys still deliverable to this owner.
    u32 captured_{};  ///< Consume releases even after cancellation, until physically up.
    u32 forwarded_{}; ///< A repeat cannot turn a stock down into an owned press.
    u32 first_{};     ///< Track down observed before Shift, never inferred from polling.
    u32 origin_{};    ///< Project in which the first track went down.
    u32 module_{};    ///< Original module, or M1 after a stock return.
    u32 startPage_{}; ///< Immutable logical page for the current tap, including a deferred return.
    bool playerStart_{};  ///< A player tap needs an instrument frame before it can latch.
    bool tapping_{};      ///< Only a plain down on the already selected track can arm this.
    u32 started_{};       ///< Wrapping core clock at that edge.
    u32 menu_{};          ///< Controller seen on the stock track menu during this press.
    const u32* parent_{}; ///< Compare identity only, never dereference the saved pointer.
    u32 returning_{};     ///< Released key awaiting exactly one GUI renewal, or zero.

#ifdef OPXY_INSTRUMENT_MAPPING
    u32 bankPress_{}; ///< Captured button code, or zero after intervening movement or a chord.

    /// @param toggle True after a clean, claimed click on the configured button.
    void reportLayout(bool toggle)
    {
        if (view_.module || !input_.layout) {
            return;
        }
        track_control::InstrumentLayout layout{};
        instrumentLayout(view_.track, toggle, layout);
        layout.filter = view_.filter;
        input_.layout(layout);
    }
#endif

    /// @param key Profile key number.
    /// @return Current physical state tracked by stock.
    static bool down(u32 key)
    {
        return stock<u32(u32)>(OPXY_STOCK(8d5b7d7c))(key) != 0;
    }

    /// @return Borrowed controller identity, possibly null during a handoff.
    static const u32* top()
    {
        return stock<const u32*()>(OPXY_STOCK(8c0944b0))();
    }

    // Same physical control range as the stock unmodified-key check. Keys
    // claimed by this panel are absent from stock's table until release.
    /// @param code Stock track key being checked.
    /// @return True when no second key is held by stock or by this panel.
    bool alone(u32 code) const
    {
        if (shift_held() || captured_) {
            return false;
        }
        for (u32 other = 0; other < 56; ++other) {
            if (other != code && down(other)) {
                return false;
            }
        }
        return true;
    }

    /// @param input Registration to revalidate before publishing or consuming a batch.
    /// @return Empty outside a live M1 to M3 context.
    static Context context([[maybe_unused]] const Input& input)
    {
        const u32 project = word(OPXY_STOCK(840a0524));
        const u32 track = selected_track();
        const u32 module = word(kInstrumentPage);
        const u32* current = top();
        if (!project || track >= kTracks || module > 2 || !current || !byte(kEnabled) ||
            down(kInstrument)) {
            return {};
        }
        u32 held = 0;
        for (u32 t = 0; t < kTracks; ++t) {
            if (down(kFirstTrack + t)) {
                held |= 1u << t;
            }
        }
        const u32 block = stock<u32(u32)>(OPXY_STOCK(8d587708))(track);
        Context result{project, byte(project + 6), block,   track_engine(track), track, module,
                       held,    current,           *current};
#ifdef OPXY_INSTRUMENT_MAPPING
        if (input.layout && !module && block) {
            result.filter = word(block + 0x28);
            result.scramble = instrumentScramble(track);
        }
#endif
        return result;
    }

    /// @param kind Dispatch type.
    /// @return Snapshot taken before any later key can change the gesture.
    Event snapshot(Event::Kind kind) const
    {
        Event result{};
        result.kind = kind;
        result.track = hardware::InstrumentTrack::fromNumber(view_.track + 1).value();
        result.module = static_cast<hardware::Module>(view_.module + 1);
        result.heldTracks = static_cast<u8>(view_.held);
        result.heldEncoders = static_cast<u8>((held_ >> kFirstClick) & 15u);
        for (u32 i = 0; i < 4; ++i) {
            if (encoder_held(i)) {
                result.heldEncoders |= static_cast<u8>(1u << i);
            }
        }
        result.shift = shift_held();
        result.tempo = down(static_cast<u32>(hardware::Key::Metronome));
        result.instrument = down(kInstrument);
        return result;
    }

    /// @param event Accepted edge or movement. Discard the entire batch on overflow.
    void append(const Event& event)
    {
        if (count_ == track_control::kPanelCapacity) {
            cancel();
            return;
        }
        events_[count_++] = event;
    }

public:
    /// Drop pending movement and make old releases ineligible for delivery.
    void cancel()
    {
        const auto reset = input_.cancel;
        input_ = {};
        count_ = held_ = 0;
#ifdef OPXY_INSTRUMENT_MAPPING
        bankPress_ = 0;
#endif
        if (reset) {
            reset();
        }
    }

    /// End the hold when a provider disappears or the project changes.
    void withdraw()
    {
        cancel();
        first_ = returning_ = 0;
        parent_ = nullptr;
        tapping_ = false;
        menu_ = 0;
    }

    /// A fast press may already have exposed the stock track menu at key-up.
    /// @param controller Identity of the temporary foreground controller.
    void menuController(u32 controller)
    {
        if (tapping_) {
            menu_ = controller;
        }
    }

    /// A plain track press may return the same instrument to M1. Physical
    /// module edges disarm tapping_ independently, before chord arbitration.
    /// @return Whether stock kept the same page or returned to M1.
    bool tapPage()
    {
        const u32 page = word(kInstrumentPage);
        if (!page && module_ <= 3) {
            module_ = 0;
        }
        return page == module_;
    }

    // Stock processes release after the SDK's pre-dispatch observation. The menu may
    // have taken focus without ever occupying a rendered frame. Grant no ownership
    // until the very next renewal confirms that the same instrument regained focus.
    /// @param now Current cycle count.
    /// @param limit Maximum tap duration in cycles.
    /// @param provider Panel callbacks still registered at the next renewal.
    void finishReturn(u32 now, u32 limit, const Input& provider)
    {
        if (!returning_) {
            return;
        }
        const u32 code = returning_;
        returning_ = 0;
        const auto* current = top();
        const bool returned =
            provider.activeTrackTap && current && (playerStart_ || current == parent_) &&
            *current == kInstrumentController && now - started_ < limit && byte(kEnabled) &&
            !down(code) && alone(code) && origin_ == word(OPXY_STOCK(840a0524)) && tapPage() &&
            (!playerStart_ || !module_) && selected_track() == code - kFirstTrack;
        parent_ = nullptr;
        report(provider, returned ? Stage::Up : Stage::Return);
        if (returned) {
            provider.activeTrackTap(
                hardware::InstrumentTrack::fromNumber(code - kFirstTrack + 1u).value(),
                static_cast<hardware::Module>(startPage_ + 1u));
        }
    }

    /// Expire holds every GUI tick as well as at release, so even a hold
    /// longer than a full counter wrap cannot become a short tap.
    /// @param now Current cycle count.
    /// @param limit Maximum tap duration in cycles.
    void checkTap(u32 now, u32 limit)
    {
        if (!tapping_) {
            return;
        }
        const u32 track = selected_track();
        if (now - started_ >= limit || shift_held() || !byte(kEnabled) ||
            origin_ != word(OPXY_STOCK(840a0524)) || !tapPage() || track >= kTracks ||
            first_ != (1u << track)) {
            tapping_ = false;
        }
    }

    /// @param frame Candidate observed by the compositor.
    /// @return True for a latched view or a single, matching Track-before-Shift hold.
    bool eligible(const track_control::InstrumentFrame& frame) const
    {
        return !frame.instrument &&
               (!frame.heldTracks ||
                (frame.heldTracks == first_ && first_ == (1u << (frame.track.number() - 1)) &&
                 origin_ == word(OPXY_STOCK(840a0524)) &&
                 module_ + 1 == static_cast<u32>(frame.module)));
    }

    /// @param input Registration of the confirmed winner, empty on loss.
    void select(const Input& input)
    {
        if (!input.claim) {
            cancel();
            return;
        }
        const auto next = context(input);
        if (input_.claim && !view_.matches(next)) {
            cancel();
        }
        if (next.block && next.controller) {
            view_ = next;
            input_ = input;
#ifdef OPXY_INSTRUMENT_MAPPING
            reportLayout(false);
#endif
        }
    }

    /// @param current Whether the host is still eligible and the project is live.
    /// @return True only for an unchanged foreground and track binding.
    bool active(bool current)
    {
        if (input_.claim && (!current || !view_.matches(context(input_)))) {
            cancel();
        }
        return input_.claim != nullptr;
    }

    /// @param current Whether the same provider renewed at this tick.
    void deliver(bool current)
    {
        if (active(current) && count_) {
            const u32 count = count_;
            count_ = 0;
            input_.receive({events_, count});
        }
    }

    /// @param code Physical key number from the queued control path.
    /// @param pressed True on down, including repeats.
    /// @param pairedOnly Before chord arbitration, consume only previously captured edges.
    /// @param current Whether the registered provider is still eligible.
    /// @param provider Current opt-in, available even while the screen is closed.
    /// @param now Cycle counter for numbered track edges.
    /// @param limit Exclusive tap limit in cycles.
    /// @return True if the caller must consume this edge.
    bool key(u32 code, bool pressed, bool pairedOnly, bool current, const Input& provider, u32 now,
             u32 limit)
    {
        // A new physical edge must never inherit a pending release.
        if (returning_) {
            returning_ = 0;
            report(provider, Stage::Cancel);
        }
        // The first pass sees chords even if an extension consumes them.
        const bool numbered = code >= kFirstTrack && code < kFirstTrack + kTracks;
        if (tapping_ && (!numbered || first_ != (1u << (code - kFirstTrack)))) {
            tapping_ = false;
        }
#ifdef OPXY_INSTRUMENT_MAPPING
        if (pressed && code != bankPress_) {
            bankPress_ = 0;
        }
#endif
        if (numbered && !pairedOnly) {
            const u32 bit = 1u << (code - kFirstTrack);
            if (pressed && !down(code)) {
                cancel();
                const u32* controller = top();
                playerStart_ = controller && *controller == kPlayerController;
                const bool instrument = controller && *controller == kInstrumentController;
                first_ = (instrument || playerStart_) && byte(kEnabled) && !shift_held() &&
                                 !down(kInstrument)
                             ? bit
                             : 0;
                origin_ = word(OPXY_STOCK(840a0524));
                module_ = word(kInstrumentPage);
                playerStart_ = playerStart_ || module_ == 3;
                startPage_ = playerStart_ ? 3u : module_;
                menu_ = 0;
                parent_ = nullptr;
                // Stock updates selection after the down edge. A new selection
                // can never arm the tap even if it is active by key-up.
                tapping_ = false;
                if ((instrument || playerStart_) && provider.activeTrackTap) {
                    if (!current || !byte(kEnabled)) {
                        report(provider, Stage::Off);
                    } else if (!first_ || !alone(code)) {
                        report(provider, Stage::Busy);
                    } else if (module_ > 3) {
                        report(provider, Stage::Page);
                    } else if (selected_track() == code - kFirstTrack) {
                        parent_ = controller;
                        started_ = now;
                        tapping_ = true;
                        report(provider, Stage::Down);
                    } else {
                        report(provider, Stage::Select);
                        if (provider.dismiss) {
                            provider.dismiss();
                        }
                    }
                }
            } else if (!pressed && first_ == bit) {
                checkTap(now, limit);
                const auto* controller = tapping_ ? top() : nullptr;
                const bool clean = current && provider.activeTrackTap && controller &&
                                   *controller && *controller != kAuxControllerVtable &&
                                   *controller != kPlayerController && byte(kEnabled) &&
                                   alone(code);
                // Never claim a player key. A clean press there can request
                // the HUD only if stock hands back the same track on M1.
                const bool tap =
                    clean && !playerStart_ &&
                    (*controller == kInstrumentController || (menu_ && *controller == menu_));
                const bool wait =
                    parent_ && down(code) && !tap &&
                    ((clean && (!menu_ || playerStart_)) ||
                     (playerStart_ && current && controller && *controller == kPlayerController &&
                      provider.activeTrackTap && alone(code)));
                const auto* parent = parent_;
                withdraw();
                if (wait) {
                    returning_ = code;
                    started_ = now;
                    parent_ = parent;
                    report(provider, Stage::Wait);
                } else if (tap) {
                    report(provider, Stage::Up);
                    provider.activeTrackTap(
                        hardware::InstrumentTrack::fromNumber(code - kFirstTrack + 1u).value(),
                        static_cast<hardware::Module>(startPage_ + 1u));
                } else if (parent) {
                    report(provider, Stage::Cancel);
                }
            } else if (pressed && !first_ && provider.tapStage) {
                const auto* controller = top();
                if (controller && *controller == kInstrumentController) {
                    report(provider, Stage::Held);
                }
            }
            return false;
        }
        if (code < kFirstKey || code > kLastClick) {
            return false;
        }
        const u32 bit = 1u << code;
        const bool captured = (captured_ & bit) != 0;
        if (pairedOnly != captured) {
            return false;
        }
        if (captured && pressed) {
            return true;
        }
        if (!captured) {
            if (!pressed) {
                forwarded_ &= ~bit;
                return false;
            }
            if (forwarded_ & bit) {
                return false;
            }
            forwarded_ |= bit;
        } else {
            captured_ &= ~bit;
            if (!(held_ & bit)) {
                return true;
            }
        }
        if (!active(current)) {
            return captured;
        }
        auto event = snapshot(pressed ? Event::Kind::Press : Event::Kind::Release);
        event.key = static_cast<hardware::Key>(code);
        if (code >= kFirstClick) {
            const u32 index = code - kFirstClick;
            event.encoder =
                core::Optional<hardware::Encoder>{static_cast<hardware::Encoder>(index)};
            const auto mask = static_cast<u8>(1u << index);
            if (pressed) {
                event.heldEncoders |= mask;
            } else {
                event.heldEncoders &= static_cast<u8>(~mask);
            }
        }
        if (pressed) {
            if (!input_.claim(event)) {
                return false;
            }
#ifdef OPXY_INSTRUMENT_MAPPING
            if (!view_.module && input_.layout && input_.bankButton && event.encoder &&
                input_.bankButton.value() == event.encoder.value() && !event.shift &&
                !event.tempo && !held_ && event.heldEncoders == (1u << (code - kFirstClick))) {
                bankPress_ = code;
            }
#endif
            forwarded_ &= ~bit;
            captured_ |= bit;
            held_ |= bit;
        } else {
            held_ &= ~bit;
#ifdef OPXY_INSTRUMENT_MAPPING
            if (bankPress_ == code) {
                bankPress_ = 0;
                if (!event.shift && !event.tempo && count_ < track_control::kPanelCapacity) {
                    reportLayout(true);
                }
            }
#endif
        }
        append(event);
        return true;
    }

    /// @param track Selected zero-based instrument.
    /// @param index Stock track word, or physical encoder on the sample path.
    /// @param values Native continuous displacement and detents, borrowed for this call.
    /// @param physical True on the sample page before parameter mapping.
    /// @param current Whether the registered provider is still eligible.
    /// @return True only for explicitly claimed physical movement.
    bool turn(u32 track, u32 index, const i32* values, bool physical, bool current)
    {
        if (values && (values[0] || values[1])) {
            tapping_ = false;
            returning_ = 0;
        }
        if (!values || !active(current) || track != view_.track || (!values[0] && !values[1])) {
            return false;
        }
        const bool mapped = view_.module == 0 ? index < 8
                            : view_.module == 1
                                ? ((index >= 8 && index < 16) || (index >= 32 && index < 36))
                                : (index >= 16 && index < 24);
        if (physical ? (view_.module != 0 || index >= 8) : !mapped) {
            return false;
        }
        auto event = snapshot(Event::Kind::Turn);
        event.encoder =
            core::Optional<hardware::Encoder>{static_cast<hardware::Encoder>(index % 4)};
        event.movement = values[0];
        event.detents = values[1];
#ifdef OPXY_INSTRUMENT_MAPPING
        bankPress_ = 0;
        if (!view_.module && input_.layout) {
            track_control::InstrumentLayout layout{};
            instrumentLayout(track, false, layout);
            event.target = layout.target(event.encoder.value(), event.shift);
        }
#endif
        if (!input_.claim(event)) {
            return false;
        }
        append(event);
        return true;
    }
};
} // namespace opxy::platform
