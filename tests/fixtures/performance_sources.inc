// Run a real control callback against simulated GUI dispatch and the stock setter.
namespace {
using Sources = opxy::track_control::PerformanceSources;
using Encoder = opxy::hardware::Encoder;
constexpr auto k4 = Encoder::White;
constexpr auto k1 = Encoder::DarkGray;
#define TEST_SOURCE(x) require(bool(x), #x)
Sources expired;
opxy::track_control::PitchContact contact;
opxy::track_control::AuxGestures gestures;
bool padRequest, tryEdit, submitted, laneLocked, laneLfo;
u32 midiValue, listenCc = 15, afterRead;
i32 desired = 0x40000000;
void controller(Sources io) {
    expired = io;
    gestures = io.gestures();
    TEST_SOURCE(!io.gestures().turns[3]);
    const auto cc = io.midi(listenCc);
    midiValue = cc ? cc.value() : 999;
    TEST_SOURCE(!io.midi(listenCc));
    contact = io.pad(padRequest);
    if (afterRead == 1) ++project_bytes[6];
    if (afterRead == 2) ++hostGeneration;
    if (afterRead == 3) ++pattern[11];
    if (afterRead == 4) selected = 2;
    if (afterRead == 5) mute_flags(0,11) |= 2;
    if (afterRead == 6) foreground = kPlayerController;
    if (afterRead == 7) aux_engines[11] = 0;
    if (afterRead == 8) project_loading = 1;
    if (afterRead == 9) auxTab = 3;
    if (afterRead == 10) sdk_control_forget();
    TEST_SOURCE(!io.edit(k1, 21));
    TEST_SOURCE(!io.edit(k4, -1));
    submitted = tryEdit && io.edit(k4,desired);
    TEST_SOURCE(!io.edit(k4,desired));
    const auto lane = io.lane(k4);
    laneLocked = lane && lane.value().hasLocks;
    laneLfo = lane && lane.value().lfoTarget;
    TEST_SOURCE(!io.lane(static_cast<Encoder>(9)));
}
void startPerformance() {
    sdk_control_forget();
    sdk_aux.engine = aux_engine;
    sdk_aux.tick = aux_tick;
    aux_engines[11] = 42;
    selected = 11;
    foreground = kAuxControllerVtable;
    performanceScript = controller;
    serviceTick();
}
void padSample(i32 pressure) {
    physicalPad = pressure;
    sdk_aux_pitch_contact(9,2,pressure,17);
}
bool turnK4(i32 delta=1) {
    const i32 event[3] = {delta,1,0};
    return sdk_performance_turn(11,3,event);
}
int checkSources() {
    startPerformance();
    tryEdit = true;
    TEST_SOURCE(!expired.lane(k4) && !expired.edit(k4, 33));
    TEST_SOURCE(!opxy::track_control::Overlay(overlay, {}).performance().lane(k4));
    // Only the configured 7-bit CC on the routed AUX host can be consumed.
    sdk_aux_midi_control(11,14,39);
    sdk_aux_midi_control(2,15,12);
    sdk_aux_midi_control(11,15,128);
    TEST_SOURCE(stockCCs == 3 && stockNumber == 15 && stockAmount == 128);
    sdk_aux_midi_control(11,15,127);
    sdk_aux_midi_control(11,15,0);
    serviceTick();
    TEST_SOURCE(!midiValue && !submitted && !sets && stockCCs == 3);
    serviceTick();
    TEST_SOURCE(midiValue == 999);
    sdk_aux_midi_control(11,15,77);
    listenCc = 16;
    serviceTick();
    TEST_SOURCE(midiValue == 999);
    sdk_aux_midi_control(11,15,55);
    sdk_aux_midi_control(11,16,56);
    serviceTick();
    TEST_SOURCE(stockCCs == 4 && midiValue == 56);
    listenCc = 15;
    serviceTick();
    // A held stock contact and its release stay together. The next press belongs to AUX.
    padSample(-600);
    padRequest = true;
    serviceTick();
    TEST_SOURCE(contact.waiting && !contact.owned && !contact.pressure);
    padSample(0);
    serviceTick();
    TEST_SOURCE(stockPads == 2 && contact.owned && !contact.pressure);
    padSample(10000);
    serviceTick();
    TEST_SOURCE(contact.owned && contact.pressure == 8191 && !sets);
    padRequest = false;
    serviceTick();
    TEST_SOURCE(!contact.owned && contact.waiting);
    padRequest = true;
    serviceTick();
    TEST_SOURCE(!contact.owned && contact.waiting);
    padSample(0);
    padSample(-321);
    serviceTick();
    TEST_SOURCE(contact.owned && contact.pressure == -321 && stockPads == 2);
    // A fresh project cannot inherit the tail of an old gesture.
    sdk_control_forget();
    serviceTick();
    TEST_SOURCE(!contact.owned && contact.waiting);
    padSample(0);
    padRequest = false;
    serviceTick();
    padSample(8);
    padSample(0);
    TEST_SOURCE(stockPads == 4 && !sets);
    cv_lfo_on = 1;
    telemetry25 = 0xab030000u;
    serviceTick();
    TEST_SOURCE(laneLfo && !laneLocked && !sets);
    telemetry25 = 0xab020001u;
    serviceTick();
    TEST_SOURCE(!laneLfo);
    auxMasks[0][127] = 1u << 3;
    serviceTick();
    TEST_SOURCE(laneLocked && !sets);
    auxMasks[0][127] = 0;
    // A physical turn can submit once even with concurrent MIDI, modulation and playback.
    armed = true;
    playing[0] = 1;
    telemetry25 = 0xab030010u;
    sdk_aux_midi_control(11,15,75);
    TEST_SOURCE(turnK4(6));
    shift = 1;
    TEST_SOURCE(turnK4(-2));
    shift = 0;
    serviceTick();
    TEST_SOURCE(gestures.turns[3] == 4 && gestures.plain[3] == 6 && gestures.modified[3] == -2);
    TEST_SOURCE(midiValue == 75 && laneLfo && laneLocked && submitted);
    TEST_SOURCE(sets == 1 && recorded == 1 && auxSaved[0][3] == desired);
    serviceTick();
    TEST_SOURCE(!submitted && !gestures.turns[3] && sets == 1 && recorded == 1);
    // A stock BAR chord must reach the native erase handler, even with its own foreground.
    held_keys = 1u << 25;
    foreground = kPlayerController;
    TEST_SOURCE(sdk_performance_key(11,7) == 2);
    held_keys = 0;
    foreground = kAuxControllerVtable;
    auxMasks[0][0] = 0; // stock erase result
    serviceTick();
    TEST_SOURCE(!laneLocked && !submitted);
    // M2 and M3 use their own UI. A queued movement cannot cross a page change.
    for (u32 next : {2u,3u,1u}) {
        TEST_SOURCE(turnK4() && sdk_performance_key(11,5+next)==1);
        sdk_synth_queue_page_key(11, next);
        serviceTick();
        page_key = 0;
        TEST_SOURCE(!gestures.turns[3] && !submitted);
        TEST_SOURCE(turnK4());
        serviceTick();
        TEST_SOURCE(gestures.turns[3] == 1 && submitted == (next==1));
    }
    armed = false;
    TEST_SOURCE(turnK4(0x7fffffff) && turnK4(2));
    serviceTick();
    TEST_SOURCE(gestures.turns[3] == 32767 && recorded == 2 && submitted);
    TEST_SOURCE(turnK4() && sdk_performance_key(11,13)==1 && sdk_performance_key(11,13)==1);
    serviceTick();
    TEST_SOURCE(gestures.clicks == 8 && gestures.repeated == 8 && !submitted);
    shift = 1;
    TEST_SOURCE(sdk_performance_key(11,11)==1);
    shift = 0;
    TEST_SOURCE(sdk_performance_key(11,12)==1);
    serviceTick();
    TEST_SOURCE(gestures.clicks == 6 && gestures.modifiedClicks == 2);
    serviceTick();
    TEST_SOURCE(!gestures.modifiedClicks);
    const auto before = sets;
    for (afterRead=1; afterRead<=10; ++afterRead) {
        TEST_SOURCE(turnK4());
        serviceTick();
        TEST_SOURCE(!submitted && sets == before);
        aux_engines[11] = 42;
        selected = 11;
        project_bytes[6] = project_loading = pattern[11] = mute_flags(0,11) = auxTab = 0;
        foreground = kAuxControllerVtable;
        const u32 reason = afterRead;
        afterRead = 0;
        serviceTick();
        afterRead = reason;
    }
    afterRead = 0;
    TEST_SOURCE(turnK4());
    sdk_aux_midi_control(11,15,65);
    ++project_bytes[6];
    TEST_SOURCE(turnK4()); // stale owner, do not fall through to stock
    serviceTick();
    TEST_SOURCE(midiValue == 999 && !gestures.turns[3] && !submitted);
    mute_flags(1,11) = 2;
    sdk_aux_midi_control(11,15,88);
    serviceTick();
    TEST_SOURCE(midiValue == 999 && stockCCs == 4 && !laneLfo);
    mute_flags(1,11) = 0;
    performanceScript = nullptr;
    serviceTick();
    sdk_aux_midi_control(11,15,59);
    TEST_SOURCE(stockCCs == 5 && !turnK4() && sets == before);
    std::puts("Performance sources ok");
    return 0;
}
} // namespace
