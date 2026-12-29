// Reads JSON documents with the firmware's parser (ProjectJson.hpp) and writes them again as a part of a project file
// (ProjectPart.hpp). tests/test_project_json.py has the expectations.
// project_json FOLDER: reads FOLDER/0.json, 1.json and so on, writes FOLDER/0.openxy and so on, and says how each went.
#include <string>
#include "host_storage.hpp"
#include "ProjectJson.cpp"
#include "ProjectMods.cpp"
#include "ProjectPart.cpp"
#include "ProjectPaths.cpp"
#include "ProjectZip.cpp"

using namespace opxy::platform::project_file;
using opxy::platform::Address;
using opxy::platform::project_json::Number;
using opxy::platform::project_json::Parser;
using opxy::platform::project_json::Source;
using opxy::platform::project_json::Text;

unsigned char opxy::platform::project_json::chunk[kChunkBytes];
const char opxy::platform::project_file::releaseVersion[] = "";

Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case 0x8fed0348: return reinterpret_cast<Address>(&host_storage::open);
    case 0x8fed00ae: return reinterpret_cast<Address>(&host_storage::close);
    case 0x8fed05bc: return reinterpret_cast<Address>(&host_storage::read);
    case 0x8fed0780: return reinterpret_cast<Address>(&host_storage::write);
    case 0x8fed06cc: return reinterpret_cast<Address>(&host_storage::seek);
    }
    if (const Address at = host_storage::at(address)) return at;
    std::abort();
}

namespace {
// Keys stay in place until their object is closed.
bool members(Parser& p, PartWriter& part);
bool copy(Parser& p, PartWriter& part, const std::string& key) {
    if (key == "skipped") {
        part.value("skipped", "null");
        return p.skip();
    }
    if (p.peek() == '{') {
        part.open(key.c_str());
        if (!members(p, part)) return false;
        if (!part.close()) part.empty(key.c_str());
        return true;
    }
    if (p.peek() == '[') {
        part.openList(key.c_str());
        const bool read = p.array([&] {
            part.open(nullptr);
            const bool item = members(p, part);
            part.close();
            return item;
        });
        part.close();
        return read;
    }
    if (key == "bytes") {
        bool ok = false;
        part.beginBytes("bytes");
        const bool read = p.base64([&](opxy::u32 byte) { part.byte(static_cast<unsigned char>(byte)); }, ok);
        part.endBytes();
        return read && ok;
    }
    if (p.peek() == '"') {
        Text text = {};
        if (!p.string(text)) return false;
        part.text(key.c_str(), text.bytes);
        return true;
    }
    if (p.atNumber()) {
        opxy::u32 value = 0;
        bool ok = false;
        if (!p.natural(value, ok)) return false;
        ok ? part.number(key.c_str(), value) : part.value(key.c_str(), "null");
        return true;
    }
    return false;
}
bool members(Parser& p, PartWriter& part) {
    return p.object([&](const Text& name) { return copy(p, part, name.bytes); });
}
}  // namespace

int main(int, char** argv) {
    host_storage::root = argv[1];
    static ZipWriter zip;
    static ProjectMods mods;
    for (int i = 0;; ++i) {
        const std::string name = std::string(argv[1]) + "/" + std::to_string(i);
        File* const from = openFile((name + ".json").c_str(), "rb");
        if (!from) return 0;
        File* const to = openFile((name + ".openxy").c_str(), "wb");
        zip.start(to);
        PartWriter part(zip, mods);
        part.begin("part");
        Parser p{Source(from, 1 << 20)};
        const bool read = members(p, part) && p.end();
        part.end();
        const bool written = zip.finish();
        closeFile(from);
        closeFile(to);
        std::puts(read && written ? "read" : "refused");
    }
}
