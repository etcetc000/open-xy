// Transport, cancellation and panel lifecycle. Included by PerformanceStock.inc.
void close(bool stopped = false)
{
    state.stop = true;
#ifdef OPXY_MICROPHONE
    if (auto owner = microphone()) {
        if (auto reset = owner().reset) {
            reset(stopped);
        }
    }
#else
    (void)stopped;
#endif
#ifdef OPXY_PANEL
    tap = {};
#ifdef OPXY_EDITOR
    if (stopped && focused && valid()) {
        const auto saved = focused;
        const bool retained = offer(saved, {Action::TransportStop, state.selected});
        if (!retained || focused != saved) {
            cancel();
        }
    } else
#endif
        cancel();
#endif
#ifdef OPXY_EDITOR
    if (!stopped) {
        copies::reset();
    }
#endif
    {
        Guard guard(Scope::Router);
        if (auto cb = route()) {
            cb(state, nullptr, terminal);
        }
    }
    for (u32 t = 0; t < tracks; ++t) {
#ifdef OPXY_MICROPHONE
        releaseInput(t);
#endif
        drain(t);
        replaced.forget(t);
    }
    notify(nullptr);
    project = 0;
}
void tick(u32 delta, bool stop, bool update)
{
    if (current != Scope::Idle) {
        return;
    }
    Guard guard(Scope::Closing);
    Frame next{};
    u32 id{};
    const bool available = !stop && read(next, id);
    if (project && (!available || id != project || state.generation != next.generation)) {
        close(stop);
    }
    if (!available) {
        return;
    }
    const auto muted = next.muted & ~state.muted;
    project = id;
    state = next;
    state.delta1920 = delta;
    state.update = update;
    for (u32 t = 0; t < tracks; ++t) {
        if (muted & (1u << t)) {
#ifdef OPXY_MICROPHONE
            releaseInput(t);
#endif
            drain(t);
        }
    }
    {
        Guard lock(Scope::Router);
        if (auto cb = route()) {
            cb(state, nullptr, terminal);
        }
    }
    notify(nullptr);
    if (!update) {
        return;
    }
#ifdef OPXY_PANEL
#ifdef OPXY_EDITOR
    tempo.advance(state.micros);
#endif
    if (deferred.pending()) {
        flushInputs();
    }
    if (tap.ready) {
        if (focused || state.selected != tap.track || state.micros - tap.at > 120000) {
            tap = {};
        } else if (!word(kScreen) && byte(kInputEnabled)) {
            Input press{Action::TrackTap, state.selected, 0, 0, 0, state.micros};
            press.page = tap.page;
            tap = {};
            for (u32 i = 0; const auto cb = panel(i); ++i) {
                if (offer(cb, press)) {
                    break;
                }
            }
        }
    }
    if (focused) {
        if (word(kScreen) || !byte(kInputEnabled) || state.selected >= tracks) {
            cancel();
        } else {
            offer(focused,
                  {Action::Frame, state.selected, 0, 0, 0, state.micros, false, shift_held()});
        }
    }
#endif
#ifdef OPXY_MICROPHONE
    pollMicrophone();
    if (auto provider = microphone()) {
        const auto& api = provider();
        Guard in(Scope::Input);
        if (api.update) {
            const ::opxy::performance::Keys input{hold,
                                                  availableKey,
                                                  lowest,
                                                  settings,
                                                  state.selected < tracks && !word(kScreen),
                                                  idleStorage(),
                                                  moveKey};
            api.update(state, input);
        }
    }
#endif
#ifdef OPXY_EDITOR
    if (auto edit = editor()) {
        Guard out(Scope::Audition);
        const Copies api{copies::pin,      copies::commit, copies::undo, audition,
                         copies::appended, editorSettings, idleStorage()};
        copies::editing = true;
        edit(state, api);
        copies::editing = false;
    }
#endif
}
} // namespace
#ifdef OPXY_PROJECTRECORD
void clearLive()
{
    if (project && current == Scope::Idle) {
        Guard holdGuard(Scope::Closing);
        close();
    }
}
#endif
#ifdef OPXY_PANEL
void draw()
{
    if (!focused || !valid() || changing || drawing) {
        return;
    }
    const u32 track = byte(kSelectedTrack), page = word(kInstrumentPage);
    if (word(kScreen) || !byte(kInputEnabled) || track >= tracks || page >= 4) {
        cancel();
        return;
    }
    Surface target{span, page + 1, retained::present};
    budget = 16384;
#if defined(OPXY_MICROPHONE) || defined(OPXY_EDITOR)
    target.tile = retained::tile;
    retained::icon.width = 0;
    retained::used = 0;
    retained::overflow = false;
#endif
    drawing = true;
    offer(focused, {Action::Draw, track, 0, 0, 0, now(), false, shift_held(), &target});
    drawing = false;
}
u32 panelPage(u32 source)
{
    retained::painting = false;
    if (!source || !focused || !valid() || changing || drawing || word(kScreen) ||
        !byte(kInputEnabled) || byte(kSelectedTrack) >= 8 || word(kInstrumentPage) >= 4) {
        return 0;
    }
    if (!retained::available()) {
        cancel();
        return 0;
    }
    if (source == retained::slot) {
        return 0;
    }
    draw();
    return retained::painting && focused ? retained::slot : 0;
}
bool instrumentTurn(u32 index, const i32* values)
{
    if (!focused || index >= 8 || !values || (!values[0] && !values[1])) {
        return false;
    }
    return turn(byte(kSelectedTrack), index, values, shift_held());
}
bool turn(u32 track, u32 index, const i32* v, bool shift)
{
    if (!focused || !valid() || word(kScreen) || !byte(kInputEnabled) || !v || (!v[0] && !v[1]) ||
        (index >= 24 && (index < 32 || index >= 36))) {
        return false;
    }
    // Match the GUI selection used for focus and key events. A stock
    // turn can address another track while the active instrument changes.
    const u32 selected = byte(kSelectedTrack);
    if (selected >= tracks || track != selected || selected != state.selected) {
        return false;
    }
    if (deferred.owns && (drawing || deferred.pending())) {
        deferred.queue({index, v[0], v[1], true, false, shift});
        return true;
    }
    return offer(focused, {Action::Turn, selected, index, v[0], v[1], now(), false, shift});
}
#endif
