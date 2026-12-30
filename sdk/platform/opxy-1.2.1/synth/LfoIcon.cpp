/// @file

#include "LfoIcon.hpp"

#include "Lfo.hpp"
#include "LfoAmp.hpp"
#include "Stock.hpp"

namespace opxy {
namespace platform {
namespace lfo_icon {
namespace {
/// Element's `targets` group: AMP, filter, envelope, engine and the title.
constexpr u32 kElementTiles = 5;

/// @brief Draw one node the way stock's page renderer does, moved vertically.
/// @param document Artwork the node belongs to: its colours are indices into this.
/// @param node Node to draw.
/// @param shift Vertical move (Q10).
/// @param layer Layer to draw.
void draw(const void* document, Node* node, i32 shift, u32 layer)
{
    Context context{};
    context.document = document;
    // The unit matrix 8d51fe1c starts every page from, which it has just used.
    const i32* unit = at<const i32>(OPXY_STOCK(0803bf34));
    for (u32 i = 0; i < 9; ++i) {
        context.matrix[i] = unit[i];
    }
    context.matrix[7] += shift;
    context.layer = layer;
    node->methods->draw(node, &context);
}

/// @brief Draw Element's "amp" tile over a page, under the page's own knob dots.
/// @param page Page just drawn.
/// @param shift Vertical move from the tile's place in Element's picture (Q10).
/// @param layer Layer to draw.
void drawTile(Page* page, i32 shift, u32 layer)
{
    // Zero until stock builds the page at startup.
    const Page* element = at<const Page>(OPXY_STOCK(84eb4d04));
    if (!page->document || !element->document || !element->targets || !onScreen(shift)) {
        return;
    }
    const Node* targets = element->targets;
    if (targets->end - targets->begin != static_cast<__PTRDIFF_TYPE__>(kElementTiles)) {
        return;
    }
    Node* tile = targets->begin[0];
    // A shape keeps its last placed outline, so neither page may see the other's.
    tile->methods->forget(tile);
    draw(element->document, tile, shift, layer);
    tile->methods->forget(tile);
    // Stock draws the dots after the tiles.
    Node* dots = static_cast<Node*>(find_node(page, "dots"));
    if (dots) {
        draw(page->document, dots, 0, layer);
    }
}

/// @brief Draw a page as stock does.
/// @param page Page to draw.
/// @param layer Layer to draw.
void drawPage(Page* page, u32 layer)
{
    stock<void(Page*, u32)>(OPXY_STOCK(8d51fe1c))(page, layer);
}
} // namespace

// 8d543982: Value scrolls a strip of six tiles, and its neighbours stay visible.
// AMP follows the last one, so it shows whenever the strip brings it in.
void drawValuePage(Page* page, u32 layer)
{
    drawPage(page, layer);
    drawTile(page, valueShift(page->strip), layer);
}

// 8d541324: Random shows one of six tiles in the same place, and none for AMP.
void drawRandomPage(Page* page, u32 layer)
{
    drawPage(page, layer);
    const u32 track = lfo::selected_track();
    if (track < hardware::kInstrumentTracks && lfo_amp::selected(lfo::shown_module(track))) {
        drawTile(page, randomShift(), layer);
    }
}
} // namespace lfo_icon
} // namespace platform
} // namespace opxy
