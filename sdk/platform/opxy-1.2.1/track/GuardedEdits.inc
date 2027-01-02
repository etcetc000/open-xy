/// @file
/// @brief Guarded GUI writes. Included by TrackControl.cpp after the stock accessors.
/// Pattern geometry and project generation follow the existing checkpoint service.
namespace opxy::detail {
/// The adapter owns all identity construction. No firmware addresses enter a machine.
struct EditAccess {
    using Saved = track_control::StoredEdit;
    using Result = track_control::EditResult;
    using Editor = track_control::GuardedEdits;
    using Read = core::Optional<Saved>;

    static constexpr u32 kSlots = 16;
    static constexpr u32 kFirstShift = 36;
    static constexpr u32 kFields = kFirstShift + 8;
    static constexpr u32 kPatternBytes = 0x53f4;
    static constexpr u32 kTrackBytes = 0x53f44;
    static constexpr u32 kFirstTrack = 0xd7c;

    // Two full banks of eight tracks. Slots are shared by all opted-in controllers.
    // Index zero terminates a list. A pattern has at most one claim per logical field.
    static constexpr u32 kCapacity = 2 * control::tracks * kFields;
    struct Claim {
        u32 revision;
        u16 next;
        u8 field, host;
    };
    struct Pattern {
        u32 engine, filter, epoch;
        u16 head;
    };
    /// Physical selection in the validated active project.
    struct Selection {
        u32 scene, hostSlot, hostCount, slot;
        bool matches(const Selection& other) const {
            return scene == other.scene && hostSlot == other.hostSlot &&
                   hostCount == other.hostCount && slot == other.slot;
        }
    };
    /// One queue position, including the active selection when a departed restore was queued.
    struct Pending {
        Saved source;
        Selection selection;
        i32 value;
        u32 tag;
        Result result;
        bool restore;
    };
    /// A resolved stored field. Raw words stay inside the adapter.
    struct Cell {
        Selection selection;
        u32 block, index;
        i32 raw, value;
        const platform::SynthShift* shift;
        Pattern* identity;
        u16* link;
    };
    Claim claims[kCapacity + 1];
    u16 freeHead, used;
    Pattern patterns[control::tracks][kSlots];
    u32 counts[control::tracks];
    u32 assignments[control::all_tracks];
    u32 project, generation, serial, frame;
    bool collecting;
    Pending pending[control::store_capacity];

    /// @return Nonzero identity. Fail closed rather than recycle an issued identity.
    u32 next() { return serial == 0xffffffffu ? 0 : ++serial; }

    /// @return Link to an existing claim or the empty tail, bounded by the field count.
    u16* linkFor(Pattern& p, u32 field) {
        u16* link = &p.head;
        while (*link && claims[*link].field != field) link = &claims[*link].next;
        return link;
    }

    /// Retire a single claim. Never evict another editor to admit a new write.
    void release(u16& link) {
        const u16 id = link;
        if (!id) return;
        link = claims[id].next;
        claims[id].next = freeHead;
        freeHead = id;
    }

    /// @return Fresh nonzero revision, or zero when capacity or identities are exhausted.
    u32 claim(u16& link, u8 field) {
        const u32 revision = next();
        if (!revision) return 0;
        if (!link) {
            if (freeHead) {
                link = freeHead;
                freeHead = claims[link].next;
            } else if (used < kCapacity) {
                link = ++used;
            } else return 0;
            claims[link].next = 0;
        }
        auto& current = claims[link];
        current.host = static_cast<u8>(input.track);
        current.field = field;
        current.revision = revision;
        return revision;
    }

    /// Invalidate both the pattern identity and every retained value.
    void retire(Pattern& p) {
        while (p.head) release(p.head);
        p.epoch = 0;
    }

    /// Drop claims on a change of controller, including removal and reassignment to the same slot.
    void withdraw(u32 host) {
        if (!assignments[host]) return;
        assignments[host] = 0;
        if (host < control::tracks) return;
        for (auto& track : patterns) {
            for (auto& item : track) {
                u16* link = &item.head;
                while (*link) {
                    if (claims[*link].host == host) release(*link);
                    else link = &claims[*link].next;
                }
            }
        }
    }

    /// Retire the old project without dereferencing any of its data or losing completions.
    void forget() {
        project = 0;
        collecting = false;
        for (auto& id : assignments) id = 0;
        freeHead = used = 0;
        for (auto& track : patterns)
            for (auto& item : track) item = {};
    }

    /// @return Track storage in the active project, after range validation.
    u32 first(u32 track) const { return project + kFirstTrack + track * kTrackBytes; }

    /// A count change can renumber every pattern, even if a slot later holds the same models.
    void observeCount(u32 track) {
        const u32 count = platform::word(first(track) + kSlots * kPatternBytes);
        if (counts[track] == count) return;
        counts[track] = count;
        for (auto& item : patterns[track]) retire(item);
    }

    /// Observe slot deletion even on ticks with no writes.
    void tick() {
        const auto address = platform::word(OPXY_STOCK(840a0524));
        const auto current = platform::word(OPXY_STOCK(840a0538));
        if (project != address || generation != current) {
            forget();
            project = address;
            generation = current;
        }
        if (!project) return;
        for (u32 t = 0; t < control::tracks; ++t) {
            observeCount(t);
            // Stock can change a model and return to it between editor callbacks.
            for (u32 i = 0; i < kSlots; ++i) {
                auto& item = patterns[t][i];
                if (!item.epoch) continue;
                const u32 block = first(t) + i * kPatternBytes;
                if (item.engine != platform::word(block + 0x18) ||
                    item.filter != platform::word(block + 0x28)) retire(item);
            }
        }
    }

    /// @return Whether this callback still belongs to the same unmuted unique AUX owner.
    bool active() {
        const u32 host = input.track;
        if (!project || host < control::tracks || host >= control::all_tracks || input.muted ||
            !assignments[host]) return false;
        if (platform::word(kProjectLoading) || platform::word(OPXY_STOCK(840a0524)) != project ||
            platform::word(OPXY_STOCK(840a0538)) != generation) {
            forget();
            return false;
        }
        const auto* machine = hosts[host];
        if (!machine || !machine->unique || !(machine->aux & (1u << host)) ||
            owner(host) != machine) {
            withdraw(host);
            return false;
        }
        return !muted(host);
    }

    /// @return Validated physical pattern slot. A zero count has only an implicit first slot.
    bool selected(u32 track, u32 count, u32& slot) const {
        if (count > kSlots) return false;
        const u32 block = platform::stock<u32(u32)>(OPXY_STOCK(8d587708))(track);
        if (!block) return false;
        const u32 start = first(track);
        for (u32 i = 0; i < (count ? count : 1); ++i) {
            if (start + i * kPatternBytes == block) {
                slot = i;
                return true;
            }
        }
        return false;
    }

    // Pattern model and activation are independent. In the runtime pattern,
    // the M3 switch follows the four-byte model. Never write the switch.
    static bool filterOn(u32 block) {
        return platform::byte(block + 0x2c) == 1;
    }

    /// @return The registered synth row. Drum lock storage must never be treated as Shift.
    static const platform::SynthShift* row(u32 engine) {
        for (u32 i = 0; i < sdk_synth_control_count; ++i) {
            const auto& m = sdk_synth_controls[i];
            if (!m.effect && m.engine() == engine && m.ready() == 1) return m.synth_shift;
        }
        return nullptr;
    }

    /// @return Read and validate a field, selecting the original slot only on restore.
    bool resolve(u32 t, u32 field, const Saved* prior, bool restore, Cell& c) {
        namespace shift = platform::synth_shift;
        if (t >= control::tracks || field >= kFields || !active() || muted(t)) return false;
        const u32 host = input.track;
        auto& view = c.selection;
        view.scene = platform::byte(project + 6);
        view.hostCount = platform::word(first(host) + kSlots * kPatternBytes);
        observeCount(t);
        if (!selected(host, view.hostCount, view.hostSlot) || !selected(t, counts[t], view.slot))
            return false;
        const u32 slot = restore ? prior->slot_ : view.slot;
        if (slot >= (counts[t] ? counts[t] : 1)) return false;
        c.block = first(t) + slot * kPatternBytes;
        auto& id = patterns[t][slot];
        const u32 engine = platform::word(c.block + 0x18);
        const u32 filter = platform::word(c.block + 0x28);
        if (!id.epoch || id.engine != engine || id.filter != filter) {
            retire(id);
            id.epoch = next();
            id.engine = engine;
            id.filter = filter;
        }
        if (!id.epoch) return false;
        c.identity = &id;
        c.link = linkFor(id, field);
        if (prior) {
            if (prior->assignment_ != assignments[host] || prior->slot_ != slot ||
                prior->pattern_ != id.epoch || prior->revision_ != claims[*c.link].revision) return false;
            if (!restore && !prior->confirmed_ &&
                (prior->scene_ != view.scene || prior->host_ != view.hostSlot ||
                 prior->hostCount_ != view.hostCount)) return false;
        }

        const bool packed = field >= kFirstShift;
        c.index = packed ? shift::word_of(field - kFirstShift) : field;
        c.raw = stored_word(c.block, c.index);
        if (c.raw < 0) return false;
        c.value = c.raw;
        if (packed) {
            const u32 entry = field - kFirstShift;
            c.shift = row(engine);
            if (!c.shift || entry >= c.shift->count || c.shift->choices[entry] == shift::kAbsent)
                return false;
            c.value = static_cast<i32>(shift::field(c.raw, entry, c.shift->defaults));
            if (static_cast<u32>(c.value) > shift::top(c.shift->choices[entry])) return false;
        }
        if (prior && c.value != prior->value_) {
            // An intervening edit terminates this receipt even if the user later turns back.
            if (prior->confirmed_) release(*c.link);
            return false;
        }
        return true;
    }

    /// @return One coherent read. Recheck the selection and expected field before publishing it.
    Read snapshot(u32 token, u32 track, u32 field) {
        if (!collecting || !token || token != frame) return {};
        Cell a{}, b{};
        if (!resolve(track, field, nullptr, false, a)) return {};
        Saved s{};
        s.frame_ = token;
        s.assignment_ = assignments[input.track];
        s.pattern_ = a.identity->epoch;
        s.revision_ = claims[*a.link].revision;
        s.original_ = s.value_ = a.value;
        s.scene_ = static_cast<u8>(a.selection.scene);
        s.host_ = static_cast<u8>(a.selection.hostSlot);
        s.hostCount_ = static_cast<u8>(a.selection.hostCount);
        s.track_ = static_cast<u8>(track);
        s.slot_ = static_cast<u8>(a.selection.slot);
        s.field_ = static_cast<u8>(field);
        if (!resolve(track, field, &s, false, b)) return {};
        return Read{s};
    }

    /// @return True when one entry was reserved in the same queue as ordinary store().
    bool submit(u32 token, const Saved& s, i32 value, bool restore, u32 tag, Result result) {
        Cell c{};
        if (!collecting || !token || token != frame || !result || !s.assignment_ ||
            (!s.confirmed_ && s.frame_ != frame) || (!restore && value == s.value_) ||
            value < 0 || (restore && !s.confirmed_) || overlay.stored_count >= control::store_capacity ||
            !resolve(s.track_, s.field_, &s, restore, c)) return false;
        if (c.shift && static_cast<u32>(value) >
            platform::synth_shift::top(c.shift->choices[s.field_ - kFirstShift])) return false;
        const u32 pos = overlay.stored_count;
        if (!control::store(overlay, s.track_, c.index, value)) return false;
        pending[pos] = {s, c.selection, value, tag, result, restore};
        return true;
    }

    /// @return True only after a conditional write. Never record a lock or publish a departed pattern.
    bool commit(const Pending& q, Saved& receipt) {
        namespace shift = platform::synth_shift;
        const Saved& s = q.source;
        const u32 track = s.track_, field = s.field_;
        Cell c{};
        if (!resolve(track, field, &s, q.restore, c) || !c.selection.matches(q.selection)) return false;
        // Recheck at commit in case stock changed M3 during a queued turn.
        // A restore may retire a stored receipt but must not publish to an off filter.
        const bool disabled = c.index >= 16 && c.index < 20 && !filterOn(c.block);
        if (disabled && !q.restore) return false;
        i32 updated = q.value;
        if (c.shift) {
            const u32 entry = field - kFirstShift;
            if (static_cast<u32>(updated) > shift::top(c.shift->choices[entry])) return false;
            // Merge into the latest siblings, materializing defaults for an unmarked row.
            constexpr u32 fields = (1u << (shift::kBits * shift::kPerWord)) - 1;
            const auto merged = shift::with(c.raw, entry, static_cast<u32>(updated), c.shift->defaults);
            updated = static_cast<i32>(merged | (static_cast<u32>(c.raw) & ~fields));
        }
        const u32 revision = q.restore ? 0 : claim(*c.link, s.field_);
        if (!q.restore && !revision) return false;
        *platform::at<volatile i32>(c.block + 0x3864 + c.index * 4) = updated;
        if (q.restore) release(*c.link);
        if (!disabled && s.slot_ == c.selection.slot && !lock_holds(track, c.index)) {
            const i32 current = live(track, c.index);
            auto* a = find(track, c.index);
            if (a && a->block == c.block && a->underlying == c.raw) a->underlying = updated;
            if ((!a || current != a->written) && current == c.raw && current != updated)
                live_set(track, c.index, updated);
        }
        if (!q.restore) {
            receipt = s;
            receipt.revision_ = revision;
            receipt.value_ = q.value;
            receipt.confirmed_ = true;
            receipt.scene_ = static_cast<u8>(c.selection.scene);
            receipt.host_ = static_cast<u8>(c.selection.hostSlot);
            receipt.hostCount_ = static_cast<u8>(c.selection.hostCount);
        }
        return true;
    }

    /// Accept an edit without a write. Only the original controller can surrender a receipt.
    bool keep(u32 token, const Saved& s) {
        Cell c{};
        if (!collecting || !token || token != frame || !s.confirmed_ ||
            !resolve(s.track_, s.field_, &s, true, c)) return false;
        release(*c.link);
        return true;
    }

    /// Stock editor writes supersede any outstanding receipt, even on an edit back.
    void edited(u32 track, u32 index, bool shift = false) {
        if (track >= control::tracks || index >= (shift ? kFields - kFirstShift : kFirstShift) ||
            !project ||
            platform::word(kProjectLoading) || platform::word(OPXY_STOCK(840a0524)) != project) return;
        observeCount(track);
        u32 slot;
        if (selected(track, counts[track], slot))
            release(*linkFor(patterns[track][slot], shift ? kFirstShift + index : index));
    }

    /// A new callback may not use a previous callback's borrowed editor.
    void begin(u32 host) {
        if (!assignments[host]) assignments[host] = next();
        frame = next();
        collecting = true;
    }

    /// @return True if this position was reserved for a guarded edit.
    bool finish(u32 pos) {
        auto& q = pending[pos];
        if (!q.result) return false;
        Saved receipt{};
        const bool applied = commit(q, receipt);
        const Result result = q.result;
        q.result = nullptr;
        result(q.tag, applied, receipt);
        return true;
    }

    /// @return A borrowed editor bound to this control invocation only.
    Editor editor();
};

/// Fixed GUI-side state. No allocation, audio work or persisted undo data.
static EditAccess guards{};

EditAccess::Editor EditAccess::editor() {
    Editor out{};
    if (!collecting || !active()) return out;
    out.frame_ = frame;
    out.filter_ = [](u32 token, u32 track) -> core::Optional<bool> {
        if (!guards.collecting || token != guards.frame || track >= control::tracks || !guards.active())
            return {};
        guards.observeCount(track);
        u32 slot;
        if (!guards.selected(track, guards.counts[track], slot)) return {};
        return core::Optional<bool>{filterOn(guards.first(track) + slot*kPatternBytes)};
    };
    out.muted_ = [](u32 token, u32 track) -> core::Optional<bool> {
        if (!guards.collecting || token != guards.frame || track >= control::tracks || !guards.active()) return {};
        return core::Optional<bool>{muted(track)};
    };
#ifdef OPXY_INSTRUMENT_MAPPING
    out.layout_ = [](u32 token, u32 track, track_control::InstrumentLayout& view) {
        if (!guards.collecting || token != guards.frame || track >= control::tracks || !guards.active()) return false;
        guards.observeCount(track);
        u32 slot;
        if (!guards.selected(track, guards.counts[track], slot)) return false;
        const u32 block = guards.first(track) + slot*kPatternBytes;
        platform::instrumentLayout(track, false, view);
        view.filter = platform::word(block + 0x28);
        return true;
    };
#endif
    out.keep_ = [](u32 token, const Saved& source) { return guards.keep(token, source); };
    out.read_ = [](u32 token, u32 track, u32 field) { return guards.snapshot(token, track, field); };
    out.submit_ = [](u32 token, const Saved& source, i32 value, bool restore, u32 tag, Result result) {
        return guards.submit(token, source, value, restore, tag, result);
    };
    return out;
}
} // namespace opxy::detail

void sdk_control_shift_edited(opxy::u32 track, opxy::u32 entry) {
    opxy::detail::guards.edited(track, entry, true);
}

opxy::track_control::GuardedEdits sdk_control_edits() { return opxy::detail::guards.editor(); }
