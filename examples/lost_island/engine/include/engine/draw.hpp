#pragma once

#include "assets.hpp"
#include "light.hpp"

#include "hw/gpu.hpp"

/**
 * Makes pictures of the world. One picture is
 *
 *     draw::begin(camera);
 *     world::draw();  body.draw(...);  draw::model(...);  text::write(...);
 *     draw::finish();
 */
namespace draw {

/// The picture's order, from the front.
enum Slot : u32 {
    kText   = 0,
    kFront  = 1,    ///< what lies over the picture
    kMain   = 2,    ///< the world, by its distance
    kMains  = 1056,
    kFar    = kMain + kMains, ///< the island beyond what is drawn in detail
    kFars   = 64,
    kSea    = kFar + kFars,
    kLights = kSea + 1, ///< sun, moon and stars
    kSky    = kLights + 1,
    kSlots,
};

constexpr s32 kLens = 256; ///< distance of the picture's plane, in pixels
constexpr u32 kNearer = 7; ///< the sum of four distances, shifted by this, is a slot of kMain

struct Camera {
    Vector at;           ///< in 4096ths of a metre
    s32    heading, down;
};

/// Counts for the meters, over a whole picture.
extern hw::Work work;

void start();
/// With @p plain there is neither sky nor sea, but that one colour: for what fills the picture by itself.
void begin(const Camera &camera, s32 plain = -1);
void finish();

const Camera &camera();
const Matrix &view();
/// Where it is from the camera: right, down and ahead, in 256ths of a metre.
Vector seen(const Vector &place);
/// Whether any of a ball may be in the picture.
bool visible(const Vector &seen, s32 radius);
/// A place on the screen; false when it is behind or far outside.
bool project(const Vector &place, s32 &x, s32 &y, s32 &depth);

/// The line of the screen where something at an angle above the horizon is; less than 0 is below it.
s32 row(s32 angle);

/// A model that stands at a place. The size is 4096 for its own. With @p through one sees half of what is behind.
void model(const Model &model, const Vector &place, s32 heading, s32 size = kOne, bool through = false);

/// Four corners in the world, joined by a surface: a, b above c, d. The code is that of the GPU
/// for a shaded polygon with four corners, 0x38, or 0x3A for one that shines through half. kAdded
/// makes what is behind brighter.
constexpr u32 kAdded = 0x13A;
struct Corner {
    Vector place;
    u32    color;
};
void surface(const Corner (&corners)[4], u32 code, s32 nearer = 0);
/// A dark patch on the ground under somebody.
void shadow(const Vector &place, s32 radius);

/// Rectangles over the picture. With @p through the picture behind is still half seen.
void box(s32 x, s32 y, s32 width, s32 height, u32 color, bool through = false, u32 slot = kFront);
/// Takes a grey away from the whole picture, up to 255 for black, or adds it, up to white.
void fade(u32 grey, bool white = false);
/// A round light at a place, which makes brighter what is behind: radius in 4096ths of a metre.
void glow(const Vector &place, s32 radius, u32 color);

// ── For those who draw much ─────────────────────────────────────────────────

/// Polygons go to table[sum of the corners' distances >> shift].
struct Order {
    u32 *table;
    s32  shift;
};
/// The main one, farther away by some slots.
inline Order mains(u32 farther = 0) { return {gpu::list->table + kMain + farther, kNearer}; }

/// A corner on the way to the screen: its place in what the GTE is set to, and what comes of it.
struct Node {
    Point point;
    u32   screen, depth, color;
};
/// Draws four corners that may be too near for the GTE or too large for the GPU: cuts them as far as needed.
void careful(Node (&nodes)[4], u32 code, const Order &order);
/// Puts three on the screen.
void project(Node &a, Node &b, Node &c);

/// Batches of faces, whose points are on the screen already.
void batches(const Model &model, const u32 *screen, const u32 *depths, const u32 *colors, const Order &order, bool near, bool through = false);
/// Points, three at a time, to the screen.
void transform(const Point *from, u32 count, u32 *screen, u32 *depths);

} // namespace draw
