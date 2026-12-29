/// @file
/// Stock JSON boundary. The ordinary LFO object stays intact for older readers.
#include "MultiLfo.hpp"
#include "Stock.hpp"

namespace opxy {
namespace platform {
namespace multi_lfo {

namespace {
/// Additional optional ASCII string, named independently of stock controls.
constexpr char kProperty[] = "open-xy.lfo-v1";
/// Hex digits used in the companion row embedded in a preset.
constexpr char kDigits[] = "0123456789abcdef";
/// @param c Next ASCII character.
/// @return Nibble or 16 if invalid.
u32 nibble(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return 16;
}
/// @param text Value returned by the stock JSON string reader.
/// @param row Output with room for track_bytes bytes.
/// @return True only for the exact row length.
bool presetRow(const char* text, unsigned char* row)
{
    if (!text) {
        return false;
    }
    for (u32 i = 0; i < track_bytes; ++i) {
        const u32 high = nibble(*text++);
        if (high > 15) {
            return false;
        }
        const u32 low = nibble(*text++);
        if (low > 15) {
            return false;
        }
        row[i] = static_cast<unsigned char>((high << 4) | low);
    }
    return !*text;
}
/// @param object The preset's root JSON value.
/// @param name Property to read or create.
/// @return Borrowed property.
void* property(void* object, const char* name)
{
    return stock<void*(void*, const char*)>(OPXY_STOCK(8c05589c))(object, name);
}
} // namespace

extern "C" void* sdkLfoExport(void*, const char*, u32) __asm__("sdk_lfo_export");
/// Stock is about to set the type property. Its R5 holds the source track.
/// @param object Initialized root JSON value.
/// @param name Original type property.
/// @param track Stock track index.
/// @return Original type property reference.
extern "C" void* sdkLfoExport(void* object, const char* name, u32 track)
{
    if (enabled() && object && track < tracks) {
        unsigned char row[track_bytes] = {};
        {
            const Turn turn(Turn::Short);
            if (!turn) {
                return property(object, name); // a plain preset, rather than one that clears LFOs
            }
            exportSound(track, row);
        }
        char text[track_bytes * 2 + 1];
        for (u32 i = 0; i < track_bytes; ++i) {
            text[static_cast<__SIZE_TYPE__>(i) * 2] = kDigits[row[i] >> 4];
            text[2 * i + 1] = kDigits[row[i] & 15];
        }
        text[sizeof(text) - 1] = 0;
        // The writer constructs a temporary JSON string, assigns it, then
        // releases it. No pointer to the text survives the call.
        u32 value[4] = {};
        void* field = property(object, kProperty);
        stock<void(void*, const char*)>(OPXY_STOCK(8c053f30))(value, text);
        stock<void*(void*, const void*)>(OPXY_STOCK(8c054098))(field, value);
        stock<void(void*)>(OPXY_STOCK(8c053fc0))(value);
    }
    return property(object, name);
}

extern "C" u32 sdkLfoImport(unsigned char*) __asm__("sdk_lfo_import");
/// Read only a preset stock is actually applying, after audition ticket checks.
/// @param preset Stock preset including its original JSON object.
/// @return Track returned by the displaced getter.
extern "C" u32 sdkLfoImport(unsigned char* preset)
{
    const u32 track = stock<u32(unsigned char*)>(OPXY_STOCK(8d4e22d4))(preset);
    if (enabled() && track < tracks) {
        void* object = preset + 8;
        unsigned char row[track_bytes];
        bool ok = false;
        if (stock<u32(void*, const char*)>(OPXY_STOCK(8c054d48))(object, kProperty)) {
            void* value = property(object, kProperty);
            if (value && stock<u32(void*)>(OPXY_STOCK(8c05358c))(value)) {
                // Json::Value type 4 stores the NUL-terminated string in its first word.
                ok = presetRow(*static_cast<const char* const*>(value), row);
            }
        }
        const Turn turn(Turn::Short);
        if (turn) {
            importSound(track, ok ? row : nullptr);
        }
    }
    return track;
}

} // namespace multi_lfo
} // namespace platform
} // namespace opxy
