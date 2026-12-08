#include <extension_runtime.hpp>
#include <extension_collection.cpp>
using namespace opxy;
using namespace opxy::platform;
namespace {
bool capture_enabled = true, observer_enabled = true;
const extensions::Hooks capture_hooks = {}, observer_hooks = {};
}
extern "C" const extensions::Hooks* sdk_extension_capture_hooks() {
    return capture_enabled ? &capture_hooks : nullptr;
}
extern "C" const extensions::Hooks* sdk_extension_observer_hooks() {
    return observer_enabled ? &observer_hooks : nullptr;
}
#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
int main() {
    u32 count = 99;
    const ExtensionEntry* entries = extension_collection(count);
    CHECK(count == 2 && entries[0].hooks == &capture_hooks && entries[1].hooks == &observer_hooks);
    capture_enabled = false;
    entries = extension_collection(count);
    CHECK(count == 1 && entries[0].hooks == &observer_hooks && !entries[0].claims && !entries[0].actions);
    observer_enabled = false;
    entries = extension_collection(count);
    CHECK(entries && count == 0);
    capture_enabled = true;
    entries = extension_collection(count);
    CHECK(count == 1 && entries[0].hooks == &capture_hooks &&
          entries[0].claims == 1u && entries[0].actions == action_edit_notes);
    // Claims carry their conditions: Record anywhere; Metronome's chords, with
    // none; Shift + M1 and Shift + M4 on the song page and Stop with Record held
    // (not Shift) anywhere, withheld from stock when their owner says so.
    const ExtensionRegistry& known = extension_registry();
    const ClaimCondition* when = known.claim_conditions;
    CHECK(known.claim_count == 7 && known.claim_keys[0] == 50 && !when[0].page_count &&
          when[0].shift == ClaimHold::any && when[0].record == ClaimHold::any && !when[0].withholds);
    CHECK(known.claim_keys[1] == 1 && known.claim_chords[1] && !when[1].page_count && !when[1].withholds);
    for (u32 c = 2; c <= 3; ++c)
        CHECK(known.claim_keys[c] == (c == 2 ? 6u : 9u) && !known.claim_chords[c] && when[c].withholds &&
              when[c].page_count == 1 && when[c].pages[0] == 48 &&
              when[c].shift == ClaimHold::held && when[c].record == ClaimHold::any);
    CHECK(known.claim_keys[4] == 52 && when[4].withholds && !when[4].page_count &&
          when[4].shift == ClaimHold::released && when[4].record == ClaimHold::held &&
          when[4].bar == ClaimHold::any);
    // Bar tools: Play with BAR held, withheld; Shift + Play with BAR released.
    CHECK(known.claim_keys[5] == 51 && when[5].withholds && when[5].bar == ClaimHold::held &&
          when[5].shift == ClaimHold::any);
    CHECK(known.claim_keys[6] == 51 && !when[6].withholds && when[6].bar == ClaimHold::released &&
          when[6].shift == ClaimHold::held);
    return 0;
}
