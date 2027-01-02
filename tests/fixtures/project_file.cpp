// Runs the firmware's project file writer and reader (ProjectZipWriter.hpp, ProjectZipReader.hpp, ProjectZip.cpp) on a card in memory,
// where any one file call can fail. Entries are given as NAME=FILE. tests/test_project_file.py has the expectations.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "ProjectZip.cpp"

using namespace opxy::platform::project_file;
using opxy::platform::Address;
using opxy::i32;
using opxy::u32;

namespace {
using Entries = std::vector<std::pair<std::string, std::string>>;

// The card. Call number `faultAt`, counted from 1, goes wrong as `fault` says.
enum class Fault {
    Fails,  // it reports the failure; a write gets half way
    Full,   // so does every write after it
    Lost,   // a write reports success, but its bytes never arrive
};
struct Open {
    std::string path;
    std::size_t at;
};
std::map<std::string, std::string> card;
int calls, faultAt;
Fault fault;
bool faultSeen;  // the call at faultAt reported a failure

bool goesWrong(bool write) {
    ++calls;
    const bool wrong = calls == faultAt || (write && fault == Fault::Full && faultAt && calls > faultAt);
    if (fault == Fault::Lost) return wrong && write;
    faultSeen = faultSeen || wrong;
    return wrong;
}
void* cardOpen(const char* path, const char* mode) {
    if (goesWrong(false)) return nullptr;
    if (mode[0] == 'w') card[path].clear();
    return card.count(path) ? new Open{path, 0} : nullptr;
}
void cardClose(void* file) { delete static_cast<Open*>(file); }
u32 cardRead(void* to, u32 size, u32 count, void* file) {
    if (goesWrong(false)) return 0;
    auto& open = *static_cast<Open*>(file);
    const std::string& data = card[open.path];
    const std::size_t left = open.at < data.size() ? data.size() - open.at : 0;
    const std::size_t bytes = std::min<std::size_t>(left, std::size_t{size} * count);
    std::memcpy(to, data.data() + open.at, bytes);
    open.at += bytes;
    return static_cast<u32>(bytes / size);
}
u32 cardWrite(const void* from, u32 size, u32 count, void* file) {
    const bool wrong = goesWrong(true);
    auto& open = *static_cast<Open*>(file);
    std::string& data = card[open.path];
    const std::size_t bytes = std::size_t{size} * count / (wrong && fault != Fault::Lost ? 2 : 1);
    if (data.size() < open.at + bytes) data.resize(open.at + bytes);
    if (!wrong || fault != Fault::Lost) std::memcpy(&data[open.at], from, bytes);
    open.at += bytes;
    return static_cast<u32>(bytes / size);
}
int cardSeek(void* file, i32 offset, u32 from) {
    if (goesWrong(false)) return -1;
    auto& open = *static_cast<Open*>(file);
    const long long at = offset + (from == 2 ? static_cast<long long>(card[open.path].size()) : 0);
    if (at < 0) return -1;
    open.at = static_cast<std::size_t>(at);
    return 0;
}

void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s (call %d, fault %d)\n", what, faultAt, static_cast<int>(fault));
    std::exit(1);
}
void faultless() {
    calls = faultAt = 0;
    fault = Fault::Fails;
    faultSeen = false;
}

// One save as the firmware makes it: the first entry is stock's, written in many calls; at the end the file is read back.
bool save(const Entries& entries) {
    static ZipWriter writer;
    void* file = cardOpen("song.tmp", "wb");
    writer.start(file);
    for (const auto& [name, data] : entries) {
        writer.begin(name.c_str());
        static const u32 sizes[] = {1, 8, 90, 2, 2100};
        std::size_t at = 0;
        for (u32 turn = 0; at < data.size(); ++turn) {
            const u32 size = std::min(sizes[turn % 5], static_cast<u32>(data.size() - at));
            writer.write(data.data() + at, size);
            at += size;
        }
        writer.end();
    }
    const bool written = writer.finish();
    if (file) cardClose(file);
    if (!written) return false;
    file = cardOpen("song.tmp", "rb");
    if (!file) return false;
    unsigned char buffer[16];
    ZipReader reader(file, buffer, sizeof buffer);
    const bool checked = reader.open() && reader.check();
    cardClose(file);
    return checked;
}

// What a load makes of a file: "refused", or every entry asked for with its data.
std::string load(const std::vector<std::string>& names) {
    void* file = cardOpen("song", "rb");
    if (!file) return "refused";
    std::string result;
    unsigned char buffer[16];
    ZipReader reader(file, buffer, sizeof buffer);
    bool ok = reader.open();
    for (std::size_t i = 0; ok && i < names.size(); ++i) {
        const auto found = reader.find(names[i].c_str());
        ok = found != ZipReader::Found::Damaged;
        result += names[i] + (found == ZipReader::Found::Missing ? " missing\n" : " ");
        if (found != ZipReader::Found::Ready) continue;
        unsigned char part[13];
        for (u32 count; (count = reader.read(part, sizeof part)) != 0;)
            for (u32 k = 0; k < count; ++k) {
                char hex[3];
                std::snprintf(hex, sizeof hex, "%02x", part[k]);
                result += hex;
            }
        ok = !reader.failed();
        result += "\n";
    }
    if (!ok) result = "refused";
    cardClose(file);
    return result;
}
char verdict(const std::string& result, const std::string& whole) {
    return result == whole ? '=' : result == "refused" ? 'r' : '!';
}

std::string slurp(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    require(in.good(), path.c_str());
    return {std::istreambuf_iterator<char>(in), {}};
}
}

Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case 0x8fed0348: return reinterpret_cast<Address>(&cardOpen);
    case 0x8fed00ae: return reinterpret_cast<Address>(&cardClose);
    case 0x8fed05bc: return reinterpret_cast<Address>(&cardRead);
    case 0x8fed0780: return reinterpret_cast<Address>(&cardWrite);
    case 0x8fed06cc: return reinterpret_cast<Address>(&cardSeek);
    }
    std::fprintf(stderr, "unexpected stock call %#lx\n", static_cast<unsigned long>(address));
    std::exit(1);
}

int main(int argc, char** argv) {
    const std::string command = argc > 1 ? argv[1] : "";
    const std::vector<std::string> rest(argv + (argc > 2 ? 3 : argc), argv + argc);
    if (command == "write" || command == "write-faults") {
        Entries entries;
        for (const std::string& given : rest) {
            const auto equals = given.find('=');
            entries.emplace_back(given.substr(0, equals), slurp(given.substr(equals + 1)));
        }
        std::vector<std::string> names;
        for (const auto& entry : entries) names.push_back(entry.first);
        require(save(entries), "a save");
        const int all = calls;
        const std::string saved = card["song.tmp"];
        std::ofstream(argv[2], std::ios::binary) << saved;
        if (command == "write") return 0;
        card["song"] = saved;
        faultless();
        const std::string whole = load(names);
        for (const Fault kind : {Fault::Fails, Fault::Full, Fault::Lost})
            for (int at = 1; at <= all; ++at) {
                faultless();
                faultAt = at;
                fault = kind;
                const bool ok = save(entries);
                require(!ok || !faultSeen, "a failure the save didn't notice");
                faultless();
                card["song"] = card["song.tmp"];
                require(!ok || load(names) == whole, "a save that isn't whole");
            }
        std::printf("%d\n", all);
    } else if (command == "read") {
        card["song"] = slurp(argv[2]);
        std::fputs(load(rest).c_str(), stdout);
    } else if (command == "read-faults") {
        card["song"] = slurp(argv[2]);
        const std::string whole = load(rest);
        const int all = calls;
        for (int at = 1; at <= all; ++at) {
            faultless();
            faultAt = at;
            require(load(rest) == "refused", "a failed read taken for something else");
        }
        std::printf("%d\n", all);
    } else if (command == "damage") {
        // One letter for each length the file can be cut to, then one for each bit that can flip.
        const std::string saved = card["song"] = slurp(argv[2]);
        const std::string whole = load(rest);
        for (std::size_t length = 0; length < saved.size(); ++length) {
            card["song"] = saved.substr(0, length);
            std::putchar(verdict(load(rest), whole));
        }
        std::putchar('\n');
        for (std::size_t bit = 0; bit < saved.size() * 8; ++bit) {
            card["song"] = saved;
            card["song"][bit / 8] = static_cast<char>(card["song"][bit / 8] ^ 1 << bit % 8);
            std::putchar(verdict(load(rest), whole));
        }
        std::putchar('\n');
    } else {
        return 2;
    }
    return 0;
}
