#pragma once

#include "assets.hpp"
#include "stream.hpp"

/**
 * The island: its ground, a grid of 128 by 128 cells of 4 m, and what stands on it. The middle of
 * the island is at 0, 0, and the sea at y 0.
 *
 * Only a rough form of it is always there. The rest are regions of 64 by 64 m, of which those around
 * somebody are kept in memory: 25, so that at least 118 m to every side are there. The others come from the
 * disc as they walk. around() sees to that, once a step.
 */
namespace world {

constexpr s32 kCells = 128, kCellShift = 14;             ///< a cell in 4096ths of a metre
constexpr s32 kChunks = 16, kChunkShift = kCellShift + 3; ///< 8 by 8 cells
constexpr s32 kHalf = kCells / 2 << kCellShift;
constexpr s32 kRegions = kChunks / 2, kRegionShift = kChunkShift + 1; ///< 2 by 2 chunks

/// What the ground is made of: for the sound of steps, and for where one can go.
enum Surface : u8 { kSand, kWetSand, kGrass, kEarth, kRock, kWater, kSurfaces };

/// @p regions: the file with all of them.
void start(const Island *island, const disc::File &regions);

/**
 * Keeps the regions around somebody in memory, and the packs of models that these need. With @p packs others
 * are kept too; those in @p needed have to be there at once.
 *
 * What the game may ask for (the ground, what is solid) reaches 64 m, so the nine regions around them have to be
 * there. They were asked for long before, and it is rare that they are not; then this waits. So the game goes
 * on in the same way however slow the disc is.
 */
void around(const Vector &who, u32 packs = 0, u32 needed = 0);
/// The same for somebody who comes from far away: waits until all is there.
void settle(const Vector &who, u32 packs = 0);
/// A region has arrived. For stream.hpp, and for tests.
void arrive(u32 number, const Region *region);
/// How often the ground was asked for, or should have been drawn, where there was none.
struct Missing {
    u32 asked, drawn;
};
const Missing &missing();

void draw();
/// What the camera is to see: trees that stand before it are left out.
void show(const Vector &place);

struct Floor {
    s32     y;      ///< in 4096ths of a metre
    s32     dx, dz; ///< how much it falls to the east and the north, 4096 being 45 degrees
    Surface kind;
};
/// The ground at a place, whatever its y. Farther than 64 m from who is in the middle it may be a guess.
Floor floor(s32 x, s32 z);
s32   height(s32 x, s32 z); ///< only its y

/// Something flat to stand on that is no ground: from one place to another, and so wide to either side.
struct Deck {
    Vector from, to;
    s32    half;
};
/// Those there are; they stay where they are.
void decks(const Deck *decks, u32 count);
/// Where somebody stands who was at a place: on the ground, or on a deck that is no more than a step higher than they are.
s32 stand(const Vector &place);

/// Moves somebody with a radius out of what is solid. Tells whether there was anything.
bool push(Vector &place, s32 radius);
/// Whether the ground is between two places: how far along it is, or 4096.
s32 clear(const Vector &from, const Vector &to);

/// Null while its pack is not there.
const Model *model(u32 number);
u32          models();

/// The things of the island that are taken away, such as a barrier that opened. They have the numbers in places.hpp.
void hide(u32 thing, bool hidden);

/// How high the water's edge reaches now, in 4096ths of a metre above the sea; it comes and goes.
s32 tide();

} // namespace world
