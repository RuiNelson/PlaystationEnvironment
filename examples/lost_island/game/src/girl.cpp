#include "game.hpp"

#include "hw/pads.hpp"

using namespace tuning;

Girl girl;

namespace {

struct Blow {
    u32 motion, from, to, chain, end; ///< steps: when it hits, when the next one may begin, and when it is over
    s32 power, step;                  ///< step: how far she goes with it, each time
};
constexpr Blow kBlows[3] = {
    {beatriz::kStrike1, 4, 8, 9, 15, 1, kMetre * 5 / 100},
    {beatriz::kStrike2, 3, 7, 9, 14, 1, kMetre * 5 / 100},
    {beatriz::kStrike3, 5, 9, 18, 20, 2, kMetre * 8 / 100},
};
u32 blows; ///< all that there were

GameSound stepOn(const Vector &place) {
    if (world::stand(place) < world::height(place.x, place.z) - 200)
        return kStepWoodSound;
    switch (world::floor(place.x, place.z).kind) {
        case world::kGrass: return kStepGrassSound;
        case world::kEarth:
        case world::kRock:  return kStepEarthSound;
        case world::kWater: return kStepWaterSound;
        case world::kWetSand:
            return place.y > -kMetre / 6 ? kStepWaterSound : kStepSandSound;
        default: return kStepSandSound;
    }
}

} // namespace

bool go(Vector &place, const Vector &step, s32 radius, s32 deepest) {
    const s32  before = world::stand(place);
    const auto may    = [&](const Vector &to) {
        // The current is too strong beyond the headlands, and there is nothing to see.
        if (distance(to.x) > 114 * kMetre && to.z < -60 * kMetre)
            return false;
        const s32 y = world::stand({to.x, place.y, to.z});
        if (y > deepest)
            return false;
        const world::Floor floor = world::floor(to.x, to.z);
        if (y < floor.y - 64) // on a deck
            return true;
        const s32 up = -(times(floor.dx, step.x) + times(floor.dz, step.z)), far = most(length(step.x, step.z), 1);
        return up <= 0 || (up << 12) / far < kSteep || before - y < 0;
    };
    bool         moved  = false;
    const Vector ways[] = {step, {step.x, 0, 0}, {0, 0, step.z}};
    for (const Vector &way : ways) {
        const Vector to = place + way;
        if ((way.x | way.z) == 0 || !may(to))
            continue;
        place.x = to.x;
        place.z = to.z;
        moved   = true;
        break;
    }
    world::push(place, radius);
    return moved;
}

void Girl::start(const Vector &at, s32 to) {
    place    = at;
    place.y  = world::height(at.x, at.z);
    before   = place;
    heading  = to;
    falling  = 0;
    act      = Free;
    ticks    = 0;
    safe     = 0;
    slide    = {};
    target   = -1;
    health   = progress.leaves;
    magic    = progress.has(Progress::kLight) ? kFireflies : 0;
    body.play(beatriz::kIdle, 0, true);
    body.hide(beatriz::kStick, !progress.has(Progress::kStick));
}

void Girl::take() {
    act   = Take;
    ticks = 0;
    body.play(beatriz::kTake, 4, true);
}

void Girl::hurt(s32 leaves, const Vector &from) {
    if (safe != 0 || act == Fallen || act == Still)
        return;
    health -= leaves;
    safe  = kSafe;
    slide = ahead(::heading(place - from), kMetre / 6);
    act   = Hurt;
    ticks = 0;
    pads::shake(200, 14);
    audio::play(kHurtSound, {.priority = 5});
    sparks::burst({place.x, place.y - kMetre, place.z}, 6, 220, {0x4040D0, 12, 5, 20, false});
    game::frozen = 3;
    if (health <= 0) {
        health = 0;
        act    = Fallen;
        body.play(beatriz::kFall, 3, true);
    } else {
        body.play(beatriz::kHurt, 2, true);
    }
}

void Girl::step() {
    const Input &input = player::input;
    ++ticks;
    before = place;
    if (safe != 0)
        --safe;

    // Whom she watches.
    if (player::held(pads::kL2) && act != Still) {
        const auto good = [&](s32 who) {
            const Creature &c = creatures::all[who];
            return creatures::dangerous(c) && length(c.place.x - place.x, c.place.z - place.z) < kLockOn;
        };
        if (target < 0 || !good(target))
            target = creatures::nearest(place, target < 0 ? game::follower.heading() : heading, kLockOn);
    } else {
        target = -1;
    }
    const Vector *const watched = target >= 0 ? &creatures::all[target].place : nullptr;

    const s32 force = least(length(input.x, input.z), 127);
    const s32 goal  = ec_angle(input.x, input.z) + game::follower.heading();
    Vector    move  = {};
    s32       speed = kOne;

    switch (act) {
        case Free: {
            const world::Floor floor = world::floor(place.x, place.z);
            const bool wading = floor.kind == world::kWater && place.y > floor.y - 64;
            if (force > 12) {
                const bool slow = force < 80;
                s32        pace = slow ? kWalk : kRun;
                if (watched) {
                    heading += limit(turn(heading, ::heading(*watched - place)), -300, 300);
                    // The jaguar keeps its distance, and rests only for a moment.
                    const bool chase = creatures::all[target].animal == Animal::Jaguar && length(watched->x - place.x, watched->z - place.z) > 3 * kMetre;
                    pace = least(pace, chase ? kCircle * 3 / 2 : kCircle);
                    move = ahead(goal, pace);
                    body.play(beatriz::kWalk);
                    speed = turn(heading, goal) > 1200 || turn(heading, goal) < -1200 ? kOne : kOne * 3 / 2;
                } else {
                    heading += limit(turn(heading, goal), -330, 330);
                    move = ahead(heading, wading ? pace * 6 / 10 : pace);
                    body.play(slow || wading ? beatriz::kWalk : beatriz::kRun);
                    speed = wading && !slow ? kOne * 3 / 2 : kOne;
                }
            } else {
                body.play(watched ? beatriz::kGuard : beatriz::kIdle, 7);
                if (watched)
                    heading += limit(turn(heading, ::heading(*watched - place)), -200, 200);
            }
            if (player::pressed(pads::kCross) && force > 12) {
                act     = Roll;
                ticks   = 0;
                heading = goal;
                body.play(beatriz::kRoll, 2, true);
                audio::play(kClothSound, {.priority = 2});
            } else if (player::pressed(pads::kSquare) && progress.has(Progress::kStick)) {
                act = Strike, blow = 0, ticks = 0, again = false;
            } else if (player::pressed(pads::kCircle) && progress.has(Progress::kLight)) {
                if (magic > 0) {
                    --magic;
                    act   = Cast;
                    ticks = 0;
                    body.play(beatriz::kCast, 3, true);
                } else {
                    audio::play(kThroughSound, {.volume = 2000});
                    talk::say(hours::dark() ? "No fireflies are left.\nBut there are always some nearby." : "No fireflies are left.\nThey come out in the dark.", 90);
                }
            }
            break;
        }
        case Strike: {
            const Blow &now = kBlows[blow];
            if (ticks == 1) {
                // Towards whoever is there to be hit, else where the player points.
                if (force > 12 && !watched)
                    heading = goal;
                const s32 who = target >= 0 ? target : creatures::nearest(place, heading, kMetre * 7 / 2);
                if (who >= 0)
                    heading = ::heading(creatures::all[who].place - place);
                ++blows;
                body.play(now.motion, 2, true);
                audio::play(blow == 2 ? kHeavySwingSound : kSwingSound, {.pitch = 3900 + static_cast<s32>(ec_random_below(&game::dice, 400)), .priority = 2});
            }
            if (player::pressed(pads::kSquare) && ticks > 3)
                again = true;
            if (ticks >= now.from - 2 && ticks < now.to)
                move = ahead(heading, now.step);
            if (ticks >= now.from && ticks < now.to)
                creatures::strike(place, heading, kReach, now.power, blows);
            if (again && blow < 2 && ticks >= now.chain) {
                ++blow;
                ticks = 0, again = false;
            } else if (ticks >= now.end) {
                act = Free;
            } else if (player::pressed(pads::kCross) && ticks >= now.to && force > 12) {
                act = Free; // and rolls with the next push: she can always get away
            }
            break;
        }
        case Roll:
            move = ahead(heading, ticks < 14 ? kRollSpeed : kRollSpeed / 3);
            if (ticks < 13)
                safe = most(safe, 1u);
            if (ticks >= 18)
                act = Free;
            break;
        case Hurt:
            if (ticks >= 13)
                act = Free;
            break;
        case Cast:
            if (ticks == 8)
                magic::light(place);
            if (ticks >= 22)
                act = Free;
            break;
        case Take:
            if (ticks >= 27)
                act = Free;
            break;
        case Fallen:
            if (ticks == 60)
                story::fallen();
            break;
        case Still: break;
    }
    heading &= 4095;
    move  = move + slide;
    slide = {slide.x * 13 / 16, 0, slide.z * 13 / 16};
    const s32 since = body.tick();
    if (act != Still && (move.x | move.z) != 0)
        go(place, move, kMetre / 4, kDeepest);

    // Down to the ground, or up a step.
    const s32 ground = world::stand(place);
    if (place.y < ground - kMetre / 3) {
        falling += 74;
        place.y = least(place.y + falling, ground);
    } else {
        falling = 0;
        place.y = ground;
    }
    body.advance(speed);
    // Her feet touch the ground twice in a round.
    const bool walks = body.playing() == beatriz::kWalk, runs = body.playing() == beatriz::kRun;
    if (act == Free && (walks || runs)) {
        const s32 half = walks ? 16 : 8, now = body.tick();
        if (since / half != now / half)
            audio::play(stepOn(place), {.volume = walks ? 2200 : 3400, .pitch = 3800 + static_cast<s32>(ec_random_below(&game::dice, 600))});
        if (runs && since / half != now / half && world::floor(place.x, place.z).kind == world::kWater)
            sparks::burst({place.x, least(place.y, 0) - 200, place.z}, 5, 160, {0xF0E8C8, 9, 4, 40, false});
    }
}

void Girl::draw() {
    if (safe != 0 && act != Roll && act != Fallen && (safe & 3) == 3)
        return; // she flickers while nothing can hurt her
    draw::shadow({place.x, least(world::stand(place), 0) - 100, place.z}, kMetre * 3 / 10);
    body.draw(place, heading);
}
