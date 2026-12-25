#include <ExtensionRuntime.hpp>
#include <extension_collection.cpp>
using namespace opxy;
using namespace opxy::platform;
namespace {
bool capture_enabled = true, observer_enabled = true;
u32 sequence = 0;
void first(const extensions::ProjectFile& e) { if (e.saved) sequence = 10 * sequence + 1; }
void second(const extensions::ProjectFile& e) { if (e.measured) sequence = 10 * sequence + 2; }
constexpr auto capture_hooks = extensions::Hooks().withProjectFile(first).with_context(nullptr);
constexpr auto observer_hooks = extensions::Hooks().withProjectFile(second).with_input_activity(nullptr);
}
extern "C" const extensions::Hooks* sdk_extension_capture_hooks() {
    return capture_enabled ? &capture_hooks : nullptr;
}
extern "C" const extensions::Hooks* sdk_extension_observer_hooks() {
    return observer_enabled ? &observer_hooks : nullptr;
}
#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
int main() {
    const extensions::ProjectFile file{"workspace.xy", true, true, 5, 123};
    CHECK(sdk_extension_project(nullptr) == 2 && !sequence);
    CHECK(sdk_extension_project(&file) == 2 && sequence == 12);
    u32 count = 99;
    const ExtensionEntry* entries = extension_collection(count);
    CHECK(count == 2 && entries[0].hooks == &capture_hooks && entries[1].hooks == &observer_hooks);
    capture_enabled = false;
    CHECK(sdk_extension_project(&file) == 1 && sequence == 122);
    entries = extension_collection(count);
    CHECK(count == 1 && entries[0].hooks == &observer_hooks && !entries[0].claims && !entries[0].actions);
    observer_enabled = false;
    CHECK(sdk_extension_project(&file) == 0 && sequence == 122);
    entries = extension_collection(count);
    CHECK(entries && count == 0);
    capture_enabled = true;
    entries = extension_collection(count);
    CHECK(count == 1 && entries[0].hooks == &capture_hooks &&
          entries[0].claims == 1u && entries[0].actions == action_edit_notes);
    return 0;
}
