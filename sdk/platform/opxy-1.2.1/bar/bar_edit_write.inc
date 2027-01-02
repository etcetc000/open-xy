struct TrackSave {
    opxy::u8 row[120 * 12];
    int rows;
    unsigned limit;
};

struct BarSave {
    TrackSave tracks[8];
    opxy::u32 reserve;
    bool complete;
    void capture(void* project)
    {
        // OS 1.2.1 copies the live project to this buffer in the stock save
        // wrapper. The serialized copy owns no edit banks. Resolve it once,
        // before stock file I/O, using the same live owner for all eight tracks.
        if (reinterpret_cast<opxy::platform::Address>(project) == OPXY_STOCK(85b7e3d4)) {
            project = reinterpret_cast<void*>(opxy::platform::word(OPXY_STOCK(840a0524)));
        }
        reserve = 0;
        complete = false;
        for (unsigned t = 0; t < 8; ++t) {
            TrackSave& item = tracks[t];
            item.rows = barEditSaved(project, item.row, &item.limit, t);
            if (item.rows >= 0) {
                reserve += 96u + 16u * item.rows;
            }
        }
    }
};

void write_track_notes(Writer& w, const TrackSave& state, unsigned track)
{
    if (state.rows < 0) {
        return;
    }
    w.put("    \"open-xy.bar-notes");
    if (track != 3) {
        w.byte('-');
        w.byte(char('1' + track));
    }
    if (state.limit == 1) {
        w.put("\": {\"version\":1,\"row\":\"");
        const char digits[] = "0123456789abcdef";
        if (state.rows) {
            for (u32 i = 0; i < 12; ++i) {
                w.byte(digits[state.row[i] >> 4]);
                w.byte(digits[state.row[i] & 15]);
            }
        }
    } else {
        w.put("\": {\"version\":2,\"notes\":\"");
        const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        // A row is 12 bytes: every group is complete, with no trailing padding.
        for (int i = 0; i < state.rows * 12; i += 3) {
            const u32 packed =
                (u32(state.row[i]) << 16) | (u32(state.row[i + 1]) << 8) | state.row[i + 2];
            for (int shift = 18; shift >= 0; shift -= 6) {
                w.byte(alphabet[(packed >> shift) & 63]);
            }
        }
    }
    w.put("\"},\n");
}

void write_bar_row(Writer& w, const BarSave& state)
{
    for (unsigned t = 0; t < 8; ++t) {
        write_track_notes(w, state.tracks[t], t);
    }
}
