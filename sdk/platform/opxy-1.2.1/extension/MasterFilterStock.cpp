/// @file

#include "MasterProcessor.hpp"
#include "Stock.hpp"
#include "StockBrowser.hpp"
#include "SynthControls.hpp"
#include <opxy/q31.hpp>

#include "ProjectCompanion.hpp"

using namespace opxy;
using namespace opxy::platform;
using namespace opxy::platform::master_processor;

extern "C" {
u32 sdk_master_buttons(void *, const u32 *) __asm__("sdk_master_buttons");
u32 sdk_master_shift_buttons(void *, const u32 *) __asm__("sdk_master_shift_buttons");
void sdk_master_turn(void *, u32, const i32 *) __asm__("sdk_master_turn");
void sdk_master_frame(void *, i32) __asm__("sdk_master_frame");
#ifdef OPXY_MASTER_SHARED
// Beside Sample Studio, the master bus's shared handler (MasterBus.cpp) owns both calls and
// enters these.
void sdk_master_receive(u32, u32, i32) __asm__("sdk_processor_receive");
void sdk_master_process(void *, i32 *, i32 *) __asm__("sdk_processor_process");
#else
void sdk_master_receive(u32, u32, i32) __asm__("sdk_master_receive");
void sdk_master_process(void *, i32 *, i32 *) __asm__("sdk_master_process");
#endif
u32 sdk_master_project() __asm__("sdk_master_project");
/// @brief Delegate buttons to the original master implementation.
/// @return Whether the gesture was handled by this path.
u32 sdk_master_stock_buttons(void *, const u32 *) __asm__("sdk_master_stock_buttons");
/// @brief Delegate shift buttons to the original master implementation.
/// @return Whether the gesture was handled by this path.
u32 sdk_master_stock_shift_buttons(void *, const u32 *) __asm__("sdk_master_stock_shift_buttons");
/// @brief Delegate turn to the original master implementation.
void sdk_master_stock_turn(void *, u32, const i32 *) __asm__("sdk_master_stock_turn");
/// @brief Delegate frame to the original master implementation.
void sdk_master_stock_frame(void *, i32) __asm__("sdk_master_stock_frame");
}

namespace {
// GUI and audio execute on separate roles: never use the GUI object as audio
// state. A bounded B3 transaction publishes complete normalized parameter sets.
#ifdef OPXY_M3_ALT_OWNER
State insert_state;
const master::Processor* insert_processor;
void (*insert_transport)(const Transport&);
bool reset_insert;
#endif
State audio_state = {}, /**< Filter settings currently used for audio. */
    staged = {}; /**< Pending settings for the next audio update. */
u32 staged_sequence, /**< Sequence number of the pending update. */
    staged_mask, /**< Bits representing active staged entries. */
    staged_count; /**< Valid staged entries in the adjacent storage. */
/// Incomplete words kept apart from the last complete publication.
bool staging;
/// Index held by the current chooser.
i32 selection;
u32 audio_epoch, /**< Generation of the last audio-side update. */
    active_epoch; /**< Epoch used by the current callback. */
/// State used by the current callback.
State active_state = {};
/// Tracks whether fading out applies during master-bus processing.
bool fading_out;
/// Ramp steps left in the processor transition.
u32 selection_remaining;
i32 selection_step, /**< Integral gain increment per transition step. */
    selection_rest, /**< Remainder distributed over the transition. */
    selection_error, /**< Accumulated rounding error of the transition ramp. */
    selection_sign; /**< Direction of the transition gain change. */
/// Reference to audio processor used by master-bus processing.
const master::Processor *audio_processor;
/// The active registration's clock callback stays with it through its fade out.
void (*audio_transport_callback)(const Transport&);
/// Tracks whether audio ready applies during master-bus processing.
bool audio_ready;
i32 eq_left[block_frames], /**< Fixed storage for eq left in master-bus processing. */
    eq_right[block_frames]; /**< Fixed storage for eq right in master-bus processing. */

/// @brief Page number assigned by the active layout.
/// @param controller Active controller borrowed from stock.
/// @return Reference into the active master-bus processing state.
u32 &page(void *controller) { return static_cast<u32 *>(controller)[0x88 / 4]; }
/// @brief Send the chosen processor and its controls as one transaction.
/// @param reset_audio Request an audio reset at the next block boundary.
/// @param menu Controls to publish, defaulting to the visible page.
void publish(bool reset_audio = false, Menu& menu = visible_menu()) {
    static u32 sequence = 0;
    sequence = (sequence + 1) & 0x1fffffu;
    u32 count = 0;
    master_processor::parameters(count, menu.type);
    stock<void(u32, i32)>(OPXY_STOCK(8d4dc84c))(message_id,
                                      static_cast<i32>((sequence << 10) | (count << 5) | (reset_audio ? 512u : 0u) | menu.type));
    for (u32 i = 0; i < count; ++i)
        stock<void(u32, i32)>(OPXY_STOCK(8d4dc84c))(message_id + 1 + i, menu.values[i]);
    // The commit carries the shift row's choices as one mixed-radix index, the
    // first control most significant (shift_row::encode's order), above the
    // sequence's low bits. Tooling keeps the product of choice counts within 2^21.
    const Shift *row = shifts(count, menu.type);
    if (!count) {
        stock<void(u32, i32)>(OPXY_STOCK(8d4dc84c))(commit_id, static_cast<i32>(sequence));
        return;
    }
    u32 index = 0;
    for (u32 i = 0; i < count; ++i)
        index = index * row[i].choices + shift_choice(menu.values[parameter_slots + i], row[i].choices);
    stock<void(u32, i32)>(OPXY_STOCK(8d4dc84c))(commit_id, static_cast<i32>((index << sequence_bits) | (sequence & sequence_mask)));
}
/// @brief Publish edit during master-bus processing.
/// @param before Value captured before applying the change.
void publish_edit(u32 before) {
    if (before != visible_menu().signature())
        stock<void()>(OPXY_STOCK(8d585ee8))();
    publish();
}

} // namespace

namespace {
/// Active master processor choice.
stock_browser::StockSelector<max_processors + 1> selector = {};
/// Each of its rows' processor number: they have no gaps, and the first is the EQ.
u8 choices[max_processors + 1];
/// @brief Current destination chosen by the GUI.
/// @param index Zero-based position in the selected table.
void selected(void *, u32 index) {
    if (menu.open) {
        const u32 before = menu.signature(), old_type = menu.type;
        menu.candidate = choices[index];
        menu.confirm();
        master_processor::reset_project();
        if(before != menu.signature())stock<void()>(OPXY_STOCK(8d585ee8))();
        publish(old_type != menu.type);
    }
}
/// @brief Handle cancelled during master-bus processing.
void cancelled(void *) { menu.cancel(); }
/// @brief Show browser during master-bus processing.
void show_browser() {
    if (menu.open)
        return;
    const char* labels[max_processors + 1] = {"original eq"};
    u32 count = 1, now = 0;
    for (u32 type = 1; type <= max_processors; ++type)
        if (const Registration* const entry = registration(type)) {
#ifdef OPXY_M3_ALT_OWNER
            if (type == insert_index()) continue;
#endif
            if (type == menu.type)
                now = count;
            choices[count] = static_cast<u8>(type);
            labels[count++] = entry->processor->label;
        }
    if (count == 1)
        return;
    menu.show();
    if (!selector.open("filter", labels, count, now, {nullptr, selected, cancelled}))
        menu.cancel();
}
/// @brief Resolve buttons for master-bus processing.
/// @param controller Active controller borrowed from stock.
/// @param event Incoming event borrowed until return.
/// @param shifted Enable the shifted path for this call.
/// @return Buttons in the representation used by master-bus processing.
u32 buttons(void *controller, const u32 *event, bool shifted) {
    if (!controller || !event)
        return shifted ? sdk_master_stock_shift_buttons(controller, event)
                       : sdk_master_stock_buttons(controller, event);
    const u32 key = event[0];
#ifdef OPXY_M3_ALT_OWNER
    if (!shifted && key==8 && page(controller)==2 && !menu.open) {
        if(!insert_menu.initialized)restore_insert(defaults(insert_index()));
        if(insert_menu.type) {
            insert_page=true;
            page(controller)=1;
            return 1;
        }
    }
    if(page(controller)!=1 || (key>=6 && key<=9))insert_page=false;
#endif
    // The key router calls vtable+0x10 while Shift is held, and +0x0c
    // otherwise. A Shift+M2 press never reaches the ordinary button method.
    if (key == 7 && page(controller) == 1 && shifted) {
        show_browser();
        return 1;
    }
    auto& controls=visible_menu();
    if (page(controller) == 1 && controls.type && key >= 10 && key <= 13) {
        const u32 before = controls.signature();
        const u32 encoder = key - 10, slot = controls.shown[encoder];
#ifdef OPXY_M3_ALT_OWNER
        // The M3 insert owns a complete second row. Paging is UI-only.
        if (insert_page && registration(controls.type)->parameterCount == 8) {
            const u32 first = controls.shown[0] == 0 ? 4 : 0;
            for (u32 i = 0; i < page_controls; ++i)
                controls.shown[i] = first + i;
            return 1;
        }
#endif
        controls.click(encoder);
        u32 count = 0;
        master_processor::parameters(count, controls.type);
        if (slot < count && controls.shown[encoder] == slot)
            master_processor::parameter_reset(slot);
        publish_edit(before);
        return 1;
    }
    return shifted ? sdk_master_stock_shift_buttons(controller, event)
                   : sdk_master_stock_buttons(controller, event);
}
} // namespace
/// @brief Route key gestures while the master page is active.
/// @param controller Active controller borrowed from stock.
/// @param event Incoming event borrowed until return.
/// @return Whether the gesture was handled by this path.
u32 sdk_master_buttons(void *controller, const u32 *event) { return buttons(controller, event, false); }
/// @brief Route key gestures while the master page is active.
/// @param controller Active controller borrowed from stock.
/// @param event Incoming event borrowed until return.
/// @return Whether the gesture was handled by this path.
u32 sdk_master_shift_buttons(void *controller, const u32 *event) { return buttons(controller, event, true); }
/// @brief Edit the currently shown master processor control.
/// @param controller Active controller borrowed from stock.
/// @param position Offset in the current sequence.
/// @param event Incoming event borrowed until return.
void sdk_master_turn(void *controller, u32 position, const i32 *event) {
    if (controller && event && page(controller) == 1 && position < 8) {
        auto& controls=visible_menu();
        const u32 encoder = position & 3u;
        if (controls.type) {
            u32 count = 0;
            // While Shift is held, a processor with a shift row turns its choices:
            // one per detent, clamped; positions beyond the row turn nothing.
            const Shift *row = shifts(count, controls.type);
            if (count && shift_held()) {
                if (encoder < count) {
                    const u32 before = controls.signature(), n = row[encoder].choices;
                    i32 &value = controls.values[parameter_slots + encoder];
                    i32 choice = static_cast<i32>(shift_choice(value, n));
                    choice = event[1] > 255 ? 255 : event[1] < -255 ? 0 : choice + event[1];
                    if (choice < 0)
                        choice = 0;
                    if (choice >= static_cast<i32>(n))
                        choice = n - 1;
                    value = shift_word(static_cast<u32>(choice), n);
                    publish_edit(before);
                }
                return;
            }
            const Parameter *p = master_processor::parameters(count, controls.type);
            const u32 slot = controls.shown[encoder];
            if (slot < count) {
                const u32 before = controls.signature();
                i32 &value = controls.values[slot];
                if (p[slot].steps) {
                    const u32 n = p[slot].steps;
                    i32 choice = static_cast<i32>(control_choice(value, n));
                    choice += event[1];
                    if (choice < 0)
                        choice = 0;
                    if (choice >= static_cast<i32>(n))
                        choice = n - 1;
                    value = static_cast<i32>(((0x80000000u / n) * (2 * static_cast<u32>(choice) + 1)) / 2);
                } else {
                    value = stock<i32(i32, const i32 *, u32, i32)>(OPXY_STOCK(8d4d6cc8))(value, event, 3, -1);
                    if (value < 0)
                        value = 0;
                }
                publish_edit(before);
            }
            return;
        }
    }
    sdk_master_stock_turn(controller, position, event);
}
/// @brief Paint the active processor page or fall back to stock.
/// @param object Borrowed object supplied by the current stock callback.
/// @param elapsed Time since the previous update.
void sdk_master_frame(void *object, i32 elapsed) {
    if (!visible_menu().type || menu.open) {
        sdk_master_stock_frame(object, elapsed);
        return;
    }
    master_processor::frame(elapsed);
}

namespace {
/// @brief Check the sequence and unpack the Shift choices, if any.
/// @param state Pending transaction. Discard it if this call fails.
/// @param word Commit payload from the GUI.
/// @param sequence Sequence number from the matching header.
/// @return True for a matching sequence and a valid combination of choices.
bool unpack_shift(State &state, u32 word, u32 sequence) {
    u32 count = 0;
    const Shift *row = shifts(count, state.type);
    if (!count) return word == sequence;
    if ((word & sequence_mask) != (sequence & sequence_mask)) return false;
    u32 index = word >> sequence_bits;
    for (u32 i = count; i-- > 0;) {
        const u32 n = row[i].choices;
        if (!n)
            return false;
        state.values[parameter_slots + i] = shift_word(index % n, n);
        index /= n;
    }
    return index == 0;
}
} // namespace
void sdk_master_receive(u32 base, u32 id, i32 value) {
    // The receiver only publishes bounded state. DSP lifecycle runs at block boundaries.
    static bool staged_reset;
    if(id>=message_id && id<=commit_id) {
        if(id==message_id) {
            staging=value>=0;staged_mask=0;staged={};
            const u32 word=static_cast<u32>(value);
            staged.type=word&31u;staged_count=(word>>5)&15u;
            staged_reset=(word&512u)!=0;staged_sequence=word>>10;
            u32 count=0;master_processor::parameters(count,staged.type);
            if((staged.type && !registration(staged.type)) || staged_count!=count || staged_count>parameter_slots)staging=false;
        } else if(staging && id==commit_id) {
            const u32 word=static_cast<u32>(value);
            if(value>=0 && staged_mask==((1u<<staged_count)-1) &&
               unpack_shift(staged,word,staged_sequence)) {
#ifdef OPXY_M3_ALT_OWNER
                if(staged.type && staged.type==insert_index()) {
                    reset_insert=reset_insert || staged_reset;
                    insert_state=staged;
                    staging=false;
                    return;
                }
#endif
                if(staged_reset || staged.type!=audio_state.type)++audio_epoch;
                audio_state=staged;
            }
            staging=false;
        } else if(staging && id<commit_id) {
            const u32 slot=id-message_id-1;
            if(value<0 || slot>=staged_count){staging=false;return;}
            staged.values[slot]=value;staged_mask|=1u<<slot;
        }
        return;
    }
    // Stock's own numbers are 0-3 (the master EQ's). Its setter stores by number without a bound, so one a machine or an
    // extension sent before its audio part was there would be stored over the master's own state.
    if (id<4) stock<void(u32,u32,i32)>(OPXY_STOCK(8d50eb8c))(base,id,value);
}
namespace {
/// @brief Handle ramp during master-bus processing.
/// @param target Requested destination of the operation.
void ramp(i32 target) {
    selection_remaining=ramp_frames;selection_error=0;
    const i32 delta=target-selection;
    selection_step=delta/static_cast<i32>(ramp_frames);
    const i32 rest=delta%static_cast<i32>(ramp_frames);
    selection_sign=rest<0 ? -1 : 1;selection_rest=rest<0 ? -rest : rest;
}
}
/// @brief Process the master stereo block with the currently selected implementation.
/// @param object Borrowed object supplied by the current stock callback.
/// @param left,right Independent channel state retained across blocks.
void sdk_master_process(void* object,i32* left,i32* right) {
#ifdef OPXY_M3_ALT_OWNER
    // Run the insert once before both sides of the M2 selection crossfade.
    if(insert_state.type) {
        if(!insert_processor || reset_insert) {
            const auto* entry = registration(insert_state.type);
            insert_processor = entry->processor;
            insert_transport = entry->transport;
            insert_processor->reset();
            reset_insert=false;
        }
        if (insert_transport) insert_transport(audio_transport());
        insert_processor->prepare(insert_state.values);
        insert_processor->process(left,right);
    }
#endif
    if(!audio_ready){audio_ready=true;active_epoch=audio_epoch;}
    // On switch/project reset, fade the old processor to EQ before discarding it.
    // Never run two M2 processors, including during a transition.
    if(audio_processor && (active_state.type!=audio_state.type || active_epoch!=audio_epoch) && !fading_out) {
        fading_out=true;ramp(0);
    }
    if(!audio_processor && audio_state.type) {
        if(const Registration* const entry=registration(audio_state.type)) {
            audio_processor=entry->processor;
            audio_transport_callback=entry->transport;
            audio_processor->reset();active_state=audio_state;active_epoch=audio_epoch;
            fading_out=false;ramp(32768);
        }
    }
    if(!audio_processor) {
        stock_whole<void(void*,i32*,i32*),0x11a02c10>()(object,left,right);return;
    }
    if(!fading_out)active_state=audio_state;
    const bool run_stock=fading_out || selection_remaining || selection<32768;
    if(run_stock) {
        for(u32 i=0;i<block_frames;++i){eq_left[i]=left[i];eq_right[i]=right[i];}
        stock_whole<void(void*,i32*,i32*),0x11a02c10>()(object,eq_left,eq_right);
    }
    if(audio_transport_callback) {
        const Transport transport=audio_transport();
        audio_transport_callback(transport);
    }
    audio_processor->prepare(active_state.values);
    audio_processor->process(left,right);
    if(run_stock)for(u32 i=0;i<block_frames;++i) {
        if(selection_remaining) {
            selection+=selection_step;selection_error+=selection_rest;
            if(selection_error>=static_cast<i32>(ramp_frames)){selection+=selection_sign;selection_error-=ramp_frames;}
            if(!--selection_remaining)selection=fading_out ? 0 : 32768;
        }
        left[i]=static_cast<i32>((opxy::q31::wide(eq_left[i],32768-selection)+opxy::q31::wide(left[i],selection))/32768);
        right[i]=static_cast<i32>((opxy::q31::wide(eq_right[i],32768-selection)+opxy::q31::wide(right[i],selection))/32768);
    }
    if(fading_out && !selection_remaining) {
        audio_processor->reset();audio_processor=nullptr;active_state={};fading_out=false;
    }
}
namespace {
/// @brief Take a whole state on the GUI, with every processor's defaults beside it.
/// @param state The state.
void apply(const State& state) {
    menu.reset();
    menu.type = menu.candidate = state.type;
    for (u32 i = 0; i < master_slots; ++i)
        menu.values[i] = menu.bank[state.type ? state.type : first_processor()][i] = state.values[i];
    master_processor::reset_project();
}
}
/// @brief Reset the active master selection for a project transition.
/// @return Value of `project` on completion.
u32 sdk_master_project() {
    // Called only by the full active-project parameter publication, after
    // stock has switched projects. Save and ordinary EQ edits don't reach it.
    const u32 project = stock<u32()>(OPXY_STOCK(8d584210))();
    apply(restore_state(project));
#ifdef OPXY_M3_ALT_OWNER
    if (insert_menu.type) publish(true, insert_menu);
#endif
    publish(true, menu);
    return project;
}
/// @brief The startup loader made its extensions active, on the audio processor first. The first project may have been
///     opened before: its choice is taken now.
void sdk_master_loaded() {
    State state;
    const bool taken = adopt(state);
    apply(taken ? state : menu.type ? current() : defaults());
    if (taken)
        publish(true);
}

extern "C" void sdk_project_new() __asm__("sdk_project_new");
/// @brief Delegate creation of a fresh project to stock.
extern "C" void sdk_project_stock_new() __asm__("sdk_project_stock_new");
/// @brief Clear retained machine assignments before initializing a new project.
void sdk_project_new() {
    clear_pending();
    sdk_project_stock_new();
}
