#pragma once

// Made by blender/build_assets.py: do not change it here.

#include "engine/maths.hpp"

/// Numbers of the island's models.
enum Prop : u32 {
    kPalm,
    kPalmFar,
    kTreeBroad,
    kTreeBroadFar,
    kTreeTall,
    kTreeTallFar,
    kTreeFar,
    kBush,
    kFern,
    kBanana,
    kTuft,
    kFlowers,
    kRock,
    kRockSmall,
    kCrate,
    kBarrel,
    kDriftwood,
    kStick,
    kFallenTrunk,
    kWreckBow,
    kWreckStern,
    kWreckSide,
    kWreckMast,
    kSpring,
    kFruitBush,
    kNightFlower,
    kNightFlowerOpen,
    kMushrooms,
    kProps,
};

/// Where something happens; in metres.
namespace places {
struct Place {
    s16 x, z;
    constexpr Vector at() const { return {x * kMetre, 0, z * kMetre}; }
};
inline constexpr Place kWake = {4, -194};
inline constexpr Place kStick = {-22, -176};
inline constexpr Place kDunes = {-46, -160};
inline constexpr Place kSpring = {-72, -140};
inline constexpr Place kGate = {-28, -120};
inline constexpr Place kFork = {6, -100};
inline constexpr Place kTrunk = {38, -86};
inline constexpr Place kHollow = {86, -72};
inline constexpr Place kGlade = {20, -34};
inline constexpr Place kBarrier = {-16, -16};
inline constexpr Place kRavine = {-38, 2};
inline constexpr Place kArena = {-60, 32};
inline constexpr Place kClimb = {-56, 60};
inline constexpr Place kRidge = {-34, 78};
inline constexpr Place kLookout = {-10, 84};
} // namespace places

/// Things that are only in one place: their numbers on the island.
namespace single {
constexpr u32 kWreckBow1 = 38;
constexpr u32 kWreckStern1 = 39;
constexpr u32 kWreckSide1 = 40;
constexpr u32 kWreckMast1 = 41;
constexpr u32 kCrate1 = 240;
constexpr u32 kCrate2 = 241;
constexpr u32 kBarrel1 = 34;
constexpr u32 kBarrel2 = 192;
constexpr u32 kCrate3 = 242;
constexpr u32 kDriftwood1 = 199;
constexpr u32 kDriftwood2 = 289;
constexpr u32 kStick1 = 200;
constexpr u32 kSpring1 = 383;
constexpr u32 kFruitBush1 = 384;
constexpr u32 kFruitBush2 = 964;
constexpr u32 kFruitBush3 = 1629;
constexpr u32 kFallenTrunk1 = 1593;
constexpr u32 kNightFlower1 = 2401;
constexpr u32 kNightFlower2 = 2402;
constexpr u32 kNightFlower3 = 2403;
constexpr u32 kSpring2 = 2443;
constexpr u32 kMushrooms1 = 2050;
constexpr u32 kMushrooms2 = 2051;
constexpr u32 kMushrooms3 = 2460;
constexpr u32 kMushrooms4 = 1642;
constexpr u32 kMushrooms5 = 1643;
} // namespace single
