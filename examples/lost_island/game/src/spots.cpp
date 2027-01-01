#include "game.hpp"

#include "engine/draw.hpp"

#include "hw/pads.hpp"

using namespace tuning;

namespace spots {

namespace {

enum Use : u8 { kStickUse, kFruitUse, kSpringUse, kAmberUse };
struct Spot {
    Use use;
    s16 x, z;    ///< decimetres
    s16 reach;   ///< decimetres
    u8  number;  ///< of its kind
    u32 thing;   ///< of the island
};
constexpr Spot kSpots[] = {
    {kStickUse, -220, -1760, 15, 0, single::kStick1},
    {kFruitUse, -660, -1460, 18, 0, single::kFruitBush1},
    {kFruitUse, -100, -1120, 18, 1, single::kFruitBush2},
    {kFruitUse, 760, -780, 18, 2, single::kFruitBush3},
    {kFruitUse, -436, 380, 20, 3, single::kFruitBush4}, // two at the edge of the arena
    {kFruitUse, -724, 196, 20, 4, single::kFruitBush5},
    {kSpringUse, -760, -1440, 33, 1, single::kSpring1},
    {kSpringUse, 280, -260, 33, 2, single::kSpring2},
    {kSpringUse, -605, 625, 33, 3, single::kSpring3},
    {kAmberUse, 930, -650, 14, 0, 0},
    {kAmberUse, 535, -1180, 14, 1, 0},
    {kAmberUse, -706, 430, 14, 2, 0},
};
constexpr u32 kFlowers[] = {single::kNightFlower1, single::kNightFlower2, single::kNightFlower3, single::kNightFlower4, single::kNightFlower5};
constexpr s16 kFlowerPlaces[5][3] = {{-160, -160, 0}, {-141, -183, 3}, {-179, -137, 6}, {-122, -206, 9}, {-198, -114, 12}};

struct State {
    u32 fruit[5]; ///< steps until there is some again
    u32 seen[3];  ///< steps for which the amber still shows
} state;

/// On the map; its y is 0.
Vector placeOf(const Spot &spot) { return {spot.x * kMetre / 10, 0, spot.z * kMetre / 10}; }
Vector onGround(Vector at) {
    at.y = world::height(at.x, at.z);
    return at;
}
/// Whether anything there can be seen from the camera.
bool inSight(const Vector &at) { return length(at.x - draw::camera().at.x, at.z - draw::camera().at.z) < 56 * kMetre; }
bool has(const Spot &spot) {
    switch (spot.use) {
        case kStickUse: return !progress.has(Progress::kStick);
        case kFruitUse: return state.fruit[spot.number] == 0;
        case kAmberUse: return state.seen[spot.number] != 0 && !progress.has(Progress::kAmber1 << spot.number);
        default:        return true;
    }
}

} // namespace

void start() {
    state = {};
    world::hide(single::kStick1, progress.has(Progress::kStick));
    for (const u32 flower : kFlowers)
        world::hide(flower, progress.has(Progress::kOpen));
}

bool fruit(Vector &at, s32 reach) {
    bool found = false;
    for (const Spot &spot : kSpots) {
        const Vector here = placeOf(spot);
        const s32    far  = length(here.x - girl.place.x, here.z - girl.place.z);
        if (spot.use != kFruitUse || !has(spot) || far >= reach)
            continue;
        reach = far;
        at    = here;
        found = true;
    }
    return found;
}

void step() {
    for (u32 &left : state.fruit)
        left -= left != 0 ? 1 : 0;
    for (u32 &left : state.seen)
        left -= left != 0 ? 1 : 0;
    // The springs bubble.
    if (game::steps % 5 == 0)
        for (const Spot &spot : kSpots)
            if (const Vector at = placeOf(spot); spot.use == kSpringUse && length(at.x - girl.place.x, at.z - girl.place.z) < 24 * kMetre)
                sparks::burst({at.x, world::height(at.x, at.z) - kMetre / 4, at.z}, 2, 90, {0xF0E8C0, 17, 8, 13, false});
    if (!girl.ready())
        return;
    for (const Spot &spot : kSpots) {
        Vector at = placeOf(spot);
        if (!has(spot) || length(at.x - girl.place.x, at.z - girl.place.z) > spot.reach * kMetre / 10)
            continue;
        at = onGround(at);
        const bool wants = player::pressed(pads::kTriangle);
        switch (spot.use) {
            case kStickUse:
                hud::prompt("Triangle: take the stick");
                if (wants) {
                    girl.take();
                    progress.set(Progress::kStick);
                    world::hide(single::kStick1, true);
                    girl.body.hide(beatriz::kStick, false);
                    audio::play(kTakeSound, {.priority = 4});
                    audio::cue(phrases::kFound);
                    talk::say("A good stick. Better than nothing.", 90);
                    talk::say("Square: strike, up to three times.\nCross: roll away.", 140);
                }
                break;
            case kFruitUse:
                if (girl.health >= progress.leaves)
                    break;
                hud::prompt("Triangle: eat some fruit");
                if (wants) {
                    girl.take();
                    girl.health               = least(girl.health + 2, progress.leaves);
                    state.fruit[spot.number] = kFruitReturns;
                    audio::play(kEatSound, {.priority = 4});
                    sparks::burst({at.x, at.y - kMetre / 2, at.z}, 8, 120, {0x3080F0, 14, 5, 20, false});
                }
                break;
            case kSpringUse:
                hud::prompt("Triangle: drink and rest");
                if (wants)
                    story::rest(spot.number);
                break;
            case kAmberUse:
                hud::prompt("Triangle: take the amber");
                if (wants) {
                    girl.take();
                    progress.set(Progress::kAmber1 << spot.number);
                    ++progress.leaves;
                    girl.health = progress.leaves;
                    audio::play(kAmberSound, {.priority = 5});
                    audio::cue(phrases::kFound);
                    talk::say("Amber, warm as a hand.\nI feel stronger.", 120);
                }
                break;
        }
        return;
    }
}

void shine(const Vector &from, s32 reach) {
    for (const Spot &spot : kSpots)
        if (spot.use == kAmberUse) {
            const Vector at = placeOf(spot);
            if (length(at.x - from.x, at.z - from.z) < reach)
                state.seen[spot.number] = 450;
        }
    if (!progress.has(Progress::kOpen) && length(from.x + 16 * kMetre, from.z + 16 * kMetre) < reach) {
        progress.set(Progress::kOpen);
        for (const u32 flower : kFlowers)
            world::hide(flower, true);
        for (const auto &place : kFlowerPlaces)
            sparks::burst({place[0] * kMetre / 10, world::height(place[0] * kMetre / 10, place[1] * kMetre / 10) - kMetre, place[1] * kMetre / 10}, 7, 200, {0xD080E0, 28, 7, 4, true});
        audio::play(kBloomSound, {.priority = 5});
        audio::cue(phrases::kMagic);
        talk::say("They open for the light!", 90);
    }
}

void draw() {
    if (progress.has(Progress::kOpen))
        for (const auto &place : kFlowerPlaces) {
            const Vector       at = {place[0] * kMetre / 10, 0, place[1] * kMetre / 10};
            const Model *const model = world::model(kNightFlowerOpen);
            if (model && inSight(at))
                draw::model(*model, onGround(at), place[2] << 8);
        }
    for (const Spot &spot : kSpots) {
        Vector at = placeOf(spot);
        if (!has(spot) || !inSight(at))
            continue;
        if (spot.use == kAmberUse) {
            at = onGround(at);
            draw::model(*world::model(kAmber), at, static_cast<s32>(game::steps * 40));
            at.y -= kMetre * 3 / 10;
            draw::glow(at, kMetre * 6 / 10, 0x103850);
        } else if (spot.use == kFruitUse && girl.health < progress.leaves && creatures::jaguar()) { // where to look, in the dark
            at = onGround(at);
            at.y -= kMetre * 7 / 10;
            const u32 beat = static_cast<u32>(44 + ec_sine(static_cast<s32>(game::steps * 70)) / 200);
            draw::glow(at, kMetre * 3 / 2, beat * 5 / 4 | beat * 3 / 4 << 8 | beat / 4 << 16);
        } else if (spot.use == kStickUse) { // so that it is not missed
            at = onGround(at);
            at.y -= kMetre / 5;
            const u32 beat = static_cast<u32>(40 + ec_sine(static_cast<s32>(game::steps * 90)) / 128);
            draw::glow(at, kMetre * 9 / 10, beat | beat << 8 | beat / 2 << 16);
        }
    }
}

} // namespace spots
