#pragma once

#include "maths.hpp"

/// Models and textures as blender/build_assets.py packs them. They are used where they are loaded.

enum class Texture : u8 {
    None, Front0, Front1, Front2, Front3, Front4, Front5, Front6, Front7, Cobbles, Paving, Grass, Water, Tiles, Slate, Stone,
    Plaster, CobblesFar, PavingFar, Gothic, Clock, Glow, Tree, Cloud0, Cloud1, Spokes, Feathers, Eye, Lamp, Wicker, Skyline, Wheel, Count,
};

/// One of a texture's three sizes. Two corners' coordinates share a word: ((uv >> shift) & mask) + base.
struct Look {
    u32 base, mask;
    u16 clut, page;
    u16 shift;
    u8  right, bottom; ///< the last texel, in its first size
};

struct Point {
    s16 x, y, z, unused;
};

enum Kind : u8 { kQuad = 1, kBothSides = 2, kShaded = 4, kTextured = 8 };

struct Batch {
    Texture texture;
    u8      kind;
    u16     count;
};
struct Face {
    u8 corner[4], shade[4];
};
struct TexturedFace : Face {
    u16 uv[4];
};

struct LitShade {
    u32 color;
    s16 normal[4];
};

struct Part {
    s16 pivot[3];
    u16 radius;
    u8  points, shades, batches, layer; ///< layer: 1 ground, 2 water
    u16 far;     ///< at this distance something simpler takes its place, or nothing; 0 for never
    u16 coarse;  ///< whether the part after this one is that

    const Point *pointList() const { return reinterpret_cast<const Point *>(this + 1); }
    const void  *shadeList() const { return pointList() + points; }
};
static_assert(sizeof(Part) == 16 && sizeof(Look) == 16 && sizeof(LitShade) == 12);

struct Model {
    u32 parts;
    u32 offsets[1];

    const Part &part(u32 index) const {
        return *reinterpret_cast<const Part *>(reinterpret_cast<const u8 *>(this) + offsets[index]);
    }
};

/// The baked movement of the rider's pieces.
struct Placement {
    s16 rotation[9];
    s16 at[3]; ///< 8192 a metre
};
struct Motion {
    u16 pieces, steps;
    u32 period; ///< in fields, 65536 each

    const u8        *order() const { return reinterpret_cast<const u8 *>(this + 1); }
    const Placement *step(u32 index) const {
        return reinterpret_cast<const Placement *>(order() + ((pieces + 3u) & ~3u)) + (index + 1) * pieces;
    }
    const Placement *bent() const { return step(~0u); } ///< the first pose, steering to the left
};
enum Piece : u8 { kFrame, kSteering, kWheelRear, kWheelFront, kCrank, kBody, kScarf, kScarfTail, kNeck, kHead, kJaw };
