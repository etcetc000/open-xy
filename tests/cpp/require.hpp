#pragma once

// Keep module sources freestanding so device and preview compilers can check them too.
void failCheck(const char* expression, const char* file, int line);

#define OPXY_REQUIRE(...)                                                                          \
    do {                                                                                          \
        if (!(__VA_ARGS__)) {                                                                     \
            failCheck(#__VA_ARGS__, __FILE__, __LINE__);                                          \
        }                                                                                         \
    } while (false)
