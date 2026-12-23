#include "require.hpp"

#include <stdio.h>
#include <stdlib.h>

void failCheck(const char* expression, const char* file, int line)
{
    fprintf(stderr, "%s:%d failed check: %s\n", file, line, expression);
    exit(EXIT_FAILURE);
}
