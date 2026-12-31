#pragma once

#include <cstdio>
#include <cstdlib>
#include <iostream>

/// Checks that stay on in release builds, unlike assert().
#define CHECK(condition)                                                                    \
    do {                                                                                    \
        if (!(condition)) {                                                                 \
            std::cerr << __FILE__ << ':' << __LINE__ << ": failed: " #condition "\n";       \
            std::exit(1);                                                                   \
        }                                                                                   \
    } while (false)

#define CHECK_EQUAL(actual, expected)                                                       \
    do {                                                                                    \
        const auto checkActual   = (actual);                                                \
        const auto checkExpected = (expected);                                              \
        if (!(checkActual == checkExpected)) {                                              \
            std::cerr << __FILE__ << ':' << __LINE__ << ": " #actual " is " << std::hex     \
                      << std::showbase << +checkActual << ", not " << +checkExpected << "\n"; \
            std::exit(1);                                                                   \
        }                                                                                   \
    } while (false)
