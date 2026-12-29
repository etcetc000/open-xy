/// @file

#include "StockBrowser.hpp"

namespace opxy { namespace platform { namespace stock_browser { namespace detail {
namespace {
/// Identity that must still match before reusing this record.
Session* owner;
/// @brief Selection observed by this update.
/// @param delegate Live delegate used by stock browser navigation.
/// @return Borrowed pointer, null if no matching record is available.
Session* current(Delegate* delegate) {
    Session* session = delegate ? delegate->session : nullptr;
    return owner == session && session && !session->closing ? session : nullptr;
}
/// @brief Handle noop during stock browser navigation.
void noop(Delegate*) {}
/// @brief Resolve no for stock browser navigation.
/// @return The fixed value `0` in this implementation.
u32 no(Delegate*) { return 0; }
/// @brief Key associated with this event.
/// @param event Incoming event borrowed until return.
/// @return The encoded result `event && event[0] == 7 ? 1u : 0u`.
u32 key(Delegate*, const u32* event) { return event && event[0] == 7 ? 1u : 0u; }
/// @brief Handle highlight during stock browser navigation.
/// @param delegate Live delegate used by stock browser navigation.
/// @param mode Encoding or operating mode.
/// @param id Identifier used to resolve the registered entry.
void highlight(Delegate* delegate, u32 mode, i32 id) {
    Session* session = current(delegate);
    if (session && !session->accepted && session->callbacks.highlight)
        session->callbacks.highlight(session->callbacks.context, mode, id);
    if (session && !session->accepted && mode == 0 && id >= 0 && static_cast<u32>(id) < session->count)
        session->candidate = static_cast<u32>(id);
}
/// @brief Resolve click for stock browser navigation.
/// @param delegate Live delegate used by stock browser navigation.
/// @param encoder Physical control position before parameter remapping.
/// @return Click with an explicit zero fallback.
u32 click(Delegate* delegate, u32 encoder) {
    Session* session = current(delegate);
    // A flat list confirms on the left or white click; two columns on knobs 2-4, as
    // stock's preset browser does (its knob 1 sorts, which this adapter has none of).
    const bool confirms = session && (session->columns ? encoder >= 1 && encoder <= 3 : encoder == 0 || encoder == 3);
    if (!confirms) return 1;
    if (!session->accepted) {
        session->accepted = true;
        session->callbacks.confirm(session->callbacks.context, session->candidate);
    }
    return 0; // Stock pops controller 9 after either left or white confirmation.
}
/// @brief Leave the current record for stock browser navigation.
/// @param delegate Live delegate used by stock browser navigation.
void leave(Delegate* delegate) {
    Session* session = current(delegate);
    if (!session) return;
    session->closing = true; // Keep ownership during callbacks; reject reentry.
    if (!session->accepted && session->callbacks.cancel)
        session->callbacks.cancel(session->callbacks.context);
    delegate->session = nullptr;
    owner = nullptr;
}
/// @brief Handle audition during stock browser navigation.
void audition(Delegate*, i32) {}
/// @brief Handle options during stock browser navigation.
/// @param result Live vector< string > used by stock browser navigation.
void options(Vector<String>* result, Delegate*) { *result = Vector<String>{}; }
/// @brief Set option during stock browser navigation.
void set_option(Delegate*, u32) {}
/// Dispatch table associated with this engine.
const Methods methods = {
    noop, no, key, key, highlight, no, no, click,
    noop, leave, audition, no, options, no, set_option, no
};
/// @brief Extent of the active range.
/// @param text Character input for this operation.
/// @return Extent available to the caller for stock browser navigation.
u32 length(const char* text) {
    if (!text) return 0;
    for (u32 i = 0; i < 16; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (!c) return i;
        if (c < 32 || c > 126) return 0;
    }
    return 0;
}
/// @brief Copy the current record for stock browser navigation.
/// @param target Requested destination of the operation.
/// @param source Source record, valid for this operation.
/// @param size Extent of the supplied storage.
void copy(char* target, const char* source, u32 size) {
    for (u32 i = 0; i < 16; ++i) target[i] = i < size ? source[i] : 0;
}
}
/// @brief Display string borrowed from the registration record.
/// @param target Live string used by stock browser navigation.
/// @param text Character input for this operation.
/// @return Whether the name check succeeded.
bool name(String& target, const char* text) {
    const u32 size = length(text);
    target = String{};
    target.length = size; target.capacity = 15;
    copy(target.text, text, size);
    return size != 0;
}

/// @brief Set a name from the start of a longer text.
/// @param target Set to it.
/// @param text The text.
/// @param size The characters to take, unless it ends before: 15 at most.
/// @return False for one the browser can't show.
bool cut_name(String& target, const char* text, u32 size) {
    char cut[16] = {};
    for (u32 i = 0; i < size && i < 15 && text[i]; ++i) cut[i] = text[i];
    return name(target, cut);
}

/// @brief Whether a browser shows.
/// @return True while its rows are in use.
bool showing() { return owner || word(kScreen) == 9; }

/// @brief Begin stock browser navigation.
/// @param session Live session used by stock browser navigation.
/// @param rows Live row used by stock browser navigation.
/// @param count Number of valid elements.
/// @param title Text shown on the active page.
/// @param labels Parameter titles in declaration order.
/// @param initial Starting value before edits.
/// @param callbacks Operations supplied by the registered implementation.
/// @param track Zero-based stock track index.
/// @return Whether the open check succeeded.
bool open(Session& session, Row* rows, u32 count, const char* title,
          const char* const* labels, u32 initial, Callbacks callbacks, i32 track) {
    // Validate everything first: rows an open browser may show, or invalid input,
    // leave the caller's storage untouched.
    if (showing() || !rows || !labels || !count || initial >= count || !callbacks.confirm ||
        !length(title))
        return false;
    for (u32 i = 0; i < count; ++i) if (!length(labels[i])) return false;
    for (u32 i = 0; i < count; ++i) {
        rows[i] = Row{};
        name(rows[i].name, labels[i]);
        rows[i].id = static_cast<i32>(i);
    }
    return open_rows(session, rows, count, title, initial, callbacks, track, false);
}

/// @brief Open rows during stock browser navigation.
/// @param session Live session used by stock browser navigation.
/// @param rows Live row used by stock browser navigation.
/// @param count Number of valid elements.
/// @param title Text shown on the active page.
/// @param initial Starting value before edits.
/// @param callbacks Operations supplied by the registered implementation.
/// @param track Zero-based stock track index.
/// @param columns Enable the columns path for this call.
/// @return False if `!title_size` or a subsequent check fails.
bool open_rows(Session& session, Row* rows, u32 count, const char* title, u32 initial, Callbacks callbacks,
               i32 track, bool columns) {
    if (showing() || !rows || !count || initial >= count || !callbacks.confirm) return false;
    const u32 title_size = length(title);
    if (!title_size) return false;
    // The getters are the same ones the stock send-effect selector uses.
    void* browser = stock<void*()>(OPXY_STOCK(8c09dc28))();
    void* screen = stock<void*()>(OPXY_STOCK(8d550e70))();
    if (!browser || !screen) return false;
    session.catalog = Catalog{{0, rows, rows + count, rows + count}, 0};
    session.delegate = Delegate{&methods, &session};
    session.callbacks = callbacks;
    copy(session.title, title, title_size);
    session.count = count; session.candidate = initial;
    session.accepted = session.closing = false;
    session.columns = columns;
    owner = &session;
    // Stock's send-effect selector passes its track here (8c08f638).
    stock<void(void*, i32, const char*)>(OPXY_STOCK(8d551c48))(screen, track < 16 ? track : -1, session.title);
    stock<void(void*, Catalog*, i32, Delegate*, u32)>(OPXY_STOCK(8c0a0b90))(
        browser, &session.catalog, static_cast<i32>(initial), &session.delegate, 0);
    // The preset browser (8c0b174c) shows its bank column so; flat lists hide it.
    stock<void(void*, u32)>(OPXY_STOCK(8d5501ec))(screen, columns ? 1 : 0);
    return true;
}
}}}}
