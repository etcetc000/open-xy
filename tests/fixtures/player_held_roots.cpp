// Generated adapter, with two simulated stock release implementations.
#include "player_object_proberoots.cpp"

#include <cassert>
#include <cstring>
#include <initializer_list>
using opxy::u32;
using namespace opxy::platform;
namespace {
alignas(8) char slot[0x1100], other[0x1100];
bool compact;
u32 releases;
} // namespace
void stock_release(void* object, u32 root)
{
    ++releases;
    auto* records = player_root_records(object);
    auto& held = player_root_count(object);
    for (u32 i = 0; i < held; ++i) {
        if (records[i].count && records[i].root == root) {
            if (compact) {
                for (u32 j = i + 1; j < held; ++j) {
                    records[j - 1] = records[j];
                }
                --held;
                records[held] = {};
            } else {
                records[i].count = 0;
            }
            return;
        }
    }
}
void stock_reset(void* object)
{
    player_root_count(object) = 0;
}
u32 stock_active(void* object)
{
    return player_root_count(object) != 0;
}
void stock_step(void*)
{
}
const void* stock_address(u32 at)
{
    if (at == kMaestroRelease) {
        return reinterpret_cast<const void*>(&stock_release);
    }
    if (at == kMaestroActive) {
        return reinterpret_cast<const void*>(&stock_active);
    }
    if (at == kMaestroStep) {
        return reinterpret_cast<const void*>(&stock_step);
    }
    assert(at == kMaestroAllOff || at == kMaestroReset);
    return reinterpret_cast<const void*>(&stock_reset);
}
namespace opxy {
namespace platform {
void* player_state(void* object)
{
    return static_cast<char*>(object) + 0x800;
}
void player_base_controls(void*, void* out)
{
    std::memset(out, 0, 112);
}
void play_plan(void* obj, u32 root, const player::Plan& plan)
{
    player_store(player_root_records(obj), player_root_count(obj), root, plan, false, false,
                 [obj](u32 key) {
                     stock_release(obj, key);
                 });
}
void update_plan(void* obj, const player::v1::Update& u)
{
    player_store(player_root_records(obj), player_root_count(obj), u.root, u.plan, true,
                 u.mode == player::v1::Add, [obj](u32 key) {
                     stock_release(obj, key);
                 });
}
void player_mute_gate(void*)
{
}
void player_keep_state(void*, u32)
{
}
} // namespace platform
} // namespace opxy
extern "C" const char proberoots_player_id[] = "";
int main()
{
    using namespace opxy::player;
    const auto* vt = proberoots_player()->vtable;
    auto on = reinterpret_cast<u32 (*)(void*, u32, u32, u32, u32)>(const_cast<void*>(vt[5]));
    auto off = reinterpret_cast<void (*)(void*, u32)>(const_cast<void*>(vt[6]));
    auto reset = reinterpret_cast<void (*)(void*)>(const_cast<void*>(vt[7]));
    auto alloff = reinterpret_cast<void (*)(void*)>(const_cast<void*>(vt[10]));
    auto step = reinterpret_cast<void (*)(void*)>(const_cast<void*>(vt[13]));
    auto& s = *static_cast<proberoots::State*>(player_state(slot));
    auto& roots = player_roots(slot);
    auto* records = player_root_records(slot);
    auto& held = player_root_count(slot);
    auto has = [&](u32 root) {
        return player_has_root(records, held, root);
    };
    auto change = [&](u32 root, UpdateMode mode, u32 count) {
        s.next = {root,
                  mode,
                  {count,
                   {{root < 128 ? static_cast<opxy::u8>(root) : static_cast<opxy::u8>(0), 90, 0}}}};
        s.pending = 1;
        step(slot);
    };
    for (bool mode : {false, true}) {
        compact = mode;
        reset(slot);
        releases = 0;
        change(60, UpdateMode::Replace, 1);
        assert(!has(60) && !roots.owns(60));
        assert(on(slot, 60, 0, 0, 90) == 1 && roots.owns(60) && !has(60)); // silent initial press
        change(60, UpdateMode::Add, 1);
        assert(!has(60));
        change(60, UpdateMode::Replace, 1);
        assert(has(60));
        assert(on(slot, 61, 0, 0, 90) == 1 && has(61));
        change(60, UpdateMode::Replace, 0);
        assert(!has(60) && roots.owns(60) && has(61));
        change(60, UpdateMode::Replace, 1);
        assert(has(60) && has(61));
        for (u32 i = 62; i < 68; ++i) {
            assert(on(slot, i, 0, 0, 90) == 1);
        }
        assert(held == 8);
        change(60, UpdateMode::Replace, 1);
        assert(held == 8 && has(60) && has(61));
        change(60, UpdateMode::Replace, 0);
        assert(!has(60) && roots.owns(60));
        s.consume = 1;
        off(slot, 60);
        assert(!roots.owns(60));
        change(60, UpdateMode::Replace, 1);
        assert(!has(60));
        off(slot, 61);
        assert(!roots.owns(61) && !has(61)); // even if consumed
        assert(on(slot, 60, 0, 0, 90) == 1);
        change(60, UpdateMode::Replace, 1);
        assert(has(60));
        s.latch = 60;
        off(slot, 60);
        assert(roots.owns(60) && has(60));
        change(60, UpdateMode::Replace, 0);
        assert(roots.owns(60) && !has(60));
        change(60, UpdateMode::Replace, 1);
        assert(has(60));
        change(60, UpdateMode::EndRoot, 0);
        assert(!has(60) && !roots.owns(60));
        change(60, UpdateMode::Replace, 1);
        assert(!has(60));
        change(200, UpdateMode::Replace, 1);
        assert(!roots.owns(200));
        assert(on(slot, 100, 0, 0, 90) == 0 && !roots.owns(100));
        assert(!player_roots(other).owns(62));
        alloff(slot);
        assert(!roots.owns(62) && held == 0);
        change(62, UpdateMode::Replace, 1);
        assert(!has(62));
        assert(on(slot, 63, 0, 0, 90) == 1 && roots.owns(63));
        reset(slot);
        assert(!roots.owns(63));
        change(63, UpdateMode::Replace, 1);
        assert(!has(63));
    }
}
