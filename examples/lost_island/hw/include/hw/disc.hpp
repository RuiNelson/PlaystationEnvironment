#pragma once

#include "machine.hpp"

/// Files from the disc's root folder, by names in capital letters.
namespace disc {

void start();
void onInterrupt();

/// Loads a whole file into newly allocated memory. Null when it is not there.
void *load(const char *name, u32 *size = nullptr);

} // namespace disc
