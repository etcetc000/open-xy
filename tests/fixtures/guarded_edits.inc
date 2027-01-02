// Runs in the real GUI tick. The scripted controller changes one condition between
// submission and commit. Stock setters and the lock/overlay state remain observable.
namespace {
using Editor = opxy::track_control::GuardedEdits;
using Edit = opxy::track_control::StoredEdit;
using Writer = opxy::track_control::Overlay;
using opxy::hardware::InstrumentTrack;
using opxy::hardware::TrackWord;
const opxy::platform::SynthShift registeredShift{7, {3, 0, 1, 0, 0, 0, 5, 1}, {1, 48, 0, 50, 20, 42, 3, 0}, nullptr};
const opxy::platform::SynthShift fullRow{8, {}, {}, nullptr};
const opxy::platform::SynthControls registered[] = {
    {reinterpret_cast<const char*>(80), ready, {0, 1, 2, 3, 4, 5, 6, 7}, 0, {}, nullptr,
     false, false, 0, 0, 0, {}, nullptr, {}, &registeredShift},
    {reinterpret_cast<const char*>(81), ready, {0, 1, 2, 3, 4, 5, 6, 7}, 0, {}, nullptr,
     false, false, 0, 0, 0, {}, nullptr, {}, &fullRow}};
#define VERIFY(x) require(bool(x), #x)
InstrumentTrack instrument(u32 i) { return InstrumentTrack::fromNumber(i+1).value(); }
TrackWord parameter(u32 i) { return TrackWord::fromIndex(i).value(); }
Edit receipts[16], prior, fresh;
Editor borrowed;
u32 results, appliedCount, order[16], reason;
bool success[16];
void completed(u32 tag, bool appliedOk, const Edit& receipt) {
    VERIFY(tag < 16 && results < 16);
    order[results++] = tag;
    success[tag] = appliedOk;
    if (appliedOk) ++appliedCount;
    if (!appliedOk) VERIFY(!receipt.confirmed());
    receipts[tag] = receipt;
    VERIFY(!borrowed.read(instrument(0),parameter(0)));
    VERIFY(!sdk_control_edits().restore(receipt, 0, completed));
}
void step(void (*script)(Editor, Writer&), u32 expected, u32 ok) {
    editScript = script;
    results = appliedCount = writes = 0;
    serviceTick();
    editScript = nullptr;
    VERIFY(results == expected && appliedCount == ok);
    for (u32 i=0; i<results; ++i) VERIFY(order[i] == i);
}
Edit read(Editor editor, u32 t=0, u32 word=0) {
    auto cell = editor.read(instrument(t),parameter(word));
    VERIFY(cell);
    return cell.value();
}
void firstEdit(Editor e, Writer&) {
    borrowed = e;
    fresh = read(e);
    VERIFY(!fresh.confirmed() && !e.restore(fresh, 0, completed));
    VERIFY(!e.write({}, 13, 0, completed) && !e.write(fresh, -1, 0, completed));
    VERIFY(!e.write(fresh, 12, 0, nullptr));
    VERIFY(!e.write(fresh, fresh.value(), 0, completed));
    VERIFY(e.write(fresh, fresh.value() == 40 ? 41 : 40, 0, completed));
}
void undo(Editor e, Writer&) { VERIFY(e.restore(prior, 0, completed)); }
void refuse(Editor e, Writer&) { VERIFY(!e.restore(prior, 0, completed)); }
void interrupt(Editor e, Writer&) {
    VERIFY(e.write(read(e), 123, 0, completed));
    switch (reason) {
    case 0: ++project_bytes[6]; break;
    case 1: ++pattern[0]; break;
    case 2: ++pattern[11]; break;
    case 3: ++engines[0]; break;
    case 4: ++filters[0][0]; break;
    case 5: mute_flags(0,11) |= 2; break;
    case 6: mute_flags(0,0) |= 2; break;
    case 7: aux_engines[11] = 0; break;
    case 8: ++generation; break;
    case 9: allocation[0] = 1; break;
    case 10: bases[0][0] = 21; break;
    case 11: project_loading = 1; break;
    case 12: pattern_unavailable = true; break;
    case 13: sdk_control_forget(); break;
    case 14: project_word = 0; break;
    }
}
}
extern "C" {
const opxy::platform::SynthControls* sdk_synth_controls = registered;
opxy::u32 sdk_synth_control_count = 2;
}

static int checkGuardedEdits() {
    sdk_aux.engine = aux_engine;
    sdk_aux.tick = aux_tick;
    aux_engines[11] = 42;
    for (auto& n : allocation) n = 2;
    for (u32 t=0; t<8; ++t) engines[t] = 80;
    bases[0][0] = value(0,0) = 20;
    // Acceptance never gives a restore capability. A commit must revalidate every condition.
    for (reason=0; reason<15; ++reason) {
        step(interrupt, 1, 0);
        VERIFY(bases[0][0] == (reason == 10 ? 21u : 20u) && value(0,0) == 20 && !writes);
        project_bytes[6] = 0;
        pattern[0] = pattern[11] = filters[0][0] = 0;
        mute_flags(0,11) = mute_flags(0,0) = 0;
        allocation[0] = 2;
        aux_engines[11] = 42;
        engines[0] = 80;
        bases[0][0] = 20;
        project_loading = 0;
        pattern_unavailable = false;
        project_word = kProjectAt;
    }
    for (u32 t=0;t<8;++t) {
        pattern[t]=t%2;
        m3Switch[t][pattern[t]]=1;
        m3Switch[t][1-pattern[t]]=0;
    }
    step([](Editor e, Writer&) {
        borrowed=e;
        for (u32 t=0;t<8;++t) {
            const auto enabled=e.filterActive(instrument(t));
            VERIFY(enabled && enabled.value());
        }
        VERIFY(e.write(read(e,0,16), 91, 0, completed));
        m3Switch[0][0]=0;
    },1,0);
    VERIFY(!bases[0][16] && !writes && !borrowed.filterActive(instrument(0)));
    step([](Editor e, Writer&) {
        VERIFY(e.filterActive(instrument(0)) && !e.filterActive(instrument(0)).value());
        VERIFY(e.write(read(e,0,20), 81, 0, completed));
    },1,1);
    VERIFY(bases[0][20]==81 && !m3Switch[0][0]);
    // The following capacity checks write all filter parameters on two active patterns.
    for (u32 t=0;t<8;++t) { pattern[t]=0; for(auto& active:m3Switch[t]) active=1; }
    step(firstEdit, 1, 1);
    VERIFY(writes == 1 && !sets && bases[0][0] == 40 && value(0,0) == 40);
    prior = receipts[0];
    VERIFY(prior.confirmed() && prior.original() == 20 && prior.value() == 40);
    VERIFY(!borrowed.restore(prior, 0, completed));
    // Two scenes share a single pattern. A sweep can continue and still restore its starting value.
    ++project_bytes[6];
    step([](Editor e, Writer&) {
        const auto now = read(e);
        VERIFY(!now.sameContext(prior) && now.samePattern(prior) && now.sameRevision(prior));
        VERIFY(!borrowed.isMuted(instrument(0)) && !borrowed.layout(instrument(0)));
#ifdef OPXY_INSTRUMENT_MAPPING
        const auto view = sdk_control_edits().layout(instrument(0));
        VERIFY(view && !view.value().secondBank && view.value().filter == filters[0][pattern[0]]);
        VERIFY(view.value().positions[2].alternate.value().index() == 6);
#endif
        VERIFY(e.isMuted(instrument(0)) && !e.isMuted(instrument(0)).value());
        VERIFY(!borrowed.write(now, 77, 0, completed));
        VERIFY(e.write(prior, 60, 0, completed));
    }, 1, 1);
    VERIFY(receipts[0].original() == 20 && receipts[0].value() == 60);
    step(refuse, 0, 0);
    prior = receipts[0];
    second_bases[0][0] = value(0,0) = 77;
    pattern[0] = 1;
    step([](Editor e, Writer&) {
        VERIFY(!read(e).samePattern(prior) && !e.write(prior, 90, 0, completed));
        VERIFY(e.restore(prior, 0, completed));
    }, 1, 1);
    VERIFY(!receipts[0].confirmed() && bases[0][0] == 20 && second_bases[0][0] == 77);
    VERIFY(!writes && value(0,0) == 77);
    pattern[0] = project_bytes[6] = 0;
    value(0,0) = 20;
    step(refuse, 0, 0);
    // A user edit arriving after an accepted restore cannot be overwritten.
    step(firstEdit, 1, 1);
    prior = receipts[0];
    step([](Editor e, Writer& w) { undo(e,w); bases[0][0] = value(0,0) = 91; }, 1, 0);
    VERIFY(!writes && value(0,0) == 91 && bases[0][0] == 91);
    step(refuse, 0, 0);
    // Dropping a slot and reusing it with identical values and models invalidates old receipts.
    step(firstEdit, 1, 1);
    prior = receipts[0];
    allocation[0] = 1;
    step(nullptr, 0, 0);
    allocation[0] = 2;
    step(refuse, 0, 0);
    step(firstEdit, 1, 1);
    prior = receipts[0];
    aux_engines[11] = 0;
    step(nullptr, 0, 0);
    aux_engines[11] = 42;
    step(refuse, 0, 0);
    step(firstEdit, 1, 1);
    prior = receipts[0];
    ++generation;
    step(refuse, 0, 0);
    // An active step owns live audio even if its value equals the stored word.
    playing[0] = 1;
    bases[0][0] = 20;
    sdk_param_step_set(kProject, 0, 0, 20);
    step(firstEdit, 1, 1);
    prior = receipts[0];
    VERIFY(!writes && !sets && bases[0][0] == 40 && value(0,0) == 20);
    step(undo, 1, 1);
    VERIFY(!writes && bases[0][0] == 20);
    playing[0] = 0;
    plan({{0,0,0,98}});
    step(nullptr, 0, 0);
    step(firstEdit, 1, 1);
    VERIFY(value(0,0) == 98 && !writes && bases[0][0] == 40);
    plan({});
    step(nullptr, 0, 0);
    VERIFY(value(0,0) == 40);
    bases[0][36] = value(0,36) = 0x10000000u;
    // Materialize the registered defaults, then change an independent sibling before BYPASS.
    step([](Editor e, Writer&) {
        VERIFY(!e.read(instrument(0),parameter(36)) && !e.read(instrument(0),parameter(57)));
        VERIFY(!e.readShift(instrument(0),2) && !e.readShift(instrument(0),7) && !e.readShift(instrument(0),8));
        auto a = e.readShift(instrument(0),0), b = e.readShift(instrument(0),1);
        VERIFY(a && b && a.value().value() == 1 && b.value().value() == 48);
        VERIFY(!e.write(a.value(),3,0,completed) && !e.write(b.value(),101,0,completed));
        VERIFY(e.write(a.value(),2,0,completed) && e.write(b.value(),80,1,completed));
        VERIFY(e.write(e.readShift(instrument(0),6).value(),1,2,completed));
    }, 3, 3);
    VERIFY(bases[0][36] == (0x50000000u | 2u | (80u<<7) | (50u<<21)));
    prior = receipts[0];
    const auto other = receipts[1];
    bases[0][36] = value(0,36) = 0x50000000u | 2u | (96u<<7) | (50u<<21);
    step(undo, 1, 1);
    VERIFY(bases[0][36] == (0x50000000u | 1u | (96u<<7) | (50u<<21)));
    prior = other;
    step(refuse, 0, 0);
    // Shift playback can diverge from storage without setting a word lock bit.
    value(0,37) = 123;
    prior = receipts[2];
    step(undo, 1, 1);
    VERIFY(!writes && value(0,37) == 123 && ((bases[0][37] >> 14) & 127) == 3);
    // A real Shift turn can return to the same value between ticks. Only its field loses ownership.
    step([](Editor e, Writer&) {
        VERIFY(e.write(e.readShift(instrument(0),0).value(), 0, 0, completed));
        VERIFY(e.write(e.readShift(instrument(0),1).value(), 25, 1, completed));
    }, 2, 2);
    sdk_control_shift_edited(0,0);
    prior = receipts[0];
    step([](Editor e, Writer& w) {
        const auto now = e.readShift(instrument(0),0).value();
        VERIFY(now.value() == prior.value() && !now.sameRevision(prior));
        refuse(e, w);
    }, 0, 0);
    prior = receipts[1];
    step(undo, 1, 1);
    VERIFY(bases[0][36] == (0x50000000u | (96u<<7) | (50u<<21)));
    // Two accepted writes to the same snapshot are ordered, only the first can win.
    step([](Editor e, Writer&) {
        auto s = read(e);
        VERIFY(e.write(s, 44, 0, completed) && e.write(s, 88, 1, completed));
    }, 2, 1);
    VERIFY(success[0] && !success[1] && bases[0][0] == 44);
    // Shared budget, first a legacy write, then 15 guarded requests.
    step([](Editor e, Writer& w) {
        const auto s = read(e);
        VERIFY(w.store(instrument(0),parameter(0),101) && e.write(s,50,0,completed));
        for (u32 i=1;i<15;++i) VERIFY(e.write(read(e,i%8,1+i/8),55,i,completed));
        VERIFY(!e.write(read(e,0,4),60,15,completed));
    }, 15, 14);
    VERIFY(!success[0] && bases[0][0] == 101 && sets == 1);
    // A full eight-track sweep and a partial return. Unselected tracks stay as the player left them.
    step([](Editor e, Writer& w) {
        for (u32 i=0;i<16;++i) {
            const auto v = read(e,i/2,16+i%2);
            VERIFY(e.write(v,100+i,i,completed));
        }
        VERIFY(!e.write(read(e,0,3),23,16,completed) && !w.store(instrument(7),parameter(7),7));
    }, 16, 16);
    for (u32 i=0;i<16;++i) VERIFY(bases[i/2][16+i%2] == 100+i && receipts[i].confirmed());
    step([](Editor e, Writer&) {
        for (u32 i=0;i<12;++i) VERIFY(e.restore(receipts[i],i,completed));
    }, 12, 12);
    for (u32 i=0;i<16;++i) VERIFY(bases[i/2][16+i%2] == (i<12 ? 0u : 100u+i));
    VERIFY(!bases[7][7] && !bases[0][3]);
    // A snapshot expires after the callback, a receipt survives until kept or superseded.
    step([](Editor e, Writer&) { fresh = read(e); }, 0, 0);
    step([](Editor e, Writer&) { VERIFY(!e.write(fresh, 33, 0, completed)); }, 0, 0);
    step(firstEdit, 1, 1);
    prior = receipts[0];
    sdk_param_edit_set(kProject, 0, 0, 91);
    sdk_param_edit_set(kProject, 0, 0, prior.value());
    step(refuse, 0, 0);
    step(firstEdit, 1, 1);
    prior = receipts[0];
    engines[0] = 81;
    step(nullptr, 0, 0);
    engines[0] = 80;
    step(refuse, 0, 0);

    // Two full banks of eight tracks, including both packed words. No eviction at capacity.
    sdk_control_forget();
    static Edit history[2 * 8 * 44];
    static u32 batch;
    for (u32 t=0; t<8; ++t) {
        engines[t] = 81;
        allocation[t] = 3;
    }
    for (batch=0; batch<704; batch+=16) {
        for (u32 t=0; t<8; ++t) pattern[t] = batch / 352;
        step([](Editor e, Writer&) {
            for (u32 i=0; i<16; ++i) {
                const u32 field = (batch+i)%44;
                const auto t = instrument((batch+i)/44%8);
                const auto cell = field < 36 ? e.read(t,parameter(field)) : e.readShift(t,field-36);
                VERIFY(cell);
                VERIFY(e.write(cell.value(), cell.value().value() == 7 ? 8 : 7, i, completed));
            }
        },16,16);
        for (u32 i=0; i<16; ++i) history[batch+i] = receipts[i];
    }
    pattern[0] = 2;
    step(firstEdit, 1, 0);
    VERIFY(!writes && !third_bases[0][0]);
    step([](Editor e, Writer& w) {
        VERIFY(e.keep(history[0]) && !e.keep(history[0]));
        firstEdit(e,w);
    }, 1, 1);
    prior = receipts[0];
    step(undo, 1, 1);
    VERIFY(!third_bases[0][0] && bases[0][0] == static_cast<u32>(history[0].value()));
    for (batch=0; batch<704; batch+=16) {
        const u32 n = batch ? 16 : 15;
        step([](Editor e, Writer&) {
            u32 tag = 0;
            for (u32 i=batch ? 0 : 1; i<16; ++i) VERIFY(e.restore(history[batch+i],tag++,completed));
        },n,n);
    }
    prior = history[703];
    step(refuse, 0, 0);
    std::puts("Guarded edits ok");
    return 0;
}
