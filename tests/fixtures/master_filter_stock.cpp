// Execute the real MIX hooks against stock ABI boundary doubles.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "Stock.hpp"
#include <opxy/draw.hpp>
#include "MasterFilter.hpp"
#include "StockBrowser.hpp"
#include "ShiftRow.hpp"
using namespace opxy;
using namespace opxy::platform;
// Match production asm labels before any host definition or call (Clang/GCC).
extern "C" {
u32 sdk_master_buttons(void *, const u32 *) __asm__("sdk_master_buttons");
u32 sdk_master_shift_buttons(void *, const u32 *) __asm__("sdk_master_shift_buttons");
void sdk_master_turn(void *, u32, const i32 *) __asm__("sdk_master_turn");
void sdk_master_frame(void *, i32) __asm__("sdk_master_frame");
void sdk_master_receive(u32, u32, i32) __asm__("sdk_master_receive");
void sdk_master_process(void *, i32 *, i32 *) __asm__("sdk_master_process");
u32 sdk_master_project() __asm__("sdk_master_project");
void sdk_project_stock_new() __asm__("sdk_project_stock_new");
u32 sdk_master_stock_buttons(void *, const u32 *) __asm__("sdk_master_stock_buttons");
u32 sdk_master_stock_shift_buttons(void *, const u32 *) __asm__("sdk_master_stock_shift_buttons");
void sdk_master_stock_turn(void *, u32, const i32 *) __asm__("sdk_master_stock_turn");
void sdk_master_stock_frame(void *, i32) __asm__("sdk_master_stock_frame");
}
static void require(bool ok, const char *why) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", why);
        std::exit(1);
    }
}
namespace opxy { namespace platform { namespace master_processor {
// Only host diagnostics use the old sweep packet, never production transport.
const u32 initial_packet=512;
struct Controls {u32 sweep,type;static Controls unpack(u32 n){return {n&1023,(n>>30)&1};}};
u32 legacy_packet(){return ((menu.type ? 1u : 0u)<<30)|(static_cast<u32>(menu.values[0])>>21);}
void loaded(u32 project,u32 packet){loaded_state(project,(packet>>30)&1 ? Saved{"probe",1,{{"sweep",static_cast<i32>((packet&1023)<<21)}}}
    : Saved{"eq",1,{{"sweep",static_cast<i32>((packet&1023)<<21)}}});}
}}}
namespace lifecycle_fixture {
struct State { u32 reset_slot; };
struct OldState {};
void display_parameter_reset(State& state,u32 slot){state.reset_slot=slot;}
}
static bool shifted;
static u32 dirty_marks;
static u32 stock_buttons, stock_shift_buttons, stock_turns, stock_frames, stock_receives, stock_audio;
static u32 sent_id, sent_packet, constructors, draws, strokes;
static i32 sent_commit;
// The audio clock (stock.hpp audio_transport): 120 BPM, its tick counter and playing bytes.
extern "C" const volatile opxy::u32 stock_audio_tempo[2] __asm__("stock_audio_tempo") = {0x42f00000u, 0};
static u32 clock_ticks = 4321;
static unsigned char clock_playing[2] = {0, 1};
namespace browser_abi = opxy::platform::stock_browser::detail;
static browser_abi::Delegate *active_browser;
static u32 browser_opens, browser_selected, screen_id;
static u32 browser_storage[40], browser_screen[4];
static void *get_browser() {
    return browser_storage;
}
static void *get_browser_screen() {
    return browser_screen;
}
static void heading(void *screen, i32 track, const char *label) {
    require(screen == browser_screen && track == -1 && std::strcmp(label, "filter") == 0,
            "Stock browser heading ABI");
}
static void preset_bank(void *screen, u32 show) {
    require(screen == browser_screen && show == 0, "No preset-bank switch");
}
static void show_browser(void *object, browser_abi::Catalog *data, i32 selected,
                         browser_abi::Delegate *delegate, u32 mode) {
    require(object == browser_storage && mode == 0 && data->filesystem == 0,
            "Stock non-filesystem browser API");
#ifdef OPXY_M3_ALT_OWNER
    constexpr u32 rows=2;
#else
    constexpr u32 rows=3;
#endif
    require(data->rows.end - data->rows.begin == rows && data->rows.capacity == data->rows.end,
            "Registered processors plus EQ");
    for (u32 i = 0; i < rows; ++i) {
        const browser_abi::Row &row = data->rows.begin[i];
        require(row.id == static_cast<i32>(i) && row.flags == 0 && row.name.allocator == 0 &&
                    row.name.capacity == 15,
                "Stock inline row ABI");
        require(row.name.length == std::strlen(row.name.text) &&
                    std::strcmp(row.name.text, i==2 ? "probe second" : i ? "probe filter" : "original eq") == 0,
                "Stock labels");
        require(!row.items.begin && !row.items.end && !row.items.capacity && !row.children.begin &&
                    !row.children.end && !row.children.capacity && !row.parent,
                "No presets, folders or borrowed stock catalog storage");
    }
    screen_id = 9;
    active_browser = delegate;
    browser_selected = static_cast<u32>(selected);
    ++browser_opens;
    require(delegate->methods->busy(delegate) == 0 && delegate->methods->page_key(delegate) == 0,
            "Stock navigation enabled");
    browser_abi::Vector<browser_abi::String> options;
    delegate->methods->options(&options, delegate);
    require(!options.begin && !options.end && !options.capacity && options.allocator == 0,
            "Hidden-return vector ABI");
}
static void browser_highlight_id(u32 mode, i32 id) {
    require(active_browser != nullptr, "Stock browser owns selection input");
    active_browser->methods->highlight(active_browser, mode, id);
}
static void browser_close() {
    active_browser->methods->leave(active_browser);
    active_browser = nullptr;
    screen_id = 0;
}
static void browser_click_encoder(u32 encoder) {
    if (!active_browser->methods->click(active_browser, encoder))
        browser_close();
}
static u32 context_words[9];
extern "C" {
u32 sdk_master_stock_buttons(void *c, const u32 *e) {
    ++stock_buttons;
    if (c && e && e[0] == 7)
        static_cast<u32 *>(c)[0x88 / 4] = 1;
    if (c && e && e[0] == 8)
        static_cast<u32 *>(c)[0x88 / 4] = 2;
    return 42;
}
u32 sdk_master_stock_shift_buttons(void *, const u32 *) {
    ++stock_shift_buttons;
    return 24;
}
void sdk_master_stock_turn(void *, u32, const i32 *) {
    ++stock_turns;
}
void sdk_master_stock_frame(void *, i32) {
    ++stock_frames;
}
}
static u32 shift() {
    return shifted;
}
static void send(u32 id, i32 value) {
    sdk_master_receive(123,id,value);
    if(id==opxy::platform::master_filter::commit_id)sent_commit=value;
    if(id==opxy::platform::master_filter::commit_id){sent_id=opxy::platform::master_filter::message_id;sent_packet=opxy::platform::master_filter::legacy_packet();}
}
static i32 step(i32 v, const i32 *e, u32 kind, i32 bound) {
    require(kind == 3 && bound == -1, "Stock continuous stepping ABI");
    return v + e[1] * 0x1000000;
}
static void construct(void *, i32, i32, u32 size, const u32 *color, u32 align) {
    require((size == 14 || size == 20) && align == 0 && (*color == 0xffffffffu || *color == 0xff000000u),
            "Text constructor ABI");
    ++constructors;
}
static void set(void *, const char *) {
}
static void draw_stock(void *, const u32 *c) {
    require(c[0] == 0 && c[10] == 0 && c[11] == 0, "Render context ABI");
    ++draws;
}
static void stroke(i32 *, i32 *, i32 thickness, const u32 *) {
    require(thickness > 0, "Positive stroke");
    ++strokes;
}
static void receive(u32 base, u32 id, i32 value) {
    require(base == 123 && id == 2 && value == 456, "Stock EQ pass through");
    ++stock_receives;
}
static void audio(void *, i32 *l, i32 *r) {
    ++stock_audio;
    for (u32 i = 0; i < 64; ++i) {
        l[i] /= 2;
        r[i] /= 2;
    }
}
static u32 project() {
    return 567;
}
static void dirty() {
    ++dirty_marks;
}
namespace opxy { namespace platform {
Address host_stock_address(Address a) {
    switch (a) {
    case 0x8d585ee8:
        return reinterpret_cast<Address>(&dirty);
    case kScreen:
        return reinterpret_cast<Address>(&screen_id);
    case 0x8c09dc28:
        return reinterpret_cast<Address>(&get_browser);
    case 0x8d550e70:
        return reinterpret_cast<Address>(&get_browser_screen);
    case 0x8d551c48:
        return reinterpret_cast<Address>(&heading);
    case 0x8c0a0b90:
        return reinterpret_cast<Address>(&show_browser);
    case 0x8d5501ec:
        return reinterpret_cast<Address>(&preset_bank);
    case 0x8d51f184:
        return reinterpret_cast<Address>(&shift);
    case 0x8d4dc84c:
        return reinterpret_cast<Address>(&send);
    case 0x8d4d6cc8:
        return reinterpret_cast<Address>(&step);
    case 0x8d600e20:
        return reinterpret_cast<Address>(&construct);
    case 0x8d6011f0:
        return reinterpret_cast<Address>(&set);
    case 0x8d600a5c:
        return reinterpret_cast<Address>(&draw_stock);
    case 0x8d5fe884:
        return reinterpret_cast<Address>(&stroke);
    case 0x8d50eb8c:
        return reinterpret_cast<Address>(&receive);
    case 0x11a02c10:
        return reinterpret_cast<Address>(&audio);
    case 0x8d584210:
        return reinterpret_cast<Address>(&project);
    case 0x86bd0080:
        return reinterpret_cast<Address>(&clock_ticks);
    case 0x860c9b39:
        return reinterpret_cast<Address>(&clock_playing[0]);
    case 0x860c9b3a:
        return reinterpret_cast<Address>(&clock_playing[1]);
    default:
        if (a >= 0x08014dd0 && a < 0x08014dd0 + sizeof(context_words))
            return reinterpret_cast<Address>(context_words) + (a - 0x08014dd0);
        require(false, "Unexpected stock boundary");
        return 0;
    }
}
}} // namespace opxy::platform
namespace opxy { namespace platform { namespace master_processor {
static u32 frames, resets, projects;
void frame(i32) {
    ++frames;
}
void parameter_reset(u32) {
    ++resets;
}
void reset_project() {
    ++projects;
}
}}} // namespace opxy::platform::master_filter
namespace opxy { namespace platform { namespace master_processor {
u32 audio_resets[2],audio_prepares[2],audio_processes[2];
i32 retained[2],prepared_values[2][master::prepared_slots];
bool tail_mode;
// The second processor reads the transport: each call, and the prepares before it.
u32 transport_calls,transport_prepares;
Transport transport_seen;
void reset_audio(){++audio_resets[0];retained[0]=0;}
void reset_second(){++audio_resets[1];retained[1]=0;}
void prepare_audio(Parameters p){++audio_prepares[0];for(u32 i=0;i<master::prepared_slots;++i)prepared_values[0][i]=p[i];}
void prepare_second(Parameters p){++audio_prepares[1];for(u32 i=0;i<master::prepared_slots;++i)prepared_values[1][i]=p[i];}
void second_transport(const Transport& t){++transport_calls;transport_prepares=audio_prepares[1];transport_seen=t;}
void process_probe(u32 which,i32* left,i32* right) {
    ++audio_processes[which];const i32 input=left[0];
    if(tail_mode)for(u32 i=0;i<block_frames;++i)left[i]=right[i]=retained[which];
    retained[which]=input;
}
void process_audio(i32* left,i32* right){process_probe(0,left,right);}
void process_second(i32* left,i32* right){process_probe(1,left,right);}
const master::Processor probe_processor={"probe filter",reset_audio,prepare_audio,process_audio};
const master::Processor second_processor={"probe second",reset_second,prepare_second,process_second};
u32 parameter_count=1;
bool first_active=true;
u32 shift_count=0;
// A shift row as chroma declares one: 6, 6, 6 and 8 choices, defaults 2, 0, 5 and 1.
const char* const shift_labels[]={"a","b","c","d","e","f","g","h"};
const Shift probe_shift[]={{"tone","tone",shift_labels,6,shift_word(2,6)},{"bits","bits",shift_labels,6,shift_word(0,6)},
                           {"rate","rate",shift_labels,6,shift_word(5,6)},{"wave","wave",shift_labels,8,shift_word(1,8)}};
}}} // namespace opxy::platform::master_filter
// Rows 2 and 5, so the processors' numbers are 3 and 6.
const master_processor::Registration* sdkExtensionsMaster(u32 row){
    using namespace master_processor;
    static const Parameter p[]={{"sweep","filter",0x40000000,0,0},{"gain","gain",100,1,0},{"mix","mix",200,2,0},{"mode","mode",0,3,3},{"alternate","alt",300,0,0}};
    static const Parameter other[8]={{"depth","depth",1234,0,0},{"speed","speed",4321,1,0}};
    static Registration first={"probe",&probe_processor,p,1,nullptr};
    static Registration second={"second",&second_processor,other,2,nullptr,nullptr,0,second_transport};
#ifdef OPXY_M3_ALT_OWNER
    second.parameterCount=8;
    second.shift=probe_shift;
    second.shift_count=4;
#endif
    first.shift=shift_count ? probe_shift : nullptr;
    first.shift_count=shift_count;
    first.parameterCount=parameter_count;
    return row==2 && first_active ? &first : row==5 ? &second : nullptr;
}
extern "C" void sdk_project_stock_new() {
}
#include "master_filter_stock_fixture.cpp"
// Stock 8c0b5dc8..5dde selects separate vtable methods for shifted presses.
static u32 press(void *c, const u32 *event) {
    return shifted ? sdk_master_shift_buttons(c, event) : sdk_master_buttons(c, event);
}
int main() {
    lifecycle_fixture::State lifecycle={};lifecycle_fixture::OldState old;
    draw::parameter_reset(lifecycle,5);draw::parameter_reset(old,2);
    require(lifecycle.reset_slot==5,"Shared optional GUI lifecycle callback");
    require(q31::wide(-2147483647 - 1, -2147483647 - 1) == 4611686018427387904LL &&
                q31::wide(-2147483647 - 1, -1) == 2147483648LL &&
                q31::wide(2147483647, 2147483647) == 4611686014132420609LL,
            "Full-width product preserves signed endpoints");
    u32 controller[35] = {};
    u32 key[1] = {7};
    i32 turn[3] = {256, 1, 0};
#ifdef OPXY_M3_ALT_OWNER
    {
        menu.reset();
        controller[34]=1;
        sdk_master_shift_buttons(controller,key);
        browser_highlight_id(0,1);browser_click_encoder(0);
        require(menu.type==3,"M2 filter selected");
        const auto initial=menu.signature();
        key[0]=8;
        sdk_master_buttons(controller,key);
        require(controller[34]==2,"First M3 opens saturator");
        sdk_master_buttons(controller,key);
        require(controller[34]==1 && visible_menu().type==6,"Second M3 opens insert");
        sdk_master_turn(controller,0,turn);
        const i32 depth = insert_menu.values[0];
        require(insert_menu.choice(0) == 2, "M3 has its own Shift defaults");
        shifted = true;
        sdk_master_turn(controller,0,turn);
        shifted = false;
        require(insert_menu.choice(0) == 3 && insert_menu.values[0] == depth, "M3 Shift leaves depth intact");
        const auto saved=insert_menu.signature();
        for (u32 click=10;click<=13;++click) {
            key[0]=click;
            sdk_master_buttons(controller,key);
            for (u32 i=0;i<4;++i)
                require(insert_menu.shown[i]==i+(click%2 ? 0 : 4),"Whole row toggles");
            require(insert_menu.signature()==saved,"Page switch leaves audio intact");
        }
        require(insert_menu.values[0]>1234 && menu.signature()==initial,"Independent editing");
        key[0]=7;
        sdk_master_buttons(controller,key);
        require(visible_menu().type==3,"M2 returns to filter");
        i32 left[64]={},right[64]={};
        for(u32 n=0;n<20;++n)sdk_master_process(nullptr,left,right);
        require(transport_calls == 20 && transport_prepares + 1 == audio_prepares[1], "M3 transport before prepare");
        require(audio_processes[0]==20 && audio_processes[1]==20,"Both run once per block");
        require(prepared_values[1][0]==insert_menu.values[0],"Insert retains edits");
        require(prepared_values[1][parameter_slots] == shift_word(3,6), "M3 Shift reaches prepare");
        pending_insert=insert_state;
        loaded_state(23,{"probe",0,{}});
        require(restore_state(23).type==3 && insert_menu.values[0]>1234,"Both restored");
        require(insert_menu.choice(0) == 3, "Restored insert retains Shift");
        restore_state(24);
        require(insert_menu.choice(0) == 2, "New project resets insert Shift");
        require(insert_menu.values[0]==1234,"No stale insert on next project");
        return 0;
    }
#endif
    shifted = false;
    require(press(controller, key) == 42 && controller[34] == 1, "Shortcut outside EQ delegates");
    sdk_master_frame(nullptr, 16);
    require(stock_frames == 1 && constructors == 0, "Ordinary M2 retains stock EQ screen");
    shifted = true;
    require(press(controller, key) == 1, "Shift M2 reaches shifted method and opens selector on EQ");
    shifted = false; // Shift release goes to stock browser, not MIX.
    sdk_master_frame(nullptr, 16);
    require(active_browser && browser_opens == 1 && browser_selected == 0 && constructors == 0 && draws == 0 && strokes == 0,
            "Stock selector owns rendering; custom selector text is absent");
    browser_highlight_id(0, 1); // Stock left encoder selection is unchanged.
    browser_highlight_id(0, 99);
    browser_highlight_id(1, 0);
    require(sent_packet == 0, "Highlighting never publishes audio changes");
    browser_click_encoder(1);
    require(active_browser != nullptr, "Other clicks retain stock selector");
    browser_click_encoder(0);
    require(!active_browser && sent_id == message_id && Controls::unpack(sent_packet).type == 1,
            "Stock left click confirms replacement through B3");
    sdk_master_receive(123, sent_id, static_cast<i32>(sent_packet));
    sdk_master_frame(nullptr, 16);
    require(master_filter::frames == 1 && constructors == 0,
            "replacement page draws only its panel callback");
    const u32 before = sent_packet;
    sdk_master_turn(controller, 1, turn);
    sdk_master_turn(controller, 2, turn);
    sdk_master_turn(controller, 3, turn);
    require(sent_packet == before && stock_turns == 0, "Only first replacement encoder edits");
    sdk_master_turn(controller, 0, turn);
    require(Controls::unpack(sent_packet).sweep > 512, "First encoder moves replacement sweep");
    key[0] = 11;
    press(controller, key);
    require(Controls::unpack(sent_packet).sweep > 512, "Second encoder click does not alter the filter");
    key[0] = 10;
    press(controller, key);
    require(Controls::unpack(sent_packet).sweep == 512, "First click restores neutral");
    require(master_filter::resets == 1,
            "GUI reset and follow reach presentation state");
    shifted = true;
    key[0] = 7;
    press(controller, key);
    shifted = false;
    require(active_browser && browser_selected == 1, "Stock selector restores current processor");
    browser_highlight_id(0, 0);
    require(active_browser->methods->key(active_browser, key) == 1, "M2 cancellation consumes page key");
    browser_close();
    require(Controls::unpack(sent_packet).type == 1, "Cancel retains current audio selection");
    // Stock left selection can be confirmed by either physical encoder click.
    for (u32 keycode = 10; keycode <= 13; keycode += 3) {
        for (u32 target = 0; target < 2; ++target) {
            shifted = true;
            key[0] = 7;
            press(controller, key);
            shifted = false;
            browser_highlight_id(0, static_cast<i32>(target));
            browser_click_encoder(keycode - 10);
            require(!active_browser && Controls::unpack(sent_packet).type == target,
                    "Left and white clicks both confirm EQ or replacement");
        }
    }
    menu.values[0] = 0x40000000;
    publish();
    sdk_master_receive(123, sent_id, static_cast<i32>(sent_packet));
    i32 l[64], r[64];
    for (u32 block = 0; block < 20; ++block) {
        for (u32 i = 0; i < 64; ++i) {
            l[i] = 10000;
            r[i] = -20000;
        }
        sdk_master_process(nullptr, l, r);
    }
    require(l[63] == 10000 && r[63] == -20000, "replacement centre is stereo dry after transition");
    const u32 calls = stock_audio;
    sdk_master_process(nullptr, l, r);
    require(stock_audio == calls, "Settled replacement bypasses stock EQ");
    sdk_master_receive(123, message_id, -1);
    sdk_master_receive(123, 2, 456);
    // A sender whose audio part is not there yet: no number but the master EQ's own is stored by stock.
    const u32 unclaimed[] = {4, 127, 138, 146, 197, 222, 255};
    for (u32 id : unclaimed) sdk_master_receive(123, id, 4);
    require(stock_receives == 1, "Virtual IDs including malformed snapshots never reach stock setter");
    require(sdk_master_project() == 567 && sent_packet == initial_packet,
            "New project resets GUI and publishes EQ");
    sdk_master_receive(123, message_id, static_cast<i32>(sent_packet));
    for (u32 block = 0; block < 20; ++block) {
        for (u32 i = 0; i < 64; ++i) {
            l[i] = 10000;
            r[i] = -20000;
        }
        sdk_master_process(nullptr, l, r);
    }
    require(l[63] == 5000 && r[63] == -10000, "EQ restored after project change");
    sdk_master_frame(nullptr, 16);
    require(stock_frames == 3, "Original EQ screen restored");
    controller[34] = 2;
    sdk_master_turn(controller, 0, turn);
    require(stock_turns == 1, "Other MIX pages delegate");
    require(stock_buttons == 1, "Handled replacement clicks never reset saved stock EQ");
    shifted = true;
    key[0] = 7;
    for (u32 page = 0; page < 4; ++page) {
        if (page == 1)
            continue;
        controller[34] = page;
        require(press(controller, key) == 24 && controller[34] == page,
                "Shift M2 outside EQ preserves stock shifted behavior");
    }
    require(stock_shift_buttons == 3, "Only unhandled shifted events reach stock shifted method");
    const u32 dirty_before = dirty_marks;
    loaded(567, (1u << 30) | 123u);
    sdk_master_project();
    require(sent_packet == ((1u << 30) | 123u) && legacy_packet() == sent_packet,
            "Project restores selected replacement and position");
    require(master_filter::projects > 1 && dirty_marks == dirty_before,
            "Restore updates presentation without marking dirty");
    controller[34] = 1;
    shifted = false;
    key[0] = 11;
    press(controller, key);
    require(dirty_marks == dirty_before, "Unused click does not dirty project");
    key[0] = 10;
    press(controller, key);
    require(dirty_marks == dirty_before + 1 && Controls::unpack(sent_packet).sweep == 512,
            "Actual neutral reset marks project modified");
    press(controller, key);
    require(dirty_marks == dirty_before + 1, "Repeated neutral reset is not an edit");
    loaded(567, 77);
    sdk_master_project();
    require(sent_packet == 77 && menu.type == 0, "EQ selection retains saved replacement position");
    sdk_master_project();
    require(sent_packet == 512, "Missing companion resets only the extension to EQ/neutral");
    // The same controller accepts unrelated parameters and alternates.
    parameter_count=5;menu.reset();menu.type=3;
    require(menu.values[1]==100 && menu.values[4]==300,"Declared defaults for every parameter");
    menu.click(0);require(menu.shown[0]==4,"Shared alternate convention");
    const i32 alternate_before=menu.values[4];
    sdk_master_turn(controller,0,turn);
    require(menu.values[4]>alternate_before,"Alternate edits its own Q31 slot");
    const i32 enum_before=menu.values[3];sdk_master_turn(controller,3,turn);
    require(menu.values[3]>enum_before && menu.values[3]<0x40000000,"Enum advances one detent");
    menu.values[1]=999;menu.click(1);require(menu.values[1]==100,"Reset uses declared default");
    const State previous=audio_state;
    sdk_master_receive(123,message_id,(21<<10)|(5<<5)|3);
    sdk_master_receive(123,message_id+1,1000);
    sdk_master_receive(123,commit_id,21);
    require(audio_state.values[0]==previous.values[0],"Incomplete snapshot never reaches audio");
    sdk_master_receive(123,message_id,(22<<10)|(5<<5)|3);
    for(u32 i=0;i<5;++i)sdk_master_receive(123,message_id+1+i,1234567+i);
    require(audio_state.values[0]==previous.values[0],"Complete staged snapshot waits for commit");
    sdk_master_receive(123,commit_id,22);
    for(u32 i=0;i<5;++i)require(audio_state.values[i]==static_cast<i32>(1234567+i),"All slots published together");

    // Registry, independent parameter banks and audio-safe lifecycle.
    // `row` of the chooser: they have no gaps, as the numbers do.
    auto choose=[&](u32 row) {
        shifted=true;key[0]=7;controller[34]=1;press(controller,key);shifted=false;
        browser_highlight_id(0,static_cast<i32>(row));browser_click_encoder(0);
        require(menu.type==row*3,"Chooser selects any registered processor");
    };
    auto blocks=[&](u32 count,i32 input) {
        for(u32 b=0;b<count;++b) {
            const u32 a=audio_processes[0],c=audio_processes[1];
            for(u32 i=0;i<block_frames;++i){l[i]=input;r[i]=input;}
            sdk_master_process(nullptr,l,r);
            require(!(audio_processes[0]!=a && audio_processes[1]!=c),"One processor per audio block; no chaining");
        }
    };
    choose(0);blocks(40,0);
    require(!retained[0] && !retained[1],"Deactivated processors discard retained audio");
    tail_mode=true; // Dummy delay: one block of retained audio.
    const u32 reset_a=audio_resets[0];
    choose(1);require(audio_resets[0]==reset_a,"GUI switch never calls audio reset");
    blocks(40,12345);
    require(audio_resets[0]==reset_a+1 && retained[0]==12345,"First activation starts from fresh DSP state");
    menu.values[0]=7654321;publish();blocks(2,12345);
    require(audio_resets[0]==reset_a+1,"Parameter changes preserve DSP state");
    choose(2);require(menu.values[0]==1234 && menu.values[1]==4321,"Second processor has independent defaults");
    const u32 a_before=audio_processes[0],b_before=audio_processes[1];
    blocks(40,6789);
    require(audio_processes[0]>a_before && audio_processes[1]>b_before && !retained[0],"Switch fades old processor then discards its tail");
    menu.values[0]=24680;publish();blocks(1,6789);
    choose(1);require(menu.values[0]==7654321,"Returning restores that processor's control bank");
    blocks(40,0);require(!retained[1],"Second processor discards audio when inactive");
    choose(2);require(menu.values[0]==24680,"Other bank is preserved independently");blocks(40,0);
    // A project reset followed by a parameter update before the next block must
    // retain the reset request, even when the selected processor has not changed.
    blocks(1,1000000000);require(retained[1]!=0,"Delay has audio before project change");
    loaded_state(567,{"second",1,{{"depth",9999}}});
    const u32 reset_b=audio_resets[1];sdk_master_project();
    require(audio_resets[1]==reset_b,"Project publication never resets DSP in GUI/receiver");
    menu.values[0]=8888;publish();blocks(40,0);
    require(audio_resets[1]==reset_b+2 && prepared_values[1][0]==8888 && !retained[1],
            "Project change discards old state and starts clean with the latest controls");
    blocks(1,1000000000);
    choose(0);blocks(40,0);
    const u32 inactive_a=audio_processes[0],inactive_b=audio_processes[1];
    blocks(10,0);
    require(audio_processes[0]==inactive_a && audio_processes[1]==inactive_b,"EQ stops all extension processing after transition");
    choose(2);blocks(1,0);
    require(!retained[1] && l[63]==0,"Reselection cannot replay old audio");

    // The audio clock's transport reaches a processor declaring it, before each prepare.
    clock_ticks=9999;
    const u32 transports=transport_calls;blocks(3,0);
    require(transport_calls==transports+3 && transport_prepares+1==audio_prepares[1],"Transport precedes every prepare");
    require(transport_seen.bpm_x10==1200 && transport_seen.ticks96==9999 && transport_seen.playing,"Audio clock transport");
    for(u32 i=parameter_slots;i<master::prepared_slots;++i)require(prepared_values[1][i]==0,"Undeclared shift slots are zero");
    shifted=true;const i32 depth=menu.values[0];sdk_master_turn(controller,0,turn);
    require(menu.values[0]>depth,"Shift turns a processor without a shift row as before");
    shifted=false;

    // A shift row: Shift turns its choices, the commit carries them, prepare reads stepped words.
    for(u32 n=2;n<=8;++n)for(u32 c=0;c<n;++c)
        require(shift_word(c,n)==shift_row::midpoint(c,n) && shift_choice(shift_word(c,n),n)==c,"Stepped words are an effect's");
    const u32 probe_resets=audio_resets[0];
    shift_count=4;parameter_count=1;menu.reset();choose(1);blocks(40,0);
    require(audio_resets[0]==probe_resets+1,"Processor switch");
    require(menu.choice(0)==2 && menu.choice(1)==0 && menu.choice(2)==5 && menu.choice(3)==1 &&
            menu.values[8]==shift_word(2,6) && menu.values[11]==shift_word(1,8),"Declared shift defaults");
    require(prepared_values[0][8]==shift_word(2,6) && prepared_values[0][9]==shift_word(0,6) &&
            prepared_values[0][10]==shift_word(5,6) && prepared_values[0][11]==shift_word(1,8),"Defaults reach prepare");
    const i32 sweep=menu.values[0];
    i32 up[3]={256,1,0},down[3]={256,-9,0},far[3]={256,20,0};
    shifted=true;
    const u32 dirty_shift=dirty_marks;
    sdk_master_turn(controller,0,up);sdk_master_turn(controller,1,down);sdk_master_turn(controller,7,far);
    require(menu.values[0]==sweep && menu.choice(0)==3 && menu.choice(1)==0 && menu.choice(2)==5 && menu.choice(3)==7,
            "Shift turns choices one per detent, clamped");
    require(dirty_marks==dirty_shift+2,"Only actual shift edits mark the project");
    require((static_cast<u32>(sent_commit)>>10)==((3u*6+0)*6+5)*8+7,"Commit packs the choices, first most significant");
    blocks(1,0);
    require(prepared_values[0][0]==sweep && prepared_values[0][8]==shift_word(3,6) && prepared_values[0][9]==shift_word(0,6) &&
            prepared_values[0][10]==shift_word(5,6) && prepared_values[0][11]==shift_word(7,8),"Prepare reads twelve words");
    shifted=false;sdk_master_turn(controller,0,up);
    require(menu.values[0]==sweep+0x1000000 && menu.choice(0)==3,"Without Shift the encoder edits its parameter");
    shifted=true;key[0]=10;press(controller,key);
    require(menu.values[0]==0x40000000 && menu.choice(0)==3,"Encoder clicks keep their parameter behaviour with Shift");
    shift_count=2;parameter_count=5;shifted=true;
    const i32 mix=menu.values[2];sdk_master_turn(controller,2,up);
    require(menu.values[2]==mix,"Positions beyond the shift row turn nothing while Shift is held");
    shift_count=4;parameter_count=1;shifted=false;
    // Malformed commits keep the previous snapshot; a matching one unpacks every choice.
    const State kept=audio_state;
    sdk_master_receive(123,message_id,(40<<10)|(1<<5)|3);sdk_master_receive(123,message_id+1,555);
    sdk_master_receive(123,commit_id,static_cast<i32>((1728u<<10)|40));
    require(audio_state.values[0]==kept.values[0] && audio_state.values[8]==kept.values[8],"An index beyond the row keeps the snapshot");
    sdk_master_receive(123,message_id,(41<<10)|(1<<5)|3);sdk_master_receive(123,message_id+1,555);
    sdk_master_receive(123,commit_id,static_cast<i32>((1u<<10)|42));
    require(audio_state.values[0]==kept.values[0] && audio_state.values[8]==kept.values[8],"A mismatched sequence keeps the snapshot");
    sdk_master_receive(123,message_id,(43<<10)|(1<<5)|3);sdk_master_receive(123,message_id+1,555);
    sdk_master_receive(123,commit_id,static_cast<i32>((1727u<<10)|43));
    require(audio_state.values[0]==555 && audio_state.values[8]==shift_word(5,6) && audio_state.values[9]==shift_word(5,6) &&
            audio_state.values[10]==shift_word(5,6) && audio_state.values[11]==shift_word(7,8),"A matching commit unpacks every choice");
    // Processor banks and projects keep the row.
    choose(2);require(menu.choice(0)==0 && menu.values[8]==0,"A processor without a row has no choices");
    choose(1);require(menu.choice(0)==3 && menu.choice(3)==7,"Its bank keeps the shift row");
    loaded_state(567,{"probe",1,{{"wave",shift_word(4,8)}}});
    sdk_master_project();
    require(menu.type==3 && menu.choice(0)==2 && menu.choice(3)==4 &&
            (static_cast<u32>(sent_commit)>>10)==((2u*6+0)*6+5)*8+4 && audio_state.values[11]==shift_word(4,8),
            "A project restores and publishes the shift row");
    shift_count=0;parameter_count=5;
    // A processor whose file is not active, or not yet: the EQ plays, and the choice waits and is saved as it was.
    first_active=false;
    Saved saved;
    auto kept_is=[&](const char* owner,i32 value) {
        return save_state(saved) && !std::strcmp(saved.owner,owner) && saved.count==2 &&
               !std::strcmp(saved.values[0].id,"sweep") && saved.values[0].value==value && saved.values[1].value==7;
    };
    loaded_state(567,{"probe",2,{{"sweep",1111},{"gain",7}}});sdk_master_project();
    require(menu.type==0 && kept_is("probe",1111),"A project's absent processor is kept");
    sdk_master_loaded();
    require(menu.type==0 && kept_is("probe",1111),"Still absent after the loader's start");
    first_active=true;sdk_master_loaded();
    require(menu.type==3 && menu.values[0]==1111 && menu.values[1]==7 && menu.values[2]==200,"Taken once it is active");
    blocks(40,0);require(audio_state.type==3 && prepared_values[0][0]==1111,"And published to the audio");
    menu.values[0]=2222;
    require(save_state(saved) && !std::strcmp(saved.owner,"probe") && saved.count==5 && saved.values[0].value==2222,"What plays is saved after that");
    sdk_master_loaded();require(menu.type==3 && menu.values[0]==2222,"What plays stays when nothing waits");
    first_active=false;
    loaded_state(567,{"eq",2,{{"sweep",3333},{"gain",7}}});sdk_master_project();
    require(menu.type==0 && kept_is("eq",3333),"The EQ's kept values wait for their processor too");
    first_active=true;sdk_master_loaded();require(menu.type==0 && menu.values[0]==3333,"And are taken");
    first_active=false;
    loaded_state(567,{"probe",2,{{"sweep",4444},{"gain",7}}});sdk_master_project();
    first_active=true;choose(0);require(save_state(saved) && !std::strcmp(saved.owner,"eq"),"A choice made meanwhile replaces it");
    loaded_state(567,{"probe",2,{{"sweep",4444},{"gain",7}}});sdk_master_project();
    sdk_project_new();sdk_master_project();
    require(save_state(saved) && !std::strcmp(saved.owner,"eq"),"A new project has none");

}
