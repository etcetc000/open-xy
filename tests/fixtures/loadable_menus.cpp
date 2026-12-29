// The loader's GUI frame (LoadEntries.hpp) builds stock's menu lists, one a frame (tests/test_loadable_lists.py).
#include <cstdio>
#include <opxy/types.hpp>
using opxy::u32;

bool frame_noted, startup_agreed, answered;
u32 startup_agreed_at, frames, built;
u32 sdk_voice_ticks()
{
    return 1;
}
void formatEvents()
{
}
void followTracks()
{
}
void followUse()
{
}
void startPlaced()
{
}
void followAudio()
{
}
void noteRoomsLost()
{
}
void postGui()
{
}
const void* build()
{
    return &built;
}
template <class F> F* stock(u32 address)
{
    built = address;
    return &build;
}
#define OPXY_STOCK(hex) 0x##hex##u

#include "menus.inc"

int main()
{
    for (frames = 0; frames < 9; ++frames) {
        answered = frames >= 3;
        built = 0;
        sdkLoaderFrame();
        std::printf("%x ", built);
    }
}
