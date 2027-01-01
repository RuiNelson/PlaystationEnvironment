#pragma once

#include "maths.hpp"

#include "hw/disc.hpp"

/**
 * What comes from the disc while the game goes on. Whoever wants something asks for it, and is told when it
 * is there; many can ask at once. What is needed first is read first, and of several such things the one that
 * the drive gets to soonest. Neighbours on the disc are read in one go, for going to another place takes the
 * drive as long as reading twenty sectors.
 *
 *     stream::read(file, 14, 2, memory, stream::Haste::Soon, arrived, 7);
 *     stream::step();      // once a picture: here arrived(7) is called, when it is time
 *
 * How soon something comes differs from console to console and from time to time. So nothing that happens in the
 * game may depend on it: what the game needs for that has to be asked for long before, and waited for with
 * stream::wait() should it be missing all the same.
 */
namespace stream {

enum class Haste : u8 { Later, Soon, Now };

using Done = void (*)(u32 what);

void start();
/// Whole sectors of a file. False when too many wait already: ask again.
bool read(const disc::File &file, u32 from, u32 sectors, void *to, Haste haste, Done done, u32 what);
/// Changes the haste of what was asked for with this function and number.
void hasten(Done done, u32 what, Haste haste);
void step();
/// Goes on with nothing but reading until something is so.
void wait(bool (*so)());
bool idle();

/// Since the start: sectors, how often the drive had to go to another place, how often and how many fields
/// the game had to wait, and how many of these a picture was late.
struct Figures {
    u32 sectors, places, waits, waited, late;
};
const Figures &figures();

} // namespace stream
