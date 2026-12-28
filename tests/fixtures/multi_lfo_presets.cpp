// Drive both stock preset calls through the ABI with a borrowed JSON string.
#include <MultiLfo.hpp>
#include <Stock.hpp>
#include <cstring>
namespace opxy { namespace platform { namespace multi_lfo {
#include <MultiLfoPresets.hpp>
}}}
using namespace opxy;
using namespace opxy::platform;
namespace ml = opxy::platform::multi_lfo;
namespace {
unsigned char preset[64], reference[ml::track_bytes], restored[ml::track_bytes];
char copy[ml::track_bytes * 2 + 2];
const char* borrowed;
bool present, stringType, plain;
u32 disposed;
int original;
u32 track(unsigned char* p) { return p == preset ? 4 : 99; }
u32 member(void* root, const char* name) {
    return root == preset + 8 && !std::strcmp(name, "open-xy.lfo-v1") && present;
}
void* field(void* root, const char* name) {
    if (root != preset + 8) __builtin_trap();
    if (!std::strcmp(name, "type")) return &original;
    if (std::strcmp(name, "open-xy.lfo-v1")) __builtin_trap();
    return &borrowed;
}
void construct(void* value, const char* text) { std::memcpy(value, &text, sizeof text); }
void* assign(void* target, const void* value) {
    const char* text;
    std::memcpy(&text, value, sizeof text);
    if (target != &borrowed || std::strlen(text) != sizeof copy - 2) __builtin_trap();
    std::strcpy(copy, text);
    borrowed = copy;
    present = stringType = true;
    return target;
}
void dispose(void*) { ++disposed; }
u32 isText(void* value) { return value == &borrowed && stringType; }
}
Address opxy::platform::host_stock_address(Address id) {
    switch (id) {
    case 0x8d4e22d4: return reinterpret_cast<Address>(&track);
    case 0x8c054d48: return reinterpret_cast<Address>(&member);
    case 0x8c05589c: return reinterpret_cast<Address>(&field);
    case 0x8c053f30: return reinterpret_cast<Address>(&construct);
    case 0x8c054098: return reinterpret_cast<Address>(&assign);
    case 0x8c053fc0: return reinterpret_cast<Address>(&dispose);
    case 0x8c05358c: return reinterpret_cast<Address>(&isText);
    default: __builtin_trap();
    }
}
void ml::exportSound(u32 t, unsigned char* row) {
    if (t != 4) __builtin_trap();
    std::memcpy(row, reference, sizeof reference);
}
void ml::importSound(u32 t, const unsigned char* row) {
    if (t != 4) __builtin_trap();
    plain = !row;
    if (row) std::memcpy(restored, row, sizeof restored);
}
int main() {
    for (u32 i = 0; i < sizeof reference; ++i) reference[i] = static_cast<unsigned char>(i * 79);
    if (ml::sdkLfoImport(preset) != 4 || !plain) return 1;
    if (ml::sdkLfoExport(preset + 8, "type", 4) != &original || disposed != 1) return 2;
    if (ml::sdkLfoImport(preset) != 4 || plain || std::memcmp(reference, restored, sizeof restored)) return 3;
    stringType = false;
    if (ml::sdkLfoImport(preset) != 4 || !plain) return 4;
    stringType = true;
    copy[sizeof copy - 2] = '0';
    if (ml::sdkLfoImport(preset) != 4 || !plain) return 5;
    borrowed = "a";
    if (ml::sdkLfoImport(preset) != 4 || !plain) return 6;
    borrowed = nullptr;
    return ml::sdkLfoImport(preset) == 4 && plain ? 0 : 7;
}
