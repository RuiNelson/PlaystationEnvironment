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

/// One of them on the island, within its region: 512 units a metre from the south-western corner.
struct Thing {
    u32 at;    ///< x, and z in the upper half
    s16 y;     ///< 256 a metre
    u8  model;
    u8  look;  ///< heading in 16ths of a turn, and size in the upper two bits

    s32 x() const { return static_cast<s32>(at & 0xFFFF); }
    s32 z() const { return static_cast<s32>(at >> 16); }
};

/// A corner of the ground's grid.
struct Ground {
    s16 y;     ///< 256 a metre
    u8  color;
    u8  kind;  ///< see world::Surface
};

/// 64 by 64 m of the island: what comes from the disc in one piece. Its four chunks are 32 m wide.
struct Region {
    static constexpr u32 kSide = 17; ///< corners; the last ones are also the next region's first

    struct Chunk {
        u16 first, solid, count, unused; ///< of its things here; the solid ones come first
    };
    u32    first;  ///< the number of its first thing on the island
    u32    count;
    Chunk  chunks[4];
    Ground ground[kSide * kSide];

    const Thing *things() const { return reinterpret_cast<const Thing *>(this + 1); }
};

/// What is always there.
struct Island {
    struct Bounds {
        s16 low, high; ///< y of a chunk's ground, high being the smaller number
    };
    struct Entry { ///< of a region in the file with all of them
        u16 from;  ///< in sectors
        u8  sectors;
        u8  packs; ///< a bit for each that it needs
    };
    struct Kind {      ///< of a model
        s16 gone, fine; ///< how far it is drawn, and up to where in all its detail; 16 a metre
        u8  pack;       ///< 255 for one of those that are always there
        u8  number;     ///< in the pack, or among those
        u16 unused;
    };

    u32 palette, far, bounds, regions, kinds, models; ///< offsets; far: the ground's corners every 32 m
    u32 thingCount, modelCount;

    template <typename T>
    const T *at(u32 offset) const { return reinterpret_cast<const T *>(reinterpret_cast<const u8 *>(this) + offset); }
};

// ── Bodies ──────────────────────────────────────────────────────────────────

/// What has a skeleton: 1024 units a metre. Points belong to a piece, but faces may join points of
/// several, so that joints have no gaps. The faces with four corners come first.
struct Shade {
    u32 color;     ///< with anything in the upper byte it shines by itself: neither light nor haze nor a flash changes it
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
/// One with a texture: how far across it, and down in the upper half, for each corner. Its shades are 128 for the
/// texture's own colours.
struct PaintedFace : SkinFace {
    u16 uv[4];
};
struct Skin {
    u16 joints, points, shades, quads, triangles, motions;
    u16 radius;  ///< from its place on the ground
    s16 middle;
    u32 jointAt, pointAt, shadeAt, faceAt, motionAt; ///< offsets
    u16 paintedQuads, paintedTriangles; ///< they come after the other faces

    template <typename T>
    const T *at(u32 offset) const { return reinterpret_cast<const T *>(reinterpret_cast<const u8 *>(this) + offset); }
};
static_assert(sizeof(Skin) == 40);

/// Key poses one after the other: ticks until the next, the first piece's place, and three angles a piece.
struct Motion {
    u16 keys;
    u16 loops;
    u32 at; ///< offset in the skin, or in the bank
};
/// More movements for a skeleton, that are only there for a while: those of a scene.
struct MotionBank {
    u16 joints, motions;
    const Motion *list() const { return reinterpret_cast<const Motion *>(this + 1); }
};
