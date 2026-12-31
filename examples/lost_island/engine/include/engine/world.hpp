#pragma once

#include "assets.hpp"

/**
 * The island: its ground, a grid of 128 by 128 cells of 4 m, and what stands on it. The middle of
 * the island is at 0, 0, and the sea at y 0.
 */
namespace world {

constexpr s32 kCells = 128, kCellShift = 14;             ///< a cell in 4096ths of a metre
constexpr s32 kChunks = 16, kChunkShift = kCellShift + 3; ///< 8 by 8 cells
constexpr s32 kHalf = kCells / 2 << kCellShift;

/// What the ground is made of: for the sound of steps, and for where one can go.
enum Surface : u8 { kSand, kWetSand, kGrass, kEarth, kRock, kWater, kSurfaces };

void start(const Island *island);
void draw();

struct Floor {
    s32     y;      ///< in 4096ths of a metre
    s32     dx, dz; ///< how much it falls to the east and the north, 4096 being 45 degrees
    Surface kind;
};
/// The ground at a place, whatever its y.
Floor floor(s32 x, s32 z);
s32   height(s32 x, s32 z); ///< only its y

/// Moves somebody with a radius out of what is solid. Tells whether there was anything.
bool push(Vector &place, s32 radius);
/// Whether something solid, or the ground, is between two places: how far along it is, or 4096.
s32 clear(const Vector &from, const Vector &to);

const Model &model(u32 number);
u32          models();

/// The things of the island that are taken away, such as a barrier that opened. Counts in the order of the asset.
void hide(u32 thing, bool hidden);

/// How high the water's edge reaches now, in 4096ths of a metre above the sea; it comes and goes.
s32 tide();

} // namespace world
