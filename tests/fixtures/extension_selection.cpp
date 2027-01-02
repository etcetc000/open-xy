#include <ExtensionRuntime.hpp>
#include <extension_collection.cpp>
using namespace opxy;
using namespace opxy::platform;
namespace {
bool capture_enabled = true, observer_enabled = true;
const ExtensionRecord capture = {}, observer = {};
}
extern "C" const ExtensionRecord* sdk_extension_capture_entry() { return capture_enabled ? &capture : nullptr; }
extern "C" const ExtensionRecord* sdk_extension_observer_entry() { return observer_enabled ? &observer : nullptr; }
#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
int main() {
    u32 count = 99;
    const ExtensionRecord* const* records = extension_collection(count);
    CHECK(count == 2 && records[0] == &capture && records[1] == &observer);
    capture_enabled = false;
    records = extension_collection(count);
    CHECK(count == 1 && records[0] == &observer);
    observer_enabled = false;
    records = extension_collection(count);
    CHECK(records && count == 0);
    capture_enabled = true;
    records = extension_collection(count);
    CHECK(count == 1 && records[0] == &capture);
    return 0;
}
