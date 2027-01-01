#pragma once

#include "machine.hpp"

/**
 * Files from the disc's root folder, by names in capital letters. load() waits for a whole file. begin()
 * does not wait: the sectors arrive by interrupts, 150 a second, while the program does something else.
 *
 *     disc::File file;
 *     if (disc::find("REGIONS.BIN", file)) {
 *         const disc::Part part = {memory, 2};
 *         disc::begin(file.sector + 14, &part, 1);
 *         while (disc::busy()) ...
 *     }
 */
namespace disc {

constexpr u32 kSector = 2048; ///< bytes

struct File {
    u32 sector; ///< the first one, on the disc
    u32 size;   ///< in bytes
};

void start();
void onInterrupt();

bool find(const char *name, File &file);

/// Some of the sectors that are read in one go, and where they are to be put: allocated memory.
struct Part {
    void *to;
    u32   sectors;
};
constexpr u32 kParts = 8;
/// Reads parts that lie on the disc one after the other. Only while nothing else is read.
void begin(u32 sector, const Part *parts, u32 count);
/// How many of the parts have arrived completely.
u32  arrived();
/// Until all have, and the drive is ready for something new.
bool busy();

/// Loads a whole file into newly allocated memory. Null when it is not there.
void *load(const char *name, u32 *size = nullptr);

} // namespace disc
