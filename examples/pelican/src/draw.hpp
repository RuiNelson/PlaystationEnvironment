#pragma once

#include "model.hpp"

/// Builds the lists of commands that the GPU draws, back to front.
namespace draw {

/// Where everything goes, from the back: the sky, the ground, shadows on it, what stands there, and text.
enum Slot : u32 {
    kEnd     = 0,
    kText    = 1,
    kMain    = 2,
    kMains   = 1024,
    kShadows = kMain + kMains,
    kGround  = kShadows + 1,
    kGrounds = 128,
    kSky     = kGround + kGrounds, ///< four, the last one is the farthest
    kFirst   = kSky + 4, ///< what has to be done before
    kStart,
    kSlots,
};

/// The sum of four distances, shifted, is a place in a table. Nothing is checked, for want of time:
/// the tables are as large as the distances that can come.
struct Order {
    u32 *table;
    s32  shift;
};

struct Camera {
    Matrix turn; ///< right, down and ahead, in the city
    Vector eye;  ///< 4096 a metre
    s32    lens; ///< distance of the picture's plane, in pixels
    s32    slant; ///< of the picture's corners: how much a sphere's radius counts at its edge
};

struct Counters {
    u32 points, faces, polygons, shades, careful;
};

void start(const Look *looks);

/// Starts a list; false when the GPU still needs both.
void begin(const Camera &camera);
/// Ends it and gives its address.
u32 finish();

/// A table for everything that is always at the same place in the picture's order.
Order only(Slot slot);

const Camera   &camera();
Counters        counters();
Order           mains();
Order           grounds();

/// Room for a polygon, already in its slot; words without the first.
u32 *add(u32 words, u32 slot);
u32 *add(u32 words, const Order &order, s32 depths);
bool full();

/// Something in the city, in 256ths of a metre: is it in view, and where from the camera?
bool visible(const Vector &place, s32 radius, Vector &seen);
/// A point in the city, 256 a metre, on the screen. False when it is behind the camera or far outside.
bool project(const Vector &place, s32 &x, s32 &y, s32 &z);

/// Before parts of the city are drawn, and nothing else is to come between them.
/// Those that are smaller than some pixels are left out, and the simple ones come at the distance
/// that they give through a lens of so many pixels. With @p blur the small textures come sooner:
/// the GPU's cache likes them.
void beginParts(s32 pixels, s32 lens, s32 blur = 0);
/// Three points on the screen, by the rotation and translation that are set.
void project(const Point (&points)[3], u32 (&screen)[3]);

/// A part of the city, or the simpler one that takes its place farther away.
void part(const Part &part, const Part *simple);
/// A piece of the rider: how it lies towards the camera, 1024 a metre, and its colours in the light.
void piece(const Part &part, const Matrix &turn, const Vector &at, const u32 *colors, const Order &order);
/// Colours of a piece in the light that has been set.
void light(const Part &part, u32 *colors);

/// A flat, dark spot and the like: any four corners in the city, 256 a metre.
struct Corner {
    s32 x, y, z; ///< from the camera
    s32 u, v;
    s32 r, g, b;
};
/// Goes to the GPU cut into as many pieces as it takes.
void surface(const Corner (&corners)[4], u32 code, const Look *look, const Order &order);
Vector fromCamera(const Vector &place);

const Look &look(Texture texture, u32 level = 0);

} // namespace draw
