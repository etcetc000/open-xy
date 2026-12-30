// Drive both stock preset calls through the ABI with a borrowed JSON string.
#include <MultiLfo.hpp>
#include <Stock.hpp>
#include <cstring>
#include <MultiLfoPresets.cpp>
#include "multi_lfo_switch.hpp"
using namespace opxy;
using namespace opxy::platform;
namespace ml = opxy::platform::multi_lfo;
namespace {
unsigned char preset[64], reference[ml::track_bytes], restored[ml::track_bytes];
char copy[ml::track_bytes * 2 + 2];
char maskCopy[2];
const char* borrowed;
const char* mask;
bool present, stringType, plain;
bool maskString;
u32 exporting, imported;
u32 disposed;
int original;
u32 track(unsigned char* p) { return p == preset ? 4 : 99; }
u32 member(void* root, const char* name) {
    if (root != preset + 8) __builtin_trap();
    if (!std::strcmp(name, "open-xy.lfo-assigned-v1")) return mask != nullptr;
    return !std::strcmp(name, "open-xy.lfo-v1") && present;
}
void* field(void* root, const char* name) {
    if (root != preset + 8) __builtin_trap();
    if (!std::strcmp(name, "type")) return &original;
    if (!std::strcmp(name, "open-xy.lfo-assigned-v1")) return &mask;
    if (std::strcmp(name, "open-xy.lfo-v1")) __builtin_trap();
    return &borrowed;
}
void construct(void* value, const char* text) { std::memcpy(value, &text, sizeof text); }
void* assign(void* target, const void* value) {
    const char* text;
    std::memcpy(&text, value, sizeof text);
    if (target == &mask) {
        if (std::strlen(text) != 1) __builtin_trap();
        std::strcpy(maskCopy, text);
        mask = maskCopy;
        maskString = true;
        return target;
    }
    if (target != &borrowed || std::strlen(text) != sizeof copy - 2) __builtin_trap();
    std::strcpy(copy, text);
    borrowed = copy;
    present = stringType = true;
    return target;
}
void dispose(void*) { ++disposed; }
u32 isText(void* value) { return value == &mask ? maskString : value == &borrowed && stringType; }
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
u32 ml::exportSound(u32 t, unsigned char* row) {
    if (t != 4) __builtin_trap();
    std::memcpy(row, reference, sizeof reference);
    return exporting;
}
void ml::importSound(u32 t, const unsigned char* row, u32 assigned) {
    if (t != 4) __builtin_trap();
    imported = assigned;
    plain = !row;
    if (row) std::memcpy(restored, row, sizeof restored);
}
int main() {
    for (u32 i = 0; i < sizeof reference; ++i) reference[i] = static_cast<unsigned char>(i * 79);
    if (ml::sdkLfoImport(preset) != 4 || !plain) return 1;
    if (ml::sdkLfoExport(preset + 8, "type", 4) != &original || disposed != 1) return 2;
    if (ml::sdkLfoImport(preset) != 4 || plain || mask || imported ||
        std::memcmp(reference, restored, sizeof restored)) return 3;
    char legacy[sizeof copy];
    std::memcpy(legacy, copy, sizeof copy);
    // All four bits, then clear the last assignment on the same JSON object.
    for (u32 i = 1; i <= 16; ++i) {
        exporting = i % 16;
        if (ml::sdkLfoExport(preset + 8, "type", 4) != &original || disposed != 1 + 2 * i ||
            !mask || mask[0] != "0123456789abcdef"[exporting] || mask[1] ||
            std::memcmp(copy, legacy, sizeof copy)) return 8;
        if (ml::sdkLfoImport(preset) != 4 || plain || imported != exporting ||
            std::memcmp(reference, restored, sizeof restored)) return 9;
    }
    const char* malformed[] = {"", "00", "1f", "F", "g", "-1", nullptr};
    for (auto bad : malformed) {
        mask = bad;
        if (ml::sdkLfoImport(preset) != 4 || plain || imported ||
            std::memcmp(reference, restored, sizeof restored)) return 10;
    }
    mask = "f";
    maskString = false;
    if (ml::sdkLfoImport(preset) != 4 || plain || imported) return 11;
    maskString = true;
    present = false;
    if (ml::sdkLfoImport(preset) != 4 || !plain || imported) return 12;
    present = true;
    stringType = false;
    if (ml::sdkLfoImport(preset) != 4 || !plain) return 4;
    stringType = true;
    copy[sizeof copy - 2] = '0';
    if (ml::sdkLfoImport(preset) != 4 || !plain || imported) return 5;
    borrowed = "a";
    if (ml::sdkLfoImport(preset) != 4 || !plain) return 6;
    borrowed = nullptr;
    return ml::sdkLfoImport(preset) == 4 && plain ? 0 : 7;
}
