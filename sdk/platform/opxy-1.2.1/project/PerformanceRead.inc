namespace records {
bool matches(const Text& name)
{
    constexpr char prefix[] = "performance.";
    if (name.length < sizeof prefix || name.length >= sizeof pending[0].key) {
        return false;
    }
    for (u32 i = 0; i < sizeof prefix - 1; ++i) {
        if (name.bytes[i] != prefix[i]) {
            return false;
        }
    }
    return true;
}
bool read(Parser& p, const Text& name)
{
    if (p.peek() != '{') {
        return false;
    }
    char key[48] = {};
    for (u32 i = 0; i < name.length; ++i) {
        key[i] = name.bytes[i];
    }
    auto* row = slot(pending, key);
    if (!row || row->seen) {
        return false;
    }
    u32 version = 0;
    bool hasVersion = false, hasData = false;
    const bool whole = p.object([&](const Text& field) {
        if (field.is("version")) {
            if (hasVersion) {
                return false;
            }
            return p.natural(version, hasVersion) && hasVersion && version == 1;
        }
        if (!field.is("data")) {
            return p.skip();
        }
        if (hasData || p.peek() != '"') {
            return false;
        }
        return p.base64(
                   [&](u32 value) {
                       if (row->used < sizeof row->bytes) {
                           row->bytes[row->used] = opxy::u8(value);
                       }
                       ++row->used;
                   },
                   hasData) &&
               hasData;
    });
    row->seen = whole && hasData && hasVersion && row->used && row->used <= sizeof row->bytes;
    return row->seen;
}
} // namespace records
