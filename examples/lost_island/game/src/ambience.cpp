#include "game.hpp"

/// The island's own noises: how loud each is follows from where she is, and from the hour.
namespace ambience {

namespace {

enum Layer : u32 { kSurfLayer, kWindLayer, kLeavesLayer, kInsectsLayer, kStreamLayer, kCricketsLayer, kRainLayer };

/// The stream, in metres.
constexpr s16 kStream[][2] = {{100, -20}, {74, -46}, {52, -66}, {36, -88}, {44, -116}, {60, -146}, {66, -178}};

u32 calls; ///< steps until an animal is heard

s32 part(s32 value, s32 from, s32 to) { return limit((value - from) * 64 / ((to - from) / 64), 0, 4096); }

} // namespace

/// The sets of sounds that belong to the place and the hour. There is room for two.
u32 sets(bool storm, bool dark, bool coast) {
    if (storm)
        return 1u << kStormSet | 1u << kCoastSet;
    const u32 hour = 1u << (dark ? kNightSet : kDaySet);
    const Vector arena = places::kArena.at();
    if (creatures::jaguar() || (progress.has(Progress::kLight) && !progress.has(Progress::kJaguar) && length(arena.x - girl.place.x, arena.z - girl.place.z) < 90 * kMetre))
        return hour | 1u << kJaguarSet;
    return hour | (coast ? 1u << kCoastSet : 0);
}

void step() {
    const Vector &at    = draw::camera().at;
    const bool    storm = hours::now() == hours::kStorm, dark = hours::dark();
    // Every step, for what comes is taken in pieces. The surf cannot be heard far inland.
    audio::want(sets(storm, dark, at.z < -70 * kMetre));
    if (game::steps % 15 != 0)
        return;
    const bool hushed = creatures::jaguar() != nullptr; // everybody else is quiet
    // The surf comes and goes like the water's edge.
    const s32 coast = part(at.z, -115 * kMetre, -195 * kMetre), inside = part(at.z, -165 * kMetre, -110 * kMetre), high = part(-at.y, 8 * kMetre, 26 * kMetre);
    const s32 swell = 2900 + times(ec_sine(static_cast<s32>(game::steps * 34)), 1000);
    s32 brook = 0;
    for (const auto &spot : kStream)
        brook = most(brook, 4096 - length(at.x - spot[0] * kMetre, at.z - spot[1] * kMetre) / 7);
    audio::ambience(kSurfLayer, kSurfSound, storm ? 3600 : most(times(swell, coast), at.z < -90 * kMetre ? 220 : 0), 40);
    audio::ambience(kWindLayer, kWindSound, storm ? 3800 : 500 + times(high, 2200), 60);
    audio::ambience(kLeavesLayer, kLeavesSound, times(inside, 900 + times(ec_sine(static_cast<s32>(game::steps * 13)), 500)), 60);
    audio::ambience(kInsectsLayer, kInsectsSound, dark ? 0 : times(inside, 1500), 120);
    audio::ambience(kCricketsLayer, kCricketsSound, dark && !hushed ? times(inside, 2100) : 0, hushed ? 30 : 120);
    audio::ambience(kStreamLayer, kStreamSound, times(brook, 2600), 30);
    audio::ambience(kRainLayer, kRainSound, storm ? 3000 : 0, storm ? 20 : 60);

    if (storm || hushed)
        return;
    if (calls > 15) {
        calls -= 15;
        return;
    }
    ec_random &dice = game::dice;
    calls = 70 + ec_random_below(&dice, 190);
    const Vector from = girl.place + ahead(static_cast<s32>(ec_random_below(&dice, 4096)), (8 + static_cast<s32>(ec_random_below(&dice, 14))) * kMetre);
    const u32    one  = ec_random_below(&dice, 3);
    const audio::Sound who = dark ? (one == 0 ? kFrogSound : one == 1 ? kOwlSound : kFrogSound) : inside < 1500 ? kGullSound : one == 0 ? kParrotSound : kBirdSound;
    audio::playAt(who, from, 34 * kMetre, {.volume = 2600, .pitch = 3500 + static_cast<s32>(ec_random_below(&dice, 1300)), .priority = 0});
}

void quiet() {
    for (u32 i = 0; i <= kRainLayer; ++i)
        audio::ambience(i, static_cast<audio::Sound>(kSurfSound + i), 0, 30);
}

} // namespace ambience
