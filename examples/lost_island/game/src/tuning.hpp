#pragma once

#include "engine/maths.hpp"

/// All numbers that make the game harder or easier. Lengths are in 4096ths of a metre, and times in
/// steps, 30 a second.
namespace tuning {

constexpr s32 perStep(s32 centimetresASecond) { return kMetre * centimetresASecond / 3000; }

// Maria Beatriz
constexpr s32 kWalk = perStep(150), kRun = perStep(440), kCircle = perStep(240), kRollSpeed = perStep(620);
constexpr s32 kSteep = 3700;          ///< no way up from here on; 4096 is 45 degrees
constexpr s32 kDeepest = kMetre * 7 / 10; ///< that she wades
constexpr s32 kLeaves = 6, kFireflies = 4; ///< at first
constexpr s32 kReach = kMetre * 19 / 10;
constexpr u32 kSafe = 36;             ///< after she was hurt
constexpr s32 kLockOn = 14 * kMetre;

// Light
constexpr s32 kLightReach = 9 * kMetre;
constexpr u32 kStunned = 170, kDazzled = 90;

// Animals
constexpr s32 kSnakeHealth = 2, kBatHealth = 1;
constexpr u32 kRattle = 26, kSnakeRests = 30; ///< before it lunges, and after
constexpr u32 kBatCircles = 75, kBatWarns = 14;

// The jaguar. What comes in threes is for the three parts of the fight, each harder than the one before.
constexpr s32 kJaguarHealth = 36, kPhaseHealth[3] = {36, 24, 12}; ///< each part begins with so much
constexpr u32 kSolid[3]   = {225, 190, 160};  ///< that Light makes it solid
constexpr u32 kPause[3]   = {66, 48, 34};     ///< between two attacks, and some more by chance
constexpr u32 kTell[3]    = {24, 19, 15};     ///< that it crouches before it pounces, or scrapes before it charges
constexpr u32 kOpen[3]    = {40, 32, 26};     ///< that it stands after an attack: the moment to answer
constexpr u32 kDizzy      = 84;               ///< after it has run into a boulder
constexpr s32 kStalkSpeed[3] = {perStep(200), perStep(250), perStep(300)};
constexpr s32 kCharge     = perStep(1080);
constexpr s32 kRing = kMetre * 48 / 100, kRingEnd = 14 * kMetre; ///< the roar's wave: a step, and how far it goes
constexpr s32 kArena      = 21 * kMetre;      ///< nobody leaves it during the fight

constexpr u32 kSwarmReturns = 450, kNearbyReturns = 50, kFruitReturns = 1500;

} // namespace tuning
