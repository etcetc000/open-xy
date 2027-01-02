/// @file
/// @brief The names projects have on the card.
#include "ProjectPaths.hpp"

namespace opxy::platform::project_file {
namespace {
/// A character as the card compares it.
/// @param c The character.
/// @return It, a capital letter as a small one.
char small(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}
} // namespace

i32 compare(const char* a, const char* b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return static_cast<unsigned char>(*a) - static_cast<unsigned char>(*b);
}

bool same(const char* a, const char* b)
{
    return !compare(a, b);
}

bool startsWith(const char* text, const char* start)
{
    while (*start && *text == *start) {
        ++text;
        ++start;
    }
    return !*start;
}

bool isWithin(const char* path, const char* start)
{
    while (*start && small(*path) == small(*start)) {
        ++path;
        ++start;
    }
    return !*start;
}

bool endsWith(const char* text, const char* ending)
{
    const u32 length = lengthOf(text);
    const u32 last = lengthOf(ending);
    return length >= last && same(text + length - last, ending);
}

const char* nameOf(const char* path)
{
    const char* name = path;
    for (; *path; ++path) {
        if (*path == '/') {
            name = path + 1;
        }
    }
    return name;
}

void Path::put(const char* text)
{
    while (*text) {
        if (length_ + 1 == kRoom) {
            whole_ = false;
            break;
        }
        text_[length_++] = *text++;
    }
    text_[length_] = 0;
}

void Path::number(u32 value)
{
    char digits[11] = {};
    u32 first = sizeof digits - 1;
    do {
        digits[--first] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value);
    put(digits + first);
}

void Path::drop(u32 count)
{
    length_ -= count;
    text_[length_] = 0;
}

bool Path::dropEnding(const char* ending)
{
    if (!endsWith(text_, ending)) {
        return false;
    }
    drop(lengthOf(ending));
    return true;
}
} // namespace opxy::platform::project_file
