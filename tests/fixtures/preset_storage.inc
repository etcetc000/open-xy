// Host-only stock file double shared by the GUI tick and external adapter tests.
#include "host_heap.hpp"
#include <map>
#include <string>
namespace preset_test {
using namespace opxy::track_control;
using opxy::u8;
using Service = PresetStorage;
using Result = PresetResult;
using Intent = PresetIntent;
using Selection = ProjectSelection;
#define CHECK_PAIR(x) require(bool(x), #x)
std::map<std::string,std::string> files;
// Project copy detection may read a .xy while the companion writer is open.
std::string path, companion_writer;
u32 cursor, opens, puts, limit = 8192;
bool failClose, failOpen, damage, changeGeneration, shortRead;
void* openFile(const char* name, const char* mode) {
    ++opens;
    CHECK_PAIR(path.empty());
    if (failOpen || (*mode == 'r' && !files.count(name))) return nullptr;
    if (*mode == 'w' && std::string(name).find(".oxy") != std::string::npos) {
        CHECK_PAIR(companion_writer.empty());
        companion_writer = name;
        files[companion_writer].clear();
        return &companion_writer;
    }
    path = name;
    auto& data = files[path];
    if (*mode == 'w') data.clear();
    cursor = *mode == 'a' ? data.size() : 0;
    return &files;
}
int closeFile(void* f) {
    if (f == &companion_writer) {
        CHECK_PAIR(path.empty() && !companion_writer.empty());
        companion_writer.clear();
    } else {
        CHECK_PAIR(f == &files && !path.empty());
        path.clear();
    }
    if (changeGeneration) ++generation;
    return failClose ? -1 : 0;
}
u32 readFile(void* dst, u32 size, u32 n, void* f) {
    CHECK_PAIR(f == &files && size == 1 && !path.empty());
    CHECK_PAIR(n <= 8192 || (n == 65537 && path.find(".oxy") != std::string::npos));
    const auto& data = files[path];
    if (shortRead && n > 1) {
        shortRead = false;
        return 0;
    }
    u32 count = 0;
    while (count < n && cursor < data.size()) static_cast<u8*>(dst)[count++] = data[cursor++];
    return count;
}
u32 writeFile(const void* src, u32 size, u32 n, void* f) {
    if (f == &companion_writer) {
        CHECK_PAIR(!companion_writer.empty() && n == 1 && size <= 256);
        files[companion_writer].append(static_cast<const char*>(src), size);
        return 1;
    }
    CHECK_PAIR(f == &files && !path.empty());
    CHECK_PAIR(size == 1 && n <= 8192);
    ++puts;
    auto& data = files[path];
    const u32 written = n < limit ? n : limit;
    data.append(static_cast<const char*>(src), written);
    if (damage && written) data[0] ^= 1;
    return written;
}
using Address = opxy::platform::Address;
Address lookup(Address address) {
    if (const auto result = host_heap::at(address)) return result;
    if (address == 0x8fed0348) return reinterpret_cast<Address>(&openFile);
    if (address == 0x8fed00ae) return reinterpret_cast<Address>(&closeFile);
    if (address == 0x8fed05bc) return reinterpret_cast<Address>(&readFile);
    if (address == 0x8fed0780) return reinterpret_cast<Address>(&writeFile);
    return 0;
}
opxy::platform::ControlMachine rows[5];
void start(const char* name, u32 prefix) {
    sdk_control_forget();
    for (u32 i = 0; i < 5; ++i) rows[i] = sdk_control_machines_rows[i];
    rows[2].name = name;
    CHECK_PAIR(opxy::platform::residentPrefix(rows[2]) == prefix);
    sdk_control_machines = rows;
    sdk_aux.engine = aux_engine;
    sdk_aux.tick = aux_tick;
    aux_engines[11] = 42;
    for (auto& n : allocation) n = 2;
    for (u32 t = 0; t < 8; ++t) engines[t] = 80;
}
void tickWith(void (*fn)(Service)) {
    const auto count = runs;
    presetScript = fn;
    serviceTick();
    presetScript = nullptr;
    CHECK_PAIR(runs == count + 1 && path.empty() && companion_writer.empty());
}
Service stale;
Selection p;
constexpr PresetKey key{98, "xy", "bin"};
u8 a[8192], b[8192];
const char* first = "/fat32/probe-xy-99a.bin";
const char* second = "/fat32/probe-xy-99b.bin";
int test() {
    start("probesynth",5);
    tickWith([](Service io) {
        CHECK_PAIR(io.capture(p) && p.current());
        CHECK_PAIR(!Overlay(overlay, {}).presets().capture(p));
        stale = io;
        const auto r = io.scan(p,key,a,b,Intent::Read);
        CHECK_PAIR(r.status == Result::Ok && r.copies[0] == Result::Unavailable);
        CHECK_PAIR(io.write(p,0,a) == Result::Busy && files.empty());
        CHECK_PAIR(io.scan(p,key,a,b,Intent::Prepare).status == Result::Busy);
    });
    CHECK_PAIR(p.current() && stale.write(p,0,a) == Result::Expired);
    tickWith([](Service io) {
        CHECK_PAIR(stale.scan(p,key,a,b,Intent::Read).status == Result::Expired);
        CHECK_PAIR(io.scan(p,key,a,b,Intent::Prepare).status == Result::Ok);
        a[8191] = 73;
        CHECK_PAIR(io.write(p,0,a) == Result::Ok);
        CHECK_PAIR(io.write(p,1,b) == Result::Busy);
    });
    CHECK_PAIR(files.at(first).size() == 8192 && files.at(second).empty());
    tickWith([](Service io) {
        CHECK_PAIR(io.scan(p,key,a,b,Intent::Prepare).bytes[0] == 8192 && a[8191] == 73);
        files[first][0] ^= 1;
        CHECK_PAIR(io.write(p,1,b) == Result::Changed);
    });
    const auto saved = files;
    tickWith([](Service io) {
        CHECK_PAIR(io.scan(p,key,a,b,Intent::Prepare).status == Result::Ok);
        ++pattern[7];
        CHECK_PAIR(!p.current() && io.write(p,1,b) == Result::Expired);
        --pattern[7];
    });
    const auto oldOpens = opens;
    tickWith([](Service io) { CHECK_PAIR(io.scan(p,{0,"..","bin"},a,b,Intent::Read).status == Result::Invalid); });
    tickWith([](Service io) { CHECK_PAIR(io.scan(p,{0,"xy","a/b"},a,b,Intent::Read).status == Result::Invalid); });
    tickWith([](Service io) { CHECK_PAIR(io.scan(p,{99,"xy","bin"},a,b,Intent::Read).status == Result::Invalid); });
    tickWith([](Service io) { CHECK_PAIR(io.scan(p,key,a,a,Intent::Read).status == Result::Invalid); });
    tickWith([](Service io) {
        static u8 large[2][8193];
        CHECK_PAIR(io.scan(p,key,large[0],large[1],Intent::Read).status == Result::Invalid);
    });
    rows[3].name = "probeother";
    CHECK_PAIR(opxy::platform::residentPrefix(rows[3]) == 5);
    tickWith([](Service io) { CHECK_PAIR(io.scan(p,key,a,b,Intent::Read).status == Result::Invalid); });
    rows[3].name = "probeother_copy";
    CHECK_PAIR(!opxy::platform::residentPrefix(rows[3]));
    rows[3].name = nullptr;
    mute_flags(0,11) = 2;
    tickWith([](Service io) { CHECK_PAIR(io.scan(p,key,a,b,Intent::Read).status == Result::Expired); });
    mute_flags(0,11) = 0;
    CHECK_PAIR(opens == oldOpens && files == saved);
    files[first].push_back('x');
    tickWith([](Service io) { CHECK_PAIR(io.scan(p,key,a,b,Intent::Prepare).status == Result::TooLarge); });
    files = saved;
    failOpen = true;
    tickWith([](Service io) { CHECK_PAIR(io.scan(p,key,a,b,Intent::Prepare).status == Result::IoError); });
    failOpen = false;
    failClose = true;
    tickWith([](Service io) { CHECK_PAIR(io.scan(p,key,a,b,Intent::Prepare).status == Result::IoError); });
    failClose = false;
    changeGeneration = true;
    tickWith([](Service io) { CHECK_PAIR(io.scan(p,key,a,b,Intent::Prepare).status == Result::Expired); });
    changeGeneration = false;
    CHECK_PAIR(!p.current() && files == saved && puts == 1);
    tickWith([](Service io) { CHECK_PAIR(io.capture(p)); });
    ++filters[0][0]; CHECK_PAIR(!p.current()); --filters[0][0];
    ++engines[3]; CHECK_PAIR(!p.current()); --engines[3];
    ++project_bytes[6];
    CHECK_PAIR(!p.current());
    tickWith([](Service io) {
        Selection next{};
        CHECK_PAIR(io.capture(next) && next.sameAssignment(p) && next.current());
    });
    --project_bytes[6];
    ++pattern[11]; CHECK_PAIR(!p.current()); --pattern[11];
    project_loading = 1; CHECK_PAIR(!p.current()); project_loading = 0;
    aux_engines[11] = 0;
    serviceTick();
    aux_engines[11] = 42;
    serviceTick();
    CHECK_PAIR(!p.current());
    tickWith([](Service io) {
        auto prior = p;
        CHECK_PAIR(io.capture(p) && !p.sameAssignment(prior));
        CHECK_PAIR(io.scan(p,key,a,b,Intent::Prepare).status == Result::Ok);
        damage = true;
        CHECK_PAIR(io.write(p,1,b) == Result::VerifyFailed);
        damage = false;
    });
    sdk_control_forget();
    CHECK_PAIR(!p.current() && files[first] == saved.at(first));
    std::puts("Preset storage ok");
    return 0;
}
} // namespace preset_test
#ifndef OPXY_GUARDED_EDITS
extern "C" {
const opxy::platform::SynthControls* sdk_synth_controls = nullptr;
opxy::u32 sdk_synth_control_count = 0;
}
#endif
