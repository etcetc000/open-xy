// The player_lifecycle service (PlayerLifecycle.cpp, SDK 1.38) against doubles of
// Players.cpp and stock: the factory entry's lifecycle words and kept copies, and the
// turn entry's Shift row in parameter words 4..7.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "lifecycle_under_test.cpp"
#define require(x) do { if (!(x)) { std::fprintf(stderr,"line %d\n",__LINE__); std::abort(); } } while(0)
using opxy::u32;
using opxy::i32;
namespace {
// Each track's 64 KiB slot (two tracks): stock's object below 0x480, State at 0x800.
char* slots;
char* slot(u32 track) { return slots + 0x10000 * track; }
u32 builds=0, passed_turns=0, selected=0, sets=0, set_track=99, set_slot=99;
i32 set_value=0, words[8]={0,0,0,0, 0x40000000,0x10000000,0,0};
// Two owned players with a two-entry shift row: type 7 keeps it in words 4..7
// (its routing method is the service's), type 8 in its input.
const void* saved_table[16], * plain_table[16];
u32 plain_routing(void*) { return 0; }
const opxy::platform::PlayerShift row={2,{3,4},{0,0}};
const opxy::platform::Player saved={reinterpret_cast<const char*>(7),"Saved",saved_table,nullptr,nullptr,{},false,false,0,&row};
const opxy::platform::Player plain={reinterpret_cast<const char*>(8),"Plain",plain_table,nullptr,nullptr,{},false,false,0,&row};
const opxy::platform::Player* first() { return &saved; }
const opxy::platform::Player* second() { return &plain; }
const opxy::platform::PlayerEntry entries[2]={{first},{second}};
}
// No sdk_players: the service goes over no table of players.
void sdk_machine_tables() {}
u32 fake_track=1;
bool fake_shift=false;
u32 selected_type() { return selected; }
const i32* parameters(u32 track) { require(track==fake_track); return words; }
void set_parameter(u32 track, u32 at, i32 value) { ++sets; set_track=track; set_slot=at; set_value=value; words[at]=value; }
u32 removed=0, removed_tracks=0;
void remove_player(u32 track);
// Stock's track update (8d57f004): with no player on the track and the pattern's player on,
// it builds the pattern's type (no flag). Each track's pattern type and the updates' order.
u32 pattern_type[2]={8,7}, updates=0, updated_tracks=0, installs_at_update=0;
void track_update(u32 track);
u32 active_project() { return 0x1234; }
const void* stock_address(u32 address) {
    if(address==0x8d57ed9a) return reinterpret_cast<const void*>(&remove_player);
    if(address==0x8d57f004) return reinterpret_cast<const void*>(&track_update);
    if(address==0x8d584210) return reinterpret_cast<const void*>(&active_project);
    if(address==0x8d57efb8) return reinterpret_cast<const void*>(&selected_type);
    if(address==0x8d5863d8) return reinterpret_cast<const void*>(&parameters);
    if(address-0x84efc7a8<0x20000) return slots+(address-0x84efc7a8);
    require(address==0x8d586474); return reinterpret_cast<const void*>(&set_parameter);
}
namespace opxy { namespace platform {
void* player_state(void* object) { return static_cast<char*>(object)+0x800; }
volatile PlayerInput* player_input(void* object) {
    return reinterpret_cast<volatile PlayerInput*>(static_cast<char*>(object)+0x800+player::state_bytes);
}
// Each track's method table, kept beside the slots: a host pointer is wider than the
// device's word before the track at +4.
const void* const* tables[2];
void* player_object(u32 track, const void* const* vtable) {
    return track<2 && tables[track]==vtable ? slot(track) : nullptr;
}
const Player* player_owned(u32 type) { return type==7 ? &saved : type==8 ? &plain : nullptr; }
const Player* player_on(u32 track, void*& object) {
    for(const PlayerEntry& row : entries)
        if((object=player_object(track,row.player()->vtable))) return row.player();
    return nullptr;
}
}}
// Players.cpp's build of an owned type (6..31 here): State zeroed, the input at its
// defaults, the track at +4 and the type's table; -1 for any other type. As on the
// device, it builds the Maestro through stock's factory, whose entry is the service's
// hook: sdk_life_build is entered again from inside its own build (type 4, no flag).
u32 maestro_builds=0;
void* sdk_player_build(u32 track, u32 type, u32 flag) {
    if(type==4 && !flag) { ++maestro_builds; return reinterpret_cast<void*>(0xffffffffu); }
    ++builds;
    if(type<6 || type>31) return reinterpret_cast<void*>(0xffffffffu);
    const u32 before=maestro_builds;
    require(sdk_life_build(track,4,0)==reinterpret_cast<void*>(0xffffffffu) && maestro_builds==before+1);
    char* object=slot(track);
    std::memset(object+0x800,0,opxy::player::state_bytes);
    volatile opxy::platform::PlayerInput* input=opxy::platform::player_input(object);
    for(u32 i=0;i<8;++i) { input->shift_value[i]=0; input->shift_turns[i]=0; }
    for(u32 i=0;i<4;++i) input->clicks[i]=0;
    *reinterpret_cast<u32*>(object+4)=track;
    opxy::platform::tables[track]=type==7 ? saved_table : plain_table;
    return object;
}
u32 sdk_player_turn(u32, const i32*) { ++passed_turns; return 5; }
// What startup.cpp gives a build without players' project state: the publication and each build pass.
u32 published = 0, restores = 0, restored_type = 0, installs = 0;
void* restored_object = nullptr;
void sdk_project_players_publish(u32 project) { published = project; }
void sdk_project_players_install() { ++installs; }
void sdk_project_players_restore(u32, u32 type, void* object) { ++restores; restored_type = type; restored_object = object; }
// What the player has beside its State, and the loader's memory: only the worker takes any.
u32 holds = 0, blocks_taken = 0;
bool memory = true;
u32 sdk_project_players_holds(u32, u32) { return holds; }
opxy::u8* sdk_loader_player_spill(const char*, u32 length, opxy::u8* old, u32 bytes) {
    require(!length && !old && bytes);
    if (!memory) return nullptr;
    ++blocks_taken;
    void* block = std::malloc(bytes);
    std::memset(block, 0xff, bytes);
    return static_cast<opxy::u8*>(block);
}
void remove_player(u32 track) { ++removed; removed_tracks|=1u<<track; opxy::platform::tables[track]=nullptr; }
void track_update(u32 track) {
    ++updates; updated_tracks|=1u<<track; installs_at_update=installs;
    if(!opxy::platform::tables[track]) sdk_life_build(track,pattern_type[track],0);
}
// What a track keeps: how many players, and the one in an area.
u32 kept_type(u32 track, u32 area) { u32 type; opxy::platform::player_kept_at(track,area,type); return type; }
u32 kept_players(u32 track) {
    u32 n=0, type;
    for(u32 area=0;opxy::platform::player_kept_at(track,area,type);++area) n+=type!=0;
    return n;
}
int main() {
    slots=static_cast<char*>(std::calloc(2,0x10000));
    require(slots);
    saved_table[3]=reinterpret_cast<const void*>(&sdk_life_routing);
    plain_table[3]=reinterpret_cast<const void*>(&plain_routing);
    using opxy::platform::player_life;
    using opxy::platform::player_keep_state;
    // A build of an owned type clears its lifecycle words; any other continues stock.
    std::memset(slot(1)+0x1080,0xff,0x80);
    player_roots(slot(1)).take(60);
    char* object=static_cast<char*>(sdk_life_build(1,7,0));
    require(!player_roots(object).owns(60));
    require(object==slot(1) && player_life(object)->quiet==0 && player_life(object)->seen==0);
    require(player_life(object)->global_seen==0 && player_life(object)->turns_seen==0);
    // The kept copies hold State, the 72-byte input and eight words: SDK 1.44's turn counts
    // follow the input outside it, so every player keeps the room it had before them,
    // five full 1024-byte project copies' worth past the last kept copy.
    static_assert(sizeof(opxy::platform::PlayerInput)==72 && opxy::platform::kKeptStride==2160 &&
                  opxy::platform::kPoolOffset==0xec60 && 0x10000-opxy::platform::kPoolOffset==5024,
                  "kept copies and the staging room are as before the turn counts");
    static_assert(opxy::platform::kPlayerTurnsOffset>=0x800+opxy::player::state_bytes+sizeof(opxy::platform::PlayerInput) &&
                  opxy::platform::kPlayerTurnsOffset+sizeof(opxy::platform::PlayerTurns)<=0x1080,
                  "the turn counts sit between the input and the lifecycle words");
    require(sdk_life_build(1,3,1)==reinterpret_cast<void*>(0xffffffffu) && builds==2);
    // The Maestro build inside an owned one restores nothing (the project's bytes for the
    // track stay for the owned type) and leaves the rebuild count odd until the outer ends.
    {
        const u32 r=restores, before=player_life(object)->writing;
        require((before&1)==0 && sdk_life_build(1,7,0)==object);
        require(restores==r+1 && restored_type==7 && restored_object==object);
        require(player_life(object)->writing==before+2);
    }
    // Reset or all-notes-off keeps a copy of State and input; selecting the type again
    // from the player menu (the factory's flag) restores it.
    object=static_cast<char*>(sdk_life_build(1,7,1));
    std::memset(object+0x800,0x5a,opxy::player::state_bytes);
    opxy::platform::player_input(object)->shift_turns[1]=-3;
    opxy::platform::player_input(object)->clicks[2]=9;
    opxy::platform::player_turns(object)->turns[0]=5;
    player_keep_state(object,7);
    opxy::platform::player_turns(object)->turns[0]=-1;  // counted after the copy
    sdk_life_build(1,8,1);   // another owned type: nothing kept for it
    require(static_cast<unsigned char>(object[0x800])==0 && opxy::platform::player_input(object)->clicks[2]==0);
    player_keep_state(object,8);
    sdk_life_build(1,3,1);   // a stock type: the copies stay
    object=static_cast<char*>(sdk_life_build(1,7,1));
    for(u32 i=0;i<opxy::player::state_bytes;++i) require(static_cast<unsigned char>(object[0x800+i])==0x5a);
    require(opxy::platform::player_input(object)->shift_turns[1]==-3 && opxy::platform::player_input(object)->clicks[2]==9);
    // The turn counts are not in the copy: the restore leaves them as the build made them.
    require(opxy::platform::player_turns(object)->turns[0]==-1);
    require(player_life(object)->quiet==0 && player_life(object)->seen==0);
    // Another track keeps its own, and a build without the flag (the track update
    // building a pattern's other player) restores the track's copy as the menu does.
    char* other=static_cast<char*>(sdk_life_build(0,7,1));
    require(other==slot(0) && other[0x800]==0);
    sdk_life_build(1,3,0);   // a pattern with a stock player: the copies stay
    object=static_cast<char*>(sdk_life_build(1,7,0));
    for(u32 i=0;i<opxy::player::state_bytes;++i) require(static_cast<unsigned char>(object[0x800+i])==0x5a);
    require(opxy::platform::player_input(object)->clicks[2]==9);
    require(player_life(object)->quiet==0 && player_life(object)->seen==0);
    // The copy is the latest reset's: a later keep replaces it for every build.
    object[0x800]=0x11; player_keep_state(object,7);
    object=static_cast<char*>(sdk_life_build(1,7,1));
    require(object[0x800]==0x11 && static_cast<unsigned char>(object[0x801])==0x5a);
    object=static_cast<char*>(sdk_life_build(1,7,0));
    require(object[0x800]==0x11);
    // Stock's types are never kept.
    *reinterpret_cast<u32*>(object+4)=1;
    player_keep_state(object,5);
    // 8 was as new when it left: it has no copy, though the menu came by it.
    require(kept_players(1)==1 && kept_type(1,0)==7);
    // Shift + a turn on a saveShift player edits word 4 + k through stock's setter, one
    // choice a detent, and sums its detents as Players.cpp does; nothing else passes on.
    // (The restored input's Shift turns start from zero here.)
    for(u32 i=0;i<8;++i) opxy::platform::player_input(object)->shift_turns[i]=0;
    selected=7; fake_shift=true;
    const i32 up[3]={0x7fffffff,1,100}, none[3]={0x7fffffff,0,100};
    require(sdk_life_turn(1,up)==1 && sets==1 && set_track==1 && set_slot==5 && passed_turns==0);
    require(opxy::platform::player_enum_turn(0x10000000,4,1)==set_value && opxy::player::choice(words[5],4)==1);
    require(opxy::platform::player_input(object)->shift_turns[1]==1);
    require(sdk_life_turn(5,up)==1 && sets==2 && set_slot==5 && opxy::player::choice(words[5],4)==2);
    require(sdk_life_turn(0,up)==1 && sets==3 && set_slot==4 && opxy::player::choice(words[4],3)==2);
    require(sdk_life_turn(0,up)==1 && opxy::player::choice(words[4],3)==2);   // clamped at the last choice
    // Past the row: counted only. A motion without detents changes nothing.
    require(sdk_life_turn(2,up)==1 && sets==4 && set_slot==4 && opxy::platform::player_input(object)->shift_turns[2]==1);
    require(sdk_life_turn(1,none)==1 && sets==4);
    require(passed_turns==0);
    // Without Shift, on a player keeping its row in its input, or past the indices, Players.cpp's turn.
    fake_shift=false; require(sdk_life_turn(1,up)==5 && passed_turns==1);
    fake_shift=true; selected=8; sdk_life_build(1,8,1);
    require(sdk_life_turn(1,up)==5 && passed_turns==2 && sets==4);
    selected=7; sdk_life_build(1,7,1);
    require(sdk_life_turn(8,up)==5 && sdk_life_turn(1,nullptr)==5 && passed_turns==4);
    require(sdk_life_routing(object)==0);
    // The player menu's defaults (8c0af380): the leaving lifecycle player's words are
    // kept with its copy before they are overwritten, and come back in place of the
    // defaults when it is chosen again; a player never switched away from gets them.
    fake_shift=false;
    const i32 own[8]={11,12,13,14,15,16,17,18}, defaults[8]={1,2,3,4,5,6,7,8};
    auto menu=[&](u32 type) {
        sdk_life_build(1,type,1);
        for(u32 k=0;k<8;++k) sdk_life_menu_parameter(1,k,defaults[k]);
    };
    object=static_cast<char*>(sdk_life_build(1,7,1));
    for(u32 k=0;k<8;++k) words[k]=own[k];
    player_keep_state(object,7);           // stock's removal resets the leaving player
    menu(8);
    for(u32 k=0;k<8;++k) require(words[k]==defaults[k]);
    player_keep_state(object,8);
    menu(7);
    for(u32 k=0;k<8;++k) require(words[k]==own[k]);
    player_keep_state(object,7);
    menu(3);                               // a stock player: defaults, and 7's words kept again
    for(u32 k=0;k<8;++k) require(words[k]==defaults[k]);
    menu(7);
    for(u32 k=0;k<8;++k) require(words[k]==own[k]);
    // The same player chosen again keeps its words, even the first time.
    sdk_life_build(1,8,1); player_keep_state(object,8);
    for(u32 k=0;k<8;++k) words[k]=own[k]+1;
    menu(8);
    for(u32 k=0;k<8;++k) require(words[k]==own[k]+1);
    player_keep_state(object,8);
    menu(7);
    for(u32 k=0;k<8;++k) require(words[k]==own[k]);
    // A build without the flag (a pattern's player) leaves the words to the pattern.
    words[0]=99; player_keep_state(object,7);
    sdk_life_build(1,7,0);
    sdk_life_menu_parameter(1,0,defaults[0]);
    require(words[0]==defaults[0]);
    // A newly active project (8d598aaa): every SDK player removed as stock removes one,
    // every copy forgotten; stock's own answer passed on.
    object=static_cast<char*>(sdk_life_build(1,7,1));
    std::memset(object+0x800,0x5a,16); player_keep_state(object,7);
    sdk_life_build(0,8,1);
    const u32 r0=removed;
    const u32 b0=builds, s0=restores;
    require(sdk_life_project()==0x1234 && removed==r0+2 && removed_tracks==3 && published==0x1234 && installs==1);
    // Boot and project loads: each removed track's update runs again, after the project's
    // copies are installed, and builds its pattern's player from zero, restoring what the
    // project saved; it is in place without the player button.
    require(updates==2 && updated_tracks==3 && installs_at_update==1);
    require(builds==b0+2 && restores==s0+2 && opxy::platform::tables[0]==plain_table && opxy::platform::tables[1]==saved_table);
    object=slot(1);
    require(object[0x800]==0);
    // A project with no SDK player on any track: nothing removed, no update run again.
    opxy::platform::tables[0]=opxy::platform::tables[1]=nullptr;
    require(sdk_life_project()==0x1234 && updates==2);
    object=static_cast<char*>(sdk_life_build(1,7,0));
    require(object[0x800]==0);
    object=static_cast<char*>(sdk_life_build(1,7,1));
    require(object[0x800]==0);
    menu(7);
    for(u32 k=0;k<8;++k) require(words[k]==defaults[k]);
    // Only what there is to keep takes an area: a changed Shift row, words other than the menu's, and what the project
    // service holds for the player do as much as a State.
    sdk_life_project();
    const void* state; const i32* kept;
    using opxy::platform::player_kept;
    object=slot(1);
    std::memset(object+0x800,0,opxy::player::state_bytes);
    const auto arrive=[&](u32 type) { menu(type); object=slot(1); };
    const u32 passed[]={7,8,9,10,7};
    for(u32 type : passed) { arrive(type); player_keep_state(object,type); }
    menu(3);
    require(!kept_players(1));
    arrive(7); opxy::platform::player_input(object)->shift_value[0]+=1; player_keep_state(object,7); menu(3);
    require(kept_players(1)==1 && player_kept(1,7,&state,&kept) && state && kept);
    arrive(9); words[2]=77; player_keep_state(object,9); menu(3);
    require(kept_players(1)==2 && player_kept(1,9,&state,&kept) && !state && kept[2]==77);
    menu(9); require(words[2]==77);
    // A pattern's player, whose words the menu didn't give: kept as well when they are those it last gave another.
    sdk_life_build(1,8,0); player_keep_state(slot(1),8);
    std::memcpy(words,defaults,sizeof words);
    menu(3);
    require(kept_players(1)==3 && player_kept(1,8,&state,&kept) && !state && !std::memcmp(kept,defaults,sizeof defaults));
    std::memset(words,0,sizeof words);
    sdk_life_build(1,8,1);
    for(u32 k=0;k<8;++k) sdk_life_menu_parameter(1,k,50);
    require(!std::memcmp(words,defaults,sizeof defaults));
    holds=1; arrive(10); player_keep_state(object,10); holds=0;
    require(kept_players(1)==4 && player_kept(1,10,&state,&kept) && state);
    // However many players a track has, each keeps its own copy, and a project forgets them all. The memory for more is
    // the worker's to take before they are needed.
    sdk_life_project();
    require(!kept_players(1));
    const u32 many=100;
    for(u32 pass=0;pass<2;++pass)
        for(u32 i=0;i<many;++i) {
            object[0x800]=static_cast<char>(i+pass+1);
            const u32 before=blocks_taken;
            player_keep_state(object,0x10000+3*i);
            require(blocks_taken==before);
            while(opxy::platform::player_kept_short()) opxy::platform::player_kept_more(opxy::platform::player_kept_short()-1);
        }
    for(u32 i=0;i<many;++i) {
        require(kept_type(1,i)==0x10000+3*i && !kept_type(0,i));
        require(player_kept(1,0x10000+3*i,&state,&kept) && *static_cast<const char*>(state)==static_cast<char>(i+2));
        require(opxy::platform::player_kept_track(state)==(i<opxy::platform::kKeptPlayers ? 16u : 1u));
    }
    sdk_life_project();
    require(!kept_players(1) && !player_kept(1,0x10000,&state,&kept));
    // The same memory serves the next project. Without any, the worker isn't asked again and again.
    const u32 taken=blocks_taken;
    require(opxy::platform::player_kept_reserve(1,many) && blocks_taken==taken);
    memory=false;
    require(!opxy::platform::player_kept_reserve(0,27) && opxy::platform::player_kept_short()==0);
    std::free(slots);
    std::puts("player lifecycle service: builds, kept copies, menu words, project loads and the saved shift row");
}
