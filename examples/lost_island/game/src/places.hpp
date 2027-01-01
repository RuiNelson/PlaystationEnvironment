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
    kAmber,
    kBoulder,
    kShipHull,
    kShipSails,
    kProps,
};

/// And of the packs with those that are not always there.
enum PropPack : u32 {
    kWreckPack,
    kSpringPack,
    kFlowersPack,
    kTrunkPack,
    kShipPack,
    kPropPacks,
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
constexpr u32 kWreckBow1 = 36;
constexpr u32 kWreckStern1 = 37;
constexpr u32 kWreckSide1 = 38;
constexpr u32 kWreckMast1 = 39;
constexpr u32 kCrate1 = 469;
constexpr u32 kCrate2 = 470;
constexpr u32 kBarrel1 = 34;
constexpr u32 kBarrel2 = 308;
constexpr u32 kCrate3 = 471;
constexpr u32 kDriftwood1 = 313;
constexpr u32 kDriftwood2 = 515;
constexpr u32 kStick1 = 314;
constexpr u32 kSpring1 = 194;
constexpr u32 kFruitBush1 = 195;
constexpr u32 kFruitBush2 = 1108;
constexpr u32 kFruitBush3 = 1602;
constexpr u32 kFallenTrunk1 = 1458;
inline constexpr Vector kFallenTrunk1At = {147456, -18311, -356352};
constexpr u32 kNightFlower1 = 2171;
constexpr u32 kNightFlower2 = 2172;
constexpr u32 kNightFlower3 = 2173;
constexpr u32 kNightFlower4 = 2174;
constexpr u32 kNightFlower5 = 2175;
constexpr u32 kSpring2 = 2324;
constexpr u32 kMushrooms1 = 2226;
constexpr u32 kMushrooms2 = 2227;
constexpr u32 kMushrooms3 = 2339;
constexpr u32 kMushrooms4 = 1616;
constexpr u32 kMushrooms5 = 1617;
constexpr u32 kBoulder1 = 2876;
constexpr u32 kBoulder2 = 2759;
constexpr u32 kBoulder3 = 2686;
constexpr u32 kBoulder4 = 2801;
constexpr u32 kBoulder5 = 2802;
constexpr u32 kFruitBush4 = 2877;
constexpr u32 kFruitBush5 = 2687;
constexpr u32 kSpring3 = 2878;
} // namespace single
