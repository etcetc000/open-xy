/// @file

// FX chain: the controller's end of the link: what each second slot should hold, and which position
// the FX page shows. GUI processor only.
#include <opxy/detail/abi/SendChain.hpp>

#include "FxChain.hpp"
#include "FxChainLink.hpp"
#include "FxChainMarks.hpp"

extern "C" void sdkFxChainSendWord(opxy::u32 id, opxy::i32 value) __asm__("sdk_fx_chain_send_word");
extern "C" opxy::u32 sdkFxChainSelected() __asm__("sdk_fx_chain_selected");
// The send's part of its current pattern (FxChainStock.cpp).
extern "C" opxy::i32* sdkFxChainWords(opxy::u32 send) __asm__("sdk_fx_chain_words");
extern "C" void sdkFxChainStore(opxy::i32* words, opxy::u32 index,
                                opxy::i32 value) __asm__("sdk_fx_chain_store");
extern "C" void sdkFxChainPlay(opxy::u32 send, opxy::u32 index,
                               opxy::i32 value) __asm__("sdk_fx_chain_play");
extern "C" opxy::u32 sdkFxChainFirst(const opxy::i32* words) __asm__("sdk_fx_chain_first");
extern "C" void sdkFxChainSetFirst(opxy::u32 send, opxy::i32* words,
                                   opxy::u32 effect) __asm__("sdk_fx_chain_set_first");

using opxy::i32;
using opxy::u32;
namespace fx_chain = opxy::platform::fx_chain;
namespace send_chain = opxy::platform::send_chain;

namespace {
/// A send's second slot as the controller last set it.
struct Position {
    fx_chain::Slot slot; ///< What the audio processor is to hold.
    u32 kept;            ///< The effect an emptied slot held; its settings are still in slot.
    i32 row;             ///< The effect's shift row, kept for when it is the send's first.
    bool shown;          ///< The FX page shows and edits the second effect, not stock's.
    bool unsent;         ///< Changed since the last group of messages.
    bool edited;         ///< Changed here since the pattern's words were last written.
    bool swap;           ///< The two effects are to change places.
};
/// @brief What a position holds before a project opens.
/// @return An empty position with the first effect shown.
constexpr Position nothing()
{
    return {fx_chain::initialSlot(), fx_chain::empty, 0, false, false, false, false};
}
/// FX I's and FX II's.
Position positions[2] = {nothing(), nothing()};
/// The pattern words each position was last read from or written to, and what they held.
struct Seen {
    const i32* words;            ///< The pattern's, or null.
    i32 held[send_chain::words]; ///< The second effect's part of them.
};
/// FX I's and FX II's.
Seen seen[2];
u32 opened;   ///< The last open project, or 0 before the first.
bool held[2]; ///< The send's track key is down.
u32 sequence; ///< Groups of messages sent.

/// The last choice from stock's effect list, which another task makes. count is odd while it is
/// being written.
struct Choice {
    u32 effect;         ///< Its number.
    i32 values[8];      ///< Its default settings, Q31.
    volatile u32 count; ///< Goes up before and after each write.
    u32 seen;           ///< The count that was last taken.
};
/// FX I's and FX II's.
Choice choices[2];
/// @brief Keeps the compiler from moving a store across; both tasks run on the one processor.
inline void ordered()
{
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
}

/// @brief Empties the slot, or puts back what it held.
/// @param p The position.
void toggle(Position& p)
{
    const u32 effect = p.slot.effect;
    if (effect == fx_chain::empty && p.kept == fx_chain::empty) {
        return; // it never held one
    }
    p.slot.effect = effect == fx_chain::empty ? p.kept : fx_chain::empty;
    p.kept = effect;
    p.unsent = p.edited = true;
}
/// @brief Changes between series and parallel, with or without a second effect.
/// @param p The position.
void turnParallel(Position& p)
{
    p.slot.parallel = !p.slot.parallel;
    p.unsent = p.edited = true;
}
/// @brief Takes a finished choice from the list.
/// @param p The position.
/// @param choice The send's last choice from the list.
void take(Position& p, Choice& choice)
{
    const u32 now = choice.count;
    if (now == choice.seen || now & 1) {
        return;
    }
    ordered();
    fx_chain::Slot next = p.slot;
    next.effect = choice.effect;
    for (u32 i = 0; i < 8; ++i) {
        next.values[i] = choice.values[i];
    }
    ordered();
    if (choice.count != now) {
        return;
    }
    choice.seen = now;
    p.slot = next;
    p.row = 0;
    p.unsent = p.edited = true;
}

/// The shift row of a send's first effect among the track's words.
const u32 row_word = fx_chain::kFirstRow;
/// Settings of an effect.
const u32 settings = 8;
static_assert(fx_chain::kSecondRow == send_chain::word + send_chain::words - 1,
              "The second shift row's word");
/// @brief A setting as the pattern keeps it: its top 15 bits, as fine as a step lock. Full scale
/// stays full scale.
/// @param value A setting, Q31.
/// @return Its top half.
inline i32 packed(i32 value)
{
    return value >> 16;
}
/// @brief A setting from its stored half.
/// @param half A stored half.
/// @return The setting, Q31.
inline i32 unpacked(i32 half)
{
    return (half & 0x7fff) << 16 | (half & 0x7fff) << 1 | (half & 0x7fff) >> 14;
}

/// @brief Whether the pattern's words are not the ones last read or written: another pattern, a
/// paste, a loaded project.
/// @param last What was last read or written.
/// @param words The pattern's 58 stored words.
/// @return True when the pattern's effect must be read again.
bool moved(const Seen& last, const i32* words)
{
    if (last.words != words) {
        return true;
    }
    for (u32 i = 0; i < send_chain::words; ++i) {
        if (last.held[i] != words[send_chain::word + i]) {
            return true;
        }
    }
    return false;
}
/// @brief Remembers the pattern's words as read or written.
/// @param last Receives the words and what they hold.
/// @param words The pattern's 58 stored words.
void note(Seen& last, const i32* words)
{
    last.words = words;
    for (u32 i = 0; i < send_chain::words; ++i) {
        last.held[i] = words[send_chain::word + i];
    }
}
/// @brief Takes the pattern's second effect.
/// @param send 0 for FX I, 1 for FX II.
/// @param p The position.
/// @param words The pattern's 58 stored words.
void read(u32 send, Position& p, const i32* words)
{
    const i32* const from = words + send_chain::word;
    const u32 name = static_cast<u32>(from[0]);
    const u32 effect = name & send_chain::effect_mask;
    const bool used =
        send_chain::used(name) && effect < fx_chain::effect_limit && effect != fx_chain::empty;
    const bool off = name & send_chain::off;
    fx_chain::Slot next = fx_chain::initialSlot();
    next.epoch = p.slot.epoch;
    next.parallel = send_chain::used(name) && (name & send_chain::parallel);
    if (used) {
        if (!off) {
            next.effect = effect;
        }
        for (u32 i = 0; i < settings; ++i) {
            next.values[i] = unpacked(from[1 + i / 2] >> (i % 2 * 16));
        }
    }
    p.kept = used && off ? effect : fx_chain::empty;
    const i32 row = used ? from[5] : 0;
    if (row != p.row) {
        sdkFxChainPlay(send, fx_chain::kSecondRow,
                       row); // stock sends it only at a change of pattern
    }
    p.row = row;
    bool same = next.effect == p.slot.effect && next.parallel == p.slot.parallel;
    for (u32 i = 0; i < settings; ++i) {
        same = same && next.values[i] == p.slot.values[i];
    }
    p.slot = next;
    p.unsent = p.unsent || !same;
    p.edited = p.swap = false;
}
/// @brief Gives the pattern the second effect.
/// @param send 0 for FX I, 1 for FX II.
/// @param p The position.
/// @param words The pattern's 58 stored words.
void write(u32 send, const Position& p, i32* words)
{
    const bool off = p.slot.effect == fx_chain::empty;
    const u32 effect = off ? p.kept : p.slot.effect;
    i32 next[send_chain::words] = {};
    if (effect != fx_chain::empty) {
        next[0] = static_cast<i32>(send_chain::mark | (off ? send_chain::off : 0) |
                                   (p.slot.parallel ? send_chain::parallel : 0) | effect);
        for (u32 i = 0; i < settings; ++i) {
            next[1 + i / 2] |= packed(p.slot.values[i]) << (i % 2 * 16);
        }
        next[5] = p.row;
    } else if (p.slot.parallel) { // the mode alone, with stock's number for no effect
        next[0] = static_cast<i32>(send_chain::mark | send_chain::parallel | fx_chain::empty);
    }
    if (next[5] != words[fx_chain::kSecondRow]) {
        sdkFxChainPlay(send, fx_chain::kSecondRow, next[5]);
    }
    for (u32 i = 0; i < send_chain::words; ++i) {
        if (next[i] != words[send_chain::word + i]) {
            sdkFxChainStore(words, send_chain::word + i, next[i]);
        }
    }
}
/// @brief Changes the places of the send's two effects, with their settings and shift rows; the
/// page stays on the one it shows.
/// @param send 0 for FX I, 1 for FX II.
/// @param p The position.
/// @param words The pattern's 58 stored words.
void exchange(u32 send, Position& p, i32* words)
{
    const u32 first = sdkFxChainFirst(words);
    if (p.slot.effect == fx_chain::empty || first >= fx_chain::effect_limit ||
        first == fx_chain::empty) {
        return;
    }
    const auto give = [&](u32 index, i32& value) {
        const i32 old = words[index];
        sdkFxChainStore(words, index, value);
        sdkFxChainPlay(send, index, value);
        value = old;
    };
    sdkFxChainSetFirst(send, words, p.slot.effect);
    p.slot.effect = first;
    for (u32 i = 0; i < settings; ++i) {
        give(i, p.slot.values[i]);
        if (p.slot.values[i] < 0) {
            p.slot.values[i] = 0;
        }
    }
    give(row_word, p.row);
    p.shown = !p.shown;
    p.unsent = p.edited = true;
}
} // namespace

bool sdkFxChainTurn(u32 encoder, const i32* event)
{
    const u32 send = sdkFxChainSelected();
    if (send >= 2 || !held[send] || encoder >= 4 || !event) {
        return false;
    }
    Position& p = positions[send];
    const bool right = event[1] > 0;
    if (event[1] && encoder == 0) {
        p.shown = right;
    }
    if (event[1] && encoder == 1) {
        p.swap = right != p.shown; // the effect shown moves that way, if it can
    }
    return true;
}
bool sdkFxChainClick(u32 send, u32 encoder)
{
    if (send >= 2 || !held[send]) {
        return false;
    }
    if (encoder == 0 && positions[send].shown) {
        toggle(positions[send]);
    }
    if (encoder == 1) {
        turnParallel(positions[send]);
    }
    return true;
}
void sdkFxChainDraw(unsigned short* frame, u32 send, bool stockPage)
{
    // A machine's own screen may use all of the display, so there the row shows only while the key
    // is held.
    if (send >= 2 || (!stockPage && !held[send])) {
        return;
    }
    const bool used = positions[send].slot.effect != fx_chain::empty;
    if (positions[send].slot.parallel) {
        fx_chain::marks::drawParallel(frame, positions[send].shown, 1u | used << 1);
    } else {
        fx_chain::marks::draw(frame, positions[send].shown, 1u | used << 1, fx_chain::positions);
    }
}
bool sdkFxChainSecond(u32 send)
{
    return send < 2 && positions[send].shown;
}
u32 sdkFxChainEngine(u32 send)
{
    return positions[send].slot.effect;
}
i32 sdkFxChainValue(u32 send, u32 slot)
{
    return positions[send].slot.values[slot & 7];
}
void sdkFxChainEdit(u32 send, u32 slot, i32 value)
{
    Position& p = positions[send];
    p.slot.values[slot & 7] = value < 0 ? 0 : value;
    p.unsent = p.edited = true;
}
i32 sdkFxChainRow(u32 send)
{
    return positions[send].row;
}
void sdkFxChainEditRow(u32 send, i32 value)
{
    positions[send].row = value;
    positions[send].edited = true;
}
void sdkFxChainLoad(u32 send, u32 effect, const i32* values)
{
    if (send >= 2 || effect >= fx_chain::effect_limit) {
        return;
    }
    Choice& choice = choices[send];
    choice.count = choice.count + 1;
    ordered();
    choice.effect = effect;
    for (u32 i = 0; i < 8; ++i) {
        choice.values[i] = values[i] < 0 ? 0 : values[i];
    }
    ordered();
    choice.count = choice.count + 1;
}

namespace {
/// Keeps both second slots and the open project's current patterns the same, and sends what
/// changed.
void update()
{
    for (u32 send = 0; send < 2; ++send) {
        Position& p = positions[send];
        i32* const words = sdkFxChainWords(send);
        if (moved(seen[send], words)) {
            read(send, p, words); // an edit not written yet was the last pattern's
        } else {
            take(p, choices[send]);
            if (p.swap) {
                exchange(send, p, words);
            }
            p.swap = false;
            if (p.edited) {
                write(send, p, words);
            }
            p.edited = false;
        }
        note(seen[send], words);
        if (!p.unsent) {
            continue;
        }
        p.unsent = false;
        fx_chain::publish(sdkFxChainSendWord, send, p.slot, ++sequence);
    }
}
/// @brief At a change of project, stops the tails; update() then takes the new one's second
/// effects.
/// @param open The open project's identity.
void follow(u32 open)
{
    if (open == opened) {
        return;
    }
    opened = open;
    for (u32 send = 0; send < 2; ++send) {
        const u32 epoch =
            (positions[send].slot.epoch + 1) & 255; // silences the last project's tail
        positions[send] = nothing();
        positions[send].slot.epoch = epoch;
        positions[send].unsent = true;
        seen[send].words = nullptr;
        choices[send].seen = choices[send].count & ~1u; // a choice made for the last project
    }
}

/// Track keys 1 to 8 are key codes 14 to 21; 7 and 8 select FX I and FX II.
const u32 first_send_key = 20;
} // namespace

void sdkFxChainKey(u32 key, bool pressed)
{
    if (key - first_send_key < 2) {
        held[key - first_send_key] = pressed;
    }
}
void sdkFxChainTick(u32 project)
{
    if (!project) {
        return;
    }
    follow(project);
    update();
}
