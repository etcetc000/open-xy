// A loaded block's cut (SharedPool.cpp sdkPoolLoadedMalloc) in a model of stock's allocator (8c048788, 8c048a26): a chunk's
// size stands 4 bytes before its block, with bit 0 for the chunk before it in use and bit 1 for itself; a free chunk's size
// stands after it too. Blocks begin on 32 bytes, and chunks are multiples of 32. The model takes the smallest chunk that
// fits, then the top. After each call every chunk is checked.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>
#include "SharedPool.cpp"

namespace {
const u32 kUnit = 32, kArena = 48u << 20, kFirst = kUnit - 8;  // the first chunk, so that blocks begin on a unit
unsigned char* arena;
u32 top;  // the last free piece, which stock only takes from

u32& at(u32 offset) { return *reinterpret_cast<u32*>(arena + offset); }
u32& head(u32 chunk) { return at(chunk + 4); }
u32 size(u32 chunk) { return head(chunk) & ~7u; }
[[noreturn]] void bad(const char* what, u32 chunk) {
    std::printf("%s at %u, size %u\n", what, chunk, chunk < kArena ? size(chunk) : 0);
    std::exit(1);
}
void check() {
    bool used = true;
    u32 c = kFirst;
    for (; c < top; c += size(c)) {
        if ((c + 8) % kUnit) bad("a block off its boundary", c);
        if (!size(c) || size(c) % kUnit) bad("a size that isn't stock's", c);
        if ((head(c) & 1) != used) bad("a wrong bit for the one before", c);
        const bool now = head(c) & 2;
        if (!now && !used) bad("two free pieces side by side", c);
        if (!now && at(c + size(c)) != size(c)) bad("a free piece without its size after it", c);
        used = now;
    }
    if (c != top || !used || !(head(top) & 1) || top + size(top) != kArena - 8) bad("a wrong top", c);
}
void* take(void*, u32 n) {
    if (n >= 0u - 128) return nullptr;
    const u32 want = n < 27 ? 32 : (n + 35) & ~31u;
    u32 best = 0;
    for (u32 c = kFirst; c < top; c += size(c))
        if (!(head(c) & 2) && size(c) >= want && (!best || size(c) < size(best))) best = c;
    if (best) {
        const u32 rest = size(best) - want;
        if (rest >= 32) {
            head(best) = want | 3;
            head(best + want) = rest | 1;
            at(best + want + rest) = rest;
        } else {
            head(best) |= 2;
            head(best + size(best)) |= 1;
        }
    } else {
        if (want >= size(top)) return nullptr;
        best = top;
        const u32 rest = size(top) - want;
        head(best) = want | 3;
        top += want;
        head(top) = rest | 1;
    }
    return arena + best + 8;
}
void give(void*, void* p) {
    u32 c = static_cast<u32>(static_cast<unsigned char*>(p) - arena) - 8, bytes = size(c);
    if (!(head(c) & 2)) bad("freed twice", c);
    const u32 next = c + bytes;
    if (!(head(c) & 1)) bytes += at(c), c -= at(c);
    if (next == top) {
        bytes += size(top);
        top = c;
        head(top) = bytes | 1;
        return;
    }
    if (head(next) & 2) head(next) &= ~1u;
    else bytes += size(next);
    head(c) = bytes | 1;
    at(c + bytes) = bytes;
}
void start() {
    std::memset(static_cast<void*>(&sdk_pool_state), 0, sizeof sdk_pool_state);
    top = kFirst;
    head(top) = (kArena - 8 - kFirst) | 1;
}
std::vector<u32> shape() {
    std::vector<u32> out;
    for (u32 c = kFirst; c <= top; c += size(c)) out.push_back(head(c));
    return out;
}
unsigned char* block(void* p) {
    check();
    if (p && (static_cast<unsigned char*>(p) - arena) % kUnit) bad("stock gave out an unaligned block", static_cast<u32>(static_cast<unsigned char*>(p) - arena) - 8);
    return static_cast<unsigned char*>(p);
}
void drop(void* p, bool loaded) {
    if (loaded) sdk_pool_state.loadedUsed -= poolBlockBytes(p);
    sdkPoolHFree(arena, p);
    check();
}
// The middle one of three loaded blocks is freed, and stock takes its room.
void reused() {
    start();
    void* const above = sdkPoolLoadedMalloc(arena, 1000);
    void* const middle = sdkPoolLoadedMalloc(arena, 4984);
    void* const below = sdkPoolLoadedMalloc(arena, 300);
    if (!above || !middle || !below) std::exit(2);
    sdkPoolHFree(arena, middle);
    unsigned char* const p = static_cast<unsigned char*>(sdkPoolHMalloc(arena, 900));
    if (p < below || p > above) std::exit(3);
    std::printf("%u\n", static_cast<u32>((p - arena) % kUnit));
}
void any_order() {
    std::mt19937 random(1);
    const auto below = [&](u32 n) { return static_cast<u32>(random() % n); };
    struct Held { unsigned char* p; u32 n; bool loaded; unsigned char mark; };
    u32 cuts = 0, whole = 0;
    for (u32 round = 0; round < 12; ++round) {
        start();
        const std::vector<u32> empty = shape();
        std::vector<Held> held;
        for (u32 i = 0; i < 700; ++i) {
            if (held.size() < 60 && below(5) < 3) {
                const bool loaded = below(2);
                const u32 n = below(4) ? 1 + below(3000) : 1 + below(400000);
                const std::vector<u32> before = shape();
                unsigned char* p = block(loaded ? sdkPoolLoadedMalloc(arena, n) : sdkPoolHMalloc(arena, n));
                if (loaded && p) {
                    ++cuts;
                    drop(p, true);
                    if (shape() != before) bad("the piece isn't whole again", 0);
                    ++whole;
                    p = block(sdkPoolLoadedMalloc(arena, n));
                }
                if (!p) continue;
                if (poolBlockBytes(p) < n + 4) bad("a block too small", static_cast<u32>(p - arena) - 8);
                const unsigned char mark = static_cast<unsigned char>(1 + below(255));
                std::memset(p, mark, n);
                held.push_back({p, n, loaded, mark});
            } else if (!held.empty()) {
                const u32 k = below(static_cast<u32>(held.size()));
                const Held h = held[k];
                held.erase(held.begin() + k);
                for (u32 b = 0; b < h.n; ++b) if (h.p[b] != h.mark) bad("a block written over", static_cast<u32>(h.p - arena) - 8);
                drop(h.p, h.loaded);
            }
        }
        for (const Held& h : held) drop(h.p, h.loaded);
        if (shape() != empty || sdk_pool_state.heapUsed || sdk_pool_state.loadedUsed) bad("something is left", 0);
    }
    if (cuts < 1000 || whole != cuts) bad("too few cuts", cuts);
    std::puts("ok");
}
} // namespace

opxy::platform::Address opxy::platform::host_stock_address(Address address) {
    if (address == 0x8c048788) return reinterpret_cast<Address>(&take);
    if (address == 0x8c048a26) return reinterpret_cast<Address>(&give);
    std::abort();
}
extern "C" {  // startup's and the converter's, which this doesn't call
void* sdkPoolCMallocStock(u32, u32) { std::abort(); }
void sdkPoolCFreeStock(u32, void*) { std::abort(); }
void* sdkPoolCReallocStock(u32, void*, u32) { std::abort(); }
int sdkPoolConvertStock(void*, u32, u32, void*) { std::abort(); }
}
int main(int, char** arguments) {
    const Address align = 1 << 16;
    void* const memory = std::malloc(kArena + align);  // aligned here: not every host's library has aligned_alloc
    arena = reinterpret_cast<unsigned char*>((reinterpret_cast<Address>(memory) + align - 1) & ~(align - 1));
    host_heap = {nullptr, arena};
    host_pool_end = arena + kArena;
    if (!std::strcmp(arguments[1], "reused")) reused();
    else any_order();
    std::free(memory);
}
