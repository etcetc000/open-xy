/// Public device access, validation and replay guards. No extension policy or firmware needed.
#include "PlayerEditing.hpp"

#include <cassert>
#include <initializer_list>

using namespace opxy;
using namespace opxy::platform::sequence;

int main()
{
    api::Pattern p{};
    p.player.type = api::kArpeggio;
    p.player.enabled = 1;
    p.length = 240;
    p.loop = 1920;
    p.phrase.count = 1;
    auto& n = p.phrase.notes[0];
    n = {-240, 1920, 127, 127, 0, 0};
    assert(validNote(n, p.loop));
    auto q = p;
    q.player.enabled = 0;
    q.phrase.count = 0;
    assert(validChange(p, q, api::Change::Notes));
    assert(validChange(q, p, api::Change::Restore));
    assert(!validChange(p, q, api::Change::Settings));
    q.player.words[0] = 1;
    assert(!validChange(p, q, api::Change::Notes));
    q = p;
    q.player.type = api::kMaestro;
    assert(validChange(p, q, api::Change::Settings));
    q.player.count = 9;
    assert(!validChange(p, q, api::Change::Settings));
    q = p;
    q.player.missingShift = true;
    assert(!validChange(p, q, api::Change::Settings));
    q = p;
    q.glide.available = true;
    assert(!validChange(p, q, api::Change::Notes));
    q = p;
    q.phrase.count = 121;
    assert(!(q.phrase == q.phrase));
    assert(!validChange(p, q, api::Change::Restore));
    q = p;
    q.loop = 480;
    assert(!validChange(p, q, api::Change::Notes));
    assert(!validChange(p, p, static_cast<api::Change>(255)));
    for (auto bad : {api::Event{-241, 1, 60, 100, 0, 0}, api::Event{1920, 1, 60, 100, 0, 0},
                     api::Event{0, 0, 60, 100, 0, 0}, api::Event{0, 1, 128, 100, 0, 0},
                     api::Event{0, 1, 60, 0, 0, 0}, api::Event{0, 1, 60, 100, 2, 0}}) {
        assert(!validNote(bad, p.loop));
    }

    using api::Route;
    DeferredPress routing{};
    const u32 down[]{22, 1, 19, 42}, repeat[]{22, 1, 21, 46}, up[]{22, 0, 32, 53},
        other[]{50, 1, 9, 10};
    u32 calls = 0;
    auto forward = [&](const u32* event) {
        const auto* expected = calls++ % 2 ? up : down;
        for (u32 i = 0; i < 4; ++i) {
            assert(event[i] == expected[i]);
        }
    };
    assert(!routing.dispatch(Route::Replay, up, false, forward));
    assert(routing.dispatch(Route::Take, down, true, forward));
    assert(routing.dispatch(Route::Take, repeat, false, forward));
    assert(routing.dispatch(Route::Replay, up, false, forward));
    assert(calls == 2 && !routing.pending);
    assert(!routing.dispatch(Route::Replay, up, false, forward));
    assert(!routing.dispatch(Route::Take, other, false, forward));
    assert(routing.dispatch(Route::Take, down, true, forward));
    assert(!routing.dispatch(Route::Replay, other, false, forward));
    assert(!routing.dispatch(Route::Pass, up, false, forward));
    assert(calls == 3 && !routing.pending);
}
