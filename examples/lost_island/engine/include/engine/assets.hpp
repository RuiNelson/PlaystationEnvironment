#pragma once

#include "maths.hpp"

/**
 * What blender/ makes, in the form in which it is used where it was loaded. The world's colours are
 * numbers in a palette of 256, so that the light of the hour and the haze can change them all.
 */

struct Point {
    s16 x, y, z, unused;
};

enum Kind : u8 { kQuad = 1, kBothSides = 2, kShaded = 4 };

struct Batch {
    u8  kind, unused;
    u16 count;
};
/// Triangles have their third corner twice. With one colour that is the first.
struct Face {
    u8 corner[4], color[4];
};

/// A thing that stands somewhere: 256 units a metre, on its own ground.
struct Model {
    s16 middle;  ///< the y of the ball around it
    u16 radius;
    u8  points, batches;
    u8  solid;   ///< radius of what one runs into, in 16ths of a metre; 0 for nothing
    u8  sway;    ///< in the wind, 0 to 255
    u16 farAt, goneAt; ///< from this distance on (16 a metre) the model after it takes its place, or nothing; 0 for never
    s16 top;     ///< of what is solid
    u16 unused;

    const Point *pointList() const { return reinterpret_cast<const Point *>(this + 1); }
    const u8    *batchList() const { return reinterpret_cast<const u8 *>(pointList() + (points + 2u) / 3 * 3); }
};
static_assert(sizeof(Model) == 16);

/// One of them on the island. 128 units a metre from the south-western corner.
struct Thing {
    u16 x, z;
    s16 y;     ///< 256 a metre
    u8  model;
    u8  look;  ///< heading in 16ths of a turn, and size in the upper two bits
};

/// A corner of the ground's grid.
struct Ground {
    s16 y;     ///< 256 a metre
    u8  color;
    u8  kind;  ///< see World::Surface
};

struct Chunk {
    u16 first, solid, count; ///< of its things; the solid ones come first
    s16 low, high;           ///< y of the ground, high being the smaller number
    u16 unused;
};

struct Island {
    u32 palette, ground, chunks, things, models; ///< offsets
    u32 thingCount, modelCount;
    u32 unused;

    template <typename T>
    const T *at(u32 offset) const { return reinterpret_cast<const T *>(reinterpret_cast<const u8 *>(this) + offset); }
};

// ── Bodies ──────────────────────────────────────────────────────────────────

/// What has a skeleton: 1024 units a metre. Points belong to a piece, but faces may join points of
/// several, so that joints have no gaps. The faces with four corners come first.
struct Shade {
    u32 color;
    s16 normal[4];
};
struct Joint {
    s16 pivot[3]; ///< in the piece it hangs from
    u8  parent;   ///< its own number for the first
    u8  points;   ///< a multiple of three
    u8  shades;
    u8  unused[3];
};
struct SkinFace {
    u16 corner[4], shade[4]; ///< in the first shade's upper 3 bits: how many slots nearer, for what is painted on another face
};
struct Skin {
    u16 joints, points, shades, quads, triangles, motions;
    u16 radius;  ///< from its place on the ground
    s16 middle;
    u32 jointAt, pointAt, shadeAt, faceAt, motionAt; ///< offsets
    u32 unused;

    template <typename T>
    const T *at(u32 offset) const { return reinterpret_cast<const T *>(reinterpret_cast<const u8 *>(this) + offset); }
};
static_assert(sizeof(Skin) == 40);

/// Key poses one after the other: ticks until the next, the first piece's place, and three angles a piece.
struct Motion {
    u16 keys;
    u16 loops;
    u32 at; ///< offset in the skin
};
