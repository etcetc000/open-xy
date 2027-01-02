/// @file

// Shared retained drawing host. Typed binding and author source are generated.
#include "MasterProcessor.hpp"
#include "../display/RetainedDrawing.hpp"
#include "../display/ScreenHeader.hpp"
using namespace opxy;
using namespace opxy::screen;
namespace opxy {
namespace platform {
namespace master_processor {
namespace panels { namespace OPXY_MASTER_PANEL_ID {
namespace binding = opxy::OPXY_MASTER_BINDING;
namespace {
/// Local name for `RetainedDrawing< binding::Frame >` in master-bus processing.
using Renderer = RetainedDrawing<binding::Frame>;
/// Stock object prefix used by the adapter. Field order is part of the ABI.
using Object = Renderer::Object;
/// Borrowed stock object valid during this callback.
Object object;
/// Bookkeeping retained between invocations.
binding::DisplayState state;
/// Retained output for master-bus processing.
binding::Frame output;
bool constructed, /**< Tracks whether constructed applies during master-bus processing. */
    bound, /**< Tracks whether bound applies during master-bus processing. */
    reset_pending = true; /**< A reset is waiting for a safe processing boundary. */
/// @brief Establish the initial state for master-bus processing.
/// @param o Live object used by master-bus processing.
void init(Object *o) {
    clear(o);
    if (o->base.svg) {
        Renderer::bind(o, master_display_ids);
        bind_authored_header(&o->base, master_header_ids);
    }
}
/// @brief Handle unused frame during master-bus processing.
void unused_frame(Object *, i32) {}
/// Dispatch table associated with this engine.
const VTable<Renderer> methods = {&destroy<Object>,
                                &destroy<Object>,
                                kStock8.pointer(),
                                unused_frame,
                                init,
                                kStock20.pointer()};
/// @brief Handle blank during master-bus processing.
void blank() {
    i32 a[2] = {-4096, 110 * 1024}, b[2] = {484 * 1024, 110 * 1024};
    const u32 black = 0xff000000;
    stock<void(i32 *, i32 *, i32, const u32 *)>(OPXY_STOCK(8d5fe884))(a, b, 224 * 1024, &black);
}
#if OPXY_MASTER_SHIFT_COUNT
// While Shift shows the row, the header names its controls and their choices,
// as a send effect's page does; Frame.header overrides still apply afterwards.
void shift_header(const Shift* row, u32 count, const draw::Input& input) {
    for (u32 i = 0; i < page_controls; ++i) {
        const bool active = i < count;
        if (Leaf* title = text_node(object.base.titles[i]))
            set_text(title, active ? row[i].title : "");
        if (Leaf* value = text_node(object.base.values[i])) {
            char caption[draw::header_capacity] = {};
            const char* label = active && input.choices[i] < row[i].choices ? row[i].labels[input.choices[i]] : "";
            for (u32 n = 0; n + 1 < sizeof(caption) && label[n]; ++n)
                caption[n] = label[n];
            set_text(value, caption);
        }
    }
}
#endif
} // namespace
/// @brief Retained output for the current repaint.
/// @param elapsed Time since the previous update.
/// @param values The processor's values, in slot order.
/// @param shown The slot each knob shows.
void frame(i32 elapsed, const i32* values, const u8* shown) {
    if (!constructed) {
        base_construct(&object.base, 0, OPXY_MASTER_ASSET);
        object.base.vtable = &methods;
        constructed = true;
    }
    if (!bound) {
        if (!object.base.svg)
            stock<void(Base *)>(OPXY_STOCK(8d520ce0))(&object.base);
        if (object.base.svg) {
            init(&object);
            bound = true;
        }
    }
    if (!bound) {
        blank();
        return;
    }
    if (reset_pending) {
        binding::display_reset(&state, &output);
        for (u32 i = 0; i < binding::Frame::path_count; ++i)
            object.keys[i] = 0;
        reset_pending = false;
    }
    draw::Input input = {};
    input.elapsed = elapsed;
    input.track = 0xffffffffu;
    input.held_notes = draw::notes_unavailable;
    for (u32 i = 0; i < parameter_slots; ++i)
        input.slots[i] = values[i];
    for (u32 i = 0; i < page_controls; ++i) {
        input.shown[i] = shown[i];
        input.parameters[i] = values[shown[i]];
    }
#if OPXY_MASTER_SHIFT_COUNT
    for (u32 i = 0; i < OPXY_MASTER_SHIFT_COUNT; ++i)
        input.choices[i] = static_cast<u8>(shift_choice(values[parameter_slots + i], master_shift[i].choices));
    input.shift = shift_held();
    if (input.shift)
        shift_header(master_shift, OPXY_MASTER_SHIFT_COUNT, input);
    else
#endif
        refresh_authored_header(&object.base, master_parameters, master_parameter_count, input);
    binding::display_render(&state, &input, &output);
    Renderer::apply(&object, output);
    apply_header(&object.base, output);
    opxy::screen::draw(&object.base);
}
/// @brief Notify a GUI-only parameter reset.
/// @param slot Slot within the owning table.
void parameter_reset(u32 slot) {
    if (!reset_pending)
        draw::parameter_reset(state, slot);
}
/// @brief Reset project during master-bus processing.
void reset_project() { reset_pending = true; }
}} // per-processor display
} // namespace master_processor
} // namespace platform
} // namespace opxy
