struct TrackRead {
    int size;
    unsigned limit;
    opxy::u8 bytes[120 * 12];
};
TrackRead edit_tracks[8];
void reset_track_reads()
{
    for (auto& track : edit_tracks) {
        track.size = -1;
    }
}
int section_track(const Text& name)
{
    if (name.is("open-xy.bar-notes")) {
        return 3;
    }
    const char prefix[] = "open-xy.bar-notes-";
    if (name.length != sizeof prefix) {
        return -1;
    }
    for (unsigned i = 0; i < sizeof prefix - 1; ++i) {
        if (name.bytes[i] != prefix[i]) {
            return -1;
        }
    }
    const unsigned t = static_cast<unsigned>(name.bytes[sizeof prefix - 1] - '1');
    return t < 8 && t != 3 ? static_cast<int>(t) : -1;
}
void load_track_reads(void* project)
{
    for (unsigned t = 0; t < 8; ++t) {
        const TrackRead& track = edit_tracks[t];
        if (track.size >= 0) {
            barEditLoaded(project, track.bytes, static_cast<u32>(track.size), track.limit, t);
        }
    }
}
int hex_digit(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}
bool edit_section(Parser& p, bool& ok, TrackRead& track)
{
    track.size = -1;
    ok = false;
    if (p.peek() != '{') {
        return p.skip();
    }
    u32 version = 0;
    bool version_ok = false;
    int size = -1, many_size = -1;
    opxy::u8 single[12] = {};
    const bool read = p.object([&](const Text& k) {
        if (k.is("version")) {
            return p.natural(version, version_ok);
        }
        if (k.is("notes")) {
            many_size = -1;
            if (p.peek() != '"') {
                return p.skip();
            }
            u32 count = 0;
            bool decoded = false;
            const bool read = p.base64(
                [&](u32 byte) {
                    if (count < sizeof track.bytes) {
                        track.bytes[count] = static_cast<opxy::u8>(byte);
                    }
                    ++count;
                },
                decoded);
            if (read && decoded && count <= sizeof track.bytes && count % 12 == 0) {
                many_size = int(count);
            }
            return read;
        }
        if (!k.is("row")) {
            return p.skip();
        }
        size = -1;
        if (p.peek() != '"') {
            return p.skip();
        }
        Text t;
        if (!p.string(t)) {
            return false;
        }
        if (t.length != 0 && t.length != 24) {
            return true;
        }
        for (u32 i = 0; i < t.length / 2; ++i) {
            const int a = hex_digit(t.bytes[2 * i]), b = hex_digit(t.bytes[2 * i + 1]);
            if (a < 0 || b < 0) {
                return true;
            }
            single[i] = static_cast<opxy::u8>(16 * a + b);
        }
        size = t.length / 2;
        return true;
    });
    ok = version_ok && version >= 1;
    if (read && ok && version == 1) {
        if (size == 12) {
            __builtin_memcpy(track.bytes, single, 12);
        }
        track.size = size;
        track.limit = 1;
    } else if (read && ok && version == 2) {
        track.size = many_size;
        track.limit = 120;
    }
    return read;
}
