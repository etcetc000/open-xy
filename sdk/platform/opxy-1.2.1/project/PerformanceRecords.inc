// Each owner receives a distinct section. One capture is reused on all save retries.
// Keep well-formed absent-owner sections within the same four-slot budget.
namespace records {
constexpr u32 budget = 4 * (128 + 344);
struct Entry {
    char key[48];
    opxy::u8 bytes[256];
    u32 used;
    bool seen;
};
Entry live[4], pending[4], writing[4];
bool complete, accepted;
bool same(const char* x, const char* y)
{
    for (u32 n = 0; n < 48; ++n) {
        if (x[n] != y[n]) {
            return false;
        }
        if (!x[n]) {
            return true;
        }
    }
    return false;
}
Entry* slot(Entry (&table)[4], const char* key)
{
    for (auto& row : table) {
        if (row.seen && same(row.key, key)) {
            return &row;
        }
    }
    for (auto& row : table) {
        if (!row.seen) {
            for (u32 n = 0; n < sizeof row.key; ++n) {
                row.key[n] = key[n];
                if (!key[n]) {
                    return &row;
                }
            }
        }
    }
    return nullptr;
}
void begin()
{
    accepted = false;
    for (auto& row : pending) {
        row = {};
    }
}
void finish()
{
    for (unsigned i = 0; i < 4; ++i) {
        live[i] = accepted ? pending[i] : Entry{};
    }
    for (u32 i = 0; i < 4; ++i) {
        const char* key = nullptr;
        auto provider = opxy::platform::performance::projectRecord(i, key);
        if (!provider || !key) {
            break;
        }
        const auto* row = slot(live, key);
        if (auto restore = provider().restore) {
            const u32 n = row && row->seen ? row->used : 0;
            restore(n ? row->bytes : nullptr, n);
        }
    }
}
bool capture()
{
    complete = false;
    for (unsigned i = 0; i < 4; ++i) {
        writing[i] = live[i];
    }
    for (u32 i = 0; i < 4; ++i) {
        const char* key = nullptr;
        auto provider = opxy::platform::performance::projectRecord(i, key);
        if (!provider) {
            break;
        }
        auto* row = key ? slot(writing, key) : nullptr;
        if (!row) {
            return false;
        }
        const auto save = provider().save;
        row->used = 0;
        if (!save || !save(row->bytes, sizeof row->bytes, row->used) ||
            row->used > sizeof row->bytes) {
            return false;
        }
        row->seen = row->used != 0;
    }
    return true;
}
void write(Writer& w)
{
    for (auto& row : writing) {
        if (row.seen) {
            w.put("    \"");
            w.put(row.key);
            w.put("\": {\"version\":1,\"data\":\"");
            w.base64(row.bytes, row.used);
            w.put("\"},\n");
        }
    }
}
} // namespace records
