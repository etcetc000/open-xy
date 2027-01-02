/// @file
/// @brief One synchronous pair per opted-in AUX GUI callback. No retained machine buffers.
namespace opxy::detail {
extern u32 controllerDestination;
// The project reader registers at most one deferred delivery callback.
// Only the GUI owns it. A new read, reset or checkpoint revokes it.
void (*finishProjectRead)(const platform::ControlMachine&);
// Only a delivered companion for this machine can authorize a delayed swap.
// The project loader supplies controllerDestination separately after the read.
const platform::ControlMachine* deliveredController;
u32 deliveredGeneration;
// The single GUI processor runs a file task and the GUI event task. Only
// the former publishes a completed named save. Only the latter queues
// a stock workspace update. Never enter the writer from a save callback.
struct WorkspaceRequest {
    u32 project, generation, attempts;
    volatile u32 pending;

    void cancel() { pending = 0; }

    bool active() const {
        return !platform::word(kProjectLoading) && project &&
               project == platform::word(OPXY_STOCK(840a0524)) &&
               generation == platform::word(OPXY_STOCK(840a0538));
    }

    void request(u32 buffer, u32 gen) {
        cancel();
        project = buffer;
        generation = gen;
        attempts = 0;
        __asm__ volatile("" ::: "memory");
        pending = 1;
    }

    void tick() {
        if (!pending) return;
        __asm__ volatile("" ::: "memory");
        if (!active()) { cancel(); return; }
        // Stock workspace job, same queue and fixed OS-owned path as the
        // normal autosave task. Zero means accepted. No controller path.
        if (attempts && ++attempts % 16u) return;
        if (!attempts) attempts = 1;
        const u32 result = platform::stock<u32(const char*)>(OPXY_STOCK(8d4df89c))(
            platform::at<const char>(OPXY_STOCK(840a7584)));
        if (!result || attempts >= 48u) cancel();
    }
};
static WorkspaceRequest workspaceRequest{};
void requestControllerWorkspace(u32 buffer, u32 generation) {
    workspaceRequest.request(buffer, generation);
}
void cancelControllerWorkspace() { workspaceRequest.cancel(); }
struct StorageAccess {
    using Service = track_control::PresetStorage;
    using Result = track_control::PresetResult;
    using Pair = track_control::PresetPair;
    using Intent = track_control::PresetIntent;
    using Key = track_control::PresetKey;
    using Selection = track_control::ProjectSelection;
    using Row = track_control::ProjectRow;
    using Buffer = core::Span<u8>;
    using Data = core::Span<const u8>;
    struct Stamp {
        u32 bytes, digest;
    };
    struct Assignment {
        u32 epoch, project, lifetime, generation;
        bool awaitingSwap;
    };
    Assignment hostsByTrack[control::all_tracks];
    u32 serial, token, capacity;
    bool scanned, prepared;
    char path[2][36];
    Stamp before[2];

    // A withdrawn AUX slot loses all access immediately. Keep its identity
    // only until a new project or a different physical buffer replaces it.
    void withdraw(u32 t) {
        hostsByTrack[t].epoch = 0;
    }
    void pause() {
        token = 0;
        for (u32 t = 0; t < control::all_tracks; ++t) withdraw(t);
    }
    void forget() {
        cancelControllerWorkspace();
        controllerDestination = 0;
        finishProjectRead = nullptr;
        deliveredController = nullptr;
        token = 0;
        for (auto& host : hostsByTrack) host = {};
    }

    /// Issue no access on counter exhaustion. Discard tokens on every return.
    void begin(u32 t, const platform::ControlMachine& m) {
        token = 0;
        if (!platform::residentPrefix(m) || t < control::tracks || !m.unique || !(m.aux & (1u << t)) ||
            serial == 0xffffffffu || platform::word(kProjectLoading)) return;
        const u32 project = platform::word(OPXY_STOCK(840a0524));
        if (!project || (controllerDestination && project != controllerDestination)) return;
        // owner(t) has revalidated readiness and unique AUX ownership.
        // Deliver before the first tick can initialize empty banks from S.
        if (finishProjectRead) finishProjectRead(m);
        token = ++serial;
        auto& host = hostsByTrack[t];
        const u32 generation = platform::word(OPXY_STOCK(840a0538));
        if (host.project != project) {
            // A successful read can publish the destination before stock
            // advances its generation. Arm once only in that ordering.
            const bool early = controllerDestination == project && deliveredController == &m &&
                               deliveredGeneration == generation;
            host = {token, project, token, generation, early};
        } else if (host.generation != generation) {
            const bool published = host.awaitingSwap && generation - host.generation == 1u;
            // Regardless of continuity the old assignment is dead. Only the
            // project lifetime can cross the authenticated one-step swap.
            host = {token, project, published ? host.lifetime : token, generation, false};
        } else if (!host.epoch) host.epoch = token;
        deliveredController = nullptr;
        controllerDestination = 0;
        scanned = prepared = false;
    }

    /// The physical pattern index survives project moves. A physical address does not.
    static bool pattern(u32 project, u32 track, u32& number, u32& block) {
        constexpr u32 stride = 0x53f4;
        const u32 start = project + 0xd7c + track * 0x53f44;
        const u32 count = platform::word(start + 16 * stride);
        block = platform::stock<u32(u32)>(OPXY_STOCK(8d587708))(track);
        if (!block || count > 16) return false;
        for (number = 0; number < (count ? count : 1); ++number)
            if (start + number * stride == block) return true;
        return false;
    }

    static Row schema(u32 engine) {
        Row row{};
        row.engine = engine;
        for (u32 n = 0; n < sdk_synth_control_count; ++n) {
            const auto& m = sdk_synth_controls[n];
            if (m.effect || m.engine() != engine || !m.synth_shift || m.ready() != 1) continue;
            const auto& s = *m.synth_shift;
            row.count = s.count < 8 ? s.count : 8;
            for (u32 i = 0; i < 8; ++i) {
                row.choices[i] = i < row.count ? s.choices[i] : 1;
                row.defaults[i] = i < row.count ? s.defaults[i] : 0;
            }
            break;
        }
        return row;
    }

    bool bound(const Selection& p) const {
        const u32 t = p.host_;
        if (t < control::tracks || t >= control::all_tracks || !p.assignment_ ||
            platform::word(kProjectLoading)) return false;
        const auto& host = hostsByTrack[t];
        return host.epoch == p.assignment_ && platform::word(OPXY_STOCK(840a0524)) == host.project &&
               platform::word(OPXY_STOCK(840a0538)) == p.generation_ &&
               platform::byte(host.project + 6) == p.scene && hosts[t] && owner(t) == hosts[t];
    }

    /// No filesystem work. Reusable from the project writer on the GUI thread.
    bool current(const Selection& p) const {
        if (!bound(p)) return false;
        const u32 project = hostsByTrack[p.host_].project;
        u32 slot, block;
        if (!pattern(project, p.host_, slot, block) || slot != p.hostPattern) return false;
        for (u32 t = 0; t < control::tracks; ++t) {
            if (!pattern(project, t, slot, block) || slot != p.patterns[t] ||
                platform::word(block + 0x28) != p.filters[t]) return false;
            const auto a = schema(platform::word(block + 0x18));
            const auto& b = p.rows[t];
            if (a.engine != b.engine || a.count != b.count) return false;
            for (u32 i = 0; i < 8; ++i)
                if (a.choices[i] != b.choices[i] || a.defaults[i] != b.defaults[i]) return false;
        }
        return bound(p);
    }

    bool capture(u32 id, Selection& p) const {
        if (!id || id != token || !input.read_stored || platform::word(kProjectLoading)) return false;
        p = {};
        const auto& host = hostsByTrack[input.track];
        if (!host.epoch || platform::word(OPXY_STOCK(840a0524)) != host.project) return false;
        p.host_ = input.track;
        p.assignment_ = host.epoch;
        p.lifetime_ = host.lifetime;
        p.generation_ = platform::word(OPXY_STOCK(840a0538));
        p.scene = platform::byte(host.project + 6);
        u32 block;
        if (!bound(p) || !pattern(host.project, p.host_, p.hostPattern, block)) return false;
        for (u32 t = 0; t < control::tracks; ++t) {
            if (!pattern(host.project, t, p.patterns[t], block)) return false;
            p.filters[t] = platform::word(block + 0x28);
            p.rows[t] = schema(platform::word(block + 0x18));
        }
        return current(p);
    }

    bool allowed(u32 id, const Selection& p) const {
        return id && token == id && input.read_stored && input.track == p.host_ && !input.muted &&
               current(p) && !muted(p.host_);
    }

    /// Fixed grammar keeps a slot inside its registered namespace even on a case-insensitive volume.
    static bool letter(char c) { return c >= 'a' && c <= 'z'; }
    bool paths(const Key& key) {
        const auto& m = *hosts[input.track];
        const auto prefix = platform::residentPrefix(m);
        if (key.slot >= 99 || key.bank[2] || key.extension[3] || !m.name ||
            !prefix || prefix > 15) return false;
        for (u32 i = 0; i < 2; ++i) if (!letter(key.bank[i])) return false;
        for (u32 i = 0; i < 3; ++i) if (!letter(key.extension[i])) return false;
        for (u32 j = 0; j < sdk_control_machine_count; ++j) {
            const auto& other = sdk_control_machines[j];
            if (&other == &m || platform::residentPrefix(other) != prefix || !other.name) continue;
            u32 i = 0;
            while (i < prefix && m.name[i] && other.name[i] == m.name[i]) ++i;
            if (i == prefix) return false;
        }
        for (u32 copy = 0; copy < 2; ++copy) {
            auto* out = path[copy];
            for (char c : "/fat32/") if (c) *out++ = c;
            for (u32 i = 0; i < prefix; ++i) {
                const char c = m.name[i];
                if (!letter(c) && !(c >= '0' && c <= '9') && c != '_') return false;
                *out++ = c;
            }
            *out++ = '-';
            for (u32 i = 0; i < 2; ++i) *out++ = key.bank[i];
            *out++ = '-';
            *out++ = static_cast<char>('0' + (key.slot + 1) / 10);
            *out++ = static_cast<char>('0' + (key.slot + 1) % 10);
            *out++ = static_cast<char>('a' + copy);
            *out++ = '.';
            for (char c : key.extension) *out++ = c;
        }
        return true;
    }

    // Same stock file operations as ProjectFiles.hpp. Check close errors as well as counts.
    static void* open(const char* name, const char* mode) {
        return platform::stock<void*(const char*, const char*)>(OPXY_STOCK(8fed0348))(name, mode);
    }
    static bool closed(void* f) { return platform::stock<int(void*)>(OPXY_STOCK(8fed00ae))(f) == 0; }
    static u32 read(void* f, u8* dst, u32 n) {
        return platform::stock<u32(void*, u32, u32, void*)>(OPXY_STOCK(8fed05bc))(dst, 1, n, f);
    }
    static u32 hash(u32 h, const u8* data, u32 n) {
        for (u32 i = 0; i < n; ++i) h = (h ^ data[i]) * 16777619u;
        return h;
    }

    /// Only prepare may create a file. Never infer empty from an open failure.
    Result fetch(u32 copy, Buffer dst, bool prepare) {
        void* f = open(path[copy], "rb");
        if (!f) {
            if (!prepare) return Result::Unavailable;
            f = open(path[copy], "ab");
            if (!f || !closed(f)) return Result::IoError;
            f = open(path[copy], "rb");
            if (!f) return Result::IoError;
        }
        const u32 n = read(f, dst.data(), capacity);
        u8 extra;
        const bool tail = read(f, &extra, 1) != 0;
        if (!closed(f) || n > capacity) return Result::IoError;
        if (tail) return Result::TooLarge;
        before[copy] = {n, hash(2166136261u, dst.data(), n)};
        return Result::Ok;
    }

    Pair scan(u32 id, const Selection& p, Key key, Buffer a, Buffer b, Intent intent) {
        if (!allowed(id, p)) return {Result::Expired, {}, {}};
        if (scanned) return {Result::Busy, {}, {}};
        scanned = true;
        const auto x = reinterpret_cast<__UINTPTR_TYPE__>(a.data());
        const auto y = reinterpret_cast<__UINTPTR_TYPE__>(b.data());
        if (!a.data() || !b.data() || !a.size() || a.size() != b.size() || a.size() > Service::kLimit ||
            (x < y ? y - x : x - y) < a.size() || !paths(key) ||
            (intent != Intent::Prepare && intent != Intent::Read)) return {Result::Invalid, {}, {}};
        capacity = static_cast<u32>(a.size());
        Pair result{};
        for (u32 i = 0; i < 2; ++i) {
            const auto r = fetch(i, i ? b : a, intent == Intent::Prepare);
            if (!allowed(id, p)) return {Result::Expired, {}, {}};
            result.copies[i] = r;
            if (r == Result::Ok) result.bytes[i] = before[i].bytes;
            else if (intent == Intent::Prepare) return {r, {}, {}};
        }
        prepared = intent == Intent::Prepare;
        return result;
    }

    /// Reopen both files before replacing one. Check the write byte for byte after close.
    Result check(u32 copy, Data expected = {}) const {
        void* f = open(path[copy], "rb");
        if (!f) return Result::IoError;
        const u32 size = expected.empty() ? before[copy].bytes : static_cast<u32>(expected.size());
        u32 digest = 2166136261u;
        u8 chunk[256];
        bool same = true;
        for (u32 at = 0; at < size && same; at += sizeof chunk) {
            const u32 n = size - at < sizeof chunk ? size - at : sizeof chunk;
            same = read(f, chunk, n) == n;
            if (!same) break;
            if (expected.empty()) digest = hash(digest, chunk, n);
            else for (u32 i = 0; i < n; ++i) if (chunk[i] != expected[at + i]) same = false;
        }
        if (same && read(f, chunk, 1)) same = false;
        if (!closed(f)) return Result::IoError;
        if (expected.empty()) return same && digest == before[copy].digest ? Result::Ok : Result::Changed;
        return same ? Result::Ok : Result::VerifyFailed;
    }

    Result write(u32 id, const Selection& p, u32 copy, Data data) {
        if (!allowed(id, p)) return Result::Expired;
        if (!prepared) return Result::Busy;
        prepared = false;
        if (copy > 1 || !data.data() || !data.size() || data.size() > capacity) return Result::Invalid;
        for (u32 i = 0; i < 2; ++i) {
            const auto r = check(i);
            if (r != Result::Ok) return r;
        }
        if (!allowed(id, p)) return Result::Expired;
        void* f = open(path[copy], before[copy].bytes ? "wb" : "ab");
        if (!f) return Result::IoError;
        const u32 n = static_cast<u32>(data.size());
        // Call the typed expression directly. Blackfin GCC drops longcall through auto.
        const bool complete =
            platform::stock<u32(const void*, u32, u32, void*)>(OPXY_STOCK(8fed0780))(data.data(), 1, n, f) == n;
        if (!closed(f) || !complete) return Result::IoError;
        const auto result = check(copy, data);
        return allowed(id, p) ? result : Result::Expired;
    }
    Service view() const;
};

static StorageAccess storage{};
StorageAccess::Service StorageAccess::view() const {
    Service out{};
    if (!token) return out;
    out.token_ = token;
    out.capture_ = [](u32 id, Selection& p) {
        if (!storage.capture(id, p)) return false;
        p.check_ = [](const Selection& saved) { return storage.current(saved); };
        return true;
    };
    out.scan_ = [](u32 id, const Selection& p, Key key, Buffer a, Buffer b, Intent intent) {
        return storage.scan(id, p, key, a, b, intent);
    };
    out.write_ = [](u32 id, const Selection& p, u32 copy, Data data) {
        return storage.write(id, p, copy, data);
    };
    return out;
}
} // namespace opxy::detail

opxy::track_control::PresetStorage sdk_control_presets() {
    return opxy::detail::storage.view();
}
