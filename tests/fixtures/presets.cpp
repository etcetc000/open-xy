// Host checks for the preset-scan hooks (Presets.cpp) with the stock type reader,
// the installed-engine check and the folder walk's own calls standing in.
#include <Presets.cpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using opxy::platform::Address;

static const char* next_type = "";
static char heap[64];
static int asked = 0;

// The stock reader: the preset's "type", inline below 16 characters, else on the heap.
static void read_type(StockString* out, const StockString*) {
    const unsigned length = static_cast<unsigned>(std::strlen(next_type));
    std::memset(out, 0, sizeof(*out));
    if (length < 16) {
        std::memcpy(out->text, next_type, length + 1);
        out->capacity = 15;
    } else {
        std::memcpy(heap, next_type, length + 1);
        char* storage = heap;
        std::memcpy(out->text, &storage, sizeof(storage));
        out->capacity = 63;
    }
    out->length = length;
}

static const char* text(const StockString* s) {
    if (s->capacity < 16) return s->text;
    char* storage;
    std::memcpy(&storage, s->text, sizeof(storage));
    return storage;
}

extern "C" int sdk_loader_preset_type(StockString*, const StockString*) __asm__("sdk_loader_preset_type");
int sdk_loader_preset_type(StockString*, const StockString*) { return 0; }

extern "C" int sdk_engine_installed(const void* name) {
    ++asked;
    const char* type = text(static_cast<const StockString*>(name));
    return !std::strcmp(type, "prism") || !std::strcmp(type, "karplus");
}

// The folder walk: what it did, one letter each: w walked by stock, l looked up, p handed on, f a path freed.
static char did[16];
static const char* patch_at = nullptr;   // the one file that exists
static char joined[128];
static void note(char c) { did[std::strlen(did) + 1] = 0; did[std::strlen(did)] = c; }
static StockString string(const char* value) {
    StockString s = {};
    s.length = static_cast<unsigned>(std::strlen(value));
    s.capacity = 15;
    if (s.length < 16) { std::memcpy(s.text, value, s.length + 1); return s; }
    s.capacity = 127;
    std::memcpy(s.text, &value, sizeof(value));
    return s;
}
static void join(StockString* out, const StockString* folder, const StockString* name) {
    std::snprintf(joined, sizeof(joined), "%s/%s", text(folder), text(name));
    *out = string(joined);
}
static unsigned exists(const char* path) { note('l'); return patch_at && !std::strcmp(path, patch_at); }
static void destroy(void*, StockString* begin, StockString* end) { note(end == begin + 1 ? 'f' : '?'); }
static int list;
static void presets_found(void* own, const StockString* path, const Names* folders, const Names* files) {
    note(own == &list && preset_folder(path) && folders->begin == folders->end && files->end == files->begin + 1 &&
         !std::strcmp(text(files->begin), "patch.json") ? 'p' : '?');
}
static void walk(void* own, const StockString*, Address, unsigned before) { note(own == &list && before == 1 ? 'w' : '?'); }

Address opxy::platform::host_stock_address(Address address) {
    if (address == 0x8d4eead6) return reinterpret_cast<Address>(&read_type);
    if (address == 0x8c0421fa) return reinterpret_cast<Address>(&join);
    if (address == 0x8c040c24) return reinterpret_cast<Address>(&exists);
    if (address == 0x8c04232c) return reinterpret_cast<Address>(&destroy);
    if (address == 0x8c042934) return reinterpret_cast<Address>(&walk);
    if (address == 0x8d4ea9fc) return reinterpret_cast<Address>(&presets_found);
    std::abort();
}

static void check(bool ok, const char* what) {
    if (!ok) { std::printf("FAIL %s\n", what); std::exit(1); }
}

static StockString scan(const char* type, u32 flags) {
    next_type = type;
    StockString out, path = {};
    sdk_preset_type(&out, &path, flags);
    return out;
}

static const char* walked(const char* path, Address found, const char* patch = nullptr) {
    did[0] = 0;
    patch_at = patch;
    const StockString folder = string(path);
    sdk_walk_folder(&list, &folder, found, 1);
    return did;
}

static void check_walk() {
    const Address presets = 0x8d4ea9fc;
    const char kBass[] = "content/dlc/dc/presets/bass/low.preset";
    check(!*walked("content/dlc/dc", 0x8d5b92c6) && !*walked("content/dlc/dc", 0x8d4e97a0),
          "a list of pack names goes into no pack");
    check(!std::strcmp(walked(kBass, presets, "content/dlc/dc/presets/bass/low.preset/patch.json"), "lfp"),
          "a preset folder is handed on with its patch.json, unlisted");
    check(!std::strcmp(walked(kBass, presets), "lf"), "one without a patch.json is no preset");
    check(!std::strcmp(walked("a.preset", presets, "a.preset/patch.json"), "lfp"), "a short path is read in place");
    check(!std::strcmp(walked("content/dlc/dc/presets/bass", presets), "w") && !std::strcmp(walked("preset", presets), "w") &&
              !std::strcmp(walked("a.presets", presets), "w"),
          "any other folder is listed");
    check(!std::strcmp(walked(kBass, 0x8d4e3018), "w"), "every other walk lists preset folders too");
}

int main() {
    check_walk();
    StockString s = scan("prism", 1);
    check(s.length == 5 && !std::strcmp(s.text, "prism"), "a stock engine's factory preset stays listed");
    s = scan("karplus", 3);
    check(s.length == 7, "an installed machine's factory preset stays listed");
    s = scan("fm2op", 1);
    check(s.length == 0 && s.text[0] == 0 && s.capacity == 15, "a removed machine's factory preset is hidden");
    asked = 0;
    s = scan("fm2op", 0);
    check(s.length == 5 && !asked, "user presets are never hidden or checked");
    s = scan("", 1);
    check(s.length == 0 && !asked, "an untyped preset stays as stock leaves it");
    s = scan("averyveryverylongname", 1);
    check(s.length == 0 && heap[0] == 0 && s.capacity == 63 && text(&s) == heap,
          "a hidden heap name keeps its storage for stock to free");
    std::puts("presets ok");
    return 0;
}
