// Retained compositor for the active performance panel. Included by PerformancePanel.inc.
namespace retained {
using Renderer = screen::ExtendedRetained<::opxy::performance::Page>;
using Object = Renderer::Object;
struct Art {
    inline static constexpr const char* ids[] = {
        "panel_node_0",    "panel_node_1",    "panel_node_2",    "panel_node_3",
        "panel_node_4",    "panel_node_5",    "panel_node_6",    "panel_node_7",
        "panel_node_8",    "panel_node_9",    "panel_node_10",   "panel_node_11",
        "panel_node_12",   "panel_node_13",   "panel_node_14",   "panel_node_15",
        "panel_node_16",   "panel_node_17",   "panel_node_18",   "panel_node_19",
        "panel_node_20",   "panel_node_21",   "panel_node_22",   "panel_node_23",
        "panel_node_24",   "panel_node_25",   "panel_node_26",   "panel_node_27",
        "panel_node_28",   "panel_node_29",   "panel_node_30",   "panel_node_31",
        "panel_node_32",   "panel_node_33",   "panel_node_34",   "panel_node_35",
        "panel_node_36",   "panel_node_37",   "panel_node_38",   "panel_node_39",
        "panel_node_40",   "panel_node_41",   "panel_node_42",   "panel_node_43",
        "panel_node_44",   "panel_node_45",   "panel_node_46",   "panel_node_47",
        "panel_node_48",   "panel_node_49",   "panel_node_50",   "panel_node_51",
        "panel_node_52",   "panel_node_53",   "panel_node_54",   "panel_node_55",
        "panel_node_56",   "panel_node_57",   "panel_node_58",   "panel_node_59",
        "panel_node_60",   "panel_node_61",   "panel_node_62",   "panel_node_63",
        "panel_node_64",   "panel_node_65",   "panel_node_66",   "panel_node_67",
        "panel_node_68",   "panel_node_69",   "panel_node_70",   "panel_node_71",
        "panel_node_72",   "panel_node_73",   "panel_node_74",   "panel_node_75",
        "panel_node_76",   "panel_node_77",   "panel_node_78",   "panel_node_79",
        "panel_node_80",   "panel_node_81",   "panel_node_82",   "panel_node_83",
        "panel_node_84",   "panel_node_85",   "panel_node_86",   "panel_node_87",
        "panel_node_88",   "panel_text_0",    "panel_text_1",    "panel_text_2",
        "panel_text_3",    "panel_text_4",    "panel_text_5",    "panel_text_6",
        "panel_text_7",    "panel_text_8",    "panel_text_9",    "panel_text_10",
        "panel_text_11",   "panel_text_12",   "panel_text_13",   "panel_text_14",
        "panel_text_15",   "panel_text_16",   "panel_text_17",   "panel_text_18",
        "panel_text_19",   "panel_text_20",   "panel_text_21",   "panel_text_22",
        "panel_text_23",   "panel_text_24",   "panel_text_25",   "panel_text_26",
        "panel_text_27",   "panel_text_28",   "panel_text_29",   "panel_text_30",
        "panel_text_31",   "panel_text_32",   "panel_text_33",   "panel_text_34",
        "panel_text_35",   "panel_text_36",   "panel_text_37",   "panel_text_38",
        "panel_text_39",   "panel_text_40",   "panel_text_41",   "panel_text_42",
        "panel_text_43",   "panel_text_44",   "panel_text_45",   "panel_text_46",
        "panel_text_47",   "panel_palette_0", "panel_palette_1", "panel_palette_2",
        "panel_palette_3", "panel_palette_4", "panel_palette_5", "panel_palette_6",
        "panel_palette_7",
    };
};
Object object;
screen::VTable<Renderer> methods;
u32 slot;
bool attempted, bound, painting;
const screen::Document* document;
constexpr char asset[] = "performance.svg";
void init(Object* o)
{
    bound = false;
    screen::clear(o);
    if (!o->base.svg) {
        return;
    }
    Renderer::bind<Art>(o);
    for (auto* t : o->texts) {
        if (!t) {
            return;
        }
    }
    document = o->base.svg;
    bound = true;
}
::opxy::performance::Page prepared{};
#if defined(OPXY_MICROPHONE) || defined(OPXY_EDITOR)
struct Box {
    u16 x, width;
    u8 y, height, shade;
};
// Text and solid regions remain independent of the static artwork.
constexpr u32 capacity = 3072;
struct Tile {
    u32 start, width, height;
    bool accented;
    u8 grey[4608];
    bool copy(u32 x, u32 y, u32 w, u32 h, const u8* src, u32 n)
    {
        if (width || !src || !w || !h || x >= 480 || y >= 220 || w > 480 - x || h > 220 - y ||
            n > sizeof grey || n != (w * h + 1) / 2) {
            return false;
        }
        start = (480 - x - w) * 256 + y;
        width = w;
        height = h;
        for (u32 i = 0; i < n; ++i) {
            grey[i] = src[i];
        }
        return true;
    }
    void paint(u16* frame) const
    {
        constexpr u16 accent[] = {0,     4096,  8225,  12353, 16482, 20578, 24707, 28835,
                                  32963, 37060, 41188, 45317, 49445, 53542, 57670, 61799};
        constexpr u16 neutral[] = {0,     4226,  8452,  12678, 16936, 21162, 25388, 29614,
                                   35921, 40147, 44373, 48599, 52857, 57083, 61309, 65535};
        const u16* palette = accented ? accent : neutral;
        u32 i = 0;
        for (u32 x = 0; x < width; ++x) {
            u16* dst = frame + start + x * 256;
            for (u32 y = 0; y < height; ++y, ++i) {
                dst[y] = palette[(grey[i >> 1] >> ((i & 1) * 4)) & 15];
            }
        }
    }
};
Tile icon;
Box spans[capacity];
u32 used;
bool overflow;
bool tile(u32 x, u32 y, u32 w, u32 h, const u8* src, u32 n, bool accented)
{
    if (!drawing || painting || overflow) {
        return false;
    }
    if (!icon.copy(x, y, w, h, src, n)) {
        overflow = true;
    } else {
        icon.accented = accented;
    }
    return !overflow;
}
void raster()
{
    for (u32 i = 0; i < used; ++i) {
        const auto& r = spans[i];
        const u32 ink = 0xff000000u + 0x10101u * r.shade;
        for (int y = r.y; y < r.y + r.height; ++y) {
            i32 a[] = {1024 * r.x, 1024 * y}, b[] = {1024 * (r.x + r.width - 1), 1024 * y};
            stock<void(i32*, i32*, const u32*)>(OPXY_STOCK(8d51f97e))(a, b, &ink);
        }
    }
}
#endif
void paint(Object* o, i32)
{
    if (!painting || o != &object || !bound || document != o->base.svg) {
        return;
    }
    painting = false;
#if defined(OPXY_MICROPHONE) || defined(OPXY_EDITOR)
    raster();
    // Same right-to-left RGB565 target as the SDK's LFO dots. Only paint
    // inside the retained compositor callback on the current stock target.
    if (icon.width) {
        const u32 buffer = word(0x08035d44);
        if (buffer && !(buffer & 3) &&
            (buffer == word(OPXY_STOCK(84017a60)) || buffer == word(OPXY_STOCK(84017a64)))) {
            icon.paint(at<u16>(buffer));
        }
    }
#endif
    Renderer::apply(o, prepared);
    screen::draw(&o->base);
}
char* construct(char* memory, u32 page)
{
    if (memory != reinterpret_cast<char*>(&object)) {
        return nullptr;
    }
    return reinterpret_cast<char*>(screen::construct(&object, page, 256, asset, &methods));
}
const Screen display = {reinterpret_cast<char*>(&object), sizeof(Object),
                        reinterpret_cast<const char*>(&methods), asset, construct};
Record registration(u32 id)
{
    return {nullptr, nullptr, "performance", nullptr, reinterpret_cast<const char*>(Address(id)),
            0};
}
constexpr u8 candidates[] = {
    254, 252, 251, 240, 239, 238, 237, 236, 235, 234, 230, 229, 227, 224, 220, 217, 216, 215,
    214, 211, 208, 207, 206, 202, 201, 200, 199, 198, 197, 196, 195, 194, 193, 192, 191, 190,
    189, 188, 187, 186, 185, 184, 183, 182, 181, 180, 179, 178, 177, 176, 175, 174, 173, 172,
    171, 170, 169, 168, 167, 166, 165, 164, 163, 162, 161, 160, 159, 158, 157, 156, 155, 154,
    153, 152, 151, 150, 149, 148, 147, 146, 145, 144, 143, 142, 141, 140, 139, 138, 137, 136,
    135, 134, 133, 132, 131, 130, 129, 128, 127, 126, 125, 124, 123, 122, 121, 120, 119, 118,
    117, 116, 115, 114, 113, 112, 111, 110, 109, 108, 107, 106, 105, 104, 103, 102, 101, 100,
    99,  98,  97,  96,  95,  94,  93,  92,  91,  90,  89,  88,  87,  86,  85,  84,  83,  82};
bool available()
{
    if (!attempted) {
        attempted = true;
        methods = {&screen::destroy<Object>,
                   &screen::destroy<Object>,
                   screen::kStock8.pointer(),
                   paint,
                   init,
                   screen::kStock20.pointer()};
        for (u8 id : candidates) {
            const auto entry = registration(id);
            if (sdk_register_screen(&entry, &display) == 1) {
                slot = id;
                break;
            }
            if (object.base.vtable || object.base.loader) {
                return false;
            }
        }
        if (!slot) {
            return false;
        }
        if (!object.base.svg) {
            stock<void(screen::Base*)>(OPXY_STOCK(8d520ce0))(&object.base);
        }
        if (object.base.svg && !bound) {
            stock<void(const void*)>(OPXY_STOCK(8d521028))(object.base.svg);
            init(&object);
        }
    }
    if (!slot || !bound || !document || document != object.base.svg) {
        return false;
    }
    const auto entry = registration(slot);
    return sdk_screen_ready(&entry, &display) == 1;
}
bool present(const ::opxy::performance::Page& frame)
{
    if (!drawing || !bound || !::opxy::draw::valid(frame)) {
        return false;
    }
    // Copy the borrowed frame. Never draw stock or dispatch new events from
    // inside the contributor callback. Retained leaves belong to the compositor.
#if defined(OPXY_MICROPHONE) || defined(OPXY_EDITOR)
    if (overflow) {
        return false;
    }
#endif
    prepared = frame;
    painting = true;
    return true;
}
} // namespace retained
