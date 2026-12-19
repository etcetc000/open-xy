#include <opxy/ui/ParameterHeader.hpp>

#include "require.hpp"

namespace {
bool same(const char* a, const char* b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}
constexpr opxy::parameters::Table<9, 4> kTable{};
constexpr auto paged = [] {
    opxy::parameters::Table<9, 8> table{};
    table.entries[8].label = "Rate";
    return table;
}();
struct Shift {
    bool held;
    opxy::i32 values[8];
    unsigned line = 0;
};
} // namespace
int main()
{
    using opxy::text::TextBuilder;
    char text[64]{};
    TextBuilder(text).appendInteger(-2147483647 - 1).append(" ").appendDecimal(-7, 3);
    OPXY_REQUIRE(same(text, "-2147483648 -0.007"));
    TextBuilder(text).appendNoteName(60).append(" ").appendNoteName(61,
                                                                    opxy::text::NoteStyle::Flat);
    OPXY_REQUIRE(same(text, "C4 Db4"));
    TextBuilder(text)
        .appendSigned(1)
        .appendPercent(10)
        .appendCents(3)
        .appendHz(5)
        .appendMilliseconds(8)
        .appendDecibels(-3);
    OPXY_REQUIRE(same(text, "+110%3c5 Hz8 ms-3 dB"));
    char shortText[4] = {'x', 'x', 'x', '!'};
    TextBuilder small(shortText, 3);
    OPXY_REQUIRE(!small.append00to99(7).truncated());
    OPXY_REQUIRE(small.append("more").truncated() && same(shortText, "07") && shortText[3] == '!');
    OPXY_REQUIRE(TextBuilder(nullptr, 0).append("a").truncated());
    opxy::draw::Input input{};
    opxy::draw::PageHeader state{};
    opxy::draw::Frame<2, 64, 2, 0, 16> frame{};
    opxy::ui::ParameterHeader<kTable> header(state);
    header.setCaption(1, "Alt");
    header.draw(input, frame);
    OPXY_REQUIRE(same(frame.header[0], "00") && same(frame.header[1], "Alt"));
    header.draw(input, frame, 0, Shift{true, {0x7fffffff}});
    OPXY_REQUIRE(same(frame.header[0], "99") && same(frame.header[1], ""));
    opxy::draw::Frame<0, 0, 8, 16, 16> page{};
    opxy::ui::ParameterHeader<paged> pages(state);
    pages.draw(input, page, 0, Shift{true, {0x7fffffff}, 1});
    OPXY_REQUIRE(same(page.header[0], "") && same(page.header[3], ""));
    pages.draw(input, page, 0, Shift{true, {0x7fffffff}, 0});
    OPXY_REQUIRE(same(page.header[0], "99") && same(page.header[1], ""));
    return 0;
}
