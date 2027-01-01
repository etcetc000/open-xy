#include <opxy/types.hpp>

#include <cstdlib>
#include <cstring>
using opxy::u32;
using u8 = unsigned char;
constexpr u32 kTicksPerSecond = 1000;
u32 now;
u32 sdk_voice_ticks()
{
    return now;
}
bool job_posted;
void boardSend(const u8*, u32);
void* heapKeep(u32 n)
{
    return std::calloc(1, n);
}
struct File {
    u8 data[500000];
    u32 pos;
    bool closed, published;
} file;
void makeFolder(const char*)
{
}
u32 listing;
void* folderOpen(const char*)
{
    listing = 0;
    return &file;
}
const char* folderNext(void*)
{
    static const char* names[] = {"take0001", "take0003",  "TAKE0004",
                                  "take0005", "take0006x", nullptr};
    return names[listing++];
}
void folderClose(void*)
{
}
bool fileExists(const char*)
{
    return false;
}
bool truncateRead, removed, deny;
u32 attempts;
bool fileUnlink(const char* path)
{
    if (std::strcmp(path, "/fat32/album/take0004/mix.wav") || !file.closed) {
        std::abort();
    }
    ++attempts;
    return removed = !deny;
}
File corrupt;
File* fileOpen(const char* path, const char* mode)
{
    if (mode[0] == 'r' && (!file.published || std::strstr(path, "take0003"))) {
        return nullptr;
    }
    if (removed && std::strstr(path, "take0004")) {
        return nullptr;
    }
    if (std::strstr(path, "take0005")) {
        return &corrupt;
    }
    file.pos = 0;
    file.closed = false;
    return &file;
}
u32 fileRead(void* b, u32, u32 n, File* f)
{
    if (f->pos + n > sizeof f->data || f->closed || (truncateRead && f->pos)) {
        return 0;
    }
    std::memcpy(b, f->data + f->pos, n);
    f->pos += n;
    return n;
}
void fileClose(File* f)
{
    f->closed = true;
}
u32 fileWrite(const u8* b, u32, u32 n, File* f)
{
    if (f->pos + n > sizeof f->data || f->closed) {
        return 0;
    }
    std::memcpy(f->data + f->pos, b, n);
    f->pos += n;
    return n;
}
bool fileRename(const char*, const char*)
{
    return file.published = file.closed;
}
#define OPXY_STOCK(addr) 0
template <class T> T* stock(int);
template <> auto stock<int(const char*, u32)>(int) -> int (*)(const char*, u32)
{
    return [](const char*, u32) {
        return 0;
    };
}
template <> auto stock<int(File*)>(int) -> int (*)(File*)
{
    return [](File* f) {
        f->closed = true;
        return 0;
    };
}
template <> auto stock<int(File*, u32, u32)>(int) -> int (*)(File*, u32, u32)
{
    return [](File* f, u32 off, u32) {
        f->pos = off;
        return 0;
    };
}
#define OPXY_RECORDER_TEST
#include "RecorderIO.hpp"
using opxy::recorder::Operation;
Operation sdkRecorderKey(u32 key)
{
    if (key == opxy::recorder::kHeldStop) {
        return Operation::DeleteMenu;
    }
    if (key == 51) {
        return Operation::PlayPause;
    }
    if (key == 52) {
        return Operation::Stop;
    }
    return Operation::Select;
}
Operation sdkRecorderTurn(u32 index)
{
    return index == 0 ? Operation::Select : index == 1 ? Operation::Seek : Operation::Level;
}
void sdkRecorderPanel(const opxy::recorder::Panel& p)
{
    p.fill(p.context, 112, 128, 1, 1, 0xffff);
    p.fill(p.context, 480, 0, 1, 1, 1);
    p.fill(p.context, 1, 1, ~0u, 2, 1);
}
void boardSend(const u8* b, u32 n)
{
    for (int repeat = 0; repeat < 2; ++repeat) {
        if (!recorder_io::receive(b, n, n == 5 || n == 6)) {
            std::abort();
        }
    }
}
void step()
{
    now += 25;
    recorder_io::frame();
    recorder_io::tick(now);
    if (recorder_io::pending()) {
        recorder_io::work(nullptr);
    }
}
#define require(ok)                                                                                \
    do {                                                                                           \
        if (!(ok))                                                                                 \
            return __LINE__;                                                                       \
    } while (false)
opxy::platform::ExtensionParts sdk_extension_parts{};
int main()
{
    static unsigned short pixels[480 * 256];
    u32 tx[256] = {0x12345600};
    tx[128] = 0xabcdef00;
    sdkRecorderAudio(tx);
    static const opxy::platform::RecorderHooks callbacks{
        {}, sdkRecorderKey, sdkRecorderTurn, sdkRecorderPanel};
    sdkRecorderHold(true);
    now = 320;
    require(!sdkRecorderExpanded());
    sdkRecorderDraw(pixels);
    require(!pixels[256 * (479 - 112) + 128]);
    sdk_extension_parts.recorder = &callbacks;
    now = 350;
    require(sdkRecorderExpanded());
    sdkRecorderDraw(pixels);
    require(pixels[256 * 479 + 219] == 0 && pixels[256 * (479 - 112) + 128] != 0);
    sdkRecorderToggle();
    sdkRecorderHold(false);
    for (int i = 0; i < 5; ++i) {
        step();
    }
    require(recorder_io::shown == recorder_io::Recording);
    for (int i = 0; i < 800; ++i) {
        sdkRecorderAudio(tx);
        if (i % 16 == 0) {
            step();
        }
    }
    sdkRecorderToggle();
    step();
    require(!file.closed && !file.published);
    sdkRecorderAudio(tx);
    for (int i = 0; i < 8; ++i) {
        step();
    }
    require(file.published && recorder_io::shown == recorder_io::Complete);
    require(!std::memcmp(file.data + 44, "\x56\x34\x12\xef\xcd\xab", 6));
    u32 length = 0;
    std::memcpy(&length, file.data + 40, 4);
    require(length == 800 * 384);
    using namespace recorder_io;
    sdkRecorderHold(true);
    now += 350;
    auto run = []() {
        for (int i = 0; i < 12; ++i) {
            step();
        }
    };
    run();
    require(shown == Stopped && selected == 1 && blocks == 800);
    opxy::i32 turn[2] = {0, 1};
    require(sdkRecorderTurn(0, turn));
    run();
    require(shown == Stopped && selected == 4);
    sdkRecorderTransport(54);
    run();
    require(selected == 1);
    sdkRecorderTransport(51);
    run();
    require(shown == Playing && source && output.load());
    opxy::i32 stereo[128] = {};
    require(sdkRecorderVolume() == 12 && targetGain == 31);
    sdkRecorderRender(stereo);
    std::memset(stereo, 0, sizeof stereo);
    sdkRecorderRender(stereo);
    require(stereo[0] == 0x123456 * 31 && stereo[1] == (0xabcdef - 0x1000000) * 31);
    turn[1] = -200;
    require(sdkRecorderTurn(2, turn));
    run();
    require(targetGain == 0 && sdkRecorderVolume() == 0 && shown == Playing);
    sdkRecorderRender(stereo);
    stereo[0] = 77;
    stereo[1] = -111;
    sdkRecorderRender(stereo);
    require(stereo[0] == 77 && stereo[1] == -111);
    turn[1] = 200;
    require(sdkRecorderTurn(2, turn));
    run();
    require(targetGain == 256 && sdkRecorderVolume() == 100);
    sdkRecorderRender(stereo);
    std::memset(stereo, 0, sizeof stereo);
    sdkRecorderRender(stereo);
    require(stereo[0] == 0x12345600 && stereo[1] == opxy::i32(0xabcdef00u));
    stereo[0] = 0x7fffffff;
    stereo[1] = opxy::i32(0x80000000u);
    sdkRecorderRender(stereo);
    require(stereo[0] == 0x7fffffff && stereo[1] == opxy::i32(0x80000000u));
    sdkRecorderHold(false);
    require(!sdkRecorderTurn(2, turn));
    sdkRecorderHold(true);
    now += 350;
    turn[1] = 1;
    sdkRecorderTransport(51);
    step();
    sdkRecorderRender(stereo);
    run();
    require(shown == Paused && !source && cursor.load() == 8);
    require(sdkRecorderTurn(1, turn));
    run();
    require(cursor.load() == 8 + 44100 / 64);
    sdkRecorderTransport(51);
    run();
    require(shown == Playing);
    for (int i = 0; i < 120; ++i) {
        sdkRecorderRender(stereo);
    }
    run();
    require(shown == Stopped && !cursor.load() && !source);
    sdkRecorderTransport(51);
    run();
    sdkRecorderTransport(52);
    step();
    sdkRecorderRender(stereo);
    run();
    require(shown == Stopped && !cursor.load() && !source);
    sdkRecorderTransport(54);
    run();
    if (selected != 4) {
        sdkRecorderTransport(54);
        run();
    }
    require(selected == 4 && shown == Stopped);
    auto hold = [&]() {
        sdkRecorderTransport(52);
        now += 2100;
        step();
        sdkRecorderRelease(52);
    };
    sdkRecorderTransport(52);
    run();
    sdkRecorderRelease(52);
    now += 2100;
    run();
    require(!prompt && !attempts);
    hold();
    require(prompt && !destructive);
    sdkRecorderTransport(51);
    run();
    require(!prompt && !attempts);
    hold();
    sdkRecorderTurn(0, turn);
    require(destructive);
    sdkRecorderTransport(52);
    require(!prompt && !attempts);
    hold();
    sdkRecorderTurn(0, turn);
    sdkRecorderHold(false);
    require(!prompt && !attempts);
    sdkRecorderHold(true);
    now += 350;
    run();
    hold();
    sdkRecorderTurn(0, turn);
    takeNo.store(1);
    sdkRecorderTransport(51);
    run();
    require(!prompt && !attempts);
    takeNo.store(4);
    taskSteps = 1;
    require(!eraseSelected() && !attempts);
    deny = true;
    hold();
    sdkRecorderTurn(0, turn);
    sdkRecorderTransport(51);
    run();
    require(attempts == 1 && !removed && shown == DeleteFailed && selected == 4);
    deny = false;
    enqueue(Browse);
    run();
    hold();
    sdkRecorderTransport(54);
    sdkRecorderTransport(51);
    run();
    require(attempts == 2 && removed && shown == Stopped && selected == 1);
    truncateRead = true;
    sdkRecorderTransport(51);
    run();
    require(shown == ReadError && !output.load() && !source);
    // The last possible candidate is corrupt. Finish without scanning again.
    task = NextTake;
    candidate = 2;
    remaining = 1;
    catalog[0] = 1u << 3;
    locate();
    require(!task && phase == Empty && !selected && !blocks);
    sdkRecorderToggle();
    run();
    require(shown == Recording && active);
    std::free(engine);
}
