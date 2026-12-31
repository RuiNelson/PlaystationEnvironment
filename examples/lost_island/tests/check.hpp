#pragma once

#include <cstdio>

/// Counts what is not as it should be, and says where.
inline int &failures() {
    static int count = 0;
    return count;
}

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            ++failures();                                                       \
        }                                                                       \
    } while (false)
