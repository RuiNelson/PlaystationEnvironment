#include "game.hpp"

#include "hw/pads.hpp"

/// Plays from the beach to the end: it goes from place to place, takes what is on the way, and fights
/// whoever comes near. Not well, but by the same rules as anybody.
namespace player {

namespace {

enum Todo : u8 { kGo, kUse, kShine };
struct Leg {
    s16  x, z; ///< decimetres
    Todo todo;
    u32  done; ///< a flag after which this is over
};
constexpr Leg kWay[] = {
    {-215, -1755, kUse, Progress::kStick}, {-460, -1600, kGo, 0},  {-640, -1470, kUse, 0},  {-738, -1424, kUse, 0}, {-460, -1560, kGo, 0},
    {-280, -1200, kGo, 0},   {-110, -1100, kUse, 0},  {60, -1000, kGo, 0},   {300, -872, kGo, 0}, {425, -870, kGo, 0}, {620, -790, kGo, 0}, {745, -768, kUse, 0},
    {800, -735, kGo, 0},     {620, -790, kGo, 0},     {425, -870, kGo, 0},   {300, -872, kGo, 0}, {130, -660, kGo, 0},
    {200, -340, kGo, Progress::kLight}, {256, -281, kUse, 0}, {200, -300, kGo, 0}, {-60, -190, kGo, 0}, {-110, -180, kShine, Progress::kOpen}, {-250, -60, kGo, 0}, {-380, 20, kGo, 0},
    {-560, 280, kGo, Progress::kJaguar}, {-580, 440, kGo, 0}, {-590, 607, kUse, 0}, {-340, 780, kGo, 0}, {-100, 840, kGo, Progress::kEnded},
};
constexpr u32 kLegs = sizeof(kWay) / sizeof(kWay[0]);

struct State {
    u32    leg, since, still, aside;
    Vector last;
} state;

void toward(Input &input, s32 heading, s32 force = 127) {
    const s32 way = heading - game::follower.heading();
    input.x       = times(ec_sine(way), force);
    input.z       = times(ec_cosine(way), force);
}
void push(Input &input, u32 button) {
    // Again and again, not held.
    if (state.since % 6 == 0)
        input.pressed |= static_cast<u16>(button);
    input.held |= static_cast<u16>(button);
}

/// It rolls aside when the jaguar comes and through its roar, uses Light when there is time for it, and strikes
/// while it rests.
void fightJaguar(Input &input, const Creature &foe, s32 to, s32 far) {
    using jaguarFight::Threat;
    const Threat threat = jaguarFight::threat();
    if (threat == Threat::Wave) {
        const s32 left = far - jaguarFight::wave();
        if (left > 0 && left < kMetre * 5 / 2) {
            toward(input, to);
            input.pressed |= pads::kCross;
            return;
        }
    }
    if ((threat == Threat::Leap && foe.ticks > 1 && far < 6 * kMetre) || (threat == Threat::Charge && far < kMetre * 5)) {
        toward(input, to + (state.since / 90 % 2 != 0 ? 1100 : -1100));
        push(input, pads::kCross);
        return;
    }
    if (threat == Threat::Swipe && foe.ticks < 6 && far < 3 * kMetre) {
        toward(input, to + 2048);
        push(input, pads::kCross);
        return;
    }
    // Something to eat when it gets dangerous.
    if (Vector at; girl.health <= 3 && foe.solid == 0 && threat == Threat::None && spots::fruit(at, 40 * kMetre)) {
        if (length(at.x - girl.place.x, at.z - girl.place.z) < kMetre * 19 / 10)
            push(input, pads::kTriangle);
        else
            toward(input, heading(at - girl.place));
        return;
    }
    if (foe.solid == 0 && girl.magic > 0) {
        if (far > 5 * kMetre)
            toward(input, to);
        else if (threat == Threat::Open || threat == Threat::None)
            push(input, pads::kCircle);
    } else if (foe.solid == 0) { // to the fireflies
        if (Vector at; magic::fireflies(at))
            toward(input, heading(at - girl.place));
    } else if (threat == Threat::Open) {
        if (far > kMetre * 26 / 10)
            toward(input, to);
        else
            push(input, pads::kSquare);
    } else {
        toward(input, to + (far < 5 * kMetre ? 1500 : 900)); // and keeps away until then
    }
}

bool fight(Input &input) {
    const Creature *foe  = nullptr;
    s32             near = 8 * kMetre;
    for (const Creature &c : creatures::all) {
        const s32 far = length(c.place.x - girl.place.x, c.place.z - girl.place.z) - (c.animal == Animal::Jaguar ? 8 * kMetre : 0);
        if (creatures::dangerous(c) && far < near) {
            near = far;
            foe  = &c;
        }
    }
    if (!foe)
        return false;
    const Vector way = foe->place - girl.place;
    const s32    far = length(way.x, way.z), to = heading(way);
    if (foe->animal == Animal::Snake) {
        if (far > 7 * kMetre)
            return false;
        input.held |= pads::kL2;
        if (foe->state == 3 && foe->ticks < 5 && far < kMetre * 2) { // it lunges: away
            toward(input, to + 2048);
            push(input, pads::kCross);
        } else if (far > kMetre * 16 / 10) {
            toward(input, to);
        } else {
            push(input, pads::kSquare);
        }
        return true;
    }
    if (foe->animal == Animal::Bat) {
        if (far > 6 * kMetre || foe->state == 0)
            return false;
        if (foe->state == 4 && far > kMetre * 3 / 2)
            toward(input, to);
        else if (far < kMetre * 3)
            push(input, pads::kSquare);
        return true;
    }
    input.held |= pads::kL2;
    fightJaguar(input, *foe, to, far);
    return true;
}

} // namespace

void think(Input &input) {
    if (++state.since % 150 == 0)
        hw::note(static_cast<s32>(game::steps), girl.place.x / kMetre, girl.place.z / kMetre, girl.health * 10 + girl.magic, static_cast<s32>(progress.flags), static_cast<s32>(state.leg) + (creatures::jaguar() ? creatures::jaguar()->health * 100 : 0));
    if (girl.act == Girl::Fallen || girl.act == Girl::Still) {
        state.still = 0;
        if (hw::setting(12) != 0 && state.since % 40 == 0) // has seen it all before
            input.pressed |= pads::kStart;
        return;
    }
    // Somebody who fell begins again at the nearest leg behind; and in the middle of the game at the nearest of all.
    const bool begins = state.last.x == 0;
    if (begins ? hw::setting(10) != 0 : length(girl.place.x - state.last.x, girl.place.z - state.last.z) > 8 * kMetre) {
        s32 best = 0x7FFFFFFF;
        for (u32 i = 0; (begins || i <= state.leg) && i < kLegs; ++i) {
            const s32 far = length(kWay[i].x * kMetre / 10 - girl.place.x, kWay[i].z * kMetre / 10 - girl.place.z);
            if (far < best) {
                best      = far;
                state.leg = i;
            }
        }
    }
    const bool moved = length(girl.place.x - state.last.x, girl.place.z - state.last.z) > kMetre / 40;
    state.last       = girl.place;
    while (state.leg < kLegs && kWay[state.leg].done != 0 && progress.has(kWay[state.leg].done))
        ++state.leg;
    if (state.leg >= kLegs || fight(input))
        return;
    const Leg   &leg = kWay[state.leg];
    const Vector to  = {leg.x * kMetre / 10, 0, leg.z * kMetre / 10}, way = to - girl.place;
    const s32    far = length(way.x, way.z);
    if (far < (leg.todo == kUse ? kMetre * 5 / 10 : kMetre * 12 / 10)) {
        static u32 waited;
        ++waited;
        if (waited % 30 == 4 && leg.todo == kUse)
            input.pressed |= pads::kTriangle;
        else if (leg.todo == kShine)
            push(input, pads::kCircle);
        if (leg.done == 0 && (leg.todo == kGo || waited > 30)) {
            ++state.leg;
            waited = 0;
        }
        return;
    }
    // Around what is in the way.
    state.still = moved || !girl.ready() ? 0 : state.still + 1;
    if (state.still > 6 && state.aside == 0)
        state.aside = 24 + state.since % 40;
    s32 side = 0;
    if (state.aside != 0) {
        --state.aside;
        side = (state.since / 150 & 1) != 0 ? 900 : -900;
    }
    toward(input, heading(way) + side);
}

} // namespace player
