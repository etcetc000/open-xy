#include <PlayerPlans.hpp>
#include <cstdio>
#include <cstdlib>
#define require(x) do { if (!(x)) { std::fprintf(stderr, "line %d\n", __LINE__); std::abort(); } } while (0)
using namespace opxy;
using namespace opxy::platform;
int main() {
    PlayerChord records[kPlayerChords] = {};
    volatile u32 held = 0;
    u32 releases = 0, released = 0;
    auto off = [&](u32 root) {
        ++releases; released=root;
        for (u32 i=0;i<held;++i) if(records[i].root==root) records[i].count=0;
    };
    player::Plan triad = {3, {{60,90,0},{64,90,4},{67,90,8}}};
    player_store(records,held,60,triad,false,false,off);
    require(held==1 && records[0].count==3 && releases==0);
    records[0].tones[0].delay=-3; // root has sounded, other tones still queued
    player::Plan extension = {2, {{60,70,0},{70,70,0}}};
    player_store(records,held,60,extension,true,true,off);
    require(records[0].count==4 && releases==0);
    require(records[0].tones[0].delay==-3 && records[0].tones[0].velocity==90);
    require(records[0].tones[1].delay==4 && records[0].tones[2].delay==8);
    require(records[0].tones[3].pitch==70 && records[0].tones[3].delay==0);
    u32 played[4]; player_activity(records,held,played);
    require(played[1]==(1u<<28) && played[2]==0); // extension dot waits for emission
    records[0].tones[3].delay=-1; player_activity(records,held,played);
    require(played[2]==(1u<<6));
    // Eight occupied root records must still allow replacements and additions.
    for(u32 n=61;n<68;++n) player_store(records,held,n,triad,false,false,off);
    require(held==8);
    player::Plan minor = {3,{{60,90,0},{63,90,0},{67,90,0}}};
    player_store(records,held,60,minor,true,false,off);
    require(held==8 && releases==1 && released==60 && records[0].count==3);
    require(records[0].tones[1].pitch==63 && records[1].tones[1].pitch==64);
    for(u32 i=0;i<100;++i) player_store(records,held,60,triad,true,false,off);
    require(held==8 && records[0].count==3 && releases==101);
    player_store(records,held,68,triad,false,false,off); require(held==8);
    off(61); player_store(records,held,68,triad,false,false,off);
    require(held==8 && records[1].root==68 && records[1].count==3);
    off(60);
    const u32 after_release=releases;
    player_store(records,held,60,triad,true,false,off);
    require(records[0].count==0 && releases==after_release); // stale update cannot resurrect a root
    player::Plan bad=triad; bad.count=9;
    player_store(records,held,68,bad,true,false,off);
    require(releases==after_release && records[1].count==3);
    bad=triad; bad.tones[0].pitch=255;
    player_store(records,held,68,bad,true,false,off);
    require(releases==after_release && records[1].count==3);
    player::Plan full = {8,{{0,90,0},{1,90,0},{2,90,0},{3,90,0},{4,90,0},{5,90,0},{6,90,0},{7,90,0}}};
    player_store(records,held,68,full,true,true,off);
    require(records[1].count==8 && records[1].tones[7].pitch==4);
    player::Plan empty={}; player_store(records,held,68,empty,true,false,off);
    require(records[1].count==0);
    // Track mute: only tones due now (delay 0) are parked; sounding (negative) and queued
    // (positive) tones and every record and root stay. An Add of a parked pitch asks for it
    // again; a pitch present otherwise is still kept as it is.
    PlayerChord muted[kPlayerChords] = {};
    volatile u32 kept = 0;
    player::Plan mixed = {3,{{60,90,0},{64,80,0},{67,70,5}}};
    player_store(muted,kept,60,mixed,false,false,off);
    muted[0].tones[1].delay=-2;
    player_park_due(muted,kept);
    require(kept==1 && muted[0].count==3 && muted[0].root==60);
    require(muted[0].tones[0].delay==kPlayerParked && muted[0].tones[1].delay==-2 && muted[0].tones[2].delay==5);
    muted[0].tones[0].delay -= 1000;  // stock counts a parked tone down: still parked
    require(player_parked(muted[0].tones[0].delay) && !player_parked(0xffff) && !player_parked(-1));
    player::Plan again = {3,{{60,99,0},{64,99,0},{72,99,2}}};
    player_store(muted,kept,60,again,true,true,off);
    require(muted[0].count==4 && muted[0].tones[0].delay==0 && muted[0].tones[0].velocity==99);
    require(muted[0].tones[1].delay==-2 && muted[0].tones[1].velocity==80 && muted[0].tones[3].pitch==72);
    player_park_due(muted,kPlayerChords+5);  // a count beyond the records is bounded
    require(muted[0].tones[0].delay==kPlayerParked);
    player_activity(muted,kept,played);
    require(!(played[1]&(1u<<28)) && (played[2]&1u)); // a parked tone is not shown as sounding
    // A pitch two held roots play: letting one go leaves it to the other, and the last one ends it.
    PlayerChord shared[kPlayerChords] = {};
    volatile u32 both = 0;
    const player::Plan f = {3,{{53,90,0},{57,90,0},{60,90,0}}}, lead = {1,{{57,90,0}}};
    player_store(shared,both,53,f,false,false,off);
    player_store(shared,both,67,lead,false,false,off);
    for(u32 i=0;i<3;++i) shared[0].tones[i].delay=-9;
    player_keep_shared(shared,both,67);              // not yet struck itself: its release would still end the chord's
    require(player_parked(shared[1].tones[0].delay));
    shared[1].tones[0].delay=-2;
    player_keep_shared(shared,both,67);
    require(player_parked(shared[1].tones[0].delay) && shared[0].tones[1].delay==-9 && shared[0].count==3);
    shared[1].tones[0].delay=-2;
    player_keep_shared(shared,both,53);              // the chord goes first: only its own tones end
    require(shared[0].tones[0].delay==-9 && player_parked(shared[0].tones[1].delay) && shared[0].tones[2].delay==-9);
    require(shared[1].tones[0].delay==-2 && shared[0].count==3);
    shared[0].count=0; player_keep_shared(shared,both,67);
    require(shared[1].tones[0].delay==-2);           // the last holder ends it
    std::puts("live chord edits preserve attacks, queues, root ownership and fixed capacity");
}
