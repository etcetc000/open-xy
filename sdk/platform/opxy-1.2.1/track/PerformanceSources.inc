/// @file
/// @brief Callback lifetime and physical input ownership for the unique AUX host.
/// Included by TrackControl.cpp. No allocator, sequencer hook or machine-side stock access.
namespace opxy::detail {
struct PerformanceAccess {
    using Sources = track_control::PerformanceSources;
    using Gestures = track_control::AuxGestures;
    using Contact = track_control::PitchContact;
    using Lane = track_control::HostLane;
    static constexpr u32 kHost = kHeldTrack; // The profile currently offers external CV only.
    static constexpr u32 kAuxTab = 0x0801eae4;

    /// A callback and the physical events leading up to it must share this identity.
    struct Binding {
        const platform::ControlMachine* machine;
        u32 project, generation, scene, block;
        bool matches(const Binding& b) const {
            return machine && machine == b.machine && project == b.project &&
                   generation == b.generation && scene == b.scene && block == b.block;
        }
    };
    Binding bound;
    u32 serial, token, page;
    Gestures pending;
    u32 permits;
    bool keys, renewed, changedPage;
    u32 cc, nextCC, amount;
    bool received;
    bool requested, padRenewed, consuming, draining;
    i32 pressure;
    u8 starts, positive;

    /// @return Empty while loading, on a missing pattern or after controller replacement.
    static Binding current() {
        if (platform::word(kProjectLoading)) return {};
        const u32 project = platform::word(OPXY_STOCK(840a0524));
        const auto* m = hosts[kHost];
        if (!project || !m || !m->unique || !(m->aux & (1u << kHost)) || owner(kHost) != m)
            return {};
        const u32 block = platform::stock<u32(u32)>(OPXY_STOCK(8d587708))(kHost);
        if (!block) return {};
        return {m, project, platform::word(OPXY_STOCK(840a0538)), platform::byte(project + 6), block};
    }

    /// @return True only for the selected machine page, never the player, M4 LFO or a modal.
    static bool foreground(bool requireTab = true) {
        if (platform::selected_track() != kHost) return false;
        const auto* top = platform::stock<const u32*()>(OPXY_STOCK(8c0944b0))();
        return top && *top == platform::kAuxControllerVtable &&
               (!requireTab || !platform::word(kAuxTab));
    }

    /// Release at zero. A contact already intercepted must finish here, even on project reset.
    void releasePad() {
        starts = positive = 0;
        requested = false;
        if (!pressure) consuming = false;
        draining = pressure && consuming;
    }

    /// Drop every pending event on a binding change. Never restart a held contact.
    void forget() {
        bound = {};
        token = permits = cc = nextCC = 0;
        pending = {};
        keys = renewed = changedPage = received = padRenewed = false;
        page = 1;
        releasePad();
    }

    /// @return Check lifetime at use, including a handoff between two calls in one GUI tick.
    bool valid(u32 id) const {
        return id && token == id && input.track == kHost && bound.matches(current());
    }

    /// Begin the GUI callback. Do not let a scene change reset the machine's logical M2/M3 page.
    void begin() {
        if (input.track != kHost) return;
        const auto now = current();
        if (!bound.matches(now)) {
            const u32 previous = bound.machine && bound.machine == now.machine &&
                bound.project == now.project && bound.generation == now.generation ? page : 1;
            forget();
            bound = now;
            page = previous;
        }
        if (!bound.machine || serial == 0xffffffffu) return;
        token = ++serial;
        if (input.page_key && input.page_key <= 4) {
            page = input.page_key;
            changedPage = true;
        }
        if (changedPage || !foreground()) pending = {};
        if (input.muted) {
            received = false;
            releasePad();
        }
    }

    /// Every subscription expires unless explicitly renewed by this controller.
    void finish() {
        if (input.track != kHost) return;
        token = permits = 0;
        keys = renewed;
        cc = nextCC;
        nextCC = 0;
        if (!padRenewed) releasePad();
        renewed = changedPage = received = padRenewed = false;
        pending = {};
    }

    /// @return The physical events once. An edit also needs the same live M1 position.
    Gestures gestures(u32 id) {
        if (!valid(id) || renewed) return {};
        renewed = true;
        if (!foreground() || changedPage) return {};
        if (page == 1 && !pending.clicks && !input.muted)
            for (u32 i = 0; i < 4; ++i)
                if (pending.turns[i]) permits |= 1u << i;
        return pending;
    }

    /// @return Sum clipped before and after addition. Raw event amounts can span a signed word.
    static i32 sum(i32 a, i32 b) {
        const i32 s = a + (b < -32768 ? -32768 : b > 32767 ? 32767 : b);
        return s < -32768 ? -32768 : s > 32767 ? 32767 : s;
    }

    /// @return True for an owned encoder. Never enqueue it in the legacy stock path too.
    bool turn(u32 track, u32 position, const i32* event) {
        if (track != kHost || position >= 4 || !keys || !foreground()) return false;
        const auto now = current();
        if (!now.machine || now.machine != bound.machine) return false;
        // A stale gesture for the same machine must not fall through to stock recording.
        if (!bound.matches(now) || !event || changedPage) return true;
        auto& all = pending.turns[position];
        auto& part = (platform::shift_held() ? pending.modified : pending.plain)[position];
        all = sum(all, event[0]);
        part = sum(part, event[0]);
        return true;
    }

    /// @return 0 for the ordinary SDK path, 1 for owned page/click, 2 to delegate a stock chord.
    u32 key(u32 track, u32 key) {
        if (track != kHost || !keys || key < 6 || key > 13 || !bound.matches(current())) return 0;
        // BAR (25) can put its own controller on top before M2 arrives.
        if (key == 7 && platform::stock<u32(u32)>(OPXY_STOCK(8d5b7d7c))(25)) {
            pending = {};
            permits = 0;
            changedPage = true;
            return 2;
        }
        if (!foreground(false)) return 0;
        if (key <= 9) {
            pending = {};
            permits = 0;
            changedPage = true;
            // Keep stock combinations including BAR + M2. Only stock clears locks.
            for (u32 k = 22; k < 50; ++k)
                if (platform::stock<u32(u32)>(OPXY_STOCK(8d5b7d7c))(k)) return 2;
            return 1;
        }
        if (!foreground()) return 0;
        if (!changedPage) {
            const u32 bit = 1u << (key - 10);
            pending.repeated |= pending.clicks & bit;
            pending.clicks |= bit;
            if (platform::shift_held()) pending.modifiedClicks |= bit;
        }
        return 1;
    }

    /// @return Stock owns all unrelated traffic. Consume a matched CC even while muted.
    bool receive(u32 track, u32 number, u32 value) {
        if (track != kHost || !cc || cc != number || value > 127) return false;
        const auto now = current();
        if (platform::word(kProjectLoading)) return true;
        if (!now.machine || now.machine != bound.machine) return false;
        received = bound.matches(now) && !muted(track);
        if (received) amount = value;
        return true;
    }

    /// @return Latest routed CC once, with no stock edit or synthetic physical movement.
    core::Optional<u32> midi(u32 id, u32 number) {
        if (!valid(id) || nextCC) return {};
        nextCC = number;
        if (cc != number || !received || input.muted || muted(kHost)) return {};
        received = false;
        return core::Optional<u32>{amount};
    }

    /// @return True if the current contact began with this service, including its release.
    bool contact(i32 value) {
        if (requested && (!bound.matches(current()) || muted(kHost))) releasePad();
        const bool consumed = consuming;
        // A held pad can produce many pressure samples. Only neutral to
        // contact counts. Ignore contacts still draining to the prior owner.
        if (requested && consuming && !draining && !pressure && value) {
            if (starts == 8) {
                positive >>= 1;
                --starts;
            }
            if (value > 0) positive |= static_cast<u8>(1u << starts);
            ++starts;
        }
        pressure = value;
        if (!value) {
            consuming = requested;
            draining = false;
        }
        return consumed;
    }

    /// @return Current signed pressure. During a handoff neither machine inherits a partial press.
    Contact pad(u32 id, bool on) {
        if (!valid(id)) return {};
        padRenewed = true;
        if (!on || input.muted || muted(kHost)) releasePad();
        else if (!requested) {
            if (!consuming && !pressure) pressure = static_cast<i32>(platform::word(OPXY_STOCK(840ab680)));
            if (!pressure) consuming = true;
            // If a former owner is still draining, defer acquisition until its release.
            requested = true;
        }
        const bool held = requested && consuming && !draining;
        const i32 value = pressure < -8191 ? -8191 : pressure > 8191 ? 8191 : pressure;
        Contact result{held ? value : 0, held, draining || requested != consuming};
        if (held) {
            result.starts = starts;
            result.positive = positive;
        }
        starts = positive = 0;
        return result;
    }

    /// @return Inspect only this AUX pattern. Avoid the union mask, which can lag stock erase.
    core::Optional<Lane> lane(u32 id, u32 slot) const {
        if (slot >= 4 || !valid(id) || input.muted || muted(kHost)) return {};
        Lane result{input.values[kHost][slot], false, false};
        for (u32 step = 0; step < 128; ++step) {
            if (platform::word(bound.block + 0x2c58 + step * 8) & (1u << slot)) {
                result.hasLocks = true;
                break;
            }
        }
        result.lfoTarget = bound.machine->shared_lfo && platform::byte(bound.block + 0x24) &&
            (platform::word(kTelemetry + kHeldId * 4) & 0xffff0000u) == (kHeldTag | (slot << 16));
        return valid(id) ? core::Optional<Lane>{result} : core::Optional<Lane>{};
    }

    /// @return Submit one physical M1 change. Stock alone decides if a step gets recorded.
    bool edit(u32 id, u32 slot, i32 value) {
        if (slot >= 4 || value < 0 || !(permits & (1u << slot)) || !valid(id) ||
            !foreground() || input.muted || muted(kHost) || page != 1 || changedPage) return false;
        permits &= ~(1u << slot);
        *platform::at<volatile i32>(bound.block + 0x3864 + slot * 4) = value;
        param_set(kProject, kHost, slot, value);
        return true;
    }

    /// @return Borrow the active callback. Disabled routes stay empty without a development provider.
    Sources sources() const;
};

static PerformanceAccess performance{};
PerformanceAccess::Sources PerformanceAccess::sources() const {
    Sources out{};
    if (!valid(token)) return out;
    out.token_ = token;
    out.gestures_ = [](u32 id) { return performance.gestures(id); };
    out.lane_ = [](u32 id, u32 slot) { return performance.lane(id, slot); };
    out.edit_ = [](u32 id, u32 slot, i32 word) { return performance.edit(id, slot, word); };
#ifdef OPXY_PERFORMANCE_MIDI
    out.midi_ = [](u32 id, u32 cc) { return performance.midi(id, cc); };
#endif
#ifdef OPXY_PERFORMANCE_PAD
    out.pad_ = [](u32 id, bool on) { return performance.pad(id, on); };
#endif
    return out;
}
} // namespace opxy::detail

opxy::track_control::PerformanceSources sdk_control_performance() {
    return opxy::detail::performance.sources();
}

opxy::u32 sdk_performance_key(opxy::u32 track, opxy::u32 key) {
    return opxy::detail::performance.key(track, key);
}
bool sdk_performance_turn(opxy::u32 track, opxy::u32 encoder, const opxy::i32* event) {
    return opxy::detail::performance.turn(track, encoder, event);
}
#ifdef OPXY_PERFORMANCE_MIDI
extern "C" void sdk_aux_midi_control(opxy::u32,opxy::u32,opxy::u32) __asm__("sdk_aux_midi_control");
void sdk_aux_midi_control(opxy::u32 track, opxy::u32 cc, opxy::u32 value) {
    if (!opxy::detail::performance.receive(track, cc, value))
        opxy::platform::stock<void(u32,u32,u32)>(OPXY_STOCK(8d58e5ce))(track,cc,value);
}
#endif
#ifdef OPXY_PERFORMANCE_PAD
extern "C" void sdk_aux_pitch_contact(opxy::u32,opxy::u32,opxy::i32,opxy::u32) __asm__("sdk_aux_pitch_contact");
void sdk_aux_pitch_contact(opxy::u32 controller, opxy::u32 track, opxy::i32 value, opxy::u32 source) {
    if (!opxy::detail::performance.contact(value))
        opxy::platform::stock<void(u32,u32,i32,u32)>(OPXY_STOCK(8d5974e0))(controller,track,value,source);
}
#endif
