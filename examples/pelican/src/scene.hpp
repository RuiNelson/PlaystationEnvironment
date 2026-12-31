#pragma once

#include "maths.hpp"

/// The ride: the street, the rider on it, and the camera.
namespace scene {

enum class View : u8 { Follow, Tour, Square, Count };

/// What the controller moves. Angles are 4096 a turn, lengths 4096 a metre.
struct Aim {
    s32  yaw, pitch, distance, field, height; ///< field: of view, across
    View view;
};
constexpr Aim kFirstAim = {620, 130, 5 * kOne, 640, kOne * 11 / 10, View::Follow};
constexpr s32 kNarrowest = 260, kWidest = 1190, kNearest = 7168, kFarthest = 20 * kOne;

void start();
/// One field further. Standing still only the camera moves.
void step(bool riding);
/// How much there is time for: 0 to 3. Costs are told after each field, in lines, and it follows.
void budget(u32 cpu, u32 gpu);
u32  detail();
/// Puts all of it into the list that has been begun... and begins it.
void build();

Aim &aim();
void limitAim(Aim &aim);
/// The pelican opens its bill.
void speak();

struct Sounds {
    s32  fountain;     ///< how near, 0 to 4096
    bool gull;         ///< one cries now
    s32  gullPan;
};
Sounds sounds();

} // namespace scene
