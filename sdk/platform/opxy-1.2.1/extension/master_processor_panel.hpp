/// @file

// Shared retained drawing host. Typed binding and author source are generated.
#include "master_processor.hpp"
#include "../display/retained_drawing.hpp"
#include "../display/screen_header.hpp"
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
                                reinterpret_cast<const void *>(0x8d51fcd4),
                                unused_frame,
                                init,
                                reinterpret_cast<const void *>(0x8c0867f0)};
/// @brief Handle blank during master-bus processing.
void blank() {
    i32 a[2] = {-4096, 110 * 1024}, b[2] = {484 * 1024, 110 * 1024};
    const u32 black = 0xff000000;
    stock<void(i32 *, i32 *, i32, const u32 *)>(0x8d5fe884)(a, b, 224 * 1024, &black);
}
} // namespace
/// @brief Retained output for the current repaint.
/// @param elapsed Time since the previous update.
void frame(i32 elapsed) {
    if (!registration(menu.type).processor) {
        blank();
        return;
    }
    if (!constructed) {
        base_construct(&object.base, 0, OPXY_MASTER_ASSET);
        object.base.vtable = &methods;
        constructed = true;
    }
    if (!bound) {
        if (!object.base.svg)
            stock<void(Base *)>(0x8d520ce0)(&object.base);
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
        input.slots[i] = menu.values[i];
    for (u32 i = 0; i < page_controls; ++i) {
        input.shown[i] = menu.shown[i];
        input.parameters[i] = menu.values[menu.shown[i]];
    }
    u32 count = 0;
    const Parameter* declared = parameters(count);
    refresh_authored_header(&object.base, declared, count, input);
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
